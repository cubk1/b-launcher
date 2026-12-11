#include "ui/exui/widgets/ScrollPanel.h"
#include "ui/exui/widgets/ScrollBar.h"
#include <algorithm>

namespace exui {
    namespace {
        constexpr int BAR = 10, GAP = 2;
        constexpr int WHEEL_STEP = 60; // pixels per notch
    } // namespace

    ScrollPanel::ScrollPanel(int x, int y, int width, int height) {
        m_paints = false;
        SetBounds(x, y, width, height);
        m_content = &Add<Panel>(0, 0, std::max(0, width - BAR - GAP), height);
        m_bar = &Add<ScrollBar>(width - BAR, 0, BAR, height, true);
        m_bar->SetVisible(false);
        m_bar->SetLineStep(20);
        m_bar->OnScroll = [this](int position) { ScrollTo(position); };
        m_contentHeight = height;
    }
    void ScrollPanel::SetContentHeight(int height) {
        m_layout.reset();
        m_contentHeight = std::max(0, height);
        Layout();
    }
    void ScrollPanel::SetContentLayout(exui::Layout layout, RECT margins) {
        m_layout = std::move(layout);
        m_margins = {std::max(0L, margins.left), std::max(0L, margins.top),
                     std::max(0L, margins.right), std::max(0L, margins.bottom)};
        Layout();
    }
    void ScrollPanel::ScrollTo(int position) {
        m_scroll = position;
        Layout();
    }
    void ScrollPanel::EnsureVisible(const Widget* child) {
        if (!child) return;
        int top = child->GetY();
        const Widget* p = child->GetParent();
        while (p && p != m_content) {
            top += p->GetY();
            p = p->GetParent();
        }
        if (p != m_content) return;
        const int bottom = top + child->GetHeight();
        const int view = GetHeight();
        if (view <= 0) return;
        if (top < m_scroll)
            ScrollTo(std::max(0, top - 24));
        else if (bottom > m_scroll + view)
            ScrollTo(bottom - view + 12);
    }
    bool ScrollPanel::OnMouseWheel(int delta, int, int) {
        Layout();
        if (m_contentHeight <= GetHeight()) return false;
        ScrollTo(m_scroll - delta * WHEEL_STEP / WHEEL_DELTA);
        return true;
    }
    void ScrollPanel::OnBoundsChanged() {
        if (m_content && m_bar && (GetWidth() != m_lastWidth || GetHeight() != m_lastHeight)) Layout();
    }
    void ScrollPanel::OnPaint(Gdiplus::Graphics&) { Layout(); }
    void ScrollPanel::Layout() {
        m_lastWidth = GetWidth();
        m_lastHeight = GetHeight();
        if (m_layout) m_contentHeight = m_layout->Measure().Height + m_margins.top + m_margins.bottom;
        const int most = std::max(0, m_contentHeight - GetHeight());
        m_scroll = std::clamp(m_scroll, 0, most);
        m_content->SetBounds(0, -m_scroll, std::max(0, GetWidth() - BAR - GAP), m_contentHeight);
        if (m_layout) {
            m_layout->Apply({m_margins.left, m_margins.top,
                            m_content->GetWidth() - int(m_margins.left + m_margins.right),
                            m_contentHeight - int(m_margins.top + m_margins.bottom)});
        }
        m_bar->SetVisible(most > 0);
        m_bar->SetBounds(GetWidth() - BAR, 0, BAR, GetHeight());
        m_bar->SetRange(0, most, GetHeight());
        m_bar->SetPosition(m_scroll);
    }
} // namespace exui
