#pragma once
#include "ui/exui/Widget.h"
#include "ui/exui/widgets/ScrollBar.h"
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace exui {

    // Retro tree view with optional native CheckSprites checkboxes, collapsible
    // folders, optional status & detail columns, and vertical scrolling.
    // Suitable for modpack diff trees, export file trees, pack contents and dependencies.
    class TreeView : public Widget {
    public:
        EXUI_WIDGET_TYPE(TreeView, Widget)

        enum class CheckState : uint8_t { Unchecked = 0, Checked = 1, Partial = 2 };

        struct Node {
            int parentIndex = -1; // index into nodes vector (-1 for root items)
            bool isFolder = false;
            bool expanded = true;
            bool checkable = false;
            CheckState check = CheckState::Unchecked;
            std::wstring label;
            std::wstring status;
            Gdiplus::ARGB statusColor = 0;
            std::wstring detail;
            std::shared_ptr<Gdiplus::Bitmap> icon;
        };

        TreeView();
        TreeView(int x, int y, int width, int height);

        void SetColumns(std::wstring mainTitle, std::wstring statusTitle = {}, int statusWidth = 108,
                        std::wstring detailTitle = {}, int detailWidth = 84);
        void SetHeaderVisible(bool visible);
        void SetRowHeight(int heightPx);
        void SetEmptyText(std::wstring text);
        void SetThemeColor(COLORREF color);

        // Replaces nodes while optionally preserving scroll position.
        void SetNodes(std::vector<Node> nodes, bool preserveScroll = false);
        const std::vector<Node>& GetNodes() const noexcept {
            return m_nodes;
        }
        int GetNodeCount() const noexcept {
            return static_cast<int>(m_nodes.size());
        }
        void SetNodeCheck(int nodeIndex, CheckState state);
        void SetNodeExpanded(int nodeIndex, bool expanded);
        void SetSelectedNode(int nodeIndex);
        int GetSelectedNode() const noexcept {
            return m_selectedNode;
        }
        void ScrollTo(int pixels);
        int GetScrollPosition() const noexcept {
            return m_scrollY;
        }

        std::function<void(int)> OnSelectionChanged;
        std::function<void(int)> OnDoubleClick;
        std::function<void(int, CheckState)> OnCheckToggled;
        std::function<void(int, bool)> OnExpandToggled;
        std::function<void(int, POINT)> OnRightClick;

        void OnPaint(Gdiplus::Graphics& g) override;
        void OnMouseLeave() override;
        void OnMouseCancel() override;
        bool OnMouseMove(int x, int y, UINT flags) override;
        bool OnMouseDown(int x, int y, UINT button) override;
        bool OnMouseDoubleClick(int x, int y, UINT button) override;
        bool OnMouseUp(int x, int y, UINT button) override;
        bool OnMouseWheel(int delta, int x, int y) override;
        bool OnKeyDown(UINT vk, UINT flags) override;

    protected:
        void OnBoundsChanged() override;

    private:
        enum class HitArea { None, Expander, Checkbox, Row };
        struct HitResult {
            int visibleRow = -1;
            int nodeIndex = -1;
            HitArea area = HitArea::None;
        };

        void RebuildVisible();
        void Layout();
        int DepthOf(int nodeIndex) const;
        HitResult HitTest(int x, int y) const;
        void EnsureVisibleRow(int visibleRow);
        void ToggleExpand(int nodeIndex);
        void ToggleCheck(int nodeIndex);
        COLORREF ResolvedThemeColor() const noexcept;

        std::vector<Node> m_nodes;
        std::vector<int> m_depths;
        std::vector<int> m_visibleNodes; // indices into m_nodes
        std::wstring m_mainTitle, m_statusTitle, m_detailTitle, m_emptyText;
        int m_statusWidth = 108, m_detailWidth = 84;
        bool m_headerVisible = true;
        int m_headerHeight = 25, m_rowHeight = 24;
        int m_selectedNode = -1, m_hoveredVisible = -1;
        int m_scrollY = 0;
        bool m_vVisible = false;
        Gdiplus::Rect m_viewport{};
        Gdiplus::ARGB m_background = 0xD2FFFFFF, m_border = 0x50000000;
        COLORREF m_themeColor = RGB(70, 130, 195);
        bool m_explicitThemeColor = false;
        ScrollBar* m_vScrollBar = nullptr;
    };

} // namespace exui
