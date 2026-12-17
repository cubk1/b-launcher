#pragma once

#include "ui/imgui/screens/shell/Compact.h"
#include "ui/imgui/screens/shell/MainWindow.h"

#include <chrono>
#include <functional>
#include <string>

namespace ImGuiAppCommon {

    inline constexpr double BACKGROUND_FRAME_MS = 1000.0 / 30.0;
    inline constexpr double IDLE_FRAME_MS = 1000.0;
    inline constexpr double ROOM_CLOSE_MS = 10000.0;
    inline constexpr double INPUT_GRACE_MS = 600.0;

    double sinceMs(std::chrono::steady_clock::time_point started);
    bool interacted();
    int pixels(float layout, float scale);

    float storedSize(const char* key, float fallback);
    bool storedMaximized();

    struct InitialWindow {
        float width = MainWindow::MIN_WIDTH;
        float height = MainWindow::MIN_HEIGHT;
        bool maximized = false;
    };
    InitialWindow initialWindow(float maxLayoutW, float maxLayoutH);
    bool storeWindowRect(float layoutW, float layoutH, bool maximized);
    bool storeWindowMaximized(bool maximized);

    void initImGuiContext();
    void startSubsystems(const std::string& pendingLaunch, bool headless);
    void syncThemeFrame();
    void pollFrame();
    void renderUi(float scale, bool compactActive);
    void shutdownSubsystems();

    template <class Window>
    void applyWindowRequests(Window& window) {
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
    }

    template <class EnterFn, class LeaveFn, class DismissFn, class RevealFn>
    void dispatchCompact(EnterFn&& onEnter, LeaveFn&& onLeave, DismissFn&& onDismiss, RevealFn&& onReveal) {
        bool compact = false;
        if (Compact::takeRequest(compact)) {
            if (compact) {
                onEnter();
            } else {
                onLeave();
            }
        }
        if (Compact::takeDismiss()) {
            onDismiss();
        }
        if (Compact::takeReveal()) {
            onReveal();
        }
    }

    struct CloseGuard {
        bool closingRoom = false;
        bool exiting = false;
        std::chrono::steady_clock::time_point closingSince = std::chrono::steady_clock::now();

        bool requestClose(const std::function<void()>& finishClose);
        bool poll(const std::function<void()>& finishClose);
    };

    struct HeadlessLaunch {
        bool active = false;
        bool launchSent = false;
        bool launchFailed = false;

        explicit HeadlessLaunch(bool headless) : active(headless) {}

        void pollOutcome(const std::function<void()>& onQuietFailure);
        void afterFrame(const std::function<void()>& closeWindow, const std::function<void()>& revealWindow);
    };

    struct FramePacer {
        std::chrono::steady_clock::time_point lastInput = std::chrono::steady_clock::now();
        std::chrono::steady_clock::time_point lastCompact = std::chrono::steady_clock::now();
        bool released = false;
        double frameMs = 1000.0 / 60.0;
        int framesSinceRefresh = 0;

        explicit FramePacer(double initialRefreshMs) : frameMs(initialRefreshMs) {}

        void noteInput();
        void onMinimized(const std::function<void()>& releaseMemory);
        void pace(std::chrono::steady_clock::time_point started, bool foreground, bool visible, bool presented,
                  const std::function<double()>& queryRefreshMs, const std::function<void()>& releaseMemory,
                  const std::function<void(std::chrono::steady_clock::time_point, double)>& sleepUntil,
                  const std::function<void(std::chrono::steady_clock::time_point, double)>& idleUntil);
    };
}
