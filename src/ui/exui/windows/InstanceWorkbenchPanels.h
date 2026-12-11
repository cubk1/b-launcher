#pragma once

#include "ui/exui/Widget.h"

#include <windows.h>

#include <functional>
#include <memory>
#include <string>

namespace ForgottenMelody {

    // Base class for the 7 tab panels hosted inside the Instance Workbench.
    class WorkbenchTab : public exui::Panel {
    public:
        virtual ~WorkbenchTab() = default;

        virtual void SetInstance(const std::string& key) = 0;
        virtual void Refresh() = 0;
        virtual void ApplyLanguage() = 0;

        virtual void OnActivated() {}
        virtual void OnDeactivated() {}
        virtual bool HandleMessage(UINT, WPARAM, LPARAM, LRESULT&) { return false; }
        virtual bool CanClose() { return true; }
        virtual bool AcceptsDrops() const { return false; }

        // Optional dynamic badge/suffix shown on the TabBar.
        virtual std::wstring TabSuffix() const { return {}; }
        virtual bool ShowBadge() const { return false; }
        virtual Gdiplus::ARGB BadgeColor() const { return 0xFFD96B00; }

        // Optional callback for tabs that want to trigger an immediate workbench refresh.
        std::function<void()> OnRequestRefresh;
    };

    std::shared_ptr<WorkbenchTab> createInstanceGeneralTab();
    std::shared_ptr<WorkbenchTab> createInstanceModsTab();
    std::shared_ptr<WorkbenchTab> createInstanceLoadersTab();
    std::shared_ptr<WorkbenchTab> createInstancePackUpdateTab();
    std::shared_ptr<WorkbenchTab> createInstanceKeyBindsTab();
    std::shared_ptr<WorkbenchTab> createInstanceScreenshotsTab();
    std::shared_ptr<WorkbenchTab> createInstanceExportTab();
}
