#include "ui/imgui/screens/settings/LauncherBuilderPage.h"
#include "app/system/Customization.h"
#include "app/system/Features.h"
#include "app/system/LauncherBuilder.h"
#include "app/system/Platform.h"
#include "ui/imgui/screens/downloads/DownloadsParts.h"
#include "ui/imgui/screens/home/Homepage.h"
#include "ui/imgui/screens/shell/Appearance.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/theme/ThemeStore.h"

#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiPageTransition.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/value/Bind.h"
#include "ui/imgui/widget/SelectWidget.h"
#include "ui/imgui/widget/TextFieldWidget.h"
#include "ui/imgui/widget/ToggleWidget.h"

#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace LauncherBuilderPage {

    namespace blb = b_launcher_base;
    using LauncherBuilder::Project;

    namespace {
        constexpr float WIDE = 300.0f;
        constexpr float SELECT_W = 180.0f;
        constexpr int TAB_BASIC = 0;
        constexpr int TAB_HOME = 1;
        constexpr int TAB_SERVERS = 2;
        constexpr int TAB_LIMITS = 3;
        PageTransition tabs(TAB_BASIC);

        Project& project() {
            return LauncherBuilder::project();
        }

        void save() {
            LauncherBuilder::save();
        }

        void textField(const std::string& id, std::function<std::string()> read,
                       std::function<void(const std::string&)> write, const std::string& placeholder, float x, float y,
                       float w, bool blocked) {
            auto value = std::make_shared<TextBinding>(id, std::move(read), std::move(write), placeholder);
            value->limit = 300;
            TextFieldWidget widget(value);
            widget.box(x, y, w, Page::FIELD_H).bounds(x, y, w, Page::FIELD_H).block(blocked);
            widget.paint();
        }

        void textRow(const char* key, const char* label, std::string Project::* member, const std::string& placeholder,
                     float w, float y, bool blocked) {
            Page::label(label, y);
            textField(
                    std::string("builder#") + key, [member] { return project().*member; },
                    [member](const std::string& text) {
                        project().*member = Ui::trim(text);
                        save();
                    },
                    placeholder, Page::controlRight() - w, y + Page::FIELD_Y, w, blocked);
        }

        void toggleRow(const char* key, const char* label, std::function<bool()> read, std::function<void(bool)> write,
                       float y, bool blocked) {
            Page::label(label, y);
            std::string id = std::string("builder#") + key;
            auto flag = std::make_shared<FlagBinding>(id, std::move(read), std::move(write));
            ToggleWidget widget(id, flag, true);
            widget.bounds(Page::controlRight() - 30.0f, y + (Page::ROW_H - 18.0f) * 0.5f, 30.0f, 18.0f)
                    .hitArea(Page::columnLeft(), y, Page::columnWidth(), Page::ROW_H)
                    .block(blocked);
            widget.paint();
        }

        void flagRow(const char* key, const char* label, bool Project::* member, float y, bool blocked) {
            toggleRow(
                    key, label, [member] { return project().*member; },
                    [member](bool on) {
                        project().*member = on;
                        save();
                    },
                    y, blocked);
        }

        void selectRow(const char* key, const char* label, const std::shared_ptr<Choice>& choice, float y,
                       bool blocked) {
            Page::label(label, y);
            SelectWidget widget(std::string("builder#") + key, choice);
            widget.bounds(Page::controlRight() - SELECT_W, y + Page::FIELD_Y, SELECT_W, Page::FIELD_H).block(blocked);
            widget.paint();
        }

        void fileRow(const char* key, const char* label, std::string Project::* member,
                     const std::function<std::optional<std::filesystem::path>(const std::filesystem::path&)>& pick,
                     float y, bool blocked) {
            Page::label(label, y);
            std::string id = std::string("builder#") + key;
            std::string path = project().*member;
            float pickX = Page::controlRight() - 27.0f;
            float right = pickX - 8.0f;
            if (!path.empty()) {
                float resetX = pickX - 30.0f;
                if (Page::iconButton(id + "#clear", 0xf2ed, std::string(I18n::tr("common.remove")), resetX,
                                     y + 6.0f, blocked)) {
                    project().*member = std::string();
                    save();
                }
                right = resetX - 8.0f;
            }
            if (Page::iconButton(id + "#pick", 0xf07c, std::string(I18n::tr("ui.settings.builder.pick_file")), pickX,
                                 y + 6.0f, blocked)) {
                std::filesystem::path start =
                        path.empty() ? Platform::userDirectory() : blb::path_from_utf8(path).parent_path();
                if (std::optional<std::filesystem::path> picked = pick(start)) {
                    project().*member = blb::path_to_utf8(*picked);
                    save();
                }
            }
            float labelRight =
                    Page::columnLeft() + 16.0f + UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 16.0f;
            std::string shown = path.empty()
                    ? std::string(I18n::tr("common.not_selected"))
                    : UiFont::fitStart(Platform::display(blb::path_from_utf8(path)), UiFont::MEDIUM,
                                       UiWidgets::TEXT_CONTROL, std::max(0.0f, right - labelRight));
            float shownW = UiFont::width(shown, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            UiRender::textY(shown, right - shownW, y, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
        }

        std::optional<std::filesystem::path> pickXaml(const std::filesystem::path& start) {
            std::wstring dialogTitle = I18n::trw("ui.settings.launcher.pick_homepage_title");
            std::wstring filterName = I18n::trw("ui.settings.launcher.xaml_files_filter");
            std::vector<std::filesystem::path> picked =
                    Platform::pickFiles(start, dialogTitle.c_str(), filterName.c_str(), L"*.xaml;*.xml;*.txt");
            if (picked.empty()) {
                return std::nullopt;
            }
            return picked.front();
        }

        class FeatureChoice final : public Choice {
        public:
            FeatureChoice() : Choice("builder#hidden") {}

            std::vector<std::string> options() override {
                std::vector<std::string> out;
                for (const Features::Info& info : Features::all()) {
                    out.push_back(info.key);
                }
                return out;
            }

            std::string optionLabel(const std::string& option) override {
                const Features::Info* info = find(option);
                return info != nullptr ? std::string(I18n::tr(info->label)) : option;
            }

            bool multi() override {
                return true;
            }

            bool selected(const std::string& option) override {
                const Features::Info* info = find(option);
                std::vector<std::string>& hidden = project().hidden;
                return info != nullptr && std::find(hidden.begin(), hidden.end(), info->key) != hidden.end();
            }

            void choose(const std::string& option) override {
                const Features::Info* info = find(option);
                if (info == nullptr) {
                    return;
                }
                std::vector<std::string>& hidden = project().hidden;
                auto at = std::find(hidden.begin(), hidden.end(), info->key);
                if (at == hidden.end()) {
                    hidden.push_back(info->key);
                } else {
                    hidden.erase(at);
                }
                save();
            }

            std::string label() override {
                size_t count = project().hidden.size();
                if (count == 0) {
                    return std::string(I18n::tr("common.none"));
                }
                return I18n::trf(count == 1 ? I18n::key("ui.settings.builder.hidden_count_one")
                                            : I18n::key("ui.settings.builder.hidden_count_other"),
                                 count);
            }

        private:
            static const Features::Info* find(const std::string& key) {
                for (const Features::Info& info : Features::all()) {
                    if (key == info.key) {
                        return &info;
                    }
                }
                return nullptr;
            }
        };

        std::shared_ptr<Choice> themeChoice() {
            auto binding = std::make_shared<ModeBinding>(
                    "builder#theme",
                    [] {
                        for (const Appearance::Theme& theme : Appearance::themes()) {
                            if (theme.key == project().theme) {
                                return theme.key;
                            }
                        }
                        return std::string();
                    },
                    [](const std::string& key) {
                        project().theme = key;
                        save();
                    },
                    [] {
                        std::vector<std::string> out = {std::string()};
                        for (const Appearance::Theme& theme : Appearance::themes()) {
                            out.push_back(theme.key);
                        }
                        return out;
                    });
            binding->labelWith([](const std::string& key) {
                if (key.empty()) {
                    return std::string(I18n::tr("ui.settings.builder.unspecified"));
                }
                for (const Appearance::Theme& theme : Appearance::themes()) {
                    if (theme.key == key) {
                        return theme.label;
                    }
                }
                return key;
            });
            return binding;
        }

        std::shared_ptr<Choice> homepageChoice() {
            auto binding = std::make_shared<ModeBinding>(
                    "builder#homepage",
                    [] {
                        const Project& p = project();
                        if (p.homepage == "none" || p.homepage == "announcement" || p.homepage == "file" ||
                            p.homepage == "url") {
                            return p.homepage;
                        }
                        if (p.homepage == "preset") {
                            return Homepage::presetOptionFor(p.homepagePreset);
                        }
                        return std::string("default");
                    },
                    [](const std::string& optionId) {
                        Project& p = project();
                        if (optionId == "default") {
                            p.homepage.clear();
                        } else if (optionId == "none" || optionId == "announcement" || optionId == "file" ||
                                   optionId == "url") {
                            p.homepage = optionId;
                        } else {
                            p.homepage = "preset";
                            p.homepagePreset = Homepage::storedPresetFor(optionId);
                        }
                        save();
                    },
                    [] {
                        std::vector<std::string> out = {"default"};
                        for (const std::string& id : Homepage::optionIds()) {
                            out.push_back(id);
                        }
                        return out;
                    });
            binding->labelWith([](const std::string& optionId) {
                return optionId == "default" ? std::string(I18n::tr("ui.settings.builder.unspecified"))
                                             : Homepage::optionLabel(optionId);
            });
            return binding;
        }

        std::shared_ptr<Choice> joinChoice() {
            auto binding = std::make_shared<ModeBinding>(
                    "builder#autoJoin",
                    [] {
                        const Project& p = project();
                        if (p.autoJoin == "choose") {
                            return std::string("choose");
                        }
                        for (const LauncherBuilder::Server& server : p.servers) {
                            if (!server.address.empty() && server.address == p.autoJoin) {
                                return "server:" + server.address;
                            }
                        }
                        return std::string();
                    },
                    [](const std::string& optionId) {
                        Project& p = project();
                        p.autoJoin.clear();
                        if (optionId == "choose") {
                            p.autoJoin = "choose";
                        } else if (optionId.rfind("server:", 0) == 0) {
                            p.autoJoin = optionId.substr(7);
                        }
                        save();
                    },
                    [] {
                        std::vector<std::string> out = {std::string(), "choose"};
                        for (const LauncherBuilder::Server& server : project().servers) {
                            if (!server.address.empty()) {
                                out.push_back("server:" + server.address);
                            }
                        }
                        return out;
                    });
            binding->labelWith([](const std::string& optionId) {
                if (optionId.empty()) {
                    return std::string(I18n::tr("ui.settings.builder.auto_join_off"));
                }
                if (optionId == "choose") {
                    return std::string(I18n::tr("ui.settings.builder.auto_join_choose"));
                }
                if (optionId.rfind("server:", 0) == 0) {
                    std::string address = optionId.substr(7);
                    for (const LauncherBuilder::Server& server : project().servers) {
                        if (server.address == address) {
                            return server.name.empty() ? server.address : server.name;
                        }
                    }
                    return address;
                }
                return optionId;
            });
            return binding;
        }

        void stopEditing(const std::string& prefix) {
            if (NewUi::textEditing.rfind(prefix, 0) == 0) {
                NewUi::cancelTextEdit();
            }
        }

        template <class Item>
        float listRows(const char* key, std::vector<Item>& items, std::string Item::* first, std::string Item::* second,
                       const char* firstHint, const char* secondHint, const char* addLabel, int extra, float y,
                       bool blocked) {
            int count = (int) items.size() + 1;
            Page::card(y, count + extra);
            std::string prefix = std::string("builder#") + key + "#";
            float left = Page::columnLeft() + 16.0f;
            float deleteX = Page::controlRight() - 27.0f;
            float firstW = 150.0f;
            float secondX = left + firstW + 10.0f;
            float secondW = std::max(80.0f, deleteX - 8.0f - secondX);
            int removed = -1;
            for (int i = 0; i < (int) items.size(); i++) {
                float rowY = y + i * Page::ROW_H;
                std::string row = prefix + std::to_string(i);
                textField(
                        row + "#a", [&items, i, first] { return i < (int) items.size() ? items[i].*first : ""; },
                        [&items, i, first](const std::string& text) {
                            if (i < (int) items.size()) {
                                items[i].*first = Ui::trim(text);
                                save();
                            }
                        },
                        firstHint, left, rowY + Page::FIELD_Y, firstW, blocked);
                textField(
                        row + "#b", [&items, i, second] { return i < (int) items.size() ? items[i].*second : ""; },
                        [&items, i, second](const std::string& text) {
                            if (i < (int) items.size()) {
                                items[i].*second = Ui::trim(text);
                                save();
                            }
                        },
                        secondHint, secondX, rowY + Page::FIELD_Y, secondW, blocked);
                if (Page::iconButton(row + "#delete", 0xf2ed, std::string(I18n::tr("common.delete")), deleteX,
                                     rowY + 6.0f, blocked)) {
                    removed = i;
                }
            }
            if (removed >= 0) {
                stopEditing(prefix);
                items.erase(items.begin() + removed);
                save();
            }
            float addY = y + (count - 1) * Page::ROW_H;
            if (Page::navRow(prefix + "add", addLabel, "", addY, blocked, Page::rowCorners(count - 1, count + extra),
                             0xf067)) {
                stopEditing(prefix);
                items.push_back(Item{});
                save();
            }
            return count * Page::ROW_H;
        }

        int homeRows(const Project& p) {
            return 2 + (p.homepage == "url" || p.homepage == "file" ? 1 : 0);
        }

        int joinRows(const Project& p) {
            return p.servers.empty() ? 0 : 1;
        }

        int loginRows(const Project& p) {
            return 3 + (p.yggdrasil ? 1 : 0);
        }

        int lockRows(const Project& p) {
            return (p.theme.empty() ? 0 : 1) + (p.homepage.empty() ? 0 : 1) + (p.hidden.empty() ? 0 : 1) +
                    (p.copySettings ? 1 : 0);
        }

        float contentHeight(int tab, const Project& p) {
            int rows = 0;
            int captions = 2;
            int gaps = 1;
            switch (tab) {
                case TAB_HOME: rows = homeRows(p) + (int) p.links.size() + 1; break;
                case TAB_SERVERS:
                    rows = (int) p.servers.size() + 1 + joinRows(p);
                    captions = 0;
                    gaps = 0;
                    break;
                case TAB_LIMITS: {
                    int locks = lockRows(p);
                    rows = loginRows(p) + 1 + locks;
                    captions += locks > 0 ? 1 : 0;
                    gaps += locks > 0 ? 1 : 0;
                    break;
                }
                default:
                    rows = 9;
                    captions = 3;
                    gaps = 2;
                    break;
            }
            return (float) captions * Page::CAPTION_H + (float) rows * Page::ROW_H + (float) gaps * Page::GAP + 6.0f;
        }

        void basicTab(float y, bool blocked) {
            Page::caption(std::string(I18n::tr("ui.settings.builder.section_branding")), y);
            y += Page::CAPTION_H;
            Page::card(y, 4);
            textRow("windowTitle", I18n::tr("ui.settings.builder.window_title").data(), &Project::windowTitle,
                    "B Launcher", WIDE, y, blocked);
            textRow("brandTitle", I18n::tr("ui.settings.builder.brand_title").data(), &Project::brandTitle,
                    "B Launcher", WIDE, y + Page::ROW_H, blocked);
            fileRow("logo", "Logo", &Project::logoFile, Platform::pickLogo, y + 2 * Page::ROW_H, blocked);
            fileRow("icon", I18n::tr("ui.settings.builder.app_icon").data(), &Project::iconFile, Platform::pickIcon,
                    y + 3 * Page::ROW_H, blocked);
            y += 4 * Page::ROW_H + Page::GAP;

            Page::caption(std::string(I18n::tr("ui.settings.builder.section_defaults")), y);
            y += Page::CAPTION_H;
            Page::card(y, 2);
            selectRow("theme", I18n::tr("ui.settings.builder.theme").data(), themeChoice(), y, blocked);
            flagRow("copySettings", I18n::tr("ui.settings.builder.copy_settings").data(), &Project::copySettings,
                    y + Page::ROW_H, blocked);
            y += 2 * Page::ROW_H + Page::GAP;

            Page::caption(std::string(I18n::tr("common.version")), y);
            y += Page::CAPTION_H;
            Page::card(y, 3);
            textRow("by", I18n::tr("ui.settings.builder.author").data(), &Project::by,
                    std::string(I18n::tr("common.none")), 200.0f, y, blocked);
            textRow("version", I18n::tr("ui.settings.builder.version").data(), &Project::version, "1.0.0", 140.0f,
                    y + Page::ROW_H, blocked);
            flagRow("updates", I18n::tr("ui.settings.builder.check_updates").data(), &Project::updates,
                    y + 2 * Page::ROW_H, blocked);
        }

        void homeTab(float y, bool blocked) {
            Project& p = project();
            int rows = homeRows(p);
            Page::caption(std::string(I18n::tr("system.features.section_home")), y);
            y += Page::CAPTION_H;
            Page::card(y, rows);
            float rowY = y;
            selectRow("homepage", I18n::tr("ui.settings.builder.homepage_content").data(), homepageChoice(), rowY,
                      blocked);
            rowY += Page::ROW_H;
            if (p.homepage == "url") {
                textRow("homepageUrl", I18n::tr("ui.settings.builder.homepage_url").data(), &Project::homepageUrl,
                        "https://", WIDE, rowY, blocked);
                rowY += Page::ROW_H;
            } else if (p.homepage == "file") {
                fileRow("homepageFile", I18n::tr("ui.settings.builder.homepage_file").data(), &Project::homepageFile,
                        pickXaml, rowY, blocked);
                rowY += Page::ROW_H;
            }
            textRow("announcement", I18n::tr("ui.settings.builder.announcement_url").data(), &Project::announcement,
                    std::string(I18n::tr("ui.settings.builder.default_announcement")), WIDE, rowY, blocked);
            y += rows * Page::ROW_H + Page::GAP;

            Page::caption(std::string(I18n::tr("ui.downloads.project.links")), y);
            y += Page::CAPTION_H;
            listRows("link", p.links, &LauncherBuilder::Link::label, &LauncherBuilder::Link::url,
                     I18n::tr("common.name").data(), "https://",
                     I18n::tr("ui.settings.builder.add_link").data(), 0, y, blocked);
        }

        void serversTab(float y, bool blocked) {
            Project& p = project();
            int join = joinRows(p);
            y += listRows("server", p.servers, &LauncherBuilder::Server::name, &LauncherBuilder::Server::address,
                          I18n::tr("common.name").data(),
                          I18n::tr("ui.instances.page.server_address_hint").data(),
                          I18n::tr("ui.settings.builder.add_server").data(), join, y, blocked);
            if (join > 0) {
                selectRow("autoJoin", I18n::tr("ui.settings.builder.auto_join").data(), joinChoice(), y, blocked);
            }
        }

        void limitsTab(float y, bool blocked) {
            Project& p = project();
            int logins = loginRows(p);
            Page::caption(std::string(I18n::tr("ui.settings.builder.section_login")), y);
            y += Page::CAPTION_H;
            Page::card(y, logins);
            flagRow("microsoft", I18n::tr("ui.accounts.add.microsoft").data(), &Project::microsoft, y,
                    blocked);
            flagRow("yggdrasil", I18n::tr("ui.settings.builder.login_yggdrasil").data(), &Project::yggdrasil,
                    y + Page::ROW_H, blocked);
            float loginY = y + 2 * Page::ROW_H;
            if (p.yggdrasil) {
                textRow("yggdrasilServer", I18n::tr("ui.instances.page.auth_server").data(),
                        &Project::yggdrasilServer, std::string(I18n::tr("ui.settings.builder.unrestricted")), WIDE,
                        loginY, blocked);
                loginY += Page::ROW_H;
            }
            flagRow("offline", I18n::tr("ui.accounts.add.offline").data(), &Project::offline, loginY,
                    blocked);
            y += logins * Page::ROW_H + Page::GAP;

            Page::caption(std::string(I18n::tr("ui.settings.builder.section_features")), y);
            y += Page::CAPTION_H;
            Page::card(y, 1);
            selectRow("hidden", I18n::tr("ui.settings.builder.hidden_features").data(),
                      std::make_shared<FeatureChoice>(), y, blocked);
            y += Page::ROW_H + Page::GAP;

            int locks = lockRows(p);
            if (locks == 0) {
                return;
            }
            Page::caption(std::string(I18n::tr("ui.settings.builder.section_locks")), y);
            y += Page::CAPTION_H;
            Page::card(y, locks);
            if (!p.theme.empty()) {
                flagRow("themeLock", I18n::tr("ui.settings.builder.theme").data(), &Project::themeLock, y, blocked);
                y += Page::ROW_H;
            }
            if (!p.homepage.empty()) {
                flagRow("homepageLock", I18n::tr("system.features.section_home").data(), &Project::homepageLock,
                        y, blocked);
                y += Page::ROW_H;
            }
            if (!p.hidden.empty()) {
                flagRow("featuresLock", I18n::tr("ui.settings.builder.hidden_features").data(), &Project::featuresLock,
                        y, blocked);
                y += Page::ROW_H;
            }
            if (p.copySettings) {
                flagRow("settingsLock", I18n::tr("ui.settings.builder.launcher_settings").data(),
                        &Project::settingsLock, y, blocked);
            }
        }

        void generateBar(bool covered) {
            float y = MainWindow::height() - 28.0f - Page::FIELD_H;
            bool running = LauncherBuilder::running();
            std::string label(I18n::tr(running ? I18n::key("common.cancel") : I18n::key("ui.settings.builder.build")));
            float w = std::max(88.0f, Page::buttonWidth(label, running ? 0 : 0xf019));
            float x = Page::controlRight() - w;
            if (running) {
                std::string now = LauncherBuilder::status();
                float nowW = UiFont::width(now, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                UiRender::textY(now, x - 14.0f - nowW, y, Page::FIELD_H, UiTheme::textSecondary(), UiFont::MEDIUM,
                                UiWidgets::TEXT_CONTROL);
                Page::spinner(x - 14.0f - nowW - 14.0f, y + Page::FIELD_H * 0.5f, 6.0f, UiTheme::accent());
            }
            if (Page::button("builder#go", label, x, y, w, !running, covered, running ? 0 : 0xf019)) {
                if (running) {
                    LauncherBuilder::cancel();
                } else {
                    LauncherBuilder::start(themeFiles());
                }
            }
        }
    }

    LauncherBuilder::ThemeFiles themeFiles() {
        LauncherBuilder::ThemeFiles out;
        std::set<std::string> seen;
        std::string id = project().theme;
        for (int depth = 0; depth < 8 && !id.empty() && seen.insert(id).second; depth++) {
            std::vector<std::pair<std::string, std::string>> files = ThemeStore::files(id);
            if (files.empty()) {
                break;
            }
            std::string next;
            for (auto& [path, data] : files) {
                if (path == "theme.json") {
                    nlohmann::json doc = nlohmann::json::parse(data, nullptr, false, true);
                    if (doc.is_object() && doc.contains("extends") && doc["extends"].is_string()) {
                        next = doc["extends"].get<std::string>();
                    }
                }
                out.emplace_back("themes/" + id + "/" + path, std::move(data));
            }
            id = next;
        }
        return out;
    }

    bool draw(bool covered, bool embedded) {
        bool back = Page::back("builder#back", std::string(I18n::tr("common.back")), Page::columnLeft() - 4.0f,
                               Page::top() - 2.0f, covered);
        Page::title(std::string(I18n::tr("ui.settings.builder.title")), Page::columnLeft() + 30.0f, Page::top());

        float tabsY = Page::top() + 40.0f;
        std::vector<DownloadsParts::Segment> items = {
                {TAB_BASIC, std::string(I18n::tr("ui.settings.server.tab_basic"))},
                {TAB_HOME, std::string(I18n::tr("ui.shell.nav.home"))},
                {TAB_SERVERS, std::string(I18n::tr("ui.settings.builder.tab_servers"))},
                {TAB_LIMITS, std::string(I18n::tr("ui.settings.builder.tab_limits"))},
        };
        int next = DownloadsParts::segments("builder", tabs.page, items, Page::columnLeft(), tabsY, covered,
                                            Page::columnWidth());
        if (next != tabs.page) {
            if (NewUi::textEditing.rfind("builder#", 0) == 0) {
                NewUi::commitTextEdit();
            }
            tabs.go(next);
        }

        float bottom = embedded ? MainWindow::height() - 14.0f : MainWindow::height() - 42.0f - Page::FIELD_H;
        tabs.begin();
        Page::Scroll body("builder#body#" + std::to_string(tabs.page), tabsY + DownloadsParts::SEGMENT_H + 14.0f,
                          bottom, contentHeight(tabs.page, project()));
        bool outside = body.begin();
        bool blocked = outside || covered || LauncherBuilder::running();
        float y = body.top - body.offset;
        switch (tabs.page) {
            case TAB_HOME: homeTab(y, blocked); break;
            case TAB_SERVERS: serversTab(y, blocked); break;
            case TAB_LIMITS: limitsTab(y, blocked); break;
            default: basicTab(y, blocked); break;
        }
        body.end();
        tabs.end();

        if (!embedded) {
            generateBar(covered);
        }
        return back;
    }
}
