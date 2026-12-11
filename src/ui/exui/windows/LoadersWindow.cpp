#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/LoadersWindow.h"
#include "app/instances/Installer.h"
#include "app/instances/Instances.h"
#include "app/system/Platform.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/windows/Dialogs.h"
#include "ui/exui/windows/InstallControls.h"

#include <core/base/i18n.hpp>
#include <core/instance/loader_editor.hpp>

#include <map>
#include <memory>
#include <string>

namespace ForgottenMelody {

    namespace {
        using blb::install::loader_type;
        using exui::ControlKind;

        enum : uint32_t {
            SETUP_VIEW = 1,
            PROGRESS_VIEW,
            LOADERS,
            GAME_LABEL,
            GAME,
            STATUS,
            REFRESH,
            APPLY,
            CLOSE,
            ROWS,
            PROGRESS = ROWS + LoaderRows::ID_COUNT,
        };

        constexpr int WIDTH = 660, MARGIN = 18, TOP = 35;

        std::map<loader_type, std::string> loadersOf(const Instances::Entry& entry) {
            std::map<loader_type, std::string> out;
            for (const blb::install::loader_info& loader : entry.info.loaders) {
                out[loader.type] = loader.version;
            }
            return out;
        }

        // The default interface's 修改加载器 as a dialog: the game version and a row for each loader it takes, then
        // 应用, after which the change takes the place of the rows until it ends.
        class LoadersDialog : public LiveForm {
        public:
            explicit LoadersDialog(std::string instance) : key(std::move(instance)) {}

            bool create(HWND parent, const Instances::Entry& entry) {
                minecraft = entry.info.minecraft_version;
                original = loadersOf(entry);
                rows.reset(minecraft, original);
                // As tall as the loaders this game version takes, which are always the same ones.
                int count = (int) blb::instance::loader_choices(minecraft, rows.infos()).size();
                int groupHeight = 65 + count * LoaderRows::ROW_H;
                int bottom = TOP + groupHeight + 12;
                int width = WIDTH - 2 * MARGIN;
                std::vector<exui::ControlSpec> controls = {
                        {LOADERS, ControlKind::Group, {MARGIN, TOP, width, groupHeight}},
                        {GAME_LABEL, ControlKind::Label, {MARGIN + 20, TOP + 25, 115, 26}, L"Minecraft"},
                        {GAME, ControlKind::Label, {MARGIN + 20 + LoaderRows::LABEL_W, TOP + 25, 300, 26}},
                        {STATUS, ControlKind::Label, {MARGIN + 2, bottom + 4, 330, 26}},
                        {REFRESH, ControlKind::Button, {WIDTH - MARGIN - 284, bottom, 100, 35}},
                        {APPLY, ControlKind::Button, {WIDTH - MARGIN - 178, bottom, 86, 35}},
                        {CLOSE, ControlKind::Button, {WIDTH - MARGIN - 86, bottom, 86, 35}},
                };
                if (!createDialog(*this, parent, I18n::trw("ui.instances.page.edit_loaders"), WIDTH, bottom + 35 + 25)) {
                    return false;
                }
                for (uint32_t id : {SETUP_VIEW, PROGRESS_VIEW}) {
                    AddControl(id, std::make_shared<exui::Panel>(MARGIN, TOP, width, groupHeight));
                }
                AddControls(controls);
                AddControls(LoaderRows::controls(ROWS, MARGIN + 20, TOP + 59, width - 40));
                AddControls(InstallProgress::controls(PROGRESS, MARGIN, TOP, width, groupHeight));
                for (uint32_t id : {LOADERS, GAME_LABEL, GAME}) {
                    MoveInto(SETUP_VIEW, {id});
                }
                for (uint32_t id = ROWS; id < PROGRESS; id++) {
                    MoveInto(SETUP_VIEW, {id});
                }
                for (uint32_t id = PROGRESS; id < PROGRESS + InstallProgress::ID_COUNT; id++) {
                    MoveInto(PROGRESS_VIEW, {id});
                }
                Control<exui::Label>(STATUS).SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                rows.create();
                progress.create();
                SetText(GAME, Platform::widen(minecraft));
                applyLanguage();
                startRefreshing();
                readLoaders();
                return true;
            }

        protected:
            void OnLanguageChanged() override {
                applyLanguage();
                refresh();
                InvalidateBackground();
            }

            void refresh() override {
                const Instances::Entry* entry = Instances::find(key);
                if (entry == nullptr && !started) {
                    CloseWindow();
                    return;
                }
                if (started) {
                    progress.refresh();
                }
                bool changing = started && progress.active();
                FindControl(SETUP_VIEW)->SetVisible(!changing);
                FindControl(PROGRESS_VIEW)->SetVisible(changing);
                FindControl(REFRESH)->SetVisible(!changing);
                if (changing) {
                    UpdateText(STATUS, L"");
                    FindControl(STATUS)->SetTooltipText(L"");
                    UpdateText(APPLY, I18n::trw(progress.hasEnded() ? I18n::key("common.back")
                                                                    : I18n::key("common.cancel")));
                    FindControl(APPLY)->SetEnabled(true);
                    return;
                }
                if (entry == nullptr) {
                    return;
                }

                if (reloadAfterInstall && !Installer::running()) {
                    reloadAfterInstall = false;
                    readLoaders();
                }
                bool busy = Installer::running() || readingLoaders || readFailed;
                rows.refresh(!busy);
                std::wstring problem;
                if (readingLoaders) {
                    problem = I18n::trw("ui.instances.new.reading_loaders");
                } else if (readFailed) {
                    problem = I18n::trw("ui.exui.instances.loaders.read_failed");
                } else if (busy) {
                    problem = I18n::trw("ui.instances.new.wait_install");
                } else if (rows.chosen() == original && entry->info.valid) {
                    problem = I18n::trw("ui.instances.new.no_changes");
                }
                UpdateText(STATUS, problem);
                FindControl(STATUS)->SetTooltipText(problem);
                UpdateText(APPLY, I18n::trw("common.apply"));
                FindControl(APPLY)->SetEnabled(problem.empty());
                FindControl(REFRESH)->SetEnabled(!Installer::running() && !readingLoaders);
            }

            void OnSelection(uint32_t id, int index) override {
                if (index >= 0 && rows.select(id, index)) {
                    refresh();
                }
            }

            void OnAction(uint32_t id) override {
                switch (id) {
                    case APPLY:
                        if (!started) {
                            Installer::startModify(key, rows.requests());
                            started = Installer::running();
                            reloadAfterInstall = started;
                        } else if (!progress.hasEnded()) {
                            progress.cancel();
                        } else {
                            progress.dismiss();
                            started = false;
                        }
                        break;
                    case REFRESH: rows.reload(); readLoaders(); break;
                    case CLOSE: CloseWindow(); return;
                }
                refresh();
            }

        private:
            std::string key, minecraft;
            // The loaders of the instance as they were last seen.
            std::map<loader_type, std::string> original;
            LoaderRows rows{*this, ROWS};
            InstallProgress progress{*this, PROGRESS, InstallProgress::Mode::Modify};
            // Whether this dialog started the change the installer makes, rather than another install.
            bool started = false;
            bool readingLoaders = false, reloadAfterInstall = false, readFailed = false;
            std::shared_ptr<int> lifetime = std::make_shared<int>(0);

            void applyLanguage() {
                SetTitle(I18n::trw("ui.instances.page.edit_loaders"));
                UpdateText(LOADERS, I18n::trw("ui.instances.new.loaders"));
                UpdateText(REFRESH, I18n::trw("ui.downloads.java.refresh"));
                FindControl(REFRESH)->SetTooltipText(I18n::trw("ui.exui.instances.loaders.refresh_tooltip"));
                UpdateText(CLOSE, I18n::trw("common.close_action"));
                progress.applyLanguage();
            }

            void readLoaders() {
                if (readingLoaders) return;
                readingLoaders = true;
                readFailed = false;
                std::weak_ptr<int> alive = lifetime;
                Instances::readLoaders(key, [this, alive](auto result) {
                    if (alive.expired()) return;
                    readingLoaders = false;
                    if (!result) {
                        readFailed = true;
                        return;
                    }
                    std::map<loader_type, std::string> current;
                    for (const auto& loader : *result) current[loader.type] = loader.version;
                    if (rows.chosen() == original || started) rows.reset(minecraft, current);
                    original = std::move(current);
                });
            }

        };
    }

    void showLoaders(HWND parent, const std::string& instanceKey) {
        const Instances::Entry* entry = Instances::find(instanceKey);
        if (entry == nullptr) {
            return;
        }
        if (entry->info.loader_edit_locked) {
            message(parent, I18n::trw("ui.exui.instances.loaders.locked_message"),
                    I18n::trw("ui.instances.page.edit_loaders"));
            return;
        }
        if (entry->info.minecraft_version.empty()) {
            message(parent, I18n::trw("ui.exui.instances.loaders.unknown_game_version"),
                    I18n::trw("ui.instances.page.edit_loaders"));
            return;
        }
        LoadersDialog dialog(instanceKey);
        if (dialog.create(parent, *entry)) {
            runModal(dialog);
        }
    }
}
