#include "ui/imgui/screens/settings/SettingsScreen.h"
#include "ui/imgui/screens/settings/SettingsScreenInternal.h"
#include "ui/imgui/screens/settings/AboutTab.h"
#include "ui/imgui/screens/settings/ThemeManager.h"
#include "ui/imgui/screens/settings/ToolboxTab.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "app/launch/GameOptions.h"
#include "app/system/Features.h"

#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>

#include "ui/imgui/overlay/UiOverlays.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiPageTransition.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/value/Bind.h"
#include "ui/imgui/widget/NavItemWidget.h"
#include "ui/imgui/widget/SelectWidget.h"
#include "ui/imgui/widget/TextFieldWidget.h"
#include "ui/imgui/widget/ToggleWidget.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace SettingsScreen {

    namespace blb = b_launcher_base;

    namespace detail {

        void select(const std::string& id, const std::shared_ptr<Choice>& choice, float rowY, bool blocked) {
            float labelW = UiFont::width(choice->label(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 32.0f;
            float maxW = std::max(SELECT_W, std::min(250.0f, mainW() * 0.55f));
            float w = std::clamp(std::ceil(labelW), SELECT_W, maxW);
            SelectWidget widget(id, choice);
            widget.bounds(Page::controlRight() - w, rowY + Page::FIELD_Y, w, Page::FIELD_H)
                    .block(blocked);
            widget.paint();
        }

        void toggle(const std::string& id, std::function<bool()> read, std::function<void(bool)> write, float rowY,
                    bool blocked) {
            auto flag = std::make_shared<FlagBinding>(id, std::move(read), std::move(write));
            ToggleWidget widget(id, flag, true);
            widget.bounds(Page::controlRight() - 30.0f, rowY + (Page::ROW_H - 18.0f) * 0.5f, 30.0f, 18.0f)
                    .hitArea(mainX(), rowY, mainW(), Page::ROW_H)
                    .block(blocked);
            widget.paint();
        }

        void textRow(const std::string& id, const char* label, std::function<std::string()> read,
                     std::function<void(const std::string&)> write, float rowY, bool blocked, const char* hint) {
            Page::label(label, rowY);
            auto binding = std::make_shared<TextBinding>(
                    id, std::move(read), [write](const std::string& value) { write(Ui::trim(value)); },
                    hint != nullptr ? std::string(hint) : std::string());
            if (hint == nullptr) {
                binding->hintKey(std::string(I18n::trKey("common.none")));
            }
            binding->limit = 1024;
            float labelEnd = mainX() + 16.0f + UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 16.0f;
            float fieldW = std::min(WIDE_FIELD, std::max(140.0f, Page::controlRight() - labelEnd));
            float x = Page::controlRight() - fieldW;
            TextFieldWidget field(binding);
            field.box(x, rowY + Page::FIELD_Y, fieldW, Page::FIELD_H)
                    .bounds(x, rowY + Page::FIELD_Y, fieldW, Page::FIELD_H)
                    .block(blocked);
            field.paint();
        }

        void cardPage(const std::string& id, int rows, bool covered, const std::function<void(float, bool)>& paint) {
            Page::Scroll body(id, Page::top(), MainWindow::height() - 14.0f, rows * Page::ROW_H);
            bool outside = body.begin();
            bool blocked = outside || covered;
            float y = body.top - body.offset;
            Page::card(y, rows);
            paint(y, blocked);
            body.end();
        }

        void emptyState(int glyph, const std::string& text) {
            float cx = Page::columnLeft() + Page::columnWidth() * 0.5f;
            float cy = Page::top() + (MainWindow::height() - 14.0f - Page::top()) * 0.38f;
            UiWidgets::icon(Ui::glyph(glyph), cx, cy - 16.0f, UiTheme::textFaint(), 22.0f);
            Page::centredText(
                    UiFont::fitEnd(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, Page::columnWidth() - 32.0f), cx,
                    cy + 6.0f, 24.0f, UiTheme::textMuted(), UiWidgets::TEXT_CONTROL);
        }
    }

    namespace {
        constexpr int SECTION_LAUNCH = 0;
        constexpr int SECTION_OPTIONS = 1;
        constexpr int SECTION_KEYS = 2;
        constexpr int SECTION_PATCH = 3;
        constexpr int SECTION_FOLDERS = 4;
        constexpr int SECTION_LOOK = 5;
        constexpr int SECTION_WINDOW = 6;
        constexpr int SECTION_HOME = 7;
        constexpr int SECTION_NETWORK = 8;
        constexpr int SECTION_RESET = 9;
        constexpr int SECTION_JAVA = 10;
        constexpr int SECTION_TOOLS = 11;
        constexpr int SECTION_ABOUT = 12;
        constexpr int SECTION_THEMES = 13;
        constexpr int SECTION_FEATURES = 14;
        PageTransition sections(SECTION_LAUNCH);

        constexpr int GROUP_NONE = -1;
        constexpr int GROUP_GAME = 0;
        constexpr int GROUP_LAUNCHER = 1;

        struct Group {
            int glyph;
            I18n::key_id label;
        };

        const Group GROUPS[] = {
                {0xf11b, I18n::key("ui.settings.screen.group.game")},
                {0xf108, I18n::key("ui.settings.screen.group.launcher")},
        };

        struct Tab {
            int section;
            int glyph;
            I18n::key_id label;
            int group;
        };

        const Tab TABS[] = {
                {SECTION_LAUNCH, 0xf04b, I18n::key("system.features.section_launch"), GROUP_GAME},
                {SECTION_OPTIONS, 0xf1de, I18n::key("system.features.section_options"), GROUP_GAME},
                {SECTION_KEYS, 0xf11c, I18n::key("system.features.section_keys"), GROUP_GAME},
                {SECTION_PATCH, 0xf462, I18n::key("system.features.section_patch"), GROUP_GAME},
                {SECTION_FOLDERS, 0xf07b, I18n::key("system.features.section_folders"), GROUP_GAME},
                {SECTION_LOOK, 0xf53f, I18n::key("system.features.section_look"), GROUP_LAUNCHER},
                {SECTION_THEMES, 0xf1fc, I18n::key("ui.settings.screen.tab.themes"), GROUP_LAUNCHER},
                {SECTION_WINDOW, 0xf2d0, I18n::key("system.features.section_window"), GROUP_LAUNCHER},
                {SECTION_HOME, 0xf015, I18n::key("system.features.section_home"), GROUP_LAUNCHER},
                {SECTION_NETWORK, 0xf019, I18n::key("system.features.section_network"), GROUP_LAUNCHER},
                {SECTION_RESET, 0xf085, I18n::key("system.features.section_reset"), GROUP_LAUNCHER},
                {SECTION_FEATURES, 0xf070, I18n::key("ui.settings.screen.tab.features"), GROUP_LAUNCHER},
                {SECTION_JAVA, 0xf0f4, I18n::key("system.features.java"), GROUP_NONE},
                {SECTION_TOOLS, 0xf0ad, I18n::key("system.features.toolbox"), GROUP_NONE},
                {SECTION_ABOUT, 0xf05a, I18n::key("ui.settings.screen.tab.about"), GROUP_NONE},
        };

        Features::Feature featureOf(int section) {
            switch (section) {
                case SECTION_LAUNCH: return Features::SECTION_LAUNCH;
                case SECTION_OPTIONS: return Features::SECTION_OPTIONS;
                case SECTION_KEYS: return Features::SECTION_KEYS;
                case SECTION_PATCH: return Features::SECTION_PATCH;
                case SECTION_FOLDERS: return Features::SECTION_FOLDERS;
                case SECTION_LOOK: return Features::SECTION_LOOK;
                case SECTION_THEMES: return Features::THEMES;
                case SECTION_WINDOW: return Features::SECTION_WINDOW;
                case SECTION_HOME: return Features::SECTION_HOME;
                case SECTION_NETWORK: return Features::SECTION_NETWORK;
                case SECTION_RESET: return Features::SECTION_RESET;
                case SECTION_JAVA: return Features::JAVA;
                case SECTION_TOOLS: return Features::TOOLBOX;
                default: return Features::FEATURE_COUNT;
            }
        }

        bool tabShown(int section) {
            Features::Feature feature = featureOf(section);
            return feature == Features::FEATURE_COUNT || Features::enabled(feature);
        }

        std::vector<const Tab*> shownTabs() {
            std::vector<const Tab*> out;
            for (const Tab& tab : TABS) {
                if (tabShown(tab.section)) {
                    out.push_back(&tab);
                }
            }
            return out;
        }

        int groupOf(int section) {
            for (const Tab& tab : TABS) {
                if (tab.section == section) {
                    return tab.group;
                }
            }
            return GROUP_NONE;
        }

        constexpr float SEARCH_H = 28.0f;
        const char* const SEARCH_OWNER = "settings#search";
        std::string searchText;

        std::shared_ptr<TextBinding> searchValue() {
            static std::shared_ptr<TextBinding> value = [] {
                auto binding = std::make_shared<TextBinding>(
                        SEARCH_OWNER, [] { return searchText; }, [](const std::string& text) { searchText = text; },
                        std::string());
                binding->hintKey(std::string(I18n::trKey("ui.settings.screen.search_hint")));
                binding->limit = 40;
                return binding;
            }();
            return value;
        }

        std::string typedSearch() {
            return NewUi::textEditing == SEARCH_OWNER ? UiInput::get(NewUi::INPUT_TEXT) : searchText;
        }

        struct Entry {
            int section;
            const char* label;
            const char* keywords;
        };

        std::string entryLabel(const Entry& entry) {
            return entry.label != nullptr ? std::string(I18n::tr(entry.label)) : std::string();
        }

        std::string entryKeywords(const Entry& entry) {
            return entry.keywords != nullptr ? std::string(I18n::tr(entry.keywords)) : std::string();
        }

        const Entry ENTRIES[] = {
                {SECTION_LAUNCH, I18n::trKey("ui.settings.game.launch.default_language").data(),
                 I18n::trKey("ui.settings.screen.kw.default_language").data()},
                {SECTION_LAUNCH, I18n::trKey("ui.settings.game.launch.gc").data(),
                 I18n::trKey("ui.settings.screen.kw.gc").data()},
                {SECTION_LAUNCH, I18n::trKey("ui.instances.page.jvm_args").data(),
                 I18n::trKey("ui.settings.screen.kw.jvm_args").data()},
                {SECTION_LAUNCH, I18n::trKey("ui.instances.page.game_args").data(), nullptr},
                {SECTION_LAUNCH, I18n::trKey("ui.instances.page.show_game_log").data(), nullptr},
                {SECTION_LAUNCH, I18n::trKey("ui.settings.game.launch.discord_rpc").data(), "Discord RPC Rich Presence"},
                {SECTION_LAUNCH, I18n::trKey("ui.settings.game.launch.ask_ai").data(),
                 "ChatGPT Claude Gemini Grok DeepSeek Kimi"},
                {SECTION_LAUNCH, I18n::trKey("ui.settings.game.launch.crash_upload").data(),
                 I18n::trKey("ui.settings.screen.kw.crash_upload").data()},
                {SECTION_LAUNCH, I18n::trKey("ui.settings.game.launch.pre_launch").data(),
                 I18n::trKey("ui.settings.screen.kw.pre_launch").data()},
                {SECTION_KEYS, nullptr, I18n::trKey("ui.settings.screen.kw.keys").data()},
                {SECTION_PATCH, I18n::trKey("ui.settings.game.patch.apply_default").data(),
                 I18n::trKey("ui.settings.screen.kw.patch_enable").data()},
                {SECTION_PATCH, I18n::trKey("ui.settings.game.patch.legacy_skin").data(), nullptr},
                {SECTION_PATCH, I18n::trKey("ui.settings.game.patch.custom_skin").data(),
                 I18n::trKey("ui.settings.screen.kw.custom_skin").data()},
                {SECTION_PATCH, I18n::trKey("ui.settings.game.patch.skin_priority").data(), nullptr},
                {SECTION_PATCH, I18n::trKey("ui.settings.game.patch.skin_source").data(), "Mojang LittleSkin"},
                {SECTION_PATCH, I18n::trKey("ui.settings.game.patch.skin_image").data(), nullptr},
                {SECTION_PATCH, I18n::trKey("ui.settings.game.patch.cape_image").data(), nullptr},
                {SECTION_PATCH, I18n::trKey("ui.settings.game.patch.mojang_player").data(), nullptr},
                {SECTION_PATCH, I18n::trKey("ui.settings.game.patch.signed_textures").data(), nullptr},
                {SECTION_PATCH, I18n::trKey("ui.settings.game.patch.log4shell").data(),
                 I18n::trKey("ui.settings.screen.kw.log4shell").data()},
                {SECTION_PATCH, I18n::trKey("ui.settings.game.patch.chinese_input").data(),
                 I18n::trKey("ui.settings.screen.kw.chinese_input").data()},
                {SECTION_PATCH, I18n::trKey("ui.settings.game.patch.java25_lwjgl").data(), "Unsafe"},
                {SECTION_PATCH, I18n::trKey("ui.settings.builder.window_title").data(), nullptr},
                {SECTION_PATCH, I18n::trKey("ui.settings.game.patch.window_icon").data(), nullptr},
                {SECTION_PATCH, I18n::trKey("ui.settings.game.patch.lan_offline").data(),
                 I18n::trKey("ui.settings.screen.kw.lan_offline").data()},
                {SECTION_PATCH, I18n::trKey("ui.settings.game.patch.debug_log").data(), "debug"},
                {SECTION_FOLDERS, I18n::trKey("ui.settings.game.folders.isolation").data(),
                 I18n::trKey("ui.settings.screen.kw.isolation").data()},
                {SECTION_FOLDERS, I18n::trKey("ui.settings.game.folders.instance_list").data(), nullptr},
#if defined(_WIN32)
                {SECTION_FOLDERS, I18n::trKey("ui.settings.game.folders.scan_minecraft").data(),
                 I18n::trKey("ui.settings.screen.kw.scan_minecraft").data()},
#endif
                {SECTION_LOOK, I18n::trKey("settings.look.language").data(),
                 I18n::trKey("settings.look.language_keywords").data()},
                {SECTION_LOOK, I18n::trKey("ui.onboarding.step.theme").data(),
                 I18n::trKey("ui.settings.screen.kw.accent").data()},
                {SECTION_LOOK, I18n::trKey("ui.onboarding.step.zoom").data(),
                 I18n::trKey("ui.settings.screen.kw.zoom").data()},
                {SECTION_LOOK, I18n::trKey("ui.settings.launcher.mod_names").data(),
                 I18n::trKey("ui.settings.screen.kw.mod_names").data()},
                {SECTION_LOOK, I18n::trKey("ui.settings.launcher.account_avatar").data(),
                 I18n::trKey("ui.settings.screen.kw.account_avatar").data()},
                {SECTION_LOOK, I18n::trKey("ui.settings.launcher.background_image").data(), nullptr},
                {SECTION_LOOK, I18n::trKey("ui.settings.launcher.background_file").data(), nullptr},
                {SECTION_LOOK, I18n::trKey("ui.settings.launcher.ui_sounds").data(),
                 I18n::trKey("ui.settings.screen.kw.ui_sounds").data()},
                {SECTION_LOOK, I18n::trKey("ui.settings.launcher.custom_sounds").data(),
                 I18n::trKey("ui.settings.screen.kw.custom_sounds").data()},
#if defined(_WIN32)
                {SECTION_THEMES, nullptr, I18n::trKey("ui.settings.screen.kw.themes").data()},
#endif
                {SECTION_LOOK, I18n::trKey("ui.settings.themes.layout").data(),
                 I18n::trKey("ui.settings.screen.kw.layout").data()},
                {SECTION_LOOK, I18n::trKey("ui.settings.themes.animation").data(),
                 I18n::trKey("ui.settings.screen.kw.theme_animation").data()},
                {SECTION_LOOK, I18n::trKey("ui.settings.themes.frame_cap").data(),
                 I18n::trKey("ui.settings.screen.kw.animation_fps").data()},
                {SECTION_LOOK, I18n::trKey("ui.settings.themes.font_scale").data(),
                 I18n::trKey("ui.settings.screen.kw.theme_font_size").data()},
                {SECTION_LOOK, I18n::trKey("ui.settings.themes.custom_shaders").data(),
                 I18n::trKey("ui.settings.screen.kw.custom_shaders").data()},
                {SECTION_WINDOW, I18n::trKey("ui.settings.launcher.compact_mode").data(),
                 I18n::trKey("ui.settings.screen.kw.compact_mode").data()},
                {SECTION_WINDOW, I18n::trKey("ui.settings.launcher.remember_window").data(), nullptr},
                {SECTION_WINDOW, I18n::trKey("ui.settings.launcher.allow_multiple_instances").data(),
                 I18n::trKey("ui.settings.screen.kw.multi_instance").data()},
                {SECTION_WINDOW, I18n::trKey("ui.settings.launcher.system_frame").data(),
                 I18n::trKey("ui.settings.screen.kw.system_frame").data()},
                {SECTION_WINDOW, I18n::trKey("ui.settings.builder.window_title").data(),
                 I18n::trKey("ui.settings.screen.kw.window_title").data()},
                {SECTION_WINDOW, I18n::trKey("ui.settings.launcher.logo").data(),
                 I18n::trKey("ui.settings.screen.kw.launcher_logo").data()},
                {SECTION_WINDOW, I18n::trKey("ui.settings.builder.brand_title").data(), nullptr},
                {SECTION_HOME, I18n::trKey("ui.settings.builder.homepage_content").data(), "PCL XAML"},
                {SECTION_HOME, I18n::trKey("ui.onboarding.step.home").data(), nullptr},
                {SECTION_HOME, I18n::trKey("ui.settings.launcher.widget_position").data(), nullptr},
                {SECTION_HOME, I18n::trKey("launch.keys.vanilla.quick_actions").data(), nullptr},
                {SECTION_HOME, I18n::trKey("ui.settings.launcher.saved_servers").data(), nullptr},
                {SECTION_HOME, I18n::trKey("ui.multiplayer.server_address").data(), nullptr},
                {SECTION_HOME, I18n::trKey("ui.settings.launcher.server_name").data(), nullptr},
                {SECTION_HOME, I18n::trKey("ui.settings.builder.homepage_file").data(), "XAML"},
                {SECTION_HOME, I18n::trKey("ui.settings.launcher.homepage_url").data(), "XAML"},
                {SECTION_NETWORK, "Minecraft", I18n::trKey("ui.settings.screen.kw.mirror_bmclapi").data()},
                {SECTION_NETWORK, I18n::trKey("downloads.sources.assets").data(),
                 I18n::trKey("ui.settings.screen.kw.mirror_bmclapi").data()},
                {SECTION_NETWORK, "Modrinth", I18n::trKey("ui.settings.screen.kw.mirror_mcim").data()},
                {SECTION_NETWORK, "CurseForge", I18n::trKey("ui.settings.screen.kw.mirror_mcim").data()},
                {SECTION_NETWORK, I18n::trKey("ui.settings.launcher.system_proxy").data(),
                 I18n::trKey("ui.settings.screen.kw.system_proxy").data()},
                {SECTION_RESET, I18n::trKey("ui.settings.launcher.graphics_backend").data(),
                 I18n::trKey("ui.settings.screen.kw.graphics_backend").data()},
                {SECTION_RESET, I18n::trKey("ui.settings.launcher.delete_mode").data(),
                 I18n::trKey("ui.settings.screen.kw.delete_mode").data()},
                {SECTION_RESET, I18n::trKey("ui.settings.launcher.delete_confirm").data(),
                 I18n::trKey("ui.settings.screen.kw.delete_confirm").data()},
                {SECTION_RESET, I18n::trKey("ui.settings.launcher.onboarding_guide").data(),
                 I18n::trKey("ui.settings.screen.kw.setup_guide").data()},
                {SECTION_RESET, I18n::trKey("ui.settings.launcher.reset_launcher_options").data(),
                 I18n::trKey("ui.settings.screen.kw.reset_launcher").data()},
                {SECTION_JAVA, nullptr, I18n::trKey("ui.settings.screen.kw.java").data()},
                {SECTION_TOOLS, nullptr, I18n::trKey("ui.settings.screen.kw.tools").data()},
                {SECTION_ABOUT, nullptr, I18n::trKey("ui.settings.screen.kw.about").data()},
        };

        struct Hit {
            const Tab* tab;
            std::string label;
            bool row;
        };

        std::unordered_map<int, std::vector<std::string>> collectedLabels;
        bool labelsCollected = false;
        uint64_t collectedLocaleGeneration = ~0ull;

        std::string keywordsOf(int section, const std::string& label) {
            for (const Entry& entry : ENTRIES) {
                if (entry.section == section && entry.label != nullptr && label == entryLabel(entry)) {
                    return entryKeywords(entry);
                }
            }
            return {};
        }

        std::vector<std::string> labelsOf(int section) {
            std::vector<std::string> labels;
            auto add = [&](const std::string& label) {
                if (!label.empty() && std::find(labels.begin(), labels.end(), label) == labels.end()) {
                    labels.push_back(label);
                }
            };
            if (auto found = collectedLabels.find(section); found != collectedLabels.end()) {
                for (const std::string& label : found->second) {
                    add(label);
                }
            }
            for (const Entry& entry : ENTRIES) {
                if (entry.section == section && entry.label != nullptr) {
                    add(entryLabel(entry));
                }
            }
            if (section == SECTION_OPTIONS) {
                for (const GameOptions::OptionSpec& option : GameOptions::OPTIONS) {
                    add(std::string(I18n::tr(option.label)));
                }
            }
            return labels;
        }

        std::vector<Hit> hitsFor(const std::string& query) {
            auto matches = [&](std::string_view text) { return !text.empty() && blb::icontains(text, query); };
            std::vector<Hit> hits;
            for (const Tab& tab : TABS) {
                if (!tabShown(tab.section)) {
                    continue;
                }
                std::string_view tabLabel = I18n::tr(tab.label);
                bool whole = matches(tabLabel) ||
                        (tab.group != GROUP_NONE && matches(I18n::tr(GROUPS[tab.group].label)));
                for (const Entry& entry : ENTRIES) {
                    whole = whole ||
                            (entry.section == tab.section && entry.label == nullptr && matches(entryKeywords(entry)));
                }
                if (whole) {
                    hits.push_back({&tab, std::string(tabLabel), false});
                }
                for (const std::string& label : labelsOf(tab.section)) {
                    if (matches(label) || matches(keywordsOf(tab.section, label))) {
                        hits.push_back({&tab, label, true});
                    }
                }
            }
            return hits;
        }

        std::string pathOf(const Hit& hit) {
            if (hit.tab->group == GROUP_NONE) {
                return std::string();
            }
            std::string group(I18n::tr(GROUPS[hit.tab->group].label));
            return hit.row ? group + " › " + std::string(I18n::tr(hit.tab->label)) : group;
        }

        void searchField(bool covered, float sideW) {
            float x = Page::left();
            float y = Page::top();
            bool filled = !typedSearch().empty();
            float clearX = x + sideW - 14.0f;
            bool clearOver = filled && !covered && NewUi::hit(clearX - 10.0f, y, 20.0f, SEARCH_H);
            if (filled && !covered && NewUi::click(clearX - 10.0f, y, 20.0f, SEARCH_H)) {
                UiSound::request(UiSound::RELEASE);
                searchText.clear();
                if (NewUi::textEditing == SEARCH_OWNER) {
                    UiInput::set(NewUi::INPUT_TEXT, "");
                }
                filled = false;
            }
            TextFieldWidget field(searchValue());
            field.lead(22.0f)
                    .radius(8.0f)
                    .room(filled ? 18.0f : 0.0f)
                    .box(x, y, sideW, SEARCH_H)
                    .bounds(x, y, filled ? sideW - 24.0f : sideW, SEARCH_H)
                    .block(covered);
            field.paint();
            UiWidgets::icon(Ui::glyph(0xf002), x + 16.0f, y + SEARCH_H * 0.5f, UiTheme::textFaint(), 11.0f);
            if (filled) {
                UiWidgets::icon(Ui::glyph(0xf00d), clearX, y + SEARCH_H * 0.5f,
                                clearOver ? UiTheme::textPrimary() : UiTheme::textFaint(), 9.0f);
            }
        }

        void openHit(const Hit& hit) {
            searchText.clear();
            if (NewUi::textEditing == SEARCH_OWNER) {
                NewUi::cancelTextEdit();
            }
            sections.go(hit.tab->section);
            if (hit.row) {
                Page::reveal(hit.label);
            }
        }

        void resultsView(const std::string& query, bool covered) {
            std::vector<Hit> hits = hitsFor(query);
            if (hits.empty()) {
                detail::emptyState(0xf002, I18n::trf("ui.settings.screen.no_results", query));
                return;
            }
            int count = (int) hits.size();
            Page::Scroll body("settings#results", Page::top(), MainWindow::height() - 14.0f, count * Page::ROW_H);
            bool outside = body.begin();
            bool blocked = outside || covered;
            float y = body.top - body.offset;
            Page::card(y, count);
            for (int i = 0; i < count; i++) {
                float rowY = y + i * Page::ROW_H;
                if (!Page::shown(rowY)) {
                    continue;
                }
                const Hit& hit = hits[i];
                if (Page::navRow("settings#hit#" + std::to_string(i), hit.label, pathOf(hit), rowY, blocked,
                                 Page::rowCorners(i, count), hit.tab->glyph)) {
                    openHit(hit);
                    break;
                }
            }
            body.end();
        }

        void tabItem(const Tab& tab, float y, float sideW, bool blocked) {
            NavItemWidget item("settings#tab#" + std::to_string(tab.section), Ui::glyph(tab.glyph),
                               std::string(I18n::tr(tab.label)));
            item.selected(sections.page == tab.section)
                    .nested(tab.group != GROUP_NONE)
                    .bounds(Page::left(), y, sideW, detail::NAV_ITEM_H)
                    .block(blocked);
            item.paint();
            if (item.pressed) {
                sections.go(tab.section);
            }
        }

        void rail(bool covered) {
            float sideW = detail::sideWidth();
            searchField(covered, sideW);
            float y = Page::top() + SEARCH_H + 10.0f;
            int open = groupOf(sections.page);
            std::vector<const Tab*> tabs = shownTabs();
            size_t count = tabs.size();
            size_t i = 0;
            while (i < count) {
                const Tab& first = *tabs[i];
                if (first.group == GROUP_NONE) {
                    tabItem(first, y, sideW, covered);
                    y += detail::NAV_STEP;
                    i++;
                    continue;
                }
                size_t end = i;
                while (end < count && tabs[end]->group == first.group) {
                    end++;
                }
                std::string key = "settings#group#" + std::to_string(first.group);
                const Group& group = GROUPS[first.group];
                NavItemWidget header(key, Ui::glyph(group.glyph), std::string(I18n::tr(group.label)));
                header.bounds(Page::left(), y, sideW, detail::NAV_ITEM_H).block(covered);
                header.paint();
                if (header.pressed && open != first.group) {
                    sections.go(first.section);
                }
                y += detail::NAV_STEP;
                float shown = UiState::motion(key + "#open", open == first.group ? 1.0f : 0.0f, 16.0f);
                float height = UiRender::snapLayout((float) (end - i) * detail::NAV_STEP * shown);
                if (shown > 0.001f) {
                    UiRender::scissor(Page::left() - 4.0f, y, sideW + 8.0f, height);
                    float savedAlpha = UiRender::alphaMul;
                    UiRender::alphaMul = savedAlpha * shown;
                    for (size_t k = i; k < end; k++) {
                        tabItem(*tabs[k], y + (float) (k - i) * detail::NAV_STEP, sideW, covered || shown < 0.999f);
                    }
                    UiRender::alphaMul = savedAlpha;
                    UiRender::unscissor();
                }
                y += height;
                i = end;
            }
        }

        void drawSection(int section, bool covered) {
            switch (section) {
                case SECTION_OPTIONS: detail::drawOptions(covered); break;
                case SECTION_KEYS: detail::drawKeys(covered); break;
                case SECTION_PATCH: detail::drawPatch(covered); break;
                case SECTION_FOLDERS: detail::drawFolders(covered); break;
                case SECTION_LOOK: detail::drawLook(covered); break;
                case SECTION_THEMES: ThemeManager::draw(detail::mainX(), detail::mainW(), covered); break;
                case SECTION_FEATURES: detail::drawFeatures(covered); break;
                case SECTION_WINDOW: detail::drawWindow(covered); break;
                case SECTION_HOME: detail::drawHome(covered); break;
                case SECTION_NETWORK: detail::drawNetwork(covered); break;
                case SECTION_RESET: detail::drawAdvanced(covered); break;
                case SECTION_JAVA: detail::drawJava(covered); break;
                case SECTION_TOOLS: ToolboxTab::draw(covered); break;
                case SECTION_ABOUT: AboutTab::draw(covered); break;
                default: detail::drawLaunch(covered); break;
            }
        }

        void collectLabels() {
            collectedLabels.clear();
            float savedAlpha = UiRender::alphaMul;
            float savedMouseX = NewUi::mouseX;
            float savedMouseY = NewUi::mouseY;
            bool savedDown = NewUi::mouseDown;
            NewUi::mouseX = -1.0e6f;
            NewUi::mouseY = -1.0e6f;
            NewUi::mouseDown = false;
            UiRender::alphaMul = 0.0f;
            UiRender::scissor(0.0f, 0.0f, 0.0f, 0.0f);
            {
                Page::ScrollScope scope("settings#collect");
                for (const Tab& tab : TABS) {
                    if (tab.section == SECTION_KEYS || tab.section == SECTION_JAVA || tab.section == SECTION_ABOUT ||
                        tab.section == SECTION_THEMES || !tabShown(tab.section)) {
                        continue;
                    }
                    Page::collect(&collectedLabels[tab.section]);
                    drawSection(tab.section, true);
                    Page::collect(nullptr);
                }
            }
            UiRender::unscissor();
            UiRender::alphaMul = savedAlpha;
            NewUi::mouseX = savedMouseX;
            NewUi::mouseY = savedMouseY;
            NewUi::mouseDown = savedDown;
        }
    }

    namespace detail {

        float sideWidth() {
            float needed = SIDE_W_MIN;
            auto consider = [&](std::string_view text, float overhead) {
                needed = std::max(needed,
                                  UiFont::width(std::string(text), UiFont::MEDIUM, UiWidgets::TEXT_BODY) + overhead);
            };
            for (const Group& group : GROUPS) {
                consider(I18n::tr(group.label), 43.0f);
            }
            for (const Tab& tab : TABS) {
                if (tabShown(tab.section)) {
                    consider(I18n::tr(tab.label), tab.group != GROUP_NONE ? 57.0f : 43.0f);
                }
            }
            float searchW = UiFont::width(std::string(I18n::tr("ui.settings.screen.search_hint")), UiFont::MEDIUM,
                                          UiWidgets::TEXT_CONTROL) +
                    44.0f;
            needed = std::max(needed, searchW);
            float cap = std::min(SIDE_W_MAX, std::max(SIDE_W_MIN, Page::width() * 0.36f));
            return std::ceil(std::min(needed, cap));
        }
    }

    void showLauncherBuilder() {
        ToolboxTab::openBuilder();
        sections.go(SECTION_TOOLS);
    }

    void invalidateLabels() {
        collectedLabels.clear();
        labelsCollected = false;
        collectedLocaleGeneration = ~0ull;
    }

    void reset() {
        if (NewUi::textEditing == SEARCH_OWNER) {
            NewUi::cancelTextEdit();
        }
        searchText.clear();
        sections.mix = 1.0f;
    }

    void draw() {
        bool covered = NewUi::overlayCoversMouse();
        MainWindow::claimSearch();
        ImGuiIO& io = ImGui::GetIO();
        if (io.KeyCtrl && !io.KeyAlt && !io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_F, false) && !NewUi::popupOpen &&
            UiOverlays::isEmpty() && NewUi::textEditing != SEARCH_OWNER) {
            NewUi::beginTextEdit(searchValue());
        }
        if (!tabShown(sections.page)) {
            std::vector<const Tab*> tabs = shownTabs();
            if (!tabs.empty()) {
                sections.page = tabs.front()->section;
            }
        }
        rail(covered);
        std::string query = Ui::trim(typedSearch());
        sections.begin();
        Page::Column column(detail::mainX());
        uint64_t localeGen = I18n::generation();
        if (collectedLocaleGeneration != localeGen) {
            collectedLabels.clear();
            labelsCollected = false;
            collectedLocaleGeneration = ~0ull;
        }
        if (query.empty()) {
            labelsCollected = false;
            drawSection(sections.page, covered);
        } else {
            if (!labelsCollected && !NewUi::popupOpen) {
                collectLabels();
                labelsCollected = true;
                collectedLocaleGeneration = localeGen;
            }
            resultsView(query, covered);
        }
        sections.end();
    }
}
