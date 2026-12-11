#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/InstanceWorkbenchPanels.h"
#include "app/downloads/Addons.h"
#include "app/downloads/Projects.h"
#include "app/instances/Instances.h"
#include "app/instances/PackUpdates.h"
#include "app/launch/Game.h"
#include "app/system/Platform.h"
#include "ui/exui/Layout.h"
#include "ui/exui/widgets/Button.h"
#include "ui/exui/widgets/ComboBox.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ListView.h"
#include "ui/exui/widgets/ProgressBar.h"
#include "ui/exui/widgets/TreeView.h"
#include "ui/exui/windows/DeleteConfirm.h"
#include "ui/exui/windows/Dialogs.h"

#include <core/base/i18n.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace ForgottenMelody {

    namespace {
        constexpr Gdiplus::ARGB MUTED = 0x96000000;
        constexpr Gdiplus::ARGB ADD_INK = 0xFF1A6FB5;
        constexpr Gdiplus::ARGB UPDATE_INK = 0xFF425466;
        constexpr Gdiplus::ARGB REMOVE_INK = 0xFFB52C28;
        constexpr Gdiplus::ARGB MODIFIED_INK = 0xFFB56A00;
        constexpr Gdiplus::ARGB ERROR_INK = 0xFFB52C28;

        bool isRelease(const Addons::Version& v) { return v.type.empty() || v.type == "release"; }

        std::string versionLabel(const Addons::Version& v) { return v.number.empty() ? v.name : v.number; }

        const Addons::Version* newestVersion(const Addons::Versions& versions, const PackUpdates::Origin& origin) {
            bool stable = true;
            for (const auto& v : versions.list) {
                if (v.id == origin.version) stable = isRelease(v);
            }
            const Addons::Version* best = nullptr;
            for (const auto& v : versions.list) {
                if ((!stable || isRelease(v)) && (best == nullptr || v.published > best->published)) {
                    best = &v;
                }
            }
            return best;
        }

        const Addons::Version* findVersion(const Addons::Versions& versions, const std::string& id) {
            for (const auto& v : versions.list) {
                if (v.id == id) return &v;
            }
            return nullptr;
        }

        bool isKeepable(const PackUpdates::Item& item) { return item.modified || item.extra; }

        std::string joinList(const std::vector<std::string>& parts) {
            std::string out;
            const std::string_view sep = I18n::tr("common.list_separator");
            for (const auto& p : parts) {
                if (!out.empty()) out.append(sep);
                out += p;
            }
            return out;
        }

        int btnW(const exui::Widget* w, int minW) {
            if (!w) return minW;
            return std::max(minW, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*w)) + 20);
        }

        struct DiffNode {
            std::string name;
            std::string path;
            std::optional<PackUpdates::Item> item;
            std::map<std::string, DiffNode> dirs;
            std::map<std::string, DiffNode> files;
            int totalChanges = 0;
            uint64_t bytes = 0;
            std::vector<std::string> keepablePaths;
        };

        void tallyNode(DiffNode& node, const PackUpdates::Item& item) {
            node.bytes += item.change == PackUpdates::Change::Remove ? 0 : item.bytes;
            node.totalChanges++;
            if (isKeepable(item)) node.keepablePaths.push_back(item.path);
        }

        class InstancePackUpdateTab : public WorkbenchTab {
        public:
            InstancePackUpdateTab() {
                m_paints = false;

                // Top toolbar (origin bound)
                versionLabelW = &Add<exui::Label>();
                versionCombo = &Add<exui::ComboBox>();
                restoreBtn = &Add<exui::Button>();
                retryBtn = &Add<exui::Button>();
                applyBtn = &Add<exui::Button>();

                // Summary / info strip
                summaryLabel = &Add<exui::Label>();
                summaryLabel->SetTextColor(MUTED);
                summaryLabel->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                downloadNoteLabel = &Add<exui::Label>();
                downloadNoteLabel->SetAlignment(Gdiplus::StringAlignmentFar, Gdiplus::StringAlignmentCenter);
                downloadNoteLabel->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

                // Diff tree
                diffTree = &Add<exui::TreeView>();
                diffTree->SetRowHeight(24);
                diffTree->SetVisible(false);

                // Steps progress view
                stepsPanel = &Add<exui::Panel>();
                stepsPanel->SetVisible(false);
                stepBar = &stepsPanel->Add<exui::ProgressBar>();
                stepBar->SetRange(0, 1000);
                stepsList = &stepsPanel->Add<exui::ListView>();
                stepsList->InsertColumn(L"", 300);
                stepsList->InsertColumn(L"", 100);
                stepsList->InsertColumn(L"", 110);

                // Identification view
                identifyPanel = &Add<exui::Panel>();
                identifyPanel->SetVisible(false);
                identifyStatus = &identifyPanel->Add<exui::Label>();
                identifyStatus->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                identifyRetryBtn = &identifyPanel->Add<exui::Button>();
                identifyChooseBtn = &identifyPanel->Add<exui::Button>();
                candidateList = &identifyPanel->Add<exui::ListView>();
                candidateList->InsertColumn(L"", 240);
                candidateList->InsertColumn(L"", 140);
                candidateList->InsertColumn(L"", 180);

                // Centered status message
                centerLabel = &Add<exui::Label>();
                centerLabel->SetAlignment(Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter);
                centerLabel->SetTextColor(MUTED);
                centerLabel->SetMultiline(true);
                centerLabel->SetVisible(false);

                wireEvents();
                ApplyLanguage();
            }

            void SetInstance(const std::string& instanceKey) override {
                if (key == instanceKey) return;
                key = instanceKey;
                chosenId.clear();
                restoring = false;
                wantPlan = true;
                builtSerial = 0;
                kept.clear();
                shownVersionLabels.clear();
                versionIds.clear();
                shownCandidates.clear();
                shownSteps.clear();
                if (!PackUpdates::running() || PackUpdates::state().instanceKey != key) {
                    PackUpdates::reset();
                }
            }

            void OnActivated() override {
                if (key.empty()) return;
                if (PackUpdates::origin(key) == nullptr && PackUpdates::identifiable(key)) {
                    const auto& idState = PackUpdates::identification();
                    if (idState.instanceKey != key) {
                        PackUpdates::identify(key);
                    }
                } else if (PackUpdates::origin(key) != nullptr) {
                    if (!PackUpdates::running() && PackUpdates::state().instanceKey != key) {
                        wantPlan = true;
                    }
                }
            }

            bool ShowBadge() const override {
                if (key.empty()) return false;
                const PackUpdates::Origin* origin = PackUpdates::origin(key);
                if (!origin) return false;
                const Addons::Versions& versions = Addons::versions(origin->source, origin->project);
                if (versions.status != Addons::Status::Ready) return false;
                const Addons::Version* latest = newestVersion(versions, *origin);
                return latest != nullptr && latest->id != origin->version;
            }

            bool CanClose() override {
                if (PackUpdates::running() && PackUpdates::state().instanceKey == key) {
                    HWND owner = GetWindow() ? GetWindow()->GetHwnd() : nullptr;
                    return message(owner, I18n::trw("ui.exui.workbench.pack_update.close_confirm"),
                                   I18n::trw("ui.exui.workbench.tab.pack_update"), exui::MsgBoxButtons::OkCancel,
                                   {I18n::trw("common.cancel"), I18n::trw("common.close_action")}) == 0;
                }
                return true;
            }

            void Refresh() override {
                const Instances::Entry* entry = Instances::find(key);
                if (!entry) return;

                const PackUpdates::Origin* origin = PackUpdates::origin(key);
                if (origin == nullptr) {
                    setToolbarVisible(false);
                    diffTree->SetVisible(false);
                    stepsPanel->SetVisible(false);
                    if (!PackUpdates::identifiable(key)) {
                        identifyPanel->SetVisible(false);
                        centerLabel->SetVisible(true);
                        centerLabel->SetTextColor(MUTED);
                        centerLabel->SetCaption(I18n::trw("ui.exui.workbench.pack_update.not_tracked"));
                        return;
                    }
                    centerLabel->SetVisible(false);
                    identifyPanel->SetVisible(true);
                    refreshIdentify();
                    return;
                }

                identifyPanel->SetVisible(false);
                setToolbarVisible(true);
                refreshOrigin(*entry, *origin);
            }

            void ApplyLanguage() override {
                versionLabelW->SetCaption(I18n::trw("ui.exui.workbench.pack_update.target_version"));
                restoreBtn->SetCaption(I18n::trw("ui.instances.pack_update.restore_original"));
                retryBtn->SetCaption(I18n::trw("common.retry"));
                identifyRetryBtn->SetCaption(I18n::trw("ui.exui.workbench.pack_update.identify_again"));
                identifyChooseBtn->SetCaption(I18n::trw("ui.exui.workbench.pack_update.bind_selected"));

                diffTree->SetColumns(I18n::trw("common.name"), I18n::trw("ui.instances.pack_update.col_change"), 136,
                                     I18n::trw("common.size"), 78);
                stepsList->SetColumnTitle(0, I18n::trw("ui.exui.downloads.progress.col_item"));
                stepsList->SetColumnTitle(1, I18n::trw("common.status"));
                stepsList->SetColumnTitle(2, I18n::trw("ui.exui.downloads.progress.col_progress"));
                candidateList->SetColumnTitle(0, I18n::trw("instances.installer.part_modpack"));
                candidateList->SetColumnTitle(1, I18n::trw("common.version"));
                candidateList->SetColumnTitle(2, I18n::trw("common.details"));
                shownVersionLabels.clear();
                builtSerial = 0;
                relayout();
            }

        protected:
            void OnBoundsChanged() override { relayout(); }

        private:
            std::string key;
            std::string chosenId;
            bool wantPlan = true;
            bool wasApplying = false;
            bool restoring = false;
            bool suppressCombo = false;

            uint64_t builtSerial = 0;
            DiffNode diffRoot;
            std::set<std::string> kept;
            std::vector<std::vector<std::string>> nodeKeepables;
            std::vector<std::string> nodePaths;

            std::vector<std::string> versionIds;
            std::vector<std::wstring> shownVersionLabels;
            LiveForm::Rows shownCandidates, shownSteps;

            exui::Label *versionLabelW = nullptr, *summaryLabel = nullptr, *downloadNoteLabel = nullptr;
            exui::ComboBox* versionCombo = nullptr;
            exui::Button *restoreBtn = nullptr, *retryBtn = nullptr, *applyBtn = nullptr;
            exui::TreeView* diffTree = nullptr;

            exui::Panel* stepsPanel = nullptr;
            exui::ProgressBar* stepBar = nullptr;
            exui::ListView* stepsList = nullptr;

            exui::Panel* identifyPanel = nullptr;
            exui::Label* identifyStatus = nullptr;
            exui::Button *identifyRetryBtn = nullptr, *identifyChooseBtn = nullptr;
            exui::ListView* candidateList = nullptr;

            exui::Label* centerLabel = nullptr;

            void setToolbarVisible(bool visible) {
                versionLabelW->SetVisible(visible);
                versionCombo->SetVisible(visible);
                restoreBtn->SetVisible(visible);
                applyBtn->SetVisible(visible);
                summaryLabel->SetVisible(visible);
                downloadNoteLabel->SetVisible(visible);
                if (!visible) retryBtn->SetVisible(false);
            }

            void wireEvents() {
                versionCombo->OnSelectionChanged = [this](int idx) {
                    if (suppressCombo || idx < 0 || idx >= (int) versionIds.size()) return;
                    if (versionIds[idx] != chosenId || restoring) {
                        chosenId = versionIds[idx];
                        restoring = false;
                        wantPlan = true;
                        Refresh();
                    }
                };
                restoreBtn->OnClick = [this] {
                    if (const PackUpdates::Origin* origin = PackUpdates::origin(key)) {
                        restoring = true;
                        chosenId = origin->version;
                        wantPlan = true;
                        Refresh();
                    }
                };
                retryBtn->OnClick = [this] {
                    if (const PackUpdates::Origin* origin = PackUpdates::origin(key)) {
                        const auto& versions = Addons::versions(origin->source, origin->project);
                        if (versions.status == Addons::Status::Failed) {
                            Addons::refreshVersions(origin->source, origin->project);
                        } else {
                            wantPlan = true;
                        }
                        Refresh();
                    }
                };
                applyBtn->OnClick = [this] {
                    const bool mine = PackUpdates::state().instanceKey == key;
                    if (PackUpdates::running() && mine) {
                        PackUpdates::cancel();
                    } else if (mine && PackUpdates::state().phase == PackUpdates::Phase::Planned) {
                        PackUpdates::apply(kept);
                    }
                    Refresh();
                };
                diffTree->OnCheckToggled = [this](int nodeIdx, exui::TreeView::CheckState) {
                    if (PackUpdates::running()) return;
                    if (nodeIdx < 0 || nodeIdx >= (int) nodeKeepables.size()) return;
                    const auto& paths = nodeKeepables[nodeIdx];
                    if (paths.empty()) return;
                    size_t on = 0;
                    for (const auto& p : paths) on += kept.contains(p) ? 1 : 0;
                    const bool keepAll = on != paths.size();
                    for (const auto& p : paths) {
                        if (keepAll) kept.insert(p);
                        else kept.erase(p);
                    }
                    syncDiffTreeChecks();
                    Refresh();
                };

                identifyRetryBtn->OnClick = [this] {
                    PackUpdates::identify(key);
                    Refresh();
                };
                identifyChooseBtn->OnClick = [this] {
                    int row = candidateList->GetSelectedRow();
                    const auto& idState = PackUpdates::identification();
                    if (idState.instanceKey == key && row >= 0 && row < (int) idState.candidates.size()) {
                        PackUpdates::choose((size_t) row);
                        Refresh();
                    }
                };
                candidateList->OnSelectionChanged = [this](int) { Refresh(); };
                candidateList->OnDoubleClick = [this](int row) {
                    const auto& idState = PackUpdates::identification();
                    if (idState.instanceKey == key && row >= 0 && row < (int) idState.candidates.size()) {
                        PackUpdates::choose((size_t) row);
                        Refresh();
                    }
                };
            }

            void refreshIdentify() {
                using PackUpdates::Search;
                const auto& search = PackUpdates::identification();
                if (search.instanceKey != key) {
                    PackUpdates::identify(key);
                }
                const bool busy = search.phase == Search::Running || search.phase == Search::Binding ||
                        search.instanceKey != key;
                std::wstring st;
                Gdiplus::ARGB stColor = MUTED;
                if (busy) {
                    st = I18n::trw(search.phase == Search::Binding
                                           ? I18n::key("ui.instances.pack_update.identifying_binding")
                                           : I18n::key("ui.instances.pack_update.identifying_searching"));
                } else if (search.phase == Search::Failed) {
                    st = I18n::trwf("ui.instances.pack_update.identify_failed", search.error);
                    stColor = ERROR_INK;
                } else if (search.candidates.empty()) {
                    st = I18n::trw("ui.instances.pack_update.identify_not_found");
                } else {
                    st = I18n::trw("ui.instances.pack_update.identify_caption");
                }
                identifyStatus->SetCaption(st);
                identifyStatus->SetTextColor(stColor);
                identifyStatus->SetTooltipText(st);

                LiveForm::Rows rows;
                if (search.instanceKey == key) {
                    for (const auto& c : search.candidates) {
                        std::string match = I18n::trf(c.total == 1
                                                              ? I18n::key("ui.instances.pack_update.candidate_match_one")
                                                              : I18n::key("ui.instances.pack_update.candidate_match_other"),
                                                      Addons::sourceName(c.source), c.matched, c.total);
                        rows.push_back({Platform::widen(c.title), Platform::widen(c.version), Platform::widen(match)});
                    }
                }
                candidateList->SetEmptyText(busy ? st : I18n::trw("ui.instances.pack_update.identify_not_found"));
                LiveForm::fill(*candidateList, shownCandidates, std::move(rows));
                identifyRetryBtn->SetEnabled(!busy);
                int sel = candidateList->GetSelectedRow();
                identifyChooseBtn->SetEnabled(!busy && search.instanceKey == key && sel >= 0 &&
                                              sel < (int) search.candidates.size());
            }

            bool hasPendingChanges(const PackUpdates::Summary& summary) const {
                if (summary.loadersChanged) return true;
                return std::any_of(summary.items.begin(), summary.items.end(), [&](const PackUpdates::Item& item) {
                    return !isKeepable(item) || !kept.contains(item.path);
                });
            }

            uint64_t calcDownloadBytes(const PackUpdates::Summary& summary) const {
                uint64_t bytes = summary.bytes;
                for (const auto& item : summary.items) {
                    if (item.modified && item.change != PackUpdates::Change::Remove && !kept.contains(item.path)) {
                        bytes += item.bytes;
                    }
                }
                return bytes;
            }

            void rebuildDiffTree(const PackUpdates::State& state) {
                diffRoot = DiffNode{};
                kept.clear();
                builtSerial = state.serial;
                for (const auto& item : state.summary.items) {
                    if (!state.restore && item.modified && item.change == PackUpdates::Change::Remove) {
                        kept.insert(item.path);
                    }
                    DiffNode* at = &diffRoot;
                    tallyNode(*at, item);
                    size_t start = 0;
                    for (;;) {
                        size_t slash = item.path.find('/', start);
                        if (slash == std::string::npos) {
                            std::string name = item.path.substr(start);
                            DiffNode& leaf = at->files[name];
                            leaf.name = name;
                            leaf.path = item.path;
                            leaf.item = item;
                            tallyNode(leaf, item);
                            break;
                        }
                        std::string dirName = item.path.substr(start, slash - start);
                        DiffNode& dir = at->dirs[dirName];
                        dir.name = dirName;
                        dir.path = item.path.substr(0, slash);
                        tallyNode(dir, item);
                        at = &dir;
                        start = slash + 1;
                    }
                }
                pushDiffNodes(false);
            }

            exui::TreeView::CheckState checkStateOf(const std::vector<std::string>& paths) const {
                size_t on = 0;
                for (const auto& p : paths) on += kept.contains(p) ? 1 : 0;
                if (on == 0) return exui::TreeView::CheckState::Unchecked;
                if (on == paths.size()) return exui::TreeView::CheckState::Checked;
                return exui::TreeView::CheckState::Partial;
            }

            std::wstring statusTextForItem(const PackUpdates::Item& item, Gdiplus::ARGB& color) const {
                I18n::key_id kindKey = item.modified ? I18n::key("ui.instances.pack_update.kind_modified")
                        : item.change == PackUpdates::Change::Add ? I18n::key("ui.instances.pack_update.kind_added")
                        : item.change == PackUpdates::Change::Update ? I18n::key("ui.instances.pack_update.kind_updated")
                                                                     : I18n::key("ui.instances.pack_update.kind_removed");
                color = item.modified                                ? MODIFIED_INK
                        : item.change == PackUpdates::Change::Add    ? ADD_INK
                        : item.change == PackUpdates::Change::Update ? UPDATE_INK
                                                                     : REMOVE_INK;
                if (isKeepable(item) && kept.contains(item.path)) {
                    return I18n::trwf("common.paren_note", I18n::tr(kindKey),
                                      I18n::tr("ui.instances.pack_update.col_keep"));
                }
                return I18n::trw(kindKey);
            }

            void flattenDiff(const DiffNode& parent, int parentIdx, std::vector<exui::TreeView::Node>& out) {
                for (const auto& [name, dir] : parent.dirs) {
                    const int idx = (int) out.size();
                    exui::TreeView::Node n;
                    n.parentIndex = parentIdx;
                    n.isFolder = true;
                    n.expanded = (parentIdx < 0);
                    n.label = Platform::widen(dir.name);
                    n.checkable = !dir.keepablePaths.empty();
                    if (n.checkable) n.check = checkStateOf(dir.keepablePaths);
                    n.status = I18n::trwf("ui.exui.workbench.pack_update.folder_changes", dir.totalChanges);
                    n.statusColor = MUTED;
                    n.detail = dir.bytes > 0 ? Platform::widen(formatBytesShort(dir.bytes)) : L"";
                    out.push_back(std::move(n));
                    nodeKeepables.push_back(dir.keepablePaths);
                    nodePaths.push_back(dir.path);
                    flattenDiff(dir, idx, out);
                }
                for (const auto& [name, file] : parent.files) {
                    const auto& item = *file.item;
                    exui::TreeView::Node n;
                    n.parentIndex = parentIdx;
                    n.isFolder = false;
                    n.label = Platform::widen(file.name);
                    n.checkable = isKeepable(item);
                    if (n.checkable) n.check = checkStateOf(file.keepablePaths);
                    n.status = statusTextForItem(item, n.statusColor);
                    n.detail = (item.change != PackUpdates::Change::Remove && item.bytes > 0)
                            ? Platform::widen(formatBytesShort(item.bytes))
                            : L"";
                    out.push_back(std::move(n));
                    nodeKeepables.push_back(file.keepablePaths);
                    nodePaths.push_back(file.path);
                }
            }

            void pushDiffNodes(bool preserveScroll) {
                std::vector<exui::TreeView::Node> nodes;
                nodeKeepables.clear();
                nodePaths.clear();
                flattenDiff(diffRoot, -1, nodes);
                diffTree->SetNodes(std::move(nodes), preserveScroll);
            }

            void syncDiffTreeChecks() {
                const auto& existing = diffTree->GetNodes();
                if (existing.size() != nodeKeepables.size()) return;
                std::vector<exui::TreeView::Node> updated = existing;
                // Re-sync checkmarks and kept labels in-place without collapsing folders or losing scroll!
                for (size_t i = 0; i < updated.size(); ++i) {
                    if (updated[i].checkable) {
                        updated[i].check = checkStateOf(nodeKeepables[i]);
                    }
                    if (!updated[i].isFolder && !nodePaths[i].empty()) {
                        for (const auto& item : PackUpdates::state().summary.items) {
                            if (item.path == nodePaths[i]) {
                                updated[i].status = statusTextForItem(item, updated[i].statusColor);
                                break;
                            }
                        }
                    }
                }
                diffTree->SetNodes(std::move(updated), true);
            }

            void refreshSteps() {
                auto steps = PackUpdates::steps();
                if (steps.empty()) {
                    steps.push_back({std::string(I18n::tr("ui.instances.pack_update.step_prepare")),
                                     PackUpdates::StepState::Active});
                }
                LiveForm::Rows rows;
                bool activeKnown = false;
                float activeFrac = 0.0f;
                for (const auto& step : steps) {
                    std::wstring st;
                    std::wstring prog;
                    if (step.state == PackUpdates::StepState::Done) {
                        st = I18n::trw("instances.installer.detail_done");
                        if (step.total > 0) prog = std::to_wstring(step.total) + L" / " + std::to_wstring(step.total);
                    } else if (step.state == PackUpdates::StepState::Active) {
                        st = I18n::trw("common.loading");
                        if (step.total > 0) {
                            activeKnown = true;
                            activeFrac = std::clamp((float) step.done / (float) step.total, 0.0f, 1.0f);
                            prog = std::to_wstring(step.done) + L" / " + std::to_wstring(step.total);
                        }
                    } else {
                        st = I18n::trw("ui.exui.downloads.progress.not_started");
                    }
                    rows.push_back({Platform::widen(step.label), st, prog});
                }
                LiveForm::fill(*stepsList, shownSteps, std::move(rows));
                stepBar->SetIndeterminate(!activeKnown);
                if (activeKnown) stepBar->SetPosition((int) (activeFrac * 1000.0f));
            }

            void refreshOrigin(const Instances::Entry& entry, const PackUpdates::Origin& origin) {
                const Addons::Versions& versions = Addons::versions(origin.source, origin.project);
                const bool applying = PackUpdates::running();
                if (wasApplying && !applying) {
                    restoring = false;
                    wantPlan = true;
                }
                wasApplying = applying;

                const bool ready = versions.status == Addons::Status::Ready && !versions.list.empty();
                if (ready) {
                    std::vector<std::wstring> labels;
                    std::vector<std::string> ids;
                    std::set<std::string> used;
                    for (const auto& v : versions.list) {
                        std::string lbl = versionLabel(v);
                        if (!isRelease(v)) {
                            lbl += I18n::trf("common.paren_suffix",
                                             I18n::tr(v.type == "alpha"
                                                              ? I18n::key("instances.mod_manager.channel_alpha")
                                                              : I18n::key("instances.mod_manager.channel_beta")));
                        }
                        if (v.id == origin.version) {
                            lbl += I18n::trf("common.paren_suffix", I18n::tr("common.current"));
                        }
                        std::string unique = lbl;
                        for (int n = 2; used.contains(unique); ++n) unique = lbl + " " + std::to_string(n);
                        used.insert(unique);
                        labels.push_back(Platform::widen(unique));
                        ids.push_back(v.id);
                    }
                    if (!restoring && findVersion(versions, chosenId) == nullptr) {
                        const Addons::Version* best = newestVersion(versions, origin);
                        chosenId = best ? best->id : versions.list.front().id;
                        wantPlan = true;
                    }
                    if (labels != shownVersionLabels || ids != versionIds) {
                        shownVersionLabels = labels;
                        versionIds = ids;
                        suppressCombo = true;
                        versionCombo->SetItems(labels);
                        suppressCombo = false;
                    }
                    auto it = std::find(versionIds.begin(), versionIds.end(), chosenId);
                    int selIdx = it != versionIds.end() ? (int) (it - versionIds.begin()) : -1;
                    if (versionCombo->GetSelectedIndex() != selIdx) {
                        suppressCombo = true;
                        versionCombo->SetSelectedIndex(selIdx);
                        suppressCombo = false;
                    }
                }

                if (restoring && wantPlan && !applying) {
                    wantPlan = false;
                    PackUpdates::restore(key);
                } else if (ready && wantPlan && !applying) {
                    wantPlan = false;
                    const Addons::Version* v = findVersion(versions, chosenId);
                    if (!v || v->file() == nullptr) PackUpdates::reset();
                    else PackUpdates::plan(key, *v);
                }

                const auto& state = PackUpdates::state();
                const bool mine = state.instanceKey == key;
                const bool here = applying && mine;
                const bool planned = state.phase == PackUpdates::Phase::Planned && mine;
                if (mine && (state.phase == PackUpdates::Phase::Planned || (applying && state.phase == PackUpdates::Phase::Applying)) &&
                    builtSerial != state.serial) {
                    rebuildDiffTree(state);
                }

                versionCombo->SetEnabled(ready && !applying);
                restoreBtn->SetEnabled(!applying && !restoring);

                const bool gameBusy = Game::state(key) != Game::State::Idle;
                const bool actionable = planned && hasPendingChanges(state.summary);
                applyBtn->SetCaption(I18n::trw(here        ? I18n::key("common.cancel")
                                               : restoring ? I18n::key("common.restore")
                                                           : I18n::key("ui.instances.pack_update.action_change")));
                applyBtn->SetEnabled(here || (!applying && actionable && !gameBusy));

                const bool showRetry = (versions.status == Addons::Status::Failed) ||
                        (mine && state.phase == PackUpdates::Phase::Failed && !applying);
                const bool retryChanged = retryBtn->IsVisible() != showRetry;
                retryBtn->SetVisible(showRetry);
                if (retryChanged) relayout();

                // Summary & download size strip
                std::wstring leftSummary;
                if (planned && state.summary.loadersChanged) {
                    std::vector<std::string> parts;
                    if (state.summary.minecraft != entry.info.minecraft_version) {
                        parts.push_back("Minecraft " + state.summary.minecraft);
                    }
                    parts.insert(parts.end(), state.summary.loaders.begin(), state.summary.loaders.end());
                    if (!parts.empty()) {
                        leftSummary = I18n::trwf("ui.instances.pack_update.will_switch_to", joinList(parts));
                    }
                }
                if (leftSummary.empty()) {
                    std::string originText = std::string(Addons::sourceName(origin.source));
                    if (!origin.versionName.empty()) {
                        originText = I18n::trf("common.paren_note", origin.versionName, originText);
                    }
                    leftSummary = Platform::widen(originText);
                }
                if (summaryLabel->GetCaption() != leftSummary) summaryLabel->SetCaption(leftSummary);
                summaryLabel->SetTooltipText(leftSummary);

                std::wstring rightNote;
                if (here) {
                    rightNote = Platform::widen(PackUpdates::progress());
                } else if (applying) {
                    rightNote = I18n::trw("ui.instances.pack_update.other_instance_busy_short");
                } else if (gameBusy) {
                    rightNote = I18n::trw("ui.instances.pack_update.game_running");
                } else if (planned && actionable) {
                    rightNote = I18n::trwf("ui.instances.pack_update.download_size",
                                           formatBytesShort(calcDownloadBytes(state.summary)));
                }
                if (downloadNoteLabel->GetCaption() != rightNote) downloadNoteLabel->SetCaption(rightNote);

                // Main content switch
                auto showCenter = [&](std::wstring text, Gdiplus::ARGB color = MUTED) {
                    diffTree->SetVisible(false);
                    stepsPanel->SetVisible(false);
                    centerLabel->SetVisible(true);
                    centerLabel->SetTextColor(color);
                    if (centerLabel->GetCaption() != text) centerLabel->SetCaption(text);
                };

                if (versions.status == Addons::Status::Loading) {
                    showCenter(I18n::trw("ui.instances.pack_update.loading_versions"));
                } else if (versions.status == Addons::Status::Failed) {
                    showCenter(I18n::trwf("ui.instances.pack_update.versions_failed", versions.error), ERROR_INK);
                } else if (versions.list.empty()) {
                    showCenter(I18n::trw("ui.instances.pack_update.no_versions"));
                } else if (applying && !mine) {
                    showCenter(I18n::trw("ui.instances.pack_update.other_instance_busy"));
                } else if (!mine || state.phase == PackUpdates::Phase::Idle) {
                    showCenter(I18n::trw(wantPlan ? I18n::key("common.preparing")
                                                  : I18n::key("downloads.pack_contents.no_downloadable_file")));
                } else if (state.phase == PackUpdates::Phase::Planning || state.phase == PackUpdates::Phase::Applying) {
                    diffTree->SetVisible(false);
                    centerLabel->SetVisible(false);
                    stepsPanel->SetVisible(true);
                    refreshSteps();
                } else if (state.phase == PackUpdates::Phase::Failed) {
                    showCenter(I18n::trwf("ui.instances.pack_update.compare_failed", state.error), ERROR_INK);
                } else if (state.summary.items.empty()) {
                    const bool same = chosenId == origin.version;
                    const I18n::key_id msgKey = state.summary.loadersChanged
                            ? I18n::key("ui.instances.pack_update.empty_loaders_only")
                            : state.restore ? I18n::key("ui.instances.pack_update.empty_already_original")
                            : same          ? I18n::key("ui.instances.pack_update.empty_up_to_date")
                                            : I18n::key("ui.instances.pack_update.empty_no_changes");
                    showCenter(I18n::trw(msgKey));
                } else {
                    centerLabel->SetVisible(false);
                    stepsPanel->SetVisible(false);
                    diffTree->SetVisible(true);
                }
            }

            void relayout() {
                const int w = GetWidth(), h = GetHeight();
                if (w < 100 || h < 100) return;

                using exui::Layout;
                const int pad = 12;
                const int innerW = w - pad * 2;
                const int verLblW =
                        std::max(56, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*versionLabelW)) + 8);
                std::vector<Layout> topRow{
                        {*versionLabelW, verLblW, 26},
                        {*versionCombo, 0, 26},
                        {*restoreBtn, btnW(restoreBtn, 108), 28},
                };
                if (retryBtn->IsVisible()) topRow.push_back({*retryBtn, btnW(retryBtn, 64), 28});
                topRow.push_back({*applyBtn, btnW(applyBtn, 72), 28});
                Layout::Row(std::move(topRow), 6).Apply({pad, 10, innerW, 28});

                Layout::Row({{*summaryLabel, 0, 22}, {*downloadNoteLabel, 180, 22}}, 8)
                        .Apply({pad, 44, innerW, 22});

                const int bodyY = 72;
                const int bodyH = std::max(80, h - bodyY - 12);
                diffTree->SetBounds(pad, bodyY, innerW, bodyH);
                centerLabel->SetBounds(pad + 16, bodyY, std::max(60, innerW - 32), bodyH);

                stepsPanel->SetBounds(pad, bodyY, innerW, bodyH);
                stepBar->SetBounds(0, 0, innerW, 16);
                stepsList->SetBounds(0, 24, innerW, std::max(40, bodyH - 24));
                const int sAvail = std::max(160, innerW - 20);
                stepsList->SetColumnWidth(0, sAvail * 58 / 100);
                stepsList->SetColumnWidth(1, sAvail * 20 / 100);
                stepsList->SetColumnWidth(2, std::max(60, sAvail - sAvail * 78 / 100));

                identifyPanel->SetBounds(pad, 10, innerW, std::max(80, h - 22));
                const int ih = identifyPanel->GetHeight();
                Layout::Row({{*identifyStatus, 0, 26},
                             {*identifyRetryBtn, btnW(identifyRetryBtn, 84), 28},
                             {*identifyChooseBtn, btnW(identifyChooseBtn, 84), 28}},
                            6)
                        .Apply({0, 0, innerW, 28});
                candidateList->SetBounds(0, 36, innerW, std::max(40, ih - 36));
                const int cAvail = std::max(180, innerW - 20);
                candidateList->SetColumnWidth(0, cAvail * 44 / 100);
                candidateList->SetColumnWidth(1, cAvail * 24 / 100);
                candidateList->SetColumnWidth(2, std::max(80, cAvail - cAvail * 68 / 100));
            }
        };
    } // namespace

    std::shared_ptr<WorkbenchTab> createInstancePackUpdateTab() {
        return std::make_shared<InstancePackUpdateTab>();
    }
}
