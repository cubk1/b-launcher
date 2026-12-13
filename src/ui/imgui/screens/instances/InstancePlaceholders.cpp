#include "ui/imgui/screens/instances/InstancePlaceholders.h"
#include "app/launch/Placeholders.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"

#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/Notifications.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"

#include <core/base/i18n.hpp>

#include <algorithm>
#include <cmath>
#include <ctime>
#include <iterator>
#include <string>
#include <vector>

namespace InstancePlaceholders {

    namespace {
        constexpr float ITEM_H = 52.0f;
        constexpr float PILL_H = 18.0f;
        constexpr float PILL_PAD = 6.0f;
        constexpr float NOTE_LINE_H = 18.0f;

        constexpr Placeholders::Group GROUPS[] = {
                Placeholders::Group::Basic, Placeholders::Group::Time,     Placeholders::Group::Minecraft,
                Placeholders::Group::Login, Placeholders::Group::Advanced,
        };

        void copyTag(const std::string& tag) {
            UiInput::setClipboard(tag);
            UiSound::request(UiSound::TICK);
            Notifications::keyed("placeholders#copied", Notifications::INFO,
                                 I18n::trf("ui.instances.placeholders.copied", tag), 1800);
        }

        float drawPill(const std::string& text, float x, float y, uint32_t fill, uint32_t ink) {
            float w = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + 2.0f * PILL_PAD;
            UiRender::roundRect(x, y, w, PILL_H, 6.0f, fill);
            UiRender::textY(text, x + PILL_PAD, y, PILL_H, ink, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            return w;
        }

        void drawItem(const std::string& id, const Placeholders::Item& item, float rowY, int corners, bool blocked) {
            float left = Page::left();
            float width = Page::width();
            bool hovered = !blocked && NewUi::hit(left, rowY, width, ITEM_H);
            float hover = UiState::motion(id + "#hover", hovered ? 1.0f : 0.0f, 20.0f);
            if (hover > 0.001f) {
                UiRender::roundRect(left, rowY, width, ITEM_H, Page::CARD_RADIUS,
                                    UiTheme::overlay(Ui::round(14 * hover)), corners);
            }

            float topY = rowY + 8.0f;
            float x = left + 16.0f;
            float copyX = Page::controlRight() - 10.0f;
            float contentRight = copyX - 18.0f;

            std::string tagText = item.tag;
            x += drawPill(tagText, x, topY, UiTheme::accentSoft(40), UiTheme::accentText()) + 6.0f;

            bool hasAlias = item.alias != nullptr && item.alias[0] != '\0';
            std::string aliasText = hasAlias ? std::string(item.alias) : std::string();
            float aliasX = x;
            float aliasW = 0.0f;
            bool aliasHovered = false;
            if (hasAlias) {
                aliasW = UiFont::width(aliasText, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + 2.0f * PILL_PAD;
                aliasHovered = !blocked && NewUi::hit(aliasX, topY, aliasW, PILL_H);
                uint32_t aliasFill = aliasHovered ? UiTheme::accentSoft(30) : UiTheme::surfaceRaised();
                uint32_t aliasInk = aliasHovered ? UiTheme::accentText() : UiTheme::textSecondary();
                drawPill(aliasText, aliasX, topY, aliasFill, aliasInk);
                x += aliasW + 8.0f;
            } else {
                x += 2.0f;
            }

            std::string desc(I18n::tr(item.description));
            float descRoom = std::max(0.0f, contentRight - x);
            std::string shownDesc = UiFont::fitEnd(desc, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, descRoom);
            UiRender::textY(shownDesc, x, topY - 1.0f, PILL_H + 2.0f, UiTheme::textPrimary(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);

            float valueY = rowY + 28.0f;
            float valueRoom = std::max(0.0f, contentRight - (left + 16.0f));
            Placeholders::DisplayValue display = Placeholders::displayValue(item);
            const std::string& fullValue = display.text;
            uint32_t valueColor = display.muted ? UiTheme::textFaint() : UiTheme::textMuted();
            std::string shownValue = item.isPath && !display.muted
                    ? UiFont::fitStart(fullValue, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, valueRoom)
                    : UiFont::fitEnd(fullValue, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, valueRoom);
            UiRender::textY(shownValue, left + 16.0f, valueY, 16.0f, valueColor, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);

            UiWidgets::icon(Ui::glyph(0xf0c5), copyX, rowY + ITEM_H * 0.5f,
                            UiRender::mix(UiTheme::textFaint(), UiTheme::textPrimary(), hover), 11.0f);

            if (hovered) {
                if (aliasHovered) {
                    Page::tooltip(I18n::trf("ui.instances.placeholders.click_copy", aliasText), aliasX, topY, aliasW,
                                  PILL_H);
                } else if (shownDesc != desc && NewUi::hit(x, topY - 1.0f, descRoom, PILL_H + 2.0f)) {
                    Page::tooltip(desc, x, topY - 1.0f, descRoom, PILL_H + 2.0f);
                } else if (shownValue != fullValue) {
                    Page::tooltip(fullValue, left + 16.0f, valueY, valueRoom, 16.0f);
                }
            }

            if (!blocked && NewUi::click(left, rowY, width, ITEM_H)) {
                copyTag(aliasHovered ? aliasText : tagText);
            }
        }
        struct PreviewCache {
            std::string key;
            uint64_t revision = 0;
            std::string locale;
            std::time_t second = 0;
            std::vector<Placeholders::Item> items;
        };

        const std::vector<Placeholders::Item>& cachedPreview(const Instances::Entry& entry) {
            static PreviewCache cache;
            const std::time_t now = std::time(nullptr);
            const std::string_view locale = I18n::current_locale();
            if (cache.items.empty() || cache.key != entry.key || cache.revision != entry.settingsRevision ||
                cache.locale != locale || cache.second != now) {
                cache.key = entry.key;
                cache.revision = entry.settingsRevision;
                cache.locale = std::string(locale);
                cache.second = now;
                cache.items = Placeholders::preview(entry);
            }
            return cache.items;
        }

        const std::vector<std::string>& cachedNoteLines(float wrapWidth) {
            static std::string lastText;
            static float lastWidth = -1.0f;
            static std::vector<std::string> lines;
            std::string_view intro = I18n::tr("ui.instances.placeholders.intro");
            if (lastText != intro || std::fabs(lastWidth - wrapWidth) > 0.5f) {
                lastText = std::string(intro);
                lastWidth = wrapWidth;
                lines = UiFont::wrap(lastText, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, wrapWidth);
            }
            return lines;
        }
    }

    bool draw(const Instances::Entry& entry) {
        bool covered = NewUi::overlayCoversMouse();
        bool back = Page::back("placeholders#back", std::string(I18n::tr("common.back")), Page::left() - 4.0f,
                               Page::top() - 2.0f, covered);
        Page::title(std::string(I18n::tr("ui.instances.placeholders.title")), Page::left() + 30.0f, Page::top());

        const std::vector<Placeholders::Item>& items = cachedPreview(entry);
        const std::vector<std::string>& noteLines = cachedNoteLines(std::max(120.0f, Page::width() - 4.0f));
        float noteH = noteLines.empty() ? 0.0f : (float) noteLines.size() * NOTE_LINE_H + 12.0f;

        float contentH = noteH;
        for (size_t g = 0; g < std::size(GROUPS); g++) {
            int count = 0;
            for (const Placeholders::Item& item : items) {
                if (item.group == GROUPS[g]) {
                    count++;
                }
            }
            if (count == 0) {
                continue;
            }
            if (contentH > noteH) {
                contentH += Page::GAP;
            }
            contentH += Page::CAPTION_H + (float) count * ITEM_H;
        }

        Page::Scroll body("instance#placeholders", Page::top() + 40.0f, MainWindow::height() - 14.0f, contentH);
        bool outside = body.begin();
        bool blocked = outside || covered;
        float y = body.top - body.offset;

        for (const std::string& line : noteLines) {
            if (Page::shown(y, NOTE_LINE_H)) {
                UiRender::textY(line, Page::left() + 2.0f, y, NOTE_LINE_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                UiWidgets::TEXT_SMALL);
            }
            y += NOTE_LINE_H;
        }
        if (!noteLines.empty()) {
            y += 12.0f;
        }

        int itemIndex = 0;
        bool firstGroup = true;
        for (Placeholders::Group group : GROUPS) {
            std::vector<const Placeholders::Item*> groupItems;
            for (const Placeholders::Item& item : items) {
                if (item.group == group) {
                    groupItems.push_back(&item);
                }
            }
            if (groupItems.empty()) {
                continue;
            }
            if (!firstGroup) {
                y += Page::GAP;
            }
            firstGroup = false;
            int count = (int) groupItems.size();
            float sectionH = Page::CAPTION_H + (float) count * ITEM_H;
            if (Page::shown(y, sectionH)) {
                Page::caption(std::string(I18n::tr(Placeholders::groupTitle(group))), y);
                float cardY = y + Page::CAPTION_H;
                Page::listCard(Page::left(), cardY, Page::width(), ITEM_H, count);
                for (int i = 0; i < count; i++) {
                    float rowY = cardY + (float) i * ITEM_H;
                    if (Page::shown(rowY, ITEM_H)) {
                        drawItem("placeholders#" + std::to_string(itemIndex + i), *groupItems[(size_t) i], rowY,
                                 Page::rowCorners(i, count), blocked);
                    }
                }
            }
            itemIndex += count;
            y += sectionH;
        }

        body.end();
        return back;
    }
}
