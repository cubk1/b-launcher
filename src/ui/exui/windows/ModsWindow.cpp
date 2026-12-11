#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/ModsWindow.h"
#include "app/instances/Mods.h"
#include "app/instances/Instances.h"
#include "app/instances/ModManager.h"
#include "app/launch/Game.h"
#include "app/downloads/ModNames.h"
#include "app/system/Platform.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ListView.h"
#include "ui/exui/widgets/CheckRadio.h"
#include "ui/exui/widgets/ProgressBar.h"
#include "ui/exui/windows/Dialogs.h"
#include "ui/exui/windows/ModVersionsWindow.h"

#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>
#include <optional>
#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>
#include <vector>

namespace ForgottenMelody {

    namespace {
        using exui::ControlKind;

        // Keep the key across both disabled suffixes supported by the mod scanner.
        std::string keyOf(const std::filesystem::path& file) {
            std::filesystem::path enabled = file;
            if (b_launcher_base::modpack::is_disabled_file(file)) enabled.replace_extension();
            return b_launcher_base::path_to_utf8(enabled);
        }

        // What the default interface takes as a mod when files are dropped on it.
        bool looksLikeMod(const std::filesystem::path& file) {
            return Mods::acceptsDrop(b_launcher_base::path_to_utf8(file.filename()));
        }

        // The default interface's tags, in words.
        std::wstring stateOf(const Mods::Mod& mod) {
            std::wstring state;
            const std::wstring sep = I18n::trw("launch.crash.list_separator");
            auto add = [&state, &sep](const std::wstring& part) {
                if (!state.empty()) state += sep;
                state += part;
            };
            if (!mod.info.problem.empty()) {
                add(I18n::trwf("common.key_value", I18n::tr("ui.instances.mods.tag_unreadable"), mod.info.problem));
            }
            if (!mod.missing.empty()) {
                const I18n::key_id missingKey = mod.missing.size() == 1 ? I18n::key("ui.instances.mods.tag_missing_dep")
                                                                        : I18n::key("ui.instances.mods.tag_missing_deps");
                add(I18n::trwf("common.key_value", I18n::tr(missingKey),
                               b_launcher_base::join(mod.missing, std::string(I18n::tr("common.list_separator")))));
            }
            if (!mod.info.enabled) {
                add(I18n::trw("ui.instances.mods.tag_disabled"));
            }
            return state;
        }

        class ModsWindow : public SectionedForm {
        public:
            enum : uint32_t {
                PAGE = FIRST_CONTROL, LIST, STATUS, SEARCH_LABEL, SEARCH, ADD, FOLDER, RESCAN, HOMEPAGE, TOGGLE, REMOVE,
                ORIGINAL, WIKI, VERSIONS, CHANGES_GROUP, CHANGES, CHANGE_STATUS, PROGRESS, UNDO, ADD_DEPENDENCY,
                DISCARD, APPLY, CANCEL,
            };

            explicit ModsWindow(std::string instance) : key(std::move(instance)) {}

            bool create(HWND parent) {
                const exui::ControlSpec controls[] = {
                        {LIST, ControlKind::List, {}}, {STATUS, ControlKind::Label, {}},
                        {SEARCH_LABEL, ControlKind::Label, {}}, {SEARCH, ControlKind::Edit, {}},
                        {ADD, ControlKind::Button, {}}, {FOLDER, ControlKind::Button, {}},
                        {RESCAN, ControlKind::Button, {}}, {HOMEPAGE, ControlKind::Button, {}},
                        {TOGGLE, ControlKind::Button, {}}, {REMOVE, ControlKind::Button, {}},
                        {ORIGINAL, ControlKind::Check, {}}, {WIKI, ControlKind::Button, {}},
                        {VERSIONS, ControlKind::Button, {}},
                        {CHANGES_GROUP, ControlKind::Group, {}}, {CHANGES, ControlKind::List, {}},
                        {CHANGE_STATUS, ControlKind::Label, {}}, {PROGRESS, ControlKind::Progress, {}},
                        {UNDO, ControlKind::Button, {}}, {ADD_DEPENDENCY, ControlKind::Button, {}},
                        {DISCARD, ControlKind::Button, {}}, {APPLY, ControlKind::Button, {}},
                        {CANCEL, ControlKind::Button, {}},
                };
                const auto* entry = Instances::find(key);
                const std::wstring title = I18n::trw("ui.instances.page.mods");
                Frame frame;
                frame.width = 960;
                frame.height = 680;
                frame.top = 65;
                frame.bottom = 625;
                frame.listWidth = 0;
                frame.done = I18n::trw("common.close_action");
                if (!entry || !createFrame(parent, title, Platform::widen(entry->info.id), {{title, PAGE}}, frame)) return false;
                AddControls(controls);
                for (const auto& control : controls) MoveInto(PAGE, {control.id});
                auto& list = Control<exui::ListView>(LIST);
                list.SetSingleSelection(false);
                list.InsertColumn({}, 210); list.InsertColumn({}, 115); list.InsertColumn({}, 165);
                list.InsertColumn({}, 220); list.InsertColumn({}, 175);
                auto& changes = Control<exui::ListView>(CHANGES);
                changes.InsertColumn({}, 555); changes.InsertColumn({}, 165); changes.InsertColumn({}, 120);
                Control<exui::Label>(STATUS).SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                Control<exui::Label>(CHANGE_STATUS).SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                Control<exui::ProgressBar>(PROGRESS).SetRange(0, 1000);
                Control<exui::EditBox>(SEARCH).OnTextChanged = [this](const std::wstring&) { refresh(); };
                applyLanguage();
                DragAcceptFiles(GetHwnd(), TRUE);
                // Like the default interface, the folder is read again on the way in.
                if (!ModManager::busy(key)) Mods::scan(key);
                showSection(0);
                startRefreshing();
                return true;
            }

        protected:
            void OnLanguageChanged() override {
                applyLanguage();
                shown.clear();
                shownChanges.clear();
                refresh();
                InvalidateBackground();
            }

            void refresh() override {
                const auto* entry = Instances::find(key);
                if (!entry) { CloseWindow(); return; }
                setSubject(Platform::widen(entry->info.id));
                ModManager::prepare(key);
                const Mods::List& mods = Mods::of(key);
                bool namesReady = ModManager::namesReady(mods);
                bool busy = ModManager::busy(key);
                bool loadingNames = !namesReady && !hasListedMods;
                std::string query = trimmed(Text(SEARCH));
                Rows rows;
                std::vector<std::string> keys;
                int enabled = 0, lacking = 0;
                bool identifying = ModManager::identifying(key, Addons::Source::Modrinth) ||
                        ModManager::identifying(key, Addons::Source::CurseForge);
                for (const auto& mod : mods.mods) {
                    enabled += mod.info.enabled;
                    lacking += !mod.missing.empty();
                    if (loadingNames || !ModManager::matches(mod, query)) continue;
                    std::string name = ModManager::displayName(mod);
                    if (name.empty()) name = mod.info.file_name;
                    std::wstring version = Platform::widen(mod.info.version);
                    if (const auto* change = ModManager::changeFor(key, mod.info.file)) version += L" → " + Platform::widen(change->target.number);
                    std::wstring sources;
                    for (auto source : {Addons::Source::Modrinth, Addons::Source::CurseForge}) {
                        if (ModManager::remote(mod, source)) {
                            if (!sources.empty()) sources += L" / ";
                            sources += Platform::widen(Addons::sourceName(source));
                        }
                    }
                    if (sources.empty()) {
                        sources = I18n::trw(identifying ? I18n::key("ui.exui.instances.mods.identifying")
                                                        : I18n::key("ui.exui.instances.mods.unidentified"));
                    }
                    rows.push_back({Platform::widen(name), version, sources, stateOf(mod), Platform::widen(mod.info.file_name)});
                    keys.push_back(keyOf(mod.info.file));
                    hasListedMods = true;
                }
                if (rows.empty()) {
                    const I18n::key_id emptyKey = loadingNames ? I18n::key("ui.exui.instances.mods.loading_names")
                            : !mods.mods.empty()               ? I18n::key("ui.settings.keys.popover.no_matching_mods")
                            : mods.loading                     ? I18n::key("common.loading")
                                                               : I18n::key("ui.instances.mods.empty");
                    rows.push_back({I18n::trw(emptyKey), L"", L"", L"", L""}); keys.emplace_back();
                }
                fill(Control<exui::ListView>(LIST), shown, shownKeys, std::move(rows), std::move(keys));
                std::wstring status;
                if (mods.loading) {
                    status = I18n::trw("ui.instances.mods.loading");
                } else {
                    std::string counts = I18n::trf("ui.instances.mods.counts", mods.mods.size(), enabled);
                    if (lacking) {
                        counts += I18n::trf(lacking == 1 ? I18n::key("ui.instances.mods.counts_missing_one")
                                                         : I18n::key("ui.instances.mods.counts_missing_other"),
                                            lacking);
                    }
                    status = I18n::utf8_to_wide(counts);
                }
                UpdateText(STATUS, status);
                FindControl(STATUS)->SetTooltipText(status);
                SetChecked(ORIGINAL, ModNames::original());
                auto chosen = selected();
                bool anyOn = std::any_of(chosen.begin(), chosen.end(), [](const auto* mod) { return mod->info.enabled; });
                UpdateText(TOGGLE, I18n::trw(anyOn || chosen.empty() ? I18n::key("ui.exui.instances.mods.disable")
                                                                     : I18n::key("ui.settings.game.patch.section.enable")));
                FindControl(TOGGLE)->SetEnabled(canEditFiles() && !chosen.empty());
                FindControl(REMOVE)->SetEnabled(canEditFiles() && !chosen.empty());
                FindControl(ADD)->SetEnabled(canEditFiles());
                FindControl(RESCAN)->SetEnabled(!busy && !mods.loading);
                FindControl(HOMEPAGE)->SetEnabled(chosen.size() == 1 && chosen[0]->info.homepage.starts_with("http"));
                FindControl(WIKI)->SetEnabled(chosen.size() == 1 && ModManager::wikiId(*chosen[0]) > 0);
                FindControl(VERSIONS)->SetEnabled(!busy && !mods.loading && chosen.size() == 1);
                bool accept = canEditFiles();
                if (accept != acceptsDrops) { acceptsDrops = accept; DragAcceptFiles(GetHwnd(), accept); }
                refreshChanges();
            }

            LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp) override {
                if (msg == WM_DROPFILES) {
                    dropped((HDROP) wp);
                    return 0;
                }
                return LiveForm::HandleMessage(msg, wp, lp);
            }

            // The mods are scanned again and renamed under a dialog, so files rather than mods are kept across one.
            void OnAction(uint32_t id) override {
                if (id < FIRST_CONTROL) { SectionedForm::OnAction(id); return; }
                switch (id) {
                    case ADD: {
                        if (!canEditFiles()) break;
                        std::wstring title = I18n::trw("ui.instances.mods.add_dialog_title");
                        std::wstring filter = I18n::trw("ui.instances.mods.add_dialog_filter");
                        std::vector<std::filesystem::path> files = Platform::pickFiles(
                                Mods::folder(key, "mods"), title.c_str(), filter.c_str(), L"*.jar");
                        if (canEditFiles()) Mods::add(key, files, "mods", std::string(I18n::tr("instances.drops.kind_mod")));
                        break;
                    }
                    case FOLDER:
                        if (std::filesystem::path folder = Mods::folder(key, "mods"); !folder.empty()) {
                            std::error_code error;
                            std::filesystem::create_directories(folder, error);
                            Platform::open(folder);
                        }
                        break;
                    case RESCAN: if (!ModManager::busy(key) && !Mods::of(key).loading) Mods::scan(key); break;
                    case HOMEPAGE:
                        if (std::vector<const Mods::Mod*> chosen = selected(); chosen.size() == 1) {
                            Platform::openUrl(chosen[0]->info.homepage);
                        }
                        break;
                    case ORIGINAL: ModNames::setOriginal(Checked(ORIGINAL)); break;
                    case WIKI:
                        if (auto chosen = selected(); chosen.size() == 1) {
                            auto wiki = ModManager::wikiId(*chosen[0]);
                            if (wiki > 0) Platform::openUrl("https://www.mcmod.cn/class/" + std::to_string(wiki) + ".html");
                        }
                        break;
                    case VERSIONS:
                        if (auto chosen = selected(); !ModManager::busy(key) && !Mods::of(key).loading && chosen.size() == 1) {
                            auto file = chosen[0]->info.file;
                            showModVersions(GetHwnd(), key, file);
                        }
                        break;
                    case UNDO:
                    case ADD_DEPENDENCY:
                    case DISCARD:
                    case APPLY:
                    case CANCEL: changeAction(id); break;
                    case TOGGLE: if (canEditFiles()) toggle(); break;
                    case REMOVE: if (canEditFiles()) remove(); break;
                }
                refresh();
            }

            void OnSelection(uint32_t, int) override {
                refresh();
            }

        private:
            struct PendingRow {
                std::string id, text;
                std::optional<ModManager::Change> change;
                std::string missing;
            };
            std::string key;
            Rows shownChanges;
            std::vector<std::string> changeKeys;
            std::vector<PendingRow> pending;
            int layoutShape = -1;
            bool acceptsDrops = true, cancelling = false, hasListedMods = false;

            void applyLanguage() {
                const auto* entry = Instances::find(key);
                const std::wstring title = I18n::trw("ui.instances.page.mods");
                retranslateFrame(title, entry ? Platform::widen(entry->info.id) : L"", {{title, L""}},
                                 I18n::trw("common.close_action"));
                UpdateText(SEARCH_LABEL, I18n::trw("ui.panel.popup.search"));
                UpdateText(ADD, I18n::trw("common.add"));
                UpdateText(FOLDER, I18n::trw("common.open_folder"));
                UpdateText(RESCAN, I18n::trw("common.refresh"));
                UpdateText(HOMEPAGE, I18n::trw("system.features.section_home"));
                UpdateText(REMOVE, I18n::trw("common.delete"));
                UpdateText(ORIGINAL, I18n::trw("ui.settings.launcher.mod_names_original"));
                UpdateText(WIKI, I18n::trw("ui.exui.instances.mods.wiki"));
                UpdateText(VERSIONS, I18n::trw("ui.instances.mods.switch_version"));
                UpdateText(UNDO, I18n::trw("ui.instances.mods.undo_change"));
                UpdateText(DISCARD, I18n::trw("ui.exui.instances.mods.discard_all"));
                UpdateText(APPLY, I18n::trw("ui.instances.mods.changes_apply"));
                FindControl(SEARCH)->SetTooltipText(I18n::trw("ui.exui.instances.mods.search_tooltip"));
                FindControl(FOLDER)->SetTooltipText(I18n::trw("ui.exui.instances.mods.folder_tooltip"));
                FindControl(HOMEPAGE)->SetTooltipText(I18n::trw("ui.instances.mods.open_homepage"));
                FindControl(REMOVE)->SetTooltipText(I18n::trw("ui.exui.instances.mods.remove_tooltip"));
                auto& list = Control<exui::ListView>(LIST);
                list.SetColumnTitle(0, I18n::trw("common.name"));
                list.SetColumnTitle(1, I18n::trw("common.version"));
                list.SetColumnTitle(2, I18n::trw("common.source"));
                list.SetColumnTitle(3, I18n::trw("common.status"));
                list.SetColumnTitle(4, I18n::trw("ui.downloads.graph.row_file"));
                auto& changes = Control<exui::ListView>(CHANGES);
                changes.SetColumnTitle(0, I18n::trw("ui.exui.instances.mods.col_item_or_issue"));
                changes.SetColumnTitle(1, I18n::trw("common.version"));
                changes.SetColumnTitle(2, I18n::trw("common.source"));
            }

            bool canEditFiles() const {
                return Instances::find(key) && !ModManager::busy(key) && !Mods::of(key).loading && Game::state(key) == Game::State::Idle;
            }

            const PendingRow* chosenChange() const {
                std::string id = selectedKey(Control<exui::ListView>(CHANGES), changeKeys);
                if (id.empty()) return nullptr;
                for (const auto& row : pending) if (row.id == id) return &row;
                return nullptr;
            }

            void layout(bool changes, bool busy) {
                int shape = (int) changes | ((int) busy << 1);
                if (shape == layoutShape) return;
                layoutShape = shape;
                for (uint32_t id : {CHANGES_GROUP, CHANGES, CHANGE_STATUS}) FindControl(id)->SetVisible(changes);
                for (uint32_t id : {ADD_DEPENDENCY, UNDO, DISCARD, APPLY}) FindControl(id)->SetVisible(changes && !busy);
                FindControl(CANCEL)->SetVisible(busy);
                FindControl(PROGRESS)->SetVisible(busy);
                using exui::Layout;
                std::vector<Layout> rows{
                        Layout::Row({cell(SEARCH_LABEL, 50), cell(SEARCH), cell(ORIGINAL, 88), cell(ADD, 65), cell(FOLDER, 100), cell(RESCAN, 72)}, 8, 30),
                        cell(LIST),
                        Layout::Row({cell(STATUS), cell(HOMEPAGE, 84), cell(WIKI, 64), cell(VERSIONS, 114), cell(TOGGLE, 72), cell(REMOVE, 70)}, 8, 30),
                };
                if (changes) {
                    Layout actions = busy ? Layout::Row({Layout::Column({cell(CHANGE_STATUS, 18), cell(PROGRESS, 8)}, 4), cell(CANCEL, 104)}, 10, 32)
                            : Layout::Row({cell(CHANGE_STATUS), cell(ADD_DEPENDENCY, 118), cell(UNDO, 102), cell(DISCARD, 96), cell(APPLY, 110)}, 8, 32);
                    rows.push_back(group(CHANGES_GROUP, {cell(CHANGES, 130), std::move(actions)}, {15, 24, 15, 12}, 8));
                }
                Layout::Column(std::move(rows), 10).Apply({15, 10, FindControl(PAGE)->GetWidth() - 30, FindControl(PAGE)->GetHeight() - 20});
            }

            void refreshChanges() {
                ModManager::Summary sum = ModManager::summary(key);
                if (!sum.busy) cancelling = false;
                const auto& changes = ModManager::changes(key);
                const auto& progress = ModManager::progress(key);
                Rows rows;
                std::vector<std::string> ids;
                pending.clear();
                for (const auto& change : changes) {
                    std::string id = change.file.empty() ? "project:" + change.projectId : "file:" + keyOf(change.file);
                    std::string version = ModManager::changeDetail(change);
                    rows.push_back({Platform::widen(change.name), Platform::widen(version), Platform::widen(Addons::sourceName(change.target.source))});
                    ids.push_back(id);
                    pending.push_back({std::move(id), change.name + " " + version, change, {}});
                }
                for (size_t issueIndex = 0; issueIndex < sum.issues.size(); issueIndex++) {
                    const auto& issue = sum.issues[issueIndex];
                    bool error = issue.severity == ModManager::Severity::Error;
                    std::string text = I18n::trf(error ? I18n::key("ui.exui.instances.mods.issue_error")
                                                       : I18n::key("ui.exui.instances.mods.issue_warning"),
                                                 issue.text);
                    rows.push_back({Platform::widen(text), {}, {}});
                    ids.push_back(std::string("issue:") + (error ? "err:" : "warn:") + std::to_string(issueIndex) +
                                  ":" + issue.missingProject);
                    pending.push_back({ids.back(), text, {}, issue.missingProject});
                }
                if (progress.phase == ModManager::Phase::Failed) {
                    std::vector<std::string> problems{progress.error};
                    problems.insert(problems.end(), progress.problems.begin(), progress.problems.end());
                    for (const auto& problem : problems) {
                        if (problem.empty()) continue;
                        rows.push_back({I18n::trwf("ui.exui.instances.mods.issue_failed", problem), {}, {}});
                        ids.push_back("failure:" + std::to_string(ids.size()));
                        pending.push_back({ids.back(), problem, {}, {}});
                    }
                }
                if (rows.empty()) { rows.push_back({I18n::trw("ui.exui.instances.mods.no_pending_changes"), {}, {}}); ids.emplace_back(); }
                fill(Control<exui::ListView>(CHANGES), shownChanges, changeKeys, std::move(rows), std::move(ids));
                UpdateText(CHANGES_GROUP, I18n::trwf("ui.exui.instances.mods.pending_changes_count", changes.size()));
                const auto* chosen = chosenChange();
                FindControl(CHANGES)->SetTooltipText(chosen ? Platform::widen(chosen->text) : L"");
                bool adding = chosen && !chosen->missing.empty() && ModManager::adding(key, chosen->missing);
                FindControl(UNDO)->SetEnabled(!sum.busy && chosen && chosen->change.has_value());
                FindControl(ADD_DEPENDENCY)->SetEnabled(!sum.busy && chosen && !chosen->missing.empty() && !adding);
                UpdateText(ADD_DEPENDENCY, I18n::trw(adding ? I18n::key("ui.exui.instances.mods.adding_dependency")
                                                            : I18n::key("ui.instances.mods.add_dependency")));
                FindControl(DISCARD)->SetEnabled(!sum.busy);
                bool game = Game::state(key) != Game::State::Idle;
                FindControl(APPLY)->SetEnabled(sum.ready && !game);
                FindControl(CANCEL)->SetEnabled(sum.cancellable && !cancelling);
                UpdateText(CANCEL, I18n::trw(cancelling ? I18n::key("ui.exui.instances.mods.cancelling")
                                                        : I18n::key("common.cancel")));
                std::wstring status;
                if (sum.busy) {
                    status = I18n::trwf("ui.exui.instances.mods.phase_busy", ModManager::phaseText(progress.phase));
                } else if (sum.checking) {
                    status = I18n::trw("ui.exui.instances.mods.checking_deps");
                } else if (game) {
                    status = I18n::trw("instances.mod_manager.close_game_first");
                } else if (sum.errors) {
                    status = I18n::trwf(sum.errors == 1 ? I18n::key("ui.exui.instances.mods.errors_one")
                                                        : I18n::key("ui.exui.instances.mods.errors_other"),
                                        sum.errors);
                } else if (sum.warnings) {
                    status = I18n::trwf(sum.warnings == 1 ? I18n::key("ui.exui.instances.mods.warnings_one")
                                                          : I18n::key("ui.exui.instances.mods.warnings_other"),
                                        sum.warnings);
                }
                UpdateText(CHANGE_STATUS, status);
                FindControl(CHANGE_STATUS)->SetTooltipText(status);
                auto& bar = Control<exui::ProgressBar>(PROGRESS);
                bool known = std::isfinite(progress.fraction) && progress.fraction >= 0;
                bar.SetIndeterminate(sum.busy && !known);
                int position = known ? (int) (std::clamp(progress.fraction, 0.0f, 1.0f) * 1000) : 0;
                if (bar.GetPosition() != position) bar.SetPosition(position);
                layout(sum.active, sum.busy);
            }

            void changeAction(uint32_t id) {
                refreshChanges();
                if (!FindControl(id)->IsEnabled()) return;
                const auto* chosen = chosenChange();
                if (id == UNDO && chosen && chosen->change) {
                    auto change = *chosen->change;
                    ModManager::unstage(key, change);
                } else if (id == ADD_DEPENDENCY && chosen && !chosen->missing.empty()) {
                    auto project = chosen->missing;
                    ModManager::addProject(key, project);
                } else if (id == DISCARD) ModManager::discard(key);
                else if (id == APPLY) ModManager::apply(key);
                else if (id == CANCEL) { ModManager::cancel(key); cancelling = true; }
            }

            Rows shown;
            // The mod of each row; empty for the row that says there is none.
            std::vector<std::string> shownKeys;

            std::vector<const Mods::Mod*> selected() const {
                std::vector<std::string> keys = selectedKeys(Control<exui::ListView>(LIST), shownKeys);
                std::vector<const Mods::Mod*> chosen;
                for (const Mods::Mod& mod : Mods::of(key).mods) {
                    if (std::find(keys.begin(), keys.end(), keyOf(mod.info.file)) != keys.end()) {
                        chosen.push_back(&mod);
                    }
                }
                return chosen;
            }

            // Turns all chosen mods off while any of them is on, and on otherwise.
            void toggle() {
                std::vector<std::filesystem::path> files;
                bool anyOn = false;
                for (const Mods::Mod* mod : selected()) {
                    files.push_back(mod->info.file);
                    anyOn = anyOn || mod->info.enabled;
                }
                for (const std::filesystem::path& file : files) {
                    Mods::setEnabled(key, file, !anyOn);
                }
            }

            void remove() {
                std::vector<std::filesystem::path> files;
                std::string name;
                for (const Mods::Mod* mod : selected()) {
                    files.push_back(mod->info.file);
                    name = mod->info.name.empty() ? mod->info.file_name : mod->info.name;
                }
                if (files.empty()) {
                    return;
                }
                std::wstring question = files.size() == 1
                        ? I18n::trwf("ui.exui.instances.mods.delete_confirm_one", name)
                        : I18n::trwf("ui.exui.instances.mods.delete_confirm_many", files.size());
                if (message(GetHwnd(), question, I18n::trw("ui.instances.page.mods"), exui::MsgBoxButtons::OkCancel,
                            {I18n::trw("common.cancel"), I18n::trw("common.delete")}) != 0) {
                    return;
                }
                if (!canEditFiles()) return;
                for (const std::filesystem::path& file : files) {
                    Deletion::Outcome outcome = Mods::remove(key, file);
                    if (!outcome.ok) {
                        message(GetHwnd(), I18n::trwf("ui.exui.instances.delete_failed", outcome.reason),
                                I18n::trw("ui.exui.instances.mods.delete_title"));
                    }
                }
            }

            void dropped(HDROP drop) {
                std::vector<std::filesystem::path> files;
                UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
                for (UINT i = 0; i < count; i++) {
                    UINT length = DragQueryFileW(drop, i, nullptr, 0);
                    std::wstring name(length, L'\0');
                    DragQueryFileW(drop, i, name.data(), length + 1);
                    if (looksLikeMod(name)) {
                        files.emplace_back(name);
                    }
                }
                DragFinish(drop);
                if (!canEditFiles()) return;
                if (files.empty()) {
                    message(GetHwnd(), I18n::trw("ui.exui.instances.mods.drop_no_mods"), I18n::trw("ui.instances.page.mods"));
                    return;
                }
                Mods::add(key, files, "mods", std::string(I18n::tr("instances.drops.kind_mod")));
            }
        };
    }

    void showMods(HWND parent, const std::string& instanceKey) {
        ModsWindow window(instanceKey);
        if (window.create(parent)) {
            runModal(window);
        }
    }
}
