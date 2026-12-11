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
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace SettingsScreen {

    namespace blb = b_launcher_base;

    namespace detail {

        void select(const std::string& id, const std::shared_ptr<Choice>& choice, float rowY, bool blocked) {
            SelectWidget widget(id, choice);
            widget.bounds(Page::controlRight() - SELECT_W, rowY + Page::FIELD_Y, SELECT_W, Page::FIELD_H)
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
                    id, std::move(read), [write](const std::string& value) { write(Ui::trim(value)); }, hint);
            binding->limit = 1024;
            float x = Page::controlRight() - WIDE_FIELD;
            TextFieldWidget field(binding);
            field.box(x, rowY + Page::FIELD_Y, WIDE_FIELD, Page::FIELD_H)
                    .bounds(x, rowY + Page::FIELD_Y, WIDE_FIELD, Page::FIELD_H)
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
            const char* label;
        };

        const Group GROUPS[] = {{0xf11b, "游戏设置"}, {0xf108, "启动器选项"}};

        struct Tab {
            int section;
            int glyph;
            const char* label;
            int group;
        };

        const Tab TABS[] = {
                {SECTION_LAUNCH, 0xf04b, "全局启动项", GROUP_GAME},
                {SECTION_OPTIONS, 0xf1de, "全局游戏选项", GROUP_GAME},
                {SECTION_KEYS, 0xf11c, "按键绑定", GROUP_GAME},
                {SECTION_PATCH, 0xf462, "补丁", GROUP_GAME},
                {SECTION_FOLDERS, 0xf07b, "游戏目录", GROUP_GAME},
                {SECTION_LOOK, 0xf53f, "外观", GROUP_LAUNCHER},
                {SECTION_THEMES, 0xf1fc, "主题", GROUP_LAUNCHER},
                {SECTION_WINDOW, 0xf2d0, "窗口", GROUP_LAUNCHER},
                {SECTION_HOME, 0xf015, "主页", GROUP_LAUNCHER},
                {SECTION_NETWORK, 0xf019, "下载与网络", GROUP_LAUNCHER},
                {SECTION_RESET, 0xf085, "高级设置", GROUP_LAUNCHER},
                {SECTION_FEATURES, 0xf070, "功能隐藏", GROUP_LAUNCHER},
                {SECTION_JAVA, 0xf0f4, "Java 管理", GROUP_NONE},
                {SECTION_TOOLS, 0xf0ad, "工具箱", GROUP_NONE},
                {SECTION_ABOUT, 0xf05a, "关于", GROUP_NONE},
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
                        "搜索选项");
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
            const char* labelKey = nullptr;
            const char* keywordsKey = nullptr;
        };

        std::string entryLabel(const Entry& entry) {
            if (entry.labelKey != nullptr) {
                return std::string(I18n::tr(entry.labelKey));
            }
            return entry.label != nullptr ? std::string(entry.label) : std::string();
        }

        std::string entryKeywords(const Entry& entry) {
            if (entry.keywordsKey != nullptr) {
                return std::string(I18n::tr(entry.keywordsKey));
            }
            return entry.keywords != nullptr ? std::string(entry.keywords) : std::string();
        }

        const Entry ENTRIES[] = {
                {SECTION_LAUNCH, "默认游戏语言", "语言 中文 英文"},
                {SECTION_LAUNCH, "垃圾回收器", "GC ZGC G1 内存"},
                {SECTION_LAUNCH, "JVM 参数", "Java 虚拟机"},
                {SECTION_LAUNCH, "游戏参数", nullptr},
                {SECTION_LAUNCH, "显示游戏日志", nullptr},
                {SECTION_LAUNCH, "崩溃时问 AI", "ChatGPT Claude Grok DeepSeek Kimi"},
                {SECTION_LAUNCH, "崩溃时上传日志", "mclo.gs 二维码"},
                {SECTION_LAUNCH, "启动前命令", "cmd 脚本"},
                {SECTION_KEYS, nullptr, "快捷键 键位"},
                {SECTION_PATCH, "应用给默认设置的实例", "启用"},
                {SECTION_PATCH, "修复旧版皮肤", nullptr},
                {SECTION_PATCH, "自定义皮肤", "authlib 披风"},
                {SECTION_PATCH, "皮肤优先级", nullptr},
                {SECTION_PATCH, "皮肤来源", "Mojang LittleSkin"},
                {SECTION_PATCH, "皮肤图片", nullptr},
                {SECTION_PATCH, "披风图片", nullptr},
                {SECTION_PATCH, "正版玩家名", nullptr},
                {SECTION_PATCH, "自定义材质标记为已签名", nullptr},
                {SECTION_PATCH, "Log4Shell 漏洞修复", "log4j 安全"},
                {SECTION_PATCH, "中文输入修复", "输入法 IME"},
                {SECTION_PATCH, "Java 25 LWJGL 兼容", "Unsafe"},
                {SECTION_PATCH, "窗口标题", nullptr},
                {SECTION_PATCH, "窗口图标", nullptr},
                {SECTION_PATCH, "离线加入局域网", "LAN 联机"},
                {SECTION_PATCH, "输出调试日志", "debug"},
                {SECTION_FOLDERS, "默认版本隔离", "隔离"},
                {SECTION_FOLDERS, "实例列表", nullptr},
#if defined(_WIN32)
                {SECTION_FOLDERS, "搜索硬盘上的 .minecraft", "扫描 游戏目录"},
#endif
                {SECTION_LOOK, nullptr, nullptr, I18n::trKey("settings.look.language").data(),
                 I18n::trKey("settings.look.language_keywords").data()},
                {SECTION_LOOK, "主题色", "强调色 颜色 主色"},
                {SECTION_LOOK, "界面缩放", "缩放 大小"},
                {SECTION_LOOK, "模组名称", "中文名 原名"},
                {SECTION_LOOK, "账户头像", "皮肤 上半身 头部 立体头部"},
                {SECTION_LOOK, "背景图片", nullptr},
                {SECTION_LOOK, "背景图片文件", nullptr},
                {SECTION_LOOK, "界面音效", "声音"},
#if defined(_WIN32)
                {SECTION_THEMES, nullptr, "忘却的旋律 界面风格 EXUI"},
#endif
                {SECTION_LOOK, "布局", "侧栏 顶栏 启动栏"},
                {SECTION_LOOK, "主题动画", "动态 渐变"},
                {SECTION_LOOK, "动画帧率", "FPS 帧数"},
                {SECTION_LOOK, "主题字体大小", "字号 字体"},
                {SECTION_LOOK, "自定义着色器", "GLSL shader 着色器"},
                {SECTION_WINDOW, "紧凑模式", "托盘 迷你 小窗 Ctrl+M"},
                {SECTION_WINDOW, "记住窗口大小", nullptr},
                {SECTION_WINDOW, "允许多个启动器同时开启", "多开 单实例"},
                {SECTION_WINDOW, "使用系统窗口边框", "标题栏 边框"},
                {SECTION_WINDOW, "窗口标题", "任务栏"},
                {SECTION_WINDOW, "启动器标志", "图标 logo"},
                {SECTION_WINDOW, "侧栏标题", nullptr},
                {SECTION_HOME, "主页内容", "PCL XAML"},
                {SECTION_HOME, "主页组件", nullptr},
                {SECTION_HOME, "组件位置", nullptr},
                {SECTION_HOME, "快捷操作", nullptr},
                {SECTION_HOME, "已保存的服务器", nullptr},
                {SECTION_HOME, "服务器地址", nullptr},
                {SECTION_HOME, "服务器名称", nullptr},
                {SECTION_HOME, "主页文件", "XAML"},
                {SECTION_HOME, "联网主页网址", "XAML"},
                {SECTION_NETWORK, "Minecraft", "下载源 镜像 BMCLAPI"},
                {SECTION_NETWORK, "资源文件", "下载源 镜像 BMCLAPI"},
                {SECTION_NETWORK, "Modrinth", "下载源 镜像 MCIM"},
                {SECTION_NETWORK, "CurseForge", "下载源 镜像 MCIM"},
                {SECTION_NETWORK, "使用系统代理", "代理 proxy"},
                {SECTION_RESET, "默认删除方式", "系统回收站 永久删除 回收站 删除 移到回收站 删除方式 彻底删除"},
                {SECTION_RESET, "永久删除前再次确认", "确认 危险 长按 二次确认 防误删"},
                {SECTION_RESET, "使用启动引导", "引导"},
                {SECTION_RESET, "重置启动器选项", "恢复默认"},
                {SECTION_JAVA, nullptr, "JDK JRE 运行时"},
                {SECTION_TOOLS, nullptr, "自定义下载 PCL 主题"},
                {SECTION_ABOUT, nullptr, "版本 更新 鸣谢 开源"},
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
                if (entry.section == section && (entry.label != nullptr || entry.labelKey != nullptr) &&
                    label == entryLabel(entry)) {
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
                if (entry.section == section && (entry.label != nullptr || entry.labelKey != nullptr)) {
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
                bool whole = matches(tab.label) || (tab.group != GROUP_NONE && matches(GROUPS[tab.group].label));
                for (const Entry& entry : ENTRIES) {
                    whole = whole ||
                            (entry.section == tab.section && entry.label == nullptr && entry.labelKey == nullptr &&
                             matches(entryKeywords(entry)));
                }
                if (whole) {
                    hits.push_back({&tab, tab.label, false});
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
            std::string group = GROUPS[hit.tab->group].label;
            return hit.row ? group + " › " + hit.tab->label : group;
        }

        void searchField(bool covered) {
            float x = Page::left();
            float y = Page::top();
            bool filled = !typedSearch().empty();
            float clearX = x + detail::SIDE_W - 14.0f;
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
                    .box(x, y, detail::SIDE_W, SEARCH_H)
                    .bounds(x, y, filled ? detail::SIDE_W - 24.0f : detail::SIDE_W, SEARCH_H)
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
                detail::emptyState(0xf002, "没有找到“" + query + "”");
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

        void tabItem(const Tab& tab, float y, bool blocked) {
            NavItemWidget item("settings#tab#" + std::to_string(tab.section), Ui::glyph(tab.glyph), tab.label);
            item.selected(sections.page == tab.section)
                    .nested(tab.group != GROUP_NONE)
                    .bounds(Page::left(), y, detail::SIDE_W, detail::NAV_ITEM_H)
                    .block(blocked);
            item.paint();
            if (item.pressed) {
                sections.go(tab.section);
            }
        }

        void rail(bool covered) {
            searchField(covered);
            float y = Page::top() + SEARCH_H + 10.0f;
            int open = groupOf(sections.page);
            std::vector<const Tab*> tabs = shownTabs();
            size_t count = tabs.size();
            size_t i = 0;
            while (i < count) {
                const Tab& first = *tabs[i];
                if (first.group == GROUP_NONE) {
                    tabItem(first, y, covered);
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
                NavItemWidget header(key, Ui::glyph(group.glyph), group.label);
                header.bounds(Page::left(), y, detail::SIDE_W, detail::NAV_ITEM_H).block(covered);
                header.paint();
                if (header.pressed && open != first.group) {
                    sections.go(first.section);
                }
                y += detail::NAV_STEP;
                float shown = UiState::motion(key + "#open", open == first.group ? 1.0f : 0.0f, 16.0f);
                float height = UiRender::snapLayout((float) (end - i) * detail::NAV_STEP * shown);
                if (shown > 0.001f) {
                    UiRender::scissor(Page::left() - 4.0f, y, detail::SIDE_W + 8.0f, height);
                    float savedAlpha = UiRender::alphaMul;
                    UiRender::alphaMul = savedAlpha * shown;
                    for (size_t k = i; k < end; k++) {
                        tabItem(*tabs[k], y + (float) (k - i) * detail::NAV_STEP, covered || shown < 0.999f);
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
        if (query.empty()) {
            labelsCollected = false;
            drawSection(sections.page, covered);
        } else {
            uint64_t localeGen = I18n::generation();
            if ((!labelsCollected || collectedLocaleGeneration != localeGen) && !NewUi::popupOpen) {
                collectLabels();
                labelsCollected = true;
                collectedLocaleGeneration = localeGen;
            }
            resultsView(query, covered);
        }
        sections.end();
    }
}
