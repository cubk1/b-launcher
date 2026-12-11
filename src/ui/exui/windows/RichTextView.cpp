#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/RichTextView.h"
#include "ui/exui/windows/Dialogs.h"
#include "ui/exui/Resources.h"
#include "ui/exui/Window.h"
#include "app/system/Platform.h"
#include "app/system/WebImageCache.h"

#include <core/base/i18n.hpp>

#include <algorithm>
#include <cmath>

namespace ForgottenMelody {
    using namespace Gdiplus;

    namespace {
        constexpr int SCROLL_BAR_W = 10;
        constexpr ARGB INK_PRIMARY = 0xFF1D242D;
        constexpr ARGB INK_MUTED = 0xFF566270;
        constexpr ARGB INK_LINK = 0xFF125BA8;
        constexpr ARGB INK_LINK_HOVER = 0xFF0A3E78;

        std::wstring monoFont() {
            return L"Consolas";
        }

        // Splits a string into word/CJK tokens for smooth wrapping.
        std::vector<std::wstring> tokenize(const std::wstring& text) {
            std::vector<std::wstring> tokens;
            std::wstring cur;
            auto flush = [&] {
                if (!cur.empty()) {
                    tokens.push_back(std::move(cur));
                    cur.clear();
                }
            };
            for (wchar_t ch : text) {
                if (ch == L'\r') continue;
                if (ch == L'\n') {
                    flush();
                    tokens.emplace_back(L"\n");
                } else if (ch == L' ' || ch == L'\t') {
                    cur.push_back(L' ');
                    flush();
                } else if (ch >= 0x2E80) {
                    // CJK characters can break cleanly after any ideograph.
                    flush();
                    tokens.emplace_back(1, ch);
                } else {
                    cur.push_back(ch);
                }
            }
            flush();
            return tokens;
        }

        float measureWord(Graphics& g, const Font& font, const std::wstring& s) {
            if (s.empty()) return 0.f;
            StringFormat fmt(StringFormatFlagsNoWrap | StringFormatFlagsMeasureTrailingSpaces);
            fmt.SetTrimming(StringTrimmingNone);
            RectF r;
            if (g.MeasureString(s.c_str(), static_cast<INT>(s.size()), &font, PointF(0, 0), &fmt, &r) != Ok)
                return 0.f;
            return r.Width;
        }
    } // namespace

    RichTextView::RichTextView() {
        SetTabStop(true);
        m_vScrollBar = &Add<exui::ScrollBar>();
        m_vScrollBar->SetVisible(false);
        m_vScrollBar->OnScroll = [this](int pos) {
            m_scrollY = pos;
            Invalidate();
        };
    }

    RichTextView::RichTextView(int x, int y, int width, int height) : RichTextView() {
        SetBounds(x, y, width, height);
    }

    void RichTextView::SetMarkdown(std::string_view text, Markdown::Format format) {
        SetDocument(Markdown::parse(text, format));
    }

    void RichTextView::SetDocument(Markdown::Doc doc) {
        m_doc = std::move(doc);
        m_scrollY = 0;
        m_hoveredLink = -1;
        m_hoveredDetails = -1;
        m_bitmaps.clear();
        m_hasPendingImages = false;
        m_layoutDirty = true;
        Invalidate();
    }

    void RichTextView::SetPlainText(std::wstring text) {
        Markdown::Doc doc;
        if (!text.empty()) {
            Markdown::Block block;
            block.kind = Markdown::Block::Kind::Paragraph;
            Markdown::Span span;
            span.kind = Markdown::Span::Kind::Text;
            span.text = Platform::narrow(text);
            block.spans.push_back(std::move(span));
            doc.blocks.push_back(std::move(block));
        }
        SetDocument(std::move(doc));
    }

    void RichTextView::SetEmptyText(std::wstring text) {
        if (m_emptyText == text) return;
        m_emptyText = std::move(text);
        if (m_doc.blocks.empty()) Invalidate();
    }

    void RichTextView::SetPadding(int horizontal, int vertical) {
        m_padX = std::max(0, horizontal);
        m_padY = std::max(0, vertical);
        m_layoutDirty = true;
        Invalidate();
    }

    void RichTextView::ScrollTo(int pixels) {
        m_scrollY = std::clamp(pixels, 0, std::max(0, m_contentHeight - GetHeight()));
        m_vScrollBar->SetPosition(m_scrollY);
        Invalidate();
    }

    void RichTextView::OnBoundsChanged() {
        if (GetWidth() != m_layoutWidth) m_layoutDirty = true;
        UpdateScrollBar();
    }

    void RichTextView::RefreshImages() {
        if (!m_hasPendingImages) return;
        const uint64_t nowGen = WebImageCache::generation();
        if (nowGen == m_imageGen) return;
        m_imageGen = nowGen;
        m_layoutDirty = true;
        Invalidate();
    }

    std::shared_ptr<Bitmap> RichTextView::LookupImage(const std::string& src) {
        if (src.empty()) return nullptr;
        if (auto it = m_bitmaps.find(src); it != m_bitmaps.end()) return it->second;
        const auto entry = WebImageCache::get(src);
        if (!entry.done) {
            m_hasPendingImages = true;
            m_imageGen = WebImageCache::generation();
            return nullptr;
        }
        if (entry.pixels) {
            auto bmp = bitmapFromPixels(*entry.pixels);
            m_bitmaps[src] = bmp;
            return bmp;
        }
        m_bitmaps[src] = nullptr;
        return nullptr;
    }

    void RichTextView::UpdateScrollBar() {
        const int viewH = std::max(0, GetHeight());
        const int maxScroll = std::max(0, m_contentHeight - viewH);
        m_vVisible = maxScroll > 0;
        m_vScrollBar->SetVisible(m_vVisible);
        m_vScrollBar->SetBounds(std::max(0, GetWidth() - SCROLL_BAR_W - 2), 2, SCROLL_BAR_W, std::max(0, viewH - 4));
        m_vScrollBar->SetRange(0, maxScroll, std::max(1, viewH));
        m_vScrollBar->SetLineStep(24);
        m_scrollY = std::clamp(m_scrollY, 0, maxScroll);
        m_vScrollBar->SetPosition(m_scrollY);
    }

    void RichTextView::Layout(Graphics& g) {
        m_layoutDirty = false;
        m_layoutWidth = GetWidth();
        m_boxes.clear();
        m_lines.clear();
        m_runs.clear();
        m_images.clear();
        m_details.clear();
        m_hasPendingImages = false;

        const float availW = std::max(40.f, float(GetWidth() - m_padX * 2 - SCROLL_BAR_W - 4));
        float y = float(m_padY);
        LayoutBlocks(g, m_doc.blocks, float(m_padX), availW, y);
        m_contentHeight = static_cast<int>(std::ceil(y + float(m_padY)));
        UpdateScrollBar();
    }

    void RichTextView::LayoutSpans(Graphics& g, const std::vector<Markdown::Span>& spans, float left, float width,
                                   float& y, const std::wstring& baseFont, float baseSize, int baseStyle,
                                   ARGB baseColor) {
        if (spans.empty() || width <= 8.f) return;
        float x = left;
        float lineHeight = baseSize + 6.f;
        const float maxX = left + width;

        auto newline = [&] {
            x = left;
            y += lineHeight;
            lineHeight = baseSize + 6.f;
        };

        for (const auto& span : spans) {
            if (span.kind == Markdown::Span::Kind::Break) {
                newline();
                continue;
            }
            if (span.kind == Markdown::Span::Kind::Image) {
                if (x > left + 1.f) newline();
                auto bmp = LookupImage(span.src);
                float imgW = std::min(width, 320.f);
                float imgH = 120.f;
                if (bmp && bmp->GetWidth() > 0 && bmp->GetHeight() > 0) {
                    const float bw = float(bmp->GetWidth());
                    const float bh = float(bmp->GetHeight());
                    float targetW = span.width > 0.f ? span.width : bw;
                    if (span.percent > 0.f) targetW = width * (span.percent / 100.f);
                    const float fit = std::min(1.f, std::min(width / std::max(1.f, targetW), 360.f / std::max(1.f, bh)));
                    imgW = std::max(24.f, targetW * fit);
                    imgH = std::max(20.f, bh * (imgW / bw));
                    if (imgH > 360.f) {
                        imgW *= 360.f / imgH;
                        imgH = 360.f;
                    }
                } else {
                    imgW = std::min(width, 200.f);
                    imgH = 36.f;
                }
                m_images.push_back({RectF(left, y + 2.f, imgW, imgH), span.src, span.link});
                y += imgH + 8.f;
                x = left;
                continue;
            }

            const bool isCode = (span.style & Markdown::CODE) != 0;
            const std::wstring family = isCode ? monoFont() : baseFont;
            const float size = (span.style & Markdown::SMALL) ? std::max(10.5f, baseSize - 1.5f) : baseSize;
            int style = baseStyle;
            if (span.style & Markdown::STRONG) style |= FontStyleBold;
            if (span.style & Markdown::EM) style |= FontStyleItalic;
            const bool underline = (span.style & Markdown::UNDERLINE) != 0;
            const bool strike = (span.style & Markdown::STRIKE) != 0;
            const ARGB color = span.link >= 0 ? INK_LINK : baseColor;
            const ARGB bg = isCode ? 0x22002850 : 0;

            Font font(family.c_str(), size, style, UnitPixel);
            const float runH = std::max(size + 5.f, font.GetHeight(&g) + 2.f);
            const std::wstring wide = Platform::widen(span.text);
            const auto tokens = tokenize(wide);
            for (const auto& tok : tokens) {
                if (tok == L"\n") {
                    newline();
                    continue;
                }
                const float tw = measureWord(g, font, tok) + (isCode ? 6.f : 0.f);
                if (x > left + 1.f && x + tw > maxX) newline();
                // Merge adjacent runs on the same line with identical styling for fast painting.
                if (!m_runs.empty() && !isCode) {
                    auto& prev = m_runs.back();
                    if (std::fabs(prev.rect.Y - y) < 0.5f && prev.linkIndex == span.link &&
                        prev.fontFamily == family && std::fabs(prev.fontSize - size) < 0.1f &&
                        prev.fontStyle == style && prev.color == color && prev.bgColor == bg &&
                        prev.underline == underline && prev.strike == strike &&
                        std::fabs(prev.rect.GetRight() - x) < 2.5f) {
                        prev.text += tok;
                        prev.rect.Width += tw;
                        x += tw;
                        lineHeight = std::max(lineHeight, runH);
                        continue;
                    }
                }
                m_runs.push_back(
                        {RectF(x, y, tw, runH), tok, family, size, style, color, bg, span.link, underline, strike});
                x += tw;
                lineHeight = std::max(lineHeight, runH);
            }
        }
        if (x > left + 0.5f) y += lineHeight;
    }

    void RichTextView::LayoutBlocks(Graphics& g, std::list<Markdown::Block>& blocks, float left, float width,
                                    float& y) {
        const std::wstring bodyFont = exui::DefaultFontFamily();
        const std::wstring headFont = exui::DisplayFontFamily();
        const COLORREF theme = GetWindow() ? GetWindow()->GetBaseColor() : RGB(70, 130, 195);
        const ARGB accentColor = exui::ToArgb(theme, 220);

        for (auto& block : blocks) {
            switch (block.kind) {
                case Markdown::Block::Kind::Heading: {
                    if (y > float(m_padY) + 1.f) y += 6.f;
                    const float sz = block.level <= 1 ? 17.f : block.level == 2 ? 15.f : block.level == 3 ? 13.5f : 12.5f;
                    LayoutSpans(g, block.spans, left, width, y, headFont, sz, FontStyleBold, INK_PRIMARY);
                    if (block.level <= 2) {
                        m_lines.push_back({left, y + 2.f, left + width, y + 2.f, 0x2E000000});
                        y += 5.f;
                    }
                    y += 4.f;
                    break;
                }
                case Markdown::Block::Kind::Paragraph: {
                    LayoutSpans(g, block.spans, left, width, y, bodyFont, 12.f, FontStyleRegular, INK_PRIMARY);
                    y += 6.f;
                    break;
                }
                case Markdown::Block::Kind::Rule: {
                    y += 5.f;
                    m_lines.push_back({left, y, left + width, y, 0x38000000});
                    y += 9.f;
                    break;
                }
                case Markdown::Block::Kind::Code: {
                    const float startY = y;
                    y += 7.f;
                    Markdown::Span codeSpan;
                    codeSpan.kind = Markdown::Span::Kind::Text;
                    codeSpan.text = block.text;
                    LayoutSpans(g, {codeSpan}, left + 10.f, std::max(24.f, width - 20.f), y, monoFont(), 11.5f,
                                FontStyleRegular, INK_PRIMARY);
                    y += 5.f;
                    m_boxes.push_back({RectF(left, startY, width, y - startY), 0x16002040, 0x36000000, 0});
                    y += 7.f;
                    break;
                }
                case Markdown::Block::Kind::Quote: {
                    const float startY = y;
                    y += 5.f;
                    if (!block.children.empty())
                        LayoutBlocks(g, block.children, left + 14.f, std::max(24.f, width - 20.f), y);
                    else if (!block.spans.empty())
                        LayoutSpans(g, block.spans, left + 14.f, std::max(24.f, width - 20.f), y, bodyFont, 12.f,
                                    FontStyleRegular, INK_MUTED);
                    m_boxes.push_back({RectF(left, startY, width, std::max(20.f, y - startY)), 0x12004080, 0,
                                       accentColor});
                    y += 6.f;
                    break;
                }
                case Markdown::Block::Kind::List: {
                    int idx = block.start;
                    for (auto& item : block.children) {
                        const float itemY = y;
                        std::wstring marker;
                        if (item.checked == 1)
                            marker = L"☑ ";
                        else if (item.checked == 0)
                            marker = L"☐ ";
                        else if (block.ordered)
                            marker = std::to_wstring(idx++) + L". ";
                        else
                            marker = L"• ";
                        m_runs.push_back(
                                {RectF(left + 4.f, itemY, 22.f, 18.f), marker, bodyFont, 12.f, FontStyleRegular,
                                 INK_MUTED, 0, -1, false, false});
                        if (!item.spans.empty()) {
                            LayoutSpans(g, item.spans, left + 24.f, std::max(24.f, width - 24.f), y, bodyFont, 12.f,
                                        FontStyleRegular, INK_PRIMARY);
                        }
                        if (!item.children.empty()) {
                            LayoutBlocks(g, item.children, left + 24.f, std::max(24.f, width - 24.f), y);
                        }
                        y += 2.f;
                    }
                    y += 4.f;
                    break;
                }
                case Markdown::Block::Kind::Details: {
                    const float startY = y;
                    const std::wstring summary =
                            block.spans.empty() ? I18n::trw("common.details") : Platform::widen(Markdown::plain(block.spans));
                    const std::wstring label = (block.open ? L"▾ " : L"▸ ") + summary;
                    const RectF headerRect(left, startY, width, 24.f);
                    m_boxes.push_back({headerRect, 0x1E004080, 0x30000000, 0});
                    m_runs.push_back({RectF(left + 8.f, startY + 3.f, std::max(20.f, width - 16.f), 19.f), label,
                                      bodyFont, 12.f, FontStyleBold, INK_PRIMARY, 0, -1, false, false});
                    m_details.push_back({headerRect, &block, block.open});
                    y += 26.f;
                    if (block.open && !block.children.empty()) {
                        y += 4.f;
                        LayoutBlocks(g, block.children, left + 12.f, std::max(24.f, width - 16.f), y);
                    }
                    y += 4.f;
                    break;
                }
                case Markdown::Block::Kind::Table: {
                    if (block.rows.empty()) break;
                    size_t cols = 0;
                    for (const auto& r : block.rows) cols = std::max(cols, r.size());
                    if (cols == 0) break;
                    const float colW = width / float(cols);
                    for (size_t ri = 0; ri < block.rows.size(); ++ri) {
                        const bool isHdr = static_cast<int>(ri) < block.headerRows;
                        const float rowTop = y;
                        float rowBottom = rowTop + 22.f;
                        for (size_t ci = 0; ci < block.rows[ri].size(); ++ci) {
                            float cellY = rowTop + 3.f;
                            LayoutSpans(g, block.rows[ri][ci], left + colW * float(ci) + 6.f,
                                        std::max(16.f, colW - 12.f), cellY, bodyFont, 11.5f,
                                        isHdr ? FontStyleBold : FontStyleRegular, INK_PRIMARY);
                            rowBottom = std::max(rowBottom, cellY + 3.f);
                        }
                        m_boxes.push_back({RectF(left, rowTop, width, rowBottom - rowTop),
                                           isHdr ? ARGB(0x22004080) : ARGB(0), ARGB(0x2A000000), ARGB(0)});
                        for (size_t ci = 1; ci < cols; ++ci) {
                            m_lines.push_back({left + colW * float(ci), rowTop, left + colW * float(ci), rowBottom,
                                               0x24000000});
                        }
                        y = rowBottom;
                    }
                    y += 8.f;
                    break;
                }
                case Markdown::Block::Kind::Video: {
                    if (!block.url.empty()) {
                        const int linkIdx = static_cast<int>(m_doc.links.size());
                        m_doc.links.push_back(block.url);
                        Markdown::Span s;
                        s.kind = Markdown::Span::Kind::Text;
                        s.text = block.url;
                        s.link = linkIdx;
                        LayoutSpans(g, {s}, left, width, y, bodyFont, 12.f, FontStyleRegular, INK_LINK);
                        y += 6.f;
                    }
                    break;
                }
                case Markdown::Block::Kind::Container:
                case Markdown::Block::Kind::Item: {
                    if (!block.spans.empty())
                        LayoutSpans(g, block.spans, left, width, y, bodyFont, 12.f, FontStyleRegular, INK_PRIMARY);
                    if (!block.children.empty()) LayoutBlocks(g, block.children, left, width, y);
                    break;
                }
            }
        }
    }

    int RichTextView::HitLink(int x, int y) const {
        const float docX = float(x);
        const float docY = float(y + m_scrollY);
        for (const auto& run : m_runs) {
            if (run.linkIndex >= 0 && run.rect.Contains(docX, docY)) return run.linkIndex;
        }
        for (const auto& img : m_images) {
            if (img.linkIndex >= 0 && img.rect.Contains(docX, docY)) return img.linkIndex;
        }
        return -1;
    }

    int RichTextView::HitDetails(int x, int y) const {
        const float docX = float(x);
        const float docY = float(y + m_scrollY);
        for (int i = 0; i < static_cast<int>(m_details.size()); ++i) {
            if (m_details[i].rect.Contains(docX, docY)) return i;
        }
        return -1;
    }

    void RichTextView::OnPaint(Graphics& g) {
        const auto saved = g.Save();
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        if (m_layoutDirty || GetWidth() != m_layoutWidth) Layout(g);

        const int viewW = std::max(0, GetWidth() - (m_vVisible ? SCROLL_BAR_W + 4 : 2));
        const int viewH = std::max(0, GetHeight());
        g.SetClip(Rect(0, 0, viewW, viewH), CombineModeIntersect);

        if (m_doc.blocks.empty() && !m_emptyText.empty()) {
            Font font(exui::DefaultFontFamily().c_str(), 12.f, FontStyleRegular, UnitPixel);
            StringFormat fmt;
            fmt.SetAlignment(StringAlignmentCenter);
            fmt.SetLineAlignment(StringAlignmentCenter);
            SolidBrush muted(Color(0xA0303840));
            g.DrawString(m_emptyText.c_str(), -1, &font, RectF(8.f, 8.f, float(std::max(0, viewW - 16)),
                                                               float(std::max(0, viewH - 16))),
                         &fmt, &muted);
            g.Restore(saved);
            return;
        }

        const float scrollF = float(m_scrollY);
        const float visTop = scrollF - 20.f;
        const float visBottom = scrollF + float(viewH) + 20.f;

        // 1. Boxes (quotes, code blocks, details headers, table cells)
        for (const auto& box : m_boxes) {
            if (box.rect.GetBottom() < visTop || box.rect.Y > visBottom) continue;
            RectF r = box.rect;
            r.Y -= scrollF;
            if (box.fill) {
                SolidBrush fb(Color(box.fill));
                g.FillRectangle(&fb, r);
            }
            if (box.border) {
                Pen bp(Color(box.border), 1.f);
                g.DrawRectangle(&bp, r);
            }
            if (box.leftAccent) {
                SolidBrush ab(Color(box.leftAccent));
                g.FillRectangle(&ab, r.X, r.Y, 3.f, r.Height);
            }
        }

        // 2. Lines (rules, heading underlines, table verticals)
        for (const auto& ln : m_lines) {
            if (std::max(ln.y1, ln.y2) < visTop || std::min(ln.y1, ln.y2) > visBottom) continue;
            Pen pen(Color(ln.color), 1.f);
            g.DrawLine(&pen, ln.x1, ln.y1 - scrollF, ln.x2, ln.y2 - scrollF);
        }

        // 3. Inline images
        for (const auto& img : m_images) {
            if (img.rect.GetBottom() < visTop || img.rect.Y > visBottom) continue;
            RectF r = img.rect;
            r.Y -= scrollF;
            if (auto bmp = LookupImage(img.src)) {
                g.DrawImage(bmp.get(), r);
            } else {
                SolidBrush ph(Color(0x18000000));
                Pen phBorder(Color(0x32000000), 1.f);
                g.FillRectangle(&ph, r);
                g.DrawRectangle(&phBorder, r);
            }
        }

        // 4. Text runs
        StringFormat fmt(StringFormatFlagsNoWrap | StringFormatFlagsMeasureTrailingSpaces);
        fmt.SetTrimming(StringTrimmingNone);
        for (const auto& run : m_runs) {
            if (run.rect.GetBottom() < visTop || run.rect.Y > visBottom) continue;
            RectF r = run.rect;
            r.Y -= scrollF;
            if (run.bgColor) {
                SolidBrush bg(Color(run.bgColor));
                g.FillRectangle(&bg, r.X, r.Y + 1.f, r.Width, std::max(0.f, r.Height - 2.f));
            }
            const bool hotLink = run.linkIndex >= 0 && run.linkIndex == m_hoveredLink;
            int style = run.fontStyle;
            if (run.underline || hotLink) style |= FontStyleUnderline;
            if (run.strike) style |= FontStyleStrikeout;
            Font font(run.fontFamily.c_str(), run.fontSize, style, UnitPixel);
            SolidBrush brush(Color(hotLink ? INK_LINK_HOVER : run.color));
            const float xPad = run.bgColor ? 3.f : 0.f;
            g.DrawString(run.text.c_str(), static_cast<INT>(run.text.size()), &font,
                         RectF(r.X + xPad, r.Y, std::max(0.f, r.Width - xPad + 4.f), r.Height + 2.f), &fmt, &brush);
        }

        g.Restore(saved);
    }

    void RichTextView::OnMouseLeave() {
        if (m_hoveredLink != -1 || m_hoveredDetails != -1) {
            m_hoveredLink = -1;
            m_hoveredDetails = -1;
            SetTooltipText(L"");
            Invalidate();
        }
    }

    void RichTextView::OnMouseCancel() {
        OnMouseLeave();
    }

    bool RichTextView::OnMouseMove(int x, int y, UINT) {
        const int link = HitLink(x, y);
        const int details = link < 0 ? HitDetails(x, y) : -1;
        if (link != m_hoveredLink || details != m_hoveredDetails) {
            m_hoveredLink = link;
            m_hoveredDetails = details;
            if (link >= 0 && link < static_cast<int>(m_doc.links.size())) {
                SetTooltipText(Platform::widen(m_doc.links[link]));
            } else {
                SetTooltipText(L"");
            }
            Invalidate();
        }
        SetCursor(LoadCursorW(nullptr, (link >= 0 || details >= 0) ? MAKEINTRESOURCEW(32649) : MAKEINTRESOURCEW(32512)));
        return true;
    }

    bool RichTextView::OnMouseDown(int x, int y, UINT button) {
        if (button != VK_LBUTTON || !IsEffectivelyEnabled()) return false;
        const int details = HitDetails(x, y);
        if (details >= 0 && m_details[details].block) {
            m_details[details].block->open = !m_details[details].block->open;
            m_layoutDirty = true;
            Invalidate();
            return true;
        }
        return HitLink(x, y) >= 0;
    }

    bool RichTextView::OnMouseUp(int x, int y, UINT button) {
        if (button != VK_LBUTTON || !IsEffectivelyEnabled()) return false;
        const int link = HitLink(x, y);
        if (link >= 0 && link < static_cast<int>(m_doc.links.size())) {
            const std::string url = m_doc.links[link];
            if (OnLinkClick)
                OnLinkClick(url);
            else
                Platform::openUrl(url);
            return true;
        }
        return false;
    }

    bool RichTextView::OnMouseWheel(int delta, int, int) {
        if (!m_vVisible) return false;
        ScrollTo(m_scrollY - delta * 60 / WHEEL_DELTA);
        return true;
    }

    bool RichTextView::OnKeyDown(UINT vk, UINT) {
        if (!m_vVisible) return false;
        const int page = std::max(40, GetHeight() - 32);
        switch (vk) {
            case VK_UP: ScrollTo(m_scrollY - 28); return true;
            case VK_DOWN: ScrollTo(m_scrollY + 28); return true;
            case VK_PRIOR: ScrollTo(m_scrollY - page); return true;
            case VK_NEXT: ScrollTo(m_scrollY + page); return true;
            case VK_HOME: ScrollTo(0); return true;
            case VK_END: ScrollTo(m_contentHeight); return true;
        }
        return false;
    }

} // namespace ForgottenMelody
