#include "ui/imgui/screens/shell/BorderlessWindow.h"
#include "ui/imgui/screens/shell/ResizeSurface.h"
#include "ui/imgui/screens/shell/WindowShadow.h"
#include "ui/imgui/gfx/GfxBackend.h"
#include "ui/imgui/gl/ShaderUtil.h"
#include "ui/imgui/panel/UiIme.h"

#include "imgui.h"

#include <dwmapi.h>
#include <imm.h>

#include <algorithm>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {
    constexpr DWORD WS_EX_NOREDIRECTIONBITMAP_ = 0x00200000L;
    constexpr UINT WM_DWMCOMPOSITIONCHANGED_ = 0x031E;
    constexpr UINT WM_DWMCOLORIZATIONCOLORCHANGED_ = 0x0320;
    constexpr DWORD DWMWA_CLOAK_ = 13;
    constexpr DWORD DWMWA_USE_IMMERSIVE_DARK_MODE_ = 20;
    constexpr DWORD DWMWA_WINDOW_CORNER_PREFERENCE_ = 33;
    constexpr DWORD DWMWA_BORDER_COLOR_ = 34;
    constexpr DWORD DWMWA_CAPTION_COLOR_ = 35;
    constexpr int DWMWCP_DONOTROUND_ = 1;
    constexpr int DWMWCP_ROUND_ = 2;
    constexpr int DWMWCP_ROUNDSMALL_ = 3;
    constexpr COLORREF DWMWA_COLOR_NONE_ = 0xFFFFFFFE;
    const wchar_t* const CLASS_NAME = L"b-launcher.window";

    struct WindowClass {
        HICON icon = nullptr;
        HICON smallIcon = nullptr;
        bool registered = false;

        void releaseIcons() {
            if (icon) DestroyIcon(icon);
            if (smallIcon) DestroyIcon(smallIcon);
            icon = smallIcon = nullptr;
        }

        bool ensure(WNDPROC procedure) {
            if (registered) {
                return true;
            }
            WNDCLASSEXW wc = {};
            wc.cbSize = sizeof(wc);
            wc.style = CS_OWNDC;
            wc.lpfnWndProc = procedure;
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
            icon = (HICON) LoadImageW(wc.hInstance, MAKEINTRESOURCEW(1), IMAGE_ICON,
                    GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0);
            smallIcon = (HICON) LoadImageW(wc.hInstance, MAKEINTRESOURCEW(1), IMAGE_ICON,
                    GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
            wc.hIcon = icon;
            wc.hIconSm = smallIcon;
            wc.lpszClassName = CLASS_NAME;
            registered = RegisterClassExW(&wc) != 0;
            if (!registered) {
                releaseIcons();
            }
            return registered;
        }

        ~WindowClass() {
            // Keep the class and its correctly sized icons for later windows.
            // Icons must outlive every window still using this class.
            if (!registered || UnregisterClassW(CLASS_NAME, GetModuleHandleW(nullptr))) {
                releaseIcons();
            }
        }
    };

    // Surface operations can dispatch window messages too. Keep nested sizing
    // notifications from drawing again or deleting a surface still in use.
    struct ModalFrameGuard {
        bool& active;
        bool previous;
        explicit ModalFrameGuard(bool& active, bool next = true) : active(active), previous(active) { active = next; }
        ~ModalFrameGuard() { active = previous; }
    };

    bool covers(const RECT& outer, const RECT& inner) {
        return outer.left <= inner.left && outer.top <= inner.top && outer.right >= inner.right &&
                outer.bottom >= inner.bottom;
    }

    int queryWindowDpi(HWND hwnd, HDC dc) {
        using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
        static const GetDpiForWindowFn getDpiForWindow = []() -> GetDpiForWindowFn {
            HMODULE user32 = GetModuleHandleW(L"user32.dll");
            return user32 != nullptr ? (GetDpiForWindowFn) GetProcAddress(user32, "GetDpiForWindow") : nullptr;
        }();
        if (getDpiForWindow != nullptr && hwnd != nullptr) {
            UINT value = getDpiForWindow(hwnd);
            if (value > 0) {
                return (int) value;
            }
        }
        int value = dc != nullptr ? GetDeviceCaps(dc, LOGPIXELSX) : 96;
        return value > 0 ? value : 96;
    }
}

BorderlessWindow::BorderlessWindow() = default;
BorderlessWindow::~BorderlessWindow() {
    destroy();
}

bool BorderlessWindow::create(const std::wstring& title, int clientWidth, int clientHeight, BorderlessWindow* share) {
    if (hwnd != nullptr) {
        return false;
    }
    UiGfx::Device* dev = UiGfx::device();
    if (dev == nullptr) {
        return false;
    }
    static WindowClass windowClass;
    if (!windowClass.ensure(windowProc)) {
        return false;
    }

    POINT cursor;
    GetCursorPos(&cursor);
    MONITORINFO monitor = {sizeof(monitor)};
    GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY), &monitor);
    RECT area = monitor.rcWork;
    SIZE extra = frameSize();
    if (resizable) {
        clientWidth = std::min(clientWidth, (int) (area.right - area.left - extra.cx));
        clientHeight = std::min(clientHeight, (int) (area.bottom - area.top - extra.cy));
    }
    int outerWidth = clientWidth + (int) extra.cx;
    int outerHeight = clientHeight + (int) extra.cy;
    int x = area.left + (area.right - area.left - outerWidth) / 2;
    int y = area.top + (area.bottom - area.top - outerHeight) / 2;

    width = clientWidth;
    height = clientHeight;
    minWidth = clientWidth;
    minHeight = clientHeight;
    DWORD exStyle = WS_EX_APPWINDOW;
    if (!framed && dev->prefersNoRedirectionBitmap()) {
        exStyle |= WS_EX_NOREDIRECTIONBITMAP_;
    }
    hwnd = CreateWindowExW(exStyle, CLASS_NAME, title.c_str(), style(), x, y, outerWidth, outerHeight, nullptr,
                           nullptr, GetModuleHandleW(nullptr), this);
    if (hwnd == nullptr) {
        return false;
    }
    currentDpi = queryWindowDpi(hwnd, nullptr);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
    if (bigIcon != nullptr || smallIcon != nullptr) {
        setIcons(bigIcon, smallIcon);
    }
    UiGfx::SurfaceCreateInfo info;
    info.nativeWindow = hwnd;
    info.shareSurface = share != nullptr ? share->surface.get() : nullptr;
    info.width = width;
    info.height = height;
    info.transparent = !framed;
    info.vsync = true;
    surface = dev->createSurface(info);
    if (!surface) {
        destroy();
        return false;
    }
    deviceContext = (HDC) surface->nativeGlDeviceContext();
    glContext = (HGLRC) surface->nativeGlContext();
    // The corner fallback depends on whether the surface supports alpha composition.
    applyFrame();
    surfaceDirty = true;
    return true;
}

void BorderlessWindow::resize(int clientWidth, int clientHeight) {
    if (hwnd == nullptr || (clientWidth == width && clientHeight == height)) {
        return;
    }
    RECT rect;
    GetWindowRect(hwnd, &rect);
    SIZE extra = frameSize();
    int outerWidth = clientWidth + (int) extra.cx;
    int outerHeight = clientHeight + (int) extra.cy;
    int x = (rect.left + rect.right) / 2 - outerWidth / 2;
    int y = (rect.top + rect.bottom) / 2 - outerHeight / 2;
    MONITORINFO monitor = {sizeof(monitor)};
    if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) {
        RECT area = monitor.rcWork;
        x = std::max((int) area.left, std::min(x, (int) area.right - outerWidth));
        y = std::max((int) area.top, std::min(y, (int) area.bottom - outerHeight));
    }
    width = clientWidth;
    height = clientHeight;
    SetWindowPos(hwnd, nullptr, x, y, outerWidth, outerHeight, SWP_NOZORDER | SWP_NOACTIVATE);
    applyRegion();
    surfaceDirty = true;
}

void BorderlessWindow::place(int x, int y, int clientWidth, int clientHeight) {
    if (hwnd == nullptr) {
        return;
    }
    SIZE extra = frameSize();
    width = clientWidth;
    height = clientHeight;
    SetWindowPos(hwnd, nullptr, x, y, clientWidth + (int) extra.cx, clientHeight + (int) extra.cy,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    applyRegion();
    surfaceDirty = true;
}

void BorderlessWindow::setFramed(bool on) {
    bool changed = framed != on;
    framed = on;
    if (hwnd == nullptr) {
        return;
    }
    LONG_PTR current = GetWindowLongPtrW(hwnd, GWL_STYLE);
    SetWindowLongPtrW(hwnd, GWL_STYLE, (LONG_PTR) style() | (current & WS_VISIBLE));
    if (changed && on) {
        MARGINS margins = {0, 0, 0, 0};
        DwmExtendFrameIntoClientArea(hwnd, &margins);
        if (regionCorners) {
            regionCorners = false;
            SetWindowRgn(hwnd, nullptr, TRUE);
        }
        if (alphaCorners) {
            alphaCorners = false;
            composeAlpha(false);
        }
    }
    if (changed) {
        applyFrame();
        surfaceDirty = true;
    }
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void BorderlessWindow::cloak(bool on) {
    if (hwnd != nullptr) {
        BOOL value = on ? TRUE : FALSE;
        DwmSetWindowAttribute(hwnd, DWMWA_CLOAK_, &value, sizeof(value));
        if (on) {
            surfaceDirty = true;
        }
    }
}

void BorderlessWindow::applyRegion(bool redraw) {
    if (!regionCorners) {
        return;
    }
    if (inSizeMove) {
        if (!regionSuspended) {
            // Keep an explicit region: removing it re-enables DWM's native frame
            // on Win10. Cover the tracking limits so this needs no per-size updates.
            int regionW = std::max(width, GetSystemMetrics(SM_CXMAXTRACK));
            int regionH = std::max(height, GetSystemMetrics(SM_CYMAXTRACK));
            HRGN region = CreateRectRgn(0, 0, regionW + 1, regionH + 1);
            if (region != nullptr) {
                regionSuspended = true;
                if (!SetWindowRgn(hwnd, region, FALSE)) {
                    regionSuspended = false;
                    DeleteObject(region);
                }
            }
        }
        return;
    }
    BOOL paint = redraw ? TRUE : FALSE;
    // A maximized window is square to the screen; a region of another size would cut the window off.
    if (IsZoomed(hwnd)) {
        SetWindowRgn(hwnd, nullptr, paint);
        return;
    }
    int radius = cornerRadius();
    HRGN region = CreateRoundRectRgn(0, 0, width + 1, height + 1, radius * 2, radius * 2);
    if (region != nullptr && !SetWindowRgn(hwnd, region, paint)) {
        DeleteObject(region);
    }
}

void BorderlessWindow::setMinimumSize(int clientWidth, int clientHeight) {
    minWidth = clientWidth;
    minHeight = clientHeight;
    if (hwnd != nullptr && !IsZoomed(hwnd) && (width < minWidth || height < minHeight)) {
        resize(std::max(width, minWidth), std::max(height, minHeight));
    }
}

DWORD BorderlessWindow::style() const {
    if (framed) {
        return WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX |
                (resizable ? WS_THICKFRAME | WS_MAXIMIZEBOX : 0);
    }
    return WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | (resizable ? WS_MAXIMIZEBOX : 0);
}

SIZE BorderlessWindow::frameSize() const {
    if (!framed) {
        return {0, 0};
    }
    RECT rect = {0, 0, 0, 0};
    AdjustWindowRectEx(&rect, style(), FALSE, WS_EX_APPWINDOW);
    return {rect.right - rect.left, rect.bottom - rect.top};
}

void BorderlessWindow::applyFrame() {
    if (framed) {
        setDarkMode(true);
        return;
    }
    MARGINS margins = {1, 1, 1, 1};
    DwmExtendFrameIntoClientArea(hwnd, &margins);
    COLORREF none = DWMWA_COLOR_NONE_;
    DwmSetWindowAttribute(hwnd, DWMWA_CAPTION_COLOR_, &none, sizeof(none));
    int corner = cornerPreference();
    if (FAILED(DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE_, &corner, sizeof(corner)))) {
        // Before Windows 11 DWM cannot round the corners. A region can, but its edge is aliased, so
        // prefer corners cut with alpha. The frame then must not extend into the client area, or DWM
        // shows a square shadow and border through the transparent corners.
        if (surface && surface->nativeAlphaComposition()) {
            MARGINS flat = {0, 0, 0, 0};
            DwmExtendFrameIntoClientArea(hwnd, &flat);
            alphaCorners = true;
        } else if (alphaPixels() && composeAlpha(true)) {
            MARGINS flat = {0, 0, 0, 0};
            DwmExtendFrameIntoClientArea(hwnd, &flat);
            alphaCorners = true;
        } else {
            regionCorners = true;
            applyRegion();
        }
    }
    setDarkMode(true);
}

bool BorderlessWindow::composeAlpha(bool on) {
    BOOL composition = FALSE;
    if (on && (FAILED(DwmIsCompositionEnabled(&composition)) || !composition)) {
        return false;
    }
    DWM_BLURBEHIND blur = {};
    blur.dwFlags = DWM_BB_ENABLE;
    blur.fEnable = on ? TRUE : FALSE;
    HRGN region = nullptr;
    if (on) {
        // An empty blur region blurs nothing, but DWM still composes the surface with its alpha channel.
        region = CreateRectRgn(0, 0, -1, -1);
        if (region == nullptr) {
            return false;
        }
        blur.dwFlags |= DWM_BB_BLURREGION;
        blur.hRgnBlur = region;
    }
    bool done = SUCCEEDED(DwmEnableBlurBehindWindow(hwnd, &blur));
    if (region != nullptr) {
        DeleteObject(region);
    }
    return done;
}

bool BorderlessWindow::alphaPixels() const {
    return surface && surface->supportsAlphaComposition();
}

int BorderlessWindow::dpi() const {
    if (currentDpi > 0) {
        return currentDpi;
    }
    return queryWindowDpi(hwnd, deviceContext);
}

int BorderlessWindow::cornerRadius() const {
    return MulDiv(logicalRadius, dpi(), 96);
}

int BorderlessWindow::layerCornerRadius() const {
    if (framed || IsZoomed(hwnd) || logicalRadius <= 0) {
        return 0;
    }
    if (alphaCorners) {
        return cornerRadius();
    }
    if (regionCorners) {
        // The host region is suspended to a rectangle during drag; keeping the
        // overlay opaque prevents the host's square corners from showing through.
        return 0;
    }
    // Windows 11 DWM rounded corners (DWMWCP_ROUNDSMALL = 4dp, DWMWCP_ROUND = 8dp).
    return MulDiv(logicalRadius <= 4 ? 4 : 8, dpi(), 96);
}

int BorderlessWindow::cornerPreference() const {
    return logicalRadius == 0 ? DWMWCP_DONOTROUND_ : logicalRadius <= 4 ? DWMWCP_ROUNDSMALL_ : DWMWCP_ROUND_;
}

void BorderlessWindow::setCornerRadius(int logical) {
    logical = std::clamp(logical, 0, 24);
    if (logical == logicalRadius) {
        return;
    }
    logicalRadius = logical;
    surfaceDirty = true;
    if (hwnd == nullptr || framed) {
        return;
    }
    int corner = cornerPreference();
    DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE_, &corner, sizeof(corner));
    applyRegion();
    syncShadow(nullptr, false);
}

void BorderlessWindow::syncShadow(const RECT* bounds, bool hiding) {
    // Only where DWM neither rounds the window nor shadows it, which the corner fallbacks mark.
    bool wanted = (alphaCorners || regionCorners) && !framed && !hiding && IsWindowVisible(hwnd) &&
            !IsIconic(hwnd) && !IsZoomed(hwnd);
    if (!wanted) {
        if (shadow) {
            shadow->hide();
        }
        return;
    }
    RECT rect;
    if (bounds != nullptr) {
        rect = *bounds;
    } else if (!GetWindowRect(hwnd, &rect)) {
        return;
    }
    if (!shadow) {
        shadow = std::make_unique<WindowShadow>(hwnd);
    }
    shadow->place(rect, cornerRadius(), dpi());
}

void BorderlessWindow::cutCorners() {
    if (!alphaCorners || framed || IsZoomed(hwnd) || (inSizeMove && resizeSurface)) {
        return;
    }
    if (surface && surface->cutCorners(width, height, (float) cornerRadius())) {
        return;
    }
    alphaCorners = false;
    composeAlpha(false);
    MARGINS margins = {1, 1, 1, 1};
    DwmExtendFrameIntoClientArea(hwnd, &margins);
    regionCorners = true;
    applyRegion();
}

void BorderlessWindow::setTitle(const std::wstring& title) {
    if (hwnd != nullptr) {
        SetWindowTextW(hwnd, title.c_str());
    }
}

void BorderlessWindow::setIcons(HICON large, HICON compact) {
    bigIcon = large;
    smallIcon = compact;
    if (hwnd == nullptr) {
        return;
    }
    if (large != nullptr) {
        SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LPARAM) large);
    }
    if (compact != nullptr) {
        SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM) compact);
    }
}

void BorderlessWindow::setDarkMode(bool dark) {
    if (hwnd == nullptr) {
        return;
    }
    BOOL value = dark ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE_, &value, sizeof(value));
    if (framed) {
        return;
    }
    COLORREF border = DWMWA_COLOR_NONE_;
    DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR_, &border, sizeof(border));
}

void BorderlessWindow::destroy() {
    imguiContext = nullptr;
    releaseResize();
    shadow.reset();
    surface.reset();
    glContext = nullptr;
    deviceContext = nullptr;
    if (hwnd != nullptr) {
        HWND gone = hwnd;
        hwnd = nullptr;
        DestroyWindow(gone);
    }
    regionCorners = false;
    regionSuspended = false;
    alphaCorners = false;
}

void BorderlessWindow::show(bool maximized) {
    surfaceDirty = true;
    ModalFrameGuard guard(showing);
    ShowWindow(hwnd, maximized && resizable ? SW_SHOWMAXIMIZED : SW_SHOW);
    UpdateWindow(hwnd);
}

void BorderlessWindow::allowIme(bool on) {
    if (hwnd == nullptr || on == imeOn) {
        return;
    }
    imeOn = on;
    if (!on) {
        if (HIMC context = ImmGetContext(hwnd)) {
            ImmNotifyIME(context, NI_COMPOSITIONSTR, CPS_CANCEL, 0);
            ImmReleaseContext(hwnd, context);
        }
        UiIme::clear();
    }
    ImmAssociateContextEx(hwnd, nullptr, on ? IACE_DEFAULT : 0);
    textAreaX = -1;
    textAreaY = -1;
    textAreaH = -1;
}

bool BorderlessWindow::composition(LPARAM lParam) {
    HIMC context = ImmGetContext(hwnd);
    if (context == nullptr) {
        return false;
    }
    auto read = [context](DWORD kind) {
        LONG bytes = ImmGetCompositionStringW(context, kind, nullptr, 0);
        std::wstring text;
        if (bytes > 0 && bytes % (LONG) sizeof(wchar_t) == 0) {
            text.resize((size_t) bytes / sizeof(wchar_t));
            if (ImmGetCompositionStringW(context, kind, text.data(), (DWORD) bytes) != bytes) {
                text.clear();
            }
        }
        return text;
    };
    auto utf8 = [](const std::wstring& text) {
        std::string out;
        int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), (int) text.size(), nullptr, 0, nullptr, nullptr);
        if (size > 0) {
            out.resize((size_t) size);
            WideCharToMultiByte(CP_UTF8, 0, text.data(), (int) text.size(), out.data(), size, nullptr, nullptr);
        }
        return out;
    };
    if (lParam & GCS_RESULTSTR) {
        UiIme::commit(utf8(read(GCS_RESULTSTR)));
        UiIme::clear();
    }
    if (lParam & GCS_COMPSTR) {
        std::wstring text = read(GCS_COMPSTR);
        LONG cursor = (lParam & GCS_CURSORPOS) ? ImmGetCompositionStringW(context, GCS_CURSORPOS, nullptr, 0)
                                               : (LONG) text.size();
        cursor = std::clamp(cursor, 0L, (LONG) text.size());
        int caret = 0;
        for (LONG i = 0; i < cursor; i++) {
            caret += text[(size_t) i] >= 0xDC00 && text[(size_t) i] <= 0xDFFF ? 0 : 1;
        }
        UiIme::set(utf8(text), caret);
    }
    ImmReleaseContext(hwnd, context);
    return true;
}

void BorderlessWindow::setTextArea(float x, float y, float h, bool ime) {
    if (hwnd == nullptr) {
        return;
    }
    allowIme(ime);
    if (!ime) {
        return;
    }
    int areaX = (int) x;
    int areaY = (int) y;
    int areaH = std::max(1, (int) (h + 0.5f));
    if (areaX == textAreaX && areaY == textAreaY && areaH == textAreaH) {
        return;
    }
    HIMC context = ImmGetContext(hwnd);
    if (context == nullptr) {
        return;
    }
    textAreaX = areaX;
    textAreaY = areaY;
    textAreaH = areaH;
    COMPOSITIONFORM composition{};
    composition.dwStyle = CFS_POINT;
    composition.ptCurrentPos = {areaX, areaY};
    ImmSetCompositionWindow(context, &composition);
    CANDIDATEFORM candidate{};
    candidate.dwStyle = CFS_EXCLUDE;
    candidate.ptCurrentPos = {areaX, areaY + areaH};
    candidate.rcArea = {areaX, areaY, areaX + 1, areaY + areaH};
    ImmSetCandidateWindow(context, &candidate);
    ImmReleaseContext(hwnd, context);
}

void BorderlessWindow::clearTextArea() {
    allowIme(false);
    textAreaX = -1;
    textAreaY = -1;
    textAreaH = -1;
}

void BorderlessWindow::minimize() {
    ShowWindow(hwnd, SW_MINIMIZE);
}

void BorderlessWindow::toggleMaximize() {
    if (resizable) {
        ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
    }
}

bool BorderlessWindow::maximized() const {
    return IsZoomed(hwnd) != FALSE;
}

bool BorderlessWindow::sizing() const {
    return inSizeMove;
}

bool BorderlessWindow::preparingResize() const {
    return resizeSurface && resizeSurface->preparing();
}

bool BorderlessWindow::mustDrawModal() const {
    return preparingResize() || forceModal;
}

void BorderlessWindow::prepareResize(int clientWidth, int clientHeight, bool refresh) {
    if (!surface || (glContext == nullptr && !surface->supportsResizeCapture())) {
        return;
    }
    if (!onModalFrame || inModalFrame || clientWidth <= 0 || clientHeight <= 0 ||
        (!refresh && clientWidth == width && clientHeight == height &&
            (!resizeSurface || !resizeSurface->hasLayer()))) {
        return;
    }
    if (!resizeSurface) {
        resizeSurface = std::make_unique<ResizeSurface>(surface.get());
    }
    int actualWidth = width, actualHeight = height;
    auto restore = [&] {
        width = actualWidth;
        height = actualHeight;
    };
    {
        ModalFrameGuard guard(inModalFrame);
        try {
            resizeSurface->prepare(clientWidth, clientHeight, [this, clientWidth, clientHeight] {
                width = clientWidth;
                height = clientHeight;
                onModalFrame();
            }, refresh);
        } catch (...) {
            restore();
            throw;
        }
        restore();
    }
    if (!inSizeMove) {
        releaseResize();
    }
}

void BorderlessWindow::stageResizeLayer() {
    if (!inSizeMove || inModalFrame || !resizeSurface) {
        return;
    }
    {
        ModalFrameGuard guard(inModalFrame);
        resizeSurface->stageLayer(layerCornerRadius());
    }
    if (!inSizeMove) {
        releaseResize();
    }
}

void BorderlessWindow::commitResizeLayer(const RECT& position) {
    if (!inSizeMove || inModalFrame || !resizeSurface) {
        return;
    }
    bool updated = false;
    bool revealed = false;
    {
        ModalFrameGuard guard(inModalFrame);
        updated = resizeSurface->commitLayer(hwnd, position, &revealed);
        if (updated) {
            lastResizeFrame = GetTickCount64();
        }
    }
    if (updated) {
        // Keep the shadow synchronized with the temporary layer.
        syncShadow(&position);
        if (revealed && inSizeMove && resizeSurface) {
            if (alphaCorners && !framed && !IsZoomed(hwnd)) {
                ModalFrameGuard guard(inModalFrame);
                resizeSurface->clearHost();
            }
            // Wait for DWM to latch the overlay (and transparent host on Win10)
            // before the native resize loop moves or resizes the host window.
            DwmFlush();
        }
    }
    if (!inSizeMove) {
        releaseResize();
    }
}

void BorderlessWindow::handleResizeStep(const RECT& proposed) {
    prepareResize(proposed.right - proposed.left, proposed.bottom - proposed.top);
    if (!resizeSurface) {
        return;
    }
    stageResizeLayer();
    RECT current;
    // When growing, commit the overlay before SetWindowPos so it covers the
    // expanded host area immediately. When shrinking any edge, keep the larger
    // overlay covering the host until WM_WINDOWPOSCHANGED shrinks the host first.
    if (GetWindowRect(hwnd, &current) && covers(proposed, current)) {
        commitResizeLayer(proposed);
    }
}

void BorderlessWindow::releaseResize() {
    // An exit message may arrive from inside the draw callback. Defer deletion
    // until prepare() has restored the caller's GL bindings.
    if (!inModalFrame) {
        ModalFrameGuard guard(inModalFrame);
        resizeSurface.reset();
    }
}

void BorderlessWindow::modalFrame() {
    if (!onModalFrame || inModalFrame || IsIconic(hwnd)) {
        return;
    }
    bool hadLayer = resizeSurface && resizeSurface->layerVisible();
    {
        ModalFrameGuard guard(inModalFrame);
        if (!resizeSurface || !resizeSurface->present(width, height, inSizeMove, [this] { cutCorners(); })) {
            ModalFrameGuard force(forceModal, !inSizeMove || hadLayer);
            ModalFrameGuard syncGuard(handoffSync, hadLayer && !inSizeMove);
            onModalFrame();
            if (hadLayer && resizeSurface && resizeSurface->layerVisible()) {
                resizeSurface->finishHandoff();
            }
        }
    }
    if (!inSizeMove) {
        releaseResize();
    }
}

void BorderlessWindow::close() {
    PostMessageW(hwnd, WM_CLOSE, 0, 0);
}

bool BorderlessWindow::pumpMessages() {
    bool open = true;
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0U, 0U, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
        if (msg.message == WM_QUIT) {
            open = false;
        }
    }
    return open;
}

bool BorderlessWindow::minimized() const {
    return IsIconic(hwnd) != FALSE;
}

void BorderlessWindow::makeCurrent() {
    if (surface) {
        surface->makeCurrent();
    }
}

void BorderlessWindow::initImGui() {
    if (surface) {
        surface->initImGui();
    }
}

void BorderlessWindow::newFrame() {
    if (surface) {
        surface->newImGuiFrame();
    }
}

bool BorderlessWindow::renderFrame(float r, float g, float b, float a, ImDrawData* drawData) {
    if (!surface) {
        return false;
    }
    if (glContext != nullptr) {
        // OpenGL ResizeSurface updates width/height temporarily during offscreen prepare().
        surface->resize(width, height);
    }
    return surface->renderFrame({r, g, b, a}, drawData, activeCornerRadius());
}

void BorderlessWindow::shutdownImGui() {
    if (surface) {
        surface->shutdownImGui();
    }
}

void BorderlessWindow::swap() {
    if (resizeSurface && resizeSurface->captureFrame()) {
        return;
    }
    if (glContext != nullptr) {
        cutCorners();
    }
    if (surface) {
        if (handoffSync || inSizeMove) {
            surface->presentImmediateSync();
        } else {
            surface->present();
        }
    }
}

void BorderlessWindow::setVsync(bool on) {
    if (surface) {
        surface->setVsync(on);
    }
}

void BorderlessWindow::trimMemory() {
    if (shadow) {
        shadow->trim();
    }
    if (surface) {
        surface->trimMemory();
    }
}

void BorderlessWindow::invalidateSurface() {
    surfaceDirty = true;
}

bool BorderlessWindow::consumeSurfaceDirty() {
    bool dirty = surfaceDirty;
    surfaceDirty = false;
    return dirty;
}

int BorderlessWindow::activeCornerRadius() const {
    return (glContext == nullptr && !preparingResize() && alphaCorners && !framed && hwnd != nullptr &&
            !IsZoomed(hwnd))
            ? cornerRadius()
            : 0;
}

LRESULT WINAPI BorderlessWindow::windowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    auto* self = reinterpret_cast<BorderlessWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    ImGuiContext* previous = ImGui::GetCurrentContext();
    ImGuiContext* target = self != nullptr ? (ImGuiContext*) self->imguiContext : nullptr;
    if (target != nullptr) {
        ImGui::SetCurrentContext(target);
        bool handled = ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam) != 0;
        ImGui::SetCurrentContext(previous);
        if (handled) {
            return 1;
        }
    }
    if (msg == WM_NCDESTROY) {
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        if (self != nullptr) {
            self->hwnd = nullptr;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    if (self == nullptr || self->hwnd == nullptr) {
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    return self->handle(msg, wParam, lParam);
}

LRESULT BorderlessWindow::handle(UINT msg, WPARAM wParam, LPARAM lParam) {
    LRESULT answered = 0;
    if (onMessage && onMessage(msg, wParam, lParam, answered)) {
        return answered;
    }
    switch (msg) {
        case WM_IME_SETCONTEXT:
            return DefWindowProcW(hwnd, msg, wParam, lParam & ~(LPARAM) ISC_SHOWUICOMPOSITIONWINDOW);
        case WM_IME_STARTCOMPOSITION: UiIme::clear(); return 0;
        case WM_IME_COMPOSITION:
            if (composition(lParam)) {
                return 0;
            }
            break;
        case WM_IME_ENDCOMPOSITION: UiIme::clear(); return 0;
        case WM_SIZING: {
            const auto* proposed = reinterpret_cast<const RECT*>(lParam);
            if (inSizeMove && resizable && !framed && !IsZoomed(hwnd)) {
                // This precedes SetWindowPos, before the compositor sees the new
                // position. WM_WINDOWPOSCHANGING is also kept for programmatic sizes.
                handleResizeStep(*proposed);
            }
            return TRUE;
        }
        case WM_WINDOWPOSCHANGING: {
            LRESULT result = DefWindowProcW(hwnd, msg, wParam, lParam);
            auto* position = reinterpret_cast<WINDOWPOS*>(lParam);
            if (inSizeMove && resizable && !framed && !IsZoomed(hwnd) && (position->flags & SWP_NOSIZE) == 0) {
                // Render the next size while the previous position is still on screen.
                RECT proposed;
                GetWindowRect(hwnd, &proposed);
                if ((position->flags & SWP_NOMOVE) == 0) {
                    proposed.left = position->x;
                    proposed.top = position->y;
                }
                proposed.right = proposed.left + position->cx;
                proposed.bottom = proposed.top + position->cy;
                handleResizeStep(proposed);
            }
            return result;
        }
        case WM_WINDOWPOSCHANGED: {
            LRESULT result = DefWindowProcW(hwnd, msg, wParam, lParam);
            const auto* position = reinterpret_cast<const WINDOWPOS*>(lParam);
            bool sized = (position->flags & SWP_NOSIZE) == 0;
            if (inSizeMove && !inModalFrame) {
                if (resizeSurface && resizeSurface->hasStagedLayer() && (sized || resizeSurface->layerVisible())) {
                    RECT actual;
                    if (GetWindowRect(hwnd, &actual)) {
                        commitResizeLayer(actual);
                    }
                }
                if (sized) {
                    // WM_SIZE invalidated the client. Present after both its size and
                    // position notifications have completed, before the next resize.
                    UpdateWindow(hwnd);
                }
            }
            syncShadow(nullptr, (position->flags & SWP_HIDEWINDOW) != 0);
            return result;
        }
        case WM_NCCALCSIZE:
            if (wParam == TRUE && !framed) {
                auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam);
                if (IsZoomed(hwnd)) {
                    int frameX = GetSystemMetrics(SM_CXFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                    int frameY = GetSystemMetrics(SM_CYFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                    params->rgrc[0].left += frameX;
                    params->rgrc[0].right -= frameX;
                    params->rgrc[0].top += frameY;
                    params->rgrc[0].bottom -= frameY;
                } else if (inSizeMove) {
                    // Keep the last frame anchored to the edge that did not move
                    // until OpenGL presents the resized frame. Left/top alignment
                    // would briefly shift right/bottom-anchored controls instead.
                    const RECT& next = params->rgrc[0];
                    const RECT& previous = params->rgrc[2];
                    bool fixedRight = next.left != previous.left && next.right == previous.right;
                    bool fixedBottom = next.top != previous.top && next.bottom == previous.bottom;
                    return (fixedRight ? WVR_ALIGNRIGHT : WVR_ALIGNLEFT) |
                            (fixedBottom ? WVR_ALIGNBOTTOM : WVR_ALIGNTOP);
                }
                return WVR_REDRAW;
            }
            break;
        case WM_NCHITTEST: {
            POINT point = {(short) LOWORD(lParam), (short) HIWORD(lParam)};
            ScreenToClient(hwnd, &point);
            if (framed) {
                LRESULT hit = DefWindowProcW(hwnd, msg, wParam, lParam);
                return hit == HTCLIENT && isDragArea && isDragArea(point.x, point.y) ? HTCAPTION : hit;
            }
            if (resizable && !IsZoomed(hwnd)) {
                RECT client;
                GetClientRect(hwnd, &client);
                const int edge = std::max(6, MulDiv(6, dpi(), 96));
                bool left = point.x < edge;
                bool right = point.x >= client.right - edge;
                bool top = point.y < edge;
                bool bottom = point.y >= client.bottom - edge;
                if (top && left) return HTTOPLEFT;
                if (top && right) return HTTOPRIGHT;
                if (bottom && left) return HTBOTTOMLEFT;
                if (bottom && right) return HTBOTTOMRIGHT;
                if (left) return HTLEFT;
                if (right) return HTRIGHT;
                if (top) return HTTOP;
                if (bottom) return HTBOTTOM;
            }
            return isDragArea && isDragArea(point.x, point.y) ? HTCAPTION : HTCLIENT;
        }
        case WM_DPICHANGED: {
            int nextDpi = HIWORD(wParam);
            if (nextDpi > 0) {
                currentDpi = nextDpi;
            }
            if (const RECT* suggested = reinterpret_cast<const RECT*>(lParam); suggested != nullptr) {
                SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                             suggested->right - suggested->left, suggested->bottom - suggested->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
            }
            applyRegion();
            syncShadow(nullptr, false);
            surfaceDirty = true;
            return 0;
        }
        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED) {
                surfaceDirty = true;
            }
            if (resizable && wParam != SIZE_MINIMIZED) {
                int nextWidth = LOWORD(lParam);
                int nextHeight = HIWORD(lParam);
                bool changed = nextWidth != width || nextHeight != height;
                width = nextWidth;
                height = nextHeight;
                if (surface && nextWidth > 0 && nextHeight > 0) {
                    surface->resize(nextWidth, nextHeight);
                }
                applyRegion();
                if (inSizeMove) {
                    // Wait until the native position/size operation has returned
                    // before submitting the prepared image to the window drawable.
                    InvalidateRect(hwnd, nullptr, FALSE);
                    lastResizeFrame = GetTickCount64();
                } else if (changed && !showing && onModalFrame && IsWindowVisible(hwnd)) {
                    pendingPaint = true;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            break;
        case WM_PAINT:
            surfaceDirty = true;
            if ((inSizeMove || pendingPaint) && onModalFrame) {
                pendingPaint = false;
                PAINTSTRUCT paint;
                BeginPaint(hwnd, &paint);
                modalFrame();
                EndPaint(hwnd, &paint);
                return 0;
            }
            break;
        case WM_SHOWWINDOW:
        case WM_ACTIVATE:
        case WM_DISPLAYCHANGE:
        case WM_POWERBROADCAST:
        case WM_DWMCOMPOSITIONCHANGED_:
            surfaceDirty = true;
            break;
        case WM_SETTINGCHANGE:
        case WM_DWMCOLORIZATIONCOLORCHANGED_:
            surfaceDirty = true;
            if (onSystemColorsChanged) {
                onSystemColorsChanged();
            }
            break;
        case WM_ENTERSIZEMOVE:
            inSizeMove = true;
            SetTimer(hwnd, 1, USER_TIMER_MINIMUM, nullptr);
            break;
        case WM_EXITSIZEMOVE:
            inSizeMove = false;
            surfaceDirty = true;
            KillTimer(hwnd, 1);
            if (regionSuspended) {
                regionSuspended = false;
                applyRegion(false);
            }
            modalFrame();
            releaseResize();
            trimMemory();
            HeapCompact(GetProcessHeap(), 0);
            break;
        case WM_TIMER:
            if (wParam == 1) {
                // Size events already supplied fresh frames. Render timer frames
                // only when the drag pauses, rather than queueing the same size twice.
                if (inSizeMove && GetTickCount64() - lastResizeFrame >= 50) {
                    if (resizeSurface && resizeSurface->hasLayer() && !inModalFrame) {
                        prepareResize(width, height, true);
                        stageResizeLayer();
                        RECT position;
                        if (GetWindowRect(hwnd, &position)) {
                            commitResizeLayer(position);
                        }
                    }
                    modalFrame();
                    lastResizeFrame = GetTickCount64();
                }
                return 0;
            }
            break;
        case WM_COPYDATA: {
            const COPYDATASTRUCT* data = reinterpret_cast<const COPYDATASTRUCT*>(lParam);
            if (onCopyData && data != nullptr && data->lpData != nullptr && data->cbData >= sizeof(wchar_t)) {
                std::wstring text((const wchar_t*) data->lpData, data->cbData / sizeof(wchar_t));
                while (!text.empty() && text.back() == L'\0') {
                    text.pop_back();
                }
                return onCopyData((unsigned long long) data->dwData, text) ? 1 : 0;
            }
            break;
        }
        case WM_CLOSE:
            if (onClose) {
                onClose();
                return 0;
            }
            break;
        case WM_NCACTIVATE:
            if (shadow) {
                shadow->setActive(wParam != FALSE);
            }
            if (framed) {
                break;
            }
            return DefWindowProcW(hwnd, msg, wParam, -1);
        case WM_GETMINMAXINFO: {
            auto* info = reinterpret_cast<MINMAXINFO*>(lParam);
            SIZE extra = frameSize();
            if (resizable) {
                info->ptMinTrackSize.x = minWidth + extra.cx;
                info->ptMinTrackSize.y = minHeight + extra.cy;
                break;
            }
            info->ptMinTrackSize.x = width + extra.cx;
            info->ptMinTrackSize.y = height + extra.cy;
            info->ptMaxTrackSize.x = width + extra.cx;
            info->ptMaxTrackSize.y = height + extra.cy;
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_SYSCOMMAND:
            if ((wParam & 0xfff0) == SC_KEYMENU) {
                return 0;
            }
            break;
        case WM_DESTROY:
            if (quitOnDestroy) {
                PostQuitMessage(0);
            }
            return 0;
        default: break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}
