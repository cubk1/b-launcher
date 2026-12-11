#pragma once
#include "ui/exui/Widget.h"
#include <functional>
#include <string>
#include <vector>

namespace exui {

    // Seamless flush tab bar designed to sit inside the top edge of a translucent
    // EXUI backing card (zero double-alpha seam). Highlights match ListView's
    // theme-tinted selection language.
    class TabBar : public Widget {
    public:
        EXUI_WIDGET_TYPE(TabBar, Widget)

        struct Tab {
            std::wstring label;
            bool badgeDot = false;
            Gdiplus::ARGB badgeColor = 0xFFD96B00;
            bool enabled = true;
        };

        TabBar();
        TabBar(int x, int y, int width, int height);

        void SetTabs(std::vector<Tab> tabs);
        int GetTabCount() const noexcept {
            return static_cast<int>(m_tabs.size());
        }
        void SetTabLabel(int index, std::wstring label);
        void SetTabBadge(int index, bool visible, Gdiplus::ARGB color = 0xFFD96B00);
        void SetTabEnabled(int index, bool enabled);

        void SetActive(int index, bool notify = false);
        int GetActive() const noexcept {
            return m_active;
        }
        void SetThemeColor(COLORREF color);

        std::function<void(int)> OnChanged;

        void OnPaint(Gdiplus::Graphics& g) override;
        bool OnMouseMove(int x, int y, UINT flags) override;
        void OnMouseLeave() override;
        void OnMouseCancel() override;
        bool OnMouseDown(int x, int y, UINT button) override;
        bool OnKeyDown(UINT vk, UINT flags) override;

    protected:
        void OnBoundsChanged() override;

    private:
        void LayoutTabs();
        int HitTab(int x, int y) const;
        int StepEnabled(int start, int dir) const;
        COLORREF ResolvedThemeColor() const noexcept;

        std::vector<Tab> m_tabs;
        std::vector<Gdiplus::Rect> m_rects;
        std::vector<int> m_naturalWidths;
        int m_sumNatural = 0;
        int m_active = 0;
        int m_hovered = -1;
        COLORREF m_themeColor = RGB(70, 130, 195);
        bool m_explicitThemeColor = false;
        bool m_measureDirty = true;
        bool m_layoutDirty = true;
    };

} // namespace exui
