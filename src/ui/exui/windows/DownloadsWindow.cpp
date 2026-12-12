#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/DownloadsWindow.h"
#include "app/downloads/Addons.h"
#include "app/downloads/Authors.h"
#include "app/downloads/CurseForge.h"
#include "app/downloads/Mcmod.h"
#include "app/downloads/Modrinth.h"
#include "app/instances/Installer.h"
#include "app/instances/Instances.h"
#include "app/instances/ModpackSetup.h"
#include "app/system/Config.h"
#include "app/system/Platform.h"
#include "app/system/Transfers.h"
#include "ui/exui/Resources.h"
#include "ui/exui/widgets/Button.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ListView.h"
#include "ui/exui/windows/Dialogs.h"
#include "ui/exui/windows/DownloadPanels.h"
#include "ui/exui/windows/InstancesWindow.h"
#include "ui/exui/windows/RichTextView.h"

#include <core/base/i18n.hpp>
#include <core/base/json.hpp>
#include <core/base/strings.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace ForgottenMelody {

    namespace {
        namespace blb = b_launcher_base;
        using Addons::Kind;
        using Addons::Source;
        using exui::ControlKind;

        enum SectionIndex : int {
            SEC_NEW_INSTANCE = 0,
            SEC_AGGREGATE = 1,
            SEC_MOD = 2,
            SEC_MODPACK = 3,
            SEC_RESOURCE_PACK = 4,
            SEC_SHADER = 5,
            SEC_DATAPACK = 6,
            SEC_WORLD = 7,
            SEC_JAVA = 8,
            SEC_TRANSFERS = 9,
            SEC_COUNT = 10,
        };

        // Remembers the last viewed section during the run; starts on Mods.
        int lastSection = SEC_MOD;

        constexpr bool isCatalogSection(int sec) {
            return sec >= SEC_MOD && sec <= SEC_WORLD;
        }

        constexpr Kind kindForSection(int sec) {
            switch (sec) {
                case SEC_MODPACK: return Kind::Modpack;
                case SEC_RESOURCE_PACK: return Kind::ResourcePack;
                case SEC_SHADER: return Kind::Shader;
                case SEC_DATAPACK: return Kind::Datapack;
                case SEC_WORLD: return Kind::World;
                default: return Kind::Mod;
            }
        }

        constexpr int sectionForKind(Kind kind) {
            switch (kind) {
                case Kind::Mod: return SEC_MOD;
                case Kind::Modpack: return SEC_MODPACK;
                case Kind::ResourcePack: return SEC_RESOURCE_PACK;
                case Kind::Shader: return SEC_SHADER;
                case Kind::Datapack: return SEC_DATAPACK;
                case Kind::World: return SEC_WORLD;
            }
            return SEC_MOD;
        }

        std::wstring sectionLabel(int sec, int activeTransfers) {
            switch (sec) {
                case SEC_NEW_INSTANCE: return I18n::trw("system.features.new_instance");
                case SEC_AGGREGATE: return I18n::trw("ui.exui.downloads.nav.aggregate");
                case SEC_MOD: return I18n::trw("ui.downloads.kind.mod");
                case SEC_MODPACK: return I18n::trw("ui.downloads.kind.modpack");
                case SEC_RESOURCE_PACK: return I18n::trw("ui.downloads.kind.resourcepack");
                case SEC_SHADER: return I18n::trw("ui.downloads.kind.shader");
                case SEC_DATAPACK: return I18n::trw("ui.downloads.kind.datapack");
                case SEC_WORLD: return I18n::trw("ui.downloads.kind.world");
                case SEC_JAVA: return L"Java";
                case SEC_TRANSFERS: {
                    std::wstring base = I18n::trw("ui.exui.downloads.nav.transfers");
                    if (activeTransfers > 0) {
                        return base + L" (" + std::to_wstring(activeTransfers) + L")";
                    }
                    return base;
                }
                default: return {};
            }
        }

        // Resizable & maximizable retro Downloads Center hosting all download workspaces,
        // project detail / author route navigation, Java downloads, and live Transfers Queue.
        class DownloadsWindow : public LiveForm {
        public:
            enum : uint32_t {
                BANNER = 1,
                NAV_LIST,
                CLOSE_BTN,
            };

            bool create(HWND parent) {
                const exui::Skin skin = exui::Skin::DialogBackground;
                if (!CreateHostWindow(parent, I18n::trw("system.features.downloads"), 1080, 680, exui::SkinBytes(skin),
                                      skinBaseColor(skin), 7,
                                      exui::CaptionButtonMask::Minimize | exui::CaptionButtonMask::Maximize |
                                              exui::CaptionButtonMask::Close,
                                      false)) {
                    return false;
                }
                SetWindowAnimationTypes(exui::WindowAnimationKind::RevealLeft, exui::WindowAnimationKind::ZoomFade,
                                        false);
                SetControlAnimationsEnabled(false);
                SetResizable(true, 900, 560);
                // Escape is handled explicitly so nested project/author views go back before closing.
                SetEscapeCloses(false);

                // Top glowing banner (matching InstanceWorkbenchWindow & SectionedForm)
                auto banner = std::make_shared<exui::Label>(22, 10, 600, 44, std::wstring(), 0xFEFFFFFF);
                banner->SetFont(exui::DisplayFontFamily(), 22, Gdiplus::FontStyleBold);
                banner->SetAutoGlowColor();
                banner->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                AddControl(BANNER, banner);

                // Left flat navigation sidebar
                auto nav = std::make_shared<exui::ListView>();
                nav->InsertColumn(L"", 172);
                nav->SetHeaderVisible(false);
                nav->SetRowHeight(30);
                nav->SetSingleSelection(true);
                nav->SetThemeColor(skinBaseColor(skin));
                AddControl(NAV_LIST, nav);

                // Footer close button
                AddControl({CLOSE_BTN, ControlKind::Button, {}});

                // Load saved target instance
                target = blb::json_text(Config::data(), "downloadInstance", Instances::selected());
                if (!target.empty() && Instances::find(target) == nullptr && !Instances::loading()) {
                    target = Instances::selected();
                }

                // Shared DownloadHost callbacks for all panels
                DownloadHost host;
                host.hwnd = [this] { return GetHwnd(); };
                host.targetInstance = [this] { return target; };
                host.setTargetInstance = [this](const std::string& key) { setTargetInstance(key); };
                host.openRoute = [this](const DownloadRoute& route) { pushRoute(route); };
                host.goBack = [this] { popRoute(); };
                host.startModpackSetup = [this](const ModpackSetup& setup) { openModpackSetup(setup); };
                host.openInstanceWorkbench = [this](const std::string& key) {
                    if (!key.empty()) {
                        showInstances(GetHwnd(), key);
                        refresh();
                    }
                };
                host.followUrl = [this](const std::string& url) { followUrl(url); };
                host.requestRefresh = [this] { refresh(); };

                // Create the 7 modular panels
                newInstPanel = createDownloadNewInstancePanel();
                aggregatePanel = createDownloadAggregatePanel();
                catalogPanel = createDownloadCatalogPanel();
                javaPanel = createDownloadJavaPanel();
                transfersPanel = createDownloadTransfersPanel();
                projectPanel = createDownloadProjectPanel();
                authorPanel = createDownloadAuthorPanel();

                allPanels = {newInstPanel.get(), aggregatePanel.get(), catalogPanel.get(), javaPanel.get(),
                             transfersPanel.get(), projectPanel.get(), authorPanel.get()};
                for (auto* p : allPanels) {
                    p->host = host;
                    p->SetVisible(false);
                }
                GetRoot().Add(newInstPanel);
                GetRoot().Add(aggregatePanel);
                GetRoot().Add(catalogPanel);
                GetRoot().Add(javaPanel);
                GetRoot().Add(transfersPanel);
                GetRoot().Add(projectPanel);
                GetRoot().Add(authorPanel);

                ready = true;
                applyLanguage();
                relayout();
                selectSection(std::clamp(lastSection, 0, SEC_COUNT - 1), false);
                startRefreshing();
                return true;
            }

            void openNewInstanceSection() {
                selectSection(SEC_NEW_INSTANCE, true);
            }

            void openPackFile(const std::filesystem::path& file, const blb::modpack::pack_manifest& manifest) {
                openModpackSetup(ModpackSetup::fromFile(file, manifest));
            }

            void openDirectProject(const std::string& instanceKey, Source source, Kind kind, const Addons::Hit& hit) {
                if (!instanceKey.empty()) {
                    setTargetInstance(instanceKey);
                }
                selectSection(sectionForKind(kind), true);
                DownloadRoute route;
                route.view = DownloadRoute::View::Project;
                route.source = source;
                route.kind = kind;
                route.hit = hit;
                if (!target.empty()) {
                    Addons::Query q;
                    q.kind = kind;
                    ProjectBrowser::followInstance(q, target);
                    route.versionFilter = q.gameVersion;
                    route.loaderFilter = q.loaders.size() == 1 ? q.loaders.front() : std::string();
                }
                pushRoute(route);
            }

        protected:
            void PaintClientBackground(Gdiplus::Graphics& g) override {
                using namespace Gdiplus;
                const int cw = contentCardRect.right - contentCardRect.left;
                const int ch = contentCardRect.bottom - contentCardRect.top;
                if (cw > 1 && ch > 1) {
                    SolidBrush bg{Color(0xD2FFFFFF)};
                    Pen border{Color(0x50000000)};
                    g.FillRectangle(&bg, contentCardRect.left, contentCardRect.top, cw, ch);
                    g.DrawRectangle(&border, contentCardRect.left, contentCardRect.top, cw - 1, ch - 1);
                }
            }

            void OnResized() override {
                LiveForm::OnResized();
                if (ready) relayout();
            }

            void OnLanguageChanged() override {
                applyLanguage();
                for (auto* p : allPanels) {
                    if (p) p->ApplyLanguage();
                }
                updateNavRows(true);
                updateBanner();
                refresh();
                InvalidateBackground();
            }

            void OnSelection(uint32_t id, int index) override {
                if (id == NAV_LIST && index >= 0 && index < SEC_COUNT) {
                    selectSection(index, true);
                }
            }

            void OnAction(uint32_t id) override {
                if (id == CLOSE_BTN) {
                    CloseWindow();
                }
            }

            LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp) override {
                if (ready && activePanel) {
                    LRESULT panelRes = 0;
                    if (activePanel->HandleMessage(msg, wp, lp, panelRes)) {
                        return panelRes;
                    }
                }
                if (ready) {
                    if (msg == WM_XBUTTONDOWN && HIWORD(wp) == XBUTTON1 && !routeStack.empty()) {
                        popRoute();
                        return TRUE;
                    }
                    if (msg == WM_SYSKEYDOWN && wp == VK_LEFT && !routeStack.empty()) {
                        popRoute();
                        return 0;
                    }
                    if (msg == WM_KEYDOWN && wp == VK_ESCAPE) {
                        if (!routeStack.empty()) {
                            popRoute();
                            return 0;
                        }
                        CloseWindow();
                        return 0;
                    }
                }
                return LiveForm::HandleMessage(msg, wp, lp);
            }

            void refresh() override {
                if (!ready) return;

                // Validate target instance if deleted externally.
                if (!target.empty() && Instances::find(target) == nullptr && !Instances::loading()) {
                    setTargetInstance({});
                }

                // Resolve any pending CurseForge slug or MC百科 link clicked inside a project description.
                followPendingLinks();

                // Keep Transfers count badge up to date in the sidebar.
                updateNavRows(false);

                // Keep New Instance progress tracking live even if user switches tabs while installing.
                if (activePanel != newInstPanel.get() && Installer::running()) {
                    newInstPanel->Refresh();
                }

                if (activePanel) {
                    activePanel->Refresh();
                }
                updateBanner();
            }

        private:
            static constexpr int SIDEBAR_W = 186;

            bool ready = false;
            int currentSection = SEC_MOD;
            std::string target;

            std::shared_ptr<NewInstanceDownloadPanel> newInstPanel;
            std::shared_ptr<DownloadPanel> aggregatePanel;
            std::shared_ptr<CatalogDownloadPanel> catalogPanel;
            std::shared_ptr<DownloadPanel> javaPanel;
            std::shared_ptr<DownloadPanel> transfersPanel;
            std::shared_ptr<ProjectDetailDownloadPanel> projectPanel;
            std::shared_ptr<AuthorDownloadPanel> authorPanel;
            std::array<DownloadPanel*, 7> allPanels{};
            DownloadPanel* activePanel = nullptr;

            std::vector<DownloadRoute> routeStack;

            // Async link resolution state (CurseForge slug / MC百科)
            std::string pendingSlug;
            Kind pendingKind = Kind::Mod;
            std::string pendingUrl;
            Mcmod::Ref pendingMcmod;

            RECT contentCardRect{};
            int cachedCloseBtnW = 80;
            int cachedBannerTextW = 240;
            int lastRunningTransfers = -1;
            LiveForm::Rows navRows;

            void setTargetInstance(const std::string& key) {
                if (target == key) return;
                target = key;
                Config::data()["downloadInstance"] = target;
                Config::save();
                if (catalogPanel) {
                    catalogPanel->SyncTargetInstance();
                }
            }

            void selectSection(int sec, bool clearRoutes) {
                sec = std::clamp(sec, 0, SEC_COUNT - 1);
                if (clearRoutes) {
                    routeStack.clear();
                }
                currentSection = sec;
                lastSection = sec;

                auto& nav = Control<exui::ListView>(NAV_LIST);
                if (nav.GetSelectedRow() != sec) {
                    nav.SetSelectedRow(sec);
                }
                if (isCatalogSection(sec) && catalogPanel) {
                    catalogPanel->SetKind(kindForSection(sec));
                }
                activateCurrentView();
            }

            void pushRoute(const DownloadRoute& route) {
                routeStack.push_back(route);
                if (routeStack.size() > 24) {
                    routeStack.erase(routeStack.begin());
                }
                activateCurrentView();
            }

            void popRoute() {
                if (routeStack.empty()) return;
                routeStack.pop_back();
                activateCurrentView();
            }

            void openModpackSetup(const ModpackSetup& setup) {
                if (Installer::running()) {
                    message(GetHwnd(), I18n::trw("ui.exui.downloads.busy_installing_modpack"),
                            I18n::trw("system.features.downloads"));
                    return;
                }
                routeStack.clear();
                currentSection = SEC_NEW_INSTANCE;
                lastSection = SEC_NEW_INSTANCE;
                Control<exui::ListView>(NAV_LIST).SetSelectedRow(SEC_NEW_INSTANCE);
                if (newInstPanel) {
                    newInstPanel->OpenModpack(setup);
                }
                activateCurrentView();
            }

            DownloadPanel* desiredPanel() const {
                if (!routeStack.empty()) {
                    return routeStack.back().view == DownloadRoute::View::Author
                            ? static_cast<DownloadPanel*>(authorPanel.get())
                            : static_cast<DownloadPanel*>(projectPanel.get());
                }
                switch (currentSection) {
                    case SEC_NEW_INSTANCE: return newInstPanel.get();
                    case SEC_AGGREGATE: return aggregatePanel.get();
                    case SEC_JAVA: return javaPanel.get();
                    case SEC_TRANSFERS: return transfersPanel.get();
                    default: return catalogPanel.get();
                }
            }

            void activateCurrentView() {
                DownloadPanel* next = desiredPanel();
                if (activePanel && activePanel != next) {
                    activePanel->OnDeactivated();
                    activePanel->SetVisible(false);
                }
                activePanel = next;
                if (activePanel) {
                    // Size the active panel before showing so layout is immediately exact.
                    const int cw = std::max(100, static_cast<int>(contentCardRect.right - contentCardRect.left));
                    const int ch = std::max(100, static_cast<int>(contentCardRect.bottom - contentCardRect.top));
                    activePanel->SetBounds(contentCardRect.left, contentCardRect.top, cw, ch);

                    if (!routeStack.empty()) {
                        const DownloadRoute& top = routeStack.back();
                        if (top.view == DownloadRoute::View::Author && authorPanel) {
                            authorPanel->OpenRoute(top);
                        } else if (projectPanel) {
                            projectPanel->OpenRoute(top);
                        }
                    }
                    activePanel->SetVisible(true);
                    activePanel->OnActivated();
                    activePanel->Refresh();
                }
                updateBanner();
            }

            void openSlugRoute(Source source, Kind kind, const std::string& slug) {
                Addons::Hit hit;
                hit.id = slug;
                hit.slug = slug;
                hit.title = slug;
                DownloadRoute route;
                route.view = DownloadRoute::View::Project;
                route.source = source;
                route.kind = kind;
                route.hit = hit;
                pushRoute(route);
            }

            void followUrl(const std::string& rawUrl) {
                const std::string url = RichTextView::ResolveLinkUrl(rawUrl);
                if (url.empty()) return;
                std::string rest = url;
                size_t scheme = rest.find("://");
                if (scheme != std::string::npos) {
                    rest = rest.substr(scheme + 3);
                }
                rest = rest.substr(0, rest.find_first_of("?#"));
                size_t slash = rest.find('/');
                std::string hostStr = blb::to_lower(rest.substr(0, slash));
                std::vector<std::string> parts;
                if (slash != std::string::npos) {
                    std::string path = rest.substr(slash + 1);
                    size_t start = 0;
                    while (start <= path.size()) {
                        size_t end = path.find('/', start);
                        std::string part = path.substr(start, end == std::string::npos ? std::string::npos : end - start);
                        if (!part.empty()) parts.push_back(std::move(part));
                        if (end == std::string::npos) break;
                        start = end + 1;
                    }
                }
                if ((hostStr == "modrinth.com" || hostStr == "www.modrinth.com") && parts.size() >= 2) {
                    const std::string& type = parts[0];
                    if (type == "user" || type == "organization") {
                        DownloadRoute route;
                        route.view = DownloadRoute::View::Author;
                        route.source = Source::Modrinth;
                        route.authorKind = type == "user" ? Authors::Kind::ModrinthUser
                                                          : Authors::Kind::ModrinthOrganization;
                        route.authorId = parts[1];
                        route.authorName = parts[1];
                        pushRoute(route);
                        return;
                    }
                    if (type == "mod" || type == "modpack" || type == "resourcepack" || type == "shader" ||
                        type == "datapack" || type == "plugin" || type == "project") {
                        openSlugRoute(Source::Modrinth, Modrinth::kindOf(type), parts[1]);
                        return;
                    }
                }
                if ((hostStr == "curseforge.com" || hostStr == "www.curseforge.com") && parts.size() >= 3 &&
                    parts[0] == "minecraft") {
                    static const std::map<std::string, Kind> classes = {
                            {"mc-mods", Kind::Mod},    {"modpacks", Kind::Modpack},
                            {"texture-packs", Kind::ResourcePack}, {"shaders", Kind::Shader},
                            {"data-packs", Kind::Datapack}, {"worlds", Kind::World},
                    };
                    if (auto it = classes.find(parts[1]); it != classes.end()) {
                        pendingSlug = parts[2];
                        pendingKind = it->second;
                        pendingUrl = url;
                        return;
                    }
                }
                if ((hostStr == "mcmod.cn" || hostStr == "www.mcmod.cn") && parts.size() >= 2 &&
                    (parts[0] == "class" || parts[0] == "modpack")) {
                    Mcmod::Ref ref;
                    ref.id = std::atoll(parts[1].c_str());
                    ref.type = parts[0] == "class" ? "mod" : "modpack";
                    ref.url = url;
                    if (ref.id > 0) {
                        pendingMcmod = ref;
                        return;
                    }
                }
                Platform::openUrl(url);
            }

            void followPendingLinks() {
                if (!pendingSlug.empty()) {
                    const CurseForge::SlugLookup& found = CurseForge::resolveSlug(pendingSlug, pendingKind);
                    if (found.status == Addons::Status::Ready) {
                        openSlugRoute(Source::CurseForge, pendingKind, found.id);
                        pendingSlug.clear();
                        pendingUrl.clear();
                    } else if (found.status == Addons::Status::Failed) {
                        if (!pendingUrl.empty()) Platform::openUrl(pendingUrl);
                        pendingSlug.clear();
                        pendingUrl.clear();
                    }
                    return;
                }
                if (pendingMcmod.id <= 0) return;

                std::string mr = Mcmod::slugOn(pendingMcmod, "modrinth");
                std::string cf = Mcmod::slugOn(pendingMcmod, "curseforge");
                if (mr.empty() && cf.empty()) {
                    const Mcmod::Mod& found = Mcmod::mod(pendingMcmod);
                    if (found.status == Addons::Status::Loading) return;
                    if (found.status == Addons::Status::Ready) {
                        mr = found.modrinth;
                        cf = found.curseforge;
                    }
                }
                Kind k = pendingMcmod.type == "modpack" ? Kind::Modpack : Kind::Mod;
                if (!mr.empty()) {
                    openSlugRoute(Source::Modrinth, k, mr);
                } else if (!cf.empty()) {
                    pendingSlug = cf;
                    pendingKind = k;
                    pendingUrl = pendingMcmod.url;
                } else if (!pendingMcmod.url.empty()) {
                    Platform::openUrl(pendingMcmod.url);
                }
                pendingMcmod = Mcmod::Ref();
            }

            void updateNavRows(bool force) {
                const int running = Transfers::running();
                if (!force && running == lastRunningTransfers && !navRows.empty()) return;
                lastRunningTransfers = running;

                LiveForm::Rows rows;
                rows.reserve(SEC_COUNT);
                for (int i = 0; i < SEC_COUNT; ++i) {
                    rows.push_back({sectionLabel(i, running)});
                }
                auto& nav = Control<exui::ListView>(NAV_LIST);
                LiveForm::fill(nav, navRows, std::move(rows));
                if (nav.GetSelectedRow() != currentSection) {
                    nav.SetSelectedRow(currentSection);
                }
            }

            void updateBanner() {
                std::wstring title = I18n::trw("system.features.downloads");
                std::wstring sub;
                if (!routeStack.empty()) {
                    const DownloadRoute& top = routeStack.back();
                    if (top.view == DownloadRoute::View::Author) {
                        sub = Platform::widen(top.authorName.empty() ? top.authorId : top.authorName);
                    } else {
                        std::string disp = DownloadUi::displayTitle(top.hit.title, top.kind);
                        sub = Platform::widen(disp.empty() ? top.hit.slug : disp);
                    }
                } else {
                    sub = sectionLabel(currentSection, 0);
                }
                if (!sub.empty()) {
                    title += L" - " + sub;
                }
                auto* banner = FindControl(BANNER);
                if (!banner || banner->GetCaption() == title) return;
                banner->SetCaption(title);
                cachedBannerTextW = std::max(
                        180, static_cast<int>(std::ceil(exui::widget_detail::UnboundedTextWidth(*banner))) + 18);
                const int maxW = std::max(200, GetWidth() - 120);
                banner->SetBounds(22, 10, std::min(maxW, cachedBannerTextW), 44);
            }

            void applyLanguage() {
                SetTitle(I18n::trw("system.features.downloads"));
                UpdateText(CLOSE_BTN, I18n::trw("common.close_action"));
                if (auto* banner = FindControl(BANNER)) {
                    banner->SetFont(exui::DisplayFontFamily(), 22, Gdiplus::FontStyleBold);
                }
                cachedCloseBtnW = DownloadUi::measureBtn(FindControl(CLOSE_BTN), 80);
                updateNavRows(true);
                updateBanner();
                if (ready) relayout();
            }

            void relayout() {
                if (!ready) return;
                const int w = GetWidth();
                const int h = GetHeight();
                constexpr int EDGE = 15;
                constexpr int TOP_Y = 60;
                constexpr int FOOTER_H = 30;
                constexpr int FOOTER_GAP = 10;
                constexpr int COL_GAP = 12;

                const int contentBottom = h - EDGE - FOOTER_H - FOOTER_GAP;
                const int contentH = std::max(200, contentBottom - TOP_Y);

                // Top banner
                const int maxBannerW = std::max(200, w - 120);
                FindControl(BANNER)->SetBounds(22, 10, std::min(maxBannerW, cachedBannerTextW), 44);

                // Left flat sidebar
                auto& nav = Control<exui::ListView>(NAV_LIST);
                nav.SetBounds(EDGE, TOP_Y, SIDEBAR_W, contentH);
                nav.SetColumnWidth(0, SIDEBAR_W - 14);

                // Right frosted content card
                const int rightX = EDGE + SIDEBAR_W + COL_GAP;
                const int rightW = std::max(300, w - rightX - EDGE);
                RECT nextCard{rightX, TOP_Y, rightX + rightW, TOP_Y + contentH};
                if (!EqualRect(&nextCard, &contentCardRect)) {
                    contentCardRect = nextCard;
                    InvalidateScene();
                }

                // Resize ONLY the currently visible panel for silky resize performance.
                if (activePanel) {
                    activePanel->SetBounds(rightX, TOP_Y, rightW, contentH);
                }

                // Footer close button
                const int footerY = h - EDGE - FOOTER_H;
                FindControl(CLOSE_BTN)->SetBounds(w - EDGE - cachedCloseBtnW, footerY, cachedCloseBtnW, FOOTER_H);
            }
        };
    } // namespace

    namespace DownloadUi {
        std::string displayTitle(const std::string& title, Addons::Kind kind) {
            if (!ModNames::applies(kind) || ModNames::original()) return title;
            std::string zh = ModNames::zh(title);
            return zh.empty() ? title : zh;
        }

        std::string secondaryTitle(const std::string& title, Addons::Kind kind) {
            if (!ModNames::applies(kind)) return {};
            std::string zh = ModNames::zh(title);
            if (zh.empty() || zh == title) return {};
            return ModNames::original() ? zh : title;
        }

        std::wstring versionTypeLabel(const std::string& type) {
            std::string low = b_launcher_base::to_lower(type);
            if (low == "release") return I18n::trw("ui.instances.new.kind_release");
            if (low == "beta") return I18n::trw("instances.mod_manager.channel_beta");
            if (low == "alpha") return I18n::trw("ui.downloads.version_type.alpha");
            return Platform::widen(type);
        }

        std::wstring formatBytes(uint64_t bytes) {
            return Platform::widen(ForgottenMelody::formatBytes(bytes));
        }

        std::wstring formatSpeed(double bytesPerSecond) {
            return formatBytes(static_cast<uint64_t>(std::max(0.0, bytesPerSecond))) + L"/s";
        }

        std::wstring formatDuration(double seconds) {
            int s = static_cast<int>(std::lround(std::max(0.0, seconds)));
            if (s < 60) return I18n::trwf("launch.crash.duration.seconds", s);
            if (s < 3600) return I18n::trwf("common.duration_minutes_seconds", s / 60, s % 60);
            return I18n::trwf("launch.crash.duration.hours", s / 3600, (s / 60) % 60);
        }

        int measureBtn(const exui::Widget* w, int minW) {
            return measureButtonWidth(w, minW, 20);
        }

        std::shared_ptr<Gdiplus::Bitmap> iconBitmap(const std::string& url) {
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

        Addons::Query queryForSource(Addons::Source source, const Addons::Query& base) {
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

    void showDownloads(HWND parent) {
        DownloadsWindow window;
        if (window.create(parent)) {
            runModal(window);
        }
    }

    void showNewInstance(HWND parent) {
        DownloadsWindow window;
        if (window.create(parent)) {
            window.openNewInstanceSection();
            runModal(window);
        }
    }

    void showModpack(HWND parent, const std::filesystem::path& file, const blb::modpack::pack_manifest& manifest) {
        DownloadsWindow window;
        if (window.create(parent)) {
            window.openPackFile(file, manifest);
            runModal(window);
        }
    }

    void showDownloadProject(HWND parent, const std::string& instanceKey, Addons::Source source, Addons::Kind kind,
                             const Addons::Hit& hit) {
        DownloadsWindow window;
        if (window.create(parent)) {
            window.openDirectProject(instanceKey, source, kind, hit);
            runModal(window);
        }
    }
} // namespace ForgottenMelody
