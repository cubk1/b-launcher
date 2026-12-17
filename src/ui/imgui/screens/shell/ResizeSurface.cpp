#include "ui/imgui/screens/shell/ResizeSurface.h"
#include "ui/imgui/gfx/GfxBackend.h"
#include "ui/imgui/gl/UiGL.h"

#include <dwmapi.h>
#include <GL/gl.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace {
    constexpr DWORD DWMWA_TRANSITIONS_FORCEDISABLED_ = 3;

    void applyRoundedAlpha(void* bits, int stride, int width, int height, int radius) {
        auto* data = static_cast<uint32_t*>(bits);
        // Ensure the interior is fully opaque so UpdateLayeredWindow(ULW_ALPHA)
        // never bleeds the desktop through.
        for (int y = 0; y < height; y++) {
            uint32_t* row = data + (size_t) y * stride;
            for (int x = 0; x < width; x++) {
                row[x] |= 0xFF000000u;
            }
        }
        float halfW = (float) width * 0.5f;
        float halfH = (float) height * 0.5f;
        float r = std::min((float) radius, std::min(halfW, halfH));
        int side = std::min({(int) std::ceil(r) + 1, width, height});
        auto maskBox = [&](int x0, int y0) {
            for (int dy = 0; dy < side; dy++) {
                int y = y0 + dy;
                uint32_t* row = data + (size_t) y * stride;
                float qy = std::fabs((float) y + 0.5f - halfH) - halfH + r;
                for (int dx = 0; dx < side; dx++) {
                    int x = x0 + dx;
                    float qx = std::fabs((float) x + 0.5f - halfW) - halfW + r;
                    float dist = std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) +
                            std::min(std::max(qx, qy), 0.0f) - r;
                    float coverage = std::clamp(0.5f - dist, 0.0f, 1.0f);
                    uint32_t a = (uint32_t) std::lround(coverage * 255.0f);
                    if (a == 0u) {
                        row[x] = 0u;
                    } else if (a < 255u) {
                        uint32_t c = row[x];
                        uint32_t b = ((c & 0xFFu) * a + 127u) / 255u;
                        uint32_t g = (((c >> 8) & 0xFFu) * a + 127u) / 255u;
                        uint32_t red = (((c >> 16) & 0xFFu) * a + 127u) / 255u;
                        row[x] = (a << 24) | (red << 16) | (g << 8) | b;
                    }
                }
            }
        };
        maskBox(0, 0);
        maskBox(width - side, 0);
        maskBox(0, height - side);
        maskBox(width - side, height - side);
    }

    struct CurrentGl {
        HDC previousDc = wglGetCurrentDC();
        HGLRC previous = wglGetCurrentContext();
        bool changed;
        bool valid;

        CurrentGl(HDC dc, HGLRC context)
            : changed(previousDc != dc || previous != context),
              valid(context != nullptr && (!changed || wglMakeCurrent(dc, context))) {}

        ~CurrentGl() {
            if (changed) {
                wglMakeCurrent(previousDc, previous);
            }
        }
    };
}

ResizeSurface::ResizeSurface(UiGfx::Surface* surface)
    : surface(surface),
      deviceContext(surface != nullptr ? (HDC) surface->nativeGlDeviceContext() : nullptr),
      glContext(surface != nullptr ? (HGLRC) surface->nativeGlContext() : nullptr) {}

ResizeSurface::~ResizeSurface() {
    if (layer) {
        DestroyWindow(layer);
    }
    if (layerDc) {
        if (stockBitmap) {
            SelectObject(layerDc, stockBitmap);
        }
        if (bitmap) {
            DeleteObject(bitmap);
        }
        DeleteDC(layerDc);
    }
    if (isOpenGL()) {
        if (framebuffer || texture) {
            CurrentGl context(deviceContext, glContext);
            if (context.valid) {
                if (framebuffer) {
                    UiGL::DeleteFramebuffers(1, &framebuffer);
                }
                if (texture) {
                    glDeleteTextures(1, &texture);
                }
            }
        }
    } else if (surface != nullptr) {
        surface->releaseResizeCapture();
    }
}

bool ResizeSurface::preparing() const {
    return drawing;
}

bool ResizeSurface::captureFrame() {
    if (!drawing) {
        return false;
    }
    ready = true;
    return true;
}

bool ResizeSurface::hasLayer() const {
    return layer != nullptr;
}

bool ResizeSurface::layerVisible() const {
    return layer != nullptr && IsWindowVisible(layer) != FALSE;
}

bool ResizeSurface::hasStagedLayer() const {
    return staged;
}

void ResizeSurface::hideLayer() {
    if (layer != nullptr && IsWindowVisible(layer)) {
        ShowWindow(layer, SW_HIDE);
    }
    layerCurrent = false;
}

void ResizeSurface::prepare(int clientWidth, int clientHeight, const std::function<void()>& drawFrame, bool refresh) {
    if (drawing || !drawFrame || clientWidth <= 0 || clientHeight <= 0) {
        return;
    }
    if (!refresh && ready && width == clientWidth && height == clientHeight) {
        return;
    }
    if (!isOpenGL()) {
        if (surface == nullptr || !surface->supportsResizeCapture()) {
            return;
        }
        ready = false;
        staged = false;
        layerCurrent = false;
        if (!surface->beginResizeCapture(clientWidth, clientHeight)) {
            return;
        }
        textureWidth = std::max(textureWidth, (clientWidth + 255) / 256 * 256);
        textureHeight = std::max(textureHeight, (clientHeight + 255) / 256 * 256);
        width = clientWidth;
        height = clientHeight;
        drawing = true;
        try {
            drawFrame();
        } catch (...) {
            drawing = false;
            surface->endResizeCapture();
            throw;
        }
        drawing = false;
        surface->endResizeCapture();
        return;
    }
    if (!UiGL::loaded() || !UiGL::BlitFramebuffer || !UiGL::CheckFramebufferStatus) {
        return;
    }
    CurrentGl context(deviceContext, glContext);
    if (!context.valid) {
        return;
    }
    GLint limit = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &limit);
    if (clientWidth > limit || clientHeight > limit) {
        return;
    }
    GLint read = 0, draw = 0, previousTexture = 0, viewport[4];
    glGetIntegerv(UGL_READ_FRAMEBUFFER_BINDING, &read);
    glGetIntegerv(UGL_DRAW_FRAMEBUFFER_BINDING, &draw);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previousTexture);
    glGetIntegerv(GL_VIEWPORT, viewport);
    if (framebuffer == 0) {
        UiGL::GenFramebuffers(1, &framebuffer);
    }
    if (texture == 0) {
        glGenTextures(1, &texture);
    }
    if (framebuffer == 0 || texture == 0) {
        return;
    }
    glBindTexture(GL_TEXTURE_2D, texture);
    if (clientWidth > textureWidth || clientHeight > textureHeight) {
        int allocatedWidth = std::min(limit, (std::max(clientWidth, textureWidth) + 255) / 256 * 256);
        int allocatedHeight = std::min(limit, (std::max(clientHeight, textureHeight) + 255) / 256 * 256);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, allocatedWidth, allocatedHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        // A failed allocation may leave the old, smaller texture attached and
        // the FBO still complete. Check the storage size before rendering to it.
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &textureWidth);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &textureHeight);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
    glBindTexture(GL_TEXTURE_2D, previousTexture);
    UiGL::BindFramebuffer(UGL_FRAMEBUFFER, framebuffer);
    UiGL::FramebufferTexture2D(UGL_FRAMEBUFFER, UGL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    bool complete = textureWidth >= clientWidth && textureHeight >= clientHeight &&
            UiGL::CheckFramebufferStatus(UGL_FRAMEBUFFER) == UGL_FRAMEBUFFER_COMPLETE;
    auto restore = [&] {
        drawing = false;
        UiGL::BindFramebuffer(UGL_READ_FRAMEBUFFER, read);
        UiGL::BindFramebuffer(UGL_DRAW_FRAMEBUFFER, draw);
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    };
    ready = false;
    staged = false;
    layerCurrent = false;
    if (complete) {
        width = clientWidth;
        height = clientHeight;
        drawing = true;
        try {
            drawFrame();
        } catch (...) {
            restore();
            throw;
        }
    }
    restore();
}

bool ResizeSurface::stageLayer(int cornerRadius) {
    if (drawing || !ready || width <= 0 || height <= 0) {
        return false;
    }
    cornerRadius = std::max(0, cornerRadius);
    if (staged && stagedCornerRadius == cornerRadius) {
        return true;
    }
    const bool useGl = isOpenGL();
    const bool wantTopDown = !useGl;
    if (!layerDc) {
        layerDc = CreateCompatibleDC(nullptr);
        if (!layerDc) {
            return false;
        }
    }
    if (bitmapWidth < width || bitmapHeight < height || bitmapTopDown != wantTopDown) {
        int allocW = std::max(textureWidth, width);
        int allocH = std::max(textureHeight, height);
        BITMAPINFO info = {};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = allocW;
        info.bmiHeader.biHeight = wantTopDown ? -allocH : allocH;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        void* nextPixels = nullptr;
        HBITMAP nextBitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &nextPixels, nullptr, 0);
        if (!nextBitmap) {
            return false;
        }
        HGDIOBJ previous = SelectObject(layerDc, nextBitmap);
        if (!previous || previous == HGDI_ERROR) {
            DeleteObject(nextBitmap);
            return false;
        }
        if (bitmap) {
            DeleteObject(bitmap);
        } else {
            stockBitmap = previous;
        }
        bitmap = nextBitmap;
        pixels = nextPixels;
        bitmapWidth = allocW;
        bitmapHeight = allocH;
        bitmapTopDown = wantTopDown;
    }

    GdiFlush();
    if (useGl) {
        CurrentGl context(deviceContext, glContext);
        if (!context.valid) {
            return false;
        }
        // WGL and DWM can briefly disagree about a resized drawable's origin. A
        // layered window commits its image, position and size together, so the
        // opposite edge stays fixed. Read back only during interactive resizing.
        constexpr GLenum pixelPackBuffer = 0x88EB;
        constexpr GLenum pixelPackBufferBinding = 0x88ED;
        constexpr GLenum bgra = 0x80E1;
        GLint read = 0, buffer = 0, alignment = 0, rowLength = 0, skipRows = 0, skipPixels = 0;
        glGetIntegerv(UGL_READ_FRAMEBUFFER_BINDING, &read);
        glGetIntegerv(pixelPackBufferBinding, &buffer);
        glGetIntegerv(GL_PACK_ALIGNMENT, &alignment);
        glGetIntegerv(GL_PACK_ROW_LENGTH, &rowLength);
        glGetIntegerv(GL_PACK_SKIP_ROWS, &skipRows);
        glGetIntegerv(GL_PACK_SKIP_PIXELS, &skipPixels);
        UiGL::BindFramebuffer(UGL_READ_FRAMEBUFFER, framebuffer);
        UiGL::BindBuffer(pixelPackBuffer, 0);
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        glPixelStorei(GL_PACK_ROW_LENGTH, bitmapWidth);
        glPixelStorei(GL_PACK_SKIP_ROWS, 0);
        glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
        glReadPixels(0, 0, width, height, bgra, GL_UNSIGNED_BYTE, pixels);
        glPixelStorei(GL_PACK_ALIGNMENT, alignment);
        glPixelStorei(GL_PACK_ROW_LENGTH, rowLength);
        glPixelStorei(GL_PACK_SKIP_ROWS, skipRows);
        glPixelStorei(GL_PACK_SKIP_PIXELS, skipPixels);
        UiGL::BindBuffer(pixelPackBuffer, buffer);
        UiGL::BindFramebuffer(UGL_READ_FRAMEBUFFER, read);
    } else {
        bool topDown = true;
        if (surface == nullptr || !surface->readResizeCaptureBgra(pixels, bitmapWidth, width, height, topDown)) {
            return false;
        }
    }

    layerAlpha = cornerRadius > 0;
    if (layerAlpha) {
        applyRoundedAlpha(pixels, bitmapWidth, width, height, cornerRadius);
    }
    staged = true;
    stagedCornerRadius = cornerRadius;
    layerCurrent = false;
    return true;
}

bool ResizeSurface::commitLayer(HWND owner, const RECT& position, bool* revealed) {
    if (revealed != nullptr) {
        *revealed = false;
    }
    if (drawing || !ready || !staged || !IsWindowVisible(owner) ||
        width != position.right - position.left || height != position.bottom - position.top) {
        return false;
    }
    if (layerCurrent && EqualRect(&layerRect, &position)) {
        return false;
    }
    if (!layer) {
        // This window must have no CS_OWNDC, unlike the OpenGL host. It is owned
        // by the host and passes mouse input through without taking focus.
        layer = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                L"STATIC", L"", WS_POPUP, 0, 0, 0, 0, owner, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!layer) {
            return false;
        }
        BOOL disableTransitions = TRUE;
        DwmSetWindowAttribute(layer, DWMWA_TRANSITIONS_FORCEDISABLED_, &disableTransitions, sizeof(disableTransitions));
    }
    bool wasVisible = IsWindowVisible(layer) != FALSE;
    POINT destination = {position.left, position.top};
    POINT source = {0, bitmapTopDown ? 0 : bitmapHeight - height};
    SIZE size = {width, height};
    BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    BOOL updated = layerAlpha
            ? UpdateLayeredWindow(layer, nullptr, &destination, &size, layerDc, &source, 0, &blend, ULW_ALPHA)
            : UpdateLayeredWindow(layer, nullptr, &destination, &size, layerDc, &source, 0, nullptr, ULW_OPAQUE);
    if (!updated) {
        hideLayer();
        return false;
    }
    if (!wasVisible) {
        ShowWindow(layer, SW_SHOWNOACTIVATE);
        if (revealed != nullptr) {
            *revealed = true;
        }
    }
    layerRect = position;
    layerCurrent = true;
    return true;
}

void ResizeSurface::clearHost() {
    if (!isOpenGL()) {
        if (surface != nullptr) {
            surface->clearHostTransparent();
        }
        return;
    }
    CurrentGl context(deviceContext, glContext);
    if (!context.valid) {
        return;
    }
    GLint draw = 0;
    GLfloat clearColor[4] = {};
    GLboolean colorMask[4] = {};
    glGetIntegerv(UGL_DRAW_FRAMEBUFFER_BINDING, &draw);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, clearColor);
    glGetBooleanv(GL_COLOR_WRITEMASK, colorMask);
    GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    UiGL::BindFramebuffer(UGL_DRAW_FRAMEBUFFER, 0);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    UiGL::BindFramebuffer(UGL_DRAW_FRAMEBUFFER, draw);
    glClearColor(clearColor[0], clearColor[1], clearColor[2], clearColor[3]);
    glColorMask(colorMask[0], colorMask[1], colorMask[2], colorMask[3]);
    if (scissor) {
        glEnable(GL_SCISSOR_TEST);
    }

    using SwapInterval = BOOL(WINAPI*)(int);
    using GetSwapInterval = int(WINAPI*)();
    auto setInterval = reinterpret_cast<SwapInterval>(UiGL::extensionProc("wglSwapIntervalEXT"));
    auto getInterval = reinterpret_cast<GetSwapInterval>(UiGL::extensionProc("wglGetSwapIntervalEXT"));
    int interval = getInterval ? getInterval() : 0;
    if (setInterval && interval != 0) {
        setInterval(0);
    }
    SwapBuffers(deviceContext);
    glFinish();
    if (setInterval && interval != 0) {
        setInterval(interval);
    }
}

void ResizeSurface::finishHandoff() {
    if (!layerVisible()) {
        return;
    }
    if (isOpenGL()) {
        CurrentGl context(deviceContext, glContext);
        if (context.valid) {
            glFinish();
        }
    }
    DwmFlush();
    hideLayer();
}

bool ResizeSurface::present(int clientWidth, int clientHeight, bool keepLayer, const std::function<void()>& finish) {
    if (!ready || width != clientWidth || height != clientHeight) {
        return false;
    }
    if (keepLayer && layerCurrent) {
        return true;
    }
    if (!isOpenGL()) {
        ready = false;
        staged = false;
        return false;
    }
    CurrentGl context(deviceContext, glContext);
    if (!context.valid) {
        return false;
    }
    bool hadLayer = layerVisible();
    GLint read = 0, draw = 0;
    glGetIntegerv(UGL_READ_FRAMEBUFFER_BINDING, &read);
    glGetIntegerv(UGL_DRAW_FRAMEBUFFER_BINDING, &draw);
    GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, width, height);
    UiGL::BindFramebuffer(UGL_READ_FRAMEBUFFER, framebuffer);
    UiGL::BindFramebuffer(UGL_DRAW_FRAMEBUFFER, 0);
    UiGL::BlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    if (finish) {
        finish();
    }
    UiGL::BindFramebuffer(UGL_READ_FRAMEBUFFER, read);
    UiGL::BindFramebuffer(UGL_DRAW_FRAMEBUFFER, draw);
    if (scissor) {
        glEnable(GL_SCISSOR_TEST);
    }
    // Commit the resized OpenGL host frame to DWM while the temporary layer
    // still covers it, then remove the layer once the host is visible in DWM.
    using SwapInterval = BOOL(WINAPI*)(int);
    using GetSwapInterval = int(WINAPI*)();
    auto setInterval = reinterpret_cast<SwapInterval>(UiGL::extensionProc("wglSwapIntervalEXT"));
    auto getInterval = reinterpret_cast<GetSwapInterval>(UiGL::extensionProc("wglGetSwapIntervalEXT"));
    int interval = hadLayer && getInterval ? getInterval() : 0;
    if (setInterval && interval != 0) {
        setInterval(0);
    }
    SwapBuffers(deviceContext);
    if (hadLayer) {
        glFinish();
        DwmFlush();
        hideLayer();
    }
    if (setInterval && interval != 0) {
        setInterval(interval);
    }
    ready = false;
    staged = false;
    return true;
}
