#include "ui/imgui/screens/home/Xaml.h"

#include <core/base/i18n.hpp>

#include <algorithm>
#include <cstdint>

namespace Xaml {

    namespace {
        const size_t MAX_DEPTH = 256;
        const size_t MAX_ENTITY = 32;

        bool isSpace(char c) {
            return c == ' ' || c == '\t' || c == '\n' || c == '\r';
        }

        bool isNameChar(char c) {
            unsigned char u = static_cast<unsigned char>(c);
            return (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') || u == '_' || u == '-' ||
                    u == '.' || u == ':' || u >= 0x80;
        }

        bool isEntityChar(char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '#';
        }

        int digitValue(char c, bool hex) {
            if (c >= '0' && c <= '9') {
                return c - '0';
            }
            if (hex && c >= 'a' && c <= 'f') {
                return c - 'a' + 10;
            }
            if (hex && c >= 'A' && c <= 'F') {
                return c - 'A' + 10;
            }
            return -1;
        }

        void appendUtf8(std::string& out, uint32_t code) {
            if (code == 0 || (code >= 0xD800 && code <= 0xDFFF) || code > 0x10FFFF) {
                code = 0xFFFD;
            }
            if (code < 0x80) {
                out.push_back(static_cast<char>(code));
            } else if (code < 0x800) {
                out.push_back(static_cast<char>(0xC0 | (code >> 6)));
                out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
            } else if (code < 0x10000) {
                out.push_back(static_cast<char>(0xE0 | (code >> 12)));
                out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
            } else {
                out.push_back(static_cast<char>(0xF0 | (code >> 18)));
                out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
            }
        }

        size_t decodeEntity(std::string& out, std::string_view raw, size_t at) {
            size_t limit = std::min(raw.size(), at + MAX_ENTITY);
            size_t end = at + 1;
            while (end < limit && isEntityChar(raw[end])) {
                ++end;
            }
            if (end >= limit || raw[end] != ';' || end == at + 1) {
                return 0;
            }
            std::string_view body = raw.substr(at + 1, end - at - 1);
            if (body[0] == '#') {
                bool hex = body.size() > 1 && (body[1] == 'x' || body[1] == 'X');
                size_t first = hex ? 2 : 1;
                if (first >= body.size()) {
                    return 0;
                }
                uint32_t code = 0;
                for (size_t i = first; i < body.size(); ++i) {
                    int value = digitValue(body[i], hex);
                    if (value < 0) {
                        return 0;
                    }
                    if (code <= 0x10FFFF) {
                        code = code * (hex ? 16 : 10) + static_cast<uint32_t>(value);
                    }
                }
                appendUtf8(out, code);
                return end - at + 1;
            }
            char c = 0;
            if (body == "lt") {
                c = '<';
            } else if (body == "gt") {
                c = '>';
            } else if (body == "amp") {
                c = '&';
            } else if (body == "quot") {
                c = '"';
            } else if (body == "apos") {
                c = '\'';
            }
            if (c == 0) {
                return 0;
            }
            out.push_back(c);
            return end - at + 1;
        }

        enum class TextMode { Content, Attribute, CData };

        void decode(std::string& out, std::string_view raw, TextMode mode) {
            bool attribute = mode == TextMode::Attribute;
            size_t run = 0;
            size_t i = 0;
            while (i < raw.size()) {
                char c = raw[i];
                if (c == '&' && mode != TextMode::CData) {
                    out.append(raw.data() + run, i - run);
                    size_t used = decodeEntity(out, raw, i);
                    if (used == 0) {
                        out.push_back('&');
                        used = 1;
                    }
                    i += used;
                    run = i;
                } else if (c == '\r') {
                    out.append(raw.data() + run, i - run);
                    out.push_back(attribute ? ' ' : '\n');
                    i += i + 1 < raw.size() && raw[i + 1] == '\n' ? 2 : 1;
                    run = i;
                } else if (attribute && (c == '\n' || c == '\t')) {
                    out.append(raw.data() + run, i - run);
                    out.push_back(' ');
                    ++i;
                    run = i;
                } else {
                    ++i;
                }
            }
            out.append(raw.data() + run, raw.size() - run);
        }

        struct Parser {
            std::string_view source;
            size_t position = 0;
            size_t counted = 0;
            int countedLine = 1;
            Document document;
            std::vector<Node*> open;
            std::string pending;
            int pendingLine = 0;
            bool failed = false;

            int lineAt(size_t at) {
                while (counted < at) {
                    char c = source[counted];
                    if (c == '\n' || (c == '\r' && (counted + 1 >= source.size() || source[counted + 1] != '\n'))) {
                        ++countedLine;
                    }
                    ++counted;
                }
                return countedLine;
            }

            void failLine(int line, const std::string& message) {
                document.error = I18n::trf("ui.theme.script.line_error", line, message);
                document.errorLine = line;
                failed = true;
            }

            void fail(size_t at, const std::string& message) {
                failLine(lineAt(std::min(at, source.size())), message);
            }

            size_t skipSpaces(size_t at) const {
                while (at < source.size() && isSpace(source[at])) {
                    ++at;
                }
                return at;
            }

            size_t scanName(size_t at) const {
                while (at < source.size() && isNameChar(source[at])) {
                    ++at;
                }
                return at;
            }

            void addText(size_t begin, size_t end) {
                if (open.empty() || begin >= end) {
                    return;
                }
                if (pending.empty()) {
                    pendingLine = lineAt(begin);
                }
                decode(pending, source.substr(begin, end - begin), TextMode::Content);
            }

            void flush() {
                if (pending.empty()) {
                    return;
                }
                Node& node = open.back()->children.emplace_back();
                node.text = std::move(pending);
                node.line = pendingLine;
                pending.clear();
            }

            void skipUntil(std::string_view opening, std::string_view closing, I18n::key_id messageKey) {
                size_t end = source.find(closing, position + opening.size());
                if (end == std::string_view::npos) {
                    fail(position, std::string(I18n::tr(messageKey)));
                    return;
                }
                position = end + closing.size();
            }

            void cdata() {
                const std::string_view OPEN = "<![CDATA[";
                size_t end = source.find("]]>", position + OPEN.size());
                if (end == std::string_view::npos) {
                    fail(position, std::string(I18n::tr("ui.home.xaml.unclosed_cdata")));
                    return;
                }
                if (!open.empty()) {
                    if (pending.empty()) {
                        pendingLine = lineAt(position);
                    }
                    size_t begin = position + OPEN.size();
                    decode(pending, source.substr(begin, end - begin), TextMode::CData);
                }
                position = end + 3;
            }

            void declaration() {
                int depth = 0;
                char quote = 0;
                for (size_t at = position + 2; at < source.size(); ++at) {
                    char c = source[at];
                    if (quote != 0) {
                        if (c == quote) {
                            quote = 0;
                        }
                    } else if (c == '"' || c == '\'') {
                        quote = c;
                    } else if (c == '[') {
                        ++depth;
                    } else if (c == ']') {
                        depth = std::max(depth - 1, 0);
                    } else if (c == '>' && depth == 0) {
                        position = at + 1;
                        return;
                    }
                }
                fail(position, std::string(I18n::tr("ui.home.xaml.unclosed_declaration")));
            }

            void endTag() {
                size_t start = position;
                size_t nameStart = position + 2;
                size_t nameEnd = scanName(nameStart);
                std::string name(source.substr(nameStart, nameEnd - nameStart));
                size_t at = skipSpaces(nameEnd);
                if (name.empty()) {
                    fail(start, std::string(I18n::tr("ui.home.xaml.missing_end_tag_name")));
                    return;
                }
                if (at >= source.size() || source[at] != '>') {
                    fail(start, I18n::trf("ui.home.xaml.incomplete_end_tag", name));
                    return;
                }
                if (open.empty()) {
                    fail(start, I18n::trf("ui.home.xaml.extra_end_tag", name));
                    return;
                }
                if (open.back()->name != name) {
                    fail(start, I18n::trf("ui.home.xaml.mismatched_end_tag", name, open.back()->name));
                    return;
                }
                flush();
                open.pop_back();
                position = at + 1;
            }

            void startTag() {
                size_t start = position;
                size_t nameStart = position + 1;
                size_t nameEnd = scanName(nameStart);
                if (nameEnd == nameStart) {
                    fail(start, std::string(I18n::tr("ui.home.xaml.missing_tag_name")));
                    return;
                }
                int line = lineAt(start);
                if (open.size() >= MAX_DEPTH) {
                    failLine(line, std::string(I18n::tr("ui.home.xaml.nesting_too_deep")));
                    return;
                }
                flush();
                std::vector<Node>& siblings = open.empty() ? document.roots : open.back()->children;
                Node& node = siblings.emplace_back();
                node.name.assign(source.data() + nameStart, nameEnd - nameStart);
                node.line = line;
                size_t at = nameEnd;
                while (true) {
                    at = skipSpaces(at);
                    if (at >= source.size()) {
                        failLine(line, I18n::trf("ui.home.xaml.incomplete_tag", node.name));
                        return;
                    }
                    char c = source[at];
                    if (c == '>') {
                        open.push_back(&node);
                        position = at + 1;
                        return;
                    }
                    if (c == '/') {
                        if (at + 1 < source.size() && source[at + 1] == '>') {
                            position = at + 2;
                            return;
                        }
                        fail(at, I18n::trf("ui.home.xaml.missing_self_close_gt", node.name));
                        return;
                    }
                    if (c == '<') {
                        failLine(line, I18n::trf("ui.home.xaml.missing_tag_gt", node.name));
                        return;
                    }
                    size_t keyEnd = scanName(at);
                    if (keyEnd == at) {
                        fail(at, I18n::trf("ui.home.xaml.invalid_tag_char", node.name));
                        return;
                    }
                    std::string key(source.substr(at, keyEnd - at));
                    at = skipSpaces(keyEnd);
                    if (at >= source.size() || source[at] != '=') {
                        fail(at, I18n::trf("ui.home.xaml.attr_missing_equals", key));
                        return;
                    }
                    at = skipSpaces(at + 1);
                    if (at >= source.size() || (source[at] != '"' && source[at] != '\'')) {
                        fail(at, I18n::trf("ui.home.xaml.attr_missing_quote", key));
                        return;
                    }
                    size_t close = source.find(source[at], at + 1);
                    if (close == std::string_view::npos) {
                        fail(at, I18n::trf("ui.home.xaml.attr_unclosed", key));
                        return;
                    }
                    auto& attribute = node.attributes.emplace_back();
                    attribute.first = std::move(key);
                    decode(attribute.second, source.substr(at + 1, close - at - 1), TextMode::Attribute);
                    at = close + 1;
                }
            }

            void markup() {
                std::string_view rest = source.substr(position);
                if (rest.starts_with("<!--")) {
                    skipUntil("<!--", "-->", I18n::key("ui.home.xaml.unclosed_comment"));
                } else if (rest.starts_with("<![CDATA[")) {
                    cdata();
                } else if (rest.starts_with("<?")) {
                    skipUntil("<?", "?>", I18n::key("ui.home.xaml.unclosed_pi"));
                } else if (rest.starts_with("<!")) {
                    declaration();
                } else if (rest.starts_with("</")) {
                    endTag();
                } else {
                    startTag();
                }
            }

            void run() {
                if (source.starts_with("\xEF\xBB\xBF")) {
                    position = 3;
                }
                while (!failed && position < source.size()) {
                    size_t next = source.find('<', position);
                    if (next == std::string_view::npos) {
                        addText(position, source.size());
                        position = source.size();
                        break;
                    }
                    addText(position, next);
                    position = next;
                    markup();
                }
                if (!failed && !open.empty()) {
                    flush();
                    failLine(open.back()->line, I18n::trf("ui.home.xaml.unclosed_tag", open.back()->name));
                }
            }
        };
    }

    bool Node::isText() const {
        return name.empty();
    }

    const std::string* Node::attribute(std::string_view key) const {
        for (const auto& entry : attributes) {
            if (entry.first == key) {
                return &entry.second;
            }
        }
        return nullptr;
    }

    Document parse(std::string_view source) {
        Parser parser;
        parser.source = source;
        parser.run();
        return std::move(parser.document);
    }
}
