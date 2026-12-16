#include "app/instances/Instances.h"
#include "app/instances/Installer.h"
#include "app/system/Config.h"
#include "app/system/Deletion.h"
#include "app/system/FolderWatch.h"
#include "app/system/Platform.h"
#include "app/system/Notices.h"
#include "app/system/CallbackQueue.h"

#include <core/base/hash.hpp>
#include <core/base/fs.hpp>
#include <core/base/i18n.hpp>
#include <core/base/json.hpp>
#include <core/base/strings.hpp>
#include <core/base/win_util.hpp>
#include <core/instance/loader_editor.hpp>
#include <core/meta/version.hpp>

#include <algorithm>
#include <utility>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <cwctype>
#include <deque>
#include <map>
#include <optional>
#include <set>
#include <filesystem>
#include <mutex>
#include <numeric>
#include <thread>
#include <unordered_map>

namespace Instances {

    namespace {
        using Continuation = CallbackQueue::Callback;
        using Task = std::function<Continuation()>;
        using Failure = std::function<void(const std::string&)>;
        struct Job {
            Task work;
            Failure failed;
        };
        using Clock = std::chrono::steady_clock;

        constexpr double SAVE_DELAY = 0.5;
        // Instances changed outside the launcher are read again once the change has been over for this long.
        constexpr double SETTLE = 1.0;
        const char* const FOLDERS = "gameFolders";
        const char* const ORDER = "instanceOrder";
        const char* const HIDDEN = "hiddenFolders";
        const char* const FOLDER_ORDER = "folderOrder";

        std::thread worker;
        std::mutex jobLock;
        std::condition_variable wake;
        std::deque<Job> jobs;
        CallbackQueue finished;
        bool stopping = false;

        std::vector<Source> roots;
        uint64_t labelGeneration = 0;
        std::set<std::string> hiddenKeys;
        blb::instance::isolation_mode mode = blb::instance::isolation_mode::modded;
        std::vector<Entry> entries;
        std::map<std::string, std::vector<std::string>> arranged;
        std::string selection;
        bool scanned = false;
        int running = 0;
        std::string activityText;
        // What runs on each instance being copied, renamed or removed.
        std::unordered_map<std::string, std::string> operating;
        struct PendingSave {
            Clock::time_point attempted;
            std::filesystem::path root;
            std::string id;
            blb::instance::instance_settings settings;
            uint64_t revision = 0;
            bool failed = false;
        };
        std::unordered_map<std::string, PendingSave> pendingSaves;
        uint64_t settingsRevision = 0;
        int scansInFlight = 0;
        bool importingFolder = false;
        bool checkingRoots = false;
        Clock::time_point nextRootCheck;

        // What changed in the game folders since they were last read: the versions touched, by game folder, or
        // everything when there is no telling which.
        struct Changes {
            std::map<std::filesystem::path, std::set<std::string>> versions;
            bool everything = false;
        };
        // The game folders that exist, watched for instances changed outside the launcher. The changes are filled on
        // the watcher's thread, and changedAt is when the last came, on the steady clock, 0 once they are taken.
        FolderWatch watch;
        std::mutex changesLock;
        Changes changes;
        std::atomic<Clock::rep> changedAt = 0;

        struct Scan {
            std::vector<Entry> entries;
            std::unordered_map<std::string, bool> exists;
            uint64_t revision = 0;
            bool partial = false;
        };

        blb::instance::instance_manager managerFor(const std::filesystem::path& root) {
            return blb::instance::instance_manager(blb::meta::game_layout(root), mode);
        }

        void place(Entry& entry, const blb::instance::instance_manager& with) {
            entry.isolated = with.is_isolated(entry.info);
            entry.gameDirectory = with.game_directory(entry.info);
        }

        bool sameName(const std::wstring& a, const std::wstring& b) {
            return std::equal(a.begin(), a.end(), b.begin(), b.end(),
                              [](wchar_t x, wchar_t y) { return std::towlower(x) == std::towlower(y); });
        }

        bool ignoredRuntimeJson(const std::wstring& name) {
            static const wchar_t* const IGNORED[] = {
                    L"usercache.json",
                    L"usernamecache.json",
                    L"realms_persistence.json",
                    L"blb-modpack.json",
            };
            for (const wchar_t* ignored : IGNORED) {
                if (sameName(name, ignored)) {
                    return true;
                }
            }
            return false;
        }

        // What a change in a game folder touches: the version whose folder comes or goes, or whose json or settings
        // beside the json change, or everything (an empty name) when the versions folder itself moves or when there is
        // no telling. What the game writes while it runs touches nothing.
        std::optional<std::wstring> touched(const std::wstring& path, bool moved) {
            if (path.empty()) {
                return std::wstring();
            }
            std::vector<std::wstring> parts;
            for (size_t start = 0;;) {
                size_t slash = path.find_first_of(L"\\/", start);
                parts.push_back(path.substr(start, slash - start));
                if (slash == std::wstring::npos) {
                    break;
                }
                start = slash + 1;
            }
            if (!sameName(parts[0], L"versions") || (parts.size() <= 2 && !moved)) {
                return std::nullopt;
            }
            if (parts.size() <= 2) {
                return parts.size() == 1 ? std::wstring() : parts[1];
            }
            const std::wstring settings(blb::instance::settings_file.begin(), blb::instance::settings_file.end());
            if (parts.size() == 3 &&
                (sameName(parts[2], settings) ||
                 (parts[2].size() > 5 && sameName(parts[2].substr(parts[2].size() - 5), L".json") &&
                  !ignoredRuntimeJson(parts[2])))) {
                return parts[1];
            }
            return std::nullopt;
        }

        // Watches the game folders that exist now, if they are not the ones watched already.
        void follow() {
            std::vector<std::filesystem::path> folders;
            for (const Source& source : roots) {
                if (source.exists) {
                    folders.push_back(source.root);
                }
            }
            if (folders == watch.folders() && !watch.needsRestart()) {
                return;
            }
            watch.start(folders, [](const std::filesystem::path& folder, const std::wstring& path, bool moved) {
                std::optional<std::wstring> version = touched(path, moved);
                if (!version) {
                    return;
                }
                {
                    std::lock_guard<std::mutex> guard(changesLock);
                    if (version->empty()) {
                        changes.everything = true;
                    } else {
                        changes.versions[folder].insert(Platform::narrow(*version));
                    }
                }
                changedAt = Clock::now().time_since_epoch().count();
            });
        }

        void appendInstances(Scan& out, const Source& source, std::vector<blb::instance::instance> found) {
            for (auto& info : found) {
                Entry entry;
                entry.source = source.key;
                entry.key = keyOf(source.key, info.id);
                entry.info = std::move(info);
                out.entries.push_back(std::move(entry));
            }
        }

        Scan scan(const std::vector<Source>& from, blb::instance::isolation_mode isolation, uint64_t revision) {
            Scan out;
            out.revision = revision;
            // It reads what changed so far.
            {
                std::lock_guard<std::mutex> guard(changesLock);
                changes = Changes();
            }
            for (const Source& source : from) {
                std::error_code error;
                bool exists = std::filesystem::is_directory(source.root, error);
                out.exists[source.key] = exists;
                if (!exists) {
                    continue;
                }
                blb::instance::instance_manager with(blb::meta::game_layout(source.root), isolation);
                appendInstances(out, source, with.list());
            }
            return out;
        }

        size_t rankOf(const std::string& source) {
            return (size_t) (std::find_if(roots.begin(), roots.end(),
                                          [&](const Source& root) { return root.key == source; }) -
                             roots.begin());
        }

        void sortEntries() {
            std::unordered_map<std::string, size_t> ranks;
            for (size_t i = 0; i < roots.size(); i++) {
                ranks.emplace(roots[i].key, i);
            }
            std::unordered_map<std::string, std::unordered_map<std::string, size_t>> positions;
            for (const auto& [source, ids] : arranged) {
                std::unordered_map<std::string, size_t>& at = positions[source];
                for (size_t i = 0; i < ids.size(); i++) {
                    at.emplace(ids[i], i);
                }
            }
            std::vector<std::pair<size_t, size_t>> keys(entries.size());
            for (size_t i = 0; i < entries.size(); i++) {
                auto rank = ranks.find(entries[i].source);
                size_t position = SIZE_MAX;
                if (auto group = positions.find(entries[i].source); group != positions.end()) {
                    if (auto found = group->second.find(entries[i].info.id); found != group->second.end()) {
                        position = found->second;
                    }
                }
                keys[i] = {rank != ranks.end() ? rank->second : roots.size(), position};
            }
            std::vector<size_t> order(entries.size());
            std::iota(order.begin(), order.end(), (size_t) 0);
            std::stable_sort(order.begin(), order.end(), [&keys](size_t a, size_t b) { return keys[a] < keys[b]; });
            std::vector<Entry> sorted;
            sorted.reserve(entries.size());
            for (size_t i : order) {
                sorted.push_back(std::move(entries[i]));
            }
            for (size_t i = 0; i < sorted.size(); i++) {
                entries[i] = std::move(sorted[i]);
            }
        }

        void saveOrder() {
            Config::data()[ORDER] = arranged;
            if (!Config::save()) {
                notify(std::string(I18n::tr("instances.error.save_config")), true);
            }
        }

        void preserveSettings(Entry& entry, const Entry* old, uint64_t revision) {
            if (auto pending = pendingSaves.find(entry.key); pending != pendingSaves.end()) {
                entry.info.settings = pending->second.settings;
                entry.settingsRevision = pending->second.revision;
                return;
            }
            if (old == nullptr) {
                return;
            }
            // A save removes the dirty marker, but does not make older reads
            // current. Retain edits made after this read was requested too.
            if (old->settingsRevision > revision) {
                entry.info.settings = old->info.settings;
            }
            entry.settingsRevision = old->settingsRevision;
        }

        Source* sourceMutable(const std::string& key) {
            for (Source& source : roots) {
                if (source.key == key) {
                    return &source;
                }
            }
            return nullptr;
        }

        void apply(Scan& result) {
            std::unordered_map<std::string, const Entry*> previous;
            for (const Entry& entry : entries) {
                previous.emplace(entry.key, &entry);
            }
            std::vector<Entry> next;
            for (Entry& entry : result.entries) {
                const Source* source = sourceMutable(entry.source);
                if (source == nullptr) {
                    continue;
                }
                auto old = previous.find(entry.key);
                preserveSettings(entry, old != previous.end() ? old->second : nullptr, result.revision);
                place(entry, managerFor(source->root));
                next.push_back(std::move(entry));
            }
            // An import reads just one folder. A scan already in flight can also predate a newly added folder.
            for (Entry& entry : entries) {
                if (!result.exists.contains(entry.source) && sourceMutable(entry.source) != nullptr) {
                    next.push_back(std::move(entry));
                }
            }
            entries = std::move(next);
            sortEntries();
            for (Source& source : roots) {
                auto found = result.exists.find(source.key);
                if (found != result.exists.end()) {
                    source.exists = found->second;
                }
            }
            if (!result.partial) {
                scanned = true;
            }
            follow();
        }

        void runWorker() {
            for (;;) {
                Job job;
                {
                    std::unique_lock<std::mutex> guard(jobLock);
                    wake.wait(guard, [] { return stopping || !jobs.empty(); });
                    if (jobs.empty()) {
                        return;
                    }
                    job = std::move(jobs.front());
                    jobs.pop_front();
                }
                Continuation next;
                try {
                    next = job.work();
                } catch (const std::exception& error) {
                    std::string text = error.what();
                    next = [text, failed = std::move(job.failed)] {
                        if (failed) {
                            failed(text);
                        } else {
                            notify(I18n::trf("instances.error.operation_failed", text), true);
                        }
                    };
                }
                finished.post(std::move(next));
            }
        }

        // Tells of the instances read that the list does not have yet.
        void announce(const std::vector<Entry>& read) {
            std::vector<std::string> found;
            for (const Entry& entry : read) {
                if (std::none_of(entries.begin(), entries.end(),
                                 [&](const Entry& old) { return old.key == entry.key; }) &&
                    std::any_of(roots.begin(), roots.end(),
                                [&](const Source& source) { return source.key == entry.source; })) {
                    found.push_back(entry.info.id);
                }
            }
            if (found.size() == 1) {
                notify(I18n::trf("instances.announce.one", found.front()), false);
            } else if (found.size() > 1) {
                notify(I18n::trf("instances.announce.many", found.size()), false);
            }
        }

        void submit(Task task, Failure failed = {}) {
            {
                std::lock_guard<std::mutex> guard(jobLock);
                jobs.push_back(Job{std::move(task), std::move(failed)});
            }
            wake.notify_one();
        }

        void scanFailed(const std::string& error) {
            --scansInFlight;
            scanned = true;
            notify(I18n::trf("instances.error.scan_failed", error), true);
        }

        void loadConfig() {
            const nlohmann::json& doc = Config::data();
            if (auto it = doc.find("selectedInstance"); it != doc.end() && it->is_string()) {
                selection = it->get<std::string>();
            }
            if (auto it = doc.find("isolation"); it != doc.end() && it->is_string()) {
                if (auto parsed = blb::instance::parse_isolation(it->get<std::string>())) {
                    mode = *parsed;
                }
            }
            if (auto it = doc.find(ORDER); it != doc.end() && it->is_object()) {
                for (auto group = it->begin(); group != it->end(); ++group) {
                    if (!group.value().is_array()) {
                        continue;
                    }
                    std::vector<std::string>& ids = arranged[group.key()];
                    for (const nlohmann::json& id : group.value()) {
                        if (id.is_string()) {
                            ids.push_back(id.get<std::string>());
                        }
                    }
                }
            }
        }

        void saveConfig() {
            nlohmann::json& doc = Config::data();
            doc.erase("gameDirectory");
            doc["isolation"] = std::string(blb::instance::isolation_name(mode));
            doc["selectedInstance"] = selection;
            if (!Config::save()) {
                notify(std::string(I18n::tr("instances.error.save_config")), true);
            }
        }

        std::string folderKey(const std::filesystem::path& root) {
            std::string text = blb::to_lower(blb::path_to_utf8(root.lexically_normal()));
            while (!text.empty() && (text.back() == '\\' || text.back() == '/')) {
                text.pop_back();
            }
            return "dir-" + blb::to_hex(blb::sha1::digest(text)).substr(0, 10);
        }

        std::string folderLabel(const std::filesystem::path& root) {
            std::filesystem::path clean = root.lexically_normal();
            if (!clean.has_filename()) {
                clean = clean.parent_path();
            }
            std::string name = blb::path_to_utf8(clean.filename());
            if (blb::iequals(name, ".minecraft")) {
                std::string parent = blb::path_to_utf8(clean.parent_path().filename());
                if (!parent.empty()) {
                    return parent;
                }
            }
            return name.empty() ? Platform::display(clean) : name;
        }

        bool sameFolder(const std::filesystem::path& a, const std::filesystem::path& b) {
            std::error_code error;
            return std::filesystem::equivalent(a, b, error) || folderKey(a) == folderKey(b);
        }

        struct FolderImport {
            std::filesystem::path root;
            std::vector<blb::instance::instance> found;
            std::error_code error;
            bool emptyNested = false;
        };

        // A missing candidate is normal while looking for a game folder. Keep other errors for the caller.
        void ignoreMissing(std::error_code& error) {
            if (error == std::errc::no_such_file_or_directory || error == std::errc::not_a_directory) {
                error.clear();
            }
        }

        bool probeDirectory(const std::filesystem::path& path, std::error_code& error) {
            bool directory = std::filesystem::is_directory(path, error);
            ignoreMissing(error);
            return directory;
        }

        bool isVersionsFolder(const std::filesystem::path& path, const blb::meta::game_layout& layout,
                              std::error_code& error) {
            // An unrelated sibling named versions need not be accessible when checking for aliases.
            if (!blb::iequals(blb::path_to_utf8(path.filename()), "versions")) {
                return blb::fs::same_file(path, layout.versions());
            }
            bool same = std::filesystem::equivalent(path, layout.versions(), error);
            ignoreMissing(error);
            return same;
        }

        FolderImport readFolder(const std::filesystem::path& root, blb::instance::isolation_mode isolation) {
            FolderImport result;
            result.root = root;
            blb::instance::instance_manager with(blb::meta::game_layout(root), isolation);
            const auto versions = with.layout().versions();
            if (probeDirectory(versions, result.error)) {
                result.found = with.list();
                if (result.found.empty()) {
                    // list() also returns an empty list when the directory cannot be read.
                    std::filesystem::directory_iterator check(versions, result.error);
                    if (result.error) {
                        // The directory may have disappeared or been replaced by a file during the scan.
                        std::error_code error;
                        if (!probeDirectory(versions, error)) {
                            result.error = error;
                        }
                    }
                }
            }
            return result;
        }

        FolderImport resolveImport(const std::filesystem::path& picked, blb::instance::isolation_mode isolation) {
            std::error_code error;
            if (!probeDirectory(picked, error)) {
                if (error) {
                    return {picked, {}, error};
                }
                return {};
            }
            const auto folder = blb::meta::game_layout(picked).root();
            const auto parent = folder.parent_path();
            // An instance can have a versions directory of its own. Check its actual parent first.
            blb::meta::game_layout outer(parent.parent_path());
            if (isVersionsFolder(parent, outer, error) &&
                blb::instance::instance_manager(outer, isolation).exists(blb::path_to_utf8(folder.filename()))) {
                return readFolder(outer.root(), isolation);
            }
            if (!error && isVersionsFolder(folder, blb::meta::game_layout(parent), error)) {
                return readFolder(parent, isolation);
            }
            if (error) {
                return {picked, {}, error};
            }
            FolderImport result = readFolder(folder, isolation);
            if (!result.error && result.found.empty() && probeDirectory(folder / L".minecraft", result.error)) {
                FolderImport nested = readFolder(folder / L".minecraft", isolation);
                if (nested.error || !nested.found.empty()) {
                    return nested;
                }
                result.emptyNested = true;
            }
            return result;
        }

        void saveFolders() {
            nlohmann::json list = nlohmann::json::array();
            for (const Source& source : roots) {
                if (source.custom) {
                    list.push_back(blb::path_to_utf8(source.root));
                }
            }
            Config::data()[FOLDERS] = list;
            if (!Config::save()) {
                notify(std::string(I18n::tr("instances.error.save_config")), true);
            }
        }

        // Which folders the sidebar leaves out, and the order they come in; both are the player's, not the disk's.
        void loadPrefs() {
            const nlohmann::json& doc = Config::data();
            for (const std::string& key : blb::json_strings(doc, HIDDEN)) {
                hiddenKeys.insert(key);
            }
            std::vector<std::string> order = blb::json_strings(doc, FOLDER_ORDER);
            if (!order.empty()) {
                std::vector<bool> used(roots.size(), false);
                std::vector<Source> sorted;
                sorted.reserve(roots.size());
                for (const std::string& key : order) {
                    for (size_t i = 0; i < roots.size(); i++) {
                        if (!used[i] && roots[i].key == key) {
                            used[i] = true;
                            sorted.push_back(roots[i]);
                            break;
                        }
                    }
                }
                for (size_t i = 0; i < roots.size(); i++) {
                    if (!used[i]) {
                        sorted.push_back(roots[i]);
                    }
                }
                roots = std::move(sorted);
            }
            for (Source& source : roots) {
                source.hidden = hiddenKeys.count(source.key) != 0;
            }
        }

        void savePrefs() {
            std::vector<std::string> keys;
            keys.reserve(roots.size());
            for (const Source& source : roots) {
                keys.push_back(source.key);
            }
            Config::data()[FOLDER_ORDER] = keys;
            Config::data()[HIDDEN] = std::vector<std::string>(hiddenKeys.begin(), hiddenKeys.end());
            if (!Config::save()) {
                notify(std::string(I18n::tr("instances.error.save_config")), true);
            }
        }

        Source* folderSource(const std::filesystem::path& root) {
            for (Source& source : roots) {
                if (sameFolder(source.root, root)) {
                    return &source;
                }
            }
            return nullptr;
        }

        Source& registerFolder(const std::filesystem::path& root) {
            roots.push_back(Source{folderKey(root), folderLabel(root), root, true, true});
            hiddenKeys.erase(roots.back().key);
            saveFolders();
            savePrefs();
            return roots.back();
        }

        void finishImport(FolderImport result, uint64_t revision, const std::string& notice) {
            importingFolder = false;
            scansInFlight--;
            auto& [root, found, error, emptyNested] = result;
            if (root.empty()) {
                Notices::finish(notice, Notices::Kind::Failed, std::string(I18n::tr("instances.folder.not_found")),
                                4000);
                return;
            }
            if (error) {
#if defined(_WIN32)
                std::string message = error.category() == std::system_category()
                        ? blb::detail::last_error_message(static_cast<unsigned long>(error.value()))
                        : error.message();
#else
                std::string message = error.message();
#endif
                Notices::finish(notice, Notices::Kind::Failed, I18n::trf("instances.error.scan_failed", message), 4000);
                return;
            }
            const size_t count = found.size();
            Source* source = folderSource(root);
            if (source == nullptr && emptyNested) {
                source = folderSource(root / L".minecraft");
            }
            if (source == nullptr && count > 0) {
                source = &registerFolder(root);
            }
            if (source != nullptr) {
                if (count > 0 && source->hidden) {
                    setHidden(source->key, false);
                }
                // Keep using the registered path when the picker returned an alias.
                if (source->root != root) {
                    blb::meta::game_layout layout(source->root);
                    for (auto& info : found) {
                        info.directory = layout.version_dir(info.id);
                    }
                }
                Scan fresh;
                fresh.partial = true;
                fresh.revision = revision;
                fresh.exists[source->key] = true;
                appendInstances(fresh, *source, std::move(found));
                apply(fresh);
            }
            if (count == 0) {
                Notices::finish(notice, Notices::Kind::Failed, std::string(I18n::tr("instances.folder.no_instances")),
                                4000);
            } else {
                Notices::finish(notice, Notices::Kind::Done, I18n::trf("instances.folder.imported", count), 2500);
            }
        }

        void loadFolders() {
            const nlohmann::json& doc = Config::data();
            auto list = doc.find(FOLDERS);
            if (list == doc.end() || !list->is_array()) {
                return;
            }
            for (const nlohmann::json& item : *list) {
                if (!item.is_string()) {
                    continue;
                }
                std::filesystem::path root = blb::path_from_utf8(item.get<std::string>());
                if (folderSource(root) == nullptr) {
                    roots.push_back(Source{folderKey(root), folderLabel(root), root, false, true});
                }
            }
        }

        Entry* findMutable(const std::string& key) {
            for (Entry& entry : entries) {
                if (entry.key == key) {
                    return &entry;
                }
            }
            return nullptr;
        }

        bool writeSettings(const std::string& key, PendingSave& pending) {
            pending.attempted = Clock::now();
            Entry* entry = findMutable(key);
            // Keep the snapshot until a temporarily missing instance is read
            // again, so a scan cannot lose it between disk write and apply.
            if (entry == nullptr) return false;
            auto saved = managerFor(pending.root).save_settings(pending.id, pending.settings);
            if (!saved) {
                if (!pending.failed) {
                    notify(I18n::trf("instances.error.save_settings_retry", pending.id, saved.err().message), true);
                }
                pending.failed = true;
            } else {
                // A deferred save invalidates reads requested while it failed,
                // even when the edit itself predates those reads.
                entry->settingsRevision = ++settingsRevision;
            }
            return bool(saved);
        }

        void flushSaves() {
            for (auto it = pendingSaves.begin(); it != pendingSaves.end();) {
                if (writeSettings(it->first, it->second)) {
                    it = pendingSaves.erase(it);
                } else {
                    ++it;
                }
            }
        }

        // The instances to read again, by game folder, after their versions changed: those versions, the instances
        // made of them, and those that did not resolve, which may have lacked one of them.
        std::map<std::string, std::set<std::string>>
        affected(const std::map<std::filesystem::path, std::set<std::string>>& versions) {
            std::map<std::string, std::set<std::string>> out;
            for (const auto& [folder, changed] : versions) {
                auto source = std::find_if(roots.begin(), roots.end(),
                                           [&](const Source& root) { return root.root == folder; });
                if (source == roots.end()) {
                    continue;
                }
                std::set<std::string>& ids = out[source->key];
                std::set<std::string> names;
                for (const std::string& id : changed) {
                    ids.insert(id);
                    names.insert(blb::to_lower(id));
                }
                for (const Entry& entry : entries) {
                    if (entry.source == source->key &&
                        (!entry.info.valid ||
                         std::any_of(entry.info.chain.begin(), entry.info.chain.end(),
                                     [&](const std::string& id) { return names.count(blb::to_lower(id)) != 0; }))) {
                        ids.insert(entry.info.id);
                    }
                }
            }
            return out;
        }

        // Instances read again one by one: those read, and those found gone.
        struct Update {
            std::vector<Entry> read;
            std::vector<std::string> gone;
            uint64_t revision = 0;
        };

        Update reread(const std::vector<Source>& from, const std::map<std::string, std::set<std::string>>& ids,
                      blb::instance::isolation_mode isolation, uint64_t revision) {
            Update out;
            out.revision = revision;
            for (const Source& source : from) {
                auto wanted = ids.find(source.key);
                if (wanted == ids.end()) {
                    continue;
                }
                blb::instance::instance_manager with(blb::meta::game_layout(source.root), isolation);
                const auto folders = blb::fs::list_directory(with.layout().versions());
                std::set<std::string> read;
                for (const std::string& id : wanted->second) {
                    std::string actual = id;
                    if (!folders.contains(id)) {
                        // A case-only rename can leave both spellings in the watch events.
                        // Use the directory's spelling without folding distinct case-sensitive folders.
                        auto alias = std::find_if(folders.begin(), folders.end(), [&](const auto& folder) {
                            return folder.second.is_directory &&
                                   blb::fs::same_file(with.layout().version_dir(id),
                                                      with.layout().version_dir(folder.first));
                        });
                        if (alias != folders.end()) {
                            actual = alias->first;
                            out.gone.push_back(keyOf(source.key, id));
                        }
                    }
                    if (!read.insert(actual).second) continue;
                    auto info = with.get(actual);
                    if (!info) {
                        out.gone.push_back(keyOf(source.key, actual));
                        continue;
                    }
                    Entry entry;
                    entry.source = source.key;
                    entry.key = keyOf(source.key, actual);
                    entry.info = std::move(*info);
                    place(entry, with);
                    out.read.push_back(std::move(entry));
                }
            }
            return out;
        }

        // Takes in instances read again, keeping the settings still to be saved, in the order of a scan: by game
        // folder, then by name.
        void merge(Update& update) {
            for (Entry& entry : update.read) {
                const Source* source = sourceMutable(entry.source);
                if (source == nullptr) {
                    continue;
                }
                Entry* old = findMutable(entry.key);
                preserveSettings(entry, old, update.revision);
                place(entry, managerFor(source->root));
                if (old == nullptr) {
                    entries.push_back(std::move(entry));
                    continue;
                }
                *old = std::move(entry);
            }
            for (const std::string& key : update.gone) {
                std::erase_if(entries, [&](const Entry& entry) { return entry.key == key; });
            }
            std::stable_sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
                size_t rankA = rankOf(a.source);
                size_t rankB = rankOf(b.source);
                return rankA != rankB ? rankA < rankB : a.info.id < b.info.id;
            });
            sortEntries();
        }

        void syncSourceLabels() {
            uint64_t current = I18n::generation();
            if (labelGeneration == current) {
                return;
            }
            labelGeneration = current;
            for (Source& source : roots) {
                if (source.custom) {
                    continue;
                }
                if (source.key == "local") {
                    source.label = std::string(I18n::tr("instances.source.local"));
                }
#if !defined(_WIN32)
                else if (source.key == "appdata") {
                    source.label = std::string(I18n::tr("instances.source.default"));
                }
#endif
            }
        }

        void operate(const std::string& key, std::string_view statusKey, std::string_view activityKey,
                     const std::string& success, std::string_view failureKey,
                     std::function<blb::result<void>(const blb::instance::instance_manager&, const std::string& id)>
                             operation,
                     Done done) {
            const Entry* entry = findMutable(key);
            const Source* from = entry != nullptr ? sourceMutable(entry->source) : nullptr;
            if (from == nullptr) {
                if (done) {
                    done(std::string(I18n::tr("instances.error.not_found")));
                }
                return;
            }
            flushSaves();
            if (pendingSaves.contains(key)) {
                std::string error = std::string(I18n::tr("instances.error.settings_pending"));
                notify(error, true);
                if (done) done(error);
                return;
            }
            blb::instance::instance_manager with = managerFor(from->root);
            std::string id = entry->info.id;
            std::vector<Source> all = roots;
            blb::instance::isolation_mode isolation = mode;
            uint64_t revision = settingsRevision;
            running++;
            activityText = I18n::trf(activityKey, id);
            operating[key] = std::string(I18n::tr(statusKey));
            std::string notice = Notices::live(Notices::Kind::Info, activityText);
            submit([key, with, id, all, isolation, revision, success, failureKey, notice, operation,
                    done]() -> Continuation {
                blb::result<void> outcome = operation(with, id);
                std::string error = outcome ? std::string() : outcome.err().message;
                Scan fresh = scan(all, isolation, revision);
                return [key, success, failureKey, notice, done, error, fresh = std::move(fresh)]() mutable {
                    if (--running == 0) {
                        activityText.clear();
                    }
                    operating.erase(key);
                    apply(fresh);
                    if (error.empty()) {
                        Notices::finish(notice, Notices::Kind::Done, success, 2500);
                    } else {
                        Notices::finish(notice, Notices::Kind::Failed, I18n::trf(failureKey, error), 4000);
                    }
                    if (done) {
                        done(error);
                    }
                };
            }, [key, failureKey, notice, done](const std::string& error) {
                if (--running == 0) {
                    activityText.clear();
                }
                operating.erase(key);
                Notices::finish(notice, Notices::Kind::Failed, I18n::trf(failureKey, error), 4000);
                if (done) {
                    done(error);
                }
            });
        }

        std::string sourceOf(const std::string& key) {
            size_t slash = key.find('/');
            return slash == std::string::npos ? std::string() : key.substr(0, slash);
        }

        void rearrange(const std::string& key, const std::function<void(std::vector<std::string>&, size_t)>& edit) {
            size_t slash = key.find('/');
            auto found = arranged.find(sourceOf(key));
            if (slash == std::string::npos || found == arranged.end()) {
                return;
            }
            std::vector<std::string>& ids = found->second;
            auto at = std::find(ids.begin(), ids.end(), key.substr(slash + 1));
            if (at == ids.end()) {
                return;
            }
            edit(ids, (size_t) (at - ids.begin()));
            sortEntries();
            saveOrder();
        }
    }

    void init() {
        loadConfig();
        std::filesystem::path appData = Platform::defaultMinecraft();
        std::filesystem::path local = Platform::exeDirectory() / L".minecraft";
        std::error_code error;
        bool writable = Platform::userDirectory() == Platform::exeDirectory();
        if ((writable || std::filesystem::is_directory(local, error)) &&
            (appData.empty() || !std::filesystem::equivalent(appData, local, error))) {
            roots.push_back(Source{"local", std::string(I18n::tr("instances.source.local")), local, false});
        }
        if (!appData.empty()) {
#if defined(_WIN32)
            roots.push_back(Source{"appdata", "APPDATA", appData, false});
#else
            roots.push_back(Source{"appdata", std::string(I18n::tr("instances.source.default")), appData, false});
#endif
        }
        labelGeneration = I18n::generation();
        loadFolders();
        loadPrefs();
        worker = std::thread(runWorker);
        refresh();
    }

    void poll() {
        syncSourceLabels();
        finished.poll();
        Clock::time_point now = Clock::now();
        for (auto it = pendingSaves.begin(); it != pendingSaves.end();) {
            double delay = it->second.failed ? 2.0 : SAVE_DELAY;
            if (std::chrono::duration<double>(now - it->second.attempted).count() >= delay) {
                if (writeSettings(it->first, it->second)) {
                    it = pendingSaves.erase(it);
                } else {
                    ++it;
                }
            } else {
                ++it;
            }
        }
        // A missing root cannot notify us when it comes back. Probe only these
        // paths on the worker; read instance JSON only after a root reappears.
        if (scanned && scansInFlight == 0 && running == 0 && !Installer::running() &&
            !checkingRoots && now >= nextRootCheck) {
            nextRootCheck = now + std::chrono::seconds(2);
            std::vector<Source> missing;
            for (const Source& source : roots) {
                if (!source.exists) {
                    missing.push_back(source);
                }
            }
            if (!missing.empty()) {
                checkingRoots = true;
                submit([missing = std::move(missing)]() -> Continuation {
                    std::vector<Source> returned;
                    for (const Source& source : missing) {
                        std::error_code error;
                        if (std::filesystem::is_directory(source.root, error)) {
                            returned.push_back(source);
                        }
                    }
                    return [returned = std::move(returned)] {
                        checkingRoots = false;
                        for (const Source& source : returned) {
                            const Source* current = sourceMutable(source.key);
                            if (current != nullptr && current->root == source.root && !current->exists) {
                                refresh();
                                break;
                            }
                        }
                    };
                }, [](const std::string& error) {
                    checkingRoots = false;
                    notify(I18n::trf("instances.error.check_folders_failed", error), true);
                });
            }
        }
        // While the launcher changes instances itself, it reads them again when it is done anyway.
        Clock::rep at = changedAt;
        if (at != 0 && scanned && scansInFlight == 0 && running == 0 && !Installer::running() &&
            std::chrono::duration<double>(now - Clock::time_point(Clock::duration(at))).count() >= SETTLE &&
            changedAt.compare_exchange_strong(at, 0)) {
            Changes taken;
            {
                std::lock_guard<std::mutex> guard(changesLock);
                taken = std::move(changes);
                changes = Changes();
            }
            flushSaves();
            std::vector<Source> all = roots;
            blb::instance::isolation_mode isolation = mode;
            uint64_t revision = settingsRevision;
            if (taken.everything) {
                scansInFlight++;
                submit([all, isolation, revision]() -> Continuation {
                    Scan fresh = scan(all, isolation, revision);
                    return [fresh = std::move(fresh)]() mutable {
                        scansInFlight--;
                        if (running == 0 && !Installer::running()) {
                            announce(fresh.entries);
                        }
                        apply(fresh);
                    };
                }, scanFailed);
            } else if (!taken.versions.empty()) {
                // Only the instances the changes touch are read again.
                std::map<std::string, std::set<std::string>> ids = affected(taken.versions);
                scansInFlight++;
                submit([all, isolation, revision, ids]() -> Continuation {
                    Update update = reread(all, ids, isolation, revision);
                    return [update = std::move(update)]() mutable {
                        scansInFlight--;
                        if (running == 0 && !Installer::running()) {
                            announce(update.read);
                        }
                        merge(update);
                    };
                }, scanFailed);
            }
        }
    }

    void shutdown() {
        watch.stop();
        flushSaves();
        {
            std::lock_guard<std::mutex> guard(jobLock);
            stopping = true;
        }
        wake.notify_one();
        if (worker.joinable()) {
            worker.join();
        }
    }

    bool loading() {
        return !scanned;
    }

    const std::string& activity() {
        return activityText;
    }

    std::string activityOf(const std::string& key) {
        auto found = operating.find(key);
        return found != operating.end() ? found->second : std::string();
    }

    const std::vector<Source>& sources() {
        syncSourceLabels();
        return roots;
    }

    const Source* source(const std::string& key) {
        syncSourceLabels();
        return sourceMutable(key);
    }

    const Source* installSource(const std::string& preferred) {
        syncSourceLabels();
        if (const Source* chosen = source(preferred)) {
            return chosen;
        }
        const Source* fallback = nullptr;
        for (const Source& entry : roots) {
            if (entry.hidden) {
                continue;
            }
            if (entry.key == "local" && entry.exists) {
                return &entry;
            }
            if (fallback == nullptr) {
                fallback = &entry;
            }
        }
        if (fallback != nullptr) {
            return fallback;
        }
        return roots.empty() ? nullptr : &roots.front();
    }

    const Source* soleSource() {
        syncSourceLabels();
        const Source* only = nullptr;
        for (const Source& entry : roots) {
            if (!entry.exists || entry.hidden) {
                continue;
            }
            if (only != nullptr) {
                return nullptr;
            }
            only = &entry;
        }
        return only;
    }

    const std::vector<Entry>& list() {
        return entries;
    }

    const Entry* find(const std::string& key) {
        return findMutable(key);
    }

    bool hasModLoader(const Entry& entry) {
        return std::any_of(entry.info.loaders.begin(), entry.info.loaders.end(), [](const auto& loader) {
            return blb::install::is_primary_loader(loader.type) || loader.type == blb::install::loader_type::liteloader;
        });
    }

    std::string keyOf(const std::string& source, const std::string& id) {
        return source + "/" + id;
    }

    const std::string& selected() {
        return selection;
    }

    void select(const std::string& key) {
        if (key == selection) {
            return;
        }
        selection = key;
        saveConfig();
    }

    void arrange(const std::string& source, const std::vector<std::string>& keys) {
        std::unordered_map<std::string, const Entry*> byKey;
        for (const Entry& entry : entries) {
            byKey.emplace(entry.key, &entry);
        }
        std::vector<std::string> ids;
        for (const std::string& key : keys) {
            auto found = byKey.find(key);
            if (found != byKey.end() && found->second->source == source) {
                ids.push_back(found->second->info.id);
            }
        }
        arranged[source] = ids;
        sortEntries();
        saveOrder();
    }

    blb::instance::isolation_mode isolation() {
        return mode;
    }

    bool inheritVanilla() {
        const nlohmann::json& doc = Config::data();
        auto it = doc.find("inheritVanilla");
        return it != doc.end() && it->is_boolean() && it->get<bool>();
    }

    void setInheritVanilla(bool on) {
        Config::data()["inheritVanilla"] = on;
        Config::save();
    }

    std::vector<std::string> dependents(const std::string& key) {
        std::vector<std::string> out;
        const Entry* target = find(key);
        if (target == nullptr) {
            return out;
        }
        for (const Entry& entry : entries) {
            if (entry.key == key || entry.source != target->source) {
                continue;
            }
            const std::vector<std::string>& chain = entry.info.chain;
            if (std::find(chain.begin(), chain.end(), target->info.id) != chain.end()) {
                out.push_back(entry.info.id);
            }
        }
        return out;
    }

    void setIsolation(blb::instance::isolation_mode next) {
        if (next == mode) {
            return;
        }
        mode = next;
        for (Entry& entry : entries) {
            if (const Source* from = sourceMutable(entry.source)) {
                place(entry, managerFor(from->root));
            }
        }
        saveConfig();
    }

    void refresh() {
        refresh(nullptr);
    }

    void refresh(std::function<void()> done) {
        flushSaves();
        std::vector<Source> all = roots;
        blb::instance::isolation_mode isolation = mode;
        uint64_t revision = settingsRevision;
        scansInFlight++;
        submit([all, isolation, revision, done]() -> Continuation {
            Scan fresh = scan(all, isolation, revision);
            return [fresh = std::move(fresh), done]() mutable {
                scansInFlight--;
                apply(fresh);
                if (done) {
                    done();
                }
            };
        }, [done](const std::string& error) {
            scanFailed(error);
            if (done) {
                done();
            }
        });
    }

    void createFolder(const std::string& key) {
        const Source* target = sourceMutable(key);
        if (target == nullptr) {
            return;
        }
        std::error_code error;
        std::filesystem::create_directories(target->root / L"versions", error);
        if (error) {
            notify(I18n::trf("instances.folder.create_failed", Platform::display(target->root), error.message()),
                   true);
            return;
        }
        notify(I18n::trf("instances.folder.created", Platform::display(target->root)), false);
        refresh();
    }

    void readLoaders(const std::string& key,
                     std::function<void(blb::result<std::vector<blb::install::loader_info>>)> done) {
        const Entry* entry = find(key);
        const Source* from = entry != nullptr ? source(entry->source) : nullptr;
        if (from == nullptr) {
            done(blb::make_error(blb::errc::not_found, std::string(I18n::tr("instances.error.not_found"))));
            return;
        }
        flushSaves();
        if (pendingSaves.contains(key)) {
            done(blb::make_error(blb::errc::io, std::string(I18n::tr("instances.error.settings_pending"))));
            return;
        }
        auto with = managerFor(from->root);
        std::string id = entry->info.id;
        submit([with, id, done]() -> Continuation {
            auto result = blb::instance::installed_loaders(with, id);
            return [result = std::move(result), done] { done(result); };
        }, [done](const std::string& message) { done(blb::make_error(blb::errc::io, message)); });
    }

    std::string addFolder(const std::filesystem::path& picked) {
        syncSourceLabels();
        std::error_code error;
        if (picked.empty() || !std::filesystem::is_directory(picked, error)) {
            return std::string(I18n::tr("instances.folder.not_found"));
        }
        blb::meta::game_layout layout(picked);
        std::filesystem::path root = layout.root();
        if (!std::filesystem::is_directory(layout.versions(), error) &&
            std::filesystem::is_directory(root / L".minecraft", error)) {
            root /= L".minecraft";
        }
        if (const Source* source = folderSource(root)) {
            return I18n::trf("instances.folder.already_added", source->label);
        }
        const Source& added = registerFolder(root);
        notify(I18n::trf("instances.folder.added", added.label), false);
        refresh();
        return {};
    }

    bool importing() {
        return importingFolder;
    }

    void importFolder(const std::filesystem::path& picked) {
        if (picked.empty() || importingFolder) {
            return;
        }
        flushSaves();
        importingFolder = true;
        scansInFlight++;
        std::string notice = Notices::live(Notices::Kind::Info, std::string(I18n::tr("common.importing")));
        submit(
                [picked, isolation = mode, revision = settingsRevision, notice]() -> Continuation {
                    FolderImport result = resolveImport(picked, isolation);
                    return [result = std::move(result), revision, notice]() mutable {
                        finishImport(std::move(result), revision, notice);
                    };
                },
                [notice](const std::string& error) {
                    importingFolder = false;
                    scansInFlight--;
                    Notices::finish(notice, Notices::Kind::Failed, I18n::trf("instances.error.scan_failed", error),
                                    4000);
                });
    }

    void removeFolder(const std::string& key) {
        auto found = std::find_if(roots.begin(), roots.end(),
                                  [&](const Source& source) { return source.key == key && source.custom; });
        if (found == roots.end()) {
            return;
        }
        std::string label = found->label;
        flushSaves();
        if (std::any_of(pendingSaves.begin(), pendingSaves.end(), [&](const auto& item) {
                return item.second.root == found->root;
            })) {
            notify(std::string(I18n::tr("instances.folder.remove_pending_settings")), true);
            return;
        }
        roots.erase(found);
        hiddenKeys.erase(key);
        savePrefs();
        if (arranged.erase(key) != 0) {
            saveOrder();
        }
        entries.erase(
                std::remove_if(entries.begin(), entries.end(), [&](const Entry& entry) { return entry.source == key; }),
                entries.end());
        saveFolders();
        notify(I18n::trf("instances.folder.removed", label), false);
        refresh();
    }

    void setHidden(const std::string& key, bool hidden) {
        Source* found = sourceMutable(key);
        if (found == nullptr || found->hidden == hidden) {
            return;
        }
        found->hidden = hidden;
        if (hidden) {
            hiddenKeys.insert(key);
        } else {
            hiddenKeys.erase(key);
        }
        savePrefs();
    }

    void moveSource(const std::string& key, int delta) {
        auto found = std::find_if(roots.begin(), roots.end(), [&](const Source& source) { return source.key == key; });
        if (found == roots.end() || delta == 0) {
            return;
        }
        long long from = found - roots.begin();
        long long to = from + delta;
        if (to < 0 || to >= (long long) roots.size()) {
            return;
        }
        std::swap(roots[(size_t) from], roots[(size_t) to]);
        savePrefs();
    }

    void editSettings(const std::string& key, const std::function<void(blb::instance::instance_settings&)>& edit) {
        Entry* entry = findMutable(key);
        const Source* from = entry != nullptr ? sourceMutable(entry->source) : nullptr;
        if (from == nullptr) {
            return;
        }
        edit(entry->info.settings);
        entry->settingsRevision = ++settingsRevision;
        place(*entry, managerFor(from->root));
        bool failed = pendingSaves.contains(key) && pendingSaves.at(key).failed;
        pendingSaves[key] = PendingSave{Clock::now(), from->root, entry->info.id,
                                      entry->info.settings, entry->settingsRevision, failed};
    }

    void rename(const std::string& key, const std::string& to, Done done) {
        std::string renamed = keyOf(sourceOf(key), to);
        operate(
                key, "instances.rename.status", "instances.rename.activity", I18n::trf("instances.rename.done", to),
                "instances.rename.failed",
                [to](const blb::instance::instance_manager& with, const std::string& id) {
                    return with.rename(id, to);
                },
                [key, renamed, to, done](const std::string& error) {
                    if (error.empty() && selection == key) {
                        select(renamed);
                    }
                    if (error.empty()) {
                        rearrange(key, [to](std::vector<std::string>& ids, size_t at) { ids[at] = to; });
                    }
                    if (done) {
                        done(error);
                    }
                });
    }

    void duplicate(const std::string& key, const std::string& to, Done done) {
        operate(
                key, "instances.duplicate.status", "instances.duplicate.activity",
                I18n::trf("instances.duplicate.done", to), "instances.duplicate.failed",
                [to](const blb::instance::instance_manager& with, const std::string& id) {
                    return with.duplicate(id, to, true);
                },
                [key, to, done](const std::string& error) {
                    if (error.empty()) {
                        rearrange(key, [to](std::vector<std::string>& ids, size_t at) {
                            ids.insert(ids.begin() + (long long) at + 1, to);
                        });
                    }
                    if (done) {
                        done(error);
                    }
                });
    }

    void remove(const std::string& key, Done done) {
        pendingSaves.erase(key);
        const Entry* entry = findMutable(key);
        std::string name = entry != nullptr ? entry->info.id : key;
        operate(
                key, "instances.remove.status", "instances.remove.activity", I18n::trf("instances.remove.done", name),
                "common.delete_failed",
                [](const blb::instance::instance_manager& with, const std::string& id) { return with.remove(id); },
                [key, done](const std::string& error) {
                    if (error.empty()) {
                        rearrange(key, [](std::vector<std::string>& ids, size_t at) {
                            ids.erase(ids.begin() + (long long) at);
                        });
                    }
                    if (done) {
                        done(error);
                    }
                });
    }

    namespace {
        // A recycle bin failure leaves the files untouched; the interface decides whether to delete them for good.
        void removeWith(const std::string& key, bool toRecycle, std::function<void(const Removal&)> done) {
            pendingSaves.erase(key);
            const Entry* entry = findMutable(key);
            const Source* from = entry != nullptr ? sourceMutable(entry->source) : nullptr;
            if (from == nullptr) {
                if (done) {
                    Removal removal;
                    removal.reason = std::string(I18n::tr("instances.error.not_found"));
                    done(removal);
                }
                return;
            }
            flushSaves();
            blb::instance::instance_manager with = managerFor(from->root);
            std::string id = entry->info.id;
            std::filesystem::path folder = with.layout().version_dir(id);
            std::vector<Source> all = roots;
            blb::instance::isolation_mode isolation = mode;
            uint64_t revision = settingsRevision;
            running++;
            std::string activity = std::string(
                    I18n::tr(toRecycle ? "instances.remove.status" : "instances.remove.status_permanent"));
            activityText =
                    I18n::trf(toRecycle ? "instances.remove.activity" : "instances.remove.activity_permanent", id);
            operating[key] = activity;
            std::string notice = Notices::live(Notices::Kind::Info, activityText);
            submit(
                    [folder, toRecycle, all, isolation, revision, key, id, notice, done]() -> Continuation {
                        Removal removal;
                        Deletion::Outcome outcome =
                                toRecycle ? Deletion::recycle(folder) : Deletion::removePermanent(folder);
                        removal.ok = outcome.ok;
                        removal.recycled = outcome.recycled;
                        removal.needsPermanent = outcome.needsPermanent;
                        removal.tooLarge = outcome.tooLarge;
                        removal.reason = outcome.reason;
                        Scan fresh = scan(all, isolation, revision);
                        return [removal, fresh = std::move(fresh), key, id, notice, done, toRecycle]() mutable {
                            if (--running == 0) {
                                activityText.clear();
                            }
                            operating.erase(key);
                            apply(fresh);
                            if (removal.ok) {
                                rearrange(key, [](std::vector<std::string>& ids, size_t at) {
                                    ids.erase(ids.begin() + (long long) at);
                                });
                                Notices::finish(notice, Notices::Kind::Done,
                                                I18n::trf(toRecycle ? "common.recycled"
                                                                    : "common.deleted_permanent",
                                                          id),
                                                2500);
                            } else if (removal.needsPermanent) {
                                Notices::finish(notice, Notices::Kind::Failed,
                                                std::string(I18n::tr("instances.remove.recycle_failed_confirm")),
                                                3000);
                            } else {
                                Notices::finish(notice, Notices::Kind::Failed,
                                                I18n::trf("common.delete_failed", removal.reason), 4000);
                            }
                            if (done) {
                                done(removal);
                            }
                        };
                    },
                    [key, notice, done](const std::string& error) {
                        if (--running == 0) {
                            activityText.clear();
                        }
                        operating.erase(key);
                        Notices::finish(notice, Notices::Kind::Failed, I18n::trf("common.delete_failed", error),
                                        4000);
                        if (done) {
                            Removal removal;
                            removal.reason = error;
                            done(removal);
                        }
                    });
        }
    }

    void removeToRecycle(const std::string& key, RemoveDone done) {
        removeWith(key, true, [done](const Removal& removal) {
            if (done) {
                done(removal);
            }
        });
    }

    void removePermanent(const std::string& key, Done done) {
        removeWith(key, false, [done](const Removal& removal) {
            if (done) {
                done(removal.ok ? std::string() : removal.reason);
            }
        });
    }

    namespace {
        enum class IdProblem { None, TooLong, Empty, Dot, InvalidCharacter, TrailingDotOrSpace, AlreadyExists };

        IdProblem inspectId(const std::string& source, const std::string& id) {
            if (id.size() > 128) {
                return IdProblem::TooLong;
            }
            switch (blb::fs::check_component(id)) {
                case blb::fs::component_error::empty: return IdProblem::Empty;
                case blb::fs::component_error::dot: return IdProblem::Dot;
                case blb::fs::component_error::invalid_character: return IdProblem::InvalidCharacter;
                case blb::fs::component_error::trailing_dot_or_space: return IdProblem::TrailingDotOrSpace;
                case blb::fs::component_error::none: break;
            }
            const Source* target = sourceMutable(source);
            std::error_code error;
            if (target != nullptr &&
                std::filesystem::exists(blb::meta::game_layout(target->root).version_dir(id), error)) {
                return IdProblem::AlreadyExists;
            }
            return IdProblem::None;
        }

        std::string describeIdProblem(IdProblem problem) {
            switch (problem) {
                case IdProblem::TooLong: return std::string(I18n::tr("instances.id.too_long"));
                case IdProblem::Empty: return std::string(I18n::tr("instances.id.empty"));
                case IdProblem::Dot: return std::string(I18n::tr("instances.id.invalid"));
                case IdProblem::InvalidCharacter: return std::string(I18n::tr("instances.id.invalid_chars"));
                case IdProblem::TrailingDotOrSpace: return std::string(I18n::tr("instances.id.trailing_dot_or_space"));
                case IdProblem::AlreadyExists: return std::string(I18n::tr("instances.id.already_exists"));
                case IdProblem::None: break;
            }
            return std::string();
        }
    }

    std::string checkId(const std::string& source, const std::string& id) {
        return describeIdProblem(inspectId(source, id));
    }

    std::string checkInstallId(const std::string& source, const std::string& id) {
        IdProblem problem = inspectId(source, id);
        if (problem != IdProblem::AlreadyExists) {
            return describeIdProblem(problem);
        }
        const Source* target = sourceMutable(source);
        bool real = target != nullptr &&
                blb::meta::find_version_json(blb::meta::game_layout(target->root), id).has_value();
        return real ? describeIdProblem(problem) : std::string();
    }

    std::string freeId(const std::string& source, const std::string& base) {
        if (checkId(source, base).empty()) {
            return base;
        }
        for (int n = 2; n < 1000; n++) {
            std::string candidate = base + "-" + std::to_string(n);
            if (checkId(source, candidate).empty()) {
                return candidate;
            }
        }
        return base;
    }

    void notify(const std::string& text, bool error) {
        Notices::add(error ? Notices::Kind::Failed : Notices::Kind::Done, text, error ? 4000 : 2500);
    }
}
