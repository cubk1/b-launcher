#pragma once

#include "app/downloads/Addons.h"
#include "app/downloads/Mcmod.h"
#include "app/downloads/ProjectBrowser.h"
#include "ui/imgui/panel/UiPageTransition.h"
#include "ui/imgui/screens/downloads/DownloadsParts.h"
#include "ui/imgui/screens/shell/Page.h"

#include <core/base/i18n.hpp>

#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

class Choice;

namespace DownloadsScreen::detail {

    using Addons::Kind;
    using Addons::Source;
    using DownloadsParts::Route;
    using DownloadsParts::View;

    inline constexpr float SIDE_MIN_W = 140.0f;
    inline constexpr float SIDE_MAX_W = 196.0f;
    inline constexpr float NAV_ITEM_H = 30.0f;
    inline constexpr float FILTER_PAD = 10.0f;
    inline constexpr float FILTER_H = FILTER_PAD * 2 + Page::FIELD_H * 2 + DownloadsParts::GAP;
    inline constexpr int VIEW_RESULTS = 0;
    inline constexpr int AGGREGATE_PAGE = 0;
    inline constexpr int CATALOG_PAGE = 1;
    inline constexpr int JAVA_PAGE = 2;
    inline constexpr int THEMES_PAGE = 3;

    inline constexpr const char* NAME_OWNER = "downloads#name";
    inline constexpr const char* ASK_OWNER = "downloads#ask";
    inline constexpr const char* PICKER = "downloads#instancePicker";
    inline constexpr const char* ANY_VERSION_OPTION = "*";
    inline constexpr const char* ANY_LOADER_OPTION = "*";

    struct KindInfo {
        Kind kind;
        const char* id;
        I18n::key_id labelKey;
        int glyph;
    };

    inline constexpr KindInfo KINDS[] = {
            {Kind::Mod, "mod", I18n::key("ui.downloads.kind.mod"), 0xf12e},
            {Kind::Modpack, "modpack", I18n::key("ui.downloads.kind.modpack"), 0xf187},
            {Kind::ResourcePack, "resourcepack", I18n::key("ui.downloads.kind.resourcepack"), 0xf5fd},
            {Kind::Shader, "shader", I18n::key("ui.downloads.kind.shader"), 0xf185},
            {Kind::Datapack, "datapack", I18n::key("ui.downloads.kind.datapack"), 0xf1c0},
            {Kind::World, "world", I18n::key("ui.downloads.kind.world"), 0xf279},
    };

    enum class Side { Aggregate, Catalog, Java, Themes };

    struct RouteOp {
        bool pop = false;
        Route route;
    };

    struct Tab {
        bool ready = false;
        std::string target;
        Addons::Query query;
        std::string typed;
        ProjectBrowser::Merged shown;
        std::vector<Route> routes;
        std::string versionFilter;
        std::string loaderFilter;
        std::set<std::string> folded;
        std::vector<std::string> chosen;
        std::vector<ProjectBrowser::MergedHit> picked;
    };

    struct State {
        PageTransition views{VIEW_RESULTS};
        Side side = Side::Aggregate;
        Addons::Query query;
        std::string typed;
        std::string target;
        std::string skippedTarget;
        bool pickedTarget = false;
        bool started = false;
        bool followed = false;
        ProjectBrowser::Merged shown;
        std::vector<std::string> chosen = {"Modrinth", "CurseForge"};
        bool sourcesRestored = false;
        std::vector<Route> routes;
        bool drawingRoute = false;
        std::vector<RouteOp> pendingRouteOps;
        std::string versionFilter;
        std::string loaderFilter;
        std::set<std::string> folded;
        std::vector<ProjectBrowser::MergedHit> picked;
        PageTransition sourceViews{AGGREGATE_PAGE};
        std::map<int, Tab> kindTabs;
        std::string pendingSlug;
        Kind pendingKind = Kind::Mod;
        Mcmod::Ref pendingMcmod;
        std::string pendingUrl;
    };

    extern State state;

    // DownloadsScreen.cpp
    float sideW();
    float mainX();
    float mainW();
    std::string fitEnd(const std::string& text, float available, float size);
    float tag(const std::string& text, float x, float centreY, float limit, uint32_t fill, uint32_t ink);
    void select(const std::string& id, const std::shared_ptr<Choice>& choice, float x, float y, float w, bool blocked);
    void message(const std::string& text, uint32_t color, float top, float bottom, bool loading);
    void projectIcon(const std::string& url, float x, float y, float size, Kind kind);
    void progressRing(const std::string& id, float cx, float cy, float fraction);
    uint32_t loaderImage(const std::string& tag);
    void chooseTarget(const std::string& key);
    void instancePicker(float x, float y, float w, bool blocked);
    void instanceMenu(float x, float y, float menuY, float w);
    std::shared_ptr<Choice> versionChoice(const std::string& id, std::string* value, bool resetsPage);
    void pushRoute(const Route& route);
    void popRoute();
    void openFound(const ProjectBrowser::Found& found, Kind kind);
    void openProject(const ProjectBrowser::MergedHit& merged);
    void openSlug(Source from, Kind kind, const std::string& slug);

    // DownloadsAggregate.cpp
    void aggregateView(bool covered);

    // DownloadsFilters.cpp
    void restoreSources();
    std::vector<std::string>& chosenNames();
    std::vector<Source> chosenSources();
    bool hasLoaders();
    Addons::Query queryFor(Source from, const Addons::Query& base);
    void filters(float y, int total, bool counted, bool blocked);
    void followTyping();
    float catalogGroups(float y, float top, float bottom, bool blocked);
    float filterHeight();

    // DownloadsCatalog.cpp
    bool projectRow(const std::string& id, const Addons::Hit& hit, Kind kind, Source from, float x, float y, float w,
                    int index, int count, bool blocked, const ProjectBrowser::MergedHit* merged = nullptr,
                    bool selected = false);
    void resultsView(bool covered);
}
