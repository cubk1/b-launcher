#include "ui/imgui/screens/instances/ModGraphInternal.h"
#include "app/downloads/Addons.h"
#include "app/downloads/ModNames.h"
#include "app/instances/ModManager.h"
#include "app/instances/Mods.h"
#include "app/system/Platform.h"
#include "ui/imgui/screens/instances/ModVersionPicker.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/Textures.h"

#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/value/Bind.h"
#include "ui/imgui/widget/ToggleWidget.h"

#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>
#include <core/modpack/mods.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

namespace ModGraph::detail {

    namespace blb = b_launcher_base;

    namespace {
        constexpr float LABEL_MIN_W = 52.0f;
        constexpr float LABEL_GAP = 12.0f;
        constexpr float ABOUT_LINE = 17.0f;
        constexpr int ABOUT_LINES = 3;
        constexpr int ABOUT_MAX_LINES = 20;
        constexpr int PICK_ROWS = 8;
        constexpr float PICK_H = 10.0f + Page::FIELD_H + 8.0f + PICK_ROWS * 34.0f + 12.0f;
        constexpr float CARD_ROW = 26.0f;
        constexpr float CARD_GRIP = 7.0f;

        enum : int { GRIP_LEFT = 1, GRIP_RIGHT = 2, GRIP_TOP = 4, GRIP_BOTTOM = 8, GRIP_MOVE = 16 };

        std::string joinLinked(const View& view, int focus, Link kind) {
            std::string out;
            std::string_view separator = I18n::tr("common.list_separator");
            for (const Edge& edge : view.edges) {
                if (edge.link != kind || (edge.from != focus && edge.to != focus)) {
                    continue;
                }
                if (!out.empty()) {
                    out.append(separator);
                }
                out += nameOf(view.nodes[(size_t) (edge.from == focus ? edge.to : edge.from)]);
            }
            return out;
        }

        std::string joinNames(const View& view, int focus, bool preds) {
            std::string out;
            std::string_view separator = I18n::tr("common.list_separator");
            for (const Edge& edge : view.edges) {
                if (edge.link == Link::Integration || edge.link == Link::Incompatible) {
                    continue;
                }
                int other = preds ? (edge.to == focus ? edge.from : -1) : (edge.from == focus ? edge.to : -1);
                if (other < 0) {
                    continue;
                }
                if (!out.empty()) {
                    out.append(separator);
                }
                out += nameOf(view.nodes[(size_t) other]);
            }
            return out.empty() ? std::string(I18n::tr("common.none")) : out;
        }

        std::string sizeText(std::uint64_t bytes) {
            char text[32];
            if (bytes >= (1ull << 20)) {
                std::snprintf(text, sizeof(text), "%.1f MB", (double) bytes / 1048576.0);
            } else {
                std::snprintf(text, sizeof(text), "%.0f KB", (double) bytes / 1024.0);
            }
            return text;
        }

        std::string platformName(blb::modpack::mod_platform platform) {
            switch (platform) {
                case blb::modpack::mod_platform::fabric: return "Fabric";
                case blb::modpack::mod_platform::quilt: return "Quilt";
                case blb::modpack::mod_platform::forge: return "Forge";
                case blb::modpack::mod_platform::neoforge: return "NeoForge";
                case blb::modpack::mod_platform::legacy_forge:
                    return std::string(I18n::tr("ui.instances.mods.platform_legacy_forge"));
                case blb::modpack::mod_platform::liteloader: return "LiteLoader";
            }
            return {};
        }

        std::string joined(const std::vector<std::string>& items) {
            std::string out;
            std::string_view separator = I18n::tr("common.list_separator");
            for (const std::string& item : items) {
                if (!item.empty()) {
                    if (!out.empty()) {
                        out.append(separator);
                    }
                    out += item;
                }
            }
            return out;
        }

        bool isLink(const std::string& url) {
            return url.rfind("http", 0) == 0;
        }

        // The card's content follows its width and, when the user has sized it, its height: the description takes the room
        // the rows leave free instead of a fixed three lines.
        float cardFooter(const Detail& info) {
            return info.buttons ? 8.0f + Page::FIELD_H + 14.0f : 14.0f;
        }

        void cardHeader(const std::string& key, const Mods::List& list, const Node& node, const Area& area,
                        bool picking, bool blocked, View& view) {
            float left = area.x + 14.0f;
            float right = area.x + area.w - 14.0f;
            const Mods::Mod* mod = node.kind == Kind::Local ? &list.mods[(size_t) node.mod] : nullptr;
            const Item* item = itemOf(node);
            float iconSize = 26.0f;
            float iconY = area.y + (CARD_HEAD - iconSize) * 0.5f;
            uint32_t texture = mod != nullptr ? Textures::of(mod->icon) : 0;
            if (item != nullptr && !item->iconUrl.empty()) {
                texture = Textures::of(Addons::icon(item->iconUrl));
            }
            if (texture != 0) {
                roundIcon(texture, left, iconY, iconSize, 7.0f);
            } else {
                int glyph = node.kind == Kind::Missing ? 0xf071 : node.kind == Kind::Added ? 0xf067 : 0xf12e;
                uint32_t ink = node.kind == Kind::Missing ? UiTheme::danger()
                        : node.kind == Kind::Added        ? UiTheme::accentText()
                                                          : UiTheme::textFaint();
                UiRender::roundRect(left, iconY, iconSize, iconSize, 7.0f, UiTheme::surfaceRaised());
                UiWidgets::icon(Ui::glyph(glyph), left + iconSize * 0.5f, iconY + iconSize * 0.5f, ink, 12.0f);
            }
            float textX = left + iconSize + 10.0f;
            float limit = right;
            if (picking) {
                float closeX = right - 26.0f;
                if (Page::iconButton("mods#graph#card#close", 0xf00d,
                                     std::string(I18n::tr("ui.instances.mods.card_collapse")), closeX,
                                     area.y + (CARD_HEAD - 28.0f) * 0.5f, blocked)) {
                    view.picking = false;
                }
                limit = closeX - 8.0f;
            } else {
                std::string version;
                uint32_t versionInk = UiTheme::textMuted();
                if (item != nullptr) {
                    version = item->version;
                    versionInk = missing(node) ? UiTheme::danger() : UiTheme::textMuted();
                } else if (node.kind == Kind::Missing) {
                    version = std::string(I18n::tr("ui.downloads.graph.missing"));
                    versionInk = UiTheme::danger();
                } else if (mod != nullptr) {
                    const ModManager::Change* change = ModManager::changeFor(key, mod->info.file);
                    version = change != nullptr ? mod->info.version + " → " + change->target.number : mod->info.version;
                    versionInk = change != nullptr ? UiTheme::accentText() : UiTheme::textMuted();
                } else {
                    for (const ModManager::Change& added : ModManager::changes(key)) {
                        if (added.file.empty() && added.projectId == node.projectId) {
                            version = I18n::trf("instances.mod_manager.change_add", added.target.number);
                        }
                    }
                    versionInk = UiTheme::accentText();
                }
                float versionW = std::min(UiFont::width(version, UiFont::MEDIUM, UiWidgets::TEXT_SMALL), 150.0f);
                UiRender::textY(UiFont::fitEnd(version, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, versionW),
                                right - versionW, area.y, CARD_HEAD, versionInk, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                limit = right - versionW - 10.0f;
            }
            UiRender::textY(UiFont::fitEnd(nameOf(node), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, limit - textX), textX,
                            area.y, CARD_HEAD, UiTheme::textPrimary(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            UiRender::hLine(area.x + 12.0f, area.x + area.w - 12.0f, area.y + CARD_HEAD, UiTheme::outlineSoft());
        }

        void cardDetails(const std::string& key, const Mods::List& list, View& view, int focus, const Detail& info,
                         const Area& area, bool blocked, float scroll) {
            const Node& node = view.nodes[(size_t) focus];
            const Mods::Mod* mod = node.kind == Kind::Local ? &list.mods[(size_t) node.mod] : nullptr;
            float left = area.x + 14.0f;
            float right = area.x + area.w - 14.0f;
            float viewTop = area.y + CARD_HEAD;
            float viewBottom = area.y + area.h - cardFooter(info);
            auto shownAt = [viewTop, viewBottom](float rowY, float rowH) {
                return rowY >= viewTop - 0.5f && rowY + rowH <= viewBottom + 0.5f;
            };
            float y = viewTop + 8.0f - scroll;
            for (const std::string& line : info.about) {
                UiRender::textY(line, left, y, ABOUT_LINE, UiTheme::textSecondary(), UiFont::MEDIUM,
                                UiWidgets::TEXT_SMALL);
                y += ABOUT_LINE;
            }
            if (!info.about.empty()) {
                y += 6.0f;
            }
            std::string enabledLabel = info.toggle && mod != nullptr
                    ? std::string(I18n::tr("ui.instances.page.enable"))
                    : std::string();
            float labelW = LABEL_MIN_W;
            if (!enabledLabel.empty()) {
                labelW = std::max(labelW,
                                  UiFont::width(enabledLabel, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + LABEL_GAP);
            }
            for (const auto& row : info.rows) {
                labelW = std::max(labelW, UiFont::width(row.first, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + LABEL_GAP);
            }
            labelW = std::min(labelW, std::max(LABEL_MIN_W, (right - left) * 0.42f));
            float labelRoom = std::max(24.0f, labelW - LABEL_GAP);
            if (info.toggle && mod != nullptr) {
                UiRender::textY(UiFont::fitEnd(enabledLabel, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, labelRoom), left, y,
                                CARD_ROW, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                std::filesystem::path file = mod->info.file;
                bool enabled = mod->info.enabled;
                auto flag = std::make_shared<FlagBinding>(
                        "mods#graph#card#enabled", [enabled] { return enabled; },
                        [key, file](bool on) { Mods::setEnabled(key, file, on); });
                ToggleWidget toggle("mods#graph#card#enabled", flag, true);
                float toggleX = left + labelW;
                float toggleY = y + (CARD_ROW - 18.0f) * 0.5f;
                toggle.bounds(toggleX, toggleY, 30.0f, 18.0f)
                        .hitArea(toggleX - 4.0f, y + 2.0f, 38.0f, CARD_ROW - 4.0f)
                        .block(blocked || !shownAt(y, CARD_ROW));
                toggle.paint();
                y += CARD_ROW;
            }
            for (const auto& row : info.rows) {
                UiRender::textY(UiFont::fitEnd(row.first, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, labelRoom), left, y,
                                CARD_ROW, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                float valueX = left + labelW;
                std::string fitted = UiFont::fitEnd(row.second, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, right - valueX);
                UiRender::textY(fitted, valueX, y, CARD_ROW, UiTheme::textPrimary(), UiFont::MEDIUM,
                                UiWidgets::TEXT_SMALL);
                if (fitted != row.second && !blocked && shownAt(y, CARD_ROW) &&
                    NewUi::hit(valueX, y, right - valueX, CARD_ROW)) {
                    Page::tooltip(row.second, valueX, y, right - valueX, CARD_ROW);
                }
                y += CARD_ROW;
            }
            if (!info.buttons) {
                return;
            }
            float buttonY = area.y + area.h - 14.0f - Page::FIELD_H;
            if (node.kind == Kind::Remote) {
                std::string label(I18n::tr("ui.instances.mods.graph_view_details"));
                float buttonW = Page::buttonWidth(label, 0xf05a);
                if (Page::button("mods#graph#card#open", label, left, buttonY, buttonW, true, blocked, 0xf05a)) {
                    model->open(node.id);
                }
                return;
            }
            if (node.kind == Kind::Missing) {
                std::string label(I18n::tr("ui.instances.mods.add_dependency"));
                float buttonW = Page::buttonWidth(label, 0xf067);
                bool busy = ModManager::adding(key, node.projectId);
                if (Page::button("mods#graph#card#add", label, left, buttonY, buttonW, true, blocked || busy, 0xf067)) {
                    ModManager::addProject(key, node.projectId);
                }
                return;
            }
            if (node.kind == Kind::Added) {
                std::string label(I18n::tr("ui.panel.edit.undo"));
                float buttonW = Page::buttonWidth(label, 0xf0e2);
                if (Page::button("mods#graph#card#undo", label, left, buttonY, buttonW, false, blocked, 0xf0e2)) {
                    ModManager::Change change;
                    change.projectId = node.projectId;
                    ModManager::unstage(key, change);
                }
                return;
            }
            std::string pick(I18n::tr("ui.instances.mods.switch_version"));
            float pickW = Page::buttonWidth(pick, 0xf021);
            if (Page::button("mods#graph#card#pick", pick, left, buttonY, pickW, true, blocked, 0xf021)) {
                view.picking = true;
            }
            float linkY = buttonY + (Page::FIELD_H - 28.0f) * 0.5f;
            float limit = left + pickW + 10.0f;
            float linkX = right - 26.0f;
            if (linkX >= limit &&
                Page::iconButton("mods#graph#card#reveal", 0xf07c,
                                 std::string(I18n::tr("ui.instances.screenshots.reveal_in_folder")), linkX, linkY, blocked)) {
                Platform::reveal(mod->info.file);
            }
            if (long long wiki = ModManager::wikiId(*mod); wiki > 0) {
                linkX -= 30.0f;
                if (linkX >= limit &&
                    Page::iconButton("mods#graph#card#wiki", 0xf02d,
                                     std::string(I18n::tr("ui.instances.mods.view_on_mcmod")), linkX, linkY, blocked)) {
                    Platform::openUrl("https://www.mcmod.cn/class/" + std::to_string(wiki) + ".html");
                }
            }
            const std::tuple<std::string, int, const char*, I18n::key_id> links[] = {
                    {mod->info.homepage, 0xf0ac, "home", I18n::key("system.features.section_home")},
                    {mod->info.sources, 0xf121, "source", I18n::key("downloads.projects.link_source")},
                    {mod->info.issues, 0xf188, "issues", I18n::key("downloads.projects.link_issues")}};
            for (const auto& [url, glyph, linkId, hint] : links) {
                if (!isLink(url)) {
                    continue;
                }
                linkX -= 30.0f;
                if (linkX < limit) {
                    break;
                }
                if (Page::iconButton(std::string("mods#graph#card#link#") + linkId, glyph,
                                     std::string(I18n::tr(hint)), linkX, linkY, blocked)) {
                    Platform::openUrl(url);
                }
            }
        }

        int gripAt(const Area& card, float x, float y) {
            bool left = x >= card.x - CARD_GRIP && x <= card.x + CARD_GRIP;
            bool right = x >= card.x + card.w - CARD_GRIP && x <= card.x + card.w + CARD_GRIP;
            bool top = y >= card.y - CARD_GRIP && y <= card.y + CARD_GRIP;
            bool bottom = y >= card.y + card.h - CARD_GRIP && y <= card.y + card.h + CARD_GRIP;
            bool across = x >= card.x - CARD_GRIP && x <= card.x + card.w + CARD_GRIP;
            bool down = y >= card.y - CARD_GRIP && y <= card.y + card.h + CARD_GRIP;
            int grip = 0;
            if (left && down) grip |= GRIP_LEFT;
            if (right && down) grip |= GRIP_RIGHT;
            if (top && across) grip |= GRIP_TOP;
            if (bottom && across) grip |= GRIP_BOTTOM;
            return grip;
        }

        void cardCursor(int grip) {
            bool horizontal = (grip & (GRIP_LEFT | GRIP_RIGHT)) != 0;
            bool vertical = (grip & (GRIP_TOP | GRIP_BOTTOM)) != 0;
            if (horizontal && vertical) {
                bool falling = (grip & GRIP_LEFT) != 0 ? (grip & GRIP_TOP) != 0 : (grip & GRIP_BOTTOM) != 0;
                if (falling) {
                    UiCursor::resize();
                } else {
                    UiCursor::resizeNESW();
                }
            } else if (horizontal) {
                UiCursor::resizeEW();
            } else if (vertical) {
                UiCursor::resizeNS();
            }
        }
    }

    Detail detailOf(const Mods::List& list, const View& view, int focus, float width, float maxHeight) {
        Detail info;
        const Node& node = view.nodes[(size_t) focus];
        const Mods::Mod* mod = node.kind == Kind::Local ? &list.mods[(size_t) node.mod] : nullptr;
        const Item* item = itemOf(node);
        std::string about;
        if (item != nullptr) {
            about = Ui::trim(item->about);
            info.rows = item->rows;
        }
        if (mod != nullptr) {
            about = Ui::trim(blb::strip_formatting(mod->info.description));
            std::replace(about.begin(), about.end(), '\r', ' ');
            std::string chinese = ModManager::chineseName(*mod);
            if (!chinese.empty()) {
                if (ModNames::original()) {
                    info.rows.push_back({std::string(I18n::tr("ui.instances.mods.card_chinese_name")), chinese});
                } else {
                    info.rows.push_back(
                            {std::string(I18n::tr("ui.instances.mods.card_original_name")), mod->info.name});
                }
            }
            std::string authors = joined(mod->info.authors);
            if (!authors.empty()) {
                info.rows.push_back({std::string(I18n::tr("common.author")), authors});
            }
            if (!mod->info.id.empty()) {
                info.rows.push_back({"ID", mod->info.id});
            }
            std::vector<std::string> platforms;
            for (blb::modpack::mod_platform platform : mod->info.platforms) {
                platforms.push_back(platformName(platform));
            }
            if (!platforms.empty()) {
                info.rows.push_back({std::string(I18n::tr("launch.crash.detail.loader")), joined(platforms)});
            }
            if (!mod->info.license.empty()) {
                info.rows.push_back({std::string(I18n::tr("ui.instances.mods.card_license")), mod->info.license});
            }
        }
        std::replace(about.begin(), about.end(), '\n', ' ');
        info.rows.push_back({std::string(I18n::tr("ui.instances.mods.card_dependencies")), joinNames(view, focus, true)});
        info.rows.push_back(
                {std::string(I18n::tr("ui.instances.mods.card_dependents")), joinNames(view, focus, false)});
        if (std::string linked = joinLinked(view, focus, Link::Integration); !linked.empty()) {
            info.rows.push_back({std::string(I18n::tr("ui.instances.mods.card_integration")), linked});
        }
        if (std::string linked = joinLinked(view, focus, Link::Incompatible); !linked.empty()) {
            info.rows.push_back({std::string(I18n::tr("ui.downloads.dep.incompatible")), linked});
        }
        if (mod != nullptr) {
            info.rows.push_back({std::string(I18n::tr("ui.downloads.graph.row_file")),
                                 mod->info.file_name + "  " + sizeText(mod->info.size)});
        }
        info.toggle = mod != nullptr;
        info.buttons =
                node.kind == Kind::Remote ? openable(node) : node.kind != Kind::Missing || !node.projectId.empty();
        float footer = cardFooter(info);
        float fixed = CARD_HEAD + 8.0f + (float) (info.rows.size() + (info.toggle ? 1 : 0)) * CARD_ROW + footer +
                (about.empty() ? 0.0f : 6.0f);
        int lines = ABOUT_LINES;
        if (maxHeight > 0.0f) {
            lines = std::clamp((int) std::floor((maxHeight - fixed) / ABOUT_LINE), 1, ABOUT_MAX_LINES);
        }
        if (!about.empty()) {
            float room = width - 28.0f;
            std::vector<std::string> wrapped = UiFont::wrap(about, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room);
            if (wrapped.size() > (size_t) lines) {
                std::string tail = wrapped[(size_t) lines - 1];
                for (size_t i = (size_t) lines; i < wrapped.size(); i++) {
                    tail += " " + wrapped[i];
                }
                wrapped.resize((size_t) lines);
                wrapped.back() = UiFont::fitEnd(tail, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room);
            }
            info.about = wrapped;
        }
        info.height = fixed + (float) info.about.size() * ABOUT_LINE;
        return info;
    }

    float cardHeight(const Detail& info, const View& view, float pick, float limit) {
        if (view.card.sized) {
            return std::min(view.card.h, limit);
        }
        return UiRender::lerp(info.height, CARD_HEAD + PICK_H, pick);
    }

    void detailCard(const std::string& key, const Mods::List& list, View& view, int focus, const Detail& info,
                    const Area& area, float reveal, float pick, bool blocked) {
        const Node& node = view.nodes[(size_t) focus];
        float radius = UiRender::lerp(9.0f * view.zoom, 12.0f, reveal);
        float saved = UiRender::alphaMul;
        UiRender::alphaMul = saved * reveal;
        UiRender::shadow(area.x, area.y, area.w, area.h, radius, 16.0f, 6.0f, UiTheme::shadow());
        UiRender::alphaMul = saved;
        UiRender::roundRect(area.x, area.y, area.w, area.h, radius, UiTheme::surface());
        UiRender::outline(area.x, area.y, area.w, area.h, radius,
                          UiRender::mix(UiTheme::accent(), UiTheme::border(UiTheme::outlineSoft()), reveal));
        float content = std::clamp((reveal - 0.35f) / 0.65f, 0.0f, 1.0f);
        if (content <= 0.001f) {
            return;
        }
        blocked = blocked || reveal < 0.9f;
        UiRender::scissor(area.x, area.y, area.w, area.h);
        UiRender::alphaMul = saved * content;
        cardHeader(key, list, node, area, view.picking && pick > 0.5f, blocked, view);
        float footer = cardFooter(info);
        float overflow = std::max(0.0f, info.height - area.h);
        float scroll = std::min(view.card.scroll, overflow);
        if (pick < 0.999f) {
            UiRender::alphaMul = saved * content * (1.0f - pick);
            if (overflow > 0.5f) {
                UiRender::scissor(area.x, area.y + CARD_HEAD, area.w, std::max(0.0f, area.h - CARD_HEAD - footer));
            }
            cardDetails(key, list, view, focus, info, area, blocked || pick > 0.001f, scroll);
            if (overflow > 0.5f) {
                UiRender::unscissor();
            }
        }
        if (pick > 0.001f && node.kind == Kind::Local) {
            UiRender::alphaMul = saved * content * pick;
            const Mods::Mod& mod = list.mods[(size_t) node.mod];
            float pickTop = area.y + CARD_HEAD + 10.0f;
            float pickH = std::max(0.0f, area.h - CARD_HEAD - 22.0f);
            if (ModVersionPicker::list("mods#graph#versions", key, mod, area.x + 12.0f, pickTop, area.w - 24.0f, pickH,
                                       blocked || pick < 0.9f)) {
                view.picking = false;
            }
        }
        if (overflow > 0.5f && pick < 0.001f) {
            UiRender::alphaMul = saved * content;
            float trackX = area.x + area.w - 7.0f;
            float trackY = area.y + CARD_HEAD + 6.0f;
            float trackH = std::max(0.0f, area.h - CARD_HEAD - footer - 12.0f);
            float full = std::max(1.0f, info.height - CARD_HEAD);
            float visible = std::max(1.0f, area.h - CARD_HEAD - footer);
            float thumbH = std::min(trackH, std::max(28.0f, trackH * visible / full));
            float thumbY = trackY + (trackH - thumbH) * (overflow > 0.0f ? scroll / overflow : 0.0f);
            UiRender::roundRect(trackX, trackY, 3.0f, trackH, 1.5f, withAlpha(UiTheme::textPrimary(), 0.06f));
            UiRender::roundRect(trackX, thumbY, 3.0f, thumbH, 1.5f, withAlpha(UiTheme::textPrimary(), 0.24f));
        }
        UiRender::unscissor();
        UiRender::alphaMul = saved;
    }

    void cardGestures(View& view, const Area& card, const Area& fitArea, bool resizable, bool blocked) {
        Card& state = view.card;
        float mx = NewUi::mouseX;
        float my = NewUi::mouseY;
        float lowX = fitArea.x + 4.0f;
        float lowY = fitArea.y + 4.0f;
        float highX = fitArea.x + fitArea.w - 4.0f;
        float highY = fitArea.y + fitArea.h - 4.0f;
        auto between = [](float value, float low, float high) {
            return std::clamp(value, low, std::max(low, high));
        };
        if (state.grip == 0) {
            if (blocked) {
                return;
            }
            int grip = resizable ? gripAt(card, mx, my) : 0;
            if (grip != 0) {
                cardCursor(grip);
                if (NewUi::press(card.x - CARD_GRIP, card.y - CARD_GRIP, card.w + 2.0f * CARD_GRIP,
                                 card.h + 2.0f * CARD_GRIP)) {
                    state.grip = grip;
                    state.fromX = card.x;
                    state.fromY = card.y;
                    state.fromW = card.w;
                    state.fromH = card.h;
                }
                return;
            }
            if (!NewUi::rawHit(card.x, card.y + CARD_GRIP, card.w, CARD_HEAD - CARD_GRIP)) {
                return;
            }
            UiCursor::hand();
            if (NewUi::press(card.x, card.y + CARD_GRIP, card.w, CARD_HEAD - CARD_GRIP)) {
                state.grip = GRIP_MOVE;
                state.pinned = true;
                state.x = card.x;
                state.y = card.y;
                state.grabX = mx - card.x;
                state.grabY = my - card.y;
            }
            return;
        }
        if (!NewUi::mouseDown) {
            state.grip = 0;
            return;
        }
        if (state.grip == GRIP_MOVE) {
            state.pinned = true;
            state.x = between(mx - state.grabX, lowX, highX - card.w);
            state.y = between(my - state.grabY, lowY, highY - card.h);
            return;
        }
        float x0 = state.fromX;
        float y0 = state.fromY;
        float x1 = x0 + state.fromW;
        float y1 = y0 + state.fromH;
        if (state.grip & GRIP_LEFT) x0 = between(mx, lowX, x1 - CARD_MIN_W);
        if (state.grip & GRIP_RIGHT) x1 = between(mx, x0 + CARD_MIN_W, highX);
        if (state.grip & GRIP_TOP) y0 = between(my, lowY, y1 - CARD_MIN_H);
        if (state.grip & GRIP_BOTTOM) y1 = between(my, y0 + CARD_MIN_H, highY);
        state.pinned = true;
        state.sized = true;
        state.x = x0;
        state.y = y0;
        state.w = x1 - x0;
        state.h = y1 - y0;
    }

}
