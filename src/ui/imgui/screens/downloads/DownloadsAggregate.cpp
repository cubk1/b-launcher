#include "ui/imgui/screens/downloads/DownloadsScreenInternal.h"
#include "ui/imgui/screens/downloads/DownloadButton.h"
#include "ui/imgui/screens/downloads/SourceMarks.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/theme/ThemePaint.h"
#include "app/downloads/Aggregate.h"
#include "app/downloads/ModNames.h"
#include "app/downloads/Modrinth.h"
#include "app/downloads/ProjectInstaller.h"
#include "app/instances/Instances.h"
#include "app/system/Platform.h"

#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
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
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace DownloadsScreen::detail {

    namespace {
        constexpr float SEARCH_H = NAV_ITEM_H;
        constexpr float SEARCH_RADIUS = 8.0f;
        constexpr float SEARCH_INSET = 3.0f;
        constexpr float FOUND_H = 76.0f;
        constexpr float FOUND_ICON = 40.0f;
        constexpr float STEP_H = 30.0f;
        const char* const FOUND_SCROLL = "downloads#aggregate#results";

        std::string asking;
        std::string asked;

        std::optional<Kind> kindOf(const std::string& type) {
            if (type == "mod") {
                return Kind::Mod;
            }
            if (type == "modpack") {
                return Kind::Modpack;
            }
            if (type == "resourcepack") {
                return Kind::ResourcePack;
            }
            if (type == "shader") {
                return Kind::Shader;
            }
            if (type == "datapack") {
                return Kind::Datapack;
            }
            return std::nullopt;
        }

        const char* typeLabel(const std::string& type) {
            if (type == "mod") {
                return I18n::tr("ui.downloads.type.mod").data();
            }
            if (type == "modpack") {
                return I18n::tr("instances.installer.part_modpack").data();
            }
            if (type == "resourcepack") {
                return I18n::tr("ui.downloads.type.resourcepack").data();
            }
            if (type == "shader") {
                return I18n::tr("ui.downloads.type.shader").data();
            }
            if (type == "datapack") {
                return I18n::tr("downloads.modrinth.tag.datapack").data();
            }
            if (type == "plugin") {
                return I18n::tr("ui.downloads.type.plugin").data();
            }
            return "";
        }

        Aggregate::Request askedRequest() {
            Aggregate::Request request;
            request.text = asked;
            if (const Instances::Entry* entry = Instances::find(state.target)) {
                request.gameVersion = entry->info.minecraft_version;
                std::string loader = ProjectInstaller::loaderOf(state.target);
                if (loader == "forge" || loader == "neoforge" || loader == "fabric" || loader == "quilt") {
                    request.loader = loader;
                }
            }
            return request;
        }

        void ask(const std::string& text) {
            std::string trimmed = Ui::trim(text);
            if (trimmed.empty()) {
                return;
            }
            if (trimmed == asked) {
                Aggregate::Request request = askedRequest();
                if (Aggregate::search(request).status == Addons::Status::Failed) {
                    Aggregate::refresh(request);
                }
            }
            asked = trimmed;
            Page::scrollTo(FOUND_SCROLL, 0.0f);
        }

        std::shared_ptr<TextBinding> askValue() {
            static std::shared_ptr<TextBinding> value = [] {
                auto binding = std::make_shared<TextBinding>(
                        ASK_OWNER, [] { return asking; },
                        [](const std::string& text) {
                            asking = text;
                            if (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter)) {
                                ask(text);
                            }
                        },
                        "");
                binding->hintKey("ui.downloads.aggregate.search_hint");
                binding->limit = 200;
                return binding;
            }();
            return value;
        }

        std::string scopeLabel() {
            const Instances::Entry* entry = Instances::find(state.target);
            if (entry == nullptr) {
                return std::string(I18n::tr("ui.downloads.filter.all_versions"));
            }
            std::string label = entry->info.minecraft_version;
            std::string loader = ProjectInstaller::loaderOf(state.target);
            if (!loader.empty()) {
                label += " " + Modrinth::label(loader);
            }
            return label;
        }

        void guide(float top) {
            constexpr float MARK = 30.0f;
            constexpr float MARK_GAP = 24.0f;
            constexpr float GROUP_GAP = 20.0f;
            constexpr float BODY_SIZE = 15.0f;
            constexpr float LINE = 24.0f;
            constexpr float FADED = 0.55f;
            float cx = mainX() + mainW() * 0.5f;
            float height = MARK + GROUP_GAP + LINE;
            float y = std::max(top + 16.0f, (MainWindow::height() - height) * 0.5f);

            float markX = cx - (3.0f * MARK + 2.0f * MARK_GAP) * 0.5f;
            float savedAlpha = UiRender::alphaMul;
            UiRender::alphaMul = savedAlpha * FADED;
            for (Source each : {Source::CurseForge, Source::Modrinth}) {
                SourceMarks::draw(each, markX, y, MARK, SourceMarks::brand(each));
                markX += MARK + MARK_GAP;
            }
            SourceMarks::mcmodColored(markX, y, MARK, 1.0f);
            UiRender::alphaMul = savedAlpha;

            Page::centredText(std::string(I18n::tr("ui.downloads.aggregate.guide")), cx, y + MARK + GROUP_GAP, LINE,
                              UiTheme::textSecondary(), BODY_SIZE);
        }

        void searchBar(float x, float y, float w, bool blocked) {
            const float inner = SEARCH_H - SEARCH_INSET * 2.0f;
            float innerY = y + SEARCH_INSET;
            float buttonX = x + w - SEARCH_INSET - inner;
            std::string scope = scopeLabel();
            float scopeW = 12.0f + UiFont::width(scope, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 22.0f;
            float scopeX = buttonX - 4.0f - scopeW;
            bool open = NewUi::menuOwner == PICKER || (NewUi::popupOpen && NewUi::popupSource == PICKER);
            bool scopePressed = !blocked && NewUi::click(scopeX, innerY, scopeW, inner);
            bool searchPressed = !blocked && NewUi::click(buttonX, innerY, inner, inner);

            TextFieldWidget field(askValue());
            field.box(x, y, w, SEARCH_H).lead(4.0f).radius(SEARCH_RADIUS).room(x + w - scopeX);
            field.bounds(x, y, scopeX - x, SEARCH_H).block(blocked);
            field.paint();

            bool scopeHovered = !blocked && NewUi::hit(scopeX, innerY, scopeW, inner);
            float scopeLit = UiState::motion("downloads#scope#hover", scopeHovered || open ? 1.0f : 0.0f, 18.0f);
            if (scopeLit > 0.001f) {
                UiRender::roundRect(scopeX, innerY, scopeW, inner, SEARCH_RADIUS - SEARCH_INSET,
                                    UiTheme::overlay(Ui::round(14 * scopeLit)));
            }
            UiRender::textY(scope, scopeX + 12.0f, innerY, inner,
                            UiRender::mix(UiTheme::textSecondary(), UiTheme::textPrimary(), scopeLit), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
            UiWidgets::icon(Ui::glyph(0xf078), scopeX + scopeW - 15.0f, innerY + inner * 0.5f, UiTheme::textMuted(),
                            8.0f);
            if (scopeHovered && !open) {
                if (const Instances::Entry* entry = Instances::find(state.target)) {
                    Page::tooltip(entry->info.id, scopeX, innerY, scopeW, inner);
                }
            }

            bool searchHovered = !blocked && NewUi::hit(buttonX, innerY, inner, inner);
            float searchLit = UiState::motion("downloads#ask#hover", searchHovered ? 1.0f : 0.0f, 18.0f);
            ThemePaint::primaryFill(buttonX, innerY, inner, inner, SEARCH_RADIUS - SEARCH_INSET, 0.10f * searchLit);
            UiWidgets::icon(Ui::glyph(0xf002), buttonX + inner * 0.5f, innerY + inner * 0.5f,
                            UiTheme::tokenOr(UiTheme::PRIMARY_TEXT, UiTheme::onAccent()), 11.0f);

            if (scopePressed) {
                UiSound::request(UiSound::TICK);
                if (open) {
                    NewUi::closeMenu();
                } else {
                    float menuW = std::max(scopeW, 220.0f);
                    instanceMenu(scopeX + scopeW - menuW, innerY + (inner - Page::FIELD_H) * 0.5f,
                                 innerY + inner + 6.0f, menuW);
                }
            }
            if (searchPressed) {
                UiSound::request(UiSound::TICK);
                std::string current = asking;
                if (NewUi::textEditing == ASK_OWNER) {
                    current = UiInput::get(NewUi::INPUT_TEXT);
                    NewUi::commitTextEdit();
                }
                ask(current);
            }
        }

        void openLink(const Aggregate::Item& item, const Aggregate::Link& link) {
            std::optional<Kind> kind = kindOf(item.type);
            if (!kind) {
                Platform::openUrl(link.url);
                return;
            }
            Addons::Hit hit;
            hit.id = link.id;
            hit.slug = link.slug;
            hit.title = item.title;
            hit.description = item.summary;
            hit.iconUrl = item.iconUrl;
            hit.pageUrl = link.url;
            hit.loaders = item.loaders;
            hit.downloads = link.downloads;
            ProjectBrowser::Found found;
            found.source = link.source;
            found.hit = hit;
            openFound(found, *kind);
        }

        void openItem(const Aggregate::Item& item) {
            if (!item.links.empty()) {
                openLink(item, item.links.front());
            } else if (!item.mcmodUrl.empty()) {
                Platform::openUrl(item.mcmodUrl);
            }
        }

        std::string versionRange(const std::vector<std::string>& versions) {
            if (versions.empty()) {
                return std::string();
            }
            return versions.size() == 1 ? versions.front() : versions.back() + "–" + versions.front();
        }

        std::string loaderNames(const std::vector<std::string>& loaders) {
            std::string out;
            for (size_t i = 0; i < loaders.size() && i < 3; i++) {
                out += (out.empty() ? "" : " / ") + Modrinth::label(loaders[i]);
            }
            return out;
        }

        float foundLinks(const Aggregate::Item& item, const std::string& id, float right, float y, bool blocked,
                         bool& over) {
            struct Entry {
                std::string key;
                std::string label;
                const Aggregate::Link* link;
            };
            std::vector<Entry> entries;
            for (const Aggregate::Link& link : item.links) {
                std::string name = Addons::sourceName(link.source);
                entries.push_back(Entry{name, name, &link});
            }
            if (!item.mcmodUrl.empty()) {
                entries.push_back(Entry{"mcmod", std::string(I18n::tr("system.about.thanks.mcmod_name")), nullptr});
            }
            const float mark = 11.0f;
            float x = right;
            for (size_t i = entries.size(); i-- > 0;) {
                const Entry& entry = entries[i];
                float w = mark + 4.0f + UiFont::width(entry.label, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                x -= w;
                bool hovered = !blocked && NewUi::hit(x - 3.0f, y, w + 6.0f, 18.0f);
                float lit = UiState::motion(id + "#link#" + entry.key, hovered ? 1.0f : 0.0f, 20.0f);
                uint32_t ink = UiRender::mix(UiTheme::textMuted(), UiTheme::textPrimary(), lit);
                if (entry.link != nullptr) {
                    SourceMarks::draw(entry.link->source, x, y + (18.0f - mark) * 0.5f, mark, ink);
                } else {
                    SourceMarks::mcmod(x, y + (18.0f - mark) * 0.5f, mark, ink);
                }
                UiRender::textY(entry.label, x + mark + 4.0f, y, 18.0f, ink, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                if (hovered) {
                    over = true;
                    UiCursor::hand();
                }
                if (hovered && NewUi::click(x - 3.0f, y, w + 6.0f, 18.0f)) {
                    UiSound::request(UiSound::PAGE);
                    if (entry.link != nullptr) {
                        openLink(item, *entry.link);
                    } else {
                        Platform::openUrl(item.mcmodUrl);
                    }
                }
                x -= 12.0f;
            }
            return x;
        }

        void foundRow(const Aggregate::Item& item, size_t index, size_t count, float x, float y, float w,
                      bool blocked) {
            std::string id = "downloads#found#" + std::to_string(index) + "#" + item.title;
            bool hovered = !blocked && NewUi::hit(x, y, w, FOUND_H);
            float hover = UiState::motion(id + "#hover", hovered ? 1.0f : 0.0f, 20.0f);
            if (hover > 0.001f) {
                UiRender::roundRect(x, y, w, FOUND_H, DownloadsParts::CARD_RADIUS,
                                    UiTheme::overlay(Ui::round(14 * hover)),
                                    Page::rowCorners((int) index, (int) count));
            }
            std::optional<Kind> kind = kindOf(item.type);
            projectIcon(item.iconUrl, x + 14.0f, y + (FOUND_H - FOUND_ICON) * 0.5f, FOUND_ICON,
                        kind.value_or(Kind::Mod));
            float textX = x + 14.0f + FOUND_ICON + 14.0f;
            float right = x + w - 16.0f;

            float metaY = y + 50.0f;
            bool overLink = false;
            float metaLimit = foundLinks(item, id, right, metaY, blocked, overLink);
            float metaX = textX;
            std::string type = typeLabel(item.type);
            if (!type.empty()) {
                float typeW =
                        tag(type, metaX, metaY + 9.0f, metaLimit, UiTheme::surfaceRaised(), UiTheme::textSecondary());
                if (typeW > 0.0f) {
                    metaX += typeW + 10.0f;
                }
            }
            for (const std::string& part : {loaderNames(item.loaders), versionRange(item.gameVersions)}) {
                float partW = UiFont::width(part, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                if (part.empty() || metaX + partW > metaLimit) {
                    continue;
                }
                UiRender::textY(part, metaX, metaY, 18.0f, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                metaX += partW + 12.0f;
            }

            float titleY = y + 10.0f;
            std::string downloads = Addons::count(item.downloads);
            float downloadsW = UiFont::width(downloads, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            float downloadsX = right - downloadsW;
            UiRender::textY(downloads, downloadsX, titleY, 20.0f, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_SMALL);
            UiWidgets::iconBeside(Ui::glyph(0xf019), downloadsX - 9.0f, downloads, UiFont::MEDIUM,
                                  UiWidgets::TEXT_SMALL, titleY, 20.0f, UiTheme::textFaint(), 9.0f);
            float limit = downloadsX - 22.0f;
            bool original = item.zh.empty() || ModNames::original();
            std::string name = fitEnd(original ? item.title : item.zh, limit - textX, UiWidgets::TEXT_BODY);
            uint32_t link = UiTheme::accentText();
            UiRender::textY(name, textX, titleY, 20.0f, link, UiFont::MEDIUM, UiWidgets::TEXT_BODY);
            float nameW = UiFont::width(name, UiFont::MEDIUM, UiWidgets::TEXT_BODY);
            if (hovered && !overLink) {
                UiRender::hLine(textX, textX + nameW, titleY + 18.0f, link);
            }
            float otherX = textX + nameW + 8.0f;
            if (!item.zh.empty() && otherX < limit) {
                UiRender::textY(fitEnd(original ? item.zh : item.title, limit - otherX, UiWidgets::TEXT_SMALL), otherX,
                                titleY, 20.0f, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            }
            UiRender::textY(fitEnd(item.summary, right - textX, UiWidgets::TEXT_SMALL), textX, y + 31.0f, 16.0f,
                            UiTheme::textSecondary(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            if (!blocked && !overLink && NewUi::click(x, y, w, FOUND_H)) {
                UiSound::request(UiSound::PAGE);
                openItem(item);
            }
        }

        void foundSummary(const Aggregate::Results& results, float x, float y, float right, bool blocked) {
            std::string count = I18n::trf(
                    results.items.size() == 1 ? I18n::key("ui.downloads.aggregate.results_one")
                                              : I18n::key("ui.downloads.aggregate.results_other"),
                    results.items.size());
            float countW = UiFont::width(count, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            UiRender::textY(count, right - countW, y, Page::FIELD_H, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_SMALL);
            float limit = right - countW - 12.0f;
            if (results.partial) {
                uint32_t ink = UiTheme::warningInk();
                float tagW = tag(std::string(I18n::tr("ui.downloads.aggregate.partial")), x, y + Page::FIELD_H * 0.5f,
                                 limit, (ink & 0x00FFFFFFu) | 0x2E000000u, ink);
                if (tagW > 0.0f) {
                    if (!blocked && NewUi::hit(x, y, tagW, Page::FIELD_H)) {
                        Page::tooltip(std::string(I18n::tr("ui.downloads.aggregate.partial_hint")), x, y, tagW,
                                      Page::FIELD_H);
                    }
                    x += tagW + 8.0f;
                }
            }
            if (!results.summary.empty() && x < limit) {
                UiRender::textY(fitEnd(results.summary, limit - x, UiWidgets::TEXT_SMALL), x, y, Page::FIELD_H,
                                UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            }
        }

        std::string targetName(const std::string& id) {
            if (id == "mcmod") {
                return std::string(I18n::tr("system.about.thanks.mcmod_name"));
            }
            if (id == "modrinth") {
                return "Modrinth";
            }
            if (id == "curseforge") {
                return "CurseForge";
            }
            if (id == "modrinth+curseforge") {
                return I18n::trf("ui.downloads.aggregate.pair", "Modrinth", "CurseForge");
            }
            return id;
        }

        void searchProgress(const Aggregate::Results& results, float top) {
            enum class Mark { Running, Found, Empty };
            struct Row {
                Mark mark;
                std::string text;
                std::string detail;
            };
            std::vector<Row> rows;
            if (!results.thought.empty()) {
                rows.push_back(Row{Mark::Found, results.thought, std::string()});
            }
            bool running = false;
            std::string_view sep = I18n::tr("common.list_separator");
            for (const Aggregate::Step& step : results.steps) {
                Row row{Mark::Running,
                        I18n::trf("ui.downloads.aggregate.step_searching", targetName(step.target), step.keyword),
                        std::string()};
                if (!step.done) {
                    running = true;
                } else if (step.count > 0) {
                    row.mark = Mark::Found;
                    row.detail = I18n::trf("ui.downloads.aggregate.step_found", step.count);
                    if (!step.titles.empty()) {
                        std::string titles;
                        for (size_t i = 0; i < step.titles.size(); i++) {
                            if (i > 0) {
                                titles += sep;
                            }
                            titles += step.titles[i];
                        }
                        row.detail = I18n::trf("common.key_value", row.detail, titles);
                    }
                } else {
                    row.mark = Mark::Empty;
                    row.detail = std::string(I18n::tr("ui.downloads.aggregate.step_empty"));
                }
                rows.push_back(std::move(row));
            }
            if (!running) {
                rows.push_back(Row{Mark::Running,
                                   std::string(I18n::tr(results.steps.empty()
                                                                ? I18n::key("ui.downloads.searching")
                                                                : I18n::key("ui.downloads.aggregate.organizing"))),
                                   std::string()});
            }
            float x = mainX();
            float w = mainW();
            Page::listCard(x, top, w, STEP_H, (int) rows.size());
            for (size_t i = 0; i < rows.size(); i++) {
                const Row& row = rows[i];
                float rowY = top + (float) i * STEP_H;
                float centreY = rowY + STEP_H * 0.5f;
                switch (row.mark) {
                    case Mark::Running: Page::spinner(x + 20.0f, centreY, 6.0f, UiTheme::accent()); break;
                    case Mark::Found: UiWidgets::check(x + 20.0f, centreY, UiTheme::accent(), 9.0f); break;
                    case Mark::Empty:
                        UiWidgets::icon(Ui::glyph(0xf068), x + 20.0f, centreY, UiTheme::textFaint(), 8.5f);
                        break;
                }
                float textX = x + 36.0f;
                float right = x + w - 14.0f;
                std::string text = fitEnd(row.text, right - textX, UiWidgets::TEXT_CONTROL);
                UiRender::textY(text, textX, rowY, STEP_H, UiTheme::textPrimary(), UiFont::MEDIUM,
                                UiWidgets::TEXT_CONTROL);
                float detailX = textX + UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 10.0f;
                if (!row.detail.empty() && detailX < right) {
                    UiRender::textY(fitEnd(row.detail, right - detailX, UiWidgets::TEXT_SMALL), detailX, rowY, STEP_H,
                                    UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                }
            }
        }
    }

    void aggregateView(bool covered) {
        float barX = mainX();
        float barW = mainW();
        float bottom = MainWindow::height() - 14.0f;
        searchBar(barX, Page::top(), barW, covered);
        if (asked.empty()) {
            if (Ui::trim(asking).empty()) {
                guide(Page::top() + SEARCH_H + 4.0f);
            }
            return;
        }
        float toolsY = Page::top() + SEARCH_H + 6.0f;
        float listTop = toolsY + Page::FIELD_H + 4.0f;
        Aggregate::Request request = askedRequest();
        const Aggregate::Results& results = Aggregate::search(request);
        if (results.status == Addons::Status::Loading) {
            searchProgress(results, toolsY + 4.0f);
            return;
        }
        if (results.status == Addons::Status::Failed) {
            message(I18n::trf("ui.downloads.search_failed", results.error), UiTheme::danger(), listTop, bottom, false);
            std::string retry = std::string(I18n::tr("common.retry"));
            float w = Page::buttonWidth(retry);
            if (Page::button("downloads#aggregate#retry", retry, mainX() + (mainW() - w) * 0.5f,
                             (listTop + bottom) * 0.5f + 20.0f, w, false, covered)) {
                Aggregate::refresh(request);
            }
            return;
        }
        if (results.items.empty()) {
            message(std::string(I18n::tr("ui.downloads.aggregate.no_results")), UiTheme::textMuted(), listTop, bottom,
                    false);
            if (!request.gameVersion.empty()) {
                std::string wider = std::string(I18n::tr("ui.downloads.aggregate.search_all_versions"));
                float w = Page::buttonWidth(wider);
                if (Page::button("downloads#aggregate#wider", wider, mainX() + (mainW() - w) * 0.5f,
                                 (listTop + bottom) * 0.5f + 20.0f, w, false, covered)) {
                    chooseTarget(std::string());
                }
            }
            return;
        }
        foundSummary(results, barX + 4.0f, toolsY, barX + barW - 4.0f, covered);
        float contentH = (float) results.items.size() * FOUND_H + DownloadButton::inset();
        Page::Scroll body(FOUND_SCROLL, listTop, bottom, contentH, mainX(), mainW());
        bool outside = body.begin();
        bool blocked = outside || covered;
        float rowsY = body.top - body.offset;
        Page::listCard(mainX(), rowsY, mainW(), FOUND_H, (int) results.items.size());
        for (size_t i = 0; i < results.items.size(); i++) {
            float rowY = rowsY + (float) i * FOUND_H;
            if (rowY + FOUND_H < listTop || rowY > bottom) {
                continue;
            }
            foundRow(results.items[i], i, results.items.size(), mainX(), rowY, mainW(), blocked);
        }
        body.end();
    }
}
