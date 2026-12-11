#include "app/downloads/Modrinth.h"
#include "app/downloads/DownloadSources.h"
#include "app/system/AsyncTasks.h"
#include "app/downloads/Recent.h"

#include <core/base/cancellation.hpp>
#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>
#include <core/network/http_client.hpp>

#include <core/base/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace Modrinth {

    namespace blb = b_launcher_base;
    using json = nlohmann::json;
    using Addons::Category;
    using Addons::Dependency;
    using Addons::Fetched;
    using Addons::File;
    using Addons::Hit;
    using Addons::Kind;
    using Addons::PAGE_SIZE;
    using Addons::Query;
    using Addons::Results;
    using Addons::Sort;
    using Addons::Status;
    using Addons::Version;
    using Addons::Versions;

    namespace {
        using Continuation = AsyncTasks::Continuation;

        const char* const API = "https://api.modrinth.com/v2";

        AsyncTasks tasks;

        std::map<std::string, Results> searches;
        std::map<int, std::vector<Category>> categoryLists;
        bool categoriesStarted = false;
        std::map<std::string, Versions> versionLists;
        Recent searchUse, versionUse;

        long long number(const json& node, const char* key) {
            auto it = node.find(key);
            return it != node.end() && it->is_number() ? it->get<long long>() : 0;
        }

        bool isLoader(const std::string& tag) {
            static const std::set<std::string> loaders = {
                    "fabric",    "forge",      "neoforge",   "quilt",      "liteloader",    "rift",
                    "modloader", "risugami",   "babric",     "bta-babric", "legacy-fabric", "nilloader",
                    "ornithe",   "java-agent", "minecraft",  "datapack",   "iris",          "optifine",
                    "canvas",    "vanilla",    "bukkit",     "spigot",     "paper",         "purpur",
                    "folia",     "sponge",     "bungeecord", "velocity",   "waterfall",
            };
            return loaders.count(tag) != 0;
        }

        std::string joined(const std::vector<std::string>& values) {
            std::string out;
            for (const std::string& value : values) {
                out += value + ",";
            }
            return out;
        }

        std::string queryKey(const Query& query) {
            return std::string(projectType(query.kind)) + "\n" + query.text + "\n" + query.gameVersion + "\n" +
                    joined(query.loaders) + "\n" + joined(query.categories) + "\n" + (query.client ? "c" : "") +
                    (query.server ? "s" : "") + (query.openSource ? "o" : "") + "\n" +
                    std::to_string((int) query.sort) + "\n" + std::to_string(query.page);
        }

        const char* sortIndex(Sort sort) {
            switch (sort) {
                case Sort::Downloads: return "downloads";
                case Sort::Follows: return "follows";
                case Sort::Newest: return "newest";
                case Sort::Updated: return "updated";
                default: return "relevance";
            }
        }

        void fetchSearch(const Query& query) {
            std::string key = queryKey(query);
            Results& entry = searches[key];
            entry.status = Status::Loading;
            entry.error.clear();
            json facets = json::array();
            facets.push_back(json::array({std::string("project_type:") + projectType(query.kind)}));
            if (!query.gameVersion.empty()) {
                facets.push_back(json::array({"versions:" + query.gameVersion}));
            }
            if (!query.loaders.empty()) {
                json any = json::array();
                for (const std::string& loader : query.loaders) {
                    any.push_back("categories:" + loader);
                }
                facets.push_back(any);
            }
            for (const std::string& category : query.categories) {
                facets.push_back(json::array({"categories:" + category}));
            }
            if (query.client) {
                facets.push_back(json::array({"client_side:required", "client_side:optional"}));
            }
            if (query.server) {
                facets.push_back(json::array({"server_side:required", "server_side:optional"}));
            }
            if (query.openSource) {
                facets.push_back(json::array({"open_source:true"}));
            }
            std::string path = "/search?query=" + blb::url_encode(query.text) +
                    "&facets=" + blb::url_encode(facets.dump()) + "&index=" + sortIndex(query.sort) +
                    "&offset=" + std::to_string(query.page * PAGE_SIZE) + "&limit=" + std::to_string(PAGE_SIZE);
            std::string kind = projectType(query.kind);
            tasks.run(
                    [key, path, kind](blb::cancellation_token token) -> Continuation {
                        auto doc = api(path, token);
                        if (!doc) {
                            std::string error = doc.err().message;
                            return [key, error] {
                                searches[key].status = Status::Failed;
                                searches[key].error = error;
                            };
                        }
                        Results results;
                        results.status = Status::Ready;
                        results.total = (int) number(*doc, "total_hits");
                        auto hits = doc->find("hits");
                        if (hits != doc->end() && hits->is_array()) {
                            for (const json& item : *hits) {
                                Hit hit;
                                hit.id = blb::json_text(item, "project_id");
                                hit.slug = blb::json_text(item, "slug");
                                hit.title = blb::json_text(item, "title");
                                hit.description = blb::json_text(item, "description");
                                hit.author = blb::json_text(item, "author");
                                hit.authorId = hit.author;
                                hit.iconUrl = blb::json_text(item, "icon_url");
                                hit.pageUrl =
                                        "https://modrinth.com/" + kind + "/" + (hit.slug.empty() ? hit.id : hit.slug);
                                hit.downloads = number(item, "downloads");
                                hit.follows = number(item, "follows");
                                std::vector<std::string> tags = blb::json_strings(item, "display_categories");
                                if (tags.empty()) {
                                    tags = blb::json_strings(item, "categories");
                                }
                                for (const std::string& tag : tags) {
                                    (isLoader(tag) ? hit.loaders : hit.categories).push_back(tag);
                                }
                                results.hits.push_back(std::move(hit));
                            }
                        }
                        return [key, results = std::move(results)]() mutable { searches[key] = std::move(results); };
                    },
                    [key](const std::string& error) -> Continuation {
                        return [key, error] {
                            searches[key].status = Status::Failed;
                            searches[key].error = error;
                        };
                    });
        }

        void fetchCategories() {
            categoriesStarted = true;
            tasks.run(
                    [](blb::cancellation_token token) -> Continuation {
                        auto doc = api("/tag/category", token);
                        if (!doc || !doc->is_array()) {
                            return [] { categoriesStarted = false; };
                        }
                        std::map<std::string, std::vector<Category>> byType;
                        for (const json& item : *doc) {
                            std::string name = blb::json_text(item, "name");
                            byType[blb::json_text(item, "project_type")].push_back(
                                    Category{name, name, blb::json_text(item, "header"), std::string()});
                        }
                        return [byType = std::move(byType)] {
                            for (Kind kind :
                                 {Kind::Mod, Kind::Modpack, Kind::ResourcePack, Kind::Shader, Kind::Datapack}) {
                                auto found = byType.find(kind == Kind::Datapack ? "mod" : projectType(kind));
                                if (found != byType.end()) {
                                    categoryLists[(int) kind] = found->second;
                                }
                            }
                        };
                    },
                    [](const std::string&) -> Continuation {
                        return [] { categoriesStarted = false; };
                    });
        }

        Version parseVersion(const json& item) {
            Version version;
            version.source = Addons::Source::Modrinth;
            version.id = blb::json_text(item, "id");
            version.projectId = blb::json_text(item, "project_id");
            version.name = blb::json_text(item, "name");
            version.number = blb::json_text(item, "version_number");
            version.type = blb::json_text(item, "version_type");
            version.gameVersions = blb::json_strings(item, "game_versions");
            version.loaders = blb::json_strings(item, "loaders");
            version.published = blb::json_text(item, "date_published");
            version.downloads = number(item, "downloads");
            version.changelog = blb::json_text(item, "changelog");
            auto files = item.find("files");
            if (files != item.end() && files->is_array()) {
                for (const json& file : *files) {
                    if (!file.is_object()) {
                        continue;
                    }
                    File f;
                    f.url = blb::json_text(file, "url");
                    f.filename = blb::json_text(file, "filename");
                    f.size = number(file, "size");
                    f.primary = blb::json_bool(file, "primary", false);
                    auto hashes = file.find("hashes");
                    if (hashes != file.end() && hashes->is_object()) {
                        f.sha1 = blb::json_text(*hashes, "sha1");
                    }
                    version.files.push_back(std::move(f));
                }
            }
            auto dependencies = item.find("dependencies");
            if (dependencies != item.end() && dependencies->is_array()) {
                for (const json& dependency : *dependencies) {
                    if (!dependency.is_object()) {
                        continue;
                    }
                    std::string type = blb::json_text(dependency, "dependency_type");
                    if (type != "required" && type != "optional" && type != "incompatible" && type != "embedded") {
                        continue;
                    }
                    version.dependencies.push_back(Dependency{
                            blb::json_text(dependency, "project_id"), blb::json_text(dependency, "version_id"),
                            type == "required", type == "incompatible", type == "embedded"});
                }
            }
            return version;
        }

        std::vector<Version> parseVersions(const json& doc) {
            std::vector<Version> out;
            if (doc.is_array()) {
                for (const json& item : doc) {
                    if (item.is_object()) {
                        out.push_back(parseVersion(item));
                    }
                }
            }
            std::stable_sort(out.begin(), out.end(),
                             [](const Version& a, const Version& b) { return a.published > b.published; });
            return out;
        }

        void fetchVersions(const std::string& projectId) {
            Versions& entry = versionLists[projectId];
            entry.status = Status::Loading;
            entry.error.clear();
            tasks.run(
                    [projectId](blb::cancellation_token token) -> Continuation {
                        auto doc = api("/project/" + blb::url_encode(projectId) + "/version", token);
                        if (!doc) {
                            std::string error = doc.err().message;
                            return [projectId, error] {
                                versionLists[projectId].status = Status::Failed;
                                versionLists[projectId].error = error;
                            };
                        }
                        std::vector<Version> list = parseVersions(*doc);
                        return [projectId, list = std::move(list)]() mutable {
                            versionLists[projectId].status = Status::Ready;
                            versionLists[projectId].list = std::move(list);
                        };
                    },
                    [projectId](const std::string& error) -> Continuation {
                        return [projectId, error] {
                            versionLists[projectId].status = Status::Failed;
                            versionLists[projectId].error = error;
                        };
                    });
        }

    }

    blb::result<json> fetchJson(const std::string& url, blb::cancellation_token token) {
        auto body = blb::net::http_get(DownloadSources::provider()->resolve(url), token);
        if (!body) {
            return body.err();
        }
        json doc = json::parse(*body, nullptr, false);
        if (doc.is_discarded()) {
            return blb::make_error(blb::errc::parse, std::string(I18n::tr("downloads.modrinth.invalid_response")));
        }
        return doc;
    }

    blb::result<json> api(const std::string& path, blb::cancellation_token token) {
        return fetchJson(std::string(API) + path, token);
    }

    blb::result<json> post(const std::string& path, const json& body, blb::cancellation_token token) {
        blb::error last = blb::make_error(blb::errc::network,
                                          std::string(I18n::tr("downloads.modrinth.connect_failed")));
        for (const std::string& url : DownloadSources::provider()->resolve(std::string(API) + path)) {
            auto response = blb::net::http_post_json(url, body.dump(), {}, token);
            if (!response) {
                last = response.err();
                if (last.code == blb::errc::cancelled) {
                    return last;
                }
                continue;
            }
            if (!response->ok()) {
                last = blb::make_error(blb::errc::http_status, "HTTP " + std::to_string(response->status));
                continue;
            }
            json doc = json::parse(response->body, nullptr, false);
            if (doc.is_discarded()) {
                last = blb::make_error(blb::errc::parse, std::string(I18n::tr("downloads.modrinth.invalid_response")));
                continue;
            }
            return doc;
        }
        return last;
    }

    Kind kindOf(const std::string& projectType) {
        if (projectType == "modpack") {
            return Kind::Modpack;
        }
        if (projectType == "resourcepack") {
            return Kind::ResourcePack;
        }
        if (projectType == "shader") {
            return Kind::Shader;
        }
        if (projectType == "datapack") {
            return Kind::Datapack;
        }
        return Kind::Mod;
    }

    const char* projectType(Kind kind) {
        switch (kind) {
            case Kind::Modpack: return "modpack";
            case Kind::ResourcePack: return "resourcepack";
            case Kind::Shader: return "shader";
            case Kind::Datapack: return "datapack";
            default: return "mod";
        }
    }

    const Results& search(const Query& query) {
        std::string key = queryKey(query);
        searchUse.use(key);
        auto found = searches.find(key);
        if (found == searches.end()) {
            fetchSearch(query);
            found = searches.find(key);
        }
        return found->second;
    }

    void refresh(const Query& query) {
        auto found = searches.find(queryKey(query));
        if (found == searches.end() || found->second.status != Status::Loading) {
            fetchSearch(query);
        }
    }

    void preload() {
        if (!categoriesStarted) {
            fetchCategories();
        }
    }

    const std::vector<Category>& categories(Kind kind) {
        static const std::vector<Category> none;
        if (!categoriesStarted) {
            fetchCategories();
        }
        auto found = categoryLists.find((int) kind);
        return found != categoryLists.end() ? found->second : none;
    }

    const Versions& versions(const std::string& projectId) {
        versionUse.use(projectId);
        auto found = versionLists.find(projectId);
        if (found == versionLists.end()) {
            fetchVersions(projectId);
            found = versionLists.find(projectId);
        }
        return found->second;
    }

    void refreshVersions(const std::string& projectId) {
        auto found = versionLists.find(projectId);
        if (found == versionLists.end() || found->second.status != Status::Loading) {
            fetchVersions(projectId);
        }
    }

    std::string label(const std::string& tag) {
        static const std::unordered_map<std::string_view, std::string_view> translated = {
                {"adventure", I18n::trKey("downloads.modrinth.tag.adventure")},
                {"cursed", I18n::trKey("downloads.modrinth.tag.cursed")},
                {"decoration", I18n::trKey("downloads.modrinth.tag.decoration")},
                {"economy", I18n::trKey("downloads.modrinth.tag.economy")},
                {"equipment", I18n::trKey("downloads.modrinth.tag.equipment")},
                {"food", I18n::trKey("downloads.modrinth.tag.food")},
                {"game-mechanics", I18n::trKey("downloads.modrinth.tag.game_mechanics")},
                {"library", I18n::trKey("downloads.modrinth.tag.library")},
                {"magic", I18n::trKey("downloads.modrinth.tag.magic")},
                {"management", I18n::trKey("downloads.modrinth.tag.management")},
                {"minigame", I18n::trKey("downloads.modrinth.tag.minigame")},
                {"mobs", I18n::trKey("downloads.modrinth.tag.mobs")},
                {"optimization", I18n::trKey("downloads.modrinth.tag.optimization")},
                {"social", I18n::trKey("downloads.modrinth.tag.social")},
                {"storage", I18n::trKey("downloads.modrinth.tag.storage")},
                {"technology", I18n::trKey("downloads.modrinth.tag.technology")},
                {"transportation", I18n::trKey("downloads.modrinth.tag.transportation")},
                {"utility", I18n::trKey("downloads.modrinth.tag.utility")},
                {"worldgen", I18n::trKey("downloads.modrinth.tag.worldgen")},
                {"challenging", I18n::trKey("downloads.modrinth.tag.challenging")},
                {"combat", I18n::trKey("downloads.modrinth.tag.combat")},
                {"kitchen-sink", I18n::trKey("downloads.modrinth.tag.kitchen_sink")},
                {"lightweight", I18n::trKey("downloads.modrinth.tag.lightweight")},
                {"multiplayer", I18n::trKey("downloads.modrinth.tag.multiplayer")},
                {"quests", I18n::trKey("downloads.modrinth.tag.quests")},
                {"audio", I18n::trKey("downloads.modrinth.tag.audio")},
                {"blocks", I18n::trKey("downloads.modrinth.tag.blocks")},
                {"core-shaders", I18n::trKey("downloads.modrinth.tag.core_shaders")},
                {"entities", I18n::trKey("downloads.modrinth.tag.entities")},
                {"environment", I18n::trKey("downloads.modrinth.tag.environment")},
                {"fonts", I18n::trKey("downloads.modrinth.tag.fonts")},
                {"gui", I18n::trKey("downloads.modrinth.tag.gui")},
                {"items", I18n::trKey("downloads.modrinth.tag.items")},
                {"locale", I18n::trKey("downloads.modrinth.tag.locale")},
                {"modded", I18n::trKey("downloads.modrinth.tag.modded")},
                {"models", I18n::trKey("downloads.modrinth.tag.models")},
                {"realistic", I18n::trKey("downloads.modrinth.tag.realistic")},
                {"simplistic", I18n::trKey("downloads.modrinth.tag.simplistic")},
                {"themed", I18n::trKey("downloads.modrinth.tag.themed")},
                {"tweaks", I18n::trKey("downloads.modrinth.tag.tweaks")},
                {"vanilla-like", I18n::trKey("downloads.modrinth.tag.vanilla_like")},
                {"atmosphere", I18n::trKey("downloads.modrinth.tag.atmosphere")},
                {"bloom", I18n::trKey("downloads.modrinth.tag.bloom")},
                {"cartoon", I18n::trKey("downloads.modrinth.tag.cartoon")},
                {"colored-lighting", I18n::trKey("downloads.modrinth.tag.colored_lighting")},
                {"fantasy", I18n::trKey("downloads.modrinth.tag.fantasy")},
                {"foliage", I18n::trKey("downloads.modrinth.tag.foliage")},
                {"high", I18n::trKey("downloads.modrinth.tag.high")},
                {"low", I18n::trKey("downloads.modrinth.tag.low")},
                {"medium", I18n::trKey("downloads.modrinth.tag.medium")},
                {"path-tracing", I18n::trKey("downloads.modrinth.tag.path_tracing")},
                {"potato", I18n::trKey("downloads.modrinth.tag.potato")},
                {"reflections", I18n::trKey("downloads.modrinth.tag.reflections")},
                {"screenshot", I18n::trKey("downloads.modrinth.tag.screenshot")},
                {"semi-realistic", I18n::trKey("downloads.modrinth.tag.semi_realistic")},
                {"shadows", I18n::trKey("downloads.modrinth.tag.shadows")},
                {"vanilla", I18n::trKey("downloads.modrinth.tag.vanilla")},
                {"datapack", I18n::trKey("downloads.modrinth.tag.datapack")},
        };
        if (auto found = translated.find(tag); found != translated.end()) {
            return std::string(I18n::tr(found->second));
        }
        static const std::unordered_map<std::string_view, std::string_view> proper = {
                {"pbr", "PBR"},
                {"fabric", "Fabric"},
                {"forge", "Forge"},
                {"neoforge", "NeoForge"},
                {"quilt", "Quilt"},
                {"liteloader", "LiteLoader"},
                {"rift", "Rift"},
                {"modloader", "ModLoader"},
                {"babric", "Babric"},
                {"legacy-fabric", "Legacy Fabric"},
                {"ornithe", "Ornithe"},
                {"iris", "Iris"},
                {"optifine", "OptiFine"},
                {"canvas", "Canvas"},
                {"minecraft", "Minecraft"},
                {"bukkit", "Bukkit"},
                {"spigot", "Spigot"},
                {"paper", "Paper"},
                {"purpur", "Purpur"},
                {"folia", "Folia"},
                {"sponge", "Sponge"},
                {"velocity", "Velocity"},
                {"bungeecord", "BungeeCord"},
                {"waterfall", "Waterfall"},
        };
        if (auto found = proper.find(tag); found != proper.end()) {
            return std::string(found->second);
        }
        std::string out = tag;
        if (!out.empty() && out[0] >= 'a' && out[0] <= 'z') {
            out[0] = (char) (out[0] - 'a' + 'A');
        }
        std::replace(out.begin(), out.end(), '-', ' ');
        return out;
    }

    void poll() {
        tasks.poll();
        // What is still loading is written when it arrives.
        searchUse.trim(searches, Addons::KEPT_SEARCHES,
                       [](const Results& results) { return results.status != Status::Loading; });
        versionUse.trim(versionLists, Addons::KEPT_VERSION_LISTS,
                        [](const Versions& versions) { return versions.status != Status::Loading; });
    }

    void shutdown() {
        tasks.stop();
    }

    Addons::Version versionFrom(const json& item) {
        return parseVersion(item);
    }

    Fetched fetchVersion(const std::string& versionId, blb::cancellation_token token) {
        Fetched out;
        auto doc = api("/version/" + blb::url_encode(versionId), token);
        if (!doc) {
            out.error = doc.err().message;
            return out;
        }
        out.ok = true;
        out.versions.push_back(parseVersion(*doc));
        return out;
    }

    Fetched fetchProjectVersions(const std::string& projectId, const std::string& gameVersion,
                                 const std::string& loader, blb::cancellation_token token) {
        Fetched out;
        std::string path = "/project/" + blb::url_encode(projectId) + "/version";
        std::string separator = "?";
        if (!loader.empty()) {
            path += separator + "loaders=" + blb::url_encode(json::array({loader}).dump());
            separator = "&";
        }
        if (!gameVersion.empty()) {
            path += separator + "game_versions=" + blb::url_encode(json::array({gameVersion}).dump());
        }
        auto doc = api(path, token);
        if (!doc) {
            out.error = doc.err().message;
            return out;
        }
        out.ok = true;
        out.versions = parseVersions(*doc);
        return out;
    }
}
