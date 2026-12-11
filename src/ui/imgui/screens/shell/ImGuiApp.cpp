#include "ui/imgui/screens/shell/ImGuiApp.h"
#include "ui/imgui/screens/shell/Appearance.h"
#include "ui/imgui/screens/shell/Background.h"
#include "ui/imgui/screens/theme/ThemeAssets.h"
#include "ui/imgui/screens/shell/BorderlessWindow.h"
#include "ui/imgui/screens/shell/Compact.h"
#include "ui/imgui/screens/shell/TrayPanel.h"
#include "app/system/Config.h"
#include "ui/imgui/screens/shell/Drop.h"
#include "app/launch/GameLog.h"
#include "ui/imgui/screens/home/Homepage.h"
#include "ui/imgui/screens/launch/LogWindow.h"
#include "app/launch/Game.h"
#include "app/launch/ShortcutLaunch.h"
#include "app/multiplayer/Multiplayer.h"
#include "app/system/Notices.h"
#include "ui/imgui/screens/shell/Logo.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/theme/ThemeFonts.h"
#include "ui/imgui/screens/theme/ThemeSounds.h"
#include "ui/imgui/screens/theme/ThemeRuntime.h"
#include "ui/imgui/screens/theme/ThemeEffects.h"
#include "ui/imgui/screens/theme/ThemeCatalog.h"
#include "ui/imgui/screens/theme/ThemeImport.h"
#include "ui/imgui/screens/theme/ThemeShaders.h"
#include "ui/imgui/theme/ThemeStyle.h"
#include "ui/imgui/screens/shell/Page.h"
#include "app/system/Platform.h"
#include "app/system/Services.h"

#include "ui/imgui/gl/ShaderUtil.h"
#include "ui/imgui/gl/UiGL.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiIme.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiImages.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/screens/shell/SvgPath.h"
#include "ui/imgui/screens/shell/Textures.h"
#include "ui/imgui/panel/Notifications.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"

#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_win32.h"

#include <core/base/json.hpp>
#include <GL/gl.h>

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

    constexpr double BACKGROUND_FRAME_MS = 1000.0 / 30.0;
    constexpr double IDLE_FRAME_MS = 100.0;
    constexpr double ROOM_CLOSE_MS = 10000.0;
    constexpr double INPUT_GRACE_MS = 600.0;
    constexpr double MODAL_FRAME_MS = 1000.0 / 60.0;
    constexpr double MODAL_IDLE_MS = 100.0;

    bool foreground() {
        HWND active = GetForegroundWindow();
        DWORD process = 0;
        GetWindowThreadProcessId(active, &process);
        return active != nullptr && process == GetCurrentProcessId();
    }

    double sinceMs(std::chrono::steady_clock::time_point started) {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    }

    void idleUntil(std::chrono::steady_clock::time_point started, double frameMs) {
        double wait = frameMs - sinceMs(started);
        if (wait >= 1.0) {
            MsgWaitForMultipleObjectsEx(0, nullptr, (DWORD) wait, QS_INPUT | QS_POSTMESSAGE | QS_SENDMESSAGE,
                                        MWMO_INPUTAVAILABLE);
        }
    }

    void sleepUntil(std::chrono::steady_clock::time_point started, double frameMs) {
        double wait = frameMs - sinceMs(started);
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

    void holdUntil(std::chrono::steady_clock::time_point started, double frameMs) {
        if (sinceMs(started) < frameMs * 0.75) {
            sleepUntil(started, frameMs - 0.3);
        }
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

    bool interacted() {
        ImGuiIO& io = ImGui::GetIO();
        if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f || io.MouseWheel != 0.0f || io.MouseWheelH != 0.0f ||
            io.InputQueueCharacters.Size > 0) {
            return true;
        }
        for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_NamedKey_END; key++) {
            if (ImGui::IsKeyDown((ImGuiKey) key)) {
                return true;
            }
        }
        return false;
    }

    int pixels(float layout, float scale) {
        return (int) (layout * scale + 0.5f);
    }

    float storedSize(const char* key, float fallback) {
        const nlohmann::json& doc = Config::data();
        if (auto it = doc.find(key); it != doc.end() && it->is_number()) {
            float size = it->get<float>();
            if (std::isfinite(size)) return std::max(fallback, size);
        }
        return fallback;
    }

    bool storedMaximized() {
        return b_launcher_base::json_bool(Config::data(), "windowMaximized");
    }

    bool storeWindow(const BorderlessWindow& window, float scale) {
        WINDOWPLACEMENT placement = {sizeof(placement)};
        if (!GetWindowPlacement(window.hwnd, &placement)) {
            return false;
        }
        const RECT& normal = placement.rcNormalPosition;
        SIZE extra = window.frameSize();
        float w = std::round(std::max(MainWindow::MIN_WIDTH, (normal.right - normal.left - extra.cx) / scale));
        float h = std::round(std::max(MainWindow::MIN_HEIGHT, (normal.bottom - normal.top - extra.cy) / scale));
        bool maximized =
                IsZoomed(window.hwnd) || (IsIconic(window.hwnd) && (placement.flags & WPF_RESTORETOMAXIMIZED) != 0);
        nlohmann::json& doc = Config::data();
        auto matches = [&](const char* key, const auto& value) {
            auto found = doc.find(key);
            return found != doc.end() && *found == value;
        };
        if (matches("windowWidth", w) && matches("windowHeight", h) && matches("windowMaximized", maximized)) {
            return false;
        }
        doc["windowWidth"] = w;
        doc["windowHeight"] = h;
        doc["windowMaximized"] = maximized;
        return true;
    }
}

namespace ImGuiApp {

    int run(const std::string& pendingLaunch, bool headless) {
        bool launchSent = false;
        bool launchFailed = false;
        SetProcessDPIAware();
        HDC screen = GetDC(nullptr);
        float dpiScale = GetDeviceCaps(screen, LOGPIXELSX) / 96.0f;
        ReleaseDC(nullptr, screen);

        float scale = dpiScale * Appearance::zoom() / 100.0f;
        BorderlessWindow window;
        window.resizable = true;
        window.framed = Appearance::systemFrameRunning();
        window.isDragArea = [&scale](int x, int y) { return MainWindow::isDragArea(x / scale, y / scale); };
        bool remember = Appearance::rememberWindow();
        float startW = std::min(remember ? storedSize("windowWidth", MainWindow::MIN_WIDTH) : MainWindow::MIN_WIDTH,
                                std::max(MainWindow::MIN_WIDTH, GetSystemMetrics(SM_CXVIRTUALSCREEN) / scale));
        float startH = std::min(remember ? storedSize("windowHeight", MainWindow::MIN_HEIGHT) : MainWindow::MIN_HEIGHT,
                                std::max(MainWindow::MIN_HEIGHT, GetSystemMetrics(SM_CYVIRTUALSCREEN) / scale));
        bool startMaximized = remember && storedMaximized();
        std::string shownTitle = Appearance::windowTitle();
        LogWindow::setTitle(Platform::widen(shownTitle));
        if (!window.create(Platform::widen(shownTitle), pixels(startW, scale), pixels(startH, scale))) {
            return 1;
        }
        window.setVsync(true);
        window.setMinimumSize(pixels(MainWindow::MIN_WIDTH, scale), pixels(MainWindow::MIN_HEIGHT, scale));
        Platform::window = window.hwnd;
        Platform::claimLaunches();
        window.onCopyData = ShortcutLaunch::receive;
        TrayPanel panel(window);
        auto toFull = [&]() {
            panel.leave(true, pixels(MainWindow::MIN_WIDTH, scale), pixels(MainWindow::MIN_HEIGHT, scale));
        };
        panel.onOpenMain = toFull;
        panel.onQuit = [&window]() { window.close(); };
        panel.setTip(Platform::widen(shownTitle));
        window.onMessage = [&panel](UINT msg, WPARAM wParam, LPARAM lParam, LRESULT& result) {
            return panel.message(msg, wParam, lParam, result);
        };
        if (Compact::stored()) {
            panel.enter(scale, false, startMaximized);
        }
        auto reveal = [&]() {
            if (panel.active()) {
                panel.show();
            } else {
                window.show(startMaximized);
            }
        };
        auto follow = [&]() {
            bool compact = false;
            if (Compact::takeRequest(compact)) {
                if (compact) {
                    panel.enter(scale, true);
                } else {
                    toFull();
                }
            }
            if (Compact::takeDismiss()) {
                panel.hide();
            }
            if (Compact::takeReveal()) {
                panel.show();
            }
        };

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGui::GetIO().IniFilename = nullptr;
        ImGui_ImplWin32_InitForOpenGL(window.hwnd);
        ImGui_ImplOpenGL3_Init("#version 130");
        UiGL::load();
        UiFont::init();
        Appearance::load();
        ThemeShaders::startup();
        MainWindow::init();
        Services::start();
        if (!pendingLaunch.empty()) {
            ShortcutLaunch::request(pendingLaunch, headless);
        }
        window.imguiContext = ImGui::GetCurrentContext();
        LogWindow::init(&window);
        Drop::attach(window.hwnd);
        bool shown = false;
        bool windowLight = false;
        WindowIcons icons;
        auto lastInput = std::chrono::steady_clock::now();
        auto lastCompact = std::chrono::steady_clock::now();
        bool released = false;
        double frameMs = refreshMs(window.hwnd);
        int framesSinceRefresh = 0;

        auto frame = [&]() {
            ThemeRuntime::commit();
            ThemeFonts::sync();
            ThemeSounds::sync();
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

            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplWin32_NewFrame();
            if (window.preparingResize()) {
                ImGui::GetIO().DisplaySize = ImVec2((float) window.width, (float) window.height);
            }
            ImGui::NewFrame();
            UiState::beginFrame();
            if (interacted()) {
                lastInput = std::chrono::steady_clock::now();
            }
            Services::poll();
            Background::poll();
            ThemeAssets::poll();
            ThemeShaders::frame();
            ThemeImport::poll();
            ThemeCatalog::poll();
            ThemeEffects::frame();
            Logo::poll();
            Homepage::poll();
            if (std::optional<ShortcutLaunch::Outcome> outcome = ShortcutLaunch::take()) {
                launchSent = outcome->launched;
                launchFailed = !outcome->launched;
                if (!outcome->launched && outcome->quiet && !headless) {
                    Platform::showWindow();
                }
            }
            UiRender::uiScale = scale / (float) UiRender::guiScale();
            UiRender::begin(ImGui::GetForegroundDrawList());
            NewUi::render(panel.active() ? Compact::draw : MainWindow::draw);
            Page::forgetHidden();
            UiRender::end();
            if (NewUi::caretFrame == NewUi::frameCounter) {
                window.setTextArea(NewUi::caretScreenX, NewUi::caretScreenY, NewUi::caretScreenH, UiIme::wanted());
            } else {
                window.clearTextArea();
            }

            ImGui::Render();
            glViewport(0, 0, window.width, window.height);
            glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            window.swap();
            if (window.preparingResize()) {
                return;
            }
            panel.presented();
            if (!shown) {
                shown = true;
                if (!headless) {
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

            if (MainWindow::minimizeRequested) {
                MainWindow::minimizeRequested = false;
                window.minimize();
            }
            if (MainWindow::maximizeRequested) {
                MainWindow::maximizeRequested = false;
                window.toggleMaximize();
            }
            if (MainWindow::closeRequested) {
                MainWindow::closeRequested = false;
                window.close();
            }
            follow();
            if (Appearance::rememberWindow() && !panel.active() && IsWindowVisible(window.hwnd) && !window.sizing() &&
                storeWindow(window, scale)) {
                Config::save();
            }
        };
        auto lastModal = std::chrono::steady_clock::now() - std::chrono::seconds(1);
        int modalWidth = 0;
        int modalHeight = 0;
        window.onModalFrame = [&]() {
            bool resized = window.width != modalWidth || window.height != modalHeight;
            double gap =
                    UiState::animating() || Notifications::active() ? std::max(frameMs, MODAL_FRAME_MS) : MODAL_IDLE_MS;
            // A proposed size needs a complete frame before the native sizing
            // loop moves the window. Only throttle frames with no resize.
            if (!window.preparingResize() && !resized && sinceMs(lastModal) < gap) {
                return;
            }
            modalWidth = window.width;
            modalHeight = window.height;
            frame();
            lastModal = std::chrono::steady_clock::now();
        };
        bool closingRoom = false;
        bool exiting = false;
        auto closingSince = std::chrono::steady_clock::now();
        auto finishClose = [&]() {
            closingRoom = false;
            if (Appearance::rememberWindow() && !panel.active() && IsWindowVisible(window.hwnd)) {
                storeWindow(window, scale);
            }
            panel.removeIcon();
            ShowWindow(window.hwnd, SW_HIDE);
            exiting = true;
        };
        window.onClose = [&]() {
            if (!closingRoom && Multiplayer::active()) {
                closingRoom = true;
                closingSince = std::chrono::steady_clock::now();
                Multiplayer::leave();
                Notices::add(Notices::Kind::Info, "正在关闭房间，关闭后启动器会退出", 4000);
                return;
            }
            finishClose();
        };

        while (window.pumpMessages() && !exiting) {
            if (closingRoom &&
                (Multiplayer::state().role == Multiplayer::Role::None || sinceMs(closingSince) > ROOM_CLOSE_MS)) {
                finishClose();
                continue;
            }
            GameLog::poll();
            if (window.minimized() || (shown && !headless && !IsWindowVisible(window.hwnd))) {
                if (!released) {
                    released = true;
                    releaseMemory();
                }
                Services::poll();
                follow();
                LogWindow::frame(scale);
                Sleep(LogWindow::isOpen() ? 15 : 10);
                continue;
            }
            auto started = std::chrono::steady_clock::now();
            frame();
            // Another launcher process showed the window during a headless launch, so keep it open.
            if (ShortcutLaunch::takeShown() && headless) {
                headless = false;
                Game::setQuiet(false);
            }
            if (headless) {
                if (launchSent && Game::running()) {
                    headless = false;
                    window.close();
                } else if (launchFailed || (launchSent && !Game::active())) {
                    headless = false;
                    Game::setQuiet(false);
                    reveal();
                }
            }
            if (sinceMs(lastInput) > 20000.0 && sinceMs(lastCompact) > 180000.0) {
                lastCompact = std::chrono::steady_clock::now();
                UiFont::compact();
            }
            if (foreground()) {
                released = false;
            } else if (!released && sinceMs(lastInput) > 30000.0) {
                released = true;
                releaseMemory();
            }
            if (++framesSinceRefresh >= 120) {
                framesSinceRefresh = 0;
                frameMs = refreshMs(window.hwnd);
            }
            bool lively = UiState::animating() || Notifications::active() || sinceMs(lastInput) < INPUT_GRACE_MS ||
                    Game::preparing();
            double themeMs = ThemeRuntime::frameInterval(foreground(), IsWindowVisible(window.hwnd) != FALSE);
            if (lively && foreground()) {
                holdUntil(started, frameMs);
            } else if (themeMs > 0.0) {
                sleepUntil(started, std::max(frameMs, themeMs));
            } else {
                sleepUntil(started, BACKGROUND_FRAME_MS);
                if (!lively) {
                    idleUntil(started, IDLE_FRAME_MS);
                }
            }
        }

        window.onModalFrame = nullptr;
        window.onMessage = nullptr;
        Platform::window = nullptr;
        panel.removeIcon();
        MainWindow::save();
        Config::save();

        if (window.deviceContext != nullptr && window.glContext != nullptr) {
            wglMakeCurrent(window.deviceContext, window.glContext);
        }
        LogWindow::shutdown();
        icons.release();
        UiSound::shutdown();
        UiImages::shutdown();
        Homepage::shutdown();
        Background::shutdown();
        ThemeAssets::shutdown();
        ThemeShaders::shutdown();
        ThemeImport::shutdown();
        ThemeCatalog::shutdown();
        Logo::shutdown();
        SvgPath::shutdown();
        Textures::shutdown();
        Services::stop();
        if (window.deviceContext != nullptr && window.glContext != nullptr) {
            wglMakeCurrent(window.deviceContext, window.glContext);
        }
        ShaderUtil::shutdown();
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        UiFont::shutdown();
        window.destroy();
        return 0;
    }
}
