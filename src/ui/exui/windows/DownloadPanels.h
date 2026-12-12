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

        inline std::string displayTitle(const std::string& title, Addons::Kind kind) {
            if (!ModNames::applies(kind) || ModNames::original()) return title;
            std::string zh = ModNames::zh(title);
            return zh.empty() ? title : zh;
        }

        inline std::string secondaryTitle(const std::string& title, Addons::Kind kind) {
            if (!ModNames::applies(kind)) return {};
            std::string zh = ModNames::zh(title);
            if (zh.empty() || zh == title) return {};
            return ModNames::original() ? zh : title;
        }

        inline std::wstring versionTypeLabel(const std::string& type) {
            std::string low = b_launcher_base::to_lower(type);
            if (low == "release") return I18n::trw("ui.instances.new.kind_release");
            if (low == "beta") return I18n::trw("instances.mod_manager.channel_beta");
            if (low == "alpha") return I18n::trw("ui.downloads.version_type.alpha");
            return Platform::widen(type);
        }

        inline std::wstring formatBytes(uint64_t bytes) {
            char buf[32];
            if (bytes >= (1ull << 30)) {
                std::snprintf(buf, sizeof(buf), "%.2f GB", bytes / 1073741824.0);
            } else if (bytes >= (1ull << 20)) {
                std::snprintf(buf, sizeof(buf), "%.1f MB", bytes / 1048576.0);
            } else if (bytes >= 1024) {
                std::snprintf(buf, sizeof(buf), "%.0f KB", bytes / 1024.0);
            } else {
                std::snprintf(buf, sizeof(buf), "%llu B", (unsigned long long) bytes);
            }
            return Platform::widen(buf);
        }

        inline std::wstring formatSpeed(double bytesPerSecond) {
            return formatBytes(static_cast<uint64_t>(std::max(0.0, bytesPerSecond))) + L"/s";
        }

        inline std::wstring formatDuration(double seconds) {
            int s = static_cast<int>(std::lround(std::max(0.0, seconds)));
            if (s < 60) return I18n::trwf("launch.crash.duration.seconds", s);
            if (s < 3600) return I18n::trwf("common.duration_minutes_seconds", s / 60, s % 60);
            return I18n::trwf("launch.crash.duration.hours", s / 3600, (s / 60) % 60);
        }

        inline int measureBtn(const exui::Widget* w, int minW) {
            if (!w) return minW;
            return std::max(minW, static_cast<int>(std::ceil(exui::widget_detail::UnboundedTextWidth(*w))) + 20);
        }

        inline std::shared_ptr<Gdiplus::Bitmap> iconBitmap(const std::string& url) {
            if (url.empty()) return nullptr;
            if (auto pixels = Addons::icon(url)) {
                return bitmapFromPixels(*pixels);
            }
            auto entry = WebImageCache::get(url);
            if (entry.pixels) {
                return bitmapFromPixels(*entry.pixels);
            }
            return nullptr;
        }

        // Splits merged "mr:" / "cf:" category keys and filters loaders per platform.
        inline Addons::Query queryForSource(Addons::Source source, const Addons::Query& base) {
            Addons::Query out = base;
            out.categories.clear();
            out.curseCategories.clear();
            const std::string prefix = source == Addons::Source::CurseForge ? "cf:" : "mr:";
            for (const std::string& key : base.categories) {
                if (key.starts_with(prefix)) {
                    (source == Addons::Source::CurseForge ? out.curseCategories : out.categories)
                            .push_back(key.substr(3));
                }
            }
            const auto& tags = ProjectBrowser::loaderTags(source, base.kind);
            out.loaders.clear();
            for (const std::string& loader : base.loaders) {
                if (std::find(tags.begin(), tags.end(), loader) != tags.end()) {
                    out.loaders.push_back(loader);
                }
            }
            return out;
        }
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
