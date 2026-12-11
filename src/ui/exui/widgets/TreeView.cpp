#include "ui/exui/widgets/TreeView.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/Window.h"
#include <algorithm>
#include <climits>
#include <cmath>

namespace exui {
    using namespace Gdiplus;

    TreeView::TreeView() {
        SetTabStop(true);
        m_vScrollBar = &Add<ScrollBar>();
        m_vScrollBar->SetVisible(false);
        m_vScrollBar->OnScroll = [this](int pos) {
            m_scrollY = pos;
            Invalidate();
        };
    }

    TreeView::TreeView(int x, int y, int width, int height) : TreeView() {
        SetBounds(x, y, width, height);
    }

    void TreeView::SetColumns(std::wstring mainTitle, std::wstring statusTitle, int statusWidth,
                              std::wstring detailTitle, int detailWidth) {
        m_mainTitle = std::move(mainTitle);
        m_statusTitle = std::move(statusTitle);
        m_statusWidth = std::max(0, statusWidth);
        m_detailTitle = std::move(detailTitle);
        m_detailWidth = std::max(0, detailWidth);
        Invalidate();
    }

    void TreeView::SetHeaderVisible(bool visible) {
        if (m_headerVisible == visible) return;
        m_headerVisible = visible;
        Layout();
        Invalidate();
    }

    void TreeView::SetRowHeight(int heightPx) {
        m_rowHeight = std::max(18, heightPx);
        Layout();
        Invalidate();
    }

    void TreeView::SetEmptyText(std::wstring text) {
        if (m_emptyText == text) return;
        m_emptyText = std::move(text);
        if (m_nodes.empty()) Invalidate();
    }

    void TreeView::SetThemeColor(COLORREF color) {
        m_themeColor = color;
        m_explicitThemeColor = true;
        Invalidate();
    }

    COLORREF TreeView::ResolvedThemeColor() const noexcept {
        if (m_explicitThemeColor) return m_themeColor;
        if (const auto* window = GetWindow()) return window->GetBaseColor();
        return m_themeColor;
    }

    void TreeView::SetNodes(std::vector<Node> nodes, bool preserveScroll) {
        const int prevScroll = m_scrollY;
        m_nodes = std::move(nodes);
        if (m_selectedNode >= static_cast<int>(m_nodes.size())) m_selectedNode = -1;
        m_hoveredVisible = -1;
        RebuildVisible();
        if (!preserveScroll) m_scrollY = 0;
        else m_scrollY = prevScroll;
        Layout();
        Invalidate();
    }

    void TreeView::SetNodeCheck(int nodeIndex, CheckState state) {
        if (nodeIndex < 0 || nodeIndex >= static_cast<int>(m_nodes.size())) return;
        if (m_nodes[nodeIndex].check == state) return;
        m_nodes[nodeIndex].check = state;
        Invalidate();
    }

    void TreeView::SetNodeExpanded(int nodeIndex, bool expanded) {
        if (nodeIndex < 0 || nodeIndex >= static_cast<int>(m_nodes.size())) return;
        if (m_nodes[nodeIndex].expanded == expanded) return;
        m_nodes[nodeIndex].expanded = expanded;
        RebuildVisible();
        Layout();
        Invalidate();
    }

    void TreeView::SetSelectedNode(int nodeIndex) {
        const int next = (nodeIndex >= 0 && nodeIndex < static_cast<int>(m_nodes.size())) ? nodeIndex : -1;
        if (m_selectedNode == next) return;
        m_selectedNode = next;
        Invalidate();
    }

    void TreeView::ScrollTo(int pixels) {
        m_scrollY = pixels;
        Layout();
        Invalidate();
    }

    void TreeView::OnBoundsChanged() {
        Layout();
    }

    int TreeView::DepthOf(int nodeIndex) const {
        if (nodeIndex < 0 || nodeIndex >= static_cast<int>(m_depths.size())) return 0;
        return m_depths[nodeIndex];
    }

    void TreeView::RebuildVisible() {
        const int count = static_cast<int>(m_nodes.size());
        m_depths.assign(count, 0);
        m_visibleNodes.clear();
        m_visibleNodes.reserve(count);

        for (int i = 0; i < count; ++i) {
            int depth = 0;
            bool visible = true;
            int p = m_nodes[i].parentIndex;
            int guard = 0;
            while (p >= 0 && p < count && guard++ < 64) {
                ++depth;
                if (!m_nodes[p].expanded) visible = false;
                p = m_nodes[p].parentIndex;
            }
            m_depths[i] = depth;
            if (visible) m_visibleNodes.push_back(i);
        }
    }

    void TreeView::Layout() {
        const int hh = m_headerVisible ? m_headerHeight : 0;
        const int w = std::max(0, GetWidth() - 4);
        const int h = std::max(0, GetHeight() - 4 - hh);
        const int totalH = static_cast<int>(
                std::min<long long>(static_cast<long long>(m_visibleNodes.size()) * m_rowHeight, INT_MAX));
        m_vVisible = totalH > h;
        m_viewport = {2, 2 + hh, std::max(0, w - (m_vVisible ? 10 : 0)), h};
        m_vScrollBar->SetVisible(m_vVisible);
        m_vScrollBar->SetBounds(m_viewport.GetRight(), m_viewport.Y, 10, m_viewport.Height);
        m_vScrollBar->SetRange(0, std::max(0, totalH - m_viewport.Height), std::max(1, m_viewport.Height));
        m_vScrollBar->SetLineStep(m_rowHeight);
        m_scrollY = std::clamp(m_scrollY, 0, m_vScrollBar->GetMaxPosition());
        m_vScrollBar->SetPosition(m_scrollY);
    }

    void TreeView::EnsureVisibleRow(int visibleRow) {
        if (visibleRow < 0 || visibleRow >= static_cast<int>(m_visibleNodes.size())) return;
        const int top = visibleRow * m_rowHeight;
        const int bottom = top + m_rowHeight;
        if (top < m_scrollY)
            ScrollTo(top);
        else if (bottom > m_scrollY + m_viewport.Height)
            ScrollTo(bottom - m_viewport.Height);
    }

    TreeView::HitResult TreeView::HitTest(int x, int y) const {
        HitResult out;
        if (!m_viewport.Contains(x, y)) return out;
        const int row = (y - m_viewport.Y + m_scrollY) / m_rowHeight;
        if (row < 0 || row >= static_cast<int>(m_visibleNodes.size())) return out;
        out.visibleRow = row;
        out.nodeIndex = m_visibleNodes[row];
        const Node& node = m_nodes[out.nodeIndex];
        const int indentX = m_viewport.X + 8 + DepthOf(out.nodeIndex) * 18;
        if (node.isFolder && x >= indentX - 2 && x < indentX + 16) {
            out.area = HitArea::Expander;
        } else if (node.checkable && x >= indentX + 14 && x < indentX + 34) {
            out.area = HitArea::Checkbox;
        } else {
            out.area = HitArea::Row;
        }
        return out;
    }

    void TreeView::ToggleExpand(int nodeIndex) {
        if (nodeIndex < 0 || nodeIndex >= static_cast<int>(m_nodes.size()) || !m_nodes[nodeIndex].isFolder) return;
        m_nodes[nodeIndex].expanded = !m_nodes[nodeIndex].expanded;
        const bool nowExpanded = m_nodes[nodeIndex].expanded;
        RebuildVisible();
        Layout();
        Invalidate();
        if (OnExpandToggled) OnExpandToggled(nodeIndex, nowExpanded);
    }

    void TreeView::ToggleCheck(int nodeIndex) {
        if (nodeIndex < 0 || nodeIndex >= static_cast<int>(m_nodes.size()) || !m_nodes[nodeIndex].checkable) return;
        const CheckState next =
                m_nodes[nodeIndex].check == CheckState::Checked ? CheckState::Unchecked : CheckState::Checked;
        m_nodes[nodeIndex].check = next;
        Invalidate();
        if (OnCheckToggled) OnCheckToggled(nodeIndex, next);
    }

    void TreeView::OnPaint(Graphics& g) {
        Layout();
        const auto saved = g.Save();
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);

        const int w = GetWidth(), h = GetHeight();
        const RectF all(0, 0, float(w), float(h));
        SolidBrush bgBrush{Color(m_background)};
        g.FillRectangle(&bgBrush, 0, 0, w, h);
        if (m_border) {
            DrawBorder(g, all, m_border);
            DrawBorder(g, {1, 1, all.Width - 2, all.Height - 2}, 0x33FFFFFF);
        }

        auto font = widget_detail::MakeFont(*this, m_fontStyle);
        auto boldFont = widget_detail::MakeFont(*this, m_fontStyle | FontStyleBold);
        const int detailW = m_detailTitle.empty() ? 0 : m_detailWidth;
        const int statusW = m_statusTitle.empty() ? 0 : m_statusWidth;
        const int rightEdge = m_viewport.GetRight();
        const int detailX = rightEdge - detailW;
        const int statusX = detailX - statusW;

        StringFormat leftFmt(StringFormatFlagsNoWrap);
        leftFmt.SetLineAlignment(StringAlignmentCenter);
        leftFmt.SetTrimming(StringTrimmingEllipsisCharacter);
        StringFormat rightFmt(StringFormatFlagsNoWrap);
        rightFmt.SetAlignment(StringAlignmentFar);
        rightFmt.SetLineAlignment(StringAlignmentCenter);
        rightFmt.SetTrimming(StringTrimmingEllipsisCharacter);

        if (m_headerVisible && m_headerHeight > 0) {
            const RectF headerRect(2.f, 2.f, float(std::max(0, w - 4)), float(m_headerHeight));
            FillGradient(g, headerRect, 0xCCFFFFFF, 0x99FFFFFF);
            Pen line(Color(0x33000000));
            SolidBrush ink(Color(0xD2000000));
            const int mainW = std::max(0, statusX - 8);
            if (font) {
                if (!m_mainTitle.empty() && mainW > 0) {
                    g.DrawString(m_mainTitle.c_str(), -1, font.get(),
                                 RectF(8.f, 2.f, float(mainW), float(m_headerHeight)), &leftFmt, &ink);
                }
                if (statusW > 0) {
                    g.DrawLine(&line, float(statusX), 4.f, float(statusX), float(m_headerHeight));
                    g.DrawString(m_statusTitle.c_str(), -1, font.get(),
                                 RectF(float(statusX + 6), 2.f, float(std::max(0, statusW - 10)),
                                       float(m_headerHeight)),
                                 &leftFmt, &ink);
                }
                if (detailW > 0) {
                    g.DrawLine(&line, float(detailX), 4.f, float(detailX), float(m_headerHeight));
                    g.DrawString(m_detailTitle.c_str(), -1, font.get(),
                                 RectF(float(detailX + 4), 2.f, float(std::max(0, detailW - 10)),
                                       float(m_headerHeight)),
                                 &rightFmt, &ink);
                }
            }
            g.DrawLine(&line, 2.f, float(2 + m_headerHeight - 1), float(w - 2), float(2 + m_headerHeight - 1));
        }

        const auto rowsClip = g.Save();
        g.SetClip(m_viewport, CombineModeIntersect);

        if (m_visibleNodes.empty() && !m_emptyText.empty() && font) {
            StringFormat emptyFmt;
            emptyFmt.SetAlignment(StringAlignmentCenter);
            emptyFmt.SetLineAlignment(StringAlignmentCenter);
            SolidBrush muted(Color(0xA0303840));
            g.DrawString(m_emptyText.c_str(), -1, font.get(),
                         RectF(float(m_viewport.X + 8), float(m_viewport.Y + 8),
                               float(std::max(0, m_viewport.Width - 16)), float(std::max(0, m_viewport.Height - 16))),
                         &emptyFmt, &muted);
        }

        const COLORREF theme = ResolvedThemeColor();
        const ARGB hoverFill = ToArgb(theme, 51);
        const ARGB selFill = ToArgb(theme, 102);
        Bitmap* checkSprites = SkinBitmap(Skin::CheckSprites);
        SolidBrush ink{Color(m_textColor)};
        SolidBrush mutedInk(Color(0xFF5A6572));
        const int start = m_scrollY / m_rowHeight;

        for (int row = start; row < static_cast<int>(m_visibleNodes.size()); ++row) {
            const int y = m_viewport.Y + row * m_rowHeight - m_scrollY;
            if (y >= m_viewport.GetBottom()) break;
            const int nodeIdx = m_visibleNodes[row];
            const Node& node = m_nodes[nodeIdx];
            const bool selected = (nodeIdx == m_selectedNode);
            const bool hover = !selected && (row == m_hoveredVisible);

            if (selected || hover) {
                SolidBrush fill(Color(selected ? selFill : hoverFill));
                g.FillRectangle(&fill, m_viewport.X, y, m_viewport.Width, m_rowHeight);
            }

            int x = m_viewport.X + 8 + DepthOf(nodeIdx) * 18;
            if (node.isFolder) {
                const float cx = float(x + 6);
                const float cy = float(y) + m_rowHeight * 0.5f;
                PointF tri[3];
                if (node.expanded) {
                    tri[0] = {cx - 4.f, cy - 2.f};
                    tri[1] = {cx + 4.f, cy - 2.f};
                    tri[2] = {cx, cy + 3.f};
                } else {
                    tri[0] = {cx - 2.f, cy - 4.f};
                    tri[1] = {cx + 3.f, cy};
                    tri[2] = {cx - 2.f, cy + 4.f};
                }
                g.FillPolygon(&mutedInk, tri, 3);
            }
            x += 16;

            if (node.checkable) {
                const int cy = y + (m_rowHeight - 17) / 2;
                if (checkSprites) {
                    const int frame = node.check == CheckState::Checked ? 2 : 0;
                    g.DrawImage(checkSprites, Rect(x, cy, 17, 17), frame * 17, 0, 17, 17, UnitPixel);
                }
                if (node.check == CheckState::Partial) {
                    SolidBrush partialFill(Color(0xCC, GetRValue(theme), GetGValue(theme), GetBValue(theme)));
                    g.FillRectangle(&partialFill, x + 5, cy + 5, 7, 7);
                }
                x += 21;
            }

            if (node.icon) {
                const int iconSize = std::clamp(m_rowHeight - 6, 12, 16);
                g.DrawImage(node.icon.get(), Rect(x, y + (m_rowHeight - iconSize) / 2, iconSize, iconSize));
                x += iconSize + 5;
            }

            const Font* labelFont = (node.isFolder && boldFont) ? boldFont.get() : font.get();
            const int labelW = std::max(0, statusX - x - 6);
            if (labelFont && labelW > 0) {
                g.DrawString(node.label.c_str(), -1, labelFont,
                             RectF(float(x), float(y), float(labelW), float(m_rowHeight)), &leftFmt, &ink);
            }

            if (statusW > 0 && !node.status.empty() && font) {
                SolidBrush statusBrush(Color(node.statusColor ? node.statusColor : m_textColor));
                g.DrawString(node.status.c_str(), -1, font.get(),
                             RectF(float(statusX + 6), float(y), float(std::max(0, statusW - 10)), float(m_rowHeight)),
                             &leftFmt, &statusBrush);
            }

            if (detailW > 0 && !node.detail.empty() && font) {
                g.DrawString(node.detail.c_str(), -1, font.get(),
                             RectF(float(detailX + 4), float(y), float(std::max(0, detailW - 10)), float(m_rowHeight)),
                             &rightFmt, &mutedInk);
            }

            if (selected && IsTabFocused()) {
                DrawBorder(g, RectF(float(m_viewport.X), float(y), float(m_viewport.Width), float(m_rowHeight)), 4);
            }
        }

        g.Restore(rowsClip);
        g.Restore(saved);
    }

    void TreeView::OnMouseLeave() {
        SetTooltipText(L"");
        if (m_hoveredVisible != -1) {
            m_hoveredVisible = -1;
            Invalidate();
        }
    }

    void TreeView::OnMouseCancel() {
        Widget::OnMouseCancel();
        Invalidate();
    }

    bool TreeView::OnMouseMove(int x, int y, UINT) {
        const HitResult hit = HitTest(x, y);
        if (hit.visibleRow != m_hoveredVisible) {
            m_hoveredVisible = hit.visibleRow;
            SetTooltipText(hit.nodeIndex >= 0 ? m_nodes[hit.nodeIndex].label : L"");
            Invalidate();
        }
        const bool clickableArea = (hit.area == HitArea::Expander || hit.area == HitArea::Checkbox);
        SetCursor(LoadCursorW(nullptr, clickableArea ? IDC_HAND : IDC_ARROW));
        return hit.visibleRow >= 0;
    }

    bool TreeView::OnMouseDown(int x, int y, UINT button) {
        if ((button != VK_LBUTTON && button != VK_RBUTTON) || !IsEffectivelyEnabled()) return false;
        Layout();
        const HitResult hit = HitTest(x, y);
        if (hit.nodeIndex < 0) return false;

        if (button == VK_LBUTTON && hit.area == HitArea::Expander) {
            ToggleExpand(hit.nodeIndex);
            return true;
        }
        if (button == VK_LBUTTON && hit.area == HitArea::Checkbox) {
            ToggleCheck(hit.nodeIndex);
            return true;
        }

        const bool changed = (m_selectedNode != hit.nodeIndex);
        m_selectedNode = hit.nodeIndex;
        if (changed) Invalidate();
        if (OnSelectionChanged) OnSelectionChanged(hit.nodeIndex);
        return true;
    }

    bool TreeView::OnMouseDoubleClick(int x, int y, UINT button) {
        if (button != VK_LBUTTON || !IsEffectivelyEnabled()) return false;
        Layout();
        const HitResult hit = HitTest(x, y);
        if (hit.nodeIndex < 0) return false;
        if (hit.area == HitArea::Checkbox) {
            ToggleCheck(hit.nodeIndex);
            return true;
        }
        if (m_nodes[hit.nodeIndex].isFolder) {
            ToggleExpand(hit.nodeIndex);
            return true;
        }
        if (OnDoubleClick) OnDoubleClick(hit.nodeIndex);
        return true;
    }

    bool TreeView::OnMouseUp(int x, int y, UINT button) {
        if (button != VK_RBUTTON || !OnRightClick) return button == VK_LBUTTON || button == VK_RBUTTON;
        if (auto* window = GetWindow()) {
            const HitResult hit = HitTest(x, y);
            const POINT origin = GetWindowOrigin();
            POINT p{window->ToPhysical(float(origin.x + x)), window->ToPhysical(float(origin.y + y))};
            ClientToScreen(window->GetHwnd(), &p);
            OnRightClick(hit.nodeIndex, p);
        }
        return true;
    }

    bool TreeView::OnMouseWheel(int delta, int, int) {
        SetTooltipText(L"");
        Layout();
        if (!m_vVisible) return false;
        ScrollTo(m_vScrollBar->PositionAfter((delta > 0 ? -3 : 3) * m_rowHeight));
        return true;
    }

    bool TreeView::OnKeyDown(UINT vk, UINT) {
        const int count = static_cast<int>(m_visibleNodes.size());
        if (count == 0) return false;
        int curVis = -1;
        for (int i = 0; i < count; ++i) {
            if (m_visibleNodes[i] == m_selectedNode) {
                curVis = i;
                break;
            }
        }
        const int page = std::max(1, m_viewport.Height / m_rowHeight);
        switch (vk) {
            case VK_UP: curVis = curVis <= 0 ? 0 : curVis - 1; break;
            case VK_DOWN: curVis = std::min(count - 1, curVis + 1); break;
            case VK_HOME: curVis = 0; break;
            case VK_END: curVis = count - 1; break;
            case VK_PRIOR: curVis = std::max(0, curVis - page); break;
            case VK_NEXT: curVis = std::min(count - 1, curVis + page); break;
            case VK_RIGHT:
                if (m_selectedNode >= 0 && m_nodes[m_selectedNode].isFolder && !m_nodes[m_selectedNode].expanded) {
                    ToggleExpand(m_selectedNode);
                    return true;
                }
                return false;
            case VK_LEFT:
                if (m_selectedNode >= 0 && m_nodes[m_selectedNode].isFolder && m_nodes[m_selectedNode].expanded) {
                    ToggleExpand(m_selectedNode);
                    return true;
                }
                if (m_selectedNode >= 0 && m_nodes[m_selectedNode].parentIndex >= 0) {
                    m_selectedNode = m_nodes[m_selectedNode].parentIndex;
                    for (int i = 0; i < count; ++i)
                        if (m_visibleNodes[i] == m_selectedNode) EnsureVisibleRow(i);
                    Invalidate();
                    if (OnSelectionChanged) OnSelectionChanged(m_selectedNode);
                    return true;
                }
                return false;
            case VK_SPACE:
                if (m_selectedNode >= 0 && m_nodes[m_selectedNode].checkable) {
                    ToggleCheck(m_selectedNode);
                    return true;
                }
                return false;
            case VK_RETURN:
                if (m_selectedNode >= 0) {
                    if (m_nodes[m_selectedNode].isFolder)
                        ToggleExpand(m_selectedNode);
                    else if (OnDoubleClick)
                        OnDoubleClick(m_selectedNode);
                    return true;
                }
                return false;
            default: return false;
        }
        const int nextNode = m_visibleNodes[std::clamp(curVis, 0, count - 1)];
        const bool changed = (m_selectedNode != nextNode);
        m_selectedNode = nextNode;
        EnsureVisibleRow(curVis);
        Invalidate();
        if (changed && OnSelectionChanged) OnSelectionChanged(nextNode);
        return true;
    }

} // namespace exui
