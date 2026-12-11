#include "ui/imgui/screens/settings/AboutTab.h"
#include "app/system/About.h"
#include "app/system/Customization.h"
#include "app/system/Platform.h"
#include "app/system/Updates.h"
#include "ui/imgui/screens/shell/Logo.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"

#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"

#include <core/base/i18n.hpp>

#include "imgui.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <string>

namespace AboutTab {

    namespace {
        using About::Link;

        constexpr int PROJECT_COUNT = (int) std::size(About::PROJECT);
        constexpr int THANKS_COUNT = (int) std::size(About::THANKS);
        constexpr int CREDIT_COUNT = (int) std::size(About::CREDITS);

        constexpr float HERO_H = 72.0f;
        constexpr float LOGO = 32.0f;

        int aboutFrame = -10;

        float updateControl(float y, bool blocked) {
            float right = Page::controlRight();
            if (!Updates::enabled()) {
                return right;
            }
            Updates::State state = Updates::state();
            if (state == Updates::State::Checking || state == Updates::State::Latest) {
                bool checking = state == Updates::State::Checking;
                std::string text(I18n::tr(checking ? I18n::key("ui.settings.about.update.checking")
                                                   : I18n::key("ui.settings.about.update.up_to_date")));
                float textX = right - UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                UiRender::textY(text, textX, y, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                UiWidgets::TEXT_CONTROL);
                float cy = y + Page::ROW_H * 0.5f;
                if (checking) {
                    Page::spinner(textX - 11.0f, cy, 5.0f, UiTheme::accent());
                } else {
                    UiWidgets::check(textX - 11.0f, cy, UiTheme::accent(), 8.0f);
                }
                return textX - 20.0f;
            }
            bool available = state == Updates::State::Available;
            std::string label = available
                    ? I18n::trf("ui.settings.about.update.download_version", Updates::latest())
                    : std::string(I18n::tr("ui.settings.about.update.check"));
            int glyph = available ? 0xf019 : 0xf2f1;
            float w = Page::buttonWidth(label, glyph);
            float x = right - w;
            if (Page::button("settings#update", label, x, y + Page::FIELD_Y, w, available, blocked, glyph)) {
                if (available) {
                    Updates::openDownload();
                } else {
                    Updates::check(false, true);
                }
            }
            if (state == Updates::State::Failed) {
                std::string status(I18n::tr("ui.settings.about.update.failed"));
                x -= 12.0f + UiFont::width(status, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                UiRender::textY(status, x, y, Page::ROW_H, UiTheme::danger(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            }
            return x;
        }

        void versionRow(float y, bool blocked) {
            std::string label(I18n::tr("common.version"));
            Page::label(label, y);
            float right = updateControl(y, blocked);
            if (Updates::enabled()) {
                right -= 14.0f;
            }
            float labelEnd = Page::columnLeft() + 16.0f +
                    UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 12.0f;
            std::string version = UiFont::fitEnd(About::versionLabel(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL,
                                                 std::max(0.0f, right - labelEnd));
            float w = UiFont::width(version, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            UiRender::textY(version, right - w, y, Page::ROW_H, UiTheme::textSecondary(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
        }

        bool customized() {
            return Customization::active() && !Customization::by().empty();
        }

        void customRow(float y) {
            std::string label(I18n::tr("ui.settings.about.customized_by"));
            Page::label(label, y);
            std::string made = Customization::by() +
                    (Customization::version().empty() ? std::string() : " " + Customization::version());
            float labelEnd = Page::columnLeft() + 16.0f +
                    UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 12.0f;
            made = UiFont::fitEnd(made, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL,
                                  std::max(0.0f, Page::controlRight() - labelEnd));
            float w = UiFont::width(made, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            UiRender::textY(made, Page::controlRight() - w, y, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
        }

        void tagline(float x, float y, bool blocked) {
            const float h = 16.0f;
            const std::string lead = "an ";
            const std::string link = "open-source";
            const std::string rest = " minecraft launcher";
            UiRender::textY(lead, x, y, h, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            float linkX = x + UiFont::width(lead, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            float linkW = UiFont::width(link, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            bool hovered = !blocked && NewUi::hit(linkX, y, linkW, h);
            float lit = UiState::motion("settings#about#source", hovered ? 1.0f : 0.0f, 20.0f);
            uint32_t ink = UiRender::mix(UiTheme::accentText(), UiTheme::accent(), lit);
            UiRender::textY(link, linkX, y, h, ink, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            if (lit > 0.001f) {
                float saved = UiRender::alphaMul;
                UiRender::alphaMul = saved * lit;
                UiRender::hLine(linkX, linkX + linkW, y + h - 1.0f, ink);
                UiRender::alphaMul = saved;
            }
            UiRender::textY(rest, linkX + linkW, y, h, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            if (hovered) {
                UiCursor::hand();
            }
            if (!blocked && NewUi::click(linkX, y, linkW, h)) {
                UiSound::request(UiSound::PAGE);
                Platform::openUrl(About::REPOSITORY_URL);
            }
        }

        void hero(float y, bool blocked) {
            float left = Page::columnLeft();
            float width = Page::columnWidth();
            Page::card(left, y, width, HERO_H);
            Logo::draw(left + 20.0f, y + (HERO_H - LOGO) * 0.5f, LOGO);
            const std::string name = About::BRAND;
            float textX = left + 20.0f + LOGO + 14.0f;
            float titleY = y + (HERO_H - 24.0f - 2.0f - 16.0f) * 0.5f;
            UiRender::textY(name, textX, titleY, 24.0f, UiTheme::textPrimary(), UiFont::MEDIUM, Page::TITLE_SIZE);
            tagline(textX, titleY + 26.0f, blocked);
        }

        void linkRows(const char* prefix, const Link* links, int count, float y, bool blocked, int above = 0) {
            float left = Page::columnLeft();
            float width = Page::columnWidth();
            for (int i = 0; i < count; i++) {
                const Link& link = links[i];
                float rowY = y + i * Page::ROW_H;
                if (!Page::shown(rowY)) {
                    continue;
                }
                std::string id = std::string(prefix) + link.name;
                bool hovered = !blocked && NewUi::hit(left, rowY, width, Page::ROW_H);
                Page::rowHover(id, rowY, hovered, Page::rowCorners(i + above, count + above));
                Page::label(std::string(I18n::tr(link.name)), rowY);
                float amount = UiState::motion(id + "#hover", hovered ? 1.0f : 0.0f, 20.0f);
                float linkX = Page::controlRight() - 6.0f;
                UiWidgets::icon(Ui::glyph(0xf35d), linkX, rowY + Page::ROW_H * 0.5f,
                                UiRender::mix(UiTheme::textMuted(), UiTheme::textPrimary(), amount), 10.0f);
                std::string valueText(I18n::tr(link.value));
                float w = UiFont::width(valueText, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                UiRender::textY(valueText, linkX - 18.0f - w, rowY, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                UiWidgets::TEXT_CONTROL);
                if (!blocked && NewUi::click(left, rowY, width, Page::ROW_H)) {
                    UiSound::request(UiSound::PAGE);
                    Platform::openUrl(link.url);
                }
            }
        }

        float linkCard(I18n::key_id caption, const char* prefix, const Link* links, int count, float y, bool blocked) {
            if (Page::shown(y, Page::CAPTION_H + count * Page::ROW_H)) {
                Page::caption(std::string(I18n::tr(caption)), y);
                Page::card(y + Page::CAPTION_H, count);
                linkRows(prefix, links, count, y + Page::CAPTION_H, blocked);
            }
            return y + Page::CAPTION_H + count * Page::ROW_H + Page::GAP;
        }
    }

    void draw(bool covered) {
        int frame = ImGui::GetFrameCount();
        if (frame - aboutFrame > 1 && Updates::state() != Updates::State::Checking) {
            Updates::check(false, false);
        }
        aboutFrame = frame;
        int above = customized() ? 2 : 1;
        int projectRows = above + PROJECT_COUNT;
        float contentH = HERO_H + Page::GAP + 3 * Page::CAPTION_H +
                (projectRows + THANKS_COUNT + CREDIT_COUNT) * Page::ROW_H + 2 * Page::GAP;
        Page::Scroll body("settings#about", Page::top(), MainWindow::height() - 14.0f, contentH);
        bool outside = body.begin();
        bool blocked = outside || covered;
        float y = body.top - body.offset;

        if (Page::shown(y, HERO_H)) {
            hero(y, blocked);
        }
        y += HERO_H + Page::GAP;
        if (Page::shown(y, Page::CAPTION_H + projectRows * Page::ROW_H)) {
            Page::caption(std::string(I18n::tr("ui.settings.about.section.project")), y);
            float rowY = y + Page::CAPTION_H;
            Page::card(rowY, projectRows);
            versionRow(rowY, blocked);
            if (above > 1) {
                customRow(rowY + Page::ROW_H);
            }
            linkRows("settings#project#", About::PROJECT, PROJECT_COUNT, rowY + above * Page::ROW_H, blocked, above);
        }
        y += Page::CAPTION_H + projectRows * Page::ROW_H + Page::GAP;
        y = linkCard(I18n::key("ui.settings.about.section.thanks"), "settings#thanks#", About::THANKS, THANKS_COUNT, y,
                     blocked);
        linkCard(I18n::key("ui.settings.about.section.credits"), "settings#credit#", About::CREDITS, CREDIT_COUNT, y,
                 blocked);
        body.end();
    }
}
