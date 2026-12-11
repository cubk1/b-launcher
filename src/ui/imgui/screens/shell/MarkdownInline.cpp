#include "ui/imgui/screens/shell/MarkdownInternal.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Markdown::detail {

    namespace {
        struct InlineParser {
            Builder& out;
            const std::map<std::string, std::string>& refs;

            struct Node {
                Span span;
                bool delim = false;
                char mark = 0;
                int count = 0;
                int original = 0;
                bool canOpen = false;
                bool canClose = false;
            };

            struct InlineState {
                uint16_t html = 0;
                std::vector<std::pair<std::string, uint16_t>> htmlStack;
                int link = -1;
                int htmlLink = -1;
            };

            static constexpr int MAX_INLINE_DEPTH = 32;

            static bool isWord(char32_t c) {
                return c > 0x7F || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
            }

            static char32_t codeBefore(std::string_view text, size_t i) {
                if (i == 0) {
                    return ' ';
                }
                size_t start = i - 1;
                while (start > 0 && ((unsigned char) text[start] & 0xC0) == 0x80) {
                    start--;
                }
                return nextCode(text, start);
            }

            static char32_t codeAt(std::string_view text, size_t i) {
                if (i >= text.size()) {
                    return ' ';
                }
                return nextCode(text, i);
            }

            static bool spaceCode(char32_t c) {
                return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == 0xA0 || c == 0x3000;
            }

            static bool punctCode(char32_t c) {
                return (c < 0x80 && punct((char) c)) || (c >= 0x2000 && c <= 0x206F) || (c >= 0x3000 && c <= 0x303F) ||
                        (c >= 0xFF00 && c <= 0xFF0F) || (c >= 0xFF1A && c <= 0xFF20);
            }

            size_t findBracket(std::string_view text, size_t open) const {
                int depth = 0;
                for (size_t i = open; i < text.size(); i++) {
                    char c = text[i];
                    if (c == '\\') {
                        i++;
                        continue;
                    }
                    if (c == '`') {
                        size_t run = 0;
                        while (i + run < text.size() && text[i + run] == '`') {
                            run++;
                        }
                        size_t close = text.find(std::string(run, '`'), i + run);
                        if (close != std::string_view::npos) {
                            i = close + run - 1;
                            continue;
                        }
                        i += run - 1;
                        continue;
                    }
                    if (c == '[') {
                        depth++;
                    } else if (c == ']') {
                        depth--;
                        if (depth == 0) {
                            return i;
                        }
                    }
                }
                return std::string_view::npos;
            }

            bool destination(std::string_view text, size_t at, std::string& url, size_t& end) const {
                size_t i = at;
                if (i >= text.size() || text[i] != '(') {
                    return false;
                }
                i++;
                while (i < text.size() && space(text[i])) {
                    i++;
                }
                if (i < text.size() && text[i] == '<') {
                    size_t close = text.find('>', i);
                    if (close == std::string_view::npos) {
                        return false;
                    }
                    url = std::string(text.substr(i + 1, close - i - 1));
                    i = close + 1;
                } else {
                    int depth = 0;
                    size_t s = i;
                    while (i < text.size()) {
                        char c = text[i];
                        if (c == '\\' && i + 1 < text.size()) {
                            i += 2;
                            continue;
                        }
                        if (space(c)) {
                            break;
                        }
                        if (c == '(') {
                            depth++;
                        } else if (c == ')') {
                            if (depth == 0) {
                                break;
                            }
                            depth--;
                        }
                        i++;
                    }
                    url = std::string(text.substr(s, i - s));
                }
                while (i < text.size() && space(text[i])) {
                    i++;
                }
                if (i < text.size() && (text[i] == '"' || text[i] == '\'' || text[i] == '(')) {
                    char close = text[i] == '(' ? ')' : text[i];
                    size_t c = text.find(close, i + 1);
                    if (c == std::string_view::npos) {
                        return false;
                    }
                    i = c + 1;
                    while (i < text.size() && space(text[i])) {
                        i++;
                    }
                }
                if (i >= text.size() || text[i] != ')') {
                    return false;
                }
                end = i + 1;
                url = decode(url);
                return true;
            }

            bool reference(std::string_view text, size_t at, std::string_view label, std::string& url,
                           size_t& end) const {
                if (at < text.size() && text[at] == '[') {
                    size_t close = text.find(']', at + 1);
                    if (close != std::string_view::npos) {
                        std::string key = lower(trim(text.substr(at + 1, close - at - 1)));
                        if (key.empty()) {
                            key = lower(trim(label));
                        }
                        auto found = refs.find(key);
                        if (found != refs.end()) {
                            url = found->second;
                            end = close + 1;
                            return true;
                        }
                        return false;
                    }
                }
                auto found = refs.find(lower(trim(label)));
                if (found != refs.end()) {
                    url = found->second;
                    end = at;
                    return true;
                }
                return false;
            }

            static size_t bareUrl(std::string_view text, size_t i) {
                bool scheme = text.compare(i, 8, "https://") == 0 || text.compare(i, 7, "http://") == 0;
                bool www = text.compare(i, 4, "www.") == 0;
                if (!scheme && !www) {
                    return 0;
                }
                if (i > 0) {
                    char before = text[i - 1];
                    if (!space(before) && before != '(' && before != '*' && before != '_' && before != '~' &&
                        (unsigned char) before < 0x80) {
                        return 0;
                    }
                }
                size_t end = i;
                while (end < text.size() && !space(text[end]) && text[end] != '<' && (unsigned char) text[end] < 0x80) {
                    end++;
                }
                while (end > i) {
                    char c = text[end - 1];
                    if (c == '.' || c == ',' || c == ':' || c == ';' || c == '!' || c == '?' || c == '"' || c == '\'' ||
                        c == '*' || c == '_' || c == '~') {
                        end--;
                        continue;
                    }
                    if (c == ')') {
                        std::string_view part = text.substr(i, end - i);
                        if (std::count(part.begin(), part.end(), '(') < std::count(part.begin(), part.end(), ')')) {
                            end--;
                            continue;
                        }
                    }
                    break;
                }
                size_t minimum = scheme ? (text[i + 4] == 's' ? 9u : 8u) : 5u;
                return end - i >= minimum ? end - i : 0;
            }

            static void pushText(std::vector<Node>& nodes, std::string& buffer, const InlineState& state) {
                if (buffer.empty()) {
                    return;
                }
                Node node;
                node.span.text = buffer;
                node.span.style = state.html;
                node.span.link = state.htmlLink >= 0 ? state.htmlLink : state.link;
                nodes.push_back(std::move(node));
                buffer.clear();
            }

            void inlineHtml(const Tag& tag, std::vector<Node>& nodes, InlineState& state) {
                const std::string& name = tag.name;
                if (tag.closing) {
                    for (size_t k = state.htmlStack.size(); k-- > 0;) {
                        if (state.htmlStack[k].first == name) {
                            state.htmlStack.erase(state.htmlStack.begin() + (std::ptrdiff_t) k);
                            break;
                        }
                    }
                    state.html = 0;
                    for (const auto& entry : state.htmlStack) {
                        state.html |= entry.second;
                    }
                    if (name == "a") {
                        state.htmlLink = -1;
                    }
                    return;
                }
                if (name == "br") {
                    Node node;
                    node.span.kind = Span::Kind::Break;
                    nodes.push_back(std::move(node));
                    return;
                }
                if (name == "img") {
                    std::string src = tag.attr("src");
                    if (src.empty()) {
                        return;
                    }
                    if (src.rfind("//", 0) == 0) {
                        src = "https:" + src;
                    }
                    Node node;
                    node.span.kind = Span::Kind::Image;
                    node.span.src = src;
                    node.span.text = clean(tag.attr("alt"));
                    node.span.width = pixels(tag.attr("width"), node.span.percent);
                    float ignored = 0.0f;
                    node.span.height = pixels(tag.attr("height"), ignored);
                    node.span.style = state.html;
                    node.span.link = state.htmlLink >= 0 ? state.htmlLink : state.link;
                    nodes.push_back(std::move(node));
                    return;
                }
                if (name == "a") {
                    state.htmlLink = out.link(tag.attr("href"));
                    return;
                }
                if (isVoid(name) || tag.selfClosing) {
                    return;
                }
                uint16_t style = styleOf(tag);
                state.htmlStack.emplace_back(name, style);
                state.html |= style;
            }

            std::vector<Node> scan(std::string_view text, InlineState& state, int depth = 0) {
                std::vector<Node> nodes;
                if (depth >= MAX_INLINE_DEPTH) {
                    std::string plainText(text);
                    pushText(nodes, plainText, state);
                    return nodes;
                }
                std::string buffer;
                size_t i = 0;
                bool noGt = false;
                bool noCommentEnd = false;
                bool noBacktick = false;
                while (i < text.size()) {
                    char c = text[i];
                    if (c == '\\' && i + 1 < text.size()) {
                        if (text[i + 1] == '\n') {
                            pushText(nodes, buffer, state);
                            Node node;
                            node.span.kind = Span::Kind::Break;
                            nodes.push_back(std::move(node));
                            i += 2;
                            continue;
                        }
                        if (punct(text[i + 1])) {
                            buffer += text[i + 1];
                            i += 2;
                            continue;
                        }
                    }
                    if (c == '`') {
                        size_t run = 0;
                        while (i + run < text.size() && text[i + run] == '`') {
                            run++;
                        }
                        size_t close = i + run;
                        bool found = false;
                        if (!noBacktick) {
                            bool sawAnyBacktick = false;
                            while ((close = text.find('`', close)) != std::string_view::npos) {
                                sawAnyBacktick = true;
                                size_t other = 0;
                                while (close + other < text.size() && text[close + other] == '`') {
                                    other++;
                                }
                                if (other == run) {
                                    found = true;
                                    break;
                                }
                                close += other;
                            }
                            if (!sawAnyBacktick) {
                                noBacktick = true;
                            }
                        }
                        if (!found) {
                            buffer.append(run, '`');
                            i += run;
                            continue;
                        }
                        pushText(nodes, buffer, state);
                        std::string code(text.substr(i + run, close - i - run));
                        std::replace(code.begin(), code.end(), '\n', ' ');
                        if (code.size() >= 2 && code.front() == ' ' && code.back() == ' ' &&
                            code.find_first_not_of(' ') != std::string::npos) {
                            code = code.substr(1, code.size() - 2);
                        }
                        Node node;
                        node.span.text = clean(code);
                        node.span.style = (uint16_t) (state.html | CODE);
                        node.span.link = state.htmlLink >= 0 ? state.htmlLink : state.link;
                        nodes.push_back(std::move(node));
                        i = close + run;
                        continue;
                    }
                    if (c == '*' || c == '_' || c == '~') {
                        size_t run = 0;
                        while (i + run < text.size() && text[i + run] == c) {
                            run++;
                        }
                        if (c == '~' && run != 2) {
                            buffer.append(run, c);
                            i += run;
                            continue;
                        }
                        char32_t before = codeBefore(text, i);
                        char32_t after = codeAt(text, i + run);
                        bool left = !spaceCode(after) && (!punctCode(after) || spaceCode(before) || punctCode(before));
                        bool right = !spaceCode(before) && (!punctCode(before) || spaceCode(after) || punctCode(after));
                        pushText(nodes, buffer, state);
                        Node node;
                        node.delim = true;
                        node.mark = c;
                        node.count = (int) run;
                        node.original = (int) run;
                        if (c == '_') {
                            node.canOpen = left && (!right || punctCode(before));
                            node.canClose = right && (!left || punctCode(after));
                            if (isWord(before) && isWord(after) && before < 0x80 && after < 0x80) {
                                node.canOpen = node.canClose = false;
                            }
                        } else {
                            node.canOpen = left;
                            node.canClose = right;
                        }
                        node.span.style = state.html;
                        node.span.link = state.htmlLink >= 0 ? state.htmlLink : state.link;
                        nodes.push_back(std::move(node));
                        i += run;
                        continue;
                    }
                    if ((c == '!' && i + 1 < text.size() && text[i + 1] == '[') || c == '[') {
                        bool isImage = c == '!';
                        size_t open = isImage ? i + 1 : i;
                        size_t close = findBracket(text, open);
                        if (close != std::string_view::npos) {
                            std::string_view label = text.substr(open + 1, close - open - 1);
                            std::string url;
                            size_t end = 0;
                            bool ok = destination(text, close + 1, url, end);
                            if (!ok) {
                                ok = reference(text, close + 1, label, url, end);
                            }
                            if (ok) {
                                pushText(nodes, buffer, state);
                                if (isImage) {
                                    Node node;
                                    node.span.kind = Span::Kind::Image;
                                    node.span.src = url;
                                    InlineState inner;
                                    std::vector<Span> alt = resolve(scan(label, inner, depth + 1));
                                    node.span.text = plain(alt);
                                    node.span.style = state.html;
                                    node.span.link = state.htmlLink >= 0 ? state.htmlLink : state.link;
                                    nodes.push_back(std::move(node));
                                } else {
                                    InlineState inner = state;
                                    inner.htmlStack.clear();
                                    inner.link = out.link(url);
                                    inner.htmlLink = -1;
                                    for (Span& span : resolve(scan(label, inner, depth + 1))) {
                                        Node node;
                                        node.span = std::move(span);
                                        if (node.span.link < 0) {
                                            node.span.link = inner.link;
                                        }
                                        nodes.push_back(std::move(node));
                                    }
                                }
                                i = end;
                                continue;
                            }
                        }
                        buffer += c;
                        i++;
                        continue;
                    }
                    if (c == '<') {
                        if (!noGt) {
                            size_t close = text.find('>', i);
                            if (close == std::string_view::npos) {
                                noGt = true;
                            } else {
                                std::string_view inside = text.substr(i + 1, close - i - 1);
                                bool auto_ = inside.find(' ') == std::string_view::npos &&
                                        (inside.rfind("http://", 0) == 0 || inside.rfind("https://", 0) == 0 ||
                                         inside.rfind("mailto:", 0) == 0);
                                if (auto_) {
                                    pushText(nodes, buffer, state);
                                    Node node;
                                    node.span.text = std::string(inside);
                                    node.span.style = state.html;
                                    node.span.link = out.link(std::string(inside));
                                    nodes.push_back(std::move(node));
                                    i = close + 1;
                                    continue;
                                }
                            }
                        }
                        if (text.compare(i, 4, "<!--") == 0) {
                            if (noCommentEnd) {
                                i = text.size();
                                continue;
                            }
                            size_t end = text.find("-->", i + 4);
                            if (end == std::string_view::npos) {
                                noCommentEnd = true;
                                i = text.size();
                            } else {
                                i = end + 3;
                            }
                            continue;
                        }
                        if (!noGt) {
                            Tag tag;
                            size_t end = 0;
                            if (readTag(text, i, tag, end)) {
                                pushText(nodes, buffer, state);
                                inlineHtml(tag, nodes, state);
                                i = end;
                                continue;
                            }
                        }
                    }
                    if (c == '&') {
                        size_t end = 0;
                        if (entityAt(text, i, buffer, end)) {
                            i = end;
                            continue;
                        }
                    }
                    if (c == '\n') {
                        size_t spaces = 0;
                        while (spaces < buffer.size() && buffer[buffer.size() - 1 - spaces] == ' ') {
                            spaces++;
                        }
                        buffer.erase(buffer.size() - spaces);
                        if (spaces >= 2) {
                            pushText(nodes, buffer, state);
                            Node node;
                            node.span.kind = Span::Kind::Break;
                            nodes.push_back(std::move(node));
                        } else {
                            buffer += ' ';
                        }
                        i++;
                        while (i < text.size() && text[i] == ' ') {
                            i++;
                        }
                        continue;
                    }
                    if (state.link < 0 && state.htmlLink < 0 && (c == 'h' || c == 'w')) {
                        if (size_t length = bareUrl(text, i)) {
                            pushText(nodes, buffer, state);
                            std::string url(text.substr(i, length));
                            Node node;
                            node.span.text = url;
                            node.span.style = state.html;
                            node.span.link = out.link(url.rfind("www.", 0) == 0 ? "https://" + url : url);
                            nodes.push_back(std::move(node));
                            i += length;
                            continue;
                        }
                    }
                    buffer += c;
                    i++;
                }
                pushText(nodes, buffer, state);
                return nodes;
            }

            static std::vector<Span> resolve(std::vector<Node> nodes) {
                for (size_t c = 0; c < nodes.size(); c++) {
                    if (!nodes[c].delim || !nodes[c].canClose) {
                        continue;
                    }
                    while (nodes[c].count > 0) {
                        size_t found = SIZE_MAX;
                        for (size_t o = c; o-- > 0;) {
                            Node& opener = nodes[o];
                            if (!opener.delim || opener.mark != nodes[c].mark || !opener.canOpen || opener.count <= 0) {
                                continue;
                            }
                            if ((opener.canClose || nodes[c].canOpen) &&
                                (opener.original + nodes[c].original) % 3 == 0 &&
                                !(opener.original % 3 == 0 && nodes[c].original % 3 == 0)) {
                                continue;
                            }
                            found = o;
                            break;
                        }
                        if (found == SIZE_MAX) {
                            break;
                        }
                        Node& opener = nodes[found];
                        int use = nodes[c].mark == '~' ? 2 : (opener.count >= 2 && nodes[c].count >= 2 ? 2 : 1);
                        if (nodes[c].mark == '~' && (opener.count < 2 || nodes[c].count < 2)) {
                            break;
                        }
                        uint16_t style = nodes[c].mark == '~' ? STRIKE : use == 2 ? STRONG : EM;
                        for (size_t k = found + 1; k < c; k++) {
                            nodes[k].span.style |= style;
                            if (nodes[k].delim) {
                                nodes[k].canOpen = false;
                                nodes[k].canClose = false;
                            }
                        }
                        opener.count -= use;
                        nodes[c].count -= use;
                    }
                }
                std::vector<Span> result;
                for (Node& node : nodes) {
                    Span span = std::move(node.span);
                    if (node.delim) {
                        if (node.count <= 0) {
                            continue;
                        }
                        span.text = std::string((size_t) node.count, node.mark);
                    } else if (span.kind == Span::Kind::Text) {
                        span.text = clean(span.text);
                    }
                    if (span.kind == Span::Kind::Text && !result.empty() && result.back().kind == Span::Kind::Text &&
                        result.back().style == span.style && result.back().link == span.link) {
                        result.back().text += span.text;
                        continue;
                    }
                    result.push_back(std::move(span));
                }
                return result;
            }
        };
    }

    std::vector<Span> parseInlines(const std::string& text, Builder& out,
                                   const std::map<std::string, std::string>& refs) {
        InlineParser parser{out, refs};
        InlineParser::InlineState state;
        std::vector<Span> spans = InlineParser::resolve(parser.scan(text, state));
        while (!spans.empty() && spans.back().kind == Span::Kind::Text && !spans.back().text.empty() &&
               spans.back().text.back() == ' ') {
            spans.back().text.pop_back();
            if (spans.back().text.empty()) {
                spans.pop_back();
            }
        }
        return spans;
    }
}
