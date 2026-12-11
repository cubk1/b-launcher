#pragma once

#include "ui/imgui/screens/home/XamlView.h"
#include "ui/imgui/panel/UiFont.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace Xaml {
    struct Document;
}

namespace XamlView::detail {

    inline constexpr float INF = std::numeric_limits<float>::infinity();
    inline constexpr float CARD_HEADER = 40.0f;
    inline constexpr float CARD_RADIUS = 12.0f;
    inline constexpr float TEXT_SIZE = 13.5f;
    inline constexpr float CONTROL_SIZE = 13.0f;
    inline constexpr float LINE_FACTOR = 1.38f;

    enum Align { STRETCH, START, CENTER, END };
    enum Stretch { NONE, FILL, UNIFORM, UNIFORM_FILL };

    enum class Kind {
        Stack,
        Wrap,
        Grid,
        Border,
        Card,
        Text,
        Flow,
        Image,
        Path,
        Line,
        Shape,
        Hint,
        Button,
        TextButton,
        IconTextButton,
        IconButton,
        ListItem,
        Loading,
        Code,
        Rule
    };

    struct Thickness {
        float l = 0.0f;
        float t = 0.0f;
        float r = 0.0f;
        float b = 0.0f;

        float h() const {
            return l + r;
        }

        float v() const {
            return t + b;
        }
    };

    struct Brush {
        int kind = 0;
        uint32_t argb = 0;
        int level = 0;
        uint32_t argb2 = 0;
        bool vertical = false;
        std::string image;
        int stretch = FILL;

        bool set() const {
            return kind != 0;
        }
    };

    struct Def {
        int type = 2;
        float value = 1.0f;
        float min = 0.0f;
        float max = INF;
    };

    struct Element;

    struct Token {
        size_t start = 0;
        size_t length = 0;
        float width = 0.0f;
        int type = 0;
    };

    struct Inline {
        std::string text;
        Brush color;
        float size = TEXT_SIZE;
        int family = UiFont::MEDIUM;
        bool underline = false;
        bool lineBreak = false;
        Element* element = nullptr;
        std::vector<Token> tokens;
        float tokenScale = -1.0f;
    };

    struct Piece {
        int run = -1;
        int line = 0;
        std::string text;
        float x = 0.0f;
        float top = 0.0f;
        float w = 0.0f;
        float h = 0.0f;
        Element* element = nullptr;
    };

    struct Rich {
        std::vector<Inline> runs;
        std::vector<std::unique_ptr<Element>> owned;
        Brush foreground;
        int align = 0;
        bool wrap = true;
        float lineHeight = 0.0f;
        float cachedWidth = -2.0f;
        float cachedScale = 0.0f;
        long long cachedGeneration = -1;
        std::vector<Piece> pieces;
        std::vector<float> lineWidths;
        float width = 0.0f;
        float height = 0.0f;
        float firstLine = 0.0f;
    };

    struct Block {
        int type = 0;
        Rich rich;
        Thickness margin;
        std::vector<std::vector<Block>> items;
        std::vector<float> itemTops;
        std::vector<float> markerYs;
        Thickness itemMargin;
        std::vector<Block> blocks;
        std::unique_ptr<Element> ui;
        Brush marker;
        float markerSize = TEXT_SIZE;
        int markerStyle = 1;
        float x = 0.0f;
        float y = 0.0f;
        float w = 0.0f;
        float h = 0.0f;
    };

    struct Element {
        Kind kind = Kind::Stack;
        std::string id;
        Thickness margin;
        Thickness padding;
        bool paddingSet = false;
        float width = NAN;
        float height = NAN;
        float minWidth = 0.0f;
        float minHeight = 0.0f;
        float maxWidth = INF;
        float maxHeight = INF;
        int hAlign = STRETCH;
        int vAlign = STRETCH;
        bool collapsed = false;
        bool hidden = false;
        float opacity = 1.0f;
        std::string toolTip;
        bool hitTest = true;
        int column = 0;
        int row = 0;
        int columnSpan = 1;
        int rowSpan = 1;
        std::vector<std::unique_ptr<Element>> children;

        bool horizontal = false;
        std::vector<Def> columns;
        std::vector<Def> rows;
        std::vector<float> colSizes;
        std::vector<float> rowSizes;
        Brush background;
        Brush borderBrush;
        Brush foreground;
        Thickness borderThickness;
        float corners[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float clipRadius = 0.0f;
        std::string title;
        bool canSwap = false;
        bool swapped = false;
        float open = 1.0f;
        float contentH = 0.0f;
        Rich rich;
        std::vector<Block> blocks;
        std::string source;
        std::string fallback;
        int stretch = UNIFORM;
        std::string data;
        float logoScale = 1.0f;
        Brush fill;
        Brush stroke;
        float strokeThickness = 1.0f;
        float x1 = 0.0f;
        float y1 = 0.0f;
        float x2 = 0.0f;
        float y2 = 0.0f;
        bool ellipse = false;
        bool groupBox = false;
        float radius = 0.0f;
        std::string text;
        std::string info;
        int theme = 0;
        std::vector<Action> actions;
        bool clickable = false;
        float fontSize = CONTROL_SIZE;
        bool block = false;
        std::vector<std::string> codeLines;
        float codeWidth = -1.0f;

        float desiredW = 0.0f;
        float desiredH = 0.0f;
        float x = 0.0f;
        float y = 0.0f;
        float w = 0.0f;
        float h = 0.0f;
    };

    inline char32_t nextCode(const std::string& text, size_t& i) {
        unsigned char c = (unsigned char) text[i];
        int extra = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : 0;
        char32_t code = extra == 0 ? c : extra == 1 ? (c & 0x1F) : extra == 2 ? (c & 0x0F) : (c & 0x07);
        i++;
        for (int k = 0; k < extra && i < text.size(); k++, i++) {
            code = (code << 6) | ((unsigned char) text[i] & 0x3F);
        }
        return code;
    }

    inline bool space(char32_t c) {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    }

    inline bool cjk(char32_t c) {
        return (c >= 0x2E80 && c <= 0x9FFF) || (c >= 0xF900 && c <= 0xFAFF) || (c >= 0xFE30 && c <= 0xFE4F) ||
                (c >= 0xFF00 && c <= 0xFFEF) || (c >= 0xAC00 && c <= 0xD7AF) || (c >= 0x20000 && c <= 0x2FFFF) ||
                (c >= 0x1F000 && c <= 0x1FAFF);
    }

    inline float lineHeightOf(float size, float custom) {
        return std::max(std::round(size * LINE_FACTOR), custom);
    }

    inline float cornerRadius(const Element& e) {
        return std::max({e.corners[0], e.corners[1], e.corners[2], e.corners[3]});
    }

    std::unique_ptr<Element> buildDocument(const Xaml::Document& parsed, const std::string& id, std::string& error);
    void measure(Element& e, float aw, float ah);
    void arrange(Element& e, float x, float y, float w, float h);
}
