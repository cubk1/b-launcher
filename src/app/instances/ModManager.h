#pragma once

#include "app/downloads/Addons.h"
#include "app/instances/Mods.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace ModManager {

    struct Remote {
        Addons::Source source = Addons::Source::Modrinth;
        std::string projectId;
        std::string versionId;
        std::string number;
        std::vector<Addons::Dependency> dependencies;
    };

    struct Project {
        std::string id;
        std::string slug;
        std::string title;
        std::string iconUrl;
    };

    struct Change {
        std::filesystem::path file;
        std::string name;
        std::string projectId;
        std::string from;
        bool disabled = false;
        Addons::Version target;
    };

    enum class Severity { Error, Warning };

    struct Issue {
        Severity severity = Severity::Error;
        std::string text;
        std::string missingProject;
    };

    enum class Phase { Idle, Downloading, Verifying, Replacing, Failed };

    struct Progress {
        Phase phase = Phase::Idle;
        float fraction = -1.0f;
        bool bypassable = false;
        std::string error;
        std::vector<std::string> problems;
    };

    struct Summary {
        bool active = false;
        bool busy = false;
        bool checking = false;
        bool cancellable = false;
        bool ready = false;
        bool forceReady = false;
        int errors = 0;
        int warnings = 0;
        std::vector<Issue> issues;
    };

    enum class VersionState { Identifying, IdentifyFailed, NotFound, Loading, Failed, Empty, NoMatch, Ready };

    struct VersionOption {
        const Addons::Version* version = nullptr;
        std::string date;
        const char* channel = "";
        bool installed = false;
        bool staged = false;
    };

    struct VersionView {
        VersionState state = VersionState::NotFound;
        std::string projectId;
        std::string message;
        bool loading = false;
        bool retryable = false;
        bool hasStaged = false;
        std::vector<VersionOption> options;
    };

    void prepare(const std::string& key);
    bool identifying(const std::string& key, Addons::Source source);
    std::string identifyError(const std::string& key, Addons::Source source);
    const Remote* remote(const Mods::Mod& mod);
    const Remote* remote(const Mods::Mod& mod, Addons::Source source);
    const Project* project(const std::string& projectId);
    int metadataRevision();
    std::string dependencyProject(const Addons::Dependency& dependency);
    std::string title(const std::string& projectId);
    std::string gameVersion(const std::string& key);
    std::string chineseName(const Mods::Mod& mod);
    std::string displayName(const Mods::Mod& mod);
    long long wikiId(const Mods::Mod& mod);
    bool matches(const Mods::Mod& mod, const std::string& query);
    bool namesReady(const Mods::List& list);

    const Addons::Versions& versions(const std::string& key, const std::string& projectId);
    void refreshVersions(const std::string& key, const std::string& projectId);
    Addons::Source preferredSource(const std::string& key, const Mods::Mod& mod);
    VersionView versionView(const std::string& key, const Mods::Mod& mod, Addons::Source source,
                            std::string_view query = {});

    const std::vector<Change>& changes(const std::string& key);
    const Change* changeFor(const std::string& key, const std::filesystem::path& file);
    void stage(const std::string& key, const std::filesystem::path& file, const Addons::Version& target);
    void addProject(const std::string& key, const std::string& projectId);
    bool adding(const std::string& key, const std::string& projectId);
    void unstage(const std::string& key, const Change& change);
    void discard(const std::string& key);
    std::vector<Issue> check(const std::string& key);
    bool checking(const std::string& key);
    Summary summary(const std::string& key);
    bool cancellable(Phase phase);
    std::string changeDetail(const Change& change);
    std::string phaseText(Phase phase, size_t count = 0);

    bool apply(const std::string& key, bool force = false);
    void cancel(const std::string& key);
    bool busy(const std::string& key);
    bool busy();
    const Progress& progress(const std::string& key);

    void poll();
    void shutdown();
}
