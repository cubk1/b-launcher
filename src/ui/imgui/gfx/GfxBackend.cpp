#include "ui/imgui/gfx/GfxBackend.h"

namespace UiGfx {

    namespace {
        constexpr int SAFE_FRAMES = 30;

        std::unique_ptr<Device> activeDevice;
        BackendId latchedRunning = BackendId::Auto;
        std::filesystem::path activeSentinelPath;
        bool sentinelActive = false;
        int safeFrameCount = 0;
        std::optional<BackendId> crashedPrev;
        std::optional<BackendId> requestedExplicitFallback;

        std::unique_ptr<Device> makeDevice(BackendId id) {
            switch (id) {
                case BackendId::OpenGL: return createOpenGLDevice();
#if defined(_WIN32) && defined(BLB_HAS_D3D11)
                case BackendId::Direct3D11: return createD3D11Device(false);
                case BackendId::Warp: return createD3D11Device(true);
#endif
#if defined(__APPLE__) && defined(BLB_HAS_METAL)
                case BackendId::Metal: return createMetalDevice();
#endif
#if !defined(__APPLE__) && defined(BLB_HAS_VULKAN)
                case BackendId::Vulkan: return createVulkanDevice();
#endif
                default: return nullptr;
            }
        }
    } // namespace

    BackendId runningBackend() {
        return latchedRunning;
    }

    bool boot(BackendId requested, const std::filesystem::path& sentinelFile,
              const std::function<bool()>& createMainWindow) {
        HostPlatform platform = currentHostPlatform();
        activeSentinelPath = sentinelFile;
        crashedPrev = !sentinelFile.empty() ? readSentinel(sentinelFile) : std::nullopt;
        if (crashedPrev.has_value()) {
            clearSentinel(sentinelFile);
        }
        requestedExplicitFallback.reset();

        std::vector<BackendId> chain = fallbackChain(requested, platform, crashedPrev);
        for (BackendId candidate : chain) {
            sentinelActive = !sentinelFile.empty() && armSentinel(sentinelFile, candidate);
            safeFrameCount = 0;

            activeDevice = makeDevice(candidate);
            if (!activeDevice) {
                continue;
            }
            latchedRunning = candidate;
            if (createMainWindow()) {
                if (requested != BackendId::Auto && requested != candidate) {
                    requestedExplicitFallback = requested;
                }
                return true;
            }
            activeDevice->shutdown();
            activeDevice.reset();
            latchedRunning = BackendId::Auto;
        }

        if (!sentinelFile.empty()) {
            clearSentinel(sentinelFile);
        }
        sentinelActive = false;
        return false;
    }

    void markFramePresented() {
        if (!sentinelActive) {
            return;
        }
        safeFrameCount++;
        if (safeFrameCount >= SAFE_FRAMES) {
            clearSentinel(activeSentinelPath);
            sentinelActive = false;
        }
    }

    bool sentinelArmed() {
        return sentinelActive;
    }

    std::optional<BackendId> takeCrashRecovery() {
        std::optional<BackendId> out = crashedPrev;
        crashedPrev.reset();
        return out;
    }

    std::optional<BackendId> takeFallbackFromRequested() {
        std::optional<BackendId> out = requestedExplicitFallback;
        requestedExplicitFallback.reset();
        return out;
    }

    void shutdown() {
        if (sentinelActive) {
            clearSentinel(activeSentinelPath);
            sentinelActive = false;
        }
        if (activeDevice) {
            activeDevice->shutdown();
            activeDevice.reset();
        }
        latchedRunning = BackendId::Auto;
    }

    Device* device() {
        return activeDevice.get();
    }

} // namespace UiGfx
