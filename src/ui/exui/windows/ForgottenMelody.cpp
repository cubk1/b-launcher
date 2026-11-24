#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/ForgottenMelody.h"
#include "app/instances/Drops.h"
#include "app/instances/Instances.h"
#include "app/launch/Crashes.h"
#include "app/launch/Game.h"
#include "app/launch/GameLog.h"
#include "app/launch/ShortcutLaunch.h"
#include "app/multiplayer/Multiplayer.h"
#include "app/system/Config.h"
#include "app/system/Interface.h"
#include "app/system/Language.h"
#include "app/system/Notices.h"
#include "app/system/Platform.h"
#include "app/system/Services.h"
#include "ui/exui/Resources.h"
#include "ui/exui/windows/Dialogs.h"
#include "ui/exui/windows/LogWindow.h"
#include "ui/exui/windows/MainWindow.h"
#include "ui/exui/windows/MultiplayerWindow.h"

#include <core/base/i18n.hpp>

#include <ole2.h>

#include <optional>

namespace ForgottenMelody {

    namespace {
        // EXUI's own timers use addresses as ids, so a small number never collides with them.
        constexpr UINT_PTR POLL_TIMER = 1;
        constexpr UINT POLL_MS = 30;

        void connect(MainWindow& window) {
            Notices::show({
                    [&window](Notices::Kind kind, const std::string& text, long long durationMs) {
                        window.showNotice(kind, Platform::widen(text), durationMs);
                    },
                    [&window](Notices::Kind kind, const std::string& text) {
                        return window.startNotice(kind, Platform::widen(text));
                    },
                    [&window](const std::string& id, Notices::Kind kind, const std::string& text, long long durationMs) {
                        window.finishNotice(id, kind, Platform::widen(text), durationMs);
                    },
            });
            Interface::connect({
                    [&window] { window.openLog(); },
                    [&window](const std::string& login, const std::string& authServer) {
                        window.askForAccount(login, authServer);
                    },
                    // The main window shows the instance an install or a shortcut made current by itself.
                    nullptr,
                    nullptr,
                    [&window](std::shared_ptr<const Crashes::Report> report) { window.showCrash(std::move(report)); },
                    [&window](const LoginCheck::Problem& problem) { window.showLoginFailed(problem); },
                    [] { Platform::raiseWindow(); },
            });
        }

        void disconnect() {
            Notices::show({});
            Interface::connect({});
        }

        void serve(MainWindow& window, const std::string& pendingLaunch, bool headless) {
            Platform::window = window.GetHwnd();
            Platform::dialogOwner = []() -> void* { return modalWindow((HWND) Platform::window); };
            Platform::claimLaunches();
            connect(window);
            Services::start();
            // Files dropped on the main window go into its instance; a modpack opens 下载中心 on 新建实例.
            Drops::attach(window.GetHwnd(),
                          {[] { return Instances::selected(); },
                           [&window](const std::filesystem::path& file,
                                     const b_launcher_base::modpack::pack_manifest& manifest) {
                               window.openModpack(file, manifest);
                           },
                           [&window] { return window.takesDrops(); }});
            if (!pendingLaunch.empty()) {
                ShortcutLaunch::request(pendingLaunch, headless);
            }
            bool launchSent = false;
            bool launchFailed = false;
            std::optional<ULONGLONG> closingRoom;
            window.OnWindowMessageFilter = [&](UINT msg, WPARAM wp, LPARAM lp, LRESULT& result) {
                if (msg == WM_CLOSE) Crashes::cancelAsk();
                if (msg == WM_CLOSE && (closingRoom || Multiplayer::active())) {
                    if (!closingRoom) {
                        closingRoom = GetTickCount64();
                        Multiplayer::leave();
                        window.GetRoot().SetEnabled(false);
                        closeMultiplayer();
                        Notices::add(Notices::Kind::Info,
                                     std::string(I18n::tr("ui.shell.closing_room_before_exit")), 4000);
                    }
                    result = 0;
                    return true;
                }
                if (msg == WM_COPYDATA) {
                    const auto* data = reinterpret_cast<const COPYDATASTRUCT*>(lp);
                    if (data == nullptr || data->lpData == nullptr || data->cbData < sizeof(wchar_t)) {
                        return false;
                    }
                    std::wstring text((const wchar_t*) data->lpData, data->cbData / sizeof(wchar_t));
                    while (!text.empty() && text.back() == L'\0') {
                        text.pop_back();
                    }
                    result = ShortcutLaunch::receive((unsigned long long) data->dwData, text) ? 1 : 0;
                    return true;
                }
                if (msg != WM_TIMER || wp != POLL_TIMER) {
                    return false;
                }
                GameLog::poll();
                Services::poll();
                if (closingRoom && (Multiplayer::state().role == Multiplayer::Role::None ||
                                    GetTickCount64() - *closingRoom >= 10000)) {
                    window.CloseWindow();
                    result = 0;
                    return true;
                }
                window.refresh();
                if (std::optional<ShortcutLaunch::Outcome> outcome = ShortcutLaunch::take()) {
                    launchSent = outcome->launched;
                    launchFailed = !outcome->launched;
                    if (!outcome->launched && outcome->quiet && !headless) {
                        Platform::showWindow();
                    }
                }
                // Another launcher process showed the window during a headless launch, so keep it open.
                if (ShortcutLaunch::takeShown() && headless) {
                    headless = false;
                    Game::setQuiet(false);
                }
                if (headless) {
                    if (launchSent && Game::running()) {
                        headless = false;
                        window.CloseWindow();
                    } else if (launchFailed || (launchSent && !Game::active())) {
                        headless = false;
                        Game::setQuiet(false);
                        window.ShowWindowWithAnimation();
                    }
                }
                result = 0;
                return true;
            };
            // A window timer reaches the window through every message loop, the modal ones included, so the
            // services keep running under dialogs too.
            SetTimer(window.GetHwnd(), POLL_TIMER, POLL_MS, nullptr);
            if (!headless) {
                window.ShowWindowWithAnimation();
            }
            window.RunModalLoop();
            window.OnWindowMessageFilter = nullptr;
            window.CloseWindow(false);
            Platform::dialogOwner = nullptr;
            closeMultiplayer();
            closeLog();
            Platform::window = nullptr;
            disconnect();
            Config::save();
            Services::stop();
        }
    }

    int run(const std::string& pendingLaunch, bool headless) {
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        // The services run on WM_TIMER, whose exceptions Windows swallows by default; let them end the
        // process as they do in the default interface.
        BOOL suppress = FALSE;
        SetUserObjectInformationW(GetCurrentProcess(), UOI_TIMERPROC_EXCEPTION_SUPPRESSION, &suppress,
                                  sizeof(suppress));
        if (FAILED(OleInitialize(nullptr))) {
            return 1;
        }
        // The 2014 icon, 2 in app.rc; the executable keeps the b-launcher one, 1.
        if (!exui::Initialize(MAKEINTRESOURCEW(2))) {
            OleUninitialize();
            return 1;
        }
        exui::SetLocale(Language::active());
        Language::onChange([] {
            exui::SetLocale(Language::active());
            exui::Window::NotifyLanguageChanged();
        });
        int code = 1;
        {
            MainWindow window;
            if (window.create()) {
                code = 0;
                serve(window, pendingLaunch, headless);
            }
        }
        Language::clearListeners();
        exui::Shutdown();
        OleUninitialize();
        return code;
    }
}
