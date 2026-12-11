#include "app/instances/Installer.h"
#include "app/instances/PackUpdates.h"
#include "app/downloads/CurseForge.h"
#include "app/downloads/DownloadSources.h"
#include "app/instances/Instances.h"
#include "app/system/Interface.h"
#include "app/system/Notices.h"
#include "app/system/Catalog.h"
#include "app/system/Transfers.h"

#include <core/base/cancellation.hpp>
#include <core/base/hash.hpp>
#include <core/base/i18n.hpp>
#include <core/base/progress.hpp>
#include <core/base/strings.hpp>
#include <core/installer/game_installer.hpp>
#include <core/installer/loader.hpp>
#include <core/instance/loader_editor.hpp>
#include <core/meta/game_layout.hpp>
#include <core/modpack/modpack.hpp>
#include <core/network/download_client.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <map>
#include <memory>
#include <mutex>
#include <string_view>
#include <thread>

namespace Installer {

    namespace {
        using Clock = std::chrono::steady_clock;

        constexpr std::chrono::milliseconds LINGER{700};

        bool busy = false;
        std::thread worker;
        std::shared_ptr<blb::cancellation_source> cancelling;
        std::atomic<float> fraction{-1.0f};
        std::string sourceKey;
        bool lingering = false;
        Clock::time_point lingerUntil;
        Clock::time_point startedAt;
        std::string finishedKey;
        std::string packIcon;
        bool modifying = false;
        uint64_t transfer = 0;

        std::mutex lock;
        bool done = false;
        std::string installedId;
        std::string failure;
        bool cancelled = false;

        struct Tracked {
            Part part;
            std::string key;
            std::map<std::string, std::pair<uint64_t, uint64_t>> downloads{};
            std::map<std::string, double> speeds{};
            std::pair<uint64_t, uint64_t> checked{0, 0};
            uint64_t copied = 0;
        };

        std::vector<std::string> steps;

        std::string megabytes(double bytes) {
            char text[32];
            std::snprintf(text, sizeof(text), "%.1f", bytes / (1024.0 * 1024.0));
            return text;
        }

        std::string loaderShown(const std::string& name) {
            static const std::map<std::string, std::string> names = {
                    {"forge", "Forge"},
                    {"neoforge", "NeoForge"},
                    {"cleanroom", "Cleanroom"},
                    {"fabric", "Fabric"},
                    {"legacyfabric", "Legacy Fabric"},
                    {"quilt", "Quilt"},
                    {"liteloader", "LiteLoader"},
                    {"optifine", "OptiFine"},
                    {"fabric-api", "Fabric API"},
                    {"legacy-fabric-api", "Legacy Fabric API"},
                    {"quilt-api", "QSL"},
            };
            auto found = names.find(name);
            return found != names.end() ? found->second : name;
        }

        std::string describe(const std::string& step) {
            if (step == "pack") return std::string(I18n::tr("instances.installer.step_pack"));
            if (step == "modpack:version") return std::string(I18n::tr("instances.installer.step_modpack_version"));
            if (step == "modpack:resolve") return std::string(I18n::tr("instances.installer.step_modpack_resolve"));
            if (step == "modpack:files") return std::string(I18n::tr("instances.installer.step_modpack_files"));
            if (step == "modpack:overrides") return std::string(I18n::tr("instances.installer.step_modpack_overrides"));
            if (step == "modpack:instance-files") {
                return std::string(I18n::tr("instances.installer.step_modpack_instance_files"));
            }
            if (step == "vanilla:json") return std::string(I18n::tr("instances.installer.step_vanilla_json"));
            if (step == "vanilla:core") return std::string(I18n::tr("instances.installer.step_vanilla_core"));
            if (step == "vanilla:assets") return std::string(I18n::tr("instances.installer.step_vanilla_assets"));
            if (step.rfind("processor", 0) == 0) return std::string(I18n::tr("instances.installer.step_processor"));
            size_t colon = step.find(':');
            if (colon != std::string::npos) {
                std::string kind = step.substr(0, colon);
                std::string loader = loaderShown(step.substr(colon + 1));
                if (kind == "resolve") return I18n::trf("instances.installer.step_loader_resolve", loader);
                if (kind == "prepare") return I18n::trf("instances.installer.step_loader_prepare", loader);
                if (kind == "finalize") return I18n::trf("instances.installer.step_loader_finalize", loader);
            }
            return std::string(I18n::tr("instances.installer.step_installing"));
        }

        // A modpack without files skips their download without a word; the other parts do something even when
        // they download nothing.
        bool idle(const Tracked& part) {
            return part.key == "modpack-files" && part.downloads.empty() && part.checked.second == 0;
        }

        void describe(Tracked& part) {
            if (part.part.status == Part::Status::Done) {
                part.part.detail = std::string(I18n::tr(
                        idle(part) ? I18n::key("instances.installer.detail_no_download")
                                   : I18n::key("instances.installer.detail_done")));
                return;
            }
            if (part.part.status == Part::Status::Failed) {
                part.part.detail = std::string(I18n::tr("instances.installer.detail_failed"));
                return;
            }
            uint64_t got = 0;
            uint64_t total = 0;
            for (const auto& download : part.downloads) {
                got += download.second.first;
                total += download.second.second;
            }
            double speed = 0.0;
            for (const auto& entry : part.speeds) {
                speed += entry.second;
            }
            if (total > 0 && got < total) {
                part.part.detail = megabytes((double) got) + "/" + megabytes((double) total) + " MB";
                if (speed > 0.0) {
                    part.part.detail += "  " + megabytes(speed) + " MB/s";
                }
            } else if (part.checked.second > 0 && part.checked.first < part.checked.second) {
                part.part.detail = I18n::trf("common.verifying_progress", part.checked.first,
                                             part.checked.second);
            } else if (part.copied > 0) {
                part.part.detail = I18n::trf(
                        part.copied == 1 ? I18n::key("instances.installer.detail_imported_one")
                                         : I18n::key("instances.installer.detail_imported"),
                        part.copied);
            } else {
                part.part.detail = std::string(I18n::tr(part.part.status == Part::Status::Waiting
                                                                ? I18n::key("instances.installer.detail_waiting")
                                                                : I18n::key("instances.installer.detail_running")));
            }
        }

        std::mutex partLock;
        std::vector<Tracked> tracked;

        Tracked* partByKey(const std::string& key) {
            for (Tracked& part : tracked) {
                if (part.key == key) {
                    return &part;
                }
            }
            return nullptr;
        }

        Tracked* partOfSubject(const std::string& subject) {
            if (Tracked* exact = partByKey(subject)) {
                return exact;
            }
            if (Tracked* plain = partByKey("game")) {
                return plain;
            }
            if (subject == "game-assets" || subject == "asset-index") {
                return partByKey("assets");
            }
            Tracked* best = nullptr;
            for (Tracked& part : tracked) {
                if (part.key != "core" && part.key != "assets" && subject.rfind(part.key, 0) == 0 &&
                    (best == nullptr || part.key.size() > best->key.size())) {
                    best = &part;
                }
            }
            return best != nullptr ? best : partByKey("core");
        }

        Tracked* partOfStage(const std::string& stage, bool& last) {
            last = false;
            if (stage == "pack") {
                last = true;
                return partByKey("pack");
            }
            if (stage == "modpack:files" || stage == "modpack:overrides") {
                last = stage == "modpack:overrides";
                return partByKey("modpack-files");
            }
            if (stage == "modpack:instance-files") {
                last = true;
                return partByKey("instance-files");
            }
            if (stage == "vanilla:json" || stage == "vanilla:core") {
                last = stage == "vanilla:core";
                return partByKey("core");
            }
            if (stage == "vanilla:assets") {
                last = true;
                return partByKey("assets");
            }
            size_t colon = stage.find(':');
            if (colon != std::string::npos) {
                std::string step = stage.substr(0, colon);
                if (step == "resolve" || step == "prepare" || step == "finalize") {
                    last = step == "finalize";
                    return partByKey(stage.substr(colon + 1));
                }
            }
            if (stage.rfind("processor", 0) == 0) {
                for (Tracked& part : tracked) {
                    if (part.key == "forge" || part.key == "neoforge" || part.key == "cleanroom") {
                        return &part;
                    }
                }
            }
            return nullptr;
        }

        void measure(Tracked& part) {
            uint64_t got = 0;
            uint64_t total = 0;
            for (const auto& download : part.downloads) {
                got += download.second.first;
                total += download.second.second;
            }
            if (total > 0) {
                part.part.fraction = (float) ((double) std::min(got, total) / (double) total);
            } else if (part.checked.second > 0) {
                part.part.fraction = (float) ((double) std::min(part.checked.first, part.checked.second) /
                                              (double) part.checked.second);
            } else {
                part.part.fraction = -1.0f;
            }
        }

        class Progress final : public blb::progress_sink {
        public:
            void on_stage(std::string_view task, std::string_view stage) override {
                std::lock_guard<std::mutex> guard(partLock);
                std::string name(task);
                if (stage == "start") {
                    steps.push_back(name);
                } else {
                    steps.erase(std::remove(steps.begin(), steps.end(), name), steps.end());
                }
                bool last = false;
                Tracked* part = partOfStage(std::string(task), last);
                if (part == nullptr || part->part.status == Part::Status::Done) {
                    return;
                }
                if (stage == "failed") {
                    part->part.status = Part::Status::Failed;
                } else if (stage == "done" && last) {
                    part->part.status = Part::Status::Done;
                    part->part.fraction = idle(*part) ? -1.0f : 1.0f;
                } else {
                    part->part.status = Part::Status::Running;
                }
                describe(*part);
            }

            void on_progress(const blb::progress_event& event) override {
                std::string task(event.task);
                size_t colon = task.find(':');
                std::string kind = colon == std::string::npos ? task : task.substr(0, colon);
                std::string subject = colon == std::string::npos ? task : task.substr(colon + 1);
                {
                    std::lock_guard<std::mutex> guard(partLock);
                    if (Tracked* part = partOfSubject(subject)) {
                        if (part->part.status == Part::Status::Waiting) {
                            part->part.status = Part::Status::Running;
                        }
                        if (kind == "download" && event.total_bytes > 0) {
                            part->downloads[task] = {event.finished ? event.total_bytes : event.done_bytes,
                                                     event.total_bytes};
                            part->speeds[task] = event.finished ? 0.0 : event.bytes_per_second;
                        } else if (kind == "verify" && event.total_items > 0) {
                            part->checked = {event.done_items, event.total_items};
                        } else if (kind == "copy") {
                            part->copied = event.done_items;
                        }
                        if (part->part.status != Part::Status::Done) {
                            measure(*part);
                            describe(*part);
                        }
                    }
                }
                if (kind == "verify") {
                    Transfers::report(transfer, event);
                }
                if (kind != "download") {
                    return;
                }
                Transfers::report(transfer, event);
                std::lock_guard<std::mutex> guard(totals);
                if (event.total_bytes > 0) {
                    sizes[task] = {event.finished ? event.total_bytes : event.done_bytes, event.total_bytes};
                }
                uint64_t got = 0;
                uint64_t total = 0;
                for (const auto& size : sizes) {
                    got += size.second.first;
                    total += size.second.second;
                }
                fraction.store(total > 0 ? (float) ((double) std::min(got, total) / (double) total) : -1.0f);
            }

        private:
            std::mutex totals;
            std::map<std::string, std::pair<uint64_t, uint64_t>> sizes;
        };

        void join() {
            if (worker.joinable()) {
                worker.join();
            }
        }

        std::string duration(Clock::duration elapsed) {
            double seconds = std::chrono::duration<double>(elapsed).count();
            if (seconds < 60.0) {
                return I18n::trf("instances.installer.duration_seconds", seconds);
            }
            int whole = (int) (seconds + 0.5);
            return I18n::trf("common.duration_minutes_seconds", whole / 60, whole % 60);
        }

        void finishAll(Part::Status status) {
            std::lock_guard<std::mutex> guard(partLock);
            for (Tracked& part : tracked) {
                if (status == Part::Status::Done) {
                    part.part.status = Part::Status::Done;
                    part.part.fraction = idle(part) ? -1.0f : 1.0f;
                } else if (part.part.status != Part::Status::Done) {
                    part.part.status = status;
                }
                describe(part);
            }
            steps.clear();
        }
    }

    bool running() {
        return busy;
    }

    float progress() {
        if (!busy) {
            return -1.0f;
        }
        return lingering ? 1.0f : fraction.load();
    }

    std::string activity() {
        std::lock_guard<std::mutex> guard(partLock);
        if (lingering) {
            return std::string(I18n::tr("instances.installer.activity_done"));
        }
        return steps.empty() ? std::string(I18n::tr("common.preparing")) : describe(steps.back());
    }

    double elapsed() {
        return busy ? std::chrono::duration<double>(Clock::now() - startedAt).count() : 0.0;
    }

    std::string lastError() {
        if (busy) {
            return std::string();
        }
        std::lock_guard<std::mutex> guard(lock);
        return cancelled ? std::string() : failure;
    }

    std::vector<Part> parts() {
        std::lock_guard<std::mutex> guard(partLock);
        std::vector<Part> out;
        if (busy) {
            for (const Tracked& part : tracked) {
                out.push_back(part.part);
            }
        }
        return out;
    }

    namespace {
        void begin(const std::string& source) {
            join();
            busy = true;
            modifying = false;
            lingering = false;
            startedAt = Clock::now();
            sourceKey = source;
            fraction.store(-1.0f);
            {
                std::lock_guard<std::mutex> stepGuard(partLock);
                steps.clear();
            }
            std::lock_guard<std::mutex> guard(lock);
            done = false;
            installedId.clear();
            failure.clear();
            cancelled = false;
        }

        std::vector<std::filesystem::path> newFolders(const std::filesystem::path& root,
                                                      const std::vector<std::string>& ids) {
            blb::meta::game_layout layout(root);
            std::vector<std::filesystem::path> out;
            for (const std::string& id : ids) {
                std::error_code error;
                if (!id.empty() && !std::filesystem::exists(layout.version_dir(id), error)) {
                    out.push_back(layout.version_dir(id));
                }
            }
            return out;
        }

        void removeFolders(const std::vector<std::filesystem::path>& folders) {
            for (const std::filesystem::path& folder : folders) {
                std::error_code error;
                std::filesystem::remove_all(folder, error);
            }
        }

        void track(Transfers::Kind kind, const std::filesystem::path& root, const std::string& source,
                   const std::string& id, const std::string& minecraft) {
            Transfers::Spec spec;
            spec.kind = kind;
            spec.title = kind == Transfers::Kind::Instance ? "Minecraft " + minecraft : id;
            spec.minecraft = minecraft;
            spec.instance = Instances::keyOf(source, id);
            spec.folder = blb::meta::game_layout(root).version_dir(id);
            spec.cancel = [] { Installer::cancel(); };
            transfer = Transfers::begin(std::move(spec));
        }

        void finished(const std::string& result, const std::string& error, bool wasCancelled) {
            std::lock_guard<std::mutex> guard(lock);
            installedId = result;
            failure = error;
            cancelled = wasCancelled;
            done = true;
        }
    }

    void startModpack(const std::string& source, const Modpack& pack, const std::string& id) {
        const Instances::Source* target = Instances::source(source);
        bool local = !pack.file.empty();
        if (busy || target == nullptr || (pack.urls.empty() && !local)) {
            return;
        }
        packIcon = pack.iconUrl;
        begin(source);
        {
            std::lock_guard<std::mutex> guard(partLock);
            tracked.clear();
            if (!local) {
                tracked.push_back(Tracked{Part{std::string(I18n::tr("instances.installer.part_modpack"))}, "pack"});
            }
            tracked.push_back(Tracked{Part{std::string(I18n::tr("instances.installer.part_core"))}, "core"});
            tracked.push_back(Tracked{Part{std::string(I18n::tr("instances.installer.part_assets"))}, "assets"});
            if (pack.multimc) {
                tracked.push_back(Tracked{Part{std::string(I18n::tr("instances.installer.part_instance_files"))},
                                          "instance-files"});
            } else {
                for (blb::install::loader_type loader : pack.loaders) {
                    tracked.push_back(
                            Tracked{Part{loaderName(loader)}, std::string(blb::install::loader_name(loader))});
                }
                tracked.push_back(Tracked{Part{std::string(I18n::tr("instances.installer.part_modpack_files"))},
                                          "modpack-files"});
            }
        }
        cancelling = std::make_shared<blb::cancellation_source>();
        blb::cancellation_token token = cancelling->token();
        std::filesystem::path root = target->root;
        std::filesystem::path archive = local
                ? pack.file
                : blb::fs::temp_sibling(std::filesystem::temp_directory_path() / "b-launcher-pack.mrpack");
        auto made = pack.multimc ? std::vector<std::filesystem::path>() : newFolders(root, {id});
        track(Transfers::Kind::Modpack, root, source, id, pack.minecraft);
        blb::net::download_task download;
        download.urls = pack.urls;
        download.target = archive;
        download.size = pack.size;
        if (!pack.sha1.empty()) {
            download.sha1 = blb::parse_sha1(pack.sha1);
        }
        auto javaOptions = Catalog::javaScanOptions();
        auto javaKnown = Catalog::javaCandidates();
        worker = std::thread([root, archive, download, id, token, made, local, javaOptions, javaKnown,
                              origin = pack.origin, inherit = Instances::inheritVanilla()] {
            std::string result;
            std::string error;
            bool wasCancelled = false;
            try {
                Progress sink;
                blb::net::download_report report;
                if (!local) {
                    sink.on_stage("pack", "start");
                    blb::progress_tracker tracker(&sink, "download:pack");
                    blb::net::download_client client;
                    report = client.run(std::vector<blb::net::download_task>{download}, &tracker, token);
                }
                if (!report.ok()) {
                    error = report.failures.front().reason.message;
                    sink.on_stage("pack", "failed");
                } else {
                    if (!local) {
                        sink.on_stage("pack", "done");
                    }
                    blb::install::install_options options;
                    options.mirror = DownloadSources::provider();
                    options.java_scan = javaOptions;
                    options.java_candidates = javaKnown;
                    options.inherit_vanilla = inherit;
                    blb::install::game_installer installer(blb::meta::game_layout(root), options);
                    blb::modpack::import_options settings;
                    settings.id = id;
                    settings.origin = origin;
                    settings.curseforge.api_key = CurseForge::apiKey();
                    auto imported = blb::modpack::import_modpack(installer, archive, settings, &sink, token);
                    if (imported) {
                        result = *imported;
                    } else {
                        error = imported.err().message;
                        wasCancelled = imported.err().code == blb::errc::cancelled;
                    }
                }
            } catch (const std::exception& exception) {
                error = exception.what();
            }
            if (!local) {
                std::error_code removeError;
                std::filesystem::remove(archive, removeError);
            }
            if (result.empty()) {
                removeFolders(made);
            }
            finished(result, error, wasCancelled || token.is_cancelled());
        });
    }

    void start(const std::string& source, const std::string& minecraft,
               const std::vector<blb::install::loader_request>& loaders, const std::string& id) {
        const Instances::Source* target = Instances::source(source);
        if (busy || target == nullptr) {
            return;
        }
        begin(source);
        {
            std::lock_guard<std::mutex> guard(partLock);
            tracked.clear();
            if (loaders.empty() && id.empty()) {
                tracked.push_back(Tracked{Part{std::string(I18n::tr("instances.installer.part_game"))}, "game"});
            } else {
                tracked.push_back(Tracked{Part{std::string(I18n::tr("instances.installer.part_core"))}, "core"});
                tracked.push_back(Tracked{Part{std::string(I18n::tr("instances.installer.part_assets"))}, "assets"});
                for (const blb::install::loader_request& loader : loaders) {
                    tracked.push_back(Tracked{Part{loaderName(loader.type)},
                                              std::string(blb::install::loader_name(loader.type))});
                }
            }
        }
        cancelling = std::make_shared<blb::cancellation_source>();
        blb::cancellation_token token = cancelling->token();
        std::filesystem::path root = target->root;
        blb::install::install_request request;
        request.minecraft = minecraft;
        request.loaders = loaders;
        request.id = id;
        std::string expected = id;
        if (expected.empty()) {
            std::vector<blb::install::loader_info> infos;
            for (const blb::install::loader_request& loader : loaders) {
                infos.push_back(blb::install::loader_info{loader.type, loader.version});
            }
            expected = loaders.empty() ? minecraft : blb::install::default_version_id(request, infos);
        }
        std::vector<std::filesystem::path> made = newFolders(root, {expected});
        track(Transfers::Kind::Instance, root, source, expected, minecraft);
        auto javaOptions = Catalog::javaScanOptions();
        auto javaKnown = Catalog::javaCandidates();
        worker = std::thread(
                [root, request, token, made, javaOptions, javaKnown, inherit = Instances::inheritVanilla()] {
                    std::string result;
                    std::string error;
                    bool wasCancelled = false;
                    try {
                        blb::install::install_options options;
                        options.mirror = DownloadSources::provider();
                        options.java_scan = javaOptions;
                        options.java_candidates = javaKnown;
                        options.inherit_vanilla = inherit;
                        blb::install::game_installer installer(blb::meta::game_layout(root), options);
                        Progress sink;
                        if (request.loaders.empty() && request.id.empty()) {
                            auto installed = installer.install_vanilla(request.minecraft, &sink, token);
                            if (installed) {
                                result = installed->id;
                            } else {
                                error = installed.err().message;
                                wasCancelled = installed.err().code == blb::errc::cancelled;
                            }
                        } else {
                            blb::install::loader_installer loaders(installer);
                            auto installed = loaders.install(request, &sink, token);
                            if (installed) {
                                result = *installed;
                            } else {
                                error = installed.err().message;
                                wasCancelled = installed.err().code == blb::errc::cancelled;
                            }
                        }
                    } catch (const std::exception& exception) {
                        error = exception.what();
                    }
                    if (result.empty()) {
                        removeFolders(made);
                    }
                    finished(result, error, wasCancelled || token.is_cancelled());
                });
    }

    void startModify(const std::string& instanceKey, const std::vector<blb::install::loader_request>& loaders) {
        const Instances::Entry* entry = Instances::find(instanceKey);
        const Instances::Source* target = entry != nullptr ? Instances::source(entry->source) : nullptr;
        if (busy || target == nullptr) {
            return;
        }
        begin(entry->source);
        modifying = true;
        {
            std::lock_guard<std::mutex> guard(partLock);
            tracked.clear();
            tracked.push_back(Tracked{Part{std::string(I18n::tr("instances.installer.part_core"))}, "core"});
            tracked.push_back(Tracked{Part{std::string(I18n::tr("instances.installer.part_assets"))}, "assets"});
            for (const blb::install::loader_request& loader : loaders) {
                tracked.push_back(
                        Tracked{Part{loaderName(loader.type)}, std::string(blb::install::loader_name(loader.type))});
            }
        }
        cancelling = std::make_shared<blb::cancellation_source>();
        blb::cancellation_token token = cancelling->token();
        std::filesystem::path root = target->root;
        std::string id = entry->info.id;
        track(Transfers::Kind::Instance, root, entry->source, id, entry->info.minecraft_version);
        blb::instance::isolation_mode mode = Instances::isolation();
        auto javaOptions = Catalog::javaScanOptions();
        auto javaKnown = Catalog::javaCandidates();
        worker = std::thread(
                [root, id, loaders, mode, token, javaOptions, javaKnown, inherit = Instances::inheritVanilla()] {
                    std::string result;
                    std::string error;
                    bool wasCancelled = false;
                    try {
                        blb::install::install_options options;
                        options.mirror = DownloadSources::provider();
                        options.java_scan = javaOptions;
                        options.java_candidates = javaKnown;
                        options.inherit_vanilla = inherit;
                        blb::install::game_installer installer(blb::meta::game_layout(root), options);
                        blb::instance::instance_manager manager(blb::meta::game_layout(root), mode);
                        Progress sink;
                        auto changed = blb::instance::modify_loaders(installer, manager, id, loaders, &sink, token);
                        if (changed) {
                            result = *changed;
                        } else {
                            error = changed.err().message;
                            wasCancelled = changed.err().code == blb::errc::cancelled;
                        }
                    } catch (const std::exception& exception) {
                        error = exception.what();
                    }
                    finished(result, error, wasCancelled || token.is_cancelled());
                });
    }

    void cancel() {
        if (busy && !lingering && cancelling) {
            cancelling->cancel();
        }
    }

    void poll() {
        if (!busy) {
            return;
        }
        if (lingering) {
            if (Clock::now() >= lingerUntil) {
                lingering = false;
                busy = false;
                std::string key = finishedKey;
                bool changedLoaders = modifying;
                Instances::refresh([key, changedLoaders] {
                    Instances::select(key);
                    Interface::installed(key, changedLoaders);
                });
            }
            return;
        }
        Transfers::stage(transfer, activity());
        std::string id;
        std::string error;
        bool wasCancelled;
        {
            std::lock_guard<std::mutex> guard(lock);
            if (!done) {
                return;
            }
            id = installedId;
            error = failure;
            wasCancelled = cancelled;
        }
        join();
        if (!id.empty()) {
            Notices::add(Notices::Kind::Done,
                         I18n::trf(modifying ? "instances.installer.modify_done" : "instances.installer.install_done",
                                   id, duration(Clock::now() - startedAt)),
                         4000);
            finishAll(Part::Status::Done);
            Transfers::finish(transfer, Transfers::State::Done);
            finishedKey = Instances::keyOf(sourceKey, id);
            PackUpdates::adoptIcon(finishedKey, packIcon);
            packIcon.clear();
            lingering = true;
            lingerUntil = Clock::now() + LINGER;
            return;
        }
        busy = false;
        packIcon.clear();
        Transfers::finish(transfer, wasCancelled ? Transfers::State::Cancelled : Transfers::State::Failed, error);
        if (!wasCancelled) {
            Notices::add(
                    Notices::Kind::Failed,
                    I18n::trf(modifying ? "instances.installer.modify_failed" : "instances.installer.install_failed",
                              error),
                    5000);
        }
        Instances::refresh();
    }

    void shutdown() {
        cancel();
        join();
    }

    std::string loaderName(blb::install::loader_type type) {
        return loaderShown(std::string(blb::install::loader_name(type)));
    }
}
