#include "ui/imgui/screens/shell/Markdown.h"
#include "ui/imgui/screens/shell/MarkdownInternal.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdlib>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Markdown {

    namespace {
        std::string_view trimLeft(std::string_view text) {
            while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
                text.remove_prefix(1);
            }
            return text;
        }

        bool blank(std::string_view line) {
            return detail::trim(line).empty();
        }

        size_t indentOf(std::string_view line) {
            size_t n = 0;
            for (char c : line) {
                if (c == ' ') {
                    n++;
                } else if (c == '\t') {
                    n += 4 - n % 4;
                } else {
                    break;
                }
            }
            return n;
        }

        std::string stripIndent(std::string_view line, size_t columns) {
            size_t n = 0;
            size_t i = 0;
            while (i < line.size() && n < columns && (line[i] == ' ' || line[i] == '\t')) {
                n += line[i] == '\t' ? 4 - n % 4 : 1;
                i++;
            }
            std::string out = n > columns ? std::string(n - columns, ' ') : std::string();
            out.append(line.substr(i));
            return out;
        }

        std::vector<std::string> splitLines(std::string_view text) {
            std::vector<std::string> lines;
            size_t start = 0;
            while (start <= text.size()) {
                size_t end = text.find('\n', start);
                if (end == std::string_view::npos) {
                    end = text.size();
                }
                std::string line(text.substr(start, end - start));
                if (!line.empty() && line.back() == '\r') {
                    line.pop_back();
                }
                lines.push_back(std::move(line));
                if (end == text.size()) {
                    break;
                }
                start = end + 1;
            }
            return lines;
        }

        class Parser {
        public:
            explicit Parser(detail::Builder& target) : out(target) {}

            void collectRefs(const std::vector<std::string>& lines) {
                bool fenced = false;
                for (const std::string& line : lines) {
                    std::string_view body = trimLeft(line);
                    if (body.rfind("```", 0) == 0 || body.rfind("~~~", 0) == 0) {
                        fenced = !fenced;
                        continue;
                    }
                    if (fenced || indentOf(line) >= 4 || body.empty() || body[0] != '[') {
                        continue;
                    }
                    size_t close = body.find("]:");
                    if (close == std::string_view::npos || close < 2) {
                        continue;
                    }
                    std::string label = detail::lower(detail::trim(body.substr(1, close - 1)));
                    std::string_view rest = detail::trim(body.substr(close + 2));
                    if (rest.empty()) {
                        continue;
                    }
                    size_t end = rest.find_first_of(" \t");
                    std::string url(rest.substr(0, end));
                    if (url.size() >= 2 && url.front() == '<' && url.back() == '>') {
                        url = url.substr(1, url.size() - 2);
                    }
                    refs.emplace(label, url);
                }
            }

            void blocks(const std::vector<std::string>& lines) {
                std::string paragraph;
                auto flush = [&] {
                    if (paragraph.empty()) {
                        return;
                    }
                    Block b;
                    b.kind = Block::Kind::Paragraph;
                    b.spans = detail::parseInlines(paragraph, out, refs);
                    paragraph.clear();
                    if (!b.spans.empty()) {
                        out.block(std::move(b));
                    }
                };
                size_t i = 0;
                while (i < lines.size()) {
                    const std::string& line = lines[i];
                    if (blank(line)) {
                        flush();
                        i++;
                        continue;
                    }
                    size_t indent = indentOf(line);
                    std::string_view body = trimLeft(line);
                    if (indent >= 4 && paragraph.empty()) {
                        std::vector<std::string> code;
                        while (i < lines.size() && (blank(lines[i]) || indentOf(lines[i]) >= 4)) {
                            code.push_back(stripIndent(lines[i], 4));
                            i++;
                        }
                        while (!code.empty() && blank(code.back())) {
                            code.pop_back();
                        }
                        Block b;
                        b.kind = Block::Kind::Code;
                        for (size_t k = 0; k < code.size(); k++) {
                            b.text += (k ? "\n" : "") + code[k];
                        }
                        out.block(std::move(b));
                        continue;
                    }
                    if (indent < 4) {
                        if (fence(body)) {
                            flush();
                            char mark = body[0];
                            size_t length = 0;
                            while (length < body.size() && body[length] == mark) {
                                length++;
                            }
                            Block b;
                            b.kind = Block::Kind::Code;
                            b.url = std::string(detail::trim(body.substr(length)));
                            i++;
                            bool first = true;
                            while (i < lines.size()) {
                                std::string_view inner = trimLeft(lines[i]);
                                size_t run = 0;
                                while (run < inner.size() && inner[run] == mark) {
                                    run++;
                                }
                                if (indentOf(lines[i]) < 4 && run >= length && blank(inner.substr(run))) {
                                    i++;
                                    break;
                                }
                                b.text += (first ? "" : "\n") + stripIndent(lines[i], indent);
                                first = false;
                                i++;
                            }
                            out.block(std::move(b));
                            continue;
                        }
                        if (int level = headingLevel(body)) {
                            flush();
                            std::string_view text = detail::trim(body.substr((size_t) level));
                            while (!text.empty() && text.back() == '#') {
                                text.remove_suffix(1);
                            }
                            Block b;
                            b.kind = Block::Kind::Heading;
                            b.level = level;
                            b.spans = detail::parseInlines(std::string(detail::trim(text)), out, refs);
                            out.block(std::move(b));
                            i++;
                            continue;
                        }
                        if (!paragraph.empty() && setext(body) != 0) {
                            Block b;
                            b.kind = Block::Kind::Heading;
                            b.level = setext(body);
                            b.spans = detail::parseInlines(paragraph, out, refs);
                            paragraph.clear();
                            out.block(std::move(b));
                            i++;
                            continue;
                        }
                        if (rule(body)) {
                            flush();
                            Block b;
                            b.kind = Block::Kind::Rule;
                            out.block(std::move(b));
                            i++;
                            continue;
                        }
                        if (body[0] == '>') {
                            flush();
                            std::vector<std::string> inner;
                            while (i < lines.size()) {
                                std::string_view q = trimLeft(lines[i]);
                                if (indentOf(lines[i]) < 4 && !q.empty() && q[0] == '>') {
                                    q.remove_prefix(1);
                                    if (!q.empty() && q[0] == ' ') {
                                        q.remove_prefix(1);
                                    }
                                    inner.emplace_back(q);
                                    i++;
                                    continue;
                                }
                                if (!blank(lines[i]) && !inner.empty() && !blank(inner.back()) && !starts(lines[i])) {
                                    inner.push_back(lines[i]);
                                    i++;
                                    continue;
                                }
                                break;
                            }
                            Block quote;
                            quote.kind = Block::Kind::Quote;
                            size_t depth = out.depth();
                            out.push(std::move(quote));
                            nested(inner);
                            out.popTo(depth);
                            continue;
                        }
                        Marker marker;
                        if (listMarker(line, marker) && (paragraph.empty() || !marker.emptyItem)) {
                            flush();
                            list(lines, i);
                            continue;
                        }
                        if (i + 1 < lines.size() && body.find('|') != std::string_view::npos &&
                            delimiterRow(lines[i + 1])) {
                            flush();
                            table(lines, i);
                            continue;
                        }
                        if (paragraph.empty() && htmlStart(body)) {
                            std::string raw;
                            std::string closer = htmlCloser(body);
                            while (i < lines.size()) {
                                if (closer.empty() && blank(lines[i])) {
                                    break;
                                }
                                const std::string& currentLine = lines[i];
                                raw += currentLine + "\n";
                                i++;
                                if (!closer.empty() && detail::lower(currentLine).find(closer) != std::string::npos) {
                                    break;
                                }
                            }
                            out.html(raw);
                            continue;
                        }
                        if (paragraph.empty() && refDefinition(body)) {
                            i++;
                            continue;
                        }
                    }
                    if (!paragraph.empty()) {
                        paragraph += '\n';
                    }
                    paragraph += std::string(trimLeft(line));
                    i++;
                }
                flush();
            }

        private:
            struct Marker {
                bool ordered = false;
                char bullet = 0;
                int number = 0;
                size_t content = 0;
                size_t offset = 0;
                bool emptyItem = false;
            };

            detail::Builder& out;
            std::map<std::string, std::string> refs;
            int nesting = 0;

            void nested(const std::vector<std::string>& lines) {
                if (nesting > 24) {
                    return;
                }
                nesting++;
                blocks(lines);
                nesting--;
            }

            static bool fence(std::string_view body) {
                return body.rfind("```", 0) == 0 || body.rfind("~~~", 0) == 0;
            }

            static int headingLevel(std::string_view body) {
                int level = 0;
                while (level < (int) body.size() && body[(size_t) level] == '#') {
                    level++;
                }
                if (level < 1 || level > 6) {
                    return 0;
                }
                if ((size_t) level < body.size() && body[(size_t) level] != ' ' && body[(size_t) level] != '\t') {
                    return 0;
                }
                return level;
            }

            static int setext(std::string_view body) {
                std::string_view t = detail::trim(body);
                if (t.empty()) {
                    return 0;
                }
                if (std::all_of(t.begin(), t.end(), [](char c) { return c == '='; })) {
                    return 1;
                }
                if (std::all_of(t.begin(), t.end(), [](char c) { return c == '-'; }) && t.size() >= 2) {
                    return 2;
                }
                return 0;
            }

            static bool rule(std::string_view body) {
                char mark = 0;
                int count = 0;
                for (char c : body) {
                    if (c == ' ' || c == '\t') {
                        continue;
                    }
                    if (c != '*' && c != '-' && c != '_') {
                        return false;
                    }
                    if (mark != 0 && c != mark) {
                        return false;
                    }
                    mark = c;
                    count++;
                }
                return count >= 3;
            }

            static bool listMarker(std::string_view line, Marker& marker) {
                size_t indent = indentOf(line);
                if (indent >= 4) {
                    return false;
                }
                std::string_view body = trimLeft(line);
                if (body.empty()) {
                    return false;
                }
                size_t after = 0;
                if (body[0] == '-' || body[0] == '*' || body[0] == '+') {
                    marker.bullet = body[0];
                    after = 1;
                } else {
                    size_t d = 0;
                    while (d < body.size() && d < 9 && body[d] >= '0' && body[d] <= '9') {
                        d++;
                    }
                    if (d == 0 || d >= body.size() || (body[d] != '.' && body[d] != ')')) {
                        return false;
                    }
                    marker.ordered = true;
                    marker.bullet = body[d];
                    marker.number = std::atoi(std::string(body.substr(0, d)).c_str());
                    after = d + 1;
                }
                if (after < body.size() && body[after] != ' ' && body[after] != '\t') {
                    return false;
                }
                std::string_view rest = body.substr(after);
                marker.emptyItem = blank(rest);
                size_t pad = 0;
                while (pad < rest.size() && rest[pad] == ' ' && pad < 5) {
                    pad++;
                }
                if (pad == 0 || pad >= 5 || marker.emptyItem) {
                    pad = 1;
                }
                marker.content = indent + after + pad;
                marker.offset = marker.emptyItem ? line.size() : line.size() - body.size() + after + pad;
                return true;
            }

            static bool delimiterRow(std::string_view line) {
                std::string_view t = detail::trim(line);
                if (t.empty() || t.find('-') == std::string_view::npos) {
                    return false;
                }
                bool pipe = t.find('|') != std::string_view::npos;
                for (char c : t) {
                    if (c != '|' && c != '-' && c != ':' && c != ' ' && c != '\t') {
                        return false;
                    }
                }
                return pipe || t.find(':') != std::string_view::npos;
            }

            static std::vector<std::string> cells(std::string_view line) {
                std::string_view t = detail::trim(line);
                if (!t.empty() && t.front() == '|') {
                    t.remove_prefix(1);
                }
                if (!t.empty() && t.back() == '|' && (t.size() < 2 || t[t.size() - 2] != '\\')) {
                    t.remove_suffix(1);
                }
                std::vector<std::string> result;
                std::string current;
                bool code = false;
                for (size_t i = 0; i < t.size(); i++) {
                    char c = t[i];
                    if (c == '\\' && i + 1 < t.size() && t[i + 1] == '|') {
                        current += '|';
                        i++;
                        continue;
                    }
                    if (c == '`') {
                        code = !code;
                    }
                    if (c == '|' && !code) {
                        result.emplace_back(detail::trim(current));
                        current.clear();
                        continue;
                    }
                    current += c;
                }
                result.emplace_back(detail::trim(current));
                return result;
            }

            bool starts(std::string_view line) const {
                if (indentOf(line) >= 4) {
                    return false;
                }
                std::string_view body = trimLeft(line);
                Marker marker;
                return fence(body) || headingLevel(body) != 0 || rule(body) || (!body.empty() && body[0] == '>') ||
                        listMarker(line, marker) || htmlStart(body);
            }

            static bool htmlStart(std::string_view body) {
                if (body.size() < 2 || body[0] != '<') {
                    return false;
                }
                if (body.rfind("<!--", 0) == 0) {
                    return true;
                }
                detail::Tag tag;
                size_t end = 0;
                if (!detail::readTag(body, 0, tag, end)) {
                    size_t i = 1 + (body[1] == '/' ? 1 : 0);
                    size_t s = i;
                    while (i < body.size() && std::isalnum((unsigned char) body[i])) {
                        i++;
                    }
                    std::string name = detail::lower(body.substr(s, i - s));
                    return detail::isContainer(name) || name == "table" || name == "details" || name == "summary" ||
                            name == "ul" || name == "ol" || name == "pre" || name == "blockquote";
                }
                const std::string& n = tag.name;
                if (detail::isContainer(n) || n == "table" || n == "thead" || n == "tbody" || n == "tr" || n == "td" ||
                    n == "th" || n == "details" || n == "summary" || n == "ul" || n == "ol" || n == "li" ||
                    n == "pre" || n == "blockquote" || n == "hr" || n == "iframe" || n == "video" || n == "picture" ||
                    n == "script" || n == "style" || (n.size() == 2 && n[0] == 'h' && n[1] >= '1' && n[1] <= '6')) {
                    return true;
                }
                if (n == "img" || n == "br" || n == "a" || n == "span" || n == "b" || n == "strong" || n == "font" ||
                    n == "sup" || n == "sub" || n == "i" || n == "em" || n == "small" || n == "kbd" || n == "code") {
                    return detail::trim(body.substr(end)).empty();
                }
                return false;
            }

            static std::string htmlCloser(std::string_view body) {
                if (body.rfind("<!--", 0) == 0) {
                    return "-->";
                }
                for (const char* name : {"pre", "script", "style", "textarea"}) {
                    std::string open = std::string("<") + name;
                    if (detail::lower(body.substr(0, open.size())) == open &&
                        (body.size() == open.size() || detail::space(body[open.size()]) || body[open.size()] == '>')) {
                        return std::string("</") + name;
                    }
                }
                return std::string();
            }

            bool refDefinition(std::string_view body) const {
                if (body.empty() || body[0] != '[') {
                    return false;
                }
                size_t close = body.find("]:");
                if (close == std::string_view::npos || close < 2) {
                    return false;
                }
                return refs.count(detail::lower(detail::trim(body.substr(1, close - 1)))) != 0;
            }

            void list(const std::vector<std::string>& lines, size_t& i) {
                Marker first;
                listMarker(lines[i], first);
                Block listBlock;
                listBlock.kind = Block::Kind::List;
                listBlock.ordered = first.ordered;
                listBlock.start = first.ordered ? first.number : 1;
                size_t depth = out.depth();
                out.push(std::move(listBlock));
                while (i < lines.size()) {
                    Marker marker;
                    if (blank(lines[i])) {
                        size_t j = i;
                        while (j < lines.size() && blank(lines[j])) {
                            j++;
                        }
                        Marker next;
                        if (j < lines.size() && listMarker(lines[j], next) && next.ordered == first.ordered &&
                            next.bullet == first.bullet) {
                            i = j;
                            continue;
                        }
                        break;
                    }
                    if (!listMarker(lines[i], marker) || marker.ordered != first.ordered ||
                        marker.bullet != first.bullet) {
                        break;
                    }
                    std::vector<std::string> item;
                    std::string head = lines[i].substr(std::min(marker.offset, lines[i].size()));
                    int checked = -1;
                    std::string_view h = head;
                    if (h.size() >= 3 && h[0] == '[' && h[2] == ']' && (h[1] == ' ' || h[1] == 'x' || h[1] == 'X') &&
                        (h.size() == 3 || h[3] == ' ')) {
                        checked = h[1] == ' ' ? 0 : 1;
                        head = std::string(trimLeft(h.substr(3)));
                    }
                    item.push_back(head);
                    i++;
                    while (i < lines.size()) {
                        const std::string& l = lines[i];
                        if (blank(l)) {
                            size_t j = i;
                            while (j < lines.size() && blank(lines[j])) {
                                j++;
                            }
                            if (j < lines.size() && indentOf(lines[j]) >= marker.content) {
                                for (; i < j; i++) {
                                    item.emplace_back();
                                }
                                continue;
                            }
                            break;
                        }
                        if (indentOf(l) >= marker.content) {
                            item.push_back(stripIndent(l, marker.content));
                            i++;
                            continue;
                        }
                        Marker other;
                        if (!listMarker(l, other) && !starts(l) && !item.empty() && !blank(item.back())) {
                            item.emplace_back(trimLeft(l));
                            i++;
                            continue;
                        }
                        break;
                    }
                    Block entry;
                    entry.kind = Block::Kind::Item;
                    entry.checked = checked;
                    size_t itemDepth = out.depth();
                    out.push(std::move(entry));
                    nested(item);
                    out.popTo(itemDepth);
                }
                out.popTo(depth);
            }

            void table(const std::vector<std::string>& lines, size_t& i) {
                Block b;
                b.kind = Block::Kind::Table;
                std::vector<std::string> head = cells(lines[i]);
                for (const std::string& spec : cells(lines[i + 1])) {
                    bool left = !spec.empty() && spec.front() == ':';
                    bool right = !spec.empty() && spec.back() == ':';
                    b.columns.push_back(left && right ? Align::Center : right ? Align::End : Align::Start);
                }
                b.columns.resize(head.size(), Align::Start);
                std::vector<std::vector<Span>> headerRow;
                for (const std::string& cell : head) {
                    std::vector<Span> spans = detail::parseInlines(cell, out, refs);
                    for (Span& span : spans) {
                        span.style |= STRONG;
                    }
                    headerRow.push_back(std::move(spans));
                }
                b.rows.push_back(std::move(headerRow));
                b.headerRows = 1;
                i += 2;
                while (i < lines.size() && !blank(lines[i]) && !starts(lines[i])) {
                    std::vector<std::string> row = cells(lines[i]);
                    row.resize(head.size());
                    std::vector<std::vector<Span>> spans;
                    for (const std::string& cell : row) {
                        spans.push_back(detail::parseInlines(cell, out, refs));
                    }
                    b.rows.push_back(std::move(spans));
                    i++;
                }
                out.block(std::move(b));
            }
        };
    }

    Doc parse(std::string_view text, Format format) {
        Doc doc;
        detail::Builder builder(doc);
        if (format == Format::Html) {
            builder.html(text);
        } else {
            Parser parser(builder);
            std::vector<std::string> lines = splitLines(text);
            parser.collectRefs(lines);
            parser.blocks(lines);
        }
        builder.finish();
        return doc;
    }

    std::string plain(const std::vector<Span>& spans) {
        std::string out;
        for (const Span& span : spans) {
            if (span.kind == Span::Kind::Break) {
                out += ' ';
            } else {
                out += span.text;
            }
        }
        return out;
    }
}
