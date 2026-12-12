#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/ModVersionsWindow.h"
#include "app/instances/Instances.h"
#include "app/instances/ModManager.h"
#include "app/system/Platform.h"
#include "ui/exui/widgets/ComboBox.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ListView.h"
#include "ui/exui/windows/Dialogs.h"

#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>
#include <algorithm>

namespace ForgottenMelody {
    namespace {
        class ModVersionsWindow : public SectionedForm {
        public:
            enum : uint32_t { PAGE = FIRST_CONTROL, SOURCE_LABEL, SOURCE, SEARCH_LABEL, SEARCH, LIST, STATUS, RELOAD, SELECT };
            ModVersionsWindow(std::string instance, std::filesystem::path file) : key(std::move(instance)), file(std::move(file)) {}
            bool create(HWND parent) {
                const auto* mod = current();
                if (!mod) return false;
                Frame frame;
                frame.width = 800;
                frame.height = 590;
                frame.top = 60;
                frame.bottom = 535;
                frame.listWidth = 0;
                frame.resizable = true;
                frame.minWidth = 640;
                frame.minHeight = 420;
                frame.captionMask = exui::CaptionButtonMask::Maximize | exui::CaptionButtonMask::Close;
                frame.done = I18n::trw("common.cancel");
                if (!createFrame(parent, I18n::trw("ui.exui.instances.mod_versions.title"),
                                 Platform::widen(ModManager::displayName(*mod)),
                                 {{I18n::trw("ui.instances.mods.switch_version"), PAGE}}, frame)) return false;
                using exui::ControlKind;
                static constexpr exui::BasicControl controls[] = {
                        {SOURCE_LABEL, ControlKind::Label}, {SOURCE, ControlKind::Combo},
                        {SEARCH_LABEL, ControlKind::Label}, {SEARCH, ControlKind::Edit},
                        {LIST, ControlKind::List}, {STATUS, ControlKind::Label},
                        {RELOAD, ControlKind::Button}, {SELECT, ControlKind::Button},
                };
                AddControls(controls);
                MoveInto(PAGE, {SOURCE_LABEL, SOURCE, SEARCH_LABEL, SEARCH, LIST, STATUS});
                Addons::Source initial = ModManager::preferredSource(key, *mod);
                choose(SOURCE, {L"Modrinth", L"CurseForge"}, initial == Addons::Source::CurseForge ? 1 : 0);
                auto& list = Control<exui::ListView>(LIST);
                list.InsertColumn({}, 235); list.InsertColumn({}, 220);
                list.InsertColumn({}, 105); list.InsertColumn({}, 115);
                Control<exui::EditBox>(SEARCH).OnTextChanged = [this](const std::wstring&) { refresh(); };
                Control<exui::Label>(STATUS).SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                built = true;
                applyLanguage();
                showSection(0); startRefreshing(); return true;
            }
        protected:
            void frameResized() override {
                if (built) layoutPage();
            }
            void OnLanguageChanged() override {
                applyLanguage();
                shown.clear();
                refresh();
                InvalidateBackground();
            }
            void refresh() override {
                ModManager::prepare(key);
                const auto* mod = current();
                if (!Instances::find(key) || !mod) { CloseWindow(); return; }
                setSubject(Platform::widen(ModManager::displayName(*mod)));
                bool busy = ModManager::busy(key), loading = Mods::of(key).loading;
                const auto source = sourceOf();
                ModManager::VersionView view = ModManager::versionView(key, *mod, source, trimmed(Text(SEARCH)));
                if (view.projectId != shownProject) {
                    shownProject = view.projectId;
                    Control<exui::ListView>(LIST).SetSelectedRow(-1);
                }
                Rows rows;
                std::vector<std::string> ids;
                auto appendState = [](std::wstring& target, const std::wstring& part) {
                    if (part.empty()) return;
                    if (!target.empty()) target += L" - ";
                    target += part;
                };
                for (const ModManager::VersionOption& option : view.options) {
                    const Addons::Version& version = *option.version;
                    std::wstring state = Platform::widen(option.channel);
                    if (option.installed) appendState(state, I18n::trw("common.current"));
                    if (option.staged) appendState(state, I18n::trw("ui.exui.instances.mod_versions.staged"));
                    rows.push_back({Platform::widen(version.number), Platform::widen(version.name),
                                    Platform::widen(option.date), state});
                    ids.push_back(version.id);
                }
                std::wstring status = Platform::widen(view.message);
                if (rows.empty()) { rows.push_back({status, L"", L"", L""}); ids.emplace_back(); }
                fill(Control<exui::ListView>(LIST), shown, shownIds, std::move(rows), std::move(ids));
                UpdateText(STATUS, status); FindControl(STATUS)->SetTooltipText(status);
                FindControl(RELOAD)->SetEnabled(view.retryable && !busy && !loading);
                FindControl(SELECT)->SetEnabled(!busy && !loading && selectedVersion() != nullptr);
                FindControl(SOURCE)->SetEnabled(!busy);
            }
            void OnSelection(uint32_t id, int index) override {
                if (id == SOURCE) { shownProject.clear(); Control<exui::ListView>(LIST).SetSelectedRow(-1); refresh(); }
                else if (id == LIST) refresh();
                else SectionedForm::OnSelection(id, index);
            }
            void OnAction(uint32_t id) override {
                if (id < FIRST_CONTROL) { SectionedForm::OnAction(id); return; }
                if (ModManager::busy(key) || Mods::of(key).loading) return;
                const auto* mod = current();
                if (!mod || !Instances::find(key)) { CloseWindow(); return; }
                if (id == RELOAD) {
                    if (const auto* remote = ModManager::remote(*mod, sourceOf())) ModManager::refreshVersions(key, remote->projectId);
                    else Mods::scan(key);
                } else if (id == SELECT) {
                    if (const auto* version = selectedVersion()) {
                        Addons::Version target = *version;
                        ModManager::stage(key, mod->info.file, target);
                        CloseWindow(); return;
                    }
                }
                refresh();
            }
        private:
            std::string key, shownProject;
            std::filesystem::path file;
            Rows shown;
            std::vector<std::string> shownIds;
            bool built = false;

            void layoutPage() {
                auto* page = FindControl(PAGE);
                if (!page) return;
                const int sourceLabelW = std::clamp(measureWidgetWidth(FindControl(SOURCE_LABEL)) + 10, 44, 110);
                const int searchLabelW = std::clamp(measureWidgetWidth(FindControl(SEARCH_LABEL)) + 10, 44, 110);
                using exui::Layout;
                Layout::Column({Layout::Row({cell(SOURCE_LABEL, sourceLabelW), cell(SOURCE, 150),
                                             cell(SEARCH_LABEL, searchLabelW), cell(SEARCH)},
                                            8, 28),
                                cell(LIST), cell(STATUS, 24)},
                               10)
                        .Apply({15, 12, std::max(160, page->GetWidth() - 30), std::max(120, page->GetHeight() - 24)});
                auto& list = Control<exui::ListView>(LIST);
                const int avail = std::max(320, list.GetWidth() - 20);
                const int colDate = std::clamp(avail * 16 / 100, 96, 136);
                const int colState = std::clamp(avail * 18 / 100, 108, 168);
                const int rem = std::max(160, avail - colDate - colState);
                const int colVer = rem * 46 / 100;
                const int colName = rem - colVer;
                list.SetColumnWidth(0, colVer);
                list.SetColumnWidth(1, colName);
                list.SetColumnWidth(2, colDate);
                list.SetColumnWidth(3, colState);
                const int reloadW = measureButtonWidth(FindControl(RELOAD), 80);
                const int selectW = measureButtonWidth(FindControl(SELECT), 104);
                setFooterActions({Layout::Row({}), cell(RELOAD, reloadW), cell(SELECT, selectW)});
            }

            void applyLanguage() {
                const auto* mod = current();
                retranslateFrame(I18n::trw("ui.exui.instances.mod_versions.title"),
                                 mod ? Platform::widen(ModManager::displayName(*mod)) : L"",
                                 {{I18n::trw("ui.instances.mods.switch_version"), L""}}, I18n::trw("common.cancel"));
                UpdateText(SOURCE_LABEL, I18n::trw("common.source"));
                UpdateText(SEARCH_LABEL, I18n::trw("common.search"));
                UpdateText(RELOAD, I18n::trw("common.retry"));
                UpdateText(SELECT, I18n::trw("ui.versions.title"));
                auto& list = Control<exui::ListView>(LIST);
                list.SetColumnTitle(0, I18n::trw("common.version"));
                list.SetColumnTitle(1, I18n::trw("common.name"));
                list.SetColumnTitle(2, I18n::trw("ui.downloads.project.published"));
                list.SetColumnTitle(3, I18n::trw("common.status"));
                if (built) layoutPage();
            }
            Addons::Source sourceOf() const {
                return Control<exui::ComboBox>(SOURCE).GetSelectedIndex() == 1 ? Addons::Source::CurseForge : Addons::Source::Modrinth;
            }
            const Mods::Mod* current() const {
                return Mods::find(key, file);
            }
            const Addons::Version* selectedVersion() const {
                const auto* mod = current();
                const auto* remote = mod ? ModManager::remote(*mod, sourceOf()) : nullptr;
                if (!remote || remote->projectId != shownProject) return nullptr;
                std::string id = selectedKey(Control<exui::ListView>(LIST), shownIds);
                if (id.empty()) return nullptr;
                const auto& versions = ModManager::versions(key, remote->projectId);
                if (versions.status != Addons::Status::Ready) return nullptr;
                for (const auto& version : versions.list)
                    if (version.id == id && version.source == sourceOf() && version.projectId == remote->projectId) return &version;
                return nullptr;
            }
        };
    }
    void showModVersions(HWND parent, const std::string& instance, const std::filesystem::path& file) {
        ModVersionsWindow window(instance, file);
        if (window.create(parent)) runModal(window);
    }
}
