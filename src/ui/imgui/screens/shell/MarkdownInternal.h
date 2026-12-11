#pragma once

#include "ui/imgui/screens/shell/Markdown.h"

#include <cstddef>
#include <cstdint>
#include <list>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Markdown::detail {

    struct Tag {
        std::string name;
        std::vector<std::pair<std::string, std::string>> attrs;
        bool closing = false;
        bool selfClosing = false;

        std::string attr(const char* key) const {
            for (const auto& [attrName, value] : attrs) {
                if (attrName == key) {
                    return value;
                }
            }
            return std::string();
        }
    };

    char32_t nextCode(std::string_view text, size_t& i);
    std::string lower(std::string_view text);
    bool space(char c);
    bool punct(char c);
    std::string_view trim(std::string_view text);
    bool entityAt(std::string_view text, size_t i, std::string& out, size_t& end);
    std::string decode(std::string_view text);
    std::string clean(std::string_view text);
    bool readTag(std::string_view text, size_t at, Tag& tag, size_t& end);
    float pixels(const std::string& value, float& percent);
    bool isVoid(const std::string& name);
    bool isContainer(const std::string& name);
    uint16_t styleOf(const Tag& tag);

    class Builder {
    public:
        explicit Builder(Doc& target);

        int link(const std::string& url);
        void block(Block&& b);
        Block& push(Block&& b);
        size_t depth() const;
        void popTo(size_t size);
        void html(std::string_view raw);
        void finish();

    private:
        struct Frame {
            std::string tag;
            Block* block = nullptr;
            uint16_t style = 0;
            int link = -1;
            bool cell = false;
            bool summary = false;
            bool header = false;
        };

        Doc& doc;
        std::vector<Frame> frames;
        Block* para = nullptr;
        std::list<Block>* paraIn = nullptr;
        std::set<std::string> unknown;

        static bool holds(const Block* b);
        std::list<Block>& container();
        std::vector<Span>* inlineTarget(bool create);
        uint16_t currentStyle() const;
        int currentLink() const;
        Block* openBlock(Block::Kind kind);
        bool inCell() const;
        static size_t findClose(std::string_view raw, size_t from, const std::string& name);
        void preBlock(std::string_view inner);
        void text(std::string_view raw);
        void breakLine();
        void image(const Tag& tag);
        void video(const std::string& src);
        void closeUntilBelow(const char* name, Block::Kind stop);
        void open(const Tag& tag);
        void pushTransparent(const std::string& name, uint16_t style = 0);
        void close(const std::string& name);
        static bool visible(const std::vector<Span>& spans);
        static void tidySpans(std::vector<Span>& spans);
        static void tidy(std::list<Block>& blocks);
    };

    std::vector<Span> parseInlines(const std::string& text, Builder& out,
                                   const std::map<std::string, std::string>& refs);
}
