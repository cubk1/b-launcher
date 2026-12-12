#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/MainWindow.h"
#include "app/accounts/Accounts.h"
#include "app/system/About.h"
#include "app/instances/Drops.h"
#include "app/instances/Instances.h"
#include "app/launch/AskAi.h"
#include "app/launch/Crashes.h"
#include "app/launch/Game.h"
#include "app/launch/GameLog.h"
#include "app/multiplayer/Multiplayer.h"
#include "app/system/Platform.h"
#include "ui/exui/Skins.h"
#include "ui/exui/windows/AccountsWindow.h"
#include "ui/exui/windows/Dialogs.h"
#include "ui/exui/windows/DownloadsWindow.h"
#include "ui/exui/windows/LoginFailedDialog.h"
#include "ui/exui/windows/LogWindow.h"
#include "ui/exui/windows/MultiplayerWindow.h"
#include "ui/exui/windows/SettingsWindow.h"
#include "ui/exui/widgets/ComboBox.h"
#include "ui/exui/widgets/Label.h"

#include <core/base/i18n.hpp>

#include <algorithm>
#include <cmath>

namespace ForgottenMelody {

    namespace {
        using exui::ControlKind;

        enum : uint32_t { LAUNCH = 1, DOWNLOADS, SETTINGS, INSTANCE, FOLDER, CREDIT, ACCOUNT, DROP, MULTIPLAYER };

        constexpr Gdiplus::ARGB CREDIT_COLOR = 0xFEC0C0C0;

        void fitFontToWidth(exui::Widget& widget, const std::wstring& family, float preferredSize, float minSize,
                            int style, int maxWidth) {
            const float limit = static_cast<float>(std::max(1, maxWidth));
            float size = preferredSize;
            widget.SetFont(family, size, style);
            const float width = exui::widget_detail::UnboundedTextWidth(widget);
            if (width > limit) {
                size = std::max(minSize, std::floor(size * (limit / width)));
                widget.SetFont(family, size, style);
                while (size > minSize && exui::widget_detail::UnboundedTextWidth(widget) > limit) {
                    size -= 1.0f;
                    widget.SetFont(family, size, style);
                }
            }
        }

        std::wstring launchCaption(Game::State state) {
            switch (state) {
                case Game::State::Preparing: return I18n::trw("ui.exui.main.launching");
                case Game::State::Running: return I18n::trw("ui.instances.pack_update.game_running");
                default: return I18n::trw("ui.home.launch.start");
            }
        }

        constexpr UINT ASK_FOR_ACCOUNT = WM_APP + 2;
        constexpr UINT OPEN_LOG = WM_APP + 3;
        constexpr UINT OPEN_MODPACK = WM_APP + 4;
        constexpr UINT SHOW_CRASH = WM_APP + 6;
        constexpr UINT SHOW_LOGIN_FAILED = WM_APP + 7;
        constexpr size_t CRASH_LINE = 60;

        std::string shortened(std::string_view text) {
            size_t at = 0;
            for (size_t points = 0; at < text.size() && points < CRASH_LINE; points++) {
                at++;
                while (at < text.size() && ((unsigned char) text[at] & 0xC0) == 0x80) {
                    at++;
                }
            }
            return at < text.size() ? std::string(text.substr(0, at)) + "…" : std::string(text);
        }

        std::string pickAi(HWND owner) {
            std::span<const AskAi::Service> services = AskAi::services();
            HMENU menu = CreatePopupMenu();
            for (size_t i = 0; i < services.size(); i++) {
                AppendMenuW(menu, MF_STRING, i + 1, Platform::widen(services[i].name).c_str());
            }
            POINT at{};
            GetCursorPos(&at);
            SetForegroundWindow(owner);
            UINT picked = (UINT) TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, at.x, at.y, 0,
                                                owner, nullptr);
            DestroyMenu(menu);
            return picked > 0 && picked <= services.size() ? std::string(services[picked - 1].key) : std::string();
        }

        std::wstring crashText(const Crashes::Report& report) {
            std::string text = std::string(I18n::tr("ui.exui.main.crash_export_hint")) + "\n\n";
            if (report.causes.empty()) {
                text += I18n::tr("ui.launch.crash.no_cause");
            } else {
                text += I18n::tr("launch.crash.detail.causes_heading");
                for (const Crashes::Cause& cause : report.causes) {
                    text += "\n" + cause.title;
                    size_t from = 0;
                    while (from <= cause.detail.size()) {
                        size_t end = cause.detail.find('\n', from);
                        text += "\n    " +
                                shortened(std::string_view(cause.detail)
                                                  .substr(from,
                                                          end == std::string::npos ? std::string::npos : end - from));
                        if (end == std::string::npos) {
                            break;
                        }
                        from = end + 1;
                    }
                }
            }
            return Platform::widen(text);
        }
    }

    bool MainWindow::create() {
        if (!CreateHostWindow(nullptr, Platform::widen(About::NAME), 720, 450,
                              exui::SkinBytes(exui::Skin::MainBackground), 0xFFFFFF, 7,
                              exui::CaptionButtonMask::Minimize | exui::CaptionButtonMask::Close, false)) {
            return false;
        }
        // The main window stretches its skin; the edge fade into the base color is for dialogs.
        SetBackgroundMode(exui::SkinBackgroundMode::Stretch);
        SetWindowAnimationTypes(exui::WindowAnimationKind::ZoomFade, exui::WindowAnimationKind::ZoomFade, false);
        // The 2014 window, with Downloads in the place of Update and the account across from the credit line,
        // as close to the right edge as the credit is to the left one.
        const exui::ControlSpec controls[] = {
                {LAUNCH, ControlKind::Button, {430, 310, 150, 75}},
                {DOWNLOADS, ControlKind::Button, {590, 310, 100, 35}},
                {SETTINGS, ControlKind::Button, {590, 350, 100, 35}},
                {INSTANCE, ControlKind::Combo, {430, 390, 185, 30}},
                {.id = FOLDER,
                 .kind = ControlKind::Hyperlink,
                 .bounds = {620, 393, 93, 25},
                 .fontSize = 15,
                 .textColor = 0xFE0000FF,
                 .autoTextColor = true},
                {.id = CREDIT,
                 .kind = ControlKind::Hyperlink,
                 .bounds = {10, 423, 250, 25},
                 .caption = Platform::widen(std::string(About::NAME) + " " + About::VERSION + " by " + About::AUTHOR),
                 .textColor = CREDIT_COLOR},
                {.id = ACCOUNT,
                 .kind = ControlKind::Hyperlink,
                 .bounds = {461, 423, 252, 25},
                 .textColor = CREDIT_COLOR},
                {.id = MULTIPLAYER,
                 .kind = ControlKind::Hyperlink,
                 .bounds = {351, 423, 100, 25},
                 .textColor = CREDIT_COLOR},
        };
        AddControls(controls);
        Control<exui::Hyperlink>(CREDIT).SetTargetUrl(Platform::widen(About::REPOSITORY_URL));
        auto& account = Control<exui::Hyperlink>(ACCOUNT);
        account.SetAlignment(Gdiplus::StringAlignmentFar, Gdiplus::StringAlignmentCenter);
        // It opens the account settings rather than a page, so it never turns to the visited color.
        account.SetColors(CREDIT_COLOR, 0xD20060C0, CREDIT_COLOR);
        Control<exui::Hyperlink>(MULTIPLAYER).SetColors(CREDIT_COLOR, 0xD20060C0, CREDIT_COLOR);
        notices.attach(GetHwnd());
        // Over everything while files are dragged over the window, saying what dropping them does, as the default
        // interface does.
        auto drop = std::make_shared<exui::Label>(14, 14, 692, 422, std::wstring());
        drop->SetAlignment(Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter);
        drop->SetFont(exui::DisplayFontFamily(), 18, Gdiplus::FontStyleBold);
        drop->SetBackgroundColor(0xE0FFFFFF);
        drop->SetBorderColor(0x50000000);
        drop->SetVisible(false);
        AddControl(DROP, drop);
        applyLanguage();
        refresh();
        return true;
    }

    void MainWindow::applyLanguage() {
        UpdateText(DOWNLOADS, I18n::trw("system.features.downloads"));
        UpdateText(SETTINGS, I18n::trw("ui.shell.nav.settings"));
        UpdateText(FOLDER, I18n::trw("ui.exui.main.open_directory"));
        if (auto* folder = FindControl(FOLDER)) {
            fitFontToWidth(*folder, L"", 15.0f, 11.0f, Gdiplus::FontStyleRegular, folder->GetWidth() - 4);
        }
        if (auto* drop = FindControl(DROP)) {
            drop->SetFont(exui::DisplayFontFamily(), 18, Gdiplus::FontStyleBold);
        }
        layoutDirty = true;
        launchFontDirty = true;
    }

    void MainWindow::OnLanguageChanged() {
        applyLanguage();
        if (listLoading) {
            listLoading = false;
        }
        notices.onLanguageChanged();
        refresh();
        InvalidateBackground();
    }

    void MainWindow::refresh() {
        const std::vector<Instances::Entry>& entries = Instances::list();
        auto& combo = Control<exui::ComboBox>(INSTANCE);
        // Until the instances are first read, the list says so and takes no choice.
        bool loading = Instances::loading();
        if (loading != listLoading ||
            (!loading &&
             !std::equal(entries.begin(), entries.end(), instanceKeys.begin(), instanceKeys.end(),
                         [](const Instances::Entry& entry, const std::string& key) { return entry.key == key; }))) {
            listLoading = loading;
            instanceKeys.clear();
            combo.ClearItems();
            if (loading) {
                combo.AddItem(I18n::trw("common.loading"));
                combo.SetSelectedIndex(0);
            } else {
                for (const Instances::Entry& entry : entries) {
                    instanceKeys.push_back(entry.key);
                    combo.AddItem(Platform::widen(entry.info.id));
                }
            }
            combo.SetEnabled(!loading);
        }
        auto selected = std::find(instanceKeys.begin(), instanceKeys.end(), Instances::selected());
        int index = selected == instanceKeys.end() ? -1 : (int) (selected - instanceKeys.begin());
        if (index >= 0 && index != combo.GetSelectedIndex()) {
            combo.SetSelectedIndex(index);
        }

        const auto* current = Accounts::current();
        std::wstring account = current == nullptr ? I18n::trw("ui.accounts.welcome.empty")
                                                  : Platform::widen(current->name + " - " + Accounts::kindOf(*current));
        const auto& room = Multiplayer::state();
        std::wstring online = I18n::trw("system.features.multiplayer");
        if (room.role != Multiplayer::Role::None && !room.code.empty()) online += L" - " + Platform::widen(room.code);
        if (layoutDirty || Text(ACCOUNT) != account || Text(MULTIPLAYER) != online) {
            layoutDirty = false;
            UpdateText(ACCOUNT, account);
            UpdateText(MULTIPLAYER, online);
            int accountWidth = std::clamp((int) std::ceil(exui::widget_detail::UnboundedTextWidth(*FindControl(ACCOUNT))) + 4, 60, 252);
            int maxOnlineWidth = std::max(100, 713 - accountWidth - 12 - 268);
            int onlineWidth = std::clamp((int) std::ceil(exui::widget_detail::UnboundedTextWidth(*FindControl(MULTIPLAYER))) + 4, 32, maxOnlineWidth);
            FindControl(ACCOUNT)->SetBounds(713 - accountWidth, 423, accountWidth, 25);
            FindControl(MULTIPLAYER)->SetBounds(713 - accountWidth - 12 - onlineWidth, 423, onlineWidth, 25);
        }
        FindControl(MULTIPLAYER)->SetTooltipText(
                room.role == Multiplayer::Role::None ? I18n::trw("ui.exui.main.multiplayer_tooltip")
                                                     : Platform::widen(Multiplayer::stageText()));

        Game::State state = Game::state(Instances::selected());
        std::wstring caption = launchCaption(state);
        if (launchFontDirty || Text(LAUNCH) != caption) {
            launchFontDirty = false;
            UpdateText(LAUNCH, caption);
            if (auto* launch = FindControl(LAUNCH)) {
                fitFontToWidth(*launch, exui::DisplayFontFamily(), 25.0f, 12.0f, Gdiplus::FontStyleBold,
                               launch->GetWidth() - 16);
            }
        }
        bool launchable = state == Game::State::Idle && index >= 0;
        if (FindControl(LAUNCH)->IsEnabled() != launchable) {
            FindControl(LAUNCH)->SetEnabled(launchable);
        }

        bool dragging = Drops::hovering();
        auto& drop = Control<exui::Label>(DROP);
        if (dragging) {
            Drops::Promise info = Drops::promiseInfo();
            std::wstring promise = Platform::widen(info.text);
            if (promise != Text(DROP)) {
                SetText(DROP, promise);
                drop.SetTextColor(info.kind != Drops::PromiseKind::Rejected ? 0xD2000000 : 0x96000000);
            }
        }
        if (drop.IsVisible() != dragging) {
            drop.SetVisible(dragging);
        }
        notices.tick();
    }

    LRESULT MainWindow::HandleMessage(UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == ASK_FOR_ACCOUNT) {
            if (std::optional<std::pair<std::string, std::string>> wanted = std::exchange(accountWanted, {})) {
                showAccounts(GetHwnd(), wanted->first, wanted->second);
            }
            return 0;
        }
        if (msg == OPEN_LOG) {
            showLog();
            return 0;
        }
        if (msg == SHOW_CRASH) {
            presentCrash();
            return 0;
        }
        if (msg == SHOW_LOGIN_FAILED) {
            if (!showingLoginFailed) {
                if (std::optional<LoginCheck::Problem> problem = std::exchange(loginProblem, {})) {
                    showingLoginFailed = true;
                    Platform::raiseWindow();
                    ForgottenMelody::showLoginFailed(modalWindow(GetHwnd()), *problem);
                    showingLoginFailed = false;
                }
            }
            return 0;
        }
        if (msg == OPEN_MODPACK) {
            if (std::optional<std::pair<std::filesystem::path, b_launcher_base::modpack::pack_manifest>> pack =
                        std::exchange(droppedPack, {})) {
                showModpack(GetHwnd(), pack->first, pack->second);
            }
            return 0;
        }
        if (msg == WM_DESTROY) {
            notices.shutdown();
            Drops::detach();
        }
        return Form::HandleMessage(msg, wp, lp);
    }

    void MainWindow::openLog() {
        PostMessageW(GetHwnd(), OPEN_LOG, 0, 0);
    }

    bool MainWindow::takesDrops() const {
        return modalWindow(nullptr) == nullptr && !showingLoginFailed;
    }

    void MainWindow::openModpack(const std::filesystem::path& file,
                                 const b_launcher_base::modpack::pack_manifest& manifest) {
        droppedPack = std::make_pair(file, manifest);
        PostMessageW(GetHwnd(), OPEN_MODPACK, 0, 0);
    }

    void MainWindow::showCrash(std::shared_ptr<const Crashes::Report> report) {
        if (crash == nullptr) {
            PostMessageW(GetHwnd(), SHOW_CRASH, 0, 0);
        }
        crash = std::move(report);
    }

    void MainWindow::showLoginFailed(const LoginCheck::Problem& problem) {
        if (!loginProblem) {
            PostMessageW(GetHwnd(), SHOW_LOGIN_FAILED, 0, 0);
        }
        loginProblem = problem;
    }

    void MainWindow::presentCrash() {
        std::shared_ptr<const Crashes::Report> report = std::exchange(crash, nullptr);
        if (report == nullptr) {
            return;
        }
        Platform::raiseWindow();
        std::string chosen = AskAi::chosen();
        std::wstring ask = chosen.empty() ? I18n::trw("ui.launch.crash.ask_ai")
                                          : I18n::trwf("ui.launch.crash.ask_service", AskAi::nameOf(chosen));
        int choice = message(modalWindow(GetHwnd()), crashText(*report), I18n::trw("ui.launch.crash.title"),
                             exui::MsgBoxButtons::YesNoCancel,
                             {I18n::trw("common.close_action"),
                              I18n::trw("ui.launch.crash.view_log"),
                              I18n::trw("ui.launch.crash.export_report"),
                              ask});
        if (choice == 6) {
            GameLog::show(report->launch.log);
            showLog();
        } else if (choice == 5) {
            if (std::optional<std::filesystem::path> target = Platform::pickSaveAs(
                        Platform::desktopDirectory() / Platform::widen(Crashes::fileName(*report)))) {
                Crashes::save(report, *target);
            }
        } else if (choice == 3) {
            std::string key = chosen.empty() ? pickAi(GetHwnd()) : chosen;
            if (!key.empty()) {
                Notices::add(Notices::Kind::Info, std::string(I18n::tr("ui.exui.main.uploading_crash")), 3000);
                Crashes::ask(report, key);
            }
        }
    }

    void MainWindow::askForAccount(const std::string& login, const std::string& authServer) {
        // Once, however often the game asks before the manager opens.
        if (!accountWanted) {
            PostMessageW(GetHwnd(), ASK_FOR_ACCOUNT, 0, 0);
        }
        accountWanted = std::make_pair(login, authServer);
    }

    void MainWindow::OnAction(uint32_t id) {
        switch (id) {
            case LAUNCH: Game::launch(Instances::selected()); break;
            case FOLDER:
                if (const Instances::Entry* entry = Instances::find(Instances::selected())) {
                    Platform::open(entry->gameDirectory);
                }
                break;
            case ACCOUNT: showAccounts(GetHwnd()); break;
            case DOWNLOADS: showDownloads(GetHwnd()); break;
            case SETTINGS: showSettings(GetHwnd()); break;
            case MULTIPLAYER: showMultiplayer(GetHwnd()); break;
        }
    }

    void MainWindow::OnSelection(uint32_t id, int index) {
        if (id == INSTANCE && index >= 0 && index < (int) instanceKeys.size()) {
            Instances::select(instanceKeys[index]);
        }
    }

    void MainWindow::showNotice(Notices::Kind kind, const std::wstring& text, long long durationMs) {
        notices.add(kind, text, durationMs);
    }

    std::string MainWindow::startNotice(Notices::Kind kind, const std::wstring& text) {
        return notices.live(kind, text);
    }

    void MainWindow::finishNotice(const std::string& id, Notices::Kind kind, const std::wstring& text,
                                  long long durationMs) {
        notices.finish(id, kind, text, durationMs);
    }
}
