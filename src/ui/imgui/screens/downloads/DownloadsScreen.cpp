#include "ui/imgui/screens/downloads/DownloadsScreen.h"
#include "ui/imgui/screens/downloads/AuthorPage.h"
#include "ui/imgui/screens/downloads/DownloadsScreenInternal.h"
#include "ui/imgui/screens/downloads/JavaPage.h"
#include "ui/imgui/screens/downloads/ProjectPage.h"
#include "ui/imgui/screens/downloads/ThemeCatalogPage.h"
#include "ui/imgui/screens/shell/Icons.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/Textures.h"
#include "app/downloads/CurseForge.h"
#include "app/instances/Instances.h"
#include "app/system/Catalog.h"
#include "app/system/Config.h"
#include "app/system/Platform.h"

#include "ui/imgui/menu/MenuItems.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/value/Bind.h"
#include "ui/imgui/widget/NavItemWidget.h"
#include "ui/imgui/widget/SelectWidget.h"

#include "imgui.h"

#include <core/base/i18n.hpp>
#include <core/installer/loader.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace DownloadsScreen {

    namespace detail {
        State state;
    }

    namespace {
        using namespace detail;

        constexpr float NAV_STEP = 32.0f;

        std::string pickingSource;

        bool detailShown() {
            return state.side != Side::Java && state.side != Side::Themes && !state.routes.empty();
        }

        void saveTarget() {
            Config::data()["downloadInstance"] = state.target;
            Config::save();
        }

        void followInstance() {
            if (Instances::find(state.target) == nullptr) {
                if (ProjectBrowser::usesInstance(state.query.kind)) {
                    state.query.gameVersion.clear();
                }
                if (state.query.kind == Kind::Mod) {
                    state.query.loaders.clear();
                }
                state.query.page = 0;
            }
            ProjectBrowser::followInstance(state.query, state.target);
            state.versionFilter = state.query.gameVersion;
            state.loaderFilter = state.query.loaders.size() == 1 ? state.query.loaders.front() : std::string();
        }

        bool suits(const std::string& key) {
            const Instances::Entry* entry = Instances::find(key);
            return entry != nullptr && (entry->info.modded() || state.query.kind == Kind::ResourcePack);
        }

        void enterWith(const std::string& key) {
            state.pickedTarget = false;
            state.skippedTarget = suits(key) ? std::string() : key;
            std::string chosenKey = state.skippedTarget.empty() ? key : std::string();
            if (chosenKey != state.target || !state.followed) {
                chooseTarget(chosenKey);
            }
        }

        void retarget() {
            if (state.pickedTarget) {
                return;
            }
            if (!state.target.empty() && Instances::find(state.target) != nullptr && !suits(state.target)) {
                state.skippedTarget = state.target;
                chooseTarget(std::string());
            } else if (state.target.empty() && suits(state.skippedTarget)) {
                std::string key = state.skippedTarget;
                state.skippedTarget.clear();
                chooseTarget(key);
            }
        }

        std::shared_ptr<ModeBinding> sourceInstances() {
            return std::make_shared<ModeBinding>(
                    "downloads#instances",
                    [] {
                        const Instances::Entry* entry = Instances::find(state.target);
                        return entry != nullptr && entry->source == pickingSource ? entry->info.id : std::string();
                    },
                    [](const std::string& id) {
                        state.pickedTarget = true;
                        chooseTarget(Instances::keyOf(pickingSource, id));
                    },
                    [] {
                        std::vector<std::string> ids;
                        for (const Instances::Entry& entry : Instances::list()) {
                            if (entry.source == pickingSource) {
                                ids.push_back(entry.info.id);
                            }
                        }
                        return ids;
                    });
        }

        std::vector<std::string> gameVersions(const std::string& keep) {
            std::vector<std::string> out = {ANY_VERSION_OPTION};
            for (const auto& version : Catalog::minecraft().list) {
                if (version.type == "release") {
                    out.push_back(version.id);
                }
            }
            if (!keep.empty() && std::find(out.begin(), out.end(), keep) == out.end()) {
                out.insert(out.begin() + 1, keep);
            }
            return out;
        }

        void keep(Tab& out) {
            out.ready = true;
            out.target = state.target;
            out.query = state.query;
            out.typed = state.typed;
            out.shown = state.shown;
            out.routes = state.routes;
            out.versionFilter = state.versionFilter;
            out.loaderFilter = state.loaderFilter;
            out.folded = state.folded;
            out.chosen = chosenNames();
            out.picked = state.picked;
        }

        void resume(const Tab& in) {
            state.query = in.query;
            state.typed = in.typed;
            state.shown = in.shown;
            state.routes = in.routes;
            state.versionFilter = in.versionFilter;
            state.loaderFilter = in.loaderFilter;
            state.folded = in.folded;
            state.chosen = in.chosen;
            state.picked = in.target == state.target ? in.picked : std::vector<ProjectBrowser::MergedHit>();
            state.views.page = (int) state.routes.size();
            if (in.target != state.target && ProjectBrowser::usesInstance(state.query.kind)) {
                followInstance();
                state.shown = ProjectBrowser::Merged();
            }
        }

        void stopEditing() {
            if (NewUi::textEditing == NAME_OWNER || NewUi::textEditing == ASK_OWNER) {
                NewUi::cancelTextEdit();
            }
        }

        void resetKind() {
            state.query.text.clear();
            state.query.page = 0;
            state.query.categories.clear();
            state.query.loaders.clear();
            state.query.gameVersion.clear();
            state.query.client = false;
            state.query.server = false;
            state.query.openSource = false;
            state.query.sort = Addons::Sort::Relevance;
            restoreSources();
            state.typed.clear();
            state.shown = ProjectBrowser::Merged();
            state.folded.clear();
            state.picked.clear();
            retarget();
            followInstance();
        }

        void switchKind(Kind kind) {
            if (state.side == Side::Catalog && state.query.kind == kind) {
                state.routes.clear();
                state.views.go(VIEW_RESULTS);
                return;
            }
            stopEditing();
            if (state.side == Side::Catalog) {
                keep(state.kindTabs[(int) state.query.kind]);
            }
            state.routes.clear();
            state.views.go(VIEW_RESULTS);
            state.side = Side::Catalog;
            state.sourceViews.go(CATALOG_PAGE);
            auto saved = state.kindTabs.find((int) kind);
            if (saved != state.kindTabs.end() && saved->second.ready) {
                resume(saved->second);
            } else {
                state.query.kind = kind;
                resetKind();
            }
        }

        void enterAggregate() {
            stopEditing();
            if (state.side == Side::Catalog) {
                keep(state.kindTabs[(int) state.query.kind]);
            }
            state.side = Side::Aggregate;
            state.routes.clear();
            state.views.go(VIEW_RESULTS);
            state.sourceViews.go(AGGREGATE_PAGE);
        }

        void enterJava() {
            stopEditing();
            if (state.side == Side::Catalog) {
                keep(state.kindTabs[(int) state.query.kind]);
            }
            state.side = Side::Java;
            state.routes.clear();
            state.views.go(VIEW_RESULTS);
            state.sourceViews.go(JAVA_PAGE);
        }

        void enterThemes() {
            stopEditing();
            if (state.side == Side::Catalog) {
                keep(state.kindTabs[(int) state.query.kind]);
            }
            state.side = Side::Themes;
            state.routes.clear();
            state.views.go(VIEW_RESULTS);
            state.sourceViews.go(THEMES_PAGE);
        }

        void sidePanel(bool covered) {
            float sw = sideW();
            float y = Page::top();
            NavItemWidget aggregate("downloads#aggregate", Ui::glyph(0xf002),
                                    std::string(I18n::tr("ui.panel.popup.search")));
            aggregate.selected(state.side == Side::Aggregate).bounds(Page::left(), y, sw, NAV_ITEM_H).block(covered);
            aggregate.paint();
            if (aggregate.pressed && (state.side != Side::Aggregate || state.views.page != VIEW_RESULTS)) {
                enterAggregate();
            }
            y += NAV_STEP;
            for (const KindInfo& info : KINDS) {
                NavItemWidget item(std::string("downloads#kind#") + info.id, Ui::glyph(info.glyph),
                                   std::string(I18n::tr(info.labelKey)));
                bool active = state.side == Side::Catalog && state.query.kind == info.kind;
                item.selected(active).bounds(Page::left(), y, sw, NAV_ITEM_H).block(covered);
                item.paint();
                if (item.pressed && (!active || state.views.page != VIEW_RESULTS)) {
                    switchKind(info.kind);
                }
                y += NAV_STEP;
            }
            NavItemWidget runtime("downloads#java", Ui::glyph(0xf0f4), "Java");
            runtime.selected(state.side == Side::Java).bounds(Page::left(), y, sw, NAV_ITEM_H).block(covered);
            runtime.paint();
            if (runtime.pressed && state.side != Side::Java) {
                enterJava();
            }
            y += NAV_STEP;
            NavItemWidget launcherThemes("downloads#themes", Ui::glyph(0xf1fc),
                                         std::string(I18n::tr("ui.downloads.nav.themes")));
            launcherThemes.selected(state.side == Side::Themes)
                    .bounds(Page::left(), y, sw, NAV_ITEM_H)
                    .block(covered);
            launcherThemes.paint();
            if (launcherThemes.pressed && state.side != Side::Themes) {
                enterThemes();
            }
            y += NAV_STEP;
            if (state.side != Side::Catalog) {
                return;
            }
            y += 4.0f;
            UiRender::hLine(Page::left() + 4.0f, Page::left() + sw - 4.0f, y, UiTheme::divider());
            float top = y + 6.0f;
            float bottom = MainWindow::height() - 14.0f;
            Page::Scroll body("downloads#filters#" + std::to_string((int) state.query.kind), top, bottom,
                              filterHeight(), Page::left(), sw);
            bool outside = body.begin();
            catalogGroups(body.top - body.offset, top, bottom, outside || covered);
            body.end();
        }

        void applyPushRoute(const Route& route) {
            state.routes.push_back(route);
            if (state.routes.size() > 24) {
                state.routes.erase(state.routes.begin());
            }
            state.views.go((int) state.routes.size());
        }

        void applyPopRoute() {
            if (!state.routes.empty()) {
                state.routes.pop_back();
            }
            state.views.go((int) state.routes.size());
        }

        void flushRouteOps() {
            if (state.pendingRouteOps.empty()) {
                return;
            }
            std::vector<RouteOp> ops = std::move(state.pendingRouteOps);
            state.pendingRouteOps.clear();
            for (const RouteOp& op : ops) {
                if (op.pop) {
                    applyPopRoute();
                } else {
                    applyPushRoute(op.route);
                }
            }
        }

        void followPending() {
            if (!state.pendingSlug.empty()) {
                const CurseForge::SlugLookup& found = CurseForge::resolveSlug(state.pendingSlug, state.pendingKind);
                if (found.status == Addons::Status::Ready) {
                    openSlug(Source::CurseForge, state.pendingKind, found.id);
                    state.pendingSlug.clear();
                    state.pendingUrl.clear();
                } else if (found.status == Addons::Status::Failed) {
                    if (!state.pendingUrl.empty()) {
                        Platform::openUrl(state.pendingUrl);
                    }
                    state.pendingSlug.clear();
                    state.pendingUrl.clear();
                }
                return;
            }
            if (state.pendingMcmod.id <= 0) {
                return;
            }
            std::string modrinth = Mcmod::slugOn(state.pendingMcmod, "modrinth");
            std::string curseforge = Mcmod::slugOn(state.pendingMcmod, "curseforge");
            if (modrinth.empty() && curseforge.empty()) {
                const Mcmod::Mod& found = Mcmod::mod(state.pendingMcmod);
                if (found.status == Addons::Status::Loading) {
                    return;
                }
                if (found.status == Addons::Status::Ready) {
                    modrinth = found.modrinth;
                    curseforge = found.curseforge;
                }
            }
            Kind kind = state.pendingMcmod.type == "modpack" ? Kind::Modpack : Kind::Mod;
            if (!modrinth.empty()) {
                openSlug(Source::Modrinth, kind, modrinth);
            } else if (!curseforge.empty()) {
                state.pendingSlug = curseforge;
                state.pendingKind = kind;
                state.pendingUrl = state.pendingMcmod.url;
            } else if (!state.pendingMcmod.url.empty()) {
                Platform::openUrl(state.pendingMcmod.url);
            }
            state.pendingMcmod = Mcmod::Ref();
        }

        void drawRoute(bool covered) {
            state.drawingRoute = true;
            Route& route = state.routes.back();
            if (route.view == View::Author) {
                AuthorPage::draw(route, covered);
            } else {
                ProjectPage::draw(route, covered);
            }
            state.drawingRoute = false;
            flushRouteOps();
        }
    }

    namespace detail {

        float sideW() {
            static int frame = -1;
            static float cached = SIDE_MIN_W;
            int currentFrame = ImGui::GetFrameCount();
            if (frame == currentFrame) {
                return cached;
            }
            frame = currentFrame;
            float w = SIDE_MIN_W;
            auto fitNav = [&](std::string_view text) {
                w = std::max(w, 31.0f + UiFont::width(std::string(text), UiFont::MEDIUM, UiWidgets::TEXT_BODY) + 14.0f);
            };
            fitNav(I18n::tr("ui.panel.popup.search"));
            for (const KindInfo& info : KINDS) {
                fitNav(I18n::tr(info.labelKey));
            }
            fitNav("Java");
            fitNav(I18n::tr("ui.downloads.nav.themes"));
            auto fitGroup = [&](std::string_view text) {
                w = std::max(w, 4.0f + UiFont::width(std::string(text), UiFont::MEDIUM, UiWidgets::TEXT_BODY) + 26.0f);
            };
            fitGroup(I18n::tr("ui.downloads.filter.categories"));
            fitGroup(I18n::tr("ui.downloads.filter.features"));
            fitGroup(I18n::tr("ui.downloads.filter.resolutions"));
            fitGroup(I18n::tr("ui.downloads.filter.performance"));
            fitGroup(I18n::tr("downloads.modrinth.tag.environment"));
            fitGroup(I18n::tr("launch.keys.group.other"));
            auto fitFilter = [&](std::string_view text) {
                w = std::max(w,
                             32.0f + UiFont::width(std::string(text), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 24.0f);
            };
            fitFilter(I18n::tr("ui.downloads.filter.client"));
            fitFilter(I18n::tr("ui.downloads.filter.server"));
            fitFilter(I18n::tr("ui.downloads.filter.open_source"));
            fitFilter(I18n::tr("downloads.modrinth.tag.worldgen"));
            fitFilter(I18n::tr("downloads.modrinth.tag.game_mechanics"));
            fitFilter(I18n::tr("downloads.modrinth.tag.colored_lighting"));
            cached = std::min(std::ceil(w), SIDE_MAX_W);
            return cached;
        }

        float mainX() {
            return Page::left() + (detailShown() ? 0.0f : sideW() + 14.0f);
        }

        float mainW() {
            return Page::right() - mainX();
        }

        std::string fitEnd(const std::string& text, float available, float size) {
            return UiFont::fitEnd(text, UiFont::MEDIUM, size, available);
        }

        float tag(const std::string& text, float x, float centreY, float limit, uint32_t fill, uint32_t ink) {
            float w = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + 12.0f;
            if (x + w > limit) {
                return 0.0f;
            }
            UiRender::roundRect(x, centreY - 8.0f, w, 16.0f, 5.0f, fill);
            UiRender::textY(text, x + 6.0f, centreY - 8.0f, 16.0f, ink, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            return w;
        }

        void select(const std::string& id, const std::shared_ptr<Choice>& choice, float x, float y, float w,
                    bool blocked) {
            SelectWidget widget(id, choice);
            widget.bounds(x, y, w, Page::FIELD_H).block(blocked);
            widget.paint();
        }

        void message(const std::string& text, uint32_t color, float top, float bottom, bool loading) {
            float w = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            float lead = loading ? 22.0f : 0.0f;
            float x = mainX() + (mainW() - w - lead) * 0.5f;
            float y = (top + bottom) * 0.5f - 12.0f;
            if (loading) {
                Page::spinner(x + 7.0f, y + 12.0f, 7.0f, UiTheme::accent());
            }
            UiRender::textY(text, x + lead, y, 24.0f, color, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
        }

        void projectIcon(const std::string& url, float x, float y, float size, Kind kind) {
            float radius = size * 0.22f;
            if (uint32_t texture = Textures::of(Addons::icon(url))) {
                UiRender::texture(texture, x, y, size, size);
                return;
            }
            UiRender::roundRect(x, y, size, size, radius, UiTheme::surfaceRaised());
            for (const KindInfo& info : KINDS) {
                if (info.kind == kind) {
                    UiWidgets::icon(Ui::glyph(info.glyph), x + size * 0.5f, y + size * 0.5f, UiTheme::textFaint(),
                                    size * 0.36f);
                }
            }
        }

        void progressRing(const std::string& id, float cx, float cy, float fraction) {
            if (fraction < 0.0f) {
                Page::spinner(cx, cy, 7.0f, UiTheme::accent());
                return;
            }
            float shownRing = UiState::motion("downloads#ring#" + id, fraction, 10.0f);
            Page::progressRing(cx, cy, shownRing);
        }

        uint32_t loaderImage(const std::string& loader) {
            using b_launcher_base::install::loader_type;
            if (loader == "fabric") {
                return Icons::loader(loader_type::fabric);
            }
            if (loader == "legacy-fabric") {
                return Icons::loader(loader_type::legacy_fabric);
            }
            if (loader == "liteloader") {
                return Icons::loader(loader_type::liteloader);
            }
            if (loader == "iris") {
                return Icons::iris();
            }
            if (loader == "canvas") {
                return Icons::canvas();
            }
            if (loader == "forge") {
                return Icons::forge();
            }
            if (loader == "neoforge") {
                return Icons::loader(loader_type::neoforge);
            }
            if (loader == "quilt") {
                return Icons::loader(loader_type::quilt);
            }
            if (loader == "optifine") {
                return Icons::loader(loader_type::optifine);
            }
            if (loader == "vanilla") {
                return Icons::vanilla();
            }
            return 0;
        }

        void chooseTarget(const std::string& key) {
            if (key != state.target) {
                state.picked.clear();
            }
            state.target = key;
            saveTarget();
            followInstance();
        }

        void instancePicker(float x, float y, float w, bool blocked) {
            const Instances::Entry* entry = Instances::find(state.target);
            std::string label = std::string(I18n::tr("ui.downloads.instance.none"));
            if (entry != nullptr) {
                const Instances::Source* source = Instances::source(entry->source);
                label = source != nullptr ? I18n::trf("common.paren_note", entry->info.id, source->label)
                                          : entry->info.id;
            }
            bool open = NewUi::menuOwner == PICKER || (NewUi::popupOpen && NewUi::popupSource == PICKER);
            bool hovered = !blocked && NewUi::hit(x, y, w, Page::FIELD_H);
            UiWidgets::select(PICKER, x, y, w, label, hovered, open);
            if (blocked || !NewUi::click(x, y, w, Page::FIELD_H)) {
                return;
            }
            UiSound::request(UiSound::TICK);
            if (open) {
                NewUi::closeMenu();
                return;
            }
            instanceMenu(x, y, y + Page::FIELD_H + 4.0f, w);
        }

        void instanceMenu(float x, float y, float menuY, float w) {
            NewUi::openMenu(
                    PICKER,
                    [x, y, w] {
                        MenuItems items;
                        items.push_back(ActionMenuItem::make(std::string(I18n::tr("ui.downloads.instance.none")),
                                                             0xf05e, [] {
                                                                 state.pickedTarget = true;
                                                                 chooseTarget(std::string());
                                                             })
                                                ->checkedIf([] { return state.target.empty(); }));
                        for (const Instances::Source& source : Instances::sources()) {
                            std::string key = source.key;
                            size_t count =
                                    (size_t) std::count_if(Instances::list().begin(), Instances::list().end(),
                                                           [&](const Instances::Entry& e) { return e.source == key; });
                            std::string countText = I18n::trf(
                                    count == 1 ? I18n::key("ui.downloads.instance.count_one")
                                               : I18n::key("ui.downloads.instance.count_other"),
                                    count);
                            std::string text = I18n::trf("common.paren_note", source.label, countText);
                            items.push_back(ActionMenuItem::make(text, 0xf07b,
                                                                 [key, x, y, w] {
                                                                     pickingSource = key;
                                                                     NewUi::openChoice(sourceInstances(), x, y, w,
                                                                                       PICKER);
                                                                 })
                                                    ->trailing(0xf054)
                                                    ->enabled(count > 0));
                        }
                        return items;
                    },
                    x, menuY, w);
        }

        std::shared_ptr<Choice> versionChoice(const std::string& id, std::string* value, bool resetsPage) {
            auto choice = std::make_shared<ModeBinding>(
                    id, [value] { return value->empty() ? std::string(ANY_VERSION_OPTION) : *value; },
                    [value, resetsPage](const std::string& option) {
                        *value = option == ANY_VERSION_OPTION ? std::string() : option;
                        if (resetsPage) {
                            state.query.page = 0;
                        }
                    },
                    [value] { return gameVersions(*value); });
            choice->labelWith([](const std::string& option) {
                return option == ANY_VERSION_OPTION ? std::string(I18n::tr("ui.downloads.filter.all_versions"))
                                                    : option;
            });
            return choice;
        }

        void pushRoute(const Route& route) {
            if (state.drawingRoute) {
                state.pendingRouteOps.push_back({false, route});
                return;
            }
            applyPushRoute(route);
        }

        void popRoute() {
            if (state.drawingRoute) {
                state.pendingRouteOps.push_back({true, Route()});
                return;
            }
            applyPopRoute();
        }

        void openFound(const ProjectBrowser::Found& found, Kind kind) {
            state.versionFilter = state.query.gameVersion;
            state.loaderFilter = state.query.loaders.size() == 1 ? state.query.loaders.front() : std::string();
            Route route;
            route.source = found.source;
            route.kind = kind;
            route.hit = found.hit;
            pushRoute(route);
        }

        void openProject(const ProjectBrowser::MergedHit& merged) {
            ProjectBrowser::Found found;
            found.source = merged.primary;
            found.hit = merged.hit;
            openFound(found, state.query.kind);
        }

        void openSlug(Source from, Kind kind, const std::string& slug) {
            Addons::Hit hit;
            hit.id = slug;
            hit.slug = slug;
            hit.title = slug;
            Route route;
            route.source = from;
            route.kind = kind;
            route.hit = hit;
            pushRoute(route);
        }
    }

    void draw() {
        if (!detail::state.started) {
            detail::state.started = true;
            const nlohmann::json& doc = Config::data();
            auto saved = doc.find("downloadInstance");
            detail::state.target =
                    saved != doc.end() && saved->is_string() ? saved->get<std::string>() : Instances::selected();
        }
        if (!detail::state.followed && Instances::find(detail::state.target) != nullptr) {
            enterWith(detail::state.target);
            detail::state.followed = true;
        }
        if (!detail::state.target.empty() && Instances::find(detail::state.target) == nullptr && !Instances::loading()) {
            detail::chooseTarget(std::string());
        }
        bool covered = NewUi::overlayCoversMouse();
        followPending();
        if (detailShown()) {
            UiState::remove("downloads#side");
        } else {
            float sideAlpha = UiState::motionFrom("downloads#side", 1.0f, 14.0f, 0.0f);
            float savedAlpha = UiRender::alphaMul;
            UiRender::alphaMul = savedAlpha * sideAlpha;
            sidePanel(covered);
            UiRender::alphaMul = savedAlpha;
        }
        detail::state.sourceViews.begin();
        detail::state.views.begin();
        if (detail::state.side == detail::Side::Java) {
            JavaPage::draw(detail::mainX(), covered);
        } else if (detail::state.side == detail::Side::Themes) {
            ThemeCatalogPage::draw(detail::mainX(), covered);
        } else if (!detail::state.routes.empty()) {
            drawRoute(covered);
        } else if (detail::state.side == detail::Side::Aggregate) {
            detail::aggregateView(covered);
        } else {
            detail::resultsView(covered);
        }
        detail::state.views.end();
        detail::state.sourceViews.end();
    }

    void openFor(const std::string& key) {
        if (Instances::find(key) == nullptr) {
            return;
        }
        enterWith(key);
        detail::state.started = true;
        detail::state.followed = true;
    }

    void openJava() {
        if (detail::state.side != detail::Side::Java) {
            enterJava();
        }
        MainWindow::showDownloads();
    }

    void open(Addons::Kind kind) {
        openFor(Instances::selected());
        switchKind(kind);
        MainWindow::showDownloads();
    }

    void showProject(const std::string& instanceKey, Addons::Source from, Addons::Kind kind, const Addons::Hit& hit) {
        switchKind(kind);
        openFor(instanceKey);
        ProjectBrowser::Found found;
        found.source = from;
        found.hit = hit;
        detail::openFound(found, kind);
        MainWindow::showDownloads();
    }
}
