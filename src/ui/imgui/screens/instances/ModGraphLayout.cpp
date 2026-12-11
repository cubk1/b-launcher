#include "ui/imgui/screens/instances/ModGraphInternal.h"
#include "app/downloads/Addons.h"
#include "app/downloads/ModNames.h"
#include "app/instances/ModManager.h"
#include "app/instances/Mods.h"

#include <core/base/fs.hpp>
#include <core/base/strings.hpp>
#include <core/modpack/mods.hpp>

#include <nlohmann/json.hpp>

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace ModGraph::detail {

    namespace blb = b_launcher_base;

    namespace {
        constexpr int ROWS_PREFERRED = 8;
        constexpr float MARGIN = 40.0f;
        const char* const BUILTIN[] = {"minecraft", "java",     "fabricloader", "fabric-loader", "quilt_loader",
                                       "forge",     "neoforge", "javafml",      "lowcodefml",    "mixinextras"};

        std::filesystem::path layoutFile(const Instances::Entry& entry) {
            return entry.info.directory / "blb-modgraph.json";
        }

        float headerOf(const Cluster& cluster) {
            return cluster.hub >= 0 ? NODE_H : TITLE_H;
        }

        int laneCount(size_t count) {
            return std::max(2, (int) std::lround(std::sqrt((double) count * LANE_STEP * ROW_STEP * 1.7) / LANE_STEP));
        }

        void measure(Cluster& cluster, int lanes) {
            int members = (int) cluster.members.size();
            cluster.lanes = std::clamp((members + ROWS_PREFERRED - 1) / ROWS_PREFERRED, 1, lanes);
            cluster.rows = members == 0 ? 0 : (members + cluster.lanes - 1) / cluster.lanes;
            cluster.w = (float) cluster.lanes * LANE_STEP - CLUSTER_GAP;
            cluster.h = PAD + headerOf(cluster) +
                    (cluster.rows > 0 ? HEADER_GAP + (float) cluster.rows * ROW_STEP - (ROW_STEP - NODE_H) : 0.0f) +
                    PAD;
        }

        void pack(View& view, std::vector<Cluster>& clusters, const std::vector<size_t>& order, int lanes) {
            std::vector<float> sky((size_t) lanes, 0.0f);
            for (size_t index : order) {
                Cluster& cluster = clusters[index];
                int start = 0;
                float top = -1.0f;
                for (int s = 0; s + cluster.lanes <= lanes; s++) {
                    float highest = 0.0f;
                    for (int j = 0; j < cluster.lanes; j++) {
                        highest = std::max(highest, sky[(size_t) (s + j)]);
                    }
                    if (top < 0.0f || highest < top - 0.5f) {
                        top = highest;
                        start = s;
                    }
                }
                cluster.x = (float) start * LANE_STEP;
                cluster.y = top;
                for (int j = 0; j < cluster.lanes; j++) {
                    sky[(size_t) (start + j)] = top + cluster.h + CLUSTER_GAP;
                }
                auto moved = view.moved.find(cluster.id);
                if (moved != view.moved.end()) {
                    cluster.x = moved->second.first;
                    cluster.y = moved->second.second;
                }
            }
            view.clusters = std::move(clusters);
            place(view);
        }

        void group(View& view) {
            std::vector<Node>& nodes = view.nodes;
            size_t count = nodes.size();
            std::vector<std::vector<int>> deps(count);
            std::vector<std::vector<int>> users(count);
            for (const Edge& edge : view.edges) {
                if (edge.required) {
                    deps[(size_t) edge.to].push_back(edge.from);
                    users[(size_t) edge.from].push_back(edge.to);
                }
            }
            std::vector<bool> hub(count, false);
            for (size_t i = 0; i < count; i++) {
                nodes[i].dependents = (int) users[i].size();
                hub[i] = missing(nodes[i]) ? !users[i].empty() : users[i].size() >= 2;
            }
            auto lower = [&nodes](int index) { return blb::to_lower(nameOf(nodes[(size_t) index])); };
            std::vector<int> owner(count, -2);
            for (size_t i = 0; i < count; i++) {
                if (hub[i]) {
                    owner[i] = (int) i;
                    continue;
                }
                int best = -1;
                for (int dependency : deps[i]) {
                    if (!hub[(size_t) dependency]) {
                        continue;
                    }
                    if (best < 0 || users[(size_t) dependency].size() < users[(size_t) best].size() ||
                        (users[(size_t) dependency].size() == users[(size_t) best].size() &&
                         lower(dependency) < lower(best))) {
                        best = dependency;
                    }
                }
                if (best >= 0) {
                    owner[i] = best;
                }
            }
            std::function<int(int)> resolve = [&](int index) -> int {
                if (owner[(size_t) index] != -2) {
                    return owner[(size_t) index];
                }
                owner[(size_t) index] = -1;
                if (users[(size_t) index].size() == 1) {
                    owner[(size_t) index] = resolve(users[(size_t) index].front());
                }
                return owner[(size_t) index];
            };
            for (size_t i = 0; i < count; i++) {
                resolve((int) i);
            }

            std::vector<Cluster> clusters;
            std::map<int, size_t> byHub;
            for (size_t i = 0; i < count; i++) {
                if (hub[i]) {
                    Cluster cluster;
                    cluster.id = "hub:" + nodes[i].id;
                    cluster.hub = (int) i;
                    byHub[(int) i] = clusters.size();
                    nodes[i].cluster = (int) clusters.size();
                    clusters.push_back(std::move(cluster));
                }
            }
            for (size_t i = 0; i < count; i++) {
                auto foundPin = view.pinned.find(nodes[i].id);
                if (hub[i] && foundPin != view.pinned.end()) {
                    view.moved["hub:" + nodes[i].id] = {foundPin->second.first - PAD, foundPin->second.second - PAD};
                    view.pinned.erase(foundPin);
                }
            }
            int loose = -1;
            for (size_t i = 0; i < count; i++) {
                if (hub[i]) {
                    continue;
                }
                if (view.pinned.count(nodes[i].id) != 0) {
                    nodes[i].cluster = -1;
                    continue;
                }
                size_t target;
                if (owner[i] >= 0) {
                    target = byHub[owner[i]];
                } else {
                    if (loose < 0) {
                        Cluster cluster;
                        cluster.id = "loose";
                        loose = (int) clusters.size();
                        clusters.push_back(std::move(cluster));
                    }
                    target = (size_t) loose;
                }
                nodes[i].cluster = (int) target;
                clusters[target].members.push_back((int) i);
            }
            for (Cluster& cluster : clusters) {
                auto keyOf = [&](int index) {
                    const std::vector<int>& using_ = users[(size_t) index];
                    if (using_.size() == 1 && using_.front() != cluster.hub &&
                        nodes[(size_t) using_.front()].cluster == nodes[(size_t) index].cluster) {
                        return lower(using_.front()) + "\x01" + lower(index);
                    }
                    return lower(index);
                };
                std::vector<std::pair<std::string, int>> keyed;
                for (int member : cluster.members) {
                    keyed.push_back({keyOf(member), member});
                }
                std::sort(keyed.begin(), keyed.end());
                for (size_t k = 0; k < keyed.size(); k++) {
                    cluster.members[k] = keyed[k].second;
                }
            }

            int lanes = laneCount(count);
            for (Cluster& cluster : clusters) {
                measure(cluster, lanes);
            }
            std::vector<size_t> order(clusters.size());
            for (size_t i = 0; i < order.size(); i++) {
                order[i] = i;
            }
            auto rank = [&](size_t index) {
                const Cluster& cluster = clusters[index];
                if (cluster.hub < 0) {
                    return 2;
                }
                return missing(nodes[(size_t) cluster.hub]) ? 0 : 1;
            };
            std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
                if (rank(a) != rank(b)) {
                    return rank(a) < rank(b);
                }
                if (clusters[a].members.size() != clusters[b].members.size()) {
                    return clusters[a].members.size() > clusters[b].members.size();
                }
                return clusters[a].hub >= 0 && clusters[b].hub >= 0 && lower(clusters[a].hub) < lower(clusters[b].hub);
            });
            pack(view, clusters, order, lanes);
        }

        void arrange(View& view) {
            std::vector<Cluster> clusters;
            std::map<std::string, size_t> byGroup;
            for (size_t i = 0; i < view.nodes.size(); i++) {
                const Item* item = itemOf(view.nodes[i]);
                std::string name = item != nullptr ? item->group : std::string();
                auto found = byGroup.find(name);
                if (found == byGroup.end()) {
                    Cluster cluster;
                    cluster.id = "group:" + name;
                    cluster.title = name;
                    found = byGroup.emplace(name, clusters.size()).first;
                    clusters.push_back(std::move(cluster));
                }
                Cluster& cluster = clusters[found->second];
                view.nodes[i].cluster = (int) found->second;
                if (item != nullptr && item->head && cluster.hub < 0) {
                    cluster.hub = (int) i;
                    cluster.title.clear();
                } else {
                    cluster.members.push_back((int) i);
                }
            }
            for (Node& node : view.nodes) {
                node.dependents = 0;
            }
            for (const Edge& edge : view.edges) {
                if (edge.link == Link::Required || edge.link == Link::Optional) {
                    view.nodes[(size_t) edge.from].dependents++;
                }
            }
            int lanes = laneCount(view.nodes.size());
            std::vector<size_t> order(clusters.size());
            for (size_t i = 0; i < clusters.size(); i++) {
                measure(clusters[i], lanes);
                order[i] = i;
            }
            pack(view, clusters, order, lanes);
        }
    }

    void touch(View& view) {
        view.dirty = true;
        view.changedAt = ImGui::GetTime();
    }

    void load(View& view, const Instances::Entry& entry) {
        view.loaded = true;
        auto text = blb::fs::read_file(layoutFile(entry));
        if (!text) {
            return;
        }
        nlohmann::json doc = nlohmann::json::parse(*text, nullptr, false);
        if (!doc.is_object()) {
            return;
        }
        auto read = [&doc](const char* name, std::map<std::string, std::pair<float, float>>& into) {
            auto found = doc.find(name);
            if (found == doc.end() || !found->is_object()) {
                return;
            }
            for (auto it = found->begin(); it != found->end(); ++it) {
                const nlohmann::json& value = it.value();
                if (value.is_array() && value.size() == 2 && value[0].is_number() && value[1].is_number()) {
                    into[it.key()] = {value[0].get<float>(), value[1].get<float>()};
                }
            }
        };
        read("clusters", view.moved);
        read("pinned", view.pinned);
        auto camera = doc.find("camera");
        if (camera != doc.end() && camera->is_array() && camera->size() == 3 && (*camera)[0].is_number() &&
            (*camera)[1].is_number() && (*camera)[2].is_number()) {
            view.panX = view.panTargetX = (*camera)[0].get<float>();
            view.panY = view.panTargetY = (*camera)[1].get<float>();
            view.zoom = view.zoomTarget = std::clamp((*camera)[2].get<float>(), ZOOM_MIN, ZOOM_MAX);
            view.fitted = true;
        }
        view.lastPanX = view.panTargetX;
        view.lastPanY = view.panTargetY;
        view.lastZoom = view.zoomTarget;
    }

    void save(View& view, const Instances::Entry& entry) {
        auto write = [](const std::map<std::string, std::pair<float, float>>& from) {
            nlohmann::json out = nlohmann::json::object();
            for (const auto& item : from) {
                out[item.first] = nlohmann::json::array({item.second.first, item.second.second});
            }
            return out;
        };
        nlohmann::json doc = nlohmann::json::object();
        doc["clusters"] = write(view.moved);
        doc["pinned"] = write(view.pinned);
        doc["camera"] = nlohmann::json::array({view.panTargetX, view.panTargetY, view.zoomTarget});
        (void) blb::fs::write_file_atomic(layoutFile(entry), doc.dump());
        view.dirty = false;
    }

    std::string stemOf(const std::filesystem::path& file) {
        std::filesystem::path base = blb::modpack::is_disabled_file(file) ? file.stem() : file.filename();
        return blb::to_lower(blb::path_to_utf8(base));
    }

    std::string nameOf(const Node& node) {
        if (node.kind == Kind::Missing && !node.projectId.empty()) {
            return ModManager::title(node.projectId);
        }
        return node.name;
    }

    std::string signatureOf(const std::string& key, const Mods::List& list) {
        std::string out = std::to_string(list.serial);
        for (const ModManager::Change& change : ModManager::changes(key)) {
            out += "|" + stemOf(change.file) + "#" + change.projectId + "#" + change.target.id;
        }
        int identified = 0;
        for (const Mods::Mod& mod : list.mods) {
            identified += ModManager::remote(mod) != nullptr ? 1 : 0;
        }
        return out + "|" + std::to_string(identified) + "|" + std::to_string(ModManager::metadataRevision()) + "|" +
                std::to_string(ModNames::revision());
    }

    void place(View& view) {
        for (Cluster& cluster : view.clusters) {
            float header = headerOf(cluster);
            if (cluster.hub >= 0) {
                view.nodes[(size_t) cluster.hub].x = cluster.x + PAD;
                view.nodes[(size_t) cluster.hub].y = cluster.y + PAD;
            }
            for (size_t k = 0; k < cluster.members.size(); k++) {
                Node& node = view.nodes[(size_t) cluster.members[k]];
                size_t column = k / (size_t) cluster.rows;
                size_t row = k % (size_t) cluster.rows;
                node.x = cluster.x + PAD + (float) column * LANE_STEP;
                node.y = cluster.y + PAD + header + HEADER_GAP + (float) row * ROW_STEP;
            }
        }
        for (Node& node : view.nodes) {
            auto foundPin = view.pinned.find(node.id);
            if (foundPin != view.pinned.end() && node.cluster < 0) {
                node.x = foundPin->second.first;
                node.y = foundPin->second.second;
            }
        }
    }

    void buildModel(const Model& source, View& view) {
        std::vector<Node> nodes;
        std::vector<Edge> edges;
        std::map<std::string, int> byId;
        for (size_t i = 0; i < source.items.size(); i++) {
            const Item& item = source.items[i];
            if (item.id.empty() || byId.count(item.id) != 0) {
                continue;
            }
            Node node;
            node.id = item.id;
            node.kind = Kind::Remote;
            node.item = (int) i;
            node.name = item.name;
            byId[item.id] = (int) nodes.size();
            nodes.push_back(std::move(node));
        }
        std::set<std::pair<int, int>> seen;
        for (const Relation& relation : source.relations) {
            auto from = byId.find(relation.from);
            auto to = byId.find(relation.to);
            if (from == byId.end() || to == byId.end() || from->second == to->second ||
                !seen.insert({from->second, to->second}).second) {
                continue;
            }
            edges.push_back(Edge{from->second, to->second, relation.link == Link::Required, relation.link});
        }
        view.nodes = std::move(nodes);
        view.edges = std::move(edges);
        if (source.grouped) {
            arrange(view);
        } else {
            group(view);
        }
        view.dragCluster = -1;
    }

    void build(const std::string& key, const Mods::List& list, View& view) {
        std::vector<Node> nodes;
        std::vector<Edge> edges;
        std::map<std::string, int> byModId;
        std::map<std::string, int> byProject;
        std::map<std::string, int> missingById;
        std::set<std::pair<int, int>> seen;
        std::set<std::string> builtin(std::begin(BUILTIN), std::end(BUILTIN));

        auto claim = [&](const std::string& id, int index) {
            if (!id.empty()) {
                byModId.emplace(id, index);
            }
        };
        for (size_t i = 0; i < list.mods.size(); i++) {
            const Mods::Mod& mod = list.mods[i];
            Node node;
            node.id = "file:" + stemOf(mod.info.file);
            node.mod = (int) i;
            node.name = ModManager::displayName(mod);
            int index = (int) nodes.size();
            if (const ModManager::Remote* remote = ModManager::remote(mod)) {
                node.projectId = remote->projectId;
            }
            for (Addons::Source source : {Addons::Source::Modrinth, Addons::Source::CurseForge}) {
                if (const ModManager::Remote* remote = ModManager::remote(mod, source)) {
                    byProject.emplace(remote->projectId, index);
                }
            }
            nodes.push_back(std::move(node));
            claim(mod.info.id, index);
            for (const std::string& provided : mod.info.provides) {
                claim(provided, index);
            }
        }
        size_t locals = nodes.size();
        for (const ModManager::Change& change : ModManager::changes(key)) {
            if (!change.file.empty()) {
                continue;
            }
            Node node;
            node.id = "add:" + change.projectId;
            node.kind = Kind::Added;
            node.name = change.name;
            node.projectId = change.projectId;
            int index = (int) nodes.size();
            nodes.push_back(std::move(node));
            byProject.emplace(change.projectId, index);
            if (const ModManager::Project* project = ModManager::project(change.projectId)) {
                std::string underscored = project->slug;
                std::replace(underscored.begin(), underscored.end(), '-', '_');
                claim(project->slug, index);
                claim(underscored, index);
            }
        }
        auto absent = [&](const std::string& id, const std::string& name, const std::string& projectId) {
            auto found = missingById.find(id);
            if (found != missingById.end()) {
                return found->second;
            }
            Node node;
            node.id = "missing:" + id;
            node.kind = Kind::Missing;
            node.name = name;
            node.projectId = projectId;
            int index = (int) nodes.size();
            nodes.push_back(std::move(node));
            missingById[id] = index;
            return index;
        };
        auto link = [&](int from, int to, bool required) {
            if (from == to || !seen.insert({from, to}).second) {
                return;
            }
            edges.push_back(Edge{from, to, required});
        };
        for (size_t n = 0; n < locals; n++) {
            const Mods::Mod& mod = list.mods[(size_t) nodes[n].mod];
            for (const blb::modpack::mod_dependency& dependency : mod.info.dependencies) {
                if (dependency.id.empty() || builtin.count(dependency.id) != 0) {
                    continue;
                }
                auto found = byModId.find(dependency.id);
                if (found != byModId.end()) {
                    link(found->second, (int) n, dependency.required);
                } else if (dependency.required) {
                    link(absent("id:" + dependency.id, dependency.id, {}), (int) n, true);
                }
            }
        }
        for (const ModManager::Change& change : ModManager::changes(key)) {
            std::string wanted = change.file.empty() ? "add:" + change.projectId : "file:" + stemOf(change.file);
            int target = -1;
            for (size_t i = 0; i < nodes.size(); i++) {
                if (nodes[i].id == wanted) {
                    target = (int) i;
                    break;
                }
            }
            if (target < 0) {
                continue;
            }
            for (const Addons::Dependency& dependency : change.target.dependencies) {
                if (!dependency.required || dependency.incompatible) {
                    continue;
                }
                std::string projectId = ModManager::dependencyProject(dependency);
                if (projectId.empty()) {
                    continue;
                }
                auto found = byProject.find(projectId);
                if (found != byProject.end()) {
                    link(found->second, target, true);
                    continue;
                }
                const ModManager::Project* project = ModManager::project(projectId);
                if (project == nullptr) {
                    continue;
                }
                std::string underscored = project->slug;
                std::replace(underscored.begin(), underscored.end(), '-', '_');
                auto bySlug = byModId.find(project->slug);
                if (bySlug == byModId.end()) {
                    bySlug = byModId.find(underscored);
                }
                if (!project->slug.empty() && bySlug != byModId.end()) {
                    link(bySlug->second, target, true);
                } else {
                    link(absent("project:" + projectId, {}, projectId), target, true);
                }
            }
        }
        view.nodes = std::move(nodes);
        view.edges = std::move(edges);
        for (auto it = view.pending.begin(); it != view.pending.end();) {
            bool arrived = std::any_of(view.nodes.begin(), view.nodes.end(),
                                       [&it](const Node& node) { return node.id == it->id; });
            if (arrived) {
                view.pinned[it->id] = {it->x, it->y};
                touch(view);
                it = view.pending.erase(it);
            } else {
                ++it;
            }
        }
        group(view);
        view.dragCluster = -1;
    }

    void fit(View& view, float offsetX, float offsetY, float w, float h, bool instant) {
        if (view.clusters.empty()) {
            return;
        }
        float minX = view.clusters.front().x;
        float minY = view.clusters.front().y;
        float maxX = minX;
        float maxY = minY;
        for (const Cluster& cluster : view.clusters) {
            minX = std::min(minX, cluster.x);
            minY = std::min(minY, cluster.y);
            maxX = std::max(maxX, cluster.x + cluster.w);
            maxY = std::max(maxY, cluster.y + cluster.h);
        }
        float spanW = maxX - minX;
        float spanH = maxY - minY;
        float zoom = std::min((w - 2.0f * MARGIN) / spanW, (h - 2.0f * MARGIN) / spanH);
        zoom = std::clamp(zoom, ZOOM_MIN, 1.0f);
        view.zoomTarget = zoom;
        view.panTargetX = spanW * zoom > w - 2.0f * MARGIN ? offsetX + MARGIN - minX * zoom
                                                           : offsetX + (w - spanW * zoom) * 0.5f - minX * zoom;
        view.panTargetY = spanH * zoom > h - 2.0f * MARGIN ? offsetY + MARGIN - minY * zoom
                                                           : offsetY + (h - spanH * zoom) * 0.5f - minY * zoom;
        if (instant) {
            view.zoom = view.zoomTarget;
            view.panX = view.panTargetX;
            view.panY = view.panTargetY;
        }
    }

    void zoomAt(View& view, float level, float x, float y) {
        level = std::clamp(level, ZOOM_MIN, ZOOM_MAX);
        float worldX = (x - view.panTargetX) / view.zoomTarget;
        float worldY = (y - view.panTargetY) / view.zoomTarget;
        view.zoomTarget = level;
        view.panTargetX = x - worldX * level;
        view.panTargetY = y - worldY * level;
    }

}
