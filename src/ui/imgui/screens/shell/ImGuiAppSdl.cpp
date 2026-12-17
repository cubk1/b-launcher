#include "ui/imgui/screens/shell/ImGuiApp.h"
#include "ui/imgui/screens/shell/Appearance.h"
#include "ui/imgui/screens/shell/Compact.h"
#include "ui/imgui/screens/shell/Drop.h"
#include "ui/imgui/screens/shell/ImGuiAppCommon.h"
#include "ui/imgui/screens/shell/Logo.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/SdlWindow.h"
#include "ui/imgui/screens/shell/Textures.h"
#include "ui/imgui/screens/launch/LogWindow.h"
#include "ui/imgui/theme/ThemeStyle.h"
#include "app/instances/Drops.h"
#include "app/launch/Game.h"
#include "app/launch/GameLog.h"
#include "app/system/Config.h"
#include "app/system/Platform.h"
#include "app/system/Services.h"

#include "ui/imgui/screens/shell/GfxApp.h"
#include "ui/imgui/gfx/FrameDigest.h"
#include "ui/imgui/gfx/GfxBackend.h"
#include "ui/imgui/gl/ShaderUtil.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"

#include <core/base/i18n.hpp>
#include <core/base/thread_pool.hpp>
#include <core/network/http_client.hpp>

#include "imgui.h"

#include <SDL3/SDL.h>

#if defined(__GLIBC__)
#include <malloc.h>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace {

    constexpr int ICON_SIZE = 64;

    void idleUntil(std::chrono::steady_clock::time_point started, double frameMs) {
        double wait = frameMs - ImGuiAppCommon::sinceMs(started);
        if (wait >= 1.0) {
            SDL_WaitEventTimeout(nullptr, (Sint32) wait);
        }
    }

    void sleepUntil(std::chrono::steady_clock::time_point started, double frameMs) {
        double wait = frameMs - ImGuiAppCommon::sinceMs(started);
        if (wait >= 0.5) {
            SDL_DelayPrecise((Uint64) (wait * 1000000.0));
        }
    }

    void releaseMemory() {
#if defined(__GLIBC__)
        malloc_trim(0);
#endif
    }

    bool storeWindow(const SdlWindow& window, float scale) {
        bool maximized = window.maximized();
        if (maximized || window.minimized()) {
            return ImGuiAppCommon::storeWindowMaximized(maximized);
        }
        return ImGuiAppCommon::storeWindowRect(window.width / scale, window.height / scale, false);
    }

    float displayScale() {
        float scale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
        return scale > 0.0f ? scale : 1.0f;
    }

    SDL_Rect usableArea() {
        SDL_Rect area{0, 0, 1280, 800};
        SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &area);
        return area;
    }

    class TrayPanel {
    public:
        explicit TrayPanel(SdlWindow& window) : window(window) {}
        ~TrayPanel() {
            removeTray();
        }
        TrayPanel(const TrayPanel&) = delete;
        TrayPanel& operator=(const TrayPanel&) = delete;

        std::atomic<bool> showWanted{false};
        std::atomic<bool> mainWanted{false};
        std::atomic<bool> quitWanted{false};

        bool active() const {
            return on;
        }

        bool opaque() const {
            return on && savedFramed;
        }

        void enter(float layoutScale, bool reveal, bool maximized) {
            if (on || window.window == nullptr) {
                return;
            }
            scale = layoutScale;
            savedMaximized = maximized || window.maximized();
            savedFramed = window.framed;
            if (window.maximized()) {
                savedW = ImGuiAppCommon::pixels(ImGuiAppCommon::storedSize("windowWidth", MainWindow::MIN_WIDTH), scale);
                savedH = ImGuiAppCommon::pixels(ImGuiAppCommon::storedSize("windowHeight", MainWindow::MIN_HEIGHT), scale);
                SDL_RestoreWindow(window.window);
            } else {
                savedW = window.width;
                savedH = window.height;
            }
            SDL_GetWindowPosition(window.window, &savedX, &savedY);
            window.hide();
            window.resizable = false;
            SDL_SetWindowResizable(window.window, false);
            if (window.framed) {
                window.framed = false;
                SDL_SetWindowBordered(window.window, false);
            }
            SDL_SetWindowAlwaysOnTop(window.window, true);
            on = true;
            Compact::setActive(true);
            addTray();
            place();
            if (reveal) {
                window.raise();
            }
        }

        void leave(int minWidth, int minHeight) {
            if (!on || window.window == nullptr) {
                return;
            }
            on = false;
            Compact::setActive(false);
            removeTray();
            window.hide();
            SDL_SetWindowAlwaysOnTop(window.window, false);
            if (savedFramed) {
                window.framed = true;
                SDL_SetWindowBordered(window.window, true);
            }
            window.resizable = true;
            SDL_SetWindowResizable(window.window, true);
            window.resize(savedW, savedH);
            window.setMinimumSize(minWidth, minHeight);
            SDL_SetWindowPosition(window.window, savedX, savedY);
            window.show(savedMaximized);
        }

        void show() {
            if (on) {
                place();
                window.raise();
            }
        }

        void hide() {
            if (on && window.visible()) {
                window.hide();
                Compact::hidden();
            }
        }

        void focusLost() {
            if (tray != nullptr) {
                hide();
            }
        }

        void fit(float layoutScale) {
            scale = layoutScale;
            if (on) {
                place();
            }
        }

        void setIcon(const std::vector<unsigned char>& rgba) {
            icon = rgba;
            if (tray == nullptr) {
                return;
            }
            if (SDL_Surface* surface = iconSurface()) {
                SDL_SetTrayIcon(tray, surface);
                SDL_DestroySurface(surface);
            }
        }

        void setTip(const std::string& text) {
            tip = text;
            if (tray != nullptr) {
                SDL_SetTrayTooltip(tray, tip.c_str());
            }
        }

        void removeTray() {
            if (tray != nullptr) {
                SDL_DestroyTray(tray);
                tray = nullptr;
            }
        }

        void refreshLanguage() {
            if (tray != nullptr) {
                removeTray();
                addTray();
            }
        }

    private:
        SDL_Surface* iconSurface() {
            if (icon.size() < (size_t) ICON_SIZE * ICON_SIZE * 4) {
                return nullptr;
            }
            return SDL_CreateSurfaceFrom(ICON_SIZE, ICON_SIZE, SDL_PIXELFORMAT_RGBA32, icon.data(), ICON_SIZE * 4);
        }

        void entry(SDL_TrayMenu* menu, const char* label, SDL_TrayCallback callback) {
            if (SDL_TrayEntry* item = SDL_InsertTrayEntryAt(menu, -1, label, SDL_TRAYENTRY_BUTTON)) {
                SDL_SetTrayEntryCallback(item, callback, this);
            }
        }

        void addTray() {
            if (tray != nullptr) {
                return;
            }
            SDL_Surface* surface = iconSurface();
            tray = SDL_CreateTray(surface, tip.c_str());
            if (surface != nullptr) {
                SDL_DestroySurface(surface);
            }
            SDL_TrayMenu* menu = tray != nullptr ? SDL_CreateTrayMenu(tray) : nullptr;
            if (menu == nullptr) {
                return;
            }
            std::string showLabel(I18n::tr("tray.show_panel"));
            std::string mainLabel(I18n::tr("tray.open_main"));
            std::string quitLabel(I18n::tr("tray.quit"));
            entry(menu, showLabel.c_str(), [](void* self, SDL_TrayEntry*) { ((TrayPanel*) self)->showWanted = true; });
            entry(menu, mainLabel.c_str(), [](void* self, SDL_TrayEntry*) { ((TrayPanel*) self)->mainWanted = true; });
            SDL_InsertTrayEntryAt(menu, -1, nullptr, 0);
            entry(menu, quitLabel.c_str(), [](void* self, SDL_TrayEntry*) { ((TrayPanel*) self)->quitWanted = true; });
        }

        void place() {
            SDL_DisplayID display = SDL_GetDisplayForWindow(window.window);
            if (display == 0) {
                display = SDL_GetPrimaryDisplay();
            }
            SDL_Rect usable{0, 0, 1280, 800};
            SDL_Rect bounds{0, 0, 1280, 800};
            SDL_GetDisplayUsableBounds(display, &usable);
            SDL_GetDisplayBounds(display, &bounds);
            window.resize(ImGuiAppCommon::pixels(Compact::WIDTH, scale), ImGuiAppCommon::pixels(Compact::HEIGHT, scale));
            float density = std::max(0.01f, window.density());
            int w = (int) (window.width / density + 0.5f);
            int h = (int) (window.height / density + 0.5f);
            const int gap = 12;
            bool top = usable.y > bounds.y || usable.y + usable.h >= bounds.y + bounds.h;
            int x = std::max(usable.x, usable.x + usable.w - w - gap);
            int y = top ? usable.y + gap : std::max(usable.y, usable.y + usable.h - h - gap);
            SDL_SetWindowPosition(window.window, x, y);
        }

        SdlWindow& window;
        SDL_Tray* tray = nullptr;
        bool on = false;
        float scale = 1.0f;
        int savedX = 0;
        int savedY = 0;
        int savedW = 0;
        int savedH = 0;
        bool savedMaximized = false;
        bool savedFramed = false;
        std::vector<unsigned char> icon;
        std::string tip;
    };
}

namespace ImGuiApp {

    int run(const std::string& pendingLaunch, bool headless) {
        using namespace ImGuiAppCommon;
        HeadlessLaunch headlessState(headless);
        SDL_SetHint(SDL_HINT_APP_ID, "b-launcher");
        SDL_SetHint(SDL_HINT_VIDEO_X11_NET_WM_BYPASS_COMPOSITOR, "0");
        SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
#if defined(__APPLE__) && defined(SDL_HINT_MAC_SCROLL_MOMENTUM)
        SDL_SetHint(SDL_HINT_MAC_SCROLL_MOMENTUM, "1");
#endif
        if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
            return 1;
        }
        float dpiScale = displayScale();
        float scale = dpiScale * Appearance::zoom() / 100.0f;
        SdlWindow window;
        window.resizable = true;
        window.framed = Appearance::systemFrameRunning();
        window.isDragArea = [&scale](int x, int y) { return MainWindow::isDragArea(x / scale, y / scale); };
        SDL_Rect area = usableArea();
        InitialWindow initial = initialWindow(area.w * dpiScale / scale, area.h * dpiScale / scale);
        std::string shownTitle = Appearance::windowTitle();
        LogWindow::setTitle(Platform::widen(shownTitle));
        if (!GfxApp::boot([&] {
                return window.create(shownTitle, pixels(initial.width, scale), pixels(initial.height, scale));
            })) {
            SDL_Quit();
            return 1;
        }
        if (window.displayScale() != dpiScale) {
            dpiScale = window.displayScale();
            scale = dpiScale * Appearance::zoom() / 100.0f;
            window.resize(pixels(initial.width, scale), pixels(initial.height, scale));
        }
        window.makeCurrent();
        window.setVsync(true);
        window.setMinimumSize(pixels(MainWindow::MIN_WIDTH, scale), pixels(MainWindow::MIN_HEIGHT, scale));
        Platform::window = window.window;
        Platform::claimLaunches();
        window.onDrop = [](std::vector<std::filesystem::path> files, int x, int y) {
            Drops::dropped(std::move(files), x, y);
        };
        window.onDragOver = [](bool inside, int x, int y) { Drops::hover(inside, x, y); };
        window.onDropText = [](const std::string& text) { Drops::droppedText(text); };
        TrayPanel panel(window);
        UiGfx::PresentGate presentGate;
        panel.setTip(shownTitle);
        panel.setIcon(Logo::iconPixels(ICON_SIZE, Appearance::systemFrameRunning()));
        window.onFocusLost = [&panel]() { panel.focusLost(); };
        auto toFull = [&]() {
            presentGate.invalidate();
            panel.leave(pixels(MainWindow::MIN_WIDTH, scale), pixels(MainWindow::MIN_HEIGHT, scale));
        };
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
                        panel.enter(scale, true, false);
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
        Drop::attach(window.window);
        bool shown = false;
        uint32_t iconAccent = 0;
        int iconRevision = -1;
        uint64_t trayLocaleGen = I18n::generation();
        FramePacer pacer(window.refreshMs());
        bool wasFocused = false;
        int storedWidth = -1;
        int storedHeight = -1;
        bool storedMaximized = false;
        float storedScale = -1.0f;

        auto frame = [&]() -> bool {
            syncThemeFrame();
            float next = window.displayScale() * Appearance::zoom() / 100.0f;
            if (next != scale) {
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
            bool windowFocused = window.focused();
            MainWindow::setFocused(windowFocused);
            bool opaque = window.framed || window.maximized() || panel.opaque() || !window.supportsAlphaComposition();
            MainWindow::cornerRadius = opaque ? 0.0f : ThemeStyle::current().windowRadius;

            window.makeCurrent();
            window.newFrame();
            if (windowFocused && !wasFocused) {
                ImGui::GetIO().AddKeyEvent(ImGuiMod_Shift, (SDL_GetModState() & SDL_KMOD_SHIFT) != 0);
            }
            wasFocused = windowFocused;
            ImGui::NewFrame();
            UiState::beginFrame();
            pacer.noteInput();
            pollFrame();
            headlessState.pollOutcome([&] { window.raise(); });
            renderUi(scale, panel.active());

            ImGui::Render();
            window.setTyping(!NewUi::textEditing.empty() || !UiInput::focused.empty());
            if (NewUi::caretFrame == NewUi::frameCounter) {
                window.setTextArea(NewUi::caretScreenX, NewUi::caretScreenY, NewUi::caretScreenH);
            } else {
                window.clearTextArea();
            }
            float clearA = opaque ? 1.0f : 0.0f;
            ImDrawData* drawData = ImGui::GetDrawData();
            bool surfaceDirty = window.consumeSurfaceDirty();
            UiGfx::FrameSignature sig = UiGfx::hashDrawData(drawData, window.width, window.height, 0.0f, 0.0f, 0.0f,
                                                            clearA, (int) std::lround(MainWindow::cornerRadius));
            bool forcePresent = sig.forcePresent || !shown || surfaceDirty || UiGfx::sentinelArmed();
            bool presented = false;
            if (presentGate.shouldPresent(sig.digest, forcePresent)) {
                if (window.renderFrame(0.0f, 0.0f, 0.0f, clearA, drawData)) {
                    window.swap();
                    presentGate.commitPresented(sig.digest);
                    UiGfx::markFramePresented();
                    presented = true;
                } else {
                    presentGate.invalidate();
                }
            }
            if (!shown) {
                shown = true;
                if (!headlessState.active) {
                    reveal();
                }
            }
            LogWindow::frame(scale);

            uint32_t accent = UiTheme::accent() | 0xFF000000u;
            if (accent != iconAccent || Logo::iconRevision() != iconRevision) {
                iconAccent = accent;
                iconRevision = Logo::iconRevision();
                std::vector<unsigned char> rgba = Logo::iconPixels(ICON_SIZE, Appearance::systemFrameRunning());
                window.setIcon(rgba, ICON_SIZE);
                panel.setIcon(rgba);
                LogWindow::setIcons(nullptr, nullptr);
            }
            if (uint64_t localeGen = I18n::generation(); localeGen != trayLocaleGen) {
                trayLocaleGen = localeGen;
                panel.refreshLanguage();
            }
            if (std::string title = Appearance::windowTitle(); title != shownTitle) {
                shownTitle = title;
                window.setTitle(title);
                LogWindow::setTitle(Platform::widen(title));
                panel.setTip(title);
            }

            applyWindowRequests(window);
            follow();
            bool curMax = window.maximized();
            if (!panel.active() &&
                (window.width != storedWidth || window.height != storedHeight || curMax != storedMaximized ||
                 scale != storedScale) &&
                window.visible()) {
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
        CloseGuard closeGuard;
        auto finishClose = [&]() {
            if (Appearance::rememberWindow() && !panel.active() && window.visible()) {
                storeWindow(window, scale);
            }
            panel.removeTray();
            window.hide();
        };
        window.onClose = [&]() { closeGuard.requestClose(finishClose); };

        if (Compact::stored()) {
            panel.enter(scale, false, initial.maximized);
        }
        auto trimAll = [&]() {
            Textures::gc();
            UiFont::compact(30);
            b_launcher_base::net::trim_idle_http_handles();
            b_launcher_base::thread_pool::trim_all_idle();
            if (window.surface) {
                window.surface->trimMemory();
            }
            releaseMemory();
        };
        while (window.pumpMessages() && !closeGuard.exiting) {
            Platform::clearMainLoopWake();
            if (panel.showWanted.exchange(false)) {
                panel.show();
            }
            if (panel.mainWanted.exchange(false)) {
                toFull();
            }
            if (panel.quitWanted.exchange(false) && window.onClose) {
                window.onClose();
                continue;
            }
            if (closeGuard.poll(finishClose)) {
                continue;
            }
            GameLog::poll();
            if (window.minimized() || (shown && !headlessState.active && !window.visible())) {
                presentGate.invalidate();
                pacer.onMinimized(trimAll);
                Services::poll();
                follow();
                LogWindow::frame(scale);
                Sint32 waitMs = LogWindow::isOpen()      ? 16
                        : closeGuard.closingRoom         ? 50
                        : Game::running()                ? 250
                                                         : 1000;
                SDL_WaitEventTimeout(nullptr, waitMs);
                continue;
            }
            auto started = std::chrono::steady_clock::now();
            bool presented = frame();
            headlessState.afterFrame([&] { window.close(); }, reveal);
            pacer.pace(
                    started, window.focused(), window.visible(), presented, [&] { return window.refreshMs(); }, trimAll,
                    sleepUntil, idleUntil);
        }

        window.onFocusLost = nullptr;
        Platform::window = nullptr;
        panel.removeTray();
        MainWindow::save();
        Config::save();

        window.makeCurrent();
        LogWindow::shutdown();
        shutdownSubsystems();
        window.makeCurrent();
        ShaderUtil::shutdown();
        window.imguiContext = nullptr;
        window.shutdownImGui();
        ImGui::DestroyContext();
        UiFont::shutdown();
        window.destroy();
        UiGfx::shutdown();
        SDL_Quit();
        return 0;
    }
}
