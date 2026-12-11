#include "ui/exui/widgets/ListView.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/Window.h"
#include <cmath>
#include <climits>

namespace exui {
    void ListView::SetColumnTitle(int column, std::wstring title) {
        if (column < 0 || column >= (int) m_columns.size()) return;
        if (m_columns[column].title == title) return;
        m_columns[column].title = std::move(title);
        Invalidate();
    }
    void ListView::SetColumnWidth(int column, int width) {
        if (column < 0 || column >= (int) m_columns.size()) return;
        width = std::max(0, width);
        if (m_columns[column].width == width) return;
        m_columns[column].width = width;
        Invalidate();
    }
    using namespace Gdiplus;
    ListView::ListView() {
        SetTabStop(true);
        m_vScrollBar = &Add<ScrollBar>();
        m_hScrollBar = &Add<ScrollBar>(0, 0, 0, 10, false);
        m_vScrollBar->SetVisible(false);
        m_hScrollBar->SetVisible(false);
        m_vScrollBar->OnScroll = [this](int pos) {
            m_scrollY = pos;
            Invalidate();
        };
        m_hScrollBar->OnScroll = [this](int pos) {
            m_scrollX = pos;
            Invalidate();
        };
    }
    ListView::ListView(int x, int y, int w, int h) : ListView() {
        SetBounds(x, y, w, h);
    }
    ListView::~ListView() = default;
    void ListView::InsertColumn(std::wstring title, int width) {
        m_columns.push_back({std::move(title), std::max(0, width)});
        for (auto& row : m_rows)
            row.resize(m_columns.size());
        for (auto& rowColors : m_cellTextColors)
            rowColors.resize(m_columns.size(), 0);
        Layout();
        Invalidate();
    }
    int ListView::InsertRow(const std::vector<std::wstring>& values) {
        auto row = values;
        row.resize(m_columns.size());
        m_rows.push_back(std::move(row));
        m_rowStates.push_back(0);
        m_rowTextColors.push_back(0);
        m_cellTextColors.emplace_back(m_columns.size(), 0);
        m_rowIcons.emplace_back();
        Layout();
        Invalidate();
        return static_cast<int>(m_rows.size()) - 1;
    }
    void ListView::SetCellText(int row, int col, std::wstring value) {
        if (row < 0 || row >= GetRowCount() || col < 0 || col >= static_cast<int>(m_columns.size())) return;
        if (m_rows[row][col] == value) return;
        m_rows[row][col] = std::move(value);
        Invalidate();
    }
    std::wstring ListView::GetCellText(int row, int col) const {
        if (row < 0 || row >= GetRowCount() || col < 0 || col >= static_cast<int>(m_columns.size())) return {};
        return m_rows[row][col];
    }
    void ListView::SetRowTextColor(int row, ARGB color) {
        if (row < 0 || row >= GetRowCount()) return;
        if (m_rowTextColors[row] == color) return;
        m_rowTextColors[row] = color;
        Invalidate();
    }
    void ListView::SetCellTextColor(int row, int col, ARGB color) {
        if (row < 0 || row >= GetRowCount() || col < 0 || col >= static_cast<int>(m_columns.size())) return;
        if (m_cellTextColors[row][col] == color) return;
        m_cellTextColors[row][col] = color;
        Invalidate();
    }
    void ListView::SetRowIcon(int row, std::shared_ptr<Bitmap> icon) {
        if (row < 0 || row >= GetRowCount()) return;
        if (m_rowIcons[row] == icon) return;
        if (m_rowIcons[row]) --m_iconCount;
        if (icon) ++m_iconCount;
        m_rowIcons[row] = std::move(icon);
        Invalidate();
    }
    void ListView::SetEmptyText(std::wstring text) {
        if (m_emptyText == text) return;
        m_emptyText = std::move(text);
        if (m_rows.empty()) Invalidate();
    }
    void ListView::SetSortIndicator(int column, bool ascending) {
        if (m_sortColumn == column && m_sortAscending == ascending) return;
        m_sortColumn = column;
        m_sortAscending = ascending;
        Invalidate();
    }
    void ListView::ClearRows() {
        OnMouseCancel();
        SetTooltipText(L"");
        m_rows.clear();
        m_rowStates.clear();
        m_rowTextColors.clear();
        m_cellTextColors.clear();
        m_rowIcons.clear();
        m_iconCount = 0;
        m_selectedRow = m_hoveredRow = m_hoveredCol = m_anchorRow = -1;
        // Back to the top left; the columns stay.
        m_scrollX = m_scrollY = 0;
        Layout();
        Invalidate();
    }
    void ListView::SetSelectedRow(int row) {
        std::fill(m_rowStates.begin(), m_rowStates.end(), uint8_t(0));
        m_selectedRow = m_anchorRow = row >= 0 && row < GetRowCount() ? row : -1;
        if (m_selectedRow >= 0) m_rowStates[m_selectedRow] = 1;
        Invalidate();
    }
    void ListView::SetSelectedRows(const std::vector<int>& rows) {
        std::fill(m_rowStates.begin(), m_rowStates.end(), uint8_t(0));
        m_selectedRow = m_anchorRow = -1;
        for (int row : rows) {
            if (row < 0 || row >= GetRowCount()) continue;
            m_rowStates[row] = 1;
            if (m_selectedRow < 0) m_selectedRow = m_anchorRow = row;
        }
        Invalidate();
    }
    void ListView::EnsureRowVisible(int row) {
        if (row < 0 || row >= GetRowCount()) return;
        Layout();
        const int top = row * GetRowHeight(), bottom = top + GetRowHeight();
        if (top < m_scrollY)
            ScrollTo(top);
        else if (bottom > m_scrollY + m_viewport.Height)
            ScrollTo(bottom - m_viewport.Height);
    }
    void ListView::SetHeaderVisible(bool value) noexcept {
        m_headerVisible = value;
        Invalidate();
    }
    void ListView::SetRowHeight(int value) noexcept {
        m_rowHeight = std::max(1, value);
        Invalidate();
    }
    void ListView::SetHeaderHeight(int value) noexcept {
        m_headerHeight = std::max(1, value);
        Invalidate();
    }
    int ListView::GetHeaderHeight() const {
        if (!m_headerVisible) return 0;
        if (m_headerHeight > 0) return m_headerHeight;
        if (m_cachedHeaderHeight <= 0 || m_cachedFontFamily != m_fontFamily || m_cachedFontSize != m_fontSizePx ||
            m_cachedFontStyle != m_fontStyle) {
            Bitmap b(1, 1, PixelFormat32bppPARGB);
            Graphics g(&b);
            auto font = widget_detail::MakeFont(*this, m_fontStyle);
            const float fh = font ? font->GetHeight(&g) : 14.f;
            m_cachedHeaderHeight = static_cast<int>(fh + 7);
            m_cachedRowHeight = static_cast<int>(fh + 3) + 2;
            m_cachedFontFamily = m_fontFamily;
            m_cachedFontSize = m_fontSizePx;
            m_cachedFontStyle = m_fontStyle;
        }
        return m_cachedHeaderHeight;
    }
    int ListView::GetRowHeight() const {
        if (m_rowHeight > 0) return m_rowHeight;
        if (m_cachedRowHeight <= 0 || m_cachedFontFamily != m_fontFamily || m_cachedFontSize != m_fontSizePx ||
            m_cachedFontStyle != m_fontStyle) {
            Bitmap b(1, 1, PixelFormat32bppPARGB);
            Graphics g(&b);
            auto font = widget_detail::MakeFont(*this, m_fontStyle);
            const float fh = font ? font->GetHeight(&g) : 14.f;
            m_cachedHeaderHeight = static_cast<int>(fh + 7);
            m_cachedRowHeight = static_cast<int>(fh + 3) + 2;
            m_cachedFontFamily = m_fontFamily;
            m_cachedFontSize = m_fontSizePx;
            m_cachedFontStyle = m_fontStyle;
        }
        return m_cachedRowHeight;
    }
    void ListView::SetRowColors(ARGB hover, ARGB selected, ARGB hoverText, ARGB selectedText) {
        m_hoverColor = hover;
        m_selectedColor = selected;
        m_hoverText = hoverText;
        m_selectedText = selectedText;
        m_explicitRowColors = true;
        Invalidate();
    }
    void ListView::SetThemeColor(COLORREF value) {
        SetRowColors(ToArgb(value, 51), ToArgb(value, 102));
    }
    void ListView::Layout() {
        const int w = std::max(0, GetWidth() - 4), h = std::max(0, GetHeight() - 4 - GetHeaderHeight());
        long long total = 0;
        for (const auto& column : m_columns)
            total += column.width;
        m_totalWidth = static_cast<int>(std::min<long long>(total, INT_MAX));
        // At least the client width; columns wider than that get 10px of extra room.
        m_contentWidth = total <= w ? w : static_cast<int>(std::min<long long>(total + 10, INT_MAX));
        const int rowsHeight =
                static_cast<int>(std::min<long long>(static_cast<long long>(GetRowCount()) * GetRowHeight(), INT_MAX));
        m_hVisible = m_totalWidth > w;
        m_vVisible = rowsHeight > h;
        if (m_hVisible && rowsHeight > h - 10) m_vVisible = true;
        if (m_vVisible && m_totalWidth > w - 10) m_hVisible = true;
        m_viewport = {2, 2 + GetHeaderHeight(), std::max(0, w - (m_vVisible ? 10 : 0)),
                      std::max(0, h - (m_hVisible ? 10 : 0))};
        m_vScrollBar->SetVisible(m_vVisible);
        m_hScrollBar->SetVisible(m_hVisible);
        m_vScrollBar->SetBounds(m_viewport.GetRight(), m_viewport.Y, 10, m_viewport.Height);
        m_hScrollBar->SetBounds(2, m_viewport.GetBottom(), m_viewport.Width, 10);
        m_vScrollBar->SetRange(0, std::max(0, rowsHeight - m_viewport.Height), std::max(1, m_viewport.Height));
        m_vScrollBar->SetLineStep(1);
        m_hScrollBar->SetRange(0, std::max(0, m_contentWidth - m_viewport.Width), std::max(1, m_viewport.Width));
        m_hScrollBar->SetLineStep(5);
        m_scrollY = std::clamp(m_scrollY, 0, m_vScrollBar->GetMaxPosition());
        m_scrollX = std::clamp(m_scrollX, 0, m_hScrollBar->GetMaxPosition());
        m_vScrollBar->SetPosition(m_scrollY);
        m_hScrollBar->SetPosition(m_scrollX);
    }
    void ListView::ScrollTo(int pixels) {
        m_scrollY = pixels;
        Layout();
        Invalidate();
    }
    void ListView::ScrollToHorizontal(int pixels) {
        m_scrollX = pixels;
        Layout();
        Invalidate();
    }
    void ListView::OnBoundsChanged() {
        Layout();
    }
    void ListView::OnPaint(Graphics& g) {
        Layout();
        const auto saved = g.Save();
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        const RectF all(0, 0, static_cast<float>(GetWidth()), static_cast<float>(GetHeight()));
        const RectF headerClip(2, 2, float(std::max(0, GetWidth() - 5)), float(std::max(0, GetHeaderHeight() - 1)));
        {
            const auto backgroundState = g.Save();
            // The white background stays out from under the translucent header.
            if (m_headerVisible) g.SetClip(headerClip, CombineModeExclude);
            SolidBrush bgBrush{Color(m_background)};
            g.FillRectangle(&bgBrush, all);
            if (m_border) {
                DrawBorder(g, all, m_border);
                DrawBorder(g, {1, 1, all.Width - 2, all.Height - 2}, 0x33FFFFFF);
            }
            g.Restore(backgroundState);
        }
        auto font = widget_detail::MakeFont(*this, m_fontStyle);
        StringFormat format;
        format.SetFormatFlags(StringFormatFlagsNoWrap);
        format.SetTrimming(StringTrimmingEllipsisCharacter);
        format.SetLineAlignment(StringAlignmentCenter);
        if (m_headerVisible && m_totalWidth > 0 && GetHeaderHeight() > 0) {
            // The header scrolls with the columns; titles are centered on the whole font height.
            const float scale = GetWindow() ? std::max(1.f, GetWindow()->GetScale()) : 1.f;
            const int physW = std::max(1, int(std::lround(m_contentWidth * scale)));
            const int physH = std::max(1, int(std::lround(GetHeaderHeight() * scale)));
            Bitmap header(physW, physH, PixelFormat32bppPARGB);
            {
                Graphics paint(&header);
                paint.Clear(Color(0));
                if (scale != 1.f) paint.ScaleTransform(scale, scale);
                paint.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
                const float h = float(GetHeaderHeight());
                FillGradient(paint, RectF(0, 0, float(m_contentWidth), h), 0xCCFFFFFF, 0x99FFFFFF);
                StringFormat headerFormat(StringFormatFlagsNoWrap);
                headerFormat.SetTrimming(StringTrimmingEllipsisCharacter);
                const float textHeight = float(int(font->GetHeight(&paint)));
                float x = 0;
                Pen line{Color(0x33000000)};
                SolidBrush ink{Color(0xD2000000)};
                for (int ci = 0; ci < static_cast<int>(m_columns.size()); ++ci) {
                    const auto& column = m_columns[ci];
                    if (column.width > 0) {
                        const bool sorted = (ci == m_sortColumn);
                        const float titlePad = sorted ? 16.f : 4.f;
                        if (!column.title.empty()) {
                            RectF text(x + 2, 2 + (h - 6 - textHeight) / 2,
                                       float(std::max(0.f, float(column.width) - titlePad)), textHeight);
                            const auto clip = paint.Save();
                            paint.SetClip(text);
                            paint.DrawString(column.title.c_str(), -1, font.get(), text, &headerFormat, &ink);
                            paint.Restore(clip);
                        }
                        if (sorted && column.width >= 20) {
                            const float cx = x + float(column.width) - 9.f;
                            const float cy = h * 0.5f;
                            PointF tri[3];
                            if (m_sortAscending) {
                                tri[0] = {cx, cy - 3.f};
                                tri[1] = {cx - 3.5f, cy + 2.f};
                                tri[2] = {cx + 3.5f, cy + 2.f};
                            } else {
                                tri[0] = {cx, cy + 3.f};
                                tri[1] = {cx - 3.5f, cy - 2.f};
                                tri[2] = {cx + 3.5f, cy - 2.f};
                            }
                            SolidBrush arrow{Color(0x96000000)};
                            paint.SetSmoothingMode(SmoothingModeAntiAlias);
                            paint.FillPolygon(&arrow, tri, 3);
                        }
                        if (!column.title.empty())
                            paint.DrawLine(&line, x + column.width - 1, 2.f, x + column.width - 1, h - 4);
                    }
                    x += column.width;
                }
                paint.DrawLine(&line, 0.f, h - 2, float(m_contentWidth), h - 2);
            }
            const auto clip = g.Save();
            g.SetClip(headerClip, CombineModeIntersect);
            g.DrawImage(&header, RectF(float(2 - m_scrollX), 2.f, float(m_contentWidth), float(GetHeaderHeight())), 0,
                        0, float(physW), float(physH), UnitPixel);
            g.Restore(clip);
        }
        const auto rowsClip = g.Save();
        g.SetClip(m_viewport, CombineModeIntersect);
        if (m_rows.empty() && !m_emptyText.empty()) {
            StringFormat emptyFmt;
            emptyFmt.SetAlignment(StringAlignmentCenter);
            emptyFmt.SetLineAlignment(StringAlignmentCenter);
            SolidBrush muted{Color(0xA0303840)};
            RectF emptyRect(float(m_viewport.X + 8), float(m_viewport.Y + 8),
                            float(std::max(0, m_viewport.Width - 16)), float(std::max(0, m_viewport.Height - 16)));
            g.DrawString(m_emptyText.c_str(), -1, font.get(), emptyRect, &emptyFmt, &muted);
        }
        const COLORREF themeBase = GetWindow() ? GetWindow()->GetBaseColor() : RGB(70, 130, 195);
        const ARGB hoverFill = m_explicitRowColors ? m_hoverColor : ToArgb(themeBase, 51);
        const ARGB selectedFill = m_explicitRowColors ? m_selectedColor : ToArgb(themeBase, 102);
        const int rowHeight = GetRowHeight(), start = m_scrollY / rowHeight;
        const int iconSize = std::clamp(rowHeight - 4, 12, 18);
        for (int row = start; row < GetRowCount(); ++row) {
            const int y = m_viewport.Y + row * rowHeight - m_scrollY;
            if (y >= m_viewport.GetBottom()) break;
            const bool selected = m_rowStates[row] != 0, hover = !selected && row == m_hoveredRow;
            const ARGB fill = selected ? selectedFill : hover ? hoverFill : 0;
            if (fill) {
                SolidBrush brush{Color(fill)};
                g.FillRectangle(&brush, 2, y, std::max(m_viewport.Width, m_contentWidth), rowHeight);
            }
            const ARGB baseRowColor = m_rowTextColors[row] ? m_rowTextColors[row] : m_textColor;
            int x = 2 - m_scrollX;
            for (int col = 0; col < static_cast<int>(m_columns.size()); ++col) {
                const auto width = m_columns[col].width;
                int leftPad = 2;
                if (col == 0 && m_iconCount > 0) {
                    if (m_rowIcons[row]) {
                        const int iy = y + (rowHeight - iconSize) / 2;
                        g.DrawImage(m_rowIcons[row].get(), Rect(x + 3, iy, iconSize, iconSize));
                    }
                    leftPad = iconSize + 7;
                }
                const ARGB cellColor = m_cellTextColors[row][col] ? m_cellTextColors[row][col] : baseRowColor;
                const ARGB color = selected && m_selectedText ? m_selectedText
                        : hover && m_hoverText                ? m_hoverText
                                                              : cellColor;
                SolidBrush brush{Color(color)};
                RectF text(static_cast<float>(x + leftPad), static_cast<float>(y),
                           static_cast<float>(std::max(0, width - leftPad - 2)), static_cast<float>(rowHeight));
                g.DrawString(m_rows[row][col].c_str(), -1, font.get(), text, &format, &brush);
                x += width;
            }
            if (row == m_selectedRow && IsTabFocused())
                DrawBorder(
                        g,
                        {2.f, static_cast<float>(y), static_cast<float>(m_totalWidth), static_cast<float>(rowHeight)},
                        4);
        }
        g.Restore(rowsClip);
        g.Restore(saved);
    }
    int ListView::RowAt(int x, int y) const {
        if (!m_viewport.Contains(x, y)) return -1;
        const int row = (y - m_viewport.Y + m_scrollY) / GetRowHeight();
        return row < GetRowCount() ? row : -1;
    }
    int ListView::HeaderColumnAt(int x, int y) const {
        if (!m_headerVisible) return -1;
        const int hh = GetHeaderHeight();
        if (y < 2 || y >= 2 + hh || x < 2 || x >= GetWidth() - 2) return -1;
        int edge = 2 - m_scrollX;
        for (int i = 0; i < static_cast<int>(m_columns.size()); ++i) {
            const int right = edge + m_columns[i].width;
            if (x >= edge && x < right) return i;
            edge = right;
        }
        return -1;
    }
    void ListView::OnMouseLeave() {
        SetTooltipText(L"");
        if (m_hoveredRow != -1 || m_hoveredCol != -1) {
            m_hoveredRow = -1;
            m_hoveredCol = -1;
            Invalidate();
        }
    }
    void ListView::OnMouseCancel() {
        Widget::OnMouseCancel();
        Invalidate();
    }
    bool ListView::OnMouseMove(int x, int y, UINT) {
        const int nextRow = RowAt(x, y);
        int nextCol = -1;
        if (nextRow >= 0) {
            int edge = 2 - m_scrollX;
            for (int i = 0; i < static_cast<int>(m_columns.size()); ++i) {
                const int right = edge + m_columns[i].width;
                if (x >= edge && x < right) {
                    nextCol = i;
                    break;
                }
                edge = right;
            }
        }
        if (nextRow != m_hoveredRow || nextCol != m_hoveredCol) {
            const bool rowChanged = (nextRow != m_hoveredRow);
            m_hoveredRow = nextRow;
            m_hoveredCol = nextCol;
            SetTooltipText(GetCellText(m_hoveredRow, m_hoveredCol));
            if (rowChanged) Invalidate();
        }
        if (OnHeaderClick && HeaderColumnAt(x, y) >= 0) {
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
        } else {
            SetCursor(LoadCursorW(nullptr, IDC_ARROW));
        }
        return true;
    }
    std::vector<int> ListView::GetSelectedRows() const {
        std::vector<int> rows;
        for (int row = 0; row < GetRowCount(); ++row)
            if (m_rowStates[row]) rows.push_back(row);
        return rows;
    }
    bool ListView::SelectRows(int row, bool control, bool shift, bool keepSelected) {
        if (row < 0 || row >= GetRowCount()) return false;
        const auto before = m_rowStates;
        const int beforeRow = m_selectedRow;
        if (m_singleSelection || (!control && !shift)) {
            if (!(keepSelected && m_rowStates[row])) {
                std::fill(m_rowStates.begin(), m_rowStates.end(), uint8_t(0));
                m_rowStates[row] = 1;
            }
            m_anchorRow = row;
        } else if (control) {
            m_rowStates[row] = !m_rowStates[row];
            m_anchorRow = row;
        } else {
            if (m_anchorRow < 0) m_anchorRow = row;
            std::fill(m_rowStates.begin(), m_rowStates.end(), uint8_t(0));
            for (int at = std::min(m_anchorRow, row); at <= std::max(m_anchorRow, row); ++at)
                m_rowStates[at] = 1;
        }
        m_selectedRow = row;
        Invalidate();
        return m_rowStates != before || m_selectedRow != beforeRow;
    }
    bool ListView::OnMouseDown(int x, int y, UINT button) {
        if ((button != VK_LBUTTON && button != VK_RBUTTON) || !IsEffectivelyEnabled()) return false;
        Layout();
        if (button == VK_LBUTTON) {
            if (const int col = HeaderColumnAt(x, y); col >= 0) {
                if (OnHeaderClick) OnHeaderClick(col);
                return true;
            }
        }
        const int row = RowAt(x, y);
        SelectRows(row, (GetKeyState(VK_CONTROL) & 0x8000) != 0, (GetKeyState(VK_SHIFT) & 0x8000) != 0,
                   button == VK_RBUTTON);
        Invalidate();
        // Every click on a row is reported, also when it was already selected.
        if (row >= 0 && OnSelectionChanged) OnSelectionChanged(row);
        return true;
    }
    bool ListView::OnMouseDoubleClick(int x, int y, UINT button) {
        if (button != VK_LBUTTON || !IsEffectivelyEnabled()) return false;
        Layout();
        const int row = RowAt(x, y);
        if (row < 0) return false;
        SelectRows(row, false, false, false);
        Invalidate();
        if (OnSelectionChanged) OnSelectionChanged(row);
        if (OnDoubleClick) OnDoubleClick(row);
        return true;
    }
    bool ListView::OnMouseUp(int x, int y, UINT button) {
        if (button != VK_LBUTTON && button != VK_RBUTTON) return false;
        if (button == VK_RBUTTON && OnRightClick) {
            if (auto* window = GetWindow()) {
                const int row = RowAt(x, y);
                const POINT origin = GetWindowOrigin();
                POINT p{window->ToPhysical(float(origin.x + x)), window->ToPhysical(float(origin.y + y))};
                ClientToScreen(window->GetHwnd(), &p);
                OnRightClick(row, p);
            }
            return true;
        }
        return true;
    }
    bool ListView::OnMouseWheel(int delta, int, int) {
        SetTooltipText(L"");
        Layout();
        if (!m_vVisible) return false;
        ScrollTo(m_vScrollBar->PositionAfter((delta > 0 ? -3 : 3) * GetRowHeight())); // three rows per notch
        return true;
    }
    bool ListView::OnKeyDown(UINT vk, UINT) {
        const int count = GetRowCount();
        if (!count) return false;
        const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        if (ctrl && vk == 'A' && !m_singleSelection) {
            std::fill(m_rowStates.begin(), m_rowStates.end(), uint8_t(1));
            if (m_selectedRow < 0) m_selectedRow = 0;
            m_anchorRow = 0;
            Invalidate();
            if (OnSelectionChanged) OnSelectionChanged(m_selectedRow);
            return true;
        }
        if (vk == VK_RETURN && m_selectedRow >= 0 && OnDoubleClick) {
            OnDoubleClick(m_selectedRow);
            return true;
        }
        Layout();
        const int page = std::max(1, m_viewport.Height / GetRowHeight());
        const int current = m_selectedRow;
        int target = current;
        switch (vk) {
            case VK_UP: target = current < 0 ? 0 : current - 1; break;
            case VK_DOWN: target = current + 1; break;
            case VK_HOME: target = 0; break;
            case VK_END: target = count - 1; break;
            case VK_PRIOR: target = current - page; break;
            case VK_NEXT: target = current + page; break;
            default: return false;
        }
        target = std::clamp(target, 0, count - 1);
        const bool changed = SelectRows(target, false, (GetKeyState(VK_SHIFT) & 0x8000) != 0);
        EnsureRowVisible(target);
        if (changed && OnSelectionChanged) OnSelectionChanged(target);
        return true;
    }
} // namespace exui
