#include "app/instances/Mods.h"
#include "app/system/AsyncTasks.h"
#include "app/instances/Instances.h"
#include "app/system/Platform.h"
#include "app/system/Notices.h"

#include <core/base/fs.hpp>
#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>

#include <algorithm>
#include <utility>
#include <memory>
#include <functional>
#include <map>
#include <set>

namespace Mods {

    namespace {
        using Continuation = AsyncTasks::Continuation;

        AsyncTasks tasks;

        constexpr int MAX_ICON_SIDE = 128;
        constexpr size_t MAX_CACHED_ICONS = 256;

        struct CachedIcon {
            std::shared_ptr<const Pixels> pixels;
            uint64_t used = 0;
        };

        std::map<std::string, List> lists;
        std::set<std::string> scanning;
        std::set<std::string> again;
        std::map<std::string, CachedIcon> icons;
        uint64_t iconClock = 0;

        void trimIcons() {
            while (icons.size() > MAX_CACHED_ICONS) {
                auto victim = std::min_element(icons.begin(), icons.end(), [](const auto& a, const auto& b) {
                    return a.second.used < b.second.used;
                });
                if (victim == icons.end()) {
                    break;
                }
                icons.erase(victim);
            }
        }

        void run(std::function<Continuation()> work, AsyncTasks::Failure failure = {}) {
            tasks.run([work = std::move(work)](b_launcher_base::cancellation_token) { return work(); },
                      std::move(failure));
        }

        std::string iconKey(const blb::modpack::mod_info& mod) {
            std::string name = blb::path_to_utf8(mod.file);
            const std::string disabled = ".disabled";
            if (name.size() > disabled.size() && blb::to_lower(name.substr(name.size() - disabled.size())) == disabled) {
                name.resize(name.size() - disabled.size());
            }
            return name + "#" + std::to_string(mod.size);
        }

        void checkDependencies(List& list) {
            std::vector<blb::modpack::mod_info> infos;
            for (const Mod& mod : list.mods) {
                infos.push_back(mod.info);
            }
            std::vector<blb::modpack::mod_issue> issues = blb::modpack::check_dependencies(infos, {});
            for (Mod& mod : list.mods) {
                mod.missing.clear();
                for (const blb::modpack::mod_issue& issue : issues) {
                    if (issue.mod_id == mod.info.id && mod.info.enabled &&
                        std::find(mod.missing.begin(), mod.missing.end(), issue.missing) == mod.missing.end()) {
                        mod.missing.push_back(issue.missing);
                    }
                }
            }
        }

        Mod* findMod(const std::string& key, const std::filesystem::path& file) {
            auto found = lists.find(key);
            if (found == lists.end()) {
                return nullptr;
            }
            for (Mod& mod : found->second.mods) {
                if (mod.info.file == file) {
                    return &mod;
                }
            }
            return nullptr;
        }
    }

    bool acceptsDrop(std::string_view filename) {
        for (std::string_view suffix : {".jar", ".jar.disabled", ".litemod"}) {
            if (filename.size() >= suffix.size() && blb::iequals(filename.substr(filename.size() - suffix.size()), suffix)) {
                return true;
            }
        }
        return false;
    }

    bool matches(const Mod& mod, std::string_view query) {
        return blb::icontains(mod.info.name, query) || blb::icontains(mod.info.id, query) ||
                blb::icontains(mod.info.file_name, query);
    }

    const List& of(const std::string& instanceKey) {
        auto found = lists.find(instanceKey);
        if (found != lists.end()) {
            return found->second;
        }
        lists[instanceKey];
        scan(instanceKey);
        return lists[instanceKey];
    }

    void scan(const std::string& key) {
        const Instances::Entry* entry = Instances::find(key);
        if (entry == nullptr) {
            lists[key].loading = false;
            return;
        }
        if (scanning.count(key) != 0) {
            again.insert(key);
            return;
        }
        scanning.insert(key);
        lists[key].loading = true;
        std::filesystem::path directory = entry->gameDirectory / "mods";
        std::set<std::string> known;
        for (const auto& icon : icons) {
            known.insert(icon.first);
        }
        run([key, directory, known = std::move(known)]() -> Continuation {
            std::vector<blb::modpack::mod_info> found;
            std::error_code error;
            if (std::filesystem::is_directory(directory, error)) {
                found = blb::modpack::scan_mods(directory);
            }
            std::map<std::string, std::shared_ptr<const Pixels>> pictures;
            for (const blb::modpack::mod_info& mod : found) {
                std::string keyOfIcon = iconKey(mod);
                if (!mod.icon.empty() && known.count(keyOfIcon) == 0) {
                    auto bytes = blb::modpack::read_mod_icon(mod);
                    if (bytes) {
                        std::shared_ptr<const Pixels> decoded = Pixels::decode(bytes->data(), bytes->size());
                        if (decoded && std::max(decoded->width, decoded->height) > MAX_ICON_SIDE) {
                            float fit = (float) MAX_ICON_SIDE / (float) std::max(decoded->width, decoded->height);
                            int w = std::max(1, (int) (decoded->width * fit + 0.5f));
                            int h = std::max(1, (int) (decoded->height * fit + 0.5f));
                            Pixels scaled = Pixels::resized(*decoded, 0, 0, decoded->width, decoded->height, w, h);
                            if (!scaled.rgba.empty()) {
                                decoded = std::make_shared<Pixels>(std::move(scaled));
                            }
                        }
                        if (decoded) {
                            std::const_pointer_cast<Pixels>(decoded)->dropAfterUpload = true;
                        }
                        pictures[keyOfIcon] = std::move(decoded);
                    }
                }
            }
            return [key, found = std::move(found), pictures = std::move(pictures)]() {
                scanning.erase(key);
                for (const auto& picture : pictures) {
                    if (icons.count(picture.first) == 0) {
                        icons[picture.first] = CachedIcon{picture.second, ++iconClock};
                    }
                }
                List& list = lists[key];
                list.mods.clear();
                for (const blb::modpack::mod_info& info : found) {
                    Mod mod;
                    mod.info = info;
                    if (mod.info.name.empty()) {
                        mod.info.name = mod.info.id.empty() ? mod.info.file_name : mod.info.id;
                    }
                    auto icon = icons.find(iconKey(info));
                    if (icon != icons.end()) {
                        icon->second.used = ++iconClock;
                        mod.icon = icon->second.pixels;
                    } else {
                        mod.icon = nullptr;
                    }
                    list.mods.push_back(std::move(mod));
                }
                trimIcons();
                std::stable_sort(list.mods.begin(), list.mods.end(), [](const Mod& a, const Mod& b) {
                    return blb::to_lower(a.info.name) < blb::to_lower(b.info.name);
                });
                checkDependencies(list);
                list.loading = false;
                list.serial++;
                if (again.erase(key) != 0) {
                    scan(key);
                }
            };
        },
        [key](const std::string&) -> Continuation {
            return [key]() {
                scanning.erase(key);
                lists[key].loading = false;
                if (again.erase(key) != 0) {
                    scan(key);
                }
            };
        });
    }

    void setEnabled(const std::string& instanceKey, const std::filesystem::path& file, bool enabled) {
        Mod* mod = findMod(instanceKey, file);
        if (mod == nullptr || mod->info.enabled == enabled) {
            return;
        }
        auto renamed = blb::modpack::set_mod_enabled(mod->info, enabled);
        if (!renamed) {
            Notices::add(Notices::Kind::Failed,
                         I18n::trf(enabled ? "instances.mods.enable_failed" : "instances.mods.disable_failed",
                                   mod->info.name, renamed.err().message),
                         5000);
            return;
        }
        mod->info.file = *renamed;
        mod->info.file_name = blb::path_to_utf8(renamed->filename());
        mod->info.enabled = enabled;
        lists[instanceKey].serial++;
        checkDependencies(lists[instanceKey]);
    }

    Deletion::Outcome remove(const std::string& instanceKey, const std::filesystem::path& file, bool permanently) {
        Mod* mod = findMod(instanceKey, file);
        if (mod == nullptr) {
            Deletion::Outcome outcome;
            outcome.reason = std::string(I18n::tr("instances.mods.file_not_found"));
            return outcome;
        }
        std::string name = mod->info.name;
        Deletion::Outcome outcome = permanently ? Deletion::removePermanent(file) : Deletion::removeResource(file);
        if (!outcome.ok) {
            return outcome;
        }
        List& list = lists[instanceKey];
        list.mods.erase(
                std::remove_if(list.mods.begin(), list.mods.end(), [&](const Mod& m) { return m.info.file == file; }),
                list.mods.end());
        list.serial++;
        checkDependencies(list);
        Notices::add(Notices::Kind::Done,
                     I18n::trf(outcome.recycled ? "common.recycled" : "common.deleted_permanent", name),
                     2500);
        return outcome;
    }

    std::filesystem::path folder(const std::string& instanceKey, const char* kind) {
        const Instances::Entry* entry = Instances::find(instanceKey);
        return entry != nullptr ? entry->gameDirectory / kind : std::filesystem::path();
    }

    void add(const std::string& instanceKey, const std::vector<std::filesystem::path>& files, const char* kind,
             const std::string& what) {
        std::filesystem::path target = folder(instanceKey, kind);
        const Instances::Entry* entry = Instances::find(instanceKey);
        if (target.empty() || entry == nullptr || files.empty()) {
            return;
        }
        std::string instanceName = entry->info.id;
        bool mods = std::string(kind) == "mods";
        run([instanceKey, files, target, what, instanceName, mods]() -> Continuation {
            int copied = 0;
            std::string problem;
            std::error_code error;
            std::filesystem::create_directories(target, error);
            for (const std::filesystem::path& file : files) {
                std::error_code copyError;
                std::filesystem::path destination = target / file.filename();
                if (std::filesystem::equivalent(file, destination, copyError)) {
                    copied++;
                    continue;
                }
                auto copiedFile = blb::fs::copy_file(file, destination);
                if (!copiedFile) {
                    problem = I18n::trf("common.key_value", blb::path_to_utf8(file.filename()),
                                        copiedFile.err().message);
                } else {
                    copied++;
                }
            }
            return [instanceKey, copied, problem, what, instanceName, mods, total = files.size()]() {
                if (copied > 0) {
                    Notices::add(Notices::Kind::Done, I18n::trf("instances.mods.added", copied, what, instanceName),
                                 3000);
                }
                if (!problem.empty()) {
                    Notices::add(Notices::Kind::Failed,
                                 I18n::trf("instances.mods.add_failed", total - copied, what, problem), 5000);
                }
                if (mods && lists.count(instanceKey) != 0) {
                    scan(instanceKey);
                }
            };
        });
    }

    void poll() {
        tasks.poll();
    }

    const Mod* find(const std::string& instanceKey, const std::filesystem::path& file) {
        for (const Mod& mod : of(instanceKey).mods) {
            if (mod.info.file == file) {
                return &mod;
            }
        }
        return nullptr;
    }

    void shutdown() {
        tasks.stop();
        icons.clear();
        lists.clear();
    }
}
