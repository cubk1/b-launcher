#include "ui/imgui/screens/downloads/DownloadsScreenInternal.h"
#include "ui/imgui/screens/downloads/SourceMarks.h"
#include "ui/imgui/screens/shell/Page.h"
#include "app/downloads/Modrinth.h"
#include "app/system/Config.h"

#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/value/Bind.h"
#include "ui/imgui/widget/TextFieldWidget.h"

#include "imgui.h"

#include <core/base/i18n.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace DownloadsScreen::detail {

    namespace {
        constexpr float FILTER_ROW = 26.0f;
        constexpr float GROUP_HEAD = 30.0f;
        constexpr double TYPING_PAUSE = 0.4;
        const char* const SOURCES_OWNER = "downloads#sources";
        const char* const SORT_BUTTON = "downloads#sortButton";

        double typedAt = 0.0;

        bool contains(const std::vector<std::string>& list, const std::string& value) {
            return std::find(list.begin(), list.end(), value) != list.end();
        }

        bool containsSource(const std::vector<Source>& list, Source value) {
            return std::find(list.begin(), list.end(), value) != list.end();
        }

        void flip(std::vector<std::string>& list, const std::string& value) {
            auto at = std::find(list.begin(), list.end(), value);
            if (at != list.end()) {
                list.erase(at);
            } else {
                list.push_back(value);
            }
        }

        Source sourceOf(const std::string& name) {
            return name == "CurseForge" ? Source::CurseForge : Source::Modrinth;
        }

        std::vector<std::string> sourceOptions() {
            std::vector<std::string> out;
            for (Source each : {Source::Modrinth, Source::CurseForge}) {
                if (ProjectBrowser::supports(each, state.query.kind)) {
                    out.push_back(Addons::sourceName(each));
                }
            }
            return out;
        }

        const char* kindKey(Kind kind) {
            switch (kind) {
                case Kind::Modpack: return "modpack";
                case Kind::ResourcePack: return "resourcepack";
                case Kind::Shader: return "shader";
                case Kind::Datapack: return "datapack";
                case Kind::World: return "world";
                default: return "mod";
            }
        }

        bool sourceOff(Kind kind, const std::string& name) {
            const nlohmann::json& doc = Config::data();
            auto all = doc.find("browseSources");
            if (all == doc.end() || !all->is_object()) {
                return false;
            }
            auto mine = all->find(kindKey(kind));
            if (mine == all->end() || !mine->is_array()) {
                return false;
            }
            for (const nlohmann::json& each : *mine) {
                if (each.is_string() && each.get<std::string>() == name) {
                    return true;
                }
            }
            return false;
        }

        void rememberSources() {
            nlohmann::json off = nlohmann::json::array();
            for (const std::string& option : sourceOptions()) {
                if (!contains(state.chosen, option)) {
                    off.push_back(option);
                }
            }
            nlohmann::json& all = Config::data()["browseSources"];
            if (!all.is_object()) {
                all = nlohmann::json::object();
            }
            if (off.empty()) {
                all.erase(kindKey(state.query.kind));
            } else {
                all[kindKey(state.query.kind)] = off;
            }
            Config::save();
        }

        std::vector<Addons::Source> loaderSources() {
            std::vector<Source> out;
            for (Source each : chosenSources()) {
                if (ProjectBrowser::hasLoaders(each, state.query.kind)) {
                    out.push_back(each);
                }
            }
            return out;
        }

        std::vector<std::string> loaderTags() {
            return ProjectBrowser::loaderTagsOf(loaderSources(), state.query.kind);
        }

        std::shared_ptr<ModeBinding> loaderChoice() {
            auto choice = std::make_shared<ModeBinding>(
                    "downloads#loaderFilter",
                    [] {
                        return state.query.loaders.size() == 1 ? state.query.loaders.front()
                                                               : std::string(ANY_LOADER_OPTION);
                    },
                    [](const std::string& option) {
                        state.query.loaders.clear();
                        state.loaderFilter.clear();
                        if (option != ANY_LOADER_OPTION) {
                            state.query.loaders.push_back(option);
                            state.loaderFilter = option;
                        }
                        state.query.page = 0;
                    },
                    [] {
                        std::vector<std::string> tags = {ANY_LOADER_OPTION};
                        for (const std::string& loader : loaderTags()) {
                            tags.push_back(loader);
                        }
                        return tags;
                    });
            choice->labelWith([](const std::string& option) {
                return option == ANY_LOADER_OPTION ? std::string(I18n::tr("ui.downloads.filter.all_loaders"))
                                                   : Modrinth::label(option);
            });
            choice->icon(ANY_LOADER_OPTION, 0xf12e);
            for (const std::string& loader : loaderTags()) {
                if (uint32_t image = loaderImage(loader)) {
                    choice->image(loader, image);
                } else {
                    choice->icon(loader, 0xf12e);
                }
            }
            return choice;
        }

        int sortGlyph(Addons::Sort sort) {
            switch (sort) {
                case Addons::Sort::Relevance: return 0xf002;
                case Addons::Sort::Downloads: return 0xf019;
                case Addons::Sort::Follows: return 0xf004;
                case Addons::Sort::Newest: return 0xf271;
                case Addons::Sort::Updated: return 0xf2f1;
                case Addons::Sort::Popularity: return 0xf06d;
                case Addons::Sort::Name: return 0xf15d;
            }
            return 0;
        }

        std::string sortKey(Addons::Sort sort) {
            switch (sort) {
                case Addons::Sort::Downloads: return "downloads.sort.downloads";
                case Addons::Sort::Follows: return "downloads.sort.follows";
                case Addons::Sort::Newest: return "downloads.sort.newest";
                case Addons::Sort::Updated: return "downloads.sort.updated";
                case Addons::Sort::Popularity: return "downloads.sort.popularity";
                case Addons::Sort::Name: return "common.name";
                default: return "downloads.sort.relevance";
            }
        }

        std::shared_ptr<Choice> sortChoice() {
            std::vector<std::pair<Addons::Sort, std::string>> options;
            for (const ProjectBrowser::SortOption& option : ProjectBrowser::sorts()) {
                options.emplace_back(option.sort, sortKey(option.sort));
            }
            auto choice = ModeBinding::mappedTranslated<Addons::Sort>(
                    "downloads#sort", [] { return state.query.sort; },
                    [](Addons::Sort sort) {
                        state.query.sort = sort;
                        state.query.page = 0;
                    },
                    options, "downloads.sort.relevance");
            for (const auto& [sort, key] : options) {
                choice->icon(key, sortGlyph(sort));
            }
            return choice;
        }

        // The order of the results, as the icon of the one in use: the popup keeps the list, this its only face.
        void sortButton(float x, float y, float size, bool blocked) {
            bool open = NewUi::popupOpen && NewUi::popupSource == SORT_BUTTON;
            bool hovered = !blocked && NewUi::hit(x, y, size, size);
            float lit = UiState::motion(std::string(SORT_BUTTON) + "#hover", hovered ? 1.0f : (open ? 1.0f : 0.0f),
                                        18.0f);
            if (lit > 0.001f) {
                UiRender::roundRect(x, y, size, size, 5.0f, UiTheme::overlay(Ui::round(22 * lit)));
            }
            int glyph = sortGlyph(state.query.sort);
            if (glyph == 0) {
                glyph = 0xf002;
            }
            UiWidgets::icon(Ui::glyph(glyph), x + size * 0.5f, y + size * 0.5f,
                            UiRender::mix(UiTheme::textMuted(), UiTheme::textPrimary(), lit), 10.0f);
            if (hovered && !open) {
                std::string hint = I18n::trf("ui.downloads.filter.sort_tooltip", I18n::tr(sortKey(state.query.sort)));
                Page::tooltip(hint, x, y, size, size);
            }
            float popupW = 120.0f;
            for (const ProjectBrowser::SortOption& option : ProjectBrowser::sorts()) {
                popupW = std::max(popupW,
                                  std::ceil(UiFont::width(option.label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 52.0f));
            }
            if (open) {
                NewUi::popupAnchorX = x + size - popupW;
                NewUi::popupAnchorY = y + size;
                NewUi::popupWidth = popupW;
            }
            if (blocked || !NewUi::click(x, y, size, size)) {
                return;
            }
            UiSound::request(UiSound::TICK);
            NewUi::openChoice(sortChoice(), x + size - popupW, y + size + 4.0f, popupW, SORT_BUTTON);
        }

        class SourceChoice : public Choice {
        public:
            SourceChoice() : Choice(SOURCES_OWNER) {}

            std::vector<std::string> options() override {
                return sourceOptions();
            }

            bool multi() override {
                return true;
            }

            bool selected(const std::string& option) override {
                return contains(chosenNames(), option);
            }

            void choose(const std::string& option) override {
                flip(chosenNames(), option);
                rememberSources();
                state.query.page = 0;
            }

            bool optionMark(const std::string&) override {
                return true;
            }

            void paintOptionMark(const std::string& option, float x, float y, float size) override {
                Source each = sourceOf(option);
                SourceMarks::draw(each, x, y, size, SourceMarks::brand(each));
            }

            std::string label() override {
                std::vector<std::string> allOptions = sourceOptions();
                std::vector<std::string> active;
                for (const std::string& option : allOptions) {
                    if (contains(chosenNames(), option)) {
                        active.push_back(option);
                    }
                }
                if (active.empty()) {
                    return std::string(I18n::tr("ui.downloads.filter.no_source"));
                }
                if (allOptions.size() == 1) {
                    return allOptions.front();
                }
                if (active.size() == allOptions.size()) {
                    return std::string(I18n::tr("ui.downloads.filter.all_sources"));
                }
                return active.size() == 1 ? active.front()
                                          : I18n::trf("ui.downloads.filter.sources_count", active.size());
            }
        };

        std::shared_ptr<Choice> sourceChoice() {
            return std::make_shared<SourceChoice>();
        }

        std::shared_ptr<TextBinding> nameValue() {
            static std::shared_ptr<TextBinding> value = [] {
                auto binding = std::make_shared<TextBinding>(
                        NAME_OWNER, [] { return state.typed; },
                        [](const std::string& text) {
                            state.typed = text;
                            if (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter)) {
                                state.query.text = Ui::trim(text);
                                state.query.page = 0;
                            }
                        },
                        "");
                binding->hintKey("ui.downloads.filter.search_hint");
                binding->limit = 100;
                return binding;
            }();
            return value;
        }

        int categoryGlyph(const std::string& name) {
            static const std::map<std::string, int> glyphs = {
                    {"adventure", 0xf14e},      {"cursed", 0xf188},
                    {"decoration", 0xf015},     {"economy", 0xf155},
                    {"equipment", 0xf3ed},      {"food", 0xf787},
                    {"game-mechanics", 0xf1de}, {"library", 0xf02d},
                    {"magic", 0xf0d0},          {"management", 0xf233},
                    {"minigame", 0xf559},       {"mobs", 0xf6d5},
                    {"optimization", 0xf0e7},   {"social", 0xf075},
                    {"storage", 0xf187},        {"technology", 0xf2db},
                    {"transportation", 0xf0d1}, {"utility", 0xf0b1},
                    {"worldgen", 0xf57d},       {"combat", 0xf6e3},
                    {"challenging", 0xf6cf},    {"kitchen-sink", 0xf0c9},
                    {"lightweight", 0xf0e7},    {"multiplayer", 0xf233},
                    {"quests", 0xf559},         {"audio", 0xf001},
                    {"blocks", 0xf1b2},         {"entities", 0xf1b0},
                    {"environment", 0xf185},    {"items", 0xf3ed},
                    {"models", 0xf1b2},         {"gui", 0xf03e},
                    {"fonts", 0xf031},          {"realistic", 0xf03e},
                    {"cartoon", 0xf1fc},        {"fantasy", 0xf0d0},
                    {"foliage", 0xf06c},        {"atmosphere", 0xf0c2},
                    {"shadows", 0xf186},        {"reflections", 0xf5fd},
            };
            auto found = glyphs.find(name);
            return found != glyphs.end() ? found->second : 0xf02b;
        }

        bool filterRow(const std::string& id, const std::string& text, int glyph, uint32_t image, bool on, float y,
                       bool blocked) {
            float x = Page::left();
            float w = sideW();
            bool hovered = !blocked && NewUi::hit(x, y, w, FILTER_ROW);
            float lit = UiState::motion(id + "#on", on ? 1.0f : 0.0f, 16.0f);
            float hover = UiState::motion(id + "#hover", hovered ? 1.0f : 0.0f, 20.0f);
            if (lit > 0.001f) {
                UiRender::roundRect(x, y + 1.0f, w, FILTER_ROW - 2.0f, 7.0f, UiTheme::accentSoft(Ui::round(36 * lit)));
            }
            if (hover > 0.001f) {
                UiRender::roundRect(x, y + 1.0f, w, FILTER_ROW - 2.0f, 7.0f, UiTheme::overlay(Ui::round(10 * hover)));
            }
            uint32_t ink = UiRender::mix(UiTheme::textSecondary(), UiTheme::accentText(), lit);
            if (image != 0) {
                UiRender::texture(image, x + 10.0f, y + (FILTER_ROW - 14.0f) * 0.5f, 14.0f, 14.0f);
            } else {
                UiWidgets::iconBeside(Ui::glyph(glyph), x + 17.0f, text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, y,
                                      FILTER_ROW, UiRender::mix(UiTheme::textMuted(), UiTheme::accentText(), lit),
                                      10.0f);
            }
            std::string shown = fitEnd(text, w - 34.0f - 22.0f, UiWidgets::TEXT_CONTROL);
            UiRender::textY(shown, x + 32.0f, y, FILTER_ROW, ink, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            if (hovered && shown != text) {
                Page::tooltip(text, x, y, w, FILTER_ROW);
            }
            if (lit > 0.01f) {
                float saved = UiRender::alphaMul;
                UiRender::alphaMul = saved * lit;
                UiWidgets::check(x + w - 14.0f, y + FILTER_ROW * 0.5f, UiTheme::accentText(), 8.0f);
                UiRender::alphaMul = saved;
            }
            if (!blocked && NewUi::click(x, y, w, FILTER_ROW)) {
                UiSound::request(UiSound::TICK);
                return true;
            }
            return false;
        }

        bool groupHead(const std::string& key, const std::string& title, float y, bool blocked) {
            float w = sideW();
            bool open = state.folded.count(key) == 0;
            bool hovered = !blocked && NewUi::hit(Page::left(), y, w, GROUP_HEAD);
            uint32_t ink = hovered ? UiTheme::textPrimary() : UiTheme::textSecondary();
            UiRender::textY(fitEnd(title, w - 26.0f, UiWidgets::TEXT_BODY), Page::left() + 4.0f, y, GROUP_HEAD, ink,
                            UiFont::MEDIUM, UiWidgets::TEXT_BODY);
            float turn = UiState::motion("downloads#group#" + key, open ? 1.0f : 0.0f, 16.0f);
            float cx = Page::left() + w - 12.0f;
            float cy = y + GROUP_HEAD * 0.5f;
            float saved = UiRender::alphaMul;
            UiRender::alphaMul = saved * turn;
            UiWidgets::icon(Ui::glyph(0xf077), cx, cy, UiTheme::textMuted(), 9.0f);
            UiRender::alphaMul = saved * (1.0f - turn);
            UiWidgets::icon(Ui::glyph(0xf078), cx, cy, UiTheme::textMuted(), 9.0f);
            UiRender::alphaMul = saved;
            if (!blocked && NewUi::click(Page::left(), y, w, GROUP_HEAD)) {
                UiSound::request(UiSound::TICK);
                if (open) {
                    state.folded.insert(key);
                } else {
                    state.folded.erase(key);
                }
            }
            return open;
        }

        struct Filter {
            std::string id;
            std::string text;
            int glyph;
            uint32_t image;
            bool on;
            std::function<void()> click;
        };

        bool inSight(float y, float h, float top, float bottom) {
            return y + h >= top && y <= bottom;
        }

        float groupHeight(const std::string& key, size_t rows, float afterH = 0.0f) {
            return GROUP_HEAD + (state.folded.count(key) == 0 ? (float) rows * FILTER_ROW + afterH : 0.0f) + 6.0f;
        }

        float group(const std::string& key, const std::string& title, const std::vector<Filter>& rows, float y,
                    float top, float bottom, bool blocked, const std::function<void(float)>& after = nullptr,
                    float afterH = 0.0f) {
            float start = y;
            bool open = state.folded.count(key) == 0;
            if (inSight(y, GROUP_HEAD, top, bottom)) {
                open = groupHead(key, title, y, blocked);
            }
            y += GROUP_HEAD;
            if (!open) {
                return y - start + 6.0f;
            }
            for (const Filter& row : rows) {
                if (inSight(y, FILTER_ROW, top, bottom) &&
                    filterRow(row.id, row.text, row.glyph, row.image, row.on, y, blocked) && row.click) {
                    row.click();
                }
                y += FILTER_ROW;
            }
            if (after) {
                if (inSight(y, afterH, top, bottom)) {
                    after(y);
                }
                y += afterH;
            }
            return y - start + 6.0f;
        }

        std::string_view headerTitle(const std::string& header) {
            if (header == "features") {
                return I18n::tr("ui.downloads.filter.features");
            }
            if (header == "resolutions") {
                return I18n::tr("ui.downloads.filter.resolutions");
            }
            if (header == "performance impact") {
                return I18n::tr("ui.downloads.filter.performance");
            }
            return I18n::tr("ui.downloads.filter.categories");
        }

        bool chosenHere(const std::vector<std::string>& keys) {
            for (const std::string& key : keys) {
                if (contains(state.query.categories, key)) {
                    return true;
                }
            }
            return false;
        }

        void flipKeys(const std::vector<std::string>& keys) {
            bool on = chosenHere(keys);
            for (const std::string& key : keys) {
                auto at = std::find(state.query.categories.begin(), state.query.categories.end(), key);
                if (on) {
                    if (at != state.query.categories.end()) {
                        state.query.categories.erase(at);
                    }
                } else if (at == state.query.categories.end()) {
                    state.query.categories.push_back(key);
                }
            }
            state.query.page = 0;
        }

        std::string tagOf(const ProjectBrowser::MergedCategory& category) {
            for (const std::string& key : category.keys) {
                if (key.starts_with("mr:")) {
                    return key.substr(3);
                }
            }
            return std::string();
        }

        float categoryGroup(float y, float top, float bottom, const std::string& header, bool blocked) {
            std::vector<Filter> rows;
            for (const ProjectBrowser::MergedCategory& category :
                 ProjectBrowser::categories(chosenSources(), state.query.kind)) {
                std::string headerOf = category.header.empty() ? std::string("categories") : category.header;
                if (headerOf != header) {
                    continue;
                }
                std::string name = tagOf(category);
                std::vector<std::string> keys = category.keys;
                std::string rowId = "downloads#category#" + (keys.empty() ? category.label : keys.front());
                rows.push_back(Filter{rowId, category.label,
                                      categoryGlyph(name.empty() ? category.label : name), 0, chosenHere(keys),
                                      [keys] { flipKeys(keys); }});
            }
            if (rows.empty()) {
                return 0.0f;
            }
            return group(header, std::string(headerTitle(header)), rows, y, top, bottom, blocked);
        }
    }

    void restoreSources() {
        state.sourcesRestored = true;
        state.chosen.clear();
        for (Source each : {Source::Modrinth, Source::CurseForge}) {
            std::string name = Addons::sourceName(each);
            if (ProjectBrowser::supports(each, state.query.kind) && !sourceOff(state.query.kind, name)) {
                state.chosen.push_back(name);
            }
        }
    }

    std::vector<std::string>& chosenNames() {
        if (!state.sourcesRestored) {
            restoreSources();
        }
        return state.chosen;
    }

    std::vector<Source> chosenSources() {
        std::vector<Source> out;
        for (const std::string& name : chosenNames()) {
            Source each = sourceOf(name);
            if (ProjectBrowser::supports(each, state.query.kind) && !containsSource(out, each)) {
                out.push_back(each);
            }
        }
        if (out.empty() && !ProjectBrowser::supports(Source::Modrinth, state.query.kind)) {
            out.push_back(Source::CurseForge);
        }
        return out;
    }

    bool hasLoaders() {
        return !loaderSources().empty();
    }

    Addons::Query queryFor(Source from, const Addons::Query& base) {
        Addons::Query out = base;
        out.categories.clear();
        out.curseCategories.clear();
        std::string prefix = from == Source::CurseForge ? "cf:" : "mr:";
        for (const std::string& key : base.categories) {
            if (key.starts_with(prefix)) {
                (from == Source::CurseForge ? out.curseCategories : out.categories).push_back(key.substr(3));
            }
        }
        const std::vector<std::string>& tags = ProjectBrowser::loaderTags(from, base.kind);
        out.loaders.clear();
        for (const std::string& loader : base.loaders) {
            if (std::find(tags.begin(), tags.end(), loader) != tags.end()) {
                out.loaders.push_back(loader);
            }
        }
        return out;
    }

    void filters(float y, int total, bool counted, bool blocked) {
        Page::card(mainX(), y, mainW(), FILTER_H);
        float x = mainX() + FILTER_PAD;
        float w = mainW() - FILTER_PAD * 2;
        float rowY = y + FILTER_PAD;
        bool loaders = hasLoaders();
        constexpr float PREFERRED_CELL = 200.0f;
        constexpr float LEAST_NAME = 140.0f;
        float counterW = UiFont::width(I18n::trf("ui.downloads.catalog.total_other", 99999), UiFont::MEDIUM,
                                       UiWidgets::TEXT_CONTROL) +
                DownloadsParts::GAP;
        float sortW = Page::FIELD_H;
        int filterCount = loaders ? 3 : 2;
        float cell = std::min(PREFERRED_CELL,
                              (w - counterW - DownloadsParts::GAP * (float) filterCount) / (float) filterCount);
        if (ProjectBrowser::usesInstance(state.query.kind)) {
            cell = std::min(cell, (w - LEAST_NAME - DownloadsParts::GAP * 2.0f - sortW));
        }
        cell = std::max(cell, 1.0f);

        float nameX = x;
        if (ProjectBrowser::usesInstance(state.query.kind)) {
            instancePicker(nameX, rowY, cell, blocked);
            nameX += cell + DownloadsParts::GAP;
        }
        float fieldW = std::max(0.0f, x + w - sortW - DownloadsParts::GAP - nameX);
        TextFieldWidget field(nameValue());
        field.box(nameX, rowY, fieldW, Page::FIELD_H).bounds(nameX, rowY, fieldW, Page::FIELD_H).block(blocked);
        field.paint();
        sortButton(x + w - sortW, rowY, sortW, blocked);

        rowY += Page::FIELD_H + DownloadsParts::GAP;
        float cellX = x;
        select("downloads#version", versionChoice("downloads#version", &state.query.gameVersion, true), cellX, rowY,
               cell, blocked);
        cellX += cell + DownloadsParts::GAP;
        if (loaders) {
            select("downloads#loader", loaderChoice(), cellX, rowY, cell, blocked);
            cellX += cell + DownloadsParts::GAP;
        }
        select(SOURCES_OWNER, sourceChoice(), cellX, rowY, cell, blocked);
        cellX += cell + DownloadsParts::GAP;
        if (counted) {
            std::string found = I18n::trf(
                    total == 1 ? I18n::key("ui.downloads.catalog.total_one") : I18n::key("ui.downloads.catalog.total_other"),
                    total);
            float foundW = UiFont::width(found, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            if (x + w - foundW >= cellX) {
                UiRender::textY(found, x + w - foundW, rowY, Page::FIELD_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                UiWidgets::TEXT_CONTROL);
            }
        }
    }

    void followTyping() {
        bool editing = NewUi::textEditing == NAME_OWNER;
        std::string current = Ui::trim(editing ? UiInput::get(NewUi::INPUT_TEXT) : state.typed);
        static std::string last;
        double now = ImGui::GetTime();
        if (current != last) {
            last = current;
            typedAt = now;
        }
        if (current != state.query.text && now - typedAt >= TYPING_PAUSE) {
            state.query.text = current;
            state.query.page = 0;
        }
    }

    float catalogGroups(float y, float top, float bottom, bool blocked) {
        const std::vector<ProjectBrowser::MergedCategory>& categories =
                ProjectBrowser::categories(chosenSources(), state.query.kind);
        float start = y;
        for (const char* header : {"categories", "features", "resolutions", "performance impact"}) {
            y += categoryGroup(y, top, bottom, header, blocked);
        }
        if (categories.empty()) {
            Page::spinner(Page::left() + 17.0f, y + 13.0f, 6.0f, UiTheme::accent());
            y += FILTER_ROW;
            return y - start;
        }
        if (containsSource(chosenSources(), Source::Modrinth)) {
            if (state.query.kind == Kind::Mod || state.query.kind == Kind::Modpack) {
                std::vector<Filter> rows = {
                        {"downloads#env#client", std::string(I18n::tr("ui.downloads.filter.client")), 0xf108, 0,
                         state.query.client,
                         [] {
                             state.query.client = !state.query.client;
                             state.query.page = 0;
                         }},
                        {"downloads#env#server", std::string(I18n::tr("ui.downloads.filter.server")), 0xf233, 0,
                         state.query.server,
                         [] {
                             state.query.server = !state.query.server;
                             state.query.page = 0;
                         }},
                };
                y += group("environment", std::string(I18n::tr("downloads.modrinth.tag.environment")), rows, y, top,
                           bottom, blocked);
            }
            std::vector<Filter> other = {
                    {"downloads#opensource", std::string(I18n::tr("ui.downloads.filter.open_source")), 0xf121, 0,
                     state.query.openSource,
                     [] {
                         state.query.openSource = !state.query.openSource;
                         state.query.page = 0;
                     }},
            };
            y += group("other", std::string(I18n::tr("launch.keys.group.other")), other, y, top, bottom, blocked);
        }
        return y - start;
    }

    float filterHeight() {
        const std::vector<ProjectBrowser::MergedCategory>& categories =
                ProjectBrowser::categories(chosenSources(), state.query.kind);
        float h = 0.0f;
        for (const char* header : {"categories", "features", "resolutions", "performance impact"}) {
            size_t rows = 0;
            for (const ProjectBrowser::MergedCategory& category : categories) {
                std::string headerOf = category.header.empty() ? std::string("categories") : category.header;
                if (headerOf == header) {
                    rows++;
                }
            }
            if (rows > 0) {
                h += groupHeight(header, rows);
            }
        }
        if (categories.empty()) {
            h += FILTER_ROW;
        }
        if (containsSource(chosenSources(), Source::Modrinth)) {
            if (state.query.kind == Kind::Mod || state.query.kind == Kind::Modpack) {
                h += groupHeight("environment", 2);
            }
            h += groupHeight("other", 1);
        }
        return h;
    }
}
