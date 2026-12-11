#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/ProfileWindow.h"
#include "app/accounts/Accounts.h"
#include "app/accounts/Profiles.h"
#include "app/system/Notices.h"
#include "app/system/Platform.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/ImageView.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ListView.h"
#include "ui/exui/windows/Dialogs.h"

#include <core/base/i18n.hpp>

#include <algorithm>
#include <optional>

namespace ForgottenMelody {
    namespace {
        namespace blb = b_launcher_base;
        constexpr Gdiplus::ARGB MUTED = 0x96000000, DANGER = 0xD2C00000, SUCCESS = 0xD2208020;
        constexpr const char* NO_CAPE = "none";

        class ProfileWindow : public SectionedForm {
        public:
            enum : uint32_t {
                SKIN_PAGE = FIRST_CONTROL, CAPE_PAGE, OPTIFINE_PAGE, NAME_PAGE,
                STATUS, RELOAD, LOGIN, SKIN_GROUP, SKIN_INFO, UPLOAD, RESET_SKIN, SKIN_NOTE,
                CAPE_GROUP, CAPE_NOTE, CAPES, CAPE_IMAGE, APPLY_CAPE,
                OPTIFINE_GROUP, OPTIFINE_IMAGE, OPTIFINE_INFO, QUERY_OPTIFINE, MANAGE_OPTIFINE, BUY_OPTIFINE,
                NAME_GROUP, CURRENT_LABEL, CURRENT_NAME, NEW_LABEL, NEW_NAME, CHECK_NAME, RENAME, NAME_NOTE,
            };

            explicit ProfileWindow(std::string key) : key(std::move(key)) {}
            ~ProfileWindow() override { Profiles::forgetName(key); }

            bool create(HWND parent) {
                const auto* account = accountOf();
                SectionedForm::Frame frame;
                frame.width = 780;
                frame.height = 590;
                frame.top = 75;
                frame.bottom = 535;
                frame.listWidth = 160;
                frame.done = I18n::trw("common.close_action");
                if (!account || !createFrame(parent, I18n::trw("ui.accounts.profile.title"), Platform::widen(account->name),
                        {{I18n::trw("ui.accounts.profile.skin"), SKIN_PAGE},
                         {I18n::trw("ui.accounts.profile.cape"), CAPE_PAGE},
                         {I18n::trw("ui.accounts.profile.optifine_cape"), OPTIFINE_PAGE},
                         {I18n::trw("ui.accounts.profile.username"), NAME_PAGE}}, frame)) return false;
                using exui::ControlKind;
                const exui::ControlSpec controls[] = {
                        {STATUS, ControlKind::Label, {}},
                        {RELOAD, ControlKind::Button, {}},
                        {LOGIN, ControlKind::Button, {}},
                        {SKIN_GROUP, ControlKind::Group, {}},
                        {SKIN_INFO, ControlKind::Label, {}},
                        {UPLOAD, ControlKind::Button, {}},
                        {RESET_SKIN, ControlKind::Button, {}},
                        {SKIN_NOTE, ControlKind::Label, {}},
                        {CAPE_GROUP, ControlKind::Group, {}},
                        {CAPE_NOTE, ControlKind::Label, {}},
                        {CAPES, ControlKind::List, {}},
                        {APPLY_CAPE, ControlKind::Button, {}},
                        {OPTIFINE_GROUP, ControlKind::Group, {}},
                        {OPTIFINE_INFO, ControlKind::Label, {}},
                        {QUERY_OPTIFINE, ControlKind::Button, {}},
                        {MANAGE_OPTIFINE, ControlKind::Button, {}},
                        {BUY_OPTIFINE, ControlKind::Button, {}},
                        {NAME_GROUP, ControlKind::Group, {}},
                        {CURRENT_LABEL, ControlKind::Label, {}},
                        {CURRENT_NAME, ControlKind::Label, {}},
                        {NEW_LABEL, ControlKind::Label, {}},
                        {NEW_NAME, ControlKind::Edit, {}},
                        {CHECK_NAME, ControlKind::Button, {}},
                        {RENAME, ControlKind::Button, {}},
                        {NAME_NOTE, ControlKind::Label, {}},
                };
                AddControls(controls);
                AddControl(CAPE_IMAGE, std::make_shared<exui::ImageView>());
                AddControl(OPTIFINE_IMAGE, std::make_shared<exui::ImageView>());
                for (uint32_t id : {STATUS, SKIN_NOTE, CAPE_NOTE, OPTIFINE_INFO, NAME_NOTE}) {
                    Control<exui::Label>(id).SetMultiline(true);
                    Control<exui::Label>(id).SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                }
                auto& list = Control<exui::ListView>(CAPES);
                list.InsertColumn(L"", 280);
                list.InsertColumn(L"", 92);
                list.SetRowHeight(30);
                Control<exui::EditBox>(NEW_NAME).OnTextChanged = [this](const std::wstring&) {
                    Profiles::forgetName(key);
                    refresh();
                };
                using exui::Layout;
                MoveInto(SKIN_PAGE, {SKIN_GROUP, SKIN_INFO, UPLOAD, RESET_SKIN, SKIN_NOTE});
                MoveInto(CAPE_PAGE, {CAPE_GROUP, CAPE_NOTE, CAPES, CAPE_IMAGE, APPLY_CAPE});
                MoveInto(OPTIFINE_PAGE, {OPTIFINE_GROUP, OPTIFINE_IMAGE, OPTIFINE_INFO,
                                        QUERY_OPTIFINE, MANAGE_OPTIFINE, BUY_OPTIFINE});
                MoveInto(NAME_PAGE, {NAME_GROUP, CURRENT_LABEL, CURRENT_NAME, NEW_LABEL, NEW_NAME,
                                    CHECK_NAME, RENAME, NAME_NOTE});
                place(SKIN_PAGE, group(SKIN_GROUP, {
                        cell(SKIN_INFO, 26), Layout::Row({cell(UPLOAD, 110), cell(RESET_SKIN, 168)}, 10, 30),
                        cell(SKIN_NOTE, 48),
                }));
                place(CAPE_PAGE, group(CAPE_GROUP, {
                        cell(CAPE_NOTE, 40), Layout::Row({cell(CAPES), cell(CAPE_IMAGE, 120)}, 12, 210),
                        Layout::Row({cell(APPLY_CAPE, 110)}, 0, 30),
                }));
                place(OPTIFINE_PAGE, group(OPTIFINE_GROUP, {
                        Layout::Row({cell(OPTIFINE_IMAGE, 120), Layout::Column({
                                cell(OPTIFINE_INFO, 52),
                                Layout::Row({cell(QUERY_OPTIFINE, 108), cell(MANAGE_OPTIFINE, 108),
                                             cell(BUY_OPTIFINE, 108)}, 8, 30),
                        }, 12)}, 16, 190),
                }));
                place(NAME_PAGE, group(NAME_GROUP, {
                        row(CURRENT_LABEL, {cell(CURRENT_NAME)}, 26, 116),
                        row(NEW_LABEL, {cell(NEW_NAME, 150, 26), cell(CHECK_NAME, 105), cell(RENAME, 132)}, 30, 116),
                        cell(NAME_NOTE, 48),
                }));
                Profiles::forgetName(key);
                applyLanguage();
                showSection(0);
                startRefreshing();
                return true;
            }

        protected:
            void applyLanguage() {
                const auto* account = accountOf();
                const auto* profile = currentProfile();
                std::wstring subjectName;
                if (profile && !profile->name.empty()) subjectName = Platform::widen(profile->name);
                else if (account) subjectName = Platform::widen(account->name);
                retranslateFrame(I18n::trw("ui.accounts.profile.title"), subjectName,
                        {{I18n::trw("ui.accounts.profile.skin"), L""},
                         {I18n::trw("ui.accounts.profile.cape"), L""},
                         {I18n::trw("ui.accounts.profile.optifine_cape"), L""},
                         {I18n::trw("ui.accounts.profile.username"), L""}},
                        I18n::trw("common.close_action"));
                SetText(SKIN_GROUP, I18n::trw("ui.exui.accounts.profile.skin_group"));
                SetText(UPLOAD, I18n::trw("ui.accounts.profile.upload_skin"));
                SetText(RESET_SKIN, I18n::trw("ui.accounts.profile.reset_skin"));
                SetText(SKIN_NOTE, I18n::trw("ui.exui.accounts.profile.skin_note"));
                SetText(CAPE_GROUP, I18n::trw("ui.exui.accounts.profile.cape_group"));
                SetText(CAPE_NOTE, I18n::trw("ui.exui.accounts.profile.cape_note"));
                SetText(OPTIFINE_GROUP, I18n::trw("ui.accounts.profile.optifine_cape"));
                SetText(QUERY_OPTIFINE, I18n::trw("ui.exui.accounts.profile.optifine_recheck"));
                SetText(MANAGE_OPTIFINE, I18n::trw("ui.accounts.profile.optifine_manage"));
                SetText(BUY_OPTIFINE, I18n::trw("ui.exui.accounts.profile.optifine_buy"));
                SetText(NAME_GROUP, I18n::trw("ui.exui.accounts.profile.name_group"));
                SetText(CURRENT_LABEL, I18n::trw("ui.accounts.profile.current_username"));
                SetText(NEW_LABEL, I18n::trw("ui.accounts.profile.new_username"));
                SetText(CHECK_NAME, I18n::trw("ui.exui.accounts.profile.check_name"));
                SetText(RENAME, I18n::trw("ui.exui.accounts.profile.change_name"));
                FindControl(NEW_NAME)->SetTooltipText(I18n::trw("ui.accounts.profile.username_rule"));
                auto& list = Control<exui::ListView>(CAPES);
                list.SetColumnTitle(0, I18n::trw("ui.accounts.profile.cape"));
                list.SetColumnTitle(1, I18n::trw("common.status"));
            }

            void OnLanguageChanged() override {
                applyLanguage();
                capeRows.clear();
                refresh();
                InvalidateBackground();
            }

            void refresh() override {
                const auto* account = accountOf();
                if (!account) { CloseWindow(); return; }
                bool expired = Accounts::expired(key), accountBusy = Accounts::busy(key);
                if (expired) needsReload = true;
                if (needsReload && !expired && !accountBusy) {
                    needsReload = false;
                    Profiles::reload(key);
                }
                const auto* profile = currentProfile();
                bool usable = ready();
                setSubject(Platform::widen(profile && !profile->name.empty() ? profile->name : account->name));
                std::wstring status;
                if (expired) status = I18n::trw("accounts.error.auth_expired");
                else if (accountBusy) status = I18n::trw("ui.exui.accounts.profile.refreshing_account");
                else if (!profile || profile->status == Profiles::Status::Loading) status = I18n::trw("ui.exui.accounts.profile.loading");
                else if (profile->status == Profiles::Status::Failed) status = I18n::trwf("ui.downloads.pack.load_failed", profile->error);
                else if (profile->working == "skin") status = I18n::trw("ui.exui.accounts.profile.updating_skin");
                else if (profile->working.starts_with("cape:")) status = I18n::trw("ui.exui.accounts.profile.updating_cape");
                else if (profile->working == "name") status = I18n::trw("ui.exui.accounts.profile.updating_name");
                else if (profile->working == "optifine") status = I18n::trw("ui.exui.accounts.profile.opening_optifine");
                UpdateText(STATUS, status);
                FindControl(STATUS)->SetTooltipText(status);
                FindControl(RELOAD)->SetEnabled(canReload());
                UpdateText(RELOAD, I18n::trw(profile && profile->status == Profiles::Status::Failed
                        ? I18n::key("common.retry") : I18n::key("common.refresh")));
                FindControl(LOGIN)->SetVisible(expired);
                FindControl(LOGIN)->SetEnabled(expired && Accounts::login() == Accounts::Login::Idle);
                UpdateText(LOGIN, I18n::trw(Accounts::login() == Accounts::Login::Idle
                        ? I18n::key("ui.accounts.relogin") : I18n::key("ui.exui.accounts.signing_in")));
                std::vector<exui::Layout> actions{cell(STATUS), cell(RELOAD, 80)};
                if (expired) actions.push_back(cell(LOGIN, 116));
                setFooterActions(std::move(actions));
                for (uint32_t id : {UPLOAD, RESET_SKIN}) FindControl(id)->SetEnabled(usable);
                const I18n::key_id skinKey = !profile || profile->status != Profiles::Status::Ready
                        ? I18n::key("ui.exui.accounts.profile.skin_pending")
                        : profile->skinUrl.empty() ? I18n::key("ui.exui.accounts.profile.skin_default")
                        : profile->slim ? I18n::key("ui.exui.accounts.profile.skin_slim")
                                        : I18n::key("ui.exui.accounts.profile.skin_classic");
                UpdateText(SKIN_INFO, I18n::trw(skinKey));
                updateCapes(profile, usable);
                updateOptiFine(profile, usable);
                if (!submittedName.empty() && profile && profile->status == Profiles::Status::Ready && profile->working.empty()) {
                    if (profile->name == submittedName && typedName() == submittedName) SetText(NEW_NAME, L"");
                    submittedName.clear();
                }
                UpdateText(CURRENT_NAME, Platform::widen(profile && !profile->name.empty() ? profile->name : account->name));
                updateName(profile, usable);
            }

            void OnSelection(uint32_t id, int index) override {
                if (id < FIRST_CONTROL) SectionedForm::OnSelection(id, index);
                else if (id == CAPES) refresh();
            }

            void sectionShown(int) override { if (FindControl(STATUS)) refresh(); }

            void OnAction(uint32_t id) override {
                if (id < FIRST_CONTROL) { SectionedForm::OnAction(id); return; }
                if (id == LOGIN) {
                    if (accountOf() && Accounts::expired(key) && Accounts::login() == Accounts::Login::Idle) Accounts::startLogin();
                } else if (id == RELOAD) {
                    if (canReload()) { Profiles::forgetName(key); needsReload = true; }
                } else if (ready()) {
                    if (id == UPLOAD) {
                        std::wstring title = I18n::trw("ui.accounts.profile.pick_skin");
                        std::wstring filter = I18n::trw("launch.patch.png_filter");
                        auto files = Platform::pickFiles(Platform::exeDirectory(), title.c_str(),
                                filter.c_str(), L"*.png");
                        if (!files.empty() && ready()) Profiles::uploadSkin(key, files.front());
                    } else if (id == RESET_SKIN) {
                        if (message(GetHwnd(), I18n::trw("ui.exui.accounts.profile.reset_skin_confirm"),
                                    I18n::trw("ui.accounts.profile.reset_skin"), exui::MsgBoxButtons::OkCancel,
                                    {I18n::trw("common.cancel"), I18n::trw("ui.exui.accounts.profile.reset_action")}) == 0 && ready())
                            Profiles::resetSkin(key);
                    } else if (id == APPLY_CAPE) {
                        if (auto cape = selectedCape(); cape && !cape->active) Profiles::setCape(key, cape->id);
                    } else if (id == QUERY_OPTIFINE) {
                        if (currentProfile()->optifine != Profiles::OptiFine::Checking) Profiles::checkOptiFine(key);
                    } else if (id == MANAGE_OPTIFINE) {
                        if (currentProfile()->optifine == Profiles::OptiFine::Owned) Profiles::manageOptiFine(key);
                    } else if (id == BUY_OPTIFINE) {
                        if (currentProfile()->optifine == Profiles::OptiFine::None) Platform::openUrl(Profiles::OPTIFINE_DONATE_URL);
                    } else if (id == CHECK_NAME) {
                        std::string name = typedName();
                        if (canCheck(name)) Profiles::checkName(key, name);
                    } else if (id == RENAME) {
                        std::string name = typedName(), previous = currentProfile()->name;
                        if (canRename(name) && message(GetHwnd(), I18n::trwf("ui.exui.accounts.profile.rename_confirm", previous, name),
                                I18n::trw("ui.exui.accounts.profile.change_name"), exui::MsgBoxButtons::OkCancel,
                                {I18n::trw("common.cancel"), I18n::trw("ui.accounts.profile.change")}) == 0) {
                            if (canRename(name) && typedName() == name && currentProfile()->name == previous) {
                                submittedName = name;
                                Profiles::rename(key, name);
                            } else {
                                Notices::add(Notices::Kind::Info, std::string(I18n::tr("ui.exui.accounts.profile.state_changed")), 4000);
                            }
                        }
                    }
                }
                refresh();
            }

        private:
            const std::string key;
            bool needsReload = true;
            std::string submittedName;
            Rows capeRows;
            std::vector<std::string> capeKeys;
            std::shared_ptr<const Pixels> capePixels, optifinePixels;

            const blb::auth::account* accountOf() const {
                const auto* account = Accounts::find(key);
                return account && account->type == blb::auth::account_type::microsoft ? account : nullptr;
            }
            const Profiles::Profile* currentProfile() const { return needsReload ? nullptr : &Profiles::of(key); }
            bool ready() const {
                const auto* profile = currentProfile();
                return accountOf() && !Accounts::expired(key) && !Accounts::busy(key) && profile &&
                        profile->status == Profiles::Status::Ready && profile->working.empty();
            }
            bool canReload() const {
                const auto* profile = currentProfile();
                return accountOf() && !Accounts::expired(key) && !Accounts::busy(key) &&
                        (!profile || (profile->status != Profiles::Status::Loading && profile->working.empty()));
            }
            std::string typedName() const { return trimmed(Text(NEW_NAME)); }
            bool canCheck(const std::string& name) const {
                const auto* profile = currentProfile();
                const auto& checked = Profiles::nameCheck(key);
                return ready() && profile->renameAllowed && Profiles::validName(name) && name != profile->name &&
                        !(checked.name == name && checked.state == Profiles::Check::Checking);
            }
            bool canRename(const std::string& name) const {
                const auto& checked = Profiles::nameCheck(key);
                return canCheck(name) && checked.name == name && checked.state == Profiles::Check::Available;
            }
            void place(uint32_t page, const exui::Layout& layout) {
                layout.Apply({15, 12, FindControl(page)->GetWidth() - 30, layout.Measure().Height});
            }
            std::optional<Profiles::Cape> selectedCape() const {
                const auto* profile = currentProfile();
                if (!profile || profile->status != Profiles::Status::Ready) return std::nullopt;
                std::string selected = selectedKey(Control<exui::ListView>(CAPES), capeKeys);
                if (selected == NO_CAPE) {
                    Profiles::Cape none;
                    none.active = std::none_of(profile->capes.begin(), profile->capes.end(), [](const auto& cape) { return cape.active; });
                    return none;
                }
                auto found = std::find_if(profile->capes.begin(), profile->capes.end(), [&](const auto& cape) { return selected == "cape:" + cape.id; });
                return found == profile->capes.end() ? std::nullopt : std::optional<Profiles::Cape>(*found);
            }
            void updateImage(uint32_t id, const std::string& url, const std::wstring& empty,
                             std::shared_ptr<const Pixels>& displayed) {
                auto pixels = url.empty() ? nullptr : Profiles::capeFront(url);
                if (pixels != displayed) {
                    displayed = pixels;
                    Control<exui::ImageView>(id).SetImage(pixels ? exui::BitmapFromRgba(pixels->width, pixels->height, pixels->rgba) : nullptr);
                }
                UpdateText(id, url.empty() ? empty : I18n::trw(Profiles::capeFrontFailed(url)
                        ? I18n::key("ui.exui.accounts.profile.preview_failed")
                        : I18n::key("ui.exui.accounts.profile.preview_loading")));
            }
            void updateCapes(const Profiles::Profile* profile, bool usable) {
                Rows rows;
                std::vector<std::string> keys;
                int active = 0;
                if (profile && profile->status == Profiles::Status::Ready) {
                    std::wstring activeText = I18n::trw("ui.downloads.themes.active");
                    rows.push_back({I18n::trw("ui.exui.accounts.profile.no_cape"), L""}); keys.push_back(NO_CAPE);
                    for (const auto& cape : profile->capes) {
                        if (cape.id.empty()) continue;
                        rows.push_back({cape.alias.empty() ? I18n::trw("ui.accounts.profile.cape") : Platform::widen(cape.alias),
                                        cape.active ? activeText : L""});
                        keys.push_back("cape:" + cape.id);
                        if (cape.active) active = (int) keys.size() - 1;
                    }
                    if (active == 0) rows.front()[1] = activeText;
                }
                auto& list = Control<exui::ListView>(CAPES);
                // A reload keeps the existing selection until fresh cape IDs arrive.
                if (profile && profile->status == Profiles::Status::Ready)
                    fill(list, capeRows, capeKeys, std::move(rows), std::move(keys));
                if (list.GetSelectedRow() < 0 && !capeKeys.empty()) list.SetSelectedRow(active);
                auto selected = selectedCape();
                FindControl(APPLY_CAPE)->SetEnabled(usable && selected && !selected->active);
                UpdateText(APPLY_CAPE, I18n::trw(selected && selected->id.empty()
                        ? I18n::key("ui.exui.accounts.profile.hide_cape")
                        : I18n::key("ui.exui.accounts.profile.apply_cape")));
                if (FindControl(CAPE_PAGE)->IsVisible()) updateImage(CAPE_IMAGE, selected ? selected->url : "",
                        I18n::trw(selected ? (selected->id.empty() ? I18n::key("ui.exui.accounts.profile.no_cape")
                                                                   : I18n::key("ui.exui.accounts.profile.preview_none"))
                                           : I18n::key("ui.exui.accounts.profile.cape_pending")), capePixels);
            }
            void updateOptiFine(const Profiles::Profile* profile, bool usable) {
                bool loaded = profile && profile->status == Profiles::Status::Ready;
                auto state = loaded ? profile->optifine : Profiles::OptiFine::Checking;
                const I18n::key_id infoKey = !loaded ? I18n::key("ui.exui.accounts.profile.optifine_pending")
                        : state == Profiles::OptiFine::Checking ? I18n::key("ui.exui.accounts.profile.optifine_checking")
                        : state == Profiles::OptiFine::Owned ? I18n::key("ui.exui.accounts.profile.optifine_owned_note")
                        : state == Profiles::OptiFine::None ? I18n::key("ui.accounts.profile.optifine_none")
                                                            : I18n::key("ui.exui.accounts.profile.optifine_failed_note");
                UpdateText(OPTIFINE_INFO, I18n::trw(infoKey));
                FindControl(QUERY_OPTIFINE)->SetEnabled(usable && state != Profiles::OptiFine::Checking);
                FindControl(MANAGE_OPTIFINE)->SetVisible(loaded && state == Profiles::OptiFine::Owned);
                FindControl(MANAGE_OPTIFINE)->SetEnabled(usable);
                FindControl(BUY_OPTIFINE)->SetVisible(loaded && state == Profiles::OptiFine::None);
                FindControl(BUY_OPTIFINE)->SetEnabled(usable);
                if (FindControl(OPTIFINE_PAGE)->IsVisible()) updateImage(OPTIFINE_IMAGE,
                        loaded && state == Profiles::OptiFine::Owned ? profile->optifineUrl : "",
                        I18n::trw(loaded && state == Profiles::OptiFine::None
                                ? I18n::key("ui.exui.accounts.profile.not_owned")
                                : I18n::key("ui.exui.accounts.profile.preview_none")), optifinePixels);
            }
            void updateName(const Profiles::Profile* profile, bool usable) {
                std::string name = typedName();
                bool allowed = profile && profile->renameAllowed;
                FindControl(NEW_NAME)->SetEnabled(usable && allowed);
                FindControl(CHECK_NAME)->SetEnabled(canCheck(name));
                FindControl(RENAME)->SetEnabled(canRename(name));
                std::wstring note = I18n::trw("ui.exui.accounts.profile.name_note");
                Gdiplus::ARGB color = MUTED;
                if (profile && !profile->renameAllowed) {
                    note = profile->renameAfter.empty()
                            ? I18n::trw("ui.accounts.profile.rename_cooldown_short")
                            : I18n::trwf("ui.accounts.profile.rename_after", profile->renameAfter);
                } else if (!name.empty() && !Profiles::validName(name)) {
                    note = I18n::trw("ui.accounts.profile.username_rule"); color = DANGER;
                } else {
                    const auto& checked = Profiles::nameCheck(key);
                    if (!name.empty() && checked.name == name) {
                        switch (checked.state) {
                            case Profiles::Check::Checking: note = I18n::trw("ui.accounts.profile.name_checking"); break;
                            case Profiles::Check::Available: note = I18n::trw("ui.exui.accounts.profile.name_available_hint"); color = SUCCESS; break;
                            case Profiles::Check::Taken: note = I18n::trw("accounts.profile.name_taken"); color = DANGER; break;
                            case Profiles::Check::Invalid: note = I18n::trw("accounts.profile.invalid_username"); color = DANGER; break;
                            case Profiles::Check::Failed: note = I18n::trwf("ui.exui.accounts.profile.name_check_failed", checked.error); color = DANGER; break;
                            default: break;
                        }
                    }
                }
                UpdateText(NAME_NOTE, note);
                if (FindControl(NAME_NOTE)->GetTextColor() != color) FindControl(NAME_NOTE)->SetTextColor(color);
                FindControl(NAME_NOTE)->SetTooltipText(note);
            }
        };
    }

    void showProfile(HWND parent, const std::string& accountKey) {
        ProfileWindow window(accountKey);
        if (window.create(parent)) runModal(window);
    }
}
