#include "ui/imgui/screens/shell/ImGuiApp.h"
#include "ui/imgui/screens/shell/Appearance.h"
#include "ui/imgui/screens/shell/BorderlessWindow.h"
#include "ui/imgui/screens/shell/Compact.h"
#include "ui/imgui/screens/shell/Drop.h"
#include "ui/imgui/screens/shell/ImGuiAppCommon.h"
#include "ui/imgui/screens/shell/Logo.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Textures.h"
#include "ui/imgui/screens/shell/TrayPanel.h"
#include "ui/imgui/screens/launch/LogWindow.h"
#include "ui/imgui/screens/theme/ThemeRuntime.h"
#include "ui/imgui/theme/ThemeStyle.h"
#include "app/launch/Game.h"
#include "app/launch/GameLog.h"
#include "app/launch/ShortcutLaunch.h"
#include "app/system/Config.h"
#include "app/system/Platform.h"
#include "app/system/Services.h"

#include "ui/imgui/screens/shell/GfxApp.h"
#include "ui/imgui/gfx/FrameDigest.h"
#include "ui/imgui/gfx/GfxBackend.h"
#include "ui/imgui/gl/ShaderUtil.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/Notifications.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiIme.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"

#include <core/base/thread_pool.hpp>
#include <core/network/http_client.hpp>

#include "imgui.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace {

    HICON iconOf(int size) {
        std::vector<unsigned char> rgba = Logo::iconPixels(size, Appearance::systemFrameRunning());
        if (rgba.empty()) {
            return nullptr;
        }
        BITMAPV5HEADER header = {};
        header.bV5Size = sizeof(header);
        header.bV5Width = size;
        header.bV5Height = -size;
        header.bV5Planes = 1;
        header.bV5BitCount = 32;
        header.bV5Compression = BI_BITFIELDS;
        header.bV5RedMask = 0x00FF0000u;
        header.bV5GreenMask = 0x0000FF00u;
        header.bV5BlueMask = 0x000000FFu;
        header.bV5AlphaMask = 0xFF000000u;
        void* bits = nullptr;
        HDC screen = GetDC(nullptr);
        HBITMAP color = CreateDIBSection(screen, (BITMAPINFO*) &header, DIB_RGB_COLORS, &bits, nullptr, 0);
        ReleaseDC(nullptr, screen);
        if (color == nullptr || bits == nullptr) {
            return nullptr;
        }
        auto* out = (unsigned char*) bits;
        for (size_t i = 0; i < rgba.size(); i += 4) {
            out[i] = rgba[i + 2];
            out[i + 1] = rgba[i + 1];
            out[i + 2] = rgba[i];
            out[i + 3] = rgba[i + 3];
        }
        std::vector<unsigned char> zeros((size_t) ((size + 15) / 16) * 2 * size, 0);
        HBITMAP mask = CreateBitmap(size, size, 1, 1, zeros.data());
        ICONINFO info = {TRUE, 0, 0, mask, color};
        HICON icon = CreateIconIndirect(&info);
        DeleteObject(color);
        DeleteObject(mask);
        return icon;
    }

    struct WindowIcons {
        uint32_t accent = 0;
        int revision = -1;
        HICON big = nullptr;
        HICON compact = nullptr;

        void follow(BorderlessWindow& window) {
            uint32_t current = UiTheme::accent() | 0xFF000000u;
            if (current == accent && revision == Logo::iconRevision() && big != nullptr) {
                return;
            }
            revision = Logo::iconRevision();
            HICON nextBig = iconOf(GetSystemMetrics(SM_CXICON));
            HICON nextSmall = iconOf(GetSystemMetrics(SM_CXSMICON));
            if (nextBig == nullptr || nextSmall == nullptr) {
                if (nextBig != nullptr) {
                    DestroyIcon(nextBig);
                }
                if (nextSmall != nullptr) {
                    DestroyIcon(nextSmall);
                }
                accent = current;
                return;
            }
            window.setIcons(nextBig, nextSmall);
            LogWindow::setIcons(nextBig, nextSmall);
            release();
            big = nextBig;
            compact = nextSmall;
            accent = current;
        }

        void release() {
            if (big != nullptr) {
                DestroyIcon(big);
                big = nullptr;
            }
            if (compact != nullptr) {
                DestroyIcon(compact);
                compact = nullptr;
            }
        }
    };

    constexpr double MODAL_FRAME_MS = 1000.0 / 60.0;
    constexpr double MODAL_IDLE_MS = 100.0;

    bool foreground() {
        HWND active = GetForegroundWindow();
        DWORD process = 0;
        GetWindowThreadProcessId(active, &process);
        return active != nullptr && process == GetCurrentProcessId();
    }

    void idleUntil(std::chrono::steady_clock::time_point started, double frameMs) {
        double wait = frameMs - ImGuiAppCommon::sinceMs(started);
        if (wait >= 1.0) {
            MsgWaitForMultipleObjectsEx(0, nullptr, (DWORD) wait,
                                        QS_INPUT | QS_POSTMESSAGE | QS_SENDMESSAGE | QS_PAINT, MWMO_INPUTAVAILABLE);
        }
    }

    void sleepUntil(std::chrono::steady_clock::time_point started, double frameMs) {
        double wait = frameMs - ImGuiAppCommon::sinceMs(started);
        if (wait < 0.5) {
            return;
        }
        static HANDLE timer =
                CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        if (timer != nullptr) {
            LARGE_INTEGER due;
            due.QuadPart = -(LONGLONG) (wait * 10000.0);
            if (SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) {
                WaitForSingleObject(timer, (DWORD) wait + 5);
                return;
            }
        }
        Sleep((DWORD) wait);
    }

    double refreshMs(HWND hwnd) {
        HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFOEXW info = {};
        info.cbSize = sizeof(info);
        DEVMODEW mode = {};
        mode.dmSize = sizeof(mode);
        if (GetMonitorInfoW(monitor, &info) && EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode) &&
            mode.dmDisplayFrequency > 1) {
            return 1000.0 / mode.dmDisplayFrequency;
        }
        return 1000.0 / 60.0;
    }

    void releaseMemory() {
        HANDLE heaps[64];
        DWORD count = std::min<DWORD>(GetProcessHeaps(64, heaps), 64);
        for (DWORD i = 0; i < count; i++) {
            HeapCompact(heaps[i], 0);
        }
        SetProcessWorkingSetSizeEx(GetCurrentProcess(), (SIZE_T) -1, (SIZE_T) -1, 0);
    }

    bool storeWindow(const BorderlessWindow& window, float scale) {
        WINDOWPLACEMENT placement = {sizeof(placement)};
        if (!GetWindowPlacement(window.hwnd, &placement)) {
            return false;
        }
        const RECT& normal = placement.rcNormalPosition;
        SIZE extra = window.frameSize();
        bool maximized =
                IsZoomed(window.hwnd) || (IsIconic(window.hwnd) && (placement.flags & WPF_RESTORETOMAXIMIZED) != 0);
        return ImGuiAppCommon::storeWindowRect((normal.right - normal.left - extra.cx) / scale,
                                               (normal.bottom - normal.top - extra.cy) / scale, maximized);
    }
}

namespace ImGuiApp {

    int run(const std::string& pendingLaunch, bool headless) {
        using namespace ImGuiAppCommon;
        HeadlessLaunch headlessState(headless);
        SetProcessDPIAware();
        HDC screen = GetDC(nullptr);
        float dpiScale = GetDeviceCaps(screen, LOGPIXELSX) / 96.0f;
        ReleaseDC(nullptr, screen);

        float scale = dpiScale * Appearance::zoom() / 100.0f;
        BorderlessWindow window;
        window.resizable = true;
        window.framed = Appearance::systemFrameRunning();
        window.isDragArea = [&scale](int x, int y) { return MainWindow::isDragArea(x / scale, y / scale); };
        InitialWindow initial =
                initialWindow(GetSystemMetrics(SM_CXVIRTUALSCREEN) / scale, GetSystemMetrics(SM_CYVIRTUALSCREEN) / scale);
        std::string shownTitle = Appearance::windowTitle();
        LogWindow::setTitle(Platform::widen(shownTitle));
        if (!GfxApp::boot([&] {
                return window.create(Platform::widen(shownTitle), pixels(initial.width, scale),
                                     pixels(initial.height, scale));
            })) {
            return 1;
        }
        window.setVsync(true);
        window.setMinimumSize(pixels(MainWindow::MIN_WIDTH, scale), pixels(MainWindow::MIN_HEIGHT, scale));
        Platform::window = window.hwnd;
        Platform::claimLaunches();
        window.onCopyData = ShortcutLaunch::receive;
        TrayPanel panel(window);
        UiGfx::PresentGate presentGate;
        auto toFull = [&]() {
            presentGate.invalidate();
            panel.leave(true, pixels(MainWindow::MIN_WIDTH, scale), pixels(MainWindow::MIN_HEIGHT, scale));
        };
        panel.onOpenMain = toFull;
        panel.onQuit = [&window]() { window.close(); };
        panel.setTip(Platform::widen(shownTitle));
        window.onMessage = [&panel](UINT msg, WPARAM wParam, LPARAM lParam, LRESULT& result) {
            return panel.message(msg, wParam, lParam, result);
        };
        window.onSystemColorsChanged = []() { ThemeRuntime::notifySystemColorsChanged(); };
        if (Compact::stored()) {
            panel.enter(scale, false, initial.maximized);
        }
        auto reveal = [&]() {
            presentGate.invalidate();
            if (panel.active()) {
                panel.show();
            } else {
                window.show(initial.maximized);
            }
        };
        auto follow = [&]() {
            dispatchCompact(
                    [&] {
                        presentGate.invalidate();
                        panel.enter(scale, true);
                    },
                    toFull,
                    [&] {
                        presentGate.invalidate();
                        panel.hide();
                    },
                    [&] {
                        presentGate.invalidate();
                        panel.show();
                    });
        };

        initImGuiContext();
        window.initImGui();
        startSubsystems(pendingLaunch, headless);
        window.imguiContext = ImGui::GetCurrentContext();
        LogWindow::init(&window);
        Drop::attach(window.hwnd);
        bool shown = false;
        bool windowLight = false;
        WindowIcons icons;
        FramePacer pacer(refreshMs(window.hwnd));

        bool inFrame = false;
        bool wasFocused = false;
        int storedWidth = -1;
        int storedHeight = -1;
        bool storedMaximized = false;
        float storedScale = -1.0f;
        auto frame = [&]() -> bool {
            if (inFrame) {
                return false;
            }
            struct FrameGuard {
                bool& active;
                explicit FrameGuard(bool& active) : active(active) { active = true; }
                ~FrameGuard() { active = false; }
            } frameGuard(inFrame);
            syncThemeFrame();
            window.setCornerRadius((int) std::lround(ThemeStyle::current().windowRadius));
            float next = dpiScale * Appearance::zoom() / 100.0f;
            if (!window.preparingResize() && next != scale) {
                float layoutW = window.width / scale;
                float layoutH = window.height / scale;
                scale = next;
                if (panel.active()) {
                    panel.fit(scale);
                } else {
                    window.setMinimumSize(pixels(MainWindow::MIN_WIDTH, scale), pixels(MainWindow::MIN_HEIGHT, scale));
                    if (!window.maximized()) {
                        window.resize(pixels(std::max(MainWindow::MIN_WIDTH, layoutW), scale),
                                      pixels(std::max(MainWindow::MIN_HEIGHT, layoutH), scale));
                    }
                }
            }
            MainWindow::setSize(window.width / scale, window.height / scale, window.maximized());
            bool windowFocused = GetForegroundWindow() == window.hwnd;
            MainWindow::setFocused(windowFocused);

            window.makeCurrent();
            window.newFrame();
            if (window.preparingResize()) {
                ImGui::GetIO().DisplaySize = ImVec2((float) window.width, (float) window.height);
            }
            if (windowFocused && !wasFocused) {
                ImGui::GetIO().AddKeyEvent(ImGuiMod_Shift, (GetKeyState(VK_SHIFT) & 0x8000) != 0);
            }
            wasFocused = windowFocused;
            ImGui::NewFrame();
            UiState::beginFrame();
            pacer.noteInput();
            pollFrame();
            headlessState.pollOutcome([] { Platform::showWindow(); });
            renderUi(scale, panel.active());
            if (NewUi::caretFrame == NewUi::frameCounter) {
                window.setTextArea(NewUi::caretScreenX, NewUi::caretScreenY, NewUi::caretScreenH, UiIme::wanted());
            } else {
                window.clearTextArea();
            }

            ImGui::Render();
            ImDrawData* drawData = ImGui::GetDrawData();
            bool preparing = window.preparingResize();
            bool surfaceDirty = !preparing && window.consumeSurfaceDirty();
            UiGfx::FrameSignature sig = UiGfx::hashDrawData(drawData, window.width, window.height, 0.0f, 0.0f, 0.0f,
                                                            1.0f, window.activeCornerRadius());
            bool forcePresent = sig.forcePresent || !shown || surfaceDirty || preparing || window.mustDrawModal() ||
                    window.sizing() || UiGfx::sentinelArmed();
            bool presented = false;
            if (presentGate.shouldPresent(sig.digest, forcePresent)) {
                if (window.renderFrame(0.0f, 0.0f, 0.0f, 1.0f, drawData)) {
                    window.swap();
                    presented = true;
                } else {
                    presentGate.invalidate();
                }
            }
            if (preparing) {
                return presented;
            }
            if (presented) {
                presentGate.commitPresented(sig.digest);
                UiGfx::markFramePresented();
                panel.presented();
            }
            if (!shown) {
                shown = true;
                if (!headlessState.active) {
                    reveal();
                }
            }
            LogWindow::frame(scale);

            icons.follow(window);
            panel.setIcon(icons.compact);
            if (std::string title = Appearance::windowTitle(); title != shownTitle) {
                shownTitle = title;
                window.setTitle(Platform::widen(title));
                LogWindow::setTitle(Platform::widen(title));
                panel.setTip(Platform::widen(title));
            }
            if (UiTheme::isLight() != windowLight) {
                windowLight = UiTheme::isLight();
                window.setDarkMode(!windowLight);
            }

            applyWindowRequests(window);
            follow();
            bool curMax = window.maximized();
            if (!panel.active() && !window.sizing() &&
                (window.width != storedWidth || window.height != storedHeight || curMax != storedMaximized ||
                 scale != storedScale) &&
                IsWindowVisible(window.hwnd)) {
                storedWidth = window.width;
                storedHeight = window.height;
                storedMaximized = curMax;
                storedScale = scale;
                if (Appearance::rememberWindow() && storeWindow(window, scale)) {
                    Config::save();
                }
            }
            return presented;
        };
        auto lastModal = std::chrono::steady_clock::now() - std::chrono::seconds(1);
        int modalWidth = 0;
        int modalHeight = 0;
        window.onModalFrame = [&]() {
            if (inFrame) {
                return;
            }
            bool resized = window.width != modalWidth || window.height != modalHeight;
            double gap = UiState::animating() || Notifications::active() ? std::max(pacer.frameMs, MODAL_FRAME_MS)
                                                                         : MODAL_IDLE_MS;
            // A proposed size or resize handoff needs a complete frame immediately.
            // Only throttle modal timer frames when the size has not changed.
            if (!window.mustDrawModal() && !resized && sinceMs(lastModal) < gap) {
                return;
            }
            modalWidth = window.width;
            modalHeight = window.height;
            frame();
            lastModal = std::chrono::steady_clock::now();
        };
        CloseGuard closeGuard;
        auto finishClose = [&]() {
            if (Appearance::rememberWindow() && !panel.active() && IsWindowVisible(window.hwnd)) {
                storeWindow(window, scale);
            }
            panel.removeIcon();
            ShowWindow(window.hwnd, SW_HIDE);
        };
        window.onClose = [&]() { closeGuard.requestClose(finishClose); };

        auto trimAll = [&]() {
            Textures::gc();
            UiFont::compact(30);
            b_launcher_base::net::trim_idle_http_handles();
            b_launcher_base::thread_pool::trim_all_idle();
            window.trimMemory();
            releaseMemory();
        };
        while (window.pumpMessages() && !closeGuard.exiting) {
            Platform::clearMainLoopWake();
            if (closeGuard.poll(finishClose)) {
                continue;
            }
            GameLog::poll();
            if (window.minimized() || (shown && !headlessState.active && !IsWindowVisible(window.hwnd))) {
                presentGate.invalidate();
                pacer.onMinimized(trimAll);
                Services::poll();
                follow();
                LogWindow::frame(scale);
                DWORD waitMs = LogWindow::isOpen()      ? 16u
                        : closeGuard.closingRoom        ? 50u
                        : Game::running()               ? 250u
                                                        : 1000u;
                MsgWaitForMultipleObjectsEx(0, nullptr, waitMs, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                continue;
            }
            auto started = std::chrono::steady_clock::now();
            bool presented = frame();
            headlessState.afterFrame([&] { window.close(); }, reveal);
            pacer.pace(
                    started, foreground(), IsWindowVisible(window.hwnd) != FALSE, presented,
                    [&] { return refreshMs(window.hwnd); }, trimAll, sleepUntil, idleUntil);
        }

        window.onModalFrame = nullptr;
        window.onMessage = nullptr;
        Platform::window = nullptr;
        panel.removeIcon();
        MainWindow::save();
        Config::save();

        window.makeCurrent();
        LogWindow::shutdown();
        icons.release();
        shutdownSubsystems();
        window.makeCurrent();
        ShaderUtil::shutdown();
        window.imguiContext = nullptr;
        window.shutdownImGui();
        ImGui::DestroyContext();
        UiFont::shutdown();
        window.destroy();
        UiGfx::shutdown();
        return 0;
    }
}
