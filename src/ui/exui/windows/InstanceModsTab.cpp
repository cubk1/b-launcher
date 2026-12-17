#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/InstanceWorkbenchPanels.h"
#include "app/downloads/ModNames.h"
#include "app/instances/Instances.h"
#include "app/instances/ModManager.h"
#include "app/instances/Mods.h"
#include "app/instances/PackUpdates.h"
#include "app/launch/Game.h"
#include "app/system/Features.h"
#include "app/system/Platform.h"
#include "ui/exui/Layout.h"
#include "ui/exui/widgets/Button.h"
#include "ui/exui/widgets/CheckRadio.h"
#include "ui/exui/widgets/ComboBox.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/GroupBox.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ListView.h"
#include "ui/exui/widgets/Menu.h"
#include "ui/exui/widgets/ProgressBar.h"
#include "ui/exui/windows/DeleteConfirm.h"
#include "ui/exui/windows/Dialogs.h"
#include "ui/exui/windows/DownloadsWindow.h"
#include "ui/exui/windows/ModVersionsWindow.h"

#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>

#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace ForgottenMelody {

    namespace {
        namespace blb = b_launcher_base;

        constexpr Gdiplus::ARGB DISABLED_INK = 0x80000000;
        constexpr Gdiplus::ARGB ERROR_INK = 0xFFB52C28;
        constexpr Gdiplus::ARGB WARN_INK = 0xFFB56A00;
        constexpr Gdiplus::ARGB ADDED_INK = 0xFF1F7A3E;

        std::string modKeyOf(const std::filesystem::path& file) {
            std::filesystem::path enabled = file;
            if (blb::modpack::is_disabled_file(file)) enabled.replace_extension();
            return blb::path_to_utf8(enabled);
        }

        bool looksLikeMod(const std::filesystem::path& file) {
            return Mods::acceptsDrop(blb::path_to_utf8(file.filename()));
        }

        int btnW(const exui::Widget* w, int minW) {
            return measureButtonWidth(w, minW, 20);
        }

        class InstanceModsTab : public WorkbenchTab {
        public:
            enum FilterMode : int { FILTER_ALL = 0, FILTER_ENABLED = 1, FILTER_DISABLED = 2, FILTER_MISSING = 3 };

            enum MenuCmd : int {
                CMD_VERSIONS = 1,
                CMD_UNDO_CHANGE,
                CMD_DOWNLOADS,
                CMD_MODRINTH,
                CMD_MCMOD,
                CMD_REVEAL,
                CMD_HOMEPAGE,
                CMD_TOGGLE,
                CMD_DELETE,
            };

            InstanceModsTab() {
                m_paints = false;
                search = &Add<exui::EditBox>();
                filterCombo = &Add<exui::ComboBox>();
                originalCheck = &Add<exui::CheckBox>();
                addBtn = &Add<exui::Button>();
                folderBtn = &Add<exui::Button>();
                rescanBtn = &Add<exui::Button>();

                list = &Add<exui::ListView>();
                list->SetSingleSelection(false);
                list->SetRowHeight(26);
                list->InsertColumn(L"", 200);
                list->InsertColumn(L"", 110);
                list->InsertColumn(L"", 125);
                list->InsertColumn(L"", 180);
                list->InsertColumn(L"", 150);

                statusLabel = &Add<exui::Label>();
                statusLabel->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                versionsBtn = &Add<exui::Button>();
                toggleBtn = &Add<exui::Button>();
                removeBtn = &Add<exui::Button>();

                // Pending changes group (hidden unless ModManager has staged changes / issues)
                changesGroup = &Add<exui::GroupBox>();
                changesList = &Add<exui::ListView>();
                changesList->InsertColumn(L"", 380);
                changesList->InsertColumn(L"", 140);
                changesList->InsertColumn(L"", 100);
                changeStatusLabel = &Add<exui::Label>();
                changeStatusLabel->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                progressBar = &Add<exui::ProgressBar>();
                progressBar->SetRange(0, 1000);
                addDepBtn = &Add<exui::Button>();
                undoBtn = &Add<exui::Button>();
                discardBtn = &Add<exui::Button>();
                applyBtn = &Add<exui::Button>();
                cancelBtn = &Add<exui::Button>();

                wireEvents();
                ApplyLanguage();
            }

            void SetInstance(const std::string& instanceKey) override {
                if (key == instanceKey) return;
                key = instanceKey;
                hasListedMods = false;
                shown.clear();
                shownKeys.clear();
                shownChanges.clear();
                changeKeys.clear();
                iconCache.clear();
                list->ClearRows();
                changesList->ClearRows();
                layoutShape = -1;
                showChangesPanel = false;
                changesBusy = false;
                changesReady = false;
                changesForceReady = false;
                changesGameRunning = false;
            }

            void OnActivated() override {
                if (!key.empty() && !ModManager::busy(key)) {
                    Mods::scan(key);
                }
            }

            bool AcceptsDrops() const override { return canEditFiles(); }

            std::wstring TabSuffix() const override {
                if (key.empty()) return {};
                const auto* entry = Instances::find(key);
                if (!entry) return {};
                const Mods::List& mods = Mods::of(key);
                if (mods.loading || mods.mods.empty()) return {};
                return L"(" + std::to_wstring(mods.mods.size()) + L")";
            }

            bool HandleMessage(UINT msg, WPARAM wp, LPARAM lp, LRESULT& result) override {
                const bool canForceToggle = showChangesPanel && !changesBusy && changesForceReady && !key.empty();
                if (canForceToggle && (msg == WM_KEYDOWN || msg == WM_KEYUP) && wp == VK_SHIFT) {
                    if (msg == WM_KEYUP || (lp & 0x40000000) == 0) {
                        if (updateApplyButton()) relayout();
                    }
                    return false;
                }
                if (canForceToggle && (msg == WM_ACTIVATE || msg == WM_SETFOCUS || msg == WM_KILLFOCUS)) {
                    const bool focused = msg == WM_ACTIVATE ? LOWORD(wp) != WA_INACTIVE : msg == WM_SETFOCUS;
                    if (updateApplyButton(focused)) relayout();
                    return false;
                }
                if (canForceToggle && msg == WM_LBUTTONDOWN && windowFocused() && !editBoxFocused() &&
                    (GetKeyState(VK_SHIFT) & 0x8000) != 0 && !applyBtn->IsEnabled()) {
                    if (updateApplyButton(true)) relayout();
                    return false;
                }
                if (canForceToggle && (msg == WM_LBUTTONUP || (msg == WM_KEYUP && wp == VK_TAB))) {
                    if (updateApplyButton()) relayout();
                    return false;
                }
                if (msg == WM_DROPFILES) {
                    handleDrop(reinterpret_cast<HDROP>(wp));
                    result = 0;
                    return true;
                }
                if (msg == WM_KEYDOWN) {
                    const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                    auto* focused = GetWindow() ? GetWindow()->GetFocusedWidget() : nullptr;
                    if (ctrl && wp == 'F') {
                        search->Focus();
                        search->SelectAll();
                        result = 0;
                        return true;
                    }
                    if (wp == VK_ESCAPE && focused == search && !search->GetText().empty()) {
                        search->SetText(L"");
                        Refresh();
                        result = 0;
                        return true;
                    }
                    if (wp == VK_DELETE && focused == list && canEditFiles()) {
                        removeSelected();
                        Refresh();
                        result = 0;
                        return true;
                    }
                    if (wp == VK_F5 && !(focused && focused->As<exui::EditBox>())) {
                        if (!ModManager::busy(key) && !Mods::of(key).loading) Mods::scan(key);
                        Refresh();
                        result = 0;
                        return true;
                    }
                }
                return false;
            }

            void Refresh() override {
                const auto* entry = Instances::find(key);
                if (!entry) return;
                ModManager::prepare(key);
                const Mods::List& mods = Mods::of(key);
                const bool namesReady = ModManager::namesReady(mods);
                const bool busy = ModManager::busy(key);
                const bool loadingNames = !namesReady && !hasListedMods && !mods.mods.empty();
                const std::string query = trimmed(search->GetText());
                const bool identifying = ModManager::identifying(key, Addons::Source::Modrinth) ||
                        ModManager::identifying(key, Addons::Source::CurseForge);

                struct RowEntry {
                    const Mods::Mod* mod = nullptr;
                    std::wstring name, version, sources, state, fileName;
                    std::string key;
                    Gdiplus::ARGB rowColor = 0;
                    Gdiplus::ARGB stateColor = 0;
                    bool hasIcon = false;
                };

                std::vector<RowEntry> entries;
                int enabledCount = 0, lackingCount = 0;
                for (const auto& mod : mods.mods) {
                    if (mod.info.enabled) ++enabledCount;
                    if (!mod.missing.empty()) ++lackingCount;
                    if (loadingNames) continue;
                    if (filterMode == FILTER_ENABLED && !mod.info.enabled) continue;
                    if (filterMode == FILTER_DISABLED && mod.info.enabled) continue;
                    if (filterMode == FILTER_MISSING && mod.missing.empty()) continue;
                    if (!ModManager::matches(mod, query)) continue;

                    std::string name = ModManager::displayName(mod);
                    if (name.empty()) name = mod.info.file_name;
                    std::wstring version = Platform::widen(mod.info.version);
                    if (const auto* change = ModManager::changeFor(key, mod.info.file)) {
                        version += L" → " + Platform::widen(change->target.number);
                    }
                    std::wstring sources;
                    for (auto src : {Addons::Source::Modrinth, Addons::Source::CurseForge}) {
                        if (ModManager::remote(mod, src)) {
                            if (!sources.empty()) sources += L" / ";
                            sources += Platform::widen(Addons::sourceName(src));
                        }
                    }
                    if (sources.empty()) {
                        sources = I18n::trw(identifying ? I18n::key("ui.exui.instances.mods.identifying")
                                                        : I18n::key("ui.exui.instances.mods.unidentified"));
                    }
                    const bool userAdded = PackUpdates::addedFile(key, mod.info.file, mod.info.size);
                    Gdiplus::ARGB stateColor = 0;
                    std::wstring state = buildStateText(mod, userAdded, stateColor);
                    Gdiplus::ARGB rowColor = !mod.info.enabled ? DISABLED_INK : 0;

                    entries.push_back({&mod, Platform::widen(name), std::move(version), std::move(sources),
                                       std::move(state), Platform::widen(mod.info.file_name), modKeyOf(mod.info.file),
                                       rowColor, stateColor, mod.icon != nullptr});
                    hasListedMods = true;
                }

                if (sortCol >= 0) {
                    auto field = [](const RowEntry& r, int col) -> const std::wstring& {
                        switch (col) {
                            case 0: return r.name;
                            case 1: return r.version;
                            case 2: return r.sources;
                            case 3: return r.state;
                            default: return r.fileName;
                        }
                    };
                    std::stable_sort(entries.begin(), entries.end(), [&](const RowEntry& a, const RowEntry& b) {
                        const auto& sa = field(a, sortCol);
                        const auto& sb = field(b, sortCol);
                        int cmp = _wcsicmp(sa.c_str(), sb.c_str());
                        return sortAsc ? cmp < 0 : cmp > 0;
                    });
                }

                LiveForm::Rows rows;
                std::vector<std::string> keys;
                rows.reserve(entries.size());
                keys.reserve(entries.size());
                for (auto& e : entries) {
                    rows.push_back({e.name, e.version, e.sources, e.state, e.fileName});
                    keys.push_back(e.key);
                }

                const I18n::key_id emptyKey = loadingNames ? I18n::key("ui.exui.instances.mods.loading_names")
                        : !mods.mods.empty()               ? I18n::key("ui.settings.keys.popover.no_matching_mods")
                        : mods.loading                     ? I18n::key("common.loading")
                                                           : I18n::key("ui.instances.mods.empty");
                list->SetEmptyText(I18n::trw(emptyKey));

                const bool listChanged = (rows != shown || keys != shownKeys);
                if (listChanged) {
                    std::vector<std::string> prevSel = selectedKeysFromList(*list, shownKeys);
                    LiveForm::fill(*list, shown, std::move(rows));
                    shownKeys = std::move(keys);
                    std::vector<int> nextSel;
                    for (const std::string& k : prevSel) {
                        auto it = std::find(shownKeys.begin(), shownKeys.end(), k);
                        if (it != shownKeys.end()) nextSel.push_back((int) (it - shownKeys.begin()));
                    }
                    list->SetSelectedRows(nextSel);
                }
                // Apply per-row icons and status colors
                for (int i = 0; i < (int) entries.size(); ++i) {
                    list->SetRowTextColor(i, entries[i].rowColor);
                    list->SetCellTextColor(i, 3, entries[i].stateColor);
                    list->SetRowIcon(i, iconFor(entries[i].mod->icon));
                }

                // Status count
                std::wstring status;
                if (mods.loading) {
                    status = I18n::trw("ui.instances.mods.loading");
                } else {
                    std::string counts = I18n::trf("ui.instances.mods.counts", mods.mods.size(), enabledCount);
                    if (lackingCount > 0) {
                        counts += I18n::trf(lackingCount == 1 ? I18n::key("ui.instances.mods.counts_missing_one")
                                                              : I18n::key("ui.instances.mods.counts_missing_other"),
                                            lackingCount);
                    }
                    status = I18n::utf8_to_wide(counts);
                }
                if (statusLabel->GetCaption() != status) statusLabel->SetCaption(status);
                statusLabel->SetTooltipText(status);

                originalCheck->SetChecked(ModNames::original());

                auto chosen = selectedMods();
                const bool anyOn = std::any_of(chosen.begin(), chosen.end(),
                                               [](const Mods::Mod* m) { return m->info.enabled; });
                toggleBtn->SetCaption(I18n::trw(anyOn || chosen.empty() ? I18n::key("ui.exui.instances.mods.disable")
                                                                        : I18n::key("ui.settings.game.patch.section.enable")));
                const bool editable = canEditFiles();
                toggleBtn->SetEnabled(editable && !chosen.empty());
                removeBtn->SetEnabled(editable && !chosen.empty());
                addBtn->SetEnabled(editable);
                rescanBtn->SetEnabled(!busy && !mods.loading);
                versionsBtn->SetEnabled(!busy && !mods.loading && chosen.size() == 1 &&
                                        Features::enabled(Features::MOD_UPDATES));

                refreshChanges();
            }

            void ApplyLanguage() override {
                search->SetPlaceholder(I18n::trw("ui.exui.instances.mods.search_tooltip"));
                search->SetTooltipText(I18n::trw("ui.exui.instances.mods.search_tooltip"));
                int prevFilter = filterCombo->GetSelectedIndex();
                filterCombo->SetItems({
                        I18n::trw("ui.exui.workbench.mods.filter_all"),
                        I18n::trw("ui.exui.workbench.mods.filter_enabled"),
                        I18n::trw("ui.instances.mods.tag_disabled"),
                        I18n::trw("ui.instances.mods.tag_missing_dep"),
                });
                filterCombo->SetSelectedIndex(prevFilter >= 0 ? prevFilter : 0);
                originalCheck->SetCaption(I18n::trw("ui.settings.launcher.mod_names_original"));
                addBtn->SetCaption(I18n::trw("common.add"));
                folderBtn->SetCaption(I18n::trw("common.open_folder"));
                folderBtn->SetTooltipText(I18n::trw("ui.exui.instances.mods.folder_tooltip"));
                rescanBtn->SetCaption(I18n::trw("common.refresh"));
                versionsBtn->SetCaption(I18n::trw("ui.instances.mods.switch_version"));
                removeBtn->SetCaption(I18n::trw("common.delete"));
                undoBtn->SetCaption(I18n::trw("ui.instances.mods.undo_change"));
                discardBtn->SetCaption(I18n::trw("ui.exui.instances.mods.discard_all"));
                applyBtn->SetCaption(I18n::trw("ui.instances.mods.changes_apply"));

                list->SetColumnTitle(0, I18n::trw("common.name"));
                list->SetColumnTitle(1, I18n::trw("common.version"));
                list->SetColumnTitle(2, I18n::trw("common.source"));
                list->SetColumnTitle(3, I18n::trw("common.status"));
                list->SetColumnTitle(4, I18n::trw("common.file"));

                changesList->SetColumnTitle(0, I18n::trw("ui.exui.instances.mods.col_item_or_issue"));
                changesList->SetColumnTitle(1, I18n::trw("common.version"));
                changesList->SetColumnTitle(2, I18n::trw("common.source"));
                shown.clear();
                shownChanges.clear();
                layoutShape = -1;
                relayout();
            }

        protected:
            void OnBoundsChanged() override { relayout(); }

        private:
            struct PendingRow {
                std::string id, text;
                std::optional<ModManager::Change> change;
                std::string missing;
            };

            std::string key;
            int filterMode = FILTER_ALL;
            int sortCol = -1;
            bool sortAsc = true;
            bool hasListedMods = false;
            bool cancelling = false;
            int layoutShape = -1;
            bool showChangesPanel = false;
            bool changesBusy = false;
            bool changesReady = false;
            bool changesForceReady = false;
            bool changesGameRunning = false;

            LiveForm::Rows shown, shownChanges;
            std::vector<std::string> shownKeys, changeKeys;
            std::vector<PendingRow> pending;
            std::map<const Pixels*, std::shared_ptr<Gdiplus::Bitmap>> iconCache;

            exui::EditBox* search = nullptr;
            exui::ComboBox* filterCombo = nullptr;
            exui::CheckBox* originalCheck = nullptr;
            exui::Button *addBtn = nullptr, *folderBtn = nullptr, *rescanBtn = nullptr;
            exui::ListView* list = nullptr;
            exui::Label* statusLabel = nullptr;
            exui::Button *versionsBtn = nullptr, *toggleBtn = nullptr, *removeBtn = nullptr;

            exui::GroupBox* changesGroup = nullptr;
            exui::ListView* changesList = nullptr;
            exui::Label* changeStatusLabel = nullptr;
            exui::ProgressBar* progressBar = nullptr;
            exui::Button *addDepBtn = nullptr, *undoBtn = nullptr, *discardBtn = nullptr, *applyBtn = nullptr,
                         *cancelBtn = nullptr;

            exui::Menu contextMenu;
            std::filesystem::path menuModFile;

            HWND hostHwnd() const { return GetWindow() ? GetWindow()->GetHwnd() : nullptr; }

            bool windowFocused() const {
                HWND hwnd = hostHwnd();
                return hwnd != nullptr && GetForegroundWindow() == hwnd;
            }

            bool editBoxFocused() const {
                auto* focused = GetWindow() ? GetWindow()->GetFocusedWidget() : nullptr;
                return focused != nullptr && focused->As<exui::EditBox>() != nullptr;
            }

            bool forceApplyActive(std::optional<bool> focusedOverride = std::nullopt) const {
                if (!changesForceReady || changesGameRunning || editBoxFocused()) {
                    return false;
                }
                const bool focused = focusedOverride.value_or(windowFocused());
                return focused && (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            }

            bool updateApplyButton(std::optional<bool> focusedOverride = std::nullopt) {
                const bool force = forceApplyActive(focusedOverride);
                const std::wstring applyLabel = I18n::trw(force ? I18n::key("ui.instances.mods.changes_force_apply")
                                                                : I18n::key("ui.instances.mods.changes_apply"));
                const bool captionChanged = applyBtn->GetCaption() != applyLabel;
                if (captionChanged) {
                    applyBtn->SetCaption(applyLabel);
                }
                applyBtn->SetEnabled((force || changesReady) && !changesGameRunning);
                applyBtn->SetTooltipText(
                        changesForceReady && !changesGameRunning && !force
                                ? I18n::trw(I18n::key("ui.instances.mods.changes_force_apply_hint"))
                                : std::wstring());
                return captionChanged;
            }

            bool canEditFiles() const {
                return Instances::find(key) != nullptr && !ModManager::busy(key) && !Mods::of(key).loading &&
                        Game::state(key) == Game::State::Idle;
            }

            std::shared_ptr<Gdiplus::Bitmap> iconFor(const std::shared_ptr<const Pixels>& px) {
                if (!px) return nullptr;
                auto it = iconCache.find(px.get());
                if (it != iconCache.end()) return it->second;
                if (iconCache.size() > 512) iconCache.clear();
                auto bmp = bitmapFromPixels(*px);
                iconCache.emplace(px.get(), bmp);
                return bmp;
            }

            static std::vector<std::string> selectedKeysFromList(const exui::ListView& lv,
                                                                 const std::vector<std::string>& keys) {
                std::vector<std::string> out;
                int cur = lv.GetSelectedRow();
                if (lv.IsRowSelected(cur) && cur >= 0 && cur < (int) keys.size() && !keys[cur].empty()) {
                    out.push_back(keys[cur]);
                }
                for (int r : lv.GetSelectedRows()) {
                    if (r >= 0 && r < (int) keys.size() && !keys[r].empty() &&
                        std::find(out.begin(), out.end(), keys[r]) == out.end()) {
                        out.push_back(keys[r]);
                    }
                }
                return out;
            }

            static std::wstring buildStateText(const Mods::Mod& mod, bool userAdded, Gdiplus::ARGB& outColor) {
                std::wstring state;
                const std::wstring sep = I18n::trw("common.list_separator");
                auto add = [&](const std::wstring& part) {
                    if (!state.empty()) state += sep;
                    state += part;
                };
                outColor = 0;
                if (!mod.info.problem.empty()) {
                    add(I18n::trwf("common.key_value", I18n::tr("ui.instances.mods.tag_unreadable"), mod.info.problem));
                    outColor = ERROR_INK;
                }
                if (!mod.missing.empty()) {
                    const I18n::key_id mk = mod.missing.size() == 1 ? I18n::key("ui.instances.mods.tag_missing_dep")
                                                                    : I18n::key("ui.instances.mods.tag_missing_deps");
                    add(I18n::trwf("common.key_value", I18n::tr(mk),
                                   blb::join(mod.missing, std::string(I18n::tr("common.list_separator")))));
                    if (outColor == 0) outColor = WARN_INK;
                }
                if (!mod.info.enabled) {
                    add(I18n::trw("ui.instances.mods.tag_disabled"));
                    if (outColor == 0) outColor = DISABLED_INK;
                }
                if (userAdded) {
                    add(I18n::trw("ui.exui.workbench.mods.user_added"));
                    if (outColor == 0) outColor = ADDED_INK;
                }
                return state;
            }

            std::vector<const Mods::Mod*> selectedMods() const {
                std::vector<std::string> selKeys = selectedKeysFromList(*list, shownKeys);
                std::vector<const Mods::Mod*> out;
                for (const auto& mod : Mods::of(key).mods) {
                    if (std::find(selKeys.begin(), selKeys.end(), modKeyOf(mod.info.file)) != selKeys.end()) {
                        out.push_back(&mod);
                    }
                }
                return out;
            }

            const PendingRow* chosenChange() const {
                int row = changesList->GetSelectedRow();
                if (row < 0 || row >= (int) changeKeys.size() || changeKeys[row].empty()) return nullptr;
                for (const auto& p : pending) {
                    if (p.id == changeKeys[row]) return &p;
                }
                return nullptr;
            }

            void wireEvents() {
                search->OnTextChanged = [this](const std::wstring&) { Refresh(); };
                filterCombo->OnSelectionChanged = [this](int idx) {
                    if (idx >= 0) {
                        filterMode = idx;
                        Refresh();
                    }
                };
                originalCheck->OnClick = [this] {
                    ModNames::setOriginal(originalCheck->IsChecked());
                    Refresh();
                };
                addBtn->OnClick = [this] {
                    if (!canEditFiles()) return;
                    std::wstring title = I18n::trw("ui.instances.mods.add_dialog_title");
                    std::wstring filter = I18n::trw("ui.instances.mods.add_dialog_filter");
                    auto files = Platform::pickFiles(Mods::folder(key, "mods"), title.c_str(), filter.c_str(), L"*.jar");
                    if (canEditFiles() && !files.empty()) {
                        Mods::add(key, files, "mods", std::string(I18n::tr("instances.drops.kind_mod")));
                    }
                    Refresh();
                };
                folderBtn->OnClick = [this] {
                    if (auto folder = Mods::folder(key, "mods"); !folder.empty()) {
                        std::error_code ec;
                        std::filesystem::create_directories(folder, ec);
                        Platform::open(folder);
                    }
                };
                rescanBtn->OnClick = [this] {
                    if (!ModManager::busy(key) && !Mods::of(key).loading) Mods::scan(key);
                    Refresh();
                };
                list->OnSelectionChanged = [this](int) { Refresh(); };
                list->OnDoubleClick = [this](int) {
                    if (canEditFiles()) {
                        toggleSelected();
                        Refresh();
                    }
                };
                list->OnRightClick = [this](int row, POINT screenPt) {
                    if (row >= 0 && row < (int) shownKeys.size() && !shownKeys[row].empty()) {
                        openContextMenu(shownKeys[row], screenPt);
                    }
                };
                list->OnHeaderClick = [this](int col) {
                    if (sortCol == col) {
                        if (sortAsc) sortAsc = false;
                        else sortCol = -1;
                    } else {
                        sortCol = col;
                        sortAsc = true;
                    }
                    list->SetSortIndicator(sortCol, sortAsc);
                    Refresh();
                };
                versionsBtn->OnClick = [this] {
                    auto chosen = selectedMods();
                    if (!ModManager::busy(key) && !Mods::of(key).loading && chosen.size() == 1) {
                        showModVersions(hostHwnd(), key, chosen[0]->info.file);
                        Refresh();
                    }
                };
                toggleBtn->OnClick = [this] {
                    if (canEditFiles()) {
                        toggleSelected();
                        Refresh();
                    }
                };
                removeBtn->OnClick = [this] {
                    if (canEditFiles()) {
                        removeSelected();
                        Refresh();
                    }
                };

                changesList->OnSelectionChanged = [this](int) { refreshChanges(); };
                addDepBtn->OnClick = [this] {
                    if (const auto* chosen = chosenChange(); chosen && !chosen->missing.empty()) {
                        ModManager::addProject(key, chosen->missing);
                        Refresh();
                    }
                };
                undoBtn->OnClick = [this] {
                    if (const auto* chosen = chosenChange(); chosen && chosen->change) {
                        ModManager::unstage(key, *chosen->change);
                        Refresh();
                    }
                };
                discardBtn->OnClick = [this] {
                    ModManager::discard(key);
                    Refresh();
                };
                applyBtn->OnClick = [this] {
                    const bool force = forceApplyActive();
                    ModManager::apply(key, force);
                    Refresh();
                };
                cancelBtn->OnClick = [this] {
                    ModManager::cancel(key);
                    cancelling = true;
                    Refresh();
                };
                contextMenu.OnCommand = [this](int cmd) { handleMenuCommand(cmd); };
            }

            void toggleSelected() {
                std::vector<std::filesystem::path> files;
                bool anyOn = false;
                for (const Mods::Mod* mod : selectedMods()) {
                    files.push_back(mod->info.file);
                    anyOn = anyOn || mod->info.enabled;
                }
                for (const auto& f : files) Mods::setEnabled(key, f, !anyOn);
            }

            void removeSelected() {
                std::vector<ResourceDeleteItem> items;
                for (const Mods::Mod* mod : selectedMods()) {
                    std::string name = ModManager::displayName(*mod);
                    if (name.empty()) name = mod->info.file_name;
                    items.push_back({std::move(name), mod->info.file});
                }
                if (items.empty()) return;
                deleteResourcesWithConfirm(
                        hostHwnd(), I18n::trw("ui.exui.instances.mods.delete_title"), items,
                        [this](const std::filesystem::path& path, bool perm) { return Mods::remove(key, path, perm); });
            }

            void handleDrop(HDROP drop) {
                std::vector<std::filesystem::path> files;
                UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
                for (UINT i = 0; i < count; ++i) {
                    UINT len = DragQueryFileW(drop, i, nullptr, 0);
                    std::wstring name(len, L'\0');
                    DragQueryFileW(drop, i, name.data(), len + 1);
                    if (looksLikeMod(name)) files.emplace_back(name);
                }
                DragFinish(drop);
                if (!canEditFiles()) return;
                if (files.empty()) {
                    message(hostHwnd(), I18n::trw("ui.exui.instances.mods.drop_no_mods"),
                            I18n::trw("ui.instances.page.mods"));
                    return;
                }
                Mods::add(key, files, "mods", std::string(I18n::tr("instances.drops.kind_mod")));
            }

            void openContextMenu(const std::string& rowKey, POINT screenPt) {
                const Mods::Mod* mod = nullptr;
                for (const auto& m : Mods::of(key).mods) {
                    if (modKeyOf(m.info.file) == rowKey) {
                        mod = &m;
                        break;
                    }
                }
                if (!mod) return;
                menuModFile = mod->info.file;

                const bool busy = ModManager::busy(key);
                const bool loading = Mods::of(key).loading;
                const bool editable = canEditFiles();
                const auto* change = ModManager::changeFor(key, mod->info.file);
                const auto* mr = ModManager::remote(*mod, Addons::Source::Modrinth);
                const auto* cf = ModManager::remote(*mod, Addons::Source::CurseForge);
                const bool known = mr != nullptr || cf != nullptr;
                const long long wiki = ModManager::wikiId(*mod);
                const bool hasHome = mod->info.homepage.starts_with("http");

                std::vector<exui::MenuItem> items;
                if (Features::enabled(Features::MOD_UPDATES)) {
                    items.push_back({CMD_VERSIONS, I18n::trw("ui.instances.mods.switch_version"), !busy && !loading});
                }
                if (change) {
                    items.push_back({CMD_UNDO_CHANGE, I18n::trw("ui.instances.mods.undo_change"), !busy});
                }
                if (known) {
                    items.push_back({CMD_DOWNLOADS, I18n::trw("ui.instances.mods.view_in_downloads"), true});
                }
                if (mr) {
                    items.push_back({CMD_MODRINTH, I18n::trwf("ui.downloads.view_on_site", "Modrinth"), true});
                }
                if (wiki > 0) {
                    items.push_back({CMD_MCMOD, I18n::trw("ui.instances.mods.view_on_mcmod"), true});
                }
                items.push_back({CMD_REVEAL, I18n::trw("common.reveal_in_folder"), true});
                if (hasHome) {
                    items.push_back({CMD_HOMEPAGE, I18n::trw("ui.instances.mods.open_homepage"), true});
                }
                items.push_back({0, L"", true, false, true});
                items.push_back({CMD_TOGGLE,
                                 I18n::trw(mod->info.enabled ? I18n::key("ui.exui.instances.mods.disable")
                                                             : I18n::key("ui.settings.game.patch.section.enable")),
                                 editable});
                items.push_back({CMD_DELETE, I18n::trw("common.delete"), editable});

                contextMenu.SetItems(std::move(items));
                contextMenu.Show(hostHwnd(), screenPt);
            }

            static Addons::Hit hitFromRemote(const Mods::Mod& mod, const ModManager::Remote& remote) {
                Addons::Hit hit;
                hit.id = remote.projectId;
                hit.title = ModManager::displayName(mod);
                if (const auto* proj = ModManager::project(remote.projectId)) {
                    hit.slug = proj->slug;
                    if (!proj->title.empty()) hit.title = proj->title;
                    hit.iconUrl = proj->iconUrl;
                }
                if (remote.source == Addons::Source::Modrinth) {
                    hit.pageUrl = "https://modrinth.com/mod/" + (hit.slug.empty() ? hit.id : hit.slug);
                } else if (!hit.slug.empty()) {
                    hit.pageUrl = "https://www.curseforge.com/minecraft/mc-mods/" + hit.slug;
                }
                return hit;
            }

            void handleMenuCommand(int cmd) {
                const Mods::Mod* mod = Mods::find(key, menuModFile);
                if (!mod) return;
                switch (cmd) {
                    case CMD_VERSIONS:
                        if (!ModManager::busy(key) && !Mods::of(key).loading) {
                            showModVersions(hostHwnd(), key, mod->info.file);
                        }
                        break;
                    case CMD_UNDO_CHANGE:
                        if (const auto* c = ModManager::changeFor(key, mod->info.file)) {
                            ModManager::unstage(key, *c);
                        }
                        break;
                    case CMD_DOWNLOADS: {
                        const auto* mr = ModManager::remote(*mod, Addons::Source::Modrinth);
                        const auto* cf = ModManager::remote(*mod, Addons::Source::CurseForge);
                        const auto* remote = mr ? mr : cf;
                        if (remote) {
                            Addons::Hit hit = hitFromRemote(*mod, *remote);
                            showDownloadProject(hostHwnd(), key, remote->source, Addons::Kind::Mod, hit);
                        }
                        break;
                    }
                    case CMD_MODRINTH:
                        if (const auto* mr = ModManager::remote(*mod, Addons::Source::Modrinth)) {
                            Addons::Hit hit = hitFromRemote(*mod, *mr);
                            if (!hit.pageUrl.empty()) Platform::openUrl(hit.pageUrl);
                        }
                        break;
                    case CMD_MCMOD:
                        if (long long wiki = ModManager::wikiId(*mod); wiki > 0) {
                            Platform::openUrl("https://www.mcmod.cn/class/" + std::to_string(wiki) + ".html");
                        }
                        break;
                    case CMD_REVEAL: Platform::reveal(mod->info.file); break;
                    case CMD_HOMEPAGE: Platform::openUrl(mod->info.homepage); break;
                    case CMD_TOGGLE:
                        if (canEditFiles()) toggleSelected();
                        break;
                    case CMD_DELETE:
                        if (canEditFiles()) removeSelected();
                        break;
                }
                Refresh();
            }

            void refreshChanges() {
                ModManager::Summary sum = ModManager::summary(key);
                if (!sum.busy) cancelling = false;
                const auto& changes = ModManager::changes(key);
                const auto& progress = ModManager::progress(key);

                LiveForm::Rows rows;
                std::vector<std::string> ids;
                pending.clear();
                for (const auto& change : changes) {
                    std::string id = change.file.empty() ? "project:" + change.projectId : "file:" + modKeyOf(change.file);
                    std::string ver = ModManager::changeDetail(change);
                    rows.push_back({Platform::widen(change.name), Platform::widen(ver),
                                    Platform::widen(Addons::sourceName(change.target.source))});
                    ids.push_back(id);
                    pending.push_back({std::move(id), change.name + " " + ver, change, {}});
                }
                for (size_t i = 0; i < sum.issues.size(); ++i) {
                    const auto& issue = sum.issues[i];
                    bool err = issue.severity == ModManager::Severity::Error;
                    std::string text = I18n::trf(err ? I18n::key("ui.exui.instances.mods.issue_error")
                                                     : I18n::key("ui.exui.instances.mods.issue_warning"),
                                                 issue.text);
                    rows.push_back({Platform::widen(text), L"", L""});
                    ids.push_back(std::string("issue:") + (err ? "e:" : "w:") + std::to_string(i) + ":" +
                                  issue.missingProject);
                    pending.push_back({ids.back(), text, {}, issue.missingProject});
                }
                if (progress.phase == ModManager::Phase::Failed) {
                    std::vector<std::string> problems{progress.error};
                    problems.insert(problems.end(), progress.problems.begin(), progress.problems.end());
                    for (const auto& p : problems) {
                        if (p.empty()) continue;
                        rows.push_back({I18n::trwf("ui.exui.instances.mods.issue_failed", p), L"", L""});
                        ids.push_back("fail:" + std::to_string(ids.size()));
                        pending.push_back({ids.back(), p, {}, {}});
                    }
                }
                changesList->SetEmptyText(I18n::trw("ui.exui.instances.mods.no_pending_changes"));
                if (rows != shownChanges || ids != changeKeys) {
                    std::string prevId;
                    int curRow = changesList->GetSelectedRow();
                    if (curRow >= 0 && curRow < (int) changeKeys.size()) prevId = changeKeys[curRow];
                    LiveForm::fill(*changesList, shownChanges, std::move(rows));
                    changeKeys = std::move(ids);
                    auto at = std::find(changeKeys.begin(), changeKeys.end(), prevId);
                    changesList->SetSelectedRow(!prevId.empty() && at != changeKeys.end() ? (int) (at - changeKeys.begin())
                                                                                          : -1);
                }
                changesGroup->SetCaption(I18n::trwf("ui.exui.instances.mods.pending_changes_count", changes.size()));

                const auto* chosen = chosenChange();
                const bool adding = chosen && !chosen->missing.empty() && ModManager::adding(key, chosen->missing);
                undoBtn->SetEnabled(!sum.busy && chosen && chosen->change.has_value());
                addDepBtn->SetEnabled(!sum.busy && chosen && !chosen->missing.empty() && !adding);
                addDepBtn->SetCaption(I18n::trw(adding ? I18n::key("common.adding")
                                                       : I18n::key("ui.instances.mods.add_dependency")));
                discardBtn->SetEnabled(!sum.busy);
                const bool gameRunning = Game::state(key) != Game::State::Idle;
                changesReady = sum.ready;
                changesForceReady = sum.forceReady;
                changesGameRunning = gameRunning;
                const bool captionChanged = updateApplyButton();
                cancelBtn->SetEnabled(sum.cancellable && !cancelling);
                cancelBtn->SetCaption(I18n::trw(cancelling ? I18n::key("common.cancelling") : I18n::key("common.cancel")));

                std::wstring st;
                if (sum.busy) {
                    st = I18n::trwf("ui.exui.instances.mods.phase_busy", ModManager::phaseText(progress.phase));
                } else if (sum.checking) {
                    st = I18n::trw("ui.exui.instances.mods.checking_deps");
                } else if (gameRunning) {
                    st = I18n::trw("instances.mod_manager.close_game_first");
                } else if (sum.errors) {
                    st = I18n::trwf(sum.errors == 1 ? I18n::key("ui.exui.instances.mods.errors_one")
                                                    : I18n::key("ui.exui.instances.mods.errors_other"),
                                    sum.errors);
                } else if (sum.warnings) {
                    st = I18n::trwf(sum.warnings == 1 ? I18n::key("ui.exui.instances.mods.warnings_one")
                                                      : I18n::key("ui.exui.instances.mods.warnings_other"),
                                    sum.warnings);
                }
                if (changeStatusLabel->GetCaption() != st) changeStatusLabel->SetCaption(st);
                changeStatusLabel->SetTooltipText(st);

                const bool known = std::isfinite(progress.fraction) && progress.fraction >= 0.0f;
                progressBar->SetIndeterminate(sum.busy && !known);
                int pos = known ? (int) (std::clamp(progress.fraction, 0.0f, 1.0f) * 1000.0f) : 0;
                if (progressBar->GetPosition() != pos) progressBar->SetPosition(pos);

                int nextShape = (int) sum.active | ((int) sum.busy << 1);
                if (nextShape != layoutShape || captionChanged) {
                    if (nextShape != layoutShape) {
                        layoutShape = nextShape;
                        showChangesPanel = sum.active;
                        changesBusy = sum.busy;
                    }
                    relayout();
                }
            }

            void relayout() {
                const int w = GetWidth(), h = GetHeight();
                if (w < 100 || h < 100) return;

                changesGroup->SetVisible(showChangesPanel);
                changesList->SetVisible(showChangesPanel);
                changeStatusLabel->SetVisible(showChangesPanel);
                for (auto* b : {addDepBtn, undoBtn, discardBtn, applyBtn}) {
                    b->SetVisible(showChangesPanel && !changesBusy);
                }
                cancelBtn->SetVisible(showChangesPanel && changesBusy);
                progressBar->SetVisible(showChangesPanel && changesBusy);

                using exui::Layout;
                const int origW =
                        std::max(72, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*originalCheck)) + 30);
                std::vector<Layout> rows{
                        Layout::Row({{*search, 0, 26}, {*filterCombo, 108, 26}, {*originalCheck, origW, 26},
                                     {*addBtn, btnW(addBtn, 60), 26}, {*folderBtn, btnW(folderBtn, 84), 26},
                                     {*rescanBtn, btnW(rescanBtn, 64), 26}},
                                    6, 28),
                        {*list},
                        Layout::Row({{*statusLabel, 0, 26}, {*versionsBtn, btnW(versionsBtn, 88), 28},
                                     {*toggleBtn, btnW(toggleBtn, 66), 28}, {*removeBtn, btnW(removeBtn, 64), 28}},
                                    6, 28),
                };

                if (showChangesPanel) {
                    Layout actions = changesBusy
                            ? Layout::Row({Layout::Column({{*changeStatusLabel, 16}, {*progressBar, 10}}, 4),
                                           {*cancelBtn, btnW(cancelBtn, 86), 28}},
                                          8, 30)
                            : Layout::Row({{*changeStatusLabel, 0, 26}, {*addDepBtn, btnW(addDepBtn, 92), 28},
                                           {*undoBtn, btnW(undoBtn, 72), 28}, {*discardBtn, btnW(discardBtn, 76), 28},
                                           {*applyBtn, btnW(applyBtn, 86), 28}},
                                          6, 28);
                    rows.push_back(Layout::Frame(*changesGroup,
                                                 Layout::Column({{*changesList, 105}, std::move(actions)}, 6),
                                                 {12, 22, 12, 10}));
                }

                Layout::Column(std::move(rows), 8).Apply({12, 10, w - 24, h - 20});

                const int avail = std::max(260, list->GetWidth() - 22);
                const int srcW = std::max(146, avail * 19 / 100);
                const int verW = std::max(96, avail * 14 / 100);
                const int nameW = std::max(150, avail * 27 / 100);
                const int stateW = std::max(90, avail * 18 / 100);
                list->SetColumnWidth(0, nameW);
                list->SetColumnWidth(1, verW);
                list->SetColumnWidth(2, srcW);
                list->SetColumnWidth(3, stateW);
                list->SetColumnWidth(4, std::max(90, avail - nameW - verW - srcW - stateW));

                if (showChangesPanel) {
                    const int cAvail = std::max(200, changesList->GetWidth() - 22);
                    changesList->SetColumnWidth(0, cAvail * 60 / 100);
                    changesList->SetColumnWidth(1, cAvail * 24 / 100);
                    changesList->SetColumnWidth(2, std::max(60, cAvail - cAvail * 84 / 100));
                }
            }
        };
    } // namespace

    std::shared_ptr<WorkbenchTab> createInstanceModsTab() {
        return std::make_shared<InstanceModsTab>();
    }
}
