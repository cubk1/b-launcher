#include "ui/imgui/screens/settings/SettingsScreenInternal.h"
#include "ui/imgui/screens/settings/SettingsScreen.h"
#include "ui/imgui/screens/home/HomeWidgets.h"
#include "ui/imgui/screens/home/Homepage.h"
#include "ui/imgui/screens/home/QuickActions.h"
#include "ui/imgui/screens/onboarding/Onboarding.h"
#include "ui/imgui/screens/settings/ThemeManager.h"
#include "ui/imgui/screens/shell/Appearance.h"
#include "ui/imgui/screens/shell/Background.h"
#include "ui/imgui/screens/shell/Compact.h"
#include "ui/imgui/screens/shell/Dialog.h"
#include "ui/imgui/screens/shell/Logo.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/Textures.h"
#include "ui/imgui/screens/theme/ThemeRuntime.h"
#include "app/accounts/Avatars.h"
#include "app/downloads/DownloadSources.h"
#include "app/downloads/ModNames.h"
#include "app/launch/ServerList.h"
#include "app/system/Config.h"
#include "app/system/Customization.h"
#include "app/system/Deletion.h"
#include "app/system/Features.h"
#include "app/system/Language.h"
#include "app/system/Network.h"
#include "app/system/Notices.h"
#include "app/system/Platform.h"
#include "app/system/Services.h"

#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>

#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/value/Bind.h"
#include "ui/imgui/widget/SwatchWidget.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace SettingsScreen::detail {

    namespace blb = b_launcher_base;

    namespace {
        using Page::FIELD_H;

        bool dangerButton(const std::string& id, const std::string& text, float x, float y, float w, int glyph,
                          bool blocked) {
            bool hovered = !blocked && NewUi::hit(x, y, w, FIELD_H);
            float lit = UiState::motion(id + "#hover", hovered ? 1.0f : 0.0f, 18.0f);
            uint32_t red = UiTheme::danger() & 0x00FFFFFFu;
            UiRender::roundRect(x, y, w, FIELD_H, 7.0f, red | ((uint32_t) Ui::round(72.0f + 40.0f * lit) << 24));
            UiRender::outline(x, y, w, FIELD_H, 7.0f, red | ((uint32_t) Ui::round(140.0f + 70.0f * lit) << 24));
            float textW = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            if (glyph != 0) {
                float contentW = 10.0f + 6.0f + textW;
                float start = x + (w - contentW) * 0.5f;
                UiWidgets::icon(Ui::glyph(glyph), start + 5.0f, y + FIELD_H * 0.5f, UiTheme::danger(), 10.0f);
                UiRender::textY(text, start + 16.0f, y, FIELD_H, UiTheme::danger(), UiFont::MEDIUM,
                                UiWidgets::TEXT_CONTROL);
            } else {
                UiRender::textY(text, x + (w - textW) * 0.5f, y, FIELD_H, UiTheme::danger(), UiFont::MEDIUM,
                                UiWidgets::TEXT_CONTROL);
            }
            if (!blocked && NewUi::click(x, y, w, FIELD_H)) {
                UiSound::request(UiSound::forLabel(text));
                return true;
            }
            return false;
        }

        std::string fitTail(const std::string& text, float available) {
            return UiFont::fitStart(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, available);
        }

        struct ImageFile {
            const char* id;
            const char* label;
            const char* fallback;
            const char* resetTip;
            std::string path;
            bool busy;
            std::optional<std::filesystem::path> (*pick)(const std::filesystem::path&);
            void (*apply)(const std::string&);
        };

        void imageFileRow(const ImageFile& file, float y, bool blocked) {
            const std::string label = file.label;
            const std::string id = file.id;
            Page::label(label, y);
            float pickX = Page::controlRight() - 27.0f;
            float right = pickX - 8.0f;
            if (!file.path.empty()) {
                float resetX = pickX - 30.0f;
                if (Page::iconButton(id + "Reset", 0xf2ea, file.resetTip, resetX, y + 6.0f, blocked)) {
                    file.apply(std::string());
                }
                right = resetX - 8.0f;
            }
            if (Page::iconButton(id + "Pick", 0xf07c, "选择图片", pickX, y + 6.0f, blocked)) {
                std::filesystem::path start =
                        file.path.empty() ? Platform::userDirectory() : blb::path_from_utf8(file.path);
                if (std::optional<std::filesystem::path> picked = file.pick(start)) {
                    file.apply(blb::path_to_utf8(*picked));
                }
            }
            float labelRight = mainX() + 16.0f + UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 16.0f;
            float room = std::max(0.0f, right - labelRight - (file.busy ? 24.0f : 0.0f));
            std::string shown = file.path.empty() ? std::string(file.fallback)
                                                  : fitTail(Platform::display(blb::path_from_utf8(file.path)), room);
            float shownW = UiFont::width(shown, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            UiRender::textY(shown, right - shownW, y, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
            if (file.busy) {
                Page::spinner(right - shownW - 16.0f, y + Page::ROW_H * 0.5f, 7.0f, UiTheme::accent());
            }
        }

        void backgroundFileRow(float y, bool blocked) {
            imageFileRow({"settings#background", "背景图片文件", Background::themeImage() ? "主题图片" : "默认图片",
                          "恢复默认图片", Background::path(), Background::preparing(), Platform::pickImage,
                          Background::setPath},
                         y, blocked);
        }

        void logoFileRow(float y, bool blocked) {
            imageFileRow({"settings#logo", "启动器标志", "默认标志", "恢复默认标志", Logo::customPath(),
                          Logo::preparing(), Platform::pickLogo, Logo::setCustomPath},
                         y, blocked);
        }

        int lookCount() {
            return Appearance::backgroundImage() ? 8 : 7;
        }

        int windowCount() {
            return Appearance::systemFrameRunning() ? 6 : 7;
        }

        float restartControls(const std::string& id, float right, float labelEnd, float y, bool blocked,
                              std::string& unshown) {
            bool busy = Services::busy();
            std::string text = "立即重启";
            float w = Page::buttonWidth(text, 0xf2f1);
            float x = right - w;
            if (Page::button(id, text, x, y + Page::FIELD_Y, w, true, blocked || busy, 0xf2f1) &&
                !Platform::restart()) {
                Notices::add(Notices::Kind::Failed, "重启失败，请手动重新打开启动器", 5000);
            }
            std::string hint = busy ? "任务进行中，暂不能重启" : "重启后生效";
            float hintX = x - 12.0f - UiFont::width(hint, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            if (hintX >= labelEnd) {
                UiRender::textY(hint, hintX, y, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                UiWidgets::TEXT_CONTROL);
                return hintX - 8.0f;
            }
            unshown = hint;
            return x - 8.0f;
        }

        void systemFrameRow(float y, bool blocked) {
            const std::string label = "使用系统窗口边框";
            if (Appearance::systemFrame() != Appearance::systemFrameRunning()) {
                float labelEnd =
                        mainX() + 16.0f + UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 12.0f;
                std::string unshown;
                restartControls("settings#frameRestart", Page::controlRight() - 30.0f - 12.0f, labelEnd, y, blocked,
                                unshown);
            }
            Page::label(label, y);
            toggle(
                    "settings#systemFrame", [] { return Appearance::systemFrame(); },
                    [](bool on) { Appearance::setSystemFrame(on); }, y, blocked);
        }

        void lookRows(float y, bool blocked) {
            Page::label(std::string(I18n::tr("settings.look.language")), y);
            static auto language = [] {
                std::vector<std::pair<std::string, std::string>> opts;
                opts.reserve(Language::OPTIONS.size());
                for (const Language::Option& option : Language::OPTIONS) {
                    opts.emplace_back(option.code, option.labelKey);
                }
                return ModeBinding::mappedTranslated<std::string>(
                        "settings#language", Language::setting, Language::set, std::move(opts),
                        std::string(I18n::trKey("language.auto")));
            }();
            select("settings#language", language, y, blocked);
            y += Page::ROW_H;

            Page::label("主题色", y);
            auto accent = std::make_shared<ColorBinding>(
                    "settings#accent", [] { return Appearance::accent(); },
                    [](uint32_t argb) { Appearance::setAccent(argb); });
            accent->resetTo(Appearance::defaultAccent());
            std::string picker = ThemeRuntime::accentPicker();
            accent->opaque = true;
            accent->hueOnly = picker == "hue";
            bool locked = picker == "none";
            float swatchX = Page::controlRight() - 15.0f;
            float savedAlpha = UiRender::alphaMul;
            if (locked) {
                UiRender::alphaMul = savedAlpha * 0.45f;
            }
            SwatchWidget swatch(accent);
            swatch.swatchAt(swatchX, y + Page::SWATCH_Y)
                    .picker(swatchX - 214.0f - 12.0f, y + (accent->hueOnly ? 7.0f : -120.0f))
                    .hoverRing()
                    .block(blocked || locked);
            swatch.paint();
            UiRender::alphaMul = savedAlpha;
            y += Page::ROW_H;

            Page::label("界面缩放", y);
            select("settings#zoom",
                   std::make_shared<ModeBinding>(
                           "settings#zoom", [] { return std::to_string(Appearance::zoom()) + "%"; },
                           [](const std::string& option) { Appearance::setZoom(std::atoi(option.c_str())); },
                           [] {
                               std::vector<std::string> options;
                               for (int percent : Appearance::zooms()) {
                                   options.push_back(std::to_string(percent) + "%");
                               }
                               return options;
                           }),
                   y, blocked);
            y += Page::ROW_H;

            Page::label("模组名称", y);
            select("settings#modNames",
                   std::make_shared<ModeBinding>(
                           "settings#modNames", [] { return std::string(ModNames::original() ? "原名" : "中文名"); },
                           [](const std::string& value) { ModNames::setOriginal(value == "原名"); },
                           [] { return std::vector<std::string>{"中文名", "原名"}; }),
                   y, blocked);
            y += Page::ROW_H;

            Page::label("账户头像", y);
            static auto avatars = ModeBinding::mappedTranslated<Avatars::Style>(
                    "settings#avatars", Avatars::style, Avatars::setStyle,
                    optionPairs<Avatars::Style>(Avatars::STYLE_OPTIONS));
            select("settings#avatars", avatars, y, blocked);
            y += Page::ROW_H;

            Page::label("背景图片", y);
            toggle(
                    "settings#background", [] { return Appearance::backgroundImage(); },
                    [](bool on) { Appearance::setBackgroundImage(on); }, y, blocked);
            y += Page::ROW_H;

            if (Appearance::backgroundImage()) {
                backgroundFileRow(y, blocked);
                y += Page::ROW_H;
            }

            Page::label("界面音效", y);
            toggle(
                    "settings#sounds", [] { return Appearance::uiSounds(); },
                    [](bool on) { Appearance::setUiSounds(on); }, y, blocked);
        }

        void compactRow(float y, bool blocked) {
            const std::string label = "紧凑模式";
            Page::label(label, y);
            float labelEnd = mainX() + 16.0f + UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 10.0f;
            Page::tag("Ctrl+M", labelEnd, y, UiTheme::surfaceRaised(), UiTheme::textSecondary(), 7.0f);
            std::string text = "切换";
            float w = Page::buttonWidth(text, 0xf422);
            if (Page::button("settings#compact", text, Page::controlRight() - w, y + Page::FIELD_Y, w, false, blocked,
                             0xf422)) {
                Compact::request(true);
            }
        }

        void windowSettingRows(float y, bool blocked) {
            compactRow(y, blocked);
            y += Page::ROW_H;

            Page::label("记住窗口大小", y);
            toggle(
                    "settings#rememberWindow", [] { return Appearance::rememberWindow(); },
                    [](bool on) { Appearance::setRememberWindow(on); }, y, blocked);
            y += Page::ROW_H;

            Page::label("允许多个启动器同时开启", y);
            toggle(
                    "settings#allowMultipleInstances",
                    [] { return Config::data().value("allowMultipleInstances", true); },
                    [](bool on) {
                        Config::data()["allowMultipleInstances"] = on;
                        Config::save();
                        Platform::claimLaunches();
                    },
                    y, blocked);
            y += Page::ROW_H;

            systemFrameRow(y, blocked);
            y += Page::ROW_H;

            textRow(
                    "settings#windowTitle", "窗口标题", [] { return Appearance::customWindowTitle(); },
                    [](const std::string& value) { Appearance::setWindowTitle(value); }, y, blocked,
                    Appearance::defaultWindowTitle());
            y += Page::ROW_H;

            logoFileRow(y, blocked);
            y += Page::ROW_H;

            if (!Appearance::systemFrameRunning()) {
                textRow(
                        "settings#brandTitle", "侧栏标题", [] { return Appearance::customBrandTitle(); },
                        [](const std::string& value) { Appearance::setBrandTitle(value); }, y, blocked,
                        Appearance::defaultBrandTitle());
            }
        }

        class SavedServers final : public Choice {
        public:
            SavedServers() : Choice("settings#savedServers") {}

            std::vector<std::string> options() override {
                sync();
                return keys;
            }

            bool selected(const std::string& option) override {
                const ServerList::Server* server = find(option);
                return server != nullptr && matches(*server);
            }

            void choose(const std::string& option) override {
                if (const ServerList::Server* server = find(option)) {
                    HomeWidgets::setServerAddress(server->address);
                    HomeWidgets::setServerName(server->name);
                }
            }

            std::string label() override {
                if (const ServerList::Server* server = find(blb::to_lower(Ui::trim(HomeWidgets::serverAddress())))) {
                    return server->name.empty() ? server->address : server->name;
                }
                return ServerList::loading() ? "正在读取…" : keys.empty() ? "没有保存的服务器" : "选择服务器";
            }

            std::string optionLabel(const std::string& option) override {
                const ServerList::Server* server = find(option);
                return server != nullptr ? (server->name.empty() ? server->address : server->name) : option;
            }

            uint32_t optionImage(const std::string& option) override {
                const ServerList::Server* server = find(option);
                return server != nullptr ? Textures::of(server->icon) : 0;
            }

            std::string optionDetail(const std::string& option) override {
                const ServerList::Server* server = find(option);
                return server != nullptr && !server->name.empty() ? server->address : std::string();
            }

        private:
            bool cached = false;
            unsigned seenRevision = 0;
            std::vector<std::string> keys;
            std::unordered_map<std::string, ServerList::Server> entries;

            void sync() {
                const auto& servers = ServerList::servers();
                unsigned revision = ServerList::revision();
                if (cached && seenRevision == revision) {
                    return;
                }
                keys.clear();
                entries.clear();
                keys.reserve(servers.size());
                entries.reserve(servers.size());
                for (const ServerList::Server& server : servers) {
                    std::string key = blb::to_lower(server.address);
                    if (entries.emplace(key, server).second) {
                        keys.push_back(std::move(key));
                    }
                }
                seenRevision = revision;
                cached = true;
            }

            const ServerList::Server* find(const std::string& option) {
                sync();
                auto found = entries.find(option);
                return found != entries.end() ? &found->second : nullptr;
            }

            static bool matches(const ServerList::Server& server) {
                return blb::to_lower(server.address) == blb::to_lower(Ui::trim(HomeWidgets::serverAddress()));
            }
        };

        void savedServerRow(float y, bool blocked) {
            static auto saved = std::make_shared<SavedServers>();
            Page::label("已保存的服务器", y);
            select("settings#savedServers", saved, y, blocked || ServerList::servers().empty());
        }

        int homepageCount() {
            int kind = Homepage::source();
            if (kind == Homepage::SOURCE_NONE) {
                return 2 + (HomeWidgets::enabled(HomeWidgets::LAUNCH) ? 1 : 0) +
                        (HomeWidgets::enabled(HomeWidgets::QUICK) ? 1 : 0) +
                        (HomeWidgets::enabled(HomeWidgets::SERVER) ? 3 : 0);
            }
            return kind == Homepage::SOURCE_FILE || kind == Homepage::SOURCE_URL ? 2 : 1;
        }

        void homepageFileRow(float y, bool blocked) {
            const std::string label = "主页文件";
            Page::label(label, y);
            std::string path = Homepage::file();
            float pickX = Page::controlRight() - 27.0f;
            if (Page::iconButton("settings#homepagePick", 0xf07c, "选择 XAML 文件", pickX, y + 6.0f, blocked)) {
                std::filesystem::path start =
                        path.empty() ? Platform::userDirectory() : blb::path_from_utf8(path).parent_path();
                std::vector<std::filesystem::path> picked =
                        Platform::pickFiles(start, L"选择主页文件", L"XAML 文件", L"*.xaml;*.xml;*.txt");
                if (!picked.empty()) {
                    Homepage::setFile(blb::path_to_utf8(picked.front()));
                }
            }
            float right = pickX - 8.0f;
            float labelRight = mainX() + 16.0f + UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 16.0f;
            std::string shown = path.empty()
                    ? std::string("未选择")
                    : fitTail(Platform::display(blb::path_from_utf8(path)), std::max(0.0f, right - labelRight));
            float shownW = UiFont::width(shown, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            UiRender::textY(shown, right - shownW, y, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
        }

        void homepageRows(float y, bool blocked) {
            bool homeLocked = Customization::homepageLocked();
            bool lockBlocked = blocked || homeLocked;
            Page::label("主页内容", y);
            float savedAlpha = UiRender::alphaMul;
            if (homeLocked) {
                UiRender::alphaMul = savedAlpha * 0.45f;
            }
            auto homepageBinding = std::make_shared<ModeBinding>(
                    "settings#homepage", [] { return Homepage::currentOptionId(); },
                    [](const std::string& value) { Homepage::chooseOption(value); },
                    [] { return Homepage::optionIds(); });
            homepageBinding->labelWith([](const std::string& id) { return Homepage::optionLabel(id); });
            select("settings#homepage", homepageBinding, y, lockBlocked);
            UiRender::alphaMul = savedAlpha;
            y += Page::ROW_H;
            if (Homepage::source() == Homepage::SOURCE_NONE) {
                Page::label("主页组件", y);
                select("settings#homeWidgets", HomeWidgets::choice(), y, blocked);
                if (HomeWidgets::enabled(HomeWidgets::LAUNCH)) {
                    y += Page::ROW_H;
                    Page::label("组件位置", y);
                    select("settings#homeAlign",
                           std::make_shared<ModeBinding>(
                                   "settings#homeAlign",
                                   [] { return std::string(HomeWidgets::alignBottom() ? "靠下" : "垂直居中"); },
                                   [](const std::string& value) { HomeWidgets::setAlignBottom(value == "靠下"); },
                                   [] { return std::vector<std::string>{"垂直居中", "靠下"}; }),
                           y, blocked);
                }
                if (HomeWidgets::enabled(HomeWidgets::QUICK)) {
                    y += Page::ROW_H;
                    Page::label("快捷操作", y);
                    select("settings#quickActions", QuickActions::choice(), y, blocked);
                }
                if (HomeWidgets::enabled(HomeWidgets::SERVER)) {
                    y += Page::ROW_H;
                    savedServerRow(y, blocked);
                    y += Page::ROW_H;
                    textRow(
                            "settings#serverAddress", "服务器地址", [] { return HomeWidgets::serverAddress(); },
                            [](const std::string& value) { HomeWidgets::setServerAddress(value); }, y, blocked,
                            "例如 mc.example.com");
                    y += Page::ROW_H;
                    textRow(
                            "settings#serverName", "服务器名称", [] { return HomeWidgets::serverName(); },
                            [](const std::string& value) { HomeWidgets::setServerName(value); }, y, blocked,
                            "使用服务器地址");
                }
            } else if (Homepage::source() == Homepage::SOURCE_FILE) {
                if (homeLocked) {
                    UiRender::alphaMul = savedAlpha * 0.45f;
                }
                homepageFileRow(y, lockBlocked);
                UiRender::alphaMul = savedAlpha;
            } else if (Homepage::source() == Homepage::SOURCE_URL) {
                if (homeLocked) {
                    UiRender::alphaMul = savedAlpha * 0.45f;
                }
                textRow(
                        "settings#homepageUrl", "联网主页网址", [] { return Homepage::url(); },
                        [](const std::string& value) { Homepage::setUrl(value); }, y, lockBlocked);
                UiRender::alphaMul = savedAlpha;
            }
        }

        void downloadRows(float y, bool blocked) {
            for (const DownloadSources::KindOption& row : DownloadSources::KINDS) {
                DownloadSources::Kind kind = row.kind;
                std::string id = std::string("settings#source") + row.key;
                Page::label(std::string(I18n::tr(row.label)), y);
                select(id,
                       ModeBinding::mappedTranslated<blb::net::source_order>(
                               id, [kind] { return DownloadSources::order(kind); },
                               [kind](blb::net::source_order value) { DownloadSources::setOrder(kind, value); },
                               optionPairs<blb::net::source_order>(DownloadSources::ORDERS)),
                       y, blocked);
                y += Page::ROW_H;
            }
        }

        void networkRows(float y, bool blocked) {
            Page::label("使用系统代理", y);
            toggle(
                    "settings#systemProxy", [] { return Network::systemProxy(); },
                    [](bool on) { Network::setSystemProxy(on); }, y, blocked);
            y += Page::ROW_H;
            Page::label("以离线模式启动", y);
            toggle(
                    "settings#offlineLaunch", [] { return Network::offlineLaunch(); },
                    [](bool on) { Network::setOfflineLaunch(on); }, y, blocked);
        }

        void confirmReset() {
            Dialog::open("settings#resetAll", 480.0f, 186.0f, [](float x, float y, float w, float h) {
                UiRender::textY("重置启动器选项？", x + 20.0f, y + 20.0f, 26.0f, UiTheme::textPrimary(), UiFont::MEDIUM,
                                16.0f);
                UiRender::textY("外观、主页、窗口等设置恢复默认，启动器会重启。", x + 20.0f, y + 56.0f, 20.0f,
                                UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                UiRender::textY("账户、实例和下载的文件不受影响。", x + 20.0f, y + 76.0f, 20.0f,
                                UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                float buttonY = y + h - 20.0f - Page::FIELD_H;
                if (Page::button("settings#resetAll#cancel", "取消", x + w - 212.0f, buttonY, 72.0f, false, false)) {
                    Dialog::close();
                    return;
                }
                if (dangerButton("settings#resetAll#confirm", "重置并重启", x + w - 124.0f, buttonY, 104.0f, 0xf2f1,
                                 false)) {
                    Dialog::close();
                    if (!Config::reset()) {
                        Notices::add(Notices::Kind::Failed, "无法保存重置后的设置，请稍后重试", 5000);
                        return;
                    }
                    if (!Platform::restart()) {
                        Notices::add(Notices::Kind::Failed, "重启失败，请手动重新打开启动器", 5000);
                    }
                }
            });
        }

        void guideRow(float y, bool blocked) {
            const std::string label = "使用启动引导";
            const std::string text = "开始引导";
            Page::label(label, y);
            float w = Page::buttonWidth(text, 0xf0d0);
            float x = Page::controlRight() - w;
            if (Page::button("settings#guide", text, x, y + Page::FIELD_Y, w, false, blocked, 0xf0d0)) {
                Onboarding::start();
            }
        }

        void resetRow(float y, bool blocked) {
            const std::string label = "重置启动器选项";
            const std::string text = "重置并重启";
            Page::label(label, y);
            float w = Page::buttonWidth(text, 0xf2f1);
            float x = Page::controlRight() - w;
            if (dangerButton("settings#resetAll", text, x, y + Page::FIELD_Y, w, 0xf2f1, blocked || Services::busy())) {
                confirmReset();
            }
        }

        void deleteModeRow(float y, bool blocked) {
            Page::label("默认删除方式", y);
            static auto mode = ModeBinding::mapped<Deletion::Mode>(
                    "settings#deleteMode", Deletion::mode, Deletion::setMode,
                    {{Deletion::Mode::Recycle, "移到系统回收站"}, {Deletion::Mode::Permanent, "直接永久删除"}});
            select("settings#deleteMode", mode, y, blocked);
        }

        void deleteConfirmRow(float y, bool blocked) {
            Page::label("永久删除前再次确认", y);
            toggle(
                    "settings#deleteConfirm", [] { return Deletion::confirmPermanent(); },
                    [](bool on) { Deletion::setConfirmPermanent(on); }, y, blocked);
        }
    }

    void drawLook(bool covered) {
        int look = lookCount();
        int theme = ThemeManager::settingCount();
        int display = ThemeManager::displayCount();
        float contentH = look * Page::ROW_H + Page::GAP + Page::CAPTION_H + display * Page::ROW_H;
        if (theme > 0) {
            contentH += Page::GAP + Page::CAPTION_H + theme * Page::ROW_H;
        }
        Page::Scroll body("settings#look", Page::top(), MainWindow::height() - 14.0f, contentH);
        bool outside = body.begin();
        bool blocked = outside || covered;
        float y = body.top - body.offset;
        Page::card(y, look);
        lookRows(y, blocked);
        y += look * Page::ROW_H + Page::GAP;
        if (theme > 0) {
            Page::caption("主题设置", y);
            y += Page::CAPTION_H;
            Page::card(y, theme);
            ThemeManager::settingRows(mainX(), mainW(), y, blocked);
            y += theme * Page::ROW_H + Page::GAP;
        }
        Page::caption("主题偏好", y);
        y += Page::CAPTION_H;
        Page::card(y, display);
        ThemeManager::displayRows(mainX(), mainW(), y, blocked);
        body.end();
    }

    void drawWindow(bool covered) {
        cardPage("settings#window", windowCount(), covered, windowSettingRows);
    }

    void drawHome(bool covered) {
        cardPage("settings#home", homepageCount(), covered, homepageRows);
    }

    void drawNetwork(bool covered) {
        float contentH = 2 * Page::CAPTION_H + 6 * Page::ROW_H + Page::GAP;
        Page::Scroll body("settings#network", Page::top(), MainWindow::height() - 14.0f, contentH);
        bool outside = body.begin();
        bool blocked = outside || covered;
        float y = body.top - body.offset;
        Page::caption("下载源", y);
        Page::card(y + Page::CAPTION_H, 4);
        downloadRows(y + Page::CAPTION_H, blocked);
        y += Page::CAPTION_H + 4 * Page::ROW_H + Page::GAP;
        Page::caption("网络", y);
        Page::card(y + Page::CAPTION_H, 2);
        networkRows(y + Page::CAPTION_H, blocked);
        body.end();
    }

    void drawAdvanced(bool covered) {
        constexpr int rows = 2;
        float contentH = 2 * Page::CAPTION_H + 4 * Page::ROW_H + Page::GAP;
        Page::Scroll body("settings#advanced", Page::top(), MainWindow::height() - 14.0f, contentH);
        bool outside = body.begin();
        bool blocked = outside || covered;
        float y = body.top - body.offset;
        Page::caption("资源删除设置", y);
        Page::card(y + Page::CAPTION_H, rows);
        deleteModeRow(y + Page::CAPTION_H, blocked);
        deleteConfirmRow(y + Page::CAPTION_H + Page::ROW_H, blocked);
        y += Page::CAPTION_H + rows * Page::ROW_H + Page::GAP;
        Page::caption("引导与重置", y);
        Page::card(y + Page::CAPTION_H, rows);
        guideRow(y + Page::CAPTION_H, blocked);
        resetRow(y + Page::CAPTION_H + Page::ROW_H, blocked);
        body.end();
    }

    void drawFeatures(bool covered) {
        const char* const captions[3] = {"页面", "功能", "设置分区"};
        std::vector<const Features::Info*> groups[3];
        for (const Features::Info& info : Features::all()) {
            groups[info.group].push_back(&info);
        }
        float contentH = Page::CAPTION_H + Page::ROW_H;
        for (const auto& group : groups) {
            contentH += Page::CAPTION_H + (float) group.size() * Page::ROW_H + Page::GAP;
        }
        Page::Scroll body("settings#features", Page::top(), MainWindow::height() - 14.0f, contentH);
        bool outside = body.begin();
        bool blocked = outside || covered;
        float y = body.top - body.offset;
        for (int g = 0; g < 3; g++) {
            Page::caption(captions[g], y);
            y += Page::CAPTION_H;
            Page::card(y, (int) groups[g].size());
            for (const Features::Info* info : groups[g]) {
                Page::label(std::string(I18n::tr(info->label)), y);
                Features::Feature id = info->id;
                if (Features::locked(id)) {
                    std::string tag = "已锁定";
                    float w = UiFont::width(tag, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + 12.0f;
                    Page::tag(tag, Page::controlRight() - w, y, UiTheme::surfaceRaised(), UiTheme::textMuted());
                } else {
                    toggle(
                            std::string("settings#feature#") + info->key, [id] { return !Features::hidden(id); },
                            [id](bool on) { Features::setHidden(id, !on); }, y, blocked);
                }
                y += Page::ROW_H;
            }
            y += Page::GAP;
        }
        Page::caption("定制版", y);
        y += Page::CAPTION_H;
        Page::card(y, 1);
        if (Page::navRow("settings#makePack", "定制启动器", "", y, blocked, Page::rowCorners(0, 1), 0xf552)) {
            showLauncherBuilder();
        }
        body.end();
    }
}
