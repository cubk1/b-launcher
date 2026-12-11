#include "ui/exui/widgets/TabBar.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/Window.h"
#include <algorithm>
#include <cmath>

namespace exui {
    using namespace Gdiplus;

    TabBar::TabBar() {
        SetTabStop(true);
    }

    TabBar::TabBar(int x, int y, int width, int height) : TabBar() {
        SetBounds(x, y, width, height);
    }

    void TabBar::SetTabs(std::vector<Tab> tabs) {
        m_tabs = std::move(tabs);
        if (m_tabs.empty())
            m_active = -1;
        else if (m_active < 0 || m_active >= static_cast<int>(m_tabs.size()))
            m_active = 0;
        m_hovered = -1;
        m_measureDirty = true;
        m_layoutDirty = true;
        Invalidate();
    }

    void TabBar::SetTabLabel(int index, std::wstring label) {
        if (index < 0 || index >= static_cast<int>(m_tabs.size())) return;
        if (m_tabs[index].label == label) return;
        m_tabs[index].label = std::move(label);
        m_measureDirty = true;
        m_layoutDirty = true;
        Invalidate();
    }

    void TabBar::SetTabBadge(int index, bool visible, ARGB color) {
        if (index < 0 || index >= static_cast<int>(m_tabs.size())) return;
        if (m_tabs[index].badgeDot == visible && m_tabs[index].badgeColor == color) return;
        const bool widthChanged = m_tabs[index].badgeDot != visible;
        m_tabs[index].badgeDot = visible;
        m_tabs[index].badgeColor = color;
        if (widthChanged) {
            m_measureDirty = true;
            m_layoutDirty = true;
        }
        Invalidate();
    }

    void TabBar::SetTabEnabled(int index, bool enabled) {
        if (index < 0 || index >= static_cast<int>(m_tabs.size())) return;
        if (m_tabs[index].enabled == enabled) return;
        m_tabs[index].enabled = enabled;
        Invalidate();
    }

    void TabBar::SetActive(int index, bool notify) {
        if (index < 0 || index >= static_cast<int>(m_tabs.size()) || !m_tabs[index].enabled) return;
        if (index == m_active) return;
        m_active = index;
        Invalidate();
        if (notify && OnChanged) OnChanged(m_active);
    }

    void TabBar::SetThemeColor(COLORREF color) {
        m_themeColor = color;
        m_explicitThemeColor = true;
        Invalidate();
    }

    COLORREF TabBar::ResolvedThemeColor() const noexcept {
        if (m_explicitThemeColor) return m_themeColor;
        if (const auto* window = GetWindow()) return window->GetBaseColor();
        return m_themeColor;
    }

    void TabBar::OnBoundsChanged() {
        m_layoutDirty = true;
    }

    void TabBar::LayoutTabs() {
        m_layoutDirty = false;
        m_rects.clear();
        if (m_tabs.empty()) {
            m_naturalWidths.clear();
            m_sumNatural = 0;
            m_measureDirty = false;
            return;
        }
        const int totalW = std::max(0, GetWidth());
        const int h = std::max(0, GetHeight());
        const int gap = 1;

        if (m_measureDirty || m_naturalWidths.size() != m_tabs.size()) {
            m_measureDirty = false;
            m_naturalWidths.clear();
            m_naturalWidths.reserve(m_tabs.size());
            m_sumNatural = 0;

            Bitmap scratch(1, 1, PixelFormat32bppPARGB);
            Graphics g(&scratch);
            g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
            auto boldFont = widget_detail::MakeFont(*this, FontStyleBold);
            StringFormat fmt(StringFormatFlagsNoWrap);
            fmt.SetTrimming(StringTrimmingNone);

            for (const auto& tab : m_tabs) {
                float textW = 48.f;
                if (boldFont && !tab.label.empty()) {
                    RectF measured;
                    if (g.MeasureString(tab.label.c_str(), static_cast<INT>(tab.label.size()), boldFont.get(),
                                        PointF(0, 0), &fmt, &measured) == Ok) {
                        textW = measured.Width;
                    }
                }
                const int tw = std::clamp(int(std::ceil(textW)) + 24 + (tab.badgeDot ? 8 : 0), 56, 180);
                m_naturalWidths.push_back(tw);
                m_sumNatural += tw;
            }
        }
        const int totalGaps = gap * std::max(0, static_cast<int>(m_tabs.size()) - 1);
        const int avail = std::max(0, totalW - totalGaps);

        // Shrink proportionally only when tabs exceed available width.
        int x = 0;
        for (size_t i = 0; i < m_tabs.size(); ++i) {
            int tw = m_naturalWidths[i];
            if (m_sumNatural > avail && m_sumNatural > 0 && avail > 0) {
                tw = std::max(40, int(std::floor(double(tw) * avail / m_sumNatural)));
            }
            m_rects.emplace_back(x, 0, tw, h);
            x += tw + gap;
        }
    }

    int TabBar::HitTab(int x, int y) const {
        if (y < 0 || y >= GetHeight()) return -1;
        for (int i = 0; i < static_cast<int>(m_rects.size()); ++i) {
            if (x >= m_rects[i].X && x < m_rects[i].X + m_rects[i].Width) return i;
        }
        return -1;
    }

    int TabBar::StepEnabled(int start, int dir) const {
        const int count = static_cast<int>(m_tabs.size());
        if (count == 0) return -1;
        for (int i = 1; i <= count; ++i) {
            const int idx = (start + dir * i + count * 2) % count;
            if (m_tabs[idx].enabled) return idx;
        }
        return start;
    }

    void TabBar::OnPaint(Graphics& g) {
        if (m_layoutDirty) LayoutTabs();
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);

        const int w = GetWidth();
        const int h = GetHeight();
        if (w <= 0 || h <= 0) return;

        const COLORREF accent = ResolvedThemeColor();
        const BYTE ar = GetRValue(accent), ag = GetGValue(accent), ab = GetBValue(accent);
        const BYTE dr = static_cast<BYTE>(std::max(0, int(ar) - 55));
        const BYTE dg = static_cast<BYTE>(std::max(0, int(ag) - 45));
        const BYTE db = static_cast<BYTE>(std::max(0, int(ab) - 25));

        LinearGradientBrush barBg(Rect(0, 0, w, h), Color(0x30, ar, ag, ab), Color(0x16, ar, ag, ab),
                                  LinearGradientModeVertical);
        g.FillRectangle(&barBg, 0, 0, w, std::max(0, h - 1));
        Pen hairline(Color(0x36, 0, 0, 0), 1.0f);
        g.DrawLine(&hairline, 0, h - 1, w, h - 1);

        auto normalFont = widget_detail::MakeFont(*this, FontStyleRegular);
        auto boldFont = widget_detail::MakeFont(*this, FontStyleBold);
        StringFormat fmt(StringFormatFlagsNoWrap);
        fmt.SetAlignment(StringAlignmentCenter);
        fmt.SetLineAlignment(StringAlignmentCenter);
        fmt.SetTrimming(StringTrimmingEllipsisCharacter);

        for (int i = 0; i < static_cast<int>(m_tabs.size()) && i < static_cast<int>(m_rects.size()); ++i) {
            const Rect& r = m_rects[i];
            const bool active = (i == m_active);
            const bool hover = (i == m_hovered && !active && m_tabs[i].enabled);
            RectF rf(static_cast<REAL>(r.X), 0.0f, static_cast<REAL>(r.Width), static_cast<REAL>(std::max(0, h - 1)));

            if (active) {
                SolidBrush selFill(Color(0x52, ar, ag, ab));
                g.FillRectangle(&selFill, rf);
                SolidBrush accentBar(Color(0xFF, dr, dg, db));
                g.FillRectangle(&accentBar, rf.X, static_cast<REAL>(std::max(0, h - 3)), rf.Width, 3.0f);
            } else if (hover) {
                SolidBrush hoverFill(Color(0x28, ar, ag, ab));
                g.FillRectangle(&hoverFill, rf);
            }

            if (i + 1 < static_cast<int>(m_tabs.size())) {
                Pen vdiv(Color(0x1E, 0, 0, 0), 1.0f);
                g.DrawLine(&vdiv, r.X + r.Width, 6, r.X + r.Width, std::max(6, h - 7));
            }

            const Font* font = active ? boldFont.get() : normalFont.get();
            const Color ink = !m_tabs[i].enabled ? Color(0x70, 0x30, 0x38, 0x40)
                    : active                     ? Color(0xFF, 0x10, 0x20, 0x34)
                                                 : Color(0xE0, 0x24, 0x2E, 0x38);
            SolidBrush textBrush(ink);
            RectF textRect = rf;
            if (m_tabs[i].badgeDot) textRect.Width = std::max(0.f, textRect.Width - 8.0f);
            if (font) {
                g.DrawString(m_tabs[i].label.c_str(), static_cast<INT>(m_tabs[i].label.size()), font, textRect, &fmt,
                             &textBrush);
            }
            if (m_tabs[i].badgeDot && r.Width >= 20) {
                SolidBrush dot(Color(m_tabs[i].badgeColor));
                g.FillEllipse(&dot, rf.X + rf.Width - 12.0f, rf.Y + (rf.Height - 6.0f) * 0.5f, 6.0f, 6.0f);
            }
            if (active && IsTabFocused()) {
                DrawBorder(g, RectF(rf.X + 1.f, 1.f, std::max(0.f, rf.Width - 2.f), std::max(0.f, rf.Height - 4.f)),
                           4, 0x78000000);
            }
        }
    }

    bool TabBar::OnMouseMove(int x, int y, UINT) {
        if (m_layoutDirty) LayoutTabs();
        const int hit = HitTab(x, y);
        const int nextHover = (hit >= 0 && m_tabs[hit].enabled) ? hit : -1;
        if (nextHover != m_hovered) {
            m_hovered = nextHover;
            Invalidate();
        }
        SetCursor(LoadCursorW(nullptr, nextHover >= 0 ? IDC_HAND : IDC_ARROW));
        return nextHover >= 0;
    }

    void TabBar::OnMouseLeave() {
        if (m_hovered != -1) {
            m_hovered = -1;
            Invalidate();
        }
    }

    void TabBar::OnMouseCancel() {
        OnMouseLeave();
    }

    bool TabBar::OnMouseDown(int x, int y, UINT button) {
        if (button != VK_LBUTTON || !IsEffectivelyEnabled()) return false;
        if (m_layoutDirty) LayoutTabs();
        const int hit = HitTab(x, y);
        if (hit >= 0 && m_tabs[hit].enabled) {
            SetActive(hit, true);
            return true;
        }
        return false;
    }

    bool TabBar::OnKeyDown(UINT vk, UINT) {
        if (m_tabs.empty()) return false;
        int target = m_active;
        switch (vk) {
            case VK_LEFT: target = StepEnabled(m_active, -1); break;
            case VK_RIGHT: target = StepEnabled(m_active, 1); break;
            case VK_HOME: target = StepEnabled(-1, 1); break;
            case VK_END: target = StepEnabled(0, -1); break;
            default: return false;
        }
        if (target >= 0 && target != m_active) SetActive(target, true);
        return true;
    }

} // namespace exui
