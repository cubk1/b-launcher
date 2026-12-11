#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/VersionSettingsWindow.h"
#include "app/instances/InstanceSettings.h"
#include "app/instances/Instances.h"
#include "app/launch/LaunchDefaults.h"
#include "app/launch/GameOptions.h"
#include "app/launch/Patches.h"
#include "app/system/Catalog.h"
#include "app/system/Platform.h"
#include "ui/exui/widgets/ComboBox.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ScrollPanel.h"
#include "ui/exui/windows/Dialogs.h"
#include "ui/exui/windows/KeyBindPanel.h"
#include "ui/exui/windows/GameOptionsPanel.h"
#include "ui/exui/windows/ExportWindow.h"
#include "ui/exui/windows/LoadersWindow.h"
#include "ui/exui/windows/ModsWindow.h"
#include "ui/exui/windows/ScreenshotsWindow.h"
#include "ui/exui/windows/ShortcutWindow.h"

#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>
#include <core/auth/yggdrasil.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <iterator>
#include <optional>
#include <span>

namespace ForgottenMelody {

    namespace {
        namespace blb = b_launcher_base;
        using exui::ControlKind;
        using Settings = blb::instance::instance_settings;

        enum : uint32_t {
            PAGE = SectionedForm::FIRST_CONTROL,
            SCROLL,
            // 管理
            MANAGE_GROUP,
            MODS,
            LOADERS,
            EXPORT,
            SHORTCUT,
            SCREENSHOTS,
            KEYS,
            // 游戏
            GAME_GROUP,
            DIR_LABEL,
            DIR,
            JAVA_LABEL,
            JAVA,
            VISIBILITY_LABEL,
            VISIBILITY,
            PRIORITY_LABEL,
            PRIORITY,
            LOGS_LABEL,
            LOGS,
            PATCH_LABEL,
            PATCH,
            OPTIONS_LABEL,
            OPTIONS,
            GAME_OPTIONS_GROUP, GAME_OPTIONS_PANEL,
            // 内存
            MEMORY_GROUP,
            AUTO_MEMORY,
            MAX_LABEL,
            MAX,
            MAX_UNIT,
            MAX_HINT,
            // 窗口
            WINDOW_GROUP,
            SIZE_LABEL,
            WIDTH,
            TIMES,
            HEIGHT,
            SIZE_HINT,
            FULLSCREEN,
            // 服务器
            SERVER_GROUP,
            LOGIN_LABEL,
            LOGIN,
            AUTH_LABEL,
            AUTH,
            AUTH_PRESET,
            JOIN_LABEL,
            JOIN,
            // 其他
            OTHER_GROUP,
            NOTES_LABEL,
            NOTES,
            // 高级设置
            COMMANDS_GROUP,
            GAME_ARGS_LABEL,
            GAME_ARGS,
            PRE_LAUNCH_LABEL,
            PRE_LAUNCH,
            WRAPPER_LABEL,
            WRAPPER,
            POST_EXIT_LABEL,
            POST_EXIT,
            JVM_GROUP,
            JVM_LABEL,
            JVM,
            MAIN_CLASS_LABEL,
            MAIN_CLASS,
            MIN_LABEL,
            MIN,
            MIN_UNIT,
            ENVIRONMENT_LABEL,
            ENVIRONMENT,
            COMPATIBILITY_GROUP,
            NO_DEFAULT_JVM_ARGS,
            NO_INTEGRITY_CHECK,
        };

        int optionOf(std::span<const InstanceSettings::Choice> options, const std::string& key) {
            for (size_t i = 0; i < options.size(); i++) {
                if (key == options[i].key) {
                    return (int) i;
                }
            }
            return 0;
        }

        std::vector<std::wstring> optionLabels(std::span<const InstanceSettings::Choice> options) {
            std::vector<std::wstring> out;
            out.reserve(options.size());
            for (const InstanceSettings::Choice& option : options) {
                out.push_back(I18n::trw(option.label));
            }
            return out;
        }

        // A setting left unset follows the default, the first choice; then on or off.
        int tristate(const std::optional<bool>& value) {
            return !value ? 0 : *value ? 1 : 2;
        }

        std::optional<bool> fromTristate(int index) {
            return index == 0 ? std::nullopt : std::optional<bool>(index == 1);
        }

        struct FieldSpec {
            uint32_t id;
            ControlKind kind;
            I18n::key_id caption = {};
        };

        // Controls declare their roles and translation keys here; the grouped layout supplies their bounds.
        constexpr FieldSpec FIELDS[] = {
                // Manage
                {MANAGE_GROUP, ControlKind::Group, I18n::key("ui.instances.page.section_manage")},
                {MODS, ControlKind::Button, I18n::key("ui.instances.page.mods")},
                {LOADERS, ControlKind::Button, I18n::key("ui.instances.page.edit_loaders")},
                {EXPORT, ControlKind::Button, I18n::key("system.platform.dialog.export_modpack")},
                {SHORTCUT, ControlKind::Button, I18n::key("ui.instances.shortcut.title")},
                {SCREENSHOTS, ControlKind::Button, I18n::key("ui.instances.page.screenshots")},
                {KEYS, ControlKind::Button, I18n::key("system.features.section_keys")},
                // Game
                {GAME_GROUP, ControlKind::Group, I18n::key("ui.instances.page.section_game")},
                {DIR_LABEL, ControlKind::Label, I18n::key("ui.instances.page.game_dir")},
                {DIR, ControlKind::Combo},
                {JAVA_LABEL, ControlKind::Label},
                {JAVA, ControlKind::Combo},
                {VISIBILITY_LABEL, ControlKind::Label, I18n::key("ui.instances.page.launcher_visibility")},
                {VISIBILITY, ControlKind::Combo},
                {PRIORITY_LABEL, ControlKind::Label, I18n::key("ui.instances.page.process_priority")},
                {PRIORITY, ControlKind::Combo},
                {LOGS_LABEL, ControlKind::Label, I18n::key("ui.instances.page.show_game_log")},
                {LOGS, ControlKind::Combo},
                {PATCH_LABEL, ControlKind::Label, I18n::key("ui.instances.page.launcher_patch")},
                {PATCH, ControlKind::Combo},
                {OPTIONS_LABEL, ControlKind::Label, I18n::key("ui.instances.page.options_file")},
                {OPTIONS, ControlKind::Edit},
                {GAME_OPTIONS_GROUP, ControlKind::Group, I18n::key("ui.instances.page.section_game_options")},
                // Memory
                {MEMORY_GROUP, ControlKind::Group, I18n::key("launch.crash.detail.memory")},
                {AUTO_MEMORY, ControlKind::Check, I18n::key("ui.instances.page.auto_memory")},
                {MAX_LABEL, ControlKind::Label, I18n::key("ui.instances.page.max_memory")},
                {MAX, ControlKind::Edit},
                {MAX_UNIT, ControlKind::Label},
                {MAX_HINT, ControlKind::Label},
                // Window
                {WINDOW_GROUP, ControlKind::Group, I18n::key("system.features.section_window")},
                {SIZE_LABEL, ControlKind::Label, I18n::key("ui.instances.page.window_size")},
                {WIDTH, ControlKind::Edit},
                {TIMES, ControlKind::Label},
                {HEIGHT, ControlKind::Edit},
                {SIZE_HINT, ControlKind::Label, I18n::key("ui.exui.version.window_size_hint")},
                {FULLSCREEN, ControlKind::Check, I18n::key("ui.instances.page.fullscreen")},
                // Server
                {SERVER_GROUP, ControlKind::Group, I18n::key("ui.settings.server.tab_server")},
                {LOGIN_LABEL, ControlKind::Label, I18n::key("ui.instances.page.login_method")},
                {LOGIN, ControlKind::Combo},
                {AUTH_LABEL, ControlKind::Label},
                {AUTH, ControlKind::Edit},
                {AUTH_PRESET, ControlKind::Button},
                {JOIN_LABEL, ControlKind::Label, I18n::key("ui.instances.page.auto_join_server")},
                {JOIN, ControlKind::Edit},
                // Other
                {OTHER_GROUP, ControlKind::Group, I18n::key("launch.keys.group.other")},
                {NOTES_LABEL, ControlKind::Label, I18n::key("ui.instances.page.notes")},
                {NOTES, ControlKind::Edit},
                // Advanced
                {COMMANDS_GROUP, ControlKind::Group, I18n::key("ui.instances.page.section_commands")},
                {GAME_ARGS_LABEL, ControlKind::Label, I18n::key("ui.instances.page.game_args")},
                {GAME_ARGS, ControlKind::Edit},
                {PRE_LAUNCH_LABEL, ControlKind::Label, I18n::key("ui.settings.game.launch.pre_launch")},
                {PRE_LAUNCH, ControlKind::Edit},
                {WRAPPER_LABEL, ControlKind::Label, I18n::key("ui.instances.page.wrapper")},
                {WRAPPER, ControlKind::Edit},
                {POST_EXIT_LABEL, ControlKind::Label, I18n::key("ui.instances.page.post_exit")},
                {POST_EXIT, ControlKind::Edit},
                {JVM_GROUP, ControlKind::Group, I18n::key("ui.instances.page.section_jvm")},
                {JVM_LABEL, ControlKind::Label, I18n::key("ui.instances.page.jvm_args")},
                {JVM, ControlKind::Edit},
                {MAIN_CLASS_LABEL, ControlKind::Label, I18n::key("ui.instances.page.main_class")},
                {MAIN_CLASS, ControlKind::Edit},
                {MIN_LABEL, ControlKind::Label, I18n::key("ui.instances.page.min_memory")},
                {MIN, ControlKind::Edit},
                {MIN_UNIT, ControlKind::Label},
                {ENVIRONMENT_LABEL, ControlKind::Label, I18n::key("ui.instances.page.env_vars")},
                {ENVIRONMENT, ControlKind::Edit},
                {COMPATIBILITY_GROUP, ControlKind::Group, I18n::key("ui.downloads.project.compatibility")},
                {NO_DEFAULT_JVM_ARGS, ControlKind::Check, I18n::key("ui.instances.page.no_default_jvm_args")},
                {NO_INTEGRITY_CHECK, ControlKind::Check, I18n::key("ui.instances.page.skip_integrity")},
        };

        constexpr uint32_t FORM_LABELS[] = {
                DIR_LABEL,       JAVA_LABEL,       VISIBILITY_LABEL, PRIORITY_LABEL,    LOGS_LABEL,
                PATCH_LABEL,     OPTIONS_LABEL,    MAX_LABEL,        SIZE_LABEL,        LOGIN_LABEL,
                JOIN_LABEL,      NOTES_LABEL,      GAME_ARGS_LABEL,  PRE_LAUNCH_LABEL,  WRAPPER_LABEL,
                POST_EXIT_LABEL, JVM_LABEL,        MAIN_CLASS_LABEL, MIN_LABEL,         ENVIRONMENT_LABEL,
        };

        int measureTextWidth(const exui::Widget& widget, const std::wstring& text) {
            if (text.empty()) return 0;
            Gdiplus::Bitmap scratch(1, 1, PixelFormat32bppPARGB);
            Gdiplus::Graphics g(&scratch);
            auto font = exui::widget_detail::MakeFont(widget, widget.GetFontStyle());
            if (!font) return 0;
            Gdiplus::StringFormat format(Gdiplus::StringFormatFlagsNoWrap);
            format.SetTrimming(Gdiplus::StringTrimmingNone);
            return (int) std::ceil(exui::widget_detail::MeasureText(
                    g, text, *font, Gdiplus::RectF(0, 0, 10000, 100), format).Width);
        }

        // The version settings of the default interface on one page that scrolls, in the frame of the settings.
        // Every change applies at once.
        class VersionSettingsWindow : public SectionedForm {
        public:
            explicit VersionSettingsWindow(std::string instance) : key(std::move(instance)) {}

            bool create(HWND parent) {
                const Instances::Entry* entry = Instances::find(key);
                if (entry == nullptr) {
                    return false;
                }
                SectionedForm::Frame frame;
                frame.width = 640;
                frame.height = 480;
                frame.top = 60;
                frame.bottom = 425;
                frame.listWidth = 0;
                frame.done = I18n::trw("instances.installer.detail_done");
                std::wstring title = I18n::trw("ui.shell.instance.settings");
                if (!createFrame(parent, title, Platform::widen(entry->info.id), {{title, PAGE}}, frame)) {
                    return false;
                }
                const RECT backing = FindControl(PAGE)->GetBounds();
                auto scroll = std::make_shared<exui::ScrollPanel>(
                        backing.left, backing.top, backing.right - backing.left, backing.bottom - backing.top);
                page = scroll.get();
                AddControl(SCROLL, scroll);
                MoveInto(PAGE, {SCROLL});
                for (const FieldSpec& spec : FIELDS) {
                    AddControl({spec.id, spec.kind, {}, L""});
                }
                SetText(JAVA_LABEL, L"Java");
                SetText(MAX_UNIT, L"MB");
                SetText(MIN_UNIT, L"MB");
                SetText(TIMES, L"×");
                Control<exui::Label>(MAX_HINT).SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                Control<exui::Label>(SIZE_HINT).SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                gameOptions = &static_cast<GameOptionsPanel&>(
                        AddControl(GAME_OPTIONS_PANEL, std::make_shared<GameOptionsPanel>()));
                for (const FieldSpec& spec : FIELDS) {
                    MoveInto(page->GetContent(), {spec.id});
                }
                MoveInto(page->GetContent(), {GAME_OPTIONS_PANEL});
                fill(*entry);
                applyLanguage();
                showSection(0);
                startRefreshing();
                return true;
            }

        protected:
            void OnLanguageChanged() override {
                applyLanguage();
                refresh();
            }

            void refresh() override {
                const Instances::Entry* entry = Instances::find(key);
                if (entry == nullptr) {
                    CloseWindow();
                    return;
                }
                const Settings& settings = entry->info.settings;
                const bool loadersLocked = entry->info.loader_edit_locked;
                FindControl(LOADERS)->SetEnabled(!loadersLocked);
                UpdateText(LOADERS,
                           loadersLocked
                                   ? I18n::trwf("common.paren_note", I18n::tr("ui.instances.page.edit_loaders"),
                                                I18n::tr("ui.settings.launcher.locked"))
                                   : I18n::trw("ui.instances.page.edit_loaders"));
                bool automatic = settings.max_memory_mb == 0;
                FindControl(MAX)->SetEnabled(!automatic);
                FindControl(OPTIONS)->SetEnabled(Patches::enabled(settings.patch));
                std::wstring hint = automatic ? I18n::trwf("ui.exui.version.auto_memory_hint", automaticMemory()) : L"";
                UpdateText(MAX_HINT, hint);
                FindControl(MAX_HINT)->SetTooltipText(hint);
                bool server = settings.login == "yggdrasil" || settings.login == "nide8";
                bool nide8 = settings.login == "nide8";
                bool own = GameOptions::ownFile(*entry);
                gameOptions->SetVisible(own);
                gameOptions->SetFile(own ? GameOptions::fileOf(*entry) : std::filesystem::path());
                gameOptions->Refresh();
                int height = own ? gameOptions->PreferredHeight() : 0;
                if (!laidOut || server != withServer || height != optionsHeight) {
                    optionsHeight = height;
                    layout(server);
                }
                revealFocus(*page);
                UpdateText(AUTH_LABEL,
                           I18n::trw(nide8 ? I18n::key("ui.accounts.login.server_id")
                                           : I18n::key("ui.instances.page.auth_server")));
                UpdateText(AUTH_PRESET,
                           I18n::trw(nide8 ? I18n::key("ui.accounts.login.nide8_admin")
                                           : I18n::key("ui.instances.page.use_littleskin")));
                // The Java list may still be loading when the window opens.
                if (javaLabels() != shownJavas) {
                    fillJava(settings);
                }
            }

            void OnSelection(uint32_t id, int index) override {
                if (id < FIRST_CONTROL) {
                    SectionedForm::OnSelection(id, index);
                    return;
                }
                if (index < 0) {
                    return;
                }
                switch (id) {
                    case DIR: edit([index](Settings& s) { s.isolated = fromTristate(index); }); break;
                    case JAVA: chooseJava(index); break;
                    case VISIBILITY:
                        if (index < (int) InstanceSettings::VISIBILITY_OPTIONS.size()) {
                            edit([index](Settings& s) {
                                s.launcher_visibility = InstanceSettings::VISIBILITY_OPTIONS[index].key;
                            });
                        }
                        break;
                    case PRIORITY:
                        if (index < (int) InstanceSettings::PRIORITY_OPTIONS.size()) {
                            edit([index](Settings& s) {
                                s.process_priority = InstanceSettings::PRIORITY_OPTIONS[index].key;
                            });
                        }
                        break;
                    case LOGS: edit([index](Settings& s) { s.show_logs = fromTristate(index); }); break;
                    case PATCH: edit([index](Settings& s) { s.patch = fromTristate(index); }); break;
                    case LOGIN:
                        if (index < (int) InstanceSettings::LOGIN_OPTIONS.size()) {
                            edit([index](Settings& s) { s.login = InstanceSettings::LOGIN_OPTIONS[index].key; });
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
                    case MODS: showMods(GetHwnd(), key); break;
                    case SHORTCUT: showShortcut(GetHwnd(), key); break;
                    case LOADERS: showLoaders(GetHwnd(), key); break;
                    case EXPORT: showExport(GetHwnd(), key); break;
                    case SCREENSHOTS: showScreenshots(GetHwnd(), key); break;
                    case KEYS: showKeyBinds(GetHwnd(), key); break;
                    case AUTO_MEMORY: {
                        uint32_t memory = Checked(AUTO_MEMORY) ? 0 : automaticMemory();
                        edit([memory](Settings& s) { s.max_memory_mb = memory; });
                        SetText(MAX, memory != 0 ? std::to_wstring(memory) : L"");
                        break;
                    }
                    case FULLSCREEN: {
                        bool on = Checked(FULLSCREEN);
                        edit([on](Settings& s) { s.fullscreen = on; });
                        break;
                    }
                    case AUTH_PRESET: {
                        const Instances::Entry* entry = Instances::find(key);
                        if (entry != nullptr && entry->info.settings.login == "nide8") {
                            Platform::openUrl(std::string(blb::auth::nide8_admin_url));
                        } else {
                            SetText(AUTH, Platform::widen(std::string(blb::auth::littleskin_api)));
                        }
                        break;
                    }
                    case NO_DEFAULT_JVM_ARGS: {
                        bool off = Checked(NO_DEFAULT_JVM_ARGS);
                        edit([off](Settings& s) { s.default_jvm_args = !off; });
                        break;
                    }
                    case NO_INTEGRITY_CHECK: {
                        bool off = Checked(NO_INTEGRITY_CHECK);
                        edit([off](Settings& s) { s.check_integrity = !off; });
                        break;
                    }
                }
                refresh();
            }

        private:
            std::string key;
            exui::ScrollPanel* page = nullptr;
            GameOptionsPanel* gameOptions = nullptr;
            int optionsHeight = 0;
            int labelWidth = 95;
            int presetWidth = 134;
            bool laidOut = false, withServer = false;

            exui::Layout fieldRow(uint32_t label, std::vector<exui::Layout> fields, int height = 26) {
                return row(label, std::move(fields), height, labelWidth);
            }

            int checkWidth(uint32_t id, int minWidth) const {
                if (auto* widget = FindControl(id)) {
                    return std::max(minWidth, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*widget)) + 34);
                }
                return minWidth;
            }

            void updateMetrics() {
                int width = 95;
                for (uint32_t id : FORM_LABELS) {
                    if (auto* widget = FindControl(id)) {
                        width = std::max(width, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*widget)) + 10);
                    }
                }
                if (auto* authLabel = FindControl(AUTH_LABEL)) {
                    width = std::max(width, measureTextWidth(*authLabel, I18n::trw("ui.accounts.login.server_id")) + 10);
                    width = std::max(width, measureTextWidth(*authLabel, I18n::trw("ui.instances.page.auth_server")) + 10);
                }
                labelWidth = width;
                if (auto* authPreset = FindControl(AUTH_PRESET)) {
                    int preset = std::max(measureTextWidth(*authPreset, I18n::trw("ui.accounts.login.nide8_admin")),
                                          measureTextWidth(*authPreset, I18n::trw("ui.instances.page.use_littleskin")));
                    presetWidth = std::max(134, preset + 24);
                }
            }

            void applyLanguage() {
                const Instances::Entry* entry = Instances::find(key);
                std::wstring title = I18n::trw("ui.shell.instance.settings");
                retranslateFrame(title, entry ? Platform::widen(entry->info.id) : L"", {{title, L""}},
                                 I18n::trw("instances.installer.detail_done"));
                for (const FieldSpec& spec : FIELDS) {
                    if (spec.caption) {
                        UpdateText(spec.id, I18n::trw(spec.caption));
                    }
                }
                FindControl(SIZE_HINT)->SetTooltipText(I18n::trw("ui.exui.version.window_size_hint"));
                if (entry != nullptr) {
                    fillComboOptions(*entry);
                }
                if (gameOptions != nullptr) {
                    gameOptions->applyLanguage();
                }
                updateMetrics();
                laidOut = false;
            }

            void layout(bool server) {
                using exui::Layout;
                laidOut = true;
                withServer = server;
                std::vector<Layout> serverRows{fieldRow(LOGIN_LABEL, {cell(LOGIN, 280)})};
                auto authRow = fieldRow(AUTH_LABEL, {cell(AUTH), cell(AUTH_PRESET, presetWidth, 30)});
                authRow.SetVisible(server);
                if (server) serverRows.push_back(std::move(authRow));
                serverRows.push_back(fieldRow(JOIN_LABEL, {cell(JOIN, 300)}));
                std::vector<Layout> groups{
                        group(MANAGE_GROUP, {Layout::Row({cell(MODS), cell(LOADERS), cell(EXPORT)}, 8, 30),
                                            Layout::Row({cell(KEYS), cell(SCREENSHOTS), cell(SHORTCUT)}, 8, 30)},
                              {20, 26, 14, 16}),
                        group(GAME_GROUP, {
                                fieldRow(DIR_LABEL, {cell(DIR, 260)}),
                                fieldRow(JAVA_LABEL, {cell(JAVA)}),
                                fieldRow(VISIBILITY_LABEL, {cell(VISIBILITY, 260)}),
                                fieldRow(PRIORITY_LABEL, {cell(PRIORITY, 260)}),
                                fieldRow(LOGS_LABEL, {cell(LOGS, 260)}),
                                fieldRow(PATCH_LABEL, {cell(PATCH, 260)}),
                                fieldRow(OPTIONS_LABEL, {cell(OPTIONS, 260)}),
                        }),
                        group(MEMORY_GROUP, {
                                Layout::Row({cell(AUTO_MEMORY, checkWidth(AUTO_MEMORY, 200))}, 0, 26),
                                fieldRow(MAX_LABEL, {Layout::Row({cell(MAX, 80), cell(MAX_UNIT, 30)}, 5, 115),
                                                     cell(MAX_HINT)}),
                        }),
                        group(WINDOW_GROUP, {
                                fieldRow(SIZE_LABEL,
                                         {Layout::Row({cell(WIDTH, 70), cell(TIMES, 15), cell(HEIGHT, 70)}, 5, 165),
                                          cell(SIZE_HINT)}),
                                Layout::Row({cell(FULLSCREEN, checkWidth(FULLSCREEN, 200))}, 0, 26),
                        }),
                        group(SERVER_GROUP, std::move(serverRows)),
                        group(OTHER_GROUP, {fieldRow(NOTES_LABEL, {cell(NOTES)}, 70)}, {20, 25, 20, 10}),
                        group(COMMANDS_GROUP, {
                                fieldRow(GAME_ARGS_LABEL, {cell(GAME_ARGS)}),
                                fieldRow(PRE_LAUNCH_LABEL, {cell(PRE_LAUNCH)}),
                                fieldRow(WRAPPER_LABEL, {cell(WRAPPER)}),
                                fieldRow(POST_EXIT_LABEL, {cell(POST_EXIT)}),
                        }, {20, 25, 20, 10}),
                        group(JVM_GROUP, {
                                fieldRow(JVM_LABEL, {cell(JVM)}),
                                fieldRow(MAIN_CLASS_LABEL, {cell(MAIN_CLASS)}),
                                fieldRow(MIN_LABEL, {cell(MIN, 80), cell(MIN_UNIT, 30)}),
                                fieldRow(ENVIRONMENT_LABEL, {cell(ENVIRONMENT)}),
                        }, {20, 25, 20, 10}),
                        group(COMPATIBILITY_GROUP, {
                                Layout::Row({cell(NO_DEFAULT_JVM_ARGS, checkWidth(NO_DEFAULT_JVM_ARGS, 250))}, 0, 26),
                                Layout::Row({cell(NO_INTEGRITY_CHECK, checkWidth(NO_INTEGRITY_CHECK, 250))}, 0, 26),
                        }, {20, 25, 20, 11}),
                };
                FindControl(GAME_OPTIONS_GROUP)->SetVisible(optionsHeight > 0);
                if (optionsHeight > 0) groups.insert(groups.begin() + 2, group(GAME_OPTIONS_GROUP, {cell(GAME_OPTIONS_PANEL, optionsHeight)}));
                page->SetContentLayout(Layout::Column(std::move(groups), 10), {12, 10, 0, 10});
            }

            // The paths behind the Java choices: none for auto, then the ones found and the one chosen by hand.
            std::vector<std::filesystem::path> javaPaths;
            std::vector<std::wstring> shownJavas;

            void edit(const std::function<void(Settings&)>& change) {
                Instances::editSettings(key, change);
            }

            static uint32_t automaticMemory() {
                return InstanceSettings::automaticMemory(Platform::memory().totalMb);
            }

            void text(uint32_t id, const std::string& value,
                      std::function<void(Settings&, const std::wstring&)> apply) {
                auto& box = Control<exui::EditBox>(id);
                box.SetText(Platform::widen(value));
                box.OnTextChanged = [this, apply](const std::wstring& typed) {
                    edit([&](Settings& s) { apply(s, typed); });
                };
            }

            std::vector<std::wstring> javaLabels() const {
                std::vector<std::wstring> labels;
                for (const InstanceSettings::JavaOption& option : InstanceSettings::javaOptions()) {
                    labels.push_back(Platform::widen(option.label));
                }
                return labels;
            }

            void fillJava(const Settings& settings) {
                shownJavas = javaLabels();
                std::vector<std::wstring> options{I18n::trw("ui.instances.page.auto_java")};
                javaPaths = {std::filesystem::path()};
                int selected = 0;
                const auto& found = Catalog::java().list;
                std::vector<InstanceSettings::JavaOption> javas = InstanceSettings::javaOptions();
                for (size_t i = 0; i < javas.size(); i++) {
                    options.push_back(Platform::widen(javas[i].label));
                    javaPaths.push_back(javas[i].path);
                    if (settings.java && i < found.size() && InstanceSettings::isJava(*settings.java, found[i])) {
                        selected = (int) i + 1;
                    }
                }
                if (settings.java && selected == 0) {
                    options.push_back(Platform::widen(Platform::display(*settings.java)));
                    javaPaths.push_back(*settings.java);
                    selected = (int) javaPaths.size() - 1;
                }
                options.push_back(I18n::trw("ui.instances.page.browse"));
                UpdateOptions(JAVA, options, selected);
            }

            void chooseJava(int index) {
                const Instances::Entry* entry = Instances::find(key);
                if (entry == nullptr) {
                    return;
                }
                if (index < (int) javaPaths.size()) {
                    std::optional<std::filesystem::path> chosen;
                    if (index > 0) {
                        chosen = javaPaths[index];
                    }
                    edit([&](Settings& s) { s.java = chosen; });
                    return;
                }
                // The file dialog runs a loop of its own, under which the list may be rebuilt or lose the instance.
                std::filesystem::path initial = entry->info.settings.java.value_or(std::filesystem::path());
                std::optional<std::filesystem::path> picked = Platform::pickJava(initial);
                if (picked) {
                    edit([&](Settings& s) { s.java = *picked; });
                    Catalog::addJava(*picked);
                }
                if (const Instances::Entry* now = Instances::find(key)) {
                    fillJava(now->info.settings);
                }
            }

            void fillComboOptions(const Instances::Entry& entry) {
                const Settings& settings = entry.info.settings;
                std::string_view byDefault = I18n::tr(InstanceSettings::isolatedByDefault(entry)
                                                              ? I18n::key("ui.instances.page.isolated")
                                                              : I18n::key("ui.instances.page.shared_minecraft"));
                UpdateOptions(DIR,
                              {I18n::trwf("ui.instances.page.follow_default", byDefault),
                               I18n::trw("ui.instances.page.isolated"),
                               I18n::trw("ui.instances.page.shared_minecraft")},
                              tristate(settings.isolated));
                fillJava(settings);

                UpdateOptions(VISIBILITY, optionLabels(InstanceSettings::VISIBILITY_OPTIONS),
                              optionOf(InstanceSettings::VISIBILITY_OPTIONS, settings.launcher_visibility));
                UpdateOptions(PRIORITY, optionLabels(InstanceSettings::PRIORITY_OPTIONS),
                              optionOf(InstanceSettings::PRIORITY_OPTIONS, settings.process_priority));
                std::string_view logsDefault = I18n::tr(LaunchDefaults::showLogs() ? I18n::key("ui.instances.page.show")
                                                                                   : I18n::key("ui.instances.page.hide"));
                UpdateOptions(LOGS,
                              {I18n::trwf("ui.instances.page.follow_global", logsDefault),
                               I18n::trw("ui.instances.page.show"),
                               I18n::trw("ui.instances.page.hide")},
                              tristate(settings.show_logs));
                std::string_view patchDefault = I18n::tr(Patches::all() ? I18n::key("ui.instances.page.enable")
                                                                        : I18n::key("ui.instances.page.disable"));
                UpdateOptions(PATCH,
                              {I18n::trwf("ui.instances.page.follow_global", patchDefault),
                               I18n::trw("ui.instances.page.enable"),
                               I18n::trw("ui.instances.page.disable")},
                              tristate(settings.patch));
                UpdateOptions(LOGIN, optionLabels(InstanceSettings::LOGIN_OPTIONS),
                              optionOf(InstanceSettings::LOGIN_OPTIONS, settings.login));
            }

            void fill(const Instances::Entry& entry) {
                const Settings& settings = entry.info.settings;
                text(OPTIONS, settings.options_file, [](Settings& s, const std::wstring& typed) {
                    s.options_file = InstanceSettings::optionsFile(Platform::narrow(typed));
                });

                SetChecked(AUTO_MEMORY, settings.max_memory_mb == 0);
                text(MAX, settings.max_memory_mb != 0 ? std::to_string(settings.max_memory_mb) : "",
                     [](Settings& s, const std::wstring& typed) {
                         s.max_memory_mb = InstanceSettings::parseMegabytes(Platform::narrow(typed));
                     });

                text(WIDTH, settings.width ? std::to_string(*settings.width) : "",
                     [](Settings& s, const std::wstring& typed) {
                         s.width = InstanceSettings::parseSize(trimmed(typed));
                     });
                text(HEIGHT, settings.height ? std::to_string(*settings.height) : "",
                     [](Settings& s, const std::wstring& typed) {
                         s.height = InstanceSettings::parseSize(trimmed(typed));
                     });
                SetChecked(FULLSCREEN, settings.fullscreen);

                text(AUTH, settings.auth_server,
                     [](Settings& s, const std::wstring& typed) { s.auth_server = trimmed(typed); });
                text(JOIN, settings.server, [](Settings& s, const std::wstring& typed) { s.server = trimmed(typed); });

                Control<exui::EditBox>(NOTES).SetMultiline(true);
                text(NOTES, settings.notes,
                     [](Settings& s, const std::wstring& typed) { s.notes = Platform::narrow(typed); });

                text(GAME_ARGS, blb::join_arguments(settings.game_args), [](Settings& s, const std::wstring& typed) {
                    s.game_args = blb::split_arguments(Platform::narrow(typed));
                });
                text(PRE_LAUNCH, settings.pre_launch,
                     [](Settings& s, const std::wstring& typed) { s.pre_launch = trimmed(typed); });
                text(WRAPPER, settings.wrapper,
                     [](Settings& s, const std::wstring& typed) { s.wrapper = trimmed(typed); });
                text(POST_EXIT, settings.post_exit,
                     [](Settings& s, const std::wstring& typed) { s.post_exit = trimmed(typed); });
                text(JVM, blb::join_arguments(settings.jvm_args), [](Settings& s, const std::wstring& typed) {
                    s.jvm_args = blb::split_arguments(Platform::narrow(typed));
                });
                text(MAIN_CLASS, settings.main_class,
                     [](Settings& s, const std::wstring& typed) { s.main_class = trimmed(typed); });
                text(MIN, settings.min_memory_mb != 0 ? std::to_string(settings.min_memory_mb) : "",
                     [](Settings& s, const std::wstring& typed) {
                         s.min_memory_mb = InstanceSettings::parseMegabytes(Platform::narrow(typed));
                     });
                text(ENVIRONMENT, InstanceSettings::joinEnvironment(settings.environment),
                     [](Settings& s, const std::wstring& typed) {
                         s.environment = InstanceSettings::splitEnvironment(Platform::narrow(typed));
                     });
                SetChecked(NO_DEFAULT_JVM_ARGS, !settings.default_jvm_args);
                SetChecked(NO_INTEGRITY_CHECK, !settings.check_integrity);

                FindControl(MODS)->SetEnabled(Instances::hasModLoader(entry));
                // Like the default interface, an instance that cannot be read is not exported.
                FindControl(EXPORT)->SetEnabled(entry.info.valid);
            }
        };
    }

    void showVersionSettings(HWND parent, const std::string& key) {
        VersionSettingsWindow window(key);
        if (window.create(parent)) {
            runModal(window);
        }
    }
}
