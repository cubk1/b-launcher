#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/AccountsWindow.h"
#include "app/accounts/Accounts.h"
#include "app/system/Platform.h"
#include "ui/exui/Form.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/ListView.h"
#include "ui/exui/windows/Dialogs.h"
#include "ui/exui/windows/ProfileWindow.h"

#include <core/base/i18n.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace ForgottenMelody {

    namespace {
        namespace blb = b_launcher_base;
        using exui::ControlKind;
        using Rows = LiveForm::Rows;

        // What was typed into the login dialog last, but the password, for the rest of the run.
        struct Typed {
            bool nide8 = false;
            std::wstring server, user;
        } remembered;

        // The profiles of a server account, picked from a short list.
        class ProfileDialog : public exui::Form {
        public:
            enum : uint32_t { PROFILES = 1, PICK, CANCEL };

            bool create(HWND parent) {
                const exui::ControlSpec controls[] = {
                        {PROFILES, ControlKind::List, {18, 35, 264, 160}},
                        {PICK, ControlKind::Button, {92, 202, 90, 35}},
                        {CANCEL, ControlKind::Button, {192, 202, 90, 35}},
                };
                if (!createDialog(*this, parent, I18n::trw("ui.exui.accounts.pick_profile"), 300, 245)) {
                    return false;
                }
                AddControls(controls);
                auto& list = Control<exui::ListView>(PROFILES);
                list.InsertColumn(L"", 257);
                for (const auto& profile : Accounts::serverProfiles()) {
                    list.InsertRow({Platform::widen(profile.name)});
                }
                list.SetSelectedRow(0);
                applyLanguage();
                return true;
            }

        protected:
            void applyLanguage() {
                SetTitle(I18n::trw("ui.exui.accounts.pick_profile"));
                SetText(PICK, I18n::trw("ui.exui.accounts.select"));
                SetText(CANCEL, I18n::trw("common.cancel"));
                Control<exui::ListView>(PROFILES).SetColumnTitle(0, I18n::trw("ui.exui.accounts.col_profile"));
            }

            void OnLanguageChanged() override {
                applyLanguage();
                InvalidateBackground();
            }

            void OnAction(uint32_t id) override {
                int row = Control<exui::ListView>(PROFILES).GetSelectedRow();
                if (id == PICK && row >= 0) {
                    Accounts::chooseProfile((size_t) row);
                    CloseWindow();
                } else if (id == CANCEL) {
                    CloseWindow();
                }
            }
        };

        // Third-party login in the layout of W02: an authlib-injector server or a Nide8 server ID, then the
        // account and its password. Like the default interface it offers LittleSkin, or the Nide8 admin page,
        // and the sign-up page of a server it knows.
        class ExternalDialog : public LiveForm {
        public:
            enum : uint32_t {
                KIND = 1,
                YGGDRASIL,
                NIDE8,
                SERVER_LABEL,
                SERVER,
                USER_LABEL,
                USER,
                PASSWORD_LABEL,
                PASSWORD,
                STATUS,
                PRESET,
                REGISTER,
                LOGIN,
                CANCEL
            };

            bool create(HWND parent) {
                const exui::ControlSpec controls[] = {
                        {KIND, ControlKind::Label, {25, 35, 102, 25}},
                        {YGGDRASIL, ControlKind::Radio, {132, 35, 96, 25}},
                        {NIDE8, ControlKind::Radio, {234, 35, 126, 25}},
                        {SERVER_LABEL, ControlKind::Label, {25, 70, 102, 25}},
                        {SERVER, ControlKind::Edit, {132, 70, 343, 25}},
                        {USER_LABEL, ControlKind::Label, {25, 105, 102, 25}},
                        {USER, ControlKind::Edit, {132, 105, 134, 25}},
                        {PASSWORD_LABEL, ControlKind::Label, {274, 105, 64, 25}},
                        {PASSWORD, ControlKind::Edit, {341, 105, 134, 25}},
                        {STATUS, ControlKind::Label, {366, 35, 109, 25}},
                        {PRESET, ControlKind::Button, {25, 137, 135, 35}},
                        {REGISTER, ControlKind::Button, {170, 137, 95, 35}},
                        {LOGIN, ControlKind::Button, {275, 137, 95, 35}},
                        {CANCEL, ControlKind::Button, {380, 137, 95, 35}},
                };
                if (!createDialog(*this, parent, I18n::trw("ui.settings.builder.login_yggdrasil"), 500, 197)) {
                    return false;
                }
                AddControls(controls);
                GroupRadios({YGGDRASIL, NIDE8});
                SetChecked(remembered.nide8 ? NIDE8 : YGGDRASIL, true);
                SetText(SERVER, remembered.server);
                SetText(USER, remembered.user);
                Control<exui::EditBox>(PASSWORD).SetPasswordMode(true);
                applyLanguage();
                startRefreshing();
                return true;
            }

        protected:
            void applyLanguage() {
                SetTitle(I18n::trw("ui.settings.builder.login_yggdrasil"));
                SetText(KIND, I18n::trw("ui.instances.page.login_method"));
                SetText(YGGDRASIL, I18n::trw("ui.exui.accounts.yggdrasil"));
                SetText(NIDE8, I18n::trw("ui.exui.accounts.nide8"));
                SetText(USER_LABEL, I18n::trw("ui.exui.accounts.account"));
                SetText(PASSWORD_LABEL, I18n::trw("ui.accounts.login.password"));
                SetText(REGISTER, I18n::trw("ui.accounts.login.register"));
                SetText(LOGIN, I18n::trw("ui.accounts.login.submit"));
                SetText(CANCEL, I18n::trw("common.cancel"));
            }

            void OnLanguageChanged() override {
                applyLanguage();
                refresh();
                InvalidateBackground();
            }

            void refresh() override {
                bool nide8 = Checked(NIDE8);
                UpdateText(SERVER_LABEL, I18n::trw(nide8 ? I18n::key("ui.accounts.login.server_id")
                                                         : I18n::key("ui.instances.page.auth_server")));
                UpdateText(PRESET, I18n::trw(nide8 ? I18n::key("ui.accounts.login.nide8_admin")
                                                   : I18n::key("ui.instances.page.use_littleskin")));
                bool registrable = !registerUrl().empty();
                if (FindControl(REGISTER)->IsVisible() != registrable) {
                    FindControl(REGISTER)->SetVisible(registrable);
                }
                Accounts::ServerLogin state = Accounts::serverLogin();
                if (state == Accounts::ServerLogin::Done) {
                    Accounts::finishServerLogin();
                    CloseWindow();
                    return;
                }
                // The profile list opens after this refresh, as a window of its own runs a loop of its own.
                if (state == Accounts::ServerLogin::Choosing && !choosing) {
                    choosing = true;
                    PostMessageW(GetHwnd(), CHOOSE_PROFILE, 0, 0);
                }
                std::wstring status =
                        state == Accounts::ServerLogin::Working ? I18n::trw("ui.exui.accounts.signing_in") : std::wstring();
                UpdateText(STATUS, status);
                FindControl(LOGIN)->SetEnabled(state == Accounts::ServerLogin::Idle);
            }

            LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp) override {
                if (msg == CHOOSE_PROFILE) {
                    ProfileDialog dialog;
                    if (dialog.create(GetHwnd())) {
                        runModal(dialog);
                    }
                    if (Accounts::serverLogin() == Accounts::ServerLogin::Choosing) {
                        Accounts::cancelServerLogin();
                    }
                    choosing = false;
                    return 0;
                }
                if (msg == WM_KEYDOWN && wp == VK_RETURN) {
                    login();
                    return 0;
                }
                if (msg == WM_KEYDOWN && wp == VK_ESCAPE) {
                    CloseWindow();
                    return 0;
                }
                return LiveForm::HandleMessage(msg, wp, lp);
            }

            void OnAction(uint32_t id) override {
                switch (id) {
                    case LOGIN: login(); break;
                    case CANCEL: CloseWindow(); break;
                    case REGISTER: Platform::openUrl(registerUrl()); break;
                    case PRESET:
                        if (Checked(NIDE8)) {
                            Platform::openUrl(std::string(blb::auth::nide8_admin_url));
                        } else {
                            SetText(SERVER, Platform::widen(std::string(blb::auth::littleskin_api)));
                            if (Text(USER).empty()) {
                                SetFocusedWidget(FindControl(USER));
                            }
                        }
                        break;
                }
                refresh();
            }

        private:
            static constexpr UINT CHOOSE_PROFILE = WM_APP + 1;

            bool choosing = false;

            std::string registerUrl() const {
                return Accounts::registrationUrl(
                        Checked(NIDE8) ? blb::auth::account_type::nide8 : blb::auth::account_type::yggdrasil,
                        trimmed(Text(SERVER)));
            }

            void login() {
                if (Accounts::serverLogin() != Accounts::ServerLogin::Idle) {
                    return;
                }
                bool nide8 = Checked(NIDE8);
                auto type = nide8 ? blb::auth::account_type::nide8 : blb::auth::account_type::yggdrasil;
                std::string server = trimmed(Text(SERVER));
                std::string user = trimmed(Text(USER));
                std::string password = Platform::narrow(Text(PASSWORD));
                std::string problem = Accounts::serverLoginProblem(type, server, user, password);
                if (!problem.empty()) {
                    message(GetHwnd(), Platform::widen(problem), I18n::trw("ui.settings.builder.login_yggdrasil"));
                    return;
                }
                remembered = {nide8, Text(SERVER), Text(USER)};
                Accounts::startServerLogin(type, server, user, password);
                refresh();
            }
        };

        // Microsoft accounts other launchers saved: a smaller list in the same look.
        class ImportWindow : public LiveForm {
        public:
            enum : uint32_t { FOUND = 1, RESCAN, TAKE };

            bool create(HWND parent) {
                const exui::ControlSpec controls[] = {
                        {FOUND, ControlKind::List, {18, 35, 504, 213}},
                        {RESCAN, ControlKind::Button, {332, 255, 90, 35}},
                        {TAKE, ControlKind::Button, {432, 255, 90, 35}},
                };
                if (!createDialog(*this, parent, I18n::trw("ui.accounts.welcome.import_title"), 540, 300)) {
                    return false;
                }
                AddControls(controls);
                auto& list = Control<exui::ListView>(FOUND);
                list.InsertColumn(L"", 120);
                list.InsertColumn(L"", 267);
                list.InsertColumn(L"", 110);
                applyLanguage();
                if (Accounts::found().empty() && !Accounts::scanning()) {
                    Accounts::rescan();
                }
                startRefreshing();
                return true;
            }

        protected:
            void applyLanguage() {
                SetTitle(I18n::trw("ui.accounts.welcome.import_title"));
                SetText(RESCAN, I18n::trw("ui.settings.game.java.rescan"));
                SetText(TAKE, I18n::trw("ui.accounts.import"));
                auto& list = Control<exui::ListView>(FOUND);
                list.SetColumnTitle(0, I18n::trw("ui.exui.accounts.col_launcher"));
                list.SetColumnTitle(1, I18n::trw("common.name"));
                list.SetColumnTitle(2, I18n::trw("common.status"));
            }

            void OnLanguageChanged() override {
                applyLanguage();
                shown.clear();
                refresh();
                InvalidateBackground();
            }

            void refresh() override {
                const std::vector<Accounts::Found>& found = Accounts::found();
                Rows rows;
                int unnamed = 0;
                for (const Accounts::Found& entry : found) {
                    std::wstring name = entry.source.name.empty() ? I18n::trwf("ui.accounts.unnamed", ++unnamed)
                                                                  : Platform::widen(entry.source.name);
                    rows.push_back({Platform::widen(entry.source.launcher), name, stateOf(entry.state)});
                }
                if (found.empty()) {
                    rows.push_back({L"",
                                    I18n::trw(Accounts::scanning() ? I18n::key("ui.accounts.import.scanning")
                                                                   : I18n::key("ui.accounts.import.none_found")),
                                    L""});
                }
                fill(Control<exui::ListView>(FOUND), shown, std::move(rows));
                FindControl(RESCAN)->SetEnabled(!Accounts::scanning());
                int row = Control<exui::ListView>(FOUND).GetSelectedRow();
                bool importable = row >= 0 && row < (int) found.size() &&
                        (found[row].state == Accounts::Found::State::Ready ||
                         found[row].state == Accounts::Found::State::Failed);
                FindControl(TAKE)->SetEnabled(importable);
            }

            void OnAction(uint32_t id) override {
                if (id == RESCAN) {
                    Accounts::rescan();
                } else if (id == TAKE) {
                    int row = Control<exui::ListView>(FOUND).GetSelectedRow();
                    if (row >= 0 && row < (int) Accounts::found().size()) {
                        Accounts::import((size_t) row);
                    }
                }
                refresh();
            }

            void OnSelection(uint32_t, int) override {
                refresh();
            }

        private:
            Rows shown;

            static std::wstring stateOf(Accounts::Found::State state) {
                switch (state) {
                    case Accounts::Found::State::Importing: return I18n::trw("ui.accounts.import.importing");
                    case Accounts::Found::State::Imported: return I18n::trw("ui.accounts.import.imported");
                    case Accounts::Found::State::Failed: return I18n::trw("ui.accounts.import.failed");
                    default: return L"";
                }
            }
        };

        // List and button row: ways to add an account on the left, actions for the selected account on the right.
        class AccountsWindow : public LiveForm {
        public:
            enum : uint32_t { LIST = 1, MICROSOFT, OFFLINE, EXTERNAL, IMPORT, REMOVE, CURRENT, PROFILE };
            // Opens the login dialog once the window runs, as a window of its own runs a loop of its own.
            static constexpr UINT OPEN_EXTERNAL = WM_APP + 1;

            bool create(HWND parent) {
                const exui::ControlSpec controls[] = {
                        {LIST, ControlKind::List, {18, 35, 752, 360}},
                        {MICROSOFT, ControlKind::Button, {18, 402, 146, 35}},
                        {OFFLINE, ControlKind::Button, {172, 402, 104, 35}},
                        {EXTERNAL, ControlKind::Button, {284, 402, 104, 35}},
                        {IMPORT, ControlKind::Button, {396, 402, 76, 35}},
                        {PROFILE, ControlKind::Button, {480, 402, 84, 35}},
                        {REMOVE, ControlKind::Button, {572, 402, 76, 35}},
                        {CURRENT, ControlKind::Button, {656, 402, 114, 35}},
                };
                if (!createDialog(*this, parent, I18n::trw("ui.exui.accounts.title"), 788, 450)) {
                    return false;
                }
                AddControls(controls);
                auto& list = Control<exui::ListView>(LIST);
                list.InsertColumn(L"", 180);
                list.InsertColumn(L"", 170);
                list.InsertColumn(L"", 388);
                applyLanguage();
                startRefreshing();
                return true;
            }

        protected:
            void applyLanguage() {
                SetTitle(I18n::trw("ui.exui.accounts.title"));
                SetText(OFFLINE, I18n::trw("ui.exui.accounts.add_offline"));
                SetText(EXTERNAL, I18n::trw("ui.exui.accounts.external"));
                SetText(IMPORT, I18n::trw("ui.accounts.import"));
                SetText(PROFILE, I18n::trw("ui.accounts.profile.title"));
                SetText(REMOVE, I18n::trw("common.delete"));
                SetText(CURRENT, I18n::trw("ui.accounts.menu.set_current"));
                FindControl(PROFILE)->SetTooltipText(I18n::trw("ui.exui.accounts.profile_tooltip"));
                auto& list = Control<exui::ListView>(LIST);
                list.SetColumnTitle(0, I18n::trw("common.name"));
                list.SetColumnTitle(1, I18n::trw("common.type"));
                list.SetColumnTitle(2, I18n::trw("common.status"));
            }

            void OnLanguageChanged() override {
                applyLanguage();
                shown.clear();
                refresh();
                InvalidateBackground();
            }

            void refresh() override {
                const auto* current = Accounts::current();
                std::string currentKey = current != nullptr ? Accounts::keyOf(*current) : std::string();
                std::vector<std::string> keys;
                Rows rows;
                for (const auto& account : Accounts::list()) {
                    std::string key = Accounts::keyOf(account);
                    rows.push_back({Platform::widen(account.name), Platform::widen(Accounts::kindOf(account)),
                                    statusOf(key, key == currentKey)});
                    keys.push_back(std::move(key));
                }
                // A Microsoft login in progress shows as a row of its own.
                Accounts::Login login = Accounts::login();
                if (login != Accounts::Login::Idle) {
                    rows.push_back({I18n::trw("ui.accounts.add.microsoft"), I18n::trw("accounts.kind.microsoft"),
                                    I18n::trw(login == Accounts::Login::Browser
                                                      ? I18n::key("ui.accounts.login.finish_in_browser")
                                                      : I18n::key("ui.accounts.login.signing_in"))});
                    keys.emplace_back();
                }
                fill(Control<exui::ListView>(LIST), shown, shownKeys, std::move(rows), std::move(keys));

                std::string key = selectedKey();
                const auto* selected = Accounts::find(key);
                FindControl(PROFILE)->SetEnabled(selected && selected->type == blb::auth::account_type::microsoft);
                FindControl(REMOVE)->SetEnabled(!key.empty());
                FindControl(CURRENT)->SetEnabled(!key.empty() && key != currentKey);
                UpdateText(MICROSOFT, I18n::trw(login == Accounts::Login::Idle
                                                        ? I18n::key("ui.exui.accounts.add_microsoft")
                                                        : I18n::key("ui.exui.accounts.cancel_login")));
            }

            void OnAction(uint32_t id) override {
                switch (id) {
                    case MICROSOFT:
                        if (Accounts::login() == Accounts::Login::Idle) {
                            Accounts::startLogin();
                        } else {
                            Accounts::cancelLogin();
                        }
                        break;
                    case OFFLINE:
                        askName(GetHwnd(), I18n::trw("ui.accounts.offline.add_title"),
                                I18n::trw("ui.accounts.offline.player_name"), L"", [](const std::wstring& name) {
                                    return Platform::widen(Accounts::addOffline(Platform::narrow(name)));
                                });
                        break;
                    case EXTERNAL: external(); break;
                    case IMPORT: {
                        ImportWindow window;
                        if (window.create(GetHwnd())) {
                            runModal(window);
                        }
                        break;
                    }
                    case REMOVE: {
                        // The list keeps refreshing under the question, so the account is taken before it.
                        std::string key = selectedKey();
                        const auto* account = Accounts::find(key);
                        if (account != nullptr &&
                            message(GetHwnd(), I18n::trwf("ui.exui.accounts.delete_confirm", account->name),
                                    I18n::trw("ui.exui.accounts.title"), exui::MsgBoxButtons::OkCancel,
                                    {I18n::trw("common.cancel"), I18n::trw("common.delete")}) == 0) {
                            Accounts::remove(key);
                        }
                        break;
                    }
                    case CURRENT: Accounts::select(selectedKey()); break;
                    case PROFILE: showProfile(GetHwnd(), selectedKey()); break;
                }
                refresh();
            }

            void OnSelection(uint32_t, int) override {
                refresh();
            }

            LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp) override {
                if (msg == OPEN_EXTERNAL) {
                    external();
                    return 0;
                }
                return LiveForm::HandleMessage(msg, wp, lp);
            }

        private:
            Rows shown;
            // The account of each row; empty for the row of a login in progress.
            std::vector<std::string> shownKeys;

            void external() {
                ExternalDialog dialog;
                if (dialog.create(GetHwnd())) {
                    runModal(dialog, dialog.FindControl(ExternalDialog::SERVER));
                }
                // A login the dialog left running ends with it.
                if (Accounts::serverLogin() == Accounts::ServerLogin::Done) {
                    Accounts::finishServerLogin();
                } else if (Accounts::serverLogin() != Accounts::ServerLogin::Idle) {
                    Accounts::cancelServerLogin();
                }
                refresh();
            }

            std::string selectedKey() const {
                return LiveForm::selectedKey(Control<exui::ListView>(LIST), shownKeys);
            }

            static std::wstring statusOf(const std::string& key, bool current) {
                std::string_view first = current ? I18n::tr("ui.exui.accounts.status_current") : std::string_view{};
                std::string_view second;
                if (Accounts::busy(key)) {
                    second = I18n::tr("ui.exui.accounts.status_refreshing");
                } else if (Accounts::expired(key)) {
                    second = I18n::tr("ui.accounts.card.relogin_required");
                }
                if (!first.empty() && !second.empty()) {
                    return I18n::trwf("ui.instances.pack_update.name_with_extra", first, second);
                }
                return !first.empty() ? I18n::utf8_to_wide(first)
                                      : !second.empty() ? I18n::utf8_to_wide(second) : std::wstring();
            }
        };
    }

    void showAccounts(HWND parent, const std::string& login, const std::string& authServer) {
        AccountsWindow window;
        if (!window.create(parent)) {
            return;
        }
        // Like the default interface: the kind of login and the server of the instance, without an account name
        // that belongs to another server.
        if (login == "yggdrasil" || login == "nide8") {
            std::wstring server = Platform::widen(authServer);
            if (!server.empty() && server != remembered.server) {
                remembered.server = server;
                remembered.user.clear();
            }
            remembered.nide8 = login == "nide8";
            PostMessageW(window.GetHwnd(), AccountsWindow::OPEN_EXTERNAL, 0, 0);
        }
        runModal(window);
    }
}
