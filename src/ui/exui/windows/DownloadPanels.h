#pragma once

#include "app/downloads/Addons.h"
#include "app/downloads/Authors.h"
#include "app/downloads/Mcmod.h"
#include "app/downloads/ModNames.h"
#include "app/downloads/ProjectBrowser.h"
#include "app/instances/ModpackSetup.h"
#include "app/system/Platform.h"
#include "app/system/WebImageCache.h"
#include "ui/exui/Widget.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/windows/Dialogs.h"

#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ForgottenMelody {

    struct DownloadRoute {
        enum class View { Project, Author };
        View view = View::Project;
        Addons::Source source = Addons::Source::Modrinth;
        Addons::Kind kind = Addons::Kind::Mod;
        Addons::Hit hit;
        std::vector<ProjectBrowser::Found> alternates;
        std::string versionFilter;
        std::string loaderFilter;
        Authors::Kind authorKind = Authors::Kind::ModrinthUser;
        std::string authorId;
        std::string authorName;
        std::string authorAvatar;
    };

    // Navigation & host actions exposed by DownloadsWindow to all child panels.
    struct DownloadHost {
        std::function<HWND()> hwnd;
        std::function<std::string()> targetInstance;
        std::function<void(const std::string&)> setTargetInstance;
        std::function<void(const DownloadRoute&)> openRoute;
        std::function<void()> goBack;
        std::function<void(const ModpackSetup&)> startModpackSetup;
        std::function<void(const std::string&)> openInstanceWorkbench;
        std::function<void(const std::string&)> followUrl;
        std::function<void()> requestRefresh;
    };

    class DownloadPanel : public exui::Panel {
    public:
        DownloadHost host;
        virtual void Refresh() = 0;
        virtual void ApplyLanguage() = 0;
        virtual void OnActivated() {}
        virtual void OnDeactivated() {}
        virtual bool HandleMessage(UINT, WPARAM, LPARAM, LRESULT&) { return false; }
        virtual bool CanClose() { return true; }
    };

    namespace DownloadUi {
        std::string displayTitle(const std::string& title, Addons::Kind kind);
        std::string secondaryTitle(const std::string& title, Addons::Kind kind);
        std::wstring versionTypeLabel(const std::string& type);
        std::wstring formatBytes(uint64_t bytes);
        std::wstring formatSpeed(double bytesPerSecond);
        std::wstring formatDuration(double seconds);
        int measureBtn(const exui::Widget* w, int minW);
        std::shared_ptr<Gdiplus::Bitmap> iconBitmap(const std::string& url);
        // Splits merged "mr:" / "cf:" category keys and filters loaders per platform.
        Addons::Query queryForSource(Addons::Source source, const Addons::Query& base);
    } // namespace DownloadUi

    // Opens the prerequisite dependency confirmation dialog (when needed) and installs/saves the version.
    void confirmAndInstallVersion(HWND parent, const Addons::Version& version, Addons::Kind kind,
                                  const std::string& title, const std::string& iconUrl,
                                  const std::string& instanceKey, const std::string& fallbackGameVersion,
                                  const std::string& fallbackLoader,
                                  const std::function<void(const ModpackSetup&)>& onModpack);

    // Panel factories
    class NewInstanceDownloadPanel : public DownloadPanel {
    public:
        virtual void OpenModpack(const ModpackSetup& setup) = 0;
    };

    class CatalogDownloadPanel : public DownloadPanel {
    public:
        virtual void SetKind(Addons::Kind kind) = 0;
        virtual void SyncTargetInstance() = 0;
    };

    class ProjectDetailDownloadPanel : public DownloadPanel {
    public:
        virtual void OpenRoute(const DownloadRoute& route) = 0;
    };

    class AuthorDownloadPanel : public DownloadPanel {
    public:
        virtual void OpenRoute(const DownloadRoute& route) = 0;
    };

    std::shared_ptr<NewInstanceDownloadPanel> createDownloadNewInstancePanel();
    std::shared_ptr<DownloadPanel> createDownloadAggregatePanel();
    std::shared_ptr<CatalogDownloadPanel> createDownloadCatalogPanel();
    std::shared_ptr<ProjectDetailDownloadPanel> createDownloadProjectPanel();
    std::shared_ptr<AuthorDownloadPanel> createDownloadAuthorPanel();
    std::shared_ptr<DownloadPanel> createDownloadJavaPanel();
    std::shared_ptr<DownloadPanel> createDownloadTransfersPanel();

} // namespace ForgottenMelody
