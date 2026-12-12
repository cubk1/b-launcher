#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/AccountsWindow.h"
#include "app/accounts/Accounts.h"
#include "app/accounts/LittleSkin.h"
#include "app/system/Customization.h"
#include "app/system/Notices.h"
#include "app/system/Platform.h"
#include "ui/exui/Form.h"
#include "ui/exui/widgets/CheckRadio.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ListView.h"
#include "ui/exui/widgets/Menu.h"
#include "ui/exui/widgets/TreeView.h"
#include "ui/exui/windows/Dialogs.h"
#include "ui/exui/windows/ProfileWindow.h"

#include <core/base/i18n.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace ForgottenMelody {

    namespace {
        namespace blb = b_launcher_base;
        using exui::ControlKind;
        using Rows = LiveForm::Rows;

        constexpr Gdiplus::ARGB DANGER_INK = 0xD2C00000;
        constexpr Gdiplus::ARGB MUTED_INK = 0x96000000;

        enum class ServerMode { LittleSkin, Nide8, Custom };

        // Remembered third-party login fields (password is stored via Accounts::rememberLogin).
        struct Typed {
            ServerMode mode = ServerMode::LittleSkin;
            std::wstring customServer;
            std::wstring nide8Server;
            std::wstring user;
            bool rememberPassword = true;
        } remembered;

        int fitButtonWidth(const exui::Widget* widget, int minW, int pad = 20) {
            if (!widget) return minW;
            return std::max(minW, static_cast<int>(std::ceil(exui::widget_detail::UnboundedTextWidth(*widget))) + pad);
        }

        std::string packServer() {
            for (const Customization::Login& rule : Customization::logins()) {
                if (rule.type == "yggdrasil" && !rule.server.empty()) {
                    return rule.server;
                }
            }
            return {};
        }

        bool supportsProfile(const blb::auth::account* account) {
            if (!account) return false;
            return account->type == blb::auth::account_type::microsoft ||
                    account->type == blb::auth::account_type::offline || LittleSkin::supports(*account);
        }

        // Multi-profile picker shown after third-party / LittleSkin browser authentication.
        class ProfileDialog : public LiveForm {
        public:
            enum : uint32_t { TREE = 1, SELECT_ALL, ADD, CANCEL };

            ProfileDialog(std::string username, std::string password)
                : user(std::move(username)), pass(std::move(password)) {}

            bool create(HWND parent) {
                if (!createDialog(*this, parent, I18n::trw("ui.accounts.login.pick_profile"), 380, 360)) {
                    return false;
                }
                SetResizable(true, 320, 260);
                const exui::ControlSpec controls[] = {
                        {SELECT_ALL, ControlKind::Button, {}},
                        {ADD, ControlKind::Button, {}},
                        {CANCEL, ControlKind::Button, {}},
                };
                AddControls(controls);
                auto treePtr = std::make_shared<exui::TreeView>(16, 36, 348, 270);
                treePtr->SetRowHeight(30);
                treePtr->SetHeaderVisible(true);
                treePtr->OnCheckToggled = [this](int idx, exui::TreeView::CheckState state) {
                    const auto& profiles = Accounts::serverProfiles();
                    if (idx >= 0 && idx < (int) profiles.size()) {
                        if (state == exui::TreeView::CheckState::Checked) {
                            picked.insert(profiles[idx].id);
                        } else {
                            picked.erase(profiles[idx].id);
                        }
                        updateButtons();
                    }
                };
                treePtr->OnDoubleClick = [this](int idx) {
                    const auto& profiles = Accounts::serverProfiles();
                    if (idx >= 0 && idx < (int) profiles.size()) {
                        const std::string& pid = profiles[idx].id;
                        if (picked.count(pid)) picked.erase(pid);
                        else picked.insert(pid);
                        rebuildNodes(true);
                        updateButtons();
                    }
                };
                AddControl(TREE, treePtr);

                const auto& profiles = Accounts::serverProfiles();
                if (profiles.size() == 1) {
                    picked.insert(profiles.front().id);
                }

                SetDefaultAction(ADD);
                applyLanguage();
                layout();
                rebuildNodes(false);
                updateButtons();
                startRefreshing();
                return true;
            }

        protected:
            void applyLanguage() {
                SetTitle(I18n::trw("ui.accounts.login.pick_profile"));
                SetText(SELECT_ALL, I18n::trw("ui.panel.edit.select_all"));
                SetText(CANCEL, I18n::trw("common.cancel"));
                Control<exui::TreeView>(TREE).SetColumns(I18n::trw("ui.exui.accounts.col_profile"));
                updateButtons();
                layout();
            }

            void OnResized() override {
                LiveForm::OnResized();
                layout();
            }

            void OnLanguageChanged() override {
                applyLanguage();
                InvalidateBackground();
            }

            void refresh() override {
                const Accounts::ServerLogin state = Accounts::serverLogin();
                if (state == Accounts::ServerLogin::Done || state == Accounts::ServerLogin::Idle) {
                    CloseWindow();
                    return;
                }
                const auto& profiles = Accounts::serverProfiles();
                bool iconChanged = false;
                for (size_t i = 0; i < profiles.size(); ++i) {
                    auto pix = Accounts::face(Accounts::serverCandidate(i));
                    auto it = iconSources.find(profiles[i].id);
                    if (pix && (it == iconSources.end() || it->second != pix)) {
                        iconSources[profiles[i].id] = pix;
                        icons[profiles[i].id] = bitmapFromPixels(*pix);
                        iconChanged = true;
                    }
                }
                if (iconChanged || profiles.size() != lastCount) {
                    rebuildNodes(true);
                }
                updateButtons();
            }

            void OnAction(uint32_t id) override {
                const auto& profiles = Accounts::serverProfiles();
                if (id == SELECT_ALL) {
                    if (picked.size() == profiles.size()) {
                        picked.clear();
                    } else {
                        for (const auto& p : profiles) picked.insert(p.id);
                    }
                    rebuildNodes(true);
                    updateButtons();
                } else if (id == ADD) {
                    if (Accounts::serverLogin() != Accounts::ServerLogin::Choosing) return;
                    std::vector<size_t> indices;
                    for (size_t i = 0; i < profiles.size(); ++i) {
                        if (picked.count(profiles[i].id)) indices.push_back(i);
                    }
                    if (!indices.empty()) {
                        Accounts::chooseProfiles(indices, user, pass);
                        updateButtons();
                    }
                } else if (id == CANCEL) {
                    CloseWindow();
                }
            }

        private:
            std::string user;
            std::string pass;
            std::set<std::string> picked;
            std::map<std::string, std::shared_ptr<const Pixels>> iconSources;
            std::map<std::string, std::shared_ptr<Gdiplus::Bitmap>> icons;
            size_t lastCount = 0;

            void layout() {
                const int w = GetWidth(), h = GetHeight();
                const int pad = 16;
                const int btnH = 30;
                const int btnY = h - pad - btnH;
                if (auto* t = FindControl(TREE)) {
                    t->SetBounds(pad, 36, std::max(120, w - pad * 2), std::max(80, btnY - 36 - 10));
                }
                const int allW = fitButtonWidth(FindControl(SELECT_ALL), 66);
                const int cancelW = fitButtonWidth(FindControl(CANCEL), 74);
                const int addW = fitButtonWidth(FindControl(ADD), 108);
                if (auto* b = FindControl(SELECT_ALL)) b->SetBounds(pad, btnY, allW, btnH);
                if (auto* b = FindControl(CANCEL)) b->SetBounds(w - pad - cancelW, btnY, cancelW, btnH);
                if (auto* b = FindControl(ADD)) b->SetBounds(w - pad - cancelW - 8 - addW, btnY, addW, btnH);
            }

            void rebuildNodes(bool preserveScroll) {
                const auto& profiles = Accounts::serverProfiles();
                lastCount = profiles.size();
                std::vector<exui::TreeView::Node> nodes;
                nodes.reserve(profiles.size());
                for (const auto& p : profiles) {
                    exui::TreeView::Node node;
                    node.label = Platform::widen(p.name);
                    node.checkable = true;
                    node.check = picked.count(p.id) ? exui::TreeView::CheckState::Checked
                                                    : exui::TreeView::CheckState::Unchecked;
                    if (auto it = icons.find(p.id); it != icons.end()) {
                        node.icon = it->second;
                    }
                    nodes.push_back(std::move(node));
                }
                Control<exui::TreeView>(TREE).SetNodes(std::move(nodes), preserveScroll);
            }

            void updateButtons() {
                const bool working = Accounts::serverLogin() == Accounts::ServerLogin::Working;
                const int chosen = static_cast<int>(picked.size());
                std::wstring addLabel = working ? I18n::trw("common.adding")
                        : chosen > 0            ? I18n::trwf(chosen == 1 ? I18n::key("ui.accounts.login.add_count_one")
                                                                         : I18n::key("ui.accounts.login.add_count_other"),
                                                             chosen)
                                                : I18n::trw("ui.accounts.login.add_account");
                if (Text(ADD) != addLabel) {
                    UpdateText(ADD, addLabel);
                    layout();
                }
                FindControl(ADD)->SetEnabled(!working && chosen > 0);
                FindControl(SELECT_ALL)->SetEnabled(!working && !Accounts::serverProfiles().empty());
                FindControl(CANCEL)->SetEnabled(!working);
            }
        };

        // Third-party login dialog: LittleSkin (password or browser OAuth), Nide8, or custom Yggdrasil server.
        class ExternalDialog : public LiveForm {
        public:
            enum : uint32_t {
                KIND = 1,
                LITTLESKIN,
                NIDE8,
                CUSTOM,
                SERVER_LABEL,
                SERVER,
                USER_LABEL,
                USER,
                PASSWORD_LABEL,
                PASSWORD,
                REMEMBER,
                STATUS,
                BROWSER_OR_ADMIN,
                REGISTER,
                LOGIN,
                CANCEL
            };

            bool create(HWND parent) {
                if (!createDialog(*this, parent, I18n::trw("ui.accounts.login.third_party"), 530, 266)) {
                    return false;
                }
                const exui::ControlSpec controls[] = {
                        {KIND, ControlKind::Label, {20, 38, 98, 24}},
                        {LITTLESKIN, ControlKind::Radio, {122, 38, 108, 24}},
                        {NIDE8, ControlKind::Radio, {234, 38, 120, 24}},
                        {CUSTOM, ControlKind::Radio, {358, 38, 152, 24}},
                        {SERVER_LABEL, ControlKind::Label, {20, 72, 98, 24}},
                        {SERVER, ControlKind::Edit, {122, 72, 388, 24}},
                        {USER_LABEL, ControlKind::Label, {20, 106, 98, 24}},
                        {USER, ControlKind::Edit, {122, 106, 388, 24}},
                        {PASSWORD_LABEL, ControlKind::Label, {20, 140, 98, 24}},
                        {PASSWORD, ControlKind::Edit, {122, 140, 388, 24}},
                        {REMEMBER, ControlKind::Check, {122, 172, 200, 24}},
                        {STATUS, ControlKind::Label, {326, 172, 184, 24}},
                        {BROWSER_OR_ADMIN, ControlKind::Button, {20, 214, 132, 32}},
                        {REGISTER, ControlKind::Button, {160, 214, 94, 32}},
                        {LOGIN, ControlKind::Button, {336, 214, 84, 32}},
                        {CANCEL, ControlKind::Button, {428, 214, 82, 32}},
                };
                AddControls(controls);
                GroupRadios({LITTLESKIN, NIDE8, CUSTOM});
                Control<exui::EditBox>(PASSWORD).SetPasswordMode(true);
                Control<exui::Label>(STATUS).SetAlignment(Gdiplus::StringAlignmentFar, Gdiplus::StringAlignmentCenter);
                Control<exui::Label>(STATUS).SetTextColor(MUTED_INK);

                if (remembered.mode == ServerMode::Nide8) SetChecked(NIDE8, true);
                else if (remembered.mode == ServerMode::Custom) SetChecked(CUSTOM, true);
                else SetChecked(LITTLESKIN, true);
                SetChecked(REMEMBER, remembered.rememberPassword);
                syncServerField(false);
                if (!remembered.user.empty()) SetText(USER, remembered.user);
                recallCredentials(true);

                Control<exui::EditBox>(SERVER).OnTextChanged = [this](const std::wstring& text) {
                    if (currentMode() == ServerMode::Nide8) remembered.nide8Server = text;
                    else if (currentMode() == ServerMode::Custom) remembered.customServer = text;
                    if (Text(USER).empty() && Text(PASSWORD).empty()) {
                        recallCredentials(false);
                    }
                    refresh();
                };

                SetDefaultAction(LOGIN);
                applyLanguage();
                layoutButtons();
                startRefreshing();
                return true;
            }

            exui::Widget* initialFocus() const {
                if (currentMode() != ServerMode::LittleSkin && Text(SERVER).empty()) return FindControl(SERVER);
                if (Text(USER).empty()) return FindControl(USER);
                if (Text(PASSWORD).empty()) return FindControl(PASSWORD);
                return FindControl(LOGIN);
            }

        protected:
            void applyLanguage() {
                SetText(KIND, I18n::trw("ui.accounts.login.auth_server"));
                SetText(LITTLESKIN, L"LittleSkin");
                SetText(NIDE8, I18n::trw("ui.exui.accounts.nide8"));
                SetText(CUSTOM, I18n::trw("ui.accounts.server.custom"));
                SetText(PASSWORD_LABEL, I18n::trw("ui.accounts.login.password"));
                SetText(REMEMBER, I18n::trw("ui.accounts.login.remember_password"));
                SetText(REGISTER, I18n::trw("ui.accounts.login.register"));
                SetText(LOGIN, I18n::trw("ui.accounts.login.submit"));
                SetText(CANCEL, I18n::trw("common.cancel"));
                updateModeCopy();
                layoutButtons();
            }

            void OnLanguageChanged() override {
                applyLanguage();
                refresh();
                InvalidateBackground();
            }

            void refresh() override {
                updateModeCopy();
                const Accounts::ServerLogin state = Accounts::serverLogin();
                if (state == Accounts::ServerLogin::Done) {
                    if (!viaBrowser) {
                        if (Checked(REMEMBER)) {
                            Accounts::rememberLogin(loginType(), loginAddress(), lastUser, lastPassword);
                        } else {
                            Accounts::forgetLogin(loginType(), loginAddress());
                        }
                    }
                    remembered.rememberPassword = Checked(REMEMBER);
                    viaBrowser = false;
                    Accounts::finishServerLogin();
                    CloseWindow();
                    return;
                }
                if (state == Accounts::ServerLogin::Choosing && !choosing) {
                    choosing = true;
                    PostMessageW(GetHwnd(), CHOOSE_PROFILE, 0, 0);
                }
                const bool idle = state == Accounts::ServerLogin::Idle;
                if (idle) viaBrowser = false;
                std::wstring status;
                if (state == Accounts::ServerLogin::Working) {
                    status = I18n::trw(viaBrowser ? I18n::key("ui.accounts.authorize_in_browser")
                                                  : I18n::key("ui.accounts.login.signing_in"));
                }
                UpdateText(STATUS, status);
                FindControl(LOGIN)->SetEnabled(idle);
                FindControl(LITTLESKIN)->SetEnabled(idle);
                FindControl(NIDE8)->SetEnabled(idle);
                FindControl(CUSTOM)->SetEnabled(idle);
                FindControl(SERVER)->SetEnabled(idle && currentMode() != ServerMode::LittleSkin);
                FindControl(USER)->SetEnabled(idle);
                FindControl(PASSWORD)->SetEnabled(idle);
                FindControl(REMEMBER)->SetEnabled(idle);
                FindControl(BROWSER_OR_ADMIN)->SetEnabled(idle || currentMode() == ServerMode::Nide8);
            }

            LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp) override {
                if (msg == CHOOSE_PROFILE) {
                    ProfileDialog dialog(viaBrowser ? std::string() : lastUser,
                                         viaBrowser ? std::string() : lastPassword);
                    if (dialog.create(GetHwnd())) {
                        runModal(dialog);
                    }
                    if (Accounts::serverLogin() == Accounts::ServerLogin::Choosing) {
                        Accounts::cancelServerLogin();
                    }
                    choosing = false;
                    refresh();
                    return 0;
                }
                return LiveForm::HandleMessage(msg, wp, lp);
            }

            void OnAction(uint32_t id) override {
                switch (id) {
                    case LITTLESKIN:
                    case NIDE8:
                    case CUSTOM:
                        remembered.mode = currentMode();
                        syncServerField(true);
                        recallCredentials(true);
                        updateModeCopy();
                        layoutButtons();
                        break;
                    case LOGIN: submitPassword(); break;
                    case CANCEL: CloseWindow(); break;
                    case REGISTER: Platform::openUrl(registerUrl()); break;
                    case BROWSER_OR_ADMIN:
                        if (currentMode() == ServerMode::Nide8) {
                            Platform::openUrl(std::string(blb::auth::nide8_admin_url));
                        } else if (currentMode() == ServerMode::LittleSkin &&
                                   Accounts::serverLogin() == Accounts::ServerLogin::Idle) {
                            viaBrowser = true;
                            lastUser.clear();
                            lastPassword.clear();
                            Accounts::startBrowserLogin();
                        }
                        break;
                    case REMEMBER:
                        remembered.rememberPassword = Checked(REMEMBER);
                        break;
                }
                refresh();
            }

        private:
            static constexpr UINT CHOOSE_PROFILE = WM_APP + 1;

            bool choosing = false;
            bool viaBrowser = false;
            std::string lastUser;
            std::string lastPassword;

            ServerMode currentMode() const {
                if (Checked(NIDE8)) return ServerMode::Nide8;
                if (Checked(CUSTOM)) return ServerMode::Custom;
                return ServerMode::LittleSkin;
            }

            blb::auth::account_type loginType() const {
                return currentMode() == ServerMode::Nide8 ? blb::auth::account_type::nide8
                                                          : blb::auth::account_type::yggdrasil;
            }

            std::string loginAddress() const {
                if (currentMode() == ServerMode::LittleSkin) return std::string(blb::auth::littleskin_api);
                return trimmed(Text(SERVER));
            }

            void syncServerField(bool clearPasswordIfMissing) {
                const ServerMode mode = currentMode();
                if (mode == ServerMode::LittleSkin) {
                    SetText(SERVER, Platform::widen(std::string(blb::auth::littleskin_api)));
                } else if (mode == ServerMode::Nide8) {
                    SetText(SERVER, remembered.nide8Server);
                } else {
                    SetText(SERVER, remembered.customServer);
                }
                if (clearPasswordIfMissing) {
                    SetText(PASSWORD, L"");
                }
            }

            void recallCredentials(bool overwritePassword) {
                if (auto saved = Accounts::rememberedLogin(loginType(), loginAddress())) {
                    if (Text(USER).empty() || Platform::narrow(Text(USER)) == saved->username) {
                        SetText(USER, Platform::widen(saved->username));
                        if (overwritePassword || Text(PASSWORD).empty()) {
                            SetText(PASSWORD, Platform::widen(saved->password));
                        }
                    }
                }
            }

            void updateModeCopy() {
                const ServerMode mode = currentMode();
                SetTitle(I18n::trw(mode == ServerMode::LittleSkin ? I18n::key("ui.accounts.login.title_littleskin")
                                   : mode == ServerMode::Nide8    ? I18n::key("ui.accounts.login.title_nide8")
                                                                  : I18n::key("ui.accounts.login.third_party")));
                UpdateText(SERVER_LABEL, I18n::trw(mode == ServerMode::Nide8 ? I18n::key("ui.accounts.login.server_id")
                                                                             : I18n::key("ui.accounts.login.server_url")));
                UpdateText(USER_LABEL, I18n::trw(mode == ServerMode::Nide8 ? I18n::key("ui.accounts.login.user_nide8")
                                                                           : I18n::key("ui.accounts.login.user_yggdrasil")));
                const bool showLeft = (mode == ServerMode::LittleSkin || mode == ServerMode::Nide8);
                if (FindControl(BROWSER_OR_ADMIN)->IsVisible() != showLeft) {
                    FindControl(BROWSER_OR_ADMIN)->SetVisible(showLeft);
                }
                if (showLeft) {
                    UpdateText(BROWSER_OR_ADMIN,
                               I18n::trw(mode == ServerMode::Nide8 ? I18n::key("ui.accounts.login.nide8_admin")
                                                                   : I18n::key("ui.accounts.login.via_browser")));
                }
                const bool registrable = !registerUrl().empty();
                if (FindControl(REGISTER)->IsVisible() != registrable) {
                    FindControl(REGISTER)->SetVisible(registrable);
                }
            }

            void layoutButtons() {
                const int w = GetWidth();
                const int y = 214, h = 32;
                int leftX = 20;
                if (FindControl(BROWSER_OR_ADMIN)->IsVisible()) {
                    const int bw = fitButtonWidth(FindControl(BROWSER_OR_ADMIN), 116);
                    FindControl(BROWSER_OR_ADMIN)->SetBounds(leftX, y, bw, h);
                    leftX += bw + 8;
                }
                if (FindControl(REGISTER)->IsVisible()) {
                    const int rw = fitButtonWidth(FindControl(REGISTER), 84);
                    FindControl(REGISTER)->SetBounds(leftX, y, rw, h);
                }
                const int cancelW = fitButtonWidth(FindControl(CANCEL), 78);
                const int loginW = fitButtonWidth(FindControl(LOGIN), 84);
                FindControl(CANCEL)->SetBounds(w - 20 - cancelW, y, cancelW, h);
                FindControl(LOGIN)->SetBounds(w - 20 - cancelW - 8 - loginW, y, loginW, h);
            }

            std::string registerUrl() const {
                return Accounts::registrationUrl(loginType(), loginAddress());
            }

            void submitPassword() {
                if (Accounts::serverLogin() != Accounts::ServerLogin::Idle) return;
                const auto type = loginType();
                const std::string server = loginAddress();
                const std::string user = trimmed(Text(USER));
                const std::string password = Platform::narrow(Text(PASSWORD));
                const std::string problem = Accounts::serverLoginProblem(type, server, user, password);
                if (!problem.empty()) {
                    message(GetHwnd(), Platform::widen(problem), GetTitle());
                    return;
                }
                remembered.mode = currentMode();
                if (remembered.mode == ServerMode::Nide8) remembered.nide8Server = Text(SERVER);
                else if (remembered.mode == ServerMode::Custom) remembered.customServer = Text(SERVER);
                remembered.user = Text(USER);
                remembered.rememberPassword = Checked(REMEMBER);
                viaBrowser = false;
                lastUser = user;
                lastPassword = password;
                Accounts::startServerLogin(type, server, user, password);
                refresh();
            }
        };

        // Batch Microsoft account importer from other launchers (HMCL / PCL / Prism / Official).
        class ImportWindow : public LiveForm {
        public:
            enum : uint32_t { FOUND = 1, SELECT_ALL, RESCAN, TAKE, CLOSE };

            bool create(HWND parent) {
                if (!createDialog(*this, parent, I18n::trw("ui.accounts.welcome.import_title"), 580, 360)) {
                    return false;
                }
                SetResizable(true, 460, 280);
                const exui::ControlSpec controls[] = {
                        {SELECT_ALL, ControlKind::Button, {}},
                        {RESCAN, ControlKind::Button, {}},
                        {TAKE, ControlKind::Button, {}},
                        {CLOSE, ControlKind::Button, {}},
                };
                AddControls(controls);
                auto treePtr = std::make_shared<exui::TreeView>(16, 36, 548, 270);
                treePtr->SetRowHeight(28);
                treePtr->SetHeaderVisible(true);
                treePtr->OnCheckToggled = [this](int idx, exui::TreeView::CheckState state) {
                    const auto& found = Accounts::found();
                    if (idx >= 0 && idx < (int) found.size()) {
                        const std::string& tok = found[idx].source.refreshToken;
                        if (state == exui::TreeView::CheckState::Checked) picked.insert(tok);
                        else picked.erase(tok);
                        updateButtons();
                    }
                };
                treePtr->OnDoubleClick = [this](int idx) {
                    const auto& found = Accounts::found();
                    if (idx >= 0 && idx < (int) found.size() && isImportable(found[idx])) {
                        const std::string& tok = found[idx].source.refreshToken;
                        if (picked.count(tok)) picked.erase(tok);
                        else picked.insert(tok);
                        rebuildTree(true);
                        updateButtons();
                    }
                };
                AddControl(FOUND, treePtr);

                applyLanguage();
                layout();
                if (Accounts::found().empty() && !Accounts::scanning()) {
                    Accounts::rescan();
                }
                startRefreshing();
                return true;
            }

        protected:
            void applyLanguage() {
                SetTitle(I18n::trw("ui.accounts.welcome.import_title"));
                SetText(SELECT_ALL, I18n::trw("ui.panel.edit.select_all"));
                SetText(RESCAN, I18n::trw("ui.settings.game.java.rescan"));
                SetText(CLOSE, I18n::trw("common.close_action"));
                Control<exui::TreeView>(FOUND).SetColumns(I18n::trw("common.name"),
                                                          I18n::trw("ui.exui.accounts.col_launcher"), 150,
                                                          I18n::trw("common.status"), 110);
                updateButtons();
                layout();
            }

            void OnResized() override {
                LiveForm::OnResized();
                layout();
            }

            void OnLanguageChanged() override {
                applyLanguage();
                lastSig.clear();
                refresh();
                InvalidateBackground();
            }

            void refresh() override {
                const auto& found = Accounts::found();
                for (const auto& entry : found) {
                    if (seenTokens.insert(entry.source.refreshToken).second && isImportable(entry)) {
                        picked.insert(entry.source.refreshToken);
                    }
                }
                std::string sig = Accounts::scanning() ? "1|" : "0|";
                for (const auto& entry : found) {
                    sig += entry.source.launcher + '\x1f' + entry.source.name + '\x1f' +
                            std::to_string(static_cast<int>(entry.state)) + '\n';
                }
                if (sig != lastSig) {
                    lastSig = std::move(sig);
                    rebuildTree(true);
                }
                updateButtons();
            }

            void OnAction(uint32_t id) override {
                const auto& found = Accounts::found();
                if (id == SELECT_ALL) {
                    int readyCount = 0, tickedReady = 0;
                    for (const auto& entry : found) {
                        if (!isImportable(entry)) continue;
                        ++readyCount;
                        if (picked.count(entry.source.refreshToken)) ++tickedReady;
                    }
                    if (tickedReady == readyCount) {
                        picked.clear();
                    } else {
                        for (const auto& entry : found) {
                            if (isImportable(entry)) picked.insert(entry.source.refreshToken);
                        }
                    }
                    rebuildTree(true);
                    updateButtons();
                } else if (id == RESCAN) {
                    Accounts::rescan();
                } else if (id == TAKE) {
                    for (size_t i = 0; i < found.size(); ++i) {
                        if (isImportable(found[i]) && picked.count(found[i].source.refreshToken)) {
                            Accounts::import(i);
                        }
                    }
                } else if (id == CLOSE) {
                    CloseWindow();
                    return;
                }
                refresh();
            }

        private:
            std::set<std::string> seenTokens;
            std::set<std::string> picked;
            std::string lastSig;

            static bool isImportable(const Accounts::Found& entry) {
                return entry.state == Accounts::Found::State::Ready || entry.state == Accounts::Found::State::Failed;
            }

            static std::wstring stateOf(Accounts::Found::State state) {
                switch (state) {
                    case Accounts::Found::State::Importing: return I18n::trw("common.importing");
                    case Accounts::Found::State::Imported: return I18n::trw("ui.accounts.import.imported");
                    case Accounts::Found::State::Failed: return I18n::trw("ui.accounts.import.failed");
                    default: return L"";
                }
            }

            void layout() {
                const int w = GetWidth(), h = GetHeight();
                const int pad = 16, btnH = 30, btnY = h - pad - btnH;
                if (auto* t = FindControl(FOUND)) {
                    t->SetBounds(pad, 36, std::max(160, w - pad * 2), std::max(80, btnY - 36 - 10));
                }
                const int allW = fitButtonWidth(FindControl(SELECT_ALL), 66);
                const int rescanW = fitButtonWidth(FindControl(RESCAN), 82);
                const int closeW = fitButtonWidth(FindControl(CLOSE), 72);
                const int takeW = fitButtonWidth(FindControl(TAKE), 104);
                if (auto* b = FindControl(SELECT_ALL)) b->SetBounds(pad, btnY, allW, btnH);
                if (auto* b = FindControl(RESCAN)) b->SetBounds(pad + allW + 8, btnY, rescanW, btnH);
                if (auto* b = FindControl(CLOSE)) b->SetBounds(w - pad - closeW, btnY, closeW, btnH);
                if (auto* b = FindControl(TAKE)) b->SetBounds(w - pad - closeW - 8 - takeW, btnY, takeW, btnH);
            }

            void rebuildTree(bool preserveScroll) {
                const auto& found = Accounts::found();
                auto& tree = Control<exui::TreeView>(FOUND);
                tree.SetEmptyText(I18n::trw(Accounts::scanning() ? I18n::key("common.searching")
                                                                 : I18n::key("ui.accounts.import.none_found")));
                std::vector<exui::TreeView::Node> nodes;
                nodes.reserve(found.size());
                int unnamed = 0;
                for (const auto& entry : found) {
                    exui::TreeView::Node node;
                    node.label = entry.source.name.empty() ? I18n::trwf("ui.accounts.unnamed", ++unnamed)
                                                           : Platform::widen(entry.source.name);
                    node.status = Platform::widen(entry.source.launcher);
                    node.detail = stateOf(entry.state);
                    node.checkable = isImportable(entry);
                    if (node.checkable) {
                        node.check = picked.count(entry.source.refreshToken) ? exui::TreeView::CheckState::Checked
                                                                             : exui::TreeView::CheckState::Unchecked;
                    }
                    if (entry.state == Accounts::Found::State::Failed) node.statusColor = DANGER_INK;
                    nodes.push_back(std::move(node));
                }
                tree.SetNodes(std::move(nodes), preserveScroll);
            }

            void updateButtons() {
                const auto& found = Accounts::found();
                int readyCount = 0, chosen = 0;
                for (const auto& entry : found) {
                    if (!isImportable(entry)) continue;
                    ++readyCount;
                    if (picked.count(entry.source.refreshToken)) ++chosen;
                }
                const std::wstring takeLabel = chosen > 0
                        ? I18n::trwf(chosen == 1 ? I18n::key("ui.accounts.import.selected_one")
                                                 : I18n::key("ui.accounts.import.selected_other"),
                                     chosen)
                        : I18n::trw("ui.accounts.import");
                if (Text(TAKE) != takeLabel) {
                    UpdateText(TAKE, takeLabel);
                    layout();
                }
                FindControl(RESCAN)->SetEnabled(!Accounts::scanning());
                FindControl(SELECT_ALL)->SetEnabled(readyCount > 0);
                FindControl(TAKE)->SetEnabled(chosen > 0);
            }
        };

        // Resizable account manager with avatars, context menu, keyboard shortcuts, and custom-launcher restrictions.
        class AccountsWindow : public LiveForm {
        public:
            enum : uint32_t { LIST = 1, MICROSOFT, OFFLINE, EXTERNAL, IMPORT, PROFILE, REMOVE, CURRENT };
            enum : int {
                CMD_SET_CURRENT = 1,
                CMD_PROFILE,
                CMD_REFRESH,
                CMD_RELOGIN,
                CMD_COPY_UUID,
                CMD_DELETE,
            };
            static constexpr UINT OPEN_EXTERNAL = WM_APP + 1;

            bool create(HWND parent) {
                if (!createDialog(*this, parent, I18n::trw("ui.exui.accounts.title"), 820, 470,
                                  exui::CaptionButtonMask::Title | exui::CaptionButtonMask::Minimize |
                                          exui::CaptionButtonMask::Maximize | exui::CaptionButtonMask::Close)) {
                    return false;
                }
                SetResizable(true, 680, 380);
                const exui::ControlSpec controls[] = {
                        {LIST, ControlKind::List, {16, 36, 788, 376}},
                        {MICROSOFT, ControlKind::Button, {}},
                        {OFFLINE, ControlKind::Button, {}},
                        {EXTERNAL, ControlKind::Button, {}},
                        {IMPORT, ControlKind::Button, {}},
                        {PROFILE, ControlKind::Button, {}},
                        {REMOVE, ControlKind::Button, {}},
                        {CURRENT, ControlKind::Button, {}},
                };
                AddControls(controls);

                auto& list = Control<exui::ListView>(LIST);
                list.SetRowHeight(32);
                list.InsertColumn(L"", 240);
                list.InsertColumn(L"", 170);
                list.InsertColumn(L"", 350);
                list.OnDoubleClick = [this](int row) {
                    if (row >= 0 && row < (int) shownKeys.size() && !shownKeys[row].empty()) {
                        Accounts::select(shownKeys[row]);
                        refresh();
                    }
                };
                list.OnRightClick = [this](int row, POINT pt) { showRowMenu(row, pt); };

                contextMenu.OnCommand = [this](int cmd) { handleMenuCommand(cmd); };

                applyLanguage();
                layout();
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
                list.SetEmptyText(I18n::trw("ui.accounts.welcome.empty"));
                layout();
            }

            void OnResized() override {
                LiveForm::OnResized();
                layout();
            }

            void OnLanguageChanged() override {
                applyLanguage();
                shown.clear();
                refresh();
                InvalidateBackground();
            }

            void refresh() override {
                const auto* current = Accounts::current();
                const std::string currentKey = current != nullptr ? Accounts::keyOf(*current) : std::string();
                std::vector<std::string> keys;
                Rows rows;
                const auto& accounts = Accounts::list();
                for (const auto& account : accounts) {
                    std::string key = Accounts::keyOf(account);
                    rows.push_back({Platform::widen(account.name), Platform::widen(Accounts::kindOf(account)),
                                    statusOf(key, key == currentKey)});
                    keys.push_back(std::move(key));
                }
                const Accounts::Login login = Accounts::login();
                if (login != Accounts::Login::Idle) {
                    rows.push_back({I18n::trw("ui.accounts.add.microsoft"), I18n::trw("accounts.kind.microsoft"),
                                    I18n::trw(login == Accounts::Login::Browser
                                                      ? I18n::key("ui.accounts.login.finish_in_browser")
                                                      : I18n::key("ui.accounts.login.signing_in"))});
                    keys.emplace_back();
                }

                auto& list = Control<exui::ListView>(LIST);
                fill(list, shown, shownKeys, std::move(rows), std::move(keys));

                for (size_t i = 0; i < shownKeys.size(); ++i) {
                    const std::string& key = shownKeys[i];
                    if (key.empty()) {
                        list.SetRowIcon((int) i, nullptr);
                        list.SetCellTextColor((int) i, 2, MUTED_INK);
                        continue;
                    }
                    const auto* acc = Accounts::find(key);
                    if (acc) {
                        auto pix = Accounts::face(*acc);
                        if (pix) {
                            auto& cached = avatarCache[key];
                            if (cached.source != pix) {
                                cached.source = pix;
                                cached.bitmap = bitmapFromPixels(*pix);
                            }
                            list.SetRowIcon((int) i, cached.bitmap);
                        } else {
                            list.SetRowIcon((int) i, nullptr);
                        }
                    }
                    list.SetCellTextColor((int) i, 2, Accounts::expired(key) ? DANGER_INK : 0);
                }

                const bool allowMs = Customization::loginAllowed("microsoft", "");
                const bool allowOffline = Customization::loginAllowed("offline", "");
                const bool allowExt = Customization::loginAllowed("yggdrasil", "");
                bool layoutChanged = false;
                auto syncVis = [&](uint32_t id, bool vis) {
                    if (FindControl(id)->IsVisible() != vis) {
                        FindControl(id)->SetVisible(vis);
                        layoutChanged = true;
                    }
                };
                syncVis(MICROSOFT, allowMs);
                syncVis(OFFLINE, allowOffline);
                syncVis(EXTERNAL, allowExt);
                syncVis(IMPORT, allowMs);

                const std::wstring msLabel = I18n::trw(login == Accounts::Login::Idle
                                                               ? I18n::key("ui.exui.accounts.add_microsoft")
                                                               : I18n::key("ui.exui.accounts.cancel_login"));
                if (Text(MICROSOFT) != msLabel) {
                    UpdateText(MICROSOFT, msLabel);
                    layoutChanged = true;
                }
                if (layoutChanged) layout();

                const bool offlineOk = Accounts::canAddOffline();
                FindControl(OFFLINE)->SetEnabled(offlineOk);
                FindControl(OFFLINE)->SetTooltipText(
                        offlineOk ? std::wstring() : I18n::trw("ui.accounts.add.offline_locked"));

                const std::string key = selectedKey();
                const auto* selected = Accounts::find(key);
                FindControl(PROFILE)->SetEnabled(supportsProfile(selected));
                FindControl(REMOVE)->SetEnabled(!key.empty());
                FindControl(CURRENT)->SetEnabled(!key.empty() && key != currentKey);
            }

            void OnAction(uint32_t id) override {
                switch (id) {
                    case MICROSOFT:
                        if (Accounts::login() == Accounts::Login::Idle) Accounts::startLogin();
                        else Accounts::cancelLogin();
                        break;
                    case OFFLINE:
                        if (!Accounts::canAddOffline()) break;
                        askName(GetHwnd(), I18n::trw("ui.accounts.offline.add_title"),
                                I18n::trw("ui.accounts.offline.player_name"), L"", [](const std::wstring& name) {
                                    return Platform::widen(Accounts::addOffline(Platform::narrow(name)));
                                });
                        break;
                    case EXTERNAL: {
                        const std::string forced = packServer();
                        if (!forced.empty() && remembered.customServer.empty()) {
                            if (blb::auth::same_yggdrasil_server(forced, blb::auth::littleskin_api)) {
                                remembered.mode = ServerMode::LittleSkin;
                            } else {
                                remembered.mode = ServerMode::Custom;
                                remembered.customServer = Platform::widen(forced);
                            }
                        }
                        external();
                        break;
                    }
                    case IMPORT: {
                        ImportWindow window;
                        if (window.create(GetHwnd())) runModal(window);
                        break;
                    }
                    case REMOVE: deleteAccount(selectedKey()); break;
                    case CURRENT: Accounts::select(selectedKey()); break;
                    case PROFILE:
                        if (const auto* acc = Accounts::find(selectedKey()); supportsProfile(acc)) {
                            showProfile(GetHwnd(), selectedKey());
                        }
                        break;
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
                if (msg == WM_KEYDOWN) {
                    if (wp == VK_DELETE) {
                        const std::string key = selectedKey();
                        if (!key.empty()) {
                            deleteAccount(key);
                            refresh();
                            return 0;
                        }
                    } else if (wp == VK_F5) {
                        const std::string key = selectedKey();
                        if (const auto* acc = Accounts::find(key);
                            acc && acc->type != blb::auth::account_type::offline && !Accounts::busy(key) &&
                            !Accounts::expired(key)) {
                            Accounts::refresh(key);
                            refresh();
                            return 0;
                        }
                    }
                }
                return LiveForm::HandleMessage(msg, wp, lp);
            }

        private:
            struct AvatarEntry {
                std::shared_ptr<const Pixels> source;
                std::shared_ptr<Gdiplus::Bitmap> bitmap;
            };

            Rows shown;
            std::vector<std::string> shownKeys;
            std::map<std::string, AvatarEntry> avatarCache;
            exui::Menu contextMenu;
            std::string menuKey;

            void layout() {
                const int w = GetWidth(), h = GetHeight();
                const int pad = 16;
                const int btnH = 32;
                const int btnY = h - pad - btnH;
                const int listW = std::max(240, w - pad * 2);
                const int listH = std::max(140, btnY - 36 - 10);
                if (auto* lv = FindControl(LIST)) {
                    lv->SetBounds(pad, 36, listW, listH);
                    auto& list = Control<exui::ListView>(LIST);
                    const int inner = std::max(200, listW - 18);
                    const int colName = std::clamp(inner * 34 / 100, 160, 320);
                    const int colType = std::clamp(inner * 24 / 100, 120, 220);
                    const int colStatus = std::max(120, inner - colName - colType);
                    list.SetColumnWidth(0, colName);
                    list.SetColumnWidth(1, colType);
                    list.SetColumnWidth(2, colStatus);
                }
                int lx = pad;
                for (uint32_t id : {MICROSOFT, OFFLINE, EXTERNAL, IMPORT}) {
                    auto* b = FindControl(id);
                    if (!b || !b->IsVisible()) continue;
                    const int bw = fitButtonWidth(b, id == IMPORT ? 64 : 88, 16);
                    b->SetBounds(lx, btnY, bw, btnH);
                    lx += bw + 6;
                }
                int rx = w - pad;
                for (uint32_t id : {CURRENT, REMOVE, PROFILE}) {
                    auto* b = FindControl(id);
                    if (!b || !b->IsVisible()) continue;
                    const int bw = fitButtonWidth(b, id == REMOVE ? 64 : 80, 16);
                    rx -= bw;
                    b->SetBounds(rx, btnY, bw, btnH);
                    rx -= 6;
                }
            }

            void external() {
                ExternalDialog dialog;
                if (dialog.create(GetHwnd())) {
                    runModal(dialog, dialog.initialFocus());
                }
                if (Accounts::serverLogin() == Accounts::ServerLogin::Done) {
                    Accounts::finishServerLogin();
                } else if (Accounts::serverLogin() != Accounts::ServerLogin::Idle) {
                    Accounts::cancelServerLogin();
                }
                refresh();
            }

            void deleteAccount(const std::string& key) {
                const auto* account = Accounts::find(key);
                if (account != nullptr &&
                    message(GetHwnd(), I18n::trwf("ui.exui.accounts.delete_confirm", account->name),
                            I18n::trw("ui.exui.accounts.title"), exui::MsgBoxButtons::OkCancel,
                            {I18n::trw("common.cancel"), I18n::trw("common.delete")}) == 0) {
                    Accounts::remove(key);
                }
            }

            void showRowMenu(int row, POINT pt) {
                if (row < 0 || row >= (int) shownKeys.size() || shownKeys[row].empty()) return;
                menuKey = shownKeys[row];
                const auto* account = Accounts::find(menuKey);
                if (!account) return;
                const auto* current = Accounts::current();
                const bool isCurrent = current && Accounts::keyOf(*current) == menuKey;
                const bool expired = Accounts::expired(menuKey);
                const bool busy = Accounts::busy(menuKey);
                const bool online = account->type != blb::auth::account_type::offline;

                std::vector<exui::MenuItem> items;
                items.push_back({CMD_SET_CURRENT, I18n::trw("ui.accounts.menu.set_current"), !isCurrent});
                if (supportsProfile(account)) {
                    items.push_back({CMD_PROFILE, I18n::trw("ui.accounts.profile.title"), true});
                }
                items.push_back({.separator = true});
                if (online) {
                    if (expired) {
                        const bool canRelogin = account->type != blb::auth::account_type::microsoft ||
                                Accounts::login() == Accounts::Login::Idle;
                        items.push_back({CMD_RELOGIN, I18n::trw("ui.accounts.relogin"), canRelogin});
                    } else {
                        items.push_back({CMD_REFRESH, I18n::trw("common.refresh"), !busy});
                    }
                }
                items.push_back({CMD_COPY_UUID, I18n::trw("ui.accounts.menu.copy_uuid"), true});
                items.push_back({.separator = true});
                items.push_back({CMD_DELETE, I18n::trw("common.delete"), true});
                contextMenu.SetItems(std::move(items));
                contextMenu.Show(GetHwnd(), pt);
            }

            void handleMenuCommand(int cmd) {
                const std::string key = menuKey;
                const auto* account = Accounts::find(key);
                if (!account) return;
                switch (cmd) {
                    case CMD_SET_CURRENT: Accounts::select(key); break;
                    case CMD_PROFILE:
                        if (supportsProfile(account)) showProfile(GetHwnd(), key);
                        break;
                    case CMD_REFRESH:
                        if (!Accounts::busy(key)) Accounts::refresh(key);
                        break;
                    case CMD_RELOGIN:
                        if (account->type == blb::auth::account_type::microsoft) {
                            if (Accounts::login() == Accounts::Login::Idle) Accounts::startLogin();
                        } else if (blb::auth::is_yggdrasil(account->type)) {
                            if (account->type == blb::auth::account_type::nide8) {
                                remembered.mode = ServerMode::Nide8;
                                remembered.nide8Server = Platform::widen(account->server);
                            } else if (blb::auth::same_yggdrasil_server(account->server, blb::auth::littleskin_api)) {
                                remembered.mode = ServerMode::LittleSkin;
                            } else {
                                remembered.mode = ServerMode::Custom;
                                remembered.customServer = Platform::widen(account->server);
                            }
                            remembered.user = Platform::widen(account->username);
                            external();
                        }
                        break;
                    case CMD_COPY_UUID:
                        if (Platform::setClipboardText(Accounts::formatUuid(account->uuid))) {
                            Notices::add(Notices::Kind::Done, std::string(I18n::tr("ui.exui.accounts.uuid_copied")),
                                         2000);
                        }
                        break;
                    case CMD_DELETE: deleteAccount(key); break;
                }
                refresh();
            }

            std::string selectedKey() const {
                return LiveForm::selectedKey(Control<exui::ListView>(LIST), shownKeys);
            }

            static std::wstring statusOf(const std::string& key, bool current) {
                const std::string_view first = current ? I18n::tr("ui.exui.accounts.status_current") : std::string_view{};
                std::string_view second;
                if (Accounts::busy(key)) {
                    second = I18n::tr("ui.exui.accounts.status_refreshing");
                } else if (Accounts::expired(key)) {
                    second = I18n::tr("ui.accounts.card.relogin_required");
                }
                if (!first.empty() && !second.empty()) {
                    return I18n::trwf("common.pair_comma", first, second);
                }
                return !first.empty() ? I18n::utf8_to_wide(first)
                                      : !second.empty() ? I18n::utf8_to_wide(second) : std::wstring();
            }
        };
    } // namespace

    void showAccounts(HWND parent, const std::string& login, const std::string& authServer) {
        AccountsWindow window;
        if (!window.create(parent)) {
            return;
        }
        if (login == "yggdrasil" || login == "nide8") {
            const std::wstring server = Platform::widen(authServer);
            if (login == "nide8") {
                if (!server.empty() && server != remembered.nide8Server) {
                    remembered.nide8Server = server;
                    remembered.user.clear();
                }
                remembered.mode = ServerMode::Nide8;
            } else if (!authServer.empty() && blb::auth::same_yggdrasil_server(authServer, blb::auth::littleskin_api)) {
                remembered.mode = ServerMode::LittleSkin;
            } else {
                if (!server.empty() && server != remembered.customServer) {
                    remembered.customServer = server;
                    remembered.user.clear();
                }
                remembered.mode = authServer.empty() ? ServerMode::LittleSkin : ServerMode::Custom;
            }
            PostMessageW(window.GetHwnd(), AccountsWindow::OPEN_EXTERNAL, 0, 0);
        }
        runModal(window);
    }
} // namespace ForgottenMelody
