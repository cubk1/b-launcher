#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/SettingsWindow.h"
#include "app/instances/Instances.h"
#include "app/downloads/DownloadSources.h"
#include "app/launch/AskAi.h"
#include "app/launch/JavaDownloads.h"
#include "app/launch/JavaVendors.h"
#include "app/launch/GameOptions.h"
#include "app/accounts/Avatars.h"
#include "app/launch/LaunchDefaults.h"
#include "app/launch/Patches.h"
#include "app/system/About.h"
#include "app/system/Catalog.h"
#include "app/system/Config.h"
#include "app/system/CustomDownload.h"
#include "app/system/Language.h"
#include "app/system/Notices.h"
#include "app/system/Network.h"
#include "app/system/PclThemes.h"
#include "app/system/Platform.h"
#include "app/system/Services.h"
#include "app/system/UiStyles.h"
#include "app/system/Updates.h"
#include "ui/exui/Resources.h"
#include "ui/exui/widgets/ComboBox.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ListView.h"
#include "ui/exui/widgets/ScrollPanel.h"
#include "ui/exui/windows/Dialogs.h"
#include "ui/exui/windows/InstancesWindow.h"
#include "ui/exui/windows/KeyBindPanel.h"
#include "ui/exui/windows/GameOptionsPanel.h"

#include <core/base/fs.hpp>
#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace ForgottenMelody {

    namespace {
        namespace blb = b_launcher_base;
        using exui::ControlKind;

        enum : uint32_t {
            // 游戏设置
            GAME = SectionedForm::FIRST_CONTROL,
            OPTIONS_PAGE,
            FOLDERS_PAGE,
            INSTANCES,
            ISOLATION_LABEL,
            ISOLATION,
            INHERIT,
            COUNT_LABEL,
            COUNT,
            REFRESH,
            MANAGE,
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
            ASK_AI_LABEL,
            ASK_AI,
            PRE_LAUNCH_LABEL,
            PRE_LAUNCH,
            GAME_OPTIONS_GROUP,
            GAME_SOURCE_LABEL,
            GAME_SOURCE,
            GAME_OPTIONS_PANEL,
            KEYS,
            KEYS_SOURCE_LABEL,
            KEYS_SOURCE,
            // 补丁
            PATCH,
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
            // 启动器选项
            LAUNCHER,
            NETWORK_PAGE,
            RESET_PAGE,
            LOOK,
            UI_LANGUAGE_LABEL,
            UI_LANGUAGE,
            STYLE_LABEL,
            STYLE,
            STYLE_HINT,
            RESTART,
            AVATAR_LABEL,
            AVATAR,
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
            RESET_GROUP,
            RESET_LABEL,
            RESET_SETTINGS,
            // Java 管理
            JAVA,
            INSTALLED,
            JAVA_LIST,
            ADD_JAVA,
            REMOVE_JAVA,
            JAVA_FOLDER,
            JAVA_COUNT,
            RESCAN,
            DOWNLOADS,
            DOWNLOAD_LIST,
            MAJOR_LABEL,
            MAJOR,
            DOWNLOAD_STATUS,
            RELOAD,
            INSTALL,
            // 工具箱
            TOOLS,
            FILE_DOWNLOAD,
            URL_LABEL,
            URL,
            FOLDER_LABEL,
            FOLDER,
            PICK_FOLDER,
            NAME_LABEL,
            NAME,
            DOWNLOAD_NOTE,
            START_DOWNLOAD,
            OPEN_FOLDER,
            PCL_GROUP,
            PCL_NOTE,
            UNLOCK_PCL,
            PCL_RESULT,
            // 关于
            ABOUT,
            PRODUCT,
            PRODUCT_VERSION,
            TAGLINE,
            UPDATE_STATUS,
            UPDATE,
            PROJECT,
            THANKS,
            CREDITS,
            OPEN_WORKBENCH,
            // The links of 关于 take two ids each from here on.
            LINKS,
        };

        constexpr uint32_t PAGE_IDS[] = {GAME,         OPTIONS_PAGE, KEYS, PATCH, FOLDERS_PAGE, LAUNCHER,
                                         NETWORK_PAGE, RESET_PAGE,   JAVA, TOOLS, ABOUT};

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

        // Every control of 皮肤 that its rows move or hide.
        const uint32_t SKIN_CONTROLS[] = {
                SKIN_LEGACY, SKIN_AUTHLIB,     SKIN_MODE_LABEL, SKIN_MODE,       SKIN_SOURCE_LABEL,
                SKIN_SOURCE, SKIN_IMAGE_LABEL, SKIN_IMAGE,      SKIN_IMAGE_PICK, CAPE_IMAGE_LABEL,
                CAPE_IMAGE,  CAPE_IMAGE_PICK,  PLAYER_LABEL,    PLAYER,          SKIN_TRUSTED,
        };

        // Text that says less than the text around it.
        constexpr Gdiplus::ARGB MUTED = 0x96000000;

        // The section shown last and the Java shown for download, for the rest of the run.
        int lastSection = 0;
        int javaMajor = 21;

        struct DownloadInput {
            std::string url, folder, name;
            bool initialized = false;
        } downloadInput;

        struct SectionSpec {
            I18n::key_id nameKey;
            uint32_t panel;
            I18n::key_id groupKeyId;
            const char* groupKey;
        };
        constexpr SectionSpec SECTION_SPECS[] = {
                {I18n::key("system.features.section_launch"), GAME, I18n::key("ui.settings.screen.group.game"), "game"},
                {I18n::key("system.features.section_options"), OPTIONS_PAGE, I18n::key("ui.settings.screen.group.game"),
                 "game"},
                {I18n::key("system.features.section_keys"), KEYS, I18n::key("ui.settings.screen.group.game"), "game"},
                {I18n::key("system.features.section_patch"), PATCH, I18n::key("ui.settings.screen.group.game"), "game"},
                {I18n::key("system.features.section_folders"), FOLDERS_PAGE, I18n::key("ui.settings.screen.group.game"),
                 "game"},
                {I18n::key("system.features.section_look"), LAUNCHER, I18n::key("ui.settings.screen.group.launcher"),
                 "launcher"},
                {I18n::key("system.features.section_network"), NETWORK_PAGE,
                 I18n::key("ui.settings.screen.group.launcher"), "launcher"},
                {I18n::key("common.reset"), RESET_PAGE, I18n::key("ui.settings.screen.group.launcher"),
                 "launcher"},
                {I18n::key("system.features.java"), JAVA, {}, ""},
                {I18n::key("system.features.toolbox"), TOOLS, {}, ""},
                {I18n::key("ui.settings.screen.tab.about"), ABOUT, {}, ""},
        };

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
                {LAUNCH, I18n::key("system.features.section_launch")},
                {LANGUAGE_LABEL, I18n::key("ui.settings.game.launch.default_language")},
                {GC_LABEL, I18n::key("ui.settings.game.launch.gc")},
                {JVM_LABEL, I18n::key("ui.instances.page.jvm_args")},
                {GAME_ARGS_LABEL, I18n::key("ui.instances.page.game_args")},
                {LOGS, I18n::key("ui.instances.page.show_game_log")},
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
                {AVATAR_LABEL, I18n::key("ui.settings.launcher.account_avatar")},
                {NETWORK_GROUP, I18n::key("ui.settings.launcher.network")},
                {SOURCES_GROUP, I18n::key("ui.settings.launcher.download_sources")},
                {SYSTEM_PROXY, I18n::key("ui.settings.launcher.system_proxy")},
                {OFFLINE_LAUNCH, I18n::key("ui.settings.launcher.offline_launch")},
                {SOURCE_ASSETS_LABEL, I18n::key("downloads.sources.assets")},
                {RESET_GROUP, I18n::key("common.reset")},
                {RESET_LABEL, I18n::key("ui.exui.settings.reset_prompt")},
                {RESET_SETTINGS, I18n::key("ui.settings.launcher.reset_and_restart")},
                // Java Manager
                {INSTALLED, I18n::key("ui.exui.settings.java.installed_group")},
                {ADD_JAVA, I18n::key("common.add")},
                {REMOVE_JAVA, I18n::key("common.remove")},
                {JAVA_FOLDER, I18n::key("common.open_folder")},
                {RESCAN, I18n::key("ui.settings.game.java.rescan")},
                {DOWNLOADS, I18n::key("ui.downloads.java.title")},
                {MAJOR_LABEL, I18n::key("common.version")},
                {RELOAD, I18n::key("ui.downloads.java.refresh")},
                {INSTALL, I18n::key("common.install")},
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

        // The sections of the default interface in the frame of Downloads. Every change applies at once, as in the
        // default interface.
        class SettingsWindow : public SectionedForm {
        public:
            bool create(HWND parent) {
                const exui::ControlSpec CONTROLS[] = {
                        // Game Settings
                        {INSTANCES, ControlKind::Group, {}},
                        {ISOLATION_LABEL, ControlKind::Label, {}},
                        {ISOLATION, ControlKind::Combo, {}},
                        {INHERIT, ControlKind::Check, {}},
                        {COUNT_LABEL, ControlKind::Label, {}},
                        {COUNT, ControlKind::Label, {}},
                        {REFRESH, ControlKind::Button, {}},
                        {MANAGE, ControlKind::Button, {}},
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
                        {AVATAR_LABEL, ControlKind::Label, {}},
                        {AVATAR, ControlKind::Combo, {}},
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
                        {RESET_GROUP, ControlKind::Group, {}},
                        {RESET_LABEL, ControlKind::Label, {}},
                        {RESET_SETTINGS, ControlKind::Button, {}},
                        // Java Manager: the Java found on this computer above, the Java to download below.
                        {INSTALLED, ControlKind::Group, {}},
                        {JAVA_LIST, ControlKind::List, {}},
                        {ADD_JAVA, ControlKind::Button, {}},
                        {REMOVE_JAVA, ControlKind::Button, {}},
                        {JAVA_FOLDER, ControlKind::Button, {}},
                        {JAVA_COUNT, ControlKind::Label, {}},
                        {RESCAN, ControlKind::Button, {}},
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
                        {OPEN_WORKBENCH, ControlKind::Button, {}},
                };
                std::vector<Section> initialSections;
                initialSections.reserve(std::size(SECTION_SPECS));
                for (const SectionSpec& spec : SECTION_SPECS) {
                    initialSections.push_back({I18n::trw(spec.nameKey), spec.panel,
                                               spec.groupKeyId.empty() ? std::wstring() : I18n::trw(spec.groupKeyId),
                                               spec.groupKey});
                }
                Frame frame;
                frame.done = I18n::trw("common.close_action");
                if (!createFrame(parent, I18n::trw("ui.shell.nav.settings"), L"", std::move(initialSections), frame)) {
                    return false;
                }
                AddControls(CONTROLS);
                gameOptions = &static_cast<GameOptionsPanel&>(
                        AddControl(GAME_OPTIONS_PANEL, std::make_shared<GameOptionsPanel>()));
                for (uint32_t id : PAGE_IDS) {
                    if (id == KEYS) continue;
                    auto& panel = *FindControl(id);
                    pages[id] = &panel.Add<exui::ScrollPanel>(0, 0, panel.GetWidth(), panel.GetHeight());
                }
                auto& keysPage = *FindControl(KEYS);
                MoveInto(KEYS, {KEYS_SOURCE_LABEL, KEYS_SOURCE});
                keyEditor = &keysPage.Add<KeyBindPanel>();
                keyEditor->SetBounds(15, 46, keysPage.GetWidth() - 30, keysPage.GetHeight() - 58);
                MoveInto(pages.at(GAME)->GetContent(),
                         {LAUNCH, LANGUAGE_LABEL, LANGUAGE, GC_LABEL, GC, JVM_LABEL, JVM, GAME_ARGS_LABEL, GAME_ARGS,
                          LOGS, ASK_AI_LABEL, ASK_AI, PRE_LAUNCH_LABEL, PRE_LAUNCH});
                MoveInto(pages.at(FOLDERS_PAGE)->GetContent(),
                         {INSTANCES, ISOLATION_LABEL, ISOLATION, INHERIT, COUNT_LABEL, COUNT, REFRESH, MANAGE});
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
                         {LOOK, UI_LANGUAGE_LABEL, UI_LANGUAGE, STYLE_LABEL, STYLE, STYLE_HINT, RESTART, AVATAR_LABEL,
                          AVATAR});
                MoveInto(pages.at(NETWORK_PAGE)->GetContent(),
                         {SOURCES_GROUP, NETWORK_GROUP, SYSTEM_PROXY, OFFLINE_LAUNCH});
                for (const auto& source : DOWNLOAD_SOURCES) {
                    MoveInto(pages.at(NETWORK_PAGE)->GetContent(), {source.label, source.control});
                }
                MoveInto(pages.at(RESET_PAGE)->GetContent(), {RESET_GROUP, RESET_LABEL, RESET_SETTINGS});
                MoveInto(pages.at(JAVA)->GetContent(),
                         {INSTALLED, JAVA_LIST, ADD_JAVA, REMOVE_JAVA, JAVA_FOLDER, JAVA_COUNT, RESCAN, DOWNLOADS,
                          DOWNLOAD_LIST, MAJOR_LABEL, MAJOR, DOWNLOAD_STATUS, RELOAD, INSTALL});
                MoveInto(pages.at(TOOLS)->GetContent(),
                         {FILE_DOWNLOAD, URL_LABEL, URL, FOLDER_LABEL, FOLDER, PICK_FOLDER, NAME_LABEL, NAME,
                          DOWNLOAD_NOTE, START_DOWNLOAD, OPEN_FOLDER, PCL_GROUP, PCL_NOTE, UNLOCK_PCL, PCL_RESULT});
                MoveInto(pages.at(ABOUT)->GetContent(),
                         {PRODUCT, PRODUCT_VERSION, TAGLINE, UPDATE_STATUS, UPDATE, PROJECT, THANKS, CREDITS});
                fillGame();
                fillPatch();
                fillLauncher();
                fillJava();
                fillTools();
                fillAbout();
                applyLanguage();
                ready = true;
                showSection(lastSection);
                startRefreshing();
                return true;
            }

        protected:
            void OnLanguageChanged() override {
                applyLanguage();
            }

            void refresh() override {
                refreshGame();
                layoutSkins();
                refreshLauncher();
                // The list of Java to download is fetched the first time it is asked for.
                if (FindControl(JAVA)->IsVisible()) {
                    refreshJava();
                }
                refreshAbout();
                refreshTools();
                if (FindControl(KEYS)->IsVisible() || FindControl(OPTIONS_PAGE)->IsVisible()) refreshSources();
                if (PAGE_IDS[lastSection] != KEYS) revealFocus(*pages.at(PAGE_IDS[lastSection]));
            }

            void OnSelection(uint32_t id, int index) override {
                if (id < FIRST_CONTROL) {
                    SectionedForm::OnSelection(id, index);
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
                    case AVATAR:
                        if (index < (int) Avatars::STYLE_OPTIONS.size()) {
                            Avatars::setStyle(Avatars::STYLE_OPTIONS[index].value);
                        }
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
                switch (id) {
                    case REFRESH: Instances::refresh(); break;
                    case MANAGE:
                    case OPEN_WORKBENCH: showInstances(GetHwnd()); break;
                    case START_DOWNLOAD:
                    case PICK_FOLDER:
                    case OPEN_FOLDER:
                    case UNLOCK_PCL: toolAction(id); break;
                    case LOGS: LaunchDefaults::setShowLogs(Checked(LOGS)); break;
                    case INHERIT: Instances::setInheritVanilla(Checked(INHERIT)); break;
                    case ALL: Patches::setAll(Checked(ALL)); break;
                    case SYSTEM_PROXY: Network::setSystemProxy(Checked(SYSTEM_PROXY)); break;
                    case OFFLINE_LAUNCH: Network::setOfflineLaunch(Checked(OFFLINE_LAUNCH)); break;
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
                            JavaDownloads::install(*package);
                        }
                        break;
                    case UPDATE:
                        if (Updates::state() == Updates::State::Available) {
                            Updates::openDownload();
                        } else {
                            // A failure shows beside the button rather than as a notice behind the window.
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

            // Like the default interface, 关于 looks for a new version whenever it is opened.
            void sectionShown(int index) override {
                lastSection = index;
                if (FindControl(ABOUT)->IsVisible() && Updates::state() != Updates::State::Checking) {
                    Updates::check(false, false);
                }
                refresh();
            }

        private:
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

            KeyBindPanel* keyEditor = nullptr;
            GameOptionsPanel* gameOptions = nullptr;
            int gameOptionsHeight = -1;
            std::vector<std::string> sharedSources;
            std::string sharedSource;

            LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp) override {
                if (keyEditor && keyEditor->HandleInput(msg, wp, lp)) return 0;
                return SectionedForm::HandleMessage(msg, wp, lp);
            }

            void refreshSources() {
                std::vector<std::wstring> labels;
                sharedSources.clear();
                for (const auto& source : Instances::sources()) {
                    sharedSources.push_back(source.key); labels.push_back(Platform::widen(source.label));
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

            struct AboutLink {
                uint32_t nameId = 0;
                uint32_t valueId = 0;
                const About::Link* link = nullptr;
                bool valueOpens = false;
            };

            // How Skins is laid out now, so that its rows only move when it changes.
            int skinShape = -1;
            int toolsShape = -1;
            int updateButtonWidth = 0;
            bool ready = false;
            bool javaDownloadsLoaded = false;
            bool cancelling = false;
            std::map<uint32_t, exui::ScrollPanel*> pages;
            Rows shownJava, shownDownloads;
            // The executable of each Java shown and the folder of each download; empty for a row saying there is none.
            std::vector<std::string> javaKeys, downloadKeys;
            // The Java versions offered to filter the downloads by, 0 for all of them.
            std::vector<int> shownMajors;
            std::vector<AboutLink> projectLinks, thanksLinks, creditLinks;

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
                // The scroll panel reserves 12 pixels for its bar within the frame's right gutter.
                pages.at(id)->SetContentLayout(std::move(layout), {15, 10, 3, 10});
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
                                                                toggle(LOGS, 270),
                                                                setting(ASK_AI_LABEL, {field(ASK_AI, 200, 28)}, lw),
                                                                setting(PRE_LAUNCH_LABEL, {field(PRE_LAUNCH, 0)}, lw),
                                                        })},
                                             15));
            }

            void layoutFolders() {
                using exui::Layout;
                int lw = labelWidthFor({ISOLATION_LABEL, COUNT_LABEL}, 95, 190);
                int refreshW = buttonWidthFor(REFRESH, 80);
                int manageW = buttonWidthFor(MANAGE, 90);
                setPageLayout(
                        FOLDERS_PAGE,
                        Layout::Column({formGroup(INSTANCES,
                                                  {
                                                          setting(ISOLATION_LABEL, {field(ISOLATION, 210, 28)}, lw),
                                                          toggle(INHERIT, 270),
                                                          setting(COUNT_LABEL,
                                                                  {cell(COUNT, 110, 26),
                                                                   Layout::Row(
                                                                           {cell(REFRESH, refreshW),
                                                                            cell(MANAGE, manageW)},
                                                                           10, refreshW + 10 + manageW)},
                                                                  lw),
                                                  })},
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
                int lookLw = labelWidthFor({UI_LANGUAGE_LABEL, STYLE_LABEL, AVATAR_LABEL}, 95, 160);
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
                                               setting(AVATAR_LABEL, {field(AVATAR, 200, 28)}, lookLw),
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
                int resetW = buttonWidthFor(RESET_SETTINGS, 110);
                setPageLayout(RESET_PAGE,
                              Layout::Column({formGroup(RESET_GROUP,
                                                        {Layout::Row({cell(RESET_LABEL), cell(RESET_SETTINGS, resetW)},
                                                                     10, 30)})},
                                             15));
            }

            void fillTools() {
                for (uint32_t id : {DOWNLOAD_NOTE, PCL_NOTE, PCL_RESULT})
                    Control<exui::Label>(id).SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                Control<exui::Label>(PCL_RESULT).SetMultiline(true);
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

            void layoutTools(bool pclResult) {
                int shape = pclResult ? 1 : 0;
                if (shape == toolsShape) return;
                toolsShape = shape;
                using exui::Layout;
                FindControl(PCL_RESULT)->SetVisible(pclResult);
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
                        Layout::Row({Layout::Column({}, 0), cell(START_DOWNLOAD, startW), cell(OPEN_FOLDER, openW)}, 10,
                                    30),
                };
                std::vector<Layout> pcl{Layout::Row({cell(PCL_NOTE), cell(UNLOCK_PCL, unlockW)}, 10, 30)};
                if (pclResult) pcl.push_back(cell(PCL_RESULT, 32));
                setPageLayout(TOOLS,
                              Layout::Column({formGroup(FILE_DOWNLOAD, std::move(download)),
                                              formGroup(PCL_GROUP, std::move(pcl))},
                                             15));
            }

            void refreshTools() {
                bool running = CustomDownload::busy();
                if (!running) cancelling = false;
                for (uint32_t id : {URL, FOLDER, NAME, PICK_FOLDER}) FindControl(id)->SetEnabled(!running);
                UpdateText(START_DOWNLOAD,
                           I18n::trw(!running     ? I18n::key("ui.settings.toolbox.start_download")
                                     : cancelling ? I18n::key("common.cancelling")
                                                  : I18n::key("ui.settings.toolbox.cancel_download")));
                FindControl(START_DOWNLOAD)->SetEnabled(running ? !cancelling : !trimmed(Text(URL)).empty());
                FindControl(OPEN_FOLDER)->SetEnabled(!trimmed(Text(FOLDER)).empty());
                const auto& pcl = PclThemes::status();
                std::wstring result = pcl.state == PclThemes::State::Done
                        ? I18n::trw("system.pcl_themes.unlocked")
                        : pcl.state == PclThemes::State::Failed
                        ? I18n::trwf("system.pcl_themes.unlock_failed", pcl.error)
                        : std::wstring();
                UpdateText(PCL_RESULT, result);
                FindControl(PCL_RESULT)->SetTooltipText(result);
                layoutTools(!result.empty());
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
                                {I18n::trw("common.cancel"),
                                 I18n::trw("common.overwrite")}) != 0)
                        return;
                }
                if (!CustomDownload::busy()) CustomDownload::start(url, prepared.target);
            }

            void layoutJava() {
                using exui::Layout;
                int addW = buttonWidthFor(ADD_JAVA, 72);
                int removeW = buttonWidthFor(REMOVE_JAVA, 72);
                int folderW = buttonWidthFor(JAVA_FOLDER, 80);
                int rescanW = buttonWidthFor(RESCAN, 90);
                int majorLabelW = labelWidthFor({MAJOR_LABEL}, 40, 90);
                int reloadW = buttonWidthFor(RELOAD, 90);
                int installW = buttonWidthFor(INSTALL, 80);
                setPageLayout(JAVA, Layout::Column({
                        group(INSTALLED, {
                                cell(JAVA_LIST, 150),
                                Layout::Row({
                                        cell(ADD_JAVA, addW),
                                        cell(REMOVE_JAVA, removeW),
                                        cell(JAVA_FOLDER, folderW),
                                        cell(JAVA_COUNT, 0, 26),
                                        cell(RESCAN, rescanW),
                                }, 5, 28),
                        }, {15, 23, 15, 8}, 6),
                        group(DOWNLOADS, {
                                cell(DOWNLOAD_LIST, 150),
                                Layout::Row({
                                        cell(MAJOR_LABEL, majorLabelW, 26),
                                        cell(MAJOR, 125),
                                        cell(DOWNLOAD_STATUS, 0, 26),
                                        cell(RELOAD, reloadW),
                                        cell(INSTALL, installW),
                                }, 6, 28),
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

            // These rows also decide which source-specific controls are visible.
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
                setPageLayout(PATCH, Layout::Row({
                        Layout::Column({patchGroup(ENABLE, {toggle(ALL, 0)}), patchGroup(SKINS, std::move(rows))}, 15,
                                       348),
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

            // Like the default interface: PNG files for the skin and the cape, and the dialog opens where the
            // current file is.
            void pickImage(uint32_t id, bool png) {
                if (auto picked = Patches::pickImage(trimmed(Text(id)), png, Platform::exeDirectory())) {
                    // Saved by the edit box, as if typed.
                    SetText(id, picked->wstring());
                }
            }

            void applyLanguage() {
                std::vector<std::pair<std::wstring, std::wstring>> sectionLabels;
                sectionLabels.reserve(std::size(SECTION_SPECS));
                for (const SectionSpec& spec : SECTION_SPECS) {
                    sectionLabels.emplace_back(I18n::trw(spec.nameKey),
                                               spec.groupKeyId.empty() ? std::wstring() : I18n::trw(spec.groupKeyId));
                }
                retranslateFrame(I18n::trw("ui.shell.nav.settings"), L"", sectionLabels,
                                 I18n::trw("common.close_action"));

                for (const ControlCaption& item : CONTROL_CAPTIONS) {
                    UpdateText(item.id, I18n::trw(item.key));
                }
                setFooterActions({cell(OPEN_WORKBENCH, buttonWidthFor(OPEN_WORKBENCH, 96)), exui::Layout::Row({})});
                FindControl(PRODUCT)->SetFont(exui::DisplayFontFamily(), 22, Gdiplus::FontStyleBold);
                FindControl(DOWNLOAD_NOTE)->SetTooltipText(Text(DOWNLOAD_NOTE));
                FindControl(PCL_NOTE)->SetTooltipText(Text(PCL_NOTE));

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
                UpdateOptions(AVATAR, optionLabels(Avatars::STYLE_OPTIONS),
                              optionIndex(Avatars::STYLE_OPTIONS, Avatars::style()));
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
                shownJava.clear();
                shownDownloads.clear();
                shownMajors.clear();

                if (keyEditor != nullptr) {
                    keyEditor->applyLanguage();
                }
                layoutKeys();
                layoutLaunch();
                layoutFolders();
                if (gameOptions != nullptr) {
                    gameOptions->applyLanguage();
                }
                layoutOptions();
                layoutSkins();
                layoutLauncher();
                layoutJava();
                layoutAbout();

                refreshGame();
                refreshLauncher();
                refreshInstalledJava();
                if (ready && (FindControl(JAVA)->IsVisible() || javaDownloadsLoaded)) {
                    refreshJavaDownloads();
                }
                refreshTools();
                refreshAbout();
                if (ready) {
                    refreshSources();
                }
                InvalidateBackground();
            }

            void fillLauncher() {
                Control<exui::Label>(STYLE_HINT).SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                SetChecked(SYSTEM_PROXY, Network::systemProxy());
                SetChecked(OFFLINE_LAUNCH, Network::offlineLaunch());
                FindControl(RESET_SETTINGS)->SetTextColor(0xD2C00000);
            }

            void refreshLauncher() {
                // A new interface style waits for a restart, which a game, an install or a download would block.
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
                SetChecked(SYSTEM_PROXY, Network::systemProxy());
                SetChecked(OFFLINE_LAUNCH, Network::offlineLaunch());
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
                // The version chosen stays offered while the list loads, or when it has none of it.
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
                FindControl(INSTALL)->SetEnabled(
                        package != nullptr && dlState != JavaDownloads::State::Running &&
                        dlState != JavaDownloads::State::Done && !JavaDownloads::installed(*package));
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

            // The list of Java is found again under the question, so the Java is taken before it.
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

                auto linkRow = [this](const AboutLink& item, int column) {
                    int linkWidth = textWidth(item.valueOpens ? item.valueId : item.nameId) + 2;
                    Layout label = item.valueOpens ? cell(item.nameId, column - 5)
                                                   : Layout::Row({cell(item.nameId, linkWidth)}, 0, column - 5);
                    return Layout::Row(
                            {std::move(label), cell(item.valueId, item.valueOpens ? linkWidth : 295 - column)}, 5, 22);
                };

                std::vector<Layout> project, thanks, left, right;
                for (const AboutLink& item : projectLinks) project.push_back(linkRow(item, projectColumn));
                for (const AboutLink& item : thanksLinks) thanks.push_back(linkRow(item, thanksColumn));
                size_t split = (creditLinks.size() + 1) / 2;
                for (size_t i = 0; i < creditLinks.size(); ++i) {
                    (i < split ? left : right).push_back(linkRow(creditLinks[i], 160));
                }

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
                leftCol = std::min(leftCol, 615 - 10 - updateButtonWidth - 95);
                int statusWidth = std::max(95, 615 - leftCol - 10 - updateButtonWidth);
                auto heading = Layout::Inset(Layout::Row({
                        Layout::Column({
                                Layout::Row({field(PRODUCT, productWidth, 36),
                                             cell(PRODUCT_VERSION, std::max(120, versionWidth), 22,
                                                  Layout::Align::End)}, 10, 38),
                                Layout::Inset(Layout::Row({field(TAGLINE, std::min(300, leftCol - 2), 20)}, 0, 20),
                                              {2, 0, 0, 0}),
                        }, 0, leftCol),
                        Layout::Inset(Layout::Row({cell(UPDATE_STATUS, statusWidth, 26),
                                                   cell(UPDATE, updateButtonWidth)}, 10, 30),
                                      {0, 7, 0, 21}),
                }, 0), {15, 3, 15, 4});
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
