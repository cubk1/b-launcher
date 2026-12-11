#include "app/downloads/Projects.h"
#include "app/downloads/CurseForge.h"
#include "app/downloads/Modrinth.h"
#include "app/downloads/Recent.h"
#include "app/system/AsyncTasks.h"

#include <core/base/i18n.hpp>
#include <core/base/json.hpp>
#include <core/base/strings.hpp>

#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>

namespace Projects {

    namespace blb = b_launcher_base;
    using json = nlohmann::json;
    using Addons::Kind;
    using Addons::Source;
    using Addons::Status;

    namespace {
        using Continuation = AsyncTasks::Continuation;

        constexpr size_t KEPT_DETAILS = 12;
        constexpr size_t KEPT_CHANGELOGS = 80;
        constexpr size_t BRIEF_BATCH = 80;

        struct DetailEntry {
            Detail detail;
            std::uint64_t localeGeneration = 0;
            std::string licenseId;
            std::string licenseRawName;
            std::vector<std::string_view> linkKeys;
            std::vector<std::string_view> memberRoleKeys;
            std::string_view errorKey;
        };

        AsyncTasks tasks;
        std::map<std::string, DetailEntry> details;
        std::map<std::string, Changelog> changelogs;
        std::map<std::string, Brief> briefs;
        std::set<std::string> wanted[2];
        std::set<std::string> asked[2];
        bool fetching[2] = {false, false};
        Recent detailUse, changelogUse;

        std::string keyOf(Source source, const std::string& id) {
            return std::to_string((int) source) + ":" + id;
        }

        long long number(const json& node, const char* key) {
            auto it = node.find(key);
            return it != node.end() && it->is_number() ? it->get<long long>() : 0;
        }

        std::string idText(const json& node, const char* key) {
            auto it = node.find(key);
            if (it == node.end()) {
                return std::string();
            }
            if (it->is_number_integer()) {
                return std::to_string(it->get<long long>());
            }
            return it->is_string() ? it->get<std::string>() : std::string();
        }

        void addLink(DetailEntry& entry, const std::string& label, const std::string& url, int glyph) {
            if (!url.empty()) {
                entry.detail.links.push_back(Link{label, url, glyph});
                entry.linkKeys.push_back({});
            }
        }

        void addLinkKey(DetailEntry& entry, std::string_view key, const std::string& url, int glyph) {
            if (!url.empty()) {
                entry.detail.links.push_back(Link{std::string(I18n::tr(key)), url, glyph});
                entry.linkKeys.push_back(key);
            }
        }

        void localizeDetail(DetailEntry& entry) {
            std::uint64_t gen = I18n::generation();
            if (entry.localeGeneration == gen) {
                return;
            }
            entry.localeGeneration = gen;
            if (!entry.licenseId.empty() || !entry.licenseRawName.empty()) {
                entry.detail.license = licenseName(entry.licenseId, entry.licenseRawName);
            }
            for (size_t i = 0; i < entry.detail.links.size() && i < entry.linkKeys.size(); ++i) {
                if (!entry.linkKeys[i].empty()) {
                    entry.detail.links[i].label = std::string(I18n::tr(entry.linkKeys[i]));
                }
            }
            for (size_t i = 0; i < entry.detail.members.size() && i < entry.memberRoleKeys.size(); ++i) {
                if (!entry.memberRoleKeys[i].empty()) {
                    entry.detail.members[i].role = std::string(I18n::tr(entry.memberRoleKeys[i]));
                }
            }
            if (!entry.errorKey.empty()) {
                entry.detail.error = std::string(I18n::tr(entry.errorKey));
            }
        }

        DetailEntry modrinthDetail(const json& p) {
            DetailEntry entry;
            Detail& d = entry.detail;
            d.status = Status::Ready;
            d.source = Source::Modrinth;
            d.id = blb::json_text(p, "id");
            d.slug = blb::json_text(p, "slug");
            d.title = blb::json_text(p, "title");
            d.summary = blb::json_text(p, "description");
            d.body = blb::json_text(p, "body");
            d.bodyLoaded = true;
            d.iconUrl = blb::json_text(p, "icon_url");
            std::string type = blb::json_text(p, "project_type");
            d.kind = Modrinth::kindOf(type);
            d.pageUrl = "https://modrinth.com/" + (type.empty() ? std::string("mod") : type) + "/" +
                    (d.slug.empty() ? d.id : d.slug);
            d.downloads = number(p, "downloads");
            d.followers = number(p, "followers");
            d.published = blb::json_text(p, "published");
            d.updated = blb::json_text(p, "updated");
            if (auto license = p.find("license"); license != p.end() && license->is_object()) {
                entry.licenseId = blb::json_text(*license, "id");
                entry.licenseRawName = blb::json_text(*license, "name");
                d.license = licenseName(entry.licenseId, entry.licenseRawName);
                d.licenseUrl = blb::json_text(*license, "url");
            }
            d.gameVersions = blb::json_strings(p, "game_versions");
            d.loaders = blb::json_strings(p, "loaders");
            d.categories = blb::json_strings(p, "categories");
            for (const std::string& extra : blb::json_strings(p, "additional_categories")) {
                if (std::find(d.categories.begin(), d.categories.end(), extra) == d.categories.end()) {
                    d.categories.push_back(extra);
                }
            }
            d.client = blb::json_text(p, "client_side");
            d.server = blb::json_text(p, "server_side");
            addLinkKey(entry, I18n::trKey("downloads.projects.link_issues"), blb::json_text(p, "issues_url"), 0xf188);
            addLinkKey(entry, I18n::trKey("downloads.projects.link_source"), blb::json_text(p, "source_url"), 0xf121);
            addLink(entry, "Wiki", blb::json_text(p, "wiki_url"), 0xf02d);
            addLink(entry, "Discord", blb::json_text(p, "discord_url"), 0xf086);
            if (auto donations = p.find("donation_urls"); donations != p.end() && donations->is_array()) {
                for (const json& donation : *donations) {
                    if (!donation.is_object()) {
                        continue;
                    }
                    std::string platform = blb::json_text(donation, "platform");
                    std::string url = blb::json_text(donation, "url");
                    if (platform.empty() || platform == "Other") {
                        addLinkKey(entry, I18n::trKey("downloads.projects.link_donate"), url, 0xf004);
                    } else {
                        addLink(entry, platform, url, 0xf004);
                    }
                }
            }
            if (auto gallery = p.find("gallery"); gallery != p.end() && gallery->is_array()) {
                std::vector<std::pair<long long, Image>> ordered;
                for (const json& item : *gallery) {
                    if (!item.is_object()) {
                        continue;
                    }
                    Image image;
                    image.thumb = blb::json_text(item, "url");
                    image.full = blb::json_text(item, "raw_url");
                    if (image.full.empty()) {
                        image.full = image.thumb;
                    }
                    image.title = blb::json_text(item, "title");
                    image.description = blb::json_text(item, "description");
                    long long order = number(item, "ordering");
                    if (blb::json_bool(item, "featured", false)) {
                        order -= 1000000;
                    }
                    ordered.emplace_back(order, std::move(image));
                }
                std::stable_sort(ordered.begin(), ordered.end(),
                                 [](const auto& a, const auto& b) { return a.first < b.first; });
                for (auto& [order, image] : ordered) {
                    d.gallery.push_back(std::move(image));
                }
            }
            return entry;
        }

        std::pair<std::vector<Member>, std::vector<std::string_view>> modrinthMembers(const json& members,
                                                                                       const json& organization) {
            std::vector<Member> out;
            std::vector<std::string_view> roleKeys;
            if (organization.is_object() && !blb::json_text(organization, "id").empty()) {
                Member org;
                org.id = blb::json_text(organization, "id");
                org.name = blb::json_text(organization, "name");
                org.avatar = blb::json_text(organization, "icon_url");
                std::string_view roleKey = I18n::trKey("downloads.projects.role_organization");
                org.role = std::string(I18n::tr(roleKey));
                org.organization = true;
                std::string slug = blb::json_text(organization, "slug");
                org.url = "https://modrinth.com/organization/" + (slug.empty() ? org.id : slug);
                out.push_back(std::move(org));
                roleKeys.push_back(roleKey);
            }
            if (!members.is_array()) {
                return {std::move(out), std::move(roleKeys)};
            }
            std::vector<std::pair<long long, Member>> ordered;
            for (const json& member : members) {
                auto user = member.find("user");
                if (user == member.end() || !user->is_object()) {
                    continue;
                }
                Member m;
                m.id = blb::json_text(*user, "id");
                m.name = blb::json_text(*user, "username");
                m.avatar = blb::json_text(*user, "avatar_url");
                m.role = blb::json_text(member, "role");
                m.url = "https://modrinth.com/user/" + m.name;
                ordered.emplace_back(number(member, "ordering"), std::move(m));
            }
            std::stable_sort(ordered.begin(), ordered.end(),
                             [](const auto& a, const auto& b) { return a.first < b.first; });
            for (auto& [order, m] : ordered) {
                out.push_back(std::move(m));
                roleKeys.push_back({});
            }
            return {std::move(out), std::move(roleKeys)};
        }

        DetailEntry curseDetail(const json& m) {
            DetailEntry entry;
            Detail& d = entry.detail;
            d.status = Status::Ready;
            d.source = Source::CurseForge;
            Addons::Hit hit = CurseForge::hitFrom(m);
            d.id = hit.id;
            d.slug = hit.slug;
            d.title = hit.title;
            d.summary = hit.description;
            d.iconUrl = hit.iconUrl;
            d.pageUrl = hit.pageUrl;
            d.downloads = hit.downloads;
            d.followers = hit.follows;
            d.categories = hit.categories;
            d.loaders = hit.loaders;
            d.kind = CurseForge::kindOf(number(m, "classId"));
            d.published = blb::json_text(m, "dateCreated");
            d.updated = blb::json_text(m, "dateModified");
            if (auto links = m.find("links"); links != m.end() && links->is_object()) {
                addLinkKey(entry, I18n::trKey("downloads.projects.link_issues"), blb::json_text(*links, "issuesUrl"),
                           0xf188);
                addLinkKey(entry, I18n::trKey("downloads.projects.link_source"), blb::json_text(*links, "sourceUrl"),
                           0xf121);
                addLink(entry, "Wiki", blb::json_text(*links, "wikiUrl"), 0xf02d);
            }
            std::set<std::string> versions;
            if (auto files = m.find("latestFilesIndexes"); files != m.end() && files->is_array()) {
                for (const json& file : *files) {
                    std::string version = blb::json_text(file, "gameVersion");
                    if (!version.empty() && versions.insert(version).second) {
                        d.gameVersions.push_back(version);
                    }
                }
            }
            if (auto screenshots = m.find("screenshots"); screenshots != m.end() && screenshots->is_array()) {
                for (const json& shot : *screenshots) {
                    Image image;
                    image.thumb = blb::json_text(shot, "thumbnailUrl");
                    image.full = blb::json_text(shot, "url");
                    if (image.thumb.empty()) {
                        image.thumb = image.full;
                    }
                    image.title = blb::json_text(shot, "title");
                    image.description = blb::json_text(shot, "description");
                    d.gallery.push_back(std::move(image));
                }
            }
            if (auto authors = m.find("authors"); authors != m.end() && authors->is_array()) {
                std::string_view authorKey = I18n::trKey("downloads.projects.role_author");
                std::string authorRole(I18n::tr(authorKey));
                for (const json& author : *authors) {
                    Member member;
                    member.id = idText(author, "id");
                    member.name = blb::json_text(author, "name");
                    member.avatar = blb::json_text(author, "avatarUrl");
                    member.url = blb::json_text(author, "url");
                    member.role = authorRole;
                    d.members.push_back(std::move(member));
                    entry.memberRoleKeys.push_back(authorKey);
                }
            }
            d.membersLoaded = true;
            return entry;
        }

        void failDetail(const std::string& key, const std::string& error, std::string_view errorKey = {}) {
            auto found = details.find(key);
            if (found != details.end()) {
                found->second.detail.status = Status::Failed;
                found->second.errorKey = errorKey;
                found->second.detail.error = errorKey.empty() ? error : std::string(I18n::tr(errorKey));
                found->second.localeGeneration = I18n::generation();
            }
        }

        void fetchDetail(Source source, const std::string& id) {
            std::string key = keyOf(source, id);
            DetailEntry& entry = details[key];
            entry.detail.status = Status::Loading;
            entry.detail.error.clear();
            entry.detail.source = source;
            entry.detail.id = id;
            entry.errorKey = {};
            entry.localeGeneration = 0;
            auto failure = [key](const std::string& error) -> Continuation {
                return [key, error] { failDetail(key, error); };
            };
            if (source == Source::CurseForge) {
                tasks.run(
                        [key, id](blb::cancellation_token token) -> Continuation {
                            auto doc = CurseForge::call("/mods/" + blb::url_encode(id), std::string(), token);
                            if (!doc) {
                                std::string error = doc.err().message;
                                return [key, error] { failDetail(key, error); };
                            }
                            auto data = doc->find("data");
                            if (data == doc->end() || !data->is_object()) {
                                return [key] {
                                    failDetail(key, {}, I18n::trKey("downloads.projects.curseforge_not_found"));
                                };
                            }
                            DetailEntry d = curseDetail(*data);
                            auto description = CurseForge::call("/mods/" + blb::url_encode(id) + "/description",
                                                                std::string(), token);
                            if (description) {
                                d.detail.body = blb::json_text(*description, "data");
                                d.detail.html = true;
                            }
                            d.detail.bodyLoaded = true;
                            return [key, d = std::move(d)]() mutable { details[key] = std::move(d); };
                        },
                        failure);
                return;
            }
            tasks.run(
                    [key, id](blb::cancellation_token token) -> Continuation {
                        auto doc = Modrinth::api("/project/" + blb::url_encode(id), token);
                        if (!doc) {
                            std::string error = doc.err().message;
                            return [key, error] { failDetail(key, error); };
                        }
                        if (!doc->is_object()) {
                            return [key] { failDetail(key, {}, I18n::trKey("downloads.projects.modrinth_not_found")); };
                        }
                        DetailEntry d = modrinthDetail(*doc);
                        return [key, d = std::move(d)]() mutable {
                            DetailEntry& slot = details[key];
                            std::vector<Member> members = std::move(slot.detail.members);
                            std::vector<std::string_view> memberRoleKeys = std::move(slot.memberRoleKeys);
                            bool loaded = slot.detail.membersLoaded;
                            slot = std::move(d);
                            slot.detail.members = std::move(members);
                            slot.memberRoleKeys = std::move(memberRoleKeys);
                            slot.detail.membersLoaded = loaded;
                            slot.localeGeneration = 0;
                        };
                    },
                    failure);
            tasks.run(
                    [key, id](blb::cancellation_token token) -> Continuation {
                        auto members = Modrinth::api("/project/" + blb::url_encode(id) + "/members", token);
                        auto organization = Modrinth::fetchJson(
                                "https://api.modrinth.com/v3/project/" + blb::url_encode(id) + "/organization", token);
                        auto parsed =
                                modrinthMembers(members ? *members : json(), organization ? *organization : json());
                        return [key, list = std::move(parsed.first), roleKeys = std::move(parsed.second)]() mutable {
                            auto it = details.find(key);
                            if (it == details.end()) {
                                return;
                            }
                            it->second.detail.members = std::move(list);
                            it->second.memberRoleKeys = std::move(roleKeys);
                            it->second.detail.membersLoaded = true;
                            it->second.localeGeneration = 0;
                        };
                    },
                    [key](const std::string&) -> Continuation {
                        return [key] {
                            if (auto it = details.find(key); it != details.end()) {
                                it->second.detail.membersLoaded = true;
                            }
                        };
                    });
        }

        void fetchBriefs(Source source) {
            std::vector<std::string> ids;
            for (const std::string& id : wanted[(int) source]) {
                if (ids.size() >= BRIEF_BATCH) {
                    break;
                }
                ids.push_back(id);
            }
            for (const std::string& id : ids) {
                wanted[(int) source].erase(id);
                asked[(int) source].insert(id);
            }
            if (ids.empty()) {
                return;
            }
            fetching[(int) source] = true;
            tasks.run(
                    [source, ids](blb::cancellation_token token) -> Continuation {
                        std::vector<Brief> found;
                        if (source == Source::CurseForge) {
                            auto hits = CurseForge::fetchProjects(ids, token);
                            if (hits) {
                                for (const Addons::Hit& hit : *hits) {
                                    found.push_back(Brief{hit.id, hit.slug, hit.title, hit.iconUrl, Kind::Mod});
                                }
                            }
                        } else {
                            auto doc = Modrinth::api("/projects?ids=" + blb::url_encode(json(ids).dump()), token);
                            if (doc && doc->is_array()) {
                                for (const json& p : *doc) {
                                    found.push_back(Brief{blb::json_text(p, "id"), blb::json_text(p, "slug"),
                                                          blb::json_text(p, "title"), blb::json_text(p, "icon_url"),
                                                          Modrinth::kindOf(blb::json_text(p, "project_type"))});
                                }
                            }
                        }
                        return [source, found = std::move(found)] {
                            fetching[(int) source] = false;
                            for (const Brief& brief : found) {
                                remember(source, brief);
                            }
                        };
                    },
                    [source](const std::string&) -> Continuation {
                        return [source] { fetching[(int) source] = false; };
                    });
        }

        void fetchChangelog(const Addons::Version& version) {
            std::string key = keyOf(version.source, version.id);
            changelogs[key].status = Status::Loading;
            std::string projectId = version.projectId;
            std::string fileId = version.id;
            tasks.run(
                    [key, projectId, fileId](blb::cancellation_token token) -> Continuation {
                        auto doc = CurseForge::call("/mods/" + blb::url_encode(projectId) + "/files/" +
                                                            blb::url_encode(fileId) + "/changelog",
                                                    std::string(), token);
                        if (!doc) {
                            return [key] { changelogs[key].status = Status::Failed; };
                        }
                        std::string text = blb::json_text(*doc, "data");
                        return [key, text] {
                            Changelog& entry = changelogs[key];
                            entry.status = Status::Ready;
                            entry.text = text;
                            entry.html = true;
                        };
                    },
                    [key](const std::string&) -> Continuation {
                        return [key] { changelogs[key].status = Status::Failed; };
                    });
        }
    }

    const Detail& detail(Source source, const std::string& id) {
        std::string key = keyOf(source, id);
        detailUse.use(key);
        auto found = details.find(key);
        if (found == details.end()) {
            fetchDetail(source, id);
            found = details.find(key);
        }
        localizeDetail(found->second);
        return found->second.detail;
    }

    void refresh(Source source, const std::string& id) {
        auto found = details.find(keyOf(source, id));
        if (found == details.end() || found->second.detail.status != Status::Loading) {
            fetchDetail(source, id);
        }
    }

    const Brief* brief(Source source, const std::string& id) {
        if (id.empty()) {
            return nullptr;
        }
        auto found = briefs.find(keyOf(source, id));
        if (found != briefs.end()) {
            return &found->second;
        }
        if (!asked[(int) source].count(id)) {
            wanted[(int) source].insert(id);
        }
        return nullptr;
    }

    void remember(Source source, const Brief& brief) {
        if (brief.id.empty()) {
            return;
        }
        briefs[keyOf(source, brief.id)] = brief;
        if (!brief.slug.empty()) {
            briefs[keyOf(source, brief.slug)] = brief;
        }
    }

    const Changelog& changelog(const Addons::Version& version) {
        static Changelog none;
        if (version.source == Source::Modrinth) {
            none.status = Status::Ready;
            none.text = version.changelog;
            none.html = false;
            return none;
        }
        std::string key = keyOf(version.source, version.id);
        changelogUse.use(key);
        auto found = changelogs.find(key);
        if (found == changelogs.end()) {
            fetchChangelog(version);
            found = changelogs.find(key);
        }
        return found->second;
    }

    std::string licenseName(const std::string& id, const std::string& name) {
        if (!name.empty() && name != "Custom") {
            return name;
        }
        std::string text = id;
        const std::string prefix = "LicenseRef-";
        if (text.rfind(prefix, 0) == 0) {
            text = text.substr(prefix.size());
            std::replace(text.begin(), text.end(), '-', ' ');
        }
        if (text.empty() || blb::to_lower(text) == "unknown") {
            return std::string();
        }
        if (text == "All Rights Reserved") {
            return std::string(I18n::tr("downloads.projects.license_arr"));
        }
        return text;
    }

    void poll() {
        tasks.poll();
        for (Source source : {Source::Modrinth, Source::CurseForge}) {
            if (!fetching[(int) source] && !wanted[(int) source].empty()) {
                fetchBriefs(source);
            }
        }
        detailUse.trim(details, KEPT_DETAILS, [](const DetailEntry& e) { return e.detail.status != Status::Loading; });
        changelogUse.trim(changelogs, KEPT_CHANGELOGS, [](const Changelog& c) { return c.status != Status::Loading; });
    }

    void shutdown() {
        tasks.stop();
    }
}
