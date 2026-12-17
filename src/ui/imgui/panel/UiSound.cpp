#include "UiSound.h"
#include "UiGzip.h"

#include <core/base/strings.hpp>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <endpointvolume.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <thread>
#else
#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_init.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace UiSound {

    bool enabled = true;

    namespace {
        bool themed[KIND_COUNT] = {};
        int requested = -1;
        bool requestedOwn = false;

        uint32_t readU32(const unsigned char* p) {
            return (uint32_t) p[0] | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16) | ((uint32_t) p[3] << 24);
        }

        uint16_t readU16(const unsigned char* p) {
            return (uint16_t) (p[0] | (p[1] << 8));
        }

#if defined(_WIN32)
        using PcmBuffer = std::shared_ptr<const std::vector<int16_t>>;

        constexpr uint32_t OUT_RATE = 48000;
        constexpr uint16_t OUT_CHANNELS = 2;
        constexpr UINT32 PRIME_FRAMES = OUT_RATE * 180 / 1000; // 180 ms wake lead-in on cold device open
        constexpr uint64_t IDLE_CLOSE_FRAMES = (uint64_t) OUT_RATE * 15; // 15 s idle before closing device
        constexpr int FADE_FRAMES = 96; // 2 ms fade-out when replacing an active sound
        // 12 Hz infrasonic keepalive: above hardware DC-blocking filters (~5-10 Hz), well below human
        // hearing (20 Hz), and scaled gently against master volume so USB-C / HDMI DAC auto-mute gates
        // stay awake even at low Windows master volume without ever becoming audible.
        constexpr double TWO_PI = 6.28318530717958647692;
        constexpr uint32_t KEEPALIVE_PERIOD = OUT_RATE / 12u; // Exact 12 Hz period at 48 kHz (4000 samples)
        constexpr double KEEPALIVE_MIN_AMP = 100.0; // ~0.3% (-50 dBFS) at high system volume
        constexpr double KEEPALIVE_MAX_AMP = 384.0; // ~1.2% (-38 dBFS) at low system volume
        constexpr int KEEPALIVE_RAMP_FRAMES = OUT_RATE * 30 / 1000; // 30 ms click-free fade-in/out

        PcmBuffer sounds[KIND_COUNT];
        PcmBuffer defaults[KIND_COUNT];

        std::mutex stateMutex;
        std::thread worker;
        HANDLE wakeEvent = nullptr;
        HANDLE doneEvent = nullptr;
        uint64_t triggerSeq = 0;
        int triggerKind = -1;
        bool warmPending = false;
        bool closePending = false;
        bool stopping = false;
        std::atomic<bool> deviceOpen{false};
        std::atomic<bool> deviceClosing{false};
        std::atomic<uint64_t> lastWarmMs{0};
        std::atomic<float> masterGain{1.0f};

        bool hasAnySoundLocked() {
            for (int kind = 0; kind < KIND_COUNT; kind++) {
                if (sounds[kind] && !sounds[kind]->empty()) {
                    return true;
                }
            }
            return false;
        }

        int16_t clampSample(int value) {
            return (int16_t) std::max(-32768, std::min(32767, value));
        }

        float readNormalized(const unsigned char* p, uint16_t format, uint16_t bitsPerSample) {
            if (format == 1) {
                if (bitsPerSample == 8) {
                    return ((int) p[0] - 128) / 128.0f;
                }
                if (bitsPerSample == 16) {
                    return (float) (int16_t) readU16(p) / 32768.0f;
                }
                if (bitsPerSample == 24) {
                    int32_t v = (int32_t) p[0] | ((int32_t) p[1] << 8) | ((int32_t) (int8_t) p[2] << 16);
                    return (float) v / 8388608.0f;
                }
                if (bitsPerSample == 32) {
                    return (float) ((double) (int32_t) readU32(p) / 2147483648.0);
                }
            } else if (format == 3 && bitsPerSample == 32) {
                float v = 0.0f;
                std::memcpy(&v, p, sizeof(v));
                return std::isfinite(v) ? v : 0.0f;
            }
            return 0.0f;
        }

        PcmBuffer decodeWav(const unsigned char* wav, size_t size, float volume) {
            if (wav == nullptr || size < 12 || std::memcmp(wav, "RIFF", 4) != 0 ||
                std::memcmp(wav + 8, "WAVE", 4) != 0) {
                return nullptr;
            }
            bool hasFmt = false;
            uint16_t format = 0;
            uint16_t channels = 0;
            uint32_t sampleRate = 0;
            uint16_t bitsPerSample = 0;
            const unsigned char* pcmData = nullptr;
            size_t pcmBytes = 0;

            size_t at = 12;
            while (at + 8 <= size) {
                uint32_t chunkSize = readU32(wav + at + 4);
                size_t body = at + 8;
                if (chunkSize > size - body) {
                    break;
                }
                if (std::memcmp(wav + at, "fmt ", 4) == 0 && chunkSize >= 16) {
                    format = readU16(wav + body);
                    channels = readU16(wav + body + 2);
                    sampleRate = readU32(wav + body + 4);
                    bitsPerSample = readU16(wav + body + 14);
                    if (format == 0xFFFE && chunkSize >= 40) {
                        format = readU16(wav + body + 24);
                    }
                    bool validFormat = (format == 1 && (bitsPerSample == 8 || bitsPerSample == 16 ||
                                                        bitsPerSample == 24 || bitsPerSample == 32)) ||
                            (format == 3 && bitsPerSample == 32);
                    hasFmt = validFormat && channels >= 1 && channels <= 8 && sampleRate >= 8000 &&
                            sampleRate <= 192000;
                } else if (std::memcmp(wav + at, "data", 4) == 0) {
                    pcmData = wav + body;
                    pcmBytes = chunkSize;
                    break;
                }
                at = body + chunkSize + (chunkSize & 1u);
            }
            if (!hasFmt || pcmData == nullptr) {
                return nullptr;
            }

            const size_t bytesPerSample = bitsPerSample / 8;
            const size_t frameBytes = (size_t) channels * bytesPerSample;
            if (frameBytes == 0) {
                return nullptr;
            }
            const size_t srcFrames = pcmBytes / frameBytes;
            if (srcFrames == 0 || srcFrames > (size_t) sampleRate * 30) {
                return nullptr;
            }

            const float gain = std::isfinite(volume) ? std::clamp(volume, 0.0f, 4.0f) : 0.0f;
            auto out = std::make_shared<std::vector<int16_t>>();
            if (sampleRate == OUT_RATE && format == 1 && bitsPerSample == 16 && (channels == 1 || channels == 2)) {
                out->resize(srcFrames * OUT_CHANNELS);
                int16_t* dst = out->data();
                for (size_t i = 0; i < srcFrames; i++) {
                    const unsigned char* frame = pcmData + i * frameBytes;
                    int16_t left = clampSample((int) std::lround((int16_t) readU16(frame) * gain));
                    int16_t right = channels == 2 ? clampSample((int) std::lround((int16_t) readU16(frame + 2) * gain))
                                                  : left;
                    dst[i * 2] = left;
                    dst[i * 2 + 1] = right;
                }
                return out;
            }

            const size_t dstFrames = std::max<size_t>(
                    1, (size_t) std::llround((double) srcFrames * (double) OUT_RATE / (double) sampleRate));
            out->resize(dstFrames * OUT_CHANNELS);
            int16_t* dst = out->data();
            const double step = (double) sampleRate / (double) OUT_RATE;
            const size_t rightCh = channels > 1 ? 1 : 0;
            for (size_t i = 0; i < dstFrames; i++) {
                double pos = (double) i * step;
                size_t i0 = std::min((size_t) pos, srcFrames - 1);
                size_t i1 = std::min(i0 + 1, srcFrames - 1);
                float frac = (float) (pos - (double) i0);
                const unsigned char* f0 = pcmData + i0 * frameBytes;
                const unsigned char* f1 = pcmData + i1 * frameBytes;
                float l0 = readNormalized(f0, format, bitsPerSample);
                float l1 = readNormalized(f1, format, bitsPerSample);
                float l = l0 + (l1 - l0) * frac;
                float r = l;
                if (rightCh != 0) {
                    float r0 = readNormalized(f0 + rightCh * bytesPerSample, format, bitsPerSample);
                    float r1 = readNormalized(f1 + rightCh * bytesPerSample, format, bitsPerSample);
                    r = r0 + (r1 - r0) * frac;
                }
                dst[i * 2] = clampSample((int) std::lround(l * gain * 32767.0f));
                dst[i * 2 + 1] = clampSample((int) std::lround(r * gain * 32767.0f));
            }
            return out;
        }

        class DefaultDeviceNotifier final : public IMMNotificationClient {
        public:
            DefaultDeviceNotifier(std::shared_ptr<std::atomic<bool>> changed, HANDLE wake)
                : changed_(std::move(changed)), wake_(wake) {}

            void detach() { wake_.store(nullptr, std::memory_order_release); }

            ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }

            ULONG STDMETHODCALLTYPE Release() override {
                ULONG count = --refs_;
                if (count == 0) {
                    delete this;
                }
                return count;
            }

            HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
                if (ppv == nullptr) {
                    return E_POINTER;
                }
                if (riid == __uuidof(IUnknown) || riid == __uuidof(IMMNotificationClient)) {
                    *ppv = static_cast<IMMNotificationClient*>(this);
                    AddRef();
                    return S_OK;
                }
                *ppv = nullptr;
                return E_NOINTERFACE;
            }

            HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override { return S_OK; }
            HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { return S_OK; }
            HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { return S_OK; }

            HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) override {
                if (flow == eRender && role == eConsole) {
                    changed_->store(true, std::memory_order_release);
                    if (HANDLE h = wake_.load(std::memory_order_acquire); h != nullptr) {
                        SetEvent(h);
                    }
                }
                return S_OK;
            }

            HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }

        private:
            std::atomic<ULONG> refs_{1};
            std::shared_ptr<std::atomic<bool>> changed_;
            std::atomic<HANDLE> wake_;
        };

        void audioLoop() {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
            HRESULT coHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

            IMMDeviceEnumerator* enumerator = nullptr;
            auto deviceChanged = std::make_shared<std::atomic<bool>>(false);
            DefaultDeviceNotifier* notifier = nullptr;
            if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                           __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator)))) {
                notifier = new DefaultDeviceNotifier(deviceChanged, wakeEvent);
                if (FAILED(enumerator->RegisterEndpointNotificationCallback(notifier))) {
                    notifier->detach();
                    notifier->Release();
                    notifier = nullptr;
                }
            }

            IMMDevice* endpoint = nullptr;
            IAudioClient* client = nullptr;
            IAudioRenderClient* render = nullptr;
            UINT32 bufferFrames = 0;

            PcmBuffer activePcm;
            size_t playPos = 0;
            PcmBuffer fadePcm;
            size_t fadePos = 0;
            int fadeFramesLeft = 0;
            uint64_t handledSeq = 0;
            UINT32 primeFrames = 0;
            uint64_t silentFrames = 0;
            uint32_t keepaliveIdx = 0;
            double keepaliveAmp = KEEPALIVE_MIN_AMP;
            int keepaliveRamp = 0;
            bool fadingOut = false;
            bool forceClose = false;
            std::vector<float> keepaliveSin(KEEPALIVE_PERIOD);
            std::vector<int16_t> keepaliveLut(KEEPALIVE_PERIOD);
            for (uint32_t i = 0; i < KEEPALIVE_PERIOD; i++) {
                keepaliveSin[i] = (float) std::sin(TWO_PI * (double) i / (double) KEEPALIVE_PERIOD);
            }

            auto rebuildKeepaliveLut = [&]() {
                for (uint32_t i = 0; i < KEEPALIVE_PERIOD; i++) {
                    keepaliveLut[i] = (int16_t) std::lround((double) keepaliveSin[i] * keepaliveAmp);
                }
            };

            auto nextKeepalive = [&]() -> int {
                int16_t base = keepaliveLut[keepaliveIdx];
                if (++keepaliveIdx >= KEEPALIVE_PERIOD) {
                    keepaliveIdx = 0;
                }
                if (fadingOut) {
                    int s = keepaliveRamp > 0 ? (int) base * keepaliveRamp / KEEPALIVE_RAMP_FRAMES : 0;
                    if (keepaliveRamp > 0) {
                        --keepaliveRamp;
                    }
                    return s;
                }
                if (keepaliveRamp < KEEPALIVE_RAMP_FRAMES) {
                    int s = (int) base * keepaliveRamp / KEEPALIVE_RAMP_FRAMES;
                    ++keepaliveRamp;
                    return s;
                }
                return (int) base;
            };

            auto fillKeepalive = [&](int16_t* dst, UINT32 count) {
                if (!fadingOut && keepaliveRamp >= KEEPALIVE_RAMP_FRAMES) {
                    for (UINT32 f = 0; f < count; f++) {
                        int16_t s = keepaliveLut[keepaliveIdx];
                        if (++keepaliveIdx >= KEEPALIVE_PERIOD) {
                            keepaliveIdx = 0;
                        }
                        dst[(size_t) f * 2] = s;
                        dst[(size_t) f * 2 + 1] = s;
                    }
                    return;
                }
                for (UINT32 f = 0; f < count; f++) {
                    int16_t s = (int16_t) nextKeepalive();
                    dst[(size_t) f * 2] = s;
                    dst[(size_t) f * 2 + 1] = s;
                }
            };

            auto closeDevice = [&]() {
                if (client != nullptr) {
                    client->Stop();
                }
                if (render != nullptr) {
                    render->Release();
                    render = nullptr;
                }
                if (client != nullptr) {
                    client->Release();
                    client = nullptr;
                }
                if (endpoint != nullptr) {
                    endpoint->Release();
                    endpoint = nullptr;
                }
                deviceOpen.store(false, std::memory_order_release);
                deviceClosing.store(false, std::memory_order_release);
                bufferFrames = 0;
                primeFrames = 0;
                silentFrames = 0;
            };

            auto openDevice = [&]() -> bool {
                closeDevice();
                if (enumerator == nullptr) {
                    return false;
                }
                deviceChanged->store(false, std::memory_order_release);
                HRESULT hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &endpoint);
                if (FAILED(hr) || endpoint == nullptr) {
                    return false;
                }
                hr = endpoint->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client));
                if (FAILED(hr) || client == nullptr) {
                    closeDevice();
                    return false;
                }
                WAVEFORMATEX fmt = {};
                fmt.wFormatTag = WAVE_FORMAT_PCM;
                fmt.nChannels = OUT_CHANNELS;
                fmt.nSamplesPerSec = OUT_RATE;
                fmt.wBitsPerSample = 16;
                fmt.nBlockAlign = OUT_CHANNELS * 2;
                fmt.nAvgBytesPerSec = OUT_RATE * fmt.nBlockAlign;

                constexpr DWORD STREAM_FLAGS = AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
                        AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
                hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, STREAM_FLAGS, 0, 0, &fmt, nullptr);
                if (FAILED(hr)) {
                    closeDevice();
                    return false;
                }
                ResetEvent(doneEvent);
                hr = client->SetEventHandle(doneEvent);
                if (FAILED(hr)) {
                    closeDevice();
                    return false;
                }
                hr = client->GetBufferSize(&bufferFrames);
                if (FAILED(hr) || bufferFrames == 0) {
                    closeDevice();
                    return false;
                }
                hr = client->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void**>(&render));
                if (FAILED(hr) || render == nullptr) {
                    closeDevice();
                    return false;
                }

                BYTE* initial = nullptr;
                hr = render->GetBuffer(bufferFrames, &initial);
                if (FAILED(hr)) {
                    closeDevice();
                    return false;
                }
                keepaliveAmp = KEEPALIVE_MIN_AMP;
                IAudioEndpointVolume* epVol = nullptr;
                if (SUCCEEDED(endpoint->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                                                 reinterpret_cast<void**>(&epVol))) &&
                    epVol != nullptr) {
                    float scalar = 1.0f;
                    if (SUCCEEDED(epVol->GetMasterVolumeLevelScalar(&scalar)) && std::isfinite(scalar)) {
                        double clamped = std::clamp((double) scalar, 0.05, 1.0);
                        keepaliveAmp = std::clamp(KEEPALIVE_MIN_AMP / std::sqrt(clamped), KEEPALIVE_MIN_AMP,
                                                  KEEPALIVE_MAX_AMP);
                    }
                    epVol->Release();
                }
                rebuildKeepaliveLut();
                keepaliveIdx = 0;
                keepaliveRamp = 0;
                fadingOut = false;
                forceClose = false;
                fillKeepalive(reinterpret_cast<int16_t*>(initial), bufferFrames);
                hr = render->ReleaseBuffer(bufferFrames, 0);
                if (FAILED(hr)) {
                    closeDevice();
                    return false;
                }

                primeFrames = PRIME_FRAMES > bufferFrames ? (PRIME_FRAMES - bufferFrames) : 0;
                silentFrames = 0;
                hr = client->Start();
                if (FAILED(hr)) {
                    closeDevice();
                    return false;
                }
                deviceOpen.store(true, std::memory_order_release);
                deviceClosing.store(false, std::memory_order_release);
                lastWarmMs.store(GetTickCount64(), std::memory_order_relaxed);
                return true;
            };

            auto renderFrames = [&](UINT32 frames) -> HRESULT {
                if (frames == 0) {
                    return S_OK;
                }
                BYTE* raw = nullptr;
                HRESULT hr = render->GetBuffer(frames, &raw);
                if (FAILED(hr)) {
                    return hr;
                }
                int16_t* dst = reinterpret_cast<int16_t*>(raw);
                UINT32 offset = 0;
                if (primeFrames > 0) {
                    UINT32 take = std::min(frames, primeFrames);
                    fillKeepalive(dst, take);
                    primeFrames -= take;
                    offset += take;
                    silentFrames = 0;
                }

                const int16_t* activeData = activePcm ? activePcm->data() : nullptr;
                const size_t activeSize = activePcm ? activePcm->size() : 0;
                const int16_t* fadeData = fadePcm ? fadePcm->data() : nullptr;
                const size_t fadeSize = fadePcm ? fadePcm->size() : 0;
                const float gain = masterGain.load(std::memory_order_relaxed);

                if (offset < frames) {
                    if (playPos >= activeSize && fadeFramesLeft <= 0) {
                        UINT32 rem = frames - offset;
                        fillKeepalive(dst + (size_t) offset * OUT_CHANNELS, rem);
                        silentFrames += rem;
                    } else {
                        bool anyAudio = false;
                        for (UINT32 f = offset; f < frames; f++) {
                            int ka = nextKeepalive();
                            int left = ka;
                            int right = ka;
                            if (playPos + 1 < activeSize) {
                                left += (int) std::lround((float) activeData[playPos] * gain);
                                right += (int) std::lround((float) activeData[playPos + 1] * gain);
                                playPos += 2;
                                anyAudio = true;
                            }
                            if (fadeFramesLeft > 0) {
                                if (fadePos + 1 < fadeSize) {
                                    float fadeScale = gain * (float) fadeFramesLeft / (float) FADE_FRAMES;
                                    left += (int) std::lround((float) fadeData[fadePos] * fadeScale);
                                    right += (int) std::lround((float) fadeData[fadePos + 1] * fadeScale);
                                    fadePos += 2;
                                    anyAudio = true;
                                }
                                --fadeFramesLeft;
                                if (fadeFramesLeft <= 0) {
                                    fadePcm.reset();
                                    fadePos = 0;
                                }
                            }
                            dst[(size_t) f * 2] = clampSample(left);
                            dst[(size_t) f * 2 + 1] = clampSample(right);
                        }
                        if (playPos >= activeSize) {
                            activePcm.reset();
                            playPos = 0;
                        }
                        silentFrames = anyAudio ? 0 : silentFrames + (frames - offset);
                    }
                }
                return render->ReleaseBuffer(frames, 0);
            };

            for (;;) {
                if (client == nullptr) {
                    WaitForSingleObject(wakeEvent, INFINITE);
                    bool shouldOpen = false;
                    {
                        std::lock_guard<std::mutex> lock(stateMutex);
                        if (stopping) {
                            break;
                        }
                        closePending = false;
                        if (triggerSeq != handledSeq) {
                            handledSeq = triggerSeq;
                            activePcm = (triggerKind >= 0 && triggerKind < KIND_COUNT) ? sounds[triggerKind] : nullptr;
                            playPos = 0;
                            fadePcm.reset();
                            fadePos = 0;
                            fadeFramesLeft = 0;
                            warmPending = false;
                            shouldOpen = activePcm != nullptr && !activePcm->empty();
                        } else if (warmPending) {
                            warmPending = false;
                            shouldOpen = hasAnySoundLocked();
                        }
                    }
                    if (shouldOpen && !openDevice()) {
                        activePcm.reset();
                        playPos = 0;
                    }
                    continue;
                }

                HANDLE waits[2] = {wakeEvent, doneEvent};
                WaitForMultipleObjects(2, waits, FALSE, 50);

                bool quit = false;
                {
                    std::lock_guard<std::mutex> lock(stateMutex);
                    if (stopping) {
                        quit = true;
                    } else if (closePending) {
                        closePending = false;
                        warmPending = false;
                        handledSeq = triggerSeq;
                        if (activePcm && playPos < activePcm->size()) {
                            fadePcm = std::move(activePcm);
                            fadePos = playPos;
                            fadeFramesLeft = FADE_FRAMES;
                        } else {
                            activePcm.reset();
                        }
                        playPos = 0;
                        primeFrames = 0;
                        forceClose = true;
                        fadingOut = true;
                        keepaliveRamp = std::min(keepaliveRamp, KEEPALIVE_RAMP_FRAMES);
                    } else if (triggerSeq != handledSeq) {
                        handledSeq = triggerSeq;
                        warmPending = false;
                        PcmBuffer next =
                                (triggerKind >= 0 && triggerKind < KIND_COUNT) ? sounds[triggerKind] : nullptr;
                        if (next != nullptr && !next->empty()) {
                            if (activePcm && playPos < activePcm->size()) {
                                fadePcm = std::move(activePcm);
                                fadePos = playPos;
                                fadeFramesLeft = FADE_FRAMES;
                            }
                            activePcm = std::move(next);
                            playPos = 0;
                            silentFrames = 0;
                            forceClose = false;
                            deviceClosing.store(false, std::memory_order_release);
                            fadingOut = false;
                        }
                    } else if (warmPending) {
                        warmPending = false;
                        silentFrames = 0;
                        forceClose = false;
                        deviceClosing.store(false, std::memory_order_release);
                        fadingOut = false;
                    }
                }
                if (quit) {
                    closeDevice();
                    break;
                }

                bool reopen = deviceChanged->exchange(false, std::memory_order_acq_rel);
                if (!reopen) {
                    UINT32 padding = 0;
                    HRESULT hr = client->GetCurrentPadding(&padding);
                    if (SUCCEEDED(hr) && padding <= bufferFrames) {
                        hr = renderFrames(bufferFrames - padding);
                    }
                    if (FAILED(hr)) {
                        reopen = true;
                    }
                }
                if (reopen) {
                    PcmBuffer retry = (activePcm && playPos == 0) ? activePcm : nullptr;
                    closeDevice();
                    if (retry != nullptr) {
                        activePcm = std::move(retry);
                        playPos = 0;
                        if (!openDevice()) {
                            activePcm.reset();
                        }
                    }
                    continue;
                }

                if (forceClose) {
                    if (keepaliveRamp <= 0 && fadeFramesLeft <= 0) {
                        forceClose = false;
                        closeDevice();
                    }
                } else if (silentFrames >= IDLE_CLOSE_FRAMES && !activePcm && fadeFramesLeft <= 0 && primeFrames == 0) {
                    uint64_t nowMs = GetTickCount64();
                    uint64_t warmedAt = lastWarmMs.load(std::memory_order_relaxed);
                    if (nowMs >= warmedAt && nowMs - warmedAt < 15000) {
                        silentFrames = 0;
                        fadingOut = false;
                    } else if (!fadingOut) {
                        fadingOut = true;
                        keepaliveRamp = std::min(keepaliveRamp, KEEPALIVE_RAMP_FRAMES);
                    } else if (keepaliveRamp <= 0) {
                        closeDevice();
                    }
                }
            }

            closeDevice();
            if (notifier != nullptr) {
                notifier->detach();
                if (enumerator != nullptr) {
                    enumerator->UnregisterEndpointNotificationCallback(notifier);
                }
                notifier->Release();
            }
            if (enumerator != nullptr) {
                enumerator->Release();
            }
            if (SUCCEEDED(coHr)) {
                CoUninitialize();
            }
        }

        bool ensureWorkerLocked() {
            if (stopping) {
                return false;
            }
            if (worker.joinable()) {
                return true;
            }
            if (wakeEvent == nullptr) {
                wakeEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            }
            if (doneEvent == nullptr) {
                doneEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            }
            if (wakeEvent == nullptr || doneEvent == nullptr) {
                return false;
            }
            worker = std::thread(audioLoop);
            return true;
        }

        void activate(Kind kind, PcmBuffer data) {
            std::lock_guard<std::mutex> lock(stateMutex);
            sounds[kind] = std::move(data);
        }
#else
        std::vector<unsigned char> sounds[KIND_COUNT];
        std::vector<unsigned char> defaults[KIND_COUNT];
        SDL_AudioSpec specs[KIND_COUNT];
        std::vector<unsigned char> samples[KIND_COUNT];
        SDL_AudioStream* stream = nullptr;
        bool unavailable = false;
        float masterGain = 1.0f;

        bool scale(std::vector<unsigned char>& wav, float volume) {
            if (wav.size() < 12 || std::memcmp(wav.data(), "RIFF", 4) != 0 ||
                std::memcmp(wav.data() + 8, "WAVE", 4) != 0) {
                return false;
            }
            bool pcm16 = false;
            size_t at = 12;
            while (at + 8 <= wav.size()) {
                uint32_t size = readU32(wav.data() + at + 4);
                size_t body = at + 8;
                if (body + size > wav.size()) {
                    break;
                }
                if (std::memcmp(wav.data() + at, "fmt ", 4) == 0 && size >= 16) {
                    pcm16 = readU16(wav.data() + body) == 1 && readU16(wav.data() + body + 14) == 16;
                } else if (std::memcmp(wav.data() + at, "data", 4) == 0) {
                    if (!pcm16) {
                        return false;
                    }
                    for (size_t i = body; i + 1 < body + size; i += 2) {
                        int16_t sample = (int16_t) readU16(wav.data() + i);
                        int scaled = (int) std::lround(sample * volume);
                        scaled = std::max(-32768, std::min(32767, scaled));
                        wav[i] = (unsigned char) (scaled & 0xFF);
                        wav[i + 1] = (unsigned char) ((scaled >> 8) & 0xFF);
                    }
                    return true;
                }
                at = body + size + (size & 1);
            }
            return false;
        }

        bool wave(const std::vector<unsigned char>& data) {
            return data.size() >= 12 && std::memcmp(data.data(), "RIFF", 4) == 0 &&
                    std::memcmp(data.data() + 8, "WAVE", 4) == 0;
        }

        bool decodeWav(const unsigned char* wav, size_t size, SDL_AudioSpec& spec, std::vector<unsigned char>& out) {
            if (wav == nullptr || size < 12 || std::memcmp(wav, "RIFF", 4) != 0 ||
                std::memcmp(wav + 8, "WAVE", 4) != 0) {
                return false;
            }
            Uint8* buffer = nullptr;
            Uint32 length = 0;
            SDL_IOStream* io = SDL_IOFromConstMem(wav, size);
            if (io == nullptr || !SDL_LoadWAV_IO(io, true, &spec, &buffer, &length)) {
                return false;
            }
            int frameBytes = SDL_AUDIO_FRAMESIZE(spec);
            bool ok = length > 0 && spec.freq > 0 && frameBytes > 0 &&
                    (uint64_t) length <= (uint64_t) spec.freq * (uint64_t) frameBytes * 30u;
            if (ok) {
                out.assign(buffer, buffer + length);
            }
            SDL_free(buffer);
            return ok;
        }

        bool decode(Kind kind) {
            samples[kind].clear();
            if (sounds[kind].empty()) {
                return false;
            }
            return decodeWav(sounds[kind].data(), sounds[kind].size(), specs[kind], samples[kind]);
        }

        bool openStream(const SDL_AudioSpec& spec) {
            if (unavailable) {
                return false;
            }
            if (stream != nullptr) {
                return true;
            }
            if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
                unavailable = true;
                return false;
            }
            stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
            if (stream == nullptr) {
                unavailable = true;
                return false;
            }
            SDL_SetAudioStreamGain(stream, masterGain);
            SDL_ResumeAudioStreamDevice(stream);
            int primeBytes = (spec.freq / 20) * SDL_AUDIO_FRAMESIZE(spec);
            if (primeBytes > 0) {
                std::vector<unsigned char> leadIn((size_t) primeBytes, 0);
                SDL_PutAudioStreamData(stream, leadIn.data(), primeBytes);
            }
            return true;
        }

        void play(Kind kind) {
            if (unavailable || samples[kind].empty()) {
                return;
            }
            bool cold = stream == nullptr;
            if (cold && !openStream(specs[kind])) {
                return;
            }
            if (!cold) {
                SDL_ClearAudioStream(stream);
            }
            SDL_SetAudioStreamFormat(stream, &specs[kind], nullptr);
            SDL_PutAudioStreamData(stream, samples[kind].data(), (int) samples[kind].size());
        }

        void activate(Kind kind, const std::vector<unsigned char>& data) {
            sounds[kind] = data;
            decode(kind);
        }
#endif

        bool has(const std::string& label, std::initializer_list<const char*> words) {
            for (const char* word : words) {
                if (b_launcher_base::icontains(label, word)) {
                    return true;
                }
            }
            return false;
        }
    }

    void load(Kind kind, const unsigned char* wav, unsigned int size, float volume) {
        if (kind < 0 || kind >= KIND_COUNT) {
            return;
        }
        std::vector<unsigned char> data;
        if (!UiGzip::inflate(wav, size, data)) {
            data.assign(wav, wav + size);
        }
#if defined(_WIN32)
        defaults[kind] = decodeWav(data.data(), data.size(), volume);
#else
        defaults[kind] = scale(data, volume) ? std::move(data) : std::vector<unsigned char>();
#endif
        if (!themed[kind]) {
            activate(kind, defaults[kind]);
        }
    }

    bool theme(Kind kind, const unsigned char* wav, unsigned int size, float volume) {
        if (kind < 0 || kind >= KIND_COUNT) {
            return false;
        }
#if defined(_WIN32)
        PcmBuffer decoded = decodeWav(wav, size, volume);
        if (!decoded) {
            return false;
        }
        themed[kind] = true;
        activate(kind, std::move(decoded));
        return true;
#else
        if (wav == nullptr || size < 12) {
            return false;
        }
        std::vector<unsigned char> data(wav, wav + size);
        if (!wave(data)) {
            return false;
        }
        if (volume != 1.0f) {
            scale(data, volume);
        }
        SDL_AudioSpec spec = {};
        std::vector<unsigned char> decoded;
        if (!decodeWav(data.data(), data.size(), spec, decoded)) {
            return false;
        }
        themed[kind] = true;
        sounds[kind] = std::move(data);
        specs[kind] = spec;
        samples[kind] = std::move(decoded);
        return true;
#endif
    }

    bool validWav(const unsigned char* wav, unsigned int size) {
#if defined(_WIN32)
        return decodeWav(wav, size, 1.0f) != nullptr;
#else
        SDL_AudioSpec spec = {};
        std::vector<unsigned char> decoded;
        return decodeWav(wav, size, spec, decoded);
#endif
    }

    void setVolume(float gain) {
        float clamped = std::isfinite(gain) ? std::clamp(gain, 0.0f, 2.0f) : 1.0f;
#if defined(_WIN32)
        masterGain.store(clamped, std::memory_order_relaxed);
#else
        masterGain = clamped;
        if (stream != nullptr && clamped > 0.0001f) {
            SDL_SetAudioStreamGain(stream, masterGain);
        }
#endif
        if (clamped <= 0.0001f) {
            stopPlayback();
        }
    }

    bool hasAnySound() {
#if defined(_WIN32)
        std::lock_guard<std::mutex> lock(stateMutex);
        return hasAnySoundLocked();
#else
        for (int kind = 0; kind < KIND_COUNT; kind++) {
            if (!samples[kind].empty()) {
                return true;
            }
        }
        return false;
#endif
    }

    void stopPlayback() {
#if defined(_WIN32)
        std::lock_guard<std::mutex> lock(stateMutex);
        warmPending = false;
        triggerKind = -1;
        if (worker.joinable()) {
            closePending = true;
            deviceClosing.store(true, std::memory_order_release);
            if (wakeEvent != nullptr) {
                SetEvent(wakeEvent);
            }
        }
#else
        if (stream != nullptr) {
            SDL_DestroyAudioStream(stream);
            stream = nullptr;
        }
#endif
    }

    void silence(Kind kind) {
        if (kind < 0 || kind >= KIND_COUNT) {
            return;
        }
        themed[kind] = true;
#if defined(_WIN32)
        activate(kind, nullptr);
#else
        activate(kind, {});
#endif
    }

    void restore(Kind kind) {
        if (kind < 0 || kind >= KIND_COUNT || (!themed[kind] && sounds[kind] == defaults[kind])) {
            return;
        }
        themed[kind] = false;
        activate(kind, defaults[kind]);
    }

    void request(Kind kind) {
        requested = kind;
        requestedOwn = true;
    }

    void requestDefault() {
        if (!requestedOwn) {
            requested = PRESS;
        }
    }

    void warmup() {
        if (!enabled) {
            return;
        }
#if defined(_WIN32)
        if (masterGain.load(std::memory_order_relaxed) <= 0.0001f) {
            return;
        }
        lastWarmMs.store(GetTickCount64(), std::memory_order_relaxed);
        if (deviceOpen.load(std::memory_order_acquire) && !deviceClosing.load(std::memory_order_acquire)) {
            return;
        }
        std::lock_guard<std::mutex> lock(stateMutex);
        if (!hasAnySoundLocked()) {
            return;
        }
        if (ensureWorkerLocked()) {
            closePending = false;
            warmPending = true;
            SetEvent(wakeEvent);
        }
#else
        if (masterGain <= 0.0001f || stream != nullptr) {
            return;
        }
        for (int kind = 0; kind < KIND_COUNT; kind++) {
            if (!samples[kind].empty()) {
                openStream(specs[kind]);
                break;
            }
        }
#endif
    }

    void flush() {
        int kind = requested;
        requested = -1;
        requestedOwn = false;
        if (!enabled || kind < 0 || kind >= KIND_COUNT) {
            return;
        }
#if defined(_WIN32)
        if (masterGain.load(std::memory_order_relaxed) <= 0.0001f) {
            return;
        }
        std::lock_guard<std::mutex> lock(stateMutex);
        if (!sounds[kind] || sounds[kind]->empty()) {
            return;
        }
        if (ensureWorkerLocked()) {
            closePending = false;
            triggerKind = kind;
            ++triggerSeq;
            SetEvent(wakeEvent);
        }
#else
        if (masterGain <= 0.0001f || samples[kind].empty()) {
            return;
        }
        play((Kind) kind);
#endif
    }

    void shutdown() {
#if defined(_WIN32)
        {
            std::lock_guard<std::mutex> lock(stateMutex);
            stopping = true;
            if (wakeEvent != nullptr) {
                SetEvent(wakeEvent);
            }
        }
        if (worker.joinable()) {
            worker.join();
        }
        if (wakeEvent != nullptr) {
            CloseHandle(wakeEvent);
            wakeEvent = nullptr;
        }
        if (doneEvent != nullptr) {
            CloseHandle(doneEvent);
            doneEvent = nullptr;
        }
        {
            std::lock_guard<std::mutex> lock(stateMutex);
            for (int kind = 0; kind < KIND_COUNT; kind++) {
                sounds[kind].reset();
                defaults[kind].reset();
            }
            closePending = false;
            warmPending = false;
            stopping = false;
        }
#else
        if (stream != nullptr) {
            SDL_DestroyAudioStream(stream);
            stream = nullptr;
        }
#endif
    }

    Kind forLabel(const std::string& label) {
        if (has(label, {"取消", "删除", "刪除", "关闭", "關閉", "清除", "清空", "移除", "退出", "结束", "結束",
                        "停止", "cancel", "delete", "close", "clear", "remove", "quit", "exit", "stop", "discard",
                        "leave"})) {
            return RELEASE;
        }
        if (has(label, {"添加", "新增", "保存", "儲存", "创建", "建立", "新建", "安装", "安裝", "导入", "匯入",
                        "发送", "傳送", "提交", "登录", "登入", "下载", "下載", "启动", "啟動", "add", "save",
                        "create", "install", "import", "send", "submit", "sign in", "login", "download", "launch",
                        "play", "apply"})) {
            return PULSE;
        }
        return PRESS;
    }
}
