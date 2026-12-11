#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/ExportWindow.h"
#include "app/instances/Exports.h"
#include "app/instances/Instances.h"
#include "app/system/Platform.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/windows/Dialogs.h"

#include <core/base/i18n.hpp>

#include <string>

namespace ForgottenMelody {

    namespace {
        using exui::ControlKind;
        using Options = Exports::Options;

        enum : uint32_t {
            PACK = 1,
            NAME_LABEL,
            NAME,
            VERSION_LABEL,
            VERSION,
            AUTHOR_LABEL,
            AUTHOR,
            SUMMARY_LABEL,
            SUMMARY,
            CONTENT,
            MODS,
            DISABLED_MODS,
            MOD_SETTINGS,
            GAME_SETTINGS,
            RESOURCE_PACKS,
            SHADER_PACKS,
            SAVES,
            SERVERS,
            FILES,
            BUNDLE,
            STATUS,
            EXPORT,
            CLOSE
        };

        struct Field {
            uint32_t label, id;
            std::string Options::* member;
        };
        const Field FIELDS[] = {
                {NAME_LABEL, NAME, &Options::name},
                {VERSION_LABEL, VERSION, &Options::version},
                {AUTHOR_LABEL, AUTHOR, &Options::author},
                {SUMMARY_LABEL, SUMMARY, &Options::summary},
        };

        struct Part {
            uint32_t id;
            bool Options::* member;
        };
        const Part PARTS[] = {
                {MODS, &Options::mods},
                {DISABLED_MODS, &Options::disabled_mods},
                {MOD_SETTINGS, &Options::mod_settings},
                {GAME_SETTINGS, &Options::game_settings},
                {RESOURCE_PACKS, &Options::resource_packs},
                {SHADER_PACKS, &Options::shader_packs},
                {SAVES, &Options::saves},
                {SERVERS, &Options::servers},
                {BUNDLE, &Options::bundle_files},
        };

        // The default interface's export page as a dialog: the pack, what goes into it and how its files are
        // stored, then 导出, which turns into 取消 while this instance's pack is written. Every change is kept.
        class ExportDialog : public LiveForm {
        public:
            explicit ExportDialog(std::string instance) : key(std::move(instance)) {}

            bool create(HWND parent) {
                const exui::ControlSpec controls[] = {
                        {PACK, ControlKind::Group, {18, 35, 556, 96}},
                        {NAME_LABEL, ControlKind::Label, {36, 60, 64, 26}},
                        {NAME, ControlKind::Edit, {104, 60, 180, 26}},
                        {VERSION_LABEL, ControlKind::Label, {302, 60, 64, 26}},
                        {VERSION, ControlKind::Edit, {370, 60, 186, 26}},
                        {AUTHOR_LABEL, ControlKind::Label, {36, 93, 64, 26}},
                        {AUTHOR, ControlKind::Edit, {104, 93, 180, 26}},
                        {SUMMARY_LABEL, ControlKind::Label, {302, 93, 64, 26}},
                        {SUMMARY, ControlKind::Edit, {370, 93, 186, 26}},
                        {CONTENT, ControlKind::Group, {18, 141, 556, 96}},
                        {MODS, ControlKind::Check, {36, 166, 126, 26}},
                        {DISABLED_MODS, ControlKind::Check, {167, 166, 126, 26}},
                        {MOD_SETTINGS, ControlKind::Check, {298, 166, 126, 26}},
                        {GAME_SETTINGS, ControlKind::Check, {429, 166, 128, 26}},
                        {RESOURCE_PACKS, ControlKind::Check, {36, 199, 126, 26}},
                        {SHADER_PACKS, ControlKind::Check, {167, 199, 126, 26}},
                        {SAVES, ControlKind::Check, {298, 199, 126, 26}},
                        {SERVERS, ControlKind::Check, {429, 199, 128, 26}},
                        {FILES, ControlKind::Group, {18, 247, 556, 63}},
                        {BUNDLE, ControlKind::Check, {36, 272, 400, 26}},
                        {STATUS, ControlKind::Label, {20, 326, 358, 26}},
                        {EXPORT, ControlKind::Button, {386, 322, 90, 35}},
                        {CLOSE, ControlKind::Button, {484, 322, 90, 35}},
                };
                if (!createDialog(*this, parent, I18n::trw("system.platform.dialog.export_modpack"), 592, 382)) {
                    return false;
                }
                AddControls(controls);
                Control<exui::Label>(STATUS).SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                const Options& options = Exports::options(key);
                for (const Field& field : FIELDS) {
                    auto& box = Control<exui::EditBox>(field.id);
                    box.SetText(Platform::widen(options.*field.member));
                    std::string Options::* member = field.member;
                    box.OnTextChanged = [this, member](const std::wstring& typed) {
                        Exports::options(key).*member = trimmed(typed);
                        Exports::save(key);
                    };
                }
                for (const Part& part : PARTS) {
                    SetChecked(part.id, options.*part.member);
                }
                applyLanguage();
                startRefreshing();
                return true;
            }

        protected:
            void OnLanguageChanged() override {
                applyLanguage();
                refresh();
                InvalidateBackground();
            }

            void refresh() override {
                if (Instances::find(key) == nullptr) {
                    CloseWindow();
                    return;
                }
                bool running = Exports::running();
                bool mine = running && Exports::runningKey() == key;
                std::wstring status = mine ? Platform::widen(Exports::status())
                        : running          ? I18n::trw("ui.instances.export.another_exporting")
                                           : std::wstring();
                UpdateText(STATUS, status);
                FindControl(STATUS)->SetTooltipText(status);
                UpdateText(EXPORT, I18n::trw(mine ? I18n::key("common.cancel") : I18n::key("ui.launch.log.export")));
                FindControl(EXPORT)->SetEnabled(!running || mine);
                // The options stay as they are while the pack is written from them.
                for (const Field& field : FIELDS) {
                    FindControl(field.label)->SetEnabled(!mine);
                    FindControl(field.id)->SetEnabled(!mine);
                }
                for (const Part& part : PARTS) {
                    FindControl(part.id)->SetEnabled(!mine);
                }
            }

            void OnAction(uint32_t id) override {
                switch (id) {
                    case EXPORT:
                        if (Exports::running()) {
                            Exports::cancel();
                        } else {
                            Exports::start(key);
                        }
                        break;
                    case CLOSE: CloseWindow(); return;
                    default:
                        for (const Part& part : PARTS) {
                            if (part.id == id) {
                                Exports::options(key).*part.member = Checked(id);
                                Exports::options(key).pick_files = false;
                                Exports::save(key);
                            }
                        }
                        break;
                }
                refresh();
            }

        private:
            std::string key;

            void applyLanguage() {
                SetTitle(I18n::trw("system.platform.dialog.export_modpack"));
                UpdateText(PACK, I18n::trw("instances.installer.part_modpack"));
                UpdateText(NAME_LABEL, I18n::trw("common.name"));
                UpdateText(VERSION_LABEL, I18n::trw("common.version"));
                UpdateText(AUTHOR_LABEL, I18n::trw("common.author"));
                UpdateText(SUMMARY_LABEL, I18n::trw("ui.instances.export.summary"));
                UpdateText(CONTENT, I18n::trw("ui.exui.instances.export.content_group"));
                UpdateText(MODS, I18n::trw("ui.downloads.kind.mod"));
                UpdateText(DISABLED_MODS, I18n::trw("ui.exui.instances.export.disabled_mods"));
                UpdateText(MOD_SETTINGS, I18n::trw("ui.exui.instances.export.mod_configs"));
                UpdateText(GAME_SETTINGS, I18n::trw("ui.instances.page.section_game_options"));
                UpdateText(RESOURCE_PACKS, I18n::trw("ui.downloads.kind.resourcepack"));
                UpdateText(SHADER_PACKS, I18n::trw("ui.instances.tree.purpose_shader_packs"));
                UpdateText(SAVES, I18n::trw("ui.instances.tree.purpose_saves"));
                UpdateText(SERVERS, I18n::trw("ui.instances.tree.purpose_server_list"));
                UpdateText(FILES, I18n::trw("common.files"));
                UpdateText(BUNDLE, I18n::trw("ui.instances.export.bundle_files"));
                UpdateText(CLOSE, I18n::trw("common.close_action"));
                FindControl(VERSION)->SetTooltipText(I18n::trw("ui.exui.instances.export.version_tooltip"));
            }
        };
    }

    void showExport(HWND parent, const std::string& instanceKey) {
        ExportDialog dialog(instanceKey);
        if (dialog.create(parent)) {
            runModal(dialog);
        }
    }
}
