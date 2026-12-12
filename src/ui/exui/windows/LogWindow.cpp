#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/LogWindow.h"
#include "app/launch/GameLog.h"
#include "app/launch/LaunchDefaults.h"
#include "app/launch/LogViewModel.h"
#include "app/system/Platform.h"
#include "ui/exui/Resources.h"
#include "ui/exui/widgets/CheckRadio.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/Menu.h"
#include "ui/exui/widgets/ScrollBar.h"
#include "ui/exui/widgets/TabBar.h"
#include "ui/exui/windows/Dialogs.h"

#include <core/base/i18n.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ForgottenMelody {

    namespace {
        using exui::ControlKind;

        constexpr int ROW_H = 18;
        constexpr int INSET = 2;
        constexpr int GUTTER = 16;
        constexpr int INDENT = 4;
        constexpr int BAR_W = 10;
        constexpr int TAB_H = 30;
        constexpr int LINE_END = 1 << 30;
        constexpr uint64_t NONE = ~0ull;
        constexpr size_t REPEAT_KEYS = 200;
        constexpr uint64_t REPEAT_TIMEOUT = 60000;

        constexpr UINT_PTR SEARCH_TIMER = 2;
        constexpr UINT SEARCH_DELAY_MS = 180;
        constexpr ULONGLONG FLASH_MS = 2500;

        Gdiplus::ARGB levelColor(GameLog::Level level) {
            switch (level) {
                case GameLog::Level::Fatal:
                case GameLog::Level::Error: return 0xD2C00000;
                case GameLog::Level::Warn: return 0xD2A05A00;
                case GameLog::Level::Debug: return 0x8C000000;
                case GameLog::Level::Launcher: return 0xD20060C0;
                default: return 0xD2000000;
            }
        }

        std::wstring logFontFamily() {
            const std::wstring def = exui::DefaultFontFamily();
            return def == L"宋体" ? def : L"Consolas";
        }

        int fitBtnWidth(const exui::Widget* w, int minW) {
            if (!w) return minW;
            return std::max(minW, static_cast<int>(std::ceil(exui::widget_detail::UnboundedTextWidth(*w))) + 20);
        }

        std::string maskNumbers(std::string_view text) {
            std::string out;
            out.reserve(text.size());
            bool inNumber = false;
            for (char c : text) {
                if ((c >= '0' && c <= '9') || (c == '.' && inNumber)) {
                    if (!inNumber) {
                        out += ' ';
                        inNumber = true;
                    }
                    continue;
                }
                inNumber = false;
                out += c;
            }
            return out;
        }

        bool isDivider(std::string_view text) {
            size_t chars = 0;
            for (size_t i = 0; i < text.size(); ++chars) {
                if (text[i] == '-' || text[i] == '=') {
                    ++i;
                } else if (text.compare(i, 3, "\xE2\x96\xAC") == 0) {
                    i += 3;
                } else {
                    return false;
                }
            }
            return chars > 5;
        }

        bool isBlank(std::string_view text) {
            return text.find_first_not_of(" \t\r") == std::string_view::npos;
        }

        bool writeClipboard(HWND owner, const std::wstring& text) {
            HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, (text.size() + 1) * sizeof(wchar_t));
            if (memory == nullptr) return false;
            auto* data = static_cast<wchar_t*>(GlobalLock(memory));
            if (data == nullptr) {
                GlobalFree(memory);
                return false;
            }
            std::copy(text.begin(), text.end(), data);
            data[text.size()] = L'\0';
            GlobalUnlock(memory);
            bool done = false;
            if (OpenClipboard(owner)) {
                done = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory) != nullptr;
                CloseClipboard();
            }
            if (!done) GlobalFree(memory);
            return done;
        }

        class LogView : public exui::Widget {
        public:
            struct Point {
                uint64_t row = 0;
                int column = 0;
            };

            enum class Unit { Character, Word, Line };

            std::function<void()> OnCopy;
            std::function<void()> OnStateChanged;
            std::function<void(POINT)> OnContextMenu;

            LogView(int x, int y, int width, int height) {
                SetTabStop(true);
                SetFont(logFontFamily(), 12.f);
                wrapping = LaunchDefaults::wrapLogLines();
                mergeRepeats = LaunchDefaults::mergeLogRepeats();

                vBar = &Add<exui::ScrollBar>(0, 0, BAR_W, 100, true);
                vBar->SetVisible(false);
                vBar->SetLineStep(ROW_H);
                vBar->OnScroll = [this](int position) {
                    scroll = position;
                    following = scroll >= maxScroll();
                    Invalidate();
                    if (OnStateChanged) OnStateChanged();
                };

                hBar = &Add<exui::ScrollBar>(0, 0, 100, BAR_W, false);
                hBar->SetVisible(false);
                hBar->SetLineStep(4);
                hBar->OnScroll = [this](int position) {
                    aside = std::max(0, position);
                    Invalidate();
                };

                SetBounds(x, y, width, height);
            }

            void resetFontMetrics() {
                SetFont(logFontFamily(), 12.f);
                cell = 0.f;
                layoutColumns = 0;
                Invalidate();
            }

            void setDrawTopBorder(bool draw) {
                if (drawTopBorder != draw) {
                    drawTopBorder = draw;
                    Invalidate();
                }
            }

            bool isWrapping() const { return wrapping; }
            bool isMergingRepeats() const { return mergeRepeats; }

            void setWrapping(bool on) {
                if (wrapping == on) return;
                wrapping = on;
                LaunchDefaults::setWrapLogLines(on);
                aside = 0;
                layoutColumns = 0;
                relayoutWrap();
                layoutBars();
                Invalidate();
                if (OnStateChanged) OnStateChanged();
            }

            void setMergeRepeats(bool on) {
                if (mergeRepeats == on) return;
                const uint64_t topNum = rows.empty() ? 0 : rows[indexAt(scroll)];
                mergeRepeats = on;
                LaunchDefaults::setMergeLogRepeats(on);
                rebuildAround(topNum);
                layoutBars();
                Invalidate();
                if (OnStateChanged) OnStateChanged();
            }

            void update() {
                bool changed = false;
                if (GameLog::generation() != seenGeneration) {
                    seenGeneration = GameLog::generation();
                    unfolded.clear();
                    restart();
                    clearSelection();
                    scroll = 0;
                    aside = 0;
                    following = true;
                    changed = true;
                }
                const uint64_t first = GameLog::first();
                if (selection && std::max(anchor.row, caret.row) < first) {
                    clearSelection();
                    changed = true;
                }
                uint64_t removed = 0;
                while (!rows.empty() && rows.front() < first) {
                    removed += (starts.size() > 1 ? starts[1] : visualEnd) - starts.front();
                    rows.pop_front();
                    starts.pop_front();
                    changed = true;
                }
                if (removed > 0) {
                    search.discardBefore(first);
                    if (!following) {
                        scroll = (int) std::max<long long>(0, scroll - (long long) removed * ROW_H);
                    }
                }
                folds.erase(folds.begin(), folds.lower_bound(first));
                unfolded.erase(unfolded.begin(), unfolded.lower_bound(first));
                repeated.erase(repeated.begin(), repeated.lower_bound(first));
                if (head != NONE && head < first) head = NONE;

                scanned = std::max(scanned, first);
                if (scanned < GameLog::end()) {
                    for (uint64_t n = scanned; n < GameLog::end(); ++n) {
                        scan(n);
                    }
                    scanned = GameLog::end();
                    changed = true;
                }
                if (changed) {
                    layoutBars();
                    Invalidate();
                }
            }

            uint64_t totalCount() const { return GameLog::end() - GameLog::first(); }
            uint64_t visibleCount() const { return rows.size(); }
            bool isFollowing() const { return following; }

            void follow() {
                following = true;
                layoutBars();
                Invalidate();
                if (OnStateChanged) OnStateChanged();
            }

            bool hasSelection() const {
                Point from, to;
                return normalizedRange(from, to);
            }

            void selectAll() {
                if (rows.empty()) return;
                anchor = {rows.front(), 0};
                caret = {rows.back(), LINE_END};
                selection = true;
                Invalidate();
                if (OnStateChanged) OnStateChanged();
            }

            void clearSelection() {
                selection = false;
                dragging = false;
                StopTimer();
            }

            uint64_t selectedLineCount() const {
                Point from, to;
                if (!normalizedRange(from, to)) return 0;
                const size_t i0 = positionOf(from.row);
                const size_t i1 = positionOf(to.row);
                if (i0 >= rows.size() || i1 >= rows.size() || i0 > i1) return 0;
                return static_cast<uint64_t>(i1 - i0 + 1);
            }

            uint64_t selectedCharCount() const {
                Point from, to;
                if (!normalizedRange(from, to) || from.row != to.row) return 0;
                if (from.row < GameLog::first() || from.row >= GameLog::end()) return 0;
                const std::string& line = GameLog::line(from.row).text;
                const size_t b0 = LogViewModel::byteAt(line, from.column);
                const size_t b1 = to.column >= LINE_END ? line.size() : LogViewModel::byteAt(line, to.column);
                if (b1 <= b0) return 0;
                return Platform::widen(line.substr(b0, b1 - b0)).size();
            }

            bool searching() const { return !search.query().empty(); }
            size_t matchCount() const { return search.count(); }
            int currentMatch() const { return search.index(); }

            void setQuery(const std::string& text) {
                if (!search.setQuery(text)) return;
                if (!search.query().empty()) {
                    for (uint64_t n : rows) {
                        search.scan(n, GameLog::line(n).text);
                    }
                    step(1);
                }
                Invalidate();
            }

            void step(int direction) {
                const uint64_t top = rows.empty() ? 0 : rows[indexAt(scroll)];
                if (auto number = search.step(direction, top)) {
                    reveal(*number);
                }
            }

            std::wstring selectedOrAllText(uint64_t& outLines, uint64_t& outChars) const {
                outLines = 0;
                outChars = 0;
                if (rows.empty()) return {};

                Point from, to;
                if (!normalizedRange(from, to)) {
                    std::string out;
                    for (uint64_t n : rows) {
                        out += GameLog::line(n).text;
                        out += "\r\n";
                    }
                    outLines = rows.size();
                    return Platform::widen(out);
                }

                const size_t i0 = positionOf(from.row);
                const size_t i1 = positionOf(to.row);
                if (i0 >= rows.size() || i1 >= rows.size() || i0 > i1) return {};

                if (i0 == i1) {
                    const std::string& line = GameLog::line(rows[i0]).text;
                    const size_t b0 = LogViewModel::byteAt(line, from.column);
                    const size_t b1 = to.column >= LINE_END ? line.size() : LogViewModel::byteAt(line, to.column);
                    if (b1 <= b0) return {};
                    std::wstring w = Platform::widen(line.substr(b0, b1 - b0));
                    outChars = w.size();
                    outLines = 1;
                    return w;
                }

                std::string out;
                for (size_t i = i0; i <= i1; ++i) {
                    const std::string& line = GameLog::line(rows[i]).text;
                    size_t b0 = (i == i0) ? LogViewModel::byteAt(line, from.column) : 0;
                    size_t b1 = (i == i1 && to.column < LINE_END) ? LogViewModel::byteAt(line, to.column) : line.size();
                    if (b1 > b0) out.append(line.data() + b0, b1 - b0);
                    if (i < i1 || to.column >= LINE_END) out += "\r\n";
                }
                outLines = static_cast<uint64_t>(i1 - i0 + 1);
                return Platform::widen(out);
            }

            void OnPaint(Gdiplus::Graphics& g) override {
                using namespace Gdiplus;
                auto font = exui::widget_detail::MakeFont(*this, m_fontStyle);
                StringFormat format(StringFormat::GenericTypographic());
                format.SetFormatFlags(StringFormatFlagsNoWrap | StringFormatFlagsMeasureTrailingSpaces);
                format.SetLineAlignment(StringAlignmentCenter);
                g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);

                if (cell <= 0.f && font) {
                    const float w10 = exui::MeasureCrispText(g, L"0000000000", *font, RectF(0, 0, 0, 0), format).Width;
                    cell = std::max(5.f, w10 / 10.f);
                }
                ensureWrapLayout();
                layoutBars();

                SolidBrush backing(Color(0xD2FFFFFF));
                g.FillRectangle(&backing, 0, 0, GetWidth(), GetHeight());
                Pen border(Color(0x50000000));
                if (drawTopBorder) {
                    g.DrawRectangle(&border, 0, 0, GetWidth() - 1, GetHeight() - 1);
                } else {
                    g.DrawLine(&border, 0, 0, 0, GetHeight() - 1);
                    g.DrawLine(&border, GetWidth() - 1, 0, GetWidth() - 1, GetHeight() - 1);
                    g.DrawLine(&border, 0, GetHeight() - 1, GetWidth() - 1, GetHeight() - 1);
                }

                const Rect view(INSET, INSET, viewWidth(), viewHeight());
                const auto saved = g.Save();
                g.SetClip(view, CombineModeIntersect);

                if (rows.empty()) {
                    StringFormat centered;
                    centered.SetAlignment(StringAlignmentCenter);
                    centered.SetLineAlignment(StringAlignmentCenter);
                    const std::wstring emptyText = I18n::trw(GameLog::any() ? I18n::key("ui.launch.log.empty")
                                                                            : I18n::key("ui.launch.log.empty_idle"));
                    if (font) {
                        exui::DrawCrispText(g, emptyText, *font,
                                            RectF((REAL) view.X, (REAL) view.Y, (REAL) view.Width, (REAL) view.Height),
                                            centered, 0x96000000);
                    }
                    g.Restore(saved);
                    return;
                }

                const float textLeft = static_cast<float>(view.X + GUTTER + INDENT);
                const int visibleCols = visibleColumns();
                Point selFrom, selTo;
                const bool hasSel = normalizedRange(selFrom, selTo);
                const uint64_t matchedNum = search.current().value_or(NONE);

                size_t idx = indexAt(scroll);
                while (idx < rows.size()) {
                    const int rowTop = view.Y + topOf(idx) - scroll;
                    if (rowTop >= view.GetBottom()) break;

                    const uint64_t number = rows[idx];
                    const GameLog::Line& entry = GameLog::line(number);
                    const bool isFoldHead = folds.count(number) != 0;
                    const bool isExpanded = unfolded.count(number) != 0;
                    const uint32_t foldCount = isFoldHead ? folds.at(number) : 0;
                    const auto repIt = repeated.find(number);
                    const int repCount = repIt != repeated.end() ? repIt->second : 1;

                    // Gutter disclosure arrow for stack trace heads.
                    if (isFoldHead) {
                        const float cx = static_cast<float>(view.X + GUTTER / 2);
                        const float cy = static_cast<float>(rowTop + ROW_H / 2);
                        SolidBrush triBrush(Color(0x98000000));
                        PointF pts[3];
                        if (isExpanded) {
                            pts[0] = {cx - 3.5f, cy - 2.f};
                            pts[1] = {cx + 3.5f, cy - 2.f};
                            pts[2] = {cx, cy + 2.8f};
                        } else {
                            pts[0] = {cx - 2.f, cy - 3.5f};
                            pts[1] = {cx + 2.8f, cy};
                            pts[2] = {cx - 2.f, cy + 3.5f};
                        }
                        g.SetSmoothingMode(SmoothingModeAntiAlias);
                        g.FillPolygon(&triBrush, pts, 3);
                    } else if (entry.trace) {
                        Pen traceGuide(Color(0x38000000), 1.f);
                        const float gx = static_cast<float>(view.X + GUTTER / 2);
                        g.DrawLine(&traceGuide, gx, (REAL) rowTop, gx, (REAL) (rowTop + ROW_H));
                    }

                    const int totalCols = LogViewModel::columnsBefore(entry.text, entry.text.size());
                    std::vector<int> segStarts;
                    if (wrapping && layoutColumns > 0) {
                        segStarts = LogViewModel::wrapStarts(entry.text, layoutColumns);
                    } else {
                        segStarts.push_back(aside);
                    }

                    std::string lowerLine;
                    const bool lineHasMatch = !search.query().empty() && search.contains(entry.text);
                    if (lineHasMatch) lowerLine = LogViewModel::Search::lowered(entry.text);

                    float lastSegmentEndX = textLeft;
                    int lastSegmentY = rowTop;

                    for (size_t seg = 0; seg < segStarts.size(); ++seg) {
                        const int y = rowTop + static_cast<int>(seg) * ROW_H;
                        if (y + ROW_H <= view.Y) continue;
                        if (y >= view.GetBottom()) break;

                        const int segStartCol = segStarts[seg];
                        const int segCap = wrapping && layoutColumns > 0
                                ? ((seg + 1 < segStarts.size()) ? (segStarts[seg + 1] - segStartCol) : layoutColumns)
                                : (visibleCols + 2);
                        int skipped = 0;
                        std::string_view shown = LogViewModel::columnsOf(entry.text, segStartCol, segCap, skipped);
                        const int shownCols = LogViewModel::columnsBefore(shown, shown.size());
                        const int segEndCol = skipped + shownCols;

                        // Selection highlight on this segment.
                        if (hasSel && number >= selFrom.row && number <= selTo.row) {
                            const int s0 = (number == selFrom.row) ? selFrom.column : 0;
                            const int s1 = (number == selTo.row) ? selTo.column : LINE_END;
                            const int vis0 = std::max(s0, skipped);
                            const int vis1 = std::min(s1, (s1 >= LINE_END && seg + 1 == segStarts.size())
                                                                  ? std::max(segEndCol + 1, totalCols)
                                                                  : segEndCol);
                            if (vis1 > vis0 || (s1 >= LINE_END && seg + 1 == segStarts.size() && number < selTo.row)) {
                                const float x0 = textLeft + static_cast<float>(vis0 - skipped) * cell;
                                const float x1 = (s1 >= LINE_END && seg + 1 == segStarts.size())
                                        ? static_cast<float>(view.GetRight())
                                        : textLeft + static_cast<float>(std::max(vis1, vis0) - skipped) * cell;
                                SolidBrush selFill(Color(0x360060C0));
                                g.FillRectangle(&selFill, x0, (REAL) y, std::max(4.f, x1 - x0), (REAL) ROW_H);
                            }
                        }

                        // Search match highlights on this segment.
                        if (lineHasMatch) {
                            SolidBrush tint(Color(number == matchedNum ? 0xA0FFB400 : 0x50FFB400));
                            for (size_t at = lowerLine.find(search.query()); at != std::string::npos;
                                 at = lowerLine.find(search.query(), at + search.query().size())) {
                                const int m0 = LogViewModel::columnsBefore(entry.text, at);
                                const int m1 = LogViewModel::columnsBefore(entry.text, at + search.query().size());
                                const int vis0 = std::max(m0, skipped);
                                const int vis1 = std::min(m1, segEndCol);
                                if (vis1 <= vis0) continue;
                                const float x0 = textLeft + static_cast<float>(vis0 - skipped) * cell;
                                const float x1 = textLeft + static_cast<float>(vis1 - skipped) * cell;
                                g.FillRectangle(&tint, x0 - 1.f, (REAL) y + 1.f, x1 - x0 + 2.f, (REAL) ROW_H - 2.f);
                            }
                        }

                        if (!shown.empty() && font) {
                            const std::wstring wide = Platform::widen(std::string(shown));
                            exui::DrawCrispText(g, wide, *font,
                                                RectF(textLeft, (REAL) y, (REAL) view.GetRight() - textLeft, (REAL) ROW_H),
                                                format, levelColor(entry.level));
                        }
                        lastSegmentEndX = textLeft + static_cast<float>(shownCols) * cell;
                        lastSegmentY = y;
                    }

                    // Inline badges for collapsed stack trace (+N 行) and merged repeats (N 次).
                    float badgeX = lastSegmentEndX + 8.f;
                    if (isFoldHead && !isExpanded && foldCount > 0 && font && lastSegmentY < view.GetBottom()) {
                        const std::wstring badge = I18n::trwf(foldCount == 1 ? I18n::key("ui.launch.log.fold_lines_one")
                                                                             : I18n::key("ui.launch.log.fold_lines"),
                                                              foldCount);
                        badgeX = paintPill(g, *font, badge, badgeX, (float) lastSegmentY, 0x240060C0, 0xD20055A8);
                    }
                    if (repCount > 1 && font && lastSegmentY < view.GetBottom()) {
                        const std::wstring badge = I18n::trwf("ui.launch.log.repeat_count", repCount);
                        paintPill(g, *font, badge, badgeX, (float) lastSegmentY, 0x22A05A00, 0xD28A4B00);
                    }

                    ++idx;
                }
                g.Restore(saved);
            }

            bool OnMouseDown(int x, int y, UINT button) override {
                if (button == VK_RBUTTON) {
                    return true;
                }
                if (button != VK_LBUTTON || rows.empty()) return true;

                // Gutter click toggles stack trace fold.
                if (x >= INSET && x < INSET + GUTTER) {
                    const size_t idx = indexAt(std::max(0, y - INSET + scroll));
                    if (idx < rows.size() && folds.count(rows[idx]) != 0) {
                        toggleFold(rows[idx]);
                        return true;
                    }
                }

                // Clicking collapsed badge expands stack trace.
                {
                    const size_t idx = indexAt(std::max(0, y - INSET + scroll));
                    if (idx < rows.size() && folds.count(rows[idx]) != 0 && unfolded.count(rows[idx]) == 0) {
                        const Point hit = pointAt(x, y);
                        const int lineCols = LogViewModel::columnsBefore(GameLog::line(rows[idx]).text,
                                                                         GameLog::line(rows[idx]).text.size());
                        if (hit.row == rows[idx] && hit.column >= lineCols && !wrapping) {
                            toggleFold(rows[idx]);
                            return true;
                        }
                    }
                }

                const DWORD now = GetTickCount();
                if (now - lastClickTime <= GetDoubleClickTime() && std::abs(x - lastClickPt.x) <= 4 &&
                    std::abs(y - lastClickPt.y) <= 4) {
                    clickCount = (clickCount % 3) + 1;
                } else {
                    clickCount = 1;
                }
                lastClickTime = now;
                lastClickPt = {x, y};

                const Point hit = pointAt(x, y);
                if (clickCount == 3) {
                    unit = Unit::Line;
                    unitFrom = {hit.row, 0};
                    unitTo = {hit.row, LINE_END};
                    anchor = unitFrom;
                    caret = unitTo;
                    selection = true;
                } else if (clickCount == 2) {
                    unit = Unit::Word;
                    const auto [w0, w1] = LogViewModel::wordAround(GameLog::line(hit.row).text, hit.column);
                    unitFrom = {hit.row, w0};
                    unitTo = {hit.row, w1};
                    anchor = unitFrom;
                    caret = unitTo;
                    selection = true;
                } else {
                    unit = Unit::Character;
                    if ((GetKeyState(VK_SHIFT) & 0x8000) != 0 && selection) {
                        caret = hit;
                    } else {
                        anchor = caret = hit;
                        selection = true;
                    }
                }
                dragging = true;
                dragX = x;
                dragY = y;
                StartTimer(40);
                Invalidate();
                if (OnStateChanged) OnStateChanged();
                return true;
            }

            bool OnMouseDoubleClick(int x, int y, UINT button) override {
                return OnMouseDown(x, y, button);
            }

            bool OnMouseMove(int x, int y, UINT) override {
                if (dragging && !rows.empty()) {
                    dragX = x;
                    dragY = y;
                    extendSelectionTo(x, y);
                    Invalidate();
                    if (OnStateChanged) OnStateChanged();
                }
                return true;
            }

            bool OnMouseUp(int x, int y, UINT button) override {
                if (button == VK_LBUTTON) {
                    if (dragging && anchor.row == caret.row && anchor.column == caret.column && unit == Unit::Character) {
                        selection = false;
                    }
                    dragging = false;
                    StopTimer();
                    Invalidate();
                    if (OnStateChanged) OnStateChanged();
                } else if (button == VK_RBUTTON && OnContextMenu) {
                    POINT pt{x, y};
                    const POINT origin = GetWindowOrigin();
                    pt.x += origin.x;
                    pt.y += origin.y;
                    if (auto* w = GetWindow()) {
                        pt.x = w->ToPhysical(static_cast<float>(pt.x));
                        pt.y = w->ToPhysical(static_cast<float>(pt.y));
                        ClientToScreen(w->GetHwnd(), &pt);
                    }
                    OnContextMenu(pt);
                }
                return true;
            }

            void OnMouseCancel() override {
                dragging = false;
                StopTimer();
                Widget::OnMouseCancel();
            }

            void OnTimer() override {
                if (!dragging || rows.empty()) {
                    StopTimer();
                    return;
                }
                bool moved = false;
                if (dragY < INSET) {
                    scroll -= ROW_H;
                    following = false;
                    moved = true;
                } else if (dragY >= INSET + viewHeight()) {
                    scroll += ROW_H;
                    moved = true;
                }
                if (!wrapping) {
                    if (dragX < INSET + GUTTER) {
                        aside = std::max(0, aside - 4);
                        moved = true;
                    } else if (dragX >= INSET + viewWidth()) {
                        aside = std::min(maxAside(), aside + 4);
                        moved = true;
                    }
                }
                if (!moved) return;
                layoutBars();
                extendSelectionTo(std::clamp(dragX, INSET, INSET + viewWidth() - 1),
                                  std::clamp(dragY, INSET, INSET + viewHeight() - 1));
                Invalidate();
                if (OnStateChanged) OnStateChanged();
            }

            bool OnMouseWheel(int delta, int, int) override {
                if (!wrapping && (GetKeyState(VK_SHIFT) & 0x8000) != 0) {
                    aside = std::clamp(aside - delta * 8 / WHEEL_DELTA, 0, maxAside());
                    layoutBars();
                } else {
                    scroll -= delta * 3 * ROW_H / WHEEL_DELTA;
                    following = delta < 0 && scroll >= maxScroll();
                    layoutBars();
                }
                Invalidate();
                if (OnStateChanged) OnStateChanged();
                return true;
            }

            bool OnKeyDown(UINT vk, UINT) override {
                const bool control = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                const int page = std::max(ROW_H, viewHeight() - ROW_H);
                switch (vk) {
                    case 'A':
                        if (!control || rows.empty()) return false;
                        selectAll();
                        return true;
                    case 'C':
                        if (!control) return false;
                        if (OnCopy) OnCopy();
                        return true;
                    case VK_ESCAPE:
                        if (!selection) return false;
                        clearSelection();
                        Invalidate();
                        if (OnStateChanged) OnStateChanged();
                        return true;
                    case VK_UP:
                    case VK_PRIOR:
                        scroll -= vk == VK_UP ? ROW_H : page;
                        following = false;
                        break;
                    case VK_DOWN:
                    case VK_NEXT:
                        scroll += vk == VK_DOWN ? ROW_H : page;
                        following = scroll >= maxScroll();
                        break;
                    case VK_LEFT:
                        if (!wrapping) aside = std::max(0, aside - 8);
                        break;
                    case VK_RIGHT:
                        if (!wrapping) aside = std::min(maxAside(), aside + 8);
                        break;
                    case VK_HOME:
                        scroll = 0;
                        following = false;
                        break;
                    case VK_END: following = true; break;
                    default: return false;
                }
                layoutBars();
                Invalidate();
                if (OnStateChanged) OnStateChanged();
                return true;
            }

        protected:
            void OnBoundsChanged() override {
                Widget::OnBoundsChanged();
                ensureWrapLayout();
                layoutBars();
            }

        private:
            struct Repeat {
                uint64_t row = 0;
                uint64_t seen = 0;
                int count = 1;
            };

            exui::ScrollBar* vBar = nullptr;
            exui::ScrollBar* hBar = nullptr;
            bool drawTopBorder = true;

            uint64_t seenGeneration = NONE;
            uint64_t scanned = 0;
            std::deque<uint64_t> rows;
            std::deque<uint64_t> starts;
            uint64_t visualEnd = 0;
            int layoutColumns = 0;
            int widestCols = 0;

            bool wrapping = true;
            bool mergeRepeats = true;
            bool rebuilding = false;
            uint64_t head = NONE;
            std::map<uint64_t, uint32_t> folds;
            std::set<uint64_t> unfolded;
            std::map<uint64_t, int> repeated;
            std::unordered_map<std::string, Repeat> repeats;

            LogViewModel::Search search;

            bool selection = false;
            bool dragging = false;
            Unit unit = Unit::Character;
            Point anchor{};
            Point caret{};
            Point unitFrom{};
            Point unitTo{};
            int clickCount = 0;
            DWORD lastClickTime = 0;
            POINT lastClickPt{};
            int dragX = 0, dragY = 0;

            int scroll = 0;
            int aside = 0;
            bool following = true;
            float cell = 0.f;

            static float paintPill(Gdiplus::Graphics& g, const Gdiplus::Font& font, const std::wstring& label, float x,
                                   float rowY, Gdiplus::ARGB fill, Gdiplus::ARGB ink) {
                Gdiplus::StringFormat fmt(Gdiplus::StringFormatFlagsNoWrap);
                fmt.SetAlignment(Gdiplus::StringAlignmentCenter);
                fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                const float w = std::ceil(exui::MeasureCrispText(g, label, font, Gdiplus::RectF(0, 0, 200, 20), fmt).Width) +
                        10.f;
                const Gdiplus::RectF box(x, rowY + 1.f, w, static_cast<float>(ROW_H - 2));
                exui::FillRoundedRect(g, box, 4.f, fill);
                exui::DrawCrispText(g, label, font, box, fmt, ink);
                return x + w + 6.f;
            }

            int viewWidth() const {
                return std::max(0, GetWidth() - 2 * INSET - (vBar && vBar->IsVisible() ? BAR_W : 0));
            }

            int viewHeight() const {
                return std::max(ROW_H, GetHeight() - 2 * INSET - (hBar && hBar->IsVisible() ? BAR_W : 0));
            }

            int visibleColumns() const {
                const float c = cell > 0.f ? cell : 7.f;
                return std::max(12, static_cast<int>((viewWidth() - GUTTER - INDENT) / c));
            }

            int maxAside() const {
                if (wrapping) return 0;
                return std::max(0, widestCols - visibleColumns() + 6);
            }

            uint64_t visualBase() const { return starts.empty() ? visualEnd : starts.front(); }

            int topOf(size_t index) const {
                const uint64_t line = index < starts.size() ? starts[index] : visualEnd;
                return static_cast<int>(line - visualBase()) * ROW_H;
            }

            int maxScroll() const {
                const uint64_t totalVis = visualEnd - visualBase();
                return static_cast<int>(std::max<long long>(0, static_cast<long long>(totalVis) * ROW_H - viewHeight()));
            }

            size_t positionOf(uint64_t number) const {
                return static_cast<size_t>(std::lower_bound(rows.begin(), rows.end(), number) - rows.begin());
            }

            size_t indexAt(int yPx) const {
                if (rows.empty()) return 0;
                const uint64_t line = visualBase() + static_cast<uint64_t>(std::max(0, yPx / ROW_H));
                const size_t idx =
                        static_cast<size_t>(std::upper_bound(starts.begin(), starts.end(), line) - starts.begin());
                return std::min(rows.size() - 1, idx == 0 ? 0 : idx - 1);
            }

            uint64_t spanOf(uint64_t number) const {
                if (!wrapping || layoutColumns <= 0) return 1;
                return static_cast<uint64_t>(LogViewModel::wrappedRows(GameLog::line(number).text, layoutColumns));
            }

            void ensureWrapLayout() {
                if (cell <= 0.f) return;
                const int targetCols = wrapping ? visibleColumns() : 0;
                if (targetCols != layoutColumns) {
                    relayoutWrap();
                }
            }

            void relayoutWrap() {
                const size_t top = rows.empty() ? 0 : indexAt(scroll);
                layoutColumns = wrapping ? visibleColumns() : 0;
                uint64_t line = 0;
                for (size_t i = 0; i < rows.size(); ++i) {
                    starts[i] = line;
                    line += spanOf(rows[i]);
                }
                visualEnd = line;
                if (!following && !rows.empty()) {
                    scroll = topOf(top);
                }
            }

            void layoutBars() {
                if (!vBar || !hBar) return;
                const int rawW = std::max(0, GetWidth() - 2 * INSET);
                const int rawH = std::max(ROW_H, GetHeight() - 2 * INSET);
                bool needH = !wrapping && widestCols > std::max(12, static_cast<int>((rawW - GUTTER - INDENT) /
                                                                                     (cell > 0.f ? cell : 7.f)));
                int contentH = static_cast<int>(std::min<uint64_t>(1ull << 29, (visualEnd - visualBase()) * ROW_H));
                bool needV = contentH > (rawH - (needH ? BAR_W : 0));
                if (needV && !wrapping) {
                    needH = widestCols > std::max(12, static_cast<int>((rawW - BAR_W - GUTTER - INDENT) /
                                                                       (cell > 0.f ? cell : 7.f)));
                }
                vBar->SetVisible(needV);
                hBar->SetVisible(needH);

                const int vw = viewWidth();
                const int vh = viewHeight();
                const int mostV = maxScroll();
                if (following) scroll = mostV;
                scroll = std::clamp(scroll, 0, mostV);
                vBar->SetBounds(GetWidth() - INSET - BAR_W, INSET, BAR_W, vh);
                vBar->SetRange(0, mostV, vh);
                vBar->SetPosition(scroll);

                const int mostH = maxAside();
                aside = std::clamp(aside, 0, mostH);
                hBar->SetBounds(INSET, GetHeight() - INSET - BAR_W, vw, BAR_W);
                hBar->SetRange(0, mostH, visibleColumns());
                hBar->SetPosition(aside);
            }

            void dropRow(uint64_t number) {
                auto at = std::lower_bound(rows.begin(), rows.end(), number);
                if (at == rows.end() || *at != number) return;
                const size_t idx = static_cast<size_t>(at - rows.begin());
                const int y = topOf(idx);
                const uint64_t span = (idx + 1 < starts.size() ? starts[idx + 1] : visualEnd) - starts[idx];
                rows.erase(at);
                starts.erase(starts.begin() + static_cast<ptrdiff_t>(idx));
                for (size_t i = idx; i < starts.size(); ++i) starts[i] -= span;
                visualEnd -= span;
                if (!rebuilding && !following && y < scroll) {
                    scroll = std::max(0, scroll - static_cast<int>(span) * ROW_H);
                }
                search.erase(number);
                repeated.erase(number);
            }

            void merge(uint64_t number, const GameLog::Line& entry) {
                if (isBlank(entry.text) || isDivider(entry.text)) return;
                std::string key = maskNumbers(entry.text);
                auto found = repeats.find(key);
                if (found == repeats.end()) {
                    if (repeats.size() >= REPEAT_KEYS) {
                        repeats.erase(std::min_element(repeats.begin(), repeats.end(), [](const auto& a, const auto& b) {
                            return a.second.seen < b.second.seen;
                        }));
                    }
                    repeats.emplace(std::move(key), Repeat{number, entry.at, 1});
                    return;
                }
                Repeat& last = found->second;
                if (entry.at - last.seen >= REPEAT_TIMEOUT || unfolded.count(last.row) != 0) {
                    last = Repeat{number, entry.at, 1};
                    return;
                }
                dropRow(last.row);
                last = Repeat{number, entry.at, last.count + 1};
                repeated[number] = last.count;
            }

            void scan(uint64_t number) {
                const GameLog::Line& entry = GameLog::line(number);
                if (!entry.trace) {
                    head = number;
                    if (mergeRepeats) merge(number, entry);
                } else if (head != NONE) {
                    folds[head]++;
                    if (unfolded.count(head) == 0) return;
                }
                const int cols = LogViewModel::columnsBefore(entry.text, entry.text.size());
                if (cols > widestCols) widestCols = cols;
                starts.push_back(visualEnd);
                visualEnd += spanOf(number);
                rows.push_back(number);
                search.scan(number, entry.text);
            }

            void restart() {
                rows.clear();
                starts.clear();
                visualEnd = 0;
                widestCols = 0;
                search.resetMatches();
                head = NONE;
                folds.clear();
                repeated.clear();
                repeats.clear();
                scanned = GameLog::first();
            }

            void rebuildAround(uint64_t number) {
                const int offset = topOf(positionOf(number)) - scroll;
                rebuilding = true;
                restart();
                update();
                rebuilding = false;
                if (!following) {
                    scroll = std::max(0, topOf(positionOf(number)) - offset);
                }
                layoutBars();
            }

            void toggleFold(uint64_t number) {
                if (unfolded.erase(number) == 0) unfolded.insert(number);
                rebuildAround(number);
                Invalidate();
                if (OnStateChanged) OnStateChanged();
            }

            static bool pointLess(const Point& a, const Point& b) {
                return a.row != b.row ? a.row < b.row : a.column < b.column;
            }

            bool normalizedRange(Point& from, Point& to) const {
                if (!selection || rows.empty()) return false;
                from = anchor;
                to = caret;
                if (pointLess(to, from)) std::swap(from, to);
                const uint64_t first = rows.front();
                const uint64_t last = rows.back();
                if (to.row < first || from.row > last) return false;
                if (from.row < first) {
                    from.row = first;
                    from.column = 0;
                }
                if (to.row > last) {
                    to.row = last;
                    to.column = LINE_END;
                }
                if (from.row == to.row && from.column >= to.column) return false;
                return true;
            }

            Point pointAt(int x, int y) const {
                if (rows.empty()) return {};
                const int contentY = std::max(0, y - INSET + scroll);
                const size_t idx = indexAt(contentY);
                const uint64_t num = rows[idx];
                const GameLog::Line& entry = GameLog::line(num);
                const float c = cell > 0.f ? cell : 7.f;
                const float localCol = std::max(0.f, (static_cast<float>(x - INSET - GUTTER - INDENT)) / c);
                int segStart = aside;
                if (wrapping && layoutColumns > 0) {
                    const int rowOffset = std::max(0, (contentY - topOf(idx)) / ROW_H);
                    const auto segs = LogViewModel::wrapStarts(entry.text, layoutColumns);
                    segStart = segs[std::min<size_t>(segs.size() - 1, static_cast<size_t>(rowOffset))];
                }
                const int col = LogViewModel::nearestColumn(entry.text, static_cast<float>(segStart) + localCol);
                return {num, col};
            }

            void extendSelectionTo(int x, int y) {
                const Point hit = pointAt(x, y);
                if (unit == Unit::Character) {
                    caret = hit;
                } else if (unit == Unit::Word) {
                    const auto [w0, w1] = LogViewModel::wordAround(GameLog::line(hit.row).text, hit.column);
                    const Point wordStart{hit.row, w0};
                    const Point wordEnd{hit.row, w1};
                    if (pointLess(wordStart, unitFrom)) {
                        anchor = unitTo;
                        caret = wordStart;
                    } else {
                        anchor = unitFrom;
                        caret = wordEnd;
                    }
                } else {
                    if (hit.row < unitFrom.row) {
                        anchor = unitTo;
                        caret = {hit.row, 0};
                    } else {
                        anchor = unitFrom;
                        caret = {hit.row, LINE_END};
                    }
                }
            }

            void reveal(uint64_t number) {
                const int y = topOf(positionOf(number));
                if (y < scroll || y + ROW_H > scroll + viewHeight()) {
                    scroll = std::max(0, y - viewHeight() * 2 / 5);
                }
                following = false;
                layoutBars();
                Invalidate();
            }
        };

        class LogWindow : public LiveForm {
        public:
            enum : uint32_t {
                TABS = 1,
                CLOSE_TAB,
                VIEW,
                STATUS,
                WRAP,
                MERGE,
                BOTTOM,
                SEARCH,
                PREVIOUS,
                NEXT,
                PAUSE,
                COPY,
                EXPORT,
                CLEAR,
            };

            enum : int {
                CMD_COPY = 1,
                CMD_SELECT_ALL,
                CMD_WRAP,
                CMD_MERGE,
                CMD_BOTTOM,
                CMD_CLEAR,
            };

            bool create() {
                SetResizable(true, 640, 380);
                if (!createDialog(*this, nullptr, I18n::trw("ui.launch.log.title"), 880, 540,
                                  exui::CaptionButtonMask::Title | exui::CaptionButtonMask::Minimize |
                                          exui::CaptionButtonMask::Maximize | exui::CaptionButtonMask::Close)) {
                    return false;
                }
                SetIndependent(true);

                auto tabPtr = std::make_shared<exui::TabBar>(16, 36, 800, TAB_H);
                tabPtr->SetThemeColor(skinBaseColor(exui::Skin::DialogBackground));
                tabPtr->SetVisible(false);
                tabPtr->OnChanged = [this](int index) {
                    if (index >= 0 && index < (int) shownTabIds.size()) {
                        GameLog::show(shownTabIds[index]);
                        refresh();
                    }
                };
                tabs = tabPtr.get();
                AddControl(TABS, tabPtr);

                auto lines = std::make_shared<LogView>(16, 36, 848, 434);
                view = lines.get();
                view->OnCopy = [this] { copy(); };
                view->OnStateChanged = [this] { refreshStatusOnly(); };
                view->OnContextMenu = [this](POINT pt) { showContextMenu(pt); };
                AddControl(VIEW, lines);

                const exui::ControlSpec controls[] = {
                        {.id = CLOSE_TAB, .kind = ControlKind::Button, .bounds = {}, .caption = L"×", .visible = false},
                        {STATUS, ControlKind::Label, {}},
                        {WRAP, ControlKind::Check, {}},
                        {MERGE, ControlKind::Check, {}},
                        {.id = BOTTOM, .kind = ControlKind::Button, .bounds = {}, .visible = false},
                        {SEARCH, ControlKind::Edit, {}},
                        {PREVIOUS, ControlKind::Button, {}},
                        {NEXT, ControlKind::Button, {}},
                        {PAUSE, ControlKind::Button, {}},
                        {COPY, ControlKind::Button, {}},
                        {EXPORT, ControlKind::Button, {}},
                        {CLEAR, ControlKind::Button, {}},
                };
                AddControls(controls);

                Control<exui::Label>(STATUS).SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                Control<exui::EditBox>(SEARCH).OnTextChanged = [this](const std::wstring&) {
                    SetTimer(GetHwnd(), SEARCH_TIMER, SEARCH_DELAY_MS, nullptr);
                };
                SetChecked(WRAP, view->isWrapping());
                SetChecked(MERGE, view->isMergingRepeats());

                contextMenu.OnCommand = [this](int cmd) { handleMenuCommand(cmd); };

                applyLanguage();
                layout();
                startRefreshing();
                return true;
            }

        protected:
            void OnResized() override {
                LiveForm::OnResized();
                layout();
            }

            void OnLanguageChanged() override {
                flashUntil = 0;
                flash.clear();
                if (view != nullptr) view->resetFontMetrics();
                applyLanguage();
                layout();
                refresh();
                InvalidateBackground();
            }

            void refresh() override {
                syncTabs();
                view->update();
                const std::wstring title = GameLog::title().empty()
                        ? I18n::trw("ui.launch.log.title")
                        : I18n::trwf("log_window.title_format", GameLog::title());
                if (GetTitle() != title) SetTitle(title);

                SetChecked(WRAP, view->isWrapping());
                SetChecked(MERGE, view->isMergingRepeats());
                refreshStatusOnly();
            }

            LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp) override {
                if (msg == WM_TIMER && wp == SEARCH_TIMER) {
                    runSearch();
                    refresh();
                    return 0;
                }
                if (msg == WM_KEYDOWN) {
                    const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                    const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                    const bool inSearch = GetFocusedWidget() == FindControl(SEARCH);
                    if (wp == 'F' && ctrl) {
                        SetFocusedWidget(FindControl(SEARCH));
                        Control<exui::EditBox>(SEARCH).SelectAll();
                        return 0;
                    }
                    if (wp == VK_F3 || (wp == VK_RETURN && inSearch)) {
                        runSearch();
                        view->step(shift ? -1 : 1);
                        refresh();
                        return 0;
                    }
                    if (wp == VK_ESCAPE) {
                        if (inSearch) {
                            SetText(SEARCH, L"");
                            runSearch();
                            SetFocusedWidget(view);
                            refresh();
                            return 0;
                        }
                        if (view && view->hasSelection()) {
                            view->clearSelection();
                            view->Invalidate();
                            refreshStatusOnly();
                            return 0;
                        }
                    }
                }
                return LiveForm::HandleMessage(msg, wp, lp);
            }

            void OnAction(uint32_t id) override {
                switch (id) {
                    case CLOSE_TAB:
                        if (shownTabIds.size() > 1) GameLog::close(GameLog::shown());
                        break;
                    case WRAP: view->setWrapping(Checked(WRAP)); break;
                    case MERGE: view->setMergeRepeats(Checked(MERGE)); break;
                    case BOTTOM: view->follow(); break;
                    case PREVIOUS:
                    case NEXT:
                        runSearch();
                        view->step(id == NEXT ? 1 : -1);
                        break;
                    case PAUSE: GameLog::setPaused(!GameLog::paused()); break;
                    case COPY: copy(); break;
                    case EXPORT: exportLog(); break;
                    case CLEAR: GameLog::clear(); break;
                }
                refresh();
            }

        private:
            exui::TabBar* tabs = nullptr;
            LogView* view = nullptr;
            exui::Menu contextMenu;
            std::vector<int> shownTabIds;
            std::vector<std::wstring> shownTabLabels;
            std::wstring flash;
            ULONGLONG flashUntil = 0;

            void syncTabs() {
                const auto all = GameLog::tabs();
                const int activeId = GameLog::shown();
                std::vector<int> ids;
                std::vector<std::wstring> labels;
                ids.reserve(all.size());
                labels.reserve(all.size());
                int activeIdx = 0;
                for (size_t i = 0; i < all.size(); ++i) {
                    ids.push_back(all[i].id);
                    labels.push_back(all[i].title.empty() ? I18n::trw("ui.launch.log.title")
                                                          : Platform::widen(all[i].title));
                    if (all[i].id == activeId) activeIdx = static_cast<int>(i);
                }
                const bool showBar = ids.size() > 1;
                bool relayoutNeeded = (tabs->IsVisible() != showBar);
                if (ids != shownTabIds || labels != shownTabLabels) {
                    shownTabIds = std::move(ids);
                    shownTabLabels = std::move(labels);
                    std::vector<exui::TabBar::Tab> items;
                    items.reserve(shownTabLabels.size());
                    for (const auto& lbl : shownTabLabels) items.push_back({lbl});
                    tabs->SetTabs(std::move(items));
                    relayoutNeeded = true;
                }
                tabs->SetVisible(showBar);
                FindControl(CLOSE_TAB)->SetVisible(showBar);
                view->setDrawTopBorder(!showBar);
                if (showBar && tabs->GetActive() != activeIdx) {
                    tabs->SetActive(activeIdx, false);
                }
                if (relayoutNeeded) layout();
            }

            void layout() {
                if (!view || !FindControl(MERGE) || !FindControl(CLEAR)) return;
                const int w = GetWidth();
                const int h = GetHeight();
                const int pad = 16;
                const int top = 36;
                const int actionH = 30;
                const int actionY = h - pad - actionH;
                const int statusH = 24;
                const int statusY = actionY - 6 - statusH;
                const int contentW = std::max(240, w - pad * 2);
                const bool hasTabs = tabs && tabs->IsVisible();
                const int viewTop = hasTabs ? (top + TAB_H) : top;
                const int viewH = std::max(100, statusY - 6 - viewTop);

                if (hasTabs) {
                    const int closeW = 28;
                    tabs->SetBounds(pad, top, std::max(100, contentW - closeW), TAB_H);
                    FindControl(CLOSE_TAB)->SetBounds(pad + contentW - closeW, top, closeW, TAB_H);
                }
                if (view) {
                    view->SetBounds(pad, viewTop, contentW, viewH);
                }

                // Status strip: status text on left; Follow Bottom + Wrap + Merge on right.
                int sRight = w - pad;
                const int mergeW = fitBtnWidth(FindControl(MERGE), 84) + 6;
                sRight -= mergeW;
                FindControl(MERGE)->SetBounds(sRight, statusY, mergeW, statusH);
                sRight -= 8;

                const int wrapW = fitBtnWidth(FindControl(WRAP), 76) + 6;
                sRight -= wrapW;
                FindControl(WRAP)->SetBounds(sRight, statusY, wrapW, statusH);
                sRight -= 8;

                if (FindControl(BOTTOM)->IsVisible()) {
                    const int bottomW = fitBtnWidth(FindControl(BOTTOM), 74);
                    sRight -= bottomW;
                    FindControl(BOTTOM)->SetBounds(sRight, statusY, bottomW, statusH);
                    sRight -= 8;
                }
                FindControl(STATUS)->SetBounds(pad + 2, statusY, std::max(80, sRight - pad - 4), statusH);

                // Action strip: Search + Prev + Next on left; Pause + Copy + Export + Clear on right.
                int rightX = w - pad;
                const int clearW = fitBtnWidth(FindControl(CLEAR), 64);
                rightX -= clearW;
                FindControl(CLEAR)->SetBounds(rightX, actionY, clearW, actionH);
                rightX -= 6;

                const int exportW = fitBtnWidth(FindControl(EXPORT), 64);
                rightX -= exportW;
                FindControl(EXPORT)->SetBounds(rightX, actionY, exportW, actionH);
                rightX -= 6;

                const int copyW = fitBtnWidth(FindControl(COPY), 64);
                rightX -= copyW;
                FindControl(COPY)->SetBounds(rightX, actionY, copyW, actionH);
                rightX -= 6;

                const int pauseW = std::max(
                        fitBtnWidth(FindControl(PAUSE), 64),
                        std::max(static_cast<int>(std::ceil(exui::widget_detail::UnboundedTextWidth(
                                         exui::Label(0, 0, 0, 0, I18n::trw("ui.launch.log.pause"))))),
                                 static_cast<int>(std::ceil(exui::widget_detail::UnboundedTextWidth(
                                         exui::Label(0, 0, 0, 0, I18n::trw("ui.launch.log.resume")))))) +
                                20);
                rightX -= pauseW;
                FindControl(PAUSE)->SetBounds(rightX, actionY, pauseW, actionH);

                const int prevW = fitBtnWidth(FindControl(PREVIOUS), 64);
                const int nextW = fitBtnWidth(FindControl(NEXT), 64);
                const int searchRoom = std::max(100, rightX - 12 - pad - 6 - prevW - 6 - nextW);
                const int searchW = std::min(240, searchRoom);
                FindControl(SEARCH)->SetBounds(pad, actionY + 2, searchW, 26);
                FindControl(PREVIOUS)->SetBounds(pad + searchW + 6, actionY, prevW, actionH);
                FindControl(NEXT)->SetBounds(pad + searchW + 6 + prevW + 6, actionY, nextW, actionH);
            }

            void applyLanguage() {
                UpdateText(WRAP, I18n::trw("ui.launch.log.wrap"));
                UpdateText(MERGE, I18n::trw("ui.launch.log.merge_repeats"));
                UpdateText(BOTTOM, I18n::trw("ui.launch.log.scroll_bottom"));
                Control<exui::EditBox>(SEARCH).SetPlaceholder(I18n::trw("ui.launch.log.search_hint"));
                UpdateText(PREVIOUS, I18n::trw("ui.exui.log.previous"));
                UpdateText(NEXT, I18n::trw("ui.exui.log.next"));
                UpdateText(COPY, I18n::trw("common.copy"));
                UpdateText(EXPORT, I18n::trw("common.export"));
                UpdateText(CLEAR, I18n::trw("ui.launch.log.clear"));
                FindControl(SEARCH)->SetTooltipText(I18n::trw("ui.launch.log.search"));
                FindControl(PREVIOUS)->SetTooltipText(I18n::trw("ui.launch.log.previous_match"));
                FindControl(NEXT)->SetTooltipText(I18n::trw("ui.launch.log.next_match"));
                FindControl(CLOSE_TAB)->SetTooltipText(I18n::trw("common.close_action"));
            }

            void refreshStatusOnly() {
                const std::wstring sep = I18n::trw("ui.launch.log.status_separator");
                const uint64_t shownCount = view->visibleCount();
                const uint64_t total = view->totalCount();
                std::wstring status;
                if (shownCount != total) {
                    status = I18n::trwf(total == 1 ? I18n::key("ui.launch.log.status_lines_of_total_one")
                                                   : I18n::key("ui.launch.log.status_lines_of_total"),
                                        LogViewModel::withCommas(shownCount), LogViewModel::withCommas(total));
                } else {
                    status = I18n::trwf(total == 1 ? I18n::key("ui.launch.log.status_lines_one")
                                                   : I18n::key("ui.launch.log.status_lines"),
                                        LogViewModel::withCommas(total));
                }
                if (const uint64_t selChars = view->selectedCharCount(); selChars > 0) {
                    status += sep + I18n::trwf(selChars == 1 ? I18n::key("ui.launch.log.status_selected_chars_one")
                                                             : I18n::key("ui.launch.log.status_selected_chars"),
                                               LogViewModel::withCommas(selChars));
                } else if (const uint64_t selLines = view->selectedLineCount(); selLines > 0) {
                    status += sep + I18n::trwf(selLines == 1 ? I18n::key("ui.launch.log.status_selected_lines_one")
                                                             : I18n::key("ui.launch.log.status_selected_lines"),
                                               LogViewModel::withCommas(selLines));
                }
                if (const uint64_t dropped = GameLog::dropped(); dropped > 0) {
                    status += sep + I18n::trwf(dropped == 1 ? I18n::key("ui.launch.log.status_dropped_one")
                                                            : I18n::key("ui.launch.log.status_dropped"),
                                               LogViewModel::withCommas(dropped));
                }
                if (view->searching()) {
                    const size_t matches = view->matchCount();
                    if (matches == 0) {
                        status += sep + I18n::trw("ui.launch.log.no_matches");
                    } else if (view->currentMatch() < 0) {
                        status += sep + I18n::trwf(matches == 1 ? I18n::key("ui.exui.log.matches_found_one")
                                                                : I18n::key("ui.exui.log.matches_found"),
                                                   LogViewModel::withCommas(matches));
                    } else {
                        status += sep + I18n::trwf(
                                                "ui.exui.log.match_of",
                                                LogViewModel::withCommas(static_cast<uint64_t>(view->currentMatch()) + 1),
                                                LogViewModel::withCommas(matches));
                    }
                }
                if (GameLog::paused()) {
                    const uint64_t held = GameLog::held();
                    status += sep + I18n::trwf(held == 1 ? I18n::key("ui.launch.log.status_paused_one")
                                                         : I18n::key("ui.launch.log.status_paused"),
                                               LogViewModel::withCommas(held));
                }
                if (GetTickCount64() < flashUntil) {
                    status = flash;
                }
                UpdateText(STATUS, status);

                const bool showBottom = !view->isFollowing() && shownCount > 0;
                if (FindControl(BOTTOM)->IsVisible() != showBottom) {
                    FindControl(BOTTOM)->SetVisible(showBottom);
                    layout();
                }
                UpdateText(PAUSE, I18n::trw(GameLog::paused() ? I18n::key("ui.launch.log.resume")
                                                              : I18n::key("ui.launch.log.pause")));
                FindControl(COPY)->SetTooltipText(
                        I18n::trw(view->hasSelection() ? I18n::key("ui.launch.log.copy_selection")
                                                       : I18n::key("ui.launch.log.copy_all")));
                FindControl(COPY)->SetEnabled(shownCount > 0);
                FindControl(EXPORT)->SetEnabled(total > 0);
                FindControl(PREVIOUS)->SetEnabled(view->matchCount() > 0);
                FindControl(NEXT)->SetEnabled(view->matchCount() > 0);
            }

            void showContextMenu(POINT screenPt) {
                const bool hasLogs = view->visibleCount() > 0;
                std::vector<exui::MenuItem> items;
                items.push_back({CMD_COPY,
                                 I18n::trw(view->hasSelection() ? I18n::key("common.copy")
                                                                : I18n::key("ui.launch.log.copy_all")),
                                 hasLogs});
                items.push_back({CMD_SELECT_ALL, I18n::trw("ui.panel.edit.select_all"), hasLogs});
                items.push_back({.separator = true});
                items.push_back({CMD_WRAP, I18n::trw("ui.launch.log.wrap"), true, view->isWrapping()});
                items.push_back({CMD_MERGE, I18n::trw("ui.launch.log.merge_repeats"), true, view->isMergingRepeats()});
                items.push_back({.separator = true});
                items.push_back({CMD_BOTTOM, I18n::trw("ui.launch.log.scroll_bottom"), hasLogs && !view->isFollowing()});
                items.push_back({CMD_CLEAR, I18n::trw("ui.launch.log.clear"), view->totalCount() > 0});
                contextMenu.SetItems(std::move(items));
                contextMenu.Show(GetHwnd(), screenPt);
            }

            void handleMenuCommand(int cmd) {
                switch (cmd) {
                    case CMD_COPY: copy(); break;
                    case CMD_SELECT_ALL: view->selectAll(); break;
                    case CMD_WRAP: view->setWrapping(!view->isWrapping()); break;
                    case CMD_MERGE: view->setMergeRepeats(!view->isMergingRepeats()); break;
                    case CMD_BOTTOM: view->follow(); break;
                    case CMD_CLEAR: GameLog::clear(); break;
                }
                refresh();
            }

            void say(const std::wstring& text) {
                flash = text;
                flashUntil = GetTickCount64() + FLASH_MS;
                refreshStatusOnly();
            }

            void runSearch() {
                KillTimer(GetHwnd(), SEARCH_TIMER);
                view->setQuery(Platform::narrow(Text(SEARCH)));
            }

            void copy() {
                uint64_t lines = 0, chars = 0;
                const std::wstring text = view->selectedOrAllText(lines, chars);
                if (!text.empty() && writeClipboard(GetHwnd(), text)) {
                    if (chars > 0) {
                        say(I18n::trw("ui.launch.log.copied"));
                    } else {
                        say(I18n::trwf(lines == 1 ? I18n::key("ui.exui.log.copied_lines_one")
                                                  : I18n::key("ui.exui.log.copied_lines"),
                                       LogViewModel::withCommas(lines)));
                    }
                }
            }

            void exportLog() {
                const std::wstring title = I18n::trw("ui.launch.log.export_dialog_title");
                std::optional<std::filesystem::path> target = Platform::pickSaveFile(
                        Platform::userDirectory() / Platform::widen(GameLog::suggestedFilename()), title.c_str(),
                        GetHwnd());
                if (!target) return;
                const std::string where = Platform::display(*target);
                if (GameLog::exportTo(*target)) {
                    say(I18n::trwf("ui.launch.log.exported_to", where));
                } else {
                    message(GetHwnd(), I18n::trwf("common.write_file_failed", where), I18n::trw("ui.launch.log.title"));
                }
            }
        };

        std::unique_ptr<LogWindow> current;
    }

    void showLog() {
        if (current != nullptr && current->GetHwnd() != nullptr && !current->IsClosing()) {
            HWND hwnd = current->GetHwnd();
            if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
            SetForegroundWindow(hwnd);
            return;
        }
        closeLog();
        current = std::make_unique<LogWindow>();
        if (!current->create()) {
            current.reset();
            return;
        }
        RECT main{};
        if (Platform::window != nullptr && GetWindowRect((HWND) Platform::window, &main)) {
            SetWindowPos(current->GetHwnd(), nullptr, main.left + 40, main.top + 40, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        current->ShowWindowWithAnimation();
    }

    void closeLog() {
        if (current != nullptr && current->GetHwnd() != nullptr) {
            current->CloseWindow(false);
        }
        current.reset();
    }
}
