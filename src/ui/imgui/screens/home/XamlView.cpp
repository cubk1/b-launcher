#include "ui/imgui/screens/home/XamlView.h"
#include "ui/imgui/screens/home/XamlViewInternal.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/SvgPath.h"
#include "ui/imgui/screens/home/WebImages.h"
#include "ui/imgui/screens/home/Xaml.h"

#include "ui/imgui/gl/ShaderUtil.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace XamlView {

    namespace {
        using namespace detail;

        struct Ctx {
            float clipTop = 0.0f;
            float clipBottom = 0.0f;
            bool blocked = false;
            bool glass = false;
            bool captured = false;
            std::vector<Action>* pending = nullptr;
        };

        float linear(float v) {
            return v <= 0.03928f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
        }

        float luminance(uint32_t c) {
            return 0.2126f * linear(((c >> 16) & 0xFF) / 255.0f) + 0.7152f * linear(((c >> 8) & 0xFF) / 255.0f) +
                    0.0722f * linear((c & 0xFF) / 255.0f);
        }

        uint32_t invertLightness(uint32_t c) {
            float r = ((c >> 16) & 0xFF) / 255.0f;
            float g = ((c >> 8) & 0xFF) / 255.0f;
            float b = (c & 0xFF) / 255.0f;
            float hi = std::max({r, g, b});
            float lo = std::min({r, g, b});
            float l = (hi + lo) * 0.5f;
            float target = 1.0f - l;
            float shift = target - l;
            auto move = [shift](float v) { return std::clamp(v + shift, 0.0f, 1.0f); };
            return (c & 0xFF000000u) | (uint32_t) std::lround(move(r) * 255.0f) << 16 |
                    (uint32_t) std::lround(move(g) * 255.0f) << 8 | (uint32_t) std::lround(move(b) * 255.0f);
        }

        uint32_t readable(uint32_t c) {
            float a = luminance(c);
            float b = luminance(UiTheme::surface());
            float ratio = (std::max(a, b) + 0.05f) / (std::min(a, b) + 0.05f);
            return ratio < 2.2f ? invertLightness(c) : c;
        }

        uint32_t level(int n) {
            static const float stops[] = {0.04f, 0.24f, 0.5f, 0.62f, 0.74f, 0.84f, 0.91f, 0.95f};
            float position = stops[std::clamp(n, 1, 8) - 1];
            uint32_t accent = UiTheme::accent() | 0xFF000000u;
            uint32_t ink = UiRender::mix(UiTheme::textPrimary() | 0xFF000000u, accent, 0.18f);
            uint32_t paper = UiTheme::surface() | 0xFF000000u;
            return position <= 0.5f ? UiRender::mix(ink, accent, position / 0.5f)
                                    : UiRender::mix(accent, paper, (position - 0.5f) / 0.5f);
        }

        uint32_t paint(const Brush& brush, uint32_t fallback, bool text) {
            if (brush.kind == 1 || brush.kind == 3) {
                return text ? readable(brush.argb) : brush.argb;
            }
            if (brush.kind == 2) {
                return level(brush.level);
            }
            if (brush.kind == 5) {
                return UiTheme::textMuted();
            }
            return fallback;
        }

        void draw(Element& e, Ctx& ctx);

        void drawRich(Rich& r, float x, float y, float boxW, uint32_t fallback, Ctx& ctx) {
            uint32_t base = paint(r.foreground, fallback, true);
            for (Piece& piece : r.pieces) {
                float lineW = r.lineWidths[piece.line];
                float offset = r.align == 1 ? (boxW - lineW) * 0.5f : r.align == 2 ? boxW - lineW : 0.0f;
                float px = x + std::max(0.0f, offset) + piece.x;
                float py = y + piece.top;
                if (py > ctx.clipBottom || py + piece.h < ctx.clipTop) {
                    continue;
                }
                if (piece.element != nullptr) {
                    arrange(*piece.element, px, py, piece.w, piece.h);
                    draw(*piece.element, ctx);
                    continue;
                }
                const Inline& run = r.runs[piece.run];
                uint32_t color = paint(run.color, base, true);
                UiFont::draw(piece.text, px, py, color, run.family, run.size);
                if (run.underline) {
                    UiRender::hLine(px, px + piece.w, py + run.size + 1.0f, color);
                }
            }
        }

        void tooltip(const std::string& text, float x, float y, float w, float h) {
            float tipW = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 22.0f;
            NewUi::tooltipText = text;
            NewUi::tooltipX = UiRender::clamp(x + (w - tipW) * 0.5f, 6.0f, MainWindow::width() - tipW - 6.0f);
            NewUi::tooltipY = y + h + 6.0f;
        }

        void fire(const Element& e, Ctx& ctx) {
            if (ctx.pending != nullptr) {
                ctx.pending->insert(ctx.pending->end(), e.actions.begin(), e.actions.end());
            }
        }

        float hover(const Element& e, bool hovered) {
            return UiState::motion(e.id + "#hover", hovered ? 1.0f : 0.0f, 18.0f);
        }

        int cornerMask(const Element& e) {
            return (e.corners[0] > 0.0f ? 1 : 0) | (e.corners[1] > 0.0f ? 2 : 0) | (e.corners[2] > 0.0f ? 8 : 0) |
                    (e.corners[3] > 0.0f ? 4 : 0);
        }

        uint32_t hintColor(int theme) {
            if (theme == 1) {
                return UiTheme::warningInk();
            }
            if (theme == 2) {
                return UiTheme::danger();
            }
            return UiTheme::accent();
        }

        void drawBlocks(std::vector<Block>& blocks, float ox, float oy, uint32_t fallback, Ctx& ctx) {
            for (Block& block : blocks) {
                float bx = ox + block.x;
                float by = oy + block.y;
                if (by > ctx.clipBottom) {
                    break;
                }
                if (by + block.h < ctx.clipTop) {
                    continue;
                }
                switch (block.type) {
                    case 0: drawRich(block.rich, bx, by, block.w, fallback, ctx); break;
                    case 1:
                        for (size_t i = 0; i < block.items.size(); i++) {
                            float iy = by + block.itemTops[i];
                            if (iy > ctx.clipBottom) {
                                break;
                            }
                            float my = by + block.markerYs[i];
                            uint32_t color = paint(block.marker, UiTheme::textMuted(), true);
                            if (block.markerStyle == 2) {
                                std::string number = std::to_string(i + 1) + ".";
                                float nw = UiFont::width(number, UiFont::MEDIUM, block.markerSize);
                                UiFont::draw(number, bx - nw - 6.0f, my - block.markerSize * 0.5f, color,
                                             UiFont::MEDIUM, block.markerSize);
                            } else if (block.markerStyle != 0) {
                                UiRender::roundRect(bx - 11.0f, my - 2.5f, 5.0f, 5.0f, 2.5f, color);
                            }
                            drawBlocks(block.items[i], bx, iy, fallback, ctx);
                        }
                        break;
                    case 2:
                        if (block.ui) {
                            arrange(*block.ui, bx, by, block.w, block.h);
                            draw(*block.ui, ctx);
                        }
                        break;
                    default: drawBlocks(block.blocks, bx, by, fallback, ctx); break;
                }
            }
        }

        void imageQuad(const WebImages::Image& image, int stretch, float x, float y, float w, float h, float radius) {
            if (image.texture == 0 || image.width <= 0 || image.height <= 0 || w <= 0.0f || h <= 0.0f) {
                return;
            }
            float nw = (float) image.width;
            float nh = (float) image.height;
            float dx = x;
            float dy = y;
            float dw = w;
            float dh = h;
            float u0 = 0.0f;
            float v0 = 0.0f;
            float u1 = 1.0f;
            float v1 = 1.0f;
            if (stretch == UNIFORM || stretch == NONE) {
                float s = stretch == NONE ? 1.0f : std::min(w / nw, h / nh);
                dw = nw * s;
                dh = nh * s;
                dx = x + (w - dw) * 0.5f;
                dy = y + (h - dh) * 0.5f;
            } else if (stretch == UNIFORM_FILL) {
                float s = std::max(w / nw, h / nh);
                float uSpan = w / (nw * s);
                float vSpan = h / (nh * s);
                u0 = (1.0f - uSpan) * 0.5f;
                u1 = u0 + uSpan;
                v0 = (1.0f - vSpan) * 0.5f;
                v1 = v0 + vSpan;
            }
            if (dw <= 0.0f || dh <= 0.0f) {
                return;
            }
            if (radius > 0.0f) {
                ShaderUtil::roundTex(UiRender::transformX(dx), UiRender::transformY(dy), UiRender::transformW(dw),
                                     UiRender::transformW(dh), UiRender::transformW(radius), image.texture, u0, v0, u1,
                                     v1, UiRender::applyAlpha(0xFFFFFFFFu));
            } else {
                UiRender::texture(image.texture, dx, dy, dw, dh, u0, v0, u1, v1);
            }
        }

        void drawImage(Element& e) {
            const WebImages::Image& image = WebImages::get(e.source, e.fallback);
            if (image.texture == 0 || image.width <= 0 || image.height <= 0) {
                if (!image.done && e.w > 0.0f && e.h > 0.0f) {
                    UiRender::roundRect(e.x, e.y, e.w, e.h, std::max(4.0f, e.clipRadius), UiTheme::surfaceRaised());
                }
                return;
            }
            imageQuad(image, e.stretch, e.x, e.y, e.w, e.h, e.clipRadius);
        }

        void fillArea(float x, float y, float w, float h, float radius, int mask, const Brush& brush) {
            if (!brush.set() || w <= 0.0f || h <= 0.0f) {
                return;
            }
            if (brush.kind == 3) {
                if (brush.vertical) {
                    UiRender::roundRectGradientV(x, y, w, h, radius, brush.argb, brush.argb2);
                } else {
                    UiRender::roundRectGradient(x, y, w, h, radius, brush.argb, brush.argb2);
                }
                return;
            }
            if (brush.kind == 4) {
                imageQuad(WebImages::get(brush.image), brush.stretch, x, y, w, h, radius);
                return;
            }
            uint32_t color = paint(brush, 0, false);
            if (radius > 0.0f) {
                UiRender::roundRect(x, y, w, h, radius, color, mask != 0 ? mask : 0xF);
            } else {
                UiRender::rect(x, y, w, h, color);
            }
        }

        void drawBorder(Element& e) {
            float r = cornerRadius(e);
            int mask = cornerMask(e);
            fillArea(e.x, e.y, e.w, e.h, r, mask, e.background);
            if (e.groupBox) {
                UiRender::outline(e.x, e.y, e.w, e.h, r, UiTheme::border(UiTheme::outlineSoft()));
            }
            if (!e.borderBrush.set()) {
                return;
            }
            const Thickness& t = e.borderThickness;
            if (t.l <= 0.0f && t.t <= 0.0f && t.r <= 0.0f && t.b <= 0.0f) {
                return;
            }
            uint32_t color = paint(e.borderBrush, UiTheme::outline(), false);
            if (t.l == t.t && t.t == t.r && t.r == t.b) {
                float pixels = t.l * UiRender::uiScale * UiRender::pixelScale();
                UiRender::outline(e.x, e.y, e.w, e.h, r, color, mask != 0 ? mask : 0xF, pixels);
                return;
            }
            auto band = [&](float x, float y, float w, float h) {
                if (w <= 0.0f || h <= 0.0f) {
                    return;
                }
                UiRender::scissor(x, y, w, h);
                UiRender::roundRect(e.x, e.y, e.w, e.h, r, color, mask);
                UiRender::unscissor();
            };
            band(e.x, e.y, e.w, t.t);
            band(e.x, e.y + e.h - t.b, e.w, t.b);
            band(e.x, e.y, t.l, e.h);
            band(e.x + e.w - t.r, e.y, t.r, e.h);
        }

        void drawCard(Element& e, Ctx& ctx) {
            bool header = !e.title.empty() || e.canSwap;
            if (e.canSwap) {
                e.open = UiState::motion(e.id + "#open", e.swapped ? 0.0f : 1.0f, 14.0f);
            }
            if (ctx.glass) {
                UiRender::blur(e.x, e.y, e.w, e.h, CARD_RADIUS, 8, !ctx.captured);
                ctx.captured = true;
                uint32_t veil = (uint32_t) Ui::round(UiTheme::scalar(UiTheme::VEIL)) << 24;
                UiRender::roundRect(e.x, e.y, e.w, e.h, CARD_RADIUS, (UiTheme::surface() & 0x00FFFFFFu) | veil);
            } else {
                UiRender::roundRect(e.x, e.y, e.w, e.h, CARD_RADIUS, UiTheme::surface());
            }
            UiRender::outline(e.x, e.y, e.w, e.h, CARD_RADIUS, UiTheme::border(UiTheme::outlineSoft()));
            if (header) {
                bool hovered = e.canSwap && !ctx.blocked && NewUi::hit(e.x, e.y, e.w, CARD_HEADER);
                float lit = hover(e, hovered);
                float right = e.canSwap ? 40.0f : 16.0f;
                std::string title = UiFont::fitEnd(e.title, UiFont::MEDIUM, UiWidgets::TEXT_TITLE,
                                                   std::max(0.0f, e.w - 16.0f - right));
                uint32_t titleInk = e.canSwap ? UiRender::mix(UiTheme::textSecondary(), UiTheme::textPrimary(), lit)
                                              : UiTheme::textPrimary();
                UiRender::textY(title, e.x + 16.0f, e.y, CARD_HEADER, titleInk, UiFont::MEDIUM, UiWidgets::TEXT_TITLE);
                if (e.canSwap) {
                    uint32_t tint = UiRender::mix(UiTheme::textMuted(), UiTheme::textPrimary(), lit);
                    float saved = UiRender::alphaMul;
                    UiRender::alphaMul = saved * e.open;
                    UiWidgets::icon(Ui::glyph(0xf077), e.x + e.w - 22.0f, e.y + CARD_HEADER * 0.5f, tint, 9.0f);
                    UiRender::alphaMul = saved * (1.0f - e.open);
                    UiWidgets::icon(Ui::glyph(0xf078), e.x + e.w - 22.0f, e.y + CARD_HEADER * 0.5f, tint, 9.0f);
                    UiRender::alphaMul = saved;
                    if (!ctx.blocked && NewUi::click(e.x, e.y, e.w, CARD_HEADER)) {
                        e.swapped = !e.swapped;
                        UiSound::request(UiSound::TICK);
                    }
                }
            }
            if (header && e.open <= 0.001f) {
                return;
            }
            bool clip = header && e.open < 0.999f;
            UiRender::scissor(e.x, e.y, e.w, e.h);
            float savedTop = ctx.clipTop;
            float savedBottom = ctx.clipBottom;
            ctx.clipTop = std::max(ctx.clipTop, e.y);
            ctx.clipBottom = std::min(ctx.clipBottom, e.y + e.h);
            float saved = UiRender::alphaMul;
            if (clip) {
                UiRender::alphaMul = saved * std::clamp(e.open * 1.4f - 0.2f, 0.0f, 1.0f);
            }
            for (auto& child : e.children) {
                draw(*child, ctx);
            }
            UiRender::alphaMul = saved;
            ctx.clipTop = savedTop;
            ctx.clipBottom = savedBottom;
            UiRender::unscissor();
        }

        void drawIcon(const std::string& data, float cx, float cy, float size, uint32_t color) {
            if (data.empty()) {
                return;
            }
            SvgPath::draw(data, cx - size * 0.5f, cy - size * 0.5f, size, size, color, true);
        }

        void drawContent(Element& e, Ctx& ctx) {
            bool blocked = ctx.blocked;
            switch (e.kind) {
                case Kind::Stack:
                case Kind::Wrap:
                case Kind::Grid:
                    for (auto& child : e.children) {
                        if (child->y > ctx.clipBottom || child->y + child->h < ctx.clipTop) {
                            if (e.kind == Kind::Stack && !e.horizontal && child->y > ctx.clipBottom) {
                                break;
                            }
                            continue;
                        }
                        draw(*child, ctx);
                    }
                    break;
                case Kind::Border:
                    drawBorder(e);
                    for (auto& child : e.children) {
                        draw(*child, ctx);
                    }
                    break;
                case Kind::Card: drawCard(e, ctx); break;
                case Kind::Text:
                    fillArea(e.x, e.y, e.w, e.h, 0.0f, 0, e.background);
                    drawRich(e.rich, e.x + e.padding.l, e.y + e.padding.t, e.w - e.padding.h(), UiTheme::textPrimary(),
                             ctx);
                    break;
                case Kind::Flow: drawBlocks(e.blocks, e.x, e.y, UiTheme::textPrimary(), ctx); break;
                case Kind::Image: drawImage(e); break;
                case Kind::Path:
                    SvgPath::draw(e.data, e.x, e.y, e.w, e.h, paint(e.fill, UiTheme::textPrimary(), false),
                                  e.stretch != FILL);
                    break;
                case Kind::Line: {
                    uint32_t color = paint(e.stroke, UiTheme::outline(), false);
                    if (e.stretch == FILL) {
                        float cy = e.y + e.h * 0.5f;
                        UiRender::line(e.x, cy, e.x + e.w, cy, color, e.strokeThickness);
                    } else {
                        UiRender::line(e.x + e.x1, e.y + e.y1, e.x + e.x2, e.y + e.y2, color, e.strokeThickness);
                    }
                    break;
                }
                case Kind::Shape: {
                    float r = e.ellipse ? std::min(e.w, e.h) * 0.5f : e.radius;
                    fillArea(e.x, e.y, e.w, e.h, r, 0xF, e.fill);
                    if (e.stroke.set()) {
                        UiRender::outline(e.x, e.y, e.w, e.h, r, paint(e.stroke, 0, false), 0xF,
                                          e.strokeThickness * UiRender::uiScale * UiRender::pixelScale());
                    }
                    break;
                }
                case Kind::Hint: {
                    uint32_t color = hintColor(e.theme);
                    UiRender::roundRect(e.x, e.y, e.w, e.h, 8.0f, (color & 0x00FFFFFFu) | 0x24000000u);
                    drawRich(e.rich, e.x + 14.0f, e.y + 9.0f, e.w - 28.0f,
                             UiRender::mix(color, UiTheme::textPrimary(), 0.25f), ctx);
                    break;
                }
                case Kind::Button: {
                    bool hovered = !blocked && NewUi::hit(e.x, e.y, e.w, e.h);
                    float lit = hover(e, hovered);
                    float radius = std::min(8.0f, e.h * 0.5f);
                    uint32_t ink = UiTheme::textPrimary();
                    if (e.theme == 1) {
                        UiRender::roundRect(e.x, e.y, e.w, e.h, radius, UiTheme::accentSoft(30 + Ui::round(24 * lit)));
                        UiRender::outline(e.x, e.y, e.w, e.h, radius, (UiTheme::accent() & 0x00FFFFFFu) | 0xA0000000u);
                        ink = UiTheme::accentText();
                    } else if (e.theme == 2) {
                        UiRender::roundRect(e.x, e.y, e.w, e.h, radius, UiTheme::surfaceRaised());
                        if (lit > 0.001f) {
                            UiRender::roundRect(e.x, e.y, e.w, e.h, radius, UiTheme::overlay(Ui::round(14 * lit)));
                        }
                        UiRender::outline(e.x, e.y, e.w, e.h, radius, (UiTheme::danger() & 0x00FFFFFFu) | 0xA0000000u);
                        ink = UiTheme::danger();
                    } else {
                        UiRender::roundRect(e.x, e.y, e.w, e.h, radius, UiTheme::surfaceRaised());
                        if (lit > 0.001f) {
                            UiRender::roundRect(e.x, e.y, e.w, e.h, radius, UiTheme::overlay(Ui::round(14 * lit)));
                        }
                        UiRender::outline(e.x, e.y, e.w, e.h, radius, UiTheme::border(UiTheme::outlineSoft()));
                    }
                    std::string text = UiFont::fitEnd(e.text, UiFont::MEDIUM, e.fontSize, std::max(0.0f, e.w - 12.0f));
                    float textW = UiFont::width(text, UiFont::MEDIUM, e.fontSize);
                    UiRender::textY(text, e.x + (e.w - textW) * 0.5f, e.y, e.h, ink, UiFont::MEDIUM, e.fontSize);
                    if (!blocked && NewUi::click(e.x, e.y, e.w, e.h)) {
                        fire(e, ctx);
                    }
                    break;
                }
                case Kind::TextButton: {
                    bool hovered = !blocked && NewUi::hit(e.x, e.y, e.w, e.h);
                    float lit = hover(e, hovered);
                    uint32_t ink = UiRender::mix(UiTheme::accentText(), UiTheme::textPrimary(), lit * 0.35f);
                    UiRender::textY(e.text, e.x + 2.0f, e.y, e.h, ink, UiFont::MEDIUM, e.fontSize);
                    if (lit > 0.001f) {
                        float textW = UiFont::width(e.text, UiFont::MEDIUM, e.fontSize);
                        float saved = UiRender::alphaMul;
                        UiRender::alphaMul = saved * lit;
                        UiRender::hLine(e.x + 2.0f, e.x + 2.0f + textW, e.y + (e.h + e.fontSize) * 0.5f + 1.0f, ink);
                        UiRender::alphaMul = saved;
                    }
                    if (!blocked && NewUi::click(e.x, e.y, e.w, e.h)) {
                        fire(e, ctx);
                    }
                    break;
                }
                case Kind::IconTextButton: {
                    bool hovered = !blocked && NewUi::hit(e.x, e.y, e.w, e.h);
                    float lit = hover(e, hovered);
                    if (lit > 0.001f) {
                        UiRender::roundRect(e.x, e.y, e.w, e.h, 7.0f, UiTheme::overlay(Ui::round(12 * lit)));
                    }
                    uint32_t ink = e.theme == 1 ? UiTheme::accentText()
                                                : UiRender::mix(UiTheme::textSecondary(), UiTheme::textPrimary(), lit);
                    float icon = 13.0f;
                    drawIcon(e.data, e.x + 8.0f + icon * 0.5f, e.y + e.h * 0.5f, icon * e.logoScale, ink);
                    if (!e.text.empty()) {
                        UiRender::textY(e.text, e.x + 8.0f + icon + 6.0f, e.y, e.h, ink, UiFont::MEDIUM, e.fontSize);
                    }
                    if (!blocked && NewUi::click(e.x, e.y, e.w, e.h)) {
                        fire(e, ctx);
                    }
                    break;
                }
                case Kind::IconButton: {
                    bool hovered = !blocked && NewUi::hit(e.x, e.y, e.w, e.h);
                    float lit = hover(e, hovered);
                    float size = std::min(e.w, e.h);
                    if (lit > 0.001f) {
                        UiRender::roundRect(e.x + (e.w - size) * 0.5f, e.y + (e.h - size) * 0.5f, size, size,
                                            size * 0.5f, UiTheme::overlay(Ui::round(14 * lit)));
                    }
                    uint32_t ink = e.theme == 1 ? 0xFFFFFFFFu
                            : e.theme == 2      ? UiTheme::textPrimary()
                            : e.theme == 3      ? UiTheme::danger()
                                                : UiTheme::accent();
                    drawIcon(e.data, e.x + e.w * 0.5f, e.y + e.h * 0.5f, size * 0.62f * e.logoScale, ink);
                    if (!blocked && NewUi::click(e.x, e.y, e.w, e.h)) {
                        fire(e, ctx);
                    }
                    break;
                }
                case Kind::ListItem: {
                    bool hovered = e.clickable && !blocked && NewUi::hit(e.x, e.y, e.w, e.h);
                    float lit = hover(e, hovered);
                    if (lit > 0.001f) {
                        UiRender::roundRect(e.x, e.y, e.w, e.h, 8.0f, UiTheme::overlay(Ui::round(12 * lit)));
                    }
                    float textX = e.x + 12.0f;
                    if (!e.source.empty()) {
                        float logo = 26.0f * std::clamp(e.logoScale, 0.4f, 1.4f);
                        const WebImages::Image& image = WebImages::get(e.source);
                        if (image.texture != 0 && image.width > 0 && image.height > 0) {
                            float s = std::min(logo / image.width, logo / image.height);
                            float lw = image.width * s;
                            float lh = image.height * s;
                            UiRender::texture(image.texture, e.x + 12.0f + (26.0f - lw) * 0.5f, e.y + (e.h - lh) * 0.5f,
                                              lw, lh);
                        } else if (image.failed) {
                            UiWidgets::icon(Ui::glyph(0xf1b2), e.x + 25.0f, e.y + e.h * 0.5f, UiTheme::textMuted(),
                                            12.0f);
                        }
                        textX = e.x + 48.0f;
                    }
                    float room = std::max(0.0f, e.x + e.w - 12.0f - textX);
                    std::string title = UiFont::fitEnd(e.title, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, room);
                    float titleW = UiFont::width(title, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                    UiRender::textY(title, textX, e.y, e.h, UiTheme::textPrimary(), UiFont::MEDIUM,
                                    UiWidgets::TEXT_CONTROL);
                    if (!e.info.empty() && room - titleW > 40.0f) {
                        std::string info =
                                UiFont::fitEnd(e.info, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room - titleW - 10.0f);
                        UiRender::textY(info, textX + titleW + 10.0f, e.y, e.h, UiTheme::textMuted(), UiFont::MEDIUM,
                                        UiWidgets::TEXT_SMALL);
                    }
                    if (e.clickable && !blocked && NewUi::click(e.x, e.y, e.w, e.h)) {
                        fire(e, ctx);
                    }
                    break;
                }
                case Kind::Loading: {
                    float cy = e.y + (e.text.empty() ? e.h * 0.5f : 18.0f);
                    Page::spinner(e.x + e.w * 0.5f, cy, 9.0f, UiTheme::accent());
                    if (!e.text.empty()) {
                        float textW = UiFont::width(e.text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                        UiRender::textY(e.text, e.x + (e.w - textW) * 0.5f, e.y + 36.0f, 20.0f, UiTheme::accentText(),
                                        UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                    }
                    break;
                }
                case Kind::Code: {
                    float lh = lineHeightOf(e.fontSize, 0.0f);
                    if (e.block) {
                        UiRender::roundRect(e.x, e.y, e.w, e.h, 6.0f, UiTheme::surfaceSunken());
                        float y = e.y + 10.0f;
                        for (const std::string& line : e.codeLines) {
                            if (y > ctx.clipBottom) {
                                break;
                            }
                            if (y + lh >= ctx.clipTop) {
                                UiRender::textY(line, e.x + 16.0f, y, lh, UiTheme::textPrimary(), UiFont::CODE,
                                                e.fontSize);
                            }
                            y += lh;
                        }
                    } else {
                        UiRender::roundRect(e.x, e.y + 1.0f, e.w, std::max(0.0f, e.h - 2.0f), 5.0f,
                                            UiTheme::accentSoft(36));
                        UiRender::textY(e.text, e.x + 4.0f, e.y, e.h, UiTheme::accentText(), UiFont::CODE, e.fontSize);
                    }
                    break;
                }
                case Kind::Rule: UiRender::hLine(e.x, e.x + e.w, e.y, UiTheme::divider()); break;
            }
        }

        void draw(Element& e, Ctx& ctx) {
            if (e.collapsed || e.hidden) {
                return;
            }
            float saved = UiRender::alphaMul;
            if (e.opacity < 1.0f) {
                UiRender::alphaMul = saved * std::max(0.0f, e.opacity);
            }
            bool savedBlocked = ctx.blocked;
            if (!e.hitTest) {
                ctx.blocked = true;
            }
            if (!e.toolTip.empty() && !ctx.blocked && NewUi::hit(e.x, e.y, e.w, e.h)) {
                tooltip(e.toolTip, e.x, e.y, e.w, e.h);
            }
            drawContent(e, ctx);
            ctx.blocked = savedBlocked;
            UiRender::alphaMul = saved;
        }
    }

    struct Document::State {
        std::unique_ptr<detail::Element> root;
        std::string error;
        std::vector<Action> pending;
        float width = 0.0f;
    };

    Document::Document() : state(std::make_unique<State>()) {}

    Document::~Document() = default;

    bool Document::load(const std::string& source, const std::string& id) {
        state->root.reset();
        state->error.clear();
        Xaml::Document parsed = Xaml::parse(source);
        if (!parsed.error.empty()) {
            state->error = parsed.error;
            return false;
        }
        auto root = detail::buildDocument(parsed, id, state->error);
        if (!root) {
            return false;
        }
        state->root = std::move(root);
        return true;
    }

    const std::string& Document::error() const {
        return state->error;
    }

    bool Document::empty() const {
        return state->root == nullptr || state->root->children.empty();
    }

    float Document::measure(float width) {
        if (!state->root) {
            return 0.0f;
        }
        state->width = width;
        detail::measure(*state->root, width, detail::INF);
        return state->root->desiredH;
    }

    std::vector<Action> Document::draw(float x, float y, float clipTop, float clipBottom, bool blocked) {
        if (!state->root) {
            return {};
        }
        detail::Element& root = *state->root;
        detail::arrange(root, x, y, std::max(root.desiredW, state->width), root.desiredH);
        Ctx ctx;
        ctx.clipTop = clipTop;
        ctx.clipBottom = clipBottom;
        ctx.blocked = blocked;
        ctx.glass = glass;
        ctx.pending = &state->pending;
        XamlView::draw(root, ctx);
        std::vector<Action> actions = std::move(state->pending);
        state->pending.clear();
        return actions;
    }
}
