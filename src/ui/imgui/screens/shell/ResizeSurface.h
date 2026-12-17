#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <functional>

namespace UiGfx {
    class Surface;
}

// Owns the temporary GPU/GDI resources used during a resize. The host surface
// (and, on OpenGL, its DC and WGL context) are borrowed and must outlive this object.
class ResizeSurface {
public:
    explicit ResizeSurface(UiGfx::Surface* surface);
    ~ResizeSurface();
    ResizeSurface(const ResizeSurface&) = delete;
    ResizeSurface& operator=(const ResizeSurface&) = delete;

    void prepare(int clientWidth, int clientHeight, const std::function<void()>& drawFrame, bool refresh);
    bool preparing() const;
    bool captureFrame();
    bool hasLayer() const;
    bool layerVisible() const;
    bool hasStagedLayer() const;
    bool stageLayer(int cornerRadius);
    // Returns true only when a new image/position was submitted.
    bool commitLayer(HWND owner, const RECT& position, bool* revealed = nullptr);
    void clearHost();
    void finishHandoff();
    void hideLayer();
    bool present(int clientWidth, int clientHeight, bool keepLayer, const std::function<void()>& finish);

private:
    bool isOpenGL() const {
        return deviceContext != nullptr && glContext != nullptr;
    }

    UiGfx::Surface* surface = nullptr;
    HDC deviceContext = nullptr;
    HGLRC glContext = nullptr;

    unsigned int framebuffer = 0;
    unsigned int texture = 0;
    int width = 0;
    int height = 0;
    int textureWidth = 0;
    int textureHeight = 0;
    bool drawing = false;
    bool ready = false;

    HWND layer = nullptr;
    HDC layerDc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ stockBitmap = nullptr;
    void* pixels = nullptr;
    int bitmapWidth = 0;
    int bitmapHeight = 0;
    bool bitmapTopDown = false;
    int stagedCornerRadius = -1;
    bool staged = false;
    bool layerAlpha = false;
    RECT layerRect = {};
    bool layerCurrent = false;
};
