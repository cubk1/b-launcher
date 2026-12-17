#include "ui/imgui/screens/shell/ImGuiAppCommon.h"
#include "app/launch/Crashes.h"
#include "app/launch/Game.h"
#include "app/launch/ShortcutLaunch.h"
#include "app/multiplayer/Multiplayer.h"
#include "app/system/Config.h"
#include "app/system/Language.h"
#include "app/system/Notices.h"
#include "app/system/Services.h"
#include "ui/imgui/screens/shell/GfxApp.h"
#include "ui/imgui/menu/MenuItems.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/Notifications.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/screens/home/Homepage.h"
#include "ui/imgui/screens/launch/LogWindow.h"
#include "ui/imgui/screens/settings/SettingsScreen.h"
#include "ui/imgui/screens/shell/Appearance.h"
#include "ui/imgui/screens/shell/Background.h"
#include "ui/imgui/screens/shell/Logo.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/SvgPath.h"
#include "ui/imgui/screens/shell/Textures.h"
#include "ui/imgui/screens/theme/ThemeAssets.h"
#include "ui/imgui/screens/theme/ThemeCatalog.h"
#include "ui/imgui/screens/theme/ThemeEffects.h"
#include "ui/imgui/screens/theme/ThemeFonts.h"
#include "ui/imgui/screens/theme/ThemeImport.h"
#include "ui/imgui/screens/theme/ThemeRuntime.h"
#include "ui/imgui/screens/theme/ThemeShaders.h"
#include "ui/imgui/screens/theme/ThemeSounds.h"

#include "imgui.h"

#include <core/base/i18n.hpp>
#include <core/base/json.hpp>

#include <algorithm>
#include <cmath>

namespace ImGuiAppCommon {

    namespace {
        template <typename T>
        bool jsonMatches(const nlohmann::json& doc, const char* key, const T& value) {
            auto found = doc.find(key);
            return found != doc.end() && *found == value;
        }
    }

    double sinceMs(std::chrono::steady_clock::time_point started) {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    }

    bool interacted() {
        ImGuiIO& io = ImGui::GetIO();
        if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f || io.MouseWheel != 0.0f || io.MouseWheelH != 0.0f ||
            NewUi::hasPendingPreciseWheel() || io.InputQueueCharacters.Size > 0) {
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
            if (std::isfinite(size)) {
                return std::max(fallback, size);
            }
        }
        return fallback;
    }

    bool storedMaximized() {
        return b_launcher_base::json_bool(Config::data(), "windowMaximized");
    }

    InitialWindow initialWindow(float maxLayoutW, float maxLayoutH) {
        bool remember = Appearance::rememberWindow();
        InitialWindow out;
        out.width = std::min(remember ? storedSize("windowWidth", MainWindow::MIN_WIDTH) : MainWindow::MIN_WIDTH,
                             std::max(MainWindow::MIN_WIDTH, maxLayoutW));
        out.height = std::min(remember ? storedSize("windowHeight", MainWindow::MIN_HEIGHT) : MainWindow::MIN_HEIGHT,
                              std::max(MainWindow::MIN_HEIGHT, maxLayoutH));
        out.maximized = remember && storedMaximized();
        return out;
    }

    bool storeWindowRect(float layoutW, float layoutH, bool maximized) {
        float w = std::round(std::max(MainWindow::MIN_WIDTH, layoutW));
        float h = std::round(std::max(MainWindow::MIN_HEIGHT, layoutH));
        nlohmann::json& doc = Config::data();
        if (jsonMatches(doc, "windowWidth", w) && jsonMatches(doc, "windowHeight", h) &&
            jsonMatches(doc, "windowMaximized", maximized)) {
            return false;
        }
        doc["windowWidth"] = w;
        doc["windowHeight"] = h;
        doc["windowMaximized"] = maximized;
        return true;
    }

    bool storeWindowMaximized(bool maximized) {
        nlohmann::json& doc = Config::data();
        if (!maximized || jsonMatches(doc, "windowMaximized", maximized)) {
            return false;
        }
        doc["windowMaximized"] = true;
        return true;
    }

    void initImGuiContext() {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        if (io.Fonts != nullptr) {
            io.Fonts->Flags |= ImFontAtlasFlags_NoPowerOfTwoHeight | ImFontAtlasFlags_NoMouseCursors;
        }
    }

    void startSubsystems(const std::string& pendingLaunch, bool headless) {
        UiFont::setLocale(Language::active());
        UiFont::init();
        Language::onChange([] {
            UiFont::setLocale(Language::active());
            NewUi::closeAllOverlays();
            ActionMenuItem::resetConfirmation();
            Page::clearReveal();
            SettingsScreen::invalidateLabels();
            LogWindow::refreshLanguage();
        });
        Appearance::load();
        ThemeShaders::startup();
        MainWindow::init();
        GfxApp::postStartupNotice();
        Services::start();
        if (!pendingLaunch.empty()) {
            ShortcutLaunch::request(pendingLaunch, headless);
        }
    }

    void syncThemeFrame() {
        ThemeRuntime::commit();
        ThemeFonts::sync();
        ThemeSounds::sync();
    }

    void pollFrame() {
        static int gcTick = 0;
        if (++gcTick >= 120) {
            gcTick = 0;
            Textures::gc();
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
    }

    void renderUi(float scale, bool compactActive) {
        UiRender::uiScale = scale / (float) UiRender::guiScale();
        UiRender::begin(ImGui::GetForegroundDrawList());
        NewUi::render(compactActive ? Compact::draw : MainWindow::draw);
        Page::forgetHidden();
        UiRender::end();
    }

    void shutdownSubsystems() {
        Language::clearListeners();
        UiSound::shutdown();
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
    }

    bool CloseGuard::requestClose(const std::function<void()>& finishClose) {
        Crashes::cancelAsk();
        if (!closingRoom && Multiplayer::active()) {
            closingRoom = true;
            closingSince = std::chrono::steady_clock::now();
            Multiplayer::leave();
            Notices::add(Notices::Kind::Info, std::string(I18n::tr("ui.shell.closing_room_before_exit")), 4000);
            return false;
        }
        closingRoom = false;
        exiting = true;
        finishClose();
        return true;
    }

    bool CloseGuard::poll(const std::function<void()>& finishClose) {
        if (closingRoom &&
            (Multiplayer::state().role == Multiplayer::Role::None || sinceMs(closingSince) > ROOM_CLOSE_MS)) {
            closingRoom = false;
            exiting = true;
            finishClose();
            return true;
        }
        return false;
    }

    void HeadlessLaunch::pollOutcome(const std::function<void()>& onQuietFailure) {
        if (std::optional<ShortcutLaunch::Outcome> outcome = ShortcutLaunch::take()) {
            launchSent = outcome->launched;
            launchFailed = !outcome->launched;
            if (!outcome->launched && outcome->quiet && !active && onQuietFailure) {
                onQuietFailure();
            }
        }
    }

    void HeadlessLaunch::afterFrame(const std::function<void()>& closeWindow,
                                    const std::function<void()>& revealWindow) {
        // Another launcher process showed the window during a headless launch, so keep it open.
        if (ShortcutLaunch::takeShown() && active) {
            active = false;
            Game::setQuiet(false);
        }
        if (active) {
            if (launchSent && Game::running()) {
                active = false;
                closeWindow();
            } else if (launchFailed || (launchSent && !Game::active())) {
                active = false;
                Game::setQuiet(false);
                revealWindow();
            }
        }
    }

    void FramePacer::noteInput() {
        if (interacted()) {
            lastInput = std::chrono::steady_clock::now();
        }
    }

    void FramePacer::onMinimized(const std::function<void()>& releaseMemory) {
        if (!released) {
            released = true;
            releaseMemory();
        }
    }

    void FramePacer::pace(std::chrono::steady_clock::time_point started, bool foreground, bool visible, bool presented,
                          const std::function<double()>& queryRefreshMs, const std::function<void()>& releaseMemory,
                          const std::function<void(std::chrono::steady_clock::time_point, double)>& sleepUntil,
                          const std::function<void(std::chrono::steady_clock::time_point, double)>& idleUntil) {
        if (sinceMs(lastInput) > 20000.0 && sinceMs(lastCompact) > 180000.0) {
            lastCompact = std::chrono::steady_clock::now();
            UiFont::compact(30);
        }
        if (foreground) {
            released = false;
        } else if (!released && sinceMs(lastInput) > 30000.0) {
            released = true;
            releaseMemory();
        }
        if (++framesSinceRefresh >= 120) {
            framesSinceRefresh = 0;
            frameMs = queryRefreshMs();
        }
        bool animating = UiState::animating() || Notifications::active() || Game::preparing();
        // When PresentGate skipped a duplicate frame and nothing is animating, yield immediately to
        // event-driven wait instead of spinning at monitor refresh rate for INPUT_GRACE_MS.
        bool lively = animating || (presented && sinceMs(lastInput) < INPUT_GRACE_MS);
        double themeMs = ThemeRuntime::frameInterval(foreground, visible);
        if (lively && foreground) {
            if (sinceMs(started) < frameMs * 0.75) {
                sleepUntil(started, frameMs - 0.3);
            }
        } else if (themeMs > 0.0) {
            sleepUntil(started, std::max(frameMs, themeMs));
        } else if (lively) {
            sleepUntil(started, BACKGROUND_FRAME_MS);
        } else {
            double idleMs = IDLE_FRAME_MS;
            if (double toastMs = Notifications::nextWakeMs(); toastMs >= 0.0) {
                idleMs = std::min(idleMs, toastMs);
            }
            if (NewUi::caretFrame == NewUi::frameCounter) {
                idleMs = std::min(idleMs, 250.0);
            }
            if (!NewUi::tooltipText.empty()) {
                idleMs = std::min(idleMs, 100.0);
            }
            if (Game::running()) {
                idleMs = std::min(idleMs, 500.0);
            }
            if (LogWindow::isOpen()) {
                idleMs = std::min(idleMs, BACKGROUND_FRAME_MS);
            }
            idleUntil(started, idleMs);
        }
    }
}
