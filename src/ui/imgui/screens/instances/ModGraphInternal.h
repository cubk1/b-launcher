#pragma once

#include "app/instances/Instances.h"
#include "app/instances/Mods.h"
#include "ui/imgui/screens/instances/ModGraph.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace ModGraph::detail {

    inline constexpr float NODE_W = 210.0f;
    inline constexpr float NODE_H = 38.0f;
    inline constexpr float PAD = 10.0f;
    inline constexpr float CLUSTER_GAP = 22.0f;
    inline constexpr float LANE_STEP = NODE_W + 2.0f * PAD + CLUSTER_GAP;
    inline constexpr float ROW_STEP = NODE_H + 10.0f;
    inline constexpr float HEADER_GAP = 12.0f;
    inline constexpr float TITLE_H = 24.0f;
    inline constexpr float ZOOM_MIN = 0.25f;
    inline constexpr float ZOOM_MAX = 2.0f;
    inline constexpr float CARD_W = 340.0f;
    inline constexpr float CARD_HEAD = 46.0f;
    inline constexpr float CARD_MIN_W = 260.0f;
    inline constexpr float CARD_MIN_H = 150.0f;

    enum class Kind { Local, Added, Missing, Remote };

    struct Node {
        std::string id;
        Kind kind = Kind::Local;
        int mod = -1;
        int item = -1;
        std::string name;
        std::string projectId;
        float x = 0.0f;
        float y = 0.0f;
        int cluster = -1;
        int dependents = 0;
    };

    struct Edge {
        int from = 0;
        int to = 0;
        bool required = true;
        Link link = Link::Required;
    };

    struct Cluster {
        std::string id;
        std::string title;
        int hub = -1;
        std::vector<int> members;
        int lanes = 1;
        int rows = 0;
        float x = 0.0f;
        float y = 0.0f;
        float w = 0.0f;
        float h = 0.0f;
    };

    struct Pending {
        std::string id;
        std::string name;
        float x = 0.0f;
        float y = 0.0f;
        double since = 0.0;
    };

    // Where the detail card of a node sits while it is open, in screen space. Never written to the layout file.
    struct Card {
        bool pinned = false;
        bool sized = false;
        float x = 0.0f;
        float y = 0.0f;
        float w = CARD_W;
        float h = 0.0f;
        int grip = 0;
        float grabX = 0.0f;
        float grabY = 0.0f;
        float fromX = 0.0f;
        float fromY = 0.0f;
        float fromW = 0.0f;
        float fromH = 0.0f;
        float scroll = 0.0f;
    };

    struct View {
        std::string signature;
        std::map<std::string, std::pair<float, float>> pinned;
        std::vector<Pending> pending;
        float originX = 0.0f;
        float originY = 0.0f;
        int dragNode = -1;
        bool loaded = false;
        bool dirty = false;
        double changedAt = 0.0;
        float lastPanX = 0.0f;
        float lastPanY = 0.0f;
        float lastZoom = 0.0f;
        std::vector<Node> nodes;
        std::vector<Edge> edges;
        std::vector<Cluster> clusters;
        std::map<std::string, std::pair<float, float>> moved;
        bool fitted = false;
        float panX = 0.0f;
        float panY = 0.0f;
        float zoom = 1.0f;
        float panTargetX = 0.0f;
        float panTargetY = 0.0f;
        float zoomTarget = 1.0f;
        std::string selected;
        std::string expanded;
        bool picking = false;
        bool pickNext = false;
        std::string lastQuery;
        int dragCluster = -1;
        bool panning = false;
        bool dragged = false;
        float pressX = 0.0f;
        float pressY = 0.0f;
        float lastX = 0.0f;
        float lastY = 0.0f;
        double lastPress = -1.0;
        std::string lastPressed;
        bool touched = false;
        Card card;
    };

    struct Detail {
        std::vector<std::string> about;
        std::vector<std::pair<std::string, std::string>> rows;
        bool toggle = false;
        bool buttons = false;
        float height = 0.0f;
    };

    extern std::map<std::string, View> views;
    extern const Model* model;
    extern bool movable;

    // Implemented in ModGraph.cpp
    const Item* itemOf(const Node& node);
    bool missing(const Node& node);
    bool openable(const Node& node);
    uint32_t withAlpha(uint32_t rgba, float alpha);
    void roundIcon(uint32_t texture, float x, float y, float size, float radius);

    // Implemented in ModGraphLayout.cpp
    std::string stemOf(const std::filesystem::path& file);
    std::string nameOf(const Node& node);
    std::string signatureOf(const std::string& key, const Mods::List& list);
    void touch(View& view);
    void load(View& view, const Instances::Entry& entry);
    void save(View& view, const Instances::Entry& entry);
    void place(View& view);
    void buildModel(const Model& source, View& view);
    void build(const std::string& key, const Mods::List& list, View& view);
    void fit(View& view, float offsetX, float offsetY, float w, float h, bool instant);
    void zoomAt(View& view, float level, float x, float y);

    // Implemented in ModGraphCard.cpp
    Detail detailOf(const Mods::List& list, const View& view, int focus, float width, float maxHeight);
    float cardHeight(const Detail& info, const View& view, float pick, float limit);
    void detailCard(const std::string& key, const Mods::List& list, View& view, int focus, const Detail& info,
                    const Area& area, float reveal, float pick, bool blocked);
    void cardGestures(View& view, const Area& card, const Area& fitArea, bool resizable, bool blocked);

}
