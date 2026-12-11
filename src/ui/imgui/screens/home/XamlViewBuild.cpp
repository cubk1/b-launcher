#include "ui/imgui/screens/home/XamlViewInternal.h"
#include "ui/imgui/screens/home/Xaml.h"

#include "ui/imgui/panel/UiWidgets.h"

#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <map>
#include <utility>

namespace XamlView::detail {

    namespace {
        std::string trim(const std::string& text) {
            return std::string(b_launcher_base::trim(text));
        }

        std::string lower(std::string text) {
            std::transform(text.begin(), text.end(), text.begin(),
                           [](unsigned char c) { return (char) std::tolower(c); });
            return text;
        }

        bool isTrue(const std::string& value) {
            return lower(trim(value)) == "true";
        }

        float number(const std::string& value, float fallback) {
            std::string text = trim(value);
            if (text.empty()) {
                return fallback;
            }
            char* end = nullptr;
            float parsed = std::strtof(text.c_str(), &end);
            return end == text.c_str() || !std::isfinite(parsed) ? fallback : parsed;
        }

        float length(const std::string& value) {
            std::string text = lower(trim(value));
            if (text.empty() || text == "auto" || text == "nan") {
                return NAN;
            }
            return number(text, NAN);
        }

        std::vector<float> numbers(const std::string& value) {
            std::vector<float> out;
            std::string text = value;
            for (char& c : text) {
                if (c == ',') {
                    c = ' ';
                }
            }
            const char* cursor = text.c_str();
            while (*cursor != 0) {
                char* end = nullptr;
                float parsed = std::strtof(cursor, &end);
                if (end == cursor) {
                    cursor++;
                    continue;
                }
                if (!std::isfinite(parsed)) {
                    return {};
                }
                out.push_back(parsed);
                cursor = end;
            }
            return out;
        }

        Thickness thickness(const std::string& value) {
            std::vector<float> v = numbers(value);
            Thickness out;
            if (v.size() == 1) {
                out = {v[0], v[0], v[0], v[0]};
            } else if (v.size() == 2) {
                out = {v[0], v[1], v[0], v[1]};
            } else if (v.size() >= 4) {
                out = {v[0], v[1], v[2], v[3]};
            }
            return out;
        }

        int alignment(const std::string& value) {
            std::string text = lower(trim(value));
            if (text == "left" || text == "top") {
                return START;
            }
            if (text == "center") {
                return CENTER;
            }
            if (text == "right" || text == "bottom") {
                return END;
            }
            return STRETCH;
        }

        int textAlignment(const std::string& value) {
            std::string text = lower(trim(value));
            return text == "center" ? 1 : (text == "right" ? 2 : 0);
        }

        int stretchOf(const std::string& value, int fallback) {
            std::string text = lower(trim(value));
            if (text == "none") {
                return NONE;
            }
            if (text == "fill") {
                return FILL;
            }
            if (text == "uniform") {
                return UNIFORM;
            }
            if (text == "uniformtofill") {
                return UNIFORM_FILL;
            }
            return fallback;
        }

        bool bold(const std::string& value) {
            std::string text = lower(trim(value));
            return text == "bold" || text == "semibold" || text == "demibold" || text == "extrabold" ||
                    text == "black" || text == "heavy" || text == "ultrabold";
        }

        uint32_t hexColor(const std::string& digits, bool& ok) {
            uint32_t value = 0;
            for (char c : digits) {
                int nibble = std::isdigit((unsigned char) c) ? c - '0'
                        : (c >= 'a' && c <= 'f')             ? c - 'a' + 10
                        : (c >= 'A' && c <= 'F')             ? c - 'A' + 10
                                                             : -1;
                if (nibble < 0) {
                    ok = false;
                    return 0;
                }
                value = value * 16 + (uint32_t) nibble;
            }
            ok = true;
            switch (digits.size()) {
                case 3:
                    return 0xFF000000u | ((value >> 8 & 0xF) * 0x11u) << 16 | ((value >> 4 & 0xF) * 0x11u) << 8 |
                            (value & 0xF) * 0x11u;
                case 4:
                    return ((value >> 12 & 0xF) * 0x11u) << 24 | ((value >> 8 & 0xF) * 0x11u) << 16 |
                            ((value >> 4 & 0xF) * 0x11u) << 8 | (value & 0xF) * 0x11u;
                case 6: return 0xFF000000u | value;
                case 8: return value;
                default: ok = false; return 0;
            }
        }

        Brush brushOf(const std::string& raw) {
            std::string value = trim(raw);
            Brush out;
            if (value.empty()) {
                return out;
            }
            if (value.front() == '{') {
                out.kind = 2;
                out.level = 3;
                size_t at = value.find("ColorBrush");
                if (at != std::string::npos) {
                    int n = std::atoi(value.c_str() + at + 10);
                    if (n >= 1 && n <= 8) {
                        out.level = n;
                    }
                }
                return out;
            }
            if (value.front() == '#') {
                bool ok = false;
                uint32_t color = hexColor(value.substr(1), ok);
                if (ok) {
                    out.kind = 1;
                    out.argb = color;
                }
                return out;
            }
            static const std::map<std::string, uint32_t> named = {
                    {"transparent", 0x00000000u}, {"white", 0xFFFFFFFFu},     {"black", 0xFF000000u},
                    {"red", 0xFFFF0000u},         {"green", 0xFF008000u},     {"blue", 0xFF0000FFu},
                    {"yellow", 0xFFFFFF00u},      {"orange", 0xFFFFA500u},    {"gray", 0xFF808080u},
                    {"grey", 0xFF808080u},        {"lightgray", 0xFFD3D3D3u}, {"darkgray", 0xFFA9A9A9u},
                    {"silver", 0xFFC0C0C0u},      {"purple", 0xFF800080u},    {"pink", 0xFFFFC0CBu},
                    {"brown", 0xFFA52A2Au},       {"gold", 0xFFFFD700u},      {"cyan", 0xFF00FFFFu},
                    {"magenta", 0xFFFF00FFu},     {"lime", 0xFF00FF00u},      {"navy", 0xFF000080u},
                    {"teal", 0xFF008080u},        {"skyblue", 0xFF87CEEBu},   {"dodgerblue", 0xFF1E90FFu},
                    {"crimson", 0xFFDC143Cu},     {"darkred", 0xFF8B0000u},   {"darkgreen", 0xFF006400u},
                    {"darkblue", 0xFF00008Bu},    {"orangered", 0xFFFF4500u}, {"deepskyblue", 0xFF00BFFFu},
            };
            auto found = named.find(lower(value));
            if (found != named.end()) {
                out.kind = 1;
                out.argb = found->second;
            }
            return out;
        }

        std::string clean(const std::string& text) {
            std::string out;
            out.reserve(text.size());
            size_t i = 0;
            bool dropped = false;
            while (i < text.size()) {
                size_t from = i;
                char32_t code = nextCode(text, i);
                if (code > 0xFFFF || code == 0xFE0F || code == 0x200D || code == 0x20E3) {
                    dropped = true;
                    continue;
                }
                if (dropped && code == ' ') {
                    dropped = false;
                    continue;
                }
                dropped = false;
                out.append(text, from, i - from);
            }
            return out;
        }

        struct Scope {
            std::map<std::string, const Xaml::Node*> keyed;
            std::map<std::string, const Xaml::Node*> implicit;
        };

        struct Props {
            std::map<std::string, std::string> values;

            bool has(const std::string& key) const {
                return values.count(key) != 0;
            }

            std::string get(const std::string& key, const std::string& fallback = std::string()) const {
                auto found = values.find(key);
                return found == values.end() ? fallback : found->second;
            }
        };

        struct TextStyle {
            Brush color;
            float size = TEXT_SIZE;
            int family = UiFont::MEDIUM;
            bool underline = false;
        };

        std::string typeOf(const std::string& name) {
            size_t colon = name.find(':');
            return colon == std::string::npos ? name : name.substr(colon + 1);
        }

        constexpr int MAX_BUILD_ELEMENTS = 4096;
        constexpr int MAX_BUILD_DEPTH = 64;
        constexpr size_t MAX_TEMPLATE_DEPTH = 32;

        std::string textOf(const Xaml::Node& node, int depth = 0) {
            if (depth >= MAX_BUILD_DEPTH) {
                return {};
            }
            std::string out;
            for (const Xaml::Node& child : node.children) {
                if (child.isText()) {
                    out += child.text;
                } else {
                    out += textOf(child, depth + 1);
                }
            }
            return out;
        }

        bool markupParts(const std::string& raw, std::string& word, std::string& argument) {
            std::string value = trim(raw);
            if (value.size() < 2 || value.front() != '{' || value.back() != '}' || value.rfind("{}", 0) == 0) {
                return false;
            }
            std::string inner = trim(value.substr(1, value.size() - 2));
            size_t gap = inner.find_first_of(" \t");
            word = gap == std::string::npos ? inner : inner.substr(0, gap);
            argument = gap == std::string::npos ? std::string() : trim(inner.substr(gap + 1));
            return true;
        }

        struct Builder {
            std::string prefix;
            int counter = 0;
            int depth = 0;
            std::vector<Scope> scopes;
            std::string content;
            std::vector<const Xaml::Node*> templates;
            std::string error;

            const Xaml::Node* keyed(const std::string& key) const {
                for (auto it = scopes.rbegin(); it != scopes.rend(); ++it) {
                    auto found = it->keyed.find(key);
                    if (found != it->keyed.end()) {
                        return found->second;
                    }
                }
                return nullptr;
            }

            const Xaml::Node* implicitStyle(const std::string& type) const {
                for (auto it = scopes.rbegin(); it != scopes.rend(); ++it) {
                    auto found = it->implicit.find(type);
                    if (found != it->implicit.end()) {
                        return found->second;
                    }
                }
                return nullptr;
            }

            std::string resolve(const std::string& raw) const {
                if (raw.rfind("{}", 0) == 0) {
                    return raw.substr(2);
                }
                std::string word;
                std::string argument;
                if (!markupParts(raw, word, argument)) {
                    return raw;
                }
                if (word == "StaticResource") {
                    const Xaml::Node* node = keyed(argument);
                    if (node == nullptr) {
                        return std::string();
                    }
                    std::string type = typeOf(node->name);
                    if (type == "String" || type == "Geometry" || type == "StreamGeometry") {
                        return trim(textOf(*node));
                    }
                    if (type == "PathGeometry") {
                        const std::string* figures = node->attribute("Figures");
                        return figures != nullptr ? *figures : trim(textOf(*node));
                    }
                    if (type == "SolidColorBrush") {
                        const std::string* color = node->attribute("Color");
                        return color != nullptr ? *color : std::string();
                    }
                    return raw;
                }
                if (word == "TemplateBinding") {
                    return content;
                }
                if (word == "DynamicResource") {
                    return raw;
                }
                return std::string();
            }

            const Xaml::Node* resource(const std::string& raw) const {
                std::string word;
                std::string argument;
                if (!markupParts(raw, word, argument) || word != "StaticResource") {
                    return nullptr;
                }
                return keyed(argument);
            }
        };

        void applyStyle(const Builder& b, const Xaml::Node* style, Props& props, int depth) {
            if (style == nullptr || depth > 8 || typeOf(style->name) != "Style") {
                return;
            }
            if (const std::string* based = style->attribute("BasedOn")) {
                applyStyle(b, b.resource(*based), props, depth + 1);
            }
            for (const Xaml::Node& setter : style->children) {
                if (setter.isText() || typeOf(setter.name) != "Setter") {
                    continue;
                }
                const std::string* property = setter.attribute("Property");
                const std::string* value = setter.attribute("Value");
                if (property != nullptr && value != nullptr) {
                    props.values[*property] = b.resolve(*value);
                }
            }
        }

        Props propsOf(const Builder& b, const Xaml::Node& node, const std::string& type) {
            Props props;
            if (const std::string* style = node.attribute("Style")) {
                applyStyle(b, b.resource(*style), props, 0);
            } else {
                applyStyle(b, b.implicitStyle(type), props, 0);
            }
            for (const auto& [key, value] : node.attributes) {
                if (key == "Style" || key.rfind("xmlns", 0) == 0) {
                    continue;
                }
                props.values[key] = b.resolve(value);
            }
            return props;
        }

        bool pushResources(Builder& b, const Xaml::Node& node) {
            const Xaml::Node* resources = nullptr;
            for (const Xaml::Node& child : node.children) {
                if (!child.isText() && child.name.size() > 10 &&
                    child.name.compare(child.name.size() - 10, 10, ".Resources") == 0) {
                    resources = &child;
                    break;
                }
            }
            if (resources == nullptr) {
                return false;
            }
            Scope scope;
            std::vector<const Xaml::Node*> entries;
            for (const Xaml::Node& entry : resources->children) {
                if (entry.isText()) {
                    continue;
                }
                if (typeOf(entry.name) == "ResourceDictionary") {
                    for (const Xaml::Node& inner : entry.children) {
                        if (!inner.isText()) {
                            entries.push_back(&inner);
                        }
                    }
                } else {
                    entries.push_back(&entry);
                }
            }
            for (const Xaml::Node* entry : entries) {
                const std::string* key = entry->attribute("x:Key");
                if (typeOf(entry->name) == "Style" && key == nullptr) {
                    if (const std::string* target = entry->attribute("TargetType")) {
                        std::string word;
                        std::string argument;
                        std::string name = markupParts(*target, word, argument) ? argument : *target;
                        scope.implicit[typeOf(trim(name))] = entry;
                    }
                } else if (key != nullptr) {
                    scope.keyed[*key] = entry;
                }
            }
            b.scopes.push_back(std::move(scope));
            return true;
        }

        Brush brushNode(const Builder& b, const Xaml::Node& node) {
            std::string type = typeOf(node.name);
            Brush out;
            if (type == "SolidColorBrush") {
                const std::string* color = node.attribute("Color");
                out = color != nullptr ? brushOf(b.resolve(*color)) : Brush{};
                if (out.kind == 1) {
                    if (const std::string* opacity = node.attribute("Opacity")) {
                        float alpha = std::clamp(number(*opacity, 1.0f), 0.0f, 1.0f);
                        uint32_t a = (uint32_t) std::lround(((out.argb >> 24) & 0xFF) * alpha);
                        out.argb = (out.argb & 0x00FFFFFFu) | a << 24;
                    }
                }
                return out;
            }
            if (type == "LinearGradientBrush" || type == "RadialGradientBrush") {
                std::vector<std::pair<float, uint32_t>> stops;
                std::vector<const Xaml::Node*> pending = {&node};
                while (!pending.empty()) {
                    const Xaml::Node* current = pending.back();
                    pending.pop_back();
                    for (const Xaml::Node& child : current->children) {
                        if (child.isText()) {
                            continue;
                        }
                        if (typeOf(child.name) == "GradientStop") {
                            const std::string* color = child.attribute("Color");
                            const std::string* offset = child.attribute("Offset");
                            Brush stop = color != nullptr ? brushOf(b.resolve(*color)) : Brush{};
                            if (stop.kind == 1) {
                                stops.push_back({offset != nullptr ? number(*offset, 0.0f) : 0.0f, stop.argb});
                            }
                        } else {
                            pending.push_back(&child);
                        }
                    }
                }
                if (stops.empty()) {
                    return out;
                }
                std::stable_sort(stops.begin(), stops.end(),
                                 [](const auto& a, const auto& c) { return a.first < c.first; });
                out.kind = 3;
                out.argb = stops.front().second;
                out.argb2 = stops.back().second;
                std::vector<float> start =
                        numbers(node.attribute("StartPoint") ? *node.attribute("StartPoint") : "0,0");
                std::vector<float> end = numbers(node.attribute("EndPoint") ? *node.attribute("EndPoint") : "1,1");
                if (start.size() >= 2 && end.size() >= 2) {
                    out.vertical = std::fabs(end[1] - start[1]) > std::fabs(end[0] - start[0]);
                }
                return out;
            }
            if (type == "ImageBrush") {
                const std::string* source = node.attribute("ImageSource");
                if (source != nullptr) {
                    out.kind = 4;
                    out.image = trim(b.resolve(*source));
                    const std::string* stretch = node.attribute("Stretch");
                    out.stretch = stretchOf(stretch != nullptr ? *stretch : std::string(), FILL);
                }
                return out;
            }
            return out;
        }

        Brush brushProp(const Builder& b, const Xaml::Node& node, const Props& p, const std::string& name) {
            std::string suffix = "." + name;
            for (const Xaml::Node& child : node.children) {
                if (child.isText() || child.name.size() <= suffix.size() ||
                    child.name.compare(child.name.size() - suffix.size(), suffix.size(), suffix) != 0) {
                    continue;
                }
                for (const Xaml::Node& inner : child.children) {
                    if (!inner.isText()) {
                        return brushNode(b, inner);
                    }
                }
            }
            std::string value = p.get(name);
            if (const Xaml::Node* resource = b.resource(value)) {
                return brushNode(b, *resource);
            }
            return brushOf(value);
        }

        TextStyle derive(const TextStyle& base, const Props& p) {
            TextStyle out = base;
            if (p.has("FontSize")) {
                out.size = std::clamp(number(p.get("FontSize"), base.size), 6.0f, 72.0f);
            }
            if (p.has("FontWeight")) {
                out.family = bold(p.get("FontWeight")) ? UiFont::BOLD : UiFont::MEDIUM;
            }
            if (p.has("FontFamily")) {
                std::string family = lower(p.get("FontFamily"));
                if (family.find("consolas") != std::string::npos || family.find("mono") != std::string::npos ||
                    family.find("courier") != std::string::npos) {
                    out.family = UiFont::CODE;
                }
            }
            if (p.has("Foreground")) {
                Brush color = brushOf(p.get("Foreground"));
                if (color.set()) {
                    out.color = color;
                }
            }
            if (p.has("TextDecorations")) {
                out.underline = lower(p.get("TextDecorations")).find("underline") != std::string::npos;
            }
            return out;
        }

        std::unique_ptr<Element> build(Builder& b, const Xaml::Node& node);

        Inline textRun(const std::string& text, const TextStyle& style) {
            Inline run;
            run.text = clean(text);
            run.color = style.color;
            run.size = style.size;
            run.family = style.family;
            run.underline = style.underline;
            return run;
        }

        std::unique_ptr<Element> textElement(Builder& b, const std::string& text, float size, int family,
                                             const Brush& color) {
            auto element = std::make_unique<Element>();
            element->kind = Kind::Text;
            element->id = b.prefix + "#" + std::to_string(b.counter++);
            TextStyle style;
            style.size = size;
            style.family = family;
            style.color = color;
            element->rich.foreground = color;
            element->rich.runs.push_back(textRun(text, style));
            return element;
        }

        void collectInlines(Builder& b, const Xaml::Node& node, const TextStyle& style, Rich& rich) {
            for (const Xaml::Node& child : node.children) {
                if (child.isText()) {
                    rich.runs.push_back(textRun(child.text, style));
                    continue;
                }
                if (child.name.find('.') != std::string::npos) {
                    continue;
                }
                std::string type = typeOf(child.name);
                Props p = propsOf(b, child, type);
                if (type == "Run") {
                    TextStyle s = derive(style, p);
                    rich.runs.push_back(textRun(p.has("Text") ? p.get("Text") : textOf(child), s));
                } else if (type == "Bold") {
                    TextStyle s = derive(style, p);
                    s.family = UiFont::BOLD;
                    collectInlines(b, child, s, rich);
                } else if (type == "Underline") {
                    TextStyle s = derive(style, p);
                    s.underline = true;
                    collectInlines(b, child, s, rich);
                } else if (type == "Italic" || type == "Span") {
                    collectInlines(b, child, derive(style, p), rich);
                } else if (type == "LineBreak") {
                    Inline run = textRun(std::string(), style);
                    run.lineBreak = true;
                    rich.runs.push_back(std::move(run));
                } else if (type == "Hyperlink") {
                    auto link = std::make_unique<Element>();
                    link->kind = Kind::TextButton;
                    link->id = b.prefix + "#" + std::to_string(b.counter++);
                    link->text = trim(textOf(child));
                    link->fontSize = style.size;
                    std::string uri = p.get("NavigateUri");
                    if (!uri.empty()) {
                        link->actions.push_back(Action{"打开网页", uri});
                    }
                    Inline run = textRun(std::string(), style);
                    run.element = link.get();
                    rich.owned.push_back(std::move(link));
                    rich.runs.push_back(std::move(run));
                } else if (type == "InlineUIContainer") {
                    for (const Xaml::Node& inner : child.children) {
                        if (auto built = build(b, inner)) {
                            Inline run = textRun(std::string(), style);
                            run.element = built.get();
                            rich.owned.push_back(std::move(built));
                            rich.runs.push_back(std::move(run));
                        }
                    }
                } else if (auto built = build(b, child)) {
                    if (built->kind == Kind::Code) {
                        built->fontSize = style.size;
                    }
                    Inline run = textRun(std::string(), style);
                    run.element = built.get();
                    rich.owned.push_back(std::move(built));
                    rich.runs.push_back(std::move(run));
                }
            }
        }

        void normalize(Rich& rich) {
            bool pending = false;
            bool pendingNewline = false;
            bool haveOutput = false;
            char32_t previous = 0;
            Inline* lastText = nullptr;
            for (Inline& run : rich.runs) {
                if (run.lineBreak) {
                    pending = false;
                    pendingNewline = false;
                    haveOutput = false;
                    lastText = nullptr;
                    continue;
                }
                if (run.element != nullptr) {
                    if (pending && haveOutput && lastText != nullptr) {
                        lastText->text += ' ';
                    }
                    pending = false;
                    pendingNewline = false;
                    haveOutput = true;
                    previous = 'x';
                    lastText = nullptr;
                    continue;
                }
                std::string out;
                size_t i = 0;
                while (i < run.text.size()) {
                    size_t from = i;
                    char32_t c = nextCode(run.text, i);
                    if (space(c)) {
                        pending = true;
                        pendingNewline = pendingNewline || c == '\n';
                        continue;
                    }
                    if (pending && haveOutput && !(pendingNewline && cjk(previous) && cjk(c))) {
                        out += ' ';
                    }
                    pending = false;
                    pendingNewline = false;
                    out.append(run.text, from, i - from);
                    haveOutput = true;
                    previous = c;
                }
                run.text = std::move(out);
                if (!run.text.empty()) {
                    lastText = &run;
                }
            }
            std::vector<Inline> kept;
            for (Inline& run : rich.runs) {
                if (run.element == nullptr && !run.lineBreak && run.text.empty()) {
                    continue;
                }
                kept.push_back(std::move(run));
            }
            rich.runs = std::move(kept);
        }

        void setupRich(Builder& b, const Xaml::Node& node, const Props& p, const TextStyle& base, Rich& rich,
                       bool useTextAttribute) {
            TextStyle style = derive(base, p);
            rich.foreground = style.color;
            rich.align = textAlignment(p.get("TextAlignment"));
            rich.wrap = lower(p.get("TextWrapping")) != "nowrap";
            rich.lineHeight = number(p.get("LineHeight"), 0.0f);
            if (useTextAttribute && p.has("Text")) {
                rich.runs.push_back(textRun(p.get("Text"), style));
                return;
            }
            collectInlines(b, node, style, rich);
            normalize(rich);
        }

        void buildBlocks(Builder& b, const Xaml::Node& node, const TextStyle& base, std::vector<Block>& out) {
            for (const Xaml::Node& child : node.children) {
                if (child.isText() || child.name.find('.') != std::string::npos) {
                    continue;
                }
                std::string type = typeOf(child.name);
                Props p = propsOf(b, child, type);
                Block block;
                if (type == "Paragraph") {
                    block.type = 0;
                    block.margin = p.has("Margin") ? thickness(p.get("Margin")) : Thickness{0.0f, 6.0f, 0.0f, 6.0f};
                    setupRich(b, child, p, base, block.rich, false);
                } else if (type == "List") {
                    block.type = 1;
                    block.margin = p.has("Margin") ? thickness(p.get("Margin")) : Thickness{20.0f, 6.0f, 0.0f, 6.0f};
                    block.marker = brushOf(p.get("Foreground"));
                    block.markerSize = base.size;
                    std::string marker = lower(p.get("MarkerStyle"));
                    block.markerStyle = marker == "none" || marker == "0" ? 0
                            : marker == "decimal" || marker == "9"        ? 2
                                                                          : 1;
                    for (const Xaml::Node& item : child.children) {
                        if (item.isText() || typeOf(item.name) != "ListItem") {
                            continue;
                        }
                        Props ip = propsOf(b, item, "ListItem");
                        if (ip.has("Margin")) {
                            block.itemMargin = thickness(ip.get("Margin"));
                        }
                        std::vector<Block> blocks;
                        buildBlocks(b, item, derive(base, ip), blocks);
                        block.items.push_back(std::move(blocks));
                    }
                } else if (type == "Section" || type == "ListItem") {
                    block.type = 3;
                    block.margin = thickness(p.get("Margin"));
                    buildBlocks(b, child, derive(base, p), block.blocks);
                } else if (type == "BlockUIContainer") {
                    block.type = 2;
                    block.margin = thickness(p.get("Margin"));
                    for (const Xaml::Node& inner : child.children) {
                        if (auto built = build(b, inner)) {
                            if (built->kind == Kind::Code) {
                                built->block = true;
                            }
                            block.ui = std::move(built);
                            break;
                        }
                    }
                } else if (type == "Table") {
                    continue;
                } else {
                    block.type = 2;
                    block.ui = build(b, child);
                    if (!block.ui) {
                        continue;
                    }
                }
                out.push_back(std::move(block));
            }
        }

        void common(Element& e, const Props& p) {
            e.margin = thickness(p.get("Margin"));
            if (p.has("Padding")) {
                e.padding = thickness(p.get("Padding"));
                e.paddingSet = true;
            }
            e.width = length(p.get("Width"));
            e.height = length(p.get("Height"));
            e.minWidth = std::max(0.0f, number(p.get("MinWidth"), 0.0f));
            e.minHeight = std::max(0.0f, number(p.get("MinHeight"), 0.0f));
            e.maxWidth = number(p.get("MaxWidth"), INF);
            e.maxHeight = number(p.get("MaxHeight"), INF);
            e.hAlign = alignment(p.get("HorizontalAlignment"));
            e.vAlign = alignment(p.get("VerticalAlignment"));
            std::string visibility = lower(trim(p.get("Visibility")));
            e.collapsed = visibility == "collapsed";
            e.hidden = visibility == "hidden";
            e.opacity = std::clamp(number(p.get("Opacity"), 1.0f), 0.0f, 1.0f);
            e.toolTip = p.get("ToolTip");
            e.hitTest = lower(trim(p.get("IsHitTestVisible"))) != "false";
            e.column = std::max(0, (int) number(p.get("Grid.Column"), 0.0f));
            e.row = std::max(0, (int) number(p.get("Grid.Row"), 0.0f));
            e.columnSpan = std::max(1, (int) number(p.get("Grid.ColumnSpan"), 1.0f));
            e.rowSpan = std::max(1, (int) number(p.get("Grid.RowSpan"), 1.0f));
        }

        void actionsOf(Builder& b, const Xaml::Node& node, const Props& p, Element& e) {
            std::string type = trim(p.get("EventType"));
            if (!type.empty()) {
                e.actions.push_back(Action{type, p.get("EventData")});
            }
            for (const Xaml::Node& child : node.children) {
                if (child.isText() || child.name.size() < 7 ||
                    child.name.compare(child.name.size() - 7, 7, ".Events") != 0) {
                    continue;
                }
                std::vector<const Xaml::Node*> events;
                for (const Xaml::Node& inner : child.children) {
                    if (inner.isText()) {
                        continue;
                    }
                    if (typeOf(inner.name) == "CustomEvent") {
                        events.push_back(&inner);
                    } else {
                        for (const Xaml::Node& event : inner.children) {
                            if (!event.isText() && typeOf(event.name) == "CustomEvent") {
                                events.push_back(&event);
                            }
                        }
                    }
                }
                for (const Xaml::Node* event : events) {
                    const std::string* eventType = event->attribute("Type");
                    const std::string* eventData = event->attribute("Data");
                    if (eventType != nullptr) {
                        e.actions.push_back(
                                Action{trim(b.resolve(*eventType)), eventData != nullptr ? b.resolve(*eventData) : ""});
                    }
                }
            }
        }

        void addChildren(Builder& b, const Xaml::Node& node, Element& e) {
            for (const Xaml::Node& child : node.children) {
                if (auto built = build(b, child)) {
                    e.children.push_back(std::move(built));
                }
            }
        }

        std::vector<Def> definitions(Builder& b, const Xaml::Node& node, const std::string& suffix, bool columns) {
            std::vector<Def> out;
            for (const Xaml::Node& child : node.children) {
                if (child.isText() || child.name.size() < suffix.size() ||
                    child.name.compare(child.name.size() - suffix.size(), suffix.size(), suffix) != 0) {
                    continue;
                }
                for (const Xaml::Node& def : child.children) {
                    if (def.isText()) {
                        continue;
                    }
                    Props p = propsOf(b, def, typeOf(def.name));
                    std::string size = lower(trim(p.get(columns ? "Width" : "Height", "*")));
                    Def d;
                    if (size == "auto") {
                        d.type = 1;
                    } else if (!size.empty() && size.back() == '*') {
                        d.type = 2;
                        d.value = std::max(0.0f, number(size.substr(0, size.size() - 1), 1.0f));
                    } else {
                        d.type = 0;
                        d.value = number(size, 0.0f);
                    }
                    d.min = std::max(0.0f, number(p.get(columns ? "MinWidth" : "MinHeight"), 0.0f));
                    d.max = number(p.get(columns ? "MaxWidth" : "MaxHeight"), INF);
                    out.push_back(d);
                }
            }
            return out;
        }

        const Xaml::Node* findChild(const Xaml::Node& node, const std::string& type, int depth = 0) {
            if (depth >= MAX_BUILD_DEPTH) {
                return nullptr;
            }
            for (const Xaml::Node& child : node.children) {
                if (child.isText()) {
                    continue;
                }
                if (typeOf(child.name) == type) {
                    return &child;
                }
                if (const Xaml::Node* inner = findChild(child, type, depth + 1)) {
                    return inner;
                }
            }
            return nullptr;
        }

        struct DepthGuard {
            int& depth;
            explicit DepthGuard(int& d) : depth(d) {
                depth++;
            }
            ~DepthGuard() {
                depth--;
            }
        };

        std::unique_ptr<Element> build(Builder& b, const Xaml::Node& node) {
            if (node.isText() || node.name.find('.') != std::string::npos) {
                return nullptr;
            }
            if (b.counter >= MAX_BUILD_ELEMENTS) {
                if (b.error.empty()) {
                    b.error = std::string(I18n::tr("ui.home.xaml.too_many_elements"));
                }
                return nullptr;
            }
            if (b.depth >= MAX_BUILD_DEPTH) {
                if (b.error.empty()) {
                    b.error = std::string(I18n::tr("ui.home.xaml.page_nesting_too_deep"));
                }
                return nullptr;
            }
            DepthGuard depthGuard(b.depth);
            std::string type = typeOf(node.name);
            if (type == "String" || type == "Style" || type == "ControlTemplate" || type == "DataTemplate" ||
                type == "SolidColorBrush" || type == "ResourceDictionary" || type == "CustomEvent" ||
                type == "CustomEventCollection" || type == "Setter" || type == "Geometry" || type == "StreamGeometry" ||
                type == "PathGeometry" || type == "LinearGradientBrush" || type == "RadialGradientBrush" ||
                type == "ImageBrush" || type == "GradientStop" || type == "DropShadowEffect" || type == "BlurEffect" ||
                type == "Storyboard") {
                return nullptr;
            }
            bool scoped = pushResources(b, node);
            Props p = propsOf(b, node, type);
            auto e = std::make_unique<Element>();
            e->id = b.prefix + "#" + std::to_string(b.counter++);
            common(*e, p);
            actionsOf(b, node, p, *e);
            TextStyle base;
            base.size = TEXT_SIZE;

            if (type == "StackPanel" || type == "DockPanel" || type == "VirtualizingStackPanel") {
                e->kind = Kind::Stack;
                e->horizontal = lower(trim(p.get("Orientation"))) == "horizontal";
                addChildren(b, node, *e);
            } else if (type == "WrapPanel") {
                e->kind = lower(trim(p.get("Orientation"))) == "vertical" ? Kind::Stack : Kind::Wrap;
                addChildren(b, node, *e);
            } else if (type == "Grid" || type == "Canvas") {
                e->kind = Kind::Grid;
                e->columns = definitions(b, node, ".ColumnDefinitions", true);
                e->rows = definitions(b, node, ".RowDefinitions", false);
                addChildren(b, node, *e);
            } else if (type == "UniformGrid") {
                e->kind = Kind::Grid;
                addChildren(b, node, *e);
                int count = (int) e->children.size();
                float columnCount = std::max(0.0f, number(p.get("Columns"), 0.0f));
                float rowsCount = std::max(0.0f, number(p.get("Rows"), 0.0f));
                if (columnCount > 4096.0f || rowsCount > 4096.0f) {
                    b.error = std::string(I18n::tr("ui.home.xaml.uniform_grid_limit"));
                    columnCount = rowsCount = 0.0f;
                }
                int cols = (int) columnCount;
                int rows = (int) rowsCount;
                if (cols <= 0) {
                    cols = rows > 0 ? count / rows + (count % rows != 0)
                                    : std::max(1, (int) std::ceil(std::sqrt((float) std::max(1, count))));
                }
                cols = std::max(1, cols);
                int rowCount = std::max(1, count / cols + (count % cols != 0));
                e->columns.assign((size_t) cols, Def{});
                e->rows.assign((size_t) rowCount, Def{1, 1.0f, 0.0f, INF});
                for (int i = 0; i < count; i++) {
                    e->children[(size_t) i]->column = i % cols;
                    e->children[(size_t) i]->row = i / cols;
                    e->children[(size_t) i]->columnSpan = 1;
                    e->children[(size_t) i]->rowSpan = 1;
                }
            } else if (type == "GroupBox") {
                e->kind = Kind::Border;
                e->groupBox = true;
                e->background = brushProp(b, node, p, "Background");
                std::fill(std::begin(e->corners), std::end(e->corners), 8.0f);
                if (!e->paddingSet) {
                    e->padding = Thickness{10.0f, 6.0f, 10.0f, 8.0f};
                }
                if (!p.has("Margin")) {
                    e->margin = Thickness{0.0f, 0.0f, 8.0f, 8.0f};
                }
                e->minWidth = std::max(e->minWidth, 64.0f);
                auto stack = std::make_unique<Element>();
                stack->kind = Kind::Stack;
                stack->id = b.prefix + "#" + std::to_string(b.counter++);
                std::string header = p.get("Header");
                if (!header.empty()) {
                    Brush muted;
                    muted.kind = 5;
                    stack->children.push_back(textElement(b, header, UiWidgets::TEXT_SMALL, UiFont::MEDIUM, muted));
                }
                if (p.has("Content")) {
                    stack->children.push_back(textElement(b, p.get("Content"), 16.0f, UiFont::BOLD, Brush{}));
                } else {
                    addChildren(b, node, *stack);
                }
                e->children.push_back(std::move(stack));
            } else if (type == "Border" || type == "ScrollViewer" || type == "Viewbox" || type == "Expander") {
                e->kind = Kind::Border;
                e->background = brushProp(b, node, p, "Background");
                e->borderBrush = brushProp(b, node, p, "BorderBrush");
                e->borderThickness = thickness(p.get("BorderThickness"));
                std::vector<float> radius = numbers(p.get("CornerRadius"));
                if (radius.size() == 1) {
                    std::fill(std::begin(e->corners), std::end(e->corners), radius[0]);
                } else if (radius.size() >= 4) {
                    std::copy(radius.begin(), radius.begin() + 4, std::begin(e->corners));
                }
                if (!e->paddingSet) {
                    e->padding = Thickness{};
                }
                addChildren(b, node, *e);
            } else if (type == "ContentControl" || type == "ContentPresenter" || type == "Label") {
                e->kind = Kind::Border;
                std::string content = p.get("Content");
                const Xaml::Node* templ = nullptr;
                if (const std::string* raw = node.attribute("Template")) {
                    templ = b.resource(*raw);
                }
                if (templ != nullptr && typeOf(templ->name) == "ControlTemplate") {
                    if (std::find(b.templates.begin(), b.templates.end(), templ) != b.templates.end()) {
                        b.error = std::string(I18n::tr("ui.home.xaml.template_cycle"));
                    } else if (b.templates.size() >= MAX_TEMPLATE_DEPTH) {
                        b.error = std::string(I18n::tr("ui.home.xaml.template_nesting_too_deep"));
                    } else if (b.counter >= MAX_BUILD_ELEMENTS) {
                        b.error = std::string(I18n::tr("ui.home.xaml.too_many_elements"));
                    } else {
                        std::string saved = b.content;
                        b.content = content;
                        b.templates.push_back(templ);
                        addChildren(b, *templ, *e);
                        b.templates.pop_back();
                        b.content = saved;
                    }
                } else if (!content.empty()) {
                    auto text = std::make_unique<Element>();
                    text->kind = Kind::Text;
                    text->id = b.prefix + "#" + std::to_string(b.counter++);
                    TextStyle style = derive(base, p);
                    text->rich.foreground = style.color;
                    text->rich.runs.push_back(textRun(content, style));
                    e->children.push_back(std::move(text));
                } else {
                    addChildren(b, node, *e);
                }
            } else if (type == "MyCard") {
                e->kind = Kind::Card;
                e->title = clean(p.get("Title"));
                e->canSwap = isTrue(p.get("CanSwap"));
                e->swapped = e->canSwap && (isTrue(p.get("IsSwapped")) || isTrue(p.get("IsSwaped")));
                e->open = e->swapped ? 0.0f : 1.0f;
                addChildren(b, node, *e);
            } else if (type == "TextBlock") {
                e->kind = Kind::Text;
                e->background = brushProp(b, node, p, "Background");
                setupRich(b, node, p, base, e->rich, true);
            } else if (type == "FlowDocumentScrollViewer" || type == "FlowDocumentReader" ||
                       type == "FlowDocumentPageViewer" || type == "RichTextBox" || type == "FlowDocument") {
                const Xaml::Node* doc = type == "FlowDocument" ? &node : findChild(node, "FlowDocument");
                if (doc == nullptr) {
                    if (scoped) {
                        b.scopes.pop_back();
                    }
                    return nullptr;
                }
                e->kind = Kind::Flow;
                Props dp = doc == &node ? p : propsOf(b, *doc, "FlowDocument");
                TextStyle style = derive(base, dp);
                if (!dp.has("FontSize")) {
                    style.size = 14.0f;
                }
                buildBlocks(b, *doc, style, e->blocks);
            } else if (type == "MyImage" || type == "Image") {
                e->kind = Kind::Image;
                e->source = trim(p.get("Source"));
                e->fallback = trim(p.get("FallbackSource"));
                e->stretch = stretchOf(p.get("Stretch"), UNIFORM);
            } else if (type == "Path") {
                e->kind = Kind::Path;
                e->data = p.get("Data");
                e->fill = brushProp(b, node, p, "Fill");
                if (!e->fill.set()) {
                    e->fill = brushProp(b, node, p, "Stroke");
                }
                e->stretch = stretchOf(p.get("Stretch"), UNIFORM);
            } else if (type == "Line") {
                e->kind = Kind::Line;
                e->x1 = number(p.get("X1"), 0.0f);
                e->y1 = number(p.get("Y1"), 0.0f);
                e->x2 = number(p.get("X2"), 0.0f);
                e->y2 = number(p.get("Y2"), 0.0f);
                e->stroke = brushProp(b, node, p, "Stroke");
                e->strokeThickness = std::max(0.5f, number(p.get("StrokeThickness"), 1.0f));
                e->stretch = stretchOf(p.get("Stretch"), NONE);
            } else if (type == "Rectangle" || type == "Ellipse") {
                e->kind = Kind::Shape;
                e->ellipse = type == "Ellipse";
                e->fill = brushProp(b, node, p, "Fill");
                e->stroke = brushProp(b, node, p, "Stroke");
                e->strokeThickness = number(p.get("StrokeThickness"), 1.0f);
                e->radius = number(p.get("RadiusX"), 0.0f);
            } else if (type == "MyHint") {
                e->kind = Kind::Hint;
                std::string theme = lower(trim(p.get("Theme")));
                bool warn = !p.has("IsWarn") || isTrue(p.get("IsWarn"));
                e->theme = theme == "blue" ? 0 : theme == "yellow" ? 1 : theme == "red" ? 2 : (warn ? 2 : 0);
                TextStyle style = base;
                style.size = CONTROL_SIZE;
                e->rich.runs.push_back(textRun(p.get("Text"), style));
            } else if (type == "MyButton" || type == "Button") {
                e->kind = Kind::Button;
                e->text = clean(p.has("Text") ? p.get("Text") : p.get("Content"));
                std::string color = lower(trim(p.get("ColorType")));
                e->theme = color == "highlight" ? 1 : color == "red" ? 2 : 0;
            } else if (type == "MyTextButton") {
                e->kind = Kind::TextButton;
                e->text = clean(p.has("Text") ? p.get("Text") : trim(textOf(node)));
                e->fontSize = number(p.get("FontSize"), CONTROL_SIZE);
            } else if (type == "MyIconTextButton") {
                e->kind = Kind::IconTextButton;
                e->text = clean(p.get("Text"));
                e->data = p.get("Logo");
                e->logoScale = std::clamp(number(p.get("LogoScale"), 1.0f), 0.2f, 3.0f);
                e->theme = lower(trim(p.get("ColorType"))) == "highlight" ? 1 : 0;
            } else if (type == "MyIconButton") {
                e->kind = Kind::IconButton;
                e->data = p.get("Logo");
                e->logoScale = std::clamp(number(p.get("LogoScale"), 1.0f), 0.2f, 3.0f);
                std::string theme = lower(trim(p.get("Theme")));
                e->theme = theme == "white" ? 1 : theme == "black" ? 2 : theme == "red" ? 3 : 0;
            } else if (type == "MyListItem") {
                e->kind = Kind::ListItem;
                e->source = trim(p.get("Logo"));
                e->logoScale = number(p.get("LogoScale"), 1.0f);
                e->title = clean(p.get("Title"));
                e->info = clean(p.get("Info"));
                e->clickable = lower(trim(p.get("Type"))) == "clickable" && !e->actions.empty();
                if (e->title.empty() && !e->actions.empty()) {
                    std::string data = e->actions.front().data;
                    size_t slash = data.find_last_of("/\\");
                    e->title = slash == std::string::npos ? data : data.substr(slash + 1);
                    size_t dot = e->title.rfind(".json");
                    if (dot != std::string::npos) {
                        e->title.resize(dot);
                    }
                    e->clickable = true;
                }
            } else if (type == "MyLoading") {
                e->kind = Kind::Loading;
                e->text = clean(p.get("Text"));
            } else if (type == "TextBox") {
                e->kind = Kind::Code;
                e->text = p.has("Text") ? p.get("Text") : textOf(node);
                e->fontSize = std::clamp(number(p.get("FontSize"), CONTROL_SIZE), 8.0f, 32.0f);
                e->block = lower(p.get("TextWrapping")) == "wrap" || isTrue(p.get("AcceptsReturn"));
                e->height = NAN;
            } else if (type == "Separator") {
                e->kind = Kind::Rule;
            } else if (type == "MyCheckBox" || type == "MyRadioBox" || type == "CheckBox" || type == "RadioButton") {
                e->kind = Kind::Text;
                TextStyle style = derive(base, p);
                e->rich.runs.push_back(textRun(p.has("Text") ? p.get("Text") : p.get("Content"), style));
            } else {
                e->kind = Kind::Stack;
                addChildren(b, node, *e);
                if (e->children.empty()) {
                    if (scoped) {
                        b.scopes.pop_back();
                    }
                    return nullptr;
                }
            }
            if (scoped) {
                b.scopes.pop_back();
            }
            return e;
        }
    }

    std::unique_ptr<Element> buildDocument(const Xaml::Document& parsed, const std::string& id, std::string& error) {
        Builder b;
        b.prefix = id;
        auto root = std::make_unique<Element>();
        root->kind = Kind::Stack;
        root->id = id;
        for (const Xaml::Node& node : parsed.roots) {
            if (auto built = build(b, node)) {
                root->children.push_back(std::move(built));
            }
            if (!b.error.empty()) {
                error = std::move(b.error);
                return nullptr;
            }
        }
        return root;
    }
}
