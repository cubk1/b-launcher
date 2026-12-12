#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/NoticeOverlay.h"
#include "app/system/Platform.h"
#include "ui/exui/Graphics.h"
#include "ui/exui/Resources.h"
#include "ui/exui/Window.h"
#include "ui/exui/windows/Dialogs.h"

#include <windowsx.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace ForgottenMelody {
    namespace {
        using Clock = std::chrono::steady_clock;

        constexpr UINT_PTR ANIM_TIMER = 1;
        constexpr UINT ANIM_MS = 16;

        constexpr int MAX_VISIBLE = 3;
        constexpr int SHADOW_PAD = 6;
        constexpr int CARD_GAP = 6;
        constexpr int MIN_CARD_W = 168;
        constexpr int MAX_CARD_W = 460;
        constexpr int CARD_PAD_Y = 8;
        constexpr int ACCENT_W = 3;
        constexpr int ICON_AREA_W = 24;
        constexpr int BTN_SIZE = 20;
        constexpr int BTN_GAP = 2;
        constexpr int RIGHT_PAD = 6;
        constexpr int MAX_TEXT_LINES = 3;

        constexpr long long ENTER_MS = 180;
        constexpr long long EXIT_MS = 200;
        constexpr long long DEFAULT_MS = 3000;
        constexpr long long FAILED_MIN_MS = 6500;
        constexpr long long COPIED_FEEDBACK_MS = 1500;

        long long nowMs() {
            return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
        }

        float easeOutCubic(float t) {
            t = std::clamp(t, 0.f, 1.f);
            const float inv = 1.f - t;
            return 1.f - inv * inv * inv;
        }

        Gdiplus::ARGB scaleAlpha(Gdiplus::ARGB argb, float opacity) {
            const float a = static_cast<float>((argb >> 24) & 0xFFu) * std::clamp(opacity, 0.f, 1.f);
            return (static_cast<Gdiplus::ARGB>(std::lround(a)) << 24) | (argb & 0x00FFFFFFu);
        }

        Gdiplus::ARGB accentFor(Notices::Kind kind) {
            switch (kind) {
                case Notices::Kind::Done: return 0xFF2B8A3E;
                case Notices::Kind::Failed: return 0xFFC92A2A;
                default: return 0xFF2878C8;
            }
        }

        std::wstring normalizeSingleLineBreaks(std::wstring text) {
            std::wstring out;
            out.reserve(text.size());
            bool prevSpace = false;
            for (wchar_t ch : text) {
                if (ch == L'\r') continue;
                if (ch == L'\n' || ch == L'\t') ch = L' ';
                if (ch == L' ') {
                    if (!prevSpace && !out.empty()) out.push_back(L' ');
                    prevSpace = true;
                } else {
                    out.push_back(ch);
                    prevSpace = false;
                }
            }
            while (!out.empty() && out.back() == L' ') out.pop_back();
            return out;
        }

        bool containsPoint(const Gdiplus::RectF& rect, float x, float y) {
            return x >= rect.X && x < rect.X + rect.Width && y >= rect.Y && y < rect.Y + rect.Height;
        }
    } // namespace

    class NoticeOverlay::SurfaceWindow : public exui::Window {
    public:
        enum class HitPart { None, Body, Copy, Close };

        struct Item {
            std::string id;
            Notices::Kind kind = Notices::Kind::Info;
            std::wstring rawText;
            std::wstring displayText;
            bool running = false;
            bool dismissing = false;

            long long bornAt = 0;
            long long durationMs = DEFAULT_MS;
            long long elapsedActiveMs = 0;
            long long dismissAt = 0;
            long long copiedAt = 0;

            int cardWidth = MIN_CARD_W;
            int cardHeight = 32;
            int textHeight = 16;
            float currentY = -1.f;
            bool measured = false;

            // Latest rendered geometry in logical surface coordinates.
            Gdiplus::RectF cardRect{};
            Gdiplus::RectF copyRect{};
            Gdiplus::RectF closeRect{};
            float opacity = 0.f;
        };

        SurfaceWindow() {
            SetIndependent(true);
        }

        ~SurfaceWindow() override {
            shutdown();
        }

        void attach(HWND main) {
            mainHwnd = main;
        }

        void shutdown() {
            if (GetHwnd()) {
                KillTimer(GetHwnd(), ANIM_TIMER);
                CloseWindow(false);
            }
            timerActive = false;
            items.clear();
            mainHwnd = nullptr;
        }

        void add(Notices::Kind kind, const std::wstring& text, long long durationMs) {
            const std::wstring display = normalizeSingleLineBreaks(text);
            if (display.empty()) return;
            const long long now = nowMs();
            Item item;
            item.id = "toast-" + std::to_string(++serial);
            item.kind = kind;
            item.rawText = text;
            item.displayText = display;
            item.running = false;
            item.bornAt = now;
            item.durationMs = effectiveDuration(kind, durationMs);
            items.push_back(std::move(item));
            dirty = true;
            enforceCap(now);
            ensureTimer();
            tick();
        }

        std::string live(Notices::Kind kind, const std::wstring& text) {
            const std::wstring display = normalizeSingleLineBreaks(text);
            const long long now = nowMs();
            Item item;
            item.id = "live-" + std::to_string(++serial);
            item.kind = kind;
            item.rawText = text;
            item.displayText = display.empty() ? text : display;
            item.running = true;
            item.bornAt = now;
            item.durationMs = 0;
            const std::string id = item.id;
            items.push_back(std::move(item));
            dirty = true;
            enforceCap(now);
            ensureTimer();
            tick();
            return id;
        }

        void finish(const std::string& id, Notices::Kind kind, const std::wstring& text, long long durationMs) {
            const long long now = nowMs();
            const std::wstring display = normalizeSingleLineBreaks(text);
            auto it = std::find_if(items.begin(), items.end(), [&](const Item& entry) { return entry.id == id; });
            if (it == items.end()) {
                if (!display.empty()) add(kind, text, durationMs);
                return;
            }
            if (display.empty()) {
                it->running = false;
                if (!it->dismissing) {
                    it->dismissing = true;
                    it->dismissAt = now;
                }
            } else {
                it->kind = kind;
                it->rawText = text;
                it->displayText = display;
                it->running = false;
                it->dismissing = false;
                it->elapsedActiveMs = 0;
                it->durationMs = effectiveDuration(kind, durationMs);
                it->measured = false;
            }
            dirty = true;
            enforceCap(now);
            ensureTimer();
            tick();
        }

        void onLanguageChanged() {
            for (Item& item : items) {
                item.measured = false;
            }
            if (!items.empty()) {
                tick();
            }
        }

        void tick() {
            const long long now = nowMs();
            const long long dt = lastTickAt == 0 ? 16 : std::clamp(now - lastTickAt, 0LL, 100LL);
            lastTickAt = now;

            // Advance lifetimes & remove finished cards.
            const bool pauseCountdown = pointerInside;
            for (auto it = items.begin(); it != items.end();) {
                Item& item = *it;
                if (!item.running && !item.dismissing) {
                    if (!pauseCountdown && (now - item.bornAt) >= ENTER_MS) {
                        item.elapsedActiveMs += dt;
                        if (item.elapsedActiveMs >= item.durationMs) {
                            item.dismissing = true;
                            item.dismissAt = now;
                        }
                    }
                }
                if (item.dismissing && (now - item.dismissAt) >= EXIT_MS) {
                    if (hoveredId == item.id) {
                        hoveredId.clear();
                        hoveredPart = HitPart::None;
                    }
                    if (pressedId == item.id) {
                        pressedId.clear();
                        pressedPart = HitPart::None;
                    }
                    it = items.erase(it);
                } else {
                    ++it;
                }
            }

            if (items.empty()) {
                hideSurface();
                stopTimer();
                return;
            }

            HWND anchor = findAnchor();
            if (!anchor) {
                hideSurface();
                return;
            }

            RECT anchorRect{};
            if (!GetWindowRect(anchor, &anchorRect)) {
                hideSurface();
                return;
            }
            const auto* anchorWindow = exui::Window::FromHandle(anchor);
            const float scale = anchorWindow ? anchorWindow->GetScale() : 1.f;
            const int anchorLogicalW = std::max(240, int(std::lround((anchorRect.right - anchorRect.left) / scale)));
            const int maxCardW = std::clamp(anchorLogicalW - 36, MIN_CARD_W, MAX_CARD_W);

            if (maxCardW != lastMaxCardW || std::abs(scale - lastScale) > 0.001f) {
                lastMaxCardW = maxCardW;
                lastScale = scale;
                for (Item& item : items) {
                    item.measured = false;
                }
            }

            measureItems(maxCardW);

            // Compute animated vertical stack positions & bounding surface size.
            const float yLerp = 1.f - std::exp(-static_cast<float>(dt) * 0.020f);
            int widest = MIN_CARD_W;
            float targetY = static_cast<float>(SHADOW_PAD);
            float maxBottom = 0.f;
            bool animating = dirty;
            dirty = false;

            for (Item& item : items) {
                widest = std::max(widest, item.cardWidth);
                if (item.currentY < 0.f) {
                    item.currentY = std::max(0.f, targetY - 10.f);
                    animating = true;
                } else if (std::abs(targetY - item.currentY) >= 0.35f) {
                    item.currentY += (targetY - item.currentY) * yLerp;
                    if (std::abs(targetY - item.currentY) < 0.35f) item.currentY = targetY;
                    animating = true;
                }
                const float prevOp = item.opacity;
                if (item.dismissing) {
                    const float t = static_cast<float>(now - item.dismissAt) / static_cast<float>(EXIT_MS);
                    item.opacity = 1.f - easeOutCubic(t);
                    animating = true;
                } else {
                    const float t = static_cast<float>(now - item.bornAt) / static_cast<float>(ENTER_MS);
                    item.opacity = easeOutCubic(t);
                    if (t < 1.f || std::abs(item.opacity - prevOp) > 0.001f) animating = true;
                }
                if (item.running) animating = true;
                if (item.copiedAt > 0) {
                    if ((now - item.copiedAt) >= COPIED_FEEDBACK_MS) {
                        item.copiedAt = 0;
                        animating = true;
                    }
                }
                maxBottom = std::max(maxBottom, item.currentY + static_cast<float>(item.cardHeight));
                targetY += static_cast<float>(item.cardHeight + CARD_GAP);
            }

            const int logicalW = widest + SHADOW_PAD * 2;
            const int logicalH = std::max(1, static_cast<int>(std::ceil(maxBottom)) + SHADOW_PAD);

            // Layout each card centered horizontally inside the surface.
            for (Item& item : items) {
                const float cx = std::floor((static_cast<float>(logicalW) - static_cast<float>(item.cardWidth)) * 0.5f);
                const float cy = std::round(item.currentY);
                item.cardRect = Gdiplus::RectF(cx, cy, static_cast<float>(item.cardWidth),
                                               static_cast<float>(item.cardHeight));
                const float btnY = cy + 6.f;
                float rx = cx + static_cast<float>(item.cardWidth) - static_cast<float>(RIGHT_PAD);
                if (!item.running) {
                    rx -= static_cast<float>(BTN_SIZE);
                    item.closeRect = Gdiplus::RectF(rx, btnY, static_cast<float>(BTN_SIZE),
                                                    static_cast<float>(BTN_SIZE));
                    rx -= static_cast<float>(BTN_GAP);
                } else {
                    item.closeRect = {};
                }
                if (item.kind == Notices::Kind::Failed) {
                    rx -= static_cast<float>(BTN_SIZE);
                    item.copyRect = Gdiplus::RectF(rx, btnY, static_cast<float>(BTN_SIZE),
                                                   static_cast<float>(BTN_SIZE));
                } else {
                    item.copyRect = {};
                }
            }

            const int physW = std::max(1, int(std::lround(logicalW * scale)));
            const int physH = std::max(1, int(std::lround(logicalH * scale)));
            const int topOffsetLogical = (anchor == mainHwnd) ? 10 : 34;
            const int screenX = anchorRect.left + ((anchorRect.right - anchorRect.left) - physW) / 2;
            const int screenY = anchorRect.top + int(std::lround((topOffsetLogical - SHADOW_PAD) * scale));

            bool createdNow = false;
            if (!GetHwnd()) {
                RECT bounds{screenX, screenY, screenX + physW, screenY + physH};
                // Leave the shared toast overlay unowned (WS_EX_TOOLWINDOW already hides it from
                // the taskbar and Alt+Tab) so raising it above an independent sub-window never
                // drags mainHwnd in front of that sub-window.
                if (!CreateSurfaceWindow(nullptr, bounds, scale,
                                         WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) {
                    return;
                }
                createdNow = true;
                ensureTimer();
            } else if (std::abs(GetScale() - scale) > 0.001f) {
                SetScale(scale);
                animating = true;
            }

            // Position strictly above the anchor window without floating over unrelated applications.
            HWND prev = GetWindow(anchor, GW_HWNDPREV);
            const bool needZ = (prev != GetHwnd());
            const bool needShow = !IsWindowVisible(GetHwnd());
            const bool needGeom = createdNow || screenX != lastScreenX || screenY != lastScreenY ||
                    physW != lastPhysW || physH != lastPhysH;

            if (needZ || needShow || needGeom) {
                HWND insertAfter = nullptr;
                UINT swpFlags = SWP_NOACTIVATE | SWP_NOOWNERZORDER;
                if (!needZ) {
                    swpFlags |= SWP_NOZORDER;
                } else if (prev != nullptr) {
                    insertAfter = prev;
                } else {
                    insertAfter = HWND_TOP;
                }
                if (needShow) swpFlags |= SWP_SHOWWINDOW;
                SetWindowPos(GetHwnd(), insertAfter, screenX, screenY, physW, physH, swpFlags);
                lastScreenX = screenX;
                lastScreenY = screenY;
                lastPhysW = physW;
                lastPhysH = physH;
                animating = true;
            }
            if (animating) {
                InvalidateScene();
            }
        }

    protected:
        void PaintClientBackground(Gdiplus::Graphics& g) override {
            if (items.empty()) return;
            const long long now = nowMs();
            const Gdiplus::Font* font = exui::DefaultFont();
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

            for (const Item& item : items) {
                if (item.opacity <= 0.01f) continue;
                paintCard(g, item, font, now);
            }
        }

        LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp) override {
            switch (msg) {
                case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
                case WM_NCHITTEST: {
                    POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                    ScreenToClient(GetHwnd(), &pt);
                    const float lx = static_cast<float>(pt.x) / GetScale();
                    const float ly = static_cast<float>(pt.y) / GetScale();
                    std::string id;
                    return hitTest(lx, ly, id) != HitPart::None ? HTCLIENT : HTTRANSPARENT;
                }
                case WM_SETCURSOR: {
                    if (LOWORD(lp) == HTCLIENT) {
                        const bool hand = (hoveredPart == HitPart::Copy || hoveredPart == HitPart::Close);
                        SetCursor(LoadCursorW(nullptr, hand ? MAKEINTRESOURCEW(32649) : MAKEINTRESOURCEW(32512)));
                        return TRUE;
                    }
                    break;
                }
                case WM_MOUSEMOVE: {
                    TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, GetHwnd(), 0};
                    TrackMouseEvent(&tme);
                    pointerInside = true;
                    const float lx = static_cast<float>(GET_X_LPARAM(lp)) / GetScale();
                    const float ly = static_cast<float>(GET_Y_LPARAM(lp)) / GetScale();
                    std::string id;
                    const HitPart part = hitTest(lx, ly, id);
                    if (id != hoveredId || part != hoveredPart) {
                        hoveredId = std::move(id);
                        hoveredPart = part;
                        InvalidateScene();
                    }
                    return 0;
                }
                case WM_MOUSELEAVE:
                    pointerInside = false;
                    if (!hoveredId.empty() || hoveredPart != HitPart::None) {
                        hoveredId.clear();
                        hoveredPart = HitPart::None;
                        InvalidateScene();
                    }
                    return 0;
                case WM_LBUTTONDOWN: {
                    const float lx = static_cast<float>(GET_X_LPARAM(lp)) / GetScale();
                    const float ly = static_cast<float>(GET_Y_LPARAM(lp)) / GetScale();
                    std::string id;
                    const HitPart part = hitTest(lx, ly, id);
                    pressedId = std::move(id);
                    pressedPart = part;
                    InvalidateScene();
                    return 0;
                }
                case WM_LBUTTONUP: {
                    const float lx = static_cast<float>(GET_X_LPARAM(lp)) / GetScale();
                    const float ly = static_cast<float>(GET_Y_LPARAM(lp)) / GetScale();
                    std::string id;
                    const HitPart part = hitTest(lx, ly, id);
                    if (!pressedId.empty() && id == pressedId && part == pressedPart) {
                        if (part == HitPart::Close) {
                            dismissById(id);
                        } else if (part == HitPart::Copy) {
                            copyById(id);
                        }
                    }
                    pressedId.clear();
                    pressedPart = HitPart::None;
                    InvalidateScene();
                    return 0;
                }
                case WM_RBUTTONDOWN: return 0;
                case WM_RBUTTONUP: {
                    const float lx = static_cast<float>(GET_X_LPARAM(lp)) / GetScale();
                    const float ly = static_cast<float>(GET_Y_LPARAM(lp)) / GetScale();
                    std::string id;
                    if (hitTest(lx, ly, id) != HitPart::None) {
                        dismissById(id);
                    }
                    return 0;
                }
                case WM_TIMER:
                    if (wp == ANIM_TIMER) {
                        tick();
                        return 0;
                    }
                    break;
            }
            return Window::HandleMessage(msg, wp, lp);
        }

    private:
        HWND mainHwnd = nullptr;
        std::vector<Item> items;
        uint64_t serial = 0;
        long long lastTickAt = 0;
        bool timerActive = false;
        bool pointerInside = false;
        bool dirty = true;
        int lastMaxCardW = 0;
        float lastScale = 1.f;
        int lastScreenX = 0;
        int lastScreenY = 0;
        int lastPhysW = 0;
        int lastPhysH = 0;

        std::string hoveredId;
        HitPart hoveredPart = HitPart::None;
        std::string pressedId;
        HitPart pressedPart = HitPart::None;

        static long long effectiveDuration(Notices::Kind kind, long long durationMs) {
            long long ms = durationMs > 0 ? durationMs : DEFAULT_MS;
            if (kind == Notices::Kind::Failed) {
                ms = std::max(ms, FAILED_MIN_MS);
            }
            return ms;
        }

        void enforceCap(long long now) {
            int activeCount = 0;
            for (const Item& item : items) {
                if (!item.dismissing) ++activeCount;
            }
            for (Item& item : items) {
                if (activeCount <= MAX_VISIBLE) break;
                if (!item.dismissing && !item.running) {
                    item.dismissing = true;
                    item.dismissAt = now;
                    --activeCount;
                }
            }
        }

        void ensureTimer() {
            if (!timerActive && GetHwnd()) {
                SetTimer(GetHwnd(), ANIM_TIMER, ANIM_MS, nullptr);
                timerActive = true;
            }
        }

        void stopTimer() {
            if (timerActive && GetHwnd()) {
                KillTimer(GetHwnd(), ANIM_TIMER);
            }
            timerActive = false;
            lastTickAt = 0;
        }

        void hideSurface() {
            pointerInside = false;
            hoveredId.clear();
            hoveredPart = HitPart::None;
            pressedId.clear();
            pressedPart = HitPart::None;
            if (GetHwnd() && IsWindowVisible(GetHwnd())) {
                ShowWindow(GetHwnd(), SW_HIDE);
            }
        }

        HWND findAnchor() const {
            const DWORD selfPid = GetCurrentProcessId();
            auto isAnchor = [&](HWND hwnd) -> bool {
                if (!hwnd || hwnd == GetHwnd() || !IsWindow(hwnd) || !IsWindowVisible(hwnd) || IsIconic(hwnd)) {
                    return false;
                }
                DWORD pid = 0;
                GetWindowThreadProcessId(hwnd, &pid);
                if (pid != selfPid) return false;
                const auto* win = exui::Window::FromHandle(hwnd);
                return win != nullptr && win->GetCornerRadius() != 1;
            };

            if (HWND fg = GetForegroundWindow(); isAnchor(fg)) {
                return fg;
            }
            for (HWND h = GetTopWindow(nullptr); h != nullptr; h = GetWindow(h, GW_HWNDNEXT)) {
                if (isAnchor(h)) {
                    return h;
                }
            }
            HWND candidate = modalWindow(mainHwnd);
            if (candidate && IsWindow(candidate) && IsWindowVisible(candidate) && !IsIconic(candidate)) {
                return candidate;
            }
            return nullptr;
        }

        void measureItems(int maxCardW) {
            const Gdiplus::Font* font = exui::DefaultFont();
            Gdiplus::Bitmap scratch(1, 1, PixelFormat32bppPARGB);
            Gdiplus::Graphics g(&scratch);
            Gdiplus::StringFormat singleFormat(Gdiplus::StringFormatFlagsNoWrap);
            singleFormat.SetTrimming(Gdiplus::StringTrimmingNone);
            Gdiplus::StringFormat wrapFormat;
            wrapFormat.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

            const float singleLineH = font ? std::max(15.f, exui::MeasureCrispText(g, L"Ag中文", *font,
                                                                                   Gdiplus::RectF(0, 0, 400, 100),
                                                                                   singleFormat)
                                                                    .Height)
                                           : 16.f;
            const int maxTextH = static_cast<int>(std::ceil(singleLineH * MAX_TEXT_LINES)) + 4;

            for (Item& item : items) {
                if (item.measured) continue;
                item.measured = true;

                const int btnCount = (item.running ? 0 : 1) + (item.kind == Notices::Kind::Failed ? 1 : 0);
                const int rightChrome = RIGHT_PAD + (btnCount > 0 ? btnCount * BTN_SIZE + (btnCount - 1) * BTN_GAP + 6 : 8);
                const int leftChrome = ACCENT_W + ICON_AREA_W + 7;
                const int maxTextW = std::max(60, maxCardW - leftChrome - rightChrome);

                if (font) {
                    const auto single = exui::MeasureCrispText(g, item.displayText, *font,
                                                               Gdiplus::RectF(0, 0, 2000.f, singleLineH + 4.f),
                                                               singleFormat);
                    if (single.Width <= static_cast<float>(maxTextW)) {
                        item.cardWidth = std::clamp(
                                leftChrome + static_cast<int>(std::ceil(single.Width)) + 4 + rightChrome, MIN_CARD_W,
                                maxCardW);
                        item.textHeight = std::max(16, static_cast<int>(std::ceil(single.Height)));
                    } else {
                        const auto wrapped = exui::MeasureCrispText(
                                g, item.displayText, *font,
                                Gdiplus::RectF(0, 0, static_cast<float>(maxTextW), static_cast<float>(maxTextH)),
                                wrapFormat);
                        item.cardWidth = maxCardW;
                        item.textHeight = std::clamp(static_cast<int>(std::ceil(wrapped.Height)) + 2, 16, maxTextH);
                    }
                } else {
                    item.cardWidth = std::min(maxCardW, 260);
                    item.textHeight = 16;
                }
                item.cardHeight = std::max(32, item.textHeight + CARD_PAD_Y * 2);
            }
        }

        HitPart hitTest(float lx, float ly, std::string& outId) const {
            for (auto it = items.rbegin(); it != items.rend(); ++it) {
                if (it->opacity <= 0.05f || it->dismissing) continue;
                if (!containsPoint(it->cardRect, lx, ly)) continue;
                outId = it->id;
                if (it->closeRect.Width > 0.f && containsPoint(it->closeRect, lx, ly)) return HitPart::Close;
                if (it->copyRect.Width > 0.f && containsPoint(it->copyRect, lx, ly)) return HitPart::Copy;
                return HitPart::Body;
            }
            return HitPart::None;
        }

        void dismissById(const std::string& id) {
            const long long now = nowMs();
            for (Item& item : items) {
                if (item.id == id && !item.running && !item.dismissing) {
                    item.dismissing = true;
                    item.dismissAt = now;
                    break;
                }
            }
            InvalidateScene();
        }

        void copyById(const std::string& id) {
            for (Item& item : items) {
                if (item.id == id) {
                    if (Platform::setClipboardText(Platform::narrow(item.rawText))) {
                        item.copiedAt = nowMs();
                    }
                    break;
                }
            }
            InvalidateScene();
        }

        void paintCard(Gdiplus::Graphics& g, const Item& item, const Gdiplus::Font* font, long long now) const {
            const float op = item.opacity;
            const Gdiplus::RectF& r = item.cardRect;
            const Gdiplus::ARGB accent = accentFor(item.kind);
            const bool isFailed = item.kind == Notices::Kind::Failed;

            // Frosted card body & crisp pixel-aligned 1px border (exact Menu.cpp geometry).
            const Gdiplus::ARGB fillColor = isFailed ? 0xF2FFF6F6 : 0xEEFFFFFF;
            const Gdiplus::ARGB borderColor = isFailed ? 0x98C02828 : 0x70000000;
            exui::FillRoundedRect(g, r, 4.f, scaleAlpha(fillColor, op));

            // Crisp 3px status accent bar inset 2px inside the border so corners never bleed.
            {
                const auto saved = g.Save();
                g.SetSmoothingMode(Gdiplus::SmoothingModeNone);
                Gdiplus::SolidBrush accentBrush{Gdiplus::Color(scaleAlpha(accent, op))};
                g.FillRectangle(&accentBrush, r.X + 2.f, r.Y + 2.f, static_cast<float>(ACCENT_W),
                                std::max(1.f, r.Height - 4.f));
                g.Restore(saved);
            }

            exui::DrawRoundedRect(g, r, 4.f, scaleAlpha(borderColor, op));

            // Concentric soft shadow rings matching exui::Menu.
            Gdiplus::RectF shadow = r;
            constexpr float shadowDiameters[]{7.f, 10.f, 13.f};
            constexpr BYTE shadowAlphas[]{0x23, 0x0F, 0x05};
            for (int i = 0; i < 3; ++i) {
                shadow = exui::Adjust(shadow, -1.f, -1.f, 2.f, 2.f);
                exui::DrawRoundedRect(g, shadow, shadowDiameters[i],
                                      scaleAlpha(Gdiplus::ARGB(shadowAlphas[i]) << 24, op));
            }

            // Status glyph (spinner / info / checkmark / warning).
            const float iconCx = r.X + static_cast<float>(ACCENT_W) + static_cast<float>(ICON_AREA_W) * 0.5f + 3.f;
            const float iconCy = r.Y + 16.f;
            paintStatusGlyph(g, item, iconCx, iconCy, accent, op, now);

            // Text area.
            const int btnCount = (item.running ? 0 : 1) + (isFailed ? 1 : 0);
            const float rightChrome =
                    static_cast<float>(RIGHT_PAD + (btnCount > 0 ? btnCount * BTN_SIZE + (btnCount - 1) * BTN_GAP + 6 : 8));
            const float textX = r.X + static_cast<float>(ACCENT_W + ICON_AREA_W + 7);
            const float textW = std::max(20.f, r.Width - static_cast<float>(ACCENT_W + ICON_AREA_W + 7) - rightChrome);
            const float textY = r.Y + std::floor((r.Height - static_cast<float>(item.textHeight)) * 0.5f);
            if (font) {
                Gdiplus::StringFormat fmt;
                fmt.SetAlignment(Gdiplus::StringAlignmentNear);
                fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                exui::DrawCrispText(g, item.displayText, *font,
                                    Gdiplus::RectF(textX, textY, textW, static_cast<float>(item.textHeight) + 2.f), fmt,
                                    scaleAlpha(0xE8000000, op));
            }

            // Copy icon (Failed toasts only).
            if (item.copyRect.Width > 0.f) {
                const bool hover = (hoveredId == item.id && hoveredPart == HitPart::Copy);
                const bool press = (pressedId == item.id && pressedPart == HitPart::Copy);
                const bool copied = item.copiedAt > 0 && (now - item.copiedAt) < COPIED_FEEDBACK_MS;
                paintActionButton(g, item.copyRect, hover, press, op);
                if (copied) {
                    paintCheckmark(g, item.copyRect.X + item.copyRect.Width * 0.5f,
                                   item.copyRect.Y + item.copyRect.Height * 0.5f, scaleAlpha(0xFF2B8A3E, op));
                } else {
                    paintCopyIcon(g, item.copyRect, scaleAlpha(hover ? 0xD8000000 : 0x8C000000, op));
                }
            }

            // Close button (non-running toasts).
            if (item.closeRect.Width > 0.f) {
                const bool hover = (hoveredId == item.id && hoveredPart == HitPart::Close);
                const bool press = (pressedId == item.id && pressedPart == HitPart::Close);
                paintActionButton(g, item.closeRect, hover, press, op);
                paintCloseIcon(g, item.closeRect, scaleAlpha(hover ? 0xD8000000 : 0x80000000, op));
            }
        }

        static void paintActionButton(Gdiplus::Graphics& g, const Gdiplus::RectF& rect, bool hover, bool press,
                                      float op) {
            if (!hover && !press) return;
            const Gdiplus::ARGB bg = press ? 0x28000000 : 0x16000000;
            exui::FillRoundedRect(g, rect, 4.f, scaleAlpha(bg, op));
        }

        static void paintStatusGlyph(Gdiplus::Graphics& g, const Item& item, float cx, float cy, Gdiplus::ARGB accent,
                                     float op, long long now) {
            if (item.running) {
                const float angle = static_cast<float>((now % 900) * 360) / 900.f;
                Gdiplus::Pen trackPen{Gdiplus::Color(scaleAlpha(0x28000000, op)), 1.7f};
                g.DrawEllipse(&trackPen, cx - 5.5f, cy - 5.5f, 11.f, 11.f);
                Gdiplus::Pen arcPen{Gdiplus::Color(scaleAlpha(accent, op)), 1.7f};
                arcPen.SetStartCap(Gdiplus::LineCapRound);
                arcPen.SetEndCap(Gdiplus::LineCapRound);
                g.DrawArc(&arcPen, cx - 5.5f, cy - 5.5f, 11.f, 11.f, angle, 110.f);
                return;
            }
            if (item.kind == Notices::Kind::Done) {
                Gdiplus::SolidBrush bg{Gdiplus::Color(scaleAlpha((accent & 0x00FFFFFFu) | 0x22000000u, op))};
                g.FillEllipse(&bg, cx - 6.5f, cy - 6.5f, 13.f, 13.f);
                paintCheckmark(g, cx, cy, scaleAlpha(accent, op));
                return;
            }
            if (item.kind == Notices::Kind::Failed) {
                Gdiplus::SolidBrush bg{Gdiplus::Color(scaleAlpha((accent & 0x00FFFFFFu) | 0x22000000u, op))};
                g.FillEllipse(&bg, cx - 6.5f, cy - 6.5f, 13.f, 13.f);
                Gdiplus::Pen pen{Gdiplus::Color(scaleAlpha(accent, op)), 1.7f};
                pen.SetStartCap(Gdiplus::LineCapRound);
                pen.SetEndCap(Gdiplus::LineCapRound);
                g.DrawLine(&pen, cx, cy - 3.6f, cx, cy + 0.8f);
                Gdiplus::SolidBrush dot{Gdiplus::Color(scaleAlpha(accent, op))};
                g.FillEllipse(&dot, cx - 1.f, cy + 2.4f, 2.f, 2.f);
                return;
            }
            // Info
            Gdiplus::SolidBrush bg{Gdiplus::Color(scaleAlpha((accent & 0x00FFFFFFu) | 0x22000000u, op))};
            g.FillEllipse(&bg, cx - 6.5f, cy - 6.5f, 13.f, 13.f);
            Gdiplus::SolidBrush dot{Gdiplus::Color(scaleAlpha(accent, op))};
            g.FillEllipse(&dot, cx - 1.f, cy - 4.f, 2.f, 2.f);
            Gdiplus::Pen pen{Gdiplus::Color(scaleAlpha(accent, op)), 1.6f};
            pen.SetStartCap(Gdiplus::LineCapRound);
            pen.SetEndCap(Gdiplus::LineCapRound);
            g.DrawLine(&pen, cx, cy - 0.8f, cx, cy + 3.6f);
        }

        static void paintCheckmark(Gdiplus::Graphics& g, float cx, float cy, Gdiplus::ARGB color) {
            Gdiplus::Pen pen{Gdiplus::Color(color), 1.7f};
            pen.SetStartCap(Gdiplus::LineCapRound);
            pen.SetEndCap(Gdiplus::LineCapRound);
            pen.SetLineJoin(Gdiplus::LineJoinRound);
            const Gdiplus::PointF pts[3] = {{cx - 3.4f, cy + 0.2f}, {cx - 0.9f, cy + 2.8f}, {cx + 3.7f, cy - 2.6f}};
            g.DrawLines(&pen, pts, 3);
        }

        static void paintCopyIcon(Gdiplus::Graphics& g, const Gdiplus::RectF& rect, Gdiplus::ARGB color) {
            const float cx = rect.X + rect.Width * 0.5f;
            const float cy = rect.Y + rect.Height * 0.5f;
            Gdiplus::Pen pen{Gdiplus::Color(color), 1.15f};
            g.DrawRectangle(&pen, cx - 1.8f, cy - 2.2f, 6.2f, 7.2f);
            g.DrawLine(&pen, cx - 4.2f, cy - 4.5f, cx + 1.8f, cy - 4.5f);
            g.DrawLine(&pen, cx - 4.2f, cy - 4.5f, cx - 4.2f, cy + 2.5f);
        }

        static void paintCloseIcon(Gdiplus::Graphics& g, const Gdiplus::RectF& rect, Gdiplus::ARGB color) {
            const float cx = rect.X + rect.Width * 0.5f;
            const float cy = rect.Y + rect.Height * 0.5f;
            Gdiplus::Pen pen{Gdiplus::Color(color), 1.35f};
            pen.SetStartCap(Gdiplus::LineCapRound);
            pen.SetEndCap(Gdiplus::LineCapRound);
            g.DrawLine(&pen, cx - 3.3f, cy - 3.3f, cx + 3.3f, cy + 3.3f);
            g.DrawLine(&pen, cx + 3.3f, cy - 3.3f, cx - 3.3f, cy + 3.3f);
        }
    };

    NoticeOverlay::NoticeOverlay() : surface(std::make_unique<SurfaceWindow>()) {}
    NoticeOverlay::~NoticeOverlay() = default;

    void NoticeOverlay::attach(HWND mainWindow) {
        surface->attach(mainWindow);
    }

    void NoticeOverlay::shutdown() {
        surface->shutdown();
    }

    void NoticeOverlay::add(Notices::Kind kind, const std::wstring& text, long long durationMs) {
        surface->add(kind, text, durationMs);
    }

    std::string NoticeOverlay::live(Notices::Kind kind, const std::wstring& text) {
        return surface->live(kind, text);
    }

    void NoticeOverlay::finish(const std::string& id, Notices::Kind kind, const std::wstring& text,
                               long long durationMs) {
        surface->finish(id, kind, text, durationMs);
    }

    void NoticeOverlay::tick() {
        surface->tick();
    }

    void NoticeOverlay::onLanguageChanged() {
        surface->onLanguageChanged();
    }
}
