#include "ui/exui/widgets/Menu.h"
#include <cmath>
#include <cwctype>
#include <utility>

namespace exui {
    using namespace Gdiplus;

    namespace {
        // White body, three shadow rings and the icon rail.
        void PaintMenuBackground(Graphics& g, int width, int height) {
            g.Clear(Color(0));
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            RectF r(6, 6, float(width - 12), float(height - 12));
            FillRoundedRect(g, r, 4, 0xEAFFFFFF);
            DrawRoundedRect(g, r, 4, 0x7D000000);
            constexpr int diameters[]{7, 10, 13};
            constexpr ARGB shadows[]{0x23000000, 0x0F000000, 0x05000000};
            for (int i = 0; i < 3; ++i) {
                r = Adjust(r, -1, -1, 2, 2);
                DrawRoundedRect(g, r, float(diameters[i]), shadows[i]);
            }
            const RectF rail(8, 8, 24, float(height - 16));
            FillRoundedRect(g, rail, 3, ToArgb(0xECE4D1));
            DrawRoundedRect(g, rail, 3, ToArgb(0xECE4D1));
        }

        void DrawItemText(Graphics& g, std::wstring_view value, const Font& font, RectF rect, ARGB color) {
            StringFormat format;
            format.SetFormatFlags(StringFormatFlagsNoFitBlackBox | StringFormatFlagsMeasureTrailingSpaces |
                                  StringFormatFlagsNoClip | StringFormatFlagsNoWrap);
            format.SetHotkeyPrefix(HotkeyPrefixShow);
            SolidBrush brush{Color(color)};
            g.DrawString(value.data(), INT(value.size()), &font, rect, &format, &brush);
        }

        bool Selectable(const MenuItem& item) {
            return item.enabled && !item.separator;
        }
    } // namespace

    // The popup's content. The highlight follows the pointer, unless the keyboard
    // moved it since the pointer last entered an item.
    class MenuList : public Widget {
    public:
        explicit MenuList(Menu& menu) : m_menu(menu) {
            SetTabStop(true);
        }
        void Reset() {
            m_hover = m_pressed = m_keyboard = -1;
        }
        bool AcceptsPointerInput() const noexcept override {
            return true;
        }
        void OnPaint(Graphics& g) override {
            m_menu.Paint(g, GetWidth(), m_keyboard >= 0 ? m_keyboard : m_hover);
        }

        bool OnMouseMove(int x, int y, UINT) override {
            if (m_pressed >= 0) return true;
            Hover(m_menu.HitTest(x, y));
            return true;
        }
        void OnMouseLeave() override {
            if (m_pressed < 0) Hover(-1);
        }
        void OnMouseCancel() override {
            m_pressed = -1;
        }
        bool OnMouseDown(int x, int y, UINT button) override {
            if (button != VK_LBUTTON) return false;
            if (const int hit = m_menu.HitTest(x, y); hit >= 0) {
                m_hover = m_keyboard = m_pressed = hit;
                Invalidate();
            }
            return true;
        }
        bool OnMouseUp(int x, int y, UINT button) override {
            if (button != VK_LBUTTON) return false;
            const int pressed = std::exchange(m_pressed, -1), hit = m_menu.HitTest(x, y);
            if (pressed >= 0 && hit == pressed)
                m_menu.Activate(hit); // may close the menu
            else
                Hover(hit);
            return true;
        }

        bool OnKeyDown(UINT vk, UINT) override {
            const auto key = static_cast<wchar_t>(std::towupper(static_cast<wint_t>(vk)));
            const auto& items = m_menu.GetItems();
            for (int i = 0; i < int(items.size()); ++i)
                if (key && Selectable(items[i]) && Widget::CaptionMnemonic(items[i].text) == key) {
                    m_menu.Activate(i);
                    return true;
                }
            const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            if (vk == VK_DOWN || (vk == VK_TAB && !shift))
                MoveFocus(1);
            else if (vk == VK_UP || vk == VK_TAB)
                MoveFocus(-1);
            else if (vk == VK_RETURN || vk == VK_SPACE)
                m_menu.Activate(m_keyboard >= 0 ? m_keyboard : m_hover);
            else
                return false;
            return true;
        }

    private:
        void Hover(int item) {
            if (item >= 0 && item != m_hover) m_keyboard = -1;
            m_hover = item;
            Invalidate();
        }
        // The next selectable item, wrapping around.
        void MoveFocus(int direction) {
            const auto& items = m_menu.GetItems();
            const int count = int(items.size());
            int start = m_keyboard >= 0 ? m_keyboard : m_hover;
            if (start < 0) start = direction > 0 ? count - 1 : 0;
            for (int step = 1; step <= count; ++step) {
                const int at = ((start + direction * step) % count + count) % count;
                if (Selectable(items[at])) {
                    m_keyboard = at;
                    Invalidate();
                    return;
                }
            }
        }

        Menu& m_menu;
        int m_hover = -1, m_pressed = -1, m_keyboard = -1;
    };

    Menu::Menu() {
        auto list = std::make_shared<MenuList>(*this);
        m_list = list.get();
        m_popup.Add(std::move(list));
        m_popup.Closed = [this] {
            const std::optional<int> command = std::exchange(m_pendingCommand, std::nullopt);
            if (command) {
                if (const auto callback = OnCommand) callback(*command);
            }
        };
    }

    Menu::~Menu() {
        m_popup.Closed = {};
        m_pendingCommand.reset();
        Close();
    }

    void Menu::SetItems(std::vector<MenuItem> items) {
        m_pendingCommand.reset();
        Close();
        m_items = std::move(items);
    }

    // Measured with the exact same GDI+ 12px menu font and StringFormat used in Paint().
    Size Menu::Measure() const {
        Bitmap scratch(1, 1, PixelFormat32bppPARGB);
        Graphics g(&scratch);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        FontFamily preferred(DefaultFontFamily().c_str());
        const FontFamily* family = preferred.GetLastStatus() == Ok ? &preferred : FontFamily::GenericSansSerif();
        Font font(family, 12, FontStyleRegular, UnitPixel);
        StringFormat format;
        format.SetFormatFlags(StringFormatFlagsNoFitBlackBox | StringFormatFlagsMeasureTrailingSpaces |
                              StringFormatFlagsNoWrap);
        format.SetHotkeyPrefix(HotkeyPrefixShow);
        int w = 96, h = 16;
        for (const auto& item : m_items) {
            if (!item.separator && !item.text.empty()) {
                RectF bounds;
                if (g.MeasureString(item.text.data(), INT(item.text.size()), &font, PointF(0, 0), &format, &bounds) ==
                    Ok) {
                    // Left border/shadow (8) + icon rail & gap (30) + right padding (18) + right border/shadow (8) = 64.
                    w = std::max(w, int(std::ceil(bounds.Width)) + 64);
                }
            }
            h += item.separator ? 3 : 22;
        }
        return {w, h};
    }

    void Menu::Paint(Graphics& g, int width, int highlighted) const {
        const auto saved = g.Save();
        const int totalHeight = m_list && m_list->GetHeight() > 0 ? m_list->GetHeight() : Measure().Height;
        Matrix transform;
        g.GetTransform(&transform);
        REAL elements[6] = {};
        transform.GetElements(elements);
        const float scale = std::max(1.f, elements[0]);
        PaintMenuBackground(g, width, totalHeight);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        const int bgW = std::max(1, int(std::lround(width * scale)));
        FontFamily preferred(DefaultFontFamily().c_str());
        const FontFamily* family = preferred.GetLastStatus() == Ok ? &preferred : FontFamily::GenericSansSerif();
        Font font(family, 12, FontStyleRegular, UnitPixel);
        auto* check = SkinBitmap(Skin::MenuCheckmark);
        int y = 8;
        for (int i = 0; i < int(m_items.size()); ++i) {
            const auto& item = m_items[i];
            const int h = item.separator ? 3 : 22;
            const RectF r(8.f, float(y), float(width - 16), float(h));
            if (item.separator) {
                Pen pen(Color(ToArgb(13419447)));
                g.DrawLine(&pen, 33.f, r.Y + 1, r.GetRight() - 3, r.Y + 1);
            } else {
                const bool hot = i == highlighted && item.enabled;
                if (hot) {
                    SolidBrush fill(Color(0xE63086C6));
                    g.FillRectangle(&fill, r.X, r.Y, r.Width - 1, r.Height - 1);
                    DrawBorder(g, r, 0xC33086C6);
                }
                const float textTop = float(int((22 - font.GetHeight(&g)) / 2));
                if (item.enabled) {
                    DrawItemText(g, item.text, font, {r.X + 30, r.Y + textTop, r.Width - 30, r.Height},
                                 hot ? 0xF0FFFFFF : 0xD2000000);
                    if (item.checked && check)
                        g.DrawImage(check, RectF(r.X + 4, r.Y + 1, 20, 20), 0, 0, 20, 20, UnitPixel);
                } else {
                    // Disabled items fade text and checkmark evenly together.
                    const int inkH = std::max(1, int(std::lround(h * scale)));
                    Bitmap ink(bgW, inkH, PixelFormat32bppPARGB);
                    {
                        Graphics ig(&ink);
                        ig.Clear(Color(0));
                        if (scale != 1.f) ig.ScaleTransform(scale, scale);
                        ig.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
                        DrawItemText(ig, item.text, font, {r.X + 30, textTop, r.Width - 30, r.Height}, 0xD2000000);
                        if (item.checked && check)
                            ig.DrawImage(check, RectF(r.X + 4, 1, 20, 20), 0, 0, 20, 20, UnitPixel);
                    }
                    DrawWithOpacity(g, ink, Rect(0, y, width, h), 127);
                }
            }
            y += h;
        }
        g.Restore(saved);
    }

    int Menu::HitTest(int x, int y) const {
        const int w = m_list && m_list->GetWidth() > 0 ? m_list->GetWidth() : Measure().Width;
        if (x < 8 || x >= w - 8) return -1;
        int top = 8;
        for (int i = 0; i < int(m_items.size()); ++i) {
            const int h = m_items[i].separator ? 3 : 22;
            if (y >= top && y < top + h) return Selectable(m_items[i]) ? i : -1;
            top += h;
        }
        return -1;
    }

    POINT Menu::PositionAtCursor(POINT cursor, Size size, const RECT& workArea) {
        if (cursor.x + size.Width - 5 > workArea.right) cursor.x -= size.Width;
        if (cursor.y + size.Height > workArea.bottom) cursor.y -= size.Height - 5;
        cursor.x = std::max<LONG>(workArea.left, std::min<LONG>(cursor.x, workArea.right - size.Width));
        cursor.y = std::max<LONG>(workArea.top, std::min<LONG>(cursor.y, workArea.bottom - size.Height));
        return cursor;
    }

    bool Menu::Show(HWND owner, POINT point) {
        m_pendingCommand.reset();
        Close();
        const auto* host = Window::FromHandle(owner);
        const float scale = host ? host->GetScale() : 1.f;
        const auto logical = Measure();
        const Size size(int(std::lround(logical.Width * scale)), int(std::lround(logical.Height * scale)));
        MONITORINFO monitor{sizeof(monitor)};
        if (GetMonitorInfoW(MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST), &monitor))
            point = PositionAtCursor(point, size, monitor.rcWork);
        m_list->Reset();
        m_list->SetBounds(0, 0, logical.Width, logical.Height);
        return m_popup.Open(owner, {point.x, point.y, point.x + size.Width, point.y + size.Height}, m_list);
    }

    void Menu::Close() {
        m_popup.Close();
    }

    void Menu::Activate(int index) {
        if (index < 0 || index >= int(m_items.size()) || !Selectable(m_items[index])) return;
        m_pendingCommand = m_items[index].command;
        m_popup.RequestClose();
    }

} // namespace exui
