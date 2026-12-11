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
#include "ui/exui/widgets/ListView.h"
#include "ui/exui/windows/Dialogs.h"
#include "ui/exui/windows/VersionSettingsWindow.h"

#include <core/base/i18n.hpp>

#include <algorithm>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace ForgottenMelody {

    namespace {
        using exui::ControlKind;

        // 更新游戏's list and button row, as in the account manager: what to open on the left, what to change on the
        // right. The game directories are listed beside it, as the default interface groups the instances by them.
        class InstancesWindow : public LiveForm {
        public:
            enum : uint32_t {
                DIRECTORIES = 1,
                ADD_DIRECTORY,
                REMOVE_DIRECTORY,
                LIST,
                CREATE,
                SETTINGS,
                FOLDER,
                RENAME,
                COPY,
                REMOVE,
                CURRENT
            };

            bool create(HWND parent) {
                const exui::ControlSpec controls[] = {
                        {DIRECTORIES, ControlKind::List, {18, 35, 206, 360}},
                        {ADD_DIRECTORY, ControlKind::Button, {18, 402, 100, 35}},
                        {REMOVE_DIRECTORY, ControlKind::Button, {124, 402, 100, 35}},
                        {LIST, ControlKind::List, {232, 35, 530, 360}},
                        // Over the list of a local folder without .minecraft.
                        {.id = CREATE,
                         .kind = ControlKind::Button,
                         .bounds = {422, 195, 150, 35},
                         .visible = false},
                        {SETTINGS, ControlKind::Button, {232, 402, 76, 35}},
                        {FOLDER, ControlKind::Button, {314, 402, 92, 35}},
                        {RENAME, ControlKind::Button, {412, 402, 74, 35}},
                        {COPY, ControlKind::Button, {492, 402, 76, 35}},
                        {REMOVE, ControlKind::Button, {588, 402, 74, 35}},
                        {CURRENT, ControlKind::Button, {668, 402, 94, 35}},
                };
                if (!createDialog(*this, parent, I18n::trw("ui.exui.instances.title"), 780, 450)) {
                    return false;
                }
                AddControls(controls);
                auto& directories = Control<exui::ListView>(DIRECTORIES);
                directories.InsertColumn({}, 122);
                directories.InsertColumn({}, 68);
                auto& list = Control<exui::ListView>(LIST);
                list.InsertColumn({}, 175);
                list.InsertColumn({}, 100);
                list.InsertColumn({}, 160);
                list.InsertColumn({}, 79);
                applyLanguage();
                startRefreshing();
                return true;
            }

        protected:
            void OnLanguageChanged() override {
                applyLanguage();
                shownDirectories.clear();
                shown.clear();
                refresh();
                InvalidateBackground();
            }

            void refresh() override {
                const std::vector<Instances::Source>& sources = Instances::sources();
                const Instances::Entry* current = Instances::find(Instances::selected());
                if (!chosen && current != nullptr) {
                    showDirectory(current->source);
                }
                if (Instances::source(directory) == nullptr && !sources.empty()) {
                    showDirectory(sources.front().key);
                }
                Rows rows;
                std::vector<std::string> keys;
                for (const Instances::Source& source : sources) {
                    int count = 0;
                    for (const Instances::Entry& entry : Instances::list()) {
                        count += entry.source == source.key ? 1 : 0;
                    }
                    rows.push_back({Platform::widen(source.label),
                                    Instances::loading() || !source.exists ? L"" : std::to_wstring(count)});
                    keys.push_back(source.key);
                }
                auto& directories = Control<exui::ListView>(DIRECTORIES);
                fill(directories, shownDirectories, directoryKeys, std::move(rows), std::move(keys));
                if (LiveForm::selectedKey(directories, directoryKeys) != directory) {
                    auto at = std::find(directoryKeys.begin(), directoryKeys.end(), directory);
                    directories.SetSelectedRow(at != directoryKeys.end() ? (int) (at - directoryKeys.begin()) : -1);
                }

                rows.clear();
                keys.clear();
                const std::string_view separator = I18n::tr("common.list_separator");
                for (const Instances::Entry& entry : Instances::list()) {
                    if (entry.source != directory) {
                        continue;
                    }
                    std::string loaders;
                    for (const auto& loader : entry.info.loaders) {
                        if (!loaders.empty()) {
                            loaders += separator;
                        }
                        loaders += Installer::loaderName(loader.type);
                        if (!loader.version.empty()) {
                            loaders += ' ';
                            loaders += loader.version;
                        }
                    }
                    rows.push_back({Platform::widen(entry.info.id), Platform::widen(entry.info.minecraft_version),
                                    Platform::widen(loaders), statusOf(entry.key)});
                    keys.push_back(entry.key);
                }
                // Like the default interface, only local folder offers to create its .minecraft.
                const Instances::Source* source = Instances::source(directory);
                bool missing = source != nullptr && !source->exists && directory != created && !Instances::loading();
                if (rows.empty()) {
                    const I18n::key_id emptyKey = Instances::loading() ? I18n::key("common.loading")
                            : missing                                  ? I18n::key("ui.shell.sidebar.minecraft_not_found")
                                                                       : I18n::key("ui.shell.sidebar.empty");
                    rows.push_back({I18n::trw(emptyKey), L"", L"", L""});
                    keys.emplace_back();
                }
                fill(Control<exui::ListView>(LIST), shown, shownKeys, std::move(rows), std::move(keys));
                FindControl(CREATE)->SetVisible(missing && directory == "local");

                // An instance being copied, renamed or removed is left alone until that is done; the others wait for
                // it only to be copied, renamed or removed in turn, and one in play is not changed under the game.
                std::string key = selectedKey();
                bool usable = !key.empty() && Instances::activityOf(key).empty();
                bool free = usable && Instances::activity().empty() && Game::state(key) == Game::State::Idle;
                FindControl(SETTINGS)->SetEnabled(usable);
                // The instance's folder, or the directory's while no instance is chosen.
                FindControl(FOLDER)->SetEnabled(usable || (key.empty() && source != nullptr && source->exists));
                FindControl(RENAME)->SetEnabled(free);
                FindControl(COPY)->SetEnabled(free);
                FindControl(REMOVE)->SetEnabled(free);
                FindControl(CURRENT)->SetEnabled(usable && key != Instances::selected());
                // A directory goes with its instances, so not while one of them is worked on or played.
                bool playing = false;
                for (const Game::Session& session : Game::sessions()) {
                    const Instances::Entry* played = Instances::find(session.instance);
                    playing = playing || (played != nullptr && played->source == directory);
                }
                FindControl(REMOVE_DIRECTORY)
                        ->SetEnabled(source != nullptr && source->custom && Instances::activity().empty() && !playing);
            }

            // The list is rebuilt whenever the instances are scanned again, every few seconds, so no entry is kept
            // across a dialog: what one needs afterwards is copied before it opens.
            void OnAction(uint32_t id) override {
                switch (id) {
                    case ADD_DIRECTORY: addDirectory(); break;
                    case REMOVE_DIRECTORY: removeDirectory(); break;
                    case CREATE: createMinecraft(); break;
                }
                std::string key = selectedKey();
                const Instances::Entry* entry = Instances::find(key);
                if (id == FOLDER && entry == nullptr) {
                    if (const Instances::Source* source = Instances::source(directory)) {
                        Platform::open(source->root);
                    }
                }
                if (entry != nullptr) {
                    switch (id) {
                        case SETTINGS: showVersionSettings(GetHwnd(), key); break;
                        case FOLDER: Platform::open(entry->gameDirectory); break;
                        case RENAME: rename(*entry); break;
                        case COPY: copy(*entry); break;
                        case REMOVE: remove(key, entry->info.id); break;
                        case CURRENT: Instances::select(key); break;
                    }
                }
                refresh();
            }

            void OnSelection(uint32_t id, int) override {
                if (id == DIRECTORIES) {
                    std::string picked = LiveForm::selectedKey(Control<exui::ListView>(DIRECTORIES), directoryKeys);
                    if (!picked.empty()) {
                        chooseDirectory(picked);
                    }
                }
                refresh();
            }

        private:
            // The game directory whose instances are listed, and whether it was chosen here; until it is, the
            // directory of the current instance is, once the instances are read.
            std::string directory;
            bool chosen = false;
            // The directory whose .minecraft was made here, which the instances show only once they are read again.
            std::string created;
            Rows shownDirectories, shown;
            // The directory and the instance of each row; empty for the row that says there is none.
            std::vector<std::string> directoryKeys, shownKeys;

            void applyLanguage() {
                SetTitle(I18n::trw("ui.exui.instances.title"));
                UpdateText(ADD_DIRECTORY, I18n::trw("ui.exui.instances.add_folder"));
                UpdateText(REMOVE_DIRECTORY, I18n::trw("ui.exui.instances.remove_folder"));
                UpdateText(CREATE, I18n::trw("ui.shell.sidebar.create_minecraft"));
                UpdateText(SETTINGS, I18n::trw("ui.exui.instances.settings"));
                UpdateText(FOLDER, I18n::trw("common.open_folder"));
                UpdateText(RENAME, I18n::trw("ui.instances.page.menu_rename"));
                UpdateText(COPY, I18n::trw("ui.instances.page.menu_duplicate"));
                UpdateText(REMOVE, I18n::trw("common.delete"));
                UpdateText(CURRENT, I18n::trw("ui.exui.instances.set_current"));
                auto& directories = Control<exui::ListView>(DIRECTORIES);
                directories.SetColumnTitle(0, I18n::trw("ui.instances.page.game_dir"));
                directories.SetColumnTitle(1, I18n::trw("ui.shell.compact.instances"));
                auto& list = Control<exui::ListView>(LIST);
                list.SetColumnTitle(0, I18n::trw("common.name"));
                list.SetColumnTitle(1, I18n::trw("common.version"));
                list.SetColumnTitle(2, I18n::trw("ui.instances.new.loaders"));
                list.SetColumnTitle(3, I18n::trw("common.status"));
            }

            // Lists the instances of another directory from the top.
            void showDirectory(const std::string& key) {
                if (key != directory) {
                    directory = key;
                    shown.clear();
                    shownKeys.clear();
                }
            }

            void chooseDirectory(const std::string& key) {
                chosen = true;
                showDirectory(key);
            }

            // 新建 .minecraft goes once the folder is made, so that it is not pressed again meanwhile; it stays when
            // that failed.
            void createMinecraft() {
                const Instances::Source* source = Instances::source(directory);
                if (source == nullptr) {
                    return;
                }
                std::filesystem::path root = source->root;
                Instances::createFolder(directory);
                std::error_code error;
                if (std::filesystem::is_directory(root, error)) {
                    created = directory;
                }
            }

            void addDirectory() {
                std::optional<std::filesystem::path> picked = Platform::pickFolder(Platform::exeDirectory());
                if (!picked) {
                    return;
                }
                if (std::string problem = Instances::addFolder(*picked); !problem.empty()) {
                    message(GetHwnd(), Platform::widen(problem), I18n::trw("ui.exui.instances.add_folder"));
                    return;
                }
                chooseDirectory(Instances::sources().back().key);
            }

            // Asks first; the directory's neighbour in the list as it is after the question is listed instead.
            void removeDirectory() {
                const Instances::Source* source = Instances::source(directory);
                if (source == nullptr || !source->custom) {
                    return;
                }
                std::string key = source->key;
                if (message(GetHwnd(), I18n::trwf("ui.exui.instances.remove_folder_confirm", source->label),
                            I18n::trw("ui.exui.instances.title"), exui::MsgBoxButtons::OkCancel,
                            {I18n::trw("common.cancel"), I18n::trw("common.remove")}) != 0) {
                    return;
                }
                const std::vector<Instances::Source>& sources = Instances::sources();
                auto at = std::find_if(sources.begin(), sources.end(),
                                       [&](const Instances::Source& each) { return each.key == key; });
                if (at == sources.end()) {
                    return;
                }
                std::string neighbour;
                if (at + 1 != sources.end()) {
                    neighbour = (at + 1)->key;
                } else if (at != sources.begin()) {
                    neighbour = (at - 1)->key;
                }
                Instances::removeFolder(key);
                chooseDirectory(neighbour);
            }

            std::string selectedKey() const {
                return LiveForm::selectedKey(Control<exui::ListView>(LIST), shownKeys);
            }

            static std::wstring statusOf(const std::string& key) {
                if (std::string activity = Instances::activityOf(key); !activity.empty()) {
                    return Platform::widen(activity);
                }
                if (Game::state(key) != Game::State::Idle) {
                    return I18n::trw("ui.versions.status_running");
                }
                return key == Instances::selected() ? I18n::trw("ui.instances.pack_update.current") : L"";
            }

            void rename(const Instances::Entry& entry) {
                std::string key = entry.key;
                std::string source = entry.source;
                std::string id = entry.info.id;
                askName(GetHwnd(), I18n::trw("ui.instances.page.menu_rename"),
                        I18n::trw("ui.exui.instances.rename_prompt"), Platform::widen(id),
                        [key, source, id](const std::wstring& typed) {
                            std::string to = trimmed(typed);
                            if (to == id) {
                                return std::wstring();
                            }
                            std::string problem = Instances::checkId(source, to);
                            if (problem.empty()) {
                                Instances::rename(key, to);
                            }
                            return Platform::widen(problem);
                        });
            }

            // Like the default interface: the copy gets a free name and becomes the current instance.
            static void copy(const Instances::Entry& entry) {
                std::string target = Instances::freeId(entry.source, entry.info.id + "-copy");
                std::string targetKey = Instances::keyOf(entry.source, target);
                Instances::duplicate(entry.key, target, [targetKey](const std::string& error) {
                    if (error.empty()) {
                        Instances::select(targetKey);
                    }
                });
            }

            // Asks first; a current instance hands over to its neighbour in the list as it is after the question.
            void remove(const std::string& key, const std::string& name) {
                std::vector<std::string> children = Instances::dependents(key);
                std::wstring question = children.empty()
                        ? I18n::trwf("ui.exui.instances.delete_confirm", name)
                        : I18n::trwf(children.size() == 1
                                             ? I18n::key("ui.exui.instances.delete_confirm_dependents_one")
                                             : I18n::key("ui.exui.instances.delete_confirm_dependents_other"),
                                     name, children.size());
                if (message(GetHwnd(), question, I18n::trw("ui.exui.instances.title"), exui::MsgBoxButtons::OkCancel,
                            {I18n::trw("common.cancel"), I18n::trw("common.delete")}) != 0) {
                    return;
                }
                const std::vector<Instances::Entry>& list = Instances::list();
                auto at = std::find_if(list.begin(), list.end(),
                                       [&](const Instances::Entry& entry) { return entry.key == key; });
                if (at == list.end()) {
                    return;
                }
                std::string neighbour;
                if (at + 1 != list.end()) {
                    neighbour = (at + 1)->key;
                } else if (at != list.begin()) {
                    neighbour = (at - 1)->key;
                }
                bool current = Instances::selected() == key;
                Instances::remove(key, [neighbour, current](const std::string& error) {
                    if (error.empty() && current) {
                        Instances::select(neighbour);
                    }
                });
            }
        };
    }

    void showInstances(HWND parent) {
        InstancesWindow window;
        if (window.create(parent)) {
            runModal(window);
        }
    }
}
