#include "ui/exui/widgets/GroupBox.h"
#include "ui/exui/Window.h"
#include "ui/exui/widgets/Label.h"
#include <cmath>

namespace exui {
    using namespace Gdiplus;
    GroupBox::GroupBox(int x, int y, int w, int h, std::wstring caption) {
        SetBounds(x, y, w, h);
        SetCaption(std::move(caption));
    }
    RectF GroupBox::GetTitleCutout(Graphics& g) const {
        auto font = widget_detail::MakeFont(*this, m_fontStyle);
        if (!font) return {};
        StringFormat format(StringFormatFlagsNoWrap);
        format.SetTrimming(StringTrimmingEllipsisCharacter);
        const auto size = widget_detail::MeasureText(g, m_caption, *font,
                                                     RectF(8, 0, float(GetWidth() - 16), font->GetHeight(&g)), format);
        float x = 10.f;
        if (m_align == StringAlignmentCenter)
            x = std::floor((GetWidth() - size.Width) * 0.5f);
        else if (m_align == StringAlignmentFar)
            x = std::floor(GetWidth() - 10.f - size.Width);
        return {x - 2.f, 2.f, size.Width + 4.f, size.Height};
    }
    RectF GroupBox::GetFrameBounds(Graphics& g) const {
        const auto title = GetTitleCutout(g);
        const int half = static_cast<int>(title.Height) / 2;
        return {1, float(half + 1), float(GetWidth() - 2), float(GetHeight() - 2 - half)};
    }
    void GroupBox::OnPaint(Graphics& g) {
        const auto saved = g.Save();
        auto font = widget_detail::MakeFont(*this, m_fontStyle);
        StringFormat format(StringFormatFlagsNoWrap);
        format.SetTrimming(StringTrimmingEllipsisCharacter);
        RectF title{};
        RectF textRect{};
        if (font && !m_caption.empty()) {
            const float maxTextW = float(std::max(0, GetWidth() - 20));
            const auto size = widget_detail::MeasureText(
                    g, m_caption, *font, RectF(10, 0, maxTextW, font->GetHeight(&g)), format);
            const float drawnW = std::min(size.Width, maxTextW);
            float x = 10.f;
            if (m_align == StringAlignmentCenter)
                x = std::floor((GetWidth() - drawnW) * 0.5f);
            else if (m_align == StringAlignmentFar)
                x = std::floor(GetWidth() - 10.f - drawnW);
            title = {x - 2.f, 2.f, drawnW + 4.f, size.Height};
            textRect = {x, 2.f, std::min(maxTextW, drawnW + 2.f), size.Height};
        }
        const int half = static_cast<int>(title.Height) / 2;
        const RectF frame{1, float(half + 1), float(GetWidth() - 2), float(GetHeight() - 2 - half)};
        if (frame.Width > 0 && frame.Height > 0) {
            GraphicsPath path;
            RoundedRectPath(path, frame, 6);
            if (m_background) {
                SolidBrush brush{Color(m_background)};
                if (IsRounded())
                    g.FillPath(&brush, &path);
                else
                    g.FillRectangle(&brush, frame);
            }
            g.SetClip(frame, CombineModeIntersect);
            if (title.Width > 0 && title.Height > 0) g.SetClip(title, CombineModeExclude);
            if (IsRounded()) {
                Pen border{Color(m_border), 1};
                g.DrawPath(&border, &path);
            } else
                DrawBorder(g, frame, m_border);
        }
        g.Restore(saved);
        if (font && !m_caption.empty()) {
            if (m_glowColor || m_autoGlowColor) {
                widget_detail::DrawText(g, *this, textRect, format, m_fontStyle, m_textColor);
            } else {
                DrawCrispText(g, m_caption, *font, textRect, format, m_textColor);
            }
        }
    }
} // namespace exui
