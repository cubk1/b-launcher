#pragma once

#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/value/Values.h"

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace SettingsScreen::detail {

    inline constexpr float SELECT_W = 180.0f;
    inline constexpr float WIDE_FIELD = 300.0f;
    inline constexpr float SIDE_W_MIN = 140.0f;
    inline constexpr float SIDE_W_MAX = 216.0f;
    inline constexpr float NAV_ITEM_H = 30.0f;
    inline constexpr float NAV_STEP = 32.0f;

    float sideWidth();

    inline float mainX() {
        return Page::left() + sideWidth() + 14.0f;
    }

    inline float mainW() {
        return Page::right() - mainX();
    }

    template <class Value, class Range>
    std::vector<std::pair<Value, std::string>> optionPairs(const Range& list) {
        std::vector<std::pair<Value, std::string>> out;
        out.reserve(list.size());
        for (const auto& item : list) {
            out.emplace_back(Value(item.value), item.label);
        }
        return out;
    }

    void select(const std::string& id, const std::shared_ptr<Choice>& choice, float rowY, bool blocked);
    void toggle(const std::string& id, std::function<bool()> read, std::function<void(bool)> write, float rowY,
                bool blocked);
    void textRow(const std::string& id, const char* label, std::function<std::string()> read,
                 std::function<void(const std::string&)> write, float rowY, bool blocked, const char* hint = nullptr);
    void cardPage(const std::string& id, int rows, bool covered, const std::function<void(float, bool)>& paint);
    void emptyState(int glyph, const std::string& text);

    void drawLaunch(bool covered);
    void drawOptions(bool covered);
    void drawKeys(bool covered);
    void drawPatch(bool covered);
    void drawFolders(bool covered);
    void drawJava(bool covered);

    void drawLook(bool covered);
    void drawWindow(bool covered);
    void drawHome(bool covered);
    void drawNetwork(bool covered);
    void drawAdvanced(bool covered);
    void drawFeatures(bool covered);
}
