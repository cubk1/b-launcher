#include "ui/imgui/screens/home/WebImages.h"
#include "ui/imgui/screens/shell/Icons.h"
#include "app/system/Platform.h"

#include "ui/imgui/panel/UiImages.h"

#include <core/base/cancellation.hpp>
#include <core/base/fs.hpp>
#include <core/base/hash.hpp>
#include <core/base/strings.hpp>
#include <core/installer/loader.hpp>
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
#else
#include "app/system/Pixels.h"
#endif

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

namespace WebImages {

    namespace blb = b_launcher_base;

    namespace {
        constexpr unsigned MAX_SIDE = 2048;
#if defined(_WIN32)
        constexpr uint64_t MAX_SOURCE_PIXELS = 16384ull * 16384ull;
#endif
        constexpr size_t MAX_TEXTURES = 128;
        constexpr size_t MAX_VRAM_BYTES = 48ull * 1024ull * 1024ull;
        constexpr size_t MAX_ENTRIES = 256;
        constexpr auto CACHE_AGE = std::chrono::hours(24 * 7);

        struct Job {
            std::string key;
            std::string source;
            std::string fallback;
            bool retry = false;
        };

        struct Decoded {
            std::string key;
            std::vector<unsigned char> rgba;
            int width = 0;
            int height = 0;
        };

        using Clock = std::chrono::steady_clock;
        struct CachedImage {
            Image image;
            std::string fallback;
            Clock::time_point retryAt;
            std::chrono::seconds retryDelay{1};
            uint64_t used = 0;
            size_t vramBytes = 0;
            bool ownedTexture = false;
        };
        std::map<std::string, CachedImage> images;
        uint64_t useTick = 0;
        size_t ownedTextureCount = 0;
        size_t ownedVramBytes = 0;
        long long generationCount = 0;
        std::mutex lock;
        std::condition_variable wake;
        std::deque<Job> jobs;
        std::deque<Decoded> finished;
        std::thread worker;
        bool stopping = false;
        blb::cancellation_source cancel;

        void releaseTexture(CachedImage& cached) {
            if (cached.ownedTexture && cached.image.texture != 0) {
                UiImages::destroy(cached.image.texture);
                if (ownedTextureCount > 0) {
                    ownedTextureCount--;
                }
                if (ownedVramBytes >= cached.vramBytes) {
                    ownedVramBytes -= cached.vramBytes;
                } else {
                    ownedVramBytes = 0;
                }
            }
            cached.vramBytes = 0;
            cached.ownedTexture = false;
            cached.image.texture = 0;
        }

        void evictTextures() {
            while (ownedTextureCount > MAX_TEXTURES ||
                   (ownedVramBytes > MAX_VRAM_BYTES && ownedTextureCount > 1)) {
                auto victim = images.end();
                for (auto it = images.begin(); it != images.end(); ++it) {
                    if (!it->second.ownedTexture || it->second.image.texture == 0) {
                        continue;
                    }
                    if (victim == images.end() || it->second.used < victim->second.used) {
                        victim = it;
                    }
                }
                if (victim == images.end()) {
                    break;
                }
                releaseTexture(victim->second);
                images.erase(victim);
            }
            while (images.size() > MAX_ENTRIES) {
                auto victim = images.end();
                for (auto it = images.begin(); it != images.end(); ++it) {
                    if (!it->second.image.done || it->second.ownedTexture) {
                        continue;
                    }
                    if (victim == images.end() || it->second.used < victim->second.used) {
                        victim = it;
                    }
                }
                if (victim == images.end()) {
                    break;
                }
                images.erase(victim);
            }
        }

        void failed(CachedImage& cached) {
            cached.image.done = true;
            cached.image.failed = true;
            cached.retryAt = Clock::now() + cached.retryDelay;
            cached.retryDelay = std::min(cached.retryDelay * 2, std::chrono::seconds(30));
        }

        std::string lower(std::string text) {
            std::transform(text.begin(), text.end(), text.begin(),
                           [](unsigned char c) { return (char) std::tolower(c); });
            return text;
        }

        bool remote(const std::string& source) {
            std::string head = lower(source.substr(0, 8));
            return head.rfind("http://", 0) == 0 || head.rfind("https://", 0) == 0;
        }

        std::optional<Image> builtin(const std::string& source) {
            std::string text = lower(source);
            if (text.rfind("pack://", 0) != 0) {
                return std::nullopt;
            }
            size_t slash = text.find_last_of('/');
            std::string name = slash == std::string::npos ? text : text.substr(slash + 1);
            size_t dot = name.find('.');
            if (dot != std::string::npos) {
                name.resize(dot);
            }
            using b_launcher_base::install::loader_type;
            uint32_t texture = Icons::vanilla();
            if (name == "fabric") {
                texture = Icons::loader(loader_type::fabric);
            } else if (name == "neoforge") {
                texture = Icons::loader(loader_type::neoforge);
            } else if (name == "anvil") {
                texture = Icons::forge();
            } else if (name == "quilt") {
                texture = Icons::loader(loader_type::quilt);
            } else if (name == "optifine") {
                texture = Icons::loader(loader_type::optifine);
            }
            Image image;
            image.done = true;
            image.failed = texture == 0;
            image.texture = texture;
            image.width = texture != 0 ? 32 : 0;
            image.height = texture != 0 ? 32 : 0;
            return image;
        }

        std::filesystem::path cacheFile(const std::string& url) {
            std::filesystem::path cache = Platform::cacheDirectory();
            if (cache.empty()) {
                return {};
            }
            return cache / "homepage" / "images" / blb::to_hex(blb::sha1::digest(url));
        }

        bool fresh(const std::filesystem::path& file) {
            std::error_code error;
            auto written = std::filesystem::last_write_time(file, error);
            if (error) {
                return false;
            }
            return std::filesystem::file_time_type::clock::now() - written < CACHE_AGE;
        }

        std::optional<std::string> bytesOf(const std::string& source, bool retry) {
            if (source.empty()) {
                return std::nullopt;
            }
            if (!remote(source)) {
                std::filesystem::path path = blb::path_from_utf8(source);
                if (path.is_relative()) {
                    path = Platform::exeDirectory() / path;
                }
                if (auto data = blb::fs::read_file(path)) {
                    return std::move(*data);
                }
                return std::nullopt;
            }
            std::filesystem::path file = cacheFile(source);
            // A decode failure may have left an invalid response in the disk
            // cache. A retry must get another chance to download the image.
            if (!retry && !file.empty() && fresh(file)) {
                if (auto data = blb::fs::read_file(file)) {
                    return std::move(*data);
                }
            }
            blb::net::http_request request;
            request.url = source;
            request.headers.push_back({"User-Agent", Platform::USER_AGENT});
            request.timeout = std::chrono::seconds(30);
            auto response = blb::net::http_send(request, cancel.token());
            std::optional<std::string> data;
            if (response && response->ok()) {
                data = std::move(response->body);
            }
            if (!data) {
                if (!file.empty()) {
                    if (auto stale = blb::fs::read_file(file)) {
                        return std::move(*stale);
                    }
                }
                return std::nullopt;
            }
            if (!file.empty() && blb::fs::create_directories(file.parent_path())) {
                (void) blb::fs::write_file_atomic(file, *data);
            }
            return std::move(*data);
        }

#if defined(_WIN32)
        bool decode(IWICImagingFactory* factory, const std::string& data, Decoded& out) {
            if (data.empty() || data.size() > (size_t) UINT32_MAX) {
                return false;
            }
            bool ok = false;
            IWICStream* stream = nullptr;
            IWICBitmapDecoder* decoder = nullptr;
            IWICBitmapFrameDecode* frame = nullptr;
            IWICBitmapScaler* scaler = nullptr;
            IWICFormatConverter* converter = nullptr;
            UINT w = 0;
            UINT h = 0;
            if (SUCCEEDED(factory->CreateStream(&stream)) &&
                SUCCEEDED(stream->InitializeFromMemory((BYTE*) data.data(), (DWORD) data.size())) &&
                SUCCEEDED(
                        factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) &&
                SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(frame->GetSize(&w, &h)) && w > 0 && h > 0 &&
                (uint64_t) w * (uint64_t) h <= MAX_SOURCE_PIXELS) {
                float fit = std::min(1.0f, (float) MAX_SIDE / (float) std::max(w, h));
                UINT sw = std::max(1u, (UINT) (w * fit + 0.5f));
                UINT sh = std::max(1u, (UINT) (h * fit + 0.5f));
                IWICBitmapSource* input = frame;
                bool sizeOk = true;
                if (sw != w || sh != h) {
                    if (SUCCEEDED(factory->CreateBitmapScaler(&scaler)) &&
                        SUCCEEDED(scaler->Initialize(frame, sw, sh, WICBitmapInterpolationModeHighQualityCubic))) {
                        input = scaler;
                    } else if ((uint64_t) w * (uint64_t) h <= (uint64_t) MAX_SIDE * MAX_SIDE) {
                        sw = w;
                        sh = h;
                    } else {
                        sizeOk = false;
                    }
                }
                if (sizeOk && SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
                    SUCCEEDED(converter->Initialize(input, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone,
                                                    nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
                    out.rgba.resize((size_t) ((uint64_t) sw * (uint64_t) sh * 4));
                    if (SUCCEEDED(converter->CopyPixels(nullptr, sw * 4, (UINT) out.rgba.size(), out.rgba.data()))) {
                        out.width = (int) sw;
                        out.height = (int) sh;
                        ok = true;
                    }
                }
            }
            if (converter) converter->Release();
            if (scaler) scaler->Release();
            if (frame) frame->Release();
            if (decoder) decoder->Release();
            if (stream) stream->Release();
            return ok;
        }
#else
        bool decode(const std::string& data, Decoded& out) {
            std::shared_ptr<const Pixels> pixels = Pixels::decode(data.data(), data.size());
            if (!pixels || pixels->width <= 0 || pixels->height <= 0) {
                return false;
            }
            float fit = std::min(1.0f, (float) MAX_SIDE / (float) std::max(pixels->width, pixels->height));
            int w = std::max(1, (int) (pixels->width * fit + 0.5f));
            int h = std::max(1, (int) (pixels->height * fit + 0.5f));
            if (w == pixels->width && h == pixels->height) {
                out.rgba = pixels->rgba;
            } else {
                out.rgba = Pixels::resized(*pixels, 0, 0, pixels->width, pixels->height, w, h).rgba;
            }
            out.width = w;
            out.height = h;
            return true;
        }
#endif

        void run() {
#if defined(_WIN32)
            HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            IWICImagingFactory* factory = nullptr;
            CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
#endif
            while (true) {
                Job job;
                {
                    std::unique_lock<std::mutex> guard(lock);
                    wake.wait(guard, [] { return stopping || !jobs.empty(); });
                    if (stopping) {
                        break;
                    }
                    job = std::move(jobs.front());
                    jobs.pop_front();
                }
                Decoded result;
                result.key = job.key;
                bool ok = false;
#if defined(_WIN32)
                if (factory != nullptr) {
                    for (const std::string& source : {job.source, job.fallback}) {
                        if (std::optional<std::string> data = bytesOf(source, job.retry); data && decode(factory, *data, result)) {
                            ok = true;
                            break;
                        }
                    }
                }
#else
                for (const std::string& source : {job.source, job.fallback}) {
                    if (std::optional<std::string> data = bytesOf(source, job.retry); data && decode(*data, result)) {
                        ok = true;
                        break;
                    }
                }
#endif
                if (!ok) {
                    result.rgba.clear();
                    result.width = 0;
                    result.height = 0;
                }
                {
                    std::lock_guard<std::mutex> guard(lock);
                    finished.push_back(std::move(result));
                }
                Platform::wakeMainLoop();
            }
#if defined(_WIN32)
            if (factory != nullptr) {
                factory->Release();
            }
            if (SUCCEEDED(com)) {
                CoUninitialize();
            }
#endif
        }
    }

    const Image& get(const std::string& source, const std::string& fallback) {
        std::string key = source + '\x1f' + fallback;
        auto [found, inserted] = images.try_emplace(key);
        CachedImage& cached = found->second;
        cached.used = ++useTick;
        cached.fallback = fallback;
        Image& image = cached.image;
        if (!inserted) {
            if (!image.done || !image.failed || Clock::now() < cached.retryAt) {
                return image;
            }
            // Retain the map entry so references held by views stay valid.
            // Mark it loading before enqueueing to avoid duplicate retries.
            image = Image();
            generationCount++;
        }
        if (std::optional<Image> local = builtin(source)) {
            image = *local;
            if (image.failed && !fallback.empty()) {
                image = Image();
            } else {
                if (image.failed) {
                    failed(cached);
                }
                return image;
            }
        }
        std::lock_guard<std::mutex> guard(lock);
        if (stopping) {
            failed(cached);
            return image;
        }
        if (!worker.joinable()) {
            worker = std::thread(run);
        }
        jobs.push_back(Job{key, source, fallback, !inserted});
        wake.notify_one();
        return image;
    }

    long long generation() {
        return generationCount;
    }

    void retryFailed() {
        for (auto& [key, cached] : images) {
            if (cached.image.done && cached.image.failed) {
                cached.retryAt = Clock::time_point();
            }
        }
    }

    void poll() {
        std::deque<Decoded> ready;
        {
            std::lock_guard<std::mutex> guard(lock);
            ready.swap(finished);
        }
        for (Decoded& result : ready) {
            auto found = images.find(result.key);
            if (found == images.end()) {
                continue;
            }
            CachedImage& cached = found->second;
            releaseTexture(cached);
            Image& image = cached.image;
            image.done = true;
            if (result.rgba.empty()) {
                // Built-in icons need the UI's graphics context, so resolve them here.
                auto replacement = builtin(cached.fallback);
                if (replacement && !replacement->failed) {
                    image = *replacement;
                } else {
                    failed(cached);
                }
            } else {
                image.texture = UiImages::upload(result.rgba.data(), result.width, result.height);
                image.width = result.width;
                image.height = result.height;
                image.failed = image.texture == 0;
                if (image.failed) {
                    failed(cached);
                } else {
                    cached.ownedTexture = true;
                    cached.vramBytes = (size_t) std::max(0, result.width) * (size_t) std::max(0, result.height) * 4u;
                    cached.used = ++useTick;
                    ownedTextureCount++;
                    ownedVramBytes += cached.vramBytes;
                    cached.retryDelay = std::chrono::seconds(1);
                }
            }
            generationCount++;
        }
        evictTextures();
    }

    void shutdown() {
        {
            std::lock_guard<std::mutex> guard(lock);
            stopping = true;
            jobs.clear();
            finished.clear();
        }
        cancel.cancel();
        wake.notify_all();
        if (worker.joinable()) {
            worker.join();
        }
        for (auto& [key, cached] : images) {
            releaseTexture(cached);
        }
        images.clear();
        ownedTextureCount = 0;
        ownedVramBytes = 0;
    }
}
