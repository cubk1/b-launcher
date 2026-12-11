#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/LogWindow.h"
#include "app/launch/GameLog.h"
#include "app/launch/LogViewModel.h"
#include "app/system/Platform.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ScrollBar.h"
#include "ui/exui/windows/Dialogs.h"

#include <core/base/i18n.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace ForgottenMelody {

    namespace {
        using exui::ControlKind;

        constexpr int ROW_H = 18;
        // The lines' room inside the frame, their indent and the scroll bar's width.
        constexpr int INSET = 2, INDENT = 6, BAR_W = 10;
        // LiveForm's refresh timer is 1.
        constexpr UINT_PTR SEARCH_TIMER = 2;
        // The search waits for a pause in the typing.
        constexpr UINT SEARCH_DELAY_MS = 200;
        constexpr ULONGLONG FLASH_MS = 2500;

        // The default interface's colors, darkened for the light backing.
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

        bool writeClipboard(HWND owner, const std::wstring& text) {
            HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, (text.size() + 1) * sizeof(wchar_t));
            if (memory == nullptr) {
                return false;
            }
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
            if (!done) {
                GlobalFree(memory);
            }
            return done;
        }

        // GameLog's lines, each in the color of its level, as the default interface shows them: a click selects a
        // line, Shift or a drag a range, Shift and the wheel move sideways, and the list follows new lines while it
        // is scrolled to the bottom. Lines are known by their number in the log.
        class LogView : public exui::Widget {
        public:
            std::function<void()> OnCopy;

            LogView(int x, int y, int width, int height) {
                SetBounds(x, y, width, height);
                SetTabStop(true);
                bar = &Add<exui::ScrollBar>();
                bar->SetVisible(false);
                bar->SetLineStep(ROW_H);
                bar->OnScroll = [this](int position) {
                    scroll = position;
                    following = scroll >= maxScroll();
                    Invalidate();
                };
            }

            void resetFontMetrics() {
                cell = 0;
                Invalidate();
            }

            // Takes in the lines that arrived and lets go of those the log dropped.
            void update() {
                bool changed = false;
                if (GameLog::generation() != seenGeneration) {
                    seenGeneration = GameLog::generation();
                    search.resetMatches();
                    selection = false;
                    scroll = 0;
                    aside = 0;
                    following = true;
                    scanned = shownFirst = GameLog::first();
                    changed = true;
                }
                uint64_t first = GameLog::first();
                if (first > shownFirst) {
                    if (!following) {
                        scroll = (int) std::max<long long>(0, scroll - (long long) (first - shownFirst) * ROW_H);
                    }
                    shownFirst = first;
                    search.discardBefore(first);
                    changed = true;
                }
                scanned = std::max(scanned, first);
                if (scanned < GameLog::end()) {
                    for (uint64_t number = scanned; number < GameLog::end(); number++) {
                        search.scan(number, GameLog::line(number).text);
                    }
                    scanned = GameLog::end();
                    changed = true;
                }
                if (changed) {
                    layout();
                    Invalidate();
                }
            }

            uint64_t count() const {
                return GameLog::end() - GameLog::first();
            }

            bool isFollowing() const {
                return following;
            }

            void follow() {
                following = true;
                layout();
                Invalidate();
            }

            // How many lines are selected, of those still in the log.
            uint64_t selected() const {
                uint64_t from, to;
                return range(from, to) && selection ? to - from + 1 : 0;
            }

            bool searching() const {
                return !search.query().empty();
            }

            size_t matchCount() const {
                return search.count();
            }

            int currentMatch() const {
                return search.index();
            }

            void setQuery(const std::string& text) {
                if (!search.setQuery(text)) {
                    return;
                }
                scanned = GameLog::end();
                if (!search.query().empty()) {
                    for (uint64_t number = GameLog::first(); number < scanned; number++) {
                        search.scan(number, GameLog::line(number).text);
                    }
                    step(1);
                }
                Invalidate();
            }

            // To the next or the previous match; the first step goes from the top of the view.
            void step(int direction) {
                uint64_t top = GameLog::first() + (uint64_t) (scroll / ROW_H);
                if (auto number = search.step(direction, top)) {
                    reveal(*number);
                }
            }

            // The selected lines, or all of them, one per line of text.
            std::wstring text(uint64_t& lines) const {
                uint64_t from, to;
                lines = 0;
                if (count() == 0) {
                    return {};
                }
                if (!selection || !range(from, to)) {
                    from = GameLog::first();
                    to = GameLog::end() - 1;
                }
                std::string text;
                for (uint64_t number = from; number <= to; number++) {
                    text += GameLog::line(number).text;
                    text += "\r\n";
                }
                lines = to - from + 1;
                return Platform::widen(text);
            }

            void OnPaint(Gdiplus::Graphics& g) override {
                using namespace Gdiplus;
                layout();
                SolidBrush backing(Color(0xD2FFFFFF));
                g.FillRectangle(&backing, 0, 0, GetWidth(), GetHeight());
                Pen border(Color(0x50000000));
                g.DrawRectangle(&border, 0, 0, GetWidth() - 1, GetHeight() - 1);

                const Rect view(INSET, INSET, viewWidth(), viewHeight());
                auto font = exui::widget_detail::MakeFont(*this, m_fontStyle);
                StringFormat format(StringFormat::GenericTypographic());
                format.SetFormatFlags(StringFormatFlagsNoWrap | StringFormatFlagsMeasureTrailingSpaces);
                format.SetLineAlignment(StringAlignmentCenter);
                g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
                if (cell <= 0) {
                    RectF box;
                    g.MeasureString(L"0000000000", 10, font.get(), PointF(0, 0), &format, &box);
                    cell = std::max(1.0f, box.Width / 10);
                }
                const auto saved = g.Save();
                g.SetClip(view, CombineModeIntersect);
                if (count() == 0) {
                    StringFormat centered;
                    centered.SetAlignment(StringAlignmentCenter);
                    centered.SetLineAlignment(StringAlignmentCenter);
                    SolidBrush muted(Color(0x96000000));
                    const std::wstring emptyText = I18n::trw(GameLog::any() ? I18n::key("ui.launch.log.empty")
                                                                            : I18n::key("ui.launch.log.empty_idle"));
                    g.DrawString(emptyText.c_str(), -1, font.get(),
                                 RectF((REAL) view.X, (REAL) view.Y, (REAL) view.Width, (REAL) view.Height), &centered,
                                 &muted);
                    g.Restore(saved);
                    return;
                }
                const int columns = (int) ((view.Width - INDENT) / cell) + 2;
                const float textX = (float) (view.X + INDENT);
                uint64_t low = 0, high = 0;
                bool selecting = selection && range(low, high);
                uint64_t matched = search.current().value_or(~0ull);
                uint64_t row = (uint64_t) (scroll / ROW_H);
                for (int y = view.Y - scroll % ROW_H; row < count() && y < view.GetBottom(); row++, y += ROW_H) {
                    uint64_t number = GameLog::first() + row;
                    const GameLog::Line& entry = GameLog::line(number);
                    if (selecting && number >= low && number <= high) {
                        SolidBrush fill(Color(0x300060C0));
                        g.FillRectangle(&fill, view.X, y, view.Width, ROW_H);
                        SolidBrush edge(Color(0xB40060C0));
                        g.FillRectangle(&edge, view.X, y, 3, ROW_H);
                    }
                    int skipped = 0;
                    std::string_view shown = LogViewModel::columnsOf(entry.text, aside, columns, skipped);
                    if (!search.query().empty() && search.contains(entry.text)) {
                        SolidBrush tint(Color(number == matched ? 0xA0FFB400 : 0x50FFB400));
                        std::string lower = LogViewModel::Search::lowered(entry.text);
                        for (size_t at = lower.find(search.query()); at != std::string::npos;
                             at = lower.find(search.query(), at + search.query().size())) {
                            int from = LogViewModel::columnsBefore(entry.text, at) - skipped;
                            int to = LogViewModel::columnsBefore(entry.text, at + search.query().size()) - skipped;
                            if (to <= 0 || from >= columns) {
                                continue;
                            }
                            float x0 = textX + std::max(0, from) * cell;
                            float x1 = textX + std::min(columns, to) * cell;
                            g.FillRectangle(&tint, x0 - 1, (REAL) y + 1, x1 - x0 + 2, (REAL) ROW_H - 2);
                        }
                    }
                    if (!shown.empty()) {
                        std::wstring wide = Platform::widen(std::string(shown));
                        SolidBrush ink(Color(levelColor(entry.level)));
                        g.DrawString(wide.c_str(), (INT) wide.size(), font.get(),
                                     RectF(textX, (REAL) y, (REAL) view.GetRight() - textX, (REAL) ROW_H), &format,
                                     &ink);
                    }
                }
                g.Restore(saved);
            }

            bool OnMouseDown(int, int y, UINT button) override {
                if (button != VK_LBUTTON || count() == 0) {
                    return true;
                }
                uint64_t number = numberAt(y);
                if ((GetKeyState(VK_SHIFT) & 0x8000) != 0 && selection) {
                    caret = number;
                } else {
                    anchor = caret = number;
                }
                selection = true;
                dragging = true;
                dragY = y;
                // Dragging past the top or the bottom scrolls.
                StartTimer(40);
                Invalidate();
                return true;
            }

            bool OnMouseMove(int, int y, UINT) override {
                if (dragging && count() > 0) {
                    dragY = y;
                    caret = numberAt(std::clamp(y, INSET, INSET + viewHeight() - 1));
                    Invalidate();
                }
                return true;
            }

            bool OnMouseUp(int, int, UINT button) override {
                if (button == VK_LBUTTON) {
                    dragging = false;
                    StopTimer();
                }
                return true;
            }

            void OnMouseCancel() override {
                dragging = false;
                StopTimer();
                Widget::OnMouseCancel();
            }

            void OnTimer() override {
                if (!dragging || count() == 0) {
                    StopTimer();
                    return;
                }
                if (dragY < INSET) {
                    scroll -= ROW_H;
                    following = false;
                } else if (dragY >= INSET + viewHeight()) {
                    scroll += ROW_H;
                } else {
                    return;
                }
                layout();
                caret = numberAt(std::clamp(dragY, INSET, INSET + viewHeight() - 1));
                Invalidate();
            }

            bool OnMouseWheel(int delta, int, int) override {
                if ((GetKeyState(VK_SHIFT) & 0x8000) != 0) {
                    aside = std::max(0, aside - delta * 8 / WHEEL_DELTA);
                } else {
                    scroll -= delta * 3 * ROW_H / WHEEL_DELTA;
                    following = delta < 0 && scroll >= maxScroll();
                    layout();
                }
                Invalidate();
                return true;
            }

            bool OnKeyDown(UINT vk, UINT) override {
                bool control = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                int page = std::max(ROW_H, viewHeight() - ROW_H);
                switch (vk) {
                    case 'A':
                        if (!control || count() == 0) {
                            return false;
                        }
                        anchor = GameLog::first();
                        caret = GameLog::end() - 1;
                        selection = true;
                        break;
                    case 'C':
                        if (!control) {
                            return false;
                        }
                        if (OnCopy) {
                            OnCopy();
                        }
                        return true;
                    case VK_ESCAPE:
                        if (!selection) {
                            return false;
                        }
                        selection = false;
                        break;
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
                    case VK_HOME:
                        scroll = 0;
                        following = false;
                        break;
                    case VK_END: following = true; break;
                    default: return false;
                }
                layout();
                Invalidate();
                return true;
            }

        private:
            exui::ScrollBar* bar = nullptr;
            uint64_t seenGeneration = ~0ull;
            // The first line still in the log, and the end of the lines searched.
            uint64_t shownFirst = 0, scanned = 0;
            LogViewModel::Search search;
            bool selection = false, dragging = false;
            uint64_t anchor = 0, caret = 0;
            int dragY = 0;
            int scroll = 0;
            // Columns scrolled sideways.
            int aside = 0;
            bool following = true;
            // The width of a column in the font.
            float cell = 0;

            int viewWidth() const {
                return std::max(0, GetWidth() - 2 * INSET - (bar->IsVisible() ? BAR_W : 0));
            }

            int viewHeight() const {
                return std::max(ROW_H, GetHeight() - 2 * INSET);
            }

            int maxScroll() const {
                return (int) std::max<long long>(0, (long long) count() * ROW_H - viewHeight());
            }

            void layout() {
                int most = maxScroll();
                if (following) {
                    scroll = most;
                }
                scroll = std::clamp(scroll, 0, most);
                bar->SetVisible(most > 0);
                bar->SetBounds(GetWidth() - INSET - BAR_W, INSET, BAR_W, viewHeight());
                bar->SetRange(0, most, viewHeight());
                bar->SetPosition(scroll);
            }

            // The selection as it is in the log now, from its first line to its last.
            bool range(uint64_t& from, uint64_t& to) const {
                if (count() == 0) {
                    return false;
                }
                from = std::max(std::min(anchor, caret), GameLog::first());
                to = std::min(std::max(anchor, caret), GameLog::end() - 1);
                return from <= to;
            }

            uint64_t numberAt(int y) const {
                long long row = ((long long) y - INSET + scroll) / ROW_H;
                return GameLog::first() + (uint64_t) std::clamp<long long>(row, 0, (long long) count() - 1);
            }

            void reveal(uint64_t number) {
                int y = (int) (number - GameLog::first()) * ROW_H;
                if (y < scroll || y + ROW_H > scroll + viewHeight()) {
                    scroll = std::max(0, y - viewHeight() * 2 / 5);
                }
                following = false;
                layout();
                Invalidate();
            }
        };

        // The default interface's log window in the size and look of the instance manager: the lines above, the
        // search and what to do with them below.
        class LogWindow : public LiveForm {
        public:
            enum : uint32_t {
                VIEW = 1,
                STATUS,
                BOTTOM,
                SEARCH_LABEL,
                SEARCH,
                PREVIOUS,
                NEXT,
                PAUSE,
                COPY,
                EXPORT,
                CLEAR
            };

            bool create() {
                const exui::ControlSpec controls[] = {
                        {STATUS, ControlKind::Label, {20, 370, 600, 26}},
                        {.id = BOTTOM,
                         .kind = ControlKind::Button,
                         .bounds = {626, 369, 76, 28},
                         .visible = false},
                        {SEARCH_LABEL, ControlKind::Label, {18, 406, 32, 26}},
                        {SEARCH, ControlKind::Edit, {52, 406, 146, 26}},
                        {PREVIOUS, ControlKind::Button, {204, 402, 70, 35}},
                        {NEXT, ControlKind::Button, {280, 402, 70, 35}},
                        {PAUSE, ControlKind::Button, {380, 402, 76, 35}},
                        {COPY, ControlKind::Button, {462, 402, 76, 35}},
                        {EXPORT, ControlKind::Button, {544, 402, 76, 35}},
                        {CLEAR, ControlKind::Button, {626, 402, 76, 35}},
                };
                if (!createDialog(*this, nullptr, I18n::trw("ui.launch.log.title"), 720, 450,
                                  exui::CaptionButtonMask::Minimize | exui::CaptionButtonMask::Close)) {
                    return false;
                }
                SetIndependent(true);
                auto lines = std::make_shared<LogView>(18, 35, 684, 330);
                view = lines.get();
                view->OnCopy = [this] { copy(); };
                AddControl(VIEW, lines);
                AddControls(controls);
                Control<exui::Label>(STATUS).SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                Control<exui::EditBox>(SEARCH).OnTextChanged = [this](const std::wstring&) {
                    SetTimer(GetHwnd(), SEARCH_TIMER, SEARCH_DELAY_MS, nullptr);
                };
                applyLanguage();
                startRefreshing();
                return true;
            }

        protected:
            void OnLanguageChanged() override {
                flashUntil = 0;
                flash.clear();
                if (view != nullptr) {
                    view->resetFontMetrics();
                }
                applyLanguage();
                refresh();
                InvalidateBackground();
            }

            void refresh() override {
                view->update();
                std::wstring title = GameLog::title().empty() ? I18n::trw("ui.launch.log.title")
                                                              : I18n::trwf("log_window.title_format", GameLog::title());
                if (GetTitle() != title) {
                    SetTitle(title);
                }

                const std::wstring sep = I18n::trw("ui.launch.log.status_separator");
                uint64_t count = view->count();
                std::wstring status = I18n::trwf(count == 1 ? I18n::key("ui.launch.log.status_lines_one")
                                                            : I18n::key("ui.launch.log.status_lines"),
                                                 LogViewModel::withCommas(count));
                if (uint64_t selected = view->selected(); selected > 0) {
                    status += sep + I18n::trwf(selected == 1 ? I18n::key("ui.launch.log.status_selected_lines_one")
                                                             : I18n::key("ui.launch.log.status_selected_lines"),
                                               LogViewModel::withCommas(selected));
                }
                if (uint64_t dropped = GameLog::dropped(); dropped > 0) {
                    status += sep + I18n::trwf(dropped == 1 ? I18n::key("ui.launch.log.status_dropped_one")
                                                            : I18n::key("ui.launch.log.status_dropped"),
                                               LogViewModel::withCommas(dropped));
                }
                if (view->searching()) {
                    size_t matches = view->matchCount();
                    if (matches == 0) {
                        status += sep + I18n::trw("ui.launch.log.no_matches");
                    } else if (view->currentMatch() < 0) {
                        status += sep + I18n::trwf(matches == 1 ? I18n::key("ui.exui.log.matches_found_one")
                                                                : I18n::key("ui.exui.log.matches_found"),
                                                   LogViewModel::withCommas(matches));
                    } else {
                        status += sep + I18n::trwf("ui.exui.log.match_of",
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
                FindControl(BOTTOM)->SetVisible(!view->isFollowing() && count > 0);
                UpdateText(PAUSE, I18n::trw(GameLog::paused() ? I18n::key("ui.launch.log.resume")
                                                              : I18n::key("ui.launch.log.pause")));
                FindControl(COPY)->SetTooltipText(I18n::trw(view->selected() > 0
                                                                    ? I18n::key("ui.launch.log.copy_selection")
                                                                    : I18n::key("ui.launch.log.copy_all")));
                FindControl(COPY)->SetEnabled(count > 0);
                FindControl(EXPORT)->SetEnabled(count > 0);
                FindControl(PREVIOUS)->SetEnabled(view->matchCount() > 0);
                FindControl(NEXT)->SetEnabled(view->matchCount() > 0);
            }

            LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp) override {
                if (msg == WM_TIMER && wp == SEARCH_TIMER) {
                    search();
                    refresh();
                    return 0;
                }
                if (msg == WM_KEYDOWN) {
                    bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                    bool inSearch = GetFocusedWidget() == FindControl(SEARCH);
                    if (wp == 'F' && (GetKeyState(VK_CONTROL) & 0x8000) != 0) {
                        SetFocusedWidget(FindControl(SEARCH));
                        Control<exui::EditBox>(SEARCH).SelectAll();
                        return 0;
                    }
                    if (wp == VK_F3 || (wp == VK_RETURN && inSearch)) {
                        search();
                        view->step(shift ? -1 : 1);
                        refresh();
                        return 0;
                    }
                    if (wp == VK_ESCAPE && inSearch) {
                        SetText(SEARCH, L"");
                        search();
                        refresh();
                        return 0;
                    }
                }
                return LiveForm::HandleMessage(msg, wp, lp);
            }

            void OnAction(uint32_t id) override {
                switch (id) {
                    case BOTTOM: view->follow(); break;
                    case PREVIOUS:
                    case NEXT:
                        search();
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
            LogView* view = nullptr;
            // What was just done, shown instead of the counts for a moment.
            std::wstring flash;
            ULONGLONG flashUntil = 0;

            void applyLanguage() {
                UpdateText(BOTTOM, I18n::trw("ui.launch.log.scroll_bottom"));
                UpdateText(SEARCH_LABEL, I18n::trw("ui.panel.popup.search"));
                UpdateText(PREVIOUS, I18n::trw("ui.exui.log.previous"));
                UpdateText(NEXT, I18n::trw("ui.exui.log.next"));
                UpdateText(COPY, I18n::trw("common.copy"));
                UpdateText(EXPORT, I18n::trw("ui.launch.log.export"));
                UpdateText(CLEAR, I18n::trw("ui.launch.log.clear"));
                FindControl(SEARCH)->SetTooltipText(I18n::trw("ui.launch.log.search"));
                FindControl(PREVIOUS)->SetTooltipText(I18n::trw("ui.launch.log.previous_match"));
                FindControl(NEXT)->SetTooltipText(I18n::trw("ui.launch.log.next_match"));

                const int bottomW = std::clamp(
                        static_cast<int>(std::ceil(exui::widget_detail::UnboundedTextWidth(*FindControl(BOTTOM)))) + 20,
                        76, 180);
                const int bottomX = 702 - bottomW;
                FindControl(BOTTOM)->SetBounds(bottomX, 369, bottomW, 28);
                FindControl(STATUS)->SetBounds(20, 370, bottomX - 26, 26);

                const int searchLabelW = std::clamp(
                        static_cast<int>(std::ceil(exui::widget_detail::UnboundedTextWidth(*FindControl(SEARCH_LABEL)))) + 4,
                        32, 80);
                const int searchX = 18 + searchLabelW + 2;
                FindControl(SEARCH_LABEL)->SetBounds(18, 406, searchLabelW, 26);
                FindControl(SEARCH)->SetBounds(searchX, 406, 198 - searchX, 26);
            }

            void say(const std::wstring& text) {
                flash = text;
                flashUntil = GetTickCount64() + FLASH_MS;
                refresh();
            }

            // Applies what is typed at once, without waiting for the pause.
            void search() {
                KillTimer(GetHwnd(), SEARCH_TIMER);
                view->setQuery(Platform::narrow(Text(SEARCH)));
            }

            void copy() {
                uint64_t lines = 0;
                std::wstring text = view->text(lines);
                if (lines > 0 && writeClipboard(GetHwnd(), text)) {
                    say(I18n::trwf(lines == 1 ? I18n::key("ui.exui.log.copied_lines_one")
                                              : I18n::key("ui.exui.log.copied_lines"),
                                   LogViewModel::withCommas(lines)));
                }
            }

            void exportLog() {
                std::wstring title = I18n::trw("ui.launch.log.export_dialog_title");
                std::optional<std::filesystem::path> target = Platform::pickSaveFile(
                        Platform::userDirectory() / Platform::widen(GameLog::suggestedFilename()),
                        title.c_str(), GetHwnd());
                if (!target) {
                    return;
                }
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
            if (IsIconic(hwnd)) {
                ShowWindow(hwnd, SW_RESTORE);
            }
            SetForegroundWindow(hwnd);
            return;
        }
        // One still closing goes at once, so that its object can go with it.
        closeLog();
        current = std::make_unique<LogWindow>();
        if (!current->create()) {
            current.reset();
            return;
        }
        // A step down and right from the main window, which it would cover otherwise.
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
