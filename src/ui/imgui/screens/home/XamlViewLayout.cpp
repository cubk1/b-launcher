#include "ui/imgui/screens/home/XamlViewInternal.h"
#include "ui/imgui/screens/home/WebImages.h"
#include "ui/imgui/screens/shell/SvgPath.h"

#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiWidgets.h"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <utility>

namespace XamlView::detail {

    namespace {
        bool closing(char32_t c) {
            static const std::u32string_view marks = U"，。、；：？！）」』》〉】〕…,.;:?!)]}%";
            return marks.find(c) != std::u32string_view::npos;
        }

        void tokenize(Inline& run) {
            float scale = UiRender::uiScale;
            if (run.tokenScale == scale) {
                return;
            }
            run.tokens.clear();
            const std::string& text = run.text;
            size_t i = 0;
            while (i < text.size()) {
                Token token;
                token.start = i;
                char32_t c = nextCode(text, i);
                if (c == '\n') {
                    token.type = 2;
                } else if (space(c)) {
                    token.type = 1;
                    while (i < text.size() && (text[i] == ' ' || text[i] == '\t' || text[i] == '\r')) {
                        i++;
                    }
                } else {
                    if (!cjk(c)) {
                        while (i < text.size()) {
                            size_t j = i;
                            char32_t d = nextCode(text, j);
                            if (space(d) || cjk(d)) {
                                break;
                            }
                            i = j;
                        }
                    }
                    while (i < text.size()) {
                        size_t j = i;
                        char32_t d = nextCode(text, j);
                        if (!closing(d)) {
                            break;
                        }
                        i = j;
                    }
                }
                token.length = i - token.start;
                if (token.type != 2) {
                    token.width = UiFont::width(text.substr(token.start, token.length), run.family, run.size);
                }
                run.tokens.push_back(token);
            }
            run.tokenScale = scale;
        }

        void layoutRich(Rich& r, float maxWidth) {
            float scale = UiRender::uiScale;
            long long generation = WebImages::generation() + ((long long) UiFont::generation() << 40);
            if (r.cachedWidth == maxWidth && r.cachedScale == scale && r.cachedGeneration == generation) {
                return;
            }
            r.cachedWidth = maxWidth;
            r.cachedScale = scale;
            r.cachedGeneration = generation;

            struct Item {
                int run = -1;
                size_t start = 0;
                size_t length = 0;
                float w = 0.0f;
                float h = 0.0f;
                Element* element = nullptr;
            };
            struct Line {
                std::vector<Item> items;
                float width = 0.0f;
                float trailing = 0.0f;
                float emptySize = 0.0f;
            };
            std::vector<Line> lines(1);
            bool wrap = r.wrap && std::isfinite(maxWidth);
            bool soft = false;
            float defaultSize = TEXT_SIZE;
            for (const Inline& run : r.runs) {
                if (run.element == nullptr && !run.lineBreak) {
                    defaultSize = run.size;
                    break;
                }
            }
            auto newLine = [&](float size) {
                if (lines.back().items.empty()) {
                    lines.back().emptySize = size;
                }
                lines.emplace_back();
            };
            auto append = [&](int runIndex, size_t start, size_t count, float w) {
                Line& line = lines.back();
                if (!line.items.empty()) {
                    Item& last = line.items.back();
                    if (last.element == nullptr && last.run == runIndex && last.start + last.length == start) {
                        last.length += count;
                        last.w += w;
                        line.width += w;
                        return;
                    }
                }
                line.items.push_back(Item{runIndex, start, count, w, 0.0f, nullptr});
                line.width += w;
            };
            for (int ri = 0; ri < (int) r.runs.size(); ri++) {
                Inline& run = r.runs[ri];
                if (run.lineBreak) {
                    newLine(run.size);
                    soft = false;
                    continue;
                }
                if (run.element != nullptr) {
                    measure(*run.element, wrap ? maxWidth : INF, INF);
                    float w = run.element->desiredW;
                    if (wrap && lines.back().width > 0.0f && lines.back().width + w > maxWidth) {
                        newLine(run.size);
                    }
                    lines.back().items.push_back(Item{ri, 0, 0, w, run.element->desiredH, run.element});
                    lines.back().width += w;
                    lines.back().trailing = 0.0f;
                    soft = false;
                    continue;
                }
                tokenize(run);
                for (const Token& token : run.tokens) {
                    if (token.type == 2) {
                        newLine(run.size);
                        soft = false;
                        continue;
                    }
                    if (token.type == 1) {
                        if (soft && lines.back().items.empty()) {
                            continue;
                        }
                        append(ri, token.start, token.length, token.width);
                        lines.back().trailing += token.width;
                        continue;
                    }
                    if (wrap && lines.back().width - lines.back().trailing > 0.0f &&
                        lines.back().width + token.width > maxWidth) {
                        lines.back().width -= lines.back().trailing;
                        newLine(run.size);
                        soft = true;
                    }
                    if (wrap && token.width > maxWidth && lines.back().width <= 0.0f) {
                        size_t i = token.start;
                        size_t end = token.start + token.length;
                        while (i < end) {
                            size_t from = i;
                            nextCode(run.text, i);
                            float w = UiFont::width(run.text.substr(from, i - from), run.family, run.size);
                            if (lines.back().width > 0.0f && lines.back().width + w > maxWidth) {
                                newLine(run.size);
                            }
                            append(ri, from, i - from, w);
                        }
                    } else {
                        append(ri, token.start, token.length, token.width);
                    }
                    lines.back().trailing = 0.0f;
                    soft = false;
                }
            }

            r.pieces.clear();
            r.lineWidths.clear();
            r.width = 0.0f;
            float y = 0.0f;
            for (size_t li = 0; li < lines.size(); li++) {
                Line& line = lines[li];
                float textSize = 0.0f;
                for (const Item& item : line.items) {
                    if (item.element == nullptr) {
                        textSize = std::max(textSize, r.runs[item.run].size);
                    }
                }
                float shown = textSize > 0.0f ? textSize : (line.emptySize > 0.0f ? line.emptySize : defaultSize);
                float above = 0.0f;
                float below = 0.0f;
                auto textMetrics = [&](float size) {
                    float lh = lineHeightOf(size, r.lineHeight);
                    float a = (lh - size) * 0.5f + 0.85f * size;
                    above = std::max(above, a);
                    below = std::max(below, lh - a);
                };
                bool any = false;
                for (const Item& item : line.items) {
                    if (item.element == nullptr) {
                        textMetrics(r.runs[item.run].size);
                        any = true;
                    } else {
                        float a = item.h * 0.5f + 0.35f * shown;
                        above = std::max(above, a);
                        below = std::max(below, item.h - a);
                        any = true;
                    }
                }
                if (!any) {
                    textMetrics(shown);
                }
                float baseline = y + above;
                float cursor = 0.0f;
                for (const Item& item : line.items) {
                    Piece piece;
                    piece.run = item.run;
                    piece.line = (int) li;
                    piece.x = cursor;
                    piece.w = item.w;
                    if (item.element != nullptr) {
                        piece.element = item.element;
                        piece.h = item.h;
                        piece.top = baseline - 0.35f * shown - item.h * 0.5f;
                    } else {
                        const Inline& run = r.runs[item.run];
                        piece.text = run.text.substr(item.start, item.length);
                        piece.h = run.size;
                        piece.top = baseline - 0.85f * run.size;
                    }
                    cursor += item.w;
                    r.pieces.push_back(std::move(piece));
                }
                float width = std::max(0.0f, line.width - line.trailing);
                r.lineWidths.push_back(width);
                r.width = std::max(r.width, width);
                if (li == 0) {
                    r.firstLine = above + below;
                }
                y += above + below;
            }
            r.height = y;
        }

        float measureBlocks(std::vector<Block>& blocks, float width);

        const std::vector<Def>& gridDefinitions(const std::vector<Def>& definitions) {
            if (!definitions.empty()) return definitions;
            static const std::vector<Def> implicit{Def{}};
            return implicit;
        }

        void fitStars(const std::vector<Def>& definitions, std::vector<float>& sizes, float available) {
            if (!std::isfinite(available)) {
                return;
            }
            const auto& defs = gridDefinitions(definitions);
            std::vector<bool> settled(defs.size(), false);
            double remaining = available;
            for (size_t i = 0; i < defs.size(); i++) {
                if (defs[i].type != 2 || defs[i].value <= 0.0f) {
                    if (defs[i].type == 2) {
                        sizes[i] = defs[i].min;
                    }
                    remaining -= sizes[i];
                    settled[i] = true;
                }
            }
            for (size_t pass = 0; pass < defs.size(); pass++) {
                double weight = 0.0;
                for (size_t i = 0; i < defs.size(); i++) {
                    if (!settled[i]) {
                        weight += defs[i].value;
                    }
                }
                if (weight <= 0.0) {
                    break;
                }
                double total = 0.0;
                for (size_t i = 0; i < defs.size(); i++) {
                    if (!settled[i]) {
                        sizes[i] = (float) std::clamp(remaining / weight * defs[i].value,
                                (double) defs[i].min, (double) std::max(defs[i].min, defs[i].max));
                        total += sizes[i];
                    }
                }
                bool changed = false;
                double space = remaining;
                for (size_t i = 0; i < defs.size(); i++) {
                    if (settled[i]) {
                        continue;
                    }
                    double share = space / weight * defs[i].value;
                    // Only fix the bounds that remain binding after redistribution.
                    if ((total > space && share < sizes[i]) || (total < space && share > sizes[i])) {
                        settled[i] = true;
                        remaining -= sizes[i];
                        changed = true;
                    }
                }
                if (!changed) {
                    break;
                }
            }
        }

        void measureCore(Element& e, float iw, float ih, float& cw, float& ch) {
            cw = 0.0f;
            ch = 0.0f;
            switch (e.kind) {
                case Kind::Stack:
                    for (auto& child : e.children) {
                        if (e.horizontal) {
                            measure(*child, INF, ih);
                            cw += child->desiredW;
                            ch = std::max(ch, child->desiredH);
                        } else {
                            measure(*child, iw, INF);
                            cw = std::max(cw, child->desiredW);
                            ch += child->desiredH;
                        }
                    }
                    break;
                case Kind::Wrap: {
                    float lineW = 0.0f;
                    float lineH = 0.0f;
                    for (auto& child : e.children) {
                        measure(*child, iw, ih);
                        if (lineW > 0.0f && lineW + child->desiredW > iw) {
                            cw = std::max(cw, lineW);
                            ch += lineH;
                            lineW = 0.0f;
                            lineH = 0.0f;
                        }
                        lineW += child->desiredW;
                        lineH = std::max(lineH, child->desiredH);
                    }
                    cw = std::max(cw, lineW);
                    ch += lineH;
                    break;
                }
                case Kind::Grid: {
                    const auto& cols = gridDefinitions(e.columns);
                    const auto& rows = gridDefinitions(e.rows);
                    size_t n = cols.size();
                    size_t m = rows.size();
                    auto& colW = e.colSizes;
                    auto& rowH = e.rowSizes;
                    colW.assign(n, 0.0f);
                    rowH.assign(m, 0.0f);
                    float starTotal = 0.0f;
                    for (size_t j = 0; j < n; j++) {
                        if (cols[j].type == 0) {
                            colW[j] = std::clamp(cols[j].value, cols[j].min, std::max(cols[j].min, cols[j].max));
                        } else if (cols[j].type == 2) {
                            starTotal += cols[j].value;
                        }
                    }
                    bool stars = std::isfinite(iw) && starTotal > 0.0f;
                    for (auto& child : e.children) {
                        size_t col = (size_t) std::clamp(child->column, 0, (int) n - 1);
                        if (child->columnSpan == 1 && (cols[col].type == 1 || (cols[col].type == 2 && !stars))) {
                            measure(*child, INF, INF);
                            colW[col] = std::max(colW[col], std::max(cols[col].min, child->desiredW));
                        }
                    }
                    fitStars(cols, colW, iw);
                    for (size_t k = 0; k < m; k++) {
                        if (rows[k].type == 0) {
                            rowH[k] = std::clamp(rows[k].value, rows[k].min, std::max(rows[k].min, rows[k].max));
                        } else {
                            rowH[k] = rows[k].min;
                        }
                    }
                    for (auto& child : e.children) {
                        size_t col = (size_t) std::clamp(child->column, 0, (int) n - 1);
                        size_t row = (size_t) std::clamp(child->row, 0, (int) m - 1);
                        if (child->rowSpan != 1 ||
                            (rows[row].type != 1 && (rows[row].type != 2 || std::isfinite(ih)))) {
                            continue;
                        }
                        float cellW = 0.0f;
                        for (size_t j = col; j < std::min(n, col + (size_t) std::max(1, child->columnSpan)); j++) {
                            cellW += colW[j];
                        }
                        measure(*child, cellW, INF);
                        rowH[row] = std::clamp(child->desiredH, rowH[row], std::max(rowH[row], rows[row].max));
                    }
                    fitStars(rows, rowH, ih);
                    for (auto& child : e.children) {
                        size_t col = (size_t) std::clamp(child->column, 0, (int) n - 1);
                        size_t row = (size_t) std::clamp(child->row, 0, (int) m - 1);
                        if (child->rowSpan == 1 &&
                            (rows[row].type == 1 || (rows[row].type == 2 && !std::isfinite(ih)))) {
                            continue;
                        }
                        float cellW = 0.0f;
                        float cellH = 0.0f;
                        for (size_t j = col; j < std::min(n, col + (size_t) std::max(1, child->columnSpan)); j++) {
                            cellW += colW[j];
                        }
                        for (size_t k = row; k < std::min(m, row + (size_t) std::max(1, child->rowSpan)); k++) {
                            cellH += rowH[k];
                        }
                        measure(*child, cellW, cellH);
                    }
                    for (float w : colW) {
                        cw += w;
                    }
                    for (float h : rowH) {
                        ch += h;
                    }
                    break;
                }
                case Kind::Border: {
                    float bw = e.borderThickness.h() + e.padding.h();
                    float bh = e.borderThickness.v() + e.padding.v();
                    for (auto& child : e.children) {
                        measure(*child, std::max(0.0f, iw - bw), std::max(0.0f, ih - bh));
                        cw = std::max(cw, child->desiredW);
                        ch = std::max(ch, child->desiredH);
                    }
                    cw += bw;
                    ch += bh;
                    break;
                }
                case Kind::Card: {
                    float content = 0.0f;
                    for (auto& child : e.children) {
                        measure(*child, iw, INF);
                        cw = std::max(cw, child->desiredW);
                        content = std::max(content, child->desiredH);
                    }
                    float header = !e.title.empty() || e.canSwap ? CARD_HEADER : 0.0f;
                    e.contentH = std::max(content, header);
                    ch = header + (e.contentH - header) * e.open;
                    break;
                }
                case Kind::Text:
                    layoutRich(e.rich, iw - e.padding.h());
                    cw = e.rich.width + e.padding.h();
                    ch = e.rich.height + e.padding.v();
                    break;
                case Kind::Flow:
                    ch = measureBlocks(e.blocks, std::isfinite(iw) ? iw : 600.0f);
                    cw = std::isfinite(iw) ? iw : 600.0f;
                    break;
                case Kind::Image: {
                    const WebImages::Image& image = WebImages::get(e.source, e.fallback);
                    float nw = (float) image.width;
                    float nh = (float) image.height;
                    if (image.texture == 0 || nw <= 0.0f || nh <= 0.0f) {
                        if (e.stretch == UNIFORM_FILL && std::isfinite(iw) && std::isfinite(ih)) {
                            cw = iw;
                            ch = ih;
                        } else {
                            cw = std::isnan(e.width) ? (std::isnan(e.height) ? 0.0f : e.height) : e.width;
                            ch = std::isnan(e.height) ? (std::isnan(e.width) ? 0.0f : e.width) : e.height;
                        }
                        break;
                    }
                    switch (e.stretch) {
                        case NONE:
                            cw = nw;
                            ch = nh;
                            break;
                        case FILL:
                            cw = std::isfinite(iw) ? iw : nw;
                            ch = std::isfinite(ih) ? ih : nh;
                            break;
                        case UNIFORM_FILL:
                            if (std::isfinite(iw) && std::isfinite(ih)) {
                                cw = iw;
                                ch = ih;
                            } else if (std::isfinite(iw)) {
                                cw = iw;
                                ch = nh * iw / nw;
                            } else if (std::isfinite(ih)) {
                                cw = nw * ih / nh;
                                ch = ih;
                            } else {
                                cw = nw;
                                ch = nh;
                            }
                            break;
                        default: {
                            float s = std::min(iw / nw, ih / nh);
                            if (!std::isfinite(s)) {
                                s = 1.0f;
                            }
                            cw = nw * s;
                            ch = nh * s;
                            break;
                        }
                    }
                    break;
                }
                case Kind::Path: {
                    float bx = 0.0f;
                    float by = 0.0f;
                    float bw = 0.0f;
                    float bh = 0.0f;
                    if (SvgPath::bounds(e.data, bx, by, bw, bh)) {
                        cw = std::min(bw, std::isfinite(iw) ? iw : bw);
                        ch = std::min(bh, std::isfinite(ih) ? ih : bh);
                    }
                    break;
                }
                case Kind::Line:
                    if (e.stretch == FILL) {
                        cw = std::isfinite(iw) ? iw : std::fabs(e.x2 - e.x1);
                        ch = std::max(e.strokeThickness, std::fabs(e.y2 - e.y1));
                    } else {
                        cw = std::fabs(e.x2 - e.x1) + e.strokeThickness;
                        ch = std::fabs(e.y2 - e.y1) + e.strokeThickness;
                    }
                    break;
                case Kind::Shape: break;
                case Kind::Hint:
                    layoutRich(e.rich, iw - 28.0f);
                    cw = std::isfinite(iw) ? iw : e.rich.width + 28.0f;
                    ch = e.rich.height + 18.0f;
                    break;
                case Kind::Button: {
                    float textW = UiFont::width(e.text, UiFont::MEDIUM, e.fontSize);
                    cw = textW + (e.paddingSet ? e.padding.h() : 26.0f);
                    ch = 32.0f;
                    break;
                }
                case Kind::TextButton:
                    cw = UiFont::width(e.text, UiFont::MEDIUM, e.fontSize) + 4.0f;
                    ch = lineHeightOf(e.fontSize, 0.0f);
                    break;
                case Kind::IconTextButton: {
                    float icon = 13.0f;
                    cw = 8.0f + icon +
                            (e.text.empty() ? 0.0f : 6.0f + UiFont::width(e.text, UiFont::MEDIUM, e.fontSize)) + 10.0f;
                    ch = 28.0f;
                    break;
                }
                case Kind::IconButton:
                    cw = 24.0f;
                    ch = 24.0f;
                    break;
                case Kind::ListItem: {
                    float textW = UiFont::width(e.title, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                    if (!e.info.empty()) {
                        textW += 10.0f + UiFont::width(e.info, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                    }
                    cw = std::isfinite(iw) ? iw : (e.source.empty() ? 12.0f : 46.0f) + textW + 12.0f;
                    ch = 40.0f;
                    break;
                }
                case Kind::Loading:
                    cw = std::isfinite(iw) ? iw : 120.0f;
                    ch = e.text.empty() ? 40.0f : 64.0f;
                    break;
                case Kind::Code:
                    if (e.block) {
                        float inner = std::isfinite(iw) ? std::max(40.0f, iw - 32.0f) : 600.0f;
                        if (e.codeWidth != inner) {
                            e.codeWidth = inner;
                            e.codeLines.clear();
                            size_t start = 0;
                            while (start <= e.text.size()) {
                                size_t end = e.text.find('\n', start);
                                std::string line = e.text.substr(
                                        start, end == std::string::npos ? std::string::npos : end - start);
                                std::vector<std::string> wrapped = UiFont::wrap(line, UiFont::CODE, e.fontSize, inner);
                                if (wrapped.empty()) {
                                    wrapped.push_back(std::string());
                                }
                                e.codeLines.insert(e.codeLines.end(), wrapped.begin(), wrapped.end());
                                if (end == std::string::npos) {
                                    break;
                                }
                                start = end + 1;
                            }
                        }
                        cw = std::isfinite(iw) ? iw : inner + 32.0f;
                        ch = e.codeLines.size() * lineHeightOf(e.fontSize, 0.0f) + 20.0f;
                    } else {
                        cw = UiFont::width(e.text, UiFont::CODE, e.fontSize) + 8.0f;
                        ch = lineHeightOf(e.fontSize, 0.0f);
                    }
                    break;
                case Kind::Rule:
                    cw = std::isfinite(iw) ? iw : 0.0f;
                    ch = 1.0f;
                    break;
            }
        }

        void arrangeCore(Element& e) {
            switch (e.kind) {
                case Kind::Stack: {
                    float cursor = e.horizontal ? e.x : e.y;
                    for (auto& child : e.children) {
                        if (e.horizontal) {
                            arrange(*child, cursor, e.y, child->desiredW, e.h);
                            cursor += child->desiredW;
                        } else {
                            arrange(*child, e.x, cursor, e.w, child->desiredH);
                            cursor += child->desiredH;
                        }
                    }
                    break;
                }
                case Kind::Wrap: {
                    float cx = e.x;
                    float cy = e.y;
                    float lineH = 0.0f;
                    size_t lineStart = 0;
                    std::vector<std::pair<size_t, float>> rows;
                    for (size_t i = 0; i < e.children.size(); i++) {
                        Element& child = *e.children[i];
                        if (cx > e.x && cx + child.desiredW > e.x + e.w + 0.5f) {
                            rows.push_back({lineStart, lineH});
                            lineStart = i;
                            cx = e.x;
                            lineH = 0.0f;
                        }
                        cx += child.desiredW;
                        lineH = std::max(lineH, child.desiredH);
                    }
                    rows.push_back({lineStart, lineH});
                    size_t row = 0;
                    cx = e.x;
                    for (size_t i = 0; i < e.children.size(); i++) {
                        if (row + 1 < rows.size() && i == rows[row + 1].first) {
                            cy += rows[row].second;
                            row++;
                            cx = e.x;
                        }
                        Element& child = *e.children[i];
                        arrange(child, cx, cy, child.desiredW, rows[row].second);
                        cx += child.desiredW;
                    }
                    break;
                }
                case Kind::Grid: {
                    std::vector<float> colW = e.colSizes;
                    std::vector<float> rowH = e.rowSizes;
                    if (colW.empty()) {
                        colW.push_back(e.w);
                    }
                    if (rowH.empty()) {
                        rowH.push_back(e.h);
                    }
                    fitStars(e.columns, colW, e.w);
                    fitStars(e.rows, rowH, e.h);
                    std::vector<float> colX(colW.size() + 1, e.x);
                    for (size_t j = 0; j < colW.size(); j++) {
                        colX[j + 1] = colX[j] + colW[j];
                    }
                    std::vector<float> rowY(rowH.size() + 1, e.y);
                    for (size_t k = 0; k < rowH.size(); k++) {
                        rowY[k + 1] = rowY[k] + rowH[k];
                    }
                    for (auto& child : e.children) {
                        size_t col = (size_t) std::clamp(child->column, 0, (int) colW.size() - 1);
                        size_t row = (size_t) std::clamp(child->row, 0, (int) rowH.size() - 1);
                        size_t colEnd = std::min(colW.size(), col + (size_t) std::max(1, child->columnSpan));
                        size_t rowEnd = std::min(rowH.size(), row + (size_t) std::max(1, child->rowSpan));
                        arrange(*child, colX[col], rowY[row], colX[colEnd] - colX[col], rowY[rowEnd] - rowY[row]);
                    }
                    break;
                }
                case Kind::Border: {
                    float x = e.x + e.borderThickness.l + e.padding.l;
                    float y = e.y + e.borderThickness.t + e.padding.t;
                    float w = std::max(0.0f, e.w - e.borderThickness.h() - e.padding.h());
                    float h = std::max(0.0f, e.h - e.borderThickness.v() - e.padding.v());
                    float inner = std::max(0.0f, cornerRadius(e) - std::max(e.borderThickness.l, e.borderThickness.t));
                    for (auto& child : e.children) {
                        if (child->kind == Kind::Image) {
                            child->clipRadius = inner;
                        }
                        arrange(*child, x, y, w, h);
                    }
                    break;
                }
                case Kind::Card:
                    for (auto& child : e.children) {
                        if (child->kind == Kind::Border && std::fabs(child->margin.l) < 2.0f &&
                            std::fabs(child->margin.t) < 2.0f && std::fabs(child->margin.r) < 2.0f &&
                            std::fabs(child->margin.b) < 2.0f) {
                            for (float& corner : child->corners) {
                                corner = std::max(corner, CARD_RADIUS);
                            }
                        }
                        arrange(*child, e.x, e.y, e.w, std::max(child->desiredH, e.contentH));
                    }
                    break;
                default: break;
            }
        }

        float measureBlocks(std::vector<Block>& blocks, float width) {
            float y = 0.0f;
            float previous = 0.0f;
            bool first = true;
            for (Block& block : blocks) {
                y += first ? block.margin.t : std::max(previous, block.margin.t);
                block.y = y;
                block.x = block.margin.l;
                block.w = std::max(0.0f, width - block.margin.h());
                switch (block.type) {
                    case 0:
                        layoutRich(block.rich, block.w);
                        block.h = block.rich.height;
                        break;
                    case 1: {
                        float iy = 0.0f;
                        float last = 0.0f;
                        block.itemTops.assign(block.items.size(), 0.0f);
                        block.markerYs.assign(block.items.size(), 0.0f);
                        for (size_t i = 0; i < block.items.size(); i++) {
                            iy += i == 0 ? block.itemMargin.t : std::max(last, block.itemMargin.t);
                            block.itemTops[i] = iy;
                            float itemH = measureBlocks(block.items[i], block.w);
                            float marker = lineHeightOf(block.markerSize, 0.0f) * 0.5f;
                            if (!block.items[i].empty() && block.items[i].front().type == 0) {
                                marker = block.items[i].front().y + block.items[i].front().rich.firstLine * 0.5f;
                            }
                            block.markerYs[i] = iy + marker;
                            iy += itemH;
                            last = block.itemMargin.b;
                        }
                        block.h = iy + last;
                        break;
                    }
                    case 2:
                        if (block.ui) {
                            measure(*block.ui, block.w, INF);
                            block.h = block.ui->desiredH;
                        } else {
                            block.h = 0.0f;
                        }
                        break;
                    default: block.h = measureBlocks(block.blocks, block.w); break;
                }
                y += block.h;
                previous = block.margin.b;
                first = false;
            }
            return y + previous;
        }
    }

    void measure(Element& e, float aw, float ah) {
        if (e.collapsed) {
            e.desiredW = 0.0f;
            e.desiredH = 0.0f;
            return;
        }
        float maxW = std::max(e.minWidth, e.maxWidth);
        float maxH = std::max(e.minHeight, e.maxHeight);
        float iw = std::isnan(e.width) ? aw - e.margin.h() : e.width;
        float ih = std::isnan(e.height) ? ah - e.margin.v() : e.height;
        iw = std::max(0.0f, std::clamp(iw, e.minWidth, maxW));
        ih = std::max(0.0f, std::clamp(ih, e.minHeight, maxH));
        float cw = 0.0f;
        float ch = 0.0f;
        measureCore(e, iw, ih, cw, ch);
        float w = std::isnan(e.width) ? std::clamp(cw, e.minWidth, maxW) : e.width;
        float h = std::isnan(e.height) ? std::clamp(ch, e.minHeight, maxH) : e.height;
        e.desiredW = w + e.margin.h();
        e.desiredH = h + e.margin.v();
    }

    void arrange(Element& e, float sx, float sy, float sw, float sh) {
        if (e.collapsed) {
            e.x = sx;
            e.y = sy;
            e.w = 0.0f;
            e.h = 0.0f;
            return;
        }
        float aw = std::max(0.0f, sw - e.margin.h());
        float ah = std::max(0.0f, sh - e.margin.v());
        float dw = e.desiredW - e.margin.h();
        float dh = e.desiredH - e.margin.v();
        float maxW = std::max(e.minWidth, e.maxWidth);
        float maxH = std::max(e.minHeight, e.maxHeight);
        float w = !std::isnan(e.width) ? e.width : (e.hAlign == STRETCH ? aw : std::min(dw, aw));
        float h = !std::isnan(e.height) ? e.height : (e.vAlign == STRETCH ? ah : std::min(dh, ah));
        if (std::isnan(e.width) && e.hAlign != STRETCH && dw > aw) {
            w = dw;
        }
        if (std::isnan(e.height) && e.vAlign != STRETCH && dh > ah) {
            h = dh;
        }
        w = std::clamp(w, e.minWidth, maxW);
        h = std::clamp(h, e.minHeight, maxH);
        float x = sx + e.margin.l;
        float y = sy + e.margin.t;
        int ha = e.hAlign == STRETCH && w < aw ? CENTER : e.hAlign;
        int va = e.vAlign == STRETCH && h < ah ? CENTER : e.vAlign;
        if (ha == CENTER) {
            x += (aw - w) * 0.5f;
        } else if (ha == END) {
            x += aw - w;
        }
        if (va == CENTER) {
            y += (ah - h) * 0.5f;
        } else if (va == END) {
            y += ah - h;
        }
        e.x = x;
        e.y = y;
        e.w = w;
        e.h = h;
        arrangeCore(e);
    }
}
