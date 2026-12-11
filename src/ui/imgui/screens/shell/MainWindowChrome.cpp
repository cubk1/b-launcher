#include "ui/imgui/screens/shell/MainWindowInternal.h"

#include "ui/imgui/gl/ShaderUtil.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/shell/Appearance.h"
#include "ui/imgui/screens/shell/Background.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/theme/ThemePaint.h"
#include "ui/imgui/theme/ThemeStyle.h"

#include <core/base/i18n.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace MainWindow {

    namespace detail {

        namespace {

            constexpr float SHELL_RADIUS = 14.0f;

            constexpr float PILL_H = 30.0f;
            constexpr float PILL_PAD = 10.0f;
            constexpr float PILL_ICON = 18.0f;
            constexpr float PILL_GAP = 2.0f;
            constexpr int PILL_FULL = 0;
            constexpr int PILL_TEXT = 1;
            constexpr int PILL_GLYPH = 2;

            bool windowButton(const char* id, int glyph, float x, float y, bool danger) {
                const float size = 26.0f;
                titleControls.push_back({x, y, size, size});
                bool hovered = NewUi::hit(x, y, size, size);
                float response = UiState::motion(id, hovered ? 1.0f : 0.0f, 18.0f);
                if (response > 0.001f) {
                    UiRender::roundRect(x, y, size, size, 7.0f, UiTheme::overlay(Ui::round(16 * response)));
                }
                uint32_t idle = topbarShown ? UiTheme::tokenOr(UiTheme::TITLE_MUTED, UiTheme::textSecondary())
                                            : UiTheme::textSecondary();
                uint32_t lit = topbarShown ? UiTheme::tokenOr(UiTheme::TITLE_TEXT, UiTheme::textPrimary())
                                           : UiTheme::textPrimary();
                uint32_t tint = UiRender::mix(idle, danger ? UiTheme::danger() : lit, response);
                UiWidgets::icon(Ui::glyph(glyph), x + size * 0.5f, y + size * 0.5f, tint, danger ? 12.0f : 11.0f);
                bool clicked = NewUi::click(x, y, size, size);
                if (clicked && danger) {
                    UiSound::request(UiSound::RELEASE);
                }
                return clicked;
            }

            bool maximizeButton(float x, float y) {
                const float size = 26.0f;
                titleControls.push_back({x, y, size, size});
                bool hovered = NewUi::hit(x, y, size, size);
                float response = UiState::motion("window#maximize", hovered ? 1.0f : 0.0f, 18.0f);
                if (response > 0.001f) {
                    UiRender::roundRect(x, y, size, size, 7.0f, UiTheme::overlay(Ui::round(16 * response)));
                }
                uint32_t idle = topbarShown ? UiTheme::tokenOr(UiTheme::TITLE_MUTED, UiTheme::textSecondary())
                                            : UiTheme::textSecondary();
                uint32_t lit = topbarShown ? UiTheme::tokenOr(UiTheme::TITLE_TEXT, UiTheme::textPrimary())
                                           : UiTheme::textPrimary();
                uint32_t tint = UiRender::mix(idle, lit, response);
                float stroke = std::max(1.0f, std::round(1.2f * UiRender::uiScale * UiRender::guiScale()));
                float cx = x + size * 0.5f;
                float cy = y + size * 0.5f;
                if (layoutMaximized) {
                    UiRender::scissor(cx - 3.0f, cy - 6.0f, 9.0f, 3.25f);
                    UiRender::outline(cx - 2.0f, cy - 5.0f, 7.0f, 7.0f, 1.5f, tint, 0xF, stroke);
                    UiRender::unscissor();
                    UiRender::scissor(cx + 2.75f, cy - 6.0f, 3.25f, 9.0f);
                    UiRender::outline(cx - 2.0f, cy - 5.0f, 7.0f, 7.0f, 1.5f, tint, 0xF, stroke);
                    UiRender::unscissor();
                    UiRender::outline(cx - 5.0f, cy - 2.0f, 7.0f, 7.0f, 1.5f, tint, 0xF, stroke);
                } else {
                    UiRender::outline(cx - 4.5f, cy - 4.5f, 9.0f, 9.0f, 1.5f, tint, 0xF, stroke);
                }
                return NewUi::click(x, y, size, size);
            }

            float windowButtonsWidth() {
                return spec.maximizeButton ? 14.0f + 86.0f : 14.0f + 56.0f;
            }

            float pillWidth(const char* label, int mode) {
                if (mode == PILL_GLYPH) {
                    return PILL_H + 4.0f;
                }
                return PILL_PAD * 2.0f + (mode == PILL_FULL ? PILL_ICON : 0.0f) +
                        UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_BODY);
            }

            void navPill(const Destination& to, float x, float y, float w, int mode, int from, bool blocked) {
                std::string label = to.label;
                std::string note = destinationNote(to.page);
                titleControls.push_back({x, y, w, PILL_H});
                bool hovered = !blocked && NewUi::hit(x, y, w, PILL_H);
                float lit = UiState::motion(std::string(to.id) + "#pill",
                                            pages.page == to.page ? 1.0f : (hovered ? 0.48f : 0.0f), 16.0f);
                ThemePaint::selectedFill(ThemePaintSpec::NAV_ACTIVE, std::string(to.id) + "#pill", x, y, w, PILL_H,
                                         PILL_H * 0.5f, pages.page == to.page, hovered, lit);
                uint32_t muted = UiTheme::tokenOr(UiTheme::TITLE_MUTED, UiTheme::textMuted());
                uint32_t glyphTint = UiRender::mix(muted, UiTheme::accent(), lit);
                if (mode == PILL_GLYPH) {
                    UiWidgets::icon(Ui::glyph(to.glyph), x + w * 0.5f, y + PILL_H * 0.5f, glyphTint,
                                    UiWidgets::TEXT_ICON);
                } else {
                    float textX = x + PILL_PAD;
                    if (mode == PILL_FULL) {
                        UiWidgets::iconBeside(Ui::glyph(to.glyph), textX + 7.0f, label, UiFont::MEDIUM,
                                              UiWidgets::TEXT_BODY, y, PILL_H, glyphTint, UiWidgets::TEXT_ICON);
                        textX += PILL_ICON;
                    }
                    UiRender::textY(
                            label, textX, y, PILL_H,
                            UiRender::mix(muted, UiTheme::tokenOr(UiTheme::TITLE_ACTIVE, UiTheme::textPrimary()), lit),
                            UiFont::MEDIUM, UiWidgets::TEXT_BODY);
                }
                if (hovered && (mode == PILL_GLYPH || !note.empty())) {
                    NewUi::tooltipText = note.empty() ? label : I18n::trf("common.paren_note", label, note);
                    NewUi::tooltipX = x;
                    NewUi::tooltipY = y + PILL_H + 4.0f;
                }
                if (!blocked && NewUi::click(x, y, w, PILL_H)) {
                    UiSound::request(UiSound::TICK);
                    pages.go(to.page);
                    arrive(to.page, from);
                }
            }

            void coverSpan(float w, float h, float textureW, float textureH, float& uSpan, float& vSpan) {
                float scale = std::max(w / textureW, h / textureH);
                uSpan = w / (textureW * scale);
                vSpan = h / (textureH * scale);
            }

            struct Panes {
                ShaderUtil::Shape plate;
                ShaderUtil::Shape main;
                int plateCodes = 0;
                int mainCodes = 0;
                float inner = 0.0f;
            };

            Panes panes(float outer) {
                using ShaderUtil::SHELL_INNER;
                using ShaderUtil::SHELL_OUTER;
                Rect main = panel();
                float mainW = UiRender::transformW(main.w);
                float mainH = UiRender::transformW(main.h);
                Panes out;
                out.inner = ShaderUtil::styledRadius(UiRender::transformW(spec.innerRadius), mainW, mainH);
                float rim = ShaderUtil::styledRadius(UiRender::transformW(outer), UiRender::transformW(width()),
                                                     UiRender::transformW(height()));
                out.plateCodes = topbarShown ? SHELL_OUTER | SHELL_OUTER << 2 | SHELL_OUTER << 4 | SHELL_OUTER << 6
                                             : SHELL_OUTER | SHELL_OUTER << 4;
                int bottomLeft = sideW < 1.0f ? SHELL_OUTER : SHELL_INNER;
                out.mainCodes = topbarShown ? SHELL_INNER | bottomLeft << 4 | SHELL_OUTER << 6
                                            : SHELL_INNER | SHELL_OUTER << 2 | SHELL_INNER << 4 | SHELL_OUTER << 6;
                float plateW = topbarShown ? width() : sideW + main.w * 0.5f;
                float plateRect[4] = {UiRender::transformX(0), UiRender::transformY(0), UiRender::transformW(plateW),
                                      UiRender::transformW(height())};
                float mainRect[4] = {UiRender::transformX(main.x), UiRender::transformY(main.y), mainW, mainH};
                out.plate = ShaderUtil::paneShape(plateRect, out.plateCodes, out.inner, rim);
                out.main = ShaderUtil::paneShape(mainRect, out.mainCodes, out.inner, rim);
                return out;
            }

            ShaderUtil::Shape band(float x, float y, float w, float h, float topLeft, float topRight, float bottomLeft,
                                   float bottomRight) {
                return {{x, y, w, h}, {topLeft, topRight, bottomLeft, bottomRight}};
            }

            void paneImage(uint32_t texture, const ShaderUtil::Shape& shape, const ShaderUtil::Shape* hole) {
                float uSpan = 1.0f;
                float vSpan = 1.0f;
                coverSpan(width(), height(), MIN_WIDTH, MIN_HEIGHT, uSpan, vSpan);
                ShaderUtil::Paint paint;
                paint.kind = ShaderUtil::PAINT_IMAGE;
                paint.texture = texture;
                paint.frame[0] = UiRender::transformX(0);
                paint.frame[1] = UiRender::transformY(0);
                paint.frame[2] = UiRender::transformW(width());
                paint.frame[3] = UiRender::transformW(height());
                paint.uv[0] = uSpan;
                paint.uv[1] = vSpan;
                paint.uv[2] = (1.0f - uSpan) * 0.5f;
                paint.uv[3] = (1.0f - vSpan) * 0.5f;
                paint.tint = UiRender::applyAlpha(0xFFFFFFFFu);
                ShaderUtil::paint(shape, nullptr, hole, paint);
            }

            void paneSolid(uint32_t color, const ShaderUtil::Shape& shape, const ShaderUtil::Shape* clip,
                           const ShaderUtil::Shape* hole) {
                ShaderUtil::Paint paint;
                paint.count = 1;
                paint.colors[0] = UiRender::applyAlpha(color);
                ShaderUtil::paint(shape, clip, hole, paint);
            }

            void placeholderContent() {
                Rect main = panel();
                float x = main.x + 22.0f;
                float w = main.w - 44.0f;
                float y = contentTop() + 16.0f;
                uint32_t ink = (UiTheme::textPrimary() & 0x00FFFFFFu) | 0x50000000u;
                uint32_t faint = (UiTheme::textMuted() & 0x00FFFFFFu) | 0x40000000u;
                UiRender::roundRect(x, y, std::min(180.0f, w * 0.4f), 16.0f, 8.0f, ink);
                y += 36.0f;
                for (int card = 0; card < 2; card++) {
                    float h = card == 0 ? 120.0f : 84.0f;
                    ThemePaint::fill(ThemePaintSpec::CARD, x, y, w, h, 12.0f, 0xF, UiTheme::surface());
                    UiRender::outline(x, y, w, h, 12.0f, UiTheme::border(UiTheme::outlineSoft()));
                    for (int row = 0; row < (card == 0 ? 3 : 2); row++) {
                        float rowY = y + 18.0f + row * 34.0f;
                        UiRender::roundRect(x + 18.0f, rowY, w * 0.3f, 12.0f, 6.0f, faint);
                        if (card == 0 && row == 0) {
                            ThemePaint::primaryFill(x + w - 128.0f, rowY - 8.0f, 110.0f, 28.0f, 7.0f, 0.0f);
                        } else {
                            UiRender::roundRect(x + w - 128.0f, rowY - 8.0f, 110.0f, 28.0f, 7.0f,
                                                UiTheme::surfaceRaised());
                        }
                    }
                    y += h + 16.0f;
                }
            }
        }

        void drawTopbar() {
            std::vector<const Destination*> row = {&HOME_DESTINATION};
            for (const Destination* to : shownDestinations()) {
                row.push_back(to);
            }
            auto span = [&row](int mode) {
                float sum = PILL_GAP * (float) (row.size() - 1);
                for (const Destination* to : row) {
                    sum += pillWidth(to->label, mode);
                }
                return sum;
            };
            float right = width() - (Appearance::systemFrameRunning() ? 14.0f : windowButtonsWidth() + 10.0f);
            float brandRoom = openItemW - LABEL_X;
            float brandEnd = brandTextX() +
                    std::min(brandRoom, UiFont::width(brandText(), UiFont::MEDIUM, spec.brandSize)) + 12.0f;
            float left = launchColumn ? brandEnd : std::max(brandEnd, openW + 8.0f);
            int mode = ThemeStyle::icons() ? PILL_FULL : PILL_TEXT;
            while (mode < PILL_GLYPH && span(mode) > right - left) {
                mode++;
            }
            float total = span(mode);
            if (total > right - left) {
                brandRoom = 0.0f;
                left = ITEM_X + ICON_CENTER + 18.0f;
            }
            float x = spec.navCentered ? std::clamp((width() - total) * 0.5f, left, std::max(left, right - total))
                                       : left;
            brand(brandRoom);
            float y = UiRender::snapLayout((titleH - PILL_H) * 0.5f);
            int from = pages.page;
            bool blocked = NewUi::overlayCoversMouse();
            for (const Destination* to : row) {
                float w = pillWidth(to->label, mode);
                navPill(*to, x, y, w, mode, from, blocked);
                x += w + PILL_GAP;
            }
        }

        void drawFrame(float outer) {
            float r = spec.innerRadius;
            uint32_t sidebarFill = UiTheme::sidebar();
            uint32_t panelFill = UiTheme::panel();
            bool classic = !topbarShown && openW == SIDEBAR_WIDTH;
            float opacity = std::clamp(UiRender::alphaMul, 0.0f, 1.0f);
            if (ThemePaint::custom(ThemePaintSpec::WINDOW)) {
                ShaderUtil::Shape window = ShaderUtil::roundShape(
                        UiRender::transformX(0), UiRender::transformY(0), UiRender::transformW(width()),
                        UiRender::transformW(height()), UiRender::transformW(cornerRadius), 0xF);
                ThemePaint::layers(ThemePaintSpec::WINDOW, window, nullptr, nullptr, opacity);
            }
            Panes shapes = panes(outer);
            auto shade = [&]() {
                float sidebarShade = UiTheme::scalar(UiTheme::SIDEBAR_SHADE);
                float panelShade = UiTheme::scalar(UiTheme::PANEL_SHADE);
                sidebarFill = (sidebarFill & 0x00FFFFFFu) | ((uint32_t) Ui::round(255 * sidebarShade) << 24);
                panelFill = (panelFill & 0x00FFFFFFu) | ((uint32_t) Ui::round(255 * panelShade) << 24);
            };
            if (!previewing && Appearance::backgroundImage() && !classic) {
                uint32_t strong = Background::wholeSidebar();
                uint32_t light = Background::wholePanel();
                if (strong != 0 && light != 0 && !ShaderUtil::paintBroken()) {
                    paneImage(strong, shapes.plate, nullptr);
                    paneImage(light, shapes.main, nullptr);
                    shade();
                }
            } else if (!previewing && Appearance::backgroundImage() && Background::sidebar() != 0 &&
                       Background::panel() != 0) {
                float uSpan = 1.0f;
                float vSpan = 1.0f;
                coverSpan(SIDEBAR_WIDTH + r, height(), SIDEBAR_WIDTH + r, MIN_HEIGHT, uSpan, vSpan);
                if (outer > 0.0f) {
                    ShaderUtil::roundTex(UiRender::transformX(0), UiRender::transformY(0),
                                         UiRender::transformW(sideW + r), UiRender::transformW(height()),
                                         UiRender::transformW(outer), Background::sidebar(), 0.0f,
                                         (1.0f - vSpan) * 0.5f, uSpan * (sideW + r) / (SIDEBAR_WIDTH + r),
                                         (1.0f + vSpan) * 0.5f, UiRender::applyAlpha(0xFFFFFFFFu), 0xF);
                } else {
                    UiRender::texture(Background::sidebar(), 0, 0, sideW + r, height(), 0.0f, (1.0f - vSpan) * 0.5f,
                                      uSpan * (sideW + r) / (SIDEBAR_WIDTH + r), (1.0f + vSpan) * 0.5f);
                }
                coverSpan(width() - sideW, height(), MIN_WIDTH - SIDEBAR_WIDTH, MIN_HEIGHT, uSpan, vSpan);
                ShaderUtil::roundTex(UiRender::transformX(sideW), UiRender::transformY(0),
                                     UiRender::transformW(width() - sideW), UiRender::transformW(height()),
                                     UiRender::transformW(r), Background::panel(), 0.0f, (1.0f - vSpan) * 0.5f, uSpan,
                                     (1.0f + vSpan) * 0.5f, UiRender::applyAlpha(0xFFFFFFFFu),
                                     outer > 0.0f ? 0xF : 1 | 4);
                shade();
            }
            const float* plate = shapes.plate.rect;
            const float* pane = shapes.main.rect;
            float bottom = plate[1] + plate[3];
            float columnW = pane[0] - plate[0] + shapes.inner;
            const float* rim = shapes.plate.radii;
            ShaderUtil::Shape title =
                    band(plate[0], plate[1], plate[2], pane[1] - plate[1], rim[0], rim[1], 0.0f, 0.0f);
            ShaderUtil::Shape column = topbarShown
                    ? band(plate[0], pane[1], columnW, bottom - pane[1], 0.0f, 0.0f, rim[2], 0.0f)
                    : band(plate[0], plate[1], columnW, plate[3], rim[0], 0.0f, rim[2], 0.0f);
            bool recapture = true;
            auto blurPane = [&](ThemePaintSpec::Region region, const ShaderUtil::Shape& shape,
                                const ShaderUtil::Shape* hole) {
                float amount = ThemePaint::blur(region);
                if (amount <= 0.0f || opacity <= 0.0f || shape.rect[2] <= 0.0f || shape.rect[3] <= 0.0f) {
                    return;
                }
                ShaderUtil::kawaseBlur(shape, hole, amount, UiRender::applyAlpha(0xFFFFFFFFu), recapture);
                recapture = false;
            };
            if (topbarShown) {
                blurPane(ThemePaintSpec::TITLEBAR, title, nullptr);
            }
            blurPane(ThemePaintSpec::SIDEBAR, column, &shapes.main);
            blurPane(ThemePaintSpec::CONTENT, shapes.main, nullptr);

            bool titleCustom = topbarShown && ThemePaint::custom(ThemePaintSpec::TITLEBAR);
            bool sideCustom = ThemePaint::custom(ThemePaintSpec::SIDEBAR);
            bool contentCustom = ThemePaint::custom(ThemePaintSpec::CONTENT);
            uint32_t plateFill = titleCustom || sideCustom ? 0u : sidebarFill;
            uint32_t mainFill = contentCustom ? 0u : panelFill;
            Rect main = panel();
            if (topbarShown) {
                float plateRect[4] = {0.0f, 0.0f, width(), height()};
                float paneRect[4] = {main.x, main.y, main.w, main.h};
                UiRender::shellPanes(plateRect, shapes.plateCodes, paneRect, shapes.mainCodes, r, outer, plateFill,
                                     mainFill);
            } else {
                UiRender::shell(0, 0, width(), height(), sideW, r, plateFill, mainFill, outer);
            }
            if (topbarShown && (titleCustom || sideCustom)) {
                ShaderUtil::Shape above = band(plate[0] - 1.0f, plate[1] - 1.0f, plate[2] + 2.0f,
                                               pane[1] - plate[1] + 1.0f, 0.0f, 0.0f, 0.0f, 0.0f);
                ShaderUtil::Shape below = band(plate[0] - 1.0f, pane[1], columnW + 1.0f, bottom - pane[1] + 1.0f, 0.0f,
                                               0.0f, 0.0f, 0.0f);
                if (titleCustom) {
                    ThemePaint::layers(ThemePaintSpec::TITLEBAR, shapes.plate, &above, &shapes.main, opacity);
                } else {
                    paneSolid(sidebarFill, shapes.plate, &above, &shapes.main);
                }
                if (sideCustom) {
                    ThemePaint::layers(ThemePaintSpec::SIDEBAR, shapes.plate, &below, &shapes.main, opacity);
                } else {
                    paneSolid(sidebarFill, shapes.plate, &below, &shapes.main);
                }
            } else if (sideCustom) {
                ShaderUtil::Shape within = band(plate[0] - 1.0f, plate[1] - 1.0f, columnW + 1.0f, plate[3] + 2.0f, 0.0f,
                                                0.0f, 0.0f, 0.0f);
                ThemePaint::layers(ThemePaintSpec::SIDEBAR, shapes.plate, &within, &shapes.main, opacity);
            }
            if (contentCustom) {
                ThemePaint::layers(ThemePaintSpec::CONTENT, shapes.main, nullptr, nullptr, opacity);
            }
            UiRender::outlineFade(main.x, main.y, main.w, main.h, r,
                                  UiTheme::border(UiTheme::tokenOr(UiTheme::SHELL_OUTLINE, UiTheme::outline())), 1.0f,
                                  0.5f);
        }

        void drawDecorations(bool above, float outer) {
            if (ThemePaintSpec::current().decorations.empty()) {
                return;
            }
            ThemePaint::Frames frames = {
                    {{0.0f, 0.0f, width(), height()},
                     {0.0f, 0.0f, width(), titleH},
                     {0.0f, topbarShown ? titleH : 0.0f, sideW, height() - (topbarShown ? titleH : 0.0f)},
                     {0.0f, 0.0f, 0.0f, 0.0f}}};
            Rect main = panel();
            frames.rects[ThemePaintSpec::CONTENT][0] = main.x;
            frames.rects[ThemePaintSpec::CONTENT][1] = main.y;
            frames.rects[ThemePaintSpec::CONTENT][2] = main.w;
            frames.rects[ThemePaintSpec::CONTENT][3] = main.h;
            ShaderUtil::Shape window = ShaderUtil::roundShape(
                    UiRender::transformX(0), UiRender::transformY(0), UiRender::transformW(width()),
                    UiRender::transformW(height()), UiRender::transformW(cornerRadius), 0xF);
            ShaderUtil::Shape shellShape = ShaderUtil::roundShape(
                    UiRender::transformX(0), UiRender::transformY(0), UiRender::transformW(width()),
                    UiRender::transformW(height()), UiRender::transformW(outer), 0xF);
            ThemePaint::decorations(above, pageName(), frames, window, shellShape);
        }

        void drawWindowButtons(bool interactive) {
            if (Appearance::systemFrameRunning()) {
                return;
            }
            float buttonY = (titleH - 26.0f) * 0.5f;
            bool minimized = windowButton("window#minimize", 0xf068, width() - windowButtonsWidth(), buttonY, false);
            bool toggledMaximize = spec.maximizeButton && maximizeButton(width() - 14 - 56, buttonY);
            bool closed = windowButton("window#close", 0xf00d, width() - 14 - 26, buttonY, true);
            if (!interactive) {
                return;
            }
            if (minimized) {
                minimizeRequested = true;
            }
            if (toggledMaximize) {
                maximizeRequested = true;
            }
            if (closed) {
                closeRequested = true;
            }
        }
    }

    float miniatureRadius(float w, float h) {
        return detail::SHELL_RADIUS * std::min(w / MIN_WIDTH, h / MIN_HEIGHT);
    }

    void miniature(float x, float y, float w, float h) {
        miniature(x, y, w, h, nullptr, false);
    }

    void miniature(float x, float y, float w, float h, const ShellLayout::Spec* layout, bool placeholder) {
        float scale = std::min(w / MIN_WIDTH, h / MIN_HEIGHT);
        if (scale <= 0.0f) {
            return;
        }
        float savedWidth = detail::layoutWidth;
        float savedHeight = detail::layoutHeight;
        float savedUi = UiRender::uiScale;
        float savedX = UiRender::offsetX;
        float savedY = UiRender::offsetY;
        float savedMouseX = NewUi::mouseX;
        float savedMouseY = NewUi::mouseY;
        bool savedDown = NewUi::mouseDown;
        bool savedEscape = NewUi::escapePending;
        detail::ScrollSnapshot savedScroll = detail::saveScroll();
        size_t savedControls = detail::titleControls.size();
        ShellLayout::Spec savedSpec = detail::spec;
        bool savedTopbar = detail::topbarShown;
        bool savedLaunch = detail::launchColumn;
        float savedTitle = detail::titleH;
        float savedOpen = detail::openW;
        float savedOpenItem = detail::openItemW;
        float savedFold = detail::fold;
        float savedSide = detail::sideW;
        float savedItem = detail::itemW;
        float savedSearch = detail::searchY;
        float savedListTop = detail::listTop;
        float savedFull = detail::fullListW;
        float savedList = detail::listW;
        Page::ScrollScope previewScroll("miniature");

        UiRender::scissor(x, y, w, h);
        detail::layoutWidth = w / scale;
        detail::layoutHeight = h / scale;
        UiRender::offsetX = savedX + x * savedUi;
        UiRender::offsetY = savedY + y * savedUi;
        UiRender::uiScale = savedUi * scale;
        NewUi::mouseX = -1.0e6f;
        NewUi::mouseY = -1.0e6f;
        NewUi::mouseDown = false;
        NewUi::escapePending = false;
        if (layout != nullptr) {
            detail::spec = ShellLayout::effective(*layout);
        }
        detail::previewing = true;
        UiState::setFrozen(true);

        detail::unfold();
        detail::drawFrame(detail::SHELL_RADIUS);
        if (detail::topbarShown) {
            detail::drawTopbar();
        }
        detail::drawSidebar();
        if (placeholder) {
            detail::placeholderContent();
        } else {
            detail::drawHome();
        }
        detail::drawWindowButtons(false);

        UiState::setFrozen(false);
        detail::previewing = false;
        detail::spec = savedSpec;
        detail::topbarShown = savedTopbar;
        detail::launchColumn = savedLaunch;
        detail::titleH = savedTitle;
        detail::openW = savedOpen;
        detail::openItemW = savedOpenItem;
        detail::fold = savedFold;
        detail::sideW = savedSide;
        detail::itemW = savedItem;
        detail::searchY = savedSearch;
        detail::listTop = savedListTop;
        detail::fullListW = savedFull;
        detail::listW = savedList;
        detail::layoutWidth = savedWidth;
        detail::layoutHeight = savedHeight;
        UiRender::uiScale = savedUi;
        UiRender::offsetX = savedX;
        UiRender::offsetY = savedY;
        NewUi::mouseX = savedMouseX;
        NewUi::mouseY = savedMouseY;
        NewUi::mouseDown = savedDown;
        NewUi::escapePending = savedEscape;
        detail::restoreScroll(savedScroll);
        detail::titleControls.resize(savedControls);
        UiRender::unscissor();
    }
}
