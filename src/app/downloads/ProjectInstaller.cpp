#include "app/downloads/ProjectInstaller.h"
#include "app/downloads/Recent.h"
#include "app/system/AsyncTasks.h"
#include "app/instances/Instances.h"
#include "app/instances/ModManager.h"
#include "app/instances/Mods.h"
#include "app/system/Config.h"
#include "app/system/Platform.h"
#include "app/system/Notices.h"
#include "app/system/Transfers.h"

#include <core/base/json.hpp>

#include <core/base/cancellation.hpp>
#include <core/base/fs.hpp>
#include <core/base/hash.hpp>
#include <core/base/i18n.hpp>
#include <core/base/progress.hpp>
#include <core/base/strings.hpp>
#include <core/base/win_util.hpp>
#include <core/base/zip.hpp>
#include <core/installer/game_installer.hpp>
#include <core/meta/game_layout.hpp>
#include <core/modpack/modpack.hpp>
#include <core/network/download_client.hpp>
#include <core/network/mirror_provider.hpp>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <algorithm>
#include <cwctype>
#include <atomic>
#include <cctype>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>

namespace ProjectInstaller {

    namespace blb = b_launcher_base;

    namespace {
        using Continuation = AsyncTasks::Continuation;

        constexpr size_t DEPENDENCY_LIMIT = 512;
        constexpr size_t LOOKUP_THREADS = 6;

        struct Task {
            std::atomic<int> state{(int) State::Idle};
            std::atomic<float> fraction{-1.0f};
            uint64_t transfer = 0;
            std::shared_ptr<blb::cancellation_source> cancelling;
        };

        AsyncTasks background;
        using TaskKey = std::pair<std::string, std::filesystem::path>;
        std::map<TaskKey, std::shared_ptr<Task>> tasks;
        std::map<std::string, Plan> plans;
        Recent planUse;
        uint64_t batches = 0;

        std::filesystem::path worldDirectory(const Instances::Entry& entry) {
            if (entry.gameDirectory.empty()) return {};
            // Resolve the game directory even when saves has not been created yet.
            return blb::fs::real_path(blb::fs::real_path(entry.gameDirectory) / "saves");
        }

        std::shared_ptr<Task> findTask(const std::string& versionId, const std::string& instanceKey) {
            std::filesystem::path directory;
            if (!instanceKey.empty()) {
                const auto* entry = Instances::find(instanceKey);
                if (entry == nullptr) return {};
                directory = worldDirectory(*entry);
                if (directory.empty()) return {};
            }
            auto found = tasks.find({versionId, directory});
            return found == tasks.end() ? nullptr : found->second;
        }

        struct CheckedFile {
            uint64_t size = 0;
            int64_t modified = 0;
            std::optional<blb::sha1_digest> digest;
            bool ready = false;
        };
        std::map<std::string, std::shared_ptr<CheckedFile>> checkedFiles;
        Recent checkedUse;

        bool matches(const Addons::File& file, const std::filesystem::path& path) {
            auto stat = blb::fs::stat(path);
            if (!stat.exists || stat.is_directory ||
                (file.size >= 0 && stat.size != (uint64_t) file.size)) return false;
            if (file.sha1.empty()) return true;
            auto expected = blb::parse_sha1(file.sha1);
            if (!expected) return false;
            std::string key = blb::path_to_utf8(blb::fs::absolute(path));
            checkedUse.use(key);
            auto& checked = checkedFiles[key];
            if (!checked || checked->size != stat.size || checked->modified != stat.mtime) {
                checked = std::make_shared<CheckedFile>();
                checked->size = stat.size;
                checked->modified = stat.mtime;
                background.run([path, checked](blb::cancellation_token token) -> Continuation {
                    std::optional<blb::sha1_digest> digest;
                    try {
                        if (auto read = blb::sha1_file(path, token)) {
                            digest = *read;
                        }
                        auto now = blb::fs::stat(path);
                        if (!now.exists || now.size != checked->size || now.mtime != checked->modified) {
                            digest.reset();
                        }
                    } catch (const std::exception&) {
                        digest.reset();
                    }
                    return [checked, digest] {
                        checked->digest = digest;
                        checked->ready = true;
                    };
                }, {});
            }
            return checked->digest && *checked->digest == *expected;
        }

        void run(const std::shared_ptr<Task>& task, std::function<Continuation(blb::cancellation_token)> work) {
            background.run(
                    [work = std::move(work), task](blb::cancellation_token token) -> Continuation {
                        std::shared_ptr<blb::cancellation_source> cancelling = task->cancelling;
                        uint64_t transfer = task->transfer;
                        blb::cancellation_registration link = token.on_cancel([cancelling] { cancelling->cancel(); });
                        token = cancelling->token();
                        Continuation next;
                        try {
                            next = work(token);
                        } catch (const std::exception& error) {
                            std::string message = error.what();
                            Transfers::finish(transfer, Transfers::State::Failed, message);
                            task->state = (int) State::Failed;
                            next = [message] {
                                Notices::add(Notices::Kind::Failed,
                                             I18n::trf("downloads.installer.download_failed_reason", message), 5000);
                            };
                        } catch (...) {
                            Transfers::finish(transfer, Transfers::State::Failed);
                            task->state = (int) State::Failed;
                            next = [] {
                                Notices::add(Notices::Kind::Failed,
                                             std::string(I18n::tr("downloads.installer.download_failed_retry")), 5000);
                            };
                        }
                        if (!next) {
                            Transfers::finish(transfer,
                                              cancelling->is_cancelled() ? Transfers::State::Cancelled
                                                                         : Transfers::State::Failed);
                            task->state = (int) State::Failed;
                        }
                        return next;
                    },
                    {});
        }

        std::shared_ptr<Task> begin(const std::string& versionId, Transfers::Spec spec,
                                    const std::filesystem::path& directory = {}) {
            std::shared_ptr<Task>& task = tasks[{versionId, directory}];
            if (!task) {
                task = std::make_shared<Task>();
            }
            task->state = (int) State::Running;
            task->fraction = -1.0f;
            auto cancelling = std::make_shared<blb::cancellation_source>();
            task->cancelling = cancelling;
            spec.kind = Transfers::Kind::Project;
            spec.cancel = [cancelling] { cancelling->cancel(); };
            task->transfer = Transfers::begin(std::move(spec));
            return task;
        }

        Transfers::Spec specOf(const std::string& title, const std::string& icon, const std::filesystem::path& folder,
                               const std::string& instance = {}) {
            Transfers::Spec spec;
            spec.title = title;
            spec.icon = icon;
            spec.folder = folder;
            spec.instance = instance;
            return spec;
        }

        class Progress final : public blb::progress_sink {
        public:
            explicit Progress(std::shared_ptr<Task> task) : task(std::move(task)) {}

            void on_progress(const blb::progress_event& event) override {
                std::lock_guard<std::mutex> guard(sizesLock);
                std::string name(event.task);
                if (event.total_bytes > 0) {
                    sizes[name] = {event.done_bytes, event.total_bytes};
                }
                unsigned long long done = 0;
                unsigned long long total = 0;
                for (const auto& size : sizes) {
                    done += size.second.first;
                    total += size.second.second;
                }
                task->fraction = total > 0 ? (float) ((double) std::min(done, total) / (double) total) : -1.0f;
                Transfers::report(task->transfer, event);
            }

        private:
            std::shared_ptr<Task> task;
            std::mutex sizesLock;
            std::map<std::string, std::pair<unsigned long long, unsigned long long>> sizes;
        };

        blb::net::download_task taskAt(const Addons::File& file, const std::filesystem::path& target) {
            if (!target.has_filename() || blb::fs::stat(target).is_link) {
                throw std::runtime_error(std::string(I18n::tr("downloads.installer.invalid_save_location")));
            }
            blb::net::download_task task;
            task.urls = Addons::fileUrls(file.url);
            task.target = target;
            task.size = file.size;
            if (!file.sha1.empty()) {
                task.sha1 = blb::parse_sha1(file.sha1);
            }
            return task;
        }

        blb::net::download_task taskFor(const Addons::File& file, const std::filesystem::path& directory) {
            if (!blb::fs::safe_filename(file.filename) || directory.empty()) {
                throw std::runtime_error(std::string(I18n::tr("downloads.installer.invalid_filename_or_dir")));
            }
            auto target = directory / blb::path_from_utf8(file.filename);
            if (!blb::fs::is_inside(directory, target) || blb::fs::stat(target).is_link) {
                throw std::runtime_error(std::string(I18n::tr("downloads.installer.path_outside_or_link")));
            }
            return taskAt(file, target);
        }

        std::string download(const std::vector<blb::net::download_task>& files, const std::shared_ptr<Task>& task,
                             blb::cancellation_token token) {
            Progress sink(task);
            blb::progress_tracker tracker(&sink, "download");
            blb::net::download_client client;
            blb::net::download_report report = client.run(files, &tracker, token);
            if (report.ok()) {
                return {};
            }
            return report.failures.front().reason.message;
        }

        bool sameName(const std::wstring& a, const std::wstring& b) {
#if defined(_WIN32)
            return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL;
#else
            return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](wchar_t x, wchar_t y) {
                       return std::towlower(x) == std::towlower(y);
                   });
#endif
        }

        bool junk(const std::string& name) {
            return name.starts_with("__MACOSX/");
        }

#if defined(_WIN32)
        bool validUtf8(std::string_view text) {
            return text.empty() ||
                    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), (int) text.size(), nullptr, 0) > 0;
        }

        bool formatCode(char c) {
            char lower = (char) std::tolower((unsigned char) c);
            return (lower >= '0' && lower <= '9') || (lower >= 'a' && lower <= 'f') || (lower >= 'k' && lower <= 'o') ||
                    lower == 'r' || lower == 'x';
        }

        UINT legacyPage(const std::string& name) {
            for (size_t i = 0; i + 1 < name.size(); i++) {
                if (!formatCode(name[i + 1])) {
                    continue;
                }
                switch ((unsigned char) name[i]) {
                    case 0x15: return 437;
                    case 0xF5: return 850;
                    case 0xA7: return 1252;
                    default: break;
                }
            }
            return GetOEMCP();
        }

        std::string fromCodePage(const std::string& bytes, UINT page) {
            if (bytes.empty()) {
                return {};
            }
            DWORD flags = page == 437 ? MB_USEGLYPHCHARS : 0;
            int wide = MultiByteToWideChar(page, flags, bytes.data(), (int) bytes.size(), nullptr, 0);
            if (wide <= 0) {
                return bytes;
            }
            std::wstring buffer((size_t) wide, L'\0');
            MultiByteToWideChar(page, flags, bytes.data(), (int) bytes.size(), buffer.data(), wide);
            return blb::detail::wide_to_utf8(buffer);
        }
#else
        bool validUtf8(std::string_view text) {
            for (size_t i = 0; i < text.size();) {
                unsigned char lead = (unsigned char) text[i];
                size_t more = lead < 0x80   ? 0
                        : (lead >> 5) == 6  ? 1
                        : (lead >> 4) == 14 ? 2
                        : (lead >> 3) == 30 ? 3
                                            : 4;
                if (more == 4 || i + more >= text.size()) {
                    return false;
                }
                for (size_t k = 1; k <= more; k++) {
                    if (((unsigned char) text[i + k] & 0xC0) != 0x80) {
                        return false;
                    }
                }
                i += more + 1;
            }
            return true;
        }

        std::string fromLatin1(const std::string& bytes) {
            std::string out;
            for (unsigned char c : bytes) {
                if (c < 0x80) {
                    out += (char) c;
                } else {
                    out += (char) (0xC0 | (c >> 6));
                    out += (char) (0x80 | (c & 0x3F));
                }
            }
            return out;
        }
#endif

        std::string entryName(const std::string& raw) {
#if defined(_WIN32)
            std::string name = validUtf8(raw) ? raw : fromCodePage(raw, legacyPage(raw));
#else
            std::string name = validUtf8(raw) ? raw : fromLatin1(raw);
#endif
            std::replace(name.begin(), name.end(), '\\', '/');
            return name;
        }

        std::vector<std::string> worldRoots(const std::vector<blb::zip_entry>& entries) {
            std::vector<std::string> found;
            for (const blb::zip_entry& entry : entries) {
                std::string name = entryName(entry.name);
                if (entry.directory || junk(name)) {
                    continue;
                }
                size_t slash = name.rfind('/');
                if ((slash == std::string::npos ? name : name.substr(slash + 1)) == "level.dat") {
                    found.push_back(slash == std::string::npos ? std::string() : name.substr(0, slash + 1));
                }
            }
            std::sort(found.begin(), found.end(),
                      [](const std::string& a, const std::string& b) { return a.size() < b.size(); });
            std::vector<std::string> roots;
            for (const std::string& root : found) {
                if (std::none_of(roots.begin(), roots.end(),
                                 [&](const std::string& outer) { return root.starts_with(outer); })) {
                    roots.push_back(root);
                }
            }
            return roots;
        }

        std::string worldName(const std::string& root, const std::string& fallback) {
            std::string name = root.empty() ? fallback : root.substr(0, root.size() - 1);
            size_t slash = name.rfind('/');
            if (slash != std::string::npos) {
                name = name.substr(slash + 1);
            }
            name = std::string(blb::trim(blb::fs::filter_filename(blb::strip_formatting(name))));
            size_t last = name.find_last_not_of(". ");
            name.resize(last == std::string::npos ? 0 : last + 1);
            return blb::fs::safe_filename(name) ? name : std::string("World");
        }

        // create must claim the destination without overwriting it. An existence
        // check followed by a write lets concurrent world installs share a path.
        template <class Create>
        std::filesystem::path createUniquePath(const std::filesystem::path& folder, const std::string& stem,
                                               const std::string& extension, Create create) {
            for (uint64_t i = 1;; ++i) {
                std::string suffix = i == 1 ? std::string() : " (" + std::to_string(i) + ")";
                auto target = folder / blb::path_from_utf8(stem + suffix + extension);
                std::error_code error;
                if (create(target, error)) return target;
                if (error && error != std::errc::file_exists) {
                    throw std::filesystem::filesystem_error(
                            std::string(I18n::tr("downloads.installer.create_path_failed")), target, error);
                }
            }
        }

        std::filesystem::path createWorldDirectory(const std::filesystem::path& parent, const std::string& name) {
            return createUniquePath(parent, name, {}, [](const auto& target, auto& error) {
                return std::filesystem::create_directory(target, error);
            });
        }

        std::vector<std::string> extractWorlds(blb::zip_reader& zip, const std::filesystem::path& saves,
                                               const std::string& title, blb::cancellation_token token) {
            auto entries = zip.entries();
            if (!entries) {
                throw std::runtime_error(entries.err().message);
            }
            std::vector<std::string> roots = worldRoots(*entries);
            if (roots.empty()) {
                throw std::runtime_error(std::string(I18n::tr("downloads.installer.world_no_level_dat")));
            }
            std::vector<std::string> names;
            for (const std::string& root : roots) {
                std::filesystem::path folder = createWorldDirectory(saves, worldName(root, title));
                std::optional<blb::error> failure;
                auto visited = zip.for_each([&](const blb::zip_entry& entry, blb::zip_reader& reader) {
                    if (token.is_cancelled()) {
                        failure = blb::make_error(blb::errc::cancelled, "cancelled");
                        return false;
                    }
                    std::string name = entryName(entry.name);
                    if (entry.directory || name.ends_with('/') || junk(name) || !name.starts_with(root)) {
                        return true;
                    }
                    std::string relative = name.substr(root.size());
                    std::filesystem::path target = folder / blb::path_from_utf8(relative);
                    if (relative.empty() || !blb::fs::safe_relative(relative) || !blb::fs::is_inside(folder, target)) {
                        return true;
                    }
                    if (auto done = reader.extract_current(target); !done) {
                        failure = done.err();
                        return false;
                    }
                    return true;
                });
                if (!visited && !failure) {
                    failure = visited.err();
                }
                if (failure) {
                    (void) blb::fs::remove_all(folder);
                    if (failure->code == blb::errc::cancelled) {
                        return {};
                    }
                    throw std::runtime_error(failure->message);
                }
                names.push_back(blb::path_to_utf8(folder.filename()));
            }
            return names;
        }

        std::vector<std::filesystem::path> superseded(const std::vector<blb::net::download_task>& files,
                                                      const std::filesystem::path& folder) {
            std::set<std::string> ids;
            for (const blb::net::download_task& file : files) {
                auto info = blb::modpack::read_mod(file.target);
                if (info && !info->id.empty()) {
                    ids.insert(info->id);
                }
            }
            std::vector<std::filesystem::path> out;
            if (ids.empty()) {
                return out;
            }
            for (const blb::modpack::mod_info& mod : blb::modpack::scan_mods(folder)) {
                if (mod.id.empty() || ids.count(mod.id) == 0) {
                    continue;
                }
                bool fresh = std::any_of(files.begin(), files.end(), [&](const blb::net::download_task& file) {
                    std::error_code error;
                    return std::filesystem::equivalent(file.target, mod.file, error);
                });
                if (!fresh) {
                    out.push_back(mod.file);
                }
            }
            return out;
        }

        size_t recycle(const std::vector<std::filesystem::path>& outdated) {
            size_t replaced = 0;
            for (const std::filesystem::path& old : outdated) {
                if (Platform::recycle(old)) {
                    replaced++;
                } else {
                    Notices::add(Notices::Kind::Failed,
                                 I18n::trf("downloads.installer.recycle_old_failed", blb::path_to_utf8(old.filename())),
                                 5000);
                }
            }
            return replaced;
        }

        void finish(const std::shared_ptr<Task>& task, bool ok, const std::string& text, const std::string& problem) {
            Transfers::finish(task->transfer, ok ? Transfers::State::Done : Transfers::State::Failed,
                              ok ? std::string() : problem);
            task->state = (int) (ok ? State::Done : State::Failed);
            Notices::add(ok ? Notices::Kind::Done : Notices::Kind::Failed, text, ok ? 3000 : 5000);
        }

        std::string kindCount(Addons::Kind kind, size_t count) {
            if (kind == Addons::Kind::Mod) {
                return count == 1 ? I18n::trf("downloads.installer.count_mod_one", count)
                                  : I18n::trf("downloads.installer.count_mod_other", count);
            }
            if (kind == Addons::Kind::ResourcePack) {
                return count == 1 ? I18n::trf("downloads.installer.count_resourcepack_one", count)
                                  : I18n::trf("downloads.installer.count_resourcepack_other", count);
            }
            return count == 1 ? I18n::trf("downloads.installer.count_shader_one", count)
                              : I18n::trf("downloads.installer.count_shader_other", count);
        }

        std::string kindBatchFailed(Addons::Kind kind, const std::string& problem) {
            if (kind == Addons::Kind::Mod) {
                return I18n::trf("downloads.installer.batch_failed_mod", problem);
            }
            if (kind == Addons::Kind::ResourcePack) {
                return I18n::trf("downloads.installer.batch_failed_resourcepack", problem);
            }
            return I18n::trf("downloads.installer.batch_failed_shader", problem);
        }

        blb::result<std::vector<Addons::Version>> resolveDependencies(
                const Addons::Version& root, const std::string& gameVersion,
                const std::string& loader, blb::cancellation_token token) {
            using Key = std::pair<Addons::Source, std::string>;
            if (root.id.empty() || root.projectId.empty()) {
                return blb::make_error(blb::errc::parse, std::string(I18n::tr("downloads.installer.mod_missing_info")));
            }
            Key rootKey{root.source, root.projectId};
            std::map<Key, Addons::Version> selected{{rootKey, root}};
            std::map<Key, Addons::Version> cached{{{root.source, root.id}, root}};
            std::map<Key, blb::error> unavailable;
            auto fetch = [&](Addons::Source source, const std::string& project,
                             const std::string& version) -> blb::result<Addons::Version> {
                BLB_TRY(token.check());
                Key lookup{source, version.empty() ? "project:" + project : "version:" + version};
                if (auto failed = unavailable.find(lookup); failed != unavailable.end()) return failed->second;
                auto found = cached.find({source, version});
                if (version.empty() || found == cached.end()) {
                    auto response = version.empty()
                            ? Addons::fetchProjectVersions(source, project, gameVersion, loader, token)
                            : Addons::fetchVersion(source, version, token);
                    BLB_TRY(token.check());
                    if (!response.ok || response.versions.empty()) {
                        std::string reason = response.error.empty()
                                ? std::string(I18n::tr("downloads.dependencies.no_compatible_version"))
                                : response.error;
                        auto error = blb::make_error(
                                blb::errc::network,
                                I18n::trf("downloads.installer.dep_fetch_failed", version.empty() ? project : version,
                                          reason));
                        unavailable.emplace(lookup, error);
                        return error;
                    }
                    auto value = std::move(response.versions.front());
                    if (value.id.empty() || value.projectId.empty() ||
                        (!version.empty() && value.id != version)) {
                        return blb::make_error(blb::errc::parse,
                                               std::string(I18n::tr("downloads.installer.dep_invalid_version")));
                    }
                    value.source = source;
                    found = cached.insert_or_assign(Key{source, value.id}, value).first;
                }
                if (!project.empty() && found->second.projectId != project) {
                    return blb::make_error(blb::errc::parse,
                                           std::string(I18n::tr("downloads.installer.dep_project_mismatch")));
                }
                return found->second;
            };

            for (size_t round = 0; round < DEPENDENCY_LIMIT; ++round) {
                BLB_TRY(token.check());
                size_t knownBefore = selected.size();
                std::map<Key, std::set<std::string>> pins{{rootKey, {root.id}}};
                std::set<Key> visited;
                std::vector<Key> queue{rootKey};
                std::vector<Addons::Version> reached;
                std::optional<blb::error> failure;
                for (size_t i = 0; i < queue.size(); ++i) {
                    Key key = queue[i];
                    if (!visited.insert(key).second) continue;
                    const auto& value = selected.at(key);
                    reached.push_back(value);
                    for (const auto& dependency : value.dependencies) {
                        if (!dependency.required) continue;
                        std::string project = dependency.projectId;
                        if (project.empty()) {
                            if (dependency.versionId.empty()) {
                                return blb::make_error(blb::errc::parse,
                                                       std::string(I18n::tr("downloads.installer.dep_missing_info")));
                            }
                            auto exact = fetch(value.source, {}, dependency.versionId);
                            if (!exact) {
                                if (exact.err().code == blb::errc::cancelled) return exact.err();
                                failure = exact.err();
                                continue;
                            }
                            project = exact->projectId;
                        }
                        Key next{value.source, project};
                        if (!dependency.versionId.empty()) pins[next].insert(dependency.versionId);
                        if (!selected.contains(next)) {
                            if (selected.size() >= DEPENDENCY_LIMIT) {
                                return blb::make_error(blb::errc::parse,
                                                       std::string(I18n::tr("downloads.installer.too_many_deps")));
                            }
                            auto candidate = fetch(value.source, project, dependency.versionId);
                            if (!candidate) {
                                if (candidate.err().code == blb::errc::cancelled) return candidate.err();
                                failure = candidate.err();
                                continue;
                            }
                            selected.emplace(next, std::move(*candidate));
                        }
                        queue.push_back(next);
                    }
                }
                bool changed = false;
                for (const auto& [key, versions] : pins) {
                    if (versions.size() != 1) continue;
                    auto current = selected.find(key);
                    if (current != selected.end() && current->second.id == *versions.begin()) continue;
                    auto exact = fetch(key.first, key.second, *versions.begin());
                    if (!exact) {
                        if (exact.err().code == blb::errc::cancelled) return exact.err();
                        failure = exact.err();
                        continue;
                    }
                    selected[key] = std::move(*exact);
                    changed = true;
                }
                // A pin can replace an unconstrained choice. Rebuild reachable
                // dependencies before judging conflicts or downloading files,
                // since dependencies of the replaced version no longer apply.
                if (changed || (failure && selected.size() != knownBefore)) continue;
                for (const auto& [key, versions] : pins) {
                    if (versions.size() > 1) {
                        std::vector<std::string> ids(versions.begin(), versions.end());
                        return blb::make_error(
                                blb::errc::incompatible,
                                I18n::trf("downloads.installer.dep_version_conflict", key.second,
                                          blb::join(ids, I18n::tr("common.list_separator"))));
                    }
                }
                if (failure) return *failure;
                return reached;
            }
            return blb::make_error(blb::errc::incompatible,
                                   std::string(I18n::tr("downloads.installer.dep_constraints_unsatisfied")));
        }

        struct Lookup {
            std::optional<Addons::Version> root;
            std::vector<Addons::Version> dependencies;
            bool resolved = true;
        };

        Lookup lookup(const Pick& pick, Addons::Kind kind, const std::string& gameVersion, const std::string& loader,
                      blb::cancellation_token token) {
            Lookup out;
            bool failed = false;
            for (const auto& [source, project] : pick.projects) {
                Addons::Fetched response = Addons::fetchProjectVersions(source, project, gameVersion, loader, token);
                failed = failed || !response.ok;
                for (const Addons::Version& version : response.versions) {
                    if (version.file() != nullptr &&
                        (!out.root || (out.root->type != "release" && version.type == "release"))) {
                        out.root = version;
                        out.root->source = source;
                    }
                }
                if (out.root || token.is_cancelled()) {
                    break;
                }
            }
            if (!out.root) {
                out.resolved = !failed;
                return out;
            }
            if (kind != Addons::Kind::Mod) {
                return out;
            }
            auto resolved = resolveDependencies(*out.root, gameVersion, loader, token);
            if (!resolved) {
                out.resolved = false;
                return out;
            }
            out.dependencies.assign(resolved->begin() + (resolved->empty() ? 0 : 1), resolved->end());
            return out;
        }

        std::vector<Lookup> lookupAll(const std::vector<Pick>& picks, Addons::Kind kind, const std::string& gameVersion,
                                      const std::string& loader, blb::cancellation_token token) {
            std::vector<Lookup> found(picks.size());
            std::atomic<size_t> next{0};
            auto work = [&] {
                for (size_t i = next++; i < picks.size() && !token.is_cancelled(); i = next++) {
                    try {
                        found[i] = lookup(picks[i], kind, gameVersion, loader, token);
                    } catch (...) {
                        found[i].resolved = false;
                    }
                }
            };
            std::vector<std::thread> workers;
            for (size_t i = 1; i < std::min(LOOKUP_THREADS, picks.size()); i++) {
                workers.emplace_back(work);
            }
            work();
            for (std::thread& worker : workers) {
                worker.join();
            }
            return found;
        }

        std::filesystem::path saveFolder() {
            std::error_code error;
            std::filesystem::path folder = blb::path_from_utf8(blb::json_text(Config::data(), "saveAsFolder"));
            if (folder.empty() || !std::filesystem::is_directory(folder, error)) {
                const Instances::Source* source = Instances::installSource("");
                folder = source != nullptr && std::filesystem::is_directory(source->root, error)
                        ? source->root
                        : Platform::userDirectory();
            }
            return folder;
        }
    }

    const Plan& plan(const Addons::Version& version, const std::string& gameVersion, const std::string& loader) {
        std::string key = std::to_string((int) version.source) + ":" + version.id + "|" + gameVersion + "|" + loader;
        planUse.use(key);
        auto found = plans.find(key);
        if (found != plans.end()) {
            return found->second;
        }
        Plan& entry = plans[key];
        Addons::Version root = version;
        background.run(
                [key, root, gameVersion, loader](blb::cancellation_token token) -> Continuation {
                    auto resolved = resolveDependencies(root, gameVersion, loader, token);
                    Plan result;
                    if (!resolved) {
                        if (resolved.err().code == blb::errc::cancelled) {
                            return nullptr;
                        }
                        result.status = Addons::Status::Failed;
                        result.error = resolved.err().message;
                    } else {
                        result.status = Addons::Status::Ready;
                        result.dependencies.assign(resolved->begin() + (resolved->empty() ? 0 : 1), resolved->end());
                    }
                    return [key, result = std::move(result)]() mutable { plans[key] = std::move(result); };
                },
                [key](const std::string& error) -> Continuation {
                    return [key, error] {
                        plans[key].status = Addons::Status::Failed;
                        plans[key].error = error;
                    };
                });
        return entry;
    }

    bool busy() {
        for (const auto& [key, task] : tasks) {
            if (task->state.load() == (int) State::Running) {
                return true;
            }
        }
        return false;
    }

    State state(const std::string& versionId, const std::string& instanceKey) {
        auto task = findTask(versionId, instanceKey);
        return task ? (State) task->state.load() : State::Idle;
    }

    float progress(const std::string& versionId, const std::string& instanceKey) {
        auto task = findTask(versionId, instanceKey);
        return task ? task->fraction.load() : -1.0f;
    }

    std::string folder(Addons::Kind kind) {
        switch (kind) {
            case Addons::Kind::Mod: return "mods";
            case Addons::Kind::ResourcePack: return "resourcepacks";
            case Addons::Kind::Shader: return "shaderpacks";
            default: return {};
        }
    }

    std::string loaderOf(const std::string& instanceKey) {
        const Instances::Entry* entry = Instances::find(instanceKey);
        if (entry == nullptr) {
            return {};
        }
        for (const blb::install::loader_info& loader : entry->info.loaders) {
            switch (loader.type) {
                case blb::install::loader_type::forge: return "forge";
                case blb::install::loader_type::neoforge: return "neoforge";
                case blb::install::loader_type::cleanroom: return "forge";
                case blb::install::loader_type::fabric: return "fabric";
                case blb::install::loader_type::legacy_fabric: return "legacy-fabric";
                case blb::install::loader_type::quilt: return "quilt";
                case blb::install::loader_type::liteloader: return "liteloader";
                default: break;
            }
        }
        return {};
    }

    bool installed(const Addons::Version& version, Addons::Kind kind, const std::string& instanceKey) {
        const Instances::Entry* entry = Instances::find(instanceKey);
        const Addons::File* file = version.file();
        std::string sub = folder(kind);
        if (entry == nullptr || file == nullptr || sub.empty() || !blb::fs::safe_filename(file->filename)) {
            return false;
        }
        return matches(*file, entry->gameDirectory / sub / blb::path_from_utf8(file->filename));
    }

    void install(const Addons::Version& version, Addons::Kind kind, const std::string& title,
                 const std::string& instanceKey, std::optional<std::vector<Addons::Version>> picked,
                 const std::string& icon) {
        const Instances::Entry* entry = Instances::find(instanceKey);
        const Addons::File* file = version.file();
        std::string sub = folder(kind);
        if (entry == nullptr || file == nullptr || sub.empty() || state(version.id) == State::Running) {
            return;
        }
        std::filesystem::path target = entry->gameDirectory / sub;
        std::shared_ptr<Task> task = begin(version.id, specOf(title, icon, target, instanceKey));
        std::string gameVersion = entry->info.minecraft_version;
        std::string loader = loaderOf(instanceKey);
        std::string instanceName = entry->info.id;
        Addons::Version chosen = version;
        run(task,
            [task, target, gameVersion, loader, chosen, kind, title, instanceName, instanceKey,
             picked](blb::cancellation_token token) -> Continuation {
                std::vector<blb::net::download_task> files;
                std::vector<std::wstring> names;
                auto add = [&](const Addons::Version& version) {
                    const Addons::File* file = version.file();
                    if (file == nullptr || file->url.empty()) {
                        throw std::runtime_error(std::string(I18n::tr("downloads.installer.invalid_mod_file")));
                    }
                    auto task = taskFor(*file, target);
                    auto name = task.target.filename().wstring();
                    if (std::any_of(names.begin(), names.end(),
                                    [&](const auto& existing) { return sameName(existing, name); })) {
                        throw std::runtime_error(I18n::trf("downloads.installer.filename_conflict", file->filename));
                    }
                    names.push_back(std::move(name));
                    files.push_back(std::move(task));
                };
                add(chosen);
                int dependencies = 0;
                if (picked) {
                    for (const Addons::Version& found : *picked) {
                        const auto* file = found.file();
                        if (file == nullptr || !blb::fs::safe_filename(file->filename)) {
                            throw std::runtime_error(std::string(I18n::tr("downloads.installer.dep_no_valid_file")));
                        }
                        add(found);
                        dependencies++;
                    }
                } else if (kind == Addons::Kind::Mod) {
                    auto resolved = resolveDependencies(chosen, gameVersion, loader, token);
                    if (!resolved) {
                        if (resolved.err().code == blb::errc::cancelled) return nullptr;
                        throw std::runtime_error(resolved.err().message);
                    }
                    for (size_t i = 1; i < resolved->size(); ++i) {
                        const auto& found = (*resolved)[i];
                        const auto* file = found.file();
                        if (file == nullptr || !blb::fs::safe_filename(file->filename)) {
                            throw std::runtime_error(std::string(I18n::tr("downloads.installer.dep_no_valid_file")));
                        }
                        // The downloader verifies size and hash before reusing an existing file.
                        add(found);
                        dependencies++;
                    }
                }
                std::error_code error;
                std::filesystem::create_directories(target, error);
                std::string problem = download(files, task, token);
                if (token.is_cancelled()) {
                    return nullptr;
                }
                std::vector<std::filesystem::path> outdated;
                if (problem.empty() && kind == Addons::Kind::Mod) {
                    outdated = superseded(files, target);
                }
                return [task, problem, title, instanceName, instanceKey, kind, dependencies, outdated] {
                    if (!problem.empty()) {
                        finish(task, false, I18n::trf("downloads.installer.install_failed", title, problem), problem);
                        return;
                    }
                    size_t replaced = recycle(outdated);
                    if (kind == Addons::Kind::Mod) {
                        Mods::scan(instanceKey);
                    }
                    std::string text;
                    if (dependencies == 1) {
                        text = I18n::trf("downloads.installer.installed_with_dep", title, instanceName, dependencies);
                    } else if (dependencies > 1) {
                        text = I18n::trf("downloads.installer.installed_with_deps", title, instanceName, dependencies);
                    } else {
                        text = I18n::trf("downloads.installer.installed", title, instanceName);
                    }
                    if (replaced > 0) {
                        text = I18n::trf("downloads.installer.with_old_recycled", text);
                    }
                    finish(task, true, text, {});
                };
            });
    }

    void installAll(const std::vector<Pick>& picks, Addons::Kind kind, const std::string& instanceKey) {
        const Instances::Entry* entry = Instances::find(instanceKey);
        std::string sub = folder(kind);
        if (entry == nullptr || sub.empty() || picks.empty()) {
            return;
        }
        using Key = std::pair<Addons::Source, std::string>;
        std::set<Key> present;
        if (kind == Addons::Kind::Mod) {
            for (const Mods::Mod& mod : Mods::of(instanceKey).mods) {
                for (Addons::Source source : {Addons::Source::Modrinth, Addons::Source::CurseForge}) {
                    if (const ModManager::Remote* remote = ModManager::remote(mod, source)) {
                        present.insert({source, remote->projectId});
                    }
                }
            }
        }
        std::filesystem::path target = entry->gameDirectory / sub;
        std::shared_ptr<Task> task =
                begin("batch:" + std::to_string(++batches),
                      specOf(kindCount(kind, picks.size()), picks.front().icon, target, instanceKey));
        std::string gameVersion = entry->info.minecraft_version;
        std::string loader = kind == Addons::Kind::Mod ? loaderOf(instanceKey) : std::string();
        std::string instanceName = entry->info.id;
        run(task,
            [task, picks, kind, present, target, gameVersion, loader, instanceName,
             instanceKey](blb::cancellation_token token) -> Continuation {
                Transfers::stage(task->transfer, std::string(I18n::tr("downloads.installer.finding_compatible")));
                std::vector<Lookup> found = lookupAll(picks, kind, gameVersion, loader, token);
                if (token.is_cancelled()) {
                    return nullptr;
                }
                std::set<Key> taken;
                for (const Lookup& each : found) {
                    if (each.root && each.resolved) {
                        taken.insert({each.root->source, each.root->projectId});
                    }
                }
                std::vector<blb::net::download_task> files;
                std::vector<std::wstring> names;
                auto add = [&](const Addons::Version& version) {
                    const Addons::File* file = version.file();
                    if (file == nullptr || file->url.empty() || !blb::fs::safe_filename(file->filename)) {
                        return false;
                    }
                    blb::net::download_task next = taskFor(*file, target);
                    std::wstring name = next.target.filename().wstring();
                    if (std::any_of(names.begin(), names.end(),
                                    [&](const std::wstring& existing) { return sameName(existing, name); })) {
                        return false;
                    }
                    names.push_back(std::move(name));
                    files.push_back(std::move(next));
                    return true;
                };
                std::vector<std::string> missing;
                std::vector<std::string> broken;
                size_t installed = 0;
                for (size_t i = 0; i < found.size(); i++) {
                    if (!found[i].resolved) {
                        broken.push_back(picks[i].title);
                    } else if (!found[i].root) {
                        missing.push_back(picks[i].title);
                    } else if (add(*found[i].root)) {
                        installed++;
                    }
                }
                int dependencies = 0;
                for (const Lookup& each : found) {
                    if (!each.root || !each.resolved) {
                        continue;
                    }
                    for (const Addons::Version& dependency : each.dependencies) {
                        Key key{dependency.source, dependency.projectId};
                        if (present.count(key) == 0 && taken.insert(key).second && add(dependency)) {
                            dependencies++;
                        }
                    }
                }
                std::string_view listSep = I18n::tr("common.list_separator");
                std::vector<std::string> skipped;
                if (!missing.empty()) {
                    skipped.push_back(I18n::trf("downloads.installer.skipped_no_compatible", blb::join(missing, listSep)));
                }
                if (!broken.empty()) {
                    skipped.push_back(I18n::trf("downloads.installer.skipped_fetch_failed", blb::join(broken, listSep)));
                }
                std::string left = blb::join(skipped, I18n::tr("downloads.installer.clause_separator"));
                if (files.empty()) {
                    std::string problem = left.empty()
                            ? std::string(I18n::tr("downloads.installer.no_downloadable_files"))
                            : left;
                    return [task, kind, problem] { finish(task, false, kindBatchFailed(kind, problem), problem); };
                }
                Transfers::stage(task->transfer, std::string());
                std::error_code error;
                std::filesystem::create_directories(target, error);
                std::string problem = download(files, task, token);
                if (token.is_cancelled()) {
                    return nullptr;
                }
                std::vector<std::filesystem::path> outdated;
                if (problem.empty() && kind == Addons::Kind::Mod) {
                    outdated = superseded(files, target);
                }
                return [task, problem, instanceName, instanceKey, kind, installed, dependencies, outdated, left] {
                    if (!problem.empty()) {
                        finish(task, false, kindBatchFailed(kind, problem), problem);
                        return;
                    }
                    size_t replaced = recycle(outdated);
                    if (kind == Addons::Kind::Mod) {
                        Mods::scan(instanceKey);
                    }
                    std::string what = kindCount(kind, installed);
                    std::string text;
                    if (dependencies == 1) {
                        text = I18n::trf("downloads.installer.batch_installed_with_dep", what, instanceName,
                                         dependencies);
                    } else if (dependencies > 1) {
                        text = I18n::trf("downloads.installer.batch_installed_with_deps", what, instanceName,
                                         dependencies);
                    } else {
                        text = I18n::trf("downloads.installer.batch_installed", what, instanceName);
                    }
                    if (replaced > 0) {
                        text = I18n::trf("downloads.installer.with_old_recycled", text);
                    }
                    if (!left.empty()) {
                        text = I18n::trf("downloads.installer.with_skipped", text, left);
                    }
                    finish(task, true, text, {});
                };
            });
    }

    void saveAs(const Addons::Version& version, const std::string& title, const std::string& icon) {
        const Addons::File* file = version.file();
        if (file == nullptr || state(version.id) == State::Running) {
            return;
        }
        std::optional<std::filesystem::path> picked =
                Platform::pickSaveAs(saveFolder() / blb::path_from_utf8(file->filename));
        if (!picked || state(version.id) == State::Running) {
            return;
        }
        Config::data()["saveAsFolder"] = blb::path_to_utf8(picked->parent_path());
        Config::save();
        Addons::File chosen = *file;
        std::filesystem::path target = *picked;
        std::shared_ptr<Task> task = begin(version.id, specOf(title, icon, target.parent_path()));
        std::string name = blb::path_to_utf8(target.filename());
        run(task, [task, chosen, target, title, name](blb::cancellation_token token) -> Continuation {
            std::vector<blb::net::download_task> files = {taskAt(chosen, target)};
            std::string problem = download(files, task, token);
            if (token.is_cancelled()) {
                return nullptr;
            }
            return [task, problem, title, name] {
                finish(task, problem.empty(),
                       problem.empty() ? I18n::trf("downloads.installer.downloaded_file", name)
                                       : I18n::trf("downloads.installer.download_item_failed", title, problem),
                       problem);
            };
        });
    }

    void saveTo(const Addons::Version& version, const std::filesystem::path& folder, const std::string& title,
                const std::string& icon) {
        const Addons::File* file = version.file();
        if (file == nullptr || state(version.id) == State::Running) {
            return;
        }
        std::shared_ptr<Task> task = begin(version.id, specOf(title, icon, folder));
        Addons::File chosen = *file;
        std::string where = Platform::display(folder);
        run(task, [task, chosen, folder, title, where](blb::cancellation_token token) -> Continuation {
            // Construct and validate the target inside the task so rejection
            // also clears Running and reports an ordinary download failure.
            std::vector<blb::net::download_task> files = {taskFor(chosen, folder)};
            std::string problem = download(files, task, token);
            if (token.is_cancelled()) {
                return nullptr;
            }
            return [task, problem, title, where] {
                finish(task, problem.empty(),
                       problem.empty() ? I18n::trf("downloads.installer.saved_to", title, where)
                                       : I18n::trf("downloads.installer.download_item_failed", title, problem),
                       problem);
            };
        });
    }

    void saveAllAs(const Addons::Version& version, const std::vector<Addons::Version>& dependencies,
                   const std::string& title, const std::string& icon) {
        if (version.file() == nullptr || state(version.id) == State::Running) {
            return;
        }
        std::optional<std::filesystem::path> picked = Platform::pickFolder(saveFolder());
        if (!picked || state(version.id) == State::Running) {
            return;
        }
        Config::data()["saveAsFolder"] = blb::path_to_utf8(*picked);
        Config::save();
        std::vector<Addons::File> chosen = {*version.file()};
        for (const Addons::Version& dependency : dependencies) {
            if (const Addons::File* file = dependency.file()) {
                chosen.push_back(*file);
            }
        }
        std::filesystem::path folder = *picked;
        std::shared_ptr<Task> task = begin(version.id, specOf(title, icon, folder));
        std::string where = Platform::display(folder);
        int extra = (int) chosen.size() - 1;
        run(task, [task, chosen, folder, title, where, extra](blb::cancellation_token token) -> Continuation {
            std::vector<blb::net::download_task> files;
            for (const Addons::File& file : chosen) {
                files.push_back(taskFor(file, folder));
            }
            std::string problem = download(files, task, token);
            if (token.is_cancelled()) {
                return nullptr;
            }
            return [task, problem, title, where, extra] {
                std::string message;
                if (!problem.empty()) {
                    message = I18n::trf("downloads.installer.download_item_failed", title, problem);
                } else if (extra == 1) {
                    message = I18n::trf("downloads.installer.saved_to_with_dep", title, where, extra);
                } else if (extra > 1) {
                    message = I18n::trf("downloads.installer.saved_to_with_deps", title, where, extra);
                } else {
                    message = I18n::trf("downloads.installer.saved_to", title, where);
                }
                finish(task, problem.empty(), message, problem);
            };
        });
    }

    void installWorld(const Addons::Version& version, const std::string& title, const std::string& instanceKey,
                      const std::string& icon) {
        const Instances::Entry* entry = Instances::find(instanceKey);
        const Addons::File* file = version.file();
        if (entry == nullptr || file == nullptr || state(version.id, instanceKey) == State::Running) {
            return;
        }
        std::filesystem::path saves = worldDirectory(*entry);
        if (saves.empty()) return;
        std::shared_ptr<Task> task = begin(version.id, specOf(title, icon, saves, instanceKey), saves);
        std::string instanceName = entry->info.id;
        Addons::File chosen = *file;
        run(task, [task, chosen, saves, title, instanceName](blb::cancellation_token token) -> Continuation {
            auto temporary = std::filesystem::temp_directory_path() / "b-launcher";
            if (auto made = blb::fs::create_directories(temporary); !made) {
                throw std::runtime_error(made.err().message);
            }
            auto scratch = createWorldDirectory(temporary, "world");
            struct Cleanup {
                const std::filesystem::path& directory;
                ~Cleanup() { (void) blb::fs::remove_all(directory); }
            } cleanup{scratch};
            std::vector<blb::net::download_task> files = {taskFor(chosen, scratch)};
            std::filesystem::path archive = files.front().target;
            std::string problem = download(files, task, token);
            if (token.is_cancelled()) {
                return nullptr;
            }
            if (!problem.empty()) {
                return [task, title, problem] {
                    finish(task, false, I18n::trf("downloads.installer.download_item_failed", title, problem), problem);
                };
            }
            std::vector<std::string> names;
            std::string failure;
            std::string kept;
            if (auto made = blb::fs::create_directories(saves); !made) {
                failure = made.err().message;
            } else if (auto opened = blb::zip_reader::open(archive); opened) {
                try {
                    names = extractWorlds(*opened, saves, title, token);
                } catch (const std::exception& exception) {
                    failure = exception.what();
                }
            } else {
                std::string stem = blb::path_to_utf8(archive.stem());
                std::string extension = blb::path_to_utf8(archive.extension());
                try {
                    auto copy = createUniquePath(saves, stem, extension, [&](const auto& target, auto& error) {
                        return std::filesystem::copy_file(archive, target, std::filesystem::copy_options::none, error);
                    });
                    kept = blb::path_to_utf8(copy.filename());
                } catch (const std::exception& exception) {
                    failure = exception.what();
                }
            }
            if (token.is_cancelled()) {
                return nullptr;
            }
            return [task, title, instanceName, names, failure, kept] {
                if (!failure.empty()) {
                    finish(task, false, I18n::trf("downloads.installer.install_failed", title, failure), failure);
                } else if (!kept.empty()) {
                    finish(task, true, I18n::trf("downloads.installer.world_not_zip", title, kept, instanceName), {});
                } else {
                    finish(task, true,
                           I18n::trf("downloads.installer.world_installed", title, instanceName,
                                     blb::join(names, I18n::tr("common.list_separator"))),
                           {});
                }
            };
        });
    }

    void poll() {
        background.poll();
        checkedUse.trim(checkedFiles, 128, [](const auto& file) { return file->ready; });
        planUse.trim(plans, 16, [](const Plan& plan) { return plan.status != Addons::Status::Loading; });
    }

    void shutdown() {
        background.stop();
    }
}
