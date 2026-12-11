#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/InstanceWorkbenchPanels.h"
#include "app/instances/Installer.h"
#include "app/instances/Instances.h"
#include "app/instances/LoaderSelection.h"
#include "app/system/Catalog.h"
#include "app/system/Platform.h"
#include "ui/exui/Layout.h"
#include "ui/exui/widgets/Button.h"
#include "ui/exui/widgets/ComboBox.h"
#include "ui/exui/widgets/GroupBox.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ListView.h"
#include "ui/exui/widgets/ProgressBar.h"
#include "ui/exui/widgets/ScrollPanel.h"
#include "ui/exui/windows/Dialogs.h"

#include <core/base/i18n.hpp>
#include <core/instance/loader_editor.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace ForgottenMelody {

    namespace {
        namespace blb = b_launcher_base;
        using blb::install::loader_type;

        constexpr Gdiplus::ARGB MUTED = 0x96000000;
        constexpr int MAX_ROWS = 10;

        std::map<loader_type, std::string> loadersOf(const Instances::Entry& entry) {
            std::map<loader_type, std::string> out;
            for (const auto& loader : entry.info.loaders) out[loader.type] = loader.version;
            return out;
        }

        std::string loaderLabelOf(const std::string& coreName) {
            if (auto type = blb::install::parse_loader_type(coreName)) {
                return Installer::loaderName(*type);
            }
            return coreName;
        }

        std::wstring dayOf(const std::string& time) {
            return Platform::widen(time.size() >= 10 ? time.substr(0, 10) : time);
        }

        std::string clockOf(double seconds) {
            int whole = std::max(0, (int) seconds);
            char text[16];
            std::snprintf(text, sizeof(text), "%d:%02d", whole / 60, whole % 60);
            return text;
        }

        int btnW(const exui::Widget* w, int minW) {
            if (!w) return minW;
            return std::max(minW, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*w)) + 20);
        }

        class InstanceLoadersTab : public WorkbenchTab {
        public:
            InstanceLoadersTab() {
                m_paints = false;

                // Setup view (scrollable)
                setupScroll = &Add<exui::ScrollPanel>(0, 0, 100, 100);
                auto& content = setupScroll->GetContent();
                loadersGroup = &content.Add<exui::GroupBox>();
                gameLabel = &content.Add<exui::Label>(0, 0, 0, 0, L"Minecraft");
                gameValue = &content.Add<exui::Label>();
                for (int i = 0; i < MAX_ROWS; ++i) {
                    RowWidgets row;
                    row.name = &content.Add<exui::Label>();
                    row.combo = &content.Add<exui::ComboBox>();
                    row.note = &content.Add<exui::Label>();
                    row.note->SetTextColor(MUTED);
                    row.note->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                    row.name->SetVisible(false);
                    row.combo->SetVisible(false);
                    row.note->SetVisible(false);
                    row.combo->OnSelectionChanged = [this, i](int idx) {
                        if (suppressSelect || i >= (int) types.size() || idx < 0) return;
                        if (idx == 0 || idx > (int) versions[i].size()) {
                            selection.remove(types[i]);
                        } else {
                            selection.select(types[i], versions[i][idx - 1]);
                        }
                        Refresh();
                    };
                    rows.push_back(row);
                }

                // Locked / unsupported message
                unavailableLabel = &Add<exui::Label>();
                unavailableLabel->SetAlignment(Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter);
                unavailableLabel->SetTextColor(MUTED);
                unavailableLabel->SetVisible(false);

                // Progress view
                progressPanel = &Add<exui::Panel>();
                progressPanel->SetVisible(false);
                progActivity = &progressPanel->Add<exui::Label>();
                progActivity->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                progElapsed = &progressPanel->Add<exui::Label>();
                progElapsed->SetTextColor(MUTED);
                progElapsed->SetAlignment(Gdiplus::StringAlignmentFar, Gdiplus::StringAlignmentCenter);
                progBar = &progressPanel->Add<exui::ProgressBar>();
                progBar->SetRange(0, 100);
                progList = &progressPanel->Add<exui::ListView>();
                progList->InsertColumn(L"", 180);
                progList->InsertColumn(L"", 84);
                progList->InsertColumn(L"", 300);

                // Footer strip
                statusLabel = &Add<exui::Label>();
                statusLabel->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                refreshBtn = &Add<exui::Button>();
                applyBtn = &Add<exui::Button>();

                refreshBtn->OnClick = [this] {
                    for (loader_type t : types) Catalog::refreshLoader(t, selection.minecraft());
                    readLoaders();
                    Refresh();
                };
                applyBtn->OnClick = [this] {
                    if (!started) {
                        Installer::startModify(key, selection.requests());
                        started = Installer::running();
                        reloadAfterInstall = started;
                    } else if (!ended) {
                        if (Installer::running()) {
                            cancelled = true;
                            Installer::cancel();
                        }
                    } else {
                        dismissProgress();
                        started = false;
                    }
                    Refresh();
                };

                ApplyLanguage();
            }

            void SetInstance(const std::string& instanceKey) override {
                if (key == instanceKey) return;
                key = instanceKey;
                if (!started) {
                    original.clear();
                    minecraft.clear();
                    readFailed = false;
                    readingLoaders = false;
                    needsLoad = true;
                    layoutCount = -1;
                    if (const Instances::Entry* entry = Instances::find(key)) {
                        minecraft = entry->info.minecraft_version;
                        original = loadersOf(*entry);
                        selection.reset(minecraft, original);
                        gameValue->SetCaption(Platform::widen(minecraft));
                    }
                }
            }

            void OnActivated() override {
                if (needsLoad && !key.empty()) {
                    needsLoad = false;
                    readLoaders();
                }
            }

            bool CanClose() override {
                if (started && Installer::running()) {
                    HWND owner = GetWindow() ? GetWindow()->GetHwnd() : nullptr;
                    return message(owner, I18n::trw("ui.exui.workbench.loaders.close_confirm"),
                                   I18n::trw("ui.instances.page.edit_loaders"), exui::MsgBoxButtons::OkCancel,
                                   {I18n::trw("common.cancel"), I18n::trw("common.close_action")}) == 0;
                }
                return true;
            }

            void Refresh() override {
                const Instances::Entry* entry = Instances::find(key);
                if (!entry && !started) return;

                if (started) {
                    refreshProgress();
                }
                const bool changing = started && (Installer::running() || ended);
                if (changing) {
                    setupScroll->SetVisible(false);
                    unavailableLabel->SetVisible(false);
                    progressPanel->SetVisible(true);
                    refreshBtn->SetVisible(false);
                    statusLabel->SetCaption(L"");
                    statusLabel->SetTooltipText(L"");
                    applyBtn->SetCaption(I18n::trw(ended ? I18n::key("common.back") : I18n::key("common.cancel")));
                    applyBtn->SetEnabled(true);
                    relayout();
                    return;
                }

                progressPanel->SetVisible(false);
                if (!entry) return;

                if (entry->info.loader_edit_locked || entry->info.minecraft_version.empty()) {
                    setupScroll->SetVisible(false);
                    unavailableLabel->SetVisible(true);
                    unavailableLabel->SetCaption(
                            I18n::trw(entry->info.loader_edit_locked
                                              ? I18n::key("ui.exui.instances.loaders.locked_message")
                                              : I18n::key("ui.exui.instances.loaders.unknown_game_version")));
                    refreshBtn->SetVisible(false);
                    applyBtn->SetVisible(false);
                    statusLabel->SetCaption(L"");
                    return;
                }

                unavailableLabel->SetVisible(false);
                setupScroll->SetVisible(true);
                refreshBtn->SetVisible(true);
                applyBtn->SetVisible(true);

                if (needsLoad) {
                    needsLoad = false;
                    readLoaders();
                }
                if (reloadAfterInstall && !Installer::running()) {
                    reloadAfterInstall = false;
                    readLoaders();
                }
                if (entry->info.minecraft_version != minecraft) {
                    minecraft = entry->info.minecraft_version;
                    original = loadersOf(*entry);
                    selection.reset(minecraft, original);
                    gameValue->SetCaption(Platform::widen(minecraft));
                }

                const bool busy = Installer::running() || readingLoaders || readFailed;
                refreshRows(!busy);

                std::wstring problem;
                if (readingLoaders) {
                    problem = I18n::trw("ui.instances.new.reading_loaders");
                } else if (readFailed) {
                    problem = I18n::trw("ui.exui.instances.loaders.read_failed");
                } else if (busy) {
                    problem = I18n::trw("ui.instances.new.wait_install");
                } else if (selection.chosen() == original && entry->info.valid) {
                    problem = I18n::trw("ui.instances.new.no_changes");
                }
                if (statusLabel->GetCaption() != problem) statusLabel->SetCaption(problem);
                statusLabel->SetTooltipText(problem);
                applyBtn->SetCaption(I18n::trw("common.apply"));
                applyBtn->SetEnabled(problem.empty());
                refreshBtn->SetEnabled(!Installer::running() && !readingLoaders);
            }

            void ApplyLanguage() override {
                loadersGroup->SetCaption(I18n::trw("ui.instances.new.loaders"));
                refreshBtn->SetCaption(I18n::trw("ui.downloads.java.refresh"));
                refreshBtn->SetTooltipText(I18n::trw("ui.exui.instances.loaders.refresh_tooltip"));
                applyBtn->SetCaption(I18n::trw("common.apply"));
                progList->SetColumnTitle(0, I18n::trw("ui.exui.downloads.progress.col_item"));
                progList->SetColumnTitle(1, I18n::trw("ui.exui.downloads.progress.col_progress"));
                progList->SetColumnTitle(2, I18n::trw("common.details"));
                shownProgRows.clear();
                layoutCount = -1;
                relayout();
            }

        protected:
            void OnBoundsChanged() override { relayout(); }

        private:
            struct RowWidgets {
                exui::Label* name = nullptr;
                exui::ComboBox* combo = nullptr;
                exui::Label* note = nullptr;
            };

            std::string key, minecraft;
            std::map<loader_type, std::string> original;
            LoaderSelection selection;
            std::vector<loader_type> types;
            std::vector<std::vector<std::string>> versions;
            std::vector<std::vector<std::wstring>> shownOptions;
            bool suppressSelect = false;

            bool started = false;
            bool watching = false;
            bool ended = false;
            bool cancelled = false;
            bool readingLoaders = false;
            bool reloadAfterInstall = false;
            bool readFailed = false;
            bool needsLoad = true;
            int layoutCount = -1;

            std::vector<Installer::Part> parts;
            std::string activity, error;
            double elapsed = 0.0;
            LiveForm::Rows shownProgRows;
            std::shared_ptr<int> lifetime = std::make_shared<int>(0);

            exui::ScrollPanel* setupScroll = nullptr;
            exui::GroupBox* loadersGroup = nullptr;
            exui::Label *gameLabel = nullptr, *gameValue = nullptr, *unavailableLabel = nullptr;
            std::vector<RowWidgets> rows;

            exui::Panel* progressPanel = nullptr;
            exui::Label *progActivity = nullptr, *progElapsed = nullptr;
            exui::ProgressBar* progBar = nullptr;
            exui::ListView* progList = nullptr;

            exui::Label* statusLabel = nullptr;
            exui::Button *refreshBtn = nullptr, *applyBtn = nullptr;

            void dismissProgress() {
                ended = cancelled = false;
                parts.clear();
                error.clear();
                shownProgRows.clear();
            }

            void readLoaders() {
                if (readingLoaders || key.empty()) return;
                readingLoaders = true;
                readFailed = false;
                std::weak_ptr<int> alive = lifetime;
                std::string targetKey = key;
                Instances::readLoaders(targetKey, [this, alive, targetKey](auto result) {
                    if (alive.expired() || key != targetKey) return;
                    readingLoaders = false;
                    if (!result) {
                        readFailed = true;
                        return;
                    }
                    std::map<loader_type, std::string> current;
                    for (const auto& loader : *result) current[loader.type] = loader.version;
                    if (selection.chosen() == original || started) selection.reset(minecraft, current);
                    original = std::move(current);
                });
            }

            void refreshRows(bool enabled) {
                const auto& picked = selection.chosen();
                auto choices = selection.choices();
                if ((int) choices.size() > MAX_ROWS) choices.resize(MAX_ROWS);

                types.clear();
                versions.assign(choices.size(), {});
                if (shownOptions.size() < MAX_ROWS) shownOptions.resize(MAX_ROWS);
                for (int i = 0; i < MAX_ROWS; ++i) {
                    const bool shown = i < (int) choices.size();
                    rows[i].name->SetVisible(shown);
                    rows[i].combo->SetVisible(shown);
                    rows[i].note->SetVisible(shown);
                    if (!shown) continue;

                    const auto& choice = choices[i];
                    types.push_back(choice.type);
                    auto chosenIt = picked.find(choice.type);
                    const bool isPicked = chosenIt != picked.end();
                    const bool available = choice.state == blb::instance::choice_state::available;
                    const std::string loaderName = Installer::loaderName(choice.type);
                    rows[i].name->SetCaption(Platform::widen(loaderName));

                    std::vector<std::wstring> options{I18n::trw("common.not_selected")};
                    std::wstring note;
                    int selectedIdx = 0;
                    if (isPicked || available) {
                        const auto& list = Catalog::loader(choice.type, minecraft);
                        for (const auto& v : list.list) {
                            versions[i].push_back(v.version);
                            options.push_back(v.stable
                                                      ? Platform::widen(v.version)
                                                      : I18n::trwf("common.paren_note", v.version,
                                                                   I18n::tr("instances.mod_manager.channel_beta")));
                            if (isPicked && v.version == chosenIt->second) {
                                selectedIdx = (int) versions[i].size();
                                note = dayOf(v.release_time);
                            }
                        }
                        if (isPicked && selectedIdx == 0) {
                            versions[i].insert(versions[i].begin(), chosenIt->second);
                            options.insert(options.begin() + 1, Platform::widen(chosenIt->second));
                            selectedIdx = 1;
                        }
                        if (!isPicked && list.list.empty()) {
                            note = list.status == Catalog::Status::Loading
                                    ? I18n::trw("instances.mod_manager.view_loading_versions")
                                    : list.status == Catalog::Status::Failed
                                    ? I18n::trwf("ui.downloads.versions.load_failed", list.error)
                                    : I18n::trwf("ui.instances.new.loader_no_versions", loaderName, minecraft);
                        }
                    } else if (choice.state == blb::instance::choice_state::incompatible) {
                        note = I18n::trwf("ui.instances.new.loader_incompatible", loaderLabelOf(choice.related));
                    } else if (choice.state == blb::instance::choice_state::requires_loader) {
                        note = I18n::trwf("ui.instances.new.loader_requires", loaderLabelOf(choice.related));
                    }

                    suppressSelect = true;
                    if (shownOptions[i] != options) {
                        shownOptions[i] = options;
                        rows[i].combo->SetItems(options);
                    }
                    if (rows[i].combo->GetSelectedIndex() != selectedIdx) rows[i].combo->SetSelectedIndex(selectedIdx);
                    suppressSelect = false;
                    rows[i].combo->SetEnabled(enabled && options.size() > 1);
                    if (rows[i].note->GetCaption() != note) {
                        rows[i].note->SetCaption(note);
                        rows[i].note->SetTooltipText(note);
                    }
                }

                if (layoutCount != (int) choices.size()) {
                    layoutCount = (int) choices.size();
                    layoutRows();
                }
            }

            void layoutRows() {
                using exui::Layout;
                std::vector<Layout> items;
                items.push_back(Layout::Row({{*gameLabel, 130, 26}, {*gameValue, 0, 26}}, 8, 28));
                for (int i = 0; i < layoutCount && i < MAX_ROWS; ++i) {
                    items.push_back(Layout::Row(
                            {{*rows[i].name, 130, 26}, {*rows[i].combo, 260, 26}, {*rows[i].note, 0, 26}}, 8, 30));
                }
                setupScroll->SetContentLayout(
                        Layout::Column({Layout::Frame(*loadersGroup, Layout::Column(std::move(items), 6),
                                                      {16, 26, 16, 14})},
                                       10),
                        {12, 10, 4, 12});
            }

            void refreshProgress() {
                if (Installer::running()) {
                    if (!watching) dismissProgress();
                    watching = true;
                    if (auto now = Installer::parts(); !now.empty()) parts = std::move(now);
                    activity = Installer::activity();
                    elapsed = Installer::elapsed();
                } else if (watching) {
                    watching = false;
                    ended = true;
                    error = Installer::lastError();
                }
                if (!Installer::running() && !ended) return;

                const bool done = !parts.empty() && std::all_of(parts.begin(), parts.end(), [](const auto& p) {
                    return p.status == Installer::Part::Status::Done;
                });
                std::wstring st = done ? I18n::trw("ui.exui.downloads.progress.modify_done")
                        : !ended       ? Platform::widen(activity)
                        : !error.empty()
                        ? I18n::trwf("ui.exui.downloads.progress.modify_failed", error)
                        : I18n::trw("ui.exui.downloads.progress.modify_cancelled");
                if (progActivity->GetCaption() != st) progActivity->SetCaption(st);
                progElapsed->SetCaption(I18n::trwf("ui.exui.downloads.progress.elapsed", clockOf(elapsed)));

                float frac = done ? 1.0f : Installer::running() ? Installer::progress() : -1.0f;
                progBar->SetIndeterminate(!ended && frac < 0.0f);
                if (frac >= 0.0f) progBar->SetPosition((int) (std::clamp(frac, 0.0f, 1.0f) * 100.0f));

                LiveForm::Rows pRows;
                for (const auto& part : parts) {
                    std::wstring amount, detail = Platform::widen(part.detail);
                    switch (part.status) {
                        case Installer::Part::Status::Done:
                            amount = part.fraction >= 0.0f ? L"100%" : L"";
                            break;
                        case Installer::Part::Status::Failed:
                            amount = I18n::trw(ended && error.empty() ? I18n::key("common.cancelled")
                                                                      : I18n::key("instances.installer.detail_failed"));
                            detail.clear();
                            break;
                        case Installer::Part::Status::Running:
                            if (ended) {
                                amount = I18n::trw(error.empty() ? I18n::key("common.cancelled")
                                                                 : I18n::key("instances.installer.detail_failed"));
                                detail.clear();
                            } else {
                                amount = part.fraction >= 0.0f ? std::to_wstring((int) (part.fraction * 100)) + L"%"
                                                               : L"…";
                            }
                            break;
                        case Installer::Part::Status::Waiting:
                            if (ended) detail = I18n::trw("ui.exui.downloads.progress.not_started");
                            break;
                    }
                    pRows.push_back({Platform::widen(part.label), amount, detail});
                }
                LiveForm::fill(*progList, shownProgRows, std::move(pRows));
            }

            void relayout() {
                const int w = GetWidth(), h = GetHeight();
                if (w < 100 || h < 100) return;
                const int footerH = 30;
                const int bodyH = std::max(80, h - footerH - 20);

                setupScroll->SetBounds(0, 0, w, bodyH);
                unavailableLabel->SetBounds(16, 16, w - 32, bodyH - 16);
                progressPanel->SetBounds(12, 10, w - 24, bodyH - 10);

                const int pw = std::max(100, progressPanel->GetWidth());
                const int ph = std::max(80, progressPanel->GetHeight());
                progActivity->SetBounds(0, 0, std::max(60, pw - 110), 24);
                progElapsed->SetBounds(pw - 104, 0, 104, 24);
                progBar->SetBounds(0, 30, pw, 16);
                progList->SetBounds(0, 54, pw, std::max(40, ph - 54));
                const int pAvail = std::max(160, pw - 20);
                progList->SetColumnWidth(0, pAvail * 30 / 100);
                progList->SetColumnWidth(1, 82);
                progList->SetColumnWidth(2, std::max(80, pAvail - pAvail * 30 / 100 - 82));

                using exui::Layout;
                const int fy = h - footerH - 10;
                std::vector<Layout> footer{{*statusLabel, 0, 26}};
                if (refreshBtn->IsVisible()) footer.push_back({*refreshBtn, btnW(refreshBtn, 86), footerH});
                if (applyBtn->IsVisible()) footer.push_back({*applyBtn, btnW(applyBtn, 78), footerH});
                Layout::Row(std::move(footer), 8).Apply({12, fy, w - 24, footerH});
            }
        };
    } // namespace

    std::shared_ptr<WorkbenchTab> createInstanceLoadersTab() {
        return std::make_shared<InstanceLoadersTab>();
    }
}
