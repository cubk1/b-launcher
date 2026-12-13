#include "ui/imgui/screens/instances/ModGraph.h"
#include "ui/imgui/screens/instances/ModGraphInternal.h"
#include "app/downloads/Addons.h"
#include "app/instances/ModManager.h"
#include "app/instances/Mods.h"
#include "app/instances/PackUpdates.h"
#include "app/system/Platform.h"
#include "ui/imgui/screens/instances/DeleteDialogs.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/Textures.h"

#include "ui/imgui/gl/ShaderUtil.h"
#include "ui/imgui/menu/MenuItems.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"

#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace ModGraph::detail {

    std::map<std::string, View> views;
    const Model* model = nullptr;
    bool movable = false;

    const Item* itemOf(const Node& node) {
        if (node.kind != Kind::Remote || model == nullptr || node.item < 0 || node.item >= (int) model->items.size()) {
            return nullptr;
        }
        return &model->items[(size_t) node.item];
    }

    bool missing(const Node& node) {
        if (node.kind == Kind::Missing) {
            return true;
        }
        const Item* item = itemOf(node);
        return item != nullptr && item->tone == Tone::Missing;
    }

    bool openable(const Node& node) {
        const Item* item = itemOf(node);
        return item != nullptr && item->openable && model->open;
    }

    uint32_t withAlpha(uint32_t rgba, float alpha) {
        uint32_t base = (rgba >> 24) & 0xFF;
        return ((uint32_t) Ui::round((float) base * std::clamp(alpha, 0.0f, 1.0f)) << 24) | (rgba & 0x00FFFFFFu);
    }

    void roundIcon(uint32_t texture, float x, float y, float size, float radius) {
        ShaderUtil::roundTex(UiRender::transformX(x), UiRender::transformY(y), UiRender::transformW(size),
                             UiRender::transformW(size), UiRender::transformW(radius), texture, 0.0f, 0.0f, 1.0f, 1.0f,
                             UiRender::applyAlpha(0xFFFFFFFFu));
    }

}

namespace ModGraph {

    namespace blb = b_launcher_base;

    namespace {
        using detail::CARD_HEAD;
        using detail::CARD_MIN_H;
        using detail::CARD_MIN_W;
        using detail::CARD_W;
        using detail::Card;
        using detail::Cluster;
        using detail::Detail;
        using detail::Edge;
        using detail::Kind;
        using detail::NODE_H;
        using detail::NODE_W;
        using detail::Node;
        using detail::PAD;
        using detail::Pending;
        using detail::ROW_STEP;
        using detail::TITLE_H;
        using detail::View;
        using detail::ZOOM_MAX;
        using detail::ZOOM_MIN;

        constexpr float CLUSTER_RADIUS = 14.0f;
        constexpr float TOOL_STEP = 32.0f;
        constexpr double DOUBLE_CLICK = 0.3;

        ImU32 imColor(uint32_t rgba) {
            uint32_t c = UiRender::applyAlpha(rgba);
            return (c & 0xFF00FF00u) | ((c & 0x00FF0000u) >> 16) | ((c & 0x000000FFu) << 16);
        }

        ImVec2 point(float x, float y) {
            float unit = UiRender::unit();
            return ImVec2(UiRender::transformX(x) * unit, UiRender::transformY(y) * unit);
        }

        void ease(float& value, float target, float t, float snap) {
            value += (target - value) * t;
            if (std::fabs(target - value) < snap) {
                value = target;
            }
        }

        void grid(const View& view, float originX, float originY, const Area& clip, float cx, float cy, float reveal) {
            if (reveal <= 0.001f) {
                return;
            }
            float step = 24.0f * view.zoom;
            while (step < 14.0f) {
                step *= 2.0f;
            }
            float reach = 0.0f;
            for (float px : {clip.x, clip.x + clip.w}) {
                for (float py : {clip.y, clip.y + clip.h}) {
                    reach = std::max(reach, std::hypot(px - cx, py - cy));
                }
            }
            float eased = 1.0f - (1.0f - reveal) * (1.0f - reveal) * (1.0f - reveal);
            float radius = eased * reach;
            uint32_t accent = UiTheme::accent();
            float saved = UiRender::alphaMul;
            UiRender::alphaMul = saved * eased;
            UiRender::roundRect(clip.x, clip.y, clip.w, clip.h, 0.0f, detail::withAlpha(accent, 0.025f));
            UiRender::flush();
            ImDrawList* list = UiRender::drawList();
            float unit = UiRender::unit();
            ImU32 minor = imColor(detail::withAlpha(accent, 0.22f));
            ImU32 major = imColor(detail::withAlpha(accent, 0.4f));
            float dot = UiRender::transformW(1.0f) * unit;
            float baseX = originX + view.panX;
            float baseY = originY + view.panY;
            float startX = clip.x + std::fmod(baseX - clip.x, step);
            float startY = clip.y + std::fmod(baseY - clip.y, step);
            if (startX < clip.x) {
                startX += step;
            }
            if (startY < clip.y) {
                startY += step;
            }
            for (float gy = startY; gy <= clip.y + clip.h; gy += step) {
                float offsetY = gy - cy;
                if (std::fabs(offsetY) >= radius) {
                    continue;
                }
                float half = std::sqrt(radius * radius - offsetY * offsetY);
                long row = std::lround((gy - baseY) / step);
                for (float gx = startX; gx <= clip.x + clip.w; gx += step) {
                    if (std::fabs(gx - cx) >= half) {
                        continue;
                    }
                    long column = std::lround((gx - baseX) / step);
                    bool strong = row % 5 == 0 && column % 5 == 0;
                    list->AddCircleFilled(point(gx, gy), strong ? dot * 1.5f : dot, strong ? major : minor, 8);
                }
            }
            if (reveal < 1.0f) {
                list->AddCircle(point(cx, cy), UiRender::transformW(radius) * unit,
                                imColor(detail::withAlpha(accent, 0.55f * (1.0f - eased))), 0,
                                UiRender::transformW(1.6f) * unit);
            }
            UiRender::alphaMul = saved;
        }

        float rasterCorrection(int family, float size) {
            float raster = UiFont::textScale * UiRender::stableScale() * UiRender::rasterScale;
            float probe = UiFont::drawSlot(family, 100.0f).size / (100.0f * raster);
            float actual = UiFont::drawSlot(family, size).size;
            return actual > 0.0f ? size * raster * probe / actual : 1.0f;
        }

        void zoomText(const std::string& text, float x, float y, float h, uint32_t color, float base, float scale,
                      float raster) {
            if (text.empty()) {
                return;
            }
            float size = base * std::max(0.05f, raster);
            float baseW = UiFont::width(text, UiFont::MEDIUM, base);
            float drawnW = UiFont::width(text, UiFont::MEDIUM, size);
            float correction = drawnW > 0.0f ? baseW * scale / drawnW : scale / std::max(0.05f, raster);
            float savedScale = UiRender::scaleFactor;
            float savedX = UiRender::pivotX;
            float savedY = UiRender::pivotY;
            float pivotX = UiRender::transformX(x);
            float pivotY = UiRender::transformY(y + h * 0.5f);
            UiRender::scaleFactor = savedScale * correction;
            UiRender::pivotX = pivotX;
            UiRender::pivotY = pivotY;
            UiRender::textY(text, x, y, h, color, UiFont::MEDIUM, size);
            UiRender::scaleFactor = savedScale;
            UiRender::pivotX = savedX;
            UiRender::pivotY = savedY;
        }

        void scaledGlyph(int glyph, float cx, float cy, uint32_t color, float size, float zoom) {
            float shown = size * zoom;
            float correction = rasterCorrection(UiFont::ICON, shown);
            if (std::fabs(correction - 1.0f) < 0.002f) {
                correction = 1.002f;
            }
            float savedScale = UiRender::scaleFactor;
            float savedX = UiRender::pivotX;
            float savedY = UiRender::pivotY;
            float pivotX = UiRender::transformX(cx);
            float pivotY = UiRender::transformY(cy);
            UiRender::scaleFactor = savedScale * correction;
            UiRender::pivotX = pivotX;
            UiRender::pivotY = pivotY;
            UiWidgets::icon(Ui::glyph(glyph), cx, cy, color, shown);
            UiRender::scaleFactor = savedScale;
            UiRender::pivotX = savedX;
            UiRender::pivotY = savedY;
        }

        float easeInOut(float value) {
            return value < 0.5f
                    ? 4.0f * value * value * value
                    : 1.0f - (-2.0f * value + 2.0f) * (-2.0f * value + 2.0f) * (-2.0f * value + 2.0f) * 0.5f;
        }

        bool matches(const Mods::List& list, const Node& node, const std::string& query) {
            if (query.empty()) {
                return true;
            }
            if (node.kind == Kind::Local) {
                return ModManager::matches(list.mods[(size_t) node.mod], query);
            }
            return blb::icontains(detail::nameOf(node), query);
        }

        void nodeMenu(const std::string& key, const Mods::List& list, const Node& node, float x, float y) {
            if (node.kind == Kind::Remote) {
                if (!detail::openable(node)) {
                    return;
                }
                std::string id = node.id;
                std::function<void(const std::string&)> open = detail::model->open;
                NewUi::openMenu(
                        "mods#graph#menu",
                        [id, open] {
                            MenuItems items;
                            items.push_back(ActionMenuItem::make(
                                    std::string(I18n::tr("ui.instances.mods.graph_view_details")), 0xf05a,
                                    [id, open] { open(id); }));
                            return items;
                        },
                        x, y, 150.0f);
                return;
            }
            if (node.kind == Kind::Missing) {
                if (node.projectId.empty()) {
                    return;
                }
                std::string projectId = node.projectId;
                NewUi::openMenu(
                        "mods#graph#menu",
                        [key, projectId] {
                            MenuItems items;
                            items.push_back(ActionMenuItem::make(
                                    std::string(I18n::tr("ui.instances.mods.add_dependency")), 0xf067,
                                    [key, projectId] { ModManager::addProject(key, projectId); }));
                            return items;
                        },
                        x, y, 150.0f);
                return;
            }
            if (node.kind == Kind::Added) {
                ModManager::Change change;
                change.projectId = node.projectId;
                NewUi::openMenu(
                        "mods#graph#menu",
                        [key, change] {
                            MenuItems items;
                            items.push_back(ActionMenuItem::make(std::string(I18n::tr("common.undo")),
                                                                 0xf0e2,
                                                                 [key, change] { ModManager::unstage(key, change); }));
                            return items;
                        },
                        x, y, 150.0f);
                return;
            }
            const Mods::Mod& mod = list.mods[(size_t) node.mod];
            std::filesystem::path file = mod.info.file;
            std::string name = mod.info.name;
            std::string homepage = mod.info.homepage;
            const ModManager::Change* staged = ModManager::changeFor(key, file);
            bool hasChange = staged != nullptr;
            ModManager::Change change = hasChange ? *staged : ModManager::Change();
            std::string id = node.id;
            NewUi::openMenu(
                    "mods#graph#menu",
                    [key, id, file, name, homepage, hasChange, change] {
                        MenuItems items;
                        items.push_back(ActionMenuItem::make(std::string(I18n::tr("ui.instances.mods.switch_version")),
                                                             0xf021, [key, id] {
                                                                 View& view = detail::views[key];
                                                                 if (view.selected == id && view.expanded == id) {
                                                                     view.picking = true;
                                                                     return;
                                                                 }
                                                                 view.selected = id;
                                                                 view.pickNext = true;
                                                             }));
                        if (hasChange) {
                            items.push_back(ActionMenuItem::make(std::string(I18n::tr("ui.instances.mods.undo_change")),
                                                                 0xf0e2,
                                                                 [key, change] { ModManager::unstage(key, change); }));
                        }
                        items.push_back(ActionMenuItem::make(
                                std::string(I18n::tr("common.reveal_in_folder")), 0xf07c,
                                [file] { Platform::reveal(file); }));
                        if (homepage.rfind("http", 0) == 0) {
                            items.push_back(ActionMenuItem::make(
                                    std::string(I18n::tr("ui.instances.mods.open_homepage")), 0xf35d,
                                    [homepage] { Platform::openUrl(homepage); }));
                        }
                        items.push_back(ActionMenuItem::make(std::string(I18n::tr("common.delete")), 0xf2ed,
                                                             [key, file, name] {
                                                                 DeleteDialogs::removeResourceFile(
                                                                         name, file, [key, file](bool permanently) {
                                                                             return Mods::remove(key, file,
                                                                                                 permanently);
                                                                         });
                                                             })
                                                ->dangerous());
                        return items;
                    },
                    x, y, 160.0f);
        }

        void drawNode(const std::string& key, const Mods::List& list, const Node& node, float nx, float ny, float zoom,
                      bool hovered, bool selected, bool dim, float appear, float raster) {
            float w = NODE_W * zoom;
            float h = NODE_H * zoom;
            float radius = 9.0f * zoom;
            float saved = UiRender::alphaMul;
            const Mods::Mod* mod = node.kind == Kind::Local ? &list.mods[(size_t) node.mod] : nullptr;
            const Item* item = detail::itemOf(node);
            float alpha = (dim ? 0.3f : 1.0f) * appear;
            if ((mod != nullptr && !mod->info.enabled) || (item != nullptr && item->tone == Tone::Muted)) {
                alpha *= 0.5f;
            }
            UiRender::alphaMul = saved * alpha;
            const ModManager::Change* change = mod != nullptr ? ModManager::changeFor(key, mod->info.file) : nullptr;
            uint32_t accent = UiTheme::accent();
            bool root = item != nullptr && item->tone == Tone::Root;
            uint32_t fill = detail::missing(node)      ? detail::withAlpha(UiTheme::danger(), 0.08f)
                    : node.kind == Kind::Added || root ? detail::withAlpha(accent, 0.16f)
                                                       : UiTheme::surfaceRaised();
            UiRender::roundRect(nx, ny, w, h, radius, fill);
            if (hovered) {
                UiRender::roundRect(nx, ny, w, h, radius, UiTheme::overlay(14));
            }
            bool added = mod != nullptr && PackUpdates::addedFile(key, mod->info.file, mod->info.size);
            uint32_t border = selected                                      ? accent
                    : detail::missing(node)                                 ? detail::withAlpha(UiTheme::danger(), 0.6f)
                    : node.kind == Kind::Added || change != nullptr || root ? detail::withAlpha(accent, 0.6f)
                    : added ? detail::withAlpha(UiTheme::success(), 0.75f)
                            : UiTheme::border(UiTheme::outlineSoft());
            UiRender::outline(nx, ny, w, h, radius, border, 0xF, selected ? 1.6f : added ? 1.3f : 1.0f);
            if (mod != nullptr && !mod->missing.empty()) {
                UiRender::circle(nx + w - 6.0f * zoom, ny + 6.0f * zoom, 3.2f * zoom, UiTheme::danger());
            }
            float pad = 9.0f * zoom;
            float icon = 20.0f * zoom;
            float iconX = nx + pad;
            float iconY = ny + (h - icon) * 0.5f;
            uint32_t texture = mod != nullptr ? Textures::of(mod->icon) : 0;
            if (item != nullptr && !item->iconUrl.empty() && icon >= 11.0f) {
                texture = Textures::of(Addons::icon(item->iconUrl));
            }
            if (texture != 0) {
                detail::roundIcon(texture, iconX, iconY, icon, 5.0f * zoom);
            } else {
                int glyph = detail::missing(node) ? 0xf071 : node.kind == Kind::Added ? 0xf067 : 0xf12e;
                uint32_t ink = detail::missing(node)       ? UiTheme::danger()
                        : node.kind == Kind::Added || root ? UiTheme::accentText()
                                                           : UiTheme::textFaint();
                UiRender::roundRect(iconX, iconY, icon, icon, 5.0f * zoom, UiTheme::surface());
                scaledGlyph(glyph, iconX + icon * 0.5f, iconY + icon * 0.5f, ink, 10.0f, zoom);
            }
            const float textOffset = 37.0f;
            const float rightOffset = NODE_W - 9.0f;
            std::string version;
            uint32_t versionInk = UiTheme::textMuted();
            if (item != nullptr) {
                version = item->version;
                versionInk = detail::missing(node) ? UiTheme::danger()
                        : root                     ? UiTheme::accentText()
                                                   : UiTheme::textMuted();
            } else if (node.kind == Kind::Missing) {
                version = std::string(I18n::tr("ui.downloads.graph.missing"));
                versionInk = UiTheme::danger();
            } else if (node.kind == Kind::Added) {
                for (const ModManager::Change& pending : ModManager::changes(key)) {
                    if (pending.file.empty() && pending.projectId == node.projectId) {
                        version = pending.target.number;
                    }
                }
                versionInk = UiTheme::accentText();
            } else if (change != nullptr) {
                version = "→ " + change->target.number;
                versionInk = UiTheme::accentText();
            } else {
                version = mod->info.version;
            }
            version =
                    UiFont::fitEnd(version, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, (rightOffset - textOffset) * 0.45f);
            float versionW = version.empty() ? 0.0f : UiFont::width(version, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            if (!version.empty()) {
                zoomText(version, nx + (rightOffset - versionW) * zoom, ny, h, versionInk, UiWidgets::TEXT_SMALL, zoom,
                         raster);
            }
            std::string name = UiFont::fitEnd(detail::nameOf(node), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL,
                                              std::max(0.0f, rightOffset - versionW - 6.0f - textOffset));
            zoomText(name, nx + textOffset * zoom, ny, h, UiTheme::textPrimary(), UiWidgets::TEXT_CONTROL, zoom,
                     raster);
            UiRender::alphaMul = saved;
        }

        void morphNode(const std::string& key, const Mods::List& list, const Node& node, const Area& row, float nx,
                       float ny, float zoom, float k) {
            const Mods::Mod& mod = list.mods[(size_t) node.mod];
            float saved = UiRender::alphaMul;
            if (!mod.info.enabled) {
                UiRender::alphaMul = saved * 0.5f;
            }
            float base = UiRender::alphaMul;
            float x = UiRender::lerp(row.x, nx, k);
            float y = UiRender::lerp(row.y, ny, k);
            float w = UiRender::lerp(row.w, NODE_W * zoom, k);
            float h = UiRender::lerp(row.h, NODE_H * zoom, k);
            float radius = UiRender::lerp(10.0f, 9.0f * zoom, k);
            float flight = std::sin(k * 3.14159265f);
            UiRender::alphaMul = base * flight * 0.8f;
            UiRender::shadow(x, y, w, h, radius, 14.0f, 5.0f, UiTheme::shadow());
            UiRender::alphaMul = base;
            float solid = std::max(k, flight);
            UiRender::roundRect(x, y, w, h, radius, detail::withAlpha(UiTheme::surfaceRaised(), solid));
            UiRender::outline(x, y, w, h, radius, detail::withAlpha(UiTheme::border(UiTheme::outlineSoft()), solid));

            float iconSize = UiRender::lerp(24.0f, 20.0f * zoom, k);
            float iconX = UiRender::lerp(row.x + 14.0f, nx + 9.0f * zoom, k);
            float iconY = y + (h - iconSize) * 0.5f;
            if (uint32_t texture = Textures::of(mod.icon)) {
                detail::roundIcon(texture, iconX, iconY, iconSize, UiRender::lerp(6.0f, 5.0f * zoom, k));
            } else {
                UiRender::roundRect(iconX, iconY, iconSize, iconSize, UiRender::lerp(6.0f, 5.0f * zoom, k),
                                    UiTheme::surface());
                scaledGlyph(0xf12e, iconX + iconSize * 0.5f, iconY + iconSize * 0.5f, UiTheme::textFaint(),
                            UiRender::lerp(11.0f, 10.0f * zoom, k), 1.0f);
            }

            float scale = UiRender::lerp(1.0f, zoom, k);
            float textX = UiRender::lerp(row.x + 48.0f, nx + 37.0f * zoom, k);
            float right = UiRender::lerp(row.x + row.w - 90.0f, nx + (NODE_W - 9.0f) * zoom, k);
            const ModManager::Change* change = ModManager::changeFor(key, mod.info.file);
            std::string version = change != nullptr ? "→ " + change->target.number : mod.info.version;
            uint32_t versionInk = change != nullptr ? UiTheme::accentText() : UiTheme::textMuted();
            float room = std::max(0.0f, (right - textX) / scale);
            version = UiFont::fitEnd(version, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room * 0.45f);
            float versionW = UiFont::width(version, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            std::string name = UiFont::fitEnd(ModManager::displayName(mod), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL,
                                              std::max(0.0f, room - versionW - 8.0f));
            float nameW = UiFont::width(name, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            zoomText(name, textX, y, h, UiTheme::textPrimary(), UiWidgets::TEXT_CONTROL, scale, scale);
            if (!version.empty()) {
                float versionX = UiRender::lerp(textX + (nameW + 8.0f) * scale, right - versionW * scale, k);
                zoomText(version, versionX, y, h, versionInk, UiWidgets::TEXT_SMALL, scale, scale);
            }
            UiRender::alphaMul = saved;
        }

        void message(const std::string& text, float x, float y, float w, float h, bool loading) {
            float textW = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            float lead = loading ? 24.0f : 0.0f;
            float left = x + (w - textW - lead) * 0.5f;
            float top = y + h * 0.4f;
            if (loading) {
                Page::spinner(left + 8.0f, top + 12.0f, 8.0f, UiTheme::accent());
            }
            UiRender::textY(text, left + lead, top, 24.0f, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
        }

        void render(const std::string& key, const Instances::Entry* entry, const Mods::List& list, const Model* source,
                    const std::string& query, const Frame& frame, bool blocked) {
            const Area& clip = frame.clip;
            float originX = frame.layout.x;
            float originY = frame.layout.y;
            Area fitArea{frame.layout.x, frame.layout.y + frame.top, frame.layout.w,
                         frame.layout.h - frame.top - frame.bottom};
            float centreX = frame.focused ? frame.focusX : fitArea.x + fitArea.w * 0.5f;
            float centreY = frame.focused ? frame.focusY : fitArea.y + fitArea.h * 0.5f;
            float reach = 1.0f;
            for (float px : {clip.x, clip.x + clip.w}) {
                for (float py : {clip.y, clip.y + clip.h}) {
                    reach = std::max(reach, std::hypot(px - centreX, py - centreY));
                }
            }
            if (frame.chrome > 0.001f) {
                float saved = UiRender::alphaMul;
                UiRender::alphaMul = saved * frame.chrome;
                Page::card(clip.x, clip.y, clip.w, clip.h);
                UiRender::alphaMul = saved;
            }
            if (source != nullptr && source->items.empty()) {
                return;
            }
            if (source == nullptr && list.mods.empty()) {
                float saved = UiRender::alphaMul;
                UiRender::alphaMul = saved * frame.nodes;
                message(std::string(I18n::tr(list.loading ? I18n::key("ui.instances.mods.loading")
                                                          : I18n::key("ui.instances.mods.empty"))),
                        fitArea.x, fitArea.y, fitArea.w, fitArea.h, list.loading);
                UiRender::alphaMul = saved;
                return;
            }
            View& view = detail::views[key];
            if (!view.loaded) {
                if (entry != nullptr) {
                    detail::load(view, *entry);
                } else {
                    view.loaded = true;
                }
            }
            view.originX = originX;
            view.originY = originY;
            std::string signature = source != nullptr ? source->signature : detail::signatureOf(key, list);
            if (signature != view.signature) {
                view.signature = signature;
                if (source != nullptr) {
                    detail::buildModel(*source, view);
                } else {
                    detail::build(key, list, view);
                }
                if (!view.fitted || (source != nullptr && !view.touched)) {
                    detail::fit(view, fitArea.x - originX, fitArea.y - originY, fitArea.w, fitArea.h, !view.fitted);
                    view.fitted = true;
                }
            }
            if (query != view.lastQuery) {
                view.lastQuery = query;
                int only = -1;
                int found = 0;
                for (size_t i = 0; i < view.nodes.size() && !query.empty() && found < 2; i++) {
                    if (matches(list, view.nodes[i], query)) {
                        only = (int) i;
                        found++;
                    }
                }
                if (found == 1) {
                    const Node& node = view.nodes[(size_t) only];
                    float level = std::clamp(std::max(view.zoomTarget, 1.0f), ZOOM_MIN, ZOOM_MAX);
                    view.zoomTarget = level;
                    view.panTargetX = fitArea.x - originX + fitArea.w * 0.5f - (node.x + NODE_W * 0.5f) * level;
                    view.panTargetY = fitArea.y - originY + fitArea.h * 0.5f - (node.y + NODE_H * 0.5f) * level;
                }
            }
            if (frame.nodes < 0.999f) {
                view.selected.clear();
                view.dragCluster = -1;
                view.panning = false;
            }
            int focus = -1;
            for (size_t i = 0; i < view.nodes.size(); i++) {
                if (view.nodes[i].id == view.selected) {
                    focus = (int) i;
                }
            }
            if (focus < 0) {
                view.selected.clear();
            }

            float t = 1.0f - std::exp(-ImGui::GetIO().DeltaTime * 18.0f);
            ease(view.zoom, view.zoomTarget, t, 0.0005f);
            ease(view.panX, view.panTargetX, t, 0.05f);
            ease(view.panY, view.panTargetY, t, 0.05f);
            if (view.zoom != view.zoomTarget || view.panX != view.panTargetX || view.panY != view.panTargetY) {
                UiState::keepAnimating();
            }

            float zoom = view.zoom;
            auto screenX = [&view, originX](float wx) { return originX + view.panX + wx * view.zoom; };
            auto screenY = [&view, originY](float wy) { return originY + view.panY + wy * view.zoom; };
            float nodeW = NODE_W * zoom;
            float nodeH = NODE_H * zoom;

            std::vector<float> appear(view.clusters.size(), 1.0f);
            for (size_t i = 0; i < view.clusters.size(); i++) {
                if (frame.nodes >= 0.999f) {
                    break;
                }
                const Cluster& cluster = view.clusters[i];
                float distance = std::hypot(screenX(cluster.x + cluster.w * 0.5f) - centreX,
                                            screenY(cluster.y + cluster.h * 0.5f) - centreY);
                float local =
                        std::clamp((frame.nodes - std::min(1.0f, distance / reach) * 0.45f) / 0.55f, 0.0f, 1.0f);
                appear[i] = 1.0f - (1.0f - local) * (1.0f - local) * (1.0f - local);
            }
            std::map<std::string, size_t> sources;
            for (size_t i = 0; i < frame.rows.size(); i++) {
                sources["file:" + detail::stemOf(frame.rows[i].file)] = i;
            }
            std::vector<int> sourceOf(view.nodes.size(), -1);
            std::vector<float> landing(view.nodes.size(), 1.0f);
            if (frame.morph < 0.999f) {
                for (size_t i = 0; i < view.nodes.size(); i++) {
                    auto found = sources.find(view.nodes[i].id);
                    if (found == sources.end()) {
                        continue;
                    }
                    sourceOf[i] = (int) found->second;
                    float start = 0.06f + (float) found->second * 0.02f;
                    landing[i] = easeInOut(std::clamp((frame.morph - start) / 0.42f, 0.0f, 1.0f));
                }
            }
            auto appearOf = [&](int node) {
                int cluster = view.nodes[(size_t) node].cluster;
                return cluster >= 0 && cluster < (int) appear.size() ? appear[(size_t) cluster] : frame.nodes;
            };

            std::string openId = "mods#graph#open#" + key;
            std::string pickId = "mods#graph#pick#" + key;
            if (!view.selected.empty() && view.selected != view.expanded) {
                view.expanded = view.selected;
                view.picking = view.pickNext;
                view.pickNext = false;
                view.card.scroll = 0.0f;
                UiState::remove(openId);
                UiState::remove(pickId);
            }
            int shown = -1;
            float open = 0.0f;
            for (size_t i = 0; i < view.nodes.size() && !view.expanded.empty(); i++) {
                if (view.nodes[i].id == view.expanded) {
                    shown = (int) i;
                }
            }
            if (shown >= 0) {
                open = UiState::motionFrom(openId, view.selected.empty() ? 0.0f : 1.0f, 16.0f, 0.0f);
                if (view.selected.empty() && open < 0.02f) {
                    view.expanded.clear();
                    view.picking = false;
                    view.card.grip = 0;
                    shown = -1;
                }
            } else {
                view.expanded.clear();
                view.card.grip = 0;
            }
            if (shown >= 0 && view.nodes[(size_t) shown].kind != Kind::Local) {
                view.picking = false;
            }
            float reveal = 1.0f - (1.0f - open) * (1.0f - open) * (1.0f - open);
            float pickMotion = UiState::motionFrom(pickId, view.picking ? 1.0f : 0.0f, 14.0f, 0.0f);
            float pick = pickMotion * pickMotion * (3.0f - 2.0f * pickMotion);
            Detail info;
            Area card;
            if (shown >= 0) {
                float cardW = view.card.sized
                        ? std::clamp(view.card.w, CARD_MIN_W, std::max(CARD_MIN_W, fitArea.w - 24.0f))
                        : CARD_W;
                float limit = std::max(CARD_MIN_H, fitArea.h - 8.0f);
                info = detail::detailOf(list, view, shown, cardW,
                                        view.card.sized ? std::min(view.card.h, limit) : 0.0f);
                const Node& node = view.nodes[(size_t) shown];
                float nx = screenX(node.x);
                float ny = screenY(node.y);
                float height = detail::cardHeight(info, view, pick, limit);
                float lowX = fitArea.x + 12.0f;
                float lowY = fitArea.y + 12.0f;
                float tx = std::clamp(nx, lowX, std::max(lowX, fitArea.x + fitArea.w - 12.0f - cardW));
                float ty = std::clamp(ny, lowY, std::max(lowY, fitArea.y + fitArea.h - 12.0f - height));
                if (view.card.pinned) {
                    float pinnedX = fitArea.x + 4.0f;
                    float pinnedY = fitArea.y + 4.0f;
                    tx = std::clamp(view.card.x, pinnedX, std::max(pinnedX, fitArea.x + fitArea.w - 4.0f - cardW));
                    ty = std::clamp(view.card.y, pinnedY, std::max(pinnedY, fitArea.y + fitArea.h - 4.0f - height));
                }
                card = Area{UiRender::lerp(nx, tx, reveal), UiRender::lerp(ny, ty, reveal),
                            UiRender::lerp(nodeW, cardW, reveal), UiRender::lerp(nodeH, height, reveal)};
                view.card.scroll = std::clamp(view.card.scroll, 0.0f, std::max(0.0f, info.height - height));
            }

            float toolsW = 5.0f * TOOL_STEP - 4.0f + 8.0f;
            float toolsH = 36.0f;
            float toolsX = fitArea.x + fitArea.w - 14.0f - toolsW;
            float toolsY = fitArea.y + fitArea.h - 14.0f - toolsH;
            float mx = NewUi::mouseX;
            float my = NewUi::mouseY;
            bool inHole = false;
            for (const Area& hole : frame.holes) {
                inHole = inHole || NewUi::rawHit(hole.x, hole.y, hole.w, hole.h);
            }
            bool overTools = NewUi::rawHit(toolsX, toolsY, toolsW, toolsH);
            bool overCard = shown >= 0 && NewUi::rawHit(card.x, card.y, card.w, card.h);
            bool canvasHover = !blocked && NewUi::hit(clip.x, clip.y, clip.w, clip.h) && my >= frame.inputTop &&
                    !inHole && !overTools && !overCard;

            int hovered = view.dragNode >= 0 && view.dragNode < (int) view.nodes.size() ? view.dragNode : -1;
            int hoveredCluster = view.dragCluster;
            if (canvasHover && !view.panning && view.dragCluster < 0 && view.dragNode < 0) {
                for (int i = (int) view.nodes.size() - 1; i >= 0; i--) {
                    const Node& node = view.nodes[(size_t) i];
                    if (NewUi::rawHit(screenX(node.x), screenY(node.y), nodeW, nodeH)) {
                        hovered = i;
                        break;
                    }
                }
                if (hovered < 0 && detail::movable) {
                    for (int i = (int) view.clusters.size() - 1; i >= 0; i--) {
                        const Cluster& cluster = view.clusters[(size_t) i];
                        if (NewUi::rawHit(screenX(cluster.x), screenY(cluster.y), cluster.w * zoom, cluster.h * zoom)) {
                            hoveredCluster = i;
                            break;
                        }
                    }
                }
            }
            int highlight = focus >= 0 ? focus : hovered;
            std::vector<bool> related(view.nodes.size(), false);
            if (focus >= 0) {
                for (const Edge& edge : view.edges) {
                    if (edge.from == focus || edge.to == focus) {
                        related[(size_t) edge.from] = true;
                        related[(size_t) edge.to] = true;
                    }
                }
            }

            UiRender::scissor(clip.x + 1.0f, clip.y + 1.0f, clip.w - 2.0f, clip.h - 2.0f);
            grid(view, originX, originY, clip, centreX, centreY, frame.grid);

            for (size_t i = 0; i < view.clusters.size(); i++) {
                const Cluster& cluster = view.clusters[i];
                if (appear[i] <= 0.001f) {
                    continue;
                }
                float cx = screenX(cluster.x);
                float cy = screenY(cluster.y);
                float cw = cluster.w * zoom;
                float ch = cluster.h * zoom;
                if (cx + cw < clip.x || cx > clip.x + clip.w || cy + ch < clip.y || cy > clip.y + clip.h) {
                    continue;
                }
                float saved = UiRender::alphaMul;
                UiRender::alphaMul = saved * appear[i];
                bool absent = cluster.hub >= 0 && detail::missing(view.nodes[(size_t) cluster.hub]);
                float radius = CLUSTER_RADIUS * zoom;
                UiRender::roundRect(cx, cy, cw, ch, radius, detail::withAlpha(UiTheme::textPrimary(), 0.035f));
                if ((int) i == hoveredCluster) {
                    UiRender::roundRect(cx, cy, cw, ch, radius, detail::withAlpha(UiTheme::textPrimary(), 0.03f));
                }
                UiRender::outline(cx, cy, cw, ch, radius,
                                  absent ? detail::withAlpha(UiTheme::danger(), 0.45f)
                                         : UiTheme::border(UiTheme::outlineSoft()));
                if (cluster.hub < 0) {
                    std::string title =
                            (cluster.title.empty() ? std::string(I18n::tr("ui.instances.mods.graph_no_deps"))
                                                   : cluster.title) +
                            "  " + std::to_string(cluster.members.size());
                    zoomText(UiFont::fitEnd(title, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, cluster.w - 2.0f * PAD),
                             cx + (PAD + 4.0f) * zoom, cy + PAD * zoom, TITLE_H * zoom, UiTheme::textMuted(),
                             UiWidgets::TEXT_SMALL, zoom, view.zoomTarget);
                } else if (cluster.lanes >= 2) {
                    int dependents = view.nodes[(size_t) cluster.hub].dependents;
                    std::string caption = I18n::trf(dependents == 1
                                                            ? I18n::key("ui.instances.mods.graph_required_by_one")
                                                            : I18n::key("ui.instances.mods.graph_required_by_other"),
                                                    dependents);
                    float captionOffset = PAD + NODE_W + 14.0f;
                    zoomText(UiFont::fitEnd(caption, UiFont::MEDIUM, UiWidgets::TEXT_SMALL,
                                            cluster.w - captionOffset - PAD),
                             cx + captionOffset * zoom, cy + PAD * zoom, NODE_H * zoom, UiTheme::textMuted(),
                             UiWidgets::TEXT_SMALL, zoom, view.zoomTarget);
                }
                UiRender::alphaMul = saved;
            }

            struct Joint {
                float x = 0.0f;
                float y = 0.0f;
                ImU32 ink = 0;
            };
            std::vector<Joint> joints;
            if (highlight >= 0 && frame.nodes > 0.001f) {
                UiRender::flush();
                ImDrawList* drawList = UiRender::drawList();
                float unit = UiRender::unit();
                bool strong = focus >= 0;
                float head = UiRender::lerp(nodeH, CARD_HEAD, reveal);
                auto bounds = [&](int index, float& left, float& width, float& anchor) {
                    if (index == shown) {
                        left = card.x;
                        width = card.w;
                        anchor = card.y + head * 0.5f;
                        return;
                    }
                    const Node& node = view.nodes[(size_t) index];
                    left = screenX(node.x);
                    width = nodeW;
                    anchor = screenY(node.y) + nodeH * 0.5f;
                };
                float dot = UiRender::transformW(std::max(2.0f, 3.0f * zoom)) * unit;
                for (const Edge& edge : view.edges) {
                    if (edge.from != highlight && edge.to != highlight) {
                        continue;
                    }
                    float ax;
                    float aw;
                    float ay;
                    float bx;
                    float bw;
                    float by;
                    bounds(edge.from, ax, aw, ay);
                    bounds(edge.to, bx, bw, by);
                    float gap = 8.0f * zoom;
                    float x0;
                    float x3;
                    float c0;
                    float c3;
                    if (bx >= ax + aw + gap) {
                        x0 = ax + aw;
                        x3 = bx;
                        float bend = std::max((x3 - x0) * 0.5f, std::min(30.0f * zoom, x3 - x0));
                        c0 = x0 + bend;
                        c3 = x3 - bend;
                    } else if (bx + bw <= ax - gap) {
                        x0 = ax;
                        x3 = bx + bw;
                        float bend = std::max((x0 - x3) * 0.5f, std::min(30.0f * zoom, x0 - x3));
                        c0 = x0 - bend;
                        c3 = x3 + bend;
                    } else if (bx + bw * 0.5f >= ax + aw * 0.5f) {
                        x0 = ax + aw;
                        x3 = bx + bw;
                        c0 = std::max(x0, x3) + 30.0f * zoom + std::fabs(by - ay) * 0.2f;
                        c3 = c0;
                    } else {
                        x0 = ax;
                        x3 = bx;
                        c0 = std::min(x0, x3) - 30.0f * zoom - std::fabs(by - ay) * 0.2f;
                        c3 = c0;
                    }
                    const Node& from = view.nodes[(size_t) edge.from];
                    bool dependency = edge.to == highlight;
                    uint32_t color = edge.link == Link::Integration                    ? UiRender::color(91, 181, 219)
                            : edge.link == Link::Incompatible || detail::missing(from) ? UiTheme::danger()
                            : dependency                                               ? UiTheme::accent()
                                                                                       : UiTheme::textSecondary();
                    bool solid = edge.required || edge.link == Link::Integration || edge.link == Link::Incompatible;
                    float alpha = (strong ? 0.9f : 0.55f) * (solid ? 1.0f : 0.5f) * frame.nodes;
                    ImU32 ink = imColor(detail::withAlpha(color, alpha));
                    float thickness =
                            UiRender::transformW((strong ? 1.8f : 1.3f) * std::clamp(zoom, 0.6f, 1.2f)) * unit;
                    drawList->AddBezierCubic(point(x0, ay), point(c0, ay), point(c3, by), point(x3, by), ink,
                                             thickness);
                    if (edge.to == shown) {
                        joints.push_back(Joint{x3, by, ink});
                    } else {
                        drawList->AddCircleFilled(point(x3, by), dot, ink);
                    }
                    if (edge.from == shown) {
                        joints.push_back(Joint{x0, ay, ink});
                    }
                }
            }

            for (size_t i = 0; i < view.nodes.size(); i++) {
                const Node& node = view.nodes[i];
                float grow = sourceOf[i] >= 0 ? (landing[i] >= 0.999f ? 1.0f : 0.0f) : appearOf((int) i);
                if (grow <= 0.001f || (int) i == shown) {
                    continue;
                }
                float scale = 0.85f + 0.15f * grow;
                float nx = screenX(node.x) + nodeW * (1.0f - scale) * 0.5f;
                float ny = screenY(node.y) + nodeH * (1.0f - scale) * 0.5f;
                if (nx + nodeW < clip.x || nx > clip.x + clip.w || ny + nodeH < clip.y || ny > clip.y + clip.h) {
                    continue;
                }
                bool dim = !matches(list, node, query) || (focus >= 0 && !related[i] && (int) i != focus);
                drawNode(key, list, node, nx, ny, zoom * scale, (int) i == hovered, node.id == view.selected, dim, grow,
                         view.zoomTarget);
            }

            for (size_t i = 0; i < view.nodes.size(); i++) {
                if (sourceOf[i] < 0 || landing[i] >= 0.999f) {
                    continue;
                }
                const Node& node = view.nodes[i];
                morphNode(key, list, node, frame.rows[(size_t) sourceOf[i]].area, screenX(node.x), screenY(node.y),
                          zoom, landing[i]);
            }

            double now = ImGui::GetTime();
            view.pending.erase(std::remove_if(view.pending.begin(), view.pending.end(),
                                              [now](const Pending& item) { return now - item.since > 15.0; }),
                               view.pending.end());
            for (const Pending& item : view.pending) {
                float gx = screenX(item.x);
                float gy = screenY(item.y);
                float radius = 9.0f * zoom;
                UiRender::roundRect(gx, gy, nodeW, nodeH, radius, detail::withAlpha(UiTheme::surfaceRaised(), 0.75f));
                UiRender::outline(gx, gy, nodeW, nodeH, radius, detail::withAlpha(UiTheme::accent(), 0.7f));
                Page::spinner(gx + 19.0f * zoom, gy + nodeH * 0.5f, std::max(3.0f, 6.0f * zoom), UiTheme::accent());
                std::string name = UiFont::fitEnd(item.name, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, NODE_W - 46.0f);
                zoomText(name, gx + 37.0f * zoom, gy, nodeH, UiTheme::textSecondary(), UiWidgets::TEXT_CONTROL, zoom,
                         view.zoomTarget);
            }
            if (!view.pending.empty()) {
                UiState::keepAnimating();
            }

            float savedTools = UiRender::alphaMul;
            UiRender::alphaMul = savedTools * frame.nodes;
            UiRender::shadow(toolsX, toolsY, toolsW, toolsH, 10.0f, 12.0f, 4.0f, UiTheme::shadow());
            UiRender::roundRect(toolsX, toolsY, toolsW, toolsH, 10.0f, UiTheme::surface());
            UiRender::outline(toolsX, toolsY, toolsW, toolsH, 10.0f, UiTheme::border(UiTheme::outlineSoft()));
            float toolX = toolsX + 4.0f;
            float toolY = toolsY + 4.0f;
            float middleX = fitArea.x - originX + fitArea.w * 0.5f;
            float middleY = fitArea.y - originY + fitArea.h * 0.5f;
            if (Page::iconButton("mods#graph#out", 0xf068, std::string(I18n::tr("common.zoom_out")),
                                 toolX, toolY, blocked)) {
                detail::zoomAt(view, view.zoomTarget / 1.25f, middleX, middleY);
                view.touched = true;
            }
            if (Page::iconButton("mods#graph#in", 0xf067, std::string(I18n::tr("common.zoom_in")),
                                 toolX + TOOL_STEP, toolY, blocked)) {
                detail::zoomAt(view, view.zoomTarget * 1.25f, middleX, middleY);
                view.touched = true;
            }
            if (Page::iconButton("mods#graph#fit", 0xf065, std::string(I18n::tr("ui.instances.mods.graph_fit_view")),
                                 toolX + 2.0f * TOOL_STEP, toolY, blocked)) {
                detail::fit(view, fitArea.x - originX, fitArea.y - originY, fitArea.w, fitArea.h, false);
                view.touched = false;
            }
            if (Page::iconButton("mods#graph#layout", 0xf0e2,
                                 std::string(I18n::tr("ui.instances.mods.graph_reset_layout")),
                                 toolX + 3.0f * TOOL_STEP, toolY, blocked)) {
                view.touched = false;
                view.moved.clear();
                view.pinned.clear();
                view.pending.clear();
                view.signature.clear();
                view.fitted = false;
                view.card = Card();
                detail::touch(view);
            }
            if (Page::iconButton("mods#graph#lock", detail::movable ? 0xf3c1 : 0xf023,
                                 std::string(I18n::tr(detail::movable
                                                              ? I18n::key("ui.instances.mods.graph_lock_groups")
                                                              : I18n::key("ui.instances.mods.graph_unlock_groups"))),
                                 toolX + 4.0f * TOOL_STEP, toolY, blocked)) {
                detail::movable = !detail::movable;
            }
            UiRender::alphaMul = savedTools;
            if (shown >= 0) {
                detail::detailCard(key, list, view, shown, info, card, reveal, pick, blocked || view.selected.empty());
                if (!joints.empty()) {
                    UiRender::flush();
                    ImDrawList* drawList = UiRender::drawList();
                    float radius = UiRender::transformW(3.5f) * UiRender::unit();
                    for (const Joint& joint : joints) {
                        drawList->AddCircleFilled(point(joint.x, joint.y), radius, joint.ink);
                    }
                }
            }
            UiRender::unscissor();

            if (shown >= 0 && reveal > 0.99f) {
                detail::cardGestures(view, card, fitArea, pick < 0.001f, blocked || view.selected.empty());
                if (pick < 0.001f && !blocked &&
                    NewUi::rawHit(card.x, card.y + CARD_HEAD, card.w, card.h - CARD_HEAD)) {
                    float scrollDelta = NewUi::wheel() * 60.0f + NewUi::wheelPixels();
                    if (scrollDelta != 0.0f) {
                        view.card.scroll = std::clamp(view.card.scroll - scrollDelta, 0.0f,
                                                      std::max(0.0f, info.height - card.h));
                    }
                }
            }

            float zoomWheel = NewUi::wheel() + NewUi::wheelPixels() / 60.0f;
            if (canvasHover && zoomWheel != 0.0f) {
                detail::zoomAt(view, view.zoomTarget * std::pow(1.15f, zoomWheel), mx - originX, my - originY);
                view.touched = true;
            }
            if (canvasHover && NewUi::pendingClick && !NewUi::clickConsumed) {
                NewUi::clickConsumed = true;
                std::string pressed = hovered >= 0 ? view.nodes[(size_t) hovered].id : std::string();
                bool twice = !pressed.empty() && pressed == view.lastPressed && now - view.lastPress < DOUBLE_CLICK;
                view.lastPress = twice ? -1.0 : now;
                view.lastPressed = pressed;
                view.pressX = view.lastX = mx;
                view.pressY = view.lastY = my;
                view.dragged = false;
                if (hovered >= 0 && view.pinned.count(view.nodes[(size_t) hovered].id) != 0 && !twice) {
                    view.dragNode = hovered;
                } else if (hovered >= 0) {
                    const Node& node = view.nodes[(size_t) hovered];
                    view.selected = node.id;
                    if (twice && node.kind == Kind::Local) {
                        view.picking = true;
                    } else if (twice && detail::openable(node)) {
                        detail::model->open(node.id);
                    }
                } else if (hoveredCluster >= 0) {
                    view.dragCluster = hoveredCluster;
                } else {
                    view.panning = true;
                }
            }
            if (view.dragNode >= 0) {
                if (view.dragNode >= (int) view.nodes.size()) {
                    view.dragNode = -1;
                } else if (NewUi::mouseDown) {
                    if (!view.dragged && (std::fabs(mx - view.pressX) > 3.0f || std::fabs(my - view.pressY) > 3.0f)) {
                        view.dragged = true;
                    }
                    if (view.dragged) {
                        Node& node = view.nodes[(size_t) view.dragNode];
                        node.x += (mx - view.lastX) / zoom;
                        node.y += (my - view.lastY) / zoom;
                        view.pinned[node.id] = {node.x, node.y};
                        detail::touch(view);
                    }
                    view.lastX = mx;
                    view.lastY = my;
                } else {
                    if (!view.dragged) {
                        view.selected = view.nodes[(size_t) view.dragNode].id;
                    }
                    view.dragNode = -1;
                }
            }
            if (view.dragCluster >= 0 || view.panning) {
                if (NewUi::mouseDown) {
                    if (!view.dragged && (std::fabs(mx - view.pressX) > 3.0f || std::fabs(my - view.pressY) > 3.0f)) {
                        view.dragged = true;
                    }
                    if (view.dragged) {
                        view.touched = true;
                        float dx = mx - view.lastX;
                        float dy = my - view.lastY;
                        if (view.dragCluster >= 0 && view.dragCluster < (int) view.clusters.size()) {
                            Cluster& cluster = view.clusters[(size_t) view.dragCluster];
                            cluster.x += dx / zoom;
                            cluster.y += dy / zoom;
                            view.moved[cluster.id] = {cluster.x, cluster.y};
                            detail::touch(view);
                            detail::place(view);
                        } else if (view.panning) {
                            view.panX += dx;
                            view.panY += dy;
                            view.panTargetX = view.panX;
                            view.panTargetY = view.panY;
                        }
                    }
                    view.lastX = mx;
                    view.lastY = my;
                } else {
                    if (!view.dragged) {
                        view.selected.clear();
                    }
                    view.dragCluster = -1;
                    view.panning = false;
                }
            }
            if (canvasHover && hovered >= 0 && NewUi::rightClick) {
                NewUi::rightClick = false;
                nodeMenu(key, list, view.nodes[(size_t) hovered], mx, my);
            }
            if (canvasHover && hovered >= 0) {
                UiCursor::hand();
            }
            if (std::fabs(view.panTargetX - view.lastPanX) > 0.01f ||
                std::fabs(view.panTargetY - view.lastPanY) > 0.01f ||
                std::fabs(view.zoomTarget - view.lastZoom) > 0.0001f) {
                view.lastPanX = view.panTargetX;
                view.lastPanY = view.panTargetY;
                view.lastZoom = view.zoomTarget;
                detail::touch(view);
            }
            bool idle = view.dragCluster < 0 && view.dragNode < 0 && !view.panning;
            if (entry != nullptr && view.dirty && idle &&
                (ImGui::GetTime() - view.changedAt > 0.8 || frame.nodes < 1.0f)) {
                detail::save(view, *entry);
            }
        }
    }

    void draw(const Instances::Entry& entry, const std::string& query, const Frame& frame, bool blocked) {
        detail::model = nullptr;
        render(entry.key, &entry, Mods::of(entry.key), nullptr, query, frame, blocked);
    }

    void drawModel(const std::string& key, const Model& source, const std::string& query, const Frame& frame,
                   bool blocked) {
        static const Mods::List none = [] {
            Mods::List list;
            list.loading = false;
            return list;
        }();
        detail::model = &source;
        render(key, nullptr, none, &source, query, frame, blocked);
        detail::model = nullptr;
    }

    void pin(const std::string& key, const std::vector<std::filesystem::path>& files, float x, float y) {
        View& view = detail::views[key];
        double now = ImGui::GetTime();
        float zoom = std::max(0.05f, view.zoom);
        float worldX = (x - view.originX - view.panX) / zoom - NODE_W * 0.5f;
        float worldY = (y - view.originY - view.panY) / zoom - NODE_H * 0.5f;
        for (size_t i = 0; i < files.size(); i++) {
            Pending item;
            item.id = "file:" + detail::stemOf(files[i]);
            item.name = blb::path_to_utf8(files[i].filename());
            item.x = worldX;
            item.y = worldY + (float) i * ROW_STEP;
            item.since = now;
            view.pending.erase(std::remove_if(view.pending.begin(), view.pending.end(),
                                              [&item](const Pending& old) { return old.id == item.id; }),
                               view.pending.end());
            view.pinned.erase(item.id);
            view.pending.push_back(std::move(item));
        }
        view.signature.clear();
    }

    void preview(const std::string& key, const std::string& label, float x, float y) {
        auto found = detail::views.find(key);
        float zoom = found != detail::views.end() ? found->second.zoom : 1.0f;
        float raster = found != detail::views.end() ? found->second.zoomTarget : 1.0f;
        float w = NODE_W * zoom;
        float h = NODE_H * zoom;
        float left = x - w * 0.5f;
        float top = y - h * 0.5f;
        float radius = 9.0f * zoom;
        UiRender::shadow(left, top, w, h, radius, 14.0f, 5.0f, UiTheme::shadow());
        UiRender::roundRect(left, top, w, h, radius, detail::withAlpha(UiTheme::surfaceRaised(), 0.85f));
        UiRender::outline(left, top, w, h, radius, UiTheme::accent(), 0xF, 1.4f);
        scaledGlyph(0xf56f, left + 19.0f * zoom, y, UiTheme::accentText(), 10.0f, zoom);
        std::string text = UiFont::fitEnd(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, NODE_W - 46.0f);
        zoomText(text, left + 37.0f * zoom, top, h, UiTheme::textPrimary(), UiWidgets::TEXT_CONTROL, zoom, raster);
    }

}
