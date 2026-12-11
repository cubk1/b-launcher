#include "ui/imgui/screens/shell/MarkdownInternal.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <list>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Markdown::detail {

    namespace {
        void appendUtf8(std::string& out, char32_t c) {
            if (c < 0x80) {
                out += (char) c;
            } else if (c < 0x800) {
                out += (char) (0xC0 | (c >> 6));
                out += (char) (0x80 | (c & 0x3F));
            } else if (c < 0x10000) {
                out += (char) (0xE0 | (c >> 12));
                out += (char) (0x80 | ((c >> 6) & 0x3F));
                out += (char) (0x80 | (c & 0x3F));
            } else {
                out += (char) (0xF0 | (c >> 18));
                out += (char) (0x80 | ((c >> 12) & 0x3F));
                out += (char) (0x80 | ((c >> 6) & 0x3F));
                out += (char) (0x80 | (c & 0x3F));
            }
        }

        const std::unordered_map<std::string, char32_t>& entities() {
            static const std::unordered_map<std::string, char32_t> table = {
                    {"amp", '&'},      {"lt", '<'},       {"gt", '>'},       {"quot", '"'},      {"apos", '\''},
                    {"nbsp", ' '},     {"ensp", ' '},     {"emsp", ' '},     {"thinsp", ' '},    {"copy", 0xA9},
                    {"reg", 0xAE},     {"trade", 0x2122}, {"mdash", 0x2014}, {"ndash", 0x2013},  {"hellip", 0x2026},
                    {"laquo", 0xAB},   {"raquo", 0xBB},   {"bull", 0x2022},  {"middot", 0xB7},   {"rarr", 0x2192},
                    {"larr", 0x2190},  {"uarr", 0x2191},  {"darr", 0x2193},  {"times", 0xD7},    {"deg", 0xB0},
                    {"plusmn", 0xB1},  {"para", 0xB6},    {"sect", 0xA7},    {"euro", 0x20AC},   {"pound", 0xA3},
                    {"yen", 0xA5},     {"cent", 0xA2},    {"lsquo", 0x2018}, {"rsquo", 0x2019},  {"ldquo", 0x201C},
                    {"rdquo", 0x201D}, {"frac12", 0xBD},  {"frac14", 0xBC},  {"hearts", 0x2665}, {"check", 0x2713},
                    {"star", 0x2606},  {"zwj", 0},        {"zwnj", 0},       {"shy", 0},         {"lrm", 0},
                    {"rlm", 0},        {"colon", ':'},    {"lpar", '('},     {"rpar", ')'},      {"lbrack", '['},
                    {"rbrack", ']'},   {"verbar", '|'},   {"ast", '*'},      {"num", '#'},       {"excl", '!'},
                    {"quest", '?'},    {"period", '.'},   {"comma", ','},    {"lowbar", '_'},    {"grave", '`'},
            };
            return table;
        }

        std::string collapse(std::string_view text) {
            std::string out;
            out.reserve(text.size());
            bool gap = false;
            for (char c : text) {
                if (space(c)) {
                    gap = true;
                    continue;
                }
                if (gap) {
                    out += ' ';
                    gap = false;
                }
                out += c;
            }
            if (gap) {
                out += ' ';
            }
            return out;
        }

        std::string styleValue(const std::string& style, const char* property) {
            std::string css = lower(style);
            size_t at = css.find(property);
            while (at != std::string::npos) {
                size_t colon = css.find(':', at);
                bool boundary = at == 0 || css[at - 1] == ';' || space(css[at - 1]);
                if (boundary && colon != std::string::npos &&
                    trim(std::string_view(css).substr(at + std::strlen(property), colon - at - std::strlen(property)))
                            .empty()) {
                    size_t stop = css.find(';', colon);
                    return std::string(trim(std::string_view(css).substr(
                            colon + 1, stop == std::string::npos ? std::string::npos : stop - colon - 1)));
                }
                at = css.find(property, at + 1);
            }
            return std::string();
        }

        Align alignOf(const Tag& tag, Align fallback) {
            std::string value = lower(tag.attr("align"));
            if (value.empty()) {
                value = styleValue(tag.attr("style"), "text-align");
            }
            if (value == "center" || value == "middle") {
                return Align::Center;
            }
            if (value == "right" || value == "end") {
                return Align::End;
            }
            if (value == "left" || value == "start" || value == "justify") {
                return Align::Start;
            }
            return fallback;
        }

        std::string videoUrl(std::string src) {
            if (src.rfind("//", 0) == 0) {
                src = "https:" + src;
            }
            for (const char* prefix : {"https://www.youtube.com/embed/", "https://youtube.com/embed/",
                                       "https://www.youtube-nocookie.com/embed/", "http://www.youtube.com/embed/"}) {
                if (src.rfind(prefix, 0) == 0) {
                    std::string id = src.substr(std::strlen(prefix));
                    id = id.substr(0, id.find_first_of("?&#/"));
                    return "https://www.youtube.com/watch?v=" + id;
                }
            }
            return src;
        }

        bool isKnownInline(const std::string& name) {
            static const std::set<std::string> names = {
                    "a",        "b",       "strong",  "i",     "em",     "cite",   "var",      "s",          "del",
                    "strike",   "u",       "ins",     "code",  "tt",     "samp",   "kbd",      "sup",        "sub",
                    "small",    "span",    "font",    "abbr",  "mark",   "label",  "picture",  "big",        "q",
                    "time",     "img",     "br",      "wbr",   "source", "video",  "iframe",   "embed",      "audio",
                    "object",   "track",   "head",    "title", "meta",   "link",   "thead",    "tbody",      "tfoot",
                    "tr",       "td",      "th",      "table", "ul",     "ol",     "li",       "blockquote", "pre",
                    "hr",       "details", "summary", "h1",    "h2",     "h3",     "h4",       "h5",         "h6",
                    "colgroup", "col",     "svg",     "path",  "g",      "button", "input",    "nobr",       "bdi",
                    "bdo",      "dfn",     "data",    "ruby",  "rt",     "rp",     "noscript", "style",      "script"};
            return names.count(name) != 0;
        }
    }

    char32_t nextCode(std::string_view text, size_t& i) {
        unsigned char c = (unsigned char) text[i++];
        if (c < 0x80) {
            return c;
        }
        int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        char32_t code = extra == 3 ? c & 0x07 : extra == 2 ? c & 0x0F : c & 0x1F;
        for (int k = 0; k < extra && i < text.size(); k++) {
            unsigned char d = (unsigned char) text[i];
            if ((d & 0xC0) != 0x80) {
                break;
            }
            code = (code << 6) | (d & 0x3F);
            i++;
        }
        return extra == 0 ? 0xFFFD : code;
    }

    std::string lower(std::string_view text) {
        std::string out(text);
        for (char& c : out) {
            if (c >= 'A' && c <= 'Z') {
                c = (char) (c - 'A' + 'a');
            }
        }
        return out;
    }

    bool space(char c) {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
    }

    bool punct(char c) {
        return (c >= '!' && c <= '/') || (c >= ':' && c <= '@') || (c >= '[' && c <= '`') || (c >= '{' && c <= '~');
    }

    std::string_view trim(std::string_view text) {
        while (!text.empty() && space(text.front())) {
            text.remove_prefix(1);
        }
        while (!text.empty() && space(text.back())) {
            text.remove_suffix(1);
        }
        return text;
    }

    bool entityAt(std::string_view text, size_t i, std::string& out, size_t& end) {
        size_t semi = text.find(';', i + 1);
        if (semi == std::string_view::npos || semi - i > 12 || semi == i + 1) {
            return false;
        }
        std::string_view name = text.substr(i + 1, semi - i - 1);
        char32_t code = 0;
        if (name[0] == '#') {
            bool hex = name.size() > 1 && (name[1] == 'x' || name[1] == 'X');
            std::string digits(name.substr(hex ? 2 : 1));
            if (digits.empty()) {
                return false;
            }
            char* stop = nullptr;
            unsigned long value = std::strtoul(digits.c_str(), &stop, hex ? 16 : 10);
            if (*stop != '\0' || value > 0x10FFFF) {
                return false;
            }
            code = value == 0 ? 0xFFFD : (char32_t) value;
        } else {
            auto found = entities().find(std::string(name));
            if (found == entities().end()) {
                return false;
            }
            code = found->second;
        }
        if (code != 0) {
            appendUtf8(out, code);
        }
        end = semi + 1;
        return true;
    }

    std::string decode(std::string_view text) {
        std::string out;
        out.reserve(text.size());
        for (size_t i = 0; i < text.size();) {
            size_t end = 0;
            if (text[i] == '&' && entityAt(text, i, out, end)) {
                i = end;
                continue;
            }
            out += text[i++];
        }
        return out;
    }

    std::string clean(std::string_view text) {
        std::string out;
        out.reserve(text.size());
        size_t i = 0;
        bool dropped = false;
        while (i < text.size()) {
            size_t from = i;
            char32_t code = nextCode(text, i);
            if (code > 0xFFFF || code == 0xFE0F || code == 0xFE0E || code == 0x200D || code == 0x20E3 ||
                (code >= 0x2600 && code <= 0x27BF && code != 0x2713 && code != 0x2714 && code != 0x2715 &&
                 code != 0x2717 && code != 0x2605 && code != 0x2606 && code != 0x2665)) {
                dropped = true;
                continue;
            }
            if (dropped && code == ' ' && (out.empty() || out.back() == ' ')) {
                dropped = false;
                continue;
            }
            dropped = false;
            out.append(text, from, i - from);
        }
        return out;
    }

    bool readTag(std::string_view text, size_t at, Tag& tag, size_t& end) {
        size_t i = at + 1;
        if (i < text.size() && text[i] == '/') {
            tag.closing = true;
            i++;
        }
        size_t nameStart = i;
        if (i >= text.size() || !((text[i] >= 'a' && text[i] <= 'z') || (text[i] >= 'A' && text[i] <= 'Z'))) {
            return false;
        }
        while (i < text.size() && (std::isalnum((unsigned char) text[i]) || text[i] == '-' || text[i] == ':')) {
            i++;
        }
        tag.name = lower(text.substr(nameStart, i - nameStart));
        while (i < text.size()) {
            while (i < text.size() && space(text[i])) {
                i++;
            }
            if (i >= text.size()) {
                return false;
            }
            if (text[i] == '>') {
                end = i + 1;
                return true;
            }
            if (text[i] == '/' && i + 1 < text.size() && text[i + 1] == '>') {
                tag.selfClosing = true;
                end = i + 2;
                return true;
            }
            if (text[i] == '<') {
                return false;
            }
            size_t keyStart = i;
            while (i < text.size() && !space(text[i]) && text[i] != '=' && text[i] != '>' &&
                   !(text[i] == '/' && i + 1 < text.size() && text[i + 1] == '>')) {
                i++;
            }
            std::string key = lower(text.substr(keyStart, i - keyStart));
            while (i < text.size() && space(text[i])) {
                i++;
            }
            std::string value;
            if (i < text.size() && text[i] == '=') {
                i++;
                while (i < text.size() && space(text[i])) {
                    i++;
                }
                if (i < text.size() && (text[i] == '"' || text[i] == '\'')) {
                    char quote = text[i++];
                    size_t close = text.find(quote, i);
                    if (close == std::string_view::npos) {
                        return false;
                    }
                    value = decode(text.substr(i, close - i));
                    i = close + 1;
                } else {
                    size_t valueStart = i;
                    while (i < text.size() && !space(text[i]) && text[i] != '>') {
                        i++;
                    }
                    value = decode(text.substr(valueStart, i - valueStart));
                }
            }
            if (key.empty()) {
                i++;
                continue;
            }
            tag.attrs.emplace_back(std::move(key), std::move(value));
        }
        return false;
    }

    float pixels(const std::string& value, float& percent) {
        std::string_view v = trim(value);
        if (v.empty()) {
            return 0.0f;
        }
        char* stop = nullptr;
        std::string copy(v);
        float number = std::strtof(copy.c_str(), &stop);
        if (stop == copy.c_str() || number <= 0.0f) {
            return 0.0f;
        }
        if (*stop == '%') {
            percent = std::min(number, 100.0f);
            return 0.0f;
        }
        return number;
    }

    bool isVoid(const std::string& name) {
        static const std::set<std::string> names = {"area",  "base", "br",   "col",   "embed",  "hr",    "img",
                                                    "input", "link", "meta", "param", "source", "track", "wbr"};
        return names.count(name) != 0;
    }

    bool isContainer(const std::string& name) {
        static const std::set<std::string> names = {
                "div",    "center",     "p",       "section", "article", "header", "footer", "main",
                "figure", "figcaption", "aside",   "nav",     "address", "dl",     "dd",     "dt",
                "form",   "fieldset",   "caption", "body",    "html",    "hgroup"};
        return names.count(name) != 0;
    }

    uint16_t styleOf(const Tag& tag) {
        const std::string& n = tag.name;
        if (n == "b" || n == "strong") {
            return STRONG;
        }
        if (n == "i" || n == "em" || n == "cite" || n == "var" || n == "dfn") {
            return EM;
        }
        if (n == "s" || n == "del" || n == "strike") {
            return STRIKE;
        }
        if (n == "u" || n == "ins") {
            return UNDERLINE;
        }
        if (n == "code" || n == "tt" || n == "samp") {
            return CODE;
        }
        if (n == "kbd") {
            return KBD;
        }
        if (n == "sup" || n == "sub" || n == "small") {
            return SMALL;
        }
        if (n == "span" || n == "div" || n == "p") {
            std::string cls = lower(tag.attr("class"));
            if (cls.find("spoiler") != std::string::npos) {
                return SPOILER;
            }
            std::string weight = styleValue(tag.attr("style"), "font-weight");
            if (weight == "bold" || weight == "bolder" || weight == "700" || weight == "800" || weight == "900") {
                return STRONG;
            }
            if (styleValue(tag.attr("style"), "font-style") == "italic") {
                return EM;
            }
        }
        return 0;
    }

    Builder::Builder(Doc& target) : doc(target) {}

    int Builder::link(const std::string& url) {
        std::string_view value = trim(url);
        if (value.empty()) {
            return -1;
        }
        doc.links.emplace_back(value);
        return (int) doc.links.size() - 1;
    }

    void Builder::block(Block&& b) {
        para = nullptr;
        container().push_back(std::move(b));
    }

    Block& Builder::push(Block&& b) {
        para = nullptr;
        std::list<Block>* into = nullptr;
        if (b.kind == Block::Kind::Item) {
            for (size_t i = frames.size(); i-- > 0;) {
                if (frames[i].block == nullptr || frames[i].cell || frames[i].summary) {
                    continue;
                }
                if (frames[i].block->kind == Block::Kind::List) {
                    into = &frames[i].block->children;
                }
                break;
            }
        }
        if (into == nullptr) {
            into = &container();
        }
        into->push_back(std::move(b));
        Frame frame;
        frame.block = &into->back();
        frames.push_back(frame);
        return into->back();
    }

    size_t Builder::depth() const {
        return frames.size();
    }

    void Builder::popTo(size_t size) {
        while (frames.size() > size) {
            if (frames.back().block != nullptr && !frames.back().cell && !frames.back().summary) {
                para = nullptr;
            }
            frames.pop_back();
        }
    }

    void Builder::html(std::string_view raw) {
        size_t i = 0;
        while (i < raw.size()) {
            if (raw[i] == '<') {
                if (raw.compare(i, 4, "<!--") == 0) {
                    size_t close = raw.find("-->", i + 4);
                    i = close == std::string_view::npos ? raw.size() : close + 3;
                    continue;
                }
                if (raw.compare(i, 2, "<!") == 0 || raw.compare(i, 2, "<?") == 0) {
                    size_t close = raw.find('>', i);
                    i = close == std::string_view::npos ? raw.size() : close + 1;
                    continue;
                }
                Tag tag;
                size_t end = 0;
                if (readTag(raw, i, tag, end)) {
                    i = end;
                    if (tag.closing) {
                        close(tag.name);
                        continue;
                    }
                    if (tag.name == "script" || tag.name == "style" || tag.name == "svg" || tag.name == "noscript" ||
                        tag.name == "head" || tag.name == "title") {
                        if (!tag.selfClosing) {
                            size_t close = findClose(raw, i, tag.name);
                            i = close;
                        }
                        continue;
                    }
                    if (tag.name == "pre") {
                        size_t close = findClose(raw, i, "pre");
                        size_t contentEnd = raw.rfind("</", close);
                        std::string_view inner = raw.substr(
                                i, (contentEnd == std::string_view::npos || contentEnd < i ? close : contentEnd) - i);
                        i = close;
                        preBlock(inner);
                        continue;
                    }
                    open(tag);
                    continue;
                }
            }
            size_t next = raw.find('<', i + 1);
            if (next == std::string_view::npos) {
                next = raw.size();
            }
            text(raw.substr(i, next - i));
            i = next;
        }
    }

    void Builder::finish() {
        tidy(doc.blocks);
    }

    bool Builder::holds(const Block* b) {
        return b->kind == Block::Kind::Container || b->kind == Block::Kind::Quote || b->kind == Block::Kind::Item ||
                b->kind == Block::Kind::Details;
    }

    std::list<Block>& Builder::container() {
        for (size_t i = frames.size(); i-- > 0;) {
            Block* b = frames[i].block;
            if (b == nullptr || frames[i].cell || frames[i].summary) {
                continue;
            }
            if (holds(b)) {
                return b->children;
            }
            if (b->kind == Block::Kind::List) {
                Block item;
                item.kind = Block::Kind::Item;
                b->children.push_back(std::move(item));
                Frame frame;
                frame.tag = "li";
                frame.block = &b->children.back();
                frames.insert(frames.begin() + (std::ptrdiff_t) i + 1, frame);
                return b->children.back().children;
            }
        }
        return doc.blocks;
    }

    std::vector<Span>* Builder::inlineTarget(bool create) {
        for (size_t i = frames.size(); i-- > 0;) {
            Frame& frame = frames[i];
            if (frame.cell && frame.block != nullptr) {
                if (frame.block->rows.empty() || frame.block->rows.back().empty()) {
                    return nullptr;
                }
                return &frame.block->rows.back().back();
            }
            if (frame.summary && frame.block != nullptr) {
                return &frame.block->spans;
            }
            if (frame.block == nullptr) {
                continue;
            }
            if (frame.block->kind == Block::Kind::Heading) {
                return &frame.block->spans;
            }
            if (frame.block->kind == Block::Kind::Table) {
                return nullptr;
            }
            if (frame.block->kind == Block::Kind::List && !create) {
                return nullptr;
            }
            if (holds(frame.block) || frame.block->kind == Block::Kind::List) {
                break;
            }
        }
        std::list<Block>& into = container();
        if (para != nullptr && paraIn == &into && !into.empty() && &into.back() == para) {
            return &para->spans;
        }
        if (!create) {
            return nullptr;
        }
        Block paragraph;
        paragraph.kind = Block::Kind::Paragraph;
        into.push_back(std::move(paragraph));
        para = &into.back();
        paraIn = &into;
        return &para->spans;
    }

    uint16_t Builder::currentStyle() const {
        uint16_t style = 0;
        for (const Frame& frame : frames) {
            style |= frame.style;
        }
        return style;
    }

    int Builder::currentLink() const {
        for (size_t i = frames.size(); i-- > 0;) {
            if (frames[i].link >= 0) {
                return frames[i].link;
            }
        }
        return -1;
    }

    Block* Builder::openBlock(Block::Kind kind) {
        for (size_t i = frames.size(); i-- > 0;) {
            if (frames[i].block != nullptr && frames[i].block->kind == kind && !frames[i].cell &&
                !frames[i].summary) {
                return frames[i].block;
            }
        }
        return nullptr;
    }

    bool Builder::inCell() const {
        for (size_t i = frames.size(); i-- > 0;) {
            if (frames[i].cell) {
                return true;
            }
            if (frames[i].block != nullptr && frames[i].block->kind == Block::Kind::Table) {
                return false;
            }
        }
        return false;
    }

    size_t Builder::findClose(std::string_view raw, size_t from, const std::string& name) {
        std::string low = lower(raw.substr(from));
        size_t at = low.find("</" + name);
        if (at == std::string::npos) {
            return raw.size();
        }
        size_t end = raw.find('>', from + at);
        return end == std::string_view::npos ? raw.size() : end + 1;
    }

    void Builder::preBlock(std::string_view inner) {
        std::string out;
        for (size_t i = 0; i < inner.size();) {
            if (inner[i] == '<') {
                Tag tag;
                size_t end = 0;
                if (readTag(inner, i, tag, end)) {
                    if (tag.name == "br") {
                        out += '\n';
                    }
                    i = end;
                    continue;
                }
            }
            out += inner[i++];
        }
        std::string text = decode(out);
        while (!text.empty() && text.front() == '\n') {
            text.erase(text.begin());
        }
        while (!text.empty() && (text.back() == '\n' || text.back() == ' ')) {
            text.pop_back();
        }
        if (inCell()) {
            std::vector<Span>* target = inlineTarget(true);
            if (target != nullptr) {
                Span span;
                span.text = clean(collapse(text));
                span.style = CODE;
                target->push_back(std::move(span));
            }
            return;
        }
        Block code;
        code.kind = Block::Kind::Code;
        code.text = text;
        block(std::move(code));
    }

    void Builder::text(std::string_view raw) {
        std::string value = collapse(decode(raw));
        if (value.empty()) {
            return;
        }
        bool whitespace = value == " ";
        std::vector<Span>* target = inlineTarget(!whitespace);
        if (target == nullptr) {
            return;
        }
        if (target->empty() || target->back().kind == Span::Kind::Break) {
            while (!value.empty() && value.front() == ' ') {
                value.erase(value.begin());
            }
            if (value.empty()) {
                return;
            }
        }
        Span span;
        span.text = clean(value);
        span.style = currentStyle();
        span.link = currentLink();
        target->push_back(std::move(span));
    }

    void Builder::breakLine() {
        std::vector<Span>* target = inlineTarget(true);
        if (target == nullptr) {
            return;
        }
        Span span;
        span.kind = Span::Kind::Break;
        target->push_back(std::move(span));
    }

    void Builder::image(const Tag& tag) {
        std::string src = tag.attr("src");
        if (src.empty()) {
            src = tag.attr("data-src");
        }
        if (src.empty()) {
            return;
        }
        if (src.rfind("//", 0) == 0) {
            src = "https:" + src;
        }
        Span span;
        span.kind = Span::Kind::Image;
        span.src = src;
        span.text = clean(tag.attr("alt"));
        span.width = pixels(tag.attr("width"), span.percent);
        float ignored = 0.0f;
        span.height = pixels(tag.attr("height"), ignored);
        std::string cssWidth = styleValue(tag.attr("style"), "width");
        if (span.width <= 0.0f && span.percent <= 0.0f && !cssWidth.empty()) {
            span.width = pixels(cssWidth, span.percent);
        }
        span.style = currentStyle();
        span.link = currentLink();
        std::vector<Span>* target = inlineTarget(true);
        if (target != nullptr) {
            target->push_back(std::move(span));
        }
    }

    void Builder::video(const std::string& src) {
        if (src.empty()) {
            return;
        }
        Block b;
        b.kind = Block::Kind::Video;
        b.url = videoUrl(src);
        block(std::move(b));
    }

    void Builder::closeUntilBelow(const char* name, Block::Kind stop) {
        for (size_t i = frames.size(); i-- > 0;) {
            if (frames[i].block != nullptr && frames[i].block->kind == stop && frames[i].tag != name) {
                return;
            }
            if (frames[i].tag == name) {
                popTo(i);
                return;
            }
        }
    }

    void Builder::open(const Tag& tag) {
        const std::string& name = tag.name;
        if (!isKnownInline(name) && !isContainer(name) && unknown.insert(name).second) {
            doc.unknownTags.push_back(name);
        }
        if (name == "br" || name == "wbr") {
            if (name == "br") {
                breakLine();
            }
            return;
        }
        if (name == "img") {
            image(tag);
            return;
        }
        if (name == "hr") {
            if (!inCell()) {
                Block rule;
                rule.kind = Block::Kind::Rule;
                block(std::move(rule));
            }
            return;
        }
        if (name == "iframe" || name == "embed") {
            video(tag.attr("src"));
            if (name == "iframe" && !tag.selfClosing) {
                pushTransparent(name);
            }
            return;
        }
        if (name == "video") {
            std::string src = tag.attr("src");
            if (!src.empty()) {
                video(src);
            }
            if (!tag.selfClosing) {
                Frame frame;
                frame.tag = name;
                frame.header = !src.empty();
                frames.push_back(frame);
            }
            return;
        }
        if (name == "source") {
            if (!frames.empty() && frames.back().tag == "video" && !frames.back().header) {
                frames.back().header = true;
                video(tag.attr("src"));
            }
            return;
        }
        if (isVoid(name)) {
            return;
        }
        if (tag.selfClosing) {
            return;
        }
        bool blockLevel = isContainer(name) || name == "ul" || name == "ol" || name == "table" ||
                name == "blockquote" || name == "details" ||
                (name.size() == 2 && name[0] == 'h' && name[1] >= '1' && name[1] <= '6');
        if (blockLevel && !frames.empty() && frames.back().tag == "p") {
            popTo(frames.size() - 1);
        }
        if (inCell() &&
            (isContainer(name) || name == "ul" || name == "ol" || name == "li" || name == "blockquote" ||
             (name.size() == 2 && name[0] == 'h' && name[1] >= '1' && name[1] <= '6'))) {
            std::vector<Span>* target = inlineTarget(false);
            if (target != nullptr && !target->empty() && target->back().kind != Span::Kind::Break) {
                Span span;
                span.kind = Span::Kind::Break;
                target->push_back(std::move(span));
            }
            pushTransparent(name, styleOf(tag));
            return;
        }
        if (isContainer(name)) {
            Block b;
            b.kind = Block::Kind::Container;
            b.align = alignOf(tag, name == "center" ? Align::Center : Align::Start);
            b.open = name == "p";
            push(std::move(b));
            frames.back().tag = name;
            frames.back().style = styleOf(tag);
            return;
        }
        if (name.size() == 2 && name[0] == 'h' && name[1] >= '1' && name[1] <= '6') {
            Block b;
            b.kind = Block::Kind::Heading;
            b.level = name[1] - '0';
            b.align = alignOf(tag, Align::Start);
            push(std::move(b));
            frames.back().tag = name;
            return;
        }
        if (name == "ul" || name == "ol") {
            Block b;
            b.kind = Block::Kind::List;
            b.ordered = name == "ol";
            std::string start = tag.attr("start");
            b.start = start.empty() ? 1 : std::max(0, std::atoi(start.c_str()));
            push(std::move(b));
            frames.back().tag = name;
            return;
        }
        if (name == "li") {
            closeUntilBelow("li", Block::Kind::List);
            Block* list = openBlock(Block::Kind::List);
            if (list == nullptr) {
                Block b;
                b.kind = Block::Kind::List;
                push(std::move(b));
                frames.back().tag = "ul";
                list = frames.back().block;
            }
            while (!frames.empty() && frames.back().block != list) {
                frames.pop_back();
            }
            Block item;
            item.kind = Block::Kind::Item;
            list->children.push_back(std::move(item));
            Frame frame;
            frame.tag = "li";
            frame.block = &list->children.back();
            frames.push_back(frame);
            para = nullptr;
            return;
        }
        if (name == "blockquote") {
            Block b;
            b.kind = Block::Kind::Quote;
            push(std::move(b));
            frames.back().tag = name;
            return;
        }
        if (name == "details") {
            Block b;
            b.kind = Block::Kind::Details;
            b.open = false;
            for (const auto& attr : tag.attrs) {
                if (attr.first == "open") {
                    b.open = true;
                }
            }
            push(std::move(b));
            frames.back().tag = name;
            return;
        }
        if (name == "summary") {
            Block* details = openBlock(Block::Kind::Details);
            Frame frame;
            frame.tag = name;
            frame.block = details;
            frame.summary = details != nullptr;
            frames.push_back(frame);
            return;
        }
        if (name == "table") {
            Block b;
            b.kind = Block::Kind::Table;
            b.align = alignOf(tag, Align::Start);
            push(std::move(b));
            frames.back().tag = name;
            return;
        }
        if (name == "thead" || name == "tbody" || name == "tfoot") {
            Frame frame;
            frame.tag = name;
            frame.header = name == "thead";
            frames.push_back(frame);
            return;
        }
        if (name == "tr") {
            closeUntilBelow("tr", Block::Kind::Table);
            Block* table = openBlock(Block::Kind::Table);
            if (table != nullptr) {
                table->rows.emplace_back();
            }
            pushTransparent(name);
            return;
        }
        if (name == "td" || name == "th") {
            closeUntilBelow("td", Block::Kind::Table);
            closeUntilBelow("th", Block::Kind::Table);
            Block* table = openBlock(Block::Kind::Table);
            if (table == nullptr) {
                pushTransparent(name);
                return;
            }
            if (table->rows.empty()) {
                table->rows.emplace_back();
            }
            table->rows.back().emplace_back();
            bool header = name == "th";
            for (const Frame& frame : frames) {
                header = header || frame.header;
            }
            if (header && (int) table->rows.size() == table->headerRows + 1) {
                table->headerRows = (int) table->rows.size();
            }
            size_t column = table->rows.back().size() - 1;
            if (table->columns.size() <= column) {
                table->columns.resize(column + 1, Align::Start);
            }
            Align align = alignOf(tag, Align::Start);
            if (align != Align::Start) {
                table->columns[column] = align;
            }
            Frame frame;
            frame.tag = name;
            frame.block = table;
            frame.cell = true;
            frame.style = header ? STRONG : 0;
            frames.push_back(frame);
            return;
        }
        Frame frame;
        frame.tag = name;
        frame.style = styleOf(tag);
        if (name == "a") {
            frame.link = link(tag.attr("href"));
        }
        frames.push_back(frame);
    }

    void Builder::pushTransparent(const std::string& name, uint16_t style) {
        Frame frame;
        frame.tag = name;
        frame.style = style;
        frames.push_back(frame);
    }

    void Builder::close(const std::string& name) {
        for (size_t i = frames.size(); i-- > 0;) {
            if (frames[i].tag == name) {
                popTo(i);
                return;
            }
        }
    }

    bool Builder::visible(const std::vector<Span>& spans) {
        for (const Span& span : spans) {
            if (span.kind == Span::Kind::Image) {
                return true;
            }
            if (span.kind == Span::Kind::Text && !trim(span.text).empty()) {
                return true;
            }
        }
        return false;
    }

    void Builder::tidySpans(std::vector<Span>& spans) {
        while (!spans.empty() && spans.back().kind == Span::Kind::Break) {
            spans.pop_back();
        }
        while (!spans.empty() && spans.front().kind == Span::Kind::Break) {
            spans.erase(spans.begin());
        }
        if (!spans.empty() && spans.back().kind == Span::Kind::Text) {
            std::string& text = spans.back().text;
            while (!text.empty() && text.back() == ' ') {
                text.pop_back();
            }
        }
        std::vector<Span> merged;
        for (Span& span : spans) {
            if (span.kind == Span::Kind::Text && span.text.empty()) {
                continue;
            }
            if (!merged.empty() && span.kind == Span::Kind::Text && merged.back().kind == Span::Kind::Text &&
                merged.back().style == span.style && merged.back().link == span.link) {
                merged.back().text += span.text;
                continue;
            }
            merged.push_back(std::move(span));
        }
        spans = std::move(merged);
    }

    void Builder::tidy(std::list<Block>& blocks) {
        for (auto it = blocks.begin(); it != blocks.end();) {
            Block& b = *it;
            tidy(b.children);
            tidySpans(b.spans);
            for (auto& row : b.rows) {
                for (auto& cell : row) {
                    tidySpans(cell);
                }
            }
            bool empty = false;
            switch (b.kind) {
                case Block::Kind::Paragraph: empty = !visible(b.spans); break;
                case Block::Kind::Heading: empty = !visible(b.spans); break;
                case Block::Kind::Container:
                case Block::Kind::Quote:
                case Block::Kind::List: empty = b.children.empty(); break;
                case Block::Kind::Table: empty = b.rows.empty(); break;
                default: break;
            }
            if (empty) {
                it = blocks.erase(it);
                continue;
            }
            ++it;
        }
    }
}
