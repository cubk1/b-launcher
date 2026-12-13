#include "ui/imgui/screens/shell/MainWindowInternal.h"

#include "app/instances/Instances.h"
#include "app/launch/Game.h"
#include "app/system/Config.h"
#include "app/system/Customization.h"
#include "app/system/Platform.h"
#include "ui/imgui/menu/MenuItems.h"
#include "ui/imgui/overlay/UiOverlays.h"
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
#include "ui/imgui/screens/home/HomeLaunchPanel.h"
#include "ui/imgui/screens/instances/InstancePage.h"
#include "ui/imgui/screens/launch/LaunchButton.h"
#include "ui/imgui/screens/shell/Appearance.h"
#include "ui/imgui/screens/shell/Logo.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/widget/InputWidget.h"
#include "ui/imgui/widget/NavItemWidget.h"

#include "imgui.h"

#include <core/base/i18n.hpp>
#include <core/base/json.hpp>
#include <core/base/strings.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace MainWindow {

    namespace detail {

        namespace {

            constexpr float RAIL_W = 48.0f;
            constexpr float SCROLL_ROOM = 8.0f;
            constexpr float GRIP_PICK = 6.0f;
            constexpr float SIDEBAR_MIN_W = 160.0f;
            constexpr float SIDEBAR_MAX_W = 360.0f;
            constexpr float ITEM_H = 30.0f;
            constexpr float ITEM_STEP = 32.0f;
            constexpr float SEARCH_H = 28.0f;
            constexpr float SEARCH_GAP = 6.0f;
            constexpr const char* SEARCH_ID = "sidebar#search";
            constexpr float GROUP_H = 26.0f;
            constexpr float GROUP_GAP = 6.0f;

            constexpr double HOLD_TIME = 0.4;
            constexpr double HOLD_QUIET = 0.12;
            constexpr float HOLD_SLOP = 6.0f;
            constexpr float DRAG_EDGE = 28.0f;

            float customSidebarW = 0.0f;
            bool widthLoaded = false;
            bool resizingSidebar = false;
            bool gripMoved = false;
            bool gripHovered = false;
            float gripFromX = 0.0f;
            float gripFromW = 0.0f;
            long long gripPressAt = 0;

            bool folded = false;
            bool foldLoaded = false;
            int searchClaimed = -10;

            std::set<std::string> collapsed;
            bool collapsedLoaded = false;
            float listScroll = 0.0f;
            float listSmooth = 0.0f;
            bool scrollRestored = false;

            std::string holdKey;
            double holdAt = 0.0;
            std::string pressKey;
            long long pressAt = 0;
            float holdX = 0.0f;
            float holdY = 0.0f;
            std::string dragKey;
            float dragGrab = 0.0f;
            std::string landKey;
            std::string arrangeSource;
            std::vector<std::string> arrangeKeys;

            int framesCounted = 0;
            double fpsSince = -1.0;
            int fpsShown = 0;

            float fading() {
                return std::max(0.0f, 1.0f - fold * 2.0f);
            }

            float railing() {
                return std::clamp(fold * 2.0f - 1.0f, 0.0f, 1.0f);
            }

            void setFolded(bool on) {
                folded = on;
                Config::data()["sidebarFolded"] = on;
                Config::save();
                if (on && UiInput::isFocused(SEARCH_ID)) {
                    UiInput::blur();
                }
            }

            void railTip(const std::string& text, float x, float y) {
                NewUi::tooltipText = text;
                NewUi::tooltipX = x;
                NewUi::tooltipY = y;
            }

            bool navItem(const std::string& id, int glyph, const std::string& label, float x, float y, float w,
                         int page, bool blocked = false, uint32_t image = 0,
                         const std::string& note = std::string()) {
                NavItemWidget item(id, Ui::glyph(glyph), label);
                item.selected(pages.page == page).note(note).folded(fold, openItemW).bounds(x, y, w, ITEM_H);
                if (image != 0) {
                    item.image(image, 16.0f);
                }
                item.block(blocked);
                item.paint();
                if (item.pressed) {
                    pages.go(page);
                }
                return item.pressed;
            }

            void fadeGlyph(int glyph, float cx, float cy, uint32_t tint, float amount, float size) {
                if (amount < 0.01f) {
                    return;
                }
                float savedAlpha = UiRender::alphaMul;
                float savedScale = UiRender::scaleFactor;
                float savedPivotX = UiRender::pivotX;
                float savedPivotY = UiRender::pivotY;
                UiRender::alphaMul = savedAlpha * amount;
                UiRender::scaleFactor = savedScale * UiRender::lerp(0.4f, 1.0f, amount);
                UiRender::pivotX = cx * UiRender::uiScale;
                UiRender::pivotY = cy * UiRender::uiScale;
                UiWidgets::icon(Ui::glyph(glyph), cx, cy, tint, size);
                UiRender::alphaMul = savedAlpha;
                UiRender::scaleFactor = savedScale;
                UiRender::pivotX = savedPivotX;
                UiRender::pivotY = savedPivotY;
            }

            float foldToggle(float x, float y, float size, float radius) {
                bool rail = fold > 0.5f;
                bool hovered = NewUi::hit(x, y, size, size);
                float wake = UiState::motion("sidebar#expand", hovered ? 1.0f : 0.0f, 18.0f);
                if (wake > 0.001f) {
                    UiRender::roundRect(x, y, size, size, radius, UiTheme::overlay(Ui::round(16 * wake)));
                }
                if (hovered) {
                    if (rail) {
                        railTip(std::string(I18n::tr("ui.shell.sidebar.expand")), x + size + 8.0f, y);
                    } else {
                        railTip(std::string(I18n::tr("ui.shell.sidebar.collapse")), x, y + size + 4.0f);
                    }
                }
                if (NewUi::click(x, y, size, size)) {
                    UiSound::request(UiSound::TICK);
                    setFolded(!folded);
                }
                return wake;
            }

            float foldButtonX() {
                return UiRender::lerp(ITEM_X + itemW - SEARCH_H, (sideW - SEARCH_H) * 0.5f, fold);
            }

            void foldButton() {
                float x = foldButtonX();
                float wake = foldToggle(x, searchY, SEARCH_H, 8.0f);
                UiWidgets::icon(Ui::glyph(folded ? 0xf101 : 0xf100), x + SEARCH_H * 0.5f, searchY + SEARCH_H * 0.5f,
                                UiRender::mix(UiTheme::textMuted(), UiTheme::textPrimary(), wake), 11.0f);
            }

            std::string searchQuery() {
                return Ui::trim(UiInput::get(SEARCH_ID));
            }

            void focusSearch() {
                UiInput::focus(SEARCH_ID, 64);
                UiInput::selectAll(SEARCH_ID);
            }

            void searchBox() {
                if (Customization::singleInstance()) {
                    return;
                }
                bool framed = Appearance::systemFrameRunning() || topbarShown;
                float x = ITEM_X;
                float y = searchY;
                float w = framed ? foldButtonX() - SEARCH_GAP - ITEM_X : itemW;
                float h = SEARCH_H;
                if (fold > 0.5f) {
                    if (framed) {
                        return;
                    }
                    bool over = NewUi::hit(x, y, w, h);
                    float lit = UiState::motion("search#ring", over ? 0.5f : 0.0f, 18.0f);
                    UiRender::roundRect(x, y, w, h, 8.0f, UiTheme::overlay(10));
                    UiRender::outline(x, y, w, h, 8.0f,
                                      UiRender::mix(UiTheme::border(UiTheme::outlineSoft()),
                                                    UiTheme::border(UiTheme::outline()), lit));
                    UiWidgets::icon(Ui::glyph(0xf002), x + w * 0.5f, y + h * 0.5f,
                                    over ? UiTheme::textSecondary() : UiTheme::textFaint(), 11.0f);
                    if (over) {
                        railTip(std::string(I18n::tr("ui.shell.search_instances")), x + w + 8.0f, y + 2.0f);
                    }
                    if (NewUi::click(x, y, w, h)) {
                        UiSound::request(UiSound::TICK);
                        setFolded(false);
                        focusSearch();
                    }
                    return;
                }
                float savedAlpha = UiRender::alphaMul;
                if (framed) {
                    UiRender::alphaMul = savedAlpha * fading();
                }
                bool focused = UiInput::isFocused(SEARCH_ID);
                bool hasText = !UiInput::get(SEARCH_ID).empty();
                float clearX = x + w - ICON_CENTER;
                float clearRoom = hasText ? w - (clearX - x) + 10.0f : 0.0f;
                bool hovered = NewUi::hit(x, y, w, h);
                float ring = UiState::motion("search#ring", focused ? 1.0f : (hovered ? 0.5f : 0.0f), 18.0f);
                UiRender::roundRect(x, y, w, h, 8.0f, UiTheme::overlay(10));
                UiRender::outline(x, y, w, h, 8.0f,
                                  focused ? UiTheme::accent()
                                          : UiRender::mix(UiTheme::border(UiTheme::outlineSoft()),
                                                          UiTheme::border(UiTheme::outline()), ring));
                std::string searchHint(I18n::tr("ui.shell.search_instances"));
                std::string shown = hasText ? UiInput::get(SEARCH_ID) : searchHint;
                UiWidgets::iconBeside(Ui::glyph(0xf002), x + ICON_CENTER, shown, UiFont::MEDIUM,
                                      UiWidgets::TEXT_CONTROL, y, h,
                                      focused ? UiTheme::textSecondary() : UiTheme::textFaint(), 11.0f);
                InputWidget input(SEARCH_ID);
                input.area(x + LABEL_X, w - LABEL_X - 8.0f - clearRoom, UiWidgets::TEXT_CONTROL, 14.0f)
                        .limit(64)
                        .hint(searchHint)
                        .bounds(x, y, w - clearRoom, h);
                input.paint();
                if (hasText) {
                    bool over = NewUi::hit(clearX - 10.0f, y, 20.0f, h);
                    UiWidgets::iconBeside(Ui::glyph(0xf00d), clearX, shown, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, y,
                                          h, over ? UiTheme::textPrimary() : UiTheme::textFaint(), 9.0f);
                    if (NewUi::click(clearX - 10.0f, y, 20.0f, h)) {
                        UiSound::request(UiSound::RELEASE);
                        UiInput::set(SEARCH_ID, "");
                    }
                }
                UiRender::alphaMul = savedAlpha;
            }

            int groupRows(const std::vector<const Instances::Entry*>& rows) {
                return rows.empty() ? 1 : (int) rows.size();
            }

            void addFolder() {
                if (std::optional<std::filesystem::path> picked = Platform::pickFolder(Platform::userDirectory())) {
                    std::string problem = Instances::addFolder(*picked);
                    if (!problem.empty()) {
                        Instances::notify(problem, true);
                    }
                }
            }

            void folderItems(MenuItems& items) {
                items.push_back(ActionMenuItem::make(std::string(I18n::tr("ui.shell.sidebar.add_folder")), 0xf65e,
                                                     [] { addFolder(); }));
                MenuItems hidden;
                for (const Instances::Source& source : Instances::sources()) {
                    if (!source.hidden) {
                        continue;
                    }
                    std::string key = source.key;
                    hidden.push_back(
                            ActionMenuItem::make(source.label, 0xf06e, [key] { Instances::setHidden(key, false); }));
                }
                if (!hidden.empty()) {
                    items.push_back(ActionMenuItem::make(std::string(I18n::tr("ui.shell.sidebar.hidden_folders")),
                                                         0xf070)
                                            ->nest(hidden));
                }
            }

            void groupHeader(const Instances::Source& source, size_t count, float y, float open, bool blocked) {
                float x = ITEM_X;
                bool rail = fold > 0.5f;
                bool hovered = !blocked && !rail && NewUi::hit(x, y, listW, GROUP_H);
                float lit = UiState::motion("group#hover#" + source.key, hovered ? 1.0f : 0.0f, 18.0f);
                uint32_t tint = UiRender::mix(UiTheme::textMuted(), UiTheme::textPrimary(), lit);
                if (railing() > 0.001f) {
                    float savedRail = UiRender::alphaMul;
                    UiRender::alphaMul = savedRail * railing();
                    UiRender::hLine(x + 8.0f, x + listW - 8.0f, y + GROUP_H * 0.5f, UiTheme::divider());
                    UiRender::alphaMul = savedRail;
                }
                float savedAlpha = UiRender::alphaMul;
                UiRender::alphaMul = savedAlpha * fading();
                UiRender::textY(source.label, x + 8.0f, y, GROUP_H, tint, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                float chevronX = ITEM_X + std::max(listW, fullListW) - ICON_CENTER;
                float cy = y + GROUP_H * 0.5f;
                if (count > 0) {
                    std::string text = std::to_string(count);
                    float w = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                    UiRender::textY(text, chevronX - 12.0f - w, y, GROUP_H, UiTheme::textFaint(), UiFont::MEDIUM,
                                    UiWidgets::TEXT_SMALL);
                }
                fadeGlyph(0xf078, chevronX, cy, tint, open, 9.0f);
                fadeGlyph(0xf054, chevronX, cy, tint, 1.0f - open, 9.0f);
                UiRender::alphaMul = savedAlpha;
                if (hovered && !NewUi::overlayCoversMouse() && NewUi::rightClick) {
                    NewUi::rightClick = false;
                    std::string key = source.key;
                    NewUi::openMenu(
                            "sidebar#group#" + key,
                            [key] {
                                MenuItems items;
                                const Instances::Source* found = Instances::source(key);
                                if (found == nullptr) {
                                    return items;
                                }
                                std::filesystem::path root = found->root;
                                items.push_back(ActionMenuItem::make(
                                                        std::string(I18n::tr("common.open_folder")), 0xf07c,
                                                        [root] { Platform::open(root); })
                                                        ->enabled(found->exists));
                                items.push_back(ActionMenuItem::make(std::string(I18n::tr("ui.shell.sidebar.refresh")),
                                                                     0xf2f1, [] { Instances::refresh(); }));
                                items.push_back(ActionMenuItem::make(std::string(I18n::tr("ui.shell.sidebar.move_up")),
                                                                     0xf062,
                                                                     [key] { Instances::moveSource(key, -1); }));
                                items.push_back(ActionMenuItem::make(
                                        std::string(I18n::tr("ui.shell.sidebar.move_down")), 0xf063,
                                        [key] { Instances::moveSource(key, 1); }));
                                items.push_back(ActionMenuItem::make(
                                        std::string(I18n::tr("ui.shell.sidebar.hide_in_sidebar")), 0xf06e,
                                        [key] { Instances::setHidden(key, true); }));
                                folderItems(items);
                                if (found->custom) {
                                    items.push_back(ActionMenuItem::make(
                                                            std::string(I18n::tr("common.remove")), 0xf2ed,
                                                            [key] { Instances::removeFolder(key); })
                                                            ->dangerous()
                                                            ->confirmFirst());
                                }
                                return items;
                            },
                            NewUi::mouseX, NewUi::mouseY, 160.0f);
                }
                if (!blocked && !rail && NewUi::click(x, y, listW, GROUP_H)) {
                    UiSound::request(UiSound::TICK);
                    toggleGroup(source.key);
                }
            }

            float playingWidth(const std::string& key) {
                float shown = UiState::getOrDefault("nav#playing#" + key, 0.0f);
                if (shown < 0.01f) {
                    return 0.0f;
                }
                size_t count = 0;
                for (const Game::Session& session : Game::sessionsOf(key)) {
                    count += session.state == Game::State::Running ? 1 : 0;
                }
                float width = count > 1
                        ? 17.0f + UiFont::width(std::to_string(count), UiFont::MEDIUM, UiWidgets::TEXT_SMALL)
                        : 13.0f;
                return width * shown;
            }

            void playing(const std::string& key, float y) {
                Game::State state = Game::state(key);
                float shown = UiState::motion("nav#playing#" + key, state != Game::State::Idle ? 1.0f : 0.0f, 14.0f);
                if (shown < 0.01f) {
                    return;
                }
                size_t count = 0;
                for (const Game::Session& session : Game::sessionsOf(key)) {
                    count += session.state == Game::State::Running ? 1 : 0;
                }
                float cx = UiRender::lerp(ITEM_X + listW - 13.0f, ITEM_X + listW - 7.0f, fold);
                float cy = UiRender::lerp(y + ITEM_H * 0.5f, y + 7.0f, fold);
                float savedAlpha = UiRender::alphaMul;
                UiRender::alphaMul = savedAlpha * shown;
                if (state == Game::State::Preparing) {
                    Page::spinner(cx, cy, 4.5f, UiTheme::accent());
                } else {
                    UiRender::circle(cx, cy, 3.5f, UiTheme::success());
                }
                if (count > 1 && fold < 0.5f) {
                    std::string text = std::to_string(count);
                    float textW = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                    UiRender::textY(text, cx - 9.0f - textW, y, ITEM_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                    UiWidgets::TEXT_SMALL);
                }
                UiRender::alphaMul = savedAlpha;
            }

            std::vector<std::string> keysOf(const std::string& source) {
                std::vector<std::string> keys;
                for (const Instances::Entry& entry : Instances::list()) {
                    if (entry.source == source) {
                        keys.push_back(entry.key);
                    }
                }
                return keys;
            }

            // where: 0 to the top of its folder, -1 one up, 1 one down. Order beyond a folder would mean moving files.
            void moveVersion(const std::string& source, const std::string& key, int where) {
                std::vector<std::string> keys = keysOf(source);
                auto at = std::find(keys.begin(), keys.end(), key);
                if (at == keys.end()) {
                    return;
                }
                size_t from = (size_t) (at - keys.begin());
                size_t to = where == 0 ? 0
                                       : where < 0 ? (from == 0 ? 0 : from - 1)
                                                   : std::min(keys.size() - 1, from + 1);
                if (from == to) {
                    return;
                }
                keys.erase(keys.begin() + (long long) from);
                keys.insert(keys.begin() + (long long) to, key);
                Instances::arrange(source, keys);
            }

            void instanceRow(const Instances::Entry& entry, float y, bool blocked) {
                const std::string& key = entry.key;
                if (!blocked && !NewUi::overlayCoversMouse() && NewUi::rightClick &&
                    NewUi::hit(ITEM_X, y, listW, ITEM_H)) {
                    NewUi::rightClick = false;
                    UiSound::request(UiSound::PAGE);
                    std::string source = entry.source;
                    NewUi::openMenu(
                            "sidebar#instance#" + key,
                            [key, source] {
                                MenuItems items;
                                auto idle = [key] {
                                    const Instances::Entry* found = Instances::find(key);
                                    return found != nullptr && found->info.valid &&
                                            Game::state(key) == Game::State::Idle;
                                };
                                items.push_back(ActionMenuItem::make(std::string(I18n::tr("ui.shell.instance.launch")),
                                                                     0xf04b, [key] { LaunchButton::start(key); })
                                                        ->enabledIf(idle));
                                items.push_back(ActionMenuItem::make(
                                        std::string(I18n::tr("ui.shell.instance.settings")), 0xf013,
                                        [key] { openVersionSettings(key); }));
                                items.push_back(ActionMenuItem::make(
                                        std::string(I18n::tr("ui.shell.instance.open_game_dir")), 0xf07c, [key] {
                                            if (const Instances::Entry* found = Instances::find(key)) {
                                                Platform::open(found->gameDirectory);
                                            }
                                        }));
                                items.push_back(ActionMenuItem::make(std::string(I18n::tr("ui.shell.sidebar.move_top")),
                                                                     0xf062,
                                                                     [source, key] { moveVersion(source, key, 0); }));
                                items.push_back(ActionMenuItem::make(std::string(I18n::tr("ui.shell.sidebar.move_up")),
                                                                     0xf077,
                                                                     [source, key] { moveVersion(source, key, -1); }));
                                items.push_back(ActionMenuItem::make(
                                        std::string(I18n::tr("ui.shell.sidebar.move_down")), 0xf078,
                                        [source, key] { moveVersion(source, key, 1); }));
                                return items;
                            },
                            NewUi::mouseX, NewUi::mouseY, 160.0f);
                }
                NavItemWidget item("nav#instance#" + key, Ui::glyph(0xf071), entry.info.id);
                bool current = Instances::selected() == key &&
                        (pages.page == PAGE_HOME || pages.page == PAGE_EDIT_LOADERS || pages.page == pageOf(key));
                item.selected(current)
                        .folded(fold, fullListW)
                        .reserve(playingWidth(key))
                        .bounds(ITEM_X, y, listW, ITEM_H);
                uint32_t image = InstancePage::icon(entry);
                if (image != 0) {
                    item.image(image, 16.0f);
                }
                item.block(blocked);
                item.paint();
                playing(key, y);
                if (item.pressStarted) {
                    bool second = pressKey == key && Ui::millis() - pressAt < 400;
                    holdKey = second ? std::string() : key;
                    holdAt = ImGui::GetTime();
                    holdX = NewUi::mouseX;
                    holdY = NewUi::mouseY;
                }
                if (item.pressed) {
                    long long now = Ui::millis();
                    bool twice = pressKey == key && now - pressAt < 400;
                    pressKey = twice ? std::string() : key;
                    pressAt = now;
                    Instances::select(key);
                    pages.go(PAGE_HOME);
                    if (twice) {
                        LaunchButton::start(key);
                    }
                }
            }

            std::string shiftId(const std::string& key) {
                return "sidebar#shift#" + key;
            }

            void raised(float y, float amount) {
                if (amount <= 0.001f) {
                    return;
                }
                float savedAlpha = UiRender::alphaMul;
                UiRender::alphaMul = savedAlpha * amount;
                UiRender::shadow(ITEM_X, y, listW, ITEM_H, 8.0f, 6.0f, 2.0f, UiTheme::shadow());
                UiRender::roundRect(ITEM_X, y, listW, ITEM_H, 8.0f, UiTheme::surfaceRaised());
                UiRender::alphaMul = savedAlpha;
            }

            float holding() {
                float t = (float) ((ImGui::GetTime() - holdAt - HOLD_QUIET) / (HOLD_TIME - HOLD_QUIET));
                t = std::clamp(t, 0.0f, 1.0f);
                return t * t * (3.0f - 2.0f * t);
            }

            void carry(const std::string& source, const std::vector<const Instances::Entry*>& rows, int from, int to,
                       float top, float viewH) {
                int last = (int) rows.size() - 1;
                float y = UiRender::clamp(NewUi::mouseY - dragGrab, top - 6.0f, top + last * ITEM_STEP + 6.0f);
                UiState::put("sidebar#lift", 1.0f);
                UiRender::scissor(0, listTop, sideW, viewH);
                raised(y, 1.0f);
                instanceRow(*rows[from], y, true);
                UiRender::unscissor();
                bool cancel = NewUi::takeEscape() || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
                if (NewUi::mouseDown && !cancel) {
                    return;
                }
                if (cancel) {
                    to = from;
                }
                UiState::put(shiftId(rows[from]->key), y - (top + to * ITEM_STEP));
                for (int r = 0; r <= last; r++) {
                    if (r == from) {
                        continue;
                    }
                    int moved = from < to && r > from && r <= to ? -1 : (from > to && r >= to && r < from ? 1 : 0);
                    std::string id = shiftId(rows[r]->key);
                    UiState::put(id, UiState::getOrDefault(id, 0.0f) - moved * ITEM_STEP);
                }
                landKey = dragKey;
                dragKey.clear();
                UiSound::request(UiSound::RELEASE);
                if (from == to) {
                    return;
                }
                std::vector<std::string> keys;
                for (const Instances::Entry* row : rows) {
                    keys.push_back(row->key);
                }
                std::string moved = keys[from];
                keys.erase(keys.begin() + from);
                keys.insert(keys.begin() + to, moved);
                arrangeSource = source;
                arrangeKeys = std::move(keys);
            }

            void placeholderRow(const Instances::Source& source, float y, bool blocked, bool searching) {
                float savedAlpha = UiRender::alphaMul;
                float textRoom = std::max(0.0f, listW - LABEL_X - 6.0f);
                if (searching && !Instances::loading()) {
                    UiRender::alphaMul = savedAlpha * fading();
                    UiRender::textY(UiFont::fitEnd(std::string(I18n::tr("ui.shell.no_matching_instances")),
                                                   UiFont::MEDIUM, UiWidgets::TEXT_BODY, textRoom),
                                    ITEM_X + LABEL_X, y, ITEM_H, UiTheme::textFaint(), UiFont::MEDIUM,
                                    UiWidgets::TEXT_BODY);
                    UiRender::alphaMul = savedAlpha;
                    return;
                }
                if (!source.exists && source.key == "local" && !Instances::loading()) {
                    NavItemWidget create("nav#create#" + source.key, Ui::glyph(0xf65e),
                                         std::string(I18n::tr("ui.shell.sidebar.create_minecraft")));
                    create.folded(fold, fullListW).bounds(ITEM_X, y, listW, ITEM_H).block(blocked);
                    create.paint();
                    if (create.pressed) {
                        Instances::createFolder(source.key);
                    }
                    return;
                }
                std::string text(I18n::tr(Instances::loading() ? I18n::key("common.loading")
                                          : source.exists      ? I18n::key("ui.shell.sidebar.empty")
                                                               : I18n::key("ui.shell.sidebar.minecraft_not_found")));
                if (Instances::loading()) {
                    Page::spinner(ITEM_X + ICON_CENTER, y + ITEM_H * 0.5f, 6.0f, UiTheme::accent());
                }
                UiRender::alphaMul = savedAlpha * fading();
                UiRender::textY(UiFont::fitEnd(text, UiFont::MEDIUM, UiWidgets::TEXT_BODY, textRoom), ITEM_X + LABEL_X,
                                y, ITEM_H, UiTheme::textFaint(), UiFont::MEDIUM, UiWidgets::TEXT_BODY);
                UiRender::alphaMul = savedAlpha;
            }

            float footerHeight() {
                return 10.0f + (float) shownDestinations().size() * ITEM_STEP + 10.0f;
            }

            void footer() {
                if (topbarShown) {
                    return;
                }
                float footerY = height() - footerHeight();
                UiRender::hLine(12.0f, sideW - 12.0f, footerY, UiTheme::divider());
                float rowY = footerY + 10.0f;
                int from = pages.page;
                std::vector<const Destination*> shown = shownDestinations();
                for (int k = 0; k < (int) shown.size(); k++) {
                    const Destination& to = *shown[(size_t) k];
                    if (navItem(to.id, to.glyph, std::string(I18n::tr(to.label.key)), ITEM_X, rowY + k * ITEM_STEP,
                                itemW, to.page, false, 0, destinationNote(to.page))) {
                        arrive(to.page, from);
                    }
                }
            }

            void loadSidebarWidth() {
                if (widthLoaded) {
                    return;
                }
                widthLoaded = true;
                const nlohmann::json& doc = Config::data();
                if (auto it = doc.find("sidebarWidth"); it != doc.end() && it->is_number()) {
                    customSidebarW = std::clamp(it->get<float>(), SIDEBAR_MIN_W, SIDEBAR_MAX_W);
                }
            }

            float openSidebarWidth() {
                float width = previewing || customSidebarW <= 0.0f ? spec.sidebarWidth : customSidebarW;
                return std::round(std::clamp(width, SIDEBAR_MIN_W, SIDEBAR_MAX_W));
            }

            void storeSidebarWidth() {
                if (customSidebarW > 0.0f) {
                    Config::data()["sidebarWidth"] = customSidebarW;
                } else {
                    Config::data().erase("sidebarWidth");
                }
                Config::save();
            }

            bool gripShown() {
                return !previewing && !topbarShown && !launchColumn && !folded;
            }

            void resizeGrip() {
                if (previewing) {
                    return;
                }
                if (!gripShown()) {
                    if (resizingSidebar && gripMoved) {
                        storeSidebarWidth();
                    }
                    resizingSidebar = false;
                    gripMoved = false;
                    gripHovered = false;
                    return;
                }
                // Below the window drag strip, in the gutter between the sidebar and the page.
                float h = height() - titleH;
                gripHovered = NewUi::hit(sideW, titleH, GRIP_PICK, h);
                if (resizingSidebar) {
                    if (NewUi::mouseDown) {
                        if (std::fabs(NewUi::mouseX - gripFromX) > 2.0f) {
                            gripMoved = true;
                        }
                        if (gripMoved) {
                            float width = gripFromW + (NewUi::mouseX - gripFromX);
                            customSidebarW = std::clamp(width, SIDEBAR_MIN_W, SIDEBAR_MAX_W);
                        }
                    } else {
                        resizingSidebar = false;
                        if (gripMoved) {
                            gripPressAt = 0;
                            storeSidebarWidth();
                            UiSound::request(UiSound::RELEASE);
                        }
                    }
                }
                if (NewUi::pendingClick && !NewUi::clickConsumed && gripHovered) {
                    NewUi::clickConsumed = true;
                    long long now = Ui::millis();
                    bool twice = gripPressAt != 0 && now - gripPressAt < 400;
                    gripPressAt = now;
                    if (twice) {
                        gripPressAt = 0;
                        resizingSidebar = false;
                        gripMoved = false;
                        customSidebarW = 0.0f;
                        storeSidebarWidth();
                        UiSound::request(UiSound::TICK);
                    } else {
                        resizingSidebar = true;
                        gripMoved = false;
                        gripFromX = NewUi::mouseX;
                        gripFromW = openSidebarWidth();
                        UiSound::request(UiSound::PRESS);
                    }
                }
                if (gripHovered || resizingSidebar) {
                    UiCursor::resizeEW();
                }
                if (gripHovered && !resizingSidebar) {
                    std::string tip(I18n::tr("ui.shell.sidebar.resize_hint"));
                    float tipW = UiFont::width(tip, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 22.0f;
                    NewUi::tooltipText = std::move(tip);
                    NewUi::tooltipX = UiRender::clamp(sideW + 10.0f, 6.0f, std::max(6.0f, NewUi::limitX() - tipW - 6.0f));
                    NewUi::tooltipY = NewUi::mouseY + 18.0f;
                }
            }
        }

        void countFrame() {
            double now = ImGui::GetTime();
            if (fpsSince < 0.0) {
                fpsSince = now;
                return;
            }
            framesCounted++;
            double elapsed = now - fpsSince;
            if (elapsed >= 0.5) {
                fpsShown = (int) std::lround(framesCounted / elapsed);
                framesCounted = 0;
                fpsSince = now;
            }
        }

        std::string brandText() {
            std::string title = Appearance::customBrandTitle().empty() && !spec.brandText.empty()
                    ? spec.brandText
                    : Appearance::brandTitle();
            return b_launcher_base::replace_all(title, "{FPS}", std::to_string(fpsShown));
        }

        float brandTextX() {
            return spec.brandIcon ? ITEM_X + LABEL_X : ITEM_X + 10.0f;
        }

        void brand(float room) {
            float logo = 20.0f;
            float logoY = (titleH - logo) * 0.5f;
            float cx = ITEM_X + ICON_CENTER;
            float cy = titleH * 0.5f;
            float wake = 0.0f;
            if (!topbarShown) {
                const float size = 28.0f;
                float x = cx - size * 0.5f;
                float y = cy - size * 0.5f;
                titleControls.push_back({x, y, size, size});
                wake = foldToggle(x, y, size, 7.0f);
            }
            if (spec.brandIcon) {
                Logo::brand(cx - logo * 0.5f, logoY, logo, 1.0f - wake);
            }
            fadeGlyph(folded ? 0xf101 : 0xf100, cx, cy, UiTheme::textPrimary(), wake, 11.0f);
            if (room <= 0.0f) {
                return;
            }
            float savedAlpha = UiRender::alphaMul;
            UiRender::alphaMul = savedAlpha * (topbarShown ? 1.0f : fading());
            std::string title = UiFont::fitEnd(brandText(), UiFont::MEDIUM, spec.brandSize, room);
            UiRender::textY(title, brandTextX(), logoY, logo,
                            topbarShown ? UiTheme::tokenOr(UiTheme::TITLE_TEXT, UiTheme::textPrimary())
                                        : UiTheme::textPrimary(),
                            UiFont::MEDIUM, spec.brandSize);
            UiRender::alphaMul = savedAlpha;
        }

        void unfold() {
            loadSidebarWidth();
            if (!foldLoaded) {
                foldLoaded = true;
                folded = b_launcher_base::json_bool(Config::data(), "sidebarFolded");
            }
            launchColumn = spec.preset == ShellLayout::Preset::Launch;
            topbarShown = spec.preset == ShellLayout::Preset::Topbar || launchColumn;
            titleH = std::round(topbarShown ? spec.titleHeight : spec.sidebarTitle);
            resizeGrip();
            openW = std::round(launchColumn ? spec.launchWidth : topbarShown ? spec.columnWidth : openSidebarWidth());
            openItemW = openW - 2.0f * ITEM_X;
            float target = folded ? 1.0f : 0.0f;
            fold = UiState::motionFrom("sidebar#fold", target, 12.0f, target);
            sideW = UiRender::snapLayout(UiRender::lerp(openW, RAIL_W, fold));
            if (launchColumn) {
                fold = 0.0f;
                float open = previewing || pages.page == PAGE_HOME ? 1.0f : 0.0f;
                sideW = UiRender::snapLayout(openW * UiState::motion("sidebar#launch", open, 12.0f));
            }
            itemW = sideW - 2.0f * ITEM_X;
            searchY = topbarShown ? titleH + 10.0f : Appearance::systemFrameRunning() ? 10.0f : titleH + 6.0f;
            listTop = searchY + SEARCH_H + 8.0f;
        }

        void handleSearchShortcut() {
            if (ImGui::GetFrameCount() - searchClaimed <= 1) {
                return;
            }
            ImGuiIO& io = ImGui::GetIO();
            if (!io.KeyCtrl || io.KeyAlt || io.KeyShift || !ImGui::IsKeyPressed(ImGuiKey_F, false)) {
                return;
            }
            if (NewUi::popupOpen || !UiOverlays::isEmpty()) {
                return;
            }
            if (launchColumn) {
                return;
            }
            if (folded) {
                setFolded(false);
            }
            focusSearch();
        }

        void drawSidebar() {
            if (launchColumn) {
                if (sideW > 1.0f) {
                    UiRender::scissor(0, titleH, sideW, height() - titleH);
                    float savedAlpha = UiRender::alphaMul;
                    UiRender::alphaMul = savedAlpha * std::clamp(sideW / std::max(1.0f, openW), 0.0f, 1.0f);
                    HomeLaunchPanel::column(sideW - openW, titleH, openW, height(), NewUi::overlayCoversMouse(),
                                            spec.launchAvatar, spec.launchAvatarRadius);
                    UiRender::alphaMul = savedAlpha;
                    UiRender::unscissor();
                }
                return;
            }
            UiRender::scissor(0, 0, sideW, height());
            if (Appearance::systemFrameRunning() || topbarShown) {
                searchBox();
                foldButton();
            } else {
                brand(openItemW - LABEL_X);
                searchBox();
            }

            if (Customization::singleInstance()) {
                footer();
                UiRender::unscissor();
                return;
            }
            std::string query = searchQuery();
            bool searching = !query.empty();
            const std::vector<Instances::Source>& sources = Instances::sources();
            std::vector<std::vector<const Instances::Entry*>> grouped(sources.size());
            for (const Instances::Entry& entry : Instances::list()) {
                if (!b_launcher_base::icontains(entry.info.id, query)) {
                    continue;
                }
                for (size_t i = 0; i < sources.size(); i++) {
                    if (sources[i].key == entry.source && !sources[i].hidden) {
                        grouped[i].push_back(&entry);
                    }
                }
            }
            std::vector<float> opens(sources.size());
            float contentH = 0.0f;
            for (size_t i = 0; i < sources.size(); i++) {
                if (sources[i].hidden) {
                    continue;
                }
                opens[i] = UiState::motion("group#open#" + sources[i].key,
                                           isCollapsed(sources[i].key) && !searching ? 0.0f : 1.0f, 16.0f);
                contentH += GROUP_H + groupRows(grouped[i]) * ITEM_STEP * opens[i] + GROUP_GAP;
            }

            float listBottom = height() - (topbarShown ? 0.0f : footerHeight()) - 10.0f;
            float viewH = listBottom - listTop;
            float maxScroll = std::max(0.0f, contentH - viewH);
            if (searching) {
                holdKey.clear();
                dragKey.clear();
            }
            if (!holdKey.empty() &&
                (!NewUi::mouseDown || std::abs(NewUi::mouseX - holdX) > HOLD_SLOP ||
                 std::abs(NewUi::mouseY - holdY) > HOLD_SLOP)) {
                holdKey.clear();
            }
            bool lifting = !holdKey.empty() && dragKey.empty() && ImGui::GetTime() - holdAt >= HOLD_TIME;
            bool dragging = !dragKey.empty();
            float room = UiState::motion("sidebar#scrollRoom", maxScroll > 0.5f ? 1.0f : 0.0f, 14.0f);
            fullListW = UiRender::snapLayout(openItemW - SCROLL_ROOM * room);
            listW = UiRender::snapLayout(itemW - SCROLL_ROOM * room * (1.0f - fold));
            if (!scrollRestored && !Instances::loading()) {
                scrollRestored = true;
                const nlohmann::json& doc = Config::data();
                if (auto it = doc.find("sidebarScroll"); it != doc.end() && it->is_number()) {
                    listScroll = UiRender::clamp(it->get<float>(), 0, maxScroll);
                    listSmooth = listScroll;
                }
            }
            if (NewUi::hit(0, listTop, sideW, viewH)) {
                if (NewUi::wheel() != 0.0f) {
                    listScroll -= NewUi::wheel() * ITEM_STEP;
                }
                if (NewUi::wheelPixels() != 0.0f) {
                    listScroll = UiRender::clamp(listSmooth - NewUi::wheelPixels(), 0.0f, maxScroll);
                    listSmooth = listScroll;
                }
            }
            if (dragging) {
                float step = 10.0f * ImGui::GetIO().DeltaTime;
                if (NewUi::mouseY < listTop + DRAG_EDGE) {
                    listScroll -= std::min(60.0f, listTop + DRAG_EDGE - NewUi::mouseY) * step;
                } else if (NewUi::mouseY > listBottom - DRAG_EDGE) {
                    listScroll += std::min(60.0f, NewUi::mouseY - (listBottom - DRAG_EDGE)) * step;
                }
            }
            listScroll = UiRender::clamp(listScroll, 0, maxScroll);
            listSmooth = UiRender::clamp(UiRender::approach(listSmooth, listScroll, 18.0f), 0, maxScroll);

            float cursor = listTop - UiRender::snapLayout(listSmooth);
            bool carried = false;
            for (size_t i = 0; i < sources.size(); i++) {
                const Instances::Source& source = sources[i];
                if (source.hidden) {
                    continue;
                }
                UiRender::scissor(0, listTop, sideW, viewH);
                bool headerBlocked = !NewUi::rawHit(0, std::max(listTop, cursor), sideW,
                                                    std::min(listBottom, cursor + GROUP_H) - std::max(listTop, cursor));
                groupHeader(source, grouped[i].size(), cursor, opens[i], headerBlocked || dragging);
                UiRender::unscissor();
                cursor += GROUP_H;

                const std::vector<const Instances::Entry*>& entries = grouped[i];
                int rows = groupRows(entries);
                float shownH = rows * ITEM_STEP * opens[i];
                int from = -1;
                int to = -1;
                for (size_t r = 0; dragging && r < entries.size(); r++) {
                    if (entries[r]->key == dragKey) {
                        from = (int) r;
                        to = std::clamp(Ui::round((NewUi::mouseY - dragGrab - cursor) / ITEM_STEP), 0,
                                        (int) entries.size() - 1);
                    }
                }
                float clipTop = std::max(listTop, cursor);
                float clipBottom = std::min(listBottom, cursor + shownH);
                if (clipBottom > clipTop + 0.5f) {
                    UiRender::scissor(0, clipTop, sideW, clipBottom - clipTop);
                    bool blocked = !NewUi::rawHit(0, clipTop, sideW, clipBottom - clipTop);
                    float savedAlpha = UiRender::alphaMul;
                    UiRender::alphaMul = savedAlpha * opens[i];
                    float rowY = cursor;
                    if (entries.empty()) {
                        placeholderRow(source, rowY, blocked, searching);
                    }
                    for (size_t r = 0; r < entries.size(); r++) {
                        const Instances::Entry& entry = *entries[r];
                        int index = (int) r;
                        if (lifting && entry.key == holdKey) {
                            dragKey = holdKey;
                            dragGrab = NewUi::mouseY - rowY;
                            holdKey.clear();
                            lifting = false;
                            from = index;
                            to = index;
                            landKey.clear();
                            UiSound::request(UiSound::PRESS);
                        }
                        float target = 0.0f;
                        if (from >= 0 && from < to && index > from && index <= to) {
                            target = -ITEM_STEP;
                        } else if (from >= 0 && from > to && index >= to && index < from) {
                            target = ITEM_STEP;
                        }
                        float y = rowY + UiState::motion(shiftId(entry.key), target, 20.0f);
                        if (index != from && y + ITEM_H >= clipTop && y <= clipBottom) {
                            if (entry.key == holdKey) {
                                raised(y, holding());
                            } else if (entry.key == landKey) {
                                float settle = UiState::motion("sidebar#lift", 0.0f, 14.0f);
                                raised(y, settle);
                                if (settle <= 0.001f) {
                                    landKey.clear();
                                }
                            }
                            instanceRow(entry, y, blocked || dragging || from >= 0);
                        }
                        rowY += ITEM_STEP;
                    }
                    UiRender::alphaMul = savedAlpha;
                    UiRender::unscissor();
                }
                if (from >= 0) {
                    carried = true;
                    carry(source.key, entries, from, to, cursor, viewH);
                }
                cursor += shownH + GROUP_GAP;
            }
            if (dragging && !carried) {
                dragKey.clear();
            }
            if (!arrangeSource.empty()) {
                Instances::arrange(arrangeSource, arrangeKeys);
                arrangeSource.clear();
                arrangeKeys.clear();
            }
            if (!dragging && NewUi::rightClick && !NewUi::overlayCoversMouse() &&
                NewUi::hit(0, listTop, sideW, viewH)) {
                NewUi::rightClick = false;
                UiSound::request(UiSound::PAGE);
                NewUi::openMenu(
                        "sidebar#list",
                        [] {
                            MenuItems items;
                            folderItems(items);
                            return items;
                        },
                        NewUi::mouseX, NewUi::mouseY, 160.0f);
            }

            if (maxScroll > 0.5f && fold < 0.5f) {
                float savedAlpha = UiRender::alphaMul;
                UiRender::alphaMul = savedAlpha * fading();
                float dragged = NewUi::listScrollbar("sidebar#scrollbar", sideW - 7.0f, listTop + 2.0f, viewH - 4.0f,
                                                     viewH, maxScroll, listSmooth, listScroll);
                UiRender::alphaMul = savedAlpha;
                if (dragged != listScroll) {
                    listScroll = dragged;
                    listSmooth = dragged;
                }
            }

            footer();
            UiRender::unscissor();
        }

        ScrollSnapshot saveScroll() {
            return {listScroll, listSmooth, scrollRestored};
        }

        void restoreScroll(const ScrollSnapshot& snapshot) {
            listScroll = snapshot.scroll;
            listSmooth = snapshot.smooth;
            scrollRestored = snapshot.restored;
        }
    }

    void save() {
        if (detail::scrollRestored) {
            Config::data()["sidebarScroll"] = detail::listScroll;
        }
    }

    bool isCollapsed(const std::string& source) {
        if (!detail::collapsedLoaded) {
            detail::collapsedLoaded = true;
            for (const std::string& group : b_launcher_base::json_strings(Config::data(), "collapsedGroups")) {
                detail::collapsed.insert(group);
            }
        }
        return detail::collapsed.count(source) != 0;
    }

    void toggleGroup(const std::string& source) {
        if (isCollapsed(source)) {
            detail::collapsed.erase(source);
        } else {
            detail::collapsed.insert(source);
        }
        Config::data()["collapsedGroups"] =
                std::vector<std::string>(detail::collapsed.begin(), detail::collapsed.end());
        Config::save();
    }

    void claimSearch() {
        detail::searchClaimed = ImGui::GetFrameCount();
    }
}
