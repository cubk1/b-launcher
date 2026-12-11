#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/ShortcutWindow.h"
#include "app/instances/Shortcuts.h"
#include "app/system/Platform.h"
#include "ui/exui/Form.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/windows/Dialogs.h"

#include <core/base/i18n.hpp>

#include <filesystem>
#include <optional>
#include <string>

namespace ForgottenMelody {

    namespace {
        using exui::ControlKind;

        // The default interface's shortcut page in the layout of the login dialog: the icon, its picture when it is
        // a custom one, and whether the game starts without the launcher. The choices are kept for the instance.
        class ShortcutDialog : public exui::Form {
        public:
            enum : uint32_t {
                ICON_LABEL = 1,
                LAUNCHER_ICON,
                INSTANCE_ICON,
                CUSTOM_ICON,
                FILE_LABEL,
                FILE,
                PICK,
                HEADLESS,
                CREATE,
                CANCEL
            };

            explicit ShortcutDialog(std::string instance) : key(std::move(instance)) {}

            bool create(HWND parent) {
                const exui::ControlSpec controls[] = {
                        {ICON_LABEL, ControlKind::Label, {25, 35, 65, 25}},
                        {LAUNCHER_ICON, ControlKind::Radio, {95, 35, 112, 25}},
                        {INSTANCE_ICON, ControlKind::Radio, {211, 35, 108, 25}},
                        {CUSTOM_ICON, ControlKind::Radio, {323, 35, 110, 25}},
                        {FILE_LABEL, ControlKind::Label, {25, 70, 65, 25}},
                        {FILE, ControlKind::Edit, {95, 70, 258, 25}},
                        {PICK, ControlKind::Button, {359, 70, 74, 25}},
                        {HEADLESS, ControlKind::Check, {25, 105, 280, 25}},
                        {CREATE, ControlKind::Button, {271, 137, 78, 35}},
                        {CANCEL, ControlKind::Button, {355, 137, 78, 35}},
                };
                if (!createDialog(*this, parent, I18n::trw("ui.instances.shortcut.title"), 456, 197)) {
                    return false;
                }
                AddControls(controls);
                GroupRadios({LAUNCHER_ICON, INSTANCE_ICON, CUSTOM_ICON});
                const Shortcuts::Draft& draft = Shortcuts::draft(key);
                SetChecked(draft.icon == Shortcuts::Icon::Launcher         ? LAUNCHER_ICON
                                   : draft.icon == Shortcuts::Icon::Custom ? CUSTOM_ICON
                                                                           : INSTANCE_ICON,
                           true);
                SetText(FILE, draft.custom.wstring());
                Control<exui::EditBox>(FILE).OnTextChanged = [this](const std::wstring& typed) {
                    Shortcuts::draft(key).custom = Platform::widen(trimmed(typed));
                };
                SetChecked(HEADLESS, draft.headless);
                applyLanguage();
                update();
                return true;
            }

        protected:
            void OnLanguageChanged() override {
                applyLanguage();
                update();
                InvalidateBackground();
            }

            LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp) override {
                if (msg == WM_KEYDOWN && wp == VK_RETURN) {
                    make();
                    return 0;
                }
                if (msg == WM_KEYDOWN && wp == VK_ESCAPE) {
                    CloseWindow();
                    return 0;
                }
                return Form::HandleMessage(msg, wp, lp);
            }

            void OnAction(uint32_t id) override {
                Shortcuts::Draft& draft = Shortcuts::draft(key);
                switch (id) {
                    case LAUNCHER_ICON: draft.icon = Shortcuts::Icon::Launcher; break;
                    case INSTANCE_ICON: draft.icon = Shortcuts::Icon::Instance; break;
                    case CUSTOM_ICON: draft.icon = Shortcuts::Icon::Custom; break;
                    case HEADLESS: draft.headless = Checked(HEADLESS); break;
                    case PICK: pick(); break;
                    case CREATE: make(); return;
                    case CANCEL: CloseWindow(); return;
                }
                update();
            }

        private:
            std::string key;

            void applyLanguage() {
                SetTitle(I18n::trw("ui.instances.shortcut.title"));
                UpdateText(ICON_LABEL, I18n::trw("ui.instances.shortcut.icon"));
                UpdateText(LAUNCHER_ICON, I18n::trw("ui.instances.shortcut.icon_launcher"));
                UpdateText(INSTANCE_ICON, I18n::trw("ui.instances.shortcut.icon_instance"));
                UpdateText(CUSTOM_ICON, I18n::trw("ui.instances.shortcut.icon_custom"));
                UpdateText(FILE_LABEL, I18n::trw("ui.instances.shortcut.icon_file"));
                UpdateText(PICK, I18n::trw("ui.instances.page.browse"));
                UpdateText(HEADLESS, I18n::trw("ui.instances.shortcut.headless"));
                UpdateText(CREATE, I18n::trw("ui.instances.shortcut.create"));
                UpdateText(CANCEL, I18n::trw("common.cancel"));
                FindControl(LAUNCHER_ICON)->SetTooltipText(I18n::trw("ui.exui.instances.shortcut.launcher_icon_tooltip"));
                FindControl(INSTANCE_ICON)->SetTooltipText(I18n::trw("ui.exui.instances.shortcut.instance_icon_tooltip"));
                FindControl(FILE)->SetTooltipText(I18n::trw("ui.exui.instances.shortcut.icon_file_tooltip"));
            }

            // The picture is only asked for a custom icon.
            void update() {
                bool custom = Checked(CUSTOM_ICON);
                FindControl(FILE_LABEL)->SetEnabled(custom);
                FindControl(FILE)->SetEnabled(custom);
                FindControl(PICK)->SetEnabled(custom);
            }

            void pick() {
                const std::filesystem::path& custom = Shortcuts::draft(key).custom;
                std::filesystem::path start = custom.empty() ? Platform::exeDirectory() : custom;
                if (std::optional<std::filesystem::path> picked = Platform::pickIcon(start)) {
                    // Kept by the edit box, as if typed.
                    SetText(FILE, picked->wstring());
                }
            }

            // Closes once the shortcut is made; a failure is told by a message box and leaves the dialog open.
            void make() {
                if (Shortcuts::create(key)) {
                    CloseWindow();
                }
            }
        };
    }

    void showShortcut(HWND parent, const std::string& instanceKey) {
        ShortcutDialog dialog(instanceKey);
        if (dialog.create(parent)) {
            runModal(dialog);
        }
    }
}
