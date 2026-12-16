#include "ui/imgui/screens/settings/SettingsScreenInternal.h"
#include "ui/imgui/screens/downloads/DownloadsScreen.h"
#include "ui/imgui/screens/downloads/JavaPage.h"
#include "ui/imgui/screens/settings/GameOptionRows.h"
#include "ui/imgui/screens/settings/KeyBindEditor.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/Textures.h"
#include "app/instances/Covers.h"
#include "app/instances/Instances.h"
#include "app/launch/AskAi.h"
#include "app/launch/Crashes.h"
#include "app/launch/GameOptions.h"
#include "app/launch/JavaDownloads.h"
#include "app/launch/JavaVendors.h"
#include "app/launch/LaunchDefaults.h"
#include "app/launch/Patches.h"
#include "app/system/Catalog.h"
#include "app/system/DiskScan.h"
#include "app/system/Platform.h"

#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>

#include "ui/imgui/menu/MenuItems.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/value/Bind.h"
#include "ui/imgui/widget/SelectWidget.h"
#include "ui/imgui/widget/TextFieldWidget.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace SettingsScreen::detail {

    namespace blb = b_launcher_base;

    namespace {
        using Page::FIELD_H;

        void instanceRows(float y, bool blocked) {
            Page::label(std::string(I18n::tr("ui.settings.game.folders.isolation")), y);
            static auto isolation = ModeBinding::mappedTranslated<blb::instance::isolation_mode>(
                    "settings#isolation", Instances::isolation, Instances::setIsolation,
                    optionPairs<blb::instance::isolation_mode>(Instances::ISOLATION_OPTIONS));
            select("settings#isolation", isolation, y, blocked);
            y += Page::ROW_H;

            Page::label(std::string(I18n::tr("ui.settings.game.folders.inherit_vanilla")), y);
            toggle("settings#inheritVanilla", Instances::inheritVanilla, Instances::setInheritVanilla, y, blocked);
            y += Page::ROW_H;

            Page::label(std::string(I18n::tr("ui.settings.game.folders.instance_list")), y);
            size_t total = Instances::list().size();
            std::string count = Instances::loading()
                    ? std::string(I18n::tr("common.loading"))
                    : I18n::trf(total == 1 ? I18n::key("ui.downloads.instance.count_one")
                                           : I18n::key("ui.downloads.instance.count_other"),
                                total);
            float countW = UiFont::width(count, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            float refreshX = Page::controlRight() - 27.0f;
            UiRender::textY(count, refreshX - 8.0f - countW, y, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
            if (Page::iconButton("settings#refresh", 0xf2f1, std::string(I18n::tr("ui.settings.game.folders.refresh")),
                                 refreshX, y + 6.0f, blocked)) {
                Instances::refresh();
            }
        }

        void launchRows(float y, bool blocked) {
            Page::label(std::string(I18n::tr("ui.settings.game.launch.default_language")), y);
            static auto language = ModeBinding::mappedTranslated<LaunchDefaults::Language>(
                    "settings#language", LaunchDefaults::language, LaunchDefaults::setLanguage,
                    optionPairs<LaunchDefaults::Language>(LaunchDefaults::LANGUAGE_OPTIONS));
            select("settings#language", language, y, blocked);
            y += Page::ROW_H;

            Page::label(std::string(I18n::tr("ui.settings.game.launch.gc")), y);
            static auto gc = ModeBinding::mappedTranslated<blb::launch::gc_mode>(
                    "settings#gc", LaunchDefaults::gc, LaunchDefaults::setGc,
                    optionPairs<blb::launch::gc_mode>(LaunchDefaults::GC_OPTIONS));
            select("settings#gc", gc, y, blocked);
            y += Page::ROW_H;

            textRow(
                    "settings#jvmArgs", I18n::tr("ui.instances.page.jvm_args").data(),
                    [] { return LaunchDefaults::jvmArgs(); },
                    [](const std::string& value) { LaunchDefaults::setJvmArgs(value); }, y, blocked);
            y += Page::ROW_H;

            textRow(
                    "settings#gameArgs", I18n::tr("ui.instances.page.game_args").data(),
                    [] { return LaunchDefaults::gameArgs(); },
                    [](const std::string& value) { LaunchDefaults::setGameArgs(value); }, y, blocked);
            y += Page::ROW_H;

            Page::label(std::string(I18n::tr("ui.instances.page.show_game_log")), y);
            toggle(
                    "settings#showLogs", [] { return LaunchDefaults::showLogs(); },
                    [](bool on) { LaunchDefaults::setShowLogs(on); }, y, blocked);
            y += Page::ROW_H;

            Page::label(std::string(I18n::tr("ui.settings.game.launch.discord_rpc")), y);
            toggle("settings#discordRpc", LaunchDefaults::discordRpc, LaunchDefaults::setDiscordRpc, y, blocked);
            y += Page::ROW_H;

            Page::label(std::string(I18n::tr("ui.settings.game.launch.ask_ai")), y);
            static auto ai = [] {
                std::string askKey(I18n::trKey("ui.settings.game.launch.ask_every_time"));
                std::vector<std::pair<std::string, std::string>> options = {{std::string(), askKey}};
                for (const AskAi::Service& service : AskAi::services()) {
                    options.emplace_back(service.key, service.name);
                }
                auto binding = ModeBinding::mappedTranslated<std::string>(
                        "settings#askAi", AskAi::chosen, AskAi::setChosen, std::move(options));
                binding->icon(askKey, 0xf544);
                return binding;
            }();
            int side = (int) std::lround(16.0f * UiRender::stableScale() * UiRender::pixelScale());
            for (const AskAi::Service& service : AskAi::services()) {
                if (uint32_t texture = Textures::of(Covers::logo(service.icon, side, !UiTheme::isLight()))) {
                    ai->image(service.name, texture);
                }
            }
            select("settings#askAi", ai, y, blocked);
            y += Page::ROW_H;

            Page::label(std::string(I18n::tr("ui.settings.game.launch.crash_upload")), y);
            toggle(
                    "settings#crashUpload", [] { return Crashes::autoUpload(); },
                    [](bool on) { Crashes::setAutoUpload(on); }, y, blocked);
            y += Page::ROW_H;

            textRow(
                    "settings#preLaunch", I18n::tr("ui.settings.game.launch.pre_launch").data(),
                    [] { return LaunchDefaults::preLaunch(); },
                    [](const std::string& value) { LaunchDefaults::setPreLaunch(value); }, y, blocked);
        }

        std::string optionsSource() {
            if (const Instances::Entry* entry = Instances::find(Instances::selected())) {
                return entry->source;
            }
            for (const Instances::Source& source : Instances::sources()) {
                if (source.exists) {
                    return source.key;
                }
            }
            return std::string();
        }

        constexpr float SCAN_BAR_H = 4.0f;
        constexpr double SCAN_SWEEP = 1.4;

#if defined(_WIN32)
        bool scanning(DiskScan::Kind kind) {
            const DiskScan::Status& scan = DiskScan::status();
            return scan.state == DiskScan::State::Running && scan.kind == kind;
        }

        void startScan(DiskScan::Kind kind, const std::string& barId) {
            UiState::remove(barId);
            DiskScan::start(kind);
        }
#endif

        void scanBar(const std::string& id, float x, float y, float w) {
            const DiskScan::Status& scan = DiskScan::status();
            UiRender::roundRect(x, y, w, SCAN_BAR_H, SCAN_BAR_H * 0.5f, UiTheme::outline());
            if (scan.waiting) {
                UiState::keepAnimating();
                float t = (float) (std::fmod(ImGui::GetTime(), SCAN_SWEEP) / SCAN_SWEEP);
                float segment = w * 0.3f;
                float head = x - segment + (w + segment) * t;
                float from = std::max(x, head);
                float to = std::min(x + w, head + segment);
                if (to - from > 0.5f) {
                    float width = std::max(SCAN_BAR_H, to - from);
                    UiRender::roundRect(std::min(from, x + w - width), y, width, SCAN_BAR_H, SCAN_BAR_H * 0.5f,
                                        UiTheme::accent());
                }
                return;
            }
            float shown = UiState::motion(id, scan.progress, 10.0f);
            if (shown > 0.001f) {
                UiRender::roundRect(x, y, std::max(SCAN_BAR_H, w * shown), SCAN_BAR_H, SCAN_BAR_H * 0.5f,
                                    UiTheme::accent());
            }
        }

        bool sourceAdded(const std::filesystem::path& folder) {
            for (const Instances::Source& source : Instances::sources()) {
                std::error_code error;
                if (source.root == folder || std::filesystem::equivalent(source.root, folder, error)) {
                    return true;
                }
            }
            return false;
        }

        constexpr float DRIVE_W = 120.0f;

#if defined(_WIN32)
        std::string sizeText(uint64_t bytes) {
            double gigabytes = (double) bytes / 1e9;
            char text[32];
            if (gigabytes >= 1000.0) {
                std::snprintf(text, sizeof(text), "%.1f TB", gigabytes / 1000.0);
            } else {
                std::snprintf(text, sizeof(text), "%.0f GB", gigabytes);
            }
            return text;
        }

        class DriveChoice final : public Choice {
        public:
            DriveChoice() : Choice("settings#drives") {}

            bool multi() override {
                return true;
            }

            std::vector<std::string> options() override {
                std::vector<std::string> out;
                for (const DiskScan::Drive& drive : DiskScan::drives()) {
                    out.push_back(nameOf(drive));
                }
                return out;
            }

            bool selected(const std::string& option) override {
                const DiskScan::Drive* drive = find(option);
                return drive != nullptr && DiskScan::driveSelected(drive->letter);
            }

            void choose(const std::string& option) override {
                if (const DiskScan::Drive* drive = find(option)) {
                    DiskScan::selectDrive(drive->letter, !DiskScan::driveSelected(drive->letter));
                }
            }

            std::string label() override {
                const std::vector<DiskScan::Drive>& all = DiskScan::drives();
                if (all.empty()) {
                    return std::string(I18n::tr(DiskScan::drivesReady()
                                                        ? I18n::key("ui.settings.game.scan.no_ntfs_drives")
                                                        : I18n::key("ui.settings.game.scan.reading_drives")));
                }
                std::vector<std::string> picked;
                for (const DiskScan::Drive& drive : all) {
                    if (DiskScan::driveSelected(drive.letter)) {
                        picked.push_back(std::string(1, (char) drive.letter) + ":");
                    }
                }
                if (picked.empty()) {
                    return std::string(I18n::tr("ui.settings.game.scan.no_drive_selected"));
                }
                return picked.size() == all.size() ? std::string(I18n::tr("ui.settings.game.scan.all_drives"))
                                                   : blb::join(picked, I18n::tr("common.list_separator"));
            }

            std::string optionIcon(const std::string& option) override {
                const DiskScan::Drive* drive = find(option);
                return drive != nullptr ? Ui::glyph(drive->removable ? 0xf287 : 0xf0a0) : std::string();
            }

            std::string optionDetail(const std::string& option) override {
                const DiskScan::Drive* drive = find(option);
                return drive != nullptr && drive->size > 0 ? sizeText(drive->size) : std::string();
            }

        private:
            static std::string nameOf(const DiskScan::Drive& drive) {
                std::string name = std::string(1, (char) drive.letter) + ":";
                return drive.label.empty() ? name : name + " " + drive.label;
            }

            static const DiskScan::Drive* find(const std::string& option) {
                for (const DiskScan::Drive& drive : DiskScan::drives()) {
                    if (nameOf(drive) == option) {
                        return &drive;
                    }
                }
                return nullptr;
            }
        };

        std::shared_ptr<DriveChoice> driveChoice() {
            static auto choice = std::make_shared<DriveChoice>();
            return choice;
        }

        float driveWidth(float maxW = 156.0f) {
            float labelW = UiFont::width(driveChoice()->label(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            return std::clamp(std::ceil(labelW + 30.0f), DRIVE_W, std::max(DRIVE_W, maxW));
        }

        void driveSelect(const std::string& id, float x, float y, float w, bool blocked) {
            SelectWidget widget(id, driveChoice());
            widget.bounds(x, y, w, FIELD_H).block(blocked || DiskScan::drives().empty());
            widget.paint();
        }

        void folderRows(float y, bool blocked) {
            const DiskScan::Status& scan = DiskScan::status();
            const std::string label(I18n::tr("ui.settings.game.folders.scan_minecraft"));
            Page::label(label, y);
            std::string action(I18n::tr("ui.settings.game.scan.full_scan"));
            float actionW = Page::buttonWidth(action, 0xf0a0);
            float actionX = Page::controlRight() - actionW;
            bool running = scan.state == DiskScan::State::Running;
            if (Page::button("settings#folders#scan", action, actionX, y + Page::FIELD_Y, actionW, false,
                             blocked || running || !DiskScan::anySelected(), 0xf0a0)) {
                startScan(DiskScan::Kind::Folders, "settings#folders#bar");
            }
            float labelEnd = mainX() + 16.0f + UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 16.0f;
            float right = actionX - 16.0f;
            if (!scanning(DiskScan::Kind::Folders)) {
                float driveW = driveWidth();
                float selectX = actionX - 8.0f - driveW;
                driveSelect("settings#folders#drives", selectX, y + Page::FIELD_Y, driveW, blocked || running);
                right = selectX - 12.0f;
            }
            if (scanning(DiskScan::Kind::Folders)) {
                float w = std::min(220.0f, right - labelEnd);
                if (w >= 60.0f) {
                    float top = y + (Page::ROW_H - 18.0f - 5.0f - SCAN_BAR_H) * 0.5f;
                    UiRender::textY(UiFont::fitEnd(scan.step, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, w), right - w, top,
                                    18.0f, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                    scanBar("settings#folders#bar", right - w, top + 23.0f, w);
                }
            } else {
                bool failed = scan.state == DiskScan::State::Failed && scan.kind == DiskScan::Kind::Folders;
                bool done = scan.state == DiskScan::State::Done && scan.kind == DiskScan::Kind::Folders;
                std::string note = failed ? scan.error
                        : done            ? I18n::trf("common.found_count", scan.folders.size())
                                          : std::string(I18n::tr("ui.settings.game.scan.admin_required"));
                note = UiFont::fitEnd(note, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, std::max(0.0f, right - labelEnd));
                float noteW = UiFont::width(note, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                UiRender::textY(note, right - noteW, y, Page::ROW_H, failed ? UiTheme::danger() : UiTheme::textMuted(),
                                UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            }
        }
#endif

        void foundRows(float y, bool blocked) {
            const DiskScan::Status& scan = DiskScan::status();
            for (size_t i = 0; i < scan.folders.size(); i++) {
                float rowY = y + (float) i * Page::ROW_H;
                const std::filesystem::path& folder = scan.folders[i];
                float textX = mainX() + 16.0f;
                UiWidgets::icon(Ui::glyph(0xf07b), textX + 6.0f, rowY + Page::ROW_H * 0.5f, UiTheme::textMuted(),
                                12.0f);
                float end = Page::controlRight();
                if (sourceAdded(folder)) {
                    std::string added(I18n::tr("ui.settings.game.folders.added"));
                    float addedW = UiFont::width(added, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                    UiRender::textY(added, end - addedW, rowY, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                    UiWidgets::TEXT_CONTROL);
                    UiWidgets::check(end - addedW - 12.0f, rowY + Page::ROW_H * 0.5f, UiTheme::accent(), 9.0f);
                    end -= addedW + 22.0f;
                } else {
                    std::string add(I18n::tr("common.add"));
                    float addW = Page::buttonWidth(add, 0xf067);
                    if (Page::button("settings#folders#add#" + std::to_string(i), add, end - addW, rowY + Page::FIELD_Y,
                                     addW, false, blocked, 0xf067)) {
                        std::string problem = Instances::addFolder(folder);
                        if (!problem.empty()) {
                            Instances::notify(problem, true);
                        }
                    }
                    end -= addW;
                }
                float pathX = textX + 22.0f;
                std::string where = UiFont::fitStart(Platform::display(folder), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL,
                                                     std::max(0.0f, end - 12.0f - pathX));
                UiRender::textY(where, pathX, rowY, Page::ROW_H, UiTheme::textPrimary(), UiFont::MEDIUM,
                                UiWidgets::TEXT_CONTROL);
            }
        }

        void noFolder() {
            emptyState(0xf07b, std::string(I18n::tr("ui.settings.game.folders.empty")));
        }

        float javaMenuWidth() {
            float width = 170.0f;
            auto consider = [&](const std::string& text) {
                width = std::max(width, std::ceil(UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 56.0f));
            };
            consider(std::string(I18n::tr("common.open_containing_folder")));
            std::string removeLabel(I18n::tr("common.remove_from_list"));
            consider(removeLabel);
            consider(I18n::trf("menu.confirm_action", removeLabel));
            return width;
        }

        void javaMenu(const blb::java::java_installation& java, float x, float y) {
            std::filesystem::path executable = java.executable;
            std::filesystem::path home = java.home;
            NewUi::openMenu(
                    "settings#java#menu",
                    [executable, home] {
                        MenuItems items;
                        items.push_back(ActionMenuItem::make(std::string(I18n::tr("common.open_containing_folder")),
                                                             0xf07c, [home] { Platform::open(home); }));
                        items.push_back(
                                ActionMenuItem::make(std::string(I18n::tr("common.remove_from_list")),
                                                     0xf2ed, [executable] { Catalog::removeJava(executable); })
                                        ->dangerous()
                                        ->confirmFirst());
                        return items;
                    },
                    x, y, javaMenuWidth());
        }

        std::string patchId(const char* key) {
            return std::string("settings#patch#") + key;
        }

        void patchToggle(I18n::key_id label, const char* key, float y, bool blocked) {
            Page::label(std::string(I18n::tr(label)), y);
            std::string id = patchId(key);
            toggle(id, [key] { return Patches::flag(key); }, [key](bool on) { Patches::setFlag(key, on); }, y, blocked);
        }

        std::shared_ptr<ModeBinding> patchChoice(std::string key,
                                                 std::vector<std::pair<std::string, std::string>> options) {
            std::string fallback = options.empty() ? std::string() : options.front().second;
            return ModeBinding::mappedTranslated<std::string>(
                    patchId(key.c_str()), [key] { return Patches::value(key); },
                    [key](const std::string& value) { Patches::setValue(key, value); }, std::move(options),
                    std::move(fallback));
        }

        void patchSelect(I18n::key_id label, const std::shared_ptr<ModeBinding>& choice, float y, bool blocked) {
            Page::label(std::string(I18n::tr(label)), y);
            select(choice->owner, choice, y, blocked);
        }

        float patchText(I18n::key_id label, const char* key, std::string_view hintKey, float y, bool blocked, int limit,
                        float extraLeft = 0.0f) {
            std::string labelText(I18n::tr(label));
            Page::label(labelText, y);
            std::string id = patchId(key);
            auto binding = std::make_shared<TextBinding>(
                    id, [key] { return Patches::value(key); },
                    [key](const std::string& text) { Patches::setValue(key, Ui::trim(text)); }, std::string());
            if (!hintKey.empty()) {
                binding->hintKey(std::string(hintKey));
            }
            binding->limit = limit;
            float labelEnd = mainX() + 16.0f + UiFont::width(labelText, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) +
                    16.0f + extraLeft;
            float fieldW = std::min(WIDE_FIELD, std::max(140.0f, Page::controlRight() - labelEnd));
            float x = Page::controlRight() - fieldW;
            TextFieldWidget field(binding);
            field.box(x, y + Page::FIELD_Y, fieldW, FIELD_H)
                    .bounds(x, y + Page::FIELD_Y, fieldW, FIELD_H)
                    .block(blocked);
            field.paint();
            return x;
        }

        void pathRow(I18n::key_id label, const char* key, std::string_view hintKey, bool png, float y, bool blocked) {
            float x = patchText(label, key, hintKey, y, blocked, 1024, 36.0f);
            if (!Page::iconButton(patchId(key) + "#pick", 0xf07c,
                                  std::string(I18n::tr("launch.patch.pick_image_title")), x - 36.0f, y + 6.0f,
                                  blocked)) {
                return;
            }
            if (auto picked = Patches::pickImage(Patches::value(key), png, Platform::userDirectory())) {
                Patches::setValue(key, blb::path_to_utf8(*picked));
            }
        }

        int skinCount() {
            if (!Patches::flag("skin.authlib")) {
                return 2;
            }
            std::string source = Patches::value("skin.source");
            return source == "custom" ? 7 : source == "littleskin" ? 5 : 6;
        }

        void enableRows(float y, bool blocked) {
            Page::label(std::string(I18n::tr("ui.settings.game.patch.apply_default")), y);
            toggle(
                    "settings#patch#all", [] { return Patches::all(); }, [](bool on) { Patches::setAll(on); }, y,
                    blocked);
        }

        void skinRows(float y, bool blocked) {
            patchToggle(I18n::key("ui.settings.game.patch.legacy_skin"), "skin.legacy", y, blocked);
            y += Page::ROW_H;
            patchToggle(I18n::key("ui.settings.game.patch.custom_skin"), "skin.authlib", y, blocked);
            y += Page::ROW_H;
            if (!Patches::flag("skin.authlib")) {
                return;
            }
            static auto skinMode = patchChoice("skin.mode", optionPairs<std::string>(Patches::SKIN_MODES));
            patchSelect(I18n::key("ui.settings.game.patch.skin_priority"), skinMode, y, blocked);
            y += Page::ROW_H;
            static auto skinSource = patchChoice("skin.source", optionPairs<std::string>(Patches::SKIN_SOURCES));
            patchSelect(I18n::key("ui.settings.game.patch.skin_source"), skinSource, y, blocked);
            y += Page::ROW_H;
            std::string source = Patches::value("skin.source");
            if (source == "custom") {
                pathRow(I18n::key("ui.settings.game.patch.skin_image"), "skin.template.skin",
                        I18n::trKey("ui.settings.game.patch.unused"), true, y, blocked);
                y += Page::ROW_H;
                pathRow(I18n::key("ui.settings.game.patch.cape_image"), "skin.template.cape",
                        I18n::trKey("ui.settings.game.patch.unused"), true, y, blocked);
                y += Page::ROW_H;
            } else if (source != "littleskin") {
                patchText(I18n::key("ui.settings.game.patch.mojang_player"), "skin.player",
                          I18n::trKey("ui.settings.game.patch.mojang_player_hint"), y, blocked, 16);
                y += Page::ROW_H;
            }
            patchToggle(I18n::key("ui.settings.game.patch.signed_textures"), "skin.trusted", y, blocked);
        }

        void fixRows(float y, bool blocked) {
            patchToggle(I18n::key("ui.settings.game.patch.log4shell"), "log4j.enabled", y, blocked);
            y += Page::ROW_H;
            patchToggle(I18n::key("ui.settings.game.patch.chinese_input"), "input.enabled", y, blocked);
            y += Page::ROW_H;
            patchToggle(I18n::key("ui.settings.game.patch.java25_lwjgl"), "lwjgl.unsafe", y, blocked);
        }

        void windowRows(float y, bool blocked) {
            patchText(I18n::key("ui.settings.builder.window_title"), "window.title",
                      I18n::trKey("ui.settings.game.patch.unchanged"), y, blocked, 1024);
            y += Page::ROW_H;
            pathRow(I18n::key("ui.settings.game.patch.window_icon"), "window.icon",
                    I18n::trKey("ui.settings.game.patch.unchanged"), false, y, blocked);
        }

        void lanRows(float y, bool blocked) {
            patchToggle(I18n::key("ui.settings.game.patch.lan_offline"), "lan.offlineJoin", y, blocked);
        }

        void debugRows(float y, bool blocked) {
            patchToggle(I18n::key("ui.settings.game.patch.debug_log"), "debug", y, blocked);
        }

        float patchCard(I18n::key_id title, int rows, float y, const std::function<void(float)>& paint) {
            if (Page::shown(y, Page::CAPTION_H + rows * Page::ROW_H)) {
                Page::caption(std::string(I18n::tr(title)), y);
                Page::card(y + Page::CAPTION_H, rows);
                paint(y + Page::CAPTION_H);
            }
            return y + Page::CAPTION_H + rows * Page::ROW_H + Page::GAP;
        }
    }

    void drawLaunch(bool covered) {
        cardPage("settings#launch", 9, covered, launchRows);
    }

    void drawOptions(bool covered) {
        std::string source = optionsSource();
        std::filesystem::path shared = GameOptions::sharedFile(source);
        if (shared.empty()) {
            noFolder();
            return;
        }
        const Instances::Source* found = Instances::source(source);
        std::string title = found != nullptr ? found->label : std::string(I18n::tr("launch.keys.copy.default_dir"));
        float contentH = Page::CAPTION_H + GameOptionRows::COUNT * Page::ROW_H;
        Page::Scroll body("settings#optionsPage", Page::top(), MainWindow::height() - 14.0f, contentH);
        bool outside = body.begin();
        bool blocked = outside || covered;
        float y = body.top - body.offset;
        GameOptionRows::caption(title, shared, std::string(I18n::tr("ui.settings.game.options.isolated_note")), y);
        Page::card(y + Page::CAPTION_H, GameOptionRows::COUNT);
        GameOptionRows::draw("settings#options", shared, y + Page::CAPTION_H, blocked);
        body.end();
    }

    void drawKeys(bool covered) {
        std::string source = optionsSource();
        std::filesystem::path shared = GameOptions::sharedFile(source);
        if (shared.empty()) {
            noFolder();
            return;
        }
        const Instances::Source* found = Instances::source(source);
        std::string folder = found != nullptr ? found->label : std::string(I18n::tr("launch.keys.copy.default_dir"));
        std::string note = I18n::trf("ui.settings.game.keys.shared_note", folder);
        KeyBindEditor::draw("settings#keys", shared, false, note, Page::top(), covered);
    }

    void drawPatch(bool covered) {
        int skins = skinCount();
        float contentH = 6 * Page::CAPTION_H + (1 + skins + 3 + 2 + 1 + 1) * Page::ROW_H + 5 * Page::GAP;
        Page::Scroll body("settings#patch", Page::top(), MainWindow::height() - 14.0f, contentH);
        bool outside = body.begin();
        bool blocked = outside || covered;
        float y = body.top - body.offset;
        y = patchCard(I18n::key("ui.settings.game.patch.section.enable"), 1, y,
                      [blocked](float top) { enableRows(top, blocked); });
        y = patchCard(I18n::key("ui.settings.game.patch.section.skin"), skins, y,
                      [blocked](float top) { skinRows(top, blocked); });
        y = patchCard(I18n::key("ui.settings.game.patch.section.fixes"), 3, y,
                      [blocked](float top) { fixRows(top, blocked); });
        y = patchCard(I18n::key("system.features.section_window"), 2, y,
                      [blocked](float top) { windowRows(top, blocked); });
        y = patchCard(I18n::key("system.features.multiplayer"), 1, y,
                      [blocked](float top) { lanRows(top, blocked); });
        patchCard(I18n::key("launch.keys.group.debug"), 1, y, [blocked](float top) { debugRows(top, blocked); });
        body.end();
    }

    void drawFolders(bool covered) {
#if defined(_WIN32)
        const int instanceCount = 4;
#else
        const int instanceCount = 3;
#endif
        const int foundCount = (int) DiskScan::status().folders.size();
        float contentH = Page::CAPTION_H + instanceCount * Page::ROW_H;
        if (foundCount > 0) {
            contentH += Page::GAP + Page::CAPTION_H + foundCount * Page::ROW_H;
        }
        Page::Scroll body("settings#folders", Page::top(), MainWindow::height() - 14.0f, contentH);
        bool outside = body.begin();
        bool blocked = outside || covered;
        float y = body.top - body.offset;

        if (Page::shown(y, Page::CAPTION_H + instanceCount * Page::ROW_H)) {
            Page::caption(std::string(I18n::tr("ui.shell.compact.instances")), y);
            Page::card(y + Page::CAPTION_H, instanceCount);
            instanceRows(y + Page::CAPTION_H, blocked);
#if defined(_WIN32)
            folderRows(y + Page::CAPTION_H + 3 * Page::ROW_H, blocked);
#endif
        }
        y += Page::CAPTION_H + instanceCount * Page::ROW_H + Page::GAP;

        if (foundCount > 0 && Page::shown(y, Page::CAPTION_H + foundCount * Page::ROW_H)) {
            Page::caption(std::string(I18n::tr("ui.settings.game.folders.section.found")), y);
            Page::card(y + Page::CAPTION_H, foundCount);
            foundRows(y + Page::CAPTION_H, blocked);
        }
        body.end();
    }

    void drawJava(bool covered) {
        const Catalog::JavaList& javas = Catalog::java();
        bool loading = javas.status == Catalog::Status::Loading;
        std::string count = loading && javas.list.empty()
                ? std::string(I18n::tr("common.searching"))
                : I18n::trf("ui.settings.game.java.count", javas.list.size());
        UiRender::textY(count, mainX() + 2.0f, Page::top(), NAV_ITEM_H, UiTheme::textMuted(), UiFont::MEDIUM,
                        UiWidgets::TEXT_CONTROL);
        float refreshX = Page::right() - 28.0f;
        if (Page::iconButton("settings#java#refresh", 0xf2f1, std::string(I18n::tr("ui.settings.game.java.rescan")),
                             refreshX, Page::top() + 1.0f, covered || loading)) {
            Catalog::refreshJava();
        }
        std::string add(I18n::tr("common.add"));
        float addW = Page::buttonWidth(add, 0xf067);
        std::string download(I18n::tr("common.download"));
        bool canDownload = JavaDownloads::available();
        float downloadW = canDownload ? Page::buttonWidth(download, 0xf019) : 0.0f;
        float countEnd = mainX() + 2.0f + UiFont::width(count, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 12.0f;
#if defined(_WIN32)
        float searchX = refreshX - 32.0f;
        bool diskRunning = DiskScan::status().state == DiskScan::State::Running;
        if (diskRunning) {
            Page::spinner(searchX + 14.0f, Page::top() + 15.0f, 6.0f, UiTheme::accent());
        } else if (Page::iconButton("settings#java#disks", 0xf0a0,
                                    std::string(I18n::tr("ui.settings.game.scan.full_scan")), searchX,
                                    Page::top() + 1.0f, covered || !DiskScan::anySelected())) {
            startScan(DiskScan::Kind::Java, "settings#java#disks#bar");
        }
        float maxDriveW = searchX - 4.0f - countEnd - addW - 8.0f - (canDownload ? downloadW + 8.0f : 0.0f);
        float driveW = driveWidth(std::min(156.0f, maxDriveW));
        float drivesX = searchX - 4.0f - driveW;
        bool javaScanning = scanning(DiskScan::Kind::Java);
        if (!javaScanning) {
            driveSelect("settings#java#drives", drivesX, Page::top() + 4.0f, driveW, covered || diskRunning);
        }
#else
        float driveW = DRIVE_W;
        float drivesX = refreshX;
        bool javaScanning = false;
#endif
        float addX = drivesX - 8.0f - addW;
        if (Page::button("settings#java#add", add, addX, Page::top() + 4.0f, addW, false, covered, 0xf067)) {
            if (std::optional<std::filesystem::path> picked = Platform::pickJava(std::filesystem::path())) {
                Catalog::addJava(*picked);
            }
        }
        float downloadX = canDownload ? addX - 8.0f - downloadW : addX;
        if (canDownload &&
            Page::button("settings#java#download", download, downloadX, Page::top() + 4.0f, downloadW, true, covered,
                         0xf019)) {
            DownloadsScreen::openJava();
        }
        if (javaScanning) {
            float barX = drivesX + 8.0f;
            scanBar("settings#java#disks#bar", barX, Page::top() + (NAV_ITEM_H - SCAN_BAR_H) * 0.5f, driveW - 16.0f);
            const std::string& step = DiskScan::status().step;
            float stepW = UiFont::width(step, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            float stepX = downloadX - 12.0f - stepW;
            if (stepX >= countEnd) {
                UiRender::textY(step, stepX, Page::top(), NAV_ITEM_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                UiWidgets::TEXT_SMALL);
            }
        }

        float top = Page::top() + 40.0f;
        float bottom = MainWindow::height() - 14.0f;
        if (javas.list.empty()) {
#if defined(_WIN32)
            const char* binary = "java.exe";
#else
            const char* binary = "java";
#endif
            float lead = loading ? 24.0f : 0.0f;
            std::string raw = loading ? std::string(I18n::tr("ui.settings.game.java.empty_searching"))
                                      : I18n::trf("ui.settings.game.java.empty", binary);
            std::string text =
                    UiFont::fitEnd(raw, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, std::max(0.0f, mainW() - 32.0f - lead));
            float w = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            float x = mainX() + (mainW() - w - lead) * 0.5f;
            if (loading) {
                Page::spinner(x + 8.0f, top + 82.0f, 8.0f, UiTheme::accent());
            }
            UiRender::textY(text, x + lead, top + 70.0f, 24.0f, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
            return;
        }
        int rows = (int) javas.list.size();
        Page::Scroll body("settings#java", top, bottom, rows * Page::ROW_H);
        bool outside = body.begin();
        bool blocked = outside || covered;
        float y0 = body.top - body.offset;
        Page::card(y0, rows);
        std::vector<blb::java::java_installation> list = javas.list;
        for (int i = 0; i < rows; i++) {
            float rowY = y0 + i * Page::ROW_H;
            if (!Page::shown(rowY)) {
                continue;
            }
            const blb::java::java_installation& java = list[i];
            std::string id = "settings#java#" + std::to_string(i);
            bool hovered = !blocked && NewUi::hit(mainX(), rowY, mainW(), Page::ROW_H);
            Page::rowHover(id, rowY, hovered, Page::rowCorners(i, rows));
            JavaPage::vendorIcon(JavaVendors::of(java).icon, mainX() + 24.0f, rowY + Page::ROW_H * 0.5f);
            std::string name = JavaVendors::title(java);
            float x = mainX() + 44.0f;
            UiRender::textY(name, x, rowY, Page::ROW_H, UiTheme::textPrimary(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
            x += UiFont::width(name, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 8.0f;
            x += Page::tag(java.jdk ? "JDK" : "JRE", x, rowY, UiTheme::surfaceRaised(), UiTheme::textSecondary()) +
                    4.0f;
            std::string arch = JavaVendors::archLabel(java.arch);
            if (!arch.empty()) {
                x += Page::tag(arch, x, rowY, UiTheme::surfaceRaised(), UiTheme::textSecondary()) + 4.0f;
            }
            if (Catalog::addedByHand(java.executable)) {
                x += Page::tag(std::string(I18n::tr("ui.settings.game.java.added_manually")), x, rowY,
                               UiTheme::accentSoft(40), UiTheme::accentText()) +
                        4.0f;
            }
            float menuX = Page::controlRight() - 28.0f;
            std::string where = Platform::display(java.home);
            float room = menuX - 12.0f - (x + 8.0f);
            std::string shown =
                    UiFont::fitStart(where, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, std::max(0.0f, room));
            float shownW = UiFont::width(shown, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            float whereX = menuX - 12.0f - shownW;
            UiRender::textY(shown, whereX, rowY, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_SMALL);
            if (shown != where && !blocked && NewUi::hit(whereX, rowY + 8.0f, shownW, Page::ROW_H - 16.0f)) {
                Page::tooltip(where, whereX, rowY + 8.0f, shownW, Page::ROW_H - 16.0f);
            }
            if (Page::iconButton(id + "#menu", 0xf141, std::string(I18n::tr("common.more_actions")),
                                 menuX, rowY + (Page::ROW_H - 28.0f) * 0.5f, blocked)) {
                javaMenu(java, menuX + 28.0f - javaMenuWidth(), rowY + Page::ROW_H - 4.0f);
            } else if (hovered && !NewUi::overlayCoversMouse() && NewUi::rightClick) {
                NewUi::rightClick = false;
                javaMenu(java, NewUi::mouseX, NewUi::mouseY);
            }
        }
        body.end();
    }
}
