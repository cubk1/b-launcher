#include "ui/exui/widgets/KeyBoard.h"
#include "app/launch/KeyboardLayout.h"
#include "ui/exui/widgets/Label.h"
#include <core/base/i18n.hpp>
#include <algorithm>
#include <cmath>
#include <string>

namespace exui {
    namespace {
        struct Cap {
            const char* name;
            std::wstring label;
            I18n::key_id labelKey;
            float x, y, w, h;
        };

        std::wstring capLabel(const Cap& cap) {
            return cap.labelKey ? I18n::trw(cap.labelKey) : cap.label;
        }

        std::wstring widenUtf8(const char* text) {
            if (text == nullptr || *text == '\0') return {};
            int len = MultiByteToWideChar(CP_UTF8, 0, text, -1, nullptr, 0);
            if (len <= 1) return {};
            std::wstring out((size_t) (len - 1), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, text, -1, out.data(), len);
            return out;
        }

        const std::vector<Cap>& keyboard() {
            static const std::vector<Cap> all = [] {
                std::vector<Cap> out;
                const auto& layout = KeyboardLayout::keys();
                out.reserve(layout.size());
                for (const KeyboardLayout::Cap& cap : layout) {
                    out.push_back(Cap{cap.name, widenUtf8(cap.compactLabel()), {}, cap.x, cap.y, cap.w, cap.h});
                }
                return out;
            }();
            return all;
        }

        const char* vkKeyName(UINT vk) {
            if (vk >= '0' && vk <= '9') {
                static const char* const DIGITS[] = {"key.keyboard.0", "key.keyboard.1", "key.keyboard.2",
                                                     "key.keyboard.3", "key.keyboard.4", "key.keyboard.5",
                                                     "key.keyboard.6", "key.keyboard.7", "key.keyboard.8",
                                                     "key.keyboard.9"};
                return DIGITS[vk - '0'];
            }
            if (vk >= 'A' && vk <= 'Z') {
                static const char* const LETTERS[] = {
                        "key.keyboard.a", "key.keyboard.b", "key.keyboard.c", "key.keyboard.d", "key.keyboard.e",
                        "key.keyboard.f", "key.keyboard.g", "key.keyboard.h", "key.keyboard.i", "key.keyboard.j",
                        "key.keyboard.k", "key.keyboard.l", "key.keyboard.m", "key.keyboard.n", "key.keyboard.o",
                        "key.keyboard.p", "key.keyboard.q", "key.keyboard.r", "key.keyboard.s", "key.keyboard.t",
                        "key.keyboard.u", "key.keyboard.v", "key.keyboard.w", "key.keyboard.x", "key.keyboard.y",
                        "key.keyboard.z"};
                return LETTERS[vk - 'A'];
            }
            if (vk >= VK_F1 && vk <= VK_F12) {
                static const char* const FKEYS[] = {"key.keyboard.f1",  "key.keyboard.f2",  "key.keyboard.f3",
                                                    "key.keyboard.f4",  "key.keyboard.f5",  "key.keyboard.f6",
                                                    "key.keyboard.f7",  "key.keyboard.f8",  "key.keyboard.f9",
                                                    "key.keyboard.f10", "key.keyboard.f11", "key.keyboard.f12"};
                return FKEYS[vk - VK_F1];
            }
            if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) {
                static const char* const NUMS[] = {"key.keyboard.keypad.0", "key.keyboard.keypad.1",
                                                   "key.keyboard.keypad.2", "key.keyboard.keypad.3",
                                                   "key.keyboard.keypad.4", "key.keyboard.keypad.5",
                                                   "key.keyboard.keypad.6", "key.keyboard.keypad.7",
                                                   "key.keyboard.keypad.8", "key.keyboard.keypad.9"};
                return NUMS[vk - VK_NUMPAD0];
            }
            switch (vk) {
                case VK_ESCAPE: return "key.keyboard.escape";
                case VK_OEM_3: return "key.keyboard.grave.accent";
                case VK_OEM_MINUS: return "key.keyboard.minus";
                case VK_OEM_PLUS: return "key.keyboard.equal";
                case VK_BACK: return "key.keyboard.backspace";
                case VK_TAB: return "key.keyboard.tab";
                case VK_OEM_4: return "key.keyboard.left.bracket";
                case VK_OEM_6: return "key.keyboard.right.bracket";
                case VK_OEM_5: return "key.keyboard.backslash";
                case VK_CAPITAL: return "key.keyboard.caps.lock";
                case VK_OEM_1: return "key.keyboard.semicolon";
                case VK_OEM_7: return "key.keyboard.apostrophe";
                case VK_RETURN: return "key.keyboard.enter";
                case VK_LSHIFT: return "key.keyboard.left.shift";
                case VK_OEM_COMMA: return "key.keyboard.comma";
                case VK_OEM_PERIOD: return "key.keyboard.period";
                case VK_OEM_2: return "key.keyboard.slash";
                case VK_RSHIFT: return "key.keyboard.right.shift";
                case VK_LCONTROL: return "key.keyboard.left.control";
                case VK_LWIN: return "key.keyboard.left.win";
                case VK_LMENU: return "key.keyboard.left.alt";
                case VK_SPACE: return "key.keyboard.space";
                case VK_RMENU: return "key.keyboard.right.alt";
                case VK_RWIN: return "key.keyboard.right.win";
                case VK_APPS: return "key.keyboard.menu";
                case VK_RCONTROL: return "key.keyboard.right.control";
                case VK_SNAPSHOT: return "key.keyboard.print.screen";
                case VK_SCROLL: return "key.keyboard.scroll.lock";
                case VK_PAUSE: return "key.keyboard.pause";
                case VK_INSERT: return "key.keyboard.insert";
                case VK_HOME: return "key.keyboard.home";
                case VK_PRIOR: return "key.keyboard.page.up";
                case VK_DELETE: return "key.keyboard.delete";
                case VK_END: return "key.keyboard.end";
                case VK_NEXT: return "key.keyboard.page.down";
                case VK_UP: return "key.keyboard.up";
                case VK_LEFT: return "key.keyboard.left";
                case VK_DOWN: return "key.keyboard.down";
                case VK_RIGHT: return "key.keyboard.right";
                case VK_NUMLOCK: return "key.keyboard.num.lock";
                case VK_DIVIDE: return "key.keyboard.keypad.divide";
                case VK_MULTIPLY: return "key.keyboard.keypad.multiply";
                case VK_SUBTRACT: return "key.keyboard.keypad.subtract";
                case VK_ADD: return "key.keyboard.keypad.add";
                case VK_DECIMAL: return "key.keyboard.keypad.decimal";
                default: return nullptr;
            }
        }

        const std::vector<Cap>& caps(bool mouse) {
            static const std::vector<Cap> buttons = {
                    {"key.mouse.left", {}, I18n::key("ui.settings.keys.mouse_left_short"), 1, 0, 2, 2.5f},
                    {"key.mouse.right", {}, I18n::key("ui.settings.keys.mouse_right_short"), 3.5f, 0, 2, 2.5f},
                    {"key.mouse.middle", {}, I18n::key("ui.exui.keyboard.mouse_middle_short"), 2.7f, 0.5f, 1.1f, 1.4f},
                    {"key.mouse.4", {}, I18n::key("ui.exui.keyboard.mouse_4_short"), 0, 2.8f, 1.6f, 1},
                    {"key.mouse.5", {}, I18n::key("ui.exui.keyboard.mouse_5_short"), 0, 4, 1.6f, 1},
            };
            return mouse ? buttons : keyboard();
        }

        Gdiplus::RectF bounds(const Widget& board, const Cap& cap, bool mouse) {
            float units = mouse ? 6.5f : KeyboardLayout::WIDTH_UNITS;
            float unit = std::max(
                    1.0f, std::min((board.GetWidth() - 12) / units,
                                   (board.GetHeight() - 8) / KeyboardLayout::HEIGHT_UNITS));
            float x = (board.GetWidth() - units * unit) / 2;
            return {x + cap.x * unit + 1.5f, 4 + cap.y * unit + 1.5f, cap.w * unit - 3, cap.h * unit - 3};
        }
    }

    KeyBoard::KeyBoard() { SetTabStop(true); }

    void KeyBoard::SetMouse(bool value) {
        if (mouse == value) return;
        mouse = value;
        hovered = pressed = -1;
        SetTooltipText(L"");
        Invalidate();
    }

    void KeyBoard::SetKeys(std::map<std::string, int> value, std::string key) {
        if (counts == value && selected == key) return;
        counts = std::move(value);
        selected = std::move(key);
        if (hovered >= 0 && hovered < (int) caps(mouse).size()) {
            const auto& cap = caps(mouse)[hovered];
            std::wstring tip = TooltipForKey ? TooltipForKey(cap.name) : std::wstring();
            SetTooltipText(tip.empty() ? capLabel(cap) : tip);
        }
        Invalidate();
    }

    std::string KeyBoard::KeyOf(UINT vk, LPARAM flags) {
        bool extended = (flags & (1 << 24)) != 0;
        if (vk == VK_SHIFT) vk = ((flags >> 16) & 0xff) == 0x36 ? VK_RSHIFT : VK_LSHIFT;
        if (vk == VK_CONTROL) vk = extended ? VK_RCONTROL : VK_LCONTROL;
        if (vk == VK_MENU) vk = extended ? VK_RMENU : VK_LMENU;
        if (vk == VK_RETURN && extended) return "key.keyboard.keypad.enter";
        if (!extended) {
            switch (vk) {
                case VK_INSERT: vk = VK_NUMPAD0; break;
                case VK_END: vk = VK_NUMPAD1; break;
                case VK_DOWN: vk = VK_NUMPAD2; break;
                case VK_NEXT: vk = VK_NUMPAD3; break;
                case VK_LEFT: vk = VK_NUMPAD4; break;
                case VK_CLEAR: vk = VK_NUMPAD5; break;
                case VK_RIGHT: vk = VK_NUMPAD6; break;
                case VK_HOME: vk = VK_NUMPAD7; break;
                case VK_UP: vk = VK_NUMPAD8; break;
                case VK_PRIOR: vk = VK_NUMPAD9; break;
                case VK_DELETE: vk = VK_DECIMAL; break;
            }
        }
        if (const char* name = vkKeyName(vk)) return name;
        if (vk >= VK_F13 && vk <= VK_F24) return "key.keyboard.f" + std::to_string(vk - VK_F1 + 1);
        return {};
    }

    void KeyBoard::OnPaint(Gdiplus::Graphics& g) {
        using namespace Gdiplus;
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        auto font = widget_detail::MakeFont(*this, FontStyleRegular);
        if (!font) return;
        StringFormat format(StringFormat::GenericTypographic());
        format.SetFormatFlags(format.GetFormatFlags() | StringFormatFlagsNoWrap);
        format.SetAlignment(StringAlignmentCenter);
        format.SetLineAlignment(StringAlignmentCenter);
        format.SetTrimming(StringTrimmingEllipsisCharacter);
        const auto& keys = caps(mouse);
        if (mouse) {
            auto body = bounds(*this, {"", L"", {}, 1, 0, 4.5f, 6}, true);
            FillRoundedRect(g, body, 25, 0xA0DFEAF0);
            DrawRoundedRect(g, body, 25, 0x70005070);
        }
        for (size_t i = 0; i < keys.size(); ++i) {
            const auto& key = keys[i];
            auto box = bounds(*this, key, mouse);
            auto found = counts.find(key.name);
            int count = found == counts.end() ? 0 : found->second;
            bool chosen = selected == key.name, hover = hovered == (int) i;
            ARGB fill = chosen ? 0xED9CD7F4 : count < 0 ? 0xE8F1BBBB : count > 0 ? 0xC4C3E8F7 : 0xB8F2F5F7;
            FillRoundedRect(g, {box.X, box.Y + 2, box.Width, box.Height}, 3, 0x55003350);
            FillRoundedRect(g, box, 3, fill);
            if (hover || pressed == (int) i) FillRoundedRect(g, box, 3, pressed == (int) i ? 0x500078BA : 0x70FFFFFF);
            DrawRoundedRect(g, box, 3, chosen ? 0xFF0078B0 : hover ? 0xC00078B0 : 0x70003048);
            SolidBrush ink(Color(0xE6203542));
            const std::wstring label = capLabel(key);
            g.DrawString(label.c_str(), -1, font.get(), box, &format, &ink);
            if (count != 0) {
                SolidBrush dot(Color(count < 0 ? 0xFFB52C28 : 0xFF1680AA));
                g.FillEllipse(&dot, box.GetRight() - 5, box.GetBottom() - 5, 2.5f, 2.5f);
            }
        }
    }

    int KeyBoard::Hit(int x, int y) const {
        const auto& keys = caps(mouse);
        for (int i = (int) keys.size() - 1; i >= 0; --i)
            if (bounds(*this, keys[i], mouse).Contains((float) x, (float) y)) return i;
        return -1;
    }
    bool KeyBoard::OnMouseMove(int x, int y, UINT) {
        int key = Hit(x, y);
        if (hovered != key) {
            hovered = key;
            if (key >= 0) {
                const auto& cap = caps(mouse)[key];
                std::wstring tip = TooltipForKey ? TooltipForKey(cap.name) : std::wstring();
                SetTooltipText(tip.empty() ? capLabel(cap) : tip);
            } else {
                SetTooltipText(std::wstring());
            }
            Invalidate();
        }
        return true;
    }
    bool KeyBoard::OnMouseDown(int x, int y, UINT button) {
        if (button != VK_LBUTTON) return false;
        pressed = Hit(x, y);
        Invalidate();
        return true;
    }
    bool KeyBoard::OnMouseUp(int x, int y, UINT button) {
        if (button != VK_LBUTTON) return false;
        int key = pressed;
        pressed = -1;
        Invalidate();
        if (key >= 0 && key == Hit(x, y) && OnPick) {
            auto pick = OnPick;
            std::string name = caps(mouse)[key].name;
            pick(name);
        }
        return true;
    }
    void KeyBoard::OnMouseLeave() { hovered = -1; Invalidate(); }
    void KeyBoard::OnMouseCancel() { pressed = -1; Invalidate(); }
}
