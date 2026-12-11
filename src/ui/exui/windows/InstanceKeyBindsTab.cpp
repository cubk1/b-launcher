#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/InstanceWorkbenchPanels.h"
#include "app/instances/Instances.h"
#include "app/launch/GameOptions.h"
#include "app/launch/KeyBinds.h"
#include "ui/exui/windows/KeyBindPanel.h"

namespace ForgottenMelody {

    namespace {
        class InstanceKeyBindsTab : public WorkbenchTab {
        public:
            InstanceKeyBindsTab() {
                m_paints = false;
                editor = &Add<KeyBindPanel>();
            }

            void SetInstance(const std::string& instanceKey) override {
                if (key == instanceKey) return;
                key = instanceKey;
                if (const Instances::Entry* entry = Instances::find(key)) {
                    editor->SetFile(GameOptions::fileOf(*entry), KeyBinds::legacyVersion(entry->info.minecraft_version));
                } else {
                    editor->SetFile({});
                }
            }

            void Refresh() override {
                const Instances::Entry* entry = Instances::find(key);
                if (!entry) return;
                editor->SetFile(GameOptions::fileOf(*entry), KeyBinds::legacyVersion(entry->info.minecraft_version));
                editor->Refresh();
            }

            void ApplyLanguage() override {
                if (editor) editor->applyLanguage();
            }

            bool HandleMessage(UINT msg, WPARAM wp, LPARAM lp, LRESULT& result) override {
                if (editor && editor->HandleInput(msg, wp, lp)) {
                    result = 0;
                    return true;
                }
                return false;
            }

        protected:
            void OnBoundsChanged() override {
                if (editor) {
                    editor->SetBounds(12, 10, std::max(0, GetWidth() - 24), std::max(0, GetHeight() - 20));
                }
            }

        private:
            std::string key;
            KeyBindPanel* editor = nullptr;
        };
    } // namespace

    std::shared_ptr<WorkbenchTab> createInstanceKeyBindsTab() {
        return std::make_shared<InstanceKeyBindsTab>();
    }
}
