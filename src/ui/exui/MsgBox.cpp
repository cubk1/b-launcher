#include "ui/exui/MsgBox.h"
#include "ui/exui/Skins.h"
#include "ui/exui/widgets/Button.h"
#include "ui/exui/widgets/EditBox.h"

#include <core/base/i18n.hpp>

#include <algorithm>
#include <cmath>

namespace exui {
    using namespace Gdiplus;
    namespace {
        std::vector<std::pair<std::wstring, int>> StandardButtons(MsgBoxButtons type) {
            // From right to left, with their result codes.
            switch (type) {
                case MsgBoxButtons::OkCancel:
                    return {{I18n::trw("common.cancel"), 1}, {I18n::trw("common.ok"), 0}};
                case MsgBoxButtons::AbortRetryIgnore:
                    return {{I18n::trw("ui.exui.msgbox.ignore"), 4},
                            {I18n::trw("common.retry"), 3},
                            {I18n::trw("ui.exui.msgbox.abort"), 2}};
                case MsgBoxButtons::YesNoCancel:
                    return {{I18n::trw("common.cancel"), 1},
                            {I18n::trw("ui.exui.msgbox.no"), 6},
                            {I18n::trw("ui.exui.msgbox.yes"), 5}};
                case MsgBoxButtons::YesNo:
                    return {{I18n::trw("ui.exui.msgbox.no"), 6}, {I18n::trw("ui.exui.msgbox.yes"), 5}};
                case MsgBoxButtons::RetryCancel:
                    return {{I18n::trw("common.cancel"), 1}, {I18n::trw("common.retry"), 3}};
                default: return {{I18n::trw("common.ok"), 0}};
            }
        }
        void CopyTextToClipboard(HWND hwnd, std::wstring_view text) {
            if (!IsWindow(hwnd) || text.empty()) return;
            HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (text.size() + 1) * sizeof(wchar_t));
            if (!h) return;
            auto* data = static_cast<wchar_t*>(GlobalLock(h));
            if (!data) {
                GlobalFree(h);
                return;
            }
            std::copy(text.begin(), text.end(), data);
            data[text.size()] = 0;
            GlobalUnlock(h);
            bool ok = false;
            if (OpenClipboard(hwnd)) {
                if (EmptyClipboard()) ok = SetClipboardData(CF_UNICODETEXT, h) != nullptr;
                CloseClipboard();
            }
            if (!ok) GlobalFree(h);
        }

        class MessageWindow final : public Window {
        public:
            MessageWindow() {
                // Esc closes the box; Ctrl+C copies the message when no edit selection handles it.
                OnWindowMessageFilter = [this](UINT msg, WPARAM wp, LPARAM, LRESULT&) {
                    if (msg == WM_KEYDOWN && wp == VK_ESCAPE) {
                        PostMessageW(GetHwnd(), WM_CLOSE, 0, 0);
                    } else if (msg == WM_KEYDOWN && wp == 'C' && (GetKeyState(VK_CONTROL) & 0x8000) != 0) {
                        auto* focused = GetFocusedWidget();
                        auto* edit = focused ? focused->As<EditBox>() : nullptr;
                        if (!edit || edit->GetSelection().first == edit->GetSelection().second) {
                            CopyTextToClipboard(GetHwnd(), message);
                            return true;
                        }
                    }
                    return false;
                };
            }
            MsgBoxLayout layout;
            std::wstring message;
            MsgBoxIcon icon = MsgBoxIcon::None;
            void PaintClientBackground(Graphics& g) override {
                MsgBox::PaintBody(g, GetWidth(), GetHeight(), icon);
            }
            void PaintClientForeground(Graphics& g) override {
                if (layout.scrollable) return;
                StringFormat wrapFormat;
                wrapFormat.SetAlignment(StringAlignmentNear);
                wrapFormat.SetLineAlignment(StringAlignmentNear);
                if (DefaultFont()) {
                    DrawGlowText(g, message, *DefaultFont(), Adjust(layout.message, 2, 2, -4, -4), wrapFormat,
                                 0xEC000000, 0, 0);
                }
            }
        };
    }

    MsgBoxLayout MsgBox::Measure(std::wstring_view message, MsgBoxIcon icon, MsgBoxButtons type,
                                 const std::vector<std::wstring>& custom) {
        MsgBoxLayout layout;
        if (!Initialize()) return layout;
        Bitmap scratch(1, 1, PixelFormat32bppPARGB);
        Graphics g(&scratch);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        constexpr float kMaxMessageWidth = 480.0f;
        constexpr float kMaxMessageHeight = 360.0f;
        StringFormat wrapFormat;
        const SizeF measured = DefaultFont()
                ? MeasureCrispText(g, message, *DefaultFont(), RectF(0, 0, kMaxMessageWidth, 0), wrapFormat)
                : SizeF{};
        const bool hasIcon = icon != MsgBoxIcon::None;
        const float horizontal = hasIcon ? 120.0f : 60.0f;
        layout.icon = hasIcon ? Rect(30, 40, 40, 40) : Rect();
        auto labels = StandardButtons(type);
        if (!custom.empty()) {
            const auto standard = labels;
            labels.clear();
            for (size_t i = 0; i < custom.size(); ++i)
                labels.emplace_back(custom[i], i < standard.size() ? standard[i].second : static_cast<int>(i));
        }
        constexpr int kMinButtonWidth = 70;
        constexpr int kButtonHeight = 24;
        constexpr int kButtonPadding = 22;
        constexpr int kButtonGap = 6;
        constexpr int kButtonMargin = 15;
        StringFormat buttonFormat(StringFormatFlagsNoWrap);
        buttonFormat.SetHotkeyPrefix(HotkeyPrefixShow);
        buttonFormat.SetTrimming(StringTrimmingNone);
        std::vector<int> widths;
        widths.reserve(labels.size());
        int totalButtonsWidth = 0;
        for (const auto& entry : labels) {
            int width = kMinButtonWidth;
            if (!entry.first.empty() && DefaultFont()) {
                const SizeF textBounds =
                        MeasureCrispText(g, entry.first, *DefaultFont(), RectF(0, 0, 0, 0), buttonFormat);
                width = std::max(kMinButtonWidth, static_cast<int>(std::ceil(textBounds.Width)) + kButtonPadding);
            }
            widths.push_back(width);
            totalButtonsWidth += width;
        }
        if (labels.size() > 1) {
            totalButtonsWidth += kButtonGap * static_cast<int>(labels.size() - 1);
        }
        layout.scrollable = measured.Height > kMaxMessageHeight;
        const float visibleHeight = layout.scrollable ? kMaxMessageHeight : measured.Height;
        const float extraScrollWidth = layout.scrollable ? 18.0f : 0.0f;
        const int minBoxWidth = std::max(320, totalButtonsWidth + kButtonMargin * 2);
        const int desiredWidth = static_cast<int>(std::ceil(measured.Width + horizontal + extraScrollWidth)) + 8;
        layout.size = Size(std::max(minBoxWidth, desiredWidth),
                           std::max(150, static_cast<int>(std::ceil(visibleHeight + 102.0f))));
        const float minMessageWidth = static_cast<float>(layout.size.Width) - horizontal;
        layout.message = RectF(hasIcon ? 85.0f : 30.0f, visibleHeight < 30 ? 47.0f : 43.0f,
                               std::max(minMessageWidth, measured.Width + extraScrollWidth + 6.0f),
                               visibleHeight > 50 ? visibleHeight + 8.0f : 50.0f);
        int right = layout.size.Width - kButtonMargin;
        for (size_t i = 0; i < labels.size(); ++i) {
            const int width = widths[i];
            right -= width;
            layout.buttons.push_back(
                    {labels[i].first, Rect(right, layout.size.Height - 36, width, kButtonHeight), labels[i].second});
            right -= kButtonGap;
        }
        return layout;
    }
    Rect MsgBox::IconSlice(MsgBoxIcon icon) {
        switch (icon) {
            case MsgBoxIcon::None: return {};
            case MsgBoxIcon::Warning: return {40, 0, 40, 40};
            case MsgBoxIcon::Question: return {80, 0, 40, 40};
            case MsgBoxIcon::Info: return {120, 0, 40, 40};
            case MsgBoxIcon::Extra: return {160, 0, 40, 40};
            default: return {0, 0, 40, 40};
        }
    }
    void MsgBox::PaintBody(Graphics& g, int w, int h, MsgBoxIcon icon) {
        if (auto* border = SkinBitmap(Skin::MsgBoxBorder)) {
            g.DrawImage(border, RectF(7, 7, float(w - 14), 96), 0, 0, 1, 96, UnitPixel);
            // The middle strip is read upwards from row 97.
            g.DrawImage(border, RectF(7, 103, float(w - 14), float(h - 145)), 0, 97, 1, -21, UnitPixel);
            g.DrawImage(border, RectF(7, float(h - 42), float(w - 14), 35), 0, 129, 1, 31, UnitPixel);
        }
        if (auto* icons = SkinBitmap(Skin::MsgBoxSkin); icons && icon != MsgBoxIcon::None)
            g.DrawImage(icons, RectF(30, 40, 40, 40), float(IconSlice(icon).X), 0, 40, 40, UnitPixel);
    }
    int MsgBox::ResultCode(const MsgBoxLayout& layout, int index) {
        if (index < 0 || static_cast<size_t>(index) >= layout.buttons.size()) return 1;
        return layout.buttons[index].resultCode;
    }
    WindowBackground MsgBox::ResolveBackground(HWND parent, const std::optional<WindowBackground>& explicitBackground) {
        if (explicitBackground) return *explicitBackground;
        if (const auto* host = Window::FromHandle(parent)) return host->GetBackground();
        WindowBackground background;
        background.baseColor = 16746496;
        background.windowAlpha = 210;
        background.cornerRadius = 7;
        return background;
    }
    int MsgBox::Show(HWND parent, std::wstring_view message, std::wstring_view title, MsgBoxIcon icon,
                     MsgBoxButtons type, const std::vector<std::wstring>& custom, bool show,
                     const std::optional<WindowBackground>& explicitBackground, bool beep) {
        // A disabled parent cannot take activation back when the box closes, and Windows would activate
        // another application instead. The modal window it waits for owns the box then.
        if (parent && !IsWindowEnabled(parent))
            if (const HWND popup = GetWindow(parent, GW_ENABLEDPOPUP)) parent = popup;
        MessageWindow window;
        window.layout = Measure(message, icon, type, custom);
        if (window.layout.size.Width <= 0) return -1;
        window.message = message;
        window.icon = icon;
        int result = -1;
        const auto background = ResolveBackground(parent, explicitBackground);
        const std::wstring resolvedTitle =
                title.empty() ? I18n::trw("common.notice") : std::wstring(title);
        if (!window.CreateHostWindow(parent, resolvedTitle, window.layout.size.Width, window.layout.size.Height,
                                     background.skinBytes, background.baseColor, background.cornerRadius,
                                     CaptionButtonMask::Title | CaptionButtonMask::Close, false))
            return -1;
        window.SetBackground(background);
        window.SetWindowAnimationTypes(WindowAnimationKind::ZoomFade, WindowAnimationKind::ZoomFade, false);
        std::vector<Button*> buttonPtrs;
        buttonPtrs.reserve(window.layout.buttons.size());
        for (const auto& spec : window.layout.buttons) {
            buttonPtrs.push_back(
                    &window.Add<Button>(spec.bounds.X, spec.bounds.Y, spec.bounds.Width, spec.bounds.Height, spec.caption));
        }
        if (window.layout.scrollable) {
            auto& edit = window.Add<EditBox>(int(window.layout.message.X), int(window.layout.message.Y),
                                             int(window.layout.message.Width), int(window.layout.message.Height));
            edit.SetMultiline(true);
            edit.SetWordWrap(true);
            edit.SetReadOnly(true);
            edit.SetBorderStyle(0);
            edit.SetBackgroundColor(0);
            edit.SetTextColor(0xD2000000);
            edit.SetText(std::wstring(message));
        }
        window.OnButtonClicked = [&](Widget* clicked) {
            for (size_t i = 0; i < buttonPtrs.size(); ++i)
                if (buttonPtrs[i] == clicked) result = static_cast<int>(i);
            // Closes after the click is handled, not inside it.
            if (window.GetHwnd()) PostMessageW(window.GetHwnd(), WM_CLOSE, 0, 0);
        };
        // Enter picks the leftmost (affirmative) button, as in standard dialogs; Esc closes.
        if (!buttonPtrs.empty()) window.SetFocusedWidget(buttonPtrs.back());
        // The owner stays enabled but loses its hover; the modal loop drops input
        // aimed at other windows.
        if (show && beep && icon != MsgBoxIcon::None) MessageBeep(static_cast<UINT>(icon));
        if (parent) SendMessageW(parent, WM_MOUSELEAVE, 0, 0);
        if (show) window.ShowWindowWithAnimation(SW_SHOWNORMAL);
        // Topmost; a hidden box (automation) is not activated.
        if (show) SetForegroundWindow(window.GetHwnd());
        SetWindowPos(window.GetHwnd(), HWND_TOPMOST, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | (show ? 0 : SWP_NOACTIVATE));
        if (parent) PostMessageW(parent, WM_MOUSELEAVE, 0, 0);
        window.RunModalLoop(true);
        window.CloseWindow();
        if (show && IsWindow(parent)) SetActiveWindow(parent);
        return result;
    }
} // namespace exui
