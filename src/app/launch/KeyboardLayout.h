#pragma once

#include <initializer_list>
#include <string_view>
#include <vector>

namespace KeyboardLayout {

    inline constexpr float WIDTH_UNITS = 23.0f;
    inline constexpr float HEIGHT_UNITS = 6.25f;

    struct Cap {
        const char* name;
        const char* label;
        const char* shortLabel;
        float x;
        float y;
        float w;
        float h;

        const char* compactLabel() const {
            return shortLabel != nullptr ? shortLabel : label;
        }
    };

    namespace detail {

        struct Item {
            const char* name;
            const char* label;
            const char* shortLabel;
            float w;
        };

        inline constexpr Item SPACER{nullptr, nullptr, nullptr, 1.0f};
        inline constexpr Item HALF{nullptr, nullptr, nullptr, 0.5f};

        inline void addRow(std::vector<Cap>& caps, float offsetX, float y, std::initializer_list<Item> items,
                           float h = 1.0f) {
            float x = offsetX;
            for (const Item& item : items) {
                if (item.name != nullptr) {
                    caps.push_back(Cap{item.name, item.label, item.shortLabel, x, y, item.w, h});
                }
                x += item.w;
            }
        }
    }

    inline const std::vector<Cap>& keys() {
        static const std::vector<Cap> all = [] {
            using detail::addRow;
            using detail::HALF;
            using detail::SPACER;

            std::vector<Cap> out;
            out.reserve(104);

            // Main block
            addRow(out, 0.0f, 0.0f,
                   {{"key.keyboard.escape", "Esc", nullptr, 1},
                    SPACER,
                    {"key.keyboard.f1", "F1", nullptr, 1},
                    {"key.keyboard.f2", "F2", nullptr, 1},
                    {"key.keyboard.f3", "F3", nullptr, 1},
                    {"key.keyboard.f4", "F4", nullptr, 1},
                    HALF,
                    {"key.keyboard.f5", "F5", nullptr, 1},
                    {"key.keyboard.f6", "F6", nullptr, 1},
                    {"key.keyboard.f7", "F7", nullptr, 1},
                    {"key.keyboard.f8", "F8", nullptr, 1},
                    HALF,
                    {"key.keyboard.f9", "F9", nullptr, 1},
                    {"key.keyboard.f10", "F10", nullptr, 1},
                    {"key.keyboard.f11", "F11", nullptr, 1},
                    {"key.keyboard.f12", "F12", nullptr, 1}});
            addRow(out, 0.0f, 1.25f,
                   {{"key.keyboard.grave.accent", "`", nullptr, 1},
                    {"key.keyboard.1", "1", nullptr, 1},
                    {"key.keyboard.2", "2", nullptr, 1},
                    {"key.keyboard.3", "3", nullptr, 1},
                    {"key.keyboard.4", "4", nullptr, 1},
                    {"key.keyboard.5", "5", nullptr, 1},
                    {"key.keyboard.6", "6", nullptr, 1},
                    {"key.keyboard.7", "7", nullptr, 1},
                    {"key.keyboard.8", "8", nullptr, 1},
                    {"key.keyboard.9", "9", nullptr, 1},
                    {"key.keyboard.0", "0", nullptr, 1},
                    {"key.keyboard.minus", "-", nullptr, 1},
                    {"key.keyboard.equal", "=", nullptr, 1},
                    {"key.keyboard.backspace", "Backspace", "Back", 2}});
            addRow(out, 0.0f, 2.25f,
                   {{"key.keyboard.tab", "Tab", nullptr, 1.5f},
                    {"key.keyboard.q", "Q", nullptr, 1},
                    {"key.keyboard.w", "W", nullptr, 1},
                    {"key.keyboard.e", "E", nullptr, 1},
                    {"key.keyboard.r", "R", nullptr, 1},
                    {"key.keyboard.t", "T", nullptr, 1},
                    {"key.keyboard.y", "Y", nullptr, 1},
                    {"key.keyboard.u", "U", nullptr, 1},
                    {"key.keyboard.i", "I", nullptr, 1},
                    {"key.keyboard.o", "O", nullptr, 1},
                    {"key.keyboard.p", "P", nullptr, 1},
                    {"key.keyboard.left.bracket", "[", nullptr, 1},
                    {"key.keyboard.right.bracket", "]", nullptr, 1},
                    {"key.keyboard.backslash", "\\", nullptr, 1.5f}});
            addRow(out, 0.0f, 3.25f,
                   {{"key.keyboard.caps.lock", "Caps Lock", "Caps", 1.75f},
                    {"key.keyboard.a", "A", nullptr, 1},
                    {"key.keyboard.s", "S", nullptr, 1},
                    {"key.keyboard.d", "D", nullptr, 1},
                    {"key.keyboard.f", "F", nullptr, 1},
                    {"key.keyboard.g", "G", nullptr, 1},
                    {"key.keyboard.h", "H", nullptr, 1},
                    {"key.keyboard.j", "J", nullptr, 1},
                    {"key.keyboard.k", "K", nullptr, 1},
                    {"key.keyboard.l", "L", nullptr, 1},
                    {"key.keyboard.semicolon", ";", nullptr, 1},
                    {"key.keyboard.apostrophe", "'", nullptr, 1},
                    {"key.keyboard.enter", "Enter", nullptr, 2.25f}});
            addRow(out, 0.0f, 4.25f,
                   {{"key.keyboard.left.shift", "Shift", nullptr, 2.25f},
                    {"key.keyboard.z", "Z", nullptr, 1},
                    {"key.keyboard.x", "X", nullptr, 1},
                    {"key.keyboard.c", "C", nullptr, 1},
                    {"key.keyboard.v", "V", nullptr, 1},
                    {"key.keyboard.b", "B", nullptr, 1},
                    {"key.keyboard.n", "N", nullptr, 1},
                    {"key.keyboard.m", "M", nullptr, 1},
                    {"key.keyboard.comma", ",", nullptr, 1},
                    {"key.keyboard.period", ".", nullptr, 1},
                    {"key.keyboard.slash", "/", nullptr, 1},
                    {"key.keyboard.right.shift", "Shift", nullptr, 2.75f}});
            addRow(out, 0.0f, 5.25f,
                   {{"key.keyboard.left.control", "Ctrl", nullptr, 1.25f},
                    {"key.keyboard.left.win", "Win", nullptr, 1.25f},
                    {"key.keyboard.left.alt", "Alt", nullptr, 1.25f},
                    {"key.keyboard.space", "", nullptr, 6.25f},
                    {"key.keyboard.right.alt", "Alt", nullptr, 1.25f},
                    {"key.keyboard.right.win", "Win", nullptr, 1.25f},
                    {"key.keyboard.menu", "Menu", nullptr, 1.25f},
                    {"key.keyboard.right.control", "Ctrl", nullptr, 1.25f}});

            // Navigation cluster
            constexpr float NAV_X = 15.5f;
            addRow(out, NAV_X, 0.0f,
                   {{"key.keyboard.print.screen", "PrtSc", "Prt", 1},
                    {"key.keyboard.scroll.lock", "ScrLk", "Scr", 1},
                    {"key.keyboard.pause", "Pause", "Pau", 1}});
            addRow(out, NAV_X, 1.25f,
                   {{"key.keyboard.insert", "Ins", nullptr, 1},
                    {"key.keyboard.home", "Home", nullptr, 1},
                    {"key.keyboard.page.up", "PgUp", nullptr, 1}});
            addRow(out, NAV_X, 2.25f,
                   {{"key.keyboard.delete", "Del", nullptr, 1},
                    {"key.keyboard.end", "End", nullptr, 1},
                    {"key.keyboard.page.down", "PgDn", nullptr, 1}});
            addRow(out, NAV_X, 4.25f, {SPACER, {"key.keyboard.up", "↑", nullptr, 1}, SPACER});
            addRow(out, NAV_X, 5.25f,
                   {{"key.keyboard.left", "←", nullptr, 1},
                    {"key.keyboard.down", "↓", nullptr, 1},
                    {"key.keyboard.right", "→", nullptr, 1}});

            // Numpad cluster
            constexpr float PAD_X = 19.0f;
            addRow(out, PAD_X, 1.25f,
                   {{"key.keyboard.num.lock", "Num", nullptr, 1},
                    {"key.keyboard.keypad.divide", "/", nullptr, 1},
                    {"key.keyboard.keypad.multiply", "*", nullptr, 1},
                    {"key.keyboard.keypad.subtract", "-", nullptr, 1}});
            addRow(out, PAD_X, 2.25f,
                   {{"key.keyboard.keypad.7", "7", nullptr, 1},
                    {"key.keyboard.keypad.8", "8", nullptr, 1},
                    {"key.keyboard.keypad.9", "9", nullptr, 1}});
            out.push_back(Cap{"key.keyboard.keypad.add", "+", nullptr, PAD_X + 3.0f, 2.25f, 1.0f, 2.0f});
            addRow(out, PAD_X, 3.25f,
                   {{"key.keyboard.keypad.4", "4", nullptr, 1},
                    {"key.keyboard.keypad.5", "5", nullptr, 1},
                    {"key.keyboard.keypad.6", "6", nullptr, 1}});
            addRow(out, PAD_X, 4.25f,
                   {{"key.keyboard.keypad.1", "1", nullptr, 1},
                    {"key.keyboard.keypad.2", "2", nullptr, 1},
                    {"key.keyboard.keypad.3", "3", nullptr, 1}});
            out.push_back(Cap{"key.keyboard.keypad.enter", "Enter", "Ent", PAD_X + 3.0f, 4.25f, 1.0f, 2.0f});
            addRow(out, PAD_X, 5.25f,
                   {{"key.keyboard.keypad.0", "0", nullptr, 2},
                    {"key.keyboard.keypad.decimal", ".", nullptr, 1}});
            return out;
        }();
        return all;
    }

    inline bool contains(std::string_view key) {
        for (const Cap& cap : keys()) {
            if (key == cap.name) {
                return true;
            }
        }
        return false;
    }
}
