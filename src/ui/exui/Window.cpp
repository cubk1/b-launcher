#include "ui/exui/Window.h"
#include "ui/exui/widgets/CaptionButton.h"
#include <windowsx.h>
#include <dwmapi.h>
#include <shellscalingapi.h>
#include <algorithm>
#include <bit>
#include <cmath>

namespace exui {
    using namespace Gdiplus;

    namespace {
        constexpr wchar_t ClassName[] = L"Ex_DirectUI";

        // Effective DPI scale of the monitor nearest to a point (1 when the process is not DPI aware).
        float MonitorScale(POINT point) {
            UINT dpiX = 96, dpiY = 96;
            const HMONITOR monitor = MonitorFromPoint(point, MONITOR_DEFAULTTOPRIMARY);
            if (FAILED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY))) return 1;
            return dpiX / 96.f;
        }

        HWND OwnerOf(HWND hwnd) {
            if (!hwnd) return nullptr;
            if (HWND owner = GetWindow(hwnd, GW_OWNER)) return owner;
            if (const Window* w = Window::FromHandle(hwnd)) return w->GetLogicalOwner();
            return nullptr;
        }

        // The window itself or one it owns, directly or through other owned windows.
        bool OwnedBy(HWND hwnd, HWND owner) {
            if (!hwnd) return false;
            for (hwnd = GetAncestor(hwnd, GA_ROOT); hwnd; hwnd = OwnerOf(hwnd))
                if (hwnd == owner) return true;
            return false;
        }

        // Part of an independent window: in one, or owned by one.
        bool InIndependent(HWND hwnd) {
            for (hwnd = GetAncestor(hwnd, GA_ROOT); hwnd; hwnd = OwnerOf(hwnd)) {
                const Window* window = Window::FromHandle(hwnd);
                if (window && window->IsIndependent()) return true;
            }
            return false;
        }

        void InvalidateTree(const Widget& widget) {
            widget.Invalidate();
            widget.ForEachDescendant([](const Widget& child) { child.Invalidate(); });
        }

        std::vector<Window*> liveWindows;
        std::vector<HWND> activeModals;

        // Returns the innermost active modal window owned (directly or indirectly) by hwnd.
        HWND ActiveModalFor(HWND hwnd) {
            if (!hwnd) return nullptr;
            for (auto it = activeModals.rbegin(); it != activeModals.rend(); ++it) {
                HWND modal = *it;
                if (modal && modal != hwnd && IsWindow(modal) && OwnedBy(modal, hwnd)) {
                    Window* w = Window::FromHandle(modal);
                    if (!w || (!w->IsClosing() && !w->IsDestroying())) return modal;
                }
            }
            return nullptr;
        }

        // Restores the full owner chain down to modalTarget and brings modalTarget to the foreground.
        void RestoreOwnedChain(HWND modalTarget) {
            static bool restoring = false;
            if (restoring || !modalTarget || !IsWindow(modalTarget)) return;
            struct Guard {
                bool& flag;
                explicit Guard(bool& f) : flag(f) { flag = true; }
                ~Guard() { flag = false; }
            } guard(restoring);

            std::vector<HWND> chain;
            for (HWND h = modalTarget; h && IsWindow(h); h = OwnerOf(h)) {
                chain.push_back(h);
            }
            for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
                if (IsIconic(*it)) ShowWindow(*it, SW_RESTORE);
            }
            if (!IsWindowVisible(modalTarget)) ShowWindow(modalTarget, SW_SHOW);
            SetForegroundWindow(modalTarget);
        }
    } // namespace

    Window::Window() : m_root(std::make_shared<Panel>()), m_chrome(std::make_shared<Panel>()) {
        liveWindows.push_back(this);
        m_root->Attach(this);
        m_chrome->Attach(this);
    }

    Window::~Window() {
        liveWindows.erase(std::remove(liveWindows.begin(), liveWindows.end(), this), liveWindows.end());
        OnWindowMessageFilter = nullptr;
        OnDestroying = nullptr;
        OnButtonClicked = nullptr;
        OnHyperlinkClicked = nullptr;
        OnCaptionButtonClicked = nullptr;
        CloseWindow(false);
        m_root->Attach(nullptr);
        m_chrome->Attach(nullptr);
    }

    void Window::NotifyLanguageChanged() {
        std::vector<std::pair<Window*, std::weak_ptr<char>>> snapshot;
        snapshot.reserve(liveWindows.size());
        for (Window* window : liveWindows) {
            if (window != nullptr) {
                snapshot.emplace_back(window, window->Lifetime());
            }
        }
        for (const auto& [window, alive] : snapshot) {
            if (alive.expired() || window->m_destroying || !window->m_hwnd) {
                continue;
            }
            window->OnLanguageChanged();
            if (alive.expired() || window->m_destroying || !window->m_hwnd) {
                continue;
            }
            window->InvalidateBackground();
            InvalidateTree(*window->m_root);
        }
    }

    bool Window::RegisterWindowClass() {
        WNDCLASSEXW wc{sizeof(wc)};
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = StaticWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = AppIcon(GetSystemMetrics(SM_CXICON));
        wc.hIconSm = AppIcon(GetSystemMetrics(SM_CXSMICON));
        wc.lpszClassName = ClassName;
        if (RegisterClassExW(&wc)) return true;
        WNDCLASSEXW existing{sizeof(existing)};
        return GetClassInfoExW(wc.hInstance, ClassName, &existing) && existing.lpfnWndProc == StaticWndProc;
    }

    Window* Window::FromHandle(HWND hwnd) {
        if (!hwnd || reinterpret_cast<WNDPROC>(GetClassLongPtrW(hwnd, GCLP_WNDPROC)) != StaticWndProc) return nullptr;
        return reinterpret_cast<Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    bool Window::CreateHostWindow(HWND parent, const std::wstring& title, int w, int h, std::span<const uint8_t> skin,
                                  COLORREF base, int corner, uint32_t mask, bool show) {
        if (m_hwnd || w <= 0 || h <= 0 || !Initialize()) return false;
        m_destroying = false;
        m_logicalOwner = parent;
        m_title = title;
        m_width = w;
        m_height = h;
        m_physWidth = 0;
        m_physHeight = 0;
        m_baseColor = base;
        m_cornerRadius = corner;
        m_captionMask = mask;
        if (mask & CaptionButtonMask::FromWindowStyle)
            m_captionMask |= CaptionButtonMask::Icon | CaptionButtonMask::Title | CaptionButtonMask::Close |
                    CaptionButtonMask::Maximize | CaptionButtonMask::Minimize;
        // The system menu stays even without caption buttons.
        DWORD style = WS_POPUP | WS_CLIPSIBLINGS | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
        if (!(m_captionMask & CaptionButtonMask::Minimize)) style &= ~WS_MINIMIZEBOX;
        if (!(m_captionMask & CaptionButtonMask::Maximize)) style &= ~WS_MAXIMIZEBOX;
        if (m_resizable) style |= WS_THICKFRAME;
        m_skinBytes.assign(skin.begin(), skin.end());
        m_skin = DecodeImage(m_skinBytes);
        m_alphaSkin.reset();
        m_alphaSkinValue = -1;

        // Centered on the work area of the owner's monitor, or the primary one.
        MONITORINFO monitor{sizeof(monitor)};
        const HMONITOR target = parent ? MonitorFromWindow(parent, MONITOR_DEFAULTTOPRIMARY)
                                       : MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
        RECT work{};
        if (GetMonitorInfoW(target, &monitor))
            work = monitor.rcWork;
        else
            SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        m_scale = m_requestedScale > 0 ? m_requestedScale
                                       : MonitorScale({(work.left + work.right) / 2, (work.top + work.bottom) / 2});
        if (m_resizable && m_cornerRadius != 1 && work.right > work.left && work.bottom > work.top) {
            const int maxW = std::max(320, int(std::floor((work.right - work.left) / m_scale)) - 12);
            const int maxH = std::max(240, int(std::floor((work.bottom - work.top) / m_scale)) - 12);
            m_width = std::min(m_width, maxW);
            m_height = std::min(m_height, maxH);
            if (m_minWidth > 0) m_width = std::max(m_width, std::min(m_minWidth, maxW));
            if (m_minHeight > 0) m_height = std::max(m_height, std::min(m_minHeight, maxH));
        }
        LayoutCaption();
        int x = work.left + (work.right - work.left - PhysicalWidth()) / 2;
        int y = work.top + (work.bottom - work.top - PhysicalHeight()) / 2;
        if (work.right > work.left && work.bottom > work.top) {
            x = std::max<int>(work.left, x);
            y = std::max<int>(work.top, y);
        }
        // Minimizable windows become unowned top-level taskbar windows so Windows minimizes them
        // cleanly into the taskbar instead of shrinking an owned popup to the bottom-left corner.
        // Modal/restore chaining still follows m_logicalOwner via OwnerOf().
        const HWND win32Owner = (m_captionMask & CaptionButtonMask::Minimize) ? nullptr : parent;
        const HWND hwnd = CreateWindowExW(WS_EX_LAYERED, ClassName, title.c_str(), style, x, y, PhysicalWidth(),
                                          PhysicalHeight(), win32Owner, nullptr, GetModuleHandleW(nullptr), this);
        if (!hwnd) return false;
        UpdateIcons();
        RenderFrame();
        if (show) ShowWindowWithAnimation(SW_SHOWNORMAL);
        return true;
    }

    bool Window::CreateSurfaceWindow(HWND owner, RECT bounds, float scale, DWORD exStyle) {
        if (m_hwnd || bounds.right <= bounds.left || bounds.bottom <= bounds.top || !Initialize()) return false;
        m_destroying = false;
        m_requestedScale = m_scale = scale > 0 ? scale : 1;
        m_width = int(std::lround((bounds.right - bounds.left) / m_scale));
        m_height = int(std::lround((bounds.bottom - bounds.top) / m_scale));
        m_physWidth = bounds.right - bounds.left;
        m_physHeight = bounds.bottom - bounds.top;
        m_cornerRadius = 1;
        m_captionMask = 0;
        LayoutCaption();
        const HWND hwnd = CreateWindowExW(exStyle, ClassName, L"", WS_POPUP, bounds.left, bounds.top,
                                          bounds.right - bounds.left, bounds.bottom - bounds.top, owner, nullptr,
                                          GetModuleHandleW(nullptr), this);
        if (!hwnd) return false;
        RenderFrame();
        return true;
    }

    // Caption buttons right to left, starting 5px from the right edge (17px with a close button).
    void Window::LayoutCaption() {
        if (m_captionButtons.empty())
            for (const uint32_t type :
                 {CaptionButtonMask::Close, CaptionButtonMask::Maximize, CaptionButtonMask::Minimize,
                  CaptionButtonMask::Menu, CaptionButtonMask::Skin, CaptionButtonMask::Help, CaptionButtonMask::Pin})
                if (m_captionMask & type) m_captionButtons.push_back(&m_chrome->Add<CaptionButton>(type));
        m_root->SetBounds(0, 0, m_width, m_height);
        m_chrome->SetBounds(0, 0, m_width, m_height);
        int x = m_width - 5 - ((m_captionMask & CaptionButtonMask::Close) ? 12 : 0);
        for (auto* button : m_captionButtons) {
            x -= 28;
            button->SetBounds(x, 7, CaptionButton::Width(button->GetType()), 19);
            button->Invalidate(); // the maximize image follows the zoom state
        }
    }

    bool Window::ApplyClientSize(int physW, int physH) {
        if (physW <= 0 || physH <= 0) return false;
        const int width = int(std::lround(physW / m_scale));
        const int height = int(std::lround(physH / m_scale));
        const bool changed = m_physWidth != physW || m_physHeight != physH || m_width != width || m_height != height;
        if (!changed) return false;
        StopAnimations();
        m_physWidth = physW;
        m_physHeight = physH;
        m_width = width;
        m_height = height;
        LayoutCaption();
        OnResized();
        m_sceneDirty = true;
        return true;
    }

    POINT Window::ToLogical(LPARAM lp) const noexcept {
        return {int(std::floor(GET_X_LPARAM(lp) / m_scale)), int(std::floor(GET_Y_LPARAM(lp) / m_scale))};
    }

    void Window::SetScale(float scale) {
        m_requestedScale = std::max(scale, 0.f);
        if (scale > 0)
            ApplyScale(scale);
        else if (m_hwnd)
            ApplyScale(GetDpiForWindow(m_hwnd) / 96.f);
    }

    void Window::UpdateIcons() {
        m_icon = AppIcon(ToPhysical(16));
        if (!m_hwnd) return;
        SendMessageW(m_hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(m_icon));
        // The taskbar and Alt+Tab show the big one.
        SendMessageW(m_hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(AppIcon(ToPhysical(32))));
    }

    // Re-renders everything at the new scale. The window keeps its center, or
    // moves where Windows suggests for a monitor with another DPI.
    void Window::ApplyScale(float scale, const RECT* suggested) {
        scale = std::clamp(scale, 0.5f, 4.f);
        if (scale == m_scale) return;
        m_scale = scale;
        m_physWidth = 0;
        m_physHeight = 0;
        UpdateIcons();
        StopAnimations();
        InvalidateBackground();
        if (!m_hwnd) return;
        RECT r{};
        GetWindowRect(m_hwnd, &r);
        const int w = PhysicalWidth(), h = PhysicalHeight();
        const POINT origin = suggested ? POINT{suggested->left, suggested->top}
                                       : POINT{(r.left + r.right - w) / 2, (r.top + r.bottom - h) / 2};
        SetWindowPos(m_hwnd, nullptr, origin.x, origin.y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
        RenderFrame();
    }

    // ---------------------------------------------------------------------------
    // Appearance

    void Window::SetSkinBytes(std::span<const uint8_t> bytes) {
        m_skinBytes.assign(bytes.begin(), bytes.end());
        m_skin = DecodeImage(m_skinBytes);
        m_alphaSkin.reset();
        m_alphaSkinValue = -1;
        InvalidateBackground();
    }

    void Window::SetBackgroundMode(SkinBackgroundMode mode, RECT margins) {
        m_skinMode = mode;
        m_skinMargins = margins;
        InvalidateBackground();
    }

    void Window::SetTitle(std::wstring title) {
        m_title = std::move(title);
        if (m_hwnd) SetWindowTextW(m_hwnd, m_title.c_str());
        InvalidateBackground();
    }

    void Window::SetAeroEnabled(bool enabled) {
        m_aeroEnabled = enabled;
        ApplyAero(m_animator.IsActive() ? false : enabled);
    }

    void Window::ApplyAero(bool enabled) {
        if (!m_hwnd || m_cornerRadius == 1) return; // bare popup surfaces never blur
        ApplyBlurBehind(enabled,
                        {ToPhysical(6), ToPhysical(6), PhysicalWidth() - ToPhysical(5),
                         PhysicalHeight() - ToPhysical(5)},
                        m_cornerRadius ? ToPhysical(6) : 0);
    }

    void Window::ApplyBlurBehind(bool enabled, const RECT& bounds, int diameter) {
        BOOL composition = FALSE;
        if (!m_hwnd || FAILED(DwmIsCompositionEnabled(&composition)) || !composition) return;
        DWM_BLURBEHIND blur{};
        blur.dwFlags = DWM_BB_ENABLE | DWM_BB_BLURREGION;
        blur.fEnable = enabled;
        blur.hRgnBlur = CreateRoundRectRgn(bounds.left, bounds.top, bounds.right, bounds.bottom, diameter, diameter);
        DwmEnableBlurBehindWindow(m_hwnd, &blur);
        if (blur.hRgnBlur) DeleteObject(blur.hRgnBlur);
    }

    void Window::SetWindowAlpha(int alpha) {
        m_windowAlpha = alpha == -1 ? 255 : std::clamp(alpha, 0, 255);
        SetAeroEnabled(m_windowAlpha < 255);
        InvalidateBackground();
    }

    WindowBackground Window::GetBackground() const {
        return {m_skinBytes, m_baseColor,   m_windowAlpha, m_cornerRadius,
                m_skinMode,  m_skinMargins, m_aeroEnabled, m_controlAnimationsEnabled};
    }

    void Window::SetBackground(const WindowBackground& background) {
        m_baseColor = background.baseColor;
        m_cornerRadius = background.cornerRadius;
        SetSkinBytes(background.skinBytes);
        SetBackgroundMode(background.mode, background.margins);
        SetWindowAlpha(background.windowAlpha);
        if (background.aeroEnabled) SetAeroEnabled(*background.aeroEnabled);
        if (background.controlAnimationsEnabled) SetControlAnimationsEnabled(*background.controlAnimationsEnabled);
    }

    // Widgets may take their colors from the background, so they repaint as well.
    void Window::InvalidateBackground() {
        m_sceneDirty = true;
        InvalidateTree(*m_root);
        InvalidateTree(*m_chrome);
        RequestFrame();
    }

    void Window::SetResizable(bool resizable, int minWidth, int minHeight) {
        m_resizable = resizable;
        if (minWidth > 0) m_minWidth = minWidth;
        if (minHeight > 0) m_minHeight = minHeight;
        if (m_hwnd) {
            LONG_PTR style = GetWindowLongPtrW(m_hwnd, GWL_STYLE);
            const LONG_PTR next = resizable ? (style | WS_THICKFRAME) : (style & ~WS_THICKFRAME);
            if (next != style) {
                SetWindowLongPtrW(m_hwnd, GWL_STYLE, next);
                SetWindowPos(m_hwnd, nullptr, 0, 0, 0, 0,
                             SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            }
        }
    }

    void Window::SetMinSize(int minWidth, int minHeight) {
        m_minWidth = std::max(0, minWidth);
        m_minHeight = std::max(0, minHeight);
    }

    // ---------------------------------------------------------------------------
    // Modal loops

    void Window::SetWindowEnabled(bool enabled) {
        if (m_hwnd) EnableWindow(m_hwnd, enabled);
        if (!enabled) {
            CancelCapture();
            UpdateHover(nullptr);
        }
    }

    void Window::RunModalLoop(bool filterExternalInput) {
        const HWND target = m_hwnd;
        const std::weak_ptr<char> lifetime = m_lifetime;
        struct ModalScope {
            HWND hwnd = nullptr;
            explicit ModalScope(HWND h) : hwnd(h) {
                if (hwnd) activeModals.push_back(hwnd);
            }
            ~ModalScope() {
                if (!hwnd) return;
                auto it = std::find(activeModals.rbegin(), activeModals.rend(), hwnd);
                if (it != activeModals.rend()) activeModals.erase(std::next(it).base());
            }
        } modalScope(filterExternalInput ? target : nullptr);

        MSG message{};
        while (target && IsWindow(target)) {
            const BOOL result = GetMessageW(&message, nullptr, 0, 0);
            if (result <= 0) {
                if (result == 0) PostQuitMessage(int(message.wParam));
                if (!lifetime.expired()) CloseWindow(false);
                return;
            }
            const UINT sysCmd = message.message == WM_SYSCOMMAND ? static_cast<UINT>(message.wParam & 0xFFF0u) : 0u;
            const bool allowSysCmd = message.message == WM_SYSCOMMAND &&
                    (sysCmd == SC_RESTORE || sysCmd == SC_MINIMIZE);
            const bool input = (message.message >= WM_KEYFIRST && message.message <= WM_KEYLAST) ||
                    (message.message >= WM_MOUSEFIRST && message.message <= WM_MOUSELAST) ||
                    (message.message >= WM_NCMOUSEMOVE && message.message <= WM_NCXBUTTONDBLCLK) ||
                    message.message == WM_CLOSE || (message.message == WM_SYSCOMMAND && !allowSysCmd);
            if (filterExternalInput && input && !OwnedBy(message.hwnd, target) && !InIndependent(message.hwnd)) {
                if ((message.message == WM_LBUTTONDOWN || message.message == WM_RBUTTONDOWN ||
                     message.message == WM_NCLBUTTONDOWN) &&
                    Window::FromHandle(GetAncestor(message.hwnd, GA_ROOT)) != nullptr) {
                    MessageBeep(MB_OK);
                    RestoreOwnedChain(target);
                }
                continue;
            }
            const bool externalRestore =
                    filterExternalInput && sysCmd == SC_RESTORE && !OwnedBy(message.hwnd, target);
            TranslateMessage(&message);
            DispatchMessageW(&message);
            if (externalRestore && IsWindow(target)) {
                RestoreOwnedChain(target);
            }
        }
    }

    // ---------------------------------------------------------------------------
    // Message dispatch

    LRESULT CALLBACK Window::StaticWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        auto* window = reinterpret_cast<Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            window = static_cast<Window*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            if (!window) return FALSE;
            window->m_hwnd = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(window));
        }
        if (!window) return DefWindowProcW(hwnd, msg, wp, lp);
        if (msg == WM_NCDESTROY) {
            window->m_destroying = true;
            window->HideTooltip();
            window->m_widgetTimers.clear(); // the timers die with the HWND
            window->StopAnimations();
            window->CancelCapture();
            window->UpdateHover(nullptr);
            window->SetFocusedWidget(nullptr);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            window->m_hwnd = nullptr;
            return DefWindowProcW(hwnd, msg, wp, lp);
        }
        return window->HandleMessage(msg, wp, lp);
    }

    LRESULT Window::HandleMessage(UINT msg, WPARAM wp, LPARAM lp) {
        const std::weak_ptr<char> lifetime = m_lifetime;
        // Copy the filter: a callback may replace itself.
        LRESULT handled = 0;
        const auto filter = OnWindowMessageFilter;
        if (filter && filter(msg, wp, lp, handled)) return handled;
        if (lifetime.expired() || !m_hwnd) return 0; // the filter may have destroyed the window

        if (msg == WM_TIMER) {
            if (wp == reinterpret_cast<UINT_PTR>(this))
                AdvanceAnimations();
            else if (!m_tooltip.OnTimer(m_hwnd, wp))
                for (auto* widget : m_widgetTimers)
                    if (wp == reinterpret_cast<UINT_PTR>(widget)) {
                        if (const auto keep = widget->weak_from_this().lock()) keep->OnTimer();
                        break;
                    }
            return 0;
        }
        // A closing window ignores all input and further close requests.
        if (IsClosing() &&
            (msg == WM_CLOSE || msg == WM_SYSCOMMAND || (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) ||
             (msg >= WM_KEYFIRST && msg <= WM_KEYLAST)))
            return 0;
        if (const auto focused = m_focused ? m_focused->weak_from_this().lock() : nullptr; focused &&
            focused->IsEffectivelyEnabled() && focused->IsEffectivelyVisible() &&
            ((msg >= WM_IME_STARTCOMPOSITION && msg <= WM_IME_COMPOSITION) ||
             (msg >= WM_IME_SETCONTEXT && msg <= WM_IME_KEYUP)) &&
            focused->OnImeMessage(m_hwnd, msg, wp, lp, handled))
            return handled;

        switch (msg) {
            case WM_GETMINMAXINFO: {
                MONITORINFO monitor{sizeof(monitor)};
                if (!lp || !GetMonitorInfoW(MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) return 0;
                // Maximized windows cover the work area plus seven pixels on every side.
                RECT work = monitor.rcWork;
                OffsetRect(&work, -monitor.rcMonitor.left, -monitor.rcMonitor.top);
                auto& info = *reinterpret_cast<MINMAXINFO*>(lp);
                info.ptMaxSize = {work.right - work.left + ToPhysical(14), work.bottom - work.top + ToPhysical(14)};
                info.ptMaxPosition = {work.left - ToPhysical(7), work.top - ToPhysical(7)};
                const int buttons = int(m_captionButtons.size());
                const bool caption = m_captionMask != 0;
                const int minW = std::max(m_minWidth,
                                          caption ? buttons * 28 +
                                                          ((m_captionMask & CaptionButtonMask::Close) ? 11 : 0) + 36
                                                  : 21);
                const int minH = std::max(m_minHeight, caption ? 40 : 20);
                info.ptMinTrackSize = {ToPhysical(float(minW)), ToPhysical(float(minH))};
                return 0;
            }
            case WM_NCHITTEST: {
                if (m_resizable && !IsZoomed(m_hwnd)) {
                    POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                    ScreenToClient(m_hwnd, &pt);
                    const int lx = int(std::floor(pt.x / m_scale));
                    const int ly = int(std::floor(pt.y / m_scale));
                    // Never hijack caption buttons (Close/Maximize/Minimize) at top-right.
                    bool overCaptionButton = false;
                    for (auto* btn : m_captionButtons) {
                        const RECT r = btn->GetBounds();
                        if (lx >= r.left && lx < r.right && ly >= r.top && ly < r.bottom) {
                            overCaptionButton = true;
                            break;
                        }
                    }
                    if (!overCaptionButton) {
                        const int w = PhysicalWidth(), h = PhysicalHeight();
                        const int edge = std::max(8, ToPhysical(11.f));
                        const int topEdge = std::max(6, ToPhysical(7.f));
                        const bool left = pt.x < edge, right = pt.x >= w - edge;
                        const bool top = pt.y < topEdge, bottom = pt.y >= h - edge;
                        if (top && left) return HTTOPLEFT;
                        if (top && right) return HTTOPRIGHT;
                        if (bottom && left) return HTBOTTOMLEFT;
                        if (bottom && right) return HTBOTTOMRIGHT;
                        if (left) return HTLEFT;
                        if (right) return HTRIGHT;
                        if (top) return HTTOP;
                        if (bottom) return HTBOTTOM;
                    }
                }
                return HTCLIENT;
            }
            case WM_ENTERSIZEMOVE:
                m_inSizeMove = true;
                m_resizedDuringMove = false;
                return 0;
            case WM_SIZING: {
                if (m_resizable && !IsZoomed(m_hwnd) && !m_animator.IsActive() && !m_animator.IsOpeningPrepared() &&
                    lp) {
                    const auto& proposed = *reinterpret_cast<const RECT*>(lp);
                    const int physW = proposed.right - proposed.left;
                    const int physH = proposed.bottom - proposed.top;
                    if (physW > 0 && physH > 0) {
                        const bool changed = ApplyClientSize(physW, physH);
                        if (changed) m_resizedDuringMove = true;
                        if (changed || m_frameDirty || m_sceneDirty) {
                            RenderFrame(true, false);
                            POINT dst{proposed.left, proposed.top};
                            PresentSurface(m_canvas, &dst);
                            ValidateRect(m_hwnd, nullptr);
                        }
                    }
                    return TRUE;
                }
                break;
            }
            case WM_EXITSIZEMOVE:
                m_inSizeMove = false;
                if (m_resizedDuringMove) {
                    m_resizedDuringMove = false;
                    RECT rc{};
                    if (GetWindowRect(m_hwnd, &rc)) {
                        ApplyClientSize(rc.right - rc.left, rc.bottom - rc.top);
                    }
                    m_sceneDirty = true;
                    if (m_aeroEnabled) ApplyAero(true);
                    if (IsWindowVisible(m_hwnd) && !m_animator.IsActive() && !m_animator.IsOpeningPrepared()) {
                        RenderFrame(true, true);
                        ValidateRect(m_hwnd, nullptr);
                    } else {
                        RequestFrame();
                    }
                }
                return 0;
            case WM_NCCALCSIZE: return 0;
            case WM_ERASEBKGND: return 1;
            case WM_PAINT: {
                PAINTSTRUCT ps{};
                BeginPaint(m_hwnd, &ps);
                if (!m_animator.IsActive() && !m_animator.IsOpeningPrepared() && m_frameDirty) RenderFrame();
                EndPaint(m_hwnd, &ps);
                return 0;
            }
            case WM_SHOWWINDOW:
                if (!wp)
                    StopAnimations();
                else if (!m_animator.IsActive() && !m_animator.IsOpeningPrepared()) {
                    SetAeroEnabled(m_aeroEnabled);
                    RenderFrame();
                }
                break;
            case WM_WINDOWPOSCHANGING: {
                if (lp && IsWindowVisible(m_hwnd) && !IsIconic(m_hwnd) && !m_inSizeMove && !m_presentingResize &&
                    !m_animator.IsActive() && !m_animator.IsOpeningPrepared()) {
                    const auto& pos = *reinterpret_cast<const WINDOWPOS*>(lp);
                    if ((pos.flags & SWP_NOSIZE) == 0 && pos.cx > 0 && pos.cy > 0 && pos.x > -10000 && pos.y > -10000 &&
                        (pos.cx != PhysicalWidth() || pos.cy != PhysicalHeight())) {
                        // Pre-render at the target size before Windows moves/resizes the HWND (e.g. Maximize/Restore)
                        // so the old smaller surface never jumps to the top-left corner while painting the new size.
                        ApplyClientSize(pos.cx, pos.cy);
                        m_lastZoomed = IsZoomed(m_hwnd) != FALSE;
                        RenderFrame(true, false);
                    }
                }
                break;
            }
            case WM_SIZE:
                if (wp == SIZE_MINIMIZED) {
                    StopAnimations();
                    return 0;
                }
                if (m_presentingResize) return 0;
                {
                    const int physW = LOWORD(lp);
                    const int physH = HIWORD(lp);
                    const bool changed = ApplyClientSize(physW, physH);
                    if (changed && m_inSizeMove) m_resizedDuringMove = true;
                }
                if (const bool zoomed = IsZoomed(m_hwnd) != FALSE; zoomed != m_lastZoomed) {
                    m_lastZoomed = zoomed;
                    for (auto* button : m_captionButtons) button->Invalidate();
                }
                if (m_aeroEnabled && !m_inSizeMove) ApplyAero(true);
                if (IsWindowVisible(m_hwnd) && !m_animator.IsActive() && !m_animator.IsOpeningPrepared()) {
                    if (m_frameDirty || m_sceneDirty || m_canvas.Width() != PhysicalWidth() ||
                        m_canvas.Height() != PhysicalHeight()) {
                        RenderFrame(true, true);
                    } else {
                        Present();
                    }
                    ValidateRect(m_hwnd, nullptr);
                } else {
                    RequestFrame();
                }
                return 0;
            case WM_SETTEXT: {
                const LRESULT result = DefWindowProcW(m_hwnd, msg, wp, lp);
                m_title = lp ? reinterpret_cast<const wchar_t*>(lp) : L"";
                InvalidateBackground();
                return result;
            }
            case WM_CLOSE: CloseWindow(); return 0;
            case WM_SYSCOMMAND: {
                const UINT cmd = static_cast<UINT>(wp & 0xFFF0u);
                if (!IsClosing() && (cmd == SC_MAXIMIZE || (cmd == SC_RESTORE && !IsIconic(m_hwnd)))) {
                    BOOL disable = TRUE;
                    DwmSetWindowAttribute(m_hwnd, DWMWA_TRANSITIONS_FORCEDISABLED, &disable, sizeof(disable));
                    const LRESULT r = DefWindowProcW(m_hwnd, msg, wp, lp);
                    if (!lifetime.expired() && m_hwnd) {
                        disable = FALSE;
                        DwmSetWindowAttribute(m_hwnd, DWMWA_TRANSITIONS_FORCEDISABLED, &disable, sizeof(disable));
                    }
                    if (cmd == SC_RESTORE && !lifetime.expired() && m_hwnd) {
                        if (HWND modal = ActiveModalFor(m_hwnd)) {
                            RestoreOwnedChain(modal);
                        }
                    }
                    return r;
                }
                if (cmd == SC_RESTORE && !IsClosing()) {
                    const LRESULT r = DefWindowProcW(m_hwnd, msg, wp, lp);
                    if (!lifetime.expired() && m_hwnd) {
                        if (HWND modal = ActiveModalFor(m_hwnd)) {
                            RestoreOwnedChain(modal);
                        }
                    }
                    return r;
                }
                break;
            }
            case WM_ACTIVATE:
                if (LOWORD(wp) != WA_INACTIVE && !IsClosing()) {
                    if (HWND modal = ActiveModalFor(m_hwnd)) {
                        // Do not un-minimize a modal sub-window that was just minimized by the user.
                        if (reinterpret_cast<HWND>(lp) == modal && IsIconic(modal)) break;
                        RestoreOwnedChain(modal);
                        return 0;
                    }
                }
                break;
            case WM_DPICHANGED:
                if (m_requestedScale == 0) ApplyScale(LOWORD(wp) / 96.f, reinterpret_cast<const RECT*>(lp));
                return 0;
            case WM_ENABLE:
                if (!wp) {
                    CancelCapture();
                    UpdateHover(nullptr);
                }
                return 0;
            case WM_CANCELMODE: CancelCapture(); return 0;
            case WM_CAPTURECHANGED:
                // Another window took the mouse: the press can no longer complete.
                if (reinterpret_cast<HWND>(lp) != m_hwnd && m_pressed) CancelCapture();
                return 0;
            // Widget focus survives HWND focus changes; only SetFocusedWidget moves it.
            case WM_SETFOCUS: return 0;
            case WM_KILLFOCUS:
                HideTooltip();
                CancelCapture();
                return 0;
            case WM_GETDLGCODE: return DLGC_WANTALLKEYS;
            case WM_NCLBUTTONDOWN:
                if (wp == HTCAPTION && !IsWindowVisible(m_hwnd)) return 0; // no move loop for hidden windows
                break;
            case WM_MOUSELEAVE:
                // During a press the capture keeps the pointer; hover resolves on release.
                if (!m_pressed) UpdateHover(nullptr);
                return 0;
            case WM_MOUSEMOVE: return HandleMouseMove(wp, lp);
            case WM_LBUTTONDOWN:
            case WM_LBUTTONDBLCLK:
            case WM_RBUTTONDOWN:
            case WM_MBUTTONDOWN: return HandleButtonDown(msg, lp);
            case WM_LBUTTONUP:
            case WM_RBUTTONUP:
            case WM_MBUTTONUP: return HandleButtonUp(msg, lp);
            case WM_MOUSEWHEEL:
                if (HandleWheel(wp, lp)) return 0;
                break;
            case WM_SYSKEYDOWN:
            case WM_KEYDOWN:
            case WM_KEYUP:
            case WM_CHAR:
                if (HandleKey(msg, wp, lp)) return 0;
                break;
        }
        return !lifetime.expired() && m_hwnd ? DefWindowProcW(m_hwnd, msg, wp, lp) : 0;
    }

} // namespace exui
