#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/ProfileWindow.h"
#include "app/accounts/Accounts.h"
#include "app/accounts/Avatars.h"
#include "app/accounts/LittleSkin.h"
#include "app/accounts/Looks.h"
#include "app/accounts/Profiles.h"
#include "app/launch/Patches.h"
#include "app/system/Notices.h"
#include "app/system/Platform.h"
#include "ui/exui/widgets/ComboBox.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/ImageView.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ListView.h"
#include "ui/exui/windows/Dialogs.h"

#include <core/base/i18n.hpp>

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ForgottenMelody {
    namespace {
        namespace blb = b_launcher_base;
        constexpr Gdiplus::ARGB MUTED = 0x96000000;
        constexpr Gdiplus::ARGB DANGER = 0xD2C00000;
        constexpr Gdiplus::ARGB SUCCESS = 0xD2208020;
        constexpr Gdiplus::ARGB WARNING = 0xFFD07000;
        constexpr const char* NO_CAPE = "none";
        constexpr const char* DEFAULT_SKIN = "default";

        int modelToIndex(Looks::Model model) {
            switch (model) {
                case Looks::Model::Classic: return 1;
                case Looks::Model::Slim: return 2;
                default: return 0;
            }
        }

        Looks::Model indexToModel(int index) {
            switch (index) {
                case 1: return Looks::Model::Classic;
                case 2: return Looks::Model::Slim;
                default: return Looks::Model::Auto;
            }
        }

        class ProfileWindow : public SectionedForm {
        public:
            enum class Mode { Microsoft, Offline, LittleSkin, Unsupported };

            enum : uint32_t {
                SKIN_PAGE = FIRST_CONTROL,
                CAPE_PAGE,
                OPTIFINE_PAGE,
                NAME_PAGE,
                UNSUPPORTED_PAGE,

                STATUS,
                RELOAD,
                LOGIN,
                LS_AUTH,
                LS_CANCEL,
                LS_REAUTH,

                SKIN_GROUP,
                SKIN_IMAGE,
                SKIN_INFO,
                SKIN_MODEL_LABEL,
                SKIN_MODEL,
                UPLOAD,
                RESET_SKIN,
                SWITCH_MODEL,
                SKIN_NOTE,
                LS_SKINS,
                APPLY_SKIN,
                LS_UPLOAD_SKIN,

                CAPE_GROUP,
                CAPE_NOTE,
                CAPES,
                CAPE_IMAGE,
                APPLY_CAPE,
                UPLOAD_CAPE,
                REMOVE_CAPE,

                OPTIFINE_GROUP,
                OPTIFINE_IMAGE,
                OPTIFINE_INFO,
                QUERY_OPTIFINE,
                MANAGE_OPTIFINE,
                BUY_OPTIFINE,

                NAME_GROUP,
                CURRENT_LABEL,
                CURRENT_NAME,
                NEW_LABEL,
                NEW_NAME,
                CHECK_NAME,
                RENAME,
                NAME_NOTE,

                UUID_GROUP,
                CURRENT_UUID_LABEL,
                CURRENT_UUID,
                NEW_UUID_LABEL,
                NEW_UUID,
                APPLY_UUID,
                GEN_UUID_LABEL,
                UUID_STANDARD,
                UUID_PCL,
                UUID_RANDOM,
                UUID_NOTE,

                LS_GROUP,
                LS_AUTH_INFO,
                LS_UPLOAD,
                LS_SIGNOUT,

                UNSUPPORTED_NOTE,
            };

            explicit ProfileWindow(std::string accountKey) : key(std::move(accountKey)) {}
            ~ProfileWindow() override {
                if (mode == Mode::Microsoft) {
                    Profiles::forgetName(key);
                }
            }

            bool create(HWND parent) {
                const auto* account = Accounts::find(key);
                if (!account) {
                    return false;
                }
                if (account->type == blb::auth::account_type::microsoft) {
                    mode = Mode::Microsoft;
                } else if (account->type == blb::auth::account_type::offline) {
                    mode = Mode::Offline;
                } else if (LittleSkin::supports(*account)) {
                    mode = Mode::LittleSkin;
                } else {
                    mode = Mode::Unsupported;
                }

                SectionedForm::Frame frame;
                frame.width = 820;
                frame.height = 590;
                frame.top = 60;
                frame.bottom = 535;
                frame.listWidth = mode == Mode::Unsupported ? 0 : 168;
                frame.resizable = true;
                frame.minWidth = 720;
                frame.minHeight = 500;
                frame.captionMask = exui::CaptionButtonMask::Maximize | exui::CaptionButtonMask::Close;
                frame.done = I18n::trw("common.close_action");

                std::vector<Section> secs;
                switch (mode) {
                    case Mode::Microsoft:
                        secs = {{I18n::trw("ui.accounts.profile.skin"), SKIN_PAGE},
                                {I18n::trw("ui.accounts.profile.cape"), CAPE_PAGE},
                                {I18n::trw("ui.accounts.profile.optifine_cape"), OPTIFINE_PAGE},
                                {I18n::trw("ui.accounts.profile.username"), NAME_PAGE}};
                        break;
                    case Mode::Offline:
                        secs = {{I18n::trw("ui.accounts.profile.skin"), SKIN_PAGE},
                                {I18n::trw("ui.accounts.profile.cape"), CAPE_PAGE},
                                {I18n::trw("ui.exui.accounts.profile.identity"), NAME_PAGE}};
                        break;
                    case Mode::LittleSkin:
                        secs = {{I18n::trw("ui.accounts.profile.skin"), SKIN_PAGE},
                                {I18n::trw("ui.accounts.profile.cape"), CAPE_PAGE},
                                {I18n::trw("ui.exui.accounts.profile.account_tab"), NAME_PAGE}};
                        break;
                    case Mode::Unsupported:
                        secs = {{I18n::trw("ui.accounts.profile.title"), UNSUPPORTED_PAGE}};
                        break;
                }

                if (!createFrame(parent, I18n::trw("ui.accounts.profile.title"), Platform::widen(account->name),
                                 std::move(secs), frame)) {
                    return false;
                }

                buildFooter();
                switch (mode) {
                    case Mode::Microsoft: buildMicrosoft(); break;
                    case Mode::Offline: buildOffline(); break;
                    case Mode::LittleSkin: buildLittleSkin(); break;
                    case Mode::Unsupported: buildUnsupported(); break;
                }

                applyLanguage();
                built = true;
                layoutPages();
                showSection(0);
                startRefreshing();
                return true;
            }

        protected:
            void frameResized() override {
                if (!built) return;
                layoutPages();
                layoutFooter();
            }
            LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp) override {
                if (msg == WM_KEYDOWN && wp == VK_RETURN) {
                    exui::Widget* focus = GetFocusedWidget();
                    if (focus != nullptr) {
                        if (mode == Mode::Microsoft && focus == FindControl(NEW_NAME)) {
                            const std::string name = typedName();
                            if (canRename(name)) {
                                OnAction(RENAME);
                                return 0;
                            }
                            if (canCheck(name)) {
                                OnAction(CHECK_NAME);
                                return 0;
                            }
                        } else if (mode == Mode::Offline) {
                            if (focus == FindControl(NEW_NAME)) {
                                OnAction(RENAME);
                                return 0;
                            }
                            if (focus == FindControl(NEW_UUID)) {
                                OnAction(APPLY_UUID);
                                return 0;
                            }
                        } else if (mode == Mode::LittleSkin && focus == FindControl(NEW_NAME)) {
                            OnAction(RENAME);
                            return 0;
                        }
                    }
                }
                return SectionedForm::HandleMessage(msg, wp, lp);
            }

            void OnLanguageChanged() override {
                applyLanguage();
                if (built) {
                    layoutPages();
                }
                capeRows.clear();
                skinRows.clear();
                refresh();
                InvalidateBackground();
            }

            void OnSelection(uint32_t id, int index) override {
                if (id < FIRST_CONTROL) {
                    SectionedForm::OnSelection(id, index);
                    return;
                }
                if (id == SKIN_MODEL) {
                    if (mode == Mode::Offline) {
                        offlineModelChoice = indexToModel(index);
                        if (!Looks::of(key).skin.empty()) {
                            Looks::setModel(key, offlineModelChoice);
                            Avatars::refresh(key);
                        }
                    }
                    refresh();
                } else if (id == CAPES || id == LS_SKINS) {
                    refresh();
                }
            }

            void sectionShown(int) override {
                if (FindControl(STATUS)) {
                    refresh();
                }
            }

            void refresh() override {
                const auto* account = Accounts::find(key);
                if (!account) {
                    CloseWindow();
                    return;
                }
                switch (mode) {
                    case Mode::Microsoft: refreshMicrosoft(*account); break;
                    case Mode::Offline: refreshOffline(*account); break;
                    case Mode::LittleSkin: refreshLittleSkin(*account); break;
                    case Mode::Unsupported: refreshUnsupported(*account); break;
                }
            }

            void OnAction(uint32_t id) override {
                if (id < FIRST_CONTROL) {
                    SectionedForm::OnAction(id);
                    return;
                }
                switch (mode) {
                    case Mode::Microsoft: actionMicrosoft(id); break;
                    case Mode::Offline: actionOffline(id); break;
                    case Mode::LittleSkin: actionLittleSkin(id); break;
                    case Mode::Unsupported: break;
                }
                refresh();
            }

        private:
            std::string key;
            Mode mode = Mode::Microsoft;
            bool built = false;

            // Microsoft state
            bool needsReload = true;
            std::string submittedName;
            Rows capeRows;
            std::vector<std::string> capeKeys;
            std::shared_ptr<const Pixels> skinPixels;
            std::shared_ptr<const Pixels> capePixels;
            std::shared_ptr<const Pixels> optifinePixels;

            // Offline state
            Looks::Model offlineModelChoice = Looks::Model::Auto;
            std::string offlineCapeBytes;
            std::string offlineRenameError;
            std::string offlineUuidError;

            // LittleSkin state
            Rows skinRows;
            std::vector<std::string> skinKeys;
            std::string lsSubmittedName;

            void buildFooter() {
                using exui::ControlKind;
                static constexpr exui::BasicControl controls[] = {
                        {STATUS, ControlKind::Label},
                        {RELOAD, ControlKind::Button},
                        {LOGIN, ControlKind::Button},
                        {LS_AUTH, ControlKind::Button},
                        {LS_CANCEL, ControlKind::Button},
                        {LS_REAUTH, ControlKind::Button},
                };
                AddControls(controls);
                auto& status = Control<exui::Label>(STATUS);
                status.SetMultiline(true);
                status.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                for (uint32_t id : {RELOAD, LOGIN, LS_AUTH, LS_CANCEL, LS_REAUTH}) {
                    FindControl(id)->SetVisible(false);
                }
            }

            void buildMicrosoft() {
                using exui::ControlKind;
                static constexpr exui::BasicControl controls[] = {
                        {SKIN_GROUP, ControlKind::Group},
                        {SKIN_INFO, ControlKind::Label},
                        {SKIN_MODEL_LABEL, ControlKind::Label},
                        {SKIN_MODEL, ControlKind::Combo},
                        {UPLOAD, ControlKind::Button},
                        {RESET_SKIN, ControlKind::Button},
                        {SWITCH_MODEL, ControlKind::Button},
                        {SKIN_NOTE, ControlKind::Label},
                        {CAPE_GROUP, ControlKind::Group},
                        {CAPE_NOTE, ControlKind::Label},
                        {CAPES, ControlKind::List},
                        {APPLY_CAPE, ControlKind::Button},
                        {OPTIFINE_GROUP, ControlKind::Group},
                        {OPTIFINE_INFO, ControlKind::Label},
                        {QUERY_OPTIFINE, ControlKind::Button},
                        {MANAGE_OPTIFINE, ControlKind::Button},
                        {BUY_OPTIFINE, ControlKind::Button},
                        {NAME_GROUP, ControlKind::Group},
                        {CURRENT_LABEL, ControlKind::Label},
                        {CURRENT_NAME, ControlKind::Label},
                        {NEW_LABEL, ControlKind::Label},
                        {NEW_NAME, ControlKind::Edit},
                        {CHECK_NAME, ControlKind::Button},
                        {RENAME, ControlKind::Button},
                        {NAME_NOTE, ControlKind::Label},
                };
                AddControls(controls);
                AddControl(SKIN_IMAGE, std::make_shared<exui::ImageView>());
                AddControl(CAPE_IMAGE, std::make_shared<exui::ImageView>());
                AddControl(OPTIFINE_IMAGE, std::make_shared<exui::ImageView>());

                for (uint32_t id : {SKIN_NOTE, CAPE_NOTE, OPTIFINE_INFO, NAME_NOTE}) {
                    Control<exui::Label>(id).SetMultiline(true);
                    Control<exui::Label>(id).SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                }
                FindControl(SKIN_NOTE)->SetTextColor(MUTED);
                FindControl(CAPE_NOTE)->SetTextColor(MUTED);

                auto& list = Control<exui::ListView>(CAPES);
                list.InsertColumn(L"", 286);
                list.InsertColumn(L"", 92);
                list.SetRowHeight(30);
                list.OnDoubleClick = [this](int) { OnAction(APPLY_CAPE); };

                Control<exui::EditBox>(NEW_NAME).OnTextChanged = [this](const std::wstring&) {
                    Profiles::forgetName(key);
                    refresh();
                };

                MoveInto(SKIN_PAGE,
                         {SKIN_GROUP, SKIN_IMAGE, SKIN_INFO, SKIN_MODEL_LABEL, SKIN_MODEL, UPLOAD, RESET_SKIN,
                          SWITCH_MODEL, SKIN_NOTE});
                MoveInto(CAPE_PAGE, {CAPE_GROUP, CAPE_NOTE, CAPES, CAPE_IMAGE, APPLY_CAPE});
                MoveInto(OPTIFINE_PAGE,
                         {OPTIFINE_GROUP, OPTIFINE_IMAGE, OPTIFINE_INFO, QUERY_OPTIFINE, MANAGE_OPTIFINE, BUY_OPTIFINE});
                MoveInto(NAME_PAGE, {NAME_GROUP, CURRENT_LABEL, CURRENT_NAME, NEW_LABEL, NEW_NAME, CHECK_NAME, RENAME,
                                     NAME_NOTE});

                Profiles::forgetName(key);
                repopulateModelCombo(0);
            }

            void buildOffline() {
                using exui::ControlKind;
                static constexpr exui::BasicControl controls[] = {
                        {SKIN_GROUP, ControlKind::Group},
                        {SKIN_INFO, ControlKind::Label},
                        {SKIN_MODEL_LABEL, ControlKind::Label},
                        {SKIN_MODEL, ControlKind::Combo},
                        {UPLOAD, ControlKind::Button},
                        {RESET_SKIN, ControlKind::Button},
                        {SKIN_NOTE, ControlKind::Label},

                        {CAPE_GROUP, ControlKind::Group},
                        {CAPE_NOTE, ControlKind::Label},
                        {UPLOAD_CAPE, ControlKind::Button},
                        {REMOVE_CAPE, ControlKind::Button},

                        {NAME_GROUP, ControlKind::Group},
                        {CURRENT_LABEL, ControlKind::Label},
                        {CURRENT_NAME, ControlKind::Label},
                        {NEW_LABEL, ControlKind::Label},
                        {NEW_NAME, ControlKind::Edit},
                        {RENAME, ControlKind::Button},
                        {NAME_NOTE, ControlKind::Label},

                        {UUID_GROUP, ControlKind::Group},
                        {CURRENT_UUID_LABEL, ControlKind::Label},
                        {CURRENT_UUID, ControlKind::Label},
                        {NEW_UUID_LABEL, ControlKind::Label},
                        {NEW_UUID, ControlKind::Edit},
                        {APPLY_UUID, ControlKind::Button},
                        {GEN_UUID_LABEL, ControlKind::Label},
                        {UUID_STANDARD, ControlKind::Button},
                        {UUID_PCL, ControlKind::Button},
                        {UUID_RANDOM, ControlKind::Button},
                        {UUID_NOTE, ControlKind::Label},
                };
                AddControls(controls);
                AddControl(SKIN_IMAGE, std::make_shared<exui::ImageView>());
                AddControl(CAPE_IMAGE, std::make_shared<exui::ImageView>());

                for (uint32_t id : {SKIN_NOTE, CAPE_NOTE, NAME_NOTE, UUID_NOTE}) {
                    Control<exui::Label>(id).SetMultiline(true);
                    Control<exui::Label>(id).SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                }

                Control<exui::EditBox>(NEW_NAME).OnTextChanged = [this](const std::wstring&) {
                    offlineRenameError.clear();
                    refresh();
                };
                Control<exui::EditBox>(NEW_UUID).OnTextChanged = [this](const std::wstring&) {
                    offlineUuidError.clear();
                    refresh();
                };

                MoveInto(SKIN_PAGE, {SKIN_GROUP, SKIN_IMAGE, SKIN_INFO, SKIN_MODEL_LABEL, SKIN_MODEL, UPLOAD,
                                     RESET_SKIN, SKIN_NOTE});
                MoveInto(CAPE_PAGE, {CAPE_GROUP, CAPE_IMAGE, CAPE_NOTE, UPLOAD_CAPE, REMOVE_CAPE});
                MoveInto(NAME_PAGE, {NAME_GROUP, CURRENT_LABEL, CURRENT_NAME, NEW_LABEL, NEW_NAME, RENAME, NAME_NOTE,
                                     UUID_GROUP, CURRENT_UUID_LABEL, CURRENT_UUID, NEW_UUID_LABEL, NEW_UUID, APPLY_UUID,
                                     GEN_UUID_LABEL, UUID_STANDARD, UUID_PCL, UUID_RANDOM, UUID_NOTE});

                const Looks::Look& look = Looks::of(key);
                offlineModelChoice = look.skin.empty() ? Looks::Model::Auto : look.model;
                repopulateModelCombo(modelToIndex(offlineModelChoice));
            }

            void buildLittleSkin() {
                using exui::ControlKind;
                static constexpr exui::BasicControl controls[] = {
                        {SKIN_GROUP, ControlKind::Group},
                        {SKIN_NOTE, ControlKind::Label},
                        {LS_SKINS, ControlKind::List},
                        {APPLY_SKIN, ControlKind::Button},
                        {LS_UPLOAD_SKIN, ControlKind::Button},

                        {CAPE_GROUP, ControlKind::Group},
                        {CAPE_NOTE, ControlKind::Label},
                        {CAPES, ControlKind::List},
                        {APPLY_CAPE, ControlKind::Button},

                        {NAME_GROUP, ControlKind::Group},
                        {CURRENT_LABEL, ControlKind::Label},
                        {CURRENT_NAME, ControlKind::Label},
                        {NEW_LABEL, ControlKind::Label},
                        {NEW_NAME, ControlKind::Edit},
                        {RENAME, ControlKind::Button},
                        {NAME_NOTE, ControlKind::Label},

                        {LS_GROUP, ControlKind::Group},
                        {LS_AUTH_INFO, ControlKind::Label},
                        {LS_UPLOAD, ControlKind::Button},
                        {LS_SIGNOUT, ControlKind::Button},
                };
                AddControls(controls);
                AddControl(SKIN_IMAGE, std::make_shared<exui::ImageView>());
                AddControl(CAPE_IMAGE, std::make_shared<exui::ImageView>());

                for (uint32_t id : {SKIN_NOTE, CAPE_NOTE, NAME_NOTE, LS_AUTH_INFO}) {
                    Control<exui::Label>(id).SetMultiline(true);
                    Control<exui::Label>(id).SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                }
                FindControl(SKIN_NOTE)->SetTextColor(MUTED);
                FindControl(CAPE_NOTE)->SetTextColor(MUTED);
                FindControl(NAME_NOTE)->SetTextColor(MUTED);

                auto& skins = Control<exui::ListView>(LS_SKINS);
                skins.InsertColumn(L"", 286);
                skins.InsertColumn(L"", 92);
                skins.SetRowHeight(30);
                skins.OnDoubleClick = [this](int) { OnAction(APPLY_SKIN); };

                auto& capes = Control<exui::ListView>(CAPES);
                capes.InsertColumn(L"", 286);
                capes.InsertColumn(L"", 92);
                capes.SetRowHeight(30);
                capes.OnDoubleClick = [this](int) { OnAction(APPLY_CAPE); };

                Control<exui::EditBox>(NEW_NAME).OnTextChanged = [this](const std::wstring&) { refresh(); };

                MoveInto(SKIN_PAGE, {SKIN_GROUP, SKIN_NOTE, LS_SKINS, SKIN_IMAGE, APPLY_SKIN, LS_UPLOAD_SKIN});
                MoveInto(CAPE_PAGE, {CAPE_GROUP, CAPE_NOTE, CAPES, CAPE_IMAGE, APPLY_CAPE});
                MoveInto(NAME_PAGE, {NAME_GROUP, CURRENT_LABEL, CURRENT_NAME, NEW_LABEL, NEW_NAME, RENAME, NAME_NOTE,
                                     LS_GROUP, LS_AUTH_INFO, LS_UPLOAD, LS_SIGNOUT});

                if (LittleSkin::of(key).status == LittleSkin::Status::Ready) {
                    LittleSkin::reload(key);
                }
            }

            void buildUnsupported() {
                using exui::ControlKind;
                static constexpr exui::BasicControl controls[] = {
                        {UNSUPPORTED_NOTE, ControlKind::Label},
                };
                AddControls(controls);
                auto& note = Control<exui::Label>(UNSUPPORTED_NOTE);
                note.SetMultiline(true);
                note.SetAlignment(Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter);
                note.SetTextColor(MUTED);
                MoveInto(UNSUPPORTED_PAGE, {UNSUPPORTED_NOTE});
            }

            int btnW(uint32_t id, int minW) const {
                return measureButtonWidth(FindControl(id), minW, 24);
            }

            void fitListColumns(uint32_t listId) {
                auto* widget = FindControl(listId);
                if (!widget) return;
                auto& list = Control<exui::ListView>(listId);
                const int avail = std::max(180, widget->GetWidth() - 20);
                const int statusW = std::clamp(avail * 24 / 100, 88, 130);
                list.SetColumnWidth(0, std::max(100, avail - statusW));
                list.SetColumnWidth(1, statusW);
            }

            void layoutPages() {
                using exui::Layout;
                if (mode == Mode::Microsoft) {
                    const int modelLabelW = std::clamp(measureWidgetWidth(FindControl(SKIN_MODEL_LABEL)) + 12, 84, 140);
                    auto captionW = [this](const std::wstring& text) {
                        return measureCaptionWidth(FindControl(SWITCH_MODEL), text) + 24;
                    };
                    const int switchModelW = std::max({
                            136,
                            captionW(I18n::trw("ui.accounts.profile.switch_model")),
                            captionW(I18n::trw("ui.accounts.profile.upload_skin_first")),
                            captionW(I18n::trwf("ui.accounts.profile.switch_skin_model",
                                                I18n::tr("accounts.profile.skin_model_slim"))),
                            captionW(I18n::trwf("ui.accounts.profile.switch_skin_model",
                                                I18n::tr("accounts.profile.skin_model_classic"))),
                    });
                    place(SKIN_PAGE,
                          group(SKIN_GROUP,
                                {Layout::Row({cell(SKIN_IMAGE, 132),
                                              Layout::Column({cell(SKIN_INFO, 26),
                                                              row(SKIN_MODEL_LABEL, {cell(SKIN_MODEL, 160, 26)}, 26,
                                                                  modelLabelW),
                                                              Layout::Row({cell(UPLOAD, btnW(UPLOAD, 112)),
                                                                           cell(RESET_SKIN, btnW(RESET_SKIN, 136))},
                                                                          10, 30),
                                                              Layout::Row({cell(SWITCH_MODEL, switchModelW)}, 10, 30),
                                                              cell(SKIN_NOTE, 56)},
                                                             10)},
                                             16, 216)}));
                    const int capeListH = std::max(210, FindControl(CAPE_PAGE)->GetHeight() - 150);
                    const int applyCapeW = std::max(
                            measureCaptionWidth(FindControl(APPLY_CAPE), I18n::trw("ui.exui.accounts.profile.apply_cape")),
                            measureCaptionWidth(FindControl(APPLY_CAPE), I18n::trw("ui.exui.accounts.profile.hide_cape"))) +
                            28;
                    place(CAPE_PAGE, group(CAPE_GROUP, {
                                               cell(CAPE_NOTE, 38),
                                               Layout::Row({cell(CAPES), cell(CAPE_IMAGE, 128)}, 12, capeListH),
                                               Layout::Row({cell(APPLY_CAPE, std::max(116, applyCapeW))}, 0, 30),
                                       }));
                    fitListColumns(CAPES);
                    const int optActionW = std::max(btnW(MANAGE_OPTIFINE, 120), btnW(BUY_OPTIFINE, 120));
                    place(OPTIFINE_PAGE,
                          group(OPTIFINE_GROUP,
                                {Layout::Row({cell(OPTIFINE_IMAGE, 128),
                                              Layout::Column({cell(OPTIFINE_INFO, 56),
                                                              Layout::Row({cell(QUERY_OPTIFINE, btnW(QUERY_OPTIFINE, 116)),
                                                                           cell(MANAGE_OPTIFINE, optActionW)},
                                                                          8, 30)},
                                                             12)},
                                             16, 200)}));
                    const RECT manageRect = FindControl(MANAGE_OPTIFINE)->GetBounds();
                    FindControl(BUY_OPTIFINE)
                            ->SetBounds(manageRect.left, manageRect.top, manageRect.right - manageRect.left,
                                        manageRect.bottom - manageRect.top);
                    const int nameLabelW = std::clamp(
                            std::max(measureWidgetWidth(FindControl(CURRENT_LABEL)),
                                     measureWidgetWidth(FindControl(NEW_LABEL))) +
                                    12,
                            104, 152);
                    place(NAME_PAGE, group(NAME_GROUP, {
                                               row(CURRENT_LABEL, {cell(CURRENT_NAME)}, 26, nameLabelW),
                                               row(NEW_LABEL,
                                                   {cell(NEW_NAME, 0, 26), cell(CHECK_NAME, btnW(CHECK_NAME, 108)),
                                                    cell(RENAME, btnW(RENAME, 116))},
                                                   30, nameLabelW),
                                               cell(NAME_NOTE, 52),
                                       }));
                } else if (mode == Mode::Offline) {
                    const int modelLabelW = std::clamp(measureWidgetWidth(FindControl(SKIN_MODEL_LABEL)) + 12, 84, 140);
                    place(SKIN_PAGE,
                          group(SKIN_GROUP,
                                {Layout::Row(
                                        {cell(SKIN_IMAGE, 132),
                                         Layout::Column(
                                                 {cell(SKIN_INFO, 26),
                                                  row(SKIN_MODEL_LABEL, {cell(SKIN_MODEL, 160, 26)}, 26, modelLabelW),
                                                  Layout::Row({cell(UPLOAD, btnW(UPLOAD, 112)),
                                                               cell(RESET_SKIN, btnW(RESET_SKIN, 136))},
                                                              10, 30),
                                                  cell(SKIN_NOTE, 56)},
                                                 10)},
                                        16, 176)}));
                    place(CAPE_PAGE,
                          group(CAPE_GROUP,
                                {Layout::Row({cell(CAPE_IMAGE, 128),
                                              Layout::Column({cell(CAPE_NOTE, 32),
                                                              Layout::Row({cell(UPLOAD_CAPE, btnW(UPLOAD_CAPE, 116)),
                                                                           cell(REMOVE_CAPE, btnW(REMOVE_CAPE, 116))},
                                                                          10, 30)},
                                                             12)},
                                             16, 196)}));
                    const int idLabelW = std::clamp(
                            std::max({measureWidgetWidth(FindControl(CURRENT_LABEL)),
                                      measureWidgetWidth(FindControl(NEW_LABEL)),
                                      measureWidgetWidth(FindControl(CURRENT_UUID_LABEL)),
                                      measureWidgetWidth(FindControl(NEW_UUID_LABEL)),
                                      measureWidgetWidth(FindControl(GEN_UUID_LABEL))}) +
                                    12,
                            104, 152);
                    place(NAME_PAGE,
                          Layout::Column(
                                  {group(NAME_GROUP,
                                         {row(CURRENT_LABEL, {cell(CURRENT_NAME)}, 26, idLabelW),
                                          row(NEW_LABEL, {cell(NEW_NAME, 0, 26), cell(RENAME, btnW(RENAME, 96))}, 30,
                                              idLabelW),
                                          cell(NAME_NOTE, 28)}),
                                   group(UUID_GROUP,
                                         {row(CURRENT_UUID_LABEL, {cell(CURRENT_UUID)}, 26, idLabelW),
                                          row(NEW_UUID_LABEL,
                                              {cell(NEW_UUID, 0, 26), cell(APPLY_UUID, btnW(APPLY_UUID, 96))}, 30,
                                              idLabelW),
                                          row(GEN_UUID_LABEL,
                                              {cell(UUID_STANDARD, btnW(UUID_STANDARD, 96)),
                                               cell(UUID_PCL, btnW(UUID_PCL, 72)),
                                               cell(UUID_RANDOM, btnW(UUID_RANDOM, 96))},
                                              30, idLabelW),
                                          cell(UUID_NOTE, 38)})},
                                  14));
                } else if (mode == Mode::LittleSkin) {
                    const int skinListH = std::max(210, FindControl(SKIN_PAGE)->GetHeight() - 148);
                    place(SKIN_PAGE,
                          group(SKIN_GROUP,
                                {cell(SKIN_NOTE, 36), Layout::Row({cell(LS_SKINS), cell(SKIN_IMAGE, 128)}, 12, skinListH),
                                 Layout::Row({cell(APPLY_SKIN, btnW(APPLY_SKIN, 116)),
                                              cell(LS_UPLOAD_SKIN, btnW(LS_UPLOAD_SKIN, 160))},
                                             10, 30)}));
                    fitListColumns(LS_SKINS);
                    const int capeListH = std::max(210, FindControl(CAPE_PAGE)->GetHeight() - 148);
                    const int applyCapeW = std::max(
                            measureCaptionWidth(FindControl(APPLY_CAPE), I18n::trw("ui.exui.accounts.profile.apply_cape")),
                            measureCaptionWidth(FindControl(APPLY_CAPE), I18n::trw("ui.exui.accounts.profile.hide_cape"))) +
                            28;
                    place(CAPE_PAGE, group(CAPE_GROUP, {
                                               cell(CAPE_NOTE, 36),
                                               Layout::Row({cell(CAPES), cell(CAPE_IMAGE, 128)}, 12, capeListH),
                                               Layout::Row({cell(APPLY_CAPE, std::max(116, applyCapeW))}, 0, 30),
                                       }));
                    fitListColumns(CAPES);
                    const int nameLabelW = std::clamp(
                            std::max(measureWidgetWidth(FindControl(CURRENT_LABEL)),
                                     measureWidgetWidth(FindControl(NEW_LABEL))) +
                                    12,
                            104, 152);
                    place(NAME_PAGE,
                          Layout::Column(
                                  {group(NAME_GROUP,
                                         {row(CURRENT_LABEL, {cell(CURRENT_NAME)}, 26, nameLabelW),
                                          row(NEW_LABEL, {cell(NEW_NAME, 0, 26), cell(RENAME, btnW(RENAME, 96))}, 30,
                                              nameLabelW),
                                          cell(NAME_NOTE, 30)}),
                                   group(LS_GROUP, {cell(LS_AUTH_INFO, 44),
                                                    Layout::Row({cell(LS_UPLOAD, btnW(LS_UPLOAD, 160)),
                                                                 cell(LS_SIGNOUT, btnW(LS_SIGNOUT, 128))},
                                                                10, 30)})},
                                  14));
                } else {
                    auto* page = FindControl(UNSUPPORTED_PAGE);
                    FindControl(UNSUPPORTED_NOTE)
                            ->SetBounds(24, 24, std::max(120, page->GetWidth() - 48),
                                        std::max(60, page->GetHeight() - 48));
                }
            }

            void layoutFooter() {
                std::vector<exui::Layout> actions{cell(STATUS)};
                for (uint32_t id : {LS_AUTH, LS_CANCEL, LS_REAUTH, RELOAD, LOGIN}) {
                    if (auto* w = FindControl(id); w && w->IsVisible()) {
                        actions.push_back(cell(id, btnW(id, 80)));
                    }
                }
                setFooterActions(std::move(actions));
            }

            void repopulateModelCombo(int selected) {
                auto* widget = FindControl(SKIN_MODEL);
                if (!widget) return;
                auto& combo = Control<exui::ComboBox>(SKIN_MODEL);
                combo.ClearItems();
                combo.AddItem(I18n::trw("ui.exui.accounts.profile.model_auto"));
                combo.AddItem(I18n::trw("ui.exui.accounts.profile.model_classic"));
                combo.AddItem(I18n::trw("ui.exui.accounts.profile.model_slim"));
                combo.SetSelectedIndex(std::clamp(selected, 0, 2));
            }

            void applyLanguage() {
                const auto* account = Accounts::find(key);
                std::wstring subjectName = account ? Platform::widen(account->name) : L"";
                if (mode == Mode::Microsoft) {
                    if (const auto* profile = currentProfile(); profile && !profile->name.empty()) {
                        subjectName = Platform::widen(profile->name);
                    }
                    retranslateFrame(I18n::trw("ui.accounts.profile.title"), subjectName,
                                     {{I18n::trw("ui.accounts.profile.skin"), L""},
                                      {I18n::trw("ui.accounts.profile.cape"), L""},
                                      {I18n::trw("ui.accounts.profile.optifine_cape"), L""},
                                      {I18n::trw("ui.accounts.profile.username"), L""}},
                                     I18n::trw("common.close_action"));
                    SetText(SKIN_GROUP, I18n::trw("ui.exui.accounts.profile.skin_group"));
                    SetText(SKIN_MODEL_LABEL, I18n::trw("ui.exui.accounts.profile.skin_model"));
                    repopulateModelCombo(Control<exui::ComboBox>(SKIN_MODEL).GetSelectedIndex());
                    SetText(UPLOAD, I18n::trw("ui.accounts.profile.upload_skin"));
                    SetText(RESET_SKIN, I18n::trw("ui.accounts.profile.reset_skin"));
                    SetText(SWITCH_MODEL, I18n::trw("ui.accounts.profile.switch_model"));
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
                } else if (mode == Mode::Offline) {
                    retranslateFrame(I18n::trw("ui.accounts.profile.title"), subjectName,
                                     {{I18n::trw("ui.accounts.profile.skin"), L""},
                                      {I18n::trw("ui.accounts.profile.cape"), L""},
                                      {I18n::trw("ui.exui.accounts.profile.identity"), L""}},
                                     I18n::trw("common.close_action"));
                    SetText(SKIN_GROUP, I18n::trw("ui.accounts.profile.skin"));
                    SetText(SKIN_MODEL_LABEL, I18n::trw("ui.exui.accounts.profile.skin_model"));
                    repopulateModelCombo(Control<exui::ComboBox>(SKIN_MODEL).GetSelectedIndex());
                    SetText(UPLOAD, I18n::trw("ui.accounts.profile.upload_skin"));
                    SetText(RESET_SKIN, I18n::trw("ui.accounts.profile.reset_skin"));
                    SetText(CAPE_GROUP, I18n::trw("ui.accounts.profile.cape"));
                    SetText(UPLOAD_CAPE, I18n::trw("ui.accounts.profile.upload_cape"));
                    SetText(REMOVE_CAPE, I18n::trw("ui.accounts.profile.remove_cape"));
                    SetText(NAME_GROUP, I18n::trw("ui.exui.accounts.profile.name_group"));
                    SetText(CURRENT_LABEL, I18n::trw("ui.accounts.profile.current_username"));
                    SetText(NEW_LABEL, I18n::trw("ui.accounts.profile.new_username"));
                    SetText(RENAME, I18n::trw("ui.accounts.profile.change"));
                    FindControl(NEW_NAME)->SetTooltipText(I18n::trw("ui.accounts.profile.username_rule"));
                    SetText(UUID_GROUP, I18n::trw("ui.exui.accounts.profile.uuid_group"));
                    SetText(CURRENT_UUID_LABEL, I18n::trw("ui.accounts.profile.current_uuid"));
                    SetText(NEW_UUID_LABEL, I18n::trw("ui.accounts.profile.new_uuid"));
                    SetText(APPLY_UUID, I18n::trw("ui.accounts.profile.change"));
                    SetText(GEN_UUID_LABEL, I18n::trw("ui.accounts.profile.generate_uuid"));
                    SetText(UUID_STANDARD, I18n::trw("ui.accounts.profile.uuid_standard"));
                    SetText(UUID_PCL, L"PCL");
                    SetText(UUID_RANDOM, I18n::trw("ui.accounts.profile.uuid_random"));
                } else if (mode == Mode::LittleSkin) {
                    const auto& state = LittleSkin::of(key);
                    if (!state.player.empty()) subjectName = Platform::widen(state.player);
                    retranslateFrame(I18n::trw("ui.accounts.profile.title"), subjectName,
                                     {{I18n::trw("ui.accounts.profile.skin"), L""},
                                      {I18n::trw("ui.accounts.profile.cape"), L""},
                                      {I18n::trw("ui.exui.accounts.profile.account_tab"), L""}},
                                     I18n::trw("common.close_action"));
                    SetText(SKIN_GROUP, I18n::trw("ui.accounts.profile.skin"));
                    SetText(APPLY_SKIN, I18n::trw("ui.exui.accounts.profile.apply_skin"));
                    SetText(LS_UPLOAD_SKIN, I18n::trw("ui.accounts.profile.ls_upload"));
                    SetText(CAPE_GROUP, I18n::trw("ui.accounts.profile.cape"));
                    SetText(NAME_GROUP, I18n::trw("ui.exui.accounts.profile.name_group"));
                    SetText(CURRENT_LABEL, I18n::trw("ui.accounts.profile.current_username"));
                    SetText(NEW_LABEL, I18n::trw("ui.accounts.profile.new_username"));
                    SetText(RENAME, I18n::trw("ui.accounts.profile.change"));
                    SetText(LS_GROUP, I18n::trw("ui.exui.accounts.profile.littleskin_group"));
                    SetText(LS_UPLOAD, I18n::trw("ui.accounts.profile.ls_upload"));
                    SetText(LS_SIGNOUT, I18n::trw("ui.accounts.profile.ls_signout"));
                    SetText(LS_AUTH, I18n::trw("ui.accounts.profile.ls_authorize"));
                    SetText(LS_CANCEL, I18n::trw("common.cancel"));
                    SetText(LS_REAUTH, I18n::trw("ui.accounts.profile.ls_reauthorize"));
                    auto& skins = Control<exui::ListView>(LS_SKINS);
                    skins.SetColumnTitle(0, I18n::trw("ui.accounts.profile.skin"));
                    skins.SetColumnTitle(1, I18n::trw("common.status"));
                    auto& capes = Control<exui::ListView>(CAPES);
                    capes.SetColumnTitle(0, I18n::trw("ui.accounts.profile.cape"));
                    capes.SetColumnTitle(1, I18n::trw("common.status"));
                } else {
                    retranslateFrame(I18n::trw("ui.accounts.profile.title"), subjectName,
                                     {{I18n::trw("ui.accounts.profile.title"), L""}},
                                     I18n::trw("common.close_action"));
                    SetText(UNSUPPORTED_NOTE, I18n::trw("ui.accounts.profile.unsupported_server"));
                }
            }

            void place(uint32_t page, const exui::Layout& layout) {
                layout.Apply({15, 12, FindControl(page)->GetWidth() - 30, layout.Measure().Height});
            }

            void setPixelsImage(uint32_t id, const std::shared_ptr<const Pixels>& pixels,
                                std::shared_ptr<const Pixels>& displayed, const std::wstring& emptyText) {
                if (pixels != displayed) {
                    displayed = pixels;
                    Control<exui::ImageView>(id).SetImage(
                            pixels ? exui::BitmapFromRgba(pixels->width, pixels->height, pixels->rgba) : nullptr);
                }
                UpdateText(id, pixels ? std::wstring() : emptyText);
            }

            void updateCapeUrlImage(uint32_t id, const std::string& url, const std::wstring& empty,
                                    std::shared_ptr<const Pixels>& displayed) {
                auto pixels = url.empty() ? nullptr : Profiles::capeFront(url);
                const std::wstring fallback = url.empty()
                        ? empty
                        : I18n::trw(Profiles::capeFrontFailed(url)
                                            ? I18n::key("ui.exui.accounts.profile.preview_failed")
                                            : I18n::key("ui.exui.accounts.profile.preview_loading"));
                setPixelsImage(id, pixels, displayed, fallback);
            }

            // ---- Microsoft ----

            const Profiles::Profile* currentProfile() const {
                return (mode == Mode::Microsoft && !needsReload) ? &Profiles::of(key) : nullptr;
            }

            bool ready() const {
                const auto* profile = currentProfile();
                return Accounts::find(key) != nullptr && !Accounts::expired(key) && !Accounts::busy(key) &&
                       profile != nullptr && profile->status == Profiles::Status::Ready && profile->working.empty();
            }

            bool canReload() const {
                const auto* profile = currentProfile();
                return Accounts::find(key) != nullptr && !Accounts::expired(key) && !Accounts::busy(key) &&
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

            std::optional<Profiles::Cape> selectedCape() const {
                const auto* profile = currentProfile();
                if (!profile || profile->status != Profiles::Status::Ready) return std::nullopt;
                std::string selected = selectedKey(Control<exui::ListView>(CAPES), capeKeys);
                if (selected == NO_CAPE) {
                    Profiles::Cape none;
                    none.active = std::none_of(profile->capes.begin(), profile->capes.end(),
                                               [](const auto& cape) { return cape.active; });
                    return none;
                }
                auto found = std::find_if(profile->capes.begin(), profile->capes.end(),
                                          [&](const auto& cape) { return selected == "cape:" + cape.id; });
                return found == profile->capes.end() ? std::nullopt : std::optional<Profiles::Cape>(*found);
            }

            void refreshMicrosoft(const blb::auth::account& account) {
                const bool expired = Accounts::expired(key);
                const bool accountBusy = Accounts::busy(key);
                if (expired) needsReload = true;
                if (needsReload && !expired && !accountBusy) {
                    needsReload = false;
                    Profiles::reload(key);
                }
                const auto* profile = currentProfile();
                const bool usable = ready();
                setSubject(Platform::widen(profile && !profile->name.empty() ? profile->name : account.name));

                std::wstring status;
                if (expired) status = I18n::trw("accounts.error.auth_expired");
                else if (accountBusy) status = I18n::trw("ui.exui.accounts.profile.refreshing_account");
                else if (!profile || profile->status == Profiles::Status::Loading)
                    status = I18n::trw("ui.exui.accounts.profile.loading");
                else if (profile->status == Profiles::Status::Failed)
                    status = I18n::trwf("ui.downloads.pack.load_failed", profile->error);
                else if (profile->working == "skin") status = I18n::trw("ui.exui.accounts.profile.updating_skin");
                else if (profile->working.starts_with("cape:"))
                    status = I18n::trw("ui.exui.accounts.profile.updating_cape");
                else if (profile->working == "name") status = I18n::trw("ui.exui.accounts.profile.updating_name");
                else if (profile->working == "optifine")
                    status = I18n::trw("ui.exui.accounts.profile.opening_optifine");
                UpdateText(STATUS, status);
                FindControl(STATUS)->SetTooltipText(status);

                FindControl(RELOAD)->SetVisible(true);
                FindControl(RELOAD)->SetEnabled(canReload());
                UpdateText(RELOAD, I18n::trw(profile && profile->status == Profiles::Status::Failed
                                                     ? I18n::key("common.retry")
                                                     : I18n::key("common.refresh")));
                FindControl(LOGIN)->SetVisible(expired);
                FindControl(LOGIN)->SetEnabled(expired && Accounts::login() == Accounts::Login::Idle);
                UpdateText(LOGIN, I18n::trw(Accounts::login() == Accounts::Login::Idle
                                                    ? I18n::key("ui.accounts.relogin")
                                                    : I18n::key("ui.accounts.login.signing_in")));

                layoutFooter();

                for (uint32_t id : {SKIN_MODEL, UPLOAD, RESET_SKIN}) FindControl(id)->SetEnabled(usable);
                FindControl(SWITCH_MODEL)->SetEnabled(profile && Profiles::canSwitchSkinModel(key));
                const std::wstring action = profile && profile->status == Profiles::Status::Ready &&
                                (profile->slim.has_value() || profile->skinUrl.empty())
                        ? Platform::widen(Profiles::skinModelAction(*profile))
                        : I18n::trw("ui.accounts.profile.switch_model");
                UpdateText(SWITCH_MODEL, action);
                const I18n::key_id skinKey = !profile || profile->status != Profiles::Status::Ready
                        ? I18n::key("ui.exui.accounts.profile.skin_pending")
                        : profile->skinUrl.empty()   ? I18n::key("ui.exui.accounts.profile.skin_default")
                        : !profile->slim.has_value() ? I18n::key("ui.accounts.profile.unknown_skin_model")
                        : *profile->slim             ? I18n::key("ui.exui.accounts.profile.skin_slim")
                                                     : I18n::key("ui.exui.accounts.profile.skin_classic");
                UpdateText(SKIN_INFO, I18n::trw(skinKey));
                if (FindControl(SKIN_PAGE)->IsVisible()) {
                    setPixelsImage(SKIN_IMAGE, Avatars::bust(account), skinPixels,
                                   I18n::trw("ui.exui.accounts.profile.preview_loading"));
                }

                updateCapes(profile, usable);
                updateOptiFine(profile, usable);
                if (!submittedName.empty() && profile && profile->status == Profiles::Status::Ready &&
                    profile->working.empty()) {
                    if (profile->name == submittedName && typedName() == submittedName) SetText(NEW_NAME, L"");
                    submittedName.clear();
                }
                UpdateText(CURRENT_NAME,
                           Platform::widen(profile && !profile->name.empty() ? profile->name : account.name));
                updateMsName(profile, usable);
            }

            void updateCapes(const Profiles::Profile* profile, bool usable) {
                Rows rows;
                std::vector<std::string> keys;
                int active = 0;
                if (profile && profile->status == Profiles::Status::Ready) {
                    std::wstring activeText = I18n::trw("ui.downloads.themes.active");
                    rows.push_back({I18n::trw("ui.exui.accounts.profile.no_cape"), L""});
                    keys.push_back(NO_CAPE);
                    for (const auto& cape : profile->capes) {
                        if (cape.id.empty()) continue;
                        rows.push_back(
                                {cape.alias.empty() ? I18n::trw("ui.accounts.profile.cape") : Platform::widen(cape.alias),
                                 cape.active ? activeText : L""});
                        keys.push_back("cape:" + cape.id);
                        if (cape.active) active = (int) keys.size() - 1;
                    }
                    if (active == 0) rows.front()[1] = activeText;
                }
                auto& list = Control<exui::ListView>(CAPES);
                if (profile && profile->status == Profiles::Status::Ready) {
                    fill(list, capeRows, capeKeys, std::move(rows), std::move(keys));
                }
                if (list.GetSelectedRow() < 0 && !capeKeys.empty()) list.SetSelectedRow(active);
                auto selected = selectedCape();
                FindControl(APPLY_CAPE)->SetEnabled(usable && selected && !selected->active);
                UpdateText(APPLY_CAPE, I18n::trw(selected && selected->id.empty()
                                                         ? I18n::key("ui.exui.accounts.profile.hide_cape")
                                                         : I18n::key("ui.exui.accounts.profile.apply_cape")));
                if (FindControl(CAPE_PAGE)->IsVisible()) {
                    updateCapeUrlImage(
                            CAPE_IMAGE, selected ? selected->url : "",
                            I18n::trw(selected ? (selected->id.empty()
                                                          ? I18n::key("ui.exui.accounts.profile.no_cape")
                                                          : I18n::key("ui.exui.accounts.profile.preview_none"))
                                               : I18n::key("ui.exui.accounts.profile.cape_pending")),
                            capePixels);
                }
            }

            void updateOptiFine(const Profiles::Profile* profile, bool usable) {
                const bool loaded = profile && profile->status == Profiles::Status::Ready;
                const auto state = loaded ? profile->optifine : Profiles::OptiFine::Checking;
                const I18n::key_id infoKey = !loaded            ? I18n::key("ui.exui.accounts.profile.optifine_pending")
                        : state == Profiles::OptiFine::Checking ? I18n::key("ui.exui.accounts.profile.optifine_checking")
                        : state == Profiles::OptiFine::Owned    ? I18n::key("ui.exui.accounts.profile.optifine_owned_note")
                        : state == Profiles::OptiFine::None     ? I18n::key("ui.accounts.profile.optifine_none")
                                                                : I18n::key("ui.exui.accounts.profile.optifine_failed_note");
                UpdateText(OPTIFINE_INFO, I18n::trw(infoKey));
                FindControl(QUERY_OPTIFINE)->SetEnabled(usable && state != Profiles::OptiFine::Checking);
                FindControl(MANAGE_OPTIFINE)->SetVisible(loaded && state == Profiles::OptiFine::Owned);
                FindControl(MANAGE_OPTIFINE)->SetEnabled(usable);
                FindControl(BUY_OPTIFINE)->SetVisible(loaded && state == Profiles::OptiFine::None);
                FindControl(BUY_OPTIFINE)->SetEnabled(usable);
                if (FindControl(OPTIFINE_PAGE)->IsVisible()) {
                    updateCapeUrlImage(OPTIFINE_IMAGE,
                                       loaded && state == Profiles::OptiFine::Owned ? profile->optifineUrl : "",
                                       I18n::trw(loaded && state == Profiles::OptiFine::None
                                                         ? I18n::key("ui.exui.accounts.profile.not_owned")
                                                         : I18n::key("ui.exui.accounts.profile.preview_none")),
                                       optifinePixels);
                }
            }

            void updateMsName(const Profiles::Profile* profile, bool usable) {
                const std::string name = typedName();
                const bool allowed = profile && profile->renameAllowed;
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
                    note = I18n::trw("ui.accounts.profile.username_rule");
                    color = DANGER;
                } else {
                    const auto& checked = Profiles::nameCheck(key);
                    if (!name.empty() && checked.name == name) {
                        switch (checked.state) {
                            case Profiles::Check::Checking:
                                note = I18n::trw("ui.accounts.profile.name_checking");
                                break;
                            case Profiles::Check::Available:
                                note = I18n::trw("ui.exui.accounts.profile.name_available_hint");
                                color = SUCCESS;
                                break;
                            case Profiles::Check::Taken:
                                note = I18n::trw("accounts.profile.name_taken");
                                color = DANGER;
                                break;
                            case Profiles::Check::Invalid:
                                note = I18n::trw("accounts.profile.invalid_username");
                                color = DANGER;
                                break;
                            case Profiles::Check::Failed:
                                note = I18n::trwf("ui.exui.accounts.profile.name_check_failed", checked.error);
                                color = DANGER;
                                break;
                            default: break;
                        }
                    }
                }
                UpdateText(NAME_NOTE, note);
                if (FindControl(NAME_NOTE)->GetTextColor() != color) FindControl(NAME_NOTE)->SetTextColor(color);
                FindControl(NAME_NOTE)->SetTooltipText(note);
            }

            void actionMicrosoft(uint32_t id) {
                if (id == LOGIN) {
                    if (Accounts::find(key) && Accounts::expired(key) && Accounts::login() == Accounts::Login::Idle) {
                        Accounts::startLogin();
                    }
                } else if (id == RELOAD) {
                    if (canReload()) {
                        Profiles::forgetName(key);
                        needsReload = true;
                    }
                } else if (ready()) {
                    if (id == UPLOAD) {
                        std::wstring title = I18n::trw("ui.accounts.profile.pick_skin");
                        std::wstring filter = I18n::trw("launch.patch.png_filter");
                        auto files = Platform::pickFiles(Platform::userDirectory(), title.c_str(), filter.c_str(),
                                                         L"*.png");
                        if (!files.empty() && ready()) {
                            const int sel = Control<exui::ComboBox>(SKIN_MODEL).GetSelectedIndex();
                            std::optional<bool> slimOverride;
                            if (sel == 1) slimOverride = false;
                            else if (sel == 2) slimOverride = true;
                            Profiles::uploadSkin(key, files.front(), slimOverride);
                        }
                    } else if (id == SWITCH_MODEL) {
                        Profiles::switchSkinModel(key);
                    } else if (id == RESET_SKIN) {
                        if (message(GetHwnd(), I18n::trw("ui.exui.accounts.profile.reset_skin_confirm"),
                                    I18n::trw("ui.accounts.profile.reset_skin"), exui::MsgBoxButtons::OkCancel,
                                    {I18n::trw("common.cancel"), I18n::trw("common.reset")}) == 0 &&
                            ready()) {
                            Profiles::resetSkin(key);
                        }
                    } else if (id == APPLY_CAPE) {
                        if (auto cape = selectedCape(); cape && !cape->active) Profiles::setCape(key, cape->id);
                    } else if (id == QUERY_OPTIFINE) {
                        if (currentProfile()->optifine != Profiles::OptiFine::Checking) Profiles::checkOptiFine(key);
                    } else if (id == MANAGE_OPTIFINE) {
                        if (currentProfile()->optifine == Profiles::OptiFine::Owned) Profiles::manageOptiFine(key);
                    } else if (id == BUY_OPTIFINE) {
                        if (currentProfile()->optifine == Profiles::OptiFine::None) {
                            Platform::openUrl(Profiles::OPTIFINE_DONATE_URL);
                        }
                    } else if (id == CHECK_NAME) {
                        const std::string name = typedName();
                        if (canCheck(name)) Profiles::checkName(key, name);
                    } else if (id == RENAME) {
                        const std::string name = typedName();
                        const std::string previous = currentProfile()->name;
                        if (canRename(name) &&
                            message(GetHwnd(), I18n::trwf("ui.exui.accounts.profile.rename_confirm", previous, name),
                                    I18n::trw("ui.exui.accounts.profile.change_name"), exui::MsgBoxButtons::OkCancel,
                                    {I18n::trw("common.cancel"), I18n::trw("ui.accounts.profile.change")}) == 0) {
                            if (canRename(name) && typedName() == name && currentProfile()->name == previous) {
                                submittedName = name;
                                Profiles::rename(key, name);
                            } else {
                                Notices::add(Notices::Kind::Info,
                                             std::string(I18n::tr("ui.exui.accounts.profile.state_changed")), 4000);
                            }
                        }
                    }
                }
            }

            // ---- Offline ----

            void refreshOffline(const blb::auth::account& account) {
                setSubject(Platform::widen(account.name));
                UpdateText(STATUS, L"");
                layoutFooter();

                const Looks::Look& look = Looks::of(key);
                const bool skinHeld = !look.skin.empty();
                const bool skinSet = skinHeld || !look.skinFile.empty();
                const std::string skinState(I18n::tr(skinHeld  ? I18n::key("common.custom")
                                                     : skinSet ? I18n::key("ui.accounts.profile.image_missing")
                                                               : I18n::key("common.default_label")));
                UpdateText(SKIN_INFO, I18n::trwf("ui.exui.accounts.profile.offline_skin_status", skinState));
                FindControl(RESET_SKIN)->SetEnabled(skinSet);
                if (!Patches::flag("skin.authlib")) {
                    UpdateText(SKIN_NOTE, I18n::trw("ui.accounts.profile.need_skin_patch"));
                    if (FindControl(SKIN_NOTE)->GetTextColor() != WARNING) FindControl(SKIN_NOTE)->SetTextColor(WARNING);
                } else {
                    UpdateText(SKIN_NOTE, I18n::trw("ui.exui.accounts.profile.skin_note"));
                    if (FindControl(SKIN_NOTE)->GetTextColor() != MUTED) FindControl(SKIN_NOTE)->SetTextColor(MUTED);
                }
                if (FindControl(SKIN_PAGE)->IsVisible()) {
                    setPixelsImage(SKIN_IMAGE, Avatars::bust(account), skinPixels,
                                   I18n::trw("ui.exui.accounts.profile.preview_loading"));
                }

                const bool capeHeld = !look.cape.empty();
                const bool capeSet = capeHeld || !look.capeFile.empty();
                const std::string capeState(I18n::tr(capeHeld  ? I18n::key("common.custom")
                                                     : capeSet ? I18n::key("ui.accounts.profile.image_missing")
                                                               : I18n::key("ui.accounts.profile.hide")));
                UpdateText(CAPE_NOTE, I18n::trwf("ui.exui.accounts.profile.offline_cape_status", capeState));
                FindControl(REMOVE_CAPE)->SetEnabled(capeSet);
                if (FindControl(CAPE_PAGE)->IsVisible()) {
                    if (look.cape != offlineCapeBytes) {
                        offlineCapeBytes = look.cape;
                        std::shared_ptr<const Pixels> rendered;
                        if (!look.cape.empty()) {
                            if (auto decoded = Pixels::decode(look.cape.data(), look.cape.size())) {
                                rendered = Profiles::capeFront(*decoded);
                            }
                        }
                        capePixels = rendered;
                        Control<exui::ImageView>(CAPE_IMAGE).SetImage(
                                rendered ? exui::BitmapFromRgba(rendered->width, rendered->height, rendered->rgba)
                                         : nullptr);
                    }
                    const std::wstring emptyCaption = capeHeld
                            ? std::wstring()
                            : I18n::trw(capeSet ? I18n::key("ui.accounts.profile.image_missing")
                                                : I18n::key("ui.exui.accounts.profile.no_cape"));
                    UpdateText(CAPE_IMAGE, capePixels ? std::wstring() : emptyCaption);
                }

                UpdateText(CURRENT_NAME, Platform::widen(account.name));
                const std::string typedN = typedName();
                FindControl(RENAME)->SetEnabled(!typedN.empty() && typedN != account.name);
                if (!offlineRenameError.empty()) {
                    UpdateText(NAME_NOTE, Platform::widen(offlineRenameError));
                    if (FindControl(NAME_NOTE)->GetTextColor() != DANGER) FindControl(NAME_NOTE)->SetTextColor(DANGER);
                } else {
                    UpdateText(NAME_NOTE, I18n::trw("ui.exui.accounts.profile.offline_rename_note"));
                    if (FindControl(NAME_NOTE)->GetTextColor() != MUTED) FindControl(NAME_NOTE)->SetTextColor(MUTED);
                }

                UpdateText(CURRENT_UUID, Platform::widen(Accounts::formatUuid(account.uuid)));
                const std::string typedU = trimmed(Text(NEW_UUID));
                FindControl(APPLY_UUID)->SetEnabled(!typedU.empty() && Accounts::stripUuid(typedU) != account.uuid);
                if (!offlineUuidError.empty()) {
                    UpdateText(UUID_NOTE, Platform::widen(offlineUuidError));
                    if (FindControl(UUID_NOTE)->GetTextColor() != DANGER) FindControl(UUID_NOTE)->SetTextColor(DANGER);
                } else {
                    UpdateText(UUID_NOTE, I18n::trw("ui.exui.accounts.profile.offline_uuid_note"));
                    if (FindControl(UUID_NOTE)->GetTextColor() != MUTED) FindControl(UUID_NOTE)->SetTextColor(MUTED);
                }
            }

            void actionOffline(uint32_t id) {
                const auto* account = Accounts::find(key);
                if (!account) return;
                if (id == UPLOAD) {
                    std::wstring title = I18n::trw("ui.accounts.profile.pick_skin");
                    std::wstring filter = I18n::trw("launch.patch.png_filter");
                    auto files =
                            Platform::pickFiles(Platform::userDirectory(), title.c_str(), filter.c_str(), L"*.png");
                    if (files.empty()) return;
                    const std::string problem = Looks::setSkin(key, files.front(), offlineModelChoice);
                    if (!problem.empty()) {
                        Notices::add(Notices::Kind::Failed, problem, 5000);
                        return;
                    }
                    offlineModelChoice = Looks::of(key).model;
                    Control<exui::ComboBox>(SKIN_MODEL).SetSelectedIndex(modelToIndex(offlineModelChoice));
                    Avatars::refresh(key);
                    Notices::add(Notices::Kind::Done,
                                 std::string(I18n::tr(Looks::of(key).model == Looks::Model::Slim
                                                              ? I18n::key("accounts.profile.skin_updated_slim")
                                                              : I18n::key("accounts.profile.skin_updated_classic"))),
                                 3000);
                } else if (id == RESET_SKIN) {
                    if (message(GetHwnd(), I18n::trw("ui.exui.accounts.profile.reset_skin_confirm"),
                                I18n::trw("ui.accounts.profile.reset_skin"), exui::MsgBoxButtons::OkCancel,
                                {I18n::trw("common.cancel"), I18n::trw("common.reset")}) == 0) {
                        Looks::clearSkin(key);
                        offlineModelChoice = Looks::Model::Auto;
                        Control<exui::ComboBox>(SKIN_MODEL).SetSelectedIndex(0);
                        Avatars::refresh(key);
                        Notices::add(Notices::Kind::Done, std::string(I18n::tr("accounts.profile.skin_reset")), 3000);
                    }
                } else if (id == UPLOAD_CAPE) {
                    std::wstring title = I18n::trw("ui.accounts.profile.pick_cape");
                    std::wstring filter = I18n::trw("launch.patch.png_filter");
                    auto files =
                            Platform::pickFiles(Platform::userDirectory(), title.c_str(), filter.c_str(), L"*.png");
                    if (files.empty()) return;
                    const std::string problem = Looks::setCape(key, files.front());
                    if (!problem.empty()) {
                        Notices::add(Notices::Kind::Failed, problem, 5000);
                        return;
                    }
                    Avatars::refresh(key);
                    Notices::add(Notices::Kind::Done, std::string(I18n::tr("accounts.profile.cape_updated")), 3000);
                } else if (id == REMOVE_CAPE) {
                    Looks::clearCape(key);
                    Avatars::refresh(key);
                    Notices::add(Notices::Kind::Done, std::string(I18n::tr("ui.accounts.profile.cape_removed")), 3000);
                } else if (id == RENAME) {
                    const std::string name = typedName();
                    if (name.empty() || name == account->name) return;
                    std::string updated;
                    offlineRenameError = Accounts::updateOffline(key, name, account->uuid, updated);
                    if (offlineRenameError.empty()) {
                        key = std::move(updated);
                        SetText(NEW_NAME, L"");
                        Avatars::refresh(key);
                        Notices::add(Notices::Kind::Done, I18n::trf("accounts.profile.renamed", name), 3000);
                    }
                } else if (id == APPLY_UUID) {
                    const std::string uuid = trimmed(Text(NEW_UUID));
                    if (uuid.empty() || Accounts::stripUuid(uuid) == account->uuid) return;
                    std::string updated;
                    offlineUuidError = Accounts::updateOffline(key, account->name, uuid, updated);
                    if (offlineUuidError.empty()) {
                        key = std::move(updated);
                        SetText(NEW_UUID, L"");
                        Avatars::refresh(key);
                        Notices::add(Notices::Kind::Done,
                                     I18n::trf("ui.accounts.profile.uuid_changed",
                                               Accounts::formatUuid(Accounts::stripUuid(uuid))),
                                     3000);
                    }
                } else if (id == UUID_STANDARD) {
                    offlineUuidError.clear();
                    SetText(NEW_UUID, Platform::widen(Accounts::standardOfflineUuid(account->name)));
                } else if (id == UUID_PCL) {
                    offlineUuidError.clear();
                    SetText(NEW_UUID, Platform::widen(Accounts::pclOfflineUuid(account->name)));
                } else if (id == UUID_RANDOM) {
                    offlineUuidError.clear();
                    SetText(NEW_UUID, Platform::widen(Accounts::randomOfflineUuid()));
                }
            }

            // ---- LittleSkin ----

            std::optional<long long> selectedClosetTid(uint32_t listId, const std::vector<std::string>& keys) const {
                const std::string sel = selectedKey(Control<exui::ListView>(listId), keys);
                if (sel.empty()) return std::nullopt;
                if (sel == DEFAULT_SKIN || sel == NO_CAPE) return 0LL;
                const size_t colon = sel.find(':');
                if (colon == std::string::npos) return std::nullopt;
                try {
                    return std::stoll(sel.substr(colon + 1));
                } catch (...) {
                    return std::nullopt;
                }
            }

            void refreshLittleSkin(const blb::auth::account& account) {
                const LittleSkin::State& state = LittleSkin::of(key);
                const std::string displayName = state.player.empty() ? account.name : state.player;
                setSubject(Platform::widen(displayName));

                const bool isReady = state.status == LittleSkin::Status::Ready;
                const bool busy = !state.working.empty();
                const bool usable = isReady && !busy;

                std::wstring status;
                switch (state.status) {
                    case LittleSkin::Status::Unauthorized:
                        status = state.error.empty() ? I18n::trw("ui.accounts.profile.ls_grant_prompt")
                                                     : Platform::widen(state.error);
                        break;
                    case LittleSkin::Status::Authorizing:
                        status = I18n::trw("ui.accounts.authorize_in_browser");
                        break;
                    case LittleSkin::Status::Loading: status = I18n::trw("ui.exui.accounts.profile.loading"); break;
                    case LittleSkin::Status::Failed:
                        status = I18n::trwf("ui.downloads.pack.load_failed", state.error);
                        break;
                    case LittleSkin::Status::Ready:
                        if (state.working.starts_with("skin:")) {
                            status = I18n::trw("ui.exui.accounts.profile.updating_skin");
                        } else if (state.working.starts_with("cape:")) {
                            status = I18n::trw("ui.exui.accounts.profile.updating_cape");
                        } else if (state.working == "name") {
                            status = I18n::trw("ui.exui.accounts.profile.updating_name");
                        }
                        break;
                }
                UpdateText(STATUS, status);
                FindControl(STATUS)->SetTooltipText(status);

                for (uint32_t id : {RELOAD, LOGIN, LS_AUTH, LS_CANCEL, LS_REAUTH}) {
                    FindControl(id)->SetVisible(false);
                }
                if (state.status == LittleSkin::Status::Unauthorized) {
                    FindControl(LS_AUTH)->SetVisible(true);
                    FindControl(LS_AUTH)->SetEnabled(true);
                } else if (state.status == LittleSkin::Status::Authorizing) {
                    FindControl(LS_CANCEL)->SetVisible(true);
                    FindControl(LS_CANCEL)->SetEnabled(true);
                } else if (state.status == LittleSkin::Status::Failed) {
                    FindControl(LS_REAUTH)->SetVisible(true);
                    FindControl(LS_REAUTH)->SetEnabled(true);
                    FindControl(RELOAD)->SetVisible(true);
                    FindControl(RELOAD)->SetEnabled(true);
                    UpdateText(RELOAD, I18n::trw("common.retry"));
                } else {
                    FindControl(RELOAD)->SetVisible(true);
                    FindControl(RELOAD)->SetEnabled(usable);
                    UpdateText(RELOAD, I18n::trw("common.refresh"));
                }
                layoutFooter();

                // Skins page
                if (!isReady) {
                    UpdateText(SKIN_NOTE, status.empty() ? I18n::trw("ui.exui.accounts.profile.ls_skin_note") : status);
                } else if (state.skins.empty()) {
                    UpdateText(SKIN_NOTE, I18n::trw("ui.accounts.profile.closet_no_skins"));
                } else {
                    UpdateText(SKIN_NOTE, I18n::trw("ui.exui.accounts.profile.ls_skin_note"));
                }
                {
                    Rows rows;
                    std::vector<std::string> keys;
                    int active = 0;
                    if (isReady) {
                        std::wstring activeText = I18n::trw("ui.downloads.themes.active");
                        rows.push_back({I18n::trw("common.default_label"), state.skin == 0 ? activeText : L""});
                        keys.push_back(DEFAULT_SKIN);
                        for (const auto& tex : state.skins) {
                            rows.push_back({Platform::widen(tex.name), state.skin == tex.tid ? activeText : L""});
                            keys.push_back("skin:" + std::to_string(tex.tid));
                            if (state.skin == tex.tid) active = (int) keys.size() - 1;
                        }
                    }
                    auto& list = Control<exui::ListView>(LS_SKINS);
                    if (isReady || !skinKeys.empty()) {
                        fill(list, skinRows, skinKeys, std::move(rows), std::move(keys));
                    }
                    if (list.GetSelectedRow() < 0 && !skinKeys.empty()) list.SetSelectedRow(active);
                    auto tid = selectedClosetTid(LS_SKINS, skinKeys);
                    FindControl(APPLY_SKIN)->SetEnabled(usable && tid.has_value() && *tid != state.skin);
                    if (FindControl(SKIN_PAGE)->IsVisible()) {
                        if (!isReady) {
                            setPixelsImage(SKIN_IMAGE, Avatars::bust(account), skinPixels,
                                           I18n::trw("ui.exui.accounts.profile.preview_none"));
                        } else if (tid.has_value() && *tid > 0) {
                            auto found = std::find_if(state.skins.begin(), state.skins.end(),
                                                      [&](const auto& t) { return t.tid == *tid; });
                            std::shared_ptr<const Pixels> preview =
                                    found != state.skins.end() ? LittleSkin::preview(*found) : nullptr;
                            setPixelsImage(SKIN_IMAGE, preview, skinPixels,
                                           I18n::trw("ui.exui.accounts.profile.preview_loading"));
                        } else {
                            setPixelsImage(SKIN_IMAGE, Avatars::bust(account), skinPixels,
                                           I18n::trw("common.default_label"));
                        }
                    }
                }

                // Capes page
                if (!isReady) {
                    UpdateText(CAPE_NOTE, status.empty() ? I18n::trw("ui.exui.accounts.profile.ls_cape_note") : status);
                } else if (state.capes.empty()) {
                    UpdateText(CAPE_NOTE, I18n::trw("ui.accounts.profile.closet_no_capes"));
                } else {
                    UpdateText(CAPE_NOTE, I18n::trw("ui.exui.accounts.profile.ls_cape_note"));
                }
                {
                    Rows rows;
                    std::vector<std::string> keys;
                    int active = 0;
                    if (isReady) {
                        std::wstring activeText = I18n::trw("ui.downloads.themes.active");
                        rows.push_back({I18n::trw("ui.accounts.profile.hide"), state.cape == 0 ? activeText : L""});
                        keys.push_back(NO_CAPE);
                        for (const auto& tex : state.capes) {
                            rows.push_back({Platform::widen(tex.name), state.cape == tex.tid ? activeText : L""});
                            keys.push_back("cape:" + std::to_string(tex.tid));
                            if (state.cape == tex.tid) active = (int) keys.size() - 1;
                        }
                    }
                    auto& list = Control<exui::ListView>(CAPES);
                    if (isReady || !capeKeys.empty()) {
                        fill(list, capeRows, capeKeys, std::move(rows), std::move(keys));
                    }
                    if (list.GetSelectedRow() < 0 && !capeKeys.empty()) list.SetSelectedRow(active);
                    auto tid = selectedClosetTid(CAPES, capeKeys);
                    FindControl(APPLY_CAPE)->SetEnabled(usable && tid.has_value() && *tid != state.cape);
                    UpdateText(APPLY_CAPE, I18n::trw(tid.has_value() && *tid == 0
                                                             ? I18n::key("ui.exui.accounts.profile.hide_cape")
                                                             : I18n::key("ui.exui.accounts.profile.apply_cape")));
                    if (FindControl(CAPE_PAGE)->IsVisible()) {
                        std::string url;
                        if (isReady && tid.has_value() && *tid > 0) {
                            auto found = std::find_if(state.capes.begin(), state.capes.end(),
                                                      [&](const auto& t) { return t.tid == *tid; });
                            if (found != state.capes.end()) {
                                url = LittleSkin::textureUrl(found->hash);
                            }
                        }
                        updateCapeUrlImage(CAPE_IMAGE, url,
                                           I18n::trw(tid.has_value() && *tid == 0
                                                             ? I18n::key("ui.exui.accounts.profile.no_cape")
                                                             : I18n::key("ui.exui.accounts.profile.preview_none")),
                                           capePixels);
                    }
                }

                // Identity & Auth page
                if (!lsSubmittedName.empty() && isReady && state.working.empty()) {
                    if (state.player == lsSubmittedName && typedName() == lsSubmittedName) {
                        SetText(NEW_NAME, L"");
                    }
                    lsSubmittedName.clear();
                }
                UpdateText(CURRENT_NAME, Platform::widen(displayName));
                const std::string typedN = typedName();
                FindControl(NEW_NAME)->SetEnabled(usable);
                FindControl(RENAME)->SetEnabled(usable && !typedN.empty() && typedN != displayName);
                UpdateText(NAME_NOTE, I18n::trw("ui.exui.accounts.profile.offline_rename_note"));
                UpdateText(LS_AUTH_INFO, status.empty() ? Platform::widen(displayName) : status);
                FindControl(LS_SIGNOUT)->SetEnabled(isReady && !busy);
            }

            void actionLittleSkin(uint32_t id) {
                const LittleSkin::State& state = LittleSkin::of(key);
                const bool usable = state.status == LittleSkin::Status::Ready && state.working.empty();
                if (id == LS_AUTH) {
                    LittleSkin::authorize(key);
                } else if (id == LS_CANCEL) {
                    LittleSkin::cancel();
                } else if (id == LS_REAUTH) {
                    LittleSkin::signOut(key);
                    LittleSkin::authorize(key);
                } else if (id == RELOAD) {
                    if (state.working.empty() &&
                        (state.status == LittleSkin::Status::Ready || state.status == LittleSkin::Status::Failed)) {
                        LittleSkin::reload(key);
                    }
                } else if (id == LS_UPLOAD || id == LS_UPLOAD_SKIN) {
                    Platform::openUrl(LittleSkin::uploadUrl());
                } else if (id == LS_SIGNOUT) {
                    if (usable) LittleSkin::signOut(key);
                } else if (id == APPLY_SKIN) {
                    if (usable) {
                        if (auto tid = selectedClosetTid(LS_SKINS, skinKeys); tid && *tid != state.skin) {
                            LittleSkin::wear(key, false, *tid);
                        }
                    }
                } else if (id == APPLY_CAPE) {
                    if (usable) {
                        if (auto tid = selectedClosetTid(CAPES, capeKeys); tid && *tid != state.cape) {
                            LittleSkin::wear(key, true, *tid);
                        }
                    }
                } else if (id == RENAME) {
                    const std::string name = typedName();
                    const std::string current = state.player.empty()
                            ? (Accounts::find(key) ? Accounts::find(key)->name : std::string())
                            : state.player;
                    if (usable && !name.empty() && name != current) {
                        lsSubmittedName = name;
                        LittleSkin::rename(key, name);
                    }
                }
            }

            // ---- Unsupported ----

            void refreshUnsupported(const blb::auth::account& account) {
                setSubject(Platform::widen(account.name));
                UpdateText(STATUS, L"");
                layoutFooter();
            }
        };
    }

    void showProfile(HWND parent, const std::string& accountKey) {
        ProfileWindow window(accountKey);
        if (window.create(parent)) runModal(window);
    }
}
