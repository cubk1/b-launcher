#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/InstancesWindow.h"
#include "app/instances/Installer.h"
#include "app/instances/Instances.h"
#include "app/launch/Game.h"
#include "app/system/Platform.h"
#include "ui/exui/Resources.h"
#include "ui/exui/widgets/Button.h"
#include "ui/exui/widgets/ComboBox.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ListView.h"
#include "ui/exui/widgets/Menu.h"
#include "ui/exui/widgets/TabBar.h"
#include "ui/exui/windows/DeleteConfirm.h"
#include "ui/exui/windows/Dialogs.h"
#include "ui/exui/windows/DownloadsWindow.h"
#include "ui/exui/windows/InstanceWorkbenchPanels.h"

#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>

#include <shellapi.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ForgottenMelody {

    namespace {
        namespace blb = b_launcher_base;
        using exui::ControlKind;

        constexpr Gdiplus::ARGB MUTED = 0x96000000;
        constexpr int TAB_COUNT = 7;

        int measureButtonWidth(const exui::Widget* widget, int minW) {
            if (!widget) return minW;
            return std::max(minW, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*widget)) + 20);
        }

        int measureCaptionWidth(const exui::Widget* sample, const std::wstring& text) {
            if (!sample || text.empty()) return 0;
            exui::Label probe(0, 0, 0, 0, text);
            probe.SetFont(sample->GetFontFamily(), sample->GetFontSize(), sample->GetFontStyle());
            return (int) std::ceil(exui::widget_detail::UnboundedTextWidth(probe)) + 20;
        }

        // Modal dialog for managing game folders: add, remove, reorder, hide/show, create .minecraft, open.
        class FolderManagerDialog : public LiveForm {
        public:
            enum : uint32_t {
                LIST = 1,
                ADD,
                REMOVE,
                MOVE_UP,
                MOVE_DOWN,
                TOGGLE_HIDE,
                CREATE_MC,
                OPEN,
                CLOSE
            };

            bool create(HWND parent, std::string& chosenDir) {
                targetDir = &chosenDir;
                if (!createDialog(*this, parent, I18n::trw("ui.exui.workbench.folders.title"), 640, 400,
                                  exui::CaptionButtonMask::Title | exui::CaptionButtonMask::Close)) {
                    return false;
                }
                SetResizable(true, 560, 340);
                const exui::ControlSpec controls[] = {
                        {LIST, ControlKind::List, {}},
                        {ADD, ControlKind::Button, {}},
                        {REMOVE, ControlKind::Button, {}},
                        {MOVE_UP, ControlKind::Button, {}},
                        {MOVE_DOWN, ControlKind::Button, {}},
                        {TOGGLE_HIDE, ControlKind::Button, {}},
                        {CREATE_MC, ControlKind::Button, {}},
                        {OPEN, ControlKind::Button, {}},
                        {CLOSE, ControlKind::Button, {}},
                };
                AddControls(controls);
                auto& list = Control<exui::ListView>(LIST);
                list.InsertColumn(L"", 140);
                list.InsertColumn(L"", 280);
                list.InsertColumn(L"", 70);
                list.InsertColumn(L"", 90);
                list.OnDoubleClick = [this](int) {
                    std::string key = selectedKey();
                    if (!key.empty() && targetDir) {
                        *targetDir = key;
                        CloseWindow();
                    }
                };
                ready = true;
                applyLanguage();
                relayout();
                startRefreshing();
                return true;
            }

        protected:
            void OnLanguageChanged() override {
                applyLanguage();
                shown.clear();
                refresh();
                InvalidateBackground();
            }

            void OnResized() override {
                LiveForm::OnResized();
                if (ready) relayout();
            }

            LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp) override {
                return LiveForm::HandleMessage(msg, wp, lp);
            }

            void refresh() override {
                const auto& sources = Instances::sources();
                Rows rows;
                std::vector<std::string> keys;
                for (const auto& source : sources) {
                    int count = 0;
                    for (const auto& entry : Instances::list()) {
                        if (entry.source == source.key) ++count;
                    }
                    std::wstring status;
                    if (!source.exists) {
                        status = I18n::trw("ui.shell.sidebar.minecraft_not_found");
                    } else if (source.hidden) {
                        status = I18n::trw("ui.exui.workbench.folders.hidden");
                    }
                    rows.push_back({Platform::widen(source.label), Platform::widen(Platform::display(source.root)),
                                    Instances::loading() || !source.exists ? L"" : std::to_wstring(count), status});
                    keys.push_back(source.key);
                }
                auto& list = Control<exui::ListView>(LIST);
                fill(list, shown, shownKeys, std::move(rows), std::move(keys));

                const int row = list.GetSelectedRow();
                const std::string key = selectedKey();
                const Instances::Source* src = Instances::source(key);
                bool playing = false;
                if (src != nullptr) {
                    for (const Game::Session& session : Game::sessions()) {
                        const Instances::Entry* played = Instances::find(session.instance);
                        if (played && played->source == src->key) {
                            playing = true;
                            break;
                        }
                    }
                }
                FindControl(REMOVE)->SetEnabled(src != nullptr && src->custom && Instances::activity().empty() &&
                                                !playing);
                FindControl(MOVE_UP)->SetEnabled(src != nullptr && row > 0);
                FindControl(MOVE_DOWN)->SetEnabled(src != nullptr && row >= 0 && row + 1 < (int) sources.size());
                FindControl(TOGGLE_HIDE)->SetEnabled(src != nullptr);
                UpdateText(TOGGLE_HIDE, I18n::trw(src && src->hidden ? I18n::key("ui.exui.workbench.folders.show")
                                                                     : I18n::key("ui.shell.sidebar.hide_in_sidebar")));
                FindControl(CREATE_MC)->SetEnabled(src != nullptr && !src->exists && src->key == "local" &&
                                                   !Instances::loading());
                FindControl(OPEN)->SetEnabled(src != nullptr && src->exists);
            }

            void OnSelection(uint32_t, int) override { refresh(); }

            void OnAction(uint32_t id) override {
                const std::string key = selectedKey();
                const Instances::Source* src = Instances::source(key);
                switch (id) {
                    case ADD: {
                        if (auto picked = Platform::pickFolder(Platform::exeDirectory())) {
                            if (std::string problem = Instances::addFolder(*picked); !problem.empty()) {
                                message(GetHwnd(), Platform::widen(problem), I18n::trw("ui.exui.instances.add_folder"));
                            } else if (!Instances::sources().empty() && targetDir) {
                                *targetDir = Instances::sources().back().key;
                            }
                        }
                        break;
                    }
                    case REMOVE:
                        if (src && src->custom) {
                            std::string removeKey = src->key;
                            if (message(GetHwnd(), I18n::trwf("ui.exui.instances.remove_folder_confirm", src->label),
                                        I18n::trw("ui.exui.workbench.folders.title"), exui::MsgBoxButtons::OkCancel,
                                        {I18n::trw("common.cancel"), I18n::trw("common.remove")}) == 0) {
                                Instances::removeFolder(removeKey);
                            }
                        }
                        break;
                    case MOVE_UP:
                        if (src) Instances::moveSource(src->key, -1);
                        break;
                    case MOVE_DOWN:
                        if (src) Instances::moveSource(src->key, 1);
                        break;
                    case TOGGLE_HIDE:
                        if (src) Instances::setHidden(src->key, !src->hidden);
                        break;
                    case CREATE_MC:
                        if (src && !src->exists && src->key == "local") Instances::createFolder(src->key);
                        break;
                    case OPEN:
                        if (src && src->exists) Platform::open(src->root);
                        break;
                    case CLOSE: CloseWindow(); return;
                }
                refresh();
            }

        private:
            std::string* targetDir = nullptr;
            bool ready = false;
            Rows shown;
            std::vector<std::string> shownKeys;

            std::string selectedKey() const { return LiveForm::selectedKey(Control<exui::ListView>(LIST), shownKeys); }

            void applyLanguage() {
                SetTitle(I18n::trw("ui.exui.workbench.folders.title"));
                UpdateText(ADD, I18n::trw("ui.exui.instances.add_folder"));
                UpdateText(REMOVE, I18n::trw("ui.exui.instances.remove_folder"));
                UpdateText(MOVE_UP, I18n::trw("ui.shell.sidebar.move_up"));
                UpdateText(MOVE_DOWN, I18n::trw("ui.shell.sidebar.move_down"));
                UpdateText(TOGGLE_HIDE, I18n::trw("ui.shell.sidebar.hide_in_sidebar"));
                UpdateText(CREATE_MC, I18n::trw("ui.shell.sidebar.create_minecraft"));
                UpdateText(OPEN, I18n::trw("common.open_folder"));
                UpdateText(CLOSE, I18n::trw("common.close_action"));
                auto& list = Control<exui::ListView>(LIST);
                list.SetColumnTitle(0, I18n::trw("common.name"));
                list.SetColumnTitle(1, I18n::trw("ui.exui.workbench.folders.col_path"));
                list.SetColumnTitle(2, I18n::trw("ui.shell.compact.instances"));
                list.SetColumnTitle(3, I18n::trw("common.status"));
                if (ready) relayout();
            }

            void relayout() {
                const int w = GetWidth(), h = GetHeight();
                const int margin = 16;
                const int top = 34;
                const int btnH = 28;
                const int rowGap = 8;
                const int bottomArea = btnH * 2 + rowGap + 14;
                const int listH = std::max(100, h - top - bottomArea - 10);
                auto& list = Control<exui::ListView>(LIST);
                list.SetBounds(margin, top, w - margin * 2, listH);
                int avail = std::max(200, w - margin * 2 - 20);
                int nameW = std::min(140, avail * 24 / 100);
                int countW = 58;
                int statusW = 92;
                int pathW = std::max(120, avail - nameW - countW - statusW);
                list.SetColumnWidth(0, nameW);
                list.SetColumnWidth(1, pathW);
                list.SetColumnWidth(2, countW);
                list.SetColumnWidth(3, statusW);

                const int y1 = top + listH + 10;
                const int y2 = y1 + btnH + rowGap;
                using exui::Layout;
                Layout::Row({{*FindControl(ADD), measureButtonWidth(FindControl(ADD), 82)},
                             {*FindControl(REMOVE), measureButtonWidth(FindControl(REMOVE), 82)},
                             {*FindControl(MOVE_UP), measureButtonWidth(FindControl(MOVE_UP), 58)},
                             {*FindControl(MOVE_DOWN), measureButtonWidth(FindControl(MOVE_DOWN), 58)},
                             {*FindControl(TOGGLE_HIDE), measureButtonWidth(FindControl(TOGGLE_HIDE), 88)},
                             Layout::Row({})},
                            6)
                        .Apply({margin, y1, w - margin * 2, btnH});
                Layout::Row({{*FindControl(CREATE_MC), measureButtonWidth(FindControl(CREATE_MC), 116)},
                             {*FindControl(OPEN), measureButtonWidth(FindControl(OPEN), 86)},
                             Layout::Row({}),
                             {*FindControl(CLOSE), measureButtonWidth(FindControl(CLOSE), 74)}},
                            6)
                        .Apply({margin, y2, w - margin * 2, btnH});
            }
        };

        class InstanceWorkbenchWindow : public LiveForm {
        public:
            enum : uint32_t {
                BANNER = 1,
                FOLDER_COMBO,
                MANAGE_FOLDERS,
                SEARCH_BOX,
                INSTANCE_LIST,
                CREATE_MC,
                NEW_INSTANCE,
                RENAME_BTN,
                DELETE_BTN,
                INST_NAME,
                INST_SUMMARY,
                LAUNCH_BTN,
                TEST_BTN,
                OPEN_DIR_BTN,
                SET_CURRENT_BTN,
                TAB_BAR,
                EMPTY_HINT,
                CLOSE_BTN,
            };

            enum ContextCmd : int {
                CMD_LAUNCH = 1,
                CMD_TEST,
                CMD_CURRENT,
                CMD_OPEN_GAME_DIR,
                CMD_OPEN_VER_DIR,
                CMD_MOVE_UP,
                CMD_MOVE_DOWN,
                CMD_MOVE_TOP,
                CMD_RENAME,
                CMD_COPY,
                CMD_DELETE,
            };

            InstanceWorkbenchWindow(std::string initKey, InstanceTab initTab)
                : pendingSelectKey(std::move(initKey)),
                  activeTabIndex(std::clamp((int) initTab, 0, TAB_COUNT - 1)) {}

            bool create(HWND parent) {
                const exui::Skin skin = exui::Skin::DialogBackground;
                if (!CreateHostWindow(parent, I18n::trw("ui.exui.instances.title"), 1080, 680, exui::SkinBytes(skin),
                                      skinBaseColor(skin), 7,
                                      exui::CaptionButtonMask::Minimize | exui::CaptionButtonMask::Maximize |
                                              exui::CaptionButtonMask::Close,
                                      false)) {
                    return false;
                }
                SetWindowAnimationTypes(exui::WindowAnimationKind::RevealLeft, exui::WindowAnimationKind::ZoomFade,
                                        false);
                SetControlAnimationsEnabled(false);
                SetResizable(true, 900, 560);
                SetEscapeCloses(true);

                // Top banner (DisplayFontFamily Bold white with auto glow, matching SectionedForm)
                auto banner = std::make_shared<exui::Label>(22, 10, 700, 44, std::wstring(), 0xFEFFFFFF);
                banner->SetFont(exui::DisplayFontFamily(), 22, Gdiplus::FontStyleBold);
                banner->SetAutoGlowColor();
                banner->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                AddControl(BANNER, banner);

                // Left pane controls
                const exui::ControlSpec leftSpecs[] = {
                        {FOLDER_COMBO, ControlKind::Combo, {}},
                        {MANAGE_FOLDERS, ControlKind::Button, {}},
                        {SEARCH_BOX, ControlKind::Edit, {}},
                        {INSTANCE_LIST, ControlKind::List, {}},
                        {.id = CREATE_MC, .kind = ControlKind::Button, .bounds = {}, .visible = false},
                        {NEW_INSTANCE, ControlKind::Button, {}},
                        {RENAME_BTN, ControlKind::Button, {}},
                        {DELETE_BTN, ControlKind::Button, {}},
                };
                AddControls(leftSpecs);

                auto& search = Control<exui::EditBox>(SEARCH_BOX);
                search.OnTextChanged = [this](const std::wstring&) { refresh(); };

                auto& list = Control<exui::ListView>(INSTANCE_LIST);
                list.InsertColumn(L"", 156);
                list.InsertColumn(L"", 76);
                list.SetRowHeight(26);
                list.OnDoubleClick = [this](int) {
                    if (!activeInstance.empty()) {
                        Instances::select(activeInstance);
                        refresh();
                    }
                };
                list.OnRightClick = [this](int row, POINT screenPt) {
                    if (row >= 0 && row < (int) shownKeys.size() && !shownKeys[row].empty()) {
                        showInstanceMenu(shownKeys[row], screenPt);
                    }
                };

                // Right header info (backdrop painted directly in PaintClientBackground, zero extra DIB)
                auto instName = std::make_shared<exui::Label>(0, 0, 200, 22, std::wstring(), 0xE6000000);
                instName->SetFont(L"", 14.0f, Gdiplus::FontStyleBold);
                instName->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                AddControl(INST_NAME, instName);

                auto instSummary = std::make_shared<exui::Label>(0, 0, 200, 18, std::wstring(), MUTED);
                instSummary->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                AddControl(INST_SUMMARY, instSummary);

                // All action buttons strictly use DefaultFontFamily() (L"", 12px Regular)
                const exui::ControlSpec headerBtns[] = {
                        {LAUNCH_BTN, ControlKind::Button, {}},
                        {TEST_BTN, ControlKind::Button, {}},
                        {OPEN_DIR_BTN, ControlKind::Button, {}},
                        {SET_CURRENT_BTN, ControlKind::Button, {}},
                };
                AddControls(headerBtns);

                // Seamless flush TabBar inside main frosted card (backdrop painted in PaintClientBackground)
                auto tabBar = std::make_shared<exui::TabBar>();
                tabBar->SetThemeColor(skinBaseColor(skin));
                tabBar->OnChanged = [this](int index) { switchTab(index); };
                AddControl(TAB_BAR, tabBar);

                auto emptyHint = std::make_shared<exui::Label>(0, 0, 100, 100, std::wstring(), MUTED);
                emptyHint->SetAlignment(Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter);
                emptyHint->SetVisible(false);
                AddControl(EMPTY_HINT, emptyHint);

                // Create the 7 modular WorkbenchTab panels
                tabs[0] = createInstanceGeneralTab();
                tabs[1] = createInstanceModsTab();
                tabs[2] = createInstanceLoadersTab();
                tabs[3] = createInstancePackUpdateTab();
                tabs[4] = createInstanceKeyBindsTab();
                tabs[5] = createInstanceScreenshotsTab();
                tabs[6] = createInstanceExportTab();
                for (int i = 0; i < TAB_COUNT; ++i) {
                    tabs[i]->SetVisible(false);
                    tabs[i]->OnRequestRefresh = [this] { refresh(); };
                    GetRoot().Add(tabs[i]);
                }

                // Footer close button (no bottom-left filler hints!)
                AddControl({CLOSE_BTN, ControlKind::Button, {}});

                // Pick initial directory & instance
                if (pendingSelectKey.empty()) {
                    pendingSelectKey = Instances::selected();
                }
                if (const Instances::Entry* initEntry = Instances::find(pendingSelectKey)) {
                    directory = initEntry->source;
                    chosenDirectory = true;
                }

                contextMenu.OnCommand = [this](int cmd) { handleContextCommand(cmd); };

                ready = true;
                applyLanguage();
                relayout();
                switchTab(activeTabIndex);
                startRefreshing();
                return true;
            }

        protected:
            void PaintClientBackground(Gdiplus::Graphics& g) override {
                using namespace Gdiplus;
                auto paintCard = [&](const RECT& r) {
                    const int cw = r.right - r.left, ch = r.bottom - r.top;
                    if (cw <= 1 || ch <= 1) return;
                    SolidBrush bg{Color(0xD2FFFFFF)};
                    Pen border{Color(0x50000000)};
                    g.FillRectangle(&bg, r.left, r.top, cw, ch);
                    g.DrawRectangle(&border, r.left, r.top, cw - 1, ch - 1);
                };
                paintCard(headerCardRect);
                paintCard(mainCardRect);
            }

            void OnResized() override {
                LiveForm::OnResized();
                if (ready) relayout();
            }

            void OnLanguageChanged() override {
                applyLanguage();
                for (auto& tab : tabs) {
                    if (tab) tab->ApplyLanguage();
                }
                shown.clear();
                refresh();
                InvalidateBackground();
            }

            LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp) override {
                if (msg == WM_CLOSE) {
                    if (!confirmClose()) return 0;
                }
                if (msg == WM_DROPFILES) {
                    LRESULT handledResult = 0;
                    if (activeTabIndex >= 0 && activeTabIndex < TAB_COUNT && tabs[activeTabIndex] &&
                        tabs[activeTabIndex]->HandleMessage(msg, wp, lp, handledResult)) {
                        refresh();
                        return handledResult;
                    }
                    DragFinish(reinterpret_cast<HDROP>(wp));
                    return 0;
                }
                // Let active tab handle messages first (e.g. key capture, tab-local shortcuts)
                if (ready && activeTabIndex >= 0 && activeTabIndex < TAB_COUNT && tabs[activeTabIndex] &&
                    !activeInstance.empty()) {
                    LRESULT tabResult = 0;
                    if (tabs[activeTabIndex]->HandleMessage(msg, wp, lp, tabResult)) {
                        return tabResult;
                    }
                }
                if (msg == WM_KEYDOWN && ready) {
                    auto* focused = GetFocusedWidget();
                    if (wp == VK_ESCAPE && focused == FindControl(SEARCH_BOX) && !Text(SEARCH_BOX).empty()) {
                        SetText(SEARCH_BOX, L"");
                        refresh();
                        return 0;
                    }
                    const bool inEdit = focused && focused->As<exui::EditBox>() != nullptr;
                    if (wp == VK_F2 && !inEdit && !activeInstance.empty()) {
                        OnAction(RENAME_BTN);
                        return 0;
                    }
                    if (wp == VK_DELETE && focused == FindControl(INSTANCE_LIST) && !activeInstance.empty()) {
                        OnAction(DELETE_BTN);
                        return 0;
                    }
                    if (wp == VK_F5 && !inEdit) {
                        Instances::refresh();
                        refresh();
                        return 0;
                    }
                }
                return LiveForm::HandleMessage(msg, wp, lp);
            }

            void refresh() override {
                if (!ready) return;

                // 1. Folders combo
                const auto& sources = Instances::sources();
                if (!chosenDirectory) {
                    if (const Instances::Entry* cur = Instances::find(Instances::selected())) {
                        directory = cur->source;
                    }
                }
                if (Instances::source(directory) == nullptr && !sources.empty()) {
                    directory = sources.front().key;
                    for (const auto& s : sources) {
                        if (!s.hidden) {
                            directory = s.key;
                            break;
                        }
                    }
                }
                std::vector<std::string> nextFolderKeys;
                std::vector<std::wstring> folderLabels;
                int folderSelected = -1;
                for (const auto& s : sources) {
                    if (s.hidden && s.key != directory) continue;
                    int count = 0;
                    for (const auto& e : Instances::list()) {
                        if (e.source == s.key) ++count;
                    }
                    std::wstring label = Platform::widen(s.label);
                    if (!Instances::loading() && s.exists) {
                        label += L" (" + std::to_wstring(count) + L")";
                    }
                    if (s.key == directory) folderSelected = (int) nextFolderKeys.size();
                    nextFolderKeys.push_back(s.key);
                    folderLabels.push_back(std::move(label));
                }
                if (folderKeys != nextFolderKeys || folderLabels != shownFolderLabels) {
                    folderKeys = std::move(nextFolderKeys);
                    shownFolderLabels = folderLabels;
                    UpdateOptions(FOLDER_COMBO, folderLabels, folderSelected);
                } else if (folderSelected >= 0 && Control<exui::ComboBox>(FOLDER_COMBO).GetSelectedIndex() != folderSelected) {
                    Control<exui::ComboBox>(FOLDER_COMBO).SetSelectedIndex(folderSelected);
                }

                // 2. Instance list (filtered by directory & search)
                const std::string query = blb::to_lower(trimmed(Text(SEARCH_BOX)));
                Rows rows;
                std::vector<std::string> keys;
                for (const Instances::Entry& entry : Instances::list()) {
                    if (entry.source != directory) continue;
                    if (!query.empty() && !matchesInstance(entry, query)) continue;
                    std::wstring name = Platform::widen(entry.info.id);
                    if (entry.key == Instances::selected()) {
                        name = L"★ " + name;
                    }
                    std::wstring meta = Platform::widen(entry.info.minecraft_version);
                    if (std::string act = Instances::activityOf(entry.key); !act.empty()) {
                        meta = Platform::widen(act);
                    } else if (Game::state(entry.key) != Game::State::Idle) {
                        meta = I18n::trw("ui.versions.status_running");
                    }
                    rows.push_back({std::move(name), std::move(meta)});
                    keys.push_back(entry.key);
                }
                const Instances::Source* src = Instances::source(directory);
                const bool missingLocal = src != nullptr && !src->exists && directory != createdFolder &&
                        !Instances::loading();

                auto& list = Control<exui::ListView>(INSTANCE_LIST);
                const I18n::key_id emptyListKey = Instances::loading() ? I18n::key("common.loading")
                        : missingLocal                                 ? I18n::key("ui.shell.sidebar.minecraft_not_found")
                        : !query.empty()                               ? I18n::key("ui.exui.workbench.no_matching_instances")
                                                                       : I18n::key("ui.shell.sidebar.empty");
                list.SetEmptyText(I18n::trw(emptyListKey));
                fill(list, shown, shownKeys, std::move(rows), std::move(keys));
                FindControl(CREATE_MC)->SetVisible(missingLocal && directory == "local");

                // Apply pending selection (e.g. initial open, after rename/duplicate)
                if (!pendingSelectKey.empty()) {
                    auto at = std::find(shownKeys.begin(), shownKeys.end(), pendingSelectKey);
                    if (at != shownKeys.end()) {
                        list.SetSelectedRow((int) (at - shownKeys.begin()));
                        list.EnsureRowVisible((int) (at - shownKeys.begin()));
                        pendingSelectKey.clear();
                    } else if (!Instances::loading()) {
                        pendingSelectKey.clear();
                    }
                }
                if (list.GetSelectedRow() < 0 && !shownKeys.empty()) {
                    auto curAt = std::find(shownKeys.begin(), shownKeys.end(), Instances::selected());
                    list.SetSelectedRow(curAt != shownKeys.end() ? (int) (curAt - shownKeys.begin()) : 0);
                }

                // 3. Active instance sync across tabs
                std::string picked = LiveForm::selectedKey(list, shownKeys);
                if (picked != activeInstance) {
                    activeInstance = picked;
                    for (auto& tab : tabs) {
                        if (tab) tab->SetInstance(activeInstance);
                    }
                    updateDropAcceptance();
                }

                // 4. Left bottom buttons & Right header
                const Instances::Entry* entry = Instances::find(activeInstance);
                const bool usable = entry != nullptr && Instances::activityOf(activeInstance).empty();
                const Game::State gameState = entry ? Game::state(activeInstance) : Game::State::Idle;
                const bool free = usable && Instances::activity().empty() && gameState == Game::State::Idle;
                FindControl(RENAME_BTN)->SetEnabled(free);
                FindControl(DELETE_BTN)->SetEnabled(free);

                if (entry != nullptr) {
                    updateBannerText(I18n::trw("ui.exui.instances.title") + L" - " + Platform::widen(entry->info.id));
                    UpdateText(INST_NAME, Platform::widen(entry->info.id));
                    std::wstring summary = buildSummary(*entry);
                    UpdateText(INST_SUMMARY, summary);
                    FindControl(INST_SUMMARY)->SetTooltipText(summary);

                    std::wstring launchLabel = gameState == Game::State::Preparing
                            ? I18n::trw("ui.launch.cancel_launch")
                            : gameState == Game::State::Running ? I18n::trw("ui.exui.workbench.stop_game")
                                                                : I18n::trw("ui.shell.instance.launch");
                    UpdateText(LAUNCH_BTN, launchLabel);
                    FindControl(LAUNCH_BTN)->SetEnabled(usable && (entry->info.valid || gameState != Game::State::Idle));
                    FindControl(TEST_BTN)->SetEnabled(usable && entry->info.valid && gameState == Game::State::Idle);
                    FindControl(OPEN_DIR_BTN)->SetEnabled(usable);
                    FindControl(SET_CURRENT_BTN)->SetEnabled(usable && entry->key != Instances::selected());
                } else {
                    updateBannerText(I18n::trw("ui.exui.instances.title"));
                    UpdateText(INST_NAME, I18n::trw("ui.exui.workbench.no_instance_selected"));
                    UpdateText(INST_SUMMARY, L"");
                    FindControl(INST_SUMMARY)->SetTooltipText(L"");
                    UpdateText(LAUNCH_BTN, I18n::trw("ui.shell.instance.launch"));
                    FindControl(LAUNCH_BTN)->SetEnabled(false);
                    FindControl(TEST_BTN)->SetEnabled(false);
                    FindControl(OPEN_DIR_BTN)->SetEnabled(src != nullptr && src->exists);
                    FindControl(SET_CURRENT_BTN)->SetEnabled(false);
                }

                // 5. Tab content visibility, refresh, and dynamic tab badges/counts
                const bool hasInstance = entry != nullptr;
                FindControl(EMPTY_HINT)->SetVisible(!hasInstance);
                auto& tabBar = Control<exui::TabBar>(TAB_BAR);
                for (int i = 0; i < TAB_COUNT; ++i) {
                    if (!tabs[i]) continue;
                    const bool visible = hasInstance && i == activeTabIndex;
                    if (tabs[i]->IsVisible() != visible) {
                        tabs[i]->SetVisible(visible);
                    }
                    if (visible) {
                        tabs[i]->Refresh();
                    }
                    std::wstring label = tabBaseLabel(i);
                    if (hasInstance) {
                        std::wstring suffix = tabs[i]->TabSuffix();
                        if (!suffix.empty()) {
                            label += L" ";
                            label += suffix;
                        }
                    }
                    tabBar.SetTabLabel(i, std::move(label));
                    tabBar.SetTabBadge(i, hasInstance && tabs[i]->ShowBadge(), tabs[i]->BadgeColor());
                }
                updateDropAcceptance();
            }

            void OnSelection(uint32_t id, int index) override {
                if (id == FOLDER_COMBO && index >= 0 && index < (int) folderKeys.size()) {
                    chosenDirectory = true;
                    if (directory != folderKeys[index]) {
                        directory = folderKeys[index];
                        shown.clear();
                        shownKeys.clear();
                    }
                    refresh();
                } else if (id == INSTANCE_LIST) {
                    refresh();
                }
            }

            void OnAction(uint32_t id) override {
                const Instances::Entry* entry = Instances::find(activeInstance);
                switch (id) {
                    case MANAGE_FOLDERS: {
                        std::string nextDir = directory;
                        FolderManagerDialog dialog;
                        if (dialog.create(GetHwnd(), nextDir)) {
                            runModal(dialog);
                            if (nextDir != directory && Instances::source(nextDir) != nullptr) {
                                chosenDirectory = true;
                                directory = nextDir;
                                shown.clear();
                                shownKeys.clear();
                            }
                        }
                        break;
                    }
                    case CREATE_MC:
                        if (const Instances::Source* src = Instances::source(directory)) {
                            std::filesystem::path root = src->root;
                            Instances::createFolder(directory);
                            std::error_code ec;
                            if (std::filesystem::is_directory(root, ec)) createdFolder = directory;
                        }
                        break;
                    case NEW_INSTANCE:
                        showNewInstance(GetHwnd());
                        break;
                    case RENAME_BTN:
                        if (entry) renameInstance(*entry);
                        break;
                    case DELETE_BTN:
                        if (entry) deleteInstanceWithConfirm(GetHwnd(), entry->key);
                        break;
                    case LAUNCH_BTN:
                        if (entry) {
                            const Game::State st = Game::state(entry->key);
                            if (st == Game::State::Preparing) Game::cancel(entry->key);
                            else if (st == Game::State::Running) Game::stop(entry->key);
                            else Game::launch(entry->key);
                        }
                        break;
                    case TEST_BTN:
                        if (entry && Game::state(entry->key) == Game::State::Idle) {
                            Game::launch(entry->key, true);
                        }
                        break;
                    case OPEN_DIR_BTN:
                        if (entry) Platform::open(entry->gameDirectory);
                        else if (const Instances::Source* src = Instances::source(directory); src && src->exists) {
                            Platform::open(src->root);
                        }
                        break;
                    case SET_CURRENT_BTN:
                        if (entry) Instances::select(entry->key);
                        break;
                    case CLOSE_BTN:
                        if (confirmClose()) CloseWindow();
                        return;
                }
                refresh();
            }

        private:
            std::string directory;
            bool chosenDirectory = false;
            std::string createdFolder;
            std::string pendingSelectKey;
            std::string activeInstance;
            int activeTabIndex = 0;
            bool ready = false;
            bool dropsAccepted = false;

            std::vector<std::string> folderKeys;
            std::vector<std::wstring> shownFolderLabels;
            Rows shown;
            std::vector<std::string> shownKeys;

            std::array<std::shared_ptr<WorkbenchTab>, TAB_COUNT> tabs;
            RECT headerCardRect{}, mainCardRect{}, tabBodyRect{};
            int cachedFolderBtnW = 52;
            int cachedLaunchBtnW = 68;
            int cachedTestBtnW = 74;
            int cachedDirBtnW = 76;
            int cachedCurBtnW = 74;
            int cachedCloseBtnW = 80;
            int cachedBannerTextW = 300;
            exui::Menu contextMenu;
            std::string menuTargetKey;

            static std::wstring tabBaseLabel(int index) {
                switch (index) {
                    case 0: return I18n::trw("ui.exui.workbench.tab.general");
                    case 1: return I18n::trw("ui.instances.page.mods");
                    case 2: return I18n::trw("ui.instances.new.loaders");
                    case 3: return I18n::trw("ui.exui.workbench.tab.pack_update");
                    case 4: return I18n::trw("system.features.section_keys");
                    case 5: return I18n::trw("ui.instances.page.screenshots");
                    case 6: return I18n::trw("ui.exui.workbench.tab.export_shortcut");
                    default: return {};
                }
            }

            static bool matchesInstance(const Instances::Entry& entry, const std::string& lowerQuery) {
                if (blb::to_lower(entry.info.id).find(lowerQuery) != std::string::npos) return true;
                if (blb::to_lower(entry.info.minecraft_version).find(lowerQuery) != std::string::npos) return true;
                for (const auto& loader : entry.info.loaders) {
                    if (blb::to_lower(Installer::loaderName(loader.type)).find(lowerQuery) != std::string::npos) {
                        return true;
                    }
                }
                return false;
            }

            static std::wstring buildSummary(const Instances::Entry& entry) {
                if (!entry.info.valid) {
                    return I18n::trwf("ui.instances.page.read_version_failed", entry.info.problem);
                }
                std::string text = "Minecraft " + entry.info.minecraft_version;
                const std::string_view sep = I18n::tr("common.list_separator");
                if (!entry.info.loaders.empty()) {
                    text += "  ";
                    for (size_t i = 0; i < entry.info.loaders.size(); ++i) {
                        if (i > 0) text.append(sep);
                        text += Installer::loaderName(entry.info.loaders[i].type);
                        if (!entry.info.loaders[i].version.empty()) {
                            text += ' ';
                            text += entry.info.loaders[i].version;
                        }
                    }
                }
                return Platform::widen(text);
            }

            bool confirmClose() {
                for (auto& tab : tabs) {
                    if (tab && !tab->CanClose()) return false;
                }
                return true;
            }

            void updateDropAcceptance() {
                bool accept = !activeInstance.empty() && activeTabIndex >= 0 && activeTabIndex < TAB_COUNT &&
                        tabs[activeTabIndex] && tabs[activeTabIndex]->AcceptsDrops();
                if (accept != dropsAccepted) {
                    dropsAccepted = accept;
                    DragAcceptFiles(GetHwnd(), accept ? TRUE : FALSE);
                }
            }

            void switchTab(int index) {
                if (index < 0 || index >= TAB_COUNT) return;
                if (activeTabIndex >= 0 && activeTabIndex < TAB_COUNT && tabs[activeTabIndex] &&
                    activeTabIndex != index) {
                    tabs[activeTabIndex]->OnDeactivated();
                    tabs[activeTabIndex]->SetVisible(false);
                }
                activeTabIndex = index;
                Control<exui::TabBar>(TAB_BAR).SetActive(index, false);
                if (tabs[activeTabIndex]) {
                    const int bw = tabBodyRect.right - tabBodyRect.left;
                    const int bh = tabBodyRect.bottom - tabBodyRect.top;
                    if (bw > 0 && bh > 0) {
                        tabs[activeTabIndex]->SetBounds(tabBodyRect.left, tabBodyRect.top, bw, bh);
                    }
                    tabs[activeTabIndex]->SetVisible(!activeInstance.empty());
                    tabs[activeTabIndex]->OnActivated();
                }
                updateDropAcceptance();
                refresh();
            }

            void applyLanguage() {
                SetTitle(I18n::trw("ui.exui.instances.title"));
                FindControl(BANNER)->SetFont(exui::DisplayFontFamily(), 22, Gdiplus::FontStyleBold);
                UpdateText(MANAGE_FOLDERS, I18n::trw("ui.exui.workbench.folders.button"));
                FindControl(MANAGE_FOLDERS)->SetTooltipText(I18n::trw("ui.exui.workbench.folders.title"));
                Control<exui::EditBox>(SEARCH_BOX).SetPlaceholder(I18n::trw("ui.exui.workbench.search_placeholder"));
                UpdateText(CREATE_MC, I18n::trw("ui.shell.sidebar.create_minecraft"));
                UpdateText(NEW_INSTANCE, I18n::trw("system.features.new_instance"));
                UpdateText(RENAME_BTN, I18n::trw("ui.instances.page.menu_rename"));
                UpdateText(DELETE_BTN, I18n::trw("common.delete"));
                UpdateText(LAUNCH_BTN, I18n::trw("ui.shell.instance.launch"));
                UpdateText(TEST_BTN, I18n::trw("ui.instances.page.menu_test_game"));
                UpdateText(OPEN_DIR_BTN, I18n::trw("common.open_folder"));
                UpdateText(SET_CURRENT_BTN, I18n::trw("ui.exui.instances.set_current"));
                UpdateText(EMPTY_HINT, I18n::trw("ui.exui.workbench.select_instance_hint"));
                UpdateText(CLOSE_BTN, I18n::trw("common.close_action"));

                auto& list = Control<exui::ListView>(INSTANCE_LIST);
                list.SetColumnTitle(0, I18n::trw("common.name"));
                list.SetColumnTitle(1, I18n::trw("common.version"));

                std::vector<exui::TabBar::Tab> tabItems;
                tabItems.reserve(TAB_COUNT);
                for (int i = 0; i < TAB_COUNT; ++i) {
                    tabItems.push_back({tabBaseLabel(i)});
                }
                Control<exui::TabBar>(TAB_BAR).SetTabs(std::move(tabItems));
                Control<exui::TabBar>(TAB_BAR).SetActive(activeTabIndex, false);
                shownFolderLabels.clear();

                cachedFolderBtnW = measureButtonWidth(FindControl(MANAGE_FOLDERS), 52);
                const auto* launchSample = FindControl(LAUNCH_BTN);
                cachedLaunchBtnW =
                        std::max({68, measureCaptionWidth(launchSample, I18n::trw("ui.shell.instance.launch")),
                                  measureCaptionWidth(launchSample, I18n::trw("ui.launch.cancel_launch")),
                                  measureCaptionWidth(launchSample, I18n::trw("ui.exui.workbench.stop_game"))});
                cachedTestBtnW = measureButtonWidth(FindControl(TEST_BTN), 74);
                cachedDirBtnW = measureButtonWidth(FindControl(OPEN_DIR_BTN), 76);
                cachedCurBtnW = measureButtonWidth(FindControl(SET_CURRENT_BTN), 74);
                cachedCloseBtnW = measureButtonWidth(FindControl(CLOSE_BTN), 80);
                if (auto* banner = FindControl(BANNER); banner && !banner->GetCaption().empty()) {
                    cachedBannerTextW = std::max(
                            160, static_cast<int>(std::ceil(exui::widget_detail::UnboundedTextWidth(*banner))) + 18);
                }

                if (ready) relayout();
            }

            void updateBannerText(const std::wstring& text) {
                auto* banner = FindControl(BANNER);
                if (!banner) return;
                if (banner->GetCaption() != text) {
                    banner->SetCaption(text);
                    cachedBannerTextW = std::max(
                            160, static_cast<int>(std::ceil(exui::widget_detail::UnboundedTextWidth(*banner))) + 18);
                    const int maxW = std::max(200, GetWidth() - 120);
                    banner->SetBounds(22, 10, std::min(maxW, cachedBannerTextW), 44);
                }
            }

            void relayout() {
                if (!ready) return;
                const int w = GetWidth();
                const int h = GetHeight();
                const int edge = 15;
                const int topY = 60;
                const int footerH = 30;
                const int footerY = h - footerH - 12;
                const int contentBottom = footerY - 10;
                const int leftW = 252;
                const int gap = 12;
                const int rightX = edge + leftW + gap;
                const int rightW = std::max(400, w - rightX - edge);

                const int maxBannerW = std::max(200, w - 120);
                FindControl(BANNER)->SetBounds(22, 10, std::min(maxBannerW, cachedBannerTextW), 44);

                // Left pane
                const int folderBtnW = cachedFolderBtnW;
                FindControl(FOLDER_COMBO)->SetBounds(edge, topY, std::max(80, leftW - folderBtnW - 6), 28);
                FindControl(MANAGE_FOLDERS)->SetBounds(edge + leftW - folderBtnW, topY, folderBtnW, 28);
                FindControl(SEARCH_BOX)->SetBounds(edge, topY + 34, leftW, 26);

                const int leftBtnH = 28;
                const int leftBtnY = contentBottom - leftBtnH;
                const int listY = topY + 66;
                const int listH = std::max(80, leftBtnY - listY - 8);
                auto& list = Control<exui::ListView>(INSTANCE_LIST);
                list.SetBounds(edge, listY, leftW, listH);
                int colAvail = std::max(120, leftW - 20);
                int verW = std::min(82, colAvail * 34 / 100);
                list.SetColumnWidth(0, colAvail - verW);
                list.SetColumnWidth(1, verW);

                const int createW = std::min(leftW - 24, 150);
                FindControl(CREATE_MC)->SetBounds(edge + (leftW - createW) / 2, listY + listH / 2 - 16, createW, 32);

                using exui::Layout;
                Layout::Row({{*FindControl(NEW_INSTANCE)}, {*FindControl(RENAME_BTN), 62},
                             {*FindControl(DELETE_BTN), 56}},
                            6)
                        .Apply({edge, leftBtnY, leftW, leftBtnH});

                // Right header card
                const int headerH = 54;
                const RECT nextHeaderCard{rightX, topY, rightX + rightW, topY + headerH};
                const int bLaunch = cachedLaunchBtnW;
                const int bTest = cachedTestBtnW;
                const int bDir = cachedDirBtnW;
                const int bCur = cachedCurBtnW;
                const int btnsTotal = bLaunch + bTest + bDir + bCur + 18;
                const int btnY = topY + (headerH - 28) / 2;
                int bx = rightX + rightW - 10 - btnsTotal;
                FindControl(LAUNCH_BTN)->SetBounds(bx, btnY, bLaunch, 28);
                bx += bLaunch + 6;
                FindControl(TEST_BTN)->SetBounds(bx, btnY, bTest, 28);
                bx += bTest + 6;
                FindControl(OPEN_DIR_BTN)->SetBounds(bx, btnY, bDir, 28);
                bx += bDir + 6;
                FindControl(SET_CURRENT_BTN)->SetBounds(bx, btnY, bCur, 28);

                const int nameW = std::max(80, rightW - btnsTotal - 28);
                FindControl(INST_NAME)->SetBounds(rightX + 12, topY + 7, nameW, 22);
                FindControl(INST_SUMMARY)->SetBounds(rightX + 12, topY + 30, nameW, 18);

                // Right main frosted card + flush TabBar + active tab panel only (inactive tabs resize lazily)
                const int cardY = topY + headerH + 8;
                const int cardH = std::max(160, contentBottom - cardY);
                const RECT nextMainCard{rightX, cardY, rightX + rightW, cardY + cardH};
                if (!EqualRect(&headerCardRect, &nextHeaderCard) || !EqualRect(&mainCardRect, &nextMainCard)) {
                    headerCardRect = nextHeaderCard;
                    mainCardRect = nextMainCard;
                    InvalidateScene();
                }

                const int tabH = 34;
                FindControl(TAB_BAR)->SetBounds(rightX + 1, cardY + 1, rightW - 2, tabH);

                const int bodyX = rightX + 1;
                const int bodyY = cardY + 1 + tabH;
                const int bodyW = std::max(100, rightW - 2);
                const int bodyH = std::max(100, cardH - tabH - 2);
                tabBodyRect = {bodyX, bodyY, bodyX + bodyW, bodyY + bodyH};
                FindControl(EMPTY_HINT)->SetBounds(bodyX, bodyY, bodyW, bodyH);
                if (activeTabIndex >= 0 && activeTabIndex < TAB_COUNT && tabs[activeTabIndex]) {
                    tabs[activeTabIndex]->SetBounds(bodyX, bodyY, bodyW, bodyH);
                }

                // Footer close button
                const int closeW = cachedCloseBtnW;
                FindControl(CLOSE_BTN)->SetBounds(w - edge - closeW, footerY, closeW, footerH);
            }

            void renameInstance(const Instances::Entry& entry) {
                std::string key = entry.key;
                std::string source = entry.source;
                std::string id = entry.info.id;
                askName(GetHwnd(), I18n::trw("ui.instances.page.menu_rename"),
                        I18n::trw("ui.exui.instances.rename_prompt"), Platform::widen(id),
                        [this, key, source, id](const std::wstring& typed) {
                            std::string to = trimmed(typed);
                            if (to == id) return std::wstring();
                            std::string problem = Instances::checkId(source, to);
                            if (problem.empty()) {
                                pendingSelectKey = Instances::keyOf(source, to);
                                Instances::rename(key, to);
                            }
                            return Platform::widen(problem);
                        });
            }

            void duplicateInstance(const Instances::Entry& entry) {
                std::string target = Instances::freeId(entry.source, entry.info.id + "-copy");
                std::string targetKey = Instances::keyOf(entry.source, target);
                pendingSelectKey = targetKey;
                Instances::duplicate(entry.key, target, [targetKey](const std::string& error) {
                    if (error.empty()) Instances::select(targetKey);
                });
            }

            void reorderInstance(const std::string& key, int mode) {
                // mode: -1 = up, +1 = down, 0 = top
                std::vector<std::string> dirKeys;
                for (const auto& entry : Instances::list()) {
                    if (entry.source == directory) dirKeys.push_back(entry.key);
                }
                auto at = std::find(dirKeys.begin(), dirKeys.end(), key);
                if (at == dirKeys.end()) return;
                size_t idx = (size_t) (at - dirKeys.begin());
                if (mode == -1 && idx > 0) {
                    std::swap(dirKeys[idx], dirKeys[idx - 1]);
                } else if (mode == 1 && idx + 1 < dirKeys.size()) {
                    std::swap(dirKeys[idx], dirKeys[idx + 1]);
                } else if (mode == 0 && idx > 0) {
                    std::string moved = dirKeys[idx];
                    dirKeys.erase(dirKeys.begin() + (ptrdiff_t) idx);
                    dirKeys.insert(dirKeys.begin(), std::move(moved));
                } else {
                    return;
                }
                Instances::arrange(directory, dirKeys);
                pendingSelectKey = key;
            }

            void showInstanceMenu(const std::string& key, POINT screenPt) {
                const Instances::Entry* entry = Instances::find(key);
                if (!entry) return;
                menuTargetKey = key;

                const bool usable = Instances::activityOf(key).empty();
                const Game::State st = Game::state(key);
                const bool free = usable && Instances::activity().empty() && st == Game::State::Idle;
                const bool unfiltered = trimmed(Text(SEARCH_BOX)).empty();

                std::vector<std::string> dirKeys;
                for (const auto& e : Instances::list()) {
                    if (e.source == directory) dirKeys.push_back(e.key);
                }
                auto pos = std::find(dirKeys.begin(), dirKeys.end(), key);
                const size_t idx = pos != dirKeys.end() ? (size_t) (pos - dirKeys.begin()) : 0;

                std::vector<exui::MenuItem> items;
                items.push_back({CMD_LAUNCH,
                                 st == Game::State::Preparing ? I18n::trw("ui.launch.cancel_launch")
                                         : st == Game::State::Running
                                         ? I18n::trw("ui.exui.workbench.stop_game")
                                         : I18n::trw("ui.shell.instance.launch"),
                                 usable && (entry->info.valid || st != Game::State::Idle)});
                items.push_back({CMD_TEST, I18n::trw("ui.instances.page.menu_test_game"),
                                 usable && entry->info.valid && st == Game::State::Idle});
                items.push_back({CMD_CURRENT, I18n::trw("ui.exui.instances.set_current"),
                                 usable && key != Instances::selected()});
                items.push_back({0, L"", true, false, true});
                items.push_back({CMD_OPEN_GAME_DIR, I18n::trw("ui.shell.instance.open_game_dir"), usable});
                items.push_back({CMD_OPEN_VER_DIR, I18n::trw("ui.instances.page.menu_open_version_dir"), usable});
                if (unfiltered && dirKeys.size() > 1) {
                    items.push_back({0, L"", true, false, true});
                    items.push_back({CMD_MOVE_TOP, I18n::trw("ui.shell.sidebar.move_top"), idx > 0});
                    items.push_back({CMD_MOVE_UP, I18n::trw("ui.shell.sidebar.move_up"), idx > 0});
                    items.push_back(
                            {CMD_MOVE_DOWN, I18n::trw("ui.shell.sidebar.move_down"), idx + 1 < dirKeys.size()});
                }
                items.push_back({0, L"", true, false, true});
                items.push_back({CMD_RENAME, I18n::trw("ui.instances.page.menu_rename"), free});
                items.push_back({CMD_COPY, I18n::trw("ui.instances.page.menu_duplicate"), free});
                items.push_back({CMD_DELETE, I18n::trw("common.delete"), free});

                contextMenu.SetItems(std::move(items));
                contextMenu.Show(GetHwnd(), screenPt);
            }

            void handleContextCommand(int cmd) {
                const Instances::Entry* entry = Instances::find(menuTargetKey);
                if (!entry) return;
                switch (cmd) {
                    case CMD_LAUNCH: {
                        const Game::State st = Game::state(entry->key);
                        if (st == Game::State::Preparing) Game::cancel(entry->key);
                        else if (st == Game::State::Running) Game::stop(entry->key);
                        else Game::launch(entry->key);
                        break;
                    }
                    case CMD_TEST:
                        if (Game::state(entry->key) == Game::State::Idle) Game::launch(entry->key, true);
                        break;
                    case CMD_CURRENT: Instances::select(entry->key); break;
                    case CMD_OPEN_GAME_DIR: Platform::open(entry->gameDirectory); break;
                    case CMD_OPEN_VER_DIR: Platform::open(entry->info.directory); break;
                    case CMD_MOVE_TOP: reorderInstance(entry->key, 0); break;
                    case CMD_MOVE_UP: reorderInstance(entry->key, -1); break;
                    case CMD_MOVE_DOWN: reorderInstance(entry->key, 1); break;
                    case CMD_RENAME: renameInstance(*entry); break;
                    case CMD_COPY: duplicateInstance(*entry); break;
                    case CMD_DELETE: deleteInstanceWithConfirm(GetHwnd(), entry->key); break;
                }
                refresh();
            }
        };
    } // namespace

    void showInstances(HWND parent, std::string initialKey, InstanceTab initialTab) {
        InstanceWorkbenchWindow window(std::move(initialKey), initialTab);
        if (window.create(parent)) {
            runModal(window);
        }
    }
}
