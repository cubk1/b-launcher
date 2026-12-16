#include "app/launch/Game.h"
#include "app/launch/GameOptions.h"
#include "app/accounts/Accounts.h"
#include "app/accounts/Looks.h"
#include "app/downloads/DownloadSources.h"
#include "app/launch/Crashes.h"
#include "app/launch/DiscordRpc.h"
#include "app/launch/GameLog.h"
#include "app/launch/LoginCheck.h"
#include "app/instances/Installer.h"
#include "app/instances/Instances.h"
#include "app/instances/ModManager.h"
#include "app/launch/LaunchDefaults.h"
#include "app/launch/Patches.h"
#include "app/launch/Placeholders.h"
#include "app/multiplayer/Multiplayer.h"
#include "app/system/Platform.h"
#include "app/system/Interface.h"
#include "app/system/Network.h"
#include "app/system/Notices.h"
#include "app/system/Catalog.h"
#include "app/system/Config.h"
#include "app/system/Customization.h"

#include <core/auth/offline.hpp>
#include <core/base/cancellation.hpp>
#include <core/base/fs.hpp>
#include <core/base/i18n.hpp>
#include <core/base/json.hpp>
#include <core/base/platform.hpp>
#include <core/base/progress.hpp>
#include <core/base/strings.hpp>
#include <core/installer/game_installer.hpp>
#include <core/java/java_detect.hpp>
#include <core/launcher/launcher.hpp>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <string>
#include <string_view>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <thread>

namespace Game {

    namespace blb = b_launcher_base;

    namespace {
        using Clock = std::chrono::steady_clock;

        constexpr std::chrono::milliseconds WATCH_INTERVAL{250};

        const char* const NODES[] = {"auth", "integrity", "java", "natives", "command"};
        constexpr std::string_view LABEL_KEYS[] = {
                I18n::trKey("launch.game.step.auth"),
                I18n::trKey("launch.game.step.integrity"),
                I18n::trKey("launch.game.step.java"),
                I18n::trKey("launch.game.step.natives"),
                I18n::trKey("launch.game.step.command"),
        };
        constexpr int NODE_COUNT = 5;
        std::atomic<bool> shuttingDown{false};

        struct Live {
            int id = 0;
            std::string key;
            std::string name;
            std::string accountKey;
            std::string accountName;
            int log = 0;
            State state = State::Preparing;
            std::thread preparer;
            std::shared_ptr<blb::cancellation_source> cancelling;
            std::atomic<float> fraction{-1.0f};
            std::string minecraft;

            std::mutex lock;
            bool prepared = false;
            std::optional<blb::process> started;
            std::string failure;
            bool cancelled = false;
            std::string javaUsed;
            std::optional<blb::java::java_installation> javaInstall;
            std::string javaVersion;
            int javaMajor = 0;
            unsigned javaBits = 0;
            uint32_t memoryMb = 0;
            std::string token;
            std::optional<blb::auth::account> refreshedAccount;
            bool accountExpired = false;
            std::string failedTask;
            blb::errc failureCode = blb::errc::unknown;
            // The arguments of this launch, so a failed login can be tried again unchanged.
            std::string server;
            bool test = false;

            std::mutex stepLock;
            std::vector<Step> steps;

            blb::process game;
            bool killed = false;
            Clock::time_point nextWatch;
            Clock::time_point since;
            std::time_t startedAt = 0;

            std::string visibility;
            std::string postExit;
            Platform::Environment variables;
            Placeholders::Context placeholders;
            std::filesystem::path commandDirectory;
            std::filesystem::path optionsFile;
            std::vector<std::string> loaders;
            int64_t launched = 0;
        };

        std::vector<std::unique_ptr<Live>> lives;
        std::map<std::string, int> lastLog;
        int nextId = 1;
        bool hidden = false;
        bool quiet = false;

        void resetSteps(Live& live, bool command) {
            std::lock_guard<std::mutex> guard(live.stepLock);
            live.steps.clear();
            for (int i = 0; i < NODE_COUNT - (command ? 0 : 1); i++) {
                live.steps.push_back(Step{std::string(I18n::tr(LABEL_KEYS[i])), Step::Status::Waiting, std::string()});
            }
        }

        int priorityLevel(const std::string& priority) {
            if (priority == "low") {
                return 0;
            }
            if (priority == "below-normal") {
                return 1;
            }
            if (priority == "above-normal") {
                return 3;
            }
            if (priority == "high") {
                return 4;
            }
            return 2;
        }

        Platform::Environment instanceVariables(const Instances::Entry& entry) {
            Platform::Environment out = {
                    {"INST_NAME", entry.info.id},
                    {"INST_ID", entry.info.id},
                    {"INST_DIR", Platform::display(entry.info.directory)},
                    {"INST_MC_DIR", Platform::display(entry.gameDirectory)},
            };
            for (const blb::install::loader_info& loader : entry.info.loaders) {
                const char* name = nullptr;
                switch (loader.type) {
                    case blb::install::loader_type::forge: name = "INST_FORGE"; break;
                    case blb::install::loader_type::neoforge: name = "INST_NEOFORGE"; break;
                    case blb::install::loader_type::cleanroom: name = "INST_CLEANROOM"; break;
                    case blb::install::loader_type::liteloader: name = "INST_LITELOADER"; break;
                    case blb::install::loader_type::optifine: name = "INST_OPTIFINE"; break;
                    case blb::install::loader_type::fabric:
                    case blb::install::loader_type::legacy_fabric: name = "INST_FABRIC"; break;
                    case blb::install::loader_type::quilt: name = "INST_QUILT"; break;
                    default: break;
                }
                if (name != nullptr && std::none_of(out.begin(), out.end(), [name](const auto& variable) {
                        return variable.first == name;
                    })) {
                    out.emplace_back(name, "1");
                }
            }
            return out;
        }

        int stepOfTask(const std::string& task) {
            size_t colon = task.find(':');
            std::string what = colon == std::string::npos ? task : task.substr(colon + 1);
            if (what.rfind("java", 0) == 0) {
                return 2;
            }
            if (what == "natives") {
                return 3;
            }
            return 1;
        }

        uint32_t heapOf(const std::vector<std::string>& arguments) {
            for (const std::string& argument : arguments) {
                if (argument.rfind("-Xmx", 0) != 0 || argument.size() < 5) {
                    continue;
                }
                std::string digits = argument.substr(4);
                char unit = (char) std::tolower((unsigned char) digits.back());
                if (unit == 'k' || unit == 'm' || unit == 'g' || unit == 't') {
                    digits.pop_back();
                } else {
                    unit = 'b';
                }
                std::optional<std::int64_t> value = blb::parse_int(digits);
                if (!value || *value <= 0) {
                    continue;
                }
                std::int64_t mb = unit == 't' ? *value << 20
                        : unit == 'g'         ? *value << 10
                        : unit == 'm'         ? *value
                        : unit == 'k'         ? *value >> 10
                                              : *value >> 20;
                return (uint32_t) std::min<std::int64_t>(mb, UINT32_MAX);
            }
            return 0;
        }

        std::vector<std::string> loadersOf(const Instances::Entry& entry) {
            std::vector<std::string> out;
            for (const blb::install::loader_info& loader : entry.info.loaders) {
                out.push_back(Installer::loaderName(loader.type) +
                              (loader.version.empty() ? "" : " " + loader.version));
            }
            return out;
        }

        void crashed(Live& live, int code, int pid) {
            Crashes::Launch launch;
            launch.instance = live.key;
            launch.name = live.name;
            launch.minecraft = live.minecraft;
            launch.loaders = live.loaders;
            launch.gameDirectory = live.commandDirectory;
            launch.pid = pid;
            launch.log = live.log;
            launch.since = live.launched;
            launch.uptime = std::chrono::duration<double>(Clock::now() - live.since).count();
            launch.code = code;
            {
                std::lock_guard<std::mutex> guard(live.lock);
                launch.java = live.javaUsed;
                launch.javaVersion = live.javaVersion;
                launch.javaMajor = live.javaMajor;
                launch.javaBits = live.javaBits;
                launch.memoryMb = live.memoryMb;
                launch.token = live.token;
            }
            std::shared_ptr<const Crashes::Report> report =
                    Crashes::examine(std::move(launch), GameLog::text(live.log));
            if (report == nullptr) {
                return;
            }
            if (Crashes::autoUpload()) {
                Crashes::share(report);
            }
            GameLog::show(live.log);
            if (!Interface::crashed(report)) {
                Notices::add(Notices::Kind::Failed,
                             I18n::trf("launch.game.crashed_notice", live.name, Crashes::exitText(code)), 5000);
                Interface::showLog();
            }
        }

        std::string megabytes(uint64_t bytes) {
            char text[32];
            std::snprintf(text, sizeof(text), "%.1f", bytes / (1024.0 * 1024.0));
            return text;
        }

        class Progress final : public blb::progress_sink {
        public:
            explicit Progress(Live& live) : live(live) {}

            void on_stage(std::string_view task, std::string_view stage) override {
                std::lock_guard<std::mutex> guard(live.stepLock);
                for (int i = 0; i < NODE_COUNT && i < (int) live.steps.size(); i++) {
                    if (task != NODES[i]) {
                        continue;
                    }
                    Step& step = live.steps[i];
                    step.status = stage == "start" ? Step::Status::Running
                            : stage == "done"      ? Step::Status::Done
                                                   : Step::Status::Failed;
                    if (step.status != Step::Status::Running) {
                        step.detail.clear();
                    }
                }
                if (stage == "failed" && live.failedTask.empty()) {
                    live.failedTask = task;
                }
            }

            void on_progress(const blb::progress_event& event) override {
                std::string task(event.task);
                bool download = task.rfind("download:", 0) == 0;
                std::string detail;
                if (!event.finished) {
                    if (download && event.total_bytes > 0) {
                        if (event.bytes_per_second > 0) {
                            detail = I18n::trf("launch.game.progress.download_bytes_speed",
                                               megabytes(event.done_bytes), megabytes(event.total_bytes),
                                               megabytes((uint64_t) event.bytes_per_second));
                        } else {
                            detail = I18n::trf("launch.game.progress.download_bytes", megabytes(event.done_bytes),
                                               megabytes(event.total_bytes));
                        }
                    } else if (event.total_items > 0) {
                        detail = I18n::trf(download ? "launch.game.progress.download_items"
                                                    : "common.verifying_progress",
                                           event.done_items, event.total_items);
                    }
                }
                {
                    std::lock_guard<std::mutex> guard(live.stepLock);
                    int index = stepOfTask(task);
                    if (index < (int) live.steps.size() && live.steps[index].status != Step::Status::Done) {
                        live.steps[index].detail = detail;
                    }
                }
                if (!download) {
                    return;
                }
                std::lock_guard<std::mutex> guard(tasks);
                if (event.total_bytes > 0 && !event.finished) {
                    sizes[task] = {event.done_bytes, event.total_bytes};
                } else {
                    sizes.erase(task);
                }
                uint64_t done = 0;
                uint64_t total = 0;
                for (const auto& size : sizes) {
                    done += size.second.first;
                    total += size.second.second;
                }
                live.fraction.store(total > 0 ? (float) ((double) std::min(done, total) / (double) total) : -1.0f);
            }

        private:
            Live& live;
            std::mutex tasks;
            std::map<std::string, std::pair<uint64_t, uint64_t>> sizes;
        };

        void join(Live& live) {
            if (live.preparer.joinable()) {
                live.preparer.join();
            }
        }

        void takeAccount(Live& live) {
            std::optional<blb::auth::account> fresh;
            bool expired;
            {
                std::lock_guard<std::mutex> guard(live.lock);
                fresh = std::move(live.refreshedAccount);
                live.refreshedAccount.reset();
                expired = live.accountExpired;
                live.accountExpired = false;
            }
            if (fresh) {
                Accounts::refreshed(*fresh);
            }
            if (expired) {
                Accounts::markExpired(live.accountKey);
            }
        }

        void finishPreparing(Live& live) {
            join(live);
            std::optional<blb::process> game;
            std::string error;
            bool wasCancelled;
            std::optional<blb::java::java_installation> javaInstall;
            {
                std::lock_guard<std::mutex> guard(live.lock);
                game = std::move(live.started);
                live.started.reset();
                error = live.failure;
                wasCancelled = live.cancelled;
                live.prepared = false;
                javaInstall = live.javaInstall;
                if (!live.javaUsed.empty()) {
                    live.variables.emplace_back("INST_JAVA", live.javaUsed);
                }
            }
            if (javaInstall) {
                Catalog::seenJava(*javaInstall);
            }
            takeAccount(live);
            // A login that never got through is offered an offline start instead of a dead end.
            bool noLogin = !wasCancelled && live.failedTask == "auth" && LoginCheck::loginFailed(live.failureCode);
            if (game && game->valid()) {
                live.game = std::move(*game);
                live.killed = false;
                live.state = State::Running;
                live.since = Clock::now();
                live.startedAt = std::time(nullptr);
                live.nextWatch = Clock::now() + WATCH_INTERVAL;
                Notices::add(Notices::Kind::Done, I18n::trf("launch.game.launched_notice", live.name), 2500);
                if (quiet) {
                    return;
                }
                if (live.visibility == "minimize") {
                    Platform::minimizeWindow();
                } else if (live.visibility == "hide") {
                    Platform::hideWindow();
                    hidden = true;
                } else if (live.visibility == "close" && Multiplayer::active()) {
                    Platform::hideWindow();
                    hidden = true;
                } else if (live.visibility == "close") {
                    Platform::closeWindow();
                }
                return;
            }
            live.state = State::Idle;
            GameLog::finish(live.log);
            if (wasCancelled) {
                GameLog::note(live.log, std::string(I18n::tr("launch.game.cancelled")));
                Notices::add(Notices::Kind::Info, std::string(I18n::tr("launch.game.cancelled")), 2000);
            } else {
                std::string reason = error.empty() ? std::string(I18n::tr("launch.game.not_started")) : error;
                GameLog::note(live.log, I18n::trf("launch.game.launch_failed", reason));
                if (noLogin) {
                    LoginCheck::report(live.key, live.name, live.accountKey, live.server, live.test, reason);
                } else {
                    Notices::add(Notices::Kind::Failed, I18n::trf("launch.game.launch_failed", reason), 5000);
                }
            }
        }

        void watch(Live& live) {
            if (Clock::now() < live.nextWatch) {
                return;
            }
            live.nextWatch = Clock::now() + WATCH_INTERVAL;
            if (live.game.running()) {
                return;
            }
            auto exit = live.game.wait(std::chrono::milliseconds(0));
            int code = exit ? *exit : 0;
            int pid = live.game.pid();
            live.state = State::Idle;
            live.game = blb::process();
            GameLog::finish(live.log);
            if (!live.postExit.empty()) {
                Placeholders::stampNow(live.placeholders);
                std::string command = Placeholders::replace(live.postExit, live.placeholders);
                std::string problem = Platform::startCommand(command, live.variables, live.commandDirectory);
                if (!problem.empty()) {
                    Notices::add(Notices::Kind::Failed, I18n::trf("launch.game.post_exit_failed", problem), 5000);
                }
            }
            GameLog::note(live.log,
                          live.killed ? std::string(I18n::tr("launch.game.killed_log"))
                                      : I18n::trf("launch.game.exited_log", Crashes::exitText(code)));
            if (live.killed) {
                Notices::add(Notices::Kind::Info, I18n::trf("launch.game.killed_notice", live.name), 2000);
            } else {
                crashed(live, code, pid);
            }
        }

        void kill(Live& live) {
            if (live.state != State::Running) {
                return;
            }
            live.killed = true;
            auto result = live.game.kill();
            if (!result) {
                live.killed = false;
                Notices::add(Notices::Kind::Failed, I18n::trf("launch.game.kill_failed", result.err().message), 4000);
            }
            live.nextWatch = Clock::now();
        }

        Session snapshot(const Live& live) {
            Session out;
            out.id = live.id;
            out.instance = live.key;
            out.name = live.name;
            out.account = live.accountName;
            out.accountKey = live.accountKey;
            out.state = live.state;
            out.log = live.log;
            out.optionsFile = live.optionsFile;
            if (live.state == State::Running) {
                out.uptime = std::chrono::duration<double>(Clock::now() - live.since).count();
            }
            return out;
        }

        Live* preparingOf(const std::string& key) {
            for (const std::unique_ptr<Live>& live : lives) {
                if (live->key == key && live->state == State::Preparing) {
                    return live.get();
                }
            }
            return nullptr;
        }

        int logFor(const std::string& key) {
            auto found = lastLog.find(key);
            if (found == lastLog.end()) {
                return 0;
            }
            for (const std::unique_ptr<Live>& live : lives) {
                if (live->log == found->second) {
                    return 0;
                }
            }
            return found->second;
        }
    }

    State state(const std::string& key) {
        State out = State::Idle;
        for (const std::unique_ptr<Live>& live : lives) {
            if (live->key != key) {
                continue;
            }
            if (live->state == State::Preparing) {
                return State::Preparing;
            }
            if (live->state == State::Running) {
                out = State::Running;
            }
        }
        return out;
    }

    float progress(const std::string& key) {
        Live* live = preparingOf(key);
        return live != nullptr ? live->fraction.load() : -1.0f;
    }

    std::vector<Step> steps(const std::string& key) {
        Live* live = preparingOf(key);
        if (live == nullptr) {
            return {};
        }
        std::lock_guard<std::mutex> guard(live->stepLock);
        return live->steps;
    }

    std::vector<Session> sessions() {
        std::vector<Session> out;
        for (const std::unique_ptr<Live>& live : lives) {
            if (live->state != State::Idle) {
                out.push_back(snapshot(*live));
            }
        }
        return out;
    }

    std::vector<Session> sessionsOf(const std::string& key) {
        std::vector<Session> out;
        for (const std::unique_ptr<Live>& live : lives) {
            if (live->key == key && live->state != State::Idle) {
                out.push_back(snapshot(*live));
            }
        }
        return out;
    }

    bool preparing() {
        return std::any_of(lives.begin(), lives.end(),
                           [](const std::unique_ptr<Live>& live) { return live->state == State::Preparing; });
    }

    bool running() {
        return std::any_of(lives.begin(), lives.end(),
                           [](const std::unique_ptr<Live>& live) { return live->state == State::Running; });
    }

    bool active() {
        return std::any_of(lives.begin(), lives.end(),
                           [](const std::unique_ptr<Live>& live) { return live->state != State::Idle; });
    }

    bool inUse(const std::string& accountKey) {
        return std::any_of(lives.begin(), lives.end(), [&](const std::unique_ptr<Live>& live) {
            return live->state != State::Idle && live->accountKey == accountKey;
        });
    }

    void setAccount(const std::string& key, const std::string& accountKey) {
        const Instances::Entry* entry = Instances::find(key);
        if (entry == nullptr || entry->info.settings.account == accountKey) {
            return;
        }
        Instances::editSettings(
                key, [accountKey](blb::instance::instance_settings& settings) { settings.account = accountKey; });
    }

    int launch(const std::string& target, bool test, const std::string& who, const std::string& server,
               bool offlineOnly) {
        if (ModManager::busy(target)) {
            Instances::notify(std::string(I18n::tr("launch.game.mods_updating")), true);
            return 0;
        }
        const Instances::Entry* entry = Instances::find(target);
        const Instances::Source* source = entry != nullptr ? Instances::source(entry->source) : nullptr;
        if (source == nullptr || preparingOf(target) != nullptr) {
            return 0;
        }
        if (!entry->info.valid) {
            Instances::notify(I18n::trf("launch.game.cannot_launch_invalid", entry->info.id, entry->info.problem),
                              true);
            return 0;
        }
        const std::string& login = entry->info.settings.login;
        const std::string& authServer = entry->info.settings.auth_server;
        const blb::auth::account* account = who.empty() ? nullptr : Accounts::find(who);
        if (account == nullptr || !Accounts::matches(*account, login, authServer)) {
            account = Accounts::pick(login, authServer, entry->info.settings.account);
        }
        if (account == nullptr) {
            Instances::notify(Accounts::requirement(login, authServer), true);
            Interface::needAccount(login, authServer);
            return 0;
        }
        if (!Customization::logins().empty() &&
            std::none_of(Customization::logins().begin(), Customization::logins().end(),
                         [&](const Customization::Login& rule) {
                             return Accounts::matches(*account, rule.type, rule.server);
                         })) {
            Instances::notify(I18n::trf("launch.game.login_type_disallowed", Accounts::kindOf(*account)), true);
            return 0;
        }
        const blb::auth::account* chosen = Accounts::current();
        bool substituted = chosen != nullptr && Accounts::keyOf(*chosen) != Accounts::keyOf(*account);
        size_t alongside = sessionsOf(target).size();
        blb::instance::instance_manager manager(blb::meta::game_layout(source->root), Instances::isolation());
        blb::launch::launch_settings settings = manager.launch_settings_for(entry->info);
        if (!server.empty()) {
            settings.server = server;
        } else if (settings.server.empty() && !Customization::autoJoin().empty() && !Customization::servers().empty() &&
                   Customization::autoJoin() == "choose") {
            std::string packServer = b_launcher_base::json_text(Config::data(), "packServer");
            settings.server = packServer.empty() ? Customization::servers().front().address : packServer;
        } else if (settings.server.empty() && !Customization::autoJoin().empty() &&
                   Customization::autoJoin() != "choose") {
            settings.server = Customization::autoJoin();
        }
        std::filesystem::path root = source->root;
        const blb::instance::instance_settings& options = entry->info.settings;
        std::vector<std::string> preLaunch;
        for (const std::string& command : {LaunchDefaults::preLaunch(), options.pre_launch}) {
            if (!command.empty()) {
                preLaunch.push_back(command);
            }
        }
        std::vector<std::string> jvm = blb::split_arguments(LaunchDefaults::jvmArgs());
        std::filesystem::path patchJar;
        Patches::Plan patchPlan;
        bool fullPatch = false;
        bool expandSkinTemplates = false;
        std::string optionsFile;
        if (Patches::enabled(options.patch)) {
            fullPatch = true;
            expandSkinTemplates = Patches::value("skin.source") == "custom";
            patchJar = Patches::jarIn(blb::meta::game_layout(root).cache());
            patchPlan = Patches::plan();
            if (!options.window_title.empty()) {
                Patches::setPlanValue(patchPlan, "window.title", options.window_title);
            }
            if (account->type == blb::auth::account_type::offline || offlineOnly || Network::offlineLaunch()) {
                const std::string accountKey = Accounts::keyOf(*account);
                const Looks::Look& look = Looks::of(accountKey);
                if (!look.skin.empty() || !look.cape.empty()) {
                    expandSkinTemplates = false;
                }
                Looks::apply(accountKey, patchPlan);
            }
            optionsFile = options.options_file;
            if (!optionsFile.empty()) {
                patchPlan.values.emplace_back("options.file", optionsFile);
            }
        } else if (!options.window_title.empty()) {
            patchJar = Patches::jarIn(blb::meta::game_layout(root).cache());
            patchPlan = Patches::windowTitlePlan(options.window_title);
        }
        jvm.insert(jvm.end(), settings.jvm_args.begin(), settings.jvm_args.end());
        settings.jvm_args = jvm;
        std::vector<std::string> game = blb::split_arguments(LaunchDefaults::gameArgs());
        game.insert(game.end(), settings.game_args.begin(), settings.game_args.end());
        settings.game_args = game;
        settings.gc = LaunchDefaults::gc();
        LaunchDefaults::Language language = LaunchDefaults::language();
        std::string minecraft = entry->info.minecraft_version;
        int priority = priorityLevel(options.process_priority);
        auto made = std::make_unique<Live>();
        Live& live = *made;
        live.id = nextId++;
        live.key = target;
        live.name = entry->info.id;
        live.minecraft = entry->info.minecraft_version;
        live.accountKey = Accounts::keyOf(*account);
        live.accountName = account->name;
        live.server = server;
        live.test = test;
        live.visibility = options.launcher_visibility;
        live.postExit = options.post_exit;
        live.variables = instanceVariables(*entry);
        live.commandDirectory = entry->gameDirectory;
        live.optionsFile = blb::fs::absolute(GameOptions::fileOf(*entry));
        live.loaders = loadersOf(*entry);
        live.launched = blb::fs::mtime_now();

        int log = GameLog::begin(I18n::trf("common.paren_note", live.name, account->name), logFor(target));
        live.log = log;
        lastLog[target] = log;
        GameLog::note(log,
                      I18n::trf("launch.game.starting_log", live.name, entry->info.minecraft_version, account->name,
                                Accounts::kindOf(*account)));
        if (fullPatch) {
            GameLog::note(log,
                          optionsFile.empty() ? std::string(I18n::tr("launch.game.patch_enabled"))
                                              : I18n::trf("launch.game.patch_enabled_options", optionsFile));
        }
        if (substituted && entry->info.settings.account.empty()) {
            GameLog::note(log, std::string(I18n::tr("launch.game.substituted_account")));
        }
        if (alongside > 0) {
            GameLog::note(log, I18n::trf("launch.game.already_running_count", alongside));
            Notices::add(Notices::Kind::Info, I18n::trf("launch.game.already_running_notice", live.name), 4000);
        }
        const std::optional<bool>& showLogs = entry->info.settings.show_logs;
        if (test || (!quiet && (showLogs ? *showLogs : LaunchDefaults::showLogs()))) {
            Interface::showLog();
        }
        resetSteps(live, !preLaunch.empty());
        live.cancelling = std::make_shared<blb::cancellation_source>();
        blb::cancellation_token token = live.cancelling->token();
        blb::auth::account player = *account;
        if ((offlineOnly || Network::offlineLaunch()) && player.type != blb::auth::account_type::offline) {
            if (auto offline = blb::auth::offline_account(player.name, player.uuid)) {
                // An offline login has nothing but the cached identity, so it keeps all of it.
                offline->skin_url = player.skin_url;
                offline->xuid = player.xuid;
                player = std::move(*offline);
                GameLog::note(log, std::string(I18n::tr("launch.game.offline_mode_note")));
            }
        }
        std::shared_ptr<blb::auth::microsoft_authenticator> authenticator = Accounts::authenticator(player);
        Platform::Environment commandVariables = live.variables;
        Placeholders::Context placeholders = Placeholders::forInstance(*entry, &player);
        live.placeholders = placeholders;
        auto expandNonEmpty = [](const std::vector<std::string>& src, const Placeholders::Context& ctx) {
            std::vector<std::string> out;
            out.reserve(src.size());
            for (const std::string& arg : src) {
                std::string expanded = Placeholders::replace(arg, ctx);
                if (!expanded.empty()) {
                    out.push_back(std::move(expanded));
                }
            }
            return out;
        };
        std::vector<std::string> rawWrapper = settings.wrapper;
        // On systems that run Java probes through the wrapper (e.g. NixOS without nix-ld), expand
        // path placeholders ahead of resolve_java(); on_prepare_context re-expands from rawWrapper
        // once Java, refreshed account info, and launch timestamp are known.
        if (!blb::runs_generic_binaries()) {
            settings.wrapper = expandNonEmpty(rawWrapper, placeholders);
        }
        std::filesystem::path directory = live.commandDirectory;
        Live* self = &live;
        auto javaOptions = Catalog::javaScanOptions();
        auto javaKnown = Catalog::javaCandidates();
        lives.push_back(std::move(made));
        self->preparer = std::thread([self, log, root, settings, rawWrapper, expandNonEmpty, player, authenticator,
                                      token, preLaunch, priority, commandVariables, placeholders, directory, language,
                                      minecraft, patchJar, patchPlan, fullPatch, expandSkinTemplates, javaOptions,
                                      javaKnown, optionsFile]() mutable {
            std::optional<blb::process> game_;
            std::string error;
            blb::errc code = blb::errc::unknown;
            bool wasCancelled = false;
            try {
                if (!patchJar.empty()) {
                    std::string problem = Patches::extract(patchJar);
                    if (!problem.empty()) {
                        throw std::runtime_error(I18n::trf("launch.game.patch_prepare_failed", problem));
                    }
                    std::string warning = Patches::resolve(patchPlan, token);
                    if (!warning.empty()) {
                        GameLog::note(log, warning);
                    }
                }
                blb::install::install_options options;
                options.mirror = DownloadSources::provider();
                options.java_scan = javaOptions;
                options.java_candidates = javaKnown;
                auto installer = std::make_shared<blb::install::game_installer>(blb::meta::game_layout(root), options);
                blb::launch::game_launcher launcher(installer);
                if (authenticator) {
                    launcher.set_authenticator(authenticator);
                }
                Progress sink(*self);
                blb::launch::launch_callbacks callbacks;
                callbacks.progress = &sink;
                callbacks.on_output = [log](std::string_view text, blb::output_stream stream) {
                    if (shuttingDown.load(std::memory_order_acquire)) {
                        return;
                    }
                    GameLog::feed(log, text, stream == blb::output_stream::err);
                };
                callbacks.on_account_refreshed = [self](const blb::auth::account& account) {
                    std::lock_guard<std::mutex> guard(self->lock);
                    self->refreshedAccount = account;
                };
                callbacks.on_prepare_context = [&placeholders, &rawWrapper, &expandNonEmpty, &commandVariables,
                                                &patchJar, &patchPlan, fullPatch,
                                                expandSkinTemplates](blb::launch::launch_context& ctx) {
                    Placeholders::setJava(placeholders, ctx.java.executable);
                    Placeholders::setAccount(placeholders, &ctx.account);
                    Placeholders::stampNow(placeholders);
                    if (!ctx.settings.version_type.empty()) {
                        ctx.settings.version_type = Placeholders::replace(ctx.settings.version_type, placeholders);
                    }
                    ctx.expand_arg = [&placeholders](std::string_view arg) {
                        return Placeholders::replace(arg, placeholders);
                    };
                    ctx.settings.wrapper = expandNonEmpty(rawWrapper, placeholders);
                    for (auto& entry : ctx.settings.environment) {
                        entry.second = Placeholders::replace(entry.second, placeholders);
                    }
                    ctx.settings.environment.insert(ctx.settings.environment.begin(), commandVariables.begin(),
                                                    commandVariables.end());
                    if (!patchJar.empty()) {
                        Patches::Plan expanded = patchPlan;
                        bool hasWindowTitle = false;
                        for (auto& [key, value] : expanded.values) {
                            if (key == "window.title" || key == "window.icon" ||
                                (expandSkinTemplates && (key == "skin.template.skin" || key == "skin.template.cape"))) {
                                value = Placeholders::replace(value, placeholders);
                            }
                            if (key == "window.title" && !value.empty()) {
                                hasWindowTitle = true;
                            }
                        }
                        if (fullPatch || hasWindowTitle) {
                            ctx.extra_jvm_args = Patches::arguments(patchJar, expanded);
                        }
                    }
                };
                auto ready = launcher.prepare(settings, player, callbacks, token);
                if (!ready) {
                    wasCancelled = ready.err().code == blb::errc::cancelled || token.is_cancelled();
                    code = ready.err().code;
                    error = Accounts::describe(ready.err());
                    if (ready.err().code == blb::errc::auth_expired) {
                        std::lock_guard<std::mutex> guard(self->lock);
                        self->accountExpired = true;
                    }
                } else {
                    GameLog::conceal(log, ready->account.access_token);
                    std::string java = blb::path_to_utf8(ready->java.executable);
                    GameLog::note(log, I18n::trf("launch.game.java_used", java, ready->java.version));
                    ready->command.environment.insert(ready->command.environment.begin(), {"INST_JAVA", java});
                    // The Java list is also for loader installs, which do not use the instance wrapper.
                    bool standalone = ready->command.wrapper.empty() || blb::runs_generic_binaries() ||
                            blb::java::probe_java(ready->java.home, true, token);
                    {
                        std::lock_guard<std::mutex> guard(self->lock);
                        self->javaUsed = java;
                        if (standalone) {
                            self->javaInstall = ready->java;
                        }
                        self->javaVersion = ready->java.version;
                        self->javaMajor = ready->java.major;
                        self->javaBits = blb::arch_bits(ready->java.arch);
                        self->memoryMb = heapOf(ready->command.jvm_args);
                        self->token = ready->account.access_token;
                        self->placeholders = placeholders;
                    }
                    LaunchDefaults::applyLanguage(language, directory, minecraft, optionsFile);
                    if (!preLaunch.empty()) {
                        commandVariables.emplace_back("INST_JAVA", java);
                        sink.on_stage("command", "start");
                        for (const std::string& command : preLaunch) {
                            std::string resolved = Placeholders::replace(command, placeholders);
                            error = Platform::runCommand(resolved, commandVariables, directory,
                                                         [token] { return token.is_cancelled(); });
                            if (!error.empty() || token.is_cancelled()) {
                                break;
                            }
                        }
                        sink.on_stage("command", error.empty() && !token.is_cancelled() ? "done" : "failed");
                        if (!error.empty()) {
                            error = I18n::trf("launch.game.pre_launch_failed", error);
                        }
                    }
                    if (token.is_cancelled()) {
                        wasCancelled = true;
                    } else if (error.empty()) {
                        auto result = launcher.start(*ready, callbacks);
                        if (result) {
                            game_ = std::move(*result);
                            if (priority != 2) {
                                Platform::setPriority(game_->pid(), priority);
                            }
                        } else {
                            error = result.err().message;
                        }
                    }
                }
            } catch (const std::exception& exception) {
                error = exception.what();
            }
            std::lock_guard<std::mutex> guard(self->lock);
            self->started = std::move(game_);
            self->failure = error;
            self->failureCode = code;
            self->cancelled = wasCancelled;
            self->prepared = true;
        });
        return self->id;
    }

    void setQuiet(bool on) {
        quiet = on;
    }

    void cancel(const std::string& key) {
        if (Live* live = preparingOf(key); live != nullptr && live->cancelling) {
            live->cancelling->cancel();
        }
    }

    void stop(const std::string& key) {
        for (const std::unique_ptr<Live>& live : lives) {
            if (live->key == key) {
                kill(*live);
            }
        }
    }

    void stop(int session) {
        for (const std::unique_ptr<Live>& live : lives) {
            if (live->id == session) {
                kill(*live);
            }
        }
    }

    void poll() {
        const Live* playing = nullptr;
        for (size_t i = 0; i < lives.size(); i++) {
            Live& live = *lives[i];
            if (live.state == State::Preparing) {
                bool ready;
                {
                    std::lock_guard<std::mutex> guard(live.lock);
                    ready = live.prepared;
                }
                if (ready) {
                    finishPreparing(live);
                }
            } else if (live.state == State::Running) {
                watch(live);
            }
            // Preparation may finish in a different order from the launch requests.
            if (live.state == State::Running && (!playing || live.since >= playing->since)) {
                playing = &live;
            }
        }
        if (!LaunchDefaults::discordRpc()) {
            DiscordRpc::clear();
        } else if (playing) {
            DiscordRpc::poll({playing->id, playing->name, playing->minecraft, playing->startedAt});
        } else {
            DiscordRpc::poll();
        }
        std::erase_if(lives, [](const std::unique_ptr<Live>& live) { return live->state == State::Idle; });
        if (hidden && !running()) {
            hidden = false;
            Platform::showWindow();
        }
    }

    void shutdown() {
        DiscordRpc::clear();
        shuttingDown.store(true, std::memory_order_release);
        for (const std::unique_ptr<Live>& live : lives) {
            if (live->state == State::Preparing && live->cancelling) {
                live->cancelling->cancel();
            }
        }
        for (const std::unique_ptr<Live>& live : lives) {
            join(*live);
            takeAccount(*live);
            if (live->started && live->started->valid()) {
                live->started->detach();
            }
            if (live->game.valid()) {
                live->game.detach();
            }
        }
        lives.clear();
    }
}
