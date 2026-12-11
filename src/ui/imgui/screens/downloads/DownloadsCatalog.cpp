#include "ui/imgui/screens/downloads/DownloadsScreenInternal.h"
#include "ui/imgui/screens/downloads/DownloadButton.h"
#include "ui/imgui/screens/downloads/SourceMarks.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "app/downloads/ModNames.h"
#include "app/downloads/Modrinth.h"
#include "app/downloads/ProjectInstaller.h"
#include "app/instances/Instances.h"
#include "app/instances/ModManager.h"

#include "ui/imgui/menu/MenuItems.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"

#include <core/base/i18n.hpp>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace DownloadsScreen::detail {

    namespace {
        constexpr float RESULT_ICON = 36.0f;

        float authorLink(const Addons::Hit& hit, Source from, float right, float y, float h, bool blocked) {
            if (hit.author.empty()) {
                return 0.0f;
            }
            std::string name = fitEnd(hit.author, 140.0f, UiWidgets::TEXT_SMALL);
            float w = UiFont::width(name, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            float x = right - w;
            bool usable = !hit.authorId.empty();
            bool hovered = usable && !blocked && NewUi::hit(x - 2.0f, y, w + 4.0f, h);
            uint32_t ink = hovered ? UiTheme::accentText() : UiTheme::textMuted();
            UiRender::textY(name, x, y, h, ink, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            if (hovered) {
                UiRender::hLine(x, x + w, y + h * 0.5f + 7.0f, ink);
                UiCursor::hand();
                if (NewUi::click(x - 2.0f, y, w + 4.0f, h)) {
                    UiSound::request(UiSound::PAGE);
                    DownloadsParts::openAuthor(from == Source::Modrinth ? Authors::Kind::ModrinthUser
                                                                        : Authors::Kind::CurseForge,
                                               hit.authorId, hit.author, std::string(), from);
                }
            }
            return w;
        }

        bool sourceMarks(const ProjectBrowser::MergedHit& merged, Kind kind, float right, float y, bool blocked) {
            const float mark = 11.0f;
            bool over = false;
            float x = right;
            for (size_t i = merged.found.size(); i-- > 0;) {
                const ProjectBrowser::Found& found = merged.found[i];
                x -= mark;
                float markX = x;
                x -= 8.0f;
                bool hovered = !blocked && NewUi::hit(markX - 3.0f, y, mark + 6.0f, 16.0f);
                uint32_t ink = hovered ? UiTheme::textPrimary() : UiTheme::textFaint();
                SourceMarks::draw(found.source, markX, y + 2.5f, mark, ink);
                if (!hovered) {
                    continue;
                }
                over = true;
                UiCursor::hand();
                Page::tooltip(Addons::sourceName(found.source), markX - 3.0f, y, mark + 6.0f, 16.0f);
                if (NewUi::click(markX - 3.0f, y, mark + 6.0f, 16.0f)) {
                    UiSound::request(UiSound::PAGE);
                    openFound(found, kind);
                }
            }
            return over;
        }

        void pages(float y, int count, bool blocked) {
            count = std::max(1, count);
            int page = std::min(state.query.page, count - 1);
            std::vector<int> numbers;
            if (count <= 7) {
                for (int i = 0; i < count; i++) {
                    numbers.push_back(i);
                }
            } else {
                int from = std::max(1, std::min(page - 1, count - 4));
                int to = std::min(count - 2, std::max(page + 1, 3));
                numbers.push_back(0);
                if (from > 1) {
                    numbers.push_back(-1);
                }
                for (int i = from; i <= to; i++) {
                    numbers.push_back(i);
                }
                if (to < count - 2) {
                    numbers.push_back(-1);
                }
                numbers.push_back(count - 1);
            }
            const float cell = 28.0f;
            const float gapW = 18.0f;
            auto cellW = [&](int number) {
                if (number < 0) {
                    return gapW;
                }
                return std::max(cell,
                                UiFont::width(std::to_string(number + 1), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) +
                                        16.0f);
            };
            float totalW = cell * 2.0f;
            for (int number : numbers) {
                totalW += cellW(number);
            }
            float x = mainX() + (mainW() - totalW) * 0.5f;
            float cy = y + cell * 0.5f;

            auto arrow = [&](const char* id, int glyph, int to, bool usable) {
                bool hovered = usable && !blocked && NewUi::hit(x, y, cell, cell);
                float hover = UiState::motion(std::string("downloads#pages#") + id, hovered ? 1.0f : 0.0f, 20.0f);
                if (hover > 0.001f) {
                    UiRender::roundRect(x, y, cell, cell, cell * 0.5f, UiTheme::overlay(Ui::round(14 * hover)));
                }
                UiWidgets::icon(Ui::glyph(glyph), x + cell * 0.5f, cy,
                                usable ? UiTheme::textSecondary() : UiTheme::textFaint(), 10.0f);
                if (usable && !blocked && NewUi::click(x, y, cell, cell)) {
                    state.query.page = to;
                }
                x += cell;
            };

            arrow("prev", 0xf053, page - 1, page > 0);
            for (int number : numbers) {
                float w = cellW(number);
                if (number < 0) {
                    UiWidgets::icon(Ui::glyph(0xf141), x + w * 0.5f, cy, UiTheme::textFaint(), 9.0f);
                    x += w;
                    continue;
                }
                bool current = number == page;
                bool hovered = !current && !blocked && NewUi::hit(x, y, w, cell);
                float hover =
                        UiState::motion("downloads#pages#" + std::to_string(number), hovered ? 1.0f : 0.0f, 20.0f);
                if (current) {
                    UiRender::roundRect(x, y, w, cell, cell * 0.5f, UiTheme::accentSoft(56));
                } else if (hover > 0.001f) {
                    UiRender::roundRect(x, y, w, cell, cell * 0.5f, UiTheme::overlay(Ui::round(14 * hover)));
                }
                std::string label = std::to_string(number + 1);
                float labelW = UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                UiRender::textY(label, x + (w - labelW) * 0.5f, y, cell,
                                current ? UiTheme::accentText() : UiTheme::textSecondary(), UiFont::MEDIUM,
                                UiWidgets::TEXT_CONTROL);
                if (!current && !blocked && NewUi::click(x, y, w, cell)) {
                    state.query.page = number;
                }
                x += w;
            }
            arrow("next", 0xf054, page + 1, page + 1 < count);
        }

        bool pickable() {
            return !ProjectInstaller::folder(state.query.kind).empty() && Instances::find(state.target) != nullptr;
        }

        bool samePick(const ProjectBrowser::MergedHit& a, const ProjectBrowser::MergedHit& b) {
            return a.primary == b.primary && a.hit.id == b.hit.id;
        }

        bool isPicked(const ProjectBrowser::MergedHit& row) {
            return std::any_of(state.picked.begin(), state.picked.end(),
                               [&](const ProjectBrowser::MergedHit& each) { return samePick(each, row); });
        }

        void flipPick(const ProjectBrowser::MergedHit& row) {
            auto at = std::find_if(state.picked.begin(), state.picked.end(),
                                   [&](const ProjectBrowser::MergedHit& each) { return samePick(each, row); });
            if (at != state.picked.end()) {
                state.picked.erase(at);
            } else {
                state.picked.push_back(row);
            }
        }

        void installPicked() {
            if (!pickable() || state.picked.empty()) {
                return;
            }
            std::vector<ProjectInstaller::Pick> picks;
            for (const ProjectBrowser::MergedHit& row : state.picked) {
                ProjectInstaller::Pick pick;
                pick.title = row.hit.title;
                pick.icon = row.hit.iconUrl;
                for (Source each : {Source::Modrinth, Source::CurseForge}) {
                    for (const ProjectBrowser::Found& found : row.found) {
                        if (found.source == each && !found.hit.id.empty()) {
                            pick.projects.push_back({each, found.hit.id});
                        }
                    }
                }
                if (pick.projects.empty()) {
                    pick.projects.push_back({row.primary, row.hit.id});
                }
                picks.push_back(std::move(pick));
            }
            ProjectInstaller::installAll(picks, state.query.kind, state.target);
            state.picked.clear();
        }

        void pickMenu(float x, float y) {
            NewUi::openMenu(
                    "downloads#picked#menu",
                    [] {
                        MenuItems items;
                        std::string install = state.picked.size() > 1
                                ? I18n::trf("ui.downloads.catalog.install_all", state.picked.size())
                                : std::string(I18n::tr("ui.instances.new.install"));
                        items.push_back(ActionMenuItem::make(install, 0xf019, [] { installPicked(); }));
                        items.push_back(ActionMenuItem::make(std::string(I18n::tr("ui.downloads.catalog.clear_selection")),
                                                             0xf00d, [] { state.picked.clear(); }));
                        return items;
                    },
                    x, y, 168.0f);
        }
    }

    bool projectRow(const std::string& id, const Addons::Hit& hit, Kind kind, Source from, float x, float y, float w,
                    int index, int count, bool blocked, const ProjectBrowser::MergedHit* merged, bool selected) {
        const float rowH = DownloadsParts::RESULT_H;
        bool hovered = !blocked && NewUi::hit(x, y, w, rowH);
        float hover = UiState::motion("downloads#hit#" + id + "#hover", hovered ? 1.0f : 0.0f, 20.0f);
        float lit = UiState::motion("downloads#hit#" + id + "#picked", selected ? 1.0f : 0.0f, 16.0f);
        if (lit > 0.001f) {
            UiRender::roundRect(x, y, w, rowH, DownloadsParts::CARD_RADIUS, UiTheme::accentSoft(Ui::round(36 * lit)),
                                Page::rowCorners(index, count));
        }
        if (hover > 0.001f) {
            UiRender::roundRect(x, y, w, rowH, DownloadsParts::CARD_RADIUS, UiTheme::overlay(Ui::round(14 * hover)),
                                Page::rowCorners(index, count));
        }
        projectIcon(hit.iconUrl, x + 12.0f, y + (rowH - RESULT_ICON) * 0.5f, RESULT_ICON, kind);
        if (lit > 0.001f) {
            float saved = UiRender::alphaMul;
            UiRender::alphaMul = saved * lit;
            float cx = x + 12.0f + RESULT_ICON - 2.0f;
            float cy = y + (rowH + RESULT_ICON) * 0.5f - 2.0f;
            UiRender::circle(cx, cy, 7.5f, UiTheme::accent());
            UiWidgets::icon(Ui::glyph(0xf00c), cx, cy, UiTheme::onAccent(), 7.5f);
            UiRender::alphaMul = saved;
        }
        float textX = x + 12.0f + RESULT_ICON + 12.0f;
        float right = x + w - 14.0f;
        float titleY = hit.description.empty() && hit.author.empty() ? y + (rowH - 20.0f) * 0.5f : y + 9.0f;
        float titleCentre = titleY + 10.0f;

        float limit = right;
        if (hit.downloads > 0) {
            std::string downloads = Addons::count(hit.downloads);
            float downloadsW = UiFont::width(downloads, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            float downloadsX = right - downloadsW;
            UiRender::textY(downloads, downloadsX, titleY, 20.0f, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_SMALL);
            UiWidgets::iconBeside(Ui::glyph(0xf019), downloadsX - 9.0f, downloads, UiFont::MEDIUM,
                                  UiWidgets::TEXT_SMALL, titleY, 20.0f, UiTheme::textFaint(), 9.0f);
            limit = downloadsX - 22.0f;
        }

        std::string chinese = ModNames::applies(kind) ? ModNames::zh(hit.title) : std::string();
        bool original = chinese.empty() || ModNames::original();
        std::string title = fitEnd(original ? hit.title : chinese, limit - textX, UiWidgets::TEXT_BODY);
        UiRender::textY(title, textX, titleY, 20.0f, UiTheme::textPrimary(), UiFont::MEDIUM, UiWidgets::TEXT_BODY);
        float tagX = textX + UiFont::width(title, UiFont::MEDIUM, UiWidgets::TEXT_BODY) + 8.0f;
        if (!chinese.empty() && tagX < limit) {
            std::string other = fitEnd(original ? chinese : hit.title, limit - tagX, UiWidgets::TEXT_SMALL);
            UiRender::textY(other, tagX, titleY, 20.0f, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            tagX += UiFont::width(other, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + 8.0f;
        }
        for (const std::string& category : hit.categories) {
            float tagW = tag(from == Source::Modrinth ? Modrinth::label(category) : category, tagX, titleCentre, limit,
                             UiTheme::surfaceRaised(), UiTheme::textSecondary());
            if (tagW == 0.0f) {
                break;
            }
            tagX += tagW + 4.0f;
        }
        for (const std::string& loader : hit.loaders) {
            float tagW = tag(Modrinth::label(loader), tagX, titleCentre, limit, UiTheme::accentSoft(40),
                             UiTheme::accentText());
            if (tagW == 0.0f) {
                break;
            }
            tagX += tagW + 4.0f;
        }
        float descriptionRight = right;
        float authorW = authorLink(hit, from, right, y + 30.0f, 16.0f, blocked);
        if (authorW > 0.0f) {
            descriptionRight -= authorW + 8.0f;
        }
        bool overMark = false;
        if (merged != nullptr && !merged->found.empty()) {
            overMark = sourceMarks(*merged, kind, descriptionRight, y + 30.0f, blocked);
            descriptionRight -= (float) merged->found.size() * 19.0f;
        }
        UiRender::textY(fitEnd(hit.description, descriptionRight - textX, UiWidgets::TEXT_SMALL), textX, y + 30.0f,
                        16.0f, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
        if (!blocked && !overMark && NewUi::click(x, y, w, rowH)) {
            UiSound::request(UiSound::PAGE);
            return true;
        }
        return false;
    }

    void resultsView(bool covered) {
        followTyping();
        std::vector<Source> sources = chosenSources();
        Addons::Query base = state.query;
        bool translating = false;
        if (ModNames::applies(state.query.kind)) {
            ModNames::Rewrite rewrite = ModNames::rewrite(state.query.text);
            translating = rewrite.waiting;
            base.text = rewrite.text;
        }
        float y = Page::top();
        float listTop = y + FILTER_H + 10.0f;
        const float pagesH = 28.0f;
        float pagesY = MainWindow::height() - 12.0f - pagesH;
        float listBottom = pagesY - 8.0f;

        ProjectBrowser::Merged merged;
        if (!sources.empty()) {
            std::vector<std::pair<Source, const Addons::Results*>> lists;
            for (Source from : sources) {
                lists.push_back({from, &Addons::search(from, queryFor(from, base))});
            }
            merged = ProjectBrowser::merge(lists);
        }
        bool named = true;
        if (merged.status == Addons::Status::Ready && ModNames::applies(state.query.kind) && !ModNames::original()) {
            std::vector<Addons::Hit> hits;
            for (const ProjectBrowser::MergedHit& row : merged.hits) {
                hits.push_back(row.hit);
            }
            named = ModNames::resolved(hits);
        }
        bool ready = merged.status == Addons::Status::Ready && named && !translating;
        if (ready) {
            state.shown = merged;
        }
        bool loading = merged.status != Addons::Status::Failed &&
                (merged.status != Addons::Status::Ready || !named || translating);

        filters(y, state.shown.total, !state.shown.hits.empty() || ready, covered);

        if (sources.empty()) {
            message(std::string(I18n::tr("ui.downloads.catalog.pick_source")), UiTheme::textMuted(), listTop,
                    listBottom, false);
            return;
        }
        if (merged.status == Addons::Status::Failed) {
            message(I18n::trf("ui.downloads.search_failed", merged.error), UiTheme::danger(), listTop, listBottom,
                    false);
            std::string retry = std::string(I18n::tr("common.retry"));
            float w = Page::buttonWidth(retry);
            if (Page::button("downloads#retry", retry, mainX() + (mainW() - w) * 0.5f,
                             (listTop + listBottom) * 0.5f + 20.0f, w, false, covered)) {
                for (Source from : sources) {
                    Addons::refresh(from, queryFor(from, base));
                }
            }
            return;
        }
        if (state.shown.hits.empty()) {
            if (loading) {
                message(std::string(I18n::tr("ui.downloads.searching")), UiTheme::textMuted(), listTop, listBottom,
                        true);
            } else {
                message(std::string(I18n::tr("ui.downloads.catalog.no_results")), UiTheme::textMuted(), listTop,
                        listBottom, false);
            }
            return;
        }
        bool stale = loading || merged.status == Addons::Status::Failed;
        const float rowH = DownloadsParts::RESULT_H;
        float contentH = (float) state.shown.hits.size() * rowH + DownloadButton::inset();
        Page::Scroll body("downloads#results#" + std::to_string((int) state.query.kind), listTop, listBottom, contentH,
                          mainX(), mainW());
        bool outside = body.begin();
        bool blocked = outside || covered || stale;
        float rowsY = body.top - body.offset;
        float saved = UiRender::alphaMul;
        if (stale) {
            UiRender::alphaMul = saved * 0.5f;
        }
        bool selectable = pickable();
        if (selectable && !state.picked.empty()) {
            if (state.query.kind == Kind::Mod) {
                ModManager::prepare(state.target);
            }
            if (NewUi::takeEscape()) {
                state.picked.clear();
            }
        }
        Page::listCard(mainX(), rowsY, mainW(), rowH, (int) state.shown.hits.size());
        for (size_t i = 0; i < state.shown.hits.size(); i++) {
            float rowY = rowsY + (float) i * rowH;
            if (rowY + rowH < listTop || rowY > listBottom) {
                continue;
            }
            const ProjectBrowser::MergedHit& row = state.shown.hits[i];
            std::string id = std::to_string(i) + "#" + row.hit.id;
            bool chosenRow = selectable && isPicked(row);
            if (projectRow(id, row.hit, state.query.kind, row.primary, mainX(), rowY, mainW(), (int) i,
                           (int) state.shown.hits.size(), blocked, &row, chosenRow)) {
                if (selectable && NewUi::ctrlDown()) {
                    UiSound::request(UiSound::TICK);
                    flipPick(row);
                } else {
                    openProject(row);
                }
            } else if (selectable && !blocked && NewUi::rightClick && NewUi::hit(mainX(), rowY, mainW(), rowH)) {
                NewUi::rightClick = false;
                if (!chosenRow) {
                    state.picked = {row};
                }
                pickMenu(NewUi::mouseX, NewUi::mouseY);
            }
        }
        UiRender::alphaMul = saved;
        body.end();
        if (loading) {
            Page::spinner(mainX() + mainW() * 0.5f, (listTop + listBottom) * 0.5f, 9.0f, UiTheme::accent());
        }
        pages(pagesY, state.shown.pages, covered || loading);
    }
}
