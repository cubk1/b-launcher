#include "app/system/WebImageCache.h"
#include "app/system/Platform.h"

#include <core/base/cancellation.hpp>
#include <core/base/fs.hpp>
#include <core/base/hash.hpp>
#include <core/base/strings.hpp>
#include <core/network/http_client.hpp>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincodec.h>
#endif

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cctype>
#include <deque>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

namespace WebImageCache {

    namespace blb = b_launcher_base;

    namespace {
        constexpr unsigned MAX_SIDE = 1280;
#if defined(_WIN32)
        constexpr uint64_t MAX_SOURCE_PIXELS = 16384ull * 16384ull;
#endif
        constexpr size_t MAX_ENTRIES = 96;
        constexpr auto CACHE_AGE = std::chrono::hours(24 * 7);

        struct Job {
            std::string key;
            std::string source;
            std::string fallback;
            bool retry = false;
        };

        struct Decoded {
            std::string key;
            std::shared_ptr<const Pixels> pixels;
        };

        using Clock = std::chrono::steady_clock;

        struct Cached {
            Entry entry;
            std::string fallback;
            Clock::time_point retryAt{};
            std::chrono::seconds retryDelay{2};
            uint64_t used = 0;
        };

        std::map<std::string, Cached> cache;
        uint64_t useTick = 0;
        uint64_t gen = 0;
        std::mutex lock;
        std::condition_variable wake;
        std::deque<Job> jobs;
        std::deque<Decoded> finished;
        std::thread worker;
        bool stopping = false;
        blb::cancellation_source cancel;

        std::string lowerPrefix(const std::string& text) {
            std::string head = text.substr(0, 8);
            std::transform(head.begin(), head.end(), head.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return head;
        }

        bool isRemote(const std::string& source) {
            const std::string head = lowerPrefix(source);
            return head.rfind("http://", 0) == 0 || head.rfind("https://", 0) == 0;
        }

        std::filesystem::path cacheFile(const std::string& url) {
            std::filesystem::path dir = Platform::cacheDirectory();
            if (dir.empty()) return {};
            return dir / "homepage" / "images" / blb::to_hex(blb::sha1::digest(url));
        }

        bool isFresh(const std::filesystem::path& file) {
            std::error_code ec;
            const auto written = std::filesystem::last_write_time(file, ec);
            if (ec) return false;
            return std::filesystem::file_time_type::clock::now() - written < CACHE_AGE;
        }

        std::optional<std::string> fetchBytes(const std::string& source, bool retry) {
            if (source.empty()) return std::nullopt;
            if (!isRemote(source)) {
                std::filesystem::path path = blb::path_from_utf8(source);
                if (path.is_relative()) path = Platform::exeDirectory() / path;
                if (auto data = blb::fs::read_file(path)) return std::move(*data);
                return std::nullopt;
            }
            const std::filesystem::path file = cacheFile(source);
            if (!retry && !file.empty() && isFresh(file)) {
                if (auto data = blb::fs::read_file(file)) return std::move(*data);
            }
            blb::net::http_request request;
            request.url = source;
            request.headers.push_back({"User-Agent", Platform::USER_AGENT});
            request.timeout = std::chrono::seconds(20);
            auto response = blb::net::http_send(request, cancel.token());
            if (response && response->ok()) {
                if (!file.empty() && blb::fs::create_directories(file.parent_path())) {
                    (void) blb::fs::write_file_atomic(file, response->body);
                }
                return std::move(response->body);
            }
            if (!file.empty()) {
                if (auto stale = blb::fs::read_file(file)) return std::move(*stale);
            }
            return std::nullopt;
        }

#if defined(_WIN32)
        std::shared_ptr<const Pixels> decodeBytes(IWICImagingFactory* factory, const std::string& data) {
            if (!factory || data.empty() || data.size() > static_cast<size_t>(UINT32_MAX)) return nullptr;
            std::shared_ptr<Pixels> out;
            IWICStream* stream = nullptr;
            IWICBitmapDecoder* decoder = nullptr;
            IWICBitmapFrameDecode* frame = nullptr;
            IWICBitmapScaler* scaler = nullptr;
            IWICFormatConverter* converter = nullptr;
            UINT w = 0, h = 0;
            if (SUCCEEDED(factory->CreateStream(&stream)) &&
                SUCCEEDED(stream->InitializeFromMemory(reinterpret_cast<BYTE*>(const_cast<char*>(data.data())),
                                                       static_cast<DWORD>(data.size()))) &&
                SUCCEEDED(factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) &&
                SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(frame->GetSize(&w, &h)) && w > 0 && h > 0 &&
                static_cast<uint64_t>(w) * static_cast<uint64_t>(h) <= MAX_SOURCE_PIXELS) {
                const float fit = std::min(1.0f, static_cast<float>(MAX_SIDE) / static_cast<float>(std::max(w, h)));
                UINT sw = std::max(1u, static_cast<UINT>(w * fit + 0.5f));
                UINT sh = std::max(1u, static_cast<UINT>(h * fit + 0.5f));
                IWICBitmapSource* input = frame;
                bool sizeOk = true;
                if (sw != w || sh != h) {
                    if (SUCCEEDED(factory->CreateBitmapScaler(&scaler)) &&
                        SUCCEEDED(scaler->Initialize(frame, sw, sh, WICBitmapInterpolationModeHighQualityCubic))) {
                        input = scaler;
                    } else if (static_cast<uint64_t>(w) * static_cast<uint64_t>(h) <=
                               static_cast<uint64_t>(MAX_SIDE) * MAX_SIDE) {
                        sw = w;
                        sh = h;
                    } else {
                        sizeOk = false;
                    }
                }
                if (sizeOk && SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
                    SUCCEEDED(converter->Initialize(input, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone,
                                                    nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
                    auto pixels = std::make_shared<Pixels>();
                    pixels->width = static_cast<int>(sw);
                    pixels->height = static_cast<int>(sh);
                    pixels->rgba.resize(static_cast<size_t>(static_cast<uint64_t>(sw) * sh * 4));
                    if (SUCCEEDED(converter->CopyPixels(nullptr, sw * 4, static_cast<UINT>(pixels->rgba.size()),
                                                        pixels->rgba.data()))) {
                        out = std::move(pixels);
                    }
                }
            }
            if (converter) converter->Release();
            if (scaler) scaler->Release();
            if (frame) frame->Release();
            if (decoder) decoder->Release();
            if (stream) stream->Release();
            return out;
        }
#else
        std::shared_ptr<const Pixels> decodeBytes(const std::string& data) {
            auto pixels = Pixels::decode(data.data(), data.size());
            if (!pixels || pixels->width <= 0 || pixels->height <= 0) return nullptr;
            const int largest = std::max(pixels->width, pixels->height);
            if (largest <= static_cast<int>(MAX_SIDE)) return pixels;
            const float fit = static_cast<float>(MAX_SIDE) / static_cast<float>(largest);
            const int w = std::max(1, static_cast<int>(pixels->width * fit + 0.5f));
            const int h = std::max(1, static_cast<int>(pixels->height * fit + 0.5f));
            auto resized = std::make_shared<Pixels>(Pixels::resized(*pixels, 0, 0, pixels->width, pixels->height, w, h));
            return resized;
        }
#endif

        void runWorker() {
#if defined(_WIN32)
            const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            IWICImagingFactory* factory = nullptr;
            CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
#endif
            for (;;) {
                Job job;
                {
                    std::unique_lock<std::mutex> guard(lock);
                    wake.wait(guard, [] { return stopping || !jobs.empty(); });
                    if (stopping) break;
                    job = std::move(jobs.front());
                    jobs.pop_front();
                }
                std::shared_ptr<const Pixels> decoded;
                if (auto data = fetchBytes(job.source, job.retry)) {
#if defined(_WIN32)
                    decoded = decodeBytes(factory, *data);
                    if (!decoded) decoded = Pixels::decode(data->data(), data->size());
#else
                    decoded = decodeBytes(*data);
#endif
                }
                if (!decoded && !job.fallback.empty()) {
                    if (auto data = fetchBytes(job.fallback, job.retry)) {
#if defined(_WIN32)
                        decoded = decodeBytes(factory, *data);
                        if (!decoded) decoded = Pixels::decode(data->data(), data->size());
#else
                        decoded = decodeBytes(*data);
#endif
                    }
                }
                {
                    std::lock_guard<std::mutex> guard(lock);
                    if (stopping) break;
                    finished.push_back({std::move(job.key), std::move(decoded)});
                }
            }
#if defined(_WIN32)
            if (factory) factory->Release();
            if (SUCCEEDED(com)) CoUninitialize();
#endif
        }

        void ensureWorkerLocked() {
            if (!worker.joinable()) {
                stopping = false;
                cancel = blb::cancellation_source{};
                worker = std::thread(runWorker);
            }
        }

        void evictIfNeeded() {
            while (cache.size() > MAX_ENTRIES) {
                auto victim = cache.end();
                for (auto it = cache.begin(); it != cache.end(); ++it) {
                    if (!it->second.entry.done) continue;
                    if (victim == cache.end() || it->second.used < victim->second.used) victim = it;
                }
                if (victim == cache.end()) break;
                cache.erase(victim);
            }
        }

    } // namespace

    Entry get(const std::string& source, const std::string& fallback) {
        if (source.empty()) return {{}, true, true};
        const std::string key = fallback.empty() ? source : (source + "\n" + fallback);
        auto it = cache.find(key);
        if (it != cache.end()) {
            it->second.used = ++useTick;
            if (it->second.entry.failed && Clock::now() >= it->second.retryAt) {
                it->second.entry.done = false;
                it->second.entry.failed = false;
                {
                    std::lock_guard<std::mutex> guard(lock);
                    ensureWorkerLocked();
                    jobs.push_back({key, source, fallback, true});
                }
                wake.notify_one();
            }
            return it->second.entry;
        }
        Cached& created = cache[key];
        created.fallback = fallback;
        created.used = ++useTick;
        {
            std::lock_guard<std::mutex> guard(lock);
            ensureWorkerLocked();
            jobs.push_back({key, source, fallback, false});
        }
        wake.notify_one();
        evictIfNeeded();
        return created.entry;
    }

    void poll() {
        std::deque<Decoded> batch;
        {
            std::lock_guard<std::mutex> guard(lock);
            batch.swap(finished);
        }
        if (batch.empty()) return;
        for (auto& item : batch) {
            auto it = cache.find(item.key);
            if (it == cache.end()) continue;
            it->second.entry.done = true;
            if (item.pixels && item.pixels->width > 0 && item.pixels->height > 0) {
                it->second.entry.pixels = std::move(item.pixels);
                it->second.entry.failed = false;
                it->second.retryDelay = std::chrono::seconds(2);
            } else {
                it->second.entry.failed = true;
                it->second.retryAt = Clock::now() + it->second.retryDelay;
                it->second.retryDelay = std::min(it->second.retryDelay * 2, std::chrono::seconds(30));
            }
            ++gen;
        }
        evictIfNeeded();
    }

    uint64_t generation() {
        return gen;
    }

    void shutdown() {
        {
            std::lock_guard<std::mutex> guard(lock);
            stopping = true;
            jobs.clear();
            finished.clear();
            cancel.cancel();
        }
        wake.notify_all();
        if (worker.joinable()) worker.join();
        cache.clear();
    }

} // namespace WebImageCache
