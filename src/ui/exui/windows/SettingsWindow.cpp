#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/SettingsWindow.h"
#include "app/accounts/Avatars.h"
#include "app/downloads/DownloadSources.h"
#include "app/downloads/ModNames.h"
#include "app/instances/Instances.h"
#include "app/launch/AskAi.h"
#include "app/launch/Crashes.h"
#include "app/launch/GameOptions.h"
#include "app/launch/JavaDownloads.h"
#include "app/launch/JavaVendors.h"
#include "app/launch/LaunchDefaults.h"
#include "app/launch/Patches.h"
#include "app/system/About.h"
#include "app/system/Catalog.h"
#include "app/system/Config.h"
#include "app/system/CustomDownload.h"
#include "app/system/Customization.h"
#include "app/system/Deletion.h"
#include "app/system/DiskScan.h"
#include "app/system/Features.h"
#include "app/system/Language.h"
#include "app/system/Network.h"
#include "app/system/Notices.h"
#include "app/system/PclThemes.h"
#include "app/system/Platform.h"
#include "app/system/Services.h"
#include "app/system/Transfers.h"
#include "app/system/UiStyles.h"
#include "app/system/Updates.h"
#include "ui/exui/Resources.h"
#include "ui/exui/widgets/ComboBox.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ListView.h"
#include "ui/exui/widgets/ProgressBar.h"
#include "ui/exui/widgets/ScrollPanel.h"
#include "ui/exui/widgets/TreeView.h"
#include "ui/exui/windows/Dialogs.h"
#include "ui/exui/windows/GameOptionsPanel.h"
#include "ui/exui/windows/InstancesWindow.h"
#include "ui/exui/windows/KeyBindPanel.h"

#include <core/base/fs.hpp>
#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ForgottenMelody {

    namespace {
        namespace blb = b_launcher_base;
        using exui::ControlKind;

        enum : uint32_t {
            // Section panels & frame overlays
            GAME = SectionedForm::FIRST_CONTROL,
            OPTIONS_PAGE,
            KEYS,
            PATCH,
            FOLDERS_PAGE,
            LAUNCHER,
            NETWORK_PAGE,
            RESET_PAGE,
            FEATURES_PAGE,
            JAVA,
            TOOLS,
            ABOUT,
            SEARCH_BOX,
            SEARCH_RESULTS,
            OPEN_WORKBENCH,
            // Game Settings: Folders & Disk Scan
            INSTANCES,
            ISOLATION_LABEL,
            ISOLATION,
            INHERIT,
            COUNT_LABEL,
            COUNT,
            REFRESH,
            MANAGE,
            SCAN_GROUP,
            FOLDERS_DRIVES_BTN,
            FOLDERS_SCAN_BTN,
            FOLDERS_SCAN_NOTE,
            FOLDERS_SCAN_BAR,
            FOLDERS_FOUND_LIST,
            FOLDERS_ADD_FOUND,
            // Game Settings: Launch
            LAUNCH,
            LANGUAGE_LABEL,
            LANGUAGE,
            GC_LABEL,
            GC,
            JVM_LABEL,
            JVM,
            GAME_ARGS_LABEL,
            GAME_ARGS,
            LOGS,
            CRASH_UPLOAD,
            ASK_AI_LABEL,
            ASK_AI,
            PRE_LAUNCH_LABEL,
            PRE_LAUNCH,
            // Game Settings: Options & Keys
            GAME_OPTIONS_GROUP,
            GAME_SOURCE_LABEL,
            GAME_SOURCE,
            GAME_OPTIONS_PANEL,
            KEYS_SOURCE_LABEL,
            KEYS_SOURCE,
            // Patches
            ENABLE,
            ALL,
            SKINS,
            SKIN_LEGACY,
            SKIN_AUTHLIB,
            SKIN_MODE_LABEL,
            SKIN_MODE,
            SKIN_SOURCE_LABEL,
            SKIN_SOURCE,
            SKIN_IMAGE_LABEL,
            SKIN_IMAGE,
            SKIN_IMAGE_PICK,
            CAPE_IMAGE_LABEL,
            CAPE_IMAGE,
            CAPE_IMAGE_PICK,
            PLAYER_LABEL,
            PLAYER,
            SKIN_TRUSTED,
            FIXES,
            LOG4J,
            IME,
            LWJGL,
            GAME_WINDOW,
            WINDOW_TITLE_LABEL,
            WINDOW_TITLE,
            WINDOW_ICON_LABEL,
            WINDOW_ICON,
            WINDOW_ICON_PICK,
            LAN_GROUP,
            LAN_OFFLINE_JOIN,
            DEBUGGING,
            DEBUG_LOG,
            // Launcher Options
            LOOK,
            UI_LANGUAGE_LABEL,
            UI_LANGUAGE,
            STYLE_LABEL,
            STYLE,
            STYLE_HINT,
            RESTART,
            MOD_NAMES_LABEL,
            MOD_NAMES,
            AVATAR_LABEL,
            AVATAR,
            ALLOW_MULTI,
            NETWORK_GROUP,
            SOURCES_GROUP,
            SYSTEM_PROXY,
            OFFLINE_LAUNCH,
            SOURCE_MINECRAFT_LABEL,
            SOURCE_MINECRAFT,
            SOURCE_ASSETS_LABEL,
            SOURCE_ASSETS,
            SOURCE_MODRINTH_LABEL,
            SOURCE_MODRINTH,
            SOURCE_CURSEFORGE_LABEL,
            SOURCE_CURSEFORGE,
            DELETION_GROUP,
            DELETE_MODE_LABEL,
            DELETE_MODE,
            DELETE_CONFIRM,
            RESET_GROUP,
            RESET_LABEL,
            RESET_SETTINGS,
            // Features Visibility
            FEATURES_PAGES_GROUP,
            FEATURES_ACTIONS_GROUP,
            FEATURES_SECTIONS_GROUP,
            // Java Manager
            INSTALLED,
            JAVA_LIST,
            ADD_JAVA,
            REMOVE_JAVA,
            JAVA_FOLDER,
            JAVA_COUNT,
            RESCAN,
            JAVA_DRIVES_BTN,
            JAVA_FULL_SCAN,
            JAVA_SCAN_NOTE,
            JAVA_SCAN_BAR,
            DOWNLOADS,
            DOWNLOAD_LIST,
            MAJOR_LABEL,
            MAJOR,
            DOWNLOAD_STATUS,
            RELOAD,
            INSTALL,
            // Toolbox
            FILE_DOWNLOAD,
            URL_LABEL,
            URL,
            FOLDER_LABEL,
            FOLDER,
            PICK_FOLDER,
            NAME_LABEL,
            NAME,
            DOWNLOAD_NOTE,
            TOOL_PROGRESS_BAR,
            TOOL_PROGRESS_TEXT,
            START_DOWNLOAD,
            OPEN_FOLDER,
            PCL_GROUP,
            PCL_NOTE,
            UNLOCK_PCL,
            PCL_RESULT,
            // About
            PRODUCT,
            PRODUCT_VERSION,
            TAGLINE,
            UPDATE_STATUS,
            UPDATE,
            PROJECT,
            THANKS,
            CREDITS,
            // Dynamic ranges
            FEATURE_CHECKS = 400,
            LINKS = 500,
        };

        enum SectionIndex : int {
            SEC_LAUNCH = 0,
            SEC_OPTIONS,
            SEC_KEYS,
            SEC_PATCH,
            SEC_FOLDERS,
            SEC_LOOK,
            SEC_NETWORK,
            SEC_ADVANCED,
            SEC_FEATURES,
            SEC_JAVA,
            SEC_TOOLS,
            SEC_ABOUT,
            SEC_COUNT,
        };

        struct SectionSpec {
            I18n::key_id nameKey;
            uint32_t panel;
            Features::Feature feature;
        };

        constexpr SectionSpec SECTION_SPECS[SEC_COUNT] = {
                {I18n::key("system.features.section_launch"), GAME, Features::SECTION_LAUNCH},
                {I18n::key("system.features.section_options"), OPTIONS_PAGE, Features::SECTION_OPTIONS},
                {I18n::key("system.features.section_keys"), KEYS, Features::SECTION_KEYS},
                {I18n::key("system.features.section_patch"), PATCH, Features::SECTION_PATCH},
                {I18n::key("system.features.section_folders"), FOLDERS_PAGE, Features::SECTION_FOLDERS},
                {I18n::key("system.features.section_look"), LAUNCHER, Features::SECTION_LOOK},
                {I18n::key("system.features.section_network"), NETWORK_PAGE, Features::SECTION_NETWORK},
                {I18n::key("system.features.section_reset"), RESET_PAGE, Features::SECTION_RESET},
                {I18n::key("ui.settings.screen.tab.features"), FEATURES_PAGE, Features::FEATURE_COUNT},
                {I18n::key("system.features.java"), JAVA, Features::JAVA},
                {I18n::key("system.features.toolbox"), TOOLS, Features::TOOLBOX},
                {I18n::key("ui.settings.screen.tab.about"), ABOUT, Features::FEATURE_COUNT},
        };

        struct DownloadSourceRow {
            uint32_t label, control;
            DownloadSources::Kind kind;
        };
        const DownloadSourceRow DOWNLOAD_SOURCES[] = {
                {SOURCE_MINECRAFT_LABEL, SOURCE_MINECRAFT, DownloadSources::Kind::Minecraft},
                {SOURCE_ASSETS_LABEL, SOURCE_ASSETS, DownloadSources::Kind::Assets},
                {SOURCE_MODRINTH_LABEL, SOURCE_MODRINTH, DownloadSources::Kind::Modrinth},
                {SOURCE_CURSEFORGE_LABEL, SOURCE_CURSEFORGE, DownloadSources::Kind::CurseForge},
        };

        template <class Range>
        std::vector<std::wstring> optionLabels(const Range& list) {
            std::vector<std::wstring> out;
            out.reserve(list.size());
            for (const auto& item : list) {
                out.push_back(I18n::trw(item.label));
            }
            return out;
        }

        template <class Range, class Value>
        int optionIndex(const Range& list, const Value& current) {
            for (int i = 0; i < (int) list.size(); i++) {
                if (current == list[i].value) {
                    return i;
                }
            }
            return 0;
        }

        struct Flag {
            uint32_t id;
            const char* key;
        };
        const Flag FLAGS[] = {
                {SKIN_LEGACY, "skin.legacy"},   {SKIN_AUTHLIB, "skin.authlib"},
                {SKIN_TRUSTED, "skin.trusted"}, {LOG4J, "log4j.enabled"},
                {IME, "input.enabled"},         {LWJGL, "lwjgl.unsafe"},
                {DEBUG_LOG, "debug"},           {LAN_OFFLINE_JOIN, "lan.offlineJoin"},
        };

        struct Value {
            uint32_t label;
            uint32_t id;
            const char* key;
        };
        const Value VALUES[] = {
                {SKIN_IMAGE_LABEL, SKIN_IMAGE, "skin.template.skin"},
                {CAPE_IMAGE_LABEL, CAPE_IMAGE, "skin.template.cape"},
                {PLAYER_LABEL, PLAYER, "skin.player"},
                {WINDOW_TITLE_LABEL, WINDOW_TITLE, "window.title"},
                {WINDOW_ICON_LABEL, WINDOW_ICON, "window.icon"},
        };

        const uint32_t SKIN_CONTROLS[] = {
                SKIN_LEGACY, SKIN_AUTHLIB,     SKIN_MODE_LABEL, SKIN_MODE,       SKIN_SOURCE_LABEL,
                SKIN_SOURCE, SKIN_IMAGE_LABEL, SKIN_IMAGE,      SKIN_IMAGE_PICK, CAPE_IMAGE_LABEL,
                CAPE_IMAGE,  CAPE_IMAGE_PICK,  PLAYER_LABEL,    PLAYER,          SKIN_TRUSTED,
        };

        constexpr Gdiplus::ARGB MUTED = 0x96000000;

        int lastSection = 0;
        int javaMajor = 21;

        struct DownloadInput {
            std::string url, folder, name;
            bool initialized = false;
        } downloadInput;

        struct ControlCaption {
            uint32_t id;
            I18n::key_id key;
        };
        constexpr ControlCaption CONTROL_CAPTIONS[] = {
                // Game Settings
                {INSTANCES, I18n::key("ui.shell.compact.instances")},
                {ISOLATION_LABEL, I18n::key("ui.settings.game.folders.isolation")},
                {INHERIT, I18n::key("ui.settings.game.folders.inherit_vanilla")},
                {COUNT_LABEL, I18n::key("ui.settings.game.folders.instance_list")},
                {REFRESH, I18n::key("ui.settings.game.folders.refresh")},
                {MANAGE, I18n::key("ui.exui.settings.manage_instances")},
                {SCAN_GROUP, I18n::key("ui.settings.game.folders.scan_minecraft")},
                {FOLDERS_SCAN_BTN, I18n::key("ui.settings.game.scan.full_scan")},
                {FOLDERS_ADD_FOUND, I18n::key("common.add")},
                {LAUNCH, I18n::key("system.features.section_launch")},
                {LANGUAGE_LABEL, I18n::key("ui.settings.game.launch.default_language")},
                {GC_LABEL, I18n::key("ui.settings.game.launch.gc")},
                {JVM_LABEL, I18n::key("ui.instances.page.jvm_args")},
                {GAME_ARGS_LABEL, I18n::key("ui.instances.page.game_args")},
                {LOGS, I18n::key("ui.instances.page.show_game_log")},
                {CRASH_UPLOAD, I18n::key("ui.settings.game.launch.crash_upload")},
                {ASK_AI_LABEL, I18n::key("ui.settings.game.launch.ask_ai")},
                {PRE_LAUNCH_LABEL, I18n::key("ui.settings.game.launch.pre_launch")},
                {GAME_OPTIONS_GROUP, I18n::key("system.features.section_options")},
                {GAME_SOURCE_LABEL, I18n::key("ui.instances.page.game_dir")},
                {KEYS_SOURCE_LABEL, I18n::key("ui.instances.page.game_dir")},
                // Patches
                {ENABLE, I18n::key("ui.settings.game.patch.section.enable")},
                {ALL, I18n::key("ui.settings.game.patch.apply_default")},
                {SKINS, I18n::key("ui.settings.game.patch.section.skin")},
                {SKIN_LEGACY, I18n::key("ui.settings.game.patch.legacy_skin")},
                {SKIN_AUTHLIB, I18n::key("ui.settings.game.patch.custom_skin")},
                {SKIN_MODE_LABEL, I18n::key("ui.settings.game.patch.skin_priority")},
                {SKIN_SOURCE_LABEL, I18n::key("ui.settings.game.patch.skin_source")},
                {SKIN_IMAGE_LABEL, I18n::key("ui.settings.game.patch.skin_image")},
                {SKIN_IMAGE_PICK, I18n::key("common.browse")},
                {CAPE_IMAGE_LABEL, I18n::key("ui.settings.game.patch.cape_image")},
                {CAPE_IMAGE_PICK, I18n::key("common.browse")},
                {PLAYER_LABEL, I18n::key("ui.settings.game.patch.mojang_player")},
                {SKIN_TRUSTED, I18n::key("ui.settings.game.patch.signed_textures")},
                {FIXES, I18n::key("ui.settings.game.patch.section.fixes")},
                {LOG4J, I18n::key("ui.settings.game.patch.log4shell")},
                {IME, I18n::key("ui.settings.game.patch.chinese_input")},
                {LWJGL, I18n::key("ui.settings.game.patch.java25_lwjgl")},
                {GAME_WINDOW, I18n::key("system.features.section_window")},
                {WINDOW_TITLE_LABEL, I18n::key("ui.settings.builder.window_title")},
                {WINDOW_ICON_LABEL, I18n::key("ui.settings.game.patch.window_icon")},
                {WINDOW_ICON_PICK, I18n::key("common.browse")},
                {LAN_GROUP, I18n::key("system.features.multiplayer")},
                {LAN_OFFLINE_JOIN, I18n::key("ui.settings.game.patch.lan_offline")},
                {DEBUGGING, I18n::key("launch.keys.group.debug")},
                {DEBUG_LOG, I18n::key("ui.settings.game.patch.debug_log")},
                // Launcher Options
                {LOOK, I18n::key("system.features.section_look")},
                {UI_LANGUAGE_LABEL, I18n::key("settings.look.language")},
                {STYLE_LABEL, I18n::key("ui.exui.settings.ui_style")},
                {RESTART, I18n::key("ui.settings.launcher.restart_now")},
                {MOD_NAMES_LABEL, I18n::key("ui.settings.launcher.mod_names")},
                {AVATAR_LABEL, I18n::key("ui.settings.launcher.account_avatar")},
                {ALLOW_MULTI, I18n::key("ui.settings.launcher.allow_multiple_instances")},
                {NETWORK_GROUP, I18n::key("ui.settings.launcher.network")},
                {SOURCES_GROUP, I18n::key("ui.settings.launcher.download_sources")},
                {SYSTEM_PROXY, I18n::key("ui.settings.launcher.system_proxy")},
                {OFFLINE_LAUNCH, I18n::key("ui.settings.launcher.offline_launch")},
                {SOURCE_ASSETS_LABEL, I18n::key("downloads.sources.assets")},
                {DELETION_GROUP, I18n::key("ui.settings.launcher.deletion_settings")},
                {DELETE_MODE_LABEL, I18n::key("ui.settings.launcher.delete_mode")},
                {DELETE_CONFIRM, I18n::key("ui.settings.launcher.delete_confirm")},
                {RESET_GROUP, I18n::key("common.reset")},
                {RESET_LABEL, I18n::key("ui.exui.settings.reset_prompt")},
                {RESET_SETTINGS, I18n::key("ui.settings.launcher.reset_and_restart")},
                // Features Visibility
                {FEATURES_PAGES_GROUP, I18n::key("ui.settings.launcher.features_pages")},
                {FEATURES_ACTIONS_GROUP, I18n::key("ui.settings.builder.section_features")},
                {FEATURES_SECTIONS_GROUP, I18n::key("ui.settings.launcher.features_sections")},
                // Java Manager
                {INSTALLED, I18n::key("ui.exui.settings.java.installed_group")},
                {ADD_JAVA, I18n::key("common.add")},
                {REMOVE_JAVA, I18n::key("common.remove")},
                {JAVA_FOLDER, I18n::key("common.open_folder")},
                {RESCAN, I18n::key("ui.settings.game.java.rescan")},
                {JAVA_FULL_SCAN, I18n::key("ui.settings.game.scan.full_scan")},
                {DOWNLOADS, I18n::key("ui.downloads.java.title")},
                {MAJOR_LABEL, I18n::key("common.version")},
                {RELOAD, I18n::key("ui.downloads.java.refresh")},
                // Toolbox
                {FILE_DOWNLOAD, I18n::key("ui.settings.toolbox.section_custom_download")},
                {URL_LABEL, I18n::key("ui.settings.toolbox.download_url")},
                {FOLDER_LABEL, I18n::key("ui.settings.toolbox.save_to")},
                {PICK_FOLDER, I18n::key("ui.exui.settings.tools.pick_folder")},
                {NAME_LABEL, I18n::key("ui.settings.toolbox.filename")},
                {DOWNLOAD_NOTE, I18n::key("ui.exui.settings.tools.download_note")},
                {OPEN_FOLDER, I18n::key("common.open_folder")},
                {PCL_GROUP, I18n::key("ui.exui.settings.pcl.group")},
                {PCL_NOTE, I18n::key("ui.exui.settings.pcl.note")},
                {UNLOCK_PCL, I18n::key("ui.settings.toolbox.pcl_unlock_themes")},
                // About
                {PROJECT, I18n::key("ui.settings.about.section.project")},
                {THANKS, I18n::key("ui.settings.about.section.thanks")},
                {CREDITS, I18n::key("ui.settings.about.section.credits")},
                {OPEN_WORKBENCH, I18n::key("ui.exui.instances.title")},
        };

        struct SearchEntry {
            int section;
            const char* labelKey;
            const char* keywordKey;
            const char* extraKeywords;
        };

        const SearchEntry SEARCH_ENTRIES[] = {
                {SEC_LAUNCH, "ui.settings.game.launch.default_language", "ui.settings.screen.kw.default_language", nullptr},
                {SEC_LAUNCH, "ui.settings.game.launch.gc", "ui.settings.screen.kw.gc", nullptr},
                {SEC_LAUNCH, "ui.instances.page.jvm_args", "ui.settings.screen.kw.jvm_args", nullptr},
                {SEC_LAUNCH, "ui.instances.page.game_args", nullptr, nullptr},
                {SEC_LAUNCH, "ui.instances.page.show_game_log", nullptr, nullptr},
                {SEC_LAUNCH, "ui.settings.game.launch.crash_upload", "ui.settings.screen.kw.crash_upload", nullptr},
                {SEC_LAUNCH, "ui.settings.game.launch.ask_ai", nullptr, "ChatGPT Claude Grok DeepSeek Kimi"},
                {SEC_LAUNCH, "ui.settings.game.launch.pre_launch", "ui.settings.screen.kw.pre_launch", nullptr},
                {SEC_KEYS, nullptr, "ui.settings.screen.kw.keys", nullptr},
                {SEC_PATCH, "ui.settings.game.patch.apply_default", "ui.settings.screen.kw.patch_enable", nullptr},
                {SEC_PATCH, "ui.settings.game.patch.legacy_skin", nullptr, nullptr},
                {SEC_PATCH, "ui.settings.game.patch.custom_skin", "ui.settings.screen.kw.custom_skin", nullptr},
                {SEC_PATCH, "ui.settings.game.patch.skin_priority", nullptr, nullptr},
                {SEC_PATCH, "ui.settings.game.patch.skin_source", nullptr, "Mojang LittleSkin"},
                {SEC_PATCH, "ui.settings.game.patch.skin_image", nullptr, nullptr},
                {SEC_PATCH, "ui.settings.game.patch.cape_image", nullptr, nullptr},
                {SEC_PATCH, "ui.settings.game.patch.mojang_player", nullptr, nullptr},
                {SEC_PATCH, "ui.settings.game.patch.signed_textures", nullptr, nullptr},
                {SEC_PATCH, "ui.settings.game.patch.log4shell", "ui.settings.screen.kw.log4shell", nullptr},
                {SEC_PATCH, "ui.settings.game.patch.chinese_input", "ui.settings.screen.kw.chinese_input", nullptr},
                {SEC_PATCH, "ui.settings.game.patch.java25_lwjgl", nullptr, "Unsafe"},
                {SEC_PATCH, "ui.settings.builder.window_title", nullptr, nullptr},
                {SEC_PATCH, "ui.settings.game.patch.window_icon", nullptr, nullptr},
                {SEC_PATCH, "ui.settings.game.patch.lan_offline", "ui.settings.screen.kw.lan_offline", nullptr},
                {SEC_PATCH, "ui.settings.game.patch.debug_log", nullptr, "debug"},
                {SEC_FOLDERS, "ui.settings.game.folders.isolation", "ui.settings.screen.kw.isolation", nullptr},
                {SEC_FOLDERS, "ui.settings.game.folders.inherit_vanilla", nullptr, nullptr},
                {SEC_FOLDERS, "ui.settings.game.folders.instance_list", nullptr, nullptr},
                {SEC_FOLDERS, "ui.settings.game.folders.scan_minecraft", "ui.settings.screen.kw.scan_minecraft", nullptr},
                {SEC_LOOK, "settings.look.language", "settings.look.language_keywords", nullptr},
                {SEC_LOOK, "ui.exui.settings.ui_style", "ui.settings.screen.kw.themes", nullptr},
                {SEC_LOOK, "ui.settings.launcher.mod_names", "ui.settings.screen.kw.mod_names", nullptr},
                {SEC_LOOK, "ui.settings.launcher.account_avatar", "ui.settings.screen.kw.account_avatar", nullptr},
                {SEC_LOOK, "ui.settings.launcher.allow_multiple_instances", "ui.settings.screen.kw.multi_instance", nullptr},
                {SEC_NETWORK, nullptr, "ui.settings.screen.kw.mirror_bmclapi", "Minecraft BMCLAPI"},
                {SEC_NETWORK, "downloads.sources.assets", "ui.settings.screen.kw.mirror_bmclapi", nullptr},
                {SEC_NETWORK, nullptr, "ui.settings.screen.kw.mirror_mcim", "Modrinth CurseForge MCIM"},
                {SEC_NETWORK, "ui.settings.launcher.system_proxy", "ui.settings.screen.kw.system_proxy", nullptr},
                {SEC_NETWORK, "ui.settings.launcher.offline_launch", nullptr, nullptr},
                {SEC_ADVANCED, "ui.settings.launcher.delete_mode", "ui.settings.screen.kw.delete_mode", nullptr},
                {SEC_ADVANCED, "ui.settings.launcher.delete_confirm", "ui.settings.screen.kw.delete_confirm", nullptr},
                {SEC_ADVANCED, "ui.settings.launcher.reset_launcher_options", "ui.settings.screen.kw.reset_launcher", nullptr},
                {SEC_JAVA, nullptr, "ui.settings.screen.kw.java", nullptr},
                {SEC_TOOLS, nullptr, "ui.settings.screen.kw.tools", nullptr},
                {SEC_ABOUT, nullptr, "ui.settings.screen.kw.about", nullptr},
        };

        std::string formatDriveSize(uint64_t bytes) {
            const double gb = static_cast<double>(bytes) / 1e9;
            char buf[32];
            if (gb >= 1000.0) {
                std::snprintf(buf, sizeof(buf), "%.1f TB", gb / 1000.0);
            } else {
                std::snprintf(buf, sizeof(buf), "%.0f GB", gb);
            }
            return buf;
        }

        std::string formatBytes(uint64_t bytes) {
            char buf[32];
            if (bytes >= 1024ull * 1024ull * 1024ull) {
                std::snprintf(buf, sizeof(buf), "%.2f GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
            } else if (bytes >= 1024ull * 1024ull) {
                std::snprintf(buf, sizeof(buf), "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
            } else if (bytes >= 1024ull) {
                std::snprintf(buf, sizeof(buf), "%.0f KB", static_cast<double>(bytes) / 1024.0);
            } else {
                std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
            }
            return buf;
        }

        std::string formatSpeed(double bytesPerSec) {
            if (bytesPerSec <= 1.0) return {};
            char buf[32];
            if (bytesPerSec >= 1024.0 * 1024.0) {
                std::snprintf(buf, sizeof(buf), "%.1f MB/s", bytesPerSec / (1024.0 * 1024.0));
            } else if (bytesPerSec >= 1024.0) {
                std::snprintf(buf, sizeof(buf), "%.0f KB/s", bytesPerSec / 1024.0);
            } else {
                std::snprintf(buf, sizeof(buf), "%.0f B/s", bytesPerSec);
            }
            return buf;
        }

        std::wstring driveSummaryText() {
            const std::vector<DiskScan::Drive>& all = DiskScan::drives();
            if (all.empty()) {
                return I18n::trw(DiskScan::drivesReady() ? I18n::key("ui.settings.game.scan.no_ntfs_drives")
                                                         : I18n::key("ui.settings.game.scan.reading_drives"));
            }
            std::vector<std::string> picked;
            for (const DiskScan::Drive& drive : all) {
                if (DiskScan::driveSelected(drive.letter)) {
                    picked.push_back(std::string(1, static_cast<char>(drive.letter)) + ":");
                }
            }
            if (picked.empty()) {
                return I18n::trw("ui.settings.game.scan.no_drive_selected");
            }
            if (picked.size() == all.size()) {
                return I18n::trw("ui.settings.game.scan.all_drives");
            }
            return Platform::widen(blb::join(picked, I18n::tr("common.list_separator")));
        }

        bool sourceAdded(const std::filesystem::path& folder) {
            for (const Instances::Source& source : Instances::sources()) {
                std::error_code ec;
                if (source.root == folder || std::filesystem::equivalent(source.root, folder, ec)) {
                    return true;
                }
            }
            return false;
        }

        class DrivePickerDialog : public exui::Form {
        public:
            enum : uint32_t { TREE = 1, TOGGLE_ALL, CLOSE_BTN };

            bool create(HWND parent) {
                constexpr int width = 400;
                constexpr int height = 310;
                if (!createDialog(*this, parent, I18n::trw("ui.settings.game.scan.full_scan"), width, height,
                                  exui::CaptionButtonMask::Title | exui::CaptionButtonMask::Close)) {
                    return false;
                }
                auto treePtr = std::make_shared<exui::TreeView>(16, 36, width - 32, height - 36 - 52);
                treePtr->SetHeaderVisible(false);
                treePtr->SetRowHeight(26);
                treePtr->SetColumns(L"", L"", 0, L"", 84);
                treePtr->SetEmptyText(I18n::trw("ui.settings.game.scan.no_ntfs_drives"));
                treePtr->SetThemeColor(skinBaseColor(exui::Skin::DialogBackground));
                treePtr->OnCheckToggled = [this](int index, exui::TreeView::CheckState state) {
                    const auto& all = DiskScan::drives();
                    if (index >= 0 && index < (int) all.size()) {
                        DiskScan::selectDrive(all[index].letter, state == exui::TreeView::CheckState::Checked);
                    }
                };
                tree = treePtr.get();
                AddControl(TREE, treePtr);

                const exui::ControlSpec buttons[] = {
                        {TOGGLE_ALL, ControlKind::Button, {16, height - 42, 108, 28}},
                        {CLOSE_BTN, ControlKind::Button, {width - 16 - 80, height - 42, 80, 28}},
                };
                AddControls(buttons);
                SetEscapeCloses(true);
                applyLanguage();
                populate();
                return true;
            }

        protected:
            void OnLanguageChanged() override {
                applyLanguage();
                populate();
                InvalidateBackground();
            }

            void OnAction(uint32_t id) override {
                if (id == CLOSE_BTN) {
                    CloseWindow();
                } else if (id == TOGGLE_ALL) {
                    const auto& all = DiskScan::drives();
                    bool allSelected = !all.empty();
                    for (const auto& d : all) {
                        if (!DiskScan::driveSelected(d.letter)) {
                            allSelected = false;
                            break;
                        }
                    }
                    for (const auto& d : all) {
                        DiskScan::selectDrive(d.letter, !allSelected);
                    }
                    populate();
                }
            }

        private:
            exui::TreeView* tree = nullptr;

            void applyLanguage() {
                SetTitle(I18n::trw("ui.settings.game.scan.full_scan"));
                UpdateText(TOGGLE_ALL, I18n::trw("ui.settings.game.scan.all_drives"));
                UpdateText(CLOSE_BTN, I18n::trw("common.close_action"));
                if (tree != nullptr) {
                    tree->SetEmptyText(I18n::trw("ui.settings.game.scan.no_ntfs_drives"));
                }
            }

            void populate() {
                if (tree == nullptr) return;
                std::vector<exui::TreeView::Node> nodes;
                const auto& all = DiskScan::drives();
                nodes.reserve(all.size());
                for (const DiskScan::Drive& drive : all) {
                    std::string label = std::string(1, static_cast<char>(drive.letter)) + ":";
                    if (!drive.label.empty()) {
                        label += " " + drive.label;
                    }
                    exui::TreeView::Node node;
                    node.checkable = true;
                    node.check = DiskScan::driveSelected(drive.letter) ? exui::TreeView::CheckState::Checked
                                                                       : exui::TreeView::CheckState::Unchecked;
                    node.label = Platform::widen(label);
                    if (drive.size > 0) {
                        node.detail = Platform::widen(formatDriveSize(drive.size));
                    }
                    nodes.push_back(std::move(node));
                }
                tree->SetNodes(std::move(nodes), true);
            }
        };

        class SettingsWindow : public SectionedForm {
        public:
            bool create(HWND parent) {
                const exui::ControlSpec CONTROLS[] = {
                        // Top search & footer
                        {SEARCH_BOX, ControlKind::Edit, {}},
                        {SEARCH_RESULTS, ControlKind::List, {}},
                        {OPEN_WORKBENCH, ControlKind::Button, {}},
                        // Game Settings: Folders & Disk Scan
                        {INSTANCES, ControlKind::Group, {}},
                        {ISOLATION_LABEL, ControlKind::Label, {}},
                        {ISOLATION, ControlKind::Combo, {}},
                        {INHERIT, ControlKind::Check, {}},
                        {COUNT_LABEL, ControlKind::Label, {}},
                        {COUNT, ControlKind::Label, {}},
                        {REFRESH, ControlKind::Button, {}},
                        {MANAGE, ControlKind::Button, {}},
                        {SCAN_GROUP, ControlKind::Group, {}},
                        {FOLDERS_DRIVES_BTN, ControlKind::Button, {}},
                        {FOLDERS_SCAN_BTN, ControlKind::Button, {}},
                        {FOLDERS_SCAN_NOTE, ControlKind::Label, {}},
                        {FOLDERS_SCAN_BAR, ControlKind::Progress, {}},
                        {FOLDERS_FOUND_LIST, ControlKind::List, {}},
                        {FOLDERS_ADD_FOUND, ControlKind::Button, {}},
                        // Game Settings: Launch
                        {LAUNCH, ControlKind::Group, {}},
                        {LANGUAGE_LABEL, ControlKind::Label, {}},
                        {LANGUAGE, ControlKind::Combo, {}},
                        {GC_LABEL, ControlKind::Label, {}},
                        {GC, ControlKind::Combo, {}},
                        {JVM_LABEL, ControlKind::Label, {}},
                        {JVM, ControlKind::Edit, {}},
                        {GAME_ARGS_LABEL, ControlKind::Label, {}},
                        {GAME_ARGS, ControlKind::Edit, {}},
                        {LOGS, ControlKind::Check, {}},
                        {CRASH_UPLOAD, ControlKind::Check, {}},
                        {ASK_AI_LABEL, ControlKind::Label, {}},
                        {ASK_AI, ControlKind::Combo, {}},
                        {PRE_LAUNCH_LABEL, ControlKind::Label, {}},
                        {PRE_LAUNCH, ControlKind::Edit, {}},
                        {GAME_OPTIONS_GROUP, ControlKind::Group, {}},
                        {GAME_SOURCE_LABEL, ControlKind::Label, {}},
                        {GAME_SOURCE, ControlKind::Combo, {}},
                        {KEYS_SOURCE_LABEL, ControlKind::Label, {}},
                        {KEYS_SOURCE, ControlKind::Combo, {}},
                        // Patches
                        {ENABLE, ControlKind::Group, {}},
                        {ALL, ControlKind::Check, {}},
                        {SKINS, ControlKind::Group, {}},
                        {SKIN_LEGACY, ControlKind::Check, {}},
                        {SKIN_AUTHLIB, ControlKind::Check, {}},
                        {SKIN_MODE_LABEL, ControlKind::Label, {}},
                        {SKIN_MODE, ControlKind::Combo, {}},
                        {SKIN_SOURCE_LABEL, ControlKind::Label, {}},
                        {SKIN_SOURCE, ControlKind::Combo, {}},
                        {SKIN_IMAGE_LABEL, ControlKind::Label, {}},
                        {SKIN_IMAGE, ControlKind::Edit, {}},
                        {SKIN_IMAGE_PICK, ControlKind::Button, {}},
                        {CAPE_IMAGE_LABEL, ControlKind::Label, {}},
                        {CAPE_IMAGE, ControlKind::Edit, {}},
                        {CAPE_IMAGE_PICK, ControlKind::Button, {}},
                        {PLAYER_LABEL, ControlKind::Label, {}},
                        {PLAYER, ControlKind::Edit, {}},
                        {SKIN_TRUSTED, ControlKind::Check, {}},
                        {FIXES, ControlKind::Group, {}},
                        {LOG4J, ControlKind::Check, {}},
                        {IME, ControlKind::Check, {}},
                        {LWJGL, ControlKind::Check, {}},
                        {GAME_WINDOW, ControlKind::Group, {}},
                        {WINDOW_TITLE_LABEL, ControlKind::Label, {}},
                        {WINDOW_TITLE, ControlKind::Edit, {}},
                        {WINDOW_ICON_LABEL, ControlKind::Label, {}},
                        {WINDOW_ICON, ControlKind::Edit, {}},
                        {WINDOW_ICON_PICK, ControlKind::Button, {}},
                        {LAN_GROUP, ControlKind::Group, {}},
                        {LAN_OFFLINE_JOIN, ControlKind::Check, {}},
                        {DEBUGGING, ControlKind::Group, {}},
                        {DEBUG_LOG, ControlKind::Check, {}},
                        // Launcher Options
                        {LOOK, ControlKind::Group, {}},
                        {UI_LANGUAGE_LABEL, ControlKind::Label, {}},
                        {UI_LANGUAGE, ControlKind::Combo, {}},
                        {STYLE_LABEL, ControlKind::Label, {}},
                        {STYLE, ControlKind::Combo, {}},
                        {STYLE_HINT, ControlKind::Label, {}},
                        {RESTART, ControlKind::Button, {}},
                        {MOD_NAMES_LABEL, ControlKind::Label, {}},
                        {MOD_NAMES, ControlKind::Combo, {}},
                        {AVATAR_LABEL, ControlKind::Label, {}},
                        {AVATAR, ControlKind::Combo, {}},
                        {ALLOW_MULTI, ControlKind::Check, {}},
                        {NETWORK_GROUP, ControlKind::Group, {}},
                        {SOURCES_GROUP, ControlKind::Group, {}},
                        {SYSTEM_PROXY, ControlKind::Check, {}},
                        {OFFLINE_LAUNCH, ControlKind::Check, {}},
                        {SOURCE_MINECRAFT_LABEL, ControlKind::Label, {}, L"Minecraft"},
                        {SOURCE_MINECRAFT, ControlKind::Combo, {}},
                        {SOURCE_ASSETS_LABEL, ControlKind::Label, {}},
                        {SOURCE_ASSETS, ControlKind::Combo, {}},
                        {SOURCE_MODRINTH_LABEL, ControlKind::Label, {}, L"Modrinth"},
                        {SOURCE_MODRINTH, ControlKind::Combo, {}},
                        {SOURCE_CURSEFORGE_LABEL, ControlKind::Label, {}, L"CurseForge"},
                        {SOURCE_CURSEFORGE, ControlKind::Combo, {}},
                        {DELETION_GROUP, ControlKind::Group, {}},
                        {DELETE_MODE_LABEL, ControlKind::Label, {}},
                        {DELETE_MODE, ControlKind::Combo, {}},
                        {DELETE_CONFIRM, ControlKind::Check, {}},
                        {RESET_GROUP, ControlKind::Group, {}},
                        {RESET_LABEL, ControlKind::Label, {}},
                        {RESET_SETTINGS, ControlKind::Button, {}},
                        // Features Visibility
                        {FEATURES_PAGES_GROUP, ControlKind::Group, {}},
                        {FEATURES_ACTIONS_GROUP, ControlKind::Group, {}},
                        {FEATURES_SECTIONS_GROUP, ControlKind::Group, {}},
                        // Java Manager
                        {INSTALLED, ControlKind::Group, {}},
                        {JAVA_LIST, ControlKind::List, {}},
                        {ADD_JAVA, ControlKind::Button, {}},
                        {REMOVE_JAVA, ControlKind::Button, {}},
                        {JAVA_FOLDER, ControlKind::Button, {}},
                        {JAVA_COUNT, ControlKind::Label, {}},
                        {RESCAN, ControlKind::Button, {}},
                        {JAVA_DRIVES_BTN, ControlKind::Button, {}},
                        {JAVA_FULL_SCAN, ControlKind::Button, {}},
                        {JAVA_SCAN_NOTE, ControlKind::Label, {}},
                        {JAVA_SCAN_BAR, ControlKind::Progress, {}},
                        {DOWNLOADS, ControlKind::Group, {}},
                        {DOWNLOAD_LIST, ControlKind::List, {}},
                        {MAJOR_LABEL, ControlKind::Label, {}},
                        {MAJOR, ControlKind::Combo, {}},
                        {DOWNLOAD_STATUS, ControlKind::Label, {}},
                        {RELOAD, ControlKind::Button, {}},
                        {INSTALL, ControlKind::Button, {}},
                        // Toolbox
                        {FILE_DOWNLOAD, ControlKind::Group, {}},
                        {URL_LABEL, ControlKind::Label, {}},
                        {URL, ControlKind::Edit, {}},
                        {FOLDER_LABEL, ControlKind::Label, {}},
                        {FOLDER, ControlKind::Edit, {}},
                        {PICK_FOLDER, ControlKind::Button, {}},
                        {NAME_LABEL, ControlKind::Label, {}},
                        {NAME, ControlKind::Edit, {}},
                        {DOWNLOAD_NOTE, ControlKind::Label, {}},
                        {TOOL_PROGRESS_BAR, ControlKind::Progress, {}},
                        {TOOL_PROGRESS_TEXT, ControlKind::Label, {}},
                        {START_DOWNLOAD, ControlKind::Button, {}},
                        {OPEN_FOLDER, ControlKind::Button, {}},
                        {PCL_GROUP, ControlKind::Group, {}},
                        {PCL_NOTE, ControlKind::Label, {}},
                        {UNLOCK_PCL, ControlKind::Button, {}},
                        {PCL_RESULT, ControlKind::Label, {}},
                        // About
                        {.id = PRODUCT,
                         .kind = ControlKind::Label,
                         .bounds = {},
                         .caption = Platform::widen(About::BRAND),
                         .font = exui::DisplayFontFamily(),
                         .fontSize = 22,
                         .fontStyle = Gdiplus::FontStyleBold},
                        {.id = PRODUCT_VERSION,
                         .kind = ControlKind::Label,
                         .bounds = {},
                         .caption = Platform::widen(About::versionLabel()),
                         .textColor = MUTED},
                        {.id = TAGLINE,
                         .kind = ControlKind::Label,
                         .bounds = {},
                         .caption = L"an open-source minecraft launcher",
                         .textColor = MUTED},
                        {.id = UPDATE_STATUS, .kind = ControlKind::Label, .bounds = {}, .textColor = 0xD2C00000},
                        {UPDATE, ControlKind::Button, {}},
                        {PROJECT, ControlKind::Group, {}},
                        {THANKS, ControlKind::Group, {}},
                        {CREDITS, ControlKind::Group, {}},
                };

                std::vector<Section> initialSections;
                initialSections.reserve(SEC_COUNT);
                for (const SectionSpec& spec : SECTION_SPECS) {
                    const bool visible = spec.feature == Features::FEATURE_COUNT || Features::enabled(spec.feature);
                    initialSections.push_back({I18n::trw(spec.nameKey), spec.panel, {}, {}, visible});
                }

                Frame frame;
                frame.width = 920;
                frame.height = 620;
                frame.top = 75;
                frame.bottom = 565;
                frame.resizable = true;
                frame.minWidth = 760;
                frame.minHeight = 480;
                frame.captionMask = exui::CaptionButtonMask::Minimize | exui::CaptionButtonMask::Maximize |
                        exui::CaptionButtonMask::Close;
                frame.done = I18n::trw("common.close_action");
                if (!createFrame(parent, I18n::trw("ui.shell.nav.settings"), L"", std::move(initialSections), frame)) {
                    return false;
                }
                AddControls(CONTROLS);

                // Search controls (added after section panels so SEARCH_RESULTS renders cleanly on top).
                auto& searchBox = Control<exui::EditBox>(SEARCH_BOX);
                searchBox.OnTextChanged = [this](const std::wstring&) { updateSearch(); };
                auto& searchList = Control<exui::ListView>(SEARCH_RESULTS);
                searchList.SetHeaderVisible(false);
                searchList.SetRowHeight(28);
                searchList.InsertColumn(L"", 440);
                searchList.InsertColumn(L"", 180);
                searchList.SetVisible(false);
                searchList.OnDoubleClick = [this](int row) { activateSearchRow(row); };

                gameOptions = &static_cast<GameOptionsPanel&>(
                        AddControl(GAME_OPTIONS_PANEL, std::make_shared<GameOptionsPanel>()));
                for (const SectionSpec& spec : SECTION_SPECS) {
                    if (spec.panel == KEYS) continue;
                    auto& panel = *FindControl(spec.panel);
                    pages[spec.panel] = &panel.Add<exui::ScrollPanel>(0, 0, panel.GetWidth(), panel.GetHeight());
                }
                auto& keysPage = *FindControl(KEYS);
                MoveInto(KEYS, {KEYS_SOURCE_LABEL, KEYS_SOURCE});
                keyEditor = &keysPage.Add<KeyBindPanel>();
                keyEditor->SetBounds(15, 46, keysPage.GetWidth() - 30, keysPage.GetHeight() - 58);

                MoveInto(pages.at(GAME)->GetContent(),
                         {LAUNCH, LANGUAGE_LABEL, LANGUAGE, GC_LABEL, GC, JVM_LABEL, JVM, GAME_ARGS_LABEL, GAME_ARGS,
                          LOGS, CRASH_UPLOAD, ASK_AI_LABEL, ASK_AI, PRE_LAUNCH_LABEL, PRE_LAUNCH});
                MoveInto(pages.at(FOLDERS_PAGE)->GetContent(),
                         {INSTANCES, ISOLATION_LABEL, ISOLATION, INHERIT, COUNT_LABEL, COUNT, REFRESH, MANAGE,
                          SCAN_GROUP, FOLDERS_DRIVES_BTN, FOLDERS_SCAN_BTN, FOLDERS_SCAN_NOTE, FOLDERS_SCAN_BAR,
                          FOLDERS_FOUND_LIST, FOLDERS_ADD_FOUND});
                MoveInto(pages.at(OPTIONS_PAGE)->GetContent(),
                         {GAME_OPTIONS_GROUP, GAME_SOURCE_LABEL, GAME_SOURCE, GAME_OPTIONS_PANEL});
                MoveInto(pages.at(PATCH)->GetContent(),
                         {ENABLE, ALL, SKINS, FIXES, LOG4J, IME, LWJGL, GAME_WINDOW, WINDOW_TITLE_LABEL, WINDOW_TITLE,
                          WINDOW_ICON_LABEL, WINDOW_ICON, WINDOW_ICON_PICK, LAN_GROUP, LAN_OFFLINE_JOIN, DEBUGGING,
                          DEBUG_LOG});
                for (uint32_t id : SKIN_CONTROLS) {
                    MoveInto(pages.at(PATCH)->GetContent(), {id});
                }
                MoveInto(pages.at(LAUNCHER)->GetContent(),
                         {LOOK, UI_LANGUAGE_LABEL, UI_LANGUAGE, STYLE_LABEL, STYLE, STYLE_HINT, RESTART,
                          MOD_NAMES_LABEL, MOD_NAMES, AVATAR_LABEL, AVATAR, ALLOW_MULTI});
                MoveInto(pages.at(NETWORK_PAGE)->GetContent(),
                         {SOURCES_GROUP, NETWORK_GROUP, SYSTEM_PROXY, OFFLINE_LAUNCH});
                for (const auto& source : DOWNLOAD_SOURCES) {
                    MoveInto(pages.at(NETWORK_PAGE)->GetContent(), {source.label, source.control});
                }
                MoveInto(pages.at(RESET_PAGE)->GetContent(),
                         {DELETION_GROUP, DELETE_MODE_LABEL, DELETE_MODE, DELETE_CONFIRM, RESET_GROUP, RESET_LABEL,
                          RESET_SETTINGS});
                MoveInto(pages.at(FEATURES_PAGE)->GetContent(),
                         {FEATURES_PAGES_GROUP, FEATURES_ACTIONS_GROUP, FEATURES_SECTIONS_GROUP});
                MoveInto(pages.at(JAVA)->GetContent(),
                         {INSTALLED, JAVA_LIST, ADD_JAVA, REMOVE_JAVA, JAVA_FOLDER, JAVA_COUNT, RESCAN,
                          JAVA_DRIVES_BTN, JAVA_FULL_SCAN, JAVA_SCAN_NOTE, JAVA_SCAN_BAR, DOWNLOADS, DOWNLOAD_LIST,
                          MAJOR_LABEL, MAJOR, DOWNLOAD_STATUS, RELOAD, INSTALL});
                MoveInto(pages.at(TOOLS)->GetContent(),
                         {FILE_DOWNLOAD, URL_LABEL, URL, FOLDER_LABEL, FOLDER, PICK_FOLDER, NAME_LABEL, NAME,
                          DOWNLOAD_NOTE, TOOL_PROGRESS_BAR, TOOL_PROGRESS_TEXT, START_DOWNLOAD, OPEN_FOLDER, PCL_GROUP,
                          PCL_NOTE, UNLOCK_PCL, PCL_RESULT});
                MoveInto(pages.at(ABOUT)->GetContent(),
                         {PRODUCT, PRODUCT_VERSION, TAGLINE, UPDATE_STATUS, UPDATE, PROJECT, THANKS, CREDITS});

                fillGame();
                fillPatch();
                fillLauncher();
                fillFeatures();
                fillJava();
                fillTools();
                fillAbout();
                layoutSearchOverlay();
                applyLanguage();
                ready = true;
                lastSection = firstVisibleSection(lastSection);
                showSection(lastSection);
                startRefreshing();
                return true;
            }

        protected:
            void frameResized() override {
                if (!ready) return;
                for (auto& [panelId, scroll] : pages) {
                    auto* panel = FindControl(panelId);
                    scroll->SetBounds(0, 0, panel->GetWidth(), panel->GetHeight());
                }
                if (keyEditor != nullptr) {
                    auto& keysPage = *FindControl(KEYS);
                    keyEditor->SetBounds(15, 46, keysPage.GetWidth() - 30, keysPage.GetHeight() - 58);
                }
                layoutSearchOverlay();
                updateListColumns();
                skinShape = -1;
                toolsShape = -1;
                foldersShape = -1;
                javaScanShape = -1;
                layoutKeys();
                layoutLaunch();
                layoutFolders(lastFoldersScanning, lastFoldersHasFound);
                layoutOptions();
                layoutSkins();
                layoutLauncher();
                layoutFeatures();
                layoutJava(lastJavaScanning);
                layoutTools(lastPclResult, lastToolBusy);
                layoutAbout();
                updateFooter();
            }

            void OnLanguageChanged() override {
                applyLanguage();
            }

            void refresh() override {
                syncFeatureVisibility();
                refreshGame();
                refreshFoldersScan();
                layoutSkins();
                refreshLauncher();
                refreshFeatures();
                if (FindControl(JAVA)->IsVisible()) {
                    refreshJava();
                }
                refreshAbout();
                refreshTools();
                if (FindControl(KEYS)->IsVisible() || FindControl(OPTIONS_PAGE)->IsVisible()) refreshSources();
                const int sec = activeSection();
                if (sec >= 0 && sec < SEC_COUNT && SECTION_SPECS[sec].panel != KEYS && !searchActive) {
                    revealFocus(*pages.at(SECTION_SPECS[sec].panel));
                }
            }

            void OnSelection(uint32_t id, int index) override {
                if (id < FIRST_CONTROL) {
                    if (searchActive) {
                        clearSearch();
                    }
                    SectionedForm::OnSelection(id, index);
                    return;
                }
                if (id == SEARCH_RESULTS) {
                    activateSearchRow(index);
                    return;
                }
                if (index < 0) {
                    return;
                }
                for (const auto& source : DOWNLOAD_SOURCES) {
                    if (id == source.control) {
                        if (index < (int) DownloadSources::ORDERS.size()) {
                            DownloadSources::setOrder(source.kind, DownloadSources::ORDERS[index].value);
                        }
                        refresh();
                        return;
                    }
                }
                switch (id) {
                    case GAME_SOURCE:
                    case KEYS_SOURCE:
                        if (index < (int) sharedSources.size()) sharedSource = sharedSources[index];
                        break;
                    case ISOLATION:
                        if (index < (int) Instances::ISOLATION_OPTIONS.size()) {
                            Instances::setIsolation(Instances::ISOLATION_OPTIONS[index].value);
                        }
                        break;
                    case LANGUAGE:
                        if (index < (int) LaunchDefaults::LANGUAGE_OPTIONS.size()) {
                            LaunchDefaults::setLanguage(LaunchDefaults::LANGUAGE_OPTIONS[index].value);
                        }
                        break;
                    case GC:
                        if (index < (int) LaunchDefaults::GC_OPTIONS.size()) {
                            LaunchDefaults::setGc(LaunchDefaults::GC_OPTIONS[index].value);
                        }
                        break;
                    case ASK_AI:
                        AskAi::setChosen(index > 0 && index <= (int) AskAi::services().size()
                                                 ? AskAi::services()[index - 1].key
                                                 : "");
                        break;
                    case SKIN_MODE:
                        if (index < (int) Patches::SKIN_MODES.size()) {
                            Patches::setValue("skin.mode", Patches::SKIN_MODES[index].value);
                        }
                        break;
                    case SKIN_SOURCE:
                        if (index < (int) Patches::SKIN_SOURCES.size()) {
                            Patches::setValue("skin.source", Patches::SKIN_SOURCES[index].value);
                        }
                        break;
                    case UI_LANGUAGE:
                        if (index < (int) Language::OPTIONS.size()) {
                            Language::set(Language::OPTIONS[index].code);
                        }
                        break;
                    case STYLE: UiStyles::set(UiStyles::all()[index].key); break;
                    case MOD_NAMES: ModNames::setOriginal(index == 1); break;
                    case AVATAR:
                        if (index < (int) Avatars::STYLE_OPTIONS.size()) {
                            Avatars::setStyle(Avatars::STYLE_OPTIONS[index].value);
                        }
                        break;
                    case DELETE_MODE:
                        Deletion::setMode(index == 1 ? Deletion::Mode::Permanent : Deletion::Mode::Recycle);
                        break;
                    case MAJOR:
                        if (index < (int) shownMajors.size()) {
                            javaMajor = shownMajors[index];
                            Control<exui::ListView>(DOWNLOAD_LIST).SetSelectedRow(-1);
                        }
                        break;
                }
                refresh();
            }

            void OnAction(uint32_t id) override {
                if (id < FIRST_CONTROL) {
                    SectionedForm::OnAction(id);
                    return;
                }
                if (id >= FEATURE_CHECKS &&
                    id < static_cast<uint32_t>(FEATURE_CHECKS) + static_cast<uint32_t>(Features::FEATURE_COUNT)) {
                    const auto feature = static_cast<Features::Feature>(id - FEATURE_CHECKS);
                    if (!Features::locked(feature)) {
                        Features::setHidden(feature, !Checked(id));
                        syncFeatureVisibility();
                    }
                    refresh();
                    return;
                }
                switch (id) {
                    case REFRESH: Instances::refresh(); break;
                    case MANAGE:
                    case OPEN_WORKBENCH: showInstances(GetHwnd()); break;
                    case FOLDERS_DRIVES_BTN:
                    case JAVA_DRIVES_BTN: pickDrives(); break;
                    case FOLDERS_SCAN_BTN:
                        if (DiskScan::status().state != DiskScan::State::Running && DiskScan::anySelected()) {
                            DiskScan::start(DiskScan::Kind::Folders);
                        }
                        break;
                    case FOLDERS_ADD_FOUND: addSelectedFoundFolder(); break;
                    case JAVA_FULL_SCAN:
                        if (DiskScan::status().state != DiskScan::State::Running && DiskScan::anySelected()) {
                            DiskScan::start(DiskScan::Kind::Java);
                        }
                        break;
                    case START_DOWNLOAD:
                    case PICK_FOLDER:
                    case OPEN_FOLDER:
                    case UNLOCK_PCL: toolAction(id); break;
                    case LOGS: LaunchDefaults::setShowLogs(Checked(LOGS)); break;
                    case CRASH_UPLOAD: Crashes::setAutoUpload(Checked(CRASH_UPLOAD)); break;
                    case INHERIT: Instances::setInheritVanilla(Checked(INHERIT)); break;
                    case ALL: Patches::setAll(Checked(ALL)); break;
                    case ALLOW_MULTI:
                        Config::data()["allowMultipleInstances"] = Checked(ALLOW_MULTI);
                        Config::save();
                        Platform::claimLaunches();
                        break;
                    case SYSTEM_PROXY: Network::setSystemProxy(Checked(SYSTEM_PROXY)); break;
                    case OFFLINE_LAUNCH: Network::setOfflineLaunch(Checked(OFFLINE_LAUNCH)); break;
                    case DELETE_CONFIRM: Deletion::setConfirmPermanent(Checked(DELETE_CONFIRM)); break;
                    case RESET_SETTINGS: resetSettings(); return;
                    case SKIN_IMAGE_PICK: pickImage(SKIN_IMAGE, true); break;
                    case CAPE_IMAGE_PICK: pickImage(CAPE_IMAGE, true); break;
                    case WINDOW_ICON_PICK: pickImage(WINDOW_ICON, false); break;
                    case RESTART:
                        if (Services::busy()) break;
                        if (!Platform::restart()) {
                            message(GetHwnd(), I18n::trw("ui.settings.launcher.restart_failed"),
                                    I18n::trw("ui.shell.nav.settings"));
                        } else {
                            CloseWindow(false);
                        }
                        break;
                    case ADD_JAVA:
                        if (std::optional<std::filesystem::path> picked = Platform::pickJava({})) {
                            Catalog::addJava(*picked);
                        }
                        break;
                    case REMOVE_JAVA: removeJava(); break;
                    case JAVA_FOLDER: openJava(); break;
                    case RESCAN: Catalog::refreshJava(); break;
                    case RELOAD: JavaDownloads::refresh(); break;
                    case INSTALL:
                        if (const JavaDownloads::Package* package = selectedPackage()) {
                            if (JavaDownloads::state(package->folder) == JavaDownloads::State::Running) {
                                cancelJavaDownload(*package);
                            } else {
                                JavaDownloads::install(*package);
                            }
                        }
                        break;
                    case UPDATE:
                        if (!Updates::enabled()) break;
                        if (Updates::state() == Updates::State::Available) {
                            Updates::openDownload();
                        } else {
                            Updates::check(false, false);
                        }
                        break;
                    default:
                        for (const Flag& flag : FLAGS) {
                            if (flag.id == id) {
                                Patches::setFlag(flag.key, Checked(id));
                            }
                        }
                        break;
                }
                refresh();
            }

            void sectionShown(int index) override {
                lastSection = index;
                if (FindControl(ABOUT)->IsVisible() && Updates::enabled() &&
                    Updates::state() != Updates::State::Checking) {
                    Updates::check(false, false);
                }
                refresh();
            }

        private:
            struct SearchHit {
                int section = -1;
                std::wstring label;
                std::wstring sectionName;
            };

            struct AboutLink {
                uint32_t nameId = 0;
                uint32_t valueId = 0;
                const About::Link* link = nullptr;
                bool valueOpens = false;
            };

            KeyBindPanel* keyEditor = nullptr;
            GameOptionsPanel* gameOptions = nullptr;
            int gameOptionsHeight = -1;
            std::vector<std::string> sharedSources;
            std::string sharedSource;

            int skinShape = -1;
            int toolsShape = -1;
            int foldersShape = -1;
            int javaScanShape = -1;
            bool lastPclResult = false;
            bool lastToolBusy = false;
            bool lastFoldersScanning = false;
            bool lastFoldersHasFound = false;
            bool lastJavaScanning = false;
            int updateButtonWidth = 0;
            bool ready = false;
            bool javaDownloadsLoaded = false;
            bool cancelling = false;
            bool searchActive = false;
            std::map<uint32_t, exui::ScrollPanel*> pages;
            Rows shownJava, shownDownloads, shownFoundFolders;
            std::vector<std::string> javaKeys, downloadKeys, foundFolderKeys;
            std::vector<int> shownMajors;
            std::vector<AboutLink> projectLinks, thanksLinks, creditLinks;
            std::vector<SearchHit> searchHits;

            LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp) override {
                if (msg == WM_KEYDOWN) {
                    const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                    if (wp == 'F' && ctrl) {
                        SetFocusedWidget(FindControl(SEARCH_BOX));
                        Control<exui::EditBox>(SEARCH_BOX).SelectAll();
                        return 0;
                    }
                    if (wp == VK_ESCAPE && searchActive) {
                        clearSearch();
                        return 0;
                    }
                    if (wp == VK_RETURN && GetFocusedWidget() == FindControl(SEARCH_BOX) && searchActive) {
                        if (!searchHits.empty() && searchHits.front().section >= 0) {
                            activateSearchRow(0);
                            return 0;
                        }
                    }
                }
                if (!searchActive && keyEditor && keyEditor->HandleInput(msg, wp, lp)) return 0;
                return SectionedForm::HandleMessage(msg, wp, lp);
            }

            static bool sectionEnabled(int index) {
                if (index < 0 || index >= SEC_COUNT) return false;
                const Features::Feature f = SECTION_SPECS[index].feature;
                return f == Features::FEATURE_COUNT || Features::enabled(f);
            }

            static int firstVisibleSection(int preferred) {
                if (sectionEnabled(preferred)) return preferred;
                for (int i = 0; i < SEC_COUNT; ++i) {
                    if (sectionEnabled(i)) return i;
                }
                return SEC_ABOUT;
            }

            void syncFeatureVisibility() {
                for (int i = 0; i < SEC_COUNT; ++i) {
                    setSectionVisible(i, sectionEnabled(i));
                }
                const bool showVersions = Features::enabled(Features::VERSIONS);
                if (auto* btn = FindControl(OPEN_WORKBENCH); btn && btn->IsVisible() != showVersions) {
                    btn->SetVisible(showVersions);
                    updateFooter();
                }
                if (auto* manage = FindControl(MANAGE); manage && manage->IsVisible() != showVersions) {
                    manage->SetVisible(showVersions);
                }
            }

            void updateFooter() {
                std::vector<exui::Layout> actions;
                if (Features::enabled(Features::VERSIONS)) {
                    actions.push_back(cell(OPEN_WORKBENCH, buttonWidthFor(OPEN_WORKBENCH, 96)));
                }
                actions.push_back(exui::Layout::Row({}));
                setFooterActions(std::move(actions));
            }

            void layoutSearchOverlay() {
                const int w = GetWidth();
                const int h = GetHeight();
                const int searchW = std::clamp(w / 4, 190, 250);
                FindControl(SEARCH_BOX)->SetBounds(w - 15 - searchW, 36, searchW, 28);

                const int left = 13 + 194 + 3;
                const int panelW = std::max(120, w - 15 - left);
                const int panelH = std::max(120, h - 55 - 75);
                auto& list = Control<exui::ListView>(SEARCH_RESULTS);
                list.SetBounds(left, 75, panelW, panelH);
                const int innerW = std::max(200, panelW - 22);
                const int secW = std::clamp(innerW / 3, 130, 210);
                list.SetColumnWidth(0, std::max(120, innerW - secW));
                list.SetColumnWidth(1, secW);
            }

            void clearSearch() {
                if (!Text(SEARCH_BOX).empty()) {
                    Control<exui::EditBox>(SEARCH_BOX).SetText(L"");
                }
                searchActive = false;
                searchHits.clear();
                FindControl(SEARCH_RESULTS)->SetVisible(false);
                const int sec = activeSection();
                if (sec >= 0 && sec < SEC_COUNT) {
                    FindControl(SECTION_SPECS[sec].panel)->SetVisible(true);
                }
            }

            void updateSearch() {
                const std::string query = trimmed(Text(SEARCH_BOX));
                if (query.empty()) {
                    searchActive = false;
                    searchHits.clear();
                    FindControl(SEARCH_RESULTS)->SetVisible(false);
                    const int sec = activeSection();
                    if (sec >= 0 && sec < SEC_COUNT) {
                        FindControl(SECTION_SPECS[sec].panel)->SetVisible(true);
                    }
                    return;
                }

                auto matches = [&](std::string_view text) { return !text.empty() && blb::icontains(text, query); };

                searchHits.clear();
                auto addUnique = [&](int section, const std::wstring& label, const std::wstring& secName) {
                    for (const auto& existing : searchHits) {
                        if (existing.section == section && existing.label == label) return;
                    }
                    searchHits.push_back({section, label, secName});
                };

                for (int s = 0; s < SEC_COUNT; ++s) {
                    if (!sectionEnabled(s)) continue;
                    const std::string_view secUtf8 = I18n::tr(SECTION_SPECS[s].nameKey);
                    const std::wstring secW = I18n::utf8_to_wide(secUtf8);
                    bool sectionHit = matches(secUtf8);
                    for (const SearchEntry& entry : SEARCH_ENTRIES) {
                        if (entry.section != s) continue;
                        const std::string labelUtf8 = entry.labelKey ? std::string(I18n::tr(entry.labelKey)) : std::string();
                        const std::string kwUtf8 = entry.keywordKey ? std::string(I18n::tr(entry.keywordKey)) : std::string();
                        const std::string extra = entry.extraKeywords ? std::string(entry.extraKeywords) : std::string();
                        if (entry.labelKey == nullptr) {
                            if (matches(kwUtf8) || matches(extra)) {
                                sectionHit = true;
                            }
                        } else if (matches(labelUtf8) || matches(kwUtf8) || matches(extra)) {
                            addUnique(s, Platform::widen(labelUtf8), secW);
                        }
                    }
                    if (sectionHit) {
                        addUnique(s, secW, secW);
                    }
                    if (s == SEC_OPTIONS) {
                        for (const GameOptions::OptionSpec& opt : GameOptions::OPTIONS) {
                            const std::string_view optUtf8 = I18n::tr(opt.label);
                            if (matches(optUtf8)) {
                                addUnique(s, I18n::utf8_to_wide(optUtf8), secW);
                            }
                        }
                    } else if (s == SEC_FEATURES) {
                        for (const Features::Info& info : Features::all()) {
                            const std::string_view featUtf8 = I18n::tr(info.label);
                            if (matches(featUtf8)) {
                                addUnique(s, I18n::utf8_to_wide(featUtf8), secW);
                            }
                        }
                    }
                }

                auto& list = Control<exui::ListView>(SEARCH_RESULTS);
                list.ClearRows();
                if (searchHits.empty()) {
                    list.InsertRow({I18n::trwf("ui.settings.screen.no_results", query), L""});
                } else {
                    for (const auto& hit : searchHits) {
                        list.InsertRow({hit.label, hit.sectionName});
                    }
                }
                list.SetSelectedRow(-1);
                searchActive = true;
                for (const SectionSpec& spec : SECTION_SPECS) {
                    FindControl(spec.panel)->SetVisible(false);
                }
                list.SetVisible(true);
            }

            void activateSearchRow(int row) {
                if (!searchActive || row < 0 || row >= (int) searchHits.size()) return;
                const int target = searchHits[row].section;
                if (target < 0 || target >= SEC_COUNT) return;
                clearSearch();
                showSection(target);
            }

            void pickDrives() {
                DrivePickerDialog dialog;
                if (dialog.create(GetHwnd())) {
                    runModal(dialog);
                }
                refreshFoldersScan();
                if (FindControl(JAVA)->IsVisible()) {
                    refreshInstalledJava();
                }
            }

            void addSelectedFoundFolder() {
                const std::string key = selectedKey(Control<exui::ListView>(FOLDERS_FOUND_LIST), foundFolderKeys);
                if (key.empty()) return;
                const std::filesystem::path folder = blb::path_from_utf8(key);
                if (sourceAdded(folder)) return;
                const std::string problem = Instances::addFolder(folder);
                if (!problem.empty()) {
                    Instances::notify(problem, true);
                }
                refreshFoldersScan();
            }

            void cancelJavaDownload(const JavaDownloads::Package& package) {
                const std::filesystem::path expectedFolder = JavaDownloads::root() / blb::path_from_utf8(package.folder);
                for (const Transfers::Task& task : Transfers::list()) {
                    if (task.kind == Transfers::Kind::Java && task.state == Transfers::State::Running &&
                        task.folder == expectedFolder) {
                        Transfers::cancel(task.id);
                        return;
                    }
                }
            }

            void resetSettings() {
                if (Services::busy()) return;
                const std::wstring title = I18n::trw("ui.settings.launcher.reset_launcher_options");
                if (message(GetHwnd(), I18n::trw("ui.exui.settings.reset_confirm_body"), title,
                            exui::MsgBoxButtons::OkCancel,
                            {I18n::trw("common.cancel"), I18n::trw("ui.settings.launcher.reset_and_restart")}) != 0)
                    return;
                if (!GetHwnd()) return;
                if (Services::busy()) {
                    message(GetHwnd(), I18n::trw("ui.exui.settings.reset_busy"), title);
                    return;
                }
                if (!Config::reset()) {
                    message(GetHwnd(), I18n::trw("ui.settings.launcher.reset_save_failed"), title);
                    return;
                }
                if (!Platform::restart()) {
                    message(GetHwnd(), I18n::trw("ui.exui.settings.reset_restart_failed"), title);
                }
                CloseWindow();
            }

            void refreshSources() {
                std::vector<std::wstring> labels;
                sharedSources.clear();
                for (const auto& source : Instances::sources()) {
                    sharedSources.push_back(source.key);
                    labels.push_back(Platform::widen(source.label));
                }
                if (std::find(sharedSources.begin(), sharedSources.end(), sharedSource) == sharedSources.end()) {
                    const auto* entry = Instances::find(Instances::selected());
                    const auto* source = Instances::installSource(entry ? entry->source : "");
                    sharedSource = source ? source->key : "";
                }
                auto at = std::find(sharedSources.begin(), sharedSources.end(), sharedSource);
                UpdateOptions(KEYS_SOURCE, labels, at == sharedSources.end() ? -1 : (int) (at - sharedSources.begin()));
                UpdateOptions(GAME_SOURCE, labels, at == sharedSources.end() ? -1 : (int) (at - sharedSources.begin()));
                auto file = GameOptions::sharedFile(sharedSource);
                keyEditor->SetFile(file);
                keyEditor->Refresh();
                gameOptions->SetVisible(!file.empty());
                gameOptions->SetFile(std::move(file));
                gameOptions->Refresh();
                int height = gameOptions->IsVisible() ? gameOptions->PreferredHeight() : 0;
                if (height != gameOptionsHeight) {
                    gameOptionsHeight = height;
                    layoutOptions();
                }
            }

            int textWidth(uint32_t id) const {
                const exui::Widget* widget = FindControl(id);
                return widget ? (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*widget)) : 0;
            }

            int captionWidth(uint32_t fontSampleId, const std::wstring& sample) const {
                const exui::Widget* widget = FindControl(fontSampleId);
                if (!widget || sample.empty()) return 0;
                exui::Label probe(0, 0, 0, 0, sample);
                probe.SetFont(widget->GetFontFamily(), widget->GetFontSize(), widget->GetFontStyle());
                return (int) std::ceil(exui::widget_detail::UnboundedTextWidth(probe));
            }

            int labelWidthFor(std::initializer_list<uint32_t> ids, int minWidth = 95, int maxWidth = 220) const {
                int width = minWidth;
                for (uint32_t id : ids) {
                    width = std::max(width, textWidth(id) + 10);
                }
                return std::min(width, maxWidth);
            }

            int buttonWidthFor(uint32_t id, int minWidth = 80) const {
                return std::max(minWidth, textWidth(id) + 24);
            }

            exui::Layout field(uint32_t id, int width, int height = 26) {
                return cell(id, width, height, exui::Layout::Align::Start);
            }

            exui::Layout setting(uint32_t label, std::vector<exui::Layout> fields, int labelWidth = 95) {
                return row(label, std::move(fields), 30, labelWidth, exui::Layout::Align::Center);
            }

            exui::Layout toggle(uint32_t id, int width = 270) {
                return exui::Layout::Row({field(id, width)}, 0, 30);
            }

            exui::Layout formGroup(uint32_t id, std::vector<exui::Layout> rows) {
                return group(id, std::move(rows), {20, 25, 20, 15}, 5);
            }

            exui::Layout patchGroup(uint32_t id, std::vector<exui::Layout> rows) {
                return group(id, std::move(rows), {15, 25, 15, 15}, 5);
            }

            void setPageLayout(uint32_t id, exui::Layout layout) {
                pages.at(id)->SetContentLayout(std::move(layout), {15, 10, 3, 10});
            }

            void updateListColumns() {
                const int panelW = std::max(460, pages.at(JAVA)->GetWidth() - 62);
                auto& javas = Control<exui::ListView>(JAVA_LIST);
                const int cType = 45;
                const int cArch = 55;
                const int cSrc = 84;
                const int rem = std::max(240, panelW - cType - cArch - cSrc);
                const int cName = std::clamp(rem * 46 / 100, 160, 280);
                javas.SetColumnWidth(0, cName);
                javas.SetColumnWidth(1, cType);
                javas.SetColumnWidth(2, cArch);
                javas.SetColumnWidth(3, std::max(120, rem - cName));
                javas.SetColumnWidth(4, cSrc);

                auto& downloads = Control<exui::ListView>(DOWNLOAD_LIST);
                const int dSize = 76;
                const int dStatus = 110;
                const int dRem = std::max(240, panelW - dSize - dStatus);
                const int dVer = std::clamp(dRem * 38 / 100, 120, 210);
                downloads.SetColumnWidth(0, std::max(150, dRem - dVer));
                downloads.SetColumnWidth(1, dVer);
                downloads.SetColumnWidth(2, dSize);
                downloads.SetColumnWidth(3, dStatus);

                auto& found = Control<exui::ListView>(FOLDERS_FOUND_LIST);
                const int fStatus = 90;
                found.SetColumnWidth(0, std::max(200, panelW - fStatus));
                found.SetColumnWidth(1, fStatus);
            }

            void layoutKeys() {
                auto& keysPage = *FindControl(KEYS);
                int labelWidth = labelWidthFor({KEYS_SOURCE_LABEL}, 70, 160);
                row(KEYS_SOURCE_LABEL, {cell(KEYS_SOURCE)}, 28, labelWidth)
                        .Apply({15, 10, keysPage.GetWidth() - 30, 28});
            }

            void layoutLaunch() {
                using exui::Layout;
                int lw = labelWidthFor(
                        {LANGUAGE_LABEL, GC_LABEL, JVM_LABEL, GAME_ARGS_LABEL, ASK_AI_LABEL, PRE_LAUNCH_LABEL}, 95,
                        190);
                setPageLayout(GAME,
                              Layout::Column({formGroup(LAUNCH,
                                                        {
                                                                setting(LANGUAGE_LABEL, {field(LANGUAGE, 200, 28)}, lw),
                                                                setting(GC_LABEL, {field(GC, 220, 28)}, lw),
                                                                setting(JVM_LABEL, {field(JVM, 0)}, lw),
                                                                setting(GAME_ARGS_LABEL, {field(GAME_ARGS, 0)}, lw),
                                                                toggle(LOGS, 300),
                                                                toggle(CRASH_UPLOAD, 300),
                                                                setting(ASK_AI_LABEL, {field(ASK_AI, 200, 28)}, lw),
                                                                setting(PRE_LAUNCH_LABEL, {field(PRE_LAUNCH, 0)}, lw),
                                                        })},
                                             15));
            }

            void layoutFolders(bool scanning, bool hasFound) {
                lastFoldersScanning = scanning;
                lastFoldersHasFound = hasFound;
                const int shape = (scanning ? 1 : 0) | (hasFound ? 2 : 0);
                if (shape == foldersShape) return;
                foldersShape = shape;

                FindControl(FOLDERS_SCAN_BAR)->SetVisible(scanning);
                FindControl(FOLDERS_FOUND_LIST)->SetVisible(hasFound);
                FindControl(FOLDERS_ADD_FOUND)->SetVisible(hasFound);

                using exui::Layout;
                int lw = labelWidthFor({ISOLATION_LABEL, COUNT_LABEL}, 95, 190);
                int refreshW = buttonWidthFor(REFRESH, 80);
                int manageW = buttonWidthFor(MANAGE, 90);
                int drivesW = std::clamp(buttonWidthFor(FOLDERS_DRIVES_BTN, 110), 110, 180);
                int scanW = buttonWidthFor(FOLDERS_SCAN_BTN, 96);
                int addW = buttonWidthFor(FOLDERS_ADD_FOUND, 84);

                std::vector<Layout> scanRows;
                scanRows.push_back(Layout::Row(
                        {cell(FOLDERS_DRIVES_BTN, drivesW), cell(FOLDERS_SCAN_BTN, scanW), cell(FOLDERS_SCAN_NOTE, 0, 26)},
                        8, 28));
                if (scanning) {
                    scanRows.push_back(cell(FOLDERS_SCAN_BAR, 14));
                }
                if (hasFound) {
                    scanRows.push_back(cell(FOLDERS_FOUND_LIST, 130));
                    scanRows.push_back(Layout::Row({Layout::Row({}), cell(FOLDERS_ADD_FOUND, addW)}, 8, 28));
                }

                setPageLayout(
                        FOLDERS_PAGE,
                        Layout::Column({formGroup(INSTANCES,
                                                  {
                                                          setting(ISOLATION_LABEL, {field(ISOLATION, 210, 28)}, lw),
                                                          toggle(INHERIT, 300),
                                                          setting(COUNT_LABEL,
                                                                  {cell(COUNT, 110, 26),
                                                                   Layout::Row(
                                                                           {cell(REFRESH, refreshW),
                                                                            cell(MANAGE, manageW)},
                                                                           10, refreshW + 10 + manageW)},
                                                                  lw),
                                                  }),
                                        formGroup(SCAN_GROUP, std::move(scanRows))},
                                       15));
            }

            void layoutOptions() {
                using exui::Layout;
                int lw = labelWidthFor({GAME_SOURCE_LABEL}, 95, 160);
                std::vector<Layout> rows{setting(GAME_SOURCE_LABEL, {field(GAME_SOURCE, 300, 28)}, lw)};
                if (gameOptionsHeight > 0) rows.push_back(cell(GAME_OPTIONS_PANEL, gameOptionsHeight));
                setPageLayout(OPTIONS_PAGE, Layout::Column({formGroup(GAME_OPTIONS_GROUP, std::move(rows))}, 15));
            }

            void layoutLauncher() {
                using exui::Layout;
                int lookLw = labelWidthFor({UI_LANGUAGE_LABEL, STYLE_LABEL, MOD_NAMES_LABEL, AVATAR_LABEL}, 95, 160);
                int restartW = buttonWidthFor(RESTART, 90);
                setPageLayout(
                        LAUNCHER,
                        Layout::Column(
                                {group(LOOK,
                                       {
                                               setting(UI_LANGUAGE_LABEL, {field(UI_LANGUAGE, 200, 28)}, lookLw),
                                               row(STYLE_LABEL,
                                                   {
                                                           Layout::Column(
                                                                   {Layout::Inset(
                                                                           Layout::Row({field(STYLE, 175, 28)}, 0, 28),
                                                                           {0, 2, 0, 4})},
                                                                   0, 180),
                                                           cell(STYLE_HINT, 0, 26),
                                                           field(RESTART, restartW, 30),
                                                   },
                                                   34, lookLw, Layout::Align::Center),
                                               setting(MOD_NAMES_LABEL, {field(MOD_NAMES, 200, 28)}, lookLw),
                                               setting(AVATAR_LABEL, {field(AVATAR, 200, 28)}, lookLw),
                                               toggle(ALLOW_MULTI, 320),
                                       },
                                       {20, 23, 20, 18})},
                                15));

                int srcLw = labelWidthFor(
                        {SOURCE_MINECRAFT_LABEL, SOURCE_ASSETS_LABEL, SOURCE_MODRINTH_LABEL, SOURCE_CURSEFORGE_LABEL},
                        95, 160);
                std::vector<Layout> sources;
                for (const auto& source : DOWNLOAD_SOURCES)
                    sources.push_back(setting(source.label, {field(source.control, 200, 28)}, srcLw));
                setPageLayout(NETWORK_PAGE,
                              Layout::Column({formGroup(SOURCES_GROUP, std::move(sources)),
                                              formGroup(NETWORK_GROUP, {toggle(SYSTEM_PROXY), toggle(OFFLINE_LAUNCH)})},
                                             15));

                int delLw = labelWidthFor({DELETE_MODE_LABEL}, 95, 180);
                int resetW = buttonWidthFor(RESET_SETTINGS, 110);
                setPageLayout(RESET_PAGE,
                              Layout::Column(
                                      {formGroup(DELETION_GROUP,
                                                 {
                                                         setting(DELETE_MODE_LABEL, {field(DELETE_MODE, 210, 28)}, delLw),
                                                         toggle(DELETE_CONFIRM, 300),
                                                 }),
                                       formGroup(RESET_GROUP,
                                                 {Layout::Row({cell(RESET_LABEL), cell(RESET_SETTINGS, resetW)},
                                                              10, 30)})},
                                      15));
            }

            void fillFeatures() {
                for (const Features::Info& info : Features::all()) {
                    const uint32_t cid = FEATURE_CHECKS + static_cast<uint32_t>(info.id);
                    AddControl({cid, ControlKind::Check, {}});
                    MoveInto(pages.at(FEATURES_PAGE)->GetContent(), {cid});
                }
            }

            void layoutFeatures() {
                using exui::Layout;
                std::vector<uint32_t> grouped[3];
                for (const Features::Info& info : Features::all()) {
                    if (info.group >= 0 && info.group < 3) {
                        grouped[info.group].push_back(FEATURE_CHECKS + static_cast<uint32_t>(info.id));
                    }
                }
                const uint32_t groupIds[3] = {FEATURES_PAGES_GROUP, FEATURES_ACTIONS_GROUP, FEATURES_SECTIONS_GROUP};
                std::vector<Layout> groups;
                for (int g = 0; g < 3; ++g) {
                    std::vector<Layout> rows;
                    const auto& ids = grouped[g];
                    for (size_t i = 0; i < ids.size(); i += 2) {
                        if (i + 1 < ids.size()) {
                            rows.push_back(Layout::Row({cell(ids[i], 0, 26), cell(ids[i + 1], 0, 26)}, 12, 28));
                        } else {
                            rows.push_back(Layout::Row({cell(ids[i], 0, 26), Layout::Row({})}, 12, 28));
                        }
                    }
                    groups.push_back(formGroup(groupIds[g], std::move(rows)));
                }
                setPageLayout(FEATURES_PAGE, Layout::Column(std::move(groups), 12));
            }

            void refreshFeatures() {
                for (const Features::Info& info : Features::all()) {
                    const uint32_t cid = FEATURE_CHECKS + static_cast<uint32_t>(info.id);
                    const bool locked = Features::locked(info.id);
                    const std::wstring text = locked
                            ? I18n::trwf("common.paren_note", I18n::tr(info.label),
                                         I18n::tr("ui.settings.launcher.locked"))
                            : I18n::trw(info.label);
                    UpdateText(cid, text);
                    SetChecked(cid, !Features::hidden(info.id));
                    if (auto* ctrl = FindControl(cid); ctrl && ctrl->IsEnabled() == locked) {
                        ctrl->SetEnabled(!locked);
                    }
                }
            }

            void fillTools() {
                for (uint32_t id : {DOWNLOAD_NOTE, TOOL_PROGRESS_TEXT, PCL_NOTE, PCL_RESULT})
                    Control<exui::Label>(id).SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                Control<exui::Label>(PCL_RESULT).SetMultiline(true);
                FindControl(TOOL_PROGRESS_TEXT)->SetTextColor(MUTED);
                Control<exui::ProgressBar>(TOOL_PROGRESS_BAR).SetRange(0, 1000);
                if (!downloadInput.initialized) {
                    downloadInput.initialized = true;
                    downloadInput.folder = blb::path_to_utf8(Platform::exeDirectory());
                    if (CustomDownload::busy()) {
                        const auto& task = CustomDownload::status();
                        downloadInput.url = task.url;
                        downloadInput.folder = blb::path_to_utf8(task.target.parent_path());
                        downloadInput.name = blb::path_to_utf8(task.target.filename());
                    }
                }
                bindDownload(URL, downloadInput.url);
                bindDownload(FOLDER, downloadInput.folder);
                bindDownload(NAME, downloadInput.name);
            }

            void layoutTools(bool pclResult, bool busy) {
                lastPclResult = pclResult;
                lastToolBusy = busy;
                const int shape = (pclResult ? 1 : 0) | (busy ? 2 : 0);
                if (shape == toolsShape) return;
                toolsShape = shape;
                using exui::Layout;
                FindControl(PCL_RESULT)->SetVisible(pclResult);
                FindControl(TOOL_PROGRESS_BAR)->SetVisible(busy);
                FindControl(TOOL_PROGRESS_TEXT)->SetVisible(busy);
                int lw = labelWidthFor({URL_LABEL, FOLDER_LABEL, NAME_LABEL}, 95, 160);
                int pickW = buttonWidthFor(PICK_FOLDER, 88);
                int startW = std::max(
                        {100, captionWidth(START_DOWNLOAD, I18n::trw("ui.settings.toolbox.start_download")) + 24,
                         captionWidth(START_DOWNLOAD, I18n::trw("ui.settings.toolbox.cancel_download")) + 24,
                         captionWidth(START_DOWNLOAD, I18n::trw("common.cancelling")) + 24});
                int openW = buttonWidthFor(OPEN_FOLDER, 100);
                int unlockW = buttonWidthFor(UNLOCK_PCL, 120);
                std::vector<Layout> download{
                        setting(URL_LABEL, {cell(URL)}, lw),
                        setting(FOLDER_LABEL, {cell(FOLDER), cell(PICK_FOLDER, pickW)}, lw),
                        setting(NAME_LABEL, {cell(NAME)}, lw),
                        cell(DOWNLOAD_NOTE, 24),
                };
                if (busy) {
                    download.push_back(cell(TOOL_PROGRESS_BAR, 14));
                    download.push_back(cell(TOOL_PROGRESS_TEXT, 20));
                }
                download.push_back(
                        Layout::Row({Layout::Column({}, 0), cell(START_DOWNLOAD, startW), cell(OPEN_FOLDER, openW)}, 10,
                                    30));
                std::vector<Layout> pcl{Layout::Row({cell(PCL_NOTE), cell(UNLOCK_PCL, unlockW)}, 10, 30)};
                if (pclResult) pcl.push_back(cell(PCL_RESULT, 32));
                setPageLayout(TOOLS,
                              Layout::Column({formGroup(FILE_DOWNLOAD, std::move(download)),
                                              formGroup(PCL_GROUP, std::move(pcl))},
                                             15));
            }

            void refreshTools() {
                const auto& st = CustomDownload::status();
                const bool running = CustomDownload::busy();
                if (!running) cancelling = false;
                for (uint32_t id : {URL, FOLDER, NAME, PICK_FOLDER}) FindControl(id)->SetEnabled(!running);
                UpdateText(START_DOWNLOAD,
                           I18n::trw(!running     ? I18n::key("ui.settings.toolbox.start_download")
                                     : cancelling ? I18n::key("common.cancelling")
                                                  : I18n::key("ui.settings.toolbox.cancel_download")));
                FindControl(START_DOWNLOAD)->SetEnabled(running ? !cancelling : !trimmed(Text(URL)).empty());
                FindControl(OPEN_FOLDER)->SetEnabled(!trimmed(Text(FOLDER)).empty());

                if (running) {
                    auto& bar = Control<exui::ProgressBar>(TOOL_PROGRESS_BAR);
                    const bool known = st.state == CustomDownload::State::Running && st.total > 0;
                    bar.SetIndeterminate(!known);
                    if (known) {
                        const int pos = static_cast<int>(
                                std::clamp<double>(static_cast<double>(st.done) * 1000.0 / static_cast<double>(st.total),
                                                   0.0, 1000.0));
                        bar.SetPosition(pos);
                    }
                    std::string progressLine;
                    if (known) {
                        const int pct = static_cast<int>(
                                std::clamp<double>(static_cast<double>(st.done) * 100.0 / static_cast<double>(st.total),
                                                   0.0, 100.0));
                        progressLine = std::to_string(pct) + "%   " + formatBytes(st.done) + " / " +
                                formatBytes(st.total);
                    } else if (st.done > 0) {
                        progressLine = formatBytes(st.done);
                    } else {
                        progressLine = std::string(I18n::tr("common.loading"));
                    }
                    if (const std::string spd = formatSpeed(st.speed); !spd.empty()) {
                        progressLine += "   " + spd;
                    }
                    UpdateText(TOOL_PROGRESS_TEXT, Platform::widen(progressLine));
                }

                const auto& pcl = PclThemes::status();
                std::wstring result = pcl.state == PclThemes::State::Done
                        ? I18n::trw("system.pcl_themes.unlocked")
                        : pcl.state == PclThemes::State::Failed
                        ? I18n::trwf("system.pcl_themes.unlock_failed", pcl.error)
                        : std::wstring();
                UpdateText(PCL_RESULT, result);
                FindControl(PCL_RESULT)->SetTooltipText(result);
                layoutTools(!result.empty(), running);
            }

            void toolAction(uint32_t id) {
                if (id == START_DOWNLOAD) {
                    if (CustomDownload::busy()) {
                        CustomDownload::cancel();
                        cancelling = true;
                    } else {
                        beginDownload();
                    }
                } else if (id == PICK_FOLDER && !CustomDownload::busy()) {
                    std::string folder = trimmed(Text(FOLDER));
                    auto picked = Platform::pickFolder(folder.empty() ? Platform::exeDirectory()
                                                                      : blb::path_from_utf8(folder));
                    if (picked && !CustomDownload::busy()) SetText(FOLDER, picked->wstring());
                } else if (id == OPEN_FOLDER) {
                    std::error_code error;
                    auto folder = blb::path_from_utf8(trimmed(Text(FOLDER)));
                    if (!std::filesystem::is_directory(folder, error) || !Platform::open(folder))
                        message(GetHwnd(), I18n::trw("ui.exui.settings.tools.open_folder_failed"),
                                I18n::trw("ui.settings.toolbox.section_custom_download"));
                } else if (id == UNLOCK_PCL) {
                    PclThemes::unlock();
                }
            }

            void bindDownload(uint32_t id, std::string& value) {
                SetText(id, Platform::widen(value));
                Control<exui::EditBox>(id).OnTextChanged = [this, &value](const std::wstring& text) {
                    value = Platform::narrow(text);
                    refreshTools();
                };
            }

            void beginDownload() {
                std::string url = trimmed(Text(URL)), folder = trimmed(Text(FOLDER)), name = trimmed(Text(NAME));
                CustomDownload::Prepared prepared = CustomDownload::prepare(url, folder, name);
                if (!prepared.ok) {
                    message(GetHwnd(), I18n::trwf("ui.instances.delete.note_sentence", prepared.error),
                            I18n::trw("ui.settings.toolbox.section_custom_download"));
                    return;
                }
                if (prepared.exists) {
                    if (message(GetHwnd(),
                                I18n::trwf("ui.exui.settings.tools.overwrite_confirm_body",
                                           blb::path_to_utf8(prepared.target)),
                                I18n::trw("ui.exui.settings.tools.overwrite_title"), exui::MsgBoxButtons::OkCancel,
                                {I18n::trw("common.cancel"), I18n::trw("common.overwrite")}) != 0)
                        return;
                }
                if (!CustomDownload::busy()) CustomDownload::start(url, prepared.target);
            }

            void layoutJava(bool scanning) {
                lastJavaScanning = scanning;
                const int shape = scanning ? 1 : 0;
                if (shape == javaScanShape) return;
                javaScanShape = shape;
                FindControl(JAVA_SCAN_BAR)->SetVisible(scanning);

                using exui::Layout;
                const int availH = std::max(440, pages.at(JAVA)->GetHeight());
                const int listH = std::clamp((availH - (scanning ? 225 : 205)) / 2, 130, 260);
                int addW = buttonWidthFor(ADD_JAVA, 72);
                int removeW = buttonWidthFor(REMOVE_JAVA, 72);
                int folderW = buttonWidthFor(JAVA_FOLDER, 80);
                int rescanW = buttonWidthFor(RESCAN, 90);
                int drivesW = std::clamp(buttonWidthFor(JAVA_DRIVES_BTN, 110), 110, 180);
                int fullScanW = buttonWidthFor(JAVA_FULL_SCAN, 96);
                int majorLabelW = labelWidthFor({MAJOR_LABEL}, 40, 90);
                int reloadW = buttonWidthFor(RELOAD, 90);
                int installW = std::max({80, captionWidth(INSTALL, I18n::trw("common.install")) + 24,
                                         captionWidth(INSTALL, I18n::trw("common.cancel")) + 24});

                std::vector<Layout> installedRows{
                        cell(JAVA_LIST, listH),
                        Layout::Row({cell(ADD_JAVA, addW), cell(REMOVE_JAVA, removeW), cell(JAVA_FOLDER, folderW),
                                     cell(JAVA_COUNT, 0, 26), cell(RESCAN, rescanW)},
                                    5, 28),
                        Layout::Row({cell(JAVA_DRIVES_BTN, drivesW), cell(JAVA_FULL_SCAN, fullScanW),
                                     cell(JAVA_SCAN_NOTE, 0, 26)},
                                    6, 28),
                };
                if (scanning) {
                    installedRows.push_back(cell(JAVA_SCAN_BAR, 14));
                }

                setPageLayout(JAVA, Layout::Column({
                        group(INSTALLED, std::move(installedRows), {15, 23, 15, 8}, 6),
                        group(DOWNLOADS, {
                                cell(DOWNLOAD_LIST, listH),
                                Layout::Row({cell(MAJOR_LABEL, majorLabelW, 26), cell(MAJOR, 125),
                                             cell(DOWNLOAD_STATUS, 0, 26), cell(RELOAD, reloadW),
                                             cell(INSTALL, installW)},
                                            6, 28),
                        }, {15, 23, 15, 8}, 6),
                }, 10));
            }

            void text(uint32_t id, const std::string& value, std::function<void(const std::string&)> apply) {
                auto& edit = Control<exui::EditBox>(id);
                edit.SetText(Platform::widen(value));
                edit.OnTextChanged = [apply](const std::wstring& typed) { apply(trimmed(typed)); };
            }

            void fillGame() {
                SetChecked(INHERIT, Instances::inheritVanilla());
                text(JVM, LaunchDefaults::jvmArgs(), LaunchDefaults::setJvmArgs);
                text(GAME_ARGS, LaunchDefaults::gameArgs(), LaunchDefaults::setGameArgs);
                text(PRE_LAUNCH, LaunchDefaults::preLaunch(), LaunchDefaults::setPreLaunch);
                SetChecked(LOGS, LaunchDefaults::showLogs());
                SetChecked(CRASH_UPLOAD, Crashes::autoUpload());

                Control<exui::Label>(FOLDERS_SCAN_NOTE).SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                FindControl(FOLDERS_SCAN_NOTE)->SetTextColor(MUTED);
                Control<exui::ProgressBar>(FOLDERS_SCAN_BAR).SetRange(0, 1000);
                auto& foundList = Control<exui::ListView>(FOLDERS_FOUND_LIST);
                foundList.InsertColumn(L"", 480);
                foundList.InsertColumn(L"", 90);
                foundList.OnDoubleClick = [this](int) { addSelectedFoundFolder(); };
            }

            void refreshGame() {
                const size_t count = Instances::list().size();
                UpdateText(COUNT,
                           Instances::loading()
                                   ? I18n::trw("common.loading")
                                   : I18n::trwf(count == 1 ? I18n::key("ui.downloads.instance.count_one")
                                                           : I18n::key("ui.downloads.instance.count_other"),
                                                count));
                FindControl(REFRESH)->SetEnabled(!Instances::loading());
                SetChecked(CRASH_UPLOAD, Crashes::autoUpload());
            }

            void refreshFoldersScan() {
                const DiskScan::Status& scan = DiskScan::status();
                const bool anyRunning = scan.state == DiskScan::State::Running;
                const bool scanning = anyRunning && scan.kind == DiskScan::Kind::Folders;
                const std::wstring drivesText = driveSummaryText();
                if (Text(FOLDERS_DRIVES_BTN) != drivesText) {
                    UpdateText(FOLDERS_DRIVES_BTN, drivesText);
                    foldersShape = -1;
                }
                FindControl(FOLDERS_DRIVES_BTN)->SetEnabled(!anyRunning && !DiskScan::drives().empty());
                FindControl(FOLDERS_SCAN_BTN)->SetEnabled(!anyRunning && DiskScan::anySelected());

                std::wstring note;
                Gdiplus::ARGB noteColor = MUTED;
                if (scanning) {
                    note = Platform::widen(scan.step);
                    auto& bar = Control<exui::ProgressBar>(FOLDERS_SCAN_BAR);
                    bar.SetIndeterminate(scan.waiting);
                    if (!scan.waiting) {
                        bar.SetPosition(static_cast<int>(std::clamp(scan.progress, 0.0f, 1.0f) * 1000.0f));
                    }
                } else if (scan.state == DiskScan::State::Failed && scan.kind == DiskScan::Kind::Folders) {
                    note = Platform::widen(scan.error);
                    noteColor = 0xD2C00000;
                } else if (scan.state == DiskScan::State::Done && scan.kind == DiskScan::Kind::Folders) {
                    note = I18n::trwf("common.found_count", scan.folders.size());
                } else {
                    note = I18n::trw("ui.settings.game.scan.admin_required");
                }
                UpdateText(FOLDERS_SCAN_NOTE, note);
                FindControl(FOLDERS_SCAN_NOTE)->SetTextColor(noteColor);
                FindControl(FOLDERS_SCAN_NOTE)->SetTooltipText(note);

                const bool hasFound = !scan.folders.empty();
                if (hasFound) {
                    Rows rows;
                    std::vector<std::string> keys;
                    rows.reserve(scan.folders.size());
                    keys.reserve(scan.folders.size());
                    for (const std::filesystem::path& folder : scan.folders) {
                        const bool added = sourceAdded(folder);
                        rows.push_back({Platform::widen(Platform::display(folder)),
                                        added ? I18n::trw("ui.settings.game.folders.added") : std::wstring()});
                        keys.push_back(blb::path_to_utf8(folder));
                    }
                    fill(Control<exui::ListView>(FOLDERS_FOUND_LIST), shownFoundFolders, foundFolderKeys,
                         std::move(rows), std::move(keys));
                    const std::string picked = selectedKey(Control<exui::ListView>(FOLDERS_FOUND_LIST), foundFolderKeys);
                    const bool canAdd = !picked.empty() && !sourceAdded(blb::path_from_utf8(picked));
                    FindControl(FOLDERS_ADD_FOUND)->SetEnabled(canAdd);
                }
                layoutFolders(scanning, hasFound);
            }

            void fillPatch() {
                SetChecked(ALL, Patches::all());
                for (const Flag& flag : FLAGS) {
                    SetChecked(flag.id, Patches::flag(flag.key));
                }
                for (const Value& value : VALUES) {
                    const char* key = value.key;
                    text(value.id, Patches::value(key),
                         [key](const std::string& typed) { Patches::setValue(key, typed); });
                }
            }

            void layoutSkins() {
                using exui::Layout;
                bool custom = Patches::flag("skin.authlib");
                std::string source = Patches::value("skin.source");
                int shape = !custom ? 0 : source == "custom" ? 1 : source == "littleskin" ? 2 : 3;
                if (shape == skinShape) return;
                skinShape = shape;
                for (uint32_t id : SKIN_CONTROLS) FindControl(id)->SetVisible(false);
                int pickW = std::max({50, buttonWidthFor(SKIN_IMAGE_PICK, 50), buttonWidthFor(CAPE_IMAGE_PICK, 50),
                                      buttonWidthFor(WINDOW_ICON_PICK, 50)});
                int leftLw = 75;
                if (custom) {
                    leftLw = labelWidthFor({SKIN_MODE_LABEL, SKIN_SOURCE_LABEL}, 75, 125);
                    if (shape == 1) {
                        leftLw = std::max(leftLw, labelWidthFor({SKIN_IMAGE_LABEL, CAPE_IMAGE_LABEL}, 75, 125));
                    } else if (shape == 3) {
                        leftLw = std::max(leftLw, labelWidthFor({PLAYER_LABEL}, 75, 125));
                    }
                }
                int rightLw = labelWidthFor({WINDOW_TITLE_LABEL, WINDOW_ICON_LABEL}, 75, 115);
                std::vector<Layout> rows{toggle(SKIN_LEGACY, 0), toggle(SKIN_AUTHLIB, 0)};
                if (custom) {
                    rows.push_back(setting(SKIN_MODE_LABEL, {field(SKIN_MODE, 0, 28)}, leftLw));
                    rows.push_back(setting(SKIN_SOURCE_LABEL, {field(SKIN_SOURCE, 0, 28)}, leftLw));
                    if (shape == 1) {
                        rows.push_back(
                                setting(SKIN_IMAGE_LABEL, {field(SKIN_IMAGE, 0), field(SKIN_IMAGE_PICK, pickW)}, leftLw));
                        rows.push_back(
                                setting(CAPE_IMAGE_LABEL, {field(CAPE_IMAGE, 0), field(CAPE_IMAGE_PICK, pickW)}, leftLw));
                    } else if (shape == 3) {
                        rows.push_back(setting(PLAYER_LABEL, {field(PLAYER, 0)}, leftLw));
                    }
                    rows.push_back(toggle(SKIN_TRUSTED, 0));
                }
                for (const Layout& item : rows) item.SetVisible(true);
                const int leftColW = std::max(330, (pages.at(PATCH)->GetWidth() - 42) / 2);
                setPageLayout(PATCH, Layout::Row({
                        Layout::Column({patchGroup(ENABLE, {toggle(ALL, 0)}), patchGroup(SKINS, std::move(rows))}, 15,
                                       leftColW),
                        Layout::Column({
                                patchGroup(FIXES, {toggle(LOG4J, 0), toggle(IME, 0), toggle(LWJGL, 0)}),
                                patchGroup(GAME_WINDOW, {
                                        setting(WINDOW_TITLE_LABEL, {field(WINDOW_TITLE, 0)}, rightLw),
                                        setting(WINDOW_ICON_LABEL,
                                                {field(WINDOW_ICON, 0), field(WINDOW_ICON_PICK, pickW)}, rightLw),
                                }),
                                patchGroup(LAN_GROUP, {toggle(LAN_OFFLINE_JOIN, 0)}),
                                patchGroup(DEBUGGING, {toggle(DEBUG_LOG, 0)}),
                        }, 15, 0),
                }, 12));
            }

            void pickImage(uint32_t id, bool png) {
                if (auto picked = Patches::pickImage(trimmed(Text(id)), png, Platform::exeDirectory())) {
                    SetText(id, picked->wstring());
                }
            }

            void applyLanguage() {
                std::vector<std::pair<std::wstring, std::wstring>> sectionLabels;
                sectionLabels.reserve(SEC_COUNT);
                for (const SectionSpec& spec : SECTION_SPECS) {
                    sectionLabels.emplace_back(I18n::trw(spec.nameKey), L"");
                }
                retranslateFrame(I18n::trw("ui.shell.nav.settings"), L"", sectionLabels,
                                 I18n::trw("common.close_action"));

                for (const ControlCaption& item : CONTROL_CAPTIONS) {
                    UpdateText(item.id, I18n::trw(item.key));
                }
                Control<exui::EditBox>(SEARCH_BOX).SetPlaceholder(I18n::trw("ui.settings.screen.search_hint"));
                updateFooter();
                FindControl(PRODUCT)->SetFont(exui::DisplayFontFamily(), 22, Gdiplus::FontStyleBold);
                FindControl(DOWNLOAD_NOTE)->SetTooltipText(Text(DOWNLOAD_NOTE));
                FindControl(PCL_NOTE)->SetTooltipText(Text(PCL_NOTE));

                auto& foundList = Control<exui::ListView>(FOLDERS_FOUND_LIST);
                foundList.SetColumnTitle(0, I18n::trw("ui.exui.settings.java.col_location"));
                foundList.SetColumnTitle(1, I18n::trw("common.status"));

                auto& javas = Control<exui::ListView>(JAVA_LIST);
                javas.SetColumnTitle(0, I18n::trw("common.name"));
                javas.SetColumnTitle(1, I18n::trw("common.type"));
                javas.SetColumnTitle(2, I18n::trw("ui.exui.settings.java.col_arch"));
                javas.SetColumnTitle(3, I18n::trw("ui.exui.settings.java.col_location"));
                javas.SetColumnTitle(4, I18n::trw("common.source"));
                auto& downloads = Control<exui::ListView>(DOWNLOAD_LIST);
                downloads.SetColumnTitle(0, I18n::trw("common.name"));
                downloads.SetColumnTitle(1, I18n::trw("common.version"));
                downloads.SetColumnTitle(2, I18n::trw("common.size"));
                downloads.SetColumnTitle(3, I18n::trw("common.status"));

                std::vector<std::wstring> languageLabels;
                languageLabels.reserve(Language::OPTIONS.size());
                const std::string configured = Language::setting();
                int selectedLanguage = 0;
                for (int i = 0; i < (int) Language::OPTIONS.size(); i++) {
                    languageLabels.push_back(I18n::trw(Language::OPTIONS[i].labelKey));
                    if (configured == Language::OPTIONS[i].code) {
                        selectedLanguage = i;
                    }
                }
                UpdateOptions(UI_LANGUAGE, languageLabels, selectedLanguage);
                std::vector<std::wstring> styleOptions;
                int selectedStyle = 0;
                const auto& styles = UiStyles::all();
                for (int i = 0; i < (int) styles.size(); i++) {
                    styleOptions.push_back(I18n::trw(styles[i].label));
                    selectedStyle = &styles[i] == &UiStyles::current() ? i : selectedStyle;
                }
                UpdateOptions(STYLE, styleOptions, selectedStyle);
                UpdateOptions(MOD_NAMES,
                              {I18n::trw("ui.settings.launcher.mod_names_chinese"),
                               I18n::trw("ui.settings.launcher.mod_names_original")},
                              ModNames::original() ? 1 : 0);
                UpdateOptions(AVATAR, optionLabels(Avatars::STYLE_OPTIONS),
                              optionIndex(Avatars::STYLE_OPTIONS, Avatars::style()));
                UpdateOptions(DELETE_MODE,
                              {I18n::trw("common.move_to_recycle_bin"),
                               I18n::trw("ui.settings.launcher.delete_permanent")},
                              Deletion::mode() == Deletion::Mode::Permanent ? 1 : 0);
                UpdateOptions(ISOLATION, optionLabels(Instances::ISOLATION_OPTIONS),
                              optionIndex(Instances::ISOLATION_OPTIONS, Instances::isolation()));
                UpdateOptions(LANGUAGE, optionLabels(LaunchDefaults::LANGUAGE_OPTIONS),
                              optionIndex(LaunchDefaults::LANGUAGE_OPTIONS, LaunchDefaults::language()));
                UpdateOptions(GC, optionLabels(LaunchDefaults::GC_OPTIONS),
                              optionIndex(LaunchDefaults::GC_OPTIONS, LaunchDefaults::gc()));
                std::vector<std::wstring> aiOptions = {I18n::trw("ui.settings.game.launch.ask_every_time")};
                int selectedAi = 0;
                for (const AskAi::Service& service : AskAi::services()) {
                    aiOptions.push_back(Platform::widen(service.name));
                    if (service.key == AskAi::chosen()) {
                        selectedAi = (int) aiOptions.size() - 1;
                    }
                }
                UpdateOptions(ASK_AI, aiOptions, selectedAi);
                UpdateOptions(SKIN_MODE, optionLabels(Patches::SKIN_MODES),
                              optionIndex(Patches::SKIN_MODES, Patches::value("skin.mode")));
                UpdateOptions(SKIN_SOURCE, optionLabels(Patches::SKIN_SOURCES),
                              optionIndex(Patches::SKIN_SOURCES, Patches::value("skin.source")));

                skinShape = -1;
                toolsShape = -1;
                foldersShape = -1;
                javaScanShape = -1;
                shownJava.clear();
                shownDownloads.clear();
                shownFoundFolders.clear();
                shownMajors.clear();

                if (keyEditor != nullptr) {
                    keyEditor->applyLanguage();
                }
                updateListColumns();
                layoutKeys();
                layoutLaunch();
                layoutFolders(lastFoldersScanning, lastFoldersHasFound);
                if (gameOptions != nullptr) {
                    gameOptions->applyLanguage();
                }
                layoutOptions();
                layoutSkins();
                layoutLauncher();
                layoutFeatures();
                layoutJava(lastJavaScanning);
                layoutAbout();

                refreshGame();
                refreshFoldersScan();
                refreshLauncher();
                refreshFeatures();
                refreshInstalledJava();
                if (ready && (FindControl(JAVA)->IsVisible() || javaDownloadsLoaded)) {
                    refreshJavaDownloads();
                }
                refreshTools();
                refreshAbout();
                if (ready) {
                    refreshSources();
                }
                if (searchActive) {
                    updateSearch();
                }
                InvalidateBackground();
            }

            void fillLauncher() {
                Control<exui::Label>(STYLE_HINT).SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                SetChecked(ALLOW_MULTI, Config::data().value("allowMultipleInstances", true));
                SetChecked(SYSTEM_PROXY, Network::systemProxy());
                SetChecked(OFFLINE_LAUNCH, Network::offlineLaunch());
                SetChecked(DELETE_CONFIRM, Deletion::confirmPermanent());
                FindControl(RESET_SETTINGS)->SetTextColor(0xD2C00000);
            }

            void refreshLauncher() {
                bool pending = &UiStyles::current() != &UiStyles::running();
                bool busy = Services::busy();
                std::wstring hint = !pending ? std::wstring()
                                             : I18n::trw(busy ? I18n::key("ui.settings.launcher.restart_busy")
                                                              : I18n::key("ui.settings.launcher.restart_to_apply"));
                UpdateText(STYLE_HINT, hint);
                FindControl(STYLE_HINT)->SetTooltipText(hint);
                FindControl(RESTART)->SetVisible(pending);
                FindControl(RESTART)->SetEnabled(!busy);
                FindControl(RESET_SETTINGS)->SetEnabled(!busy);
                SetChecked(ALLOW_MULTI, Config::data().value("allowMultipleInstances", true));
                SetChecked(SYSTEM_PROXY, Network::systemProxy());
                SetChecked(OFFLINE_LAUNCH, Network::offlineLaunch());
                SetChecked(DELETE_CONFIRM, Deletion::confirmPermanent());
                const std::vector<std::wstring> orderLabels = optionLabels(DownloadSources::ORDERS);
                for (const auto& source : DOWNLOAD_SOURCES) {
                    UpdateOptions(source.control, orderLabels,
                                  optionIndex(DownloadSources::ORDERS, DownloadSources::order(source.kind)));
                }
            }

            void fillJava() {
                auto& javas = Control<exui::ListView>(JAVA_LIST);
                javas.InsertColumn(L"", 220);
                javas.InsertColumn(L"", 45);
                javas.InsertColumn(L"", 55);
                javas.InsertColumn(L"", 200);
                javas.InsertColumn(L"", 80);
                auto& downloads = Control<exui::ListView>(DOWNLOAD_LIST);
                downloads.InsertColumn(L"", 250);
                downloads.InsertColumn(L"", 150);
                downloads.InsertColumn(L"", 80);
                downloads.InsertColumn(L"", 120);
                Control<exui::Label>(JAVA_COUNT)
                        .SetAlignment(Gdiplus::StringAlignmentFar, Gdiplus::StringAlignmentCenter);
                Control<exui::Label>(DOWNLOAD_STATUS).SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                Control<exui::Label>(JAVA_SCAN_NOTE).SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                FindControl(JAVA_SCAN_NOTE)->SetTextColor(MUTED);
                Control<exui::ProgressBar>(JAVA_SCAN_BAR).SetRange(0, 1000);
            }

            void refreshInstalledJava() {
                const Catalog::JavaList& javas = Catalog::java();
                bool finding = javas.status == Catalog::Status::Loading;
                Rows rows;
                std::vector<std::string> keys;
                for (const blb::java::java_installation& java : javas.list) {
                    rows.push_back({Platform::widen(JavaVendors::title(java)), java.jdk ? L"JDK" : L"JRE",
                                    Platform::widen(JavaVendors::archLabel(java.arch)),
                                    Platform::widen(Platform::display(java.home)),
                                    I18n::trw(Catalog::addedByHand(java.executable)
                                                      ? I18n::key("ui.settings.game.java.added_manually")
                                                      : I18n::key("ui.exui.settings.java.auto_detected"))});
                    keys.push_back(Platform::narrow(java.executable.wstring()));
                }
                if (rows.empty()) {
                    rows.push_back({I18n::trw(finding ? I18n::key("common.searching")
                                                      : I18n::key("ui.exui.settings.java.none_found")),
                                    L"", L"", L"", L""});
                    keys.emplace_back();
                }
                fill(Control<exui::ListView>(JAVA_LIST), shownJava, javaKeys, std::move(rows), std::move(keys));
                UpdateText(JAVA_COUNT,
                           finding && javas.list.empty()
                                   ? I18n::trw("common.searching")
                                   : I18n::trwf("ui.settings.game.java.count", javas.list.size()));
                bool chosen = !selectedKey(Control<exui::ListView>(JAVA_LIST), javaKeys).empty();
                FindControl(REMOVE_JAVA)->SetEnabled(chosen);
                FindControl(JAVA_FOLDER)->SetEnabled(chosen);
                FindControl(RESCAN)->SetEnabled(!finding);

                const DiskScan::Status& scan = DiskScan::status();
                const bool anyRunning = scan.state == DiskScan::State::Running;
                const bool javaScanning = anyRunning && scan.kind == DiskScan::Kind::Java;
                const std::wstring drivesText = driveSummaryText();
                if (Text(JAVA_DRIVES_BTN) != drivesText) {
                    UpdateText(JAVA_DRIVES_BTN, drivesText);
                    javaScanShape = -1;
                }
                FindControl(JAVA_DRIVES_BTN)->SetEnabled(!anyRunning && !DiskScan::drives().empty());
                FindControl(JAVA_FULL_SCAN)->SetEnabled(!anyRunning && DiskScan::anySelected());

                std::wstring note;
                Gdiplus::ARGB noteColor = MUTED;
                if (javaScanning) {
                    note = Platform::widen(scan.step);
                    auto& bar = Control<exui::ProgressBar>(JAVA_SCAN_BAR);
                    bar.SetIndeterminate(scan.waiting);
                    if (!scan.waiting) {
                        bar.SetPosition(static_cast<int>(std::clamp(scan.progress, 0.0f, 1.0f) * 1000.0f));
                    }
                } else if (scan.state == DiskScan::State::Failed && scan.kind == DiskScan::Kind::Java) {
                    note = Platform::widen(scan.error);
                    noteColor = 0xD2C00000;
                } else if (scan.state == DiskScan::State::Done && scan.kind == DiskScan::Kind::Java) {
                    note = I18n::trwf("common.found_count", scan.javas);
                } else {
                    note = I18n::trw("ui.settings.game.scan.admin_required");
                }
                UpdateText(JAVA_SCAN_NOTE, note);
                FindControl(JAVA_SCAN_NOTE)->SetTextColor(noteColor);
                FindControl(JAVA_SCAN_NOTE)->SetTooltipText(note);
                layoutJava(javaScanning);
            }

            void refreshJavaDownloads() {
                javaDownloadsLoaded = true;
                const JavaDownloads::List& list = JavaDownloads::list();
                bool loading = list.status == JavaDownloads::Status::Loading;
                std::vector<int> majors = {0};
                for (const JavaDownloads::Package& package : list.packages) {
                    if (std::find(majors.begin(), majors.end(), package.major) == majors.end()) {
                        majors.push_back(package.major);
                    }
                }
                if (std::find(majors.begin(), majors.end(), javaMajor) == majors.end()) {
                    majors.push_back(javaMajor);
                }
                if (majors != shownMajors) {
                    std::vector<std::wstring> options;
                    options.reserve(majors.size());
                    for (int major : majors) {
                        options.push_back(major == 0 ? I18n::trw("ui.downloads.filter.all_versions")
                                                     : L"Java " + std::to_wstring(major));
                    }
                    UpdateOptions(MAJOR, options,
                                  (int) (std::find(majors.begin(), majors.end(), javaMajor) - majors.begin()));
                    shownMajors = std::move(majors);
                }
                FindControl(MAJOR)->SetEnabled(!loading);

                Rows rows;
                std::vector<std::string> keys;
                const std::wstring previewSuffix = L" " + I18n::trw("ui.downloads.java.preview");
                for (const JavaDownloads::Package& package : list.packages) {
                    if (javaMajor != 0 && package.major != javaMajor) {
                        continue;
                    }
                    std::wstring size = package.archiveSize > 0
                            ? std::to_wstring((package.archiveSize + 500000) / 1000000) + L" MB"
                            : std::wstring();
                    rows.push_back({Platform::widen(JavaDownloads::name(package)),
                                    Platform::widen(package.version) + (package.preview ? previewSuffix : L""), size,
                                    stateOf(package)});
                    keys.push_back(package.folder);
                }
                int count = (int) rows.size();
                if (rows.empty()) {
                    const I18n::key_id noneKey = loading                               ? I18n::key("common.loading")
                            : list.status == JavaDownloads::Status::Failed             ? I18n::key("ui.exui.settings.java.fetch_failed")
                            : list.packages.empty()                                    ? I18n::key("ui.downloads.java.empty")
                                                                                       : I18n::key("ui.downloads.java.none_for_version");
                    rows.push_back({I18n::trw(noneKey), L"", L"", L""});
                    keys.emplace_back();
                }
                fill(Control<exui::ListView>(DOWNLOAD_LIST), shownDownloads, downloadKeys, std::move(rows),
                     std::move(keys));
                std::wstring status = loading ? I18n::trw("ui.downloads.java.loading")
                        : list.status == JavaDownloads::Status::Failed
                        ? I18n::trwf("ui.downloads.java.load_failed", list.error)
                        : I18n::trwf("ui.settings.game.java.count", count);
                if (Text(DOWNLOAD_STATUS) != status) {
                    SetText(DOWNLOAD_STATUS, status);
                    FindControl(DOWNLOAD_STATUS)->SetTooltipText(status);
                }
                FindControl(RELOAD)->SetEnabled(!loading);
                const JavaDownloads::Package* package = selectedPackage();
                const JavaDownloads::State dlState =
                        package != nullptr ? JavaDownloads::state(package->folder) : JavaDownloads::State::None;
                const bool running = package != nullptr && dlState == JavaDownloads::State::Running;
                UpdateText(INSTALL, I18n::trw(running ? I18n::key("common.cancel") : I18n::key("common.install")));
                FindControl(INSTALL)->SetEnabled(
                        running || (package != nullptr && dlState != JavaDownloads::State::Done &&
                                    !JavaDownloads::installed(*package)));
            }

            void refreshJava() {
                refreshInstalledJava();
                refreshJavaDownloads();
            }

            static std::wstring stateOf(const JavaDownloads::Package& package) {
                switch (JavaDownloads::state(package.folder)) {
                    case JavaDownloads::State::Running:
                        return I18n::trwf("ui.exui.settings.java.installing_percent",
                                          (int) std::lround(JavaDownloads::progress(package.folder) * 100));
                    case JavaDownloads::State::Done: return I18n::trw("ui.downloads.status.installed");
                    case JavaDownloads::State::Failed: return I18n::trw("ui.exui.settings.java.install_failed");
                    default:
                        return JavaDownloads::installed(package) ? I18n::trw("ui.downloads.status.installed")
                                                                 : std::wstring();
                }
            }

            const JavaDownloads::Package* selectedPackage() const {
                std::string folder = selectedKey(Control<exui::ListView>(DOWNLOAD_LIST), downloadKeys);
                for (const JavaDownloads::Package& package : JavaDownloads::list().packages) {
                    if (!folder.empty() && package.folder == folder) {
                        return &package;
                    }
                }
                return nullptr;
            }

            void removeJava() {
                const auto& list = Control<exui::ListView>(JAVA_LIST);
                std::string key = selectedKey(list, javaKeys);
                if (key.empty()) {
                    return;
                }
                std::wstring name = shownJava[list.GetSelectedRow()][0];
                if (message(GetHwnd(), I18n::trwf("ui.exui.settings.java.remove_confirm", Platform::narrow(name)),
                            I18n::trw("system.features.java"), exui::MsgBoxButtons::OkCancel,
                            {I18n::trw("common.cancel"), I18n::trw("common.remove")}) == 0) {
                    Catalog::removeJava(Platform::widen(key));
                }
            }

            void openJava() {
                std::filesystem::path executable =
                        Platform::widen(selectedKey(Control<exui::ListView>(JAVA_LIST), javaKeys));
                for (const blb::java::java_installation& java : Catalog::java().list) {
                    if (java.executable == executable) {
                        Platform::open(java.home);
                        return;
                    }
                }
            }

            AboutLink createLink(uint32_t& id, const About::Link& link, bool valueOpens) {
                uint32_t name = id++, value = id++;
                AddControl({.id = name,
                            .kind = valueOpens ? ControlKind::Label : ControlKind::Hyperlink,
                            .bounds = {}});
                AddControl({.id = value,
                            .kind = valueOpens ? ControlKind::Hyperlink : ControlKind::Label,
                            .bounds = {},
                            .textColor = valueOpens ? Gdiplus::ARGB(0xD2000000) : MUTED});
                auto& hyperlink = Control<exui::Hyperlink>(valueOpens ? value : name);
                hyperlink.SetTargetUrl(Platform::widen(link.url));
                hyperlink.SetTooltipText(Platform::widen(link.url));
                MoveInto(pages.at(ABOUT)->GetContent(), {name, value});
                return {name, value, &link, valueOpens};
            }

            void fillAbout() {
                Control<exui::Label>(UPDATE_STATUS)
                        .SetAlignment(Gdiplus::StringAlignmentFar, Gdiplus::StringAlignmentCenter);
                uint32_t id = LINKS;
                for (const About::Link& link : About::PROJECT) projectLinks.push_back(createLink(id, link, true));
                for (const About::Link& link : About::THANKS) thanksLinks.push_back(createLink(id, link, false));
                for (const About::Link& link : About::CREDITS) creditLinks.push_back(createLink(id, link, false));
            }

            void layoutAbout() {
                using exui::Layout;
                auto updateLinks = [this](const std::vector<AboutLink>& items) {
                    for (const AboutLink& item : items) {
                        UpdateText(item.nameId, I18n::trw(item.link->name));
                        UpdateText(item.valueId, I18n::trw(item.link->value));
                    }
                };
                updateLinks(projectLinks);
                updateLinks(thanksLinks);
                updateLinks(creditLinks);

                const int availW = std::max(560, pages.at(ABOUT)->GetWidth() - 48);
                int projectColumn = 75;
                for (const AboutLink& item : projectLinks) {
                    projectColumn = std::max(projectColumn, textWidth(item.nameId) + 12);
                }
                projectColumn = std::min(projectColumn, 110);

                int thanksColumn = 95;
                for (const AboutLink& item : thanksLinks) {
                    thanksColumn = std::max(thanksColumn, textWidth(item.nameId) + 12);
                }
                thanksColumn = std::min(thanksColumn, 130);

                const int halfCol = std::max(260, (availW - 15) / 2 - 20);
                auto linkRow = [this, halfCol](const AboutLink& item, int column) {
                    int linkWidth = textWidth(item.valueOpens ? item.valueId : item.nameId) + 2;
                    Layout label = item.valueOpens ? cell(item.nameId, column - 5)
                                                   : Layout::Row({cell(item.nameId, linkWidth)}, 0, column - 5);
                    return Layout::Row(
                            {std::move(label),
                             cell(item.valueId, item.valueOpens ? linkWidth : std::max(100, halfCol - column))},
                            5, 22);
                };

                std::vector<Layout> project, thanks, left, right;
                for (const AboutLink& item : projectLinks) project.push_back(linkRow(item, projectColumn));
                for (const AboutLink& item : thanksLinks) thanks.push_back(linkRow(item, thanksColumn));
                size_t split = (creditLinks.size() + 1) / 2;
                for (size_t i = 0; i < creditLinks.size(); ++i) {
                    (i < split ? left : right).push_back(linkRow(creditLinks[i], 160));
                }

                const bool updatesOn = Updates::enabled();
                FindControl(UPDATE)->SetVisible(updatesOn);
                FindControl(UPDATE_STATUS)->SetVisible(updatesOn);

                const std::string sampleVersion = Updates::latest().empty() ? std::string("0.0.0") : Updates::latest();
                updateButtonWidth = std::max(
                        {90, captionWidth(UPDATE, I18n::trw("common.check_updates")) + 24,
                         captionWidth(UPDATE, I18n::trw("ui.settings.about.update.checking")) + 24,
                         captionWidth(UPDATE, I18n::trw("ui.settings.about.update.up_to_date")) + 24,
                         captionWidth(UPDATE, I18n::trwf("ui.settings.about.update.download_version", sampleVersion)) +
                                 24,
                         textWidth(UPDATE) + 24});
                int productWidth = textWidth(PRODUCT);
                int versionWidth = textWidth(PRODUCT_VERSION);
                int leftCol = std::max(300, productWidth + 10 + std::max(120, versionWidth));
                if (updatesOn) {
                    leftCol = std::min(leftCol, std::max(260, availW - 10 - updateButtonWidth - 95));
                }
                int statusWidth = std::max(95, availW - leftCol - 10 - updateButtonWidth);
                std::vector<Layout> headingCols{
                        Layout::Column({
                                Layout::Row({field(PRODUCT, productWidth, 36),
                                             cell(PRODUCT_VERSION, std::max(120, versionWidth), 22,
                                                  Layout::Align::End)}, 10, 38),
                                Layout::Inset(Layout::Row({field(TAGLINE, std::min(300, leftCol - 2), 20)}, 0, 20),
                                              {2, 0, 0, 0}),
                        }, 0, leftCol),
                };
                if (updatesOn) {
                    headingCols.push_back(Layout::Inset(
                            Layout::Row({cell(UPDATE_STATUS, statusWidth, 26), cell(UPDATE, updateButtonWidth)}, 10,
                                        30),
                            {0, 7, 0, 21}));
                }
                auto heading = Layout::Inset(Layout::Row(std::move(headingCols), 0), {15, 3, 15, 4});
                setPageLayout(ABOUT, Layout::Column({
                        std::move(heading),
                        Layout::Column({
                                Layout::Row({
                                        Layout::Column({group(PROJECT, std::move(project), {20, 25, 0, 18}, 8)}),
                                        Layout::Column({group(THANKS, std::move(thanks), {20, 25, 0, 18}, 8)}),
                                }, 15, Layout::Auto),
                                Layout::Frame(*FindControl(CREDITS), Layout::Row({
                                        Layout::Column(std::move(left), 8), Layout::Column(std::move(right), 8),
                                }, 35), {20, 27, 0, 12}),
                        }, 15, Layout::Auto),
                }, 0));
            }

            void refreshAbout() {
                const bool updatesOn = Updates::enabled();
                if (FindControl(UPDATE)->IsVisible() != updatesOn) {
                    layoutAbout();
                }
                if (!updatesOn) return;
                Updates::State state = Updates::state();
                std::wstring updateText =
                        state == Updates::State::Available
                                ? I18n::trwf("ui.settings.about.update.download_version", Updates::latest())
                                : I18n::trw(state == Updates::State::Checking
                                                    ? I18n::key("ui.settings.about.update.checking")
                                            : state == Updates::State::Latest
                                                    ? I18n::key("ui.settings.about.update.up_to_date")
                                                    : I18n::key("common.check_updates"));
                UpdateText(UPDATE, updateText);
                if (textWidth(UPDATE) + 24 > updateButtonWidth) {
                    layoutAbout();
                }
                FindControl(UPDATE)->SetEnabled(state != Updates::State::Checking && state != Updates::State::Latest);
                UpdateText(UPDATE_STATUS,
                           state == Updates::State::Failed ? I18n::trw("ui.settings.about.update.failed")
                                                           : std::wstring());
            }
        };
    }

    void showSettings(HWND parent) {
        SettingsWindow window;
        if (window.create(parent)) {
            runModal(window);
        }
    }
}
