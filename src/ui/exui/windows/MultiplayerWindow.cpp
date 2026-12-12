#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/MultiplayerWindow.h"
#include "app/instances/Instances.h"
#include "app/launch/Game.h"
#include "app/multiplayer/Multiplayer.h"
#include "app/multiplayer/RoomApi.h"
#include "app/system/Notices.h"
#include "app/system/Platform.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ListView.h"
#include "ui/exui/widgets/ScrollPanel.h"
#include "ui/exui/windows/Dialogs.h"

#include <core/base/i18n.hpp>

#include <algorithm>
#include <memory>
#include <string>
#include <string_view>

namespace ForgottenMelody {
    namespace {
        using Multiplayer::Role;
        using Multiplayer::Stage;
        constexpr RECT PAGE_PADDING{15, 10, 3, 10};
        constexpr int GROUP_GAP = 15;
        constexpr int ROOM_LIMIT = 10;

        int parsePort(const std::wstring& raw) {
            const std::string text = trimmed(raw);
            if (text.empty() || text.size() > 5) return 0;
            int value = 0;
            for (char c : text) {
                if (c < '0' || c > '9') return 0;
                value = value * 10 + (c - '0');
            }
            return value >= 1 && value <= 65535 ? value : 0;
        }

        class ManualPortDialog : public exui::Form {
        public:
            enum : uint32_t { HINT = 1, PORT_LABEL, PORT_EDIT, SUBMIT, CANCEL };

            int chosenPort() const noexcept { return portResult; }

            bool create(HWND parent) {
                constexpr int width = 390;
                constexpr int height = 152;
                constexpr int pad = 15;
                if (!createDialog(*this, parent, I18n::trw("ui.multiplayer.manual_port"), width, height,
                                  exui::CaptionButtonMask::Title | exui::CaptionButtonMask::Close)) {
                    return false;
                }
                using exui::ControlKind;
                const exui::ControlSpec controls[] = {
                        {HINT, ControlKind::Label, {pad, 36, width - pad * 2, 30}},
                        {PORT_LABEL, ControlKind::Label, {pad, 72, 72, 26}},
                        {PORT_EDIT, ControlKind::Edit, {pad + 78, 72, width - pad * 2 - 78, 26}},
                        {SUBMIT, ControlKind::Button, {0, 0, 104, 30}},
                        {CANCEL, ControlKind::Button, {0, 0, 76, 30}},
                };
                AddControls(controls);
                auto& hint = Control<exui::Label>(HINT);
                hint.SetMultiline(true);
                hint.SetTextColor(0x96000000);
                auto& edit = Control<exui::EditBox>(PORT_EDIT);
                edit.SetInputMode(exui::EditInputMode::Digits);
                edit.OnTextChanged = [this](const std::wstring& text) {
                    FindControl(SUBMIT)->SetEnabled(parsePort(text) > 0);
                };
                FindControl(SUBMIT)->SetEnabled(false);
                SetDefaultAction(SUBMIT);
                SetEscapeCloses(true);
                applyLanguage();
                return true;
            }

            exui::Widget* editControl() { return FindControl(PORT_EDIT); }

        protected:
            void OnLanguageChanged() override {
                applyLanguage();
                InvalidateBackground();
            }

            void OnAction(uint32_t id) override {
                if (id == SUBMIT) {
                    const int port = parsePort(Text(PORT_EDIT));
                    if (port > 0) {
                        portResult = port;
                        CloseWindow();
                    }
                } else if (id == CANCEL) {
                    CloseWindow();
                }
            }

        private:
            int portResult = 0;

            void applyLanguage() {
                SetTitle(I18n::trw("ui.multiplayer.manual_port"));
                UpdateText(HINT, I18n::trw("ui.multiplayer.port_hint"));
                UpdateText(PORT_LABEL, I18n::trw("ui.settings.server.port"));
                Control<exui::EditBox>(PORT_EDIT).SetPlaceholder(I18n::trw("ui.multiplayer.port_placeholder"));
                UpdateText(SUBMIT, I18n::trw("ui.multiplayer.create_room"));
                UpdateText(CANCEL, I18n::trw("common.cancel"));
                constexpr int pad = 15;
                constexpr int btnH = 30;
                const int w = GetWidth();
                const int labelW = std::clamp(measureWidgetWidth(FindControl(PORT_LABEL)) + 10, 56, 120);
                FindControl(PORT_LABEL)->SetBounds(pad, 72, labelW, 26);
                FindControl(PORT_EDIT)->SetBounds(pad + labelW + 8, 72, std::max(100, w - pad * 2 - labelW - 8), 26);
                const int btnY = GetHeight() - pad - btnH;
                const int cancelW = measureButtonWidth(FindControl(CANCEL), 76);
                const int submitW = measureButtonWidth(FindControl(SUBMIT), 100);
                FindControl(CANCEL)->SetBounds(w - pad - cancelW, btnY, cancelW, btnH);
                FindControl(SUBMIT)->SetBounds(w - pad - cancelW - 8 - submitW, btnY, submitW, btnH);
            }
        };

        class MultiplayerWindow : public SectionedForm, public std::enable_shared_from_this<MultiplayerWindow> {
        public:
            ~MultiplayerWindow() override { CloseWindow(false); }

            enum : uint32_t {
                HOME = FIRST_CONTROL, ROOM, SERVICE, HOST_GROUP, HOST_NOTE, WORLDS, HOST, MANUAL_PORT, CANCEL_HOST,
                JOIN_GROUP, JOIN_NOTE, JOIN_LABEL, JOIN_CODE, JOIN_STATUS, JOIN,
                ROOM_GROUP, CODE_LABEL, CODE, COPY_CODE, STATE_LABEL, STATE, TARGET_LABEL, TARGET,
                ADDRESS_LABEL, ADDRESS, COPY_ADDRESS, GAME_LABEL, GAME, PLAY,
                ERROR_GROUP, ERROR_TEXT, COPY_ERROR, LEAVE, RETRY, BACK,
                MEMBERS_GROUP, MEMBERS, KICK, BAN,
            };

            bool create(HWND parent) {
                Frame frame;
                frame.width = 780;
                frame.height = 560;
                frame.bottom = 505;
                frame.listWidth = 0;
                frame.resizable = true;
                frame.minWidth = 620;
                frame.minHeight = 440;
                frame.captionMask = exui::CaptionButtonMask::Minimize | exui::CaptionButtonMask::Maximize |
                        exui::CaptionButtonMask::Close;
                frame.done = I18n::trw("common.close_action");
                if (!createFrame(parent, I18n::trw("system.features.multiplayer"), L"",
                        {{I18n::trw("system.features.multiplayer"), HOME},
                         {I18n::trw("ui.exui.multiplayer.room_section"), ROOM}}, frame)) return false;
                SetIndependent(true);
                using exui::ControlKind;
                static constexpr exui::BasicControl controls[] = {
                        {SERVICE, ControlKind::Label},
                        {HOST_GROUP, ControlKind::Group},
                        {HOST_NOTE, ControlKind::Label},
                        {WORLDS, ControlKind::List},
                        {HOST, ControlKind::Button},
                        {MANUAL_PORT, ControlKind::Button},
                        {CANCEL_HOST, ControlKind::Button},
                        {JOIN_GROUP, ControlKind::Group},
                        {JOIN_NOTE, ControlKind::Label},
                        {JOIN_LABEL, ControlKind::Label},
                        {JOIN_CODE, ControlKind::Edit},
                        {JOIN_STATUS, ControlKind::Label},
                        {JOIN, ControlKind::Button},
                        {ROOM_GROUP, ControlKind::Group},
                        {CODE_LABEL, ControlKind::Label},
                        {CODE, ControlKind::Edit},
                        {COPY_CODE, ControlKind::Button},
                        {STATE_LABEL, ControlKind::Label},
                        {STATE, ControlKind::Label},
                        {TARGET_LABEL, ControlKind::Label},
                        {TARGET, ControlKind::Label},
                        {ADDRESS_LABEL, ControlKind::Label},
                        {ADDRESS, ControlKind::Edit},
                        {COPY_ADDRESS, ControlKind::Button},
                        {GAME_LABEL, ControlKind::Label},
                        {GAME, ControlKind::Label},
                        {PLAY, ControlKind::Button},
                        {ERROR_GROUP, ControlKind::Group},
                        {ERROR_TEXT, ControlKind::Edit},
                        {COPY_ERROR, ControlKind::Button},
                        {LEAVE, ControlKind::Button},
                        {RETRY, ControlKind::Button},
                        {BACK, ControlKind::Button},
                        {MEMBERS_GROUP, ControlKind::Group},
                        {MEMBERS, ControlKind::List},
                        {KICK, ControlKind::Button},
                        {BAN, ControlKind::Button},
                };
                AddControls(controls);
                auto& homePanel = *FindControl(HOME);
                auto& roomPanel = *FindControl(ROOM);
                home = &homePanel.Add<exui::ScrollPanel>(0, 0, homePanel.GetWidth(), homePanel.GetHeight());
                room = &roomPanel.Add<exui::ScrollPanel>(0, 0, roomPanel.GetWidth(), roomPanel.GetHeight());
                MoveInto(home->GetContent(), {SERVICE, HOST_GROUP, HOST_NOTE, WORLDS, HOST, MANUAL_PORT, CANCEL_HOST,
                                             JOIN_GROUP, JOIN_NOTE, JOIN_LABEL, JOIN_CODE, JOIN_STATUS, JOIN});
                MoveInto(room->GetContent(), {ROOM_GROUP, CODE_LABEL, CODE, COPY_CODE, STATE_LABEL, STATE,
                                             TARGET_LABEL, TARGET, ADDRESS_LABEL, ADDRESS, COPY_ADDRESS,
                                             GAME_LABEL, GAME, PLAY, ERROR_GROUP, ERROR_TEXT, COPY_ERROR,
                                             MEMBERS_GROUP, MEMBERS, KICK, BAN});
                for (uint32_t id : {SERVICE, JOIN_STATUS, STATE, TARGET, GAME})
                    Control<exui::Label>(id).SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                Control<exui::EditBox>(JOIN_CODE).SetInputMode(exui::EditInputMode::Digits);
                for (uint32_t id : {CODE, ADDRESS, ERROR_TEXT}) Control<exui::EditBox>(id).SetReadOnly(true);
                Control<exui::EditBox>(ERROR_TEXT).SetMultiline(true);
                Control<exui::EditBox>(ERROR_TEXT).SetWordWrap(true);
                Control<exui::EditBox>(JOIN_CODE).OnTextChanged = [this](const std::wstring&) {
                    joinNotFound = false;
                    cancelLookup();
                    UpdateText(JOIN_STATUS, L"");
                    refresh();
                };
                auto& worlds = Control<exui::ListView>(WORLDS);
                worlds.InsertColumn(L"", 410);
                worlds.InsertColumn(L"", 150);
                worlds.InsertColumn(L"", 85);
                auto& members = Control<exui::ListView>(MEMBERS);
                members.SetRowHeight(24);
                members.SetHeaderHeight(26);
                members.InsertColumn(L"", 265);
                members.InsertColumn(L"", 110);
                members.InsertColumn(L"", 80);
                members.InsertColumn(L"", 190);
                applyLanguage();
                updateListColumns();
                tryAutoFillCode();
                OnDestroying = [this] { cancelLookup(); };
                startRefreshing();
                return true;
            }

        protected:
            void applyLanguage() {
                retranslateFrame(I18n::trw("system.features.multiplayer"), L"",
                        {{I18n::trw("system.features.multiplayer"), L""},
                         {I18n::trw("ui.exui.multiplayer.room_section"), L""}},
                        I18n::trw("common.close_action"));
                SetText(HOST_GROUP, I18n::trw("ui.multiplayer.create_room"));
                SetText(MANUAL_PORT, I18n::trw("ui.multiplayer.manual_port"));
                SetText(CANCEL_HOST, I18n::trw("common.cancel"));
                SetText(JOIN_GROUP, I18n::trw("ui.multiplayer.join_room"));
                SetText(JOIN_NOTE, I18n::trw("ui.multiplayer.join_hint"));
                SetText(JOIN_LABEL, I18n::trw("ui.multiplayer.room_code"));
                SetText(CODE_LABEL, I18n::trw("ui.multiplayer.room_code"));
                SetText(COPY_CODE, I18n::trw("ui.multiplayer.copy_code"));
                SetText(STATE_LABEL, I18n::trw("common.status"));
                SetText(TARGET_LABEL, I18n::trw("ui.exui.multiplayer.local_port"));
                SetText(ADDRESS_LABEL, I18n::trw("ui.multiplayer.server_address"));
                SetText(COPY_ADDRESS, I18n::trw("ui.multiplayer.copy_address"));
                SetText(GAME_LABEL, I18n::trw("ui.exui.multiplayer.current_instance"));
                SetText(PLAY, I18n::trw("ui.multiplayer.launch_and_join"));
                SetText(ERROR_GROUP, I18n::trw("ui.exui.multiplayer.connection_failed"));
                SetText(COPY_ERROR, I18n::trw("ui.multiplayer.copy_error"));
                SetText(RETRY, I18n::trw("common.retry"));
                SetText(BACK, I18n::trw("common.back"));
                SetText(MEMBERS_GROUP, I18n::trw("ui.exui.multiplayer.members_group"));
                SetText(KICK, I18n::trw("ui.multiplayer.kick_member"));
                SetText(BAN, I18n::trw("ui.multiplayer.ban_member"));
                FindControl(ADDRESS)->SetTooltipText(I18n::trw("ui.multiplayer.address_doc"));
                auto& worlds = Control<exui::ListView>(WORLDS);
                worlds.SetColumnTitle(0, I18n::trw("ui.settings.server.world"));
                worlds.SetColumnTitle(1, I18n::trw("common.version"));
                worlds.SetColumnTitle(2, I18n::trw("ui.settings.server.port"));
                auto& members = Control<exui::ListView>(MEMBERS);
                members.SetColumnTitle(0, I18n::trw("common.member"));
                members.SetColumnTitle(1, I18n::trw("ui.exui.multiplayer.col_role"));
                members.SetColumnTitle(2, I18n::trw("common.status"));
                members.SetColumnTitle(3, I18n::trw("ui.exui.multiplayer.col_address"));
            }

            void frameResized() override {
                if (home == nullptr || room == nullptr) return;
                auto* homePanel = FindControl(HOME);
                home->SetBounds(0, 0, homePanel->GetWidth(), homePanel->GetHeight());
                auto* roomPanel = FindControl(ROOM);
                room->SetBounds(0, 0, roomPanel->GetWidth(), roomPanel->GetHeight());
                updateListColumns();
                homeShape = -1;
                layoutHome(lastMultiple);
                layoutRoom();
                applyFooter();
            }

            void OnLanguageChanged() override {
                applyLanguage();
                shownWorlds.clear();
                shownMembers.clear();
                if (pendingCode.empty() && joinNotFound) {
                    UpdateText(JOIN_STATUS, I18n::trw("multiplayer.api.room_not_found"));
                }
                refresh();
                InvalidateBackground();
            }

            void refresh() override {
                bool available = Multiplayer::available();
                if (!available || (Multiplayer::state().role == Role::None && shownShape > 0)) waiting = false;
                if (available) {
                    Multiplayer::warmUp();
                    if (Multiplayer::state().role == Role::None || Multiplayer::state().stage == Stage::Failed)
                        Multiplayer::watchService();
                    if ((Multiplayer::state().role == Role::None && waiting) ||
                        Multiplayer::state().role == Role::Host) {
                        Multiplayer::watchWorlds();
                    }
                }
                if (Multiplayer::state().role == Role::None) {
                    refreshHome(available);
                }
                const auto& state = Multiplayer::state();
                if (state.role != Role::None) refreshRoom();
                bool inRoom = state.role != Role::None;
                bool failed = inRoom && state.stage == Stage::Failed;
                int shape = !inRoom ? 0 : state.role == Role::Host ? 1 : 2;
                if (failed) shape += 2;
                if (shape != shownShape) {
                    shownShape = shape;
                    showSection(inRoom ? 1 : 0);
                    layoutRoom();
                    applyFooter();
                }
                revealFocus(inRoom ? *room : *home);
            }

            void OnSelection(uint32_t id, int index) override {
                if (id == WORLDS || id == MEMBERS) refresh();
                else SectionedForm::OnSelection(id, index);
            }

            void OnAction(uint32_t id) override {
                // A modeless window may be closed and reopened while a modal dialog is open.
                auto lifetime = weak_from_this().lock();
                if (id < FIRST_CONTROL) { SectionedForm::OnAction(id); return; }
                const auto& state = Multiplayer::state();
                switch (id) {
                    case HOST:
                        if (state.role == Role::None && Multiplayer::available() && Multiplayer::canHost() && pendingCode.empty()) {
                            if (!waiting) {
                                waiting = true;
                                firstScan = Multiplayer::worldsSerial();
                                Control<exui::ListView>(WORLDS).SetSelectedRow(-1);
                            } else {
                                startHosting(selectedWorld(), 0);
                            }
                        }
                        break;
                    case MANUAL_PORT:
                        if (state.role == Role::None && Multiplayer::available() && Multiplayer::canHost() && pendingCode.empty()) {
                            ManualPortDialog dialog;
                            if (dialog.create(GetHwnd())) {
                                runModal(dialog, dialog.editControl());
                                if (const int port = dialog.chosenPort(); port > 0 && GetHwnd() &&
                                    Multiplayer::state().role == Role::None && Multiplayer::available() &&
                                    Multiplayer::canHost()) {
                                    startHosting(0, port);
                                }
                            }
                        }
                        break;
                    case CANCEL_HOST: waiting = false; break;
                    case JOIN:
                        if (state.role == Role::None && Multiplayer::available() && !waiting) {
                            std::string code = trimmed(Text(JOIN_CODE));
                            if (RoomApi::validCode(code) && pendingCode.empty()) {
                                joinNotFound = false;
                                pendingCode = code;
                                Multiplayer::check(code);
                            }
                        }
                        break;
                    case COPY_CODE:
                        if (!state.code.empty() && Platform::setClipboardText(state.code)) {
                            Notices::add(Notices::Kind::Info, std::string(I18n::tr("ui.multiplayer.code_copied")), 2500);
                        }
                        break;
                    case COPY_ADDRESS:
                        if (!state.address.empty() && Platform::setClipboardText(state.address)) {
                            Notices::add(Notices::Kind::Info, std::string(I18n::tr("ui.multiplayer.address_copied")), 2500);
                        }
                        break;
                    case COPY_ERROR: {
                        std::string error = state.error;
                        if (!state.detail.empty()) {
                            if (!error.empty()) error += "\n";
                            error += state.detail;
                        }
                        if (!error.empty() && Platform::setClipboardText(error)) {
                            Notices::add(Notices::Kind::Info, std::string(I18n::tr("ui.multiplayer.error_copied")), 2500);
                        }
                        break;
                    }
                    case PLAY:
                        if (state.role == Role::Guest && state.stage == Stage::Ready && !state.address.empty()) {
                            const auto* entry = Instances::find(Instances::selected());
                            if (entry) {
                                Game::launch(entry->key, false, {}, state.address);
                            }
                        }
                        break;
                    case LEAVE: if (state.stage != Stage::Closing) Multiplayer::leave(); break;
                    case RETRY: if (retryable()) Multiplayer::retry(); break;
                    case BACK: if (Multiplayer::canRetry()) Multiplayer::dismiss(); break;
                    case KICK: manageMember(false); break;
                    case BAN: manageMember(true); break;
                }
                if (GetHwnd()) refresh();
            }

            LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp) override {
                auto lifetime = weak_from_this().lock();
                if (msg == WM_ACTIVATE && LOWORD(wp) != WA_INACTIVE) {
                    tryAutoFillCode();
                }
                if (msg == WM_KEYDOWN && wp == VK_ESCAPE) { CloseWindow(); return 0; }
                if (msg == WM_KEYDOWN && wp == VK_RETURN && Multiplayer::state().role == Role::None) {
                    auto* focus = GetFocusedWidget();
                    if (focus == FindControl(JOIN_CODE)) { Click(JOIN); return 0; }
                    if (focus == FindControl(WORLDS)) { Click(HOST); return 0; }
                }
                return SectionedForm::HandleMessage(msg, wp, lp);
            }

        private:
            exui::ScrollPanel *home = nullptr, *room = nullptr;
            int shownShape = -1, homeShape = -1, firstScan = 0;
            bool waiting = false;
            bool lastMultiple = false;
            bool joinNotFound = false;
            Rows shownWorlds;
            std::vector<std::string> worldKeys;
            std::string pendingCode;
            std::string lastAutoPastedCode;
            Rows shownMembers;
            std::vector<std::string> memberKeys;
            bool managing = false;

            void applyFooter() {
                const auto& state = Multiplayer::state();
                const bool inRoom = state.role != Role::None;
                const bool failed = inRoom && state.stage == Stage::Failed;
                FindControl(LEAVE)->SetVisible(inRoom && !failed);
                FindControl(RETRY)->SetVisible(failed);
                FindControl(BACK)->SetVisible(failed);
                std::vector<exui::Layout> footer{exui::Layout::Row({})};
                if (failed) {
                    footer.push_back(cell(BACK, 80));
                    footer.push_back(cell(RETRY, 80));
                } else if (inRoom) {
                    footer.push_back(cell(LEAVE, 108));
                }
                setFooterActions(std::move(footer));
            }

            void cancelLookup() {
                if (pendingCode.empty()) return;
                pendingCode.clear();
                Multiplayer::forgetLookup();
            }

            void tryAutoFillCode() {
                if (Multiplayer::state().role != Role::None || waiting || !pendingCode.empty()) return;
                if (!trimmed(Text(JOIN_CODE)).empty()) return;
                const std::string clip = trimmed(readClipboardText(GetHwnd()));
                if (!RoomApi::validCode(clip) || clip == lastAutoPastedCode) return;
                lastAutoPastedCode = clip;
                Control<exui::EditBox>(JOIN_CODE).SetText(Platform::widen(clip), true);
            }

            void startHosting(int picked, int typed) {
                if ((picked <= 0 && typed <= 0) || Multiplayer::state().role != Role::None ||
                    !Multiplayer::available() || !Multiplayer::canHost()) return;
                waiting = false;
                Multiplayer::pick(picked);
                Multiplayer::type(typed);
                Multiplayer::host();
            }

            int selectedWorld() const {
                if (!waiting || Multiplayer::worldsSerial() == firstScan) return 0;
                std::string key = selectedKey(Control<exui::ListView>(WORLDS), worldKeys);
                for (const auto& world : Multiplayer::worlds())
                    if (key == std::to_string(world.port)) return world.port;
                return 0;
            }

            void updateListColumns() {
                if (home == nullptr || room == nullptr) return;
                const int innerW = std::max(
                        460, home->GetWidth() - static_cast<int>(PAGE_PADDING.left + PAGE_PADDING.right) - 64);
                auto& worlds = Control<exui::ListView>(WORLDS);
                const int wPort = 85;
                const int wVer = std::clamp(innerW / 5, 110, 180);
                worlds.SetColumnWidth(0, std::max(180, innerW - wVer - wPort));
                worlds.SetColumnWidth(1, wVer);
                worlds.SetColumnWidth(2, wPort);

                auto& members = Control<exui::ListView>(MEMBERS);
                const int mStatus = 80;
                const int mRole = std::clamp(innerW / 6, 95, 140);
                const int mAddr = std::clamp(innerW / 3, 160, 240);
                members.SetColumnWidth(0, std::max(150, innerW - mRole - mStatus - mAddr));
                members.SetColumnWidth(1, mRole);
                members.SetColumnWidth(2, mStatus);
                members.SetColumnWidth(3, mAddr);
            }

            void layoutHome(bool multiple) {
                lastMultiple = multiple;
                int shape = !waiting ? 0 : multiple ? 2 : 1;
                if (shape == homeShape) return;
                homeShape = shape;
                FindControl(HOST_NOTE)->SetVisible(waiting);
                FindControl(WORLDS)->SetVisible(waiting && multiple);
                FindControl(HOST)->SetVisible(!waiting || multiple);
                FindControl(MANUAL_PORT)->SetVisible(true);
                FindControl(CANCEL_HOST)->SetVisible(waiting);
                for (uint32_t id : {JOIN_GROUP, JOIN_NOTE, JOIN_LABEL, JOIN_CODE, JOIN_STATUS, JOIN})
                    FindControl(id)->SetVisible(!waiting);
                using exui::Layout;
                std::vector<Layout> host;
                if (waiting) host.push_back(cell(HOST_NOTE, 24));
                if (multiple) host.push_back(cell(WORLDS, 140));
                std::vector<Layout> actions{Layout::Row({})};
                actions.push_back(cell(MANUAL_PORT, 124));
                if (!waiting || multiple) actions.push_back(cell(HOST, 132));
                if (waiting) actions.push_back(cell(CANCEL_HOST, 80));
                host.push_back(Layout::Row(std::move(actions), 10, 30));
                std::vector<Layout> groups{cell(SERVICE, 24), group(HOST_GROUP, std::move(host))};
                if (!waiting) groups.push_back(group(JOIN_GROUP, {cell(JOIN_NOTE, 24),
                        row(JOIN_LABEL, {cell(JOIN_CODE, 130), cell(JOIN_STATUS), cell(JOIN, 108)}, 30, 116)}));
                home->SetContentLayout(Layout::Column(std::move(groups), GROUP_GAP), PAGE_PADDING);
            }

            void refreshHome(bool available) {
                const auto& service = Multiplayer::service();
                std::wstring status = !available ? I18n::trw("multiplayer.zt.unavailable")
                        : !service.known ? I18n::trw("ui.multiplayer.service.checking")
                        : !service.reachable ? I18n::trw("ui.multiplayer.service.unreachable")
                        : service.maintenance ? (service.message.empty()
                                ? I18n::trw("ui.multiplayer.service.maintenance")
                                : Platform::widen(service.message))
                        : I18n::trwf("ui.multiplayer.service.availability", service.available, service.total);
                UpdateText(SERVICE, status);
                FindControl(SERVICE)->SetTooltipText(status);
                Rows rows;
                std::vector<std::string> keys;
                bool fresh = waiting && Multiplayer::worldsSerial() != firstScan;
                if (available && fresh) {
                    if (Multiplayer::worlds().size() == 1 && Multiplayer::canHost()) {
                        startHosting(Multiplayer::worlds().front().port, 0);
                        return;
                    }
                    for (const auto& world : Multiplayer::worlds()) {
                        rows.push_back({world.name.empty() ? I18n::trw("ui.multiplayer.lan_world_fallback")
                                                           : Platform::widen(world.name),
                                        Platform::widen(world.version), std::to_wstring(world.port)});
                        keys.push_back(std::to_string(world.port));
                    }
                }
                bool multiple = keys.size() > 1;
                auto& worlds = Control<exui::ListView>(WORLDS);
                fill(worlds, shownWorlds, worldKeys, std::move(rows), std::move(keys));
                FindControl(JOIN_CODE)->SetEnabled(available && !waiting);
                FindControl(WORLDS)->SetEnabled(available);
                const bool canStartHost = available && Multiplayer::canHost() && pendingCode.empty();
                FindControl(HOST)->SetEnabled(canStartHost && (!waiting || selectedWorld() > 0));
                FindControl(MANUAL_PORT)->SetEnabled(canStartHost);
                UpdateText(HOST, I18n::trw(waiting ? I18n::key("ui.exui.multiplayer.share_selected")
                                                   : I18n::key("ui.multiplayer.create_room")));
                UpdateText(HOST_NOTE, I18n::trw(multiple ? I18n::key("ui.multiplayer.multiple_worlds")
                                                         : I18n::key("ui.multiplayer.wait_hint")));
                if (!pendingCode.empty()) {
                    const auto& lookup = Multiplayer::lookup();
                    if (lookup.code == pendingCode && lookup.done) {
                        std::string code = pendingCode;
                        bool exists = lookup.exists && lookup.error.empty();
                        bool emptyError = lookup.error.empty();
                        std::wstring problem = emptyError ? I18n::trw("multiplayer.api.room_not_found")
                                                          : Platform::widen(lookup.error);
                        cancelLookup();
                        if (exists && code == trimmed(Text(JOIN_CODE))) {
                            joinNotFound = false;
                            Multiplayer::join(code);
                        } else {
                            joinNotFound = emptyError;
                            UpdateText(JOIN_STATUS, problem);
                        }
                    } else UpdateText(JOIN_STATUS, I18n::trw("multiplayer.stage.finding"));
                }
                FindControl(JOIN_STATUS)->SetTooltipText(Text(JOIN_STATUS));
                FindControl(JOIN)->SetEnabled(available && !waiting && pendingCode.empty() && RoomApi::validCode(trimmed(Text(JOIN_CODE))));
                UpdateText(JOIN, I18n::trw(pendingCode.empty() ? I18n::key("ui.multiplayer.join_room")
                                                               : I18n::key("common.searching")));
                layoutHome(multiple);
            }

            void layoutRoom() {
                if (room == nullptr) return;
                using exui::Layout;
                bool host = Multiplayer::state().role == Role::Host;
                bool failed = Multiplayer::state().stage == Stage::Failed;
                for (uint32_t id : {TARGET_LABEL, TARGET}) FindControl(id)->SetVisible(host);
                for (uint32_t id : {ADDRESS_LABEL, ADDRESS, COPY_ADDRESS, GAME_LABEL, GAME, PLAY}) FindControl(id)->SetVisible(!host);
                FindControl(ERROR_GROUP)->SetVisible(failed);
                FindControl(ERROR_TEXT)->SetVisible(failed);
                FindControl(COPY_ERROR)->SetVisible(failed);
                for (uint32_t id : {MEMBERS_GROUP, MEMBERS}) FindControl(id)->SetVisible(!failed);
                for (uint32_t id : {KICK, BAN}) FindControl(id)->SetVisible(host && !failed);
                std::vector<Layout> rows{
                        row(CODE_LABEL, {cell(CODE), cell(COPY_CODE, 124)}, 30, 116),
                        row(STATE_LABEL, {cell(STATE)}, 30, 116),
                };
                if (host) rows.push_back(row(TARGET_LABEL, {cell(TARGET)}, 30, 116));
                else {
                    rows.push_back(row(ADDRESS_LABEL, {cell(ADDRESS), cell(COPY_ADDRESS, 124)}, 30, 116));
                    rows.push_back(row(GAME_LABEL, {cell(GAME), cell(PLAY, 124)}, 30, 116));
                }
                std::vector<Layout> groups{group(ROOM_GROUP, std::move(rows))};
                if (failed) {
                    groups.push_back(group(ERROR_GROUP, {
                            cell(ERROR_TEXT, 110),
                            Layout::Row({Layout::Row({}), cell(COPY_ERROR, 124)}, 10, 30),
                    }));
                } else {
                    std::vector<Layout> members{cell(MEMBERS)};
                    if (host) members.push_back(Layout::Row({Layout::Row({}), cell(KICK, 124), cell(BAN, 80)}, 10, 30));
                    int roomHeight = room->GetHeight() - PAGE_PADDING.top - PAGE_PADDING.bottom;
                    int listHeight = roomHeight - groups.front().Measure().Height - GROUP_GAP -
                            group(MEMBERS_GROUP, members).Measure().Height;
                    members.front() = cell(MEMBERS, std::max(150, listHeight));
                    groups.push_back(group(MEMBERS_GROUP, std::move(members)));
                }
                room->SetContentLayout(Layout::Column(std::move(groups), GROUP_GAP), PAGE_PADDING);
            }

            bool retryable() const {
                return Multiplayer::canRetry() && (Multiplayer::state().role != Role::Host || Multiplayer::canHost());
            }

            void refreshRoom() {
                const auto& state = Multiplayer::state();
                UpdateText(ROOM_GROUP, I18n::trw(state.role == Role::Host ? I18n::key("ui.multiplayer.your_room")
                                                                          : I18n::key("ui.multiplayer.joined_room")));
                UpdateText(CODE, Platform::widen(state.code));
                FindControl(COPY_CODE)->SetEnabled(!state.code.empty());
                std::string stage = Multiplayer::stageText();
                std::wstring status;
                if (state.role == Role::Host && state.stage == Stage::Ready && state.published) {
                    if (state.links > 0) {
                        status = I18n::trwf(state.links == 1 ? I18n::key("ui.multiplayer.status_host_links_one")
                                                             : I18n::key("ui.multiplayer.status_host_links"),
                                            stage, state.links);
                    } else {
                        status = I18n::trwf("ui.multiplayer.status_host_waiting", stage);
                    }
                } else {
                    status = Platform::widen(stage);
                }
                UpdateText(STATE, status);
                FindControl(STATE)->SetTooltipText(status);
                UpdateText(TARGET, state.target > 0 ? std::to_wstring(state.target) : I18n::trw("ui.multiplayer.waiting_world"));
                UpdateText(ADDRESS, Platform::widen(state.address));
                FindControl(COPY_ADDRESS)->SetEnabled(!state.address.empty());
                const auto* entry = Instances::find(Instances::selected());
                UpdateText(GAME, entry ? Platform::widen(entry->info.id) : I18n::trw("ui.exui.multiplayer.select_instance_hint"));
                FindControl(GAME)->SetTooltipText(Text(GAME));
                FindControl(PLAY)->SetEnabled(state.role == Role::Guest && state.stage == Stage::Ready &&
                        !state.address.empty() && entry != nullptr);
                UpdateText(ERROR_TEXT, Platform::widen(state.error + (state.detail.empty() ? "" : "\r\n\r\n" + state.detail)));
                FindControl(COPY_ERROR)->SetEnabled(!state.error.empty() || !state.detail.empty());
                FindControl(RETRY)->SetEnabled(retryable());
                FindControl(BACK)->SetEnabled(Multiplayer::canRetry());
                bool host = state.role == Role::Host, closing = state.stage == Stage::Closing;
                UpdateText(LEAVE, I18n::trw(closing
                        ? (host ? I18n::key("ui.multiplayer.closing") : I18n::key("ui.multiplayer.leaving"))
                        : (host ? I18n::key("ui.multiplayer.close_room") : I18n::key("ui.multiplayer.leave_room"))));
                FindControl(LEAVE)->SetEnabled(!closing);
                refreshMembers();
            }

            void refreshMembers() {
                const auto& state = Multiplayer::state();
                Rows rows;
                std::vector<std::string> keys;
                for (const auto& member : state.members) {
                    std::string_view baseRole = I18n::tr(member.host ? I18n::key("ui.multiplayer.tag_host")
                                                                     : I18n::key("common.member"));
                    std::wstring role = member.self ? I18n::trwf("ui.exui.multiplayer.role_self", baseRole)
                                                    : I18n::utf8_to_wide(baseRole);
                    rows.push_back({member.name.empty() ? I18n::trwf("multiplayer.device_label", member.device)
                                                        : Platform::widen(member.name),
                                    std::move(role),
                                    I18n::trw(member.online ? I18n::key("ui.exui.multiplayer.status_online")
                                                            : I18n::key("accounts.kind.offline")),
                                    Platform::widen(member.address)});
                    keys.push_back(member.device);
                }
                if (rows.empty()) { rows.push_back({I18n::trw("ui.multiplayer.no_members"), L"", L"", L""}); keys.emplace_back(); }
                fill(Control<exui::ListView>(MEMBERS), shownMembers, memberKeys, std::move(rows), std::move(keys));
                UpdateText(MEMBERS_GROUP, I18n::trwf("ui.multiplayer.members_caption", state.members.size(), ROOM_LIMIT));
                bool enabled = manageable(selectedKey(Control<exui::ListView>(MEMBERS), memberKeys)) && !managing;
                FindControl(KICK)->SetEnabled(enabled);
                FindControl(BAN)->SetEnabled(enabled);
            }

            bool manageable(const std::string& device) const {
                const auto& state = Multiplayer::state();
                return state.role == Role::Host && state.stage == Stage::Ready && !device.empty() &&
                        std::any_of(state.members.begin(), state.members.end(), [&](const auto& member) {
                            return member.device == device && !member.self && !member.host;
                        });
            }

            void manageMember(bool ban) {
                std::string device = selectedKey(Control<exui::ListView>(MEMBERS), memberKeys);
                if (managing || !manageable(device)) return;
                std::string code = Multiplayer::state().code;
                if (ban) {
                    auto member = std::find_if(Multiplayer::state().members.begin(), Multiplayer::state().members.end(),
                                              [&](const auto& value) { return value.device == device; });
                    std::string name = member->name.empty() ? member->device : member->name;
                    managing = true;
                    refreshMembers();
                    int answer = message(GetHwnd(), I18n::trwf("ui.exui.multiplayer.ban_confirm", name),
                                         I18n::trw("ui.exui.multiplayer.ban_title"), exui::MsgBoxButtons::OkCancel,
                                         {I18n::trw("common.cancel"), I18n::trw("ui.multiplayer.ban_member")});
                    managing = false;
                    if (answer != 0) return;
                }
                if (GetHwnd() && Multiplayer::state().code == code && manageable(device)) Multiplayer::kick(device, ban);
            }
        };

        std::shared_ptr<MultiplayerWindow> multiplayerWindow;
    }

    void showMultiplayer(HWND parent) {
        if (multiplayerWindow && multiplayerWindow->IsClosing()) {
            multiplayerWindow->CloseWindow(false);
            multiplayerWindow.reset();
        }
        if (!multiplayerWindow || !IsWindow(multiplayerWindow->GetHwnd())) {
            multiplayerWindow = std::make_shared<MultiplayerWindow>();
            if (!multiplayerWindow->create(parent)) { multiplayerWindow.reset(); return; }
        }
        multiplayerWindow->ShowWindowWithAnimation();
        SetForegroundWindow(multiplayerWindow->GetHwnd());
    }

    void closeMultiplayer() {
        auto closing = std::move(multiplayerWindow);
        if (closing) closing->CloseWindow(false);
    }
}
