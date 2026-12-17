#include "ui/imgui/gfx/gl/OpenGLBackend.h"

#include "ui/imgui/gl/ShaderUtilInternal.h"
#include "ui/imgui/gl/UiGL.h"

#include "imgui_impl_opengl3.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <GL/gl.h>
#include "imgui_impl_win32.h"
#else
#include <SDL3/SDL.h>
#include "imgui_impl_sdl3.h"
#endif

#include <algorithm>
#include <cstring>

namespace UiGfx {

    namespace {

        class OpenGLSurface final : public Surface {
        public:
#if defined(_WIN32)
            HWND hwnd = nullptr;
            HDC dc = nullptr;
            HGLRC ctx = nullptr;
#else
            SDL_Window* window = nullptr;
            SDL_GLContext ctx = nullptr;
#endif
            int width = 1;
            int height = 1;
            bool imguiReady = false;

            ~OpenGLSurface() override {
                destroy();
            }

            bool init(const SurfaceCreateInfo& info) {
                width = std::max(1, info.width);
                height = std::max(1, info.height);
#if defined(_WIN32)
                hwnd = (HWND) info.nativeWindow;
                if (hwnd == nullptr) {
                    return false;
                }
                HDC prevDc = wglGetCurrentDC();
                HGLRC prevCtx = wglGetCurrentContext();
                dc = GetDC(hwnd);
                if (dc == nullptr) {
                    return false;
                }
                PIXELFORMATDESCRIPTOR pfd = {};
                pfd.nSize = sizeof(pfd);
                pfd.nVersion = 1;
                pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
                pfd.iPixelType = PFD_TYPE_RGBA;
                pfd.cColorBits = 32;
                pfd.cAlphaBits = 8;
                int format = ChoosePixelFormat(dc, &pfd);
                if (format == 0 || !SetPixelFormat(dc, format, &pfd)) {
                    ReleaseDC(hwnd, dc);
                    dc = nullptr;
                    return false;
                }
                ctx = wglCreateContext(dc);
                if (ctx == nullptr) {
                    ReleaseDC(hwnd, dc);
                    dc = nullptr;
                    return false;
                }
                if (info.shareSurface != nullptr) {
                    auto* share = static_cast<OpenGLSurface*>(info.shareSurface);
                    if (share->ctx != nullptr && !wglShareLists(share->ctx, ctx)) {
                        destroy();
                        if (wglGetCurrentDC() != prevDc || wglGetCurrentContext() != prevCtx) {
                            wglMakeCurrent(prevDc, prevCtx);
                        }
                        return false;
                    }
                }
                if (!wglMakeCurrent(dc, ctx)) {
                    destroy();
                    if (wglGetCurrentDC() != prevDc || wglGetCurrentContext() != prevCtx) {
                        wglMakeCurrent(prevDc, prevCtx);
                    }
                    return false;
                }
                UiGL::load();
                setVsync(info.vsync);
                return true;
#else
                window = (SDL_Window*) info.nativeWindow;
                if (window == nullptr) {
                    return false;
                }
                ctx = SDL_GL_CreateContext(window);
                if (ctx == nullptr) {
                    return false;
                }
                SDL_GL_MakeCurrent(window, ctx);
                UiGL::load();
                setVsync(info.vsync);
                return true;
#endif
            }

            void destroy() {
                if (imguiReady) {
                    shutdownImGui();
                }
#if defined(_WIN32)
                if (ctx != nullptr) {
                    HDC prevDc = wglGetCurrentDC();
                    HGLRC prevCtx = wglGetCurrentContext();
                    bool switched = false;
                    if (prevCtx != ctx && dc != nullptr && wglMakeCurrent(dc, ctx)) {
                        switched = true;
                    }
                    ShaderUtil::releaseContext(ctx);
                    if (switched) {
                        wglMakeCurrent(prevDc, prevCtx);
                    } else if (prevCtx == ctx) {
                        wglMakeCurrent(nullptr, nullptr);
                    }
                    wglDeleteContext(ctx);
                    ctx = nullptr;
                }
                if (dc != nullptr && hwnd != nullptr) {
                    ReleaseDC(hwnd, dc);
                }
                dc = nullptr;
                hwnd = nullptr;
#else
                if (ctx != nullptr) {
                    if (window != nullptr) {
                        SDL_GL_MakeCurrent(window, ctx);
                    }
                    ShaderUtil::releaseContext(ctx);
                    SDL_GL_DestroyContext(ctx);
                    ctx = nullptr;
                }
                window = nullptr;
#endif
            }

            void resize(int w, int h) override {
                width = std::max(1, w);
                height = std::max(1, h);
            }

            void setVsync(bool enabled) override {
#if defined(_WIN32)
                using SwapInterval = BOOL(WINAPI*)(int);
                if (auto swapInterval = reinterpret_cast<SwapInterval>(UiGL::extensionProc("wglSwapIntervalEXT"))) {
                    swapInterval(enabled ? 1 : 0);
                }
#else
                SDL_GL_SetSwapInterval(enabled ? 1 : 0);
#endif
            }

            bool supportsAlphaComposition() const override {
#if defined(_WIN32)
                int index = dc != nullptr ? GetPixelFormat(dc) : 0;
                PIXELFORMATDESCRIPTOR format = {};
                return index != 0 && DescribePixelFormat(dc, index, sizeof(format), &format) != 0 &&
                        format.cAlphaBits >= 8 && (format.dwFlags & PFD_SUPPORT_COMPOSITION) != 0;
#else
                return true;
#endif
            }

            bool initImGui() override {
                makeCurrent();
#if defined(_WIN32)
                ImGui_ImplWin32_InitForOpenGL(hwnd);
                ImGui_ImplOpenGL3_Init("#version 130");
#else
                ImGui_ImplSDL3_InitForOpenGL(window, ctx);
                ImGui_ImplOpenGL3_Init(nullptr);
#endif
                imguiReady = true;
                return true;
            }

            void newImGuiFrame() override {
                ImGui_ImplOpenGL3_NewFrame();
#if defined(_WIN32)
                ImGui_ImplWin32_NewFrame();
#else
                ImGui_ImplSDL3_NewFrame();
#endif
            }

            void shutdownImGui() override {
                if (!imguiReady) {
                    return;
                }
                makeCurrent();
                ImGui_ImplOpenGL3_Shutdown();
#if defined(_WIN32)
                ImGui_ImplWin32_Shutdown();
#else
                ImGui_ImplSDL3_Shutdown();
#endif
                imguiReady = false;
            }

            void makeCurrent() override {
#if defined(_WIN32)
                if (dc != nullptr && ctx != nullptr &&
                    (wglGetCurrentDC() != dc || wglGetCurrentContext() != ctx)) {
                    wglMakeCurrent(dc, ctx);
                }
#else
                if (window != nullptr && ctx != nullptr &&
                    (SDL_GL_GetCurrentWindow() != window || SDL_GL_GetCurrentContext() != ctx)) {
                    SDL_GL_MakeCurrent(window, ctx);
                }
#endif
            }

            bool renderFrame(const FrameClear& clear, ImDrawData* drawData, int /*cornerRadiusPx*/) override {
                if (width <= 0 || height <= 0) {
                    return false;
                }
#if defined(_WIN32)
                glViewport(0, 0, width, height);
                glClearColor(clear.r, clear.g, clear.b, clear.a);
                glClear(GL_COLOR_BUFFER_BIT);
#else
                UiGL::Viewport(0, 0, width, height);
                UiGL::ClearColor(clear.r, clear.g, clear.b, clear.a);
                UiGL::Clear(UGL_COLOR_BUFFER_BIT);
#endif
                if (drawData != nullptr) {
                    ImGui_ImplOpenGL3_RenderDrawData(drawData);
                }
                return true;
            }

            bool cutCorners(int w, int h, float radius) override {
                return ShaderUtil::detail::cutCornersOpenGL(w, h, radius);
            }

            void present() override {
#if defined(_WIN32)
                if (dc != nullptr) {
                    SwapBuffers(dc);
                }
#else
                if (window != nullptr) {
                    SDL_GL_SwapWindow(window);
                }
#endif
            }

            void trimMemory() override {
                makeCurrent();
                ShaderUtil::detail::releaseBlurResources();
            }

            void* nativeGlDeviceContext() const override {
#if defined(_WIN32)
                return dc;
#else
                return nullptr;
#endif
            }

            void* nativeGlContext() const override {
                return ctx;
            }
        };

        class OpenGLDevice final : public Device {
        public:
            BackendId id() const override {
                return BackendId::OpenGL;
            }

            bool supportsCustomShaders() const override {
                return true;
            }

            bool supportsSubpixelText() const override {
                return UiGL::BlendColor != nullptr;
            }

            bool paintBroken() const override {
                return ShaderUtil::detail::paintBrokenOpenGL();
            }

            std::unique_ptr<Surface> createSurface(const SurfaceCreateInfo& info) override {
                auto surface = std::make_unique<OpenGLSurface>();
                if (!surface->init(info)) {
                    return nullptr;
                }
                return surface;
            }

            uint32_t createTexture(const TextureDesc& desc, const unsigned char* rgba) override {
                if (rgba == nullptr || desc.width <= 0 || desc.height <= 0) {
                    return 0;
                }
                if (!UiGL::loaded() && !UiGL::load()) {
                    return 0;
                }
                GLuint id = 0;
                UiGL::GenTextures(1, &id);
                if (id == 0) {
                    return 0;
                }
                UiGL::ActiveTexture(UGL_TEXTURE0);
                UiGL::BindTexture(UGL_TEXTURE_2D, id);
                GLint minFilter =
                        desc.filter == FilterMode::LinearMipmap ? UGL_LINEAR_MIPMAP_LINEAR : UGL_LINEAR;
                GLint wrap = desc.wrap == WrapMode::Repeat ? UGL_REPEAT : UGL_CLAMP_TO_EDGE;
                UiGL::TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_MIN_FILTER, minFilter);
                UiGL::TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_MAG_FILTER, UGL_LINEAR);
                UiGL::TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_WRAP_S, wrap);
                UiGL::TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_WRAP_T, wrap);
                UiGL::PixelStorei(UGL_UNPACK_ROW_LENGTH, 0);
                UiGL::PixelStorei(UGL_UNPACK_ALIGNMENT, 4);
                UiGL::TexImage2D(UGL_TEXTURE_2D, 0, UGL_RGBA8, desc.width, desc.height, 0, UGL_RGBA,
                                 UGL_UNSIGNED_BYTE, rgba);
                if (desc.generateMipmaps && UiGL::GenerateMipmap != nullptr) {
                    UiGL::GenerateMipmap(UGL_TEXTURE_2D);
                }
                UiGL::BindTexture(UGL_TEXTURE_2D, 0);
                return id;
            }

            uint32_t createTextureMipChain(const MipLevel* levels, size_t count, WrapMode wrapMode) override {
                if (levels == nullptr || count == 0 || levels[0].rgba == nullptr || levels[0].width <= 0 ||
                    levels[0].height <= 0) {
                    return 0;
                }
                if (!UiGL::loaded() && !UiGL::load()) {
                    return 0;
                }
                GLuint id = 0;
                UiGL::GenTextures(1, &id);
                if (id == 0) {
                    return 0;
                }
                UiGL::ActiveTexture(UGL_TEXTURE0);
                UiGL::BindTexture(UGL_TEXTURE_2D, id);
                GLint wrap = wrapMode == WrapMode::Repeat ? UGL_REPEAT : UGL_CLAMP_TO_EDGE;
                UiGL::TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_MIN_FILTER,
                                    count > 1 ? UGL_LINEAR_MIPMAP_LINEAR : UGL_LINEAR);
                UiGL::TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_MAG_FILTER, UGL_LINEAR);
                UiGL::TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_WRAP_S, wrap);
                UiGL::TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_WRAP_T, wrap);
                UiGL::TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_BASE_LEVEL, 0);
                UiGL::TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_MAX_LEVEL, (GLint) count - 1);
                UiGL::PixelStorei(UGL_UNPACK_ROW_LENGTH, 0);
                UiGL::PixelStorei(UGL_UNPACK_ALIGNMENT, 4);
                for (size_t i = 0; i < count; i++) {
                    UiGL::TexImage2D(UGL_TEXTURE_2D, (GLint) i, UGL_RGBA8, levels[i].width, levels[i].height, 0,
                                     UGL_RGBA, UGL_UNSIGNED_BYTE, levels[i].rgba);
                }
                UiGL::BindTexture(UGL_TEXTURE_2D, 0);
                return id;
            }

            void destroyTexture(uint32_t handle) override {
                if (handle != 0 && UiGL::DeleteTextures != nullptr) {
                    GLuint id = handle;
                    UiGL::DeleteTextures(1, &id);
                }
            }

            ImTextureRef imTextureRef(uint32_t handle) const override {
                return ImTextureRef((ImTextureID) (intptr_t) handle);
            }

            void executePrims(const ShaderUtil::Header& header, const ShaderUtil::Prim* prims, const float* extra,
                              const ImVec4& clipRect) override {
                ShaderUtil::detail::executeOpenGL(header, prims, extra, clipRect);
            }

            void beginSubpixelText(const float rgb[3]) override {
                if (UiGL::BlendColor != nullptr && UiGL::BlendFuncSeparate != nullptr) {
                    UiGL::BlendColor(rgb[0], rgb[1], rgb[2], 1.0f);
                    UiGL::BlendFuncSeparate(UGL_CONSTANT_COLOR, UGL_ONE_MINUS_SRC_COLOR, UGL_ONE,
                                            UGL_ONE_MINUS_SRC_ALPHA);
                }
            }

            void endSubpixelText() override {
                if (UiGL::BlendFuncSeparate != nullptr) {
                    UiGL::BlendFuncSeparate(UGL_SRC_ALPHA, UGL_ONE_MINUS_SRC_ALPHA, UGL_ONE,
                                            UGL_ONE_MINUS_SRC_ALPHA);
                }
            }

            void invalidateCapture() override {
                ShaderUtil::detail::resetBlurCapture();
            }

            void shutdownShaders() override {
                ShaderUtil::detail::shutdownOpenGL();
            }

            void shutdown() override {
                ShaderUtil::detail::shutdownOpenGL();
            }
        };

    } // namespace

    std::unique_ptr<Device> createOpenGLDevice() {
        return std::make_unique<OpenGLDevice>();
    }

} // namespace UiGfx
