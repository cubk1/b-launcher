#pragma once

#include "ui/imgui/gfx/GfxSelection.h"
#include "ui/imgui/gl/ShaderUtil.h"

#include "imgui.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace UiGfx {

    enum class WrapMode {
        Clamp = 0,
        Repeat = 1,
    };

    enum class FilterMode {
        Linear = 0,
        LinearMipmap = 1,
    };

    struct TextureDesc {
        int width = 0;
        int height = 0;
        WrapMode wrap = WrapMode::Clamp;
        FilterMode filter = FilterMode::Linear;
        bool generateMipmaps = false;
    };

    struct MipLevel {
        const unsigned char* rgba = nullptr;
        int width = 0;
        int height = 0;
    };

    struct FrameClear {
        float r = 0.0f;
        float g = 0.0f;
        float b = 0.0f;
        float a = 1.0f;
    };

    struct SurfaceCreateInfo {
        void* nativeWindow = nullptr;   // HWND on Win32, SDL_Window* on Linux/macOS
        void* shareSurface = nullptr;   // Optional primary Surface* (for LogWindow resource sharing)
        int width = 1;
        int height = 1;
        bool transparent = false;
        bool vsync = true;
    };

    class Surface {
    public:
        virtual ~Surface() = default;

        virtual void resize(int width, int height) = 0;
        virtual void setVsync(bool enabled) = 0;
        virtual bool supportsAlphaComposition() const = 0;
        virtual bool nativeAlphaComposition() const {
            return false;
        }

        virtual bool initImGui() = 0;
        virtual void newImGuiFrame() = 0;
        virtual void shutdownImGui() = 0;

        virtual void makeCurrent() {}
        virtual bool renderFrame(const FrameClear& clear, ImDrawData* drawData, int cornerRadiusPx = 0) = 0;
        virtual bool cutCorners(int width, int height, float radius) {
            (void) width;
            (void) height;
            (void) radius;
            return false;
        }
        virtual void present() = 0;

        // Offscreen resize capture hooks used by Windows BorderlessWindow ResizeSurface
        // so interactive resizing commits image, window rect and shadow atomically.
        virtual bool supportsResizeCapture() const {
            return false;
        }
        virtual bool beginResizeCapture(int width, int height) {
            (void) width;
            (void) height;
            return false;
        }
        virtual bool readResizeCaptureBgra(void* dstBgra, int dstStridePixels, int width, int height,
                                           bool& outTopDown) {
            (void) dstBgra;
            (void) dstStridePixels;
            (void) width;
            (void) height;
            outTopDown = true;
            return false;
        }
        virtual void endResizeCapture() {}
        virtual void releaseResizeCapture() {}
        virtual void clearHostTransparent() {}
        virtual void presentImmediateSync() {
            present();
        }
        virtual void trimMemory() {}

        // OpenGL-only escape hatches used solely by BorderlessWindow's WGL ResizeSurface / Win10 alpha check.
        virtual void* nativeGlDeviceContext() const {
            return nullptr;
        }
        virtual void* nativeGlContext() const {
            return nullptr;
        }
    };

    class Device {
    public:
        virtual ~Device() = default;

        virtual BackendId id() const = 0;
        virtual bool supportsCustomShaders() const = 0;
        virtual bool supportsSubpixelText() const = 0;
        virtual bool subpixelNeedsResetState() const {
            return false;
        }
        virtual bool prefersNoRedirectionBitmap() const {
            return false;
        }
        virtual bool paintBroken() const = 0;

        virtual std::unique_ptr<Surface> createSurface(const SurfaceCreateInfo& info) = 0;

        virtual uint32_t createTexture(const TextureDesc& desc, const unsigned char* rgba) = 0;
        virtual uint32_t createTextureMipChain(const MipLevel* levels, size_t count, WrapMode wrap) = 0;
        virtual void destroyTexture(uint32_t handle) = 0;
        virtual ImTextureRef imTextureRef(uint32_t handle) const = 0;

        virtual void executePrims(const ShaderUtil::Header& header, const ShaderUtil::Prim* prims, const float* extra,
                                  const ImVec4& clipRect) = 0;
        virtual void beginSubpixelText(const float rgb[3]) = 0;
        virtual void endSubpixelText() = 0;

        virtual void invalidateCapture() = 0;
        virtual void shutdownShaders() = 0;
        virtual void shutdown() = 0;
    };

    BackendId runningBackend();
    bool boot(BackendId requested, const std::filesystem::path& sentinelFile,
              const std::function<bool()>& createMainWindow);
    void markFramePresented();
    bool sentinelArmed();
    std::optional<BackendId> takeCrashRecovery();
    std::optional<BackendId> takeFallbackFromRequested();
    void shutdown();

    Device* device();

    // Backend factory hooks (implemented per platform)
    std::unique_ptr<Device> createOpenGLDevice();
#if defined(_WIN32)
    std::unique_ptr<Device> createD3D11Device(bool warp);
#endif
#if defined(__APPLE__)
    std::unique_ptr<Device> createMetalDevice();
#endif
#if !defined(__APPLE__)
    std::unique_ptr<Device> createVulkanDevice();
#endif

} // namespace UiGfx
