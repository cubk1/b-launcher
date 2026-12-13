#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/DownloadPanels.h"
#include "app/downloads/Addons.h"
#include "app/downloads/Dependencies.h"
#include "app/downloads/Mcmod.h"
#include "app/downloads/ModNames.h"
#include "app/downloads/Modrinth.h"
#include "app/downloads/PackContents.h"
#include "app/downloads/ProjectBrowser.h"
#include "app/downloads/ProjectInstaller.h"
#include "app/downloads/Projects.h"
#include "app/instances/Installer.h"
#include "app/instances/Instances.h"
#include "app/instances/ModManager.h"
#include "app/instances/Mods.h"
#include "app/system/Catalog.h"
#include "app/system/Notices.h"
#include "app/system/Platform.h"
#include "app/system/WebImageCache.h"
#include "ui/exui/Layout.h"
#include "ui/exui/Resources.h"
#include "ui/exui/Window.h"
#include "ui/exui/widgets/Button.h"
#include "ui/exui/widgets/ComboBox.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/ImageView.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ListView.h"
#include "ui/exui/widgets/ScrollPanel.h"
#include "ui/exui/widgets/TabBar.h"
#include "ui/exui/widgets/TreeView.h"
#include "ui/exui/windows/RichTextView.h"

#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace ForgottenMelody {

    namespace {
        namespace blb = b_launcher_base;
        constexpr Gdiplus::ARGB MUTED = 0x96000000;
        constexpr Gdiplus::ARGB DANGER = 0xFFB02020;
        constexpr Gdiplus::ARGB OK_COLOR = 0xFF1F7A3E;
        constexpr Gdiplus::ARGB WARN_COLOR = 0xFFB85D00;

        bool isRequiredDep(const Addons::Dependency& dep) {
            return dep.required && !dep.embedded && !dep.incompatible;
        }

        bool isModInstalled(const std::string& instanceKey, Addons::Source source, const std::string& projectId,
                            const Addons::Version* version) {
            if (instanceKey.empty() || Instances::find(instanceKey) == nullptr) return false;
            if (version && ProjectInstaller::installed(*version, Addons::Kind::Mod, instanceKey)) return true;
            if (projectId.empty()) return false;
            for (const Mods::Mod& mod : Mods::of(instanceKey).mods) {
                const ModManager::Remote* r = ModManager::remote(mod, source);
                if (r && r->projectId == projectId) return true;
            }
            return false;
        }

        std::string pickPreferred(const std::vector<std::string>& offered, const std::string& wanted, bool newest) {
            if (!wanted.empty() && std::find(offered.begin(), offered.end(), wanted) != offered.end()) return wanted;
            if (offered.empty()) return {};
            return newest ? offered.back() : offered.front();
        }

        // Modal dialog resolving & confirming required mod dependencies via ProjectInstaller::plan().
        class PrerequisitesDialog : public LiveForm {
        public:
            bool open(HWND parent, const Addons::Version& rootVer, const std::string& title, const std::string& icon,
                      bool saveAsMode, const std::string& instanceKey, const std::string& gameVer,
                      const std::string& loaderTag) {
                root = rootVer;
                rootTitle = title;
                rootIcon = icon;
                saving = saveAsMode;
                owner = instanceKey;
                gameVersion = gameVer;
                loader = loaderTag;

                SetResizable(true, 420, 300);
                if (!createDialog(*this, parent, I18n::trw("ui.downloads.prereq.title"), 500, 380,
                                  exui::CaptionButtonMask::Title | exui::CaptionButtonMask::Close)) {
                    return false;
                }

                statusLabel = &Add<exui::Label>();
                statusLabel->SetTextColor(MUTED);
                statusLabel->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

                tree = &Add<exui::TreeView>();
                tree->SetColumns(I18n::trw("common.name"), I18n::trw("common.status"), 124);
                tree->SetRowHeight(26);
                tree->OnCheckToggled = [this](int idx, exui::TreeView::CheckState state) {
                    if (idx >= 0 && idx < (int) depIds.size()) {
                        toggled[depIds[idx]] = (state == exui::TreeView::CheckState::Checked);
                        updateButtons();
                    }
                };

                onlyBtn = &Add<exui::Button>();
                onlyBtn->SetCaption(I18n::trw(saving ? I18n::key("ui.downloads.prereq.save_only")
                                                     : I18n::key("ui.downloads.prereq.install_only")));
                onlyBtn->OnClick = [this] {
                    launch({});
                    CloseWindow();
                };

                bothBtn = &Add<exui::Button>();
                bothBtn->SetCaption(I18n::trw(saving ? I18n::key("ui.downloads.prereq.save_with_deps")
                                                     : I18n::key("ui.downloads.prereq.install_with_deps")));
                bothBtn->OnClick = [this] {
                    std::vector<Addons::Version> chosen;
                    const auto& plan = ProjectInstaller::plan(root, gameVersion, loader);
                    for (const auto& dep : plan.dependencies) {
                        if (isDepChosen(dep)) chosen.push_back(dep);
                    }
                    launch(std::move(chosen));
                    CloseWindow();
                };

                cancelBtn = &Add<exui::Button>();
                cancelBtn->SetCaption(I18n::trw("common.cancel"));
                cancelBtn->OnClick = [this] { CloseWindow(); };

                relayout();
                startRefreshing();
                runModal(*this);
                return true;
            }

        protected:
            void OnResized() override {
                LiveForm::OnResized();
                relayout();
            }

            void refresh() override {
                const auto& plan = ProjectInstaller::plan(root, gameVersion, loader);
                if (!saving) {
                    ModManager::prepare(owner);
                    if (!autoClosed && plan.status == Addons::Status::Ready && toggled.empty() &&
                        !ModManager::identifying(owner, root.source) &&
                        std::all_of(plan.dependencies.begin(), plan.dependencies.end(),
                                    [this](const Addons::Version& d) { return isDepPresent(d); })) {
                        autoClosed = true;
                        launch({});
                        CloseWindow();
                        return;
                    }
                }

                if (plan.status == Addons::Status::Loading) {
                    statusLabel->SetTextColor(MUTED);
                    statusLabel->SetCaption(I18n::trw("ui.downloads.prereq.loading"));
                    tree->SetEmptyText(I18n::trw("ui.downloads.prereq.loading"));
                } else if (plan.status == Addons::Status::Failed) {
                    statusLabel->SetTextColor(DANGER);
                    statusLabel->SetCaption(Platform::widen(plan.error));
                    tree->SetEmptyText(Platform::widen(plan.error));
                } else if (plan.dependencies.empty()) {
                    statusLabel->SetTextColor(MUTED);
                    statusLabel->SetCaption(I18n::trw("ui.downloads.prereq.none"));
                    tree->SetEmptyText(I18n::trw("ui.downloads.prereq.none"));
                } else {
                    statusLabel->SetTextColor(MUTED);
                    statusLabel->SetCaption(I18n::trw("ui.downloads.prereq.title"));
                }

                std::string sig = std::to_string((int) plan.status) + ":" + std::to_string(plan.dependencies.size()) +
                        ":" + std::to_string(ModNames::revision());
                for (const auto& d : plan.dependencies) {
                    const auto* brief = Projects::brief(d.source, d.projectId);
                    sig += "|" + d.projectId + ":" + (brief ? brief->title : d.name) + ":" +
                            (isDepPresent(d) ? "1" : "0");
                }
                if (sig != lastSig) {
                    lastSig = sig;
                    depIds.clear();
                    std::vector<exui::TreeView::Node> nodes;
                    nodes.reserve(plan.dependencies.size());
                    for (const auto& d : plan.dependencies) {
                        const auto* brief = Projects::brief(d.source, d.projectId);
                        std::string rawTitle = brief && !brief->title.empty() ? brief->title
                                : !d.name.empty()                             ? d.name
                                                                              : d.projectId;
                        std::string shownTitle = DownloadUi::displayTitle(rawTitle, Addons::Kind::Mod);
                        const bool present = isDepPresent(d);
                        exui::TreeView::Node node;
                        node.parentIndex = -1;
                        node.checkable = true;
                        node.check = isDepChosen(d) ? exui::TreeView::CheckState::Checked
                                                    : exui::TreeView::CheckState::Unchecked;
                        node.label = Platform::widen(shownTitle);
                        node.status = present            ? I18n::trw("ui.downloads.status.installed")
                                : !d.number.empty()      ? Platform::widen(d.number)
                                                         : Platform::widen(d.name);
                        node.statusColor = present ? OK_COLOR : MUTED;
                        if (brief && !brief->iconUrl.empty()) {
                            node.icon = DownloadUi::iconBitmap(brief->iconUrl);
                        }
                        nodes.push_back(std::move(node));
                        depIds.push_back(d.projectId);
                    }
                    tree->SetNodes(std::move(nodes), true);
                }
                updateButtons();
            }

        private:
            Addons::Version root;
            std::string rootTitle, rootIcon, owner, gameVersion, loader;
            bool saving = false, autoClosed = false;
            std::map<std::string, bool> toggled;
            std::vector<std::string> depIds;
            std::string lastSig;

            exui::Label* statusLabel = nullptr;
            exui::TreeView* tree = nullptr;
            exui::Button *onlyBtn = nullptr, *bothBtn = nullptr, *cancelBtn = nullptr;

            bool isDepPresent(const Addons::Version& dep) const {
                return !saving && isModInstalled(owner, dep.source, dep.projectId, &dep);
            }

            bool isDepChosen(const Addons::Version& dep) const {
                auto it = toggled.find(dep.projectId);
                return it != toggled.end() ? it->second : !isDepPresent(dep);
            }

            void updateButtons() {
                const auto& plan = ProjectInstaller::plan(root, gameVersion, loader);
                bool anyChosen = false;
                if (plan.status == Addons::Status::Ready) {
                    for (const auto& d : plan.dependencies) {
                        if (isDepChosen(d)) {
                            anyChosen = true;
                            break;
                        }
                    }
                }
                bothBtn->SetEnabled(anyChosen);
            }

            void launch(std::vector<Addons::Version> deps) {
                if (!saving) {
                    ProjectInstaller::install(root, Addons::Kind::Mod, rootTitle, owner, std::move(deps), rootIcon);
                } else if (deps.empty()) {
                    ProjectInstaller::saveAs(root, rootTitle, rootIcon);
                } else {
                    ProjectInstaller::saveAllAs(root, deps, rootTitle, rootIcon);
                }
            }

            void relayout() {
                if (!tree) return;
                const int w = GetWidth(), h = GetHeight();
                const int pad = 15;
                const int top = 36;
                const int btnH = 30;
                const int btnY = h - pad - btnH;
                statusLabel->SetBounds(pad, top, std::max(100, w - pad * 2), 22);
                tree->SetBounds(pad, top + 26, std::max(100, w - pad * 2), std::max(80, btnY - (top + 26) - 10));

                const int cancelW = DownloadUi::measureBtn(cancelBtn, 72);
                const int bothW = DownloadUi::measureBtn(bothBtn, 96);
                const int onlyW = DownloadUi::measureBtn(onlyBtn, 96);
                cancelBtn->SetBounds(w - pad - cancelW, btnY, cancelW, btnH);
                bothBtn->SetBounds(w - pad - cancelW - 8 - bothW, btnY, bothW, btnH);
                onlyBtn->SetBounds(w - pad - cancelW - 8 - bothW - 8 - onlyW, btnY, onlyW, btnH);
            }
        };

        // Lightweight icon box widget for 48x48 project headers.
        class ProjectIconBox : public exui::Widget {
        public:
            void setBitmap(std::shared_ptr<Gdiplus::Bitmap> bmp) {
                if (bitmap.get() != bmp.get()) {
                    bitmap = std::move(bmp);
                    Invalidate();
                }
            }
            void OnPaint(Gdiplus::Graphics& g) override {
                using namespace Gdiplus;
                g.SetInterpolationMode(InterpolationModeBilinear);
                if (bitmap) {
                    g.DrawImage(bitmap.get(), RectF(0, 0, (REAL) GetWidth(), (REAL) GetHeight()));
                } else {
                    SolidBrush bg(Color(0x1E000000));
                    Pen pen(Color(0x38000000));
                    g.FillRectangle(&bg, 0, 0, GetWidth(), GetHeight());
                    g.DrawRectangle(&pen, 0, 0, GetWidth() - 1, GetHeight() - 1);
                }
            }

        private:
            std::shared_ptr<Gdiplus::Bitmap> bitmap;
        };

        std::wstring formatEnvironment(const std::string& client, const std::string& server) {
            auto side = [](const std::string& s) {
                return s == "required" || s == "optional";
            };
            const bool c = side(client), s = side(server);
            if (c && s) return I18n::trw("ui.downloads.side.both");
            if (c) return I18n::trw("ui.downloads.side.client_only");
            if (s) return I18n::trw("ui.downloads.side.server_only");
            return L"";
        }

        class DownloadProjectPanelImpl : public ProjectDetailDownloadPanel {
        public:
            enum class TabKind { Overview, Versions, Changelog, Gallery, PackContents, Dependencies };

            DownloadProjectPanelImpl() {
                m_paints = false;
                buildHeader();
                tabBar = &Add<exui::TabBar>();
                tabBar->OnChanged = [this](int idx) { switchTab(idx); };
                buildOverviewTab();
                buildVersionsTab();
                buildChangelogTab();
                buildGalleryTab();
                buildPackContentsTab();
                buildDepsTab();
                ApplyLanguage();
            }

            void OpenRoute(const DownloadRoute& nextRoute) override {
                route = nextRoute;
                versionFilter = route.versionFilter;
                loaderFilter = route.loaderFilter;
                typeFilter = 0;
                introMode = IntroMode::Original;
                selectedVersionId.clear();
                galleryIndex = 0;
                loadedGalleryUrl.clear();
                packSearch->SetText(L"");

                lastDetailSig.clear();
                lastIntroSig.clear();
                lastMetaSig.clear();
                lastVersionsSig.clear();
                lastChangelogSig.clear();
                lastGallerySig.clear();
                lastPackSig.clear();
                lastDepsSig.clear();
                shownIconUrl.clear();
                iconBox->setBitmap(nullptr);
                galleryView->SetImage(nullptr, true);
                shownVerRows.clear();
                shownVersionIds.clear();
                verList->ClearRows();
                shownGalleryRows.clear();
                galleryList->ClearRows();
                packTree->SetNodes({});
                depsTree->SetNodes({});
                introView->SetDocument({});
                changelogView->SetDocument({});

                rebuildTabsForKind();
                switchTab(0);
                Refresh();
            }

            void Refresh() override {
                if (route.hit.id.empty()) return;

                const auto& detail = Projects::detail(route.source, route.hit.id);
                if (detail.status == Addons::Status::Ready && !detail.id.empty()) {
                    route.hit.id = detail.id;
                    if (!detail.slug.empty()) route.hit.slug = detail.slug;
                    if (!detail.title.empty()) route.hit.title = detail.title;
                    if (!detail.summary.empty()) route.hit.description = detail.summary;
                    if (!detail.iconUrl.empty()) route.hit.iconUrl = detail.iconUrl;
                    if (!detail.pageUrl.empty()) route.hit.pageUrl = detail.pageUrl;
                    if (detail.downloads > 0) route.hit.downloads = detail.downloads;
                }

                // Resolve MCMOD entry if slug is known
                const std::string slug = !route.hit.slug.empty() ? route.hit.slug : detail.slug;
                const Mcmod::Lookup* mcLookup = !slug.empty() ? &Mcmod::lookup(route.source, slug) : nullptr;
                hasMcmod = mcLookup && mcLookup->status == Addons::Status::Ready && mcLookup->ref.id > 0;
                if (hasMcmod) mcmodRef = mcLookup->ref;
                else mcmodRef = Mcmod::Ref();

                refreshHeader(detail);

                const auto& versions = Addons::versions(route.source, route.hit.id);
                if (selectedVersionId.empty() && !versions.list.empty()) {
                    const std::string activeLoader =
                            ProjectBrowser::hasLoaders(route.source, route.kind) ? loaderFilter : std::string();
                    auto matched = ProjectBrowser::matching(versions.list, versionFilter, activeLoader);
                    selectedVersionId = !matched.empty() ? matched.front()->id : versions.list.front().id;
                }

                const TabKind current = activeTabKind();
                if (current == TabKind::Overview) {
                    refreshOverview(detail);
                } else if (current == TabKind::Versions) {
                    refreshVersions(versions);
                } else if (current == TabKind::Changelog) {
                    refreshChangelog(versions);
                } else if (current == TabKind::Gallery) {
                    refreshGallery(detail);
                } else if (current == TabKind::PackContents) {
                    refreshPackContents(versions);
                } else if (current == TabKind::Dependencies) {
                    refreshDependencies(versions);
                }
            }

            void ApplyLanguage() override {
                backBtn->SetCaption(I18n::trw("common.back"));
                origIntroBtn->SetCaption(I18n::trw("ui.exui.downloads.original_intro"));
                mcmodIntroBtn->SetCaption(I18n::trw("system.about.thanks.mcmod_name"));
                verRefreshBtn->SetCaption(I18n::trw("common.refresh"));
                verRetryBtn->SetCaption(I18n::trw("common.retry"));
                galleryPrevBtn->SetCaption(I18n::trw("ui.exui.instances.screenshots.previous"));
                galleryNextBtn->SetCaption(I18n::trw("ui.exui.instances.screenshots.next"));
                packSearch->SetPlaceholder(I18n::trw("ui.downloads.pack.search_hint"));

                verList->SetColumnTitle(0, I18n::trw("common.version"));
                verList->SetColumnTitle(1, I18n::trw("common.type"));
                verList->SetColumnTitle(2, I18n::trw("ui.instances.new.game_version"));
                verList->SetColumnTitle(3, I18n::trw("ui.instances.new.loaders"));
                verList->SetColumnTitle(4, I18n::trw("ui.exui.downloads.col_release_date"));
                verList->SetColumnTitle(5, I18n::trw("common.status"));

                galleryList->SetColumnTitle(0, I18n::trw("ui.downloads.project.tab_gallery"));
                packTree->SetColumns(I18n::trw("common.name"), I18n::trw("common.version"), 130,
                                     I18n::trw("common.size"), 80);
                depsTree->SetColumns(I18n::trw("common.name"), I18n::trw("common.status"), 110,
                                     I18n::trw("common.version"), 120);

                verTypeCombo->SetItems({I18n::trw("ui.downloads.version_type.all"),
                                        I18n::trw("ui.instances.new.kind_release"),
                                        I18n::trw("instances.mod_manager.channel_beta"),
                                        I18n::trw("ui.downloads.version_type.alpha")});
                verTypeCombo->SetSelectedIndex(typeFilter);

                shownInstLabels.clear();
                shownVerFilterLabels.clear();
                shownLoaderFilterLabels.clear();
                shownAltLabels.clear();
                lastIntroSig.clear();
                lastMetaSig.clear();
                lastVersionsSig.clear();
                lastChangelogSig.clear();
                lastGallerySig.clear();
                lastPackSig.clear();
                lastDepsSig.clear();
                rebuildTabsForKind();
                layout();
            }

            bool HandleMessage(UINT msg, WPARAM wp, LPARAM, LRESULT& result) override {
                if (msg != WM_KEYDOWN) return false;
                auto* win = GetWindow();
                auto* focused = win ? win->GetFocusedWidget() : nullptr;
                const bool inEdit = focused && focused->As<exui::EditBox>() != nullptr;

                if (wp == VK_ESCAPE && !inEdit) {
                    if (host.goBack) host.goBack();
                    result = 0;
                    return true;
                }
                if (activeTabKind() == TabKind::Gallery && !inEdit) {
                    if (wp == VK_LEFT) {
                        stepGallery(-1);
                        result = 0;
                        return true;
                    }
                    if (wp == VK_RIGHT) {
                        stepGallery(1);
                        result = 0;
                        return true;
                    }
                }
                if (activeTabKind() == TabKind::Versions && wp == VK_RETURN && focused == verList) {
                    installSelectedVersion();
                    result = 0;
                    return true;
                }
                return false;
            }

        protected:
            void OnBoundsChanged() override { layout(); }

        private:
            enum class IntroMode { Original, Mcmod };

            DownloadRoute route;
            std::string versionFilter, loaderFilter, selectedVersionId;
            int typeFilter = 0;
            IntroMode introMode = IntroMode::Original;
            bool hasMcmod = false;
            Mcmod::Ref mcmodRef;
            bool suppressCombo = false;

            std::vector<TabKind> tabKinds;
            int activeTabIdx = 0;

            // Header widgets
            exui::Button *backBtn = nullptr, *websiteBtn = nullptr;
            ProjectIconBox* iconBox = nullptr;
            exui::Label *titleLabel = nullptr, *summaryLabel = nullptr, *statsLabel = nullptr;
            exui::Hyperlink* authorLink = nullptr;
            exui::ComboBox* platformCombo = nullptr;
            std::string shownIconUrl;
            std::vector<std::wstring> shownAltLabels;
            Authors::Kind primaryAuthorKind = Authors::Kind::ModrinthUser;
            std::string primaryAuthorId, primaryAuthorName, primaryAuthorAvatar;

            exui::TabBar* tabBar = nullptr;

            // Overview tab
            exui::Panel* overviewPanel = nullptr;
            exui::Button *origIntroBtn = nullptr, *mcmodIntroBtn = nullptr;
            exui::Hyperlink* mcmodLink = nullptr;
            RichTextView* introView = nullptr;
            exui::ScrollPanel* metaScroll = nullptr;
            std::string lastDetailSig, lastIntroSig, lastMetaSig;

            // Versions tab
            exui::Panel* versionsPanel = nullptr;
            exui::ComboBox *verInstCombo = nullptr, *verGameCombo = nullptr, *verLoaderCombo = nullptr,
                           *verTypeCombo = nullptr;
            exui::Button *verRefreshBtn = nullptr, *verRetryBtn = nullptr, *verActionBtn = nullptr;
            exui::ListView* verList = nullptr;
            exui::Label* verDetailLabel = nullptr;
            std::vector<std::string> instKeys, verFilterChoices, loaderFilterChoices, shownVersionIds;
            std::vector<std::wstring> shownInstLabels, shownVerFilterLabels, shownLoaderFilterLabels;
            LiveForm::Rows shownVerRows;
            std::string lastVersionsSig;

            // Changelog tab
            exui::Panel* changelogPanel = nullptr;
            exui::ComboBox* changelogVerCombo = nullptr;
            RichTextView* changelogView = nullptr;
            std::vector<std::string> changelogVerIds;
            std::vector<std::wstring> shownChangelogVerLabels;
            std::string lastChangelogSig;

            // Gallery tab
            exui::Panel* galleryPanel = nullptr;
            exui::ListView* galleryList = nullptr;
            exui::ImageView* galleryView = nullptr;
            exui::Label* galleryCaption = nullptr;
            exui::Button *galleryPrevBtn = nullptr, *galleryNextBtn = nullptr;
            LiveForm::Rows shownGalleryRows;
            int galleryIndex = 0;
            std::string loadedGalleryUrl, lastGallerySig;
            uint64_t lastImgGen = 0;

            // Pack Contents tab
            exui::Panel* packPanel = nullptr;
            exui::ComboBox* packVerCombo = nullptr;
            exui::EditBox* packSearch = nullptr;
            exui::Label* packStatus = nullptr;
            exui::TreeView* packTree = nullptr;
            std::vector<std::string> packVerIds;
            std::vector<std::wstring> shownPackVerLabels;
            std::vector<PackContents::Item> packNodeItems;
            std::string lastPackSig;

            // Dependencies tab
            exui::Panel* depsPanel = nullptr;
            exui::ComboBox* depsVerCombo = nullptr;
            exui::TreeView* depsTree = nullptr;
            std::vector<std::string> depsVerIds;
            std::vector<std::wstring> shownDepsVerLabels;
            struct DepTarget {
                Addons::Source source = Addons::Source::Modrinth;
                std::string projectId;
                std::string title;
            };
            std::vector<DepTarget> depNodeTargets;
            std::string lastDepsSig;

            TabKind activeTabKind() const {
                return activeTabIdx >= 0 && activeTabIdx < (int) tabKinds.size() ? tabKinds[activeTabIdx]
                                                                                 : TabKind::Overview;
            }

            void buildHeader() {
                backBtn = &Add<exui::Button>();
                backBtn->OnClick = [this] {
                    if (host.goBack) host.goBack();
                };
                iconBox = &Add<ProjectIconBox>();

                titleLabel = &Add<exui::Label>();
                titleLabel->SetFont(exui::DisplayFontFamily(), 15.f, Gdiplus::FontStyleBold);
                titleLabel->SetTextColor(0xE6000000);
                titleLabel->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

                authorLink = &Add<exui::Hyperlink>();
                authorLink->SetColors(0xD20055AA, 0xFF0070DD, 0xD20055AA);
                authorLink->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                authorLink->OnClick = [this] { openPrimaryAuthor(); };

                statsLabel = &Add<exui::Label>();
                statsLabel->SetTextColor(MUTED);
                statsLabel->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

                summaryLabel = &Add<exui::Label>();
                summaryLabel->SetTextColor(MUTED);
                summaryLabel->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

                platformCombo = &Add<exui::ComboBox>();
                platformCombo->SetVisible(false);
                platformCombo->OnSelectionChanged = [this](int idx) {
                    if (suppressCombo || idx < 0 || idx >= (int) route.alternates.size()) return;
                    const auto& alt = route.alternates[idx];
                    if (alt.source != route.source || alt.hit.id != route.hit.id) {
                        DownloadRoute switched = route;
                        switched.source = alt.source;
                        switched.hit = alt.hit;
                        OpenRoute(switched);
                    }
                };

                websiteBtn = &Add<exui::Button>();
                websiteBtn->OnClick = [this] {
                    if (!route.hit.pageUrl.empty()) Platform::openUrl(route.hit.pageUrl);
                };
            }

            void buildOverviewTab() {
                overviewPanel = &Add<exui::Panel>();
                origIntroBtn = &overviewPanel->Add<exui::Button>();
                origIntroBtn->OnClick = [this] {
                    introMode = IntroMode::Original;
                    lastIntroSig.clear();
                    Refresh();
                };
                mcmodIntroBtn = &overviewPanel->Add<exui::Button>();
                mcmodIntroBtn->OnClick = [this] {
                    introMode = IntroMode::Mcmod;
                    lastIntroSig.clear();
                    Refresh();
                };
                mcmodLink = &overviewPanel->Add<exui::Hyperlink>();
                mcmodLink->SetColors(0xD20055AA, 0xFF0070DD, 0xD20055AA);
                mcmodLink->OnClick = [this] {
                    if (hasMcmod && !mcmodRef.url.empty()) Platform::openUrl(mcmodRef.url);
                };
                introView = &overviewPanel->Add<RichTextView>();
                introView->OnLinkClick = [this](const std::string& url) {
                    if (host.followUrl) host.followUrl(url);
                    else Platform::openUrl(url);
                };
                metaScroll = &overviewPanel->Add<exui::ScrollPanel>(0, 0, 200, 200);
            }

            void buildVersionsTab() {
                versionsPanel = &Add<exui::Panel>();
                versionsPanel->SetVisible(false);
                verInstCombo = &versionsPanel->Add<exui::ComboBox>();
                verGameCombo = &versionsPanel->Add<exui::ComboBox>();
                verLoaderCombo = &versionsPanel->Add<exui::ComboBox>();
                verTypeCombo = &versionsPanel->Add<exui::ComboBox>();
                verRefreshBtn = &versionsPanel->Add<exui::Button>();
                verList = &versionsPanel->Add<exui::ListView>();
                for (int i = 0; i < 6; ++i) verList->InsertColumn(L"", 90);
                verList->SetRowHeight(26);
                verDetailLabel = &versionsPanel->Add<exui::Label>();
                verDetailLabel->SetTextColor(MUTED);
                verDetailLabel->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                verRetryBtn = &versionsPanel->Add<exui::Button>();
                verRetryBtn->SetVisible(false);
                verActionBtn = &versionsPanel->Add<exui::Button>();

                verInstCombo->OnSelectionChanged = [this](int idx) {
                    if (suppressCombo) return;
                    std::string next = idx > 0 && idx <= (int) instKeys.size() ? instKeys[idx - 1] : std::string();
                    if (host.setTargetInstance) host.setTargetInstance(next);
                    if (const Instances::Entry* e = Instances::find(next)) {
                        versionFilter = e->info.minecraft_version;
                        if (route.kind == Addons::Kind::Mod) loaderFilter = ProjectInstaller::loaderOf(next);
                    }
                    lastVersionsSig.clear();
                    Refresh();
                };
                verGameCombo->OnSelectionChanged = [this](int idx) {
                    if (suppressCombo || idx < 0 || idx >= (int) verFilterChoices.size()) return;
                    versionFilter = verFilterChoices[idx];
                    lastVersionsSig.clear();
                    Refresh();
                };
                verLoaderCombo->OnSelectionChanged = [this](int idx) {
                    if (suppressCombo || idx < 0 || idx >= (int) loaderFilterChoices.size()) return;
                    loaderFilter = loaderFilterChoices[idx];
                    lastVersionsSig.clear();
                    Refresh();
                };
                verTypeCombo->OnSelectionChanged = [this](int idx) {
                    if (suppressCombo || idx < 0) return;
                    typeFilter = idx;
                    lastVersionsSig.clear();
                    Refresh();
                };
                verRefreshBtn->OnClick = [this] {
                    Addons::refreshVersions(route.source, route.hit.id);
                    lastVersionsSig.clear();
                    Refresh();
                };
                verRetryBtn->OnClick = [this] {
                    Addons::refreshVersions(route.source, route.hit.id);
                    lastVersionsSig.clear();
                    Refresh();
                };
                verList->OnSelectionChanged = [this](int row) {
                    if (row >= 0 && row < (int) shownVersionIds.size() && !shownVersionIds[row].empty()) {
                        selectedVersionId = shownVersionIds[row];
                    }
                    updateVersionBottomBar(Addons::versions(route.source, route.hit.id));
                };
                verList->OnDoubleClick = [this](int) { installSelectedVersion(); };
                verActionBtn->OnClick = [this] { installSelectedVersion(); };
            }

            void buildChangelogTab() {
                changelogPanel = &Add<exui::Panel>();
                changelogPanel->SetVisible(false);
                changelogVerCombo = &changelogPanel->Add<exui::ComboBox>();
                changelogVerCombo->OnSelectionChanged = [this](int idx) {
                    if (suppressCombo || idx < 0 || idx >= (int) changelogVerIds.size()) return;
                    selectedVersionId = changelogVerIds[idx];
                    lastChangelogSig.clear();
                    Refresh();
                };
                changelogView = &changelogPanel->Add<RichTextView>();
                changelogView->OnLinkClick = [this](const std::string& url) {
                    if (host.followUrl) host.followUrl(url);
                    else Platform::openUrl(url);
                };
            }

            void buildGalleryTab() {
                galleryPanel = &Add<exui::Panel>();
                galleryPanel->SetVisible(false);
                galleryList = &galleryPanel->Add<exui::ListView>();
                galleryList->InsertColumn(L"", 170);
                galleryList->SetRowHeight(26);
                galleryList->OnSelectionChanged = [this](int row) {
                    if (row >= 0 && row != galleryIndex) {
                        galleryIndex = row;
                        loadedGalleryUrl.clear();
                        Refresh();
                    }
                };
                galleryView = &galleryPanel->Add<exui::ImageView>();
                galleryCaption = &galleryPanel->Add<exui::Label>();
                galleryCaption->SetTextColor(MUTED);
                galleryCaption->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                galleryPrevBtn = &galleryPanel->Add<exui::Button>();
                galleryPrevBtn->OnClick = [this] { stepGallery(-1); };
                galleryNextBtn = &galleryPanel->Add<exui::Button>();
                galleryNextBtn->OnClick = [this] { stepGallery(1); };
            }

            void buildPackContentsTab() {
                packPanel = &Add<exui::Panel>();
                packPanel->SetVisible(false);
                packVerCombo = &packPanel->Add<exui::ComboBox>();
                packVerCombo->OnSelectionChanged = [this](int idx) {
                    if (suppressCombo || idx < 0 || idx >= (int) packVerIds.size()) return;
                    selectedVersionId = packVerIds[idx];
                    lastPackSig.clear();
                    Refresh();
                };
                packSearch = &packPanel->Add<exui::EditBox>();
                packSearch->OnTextChanged = [this](const std::wstring&) {
                    lastPackSig.clear();
                    Refresh();
                };
                packStatus = &packPanel->Add<exui::Label>();
                packStatus->SetTextColor(MUTED);
                packStatus->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                packTree = &packPanel->Add<exui::TreeView>();
                packTree->SetRowHeight(24);
                packTree->OnDoubleClick = [this](int nodeIdx) {
                    if (nodeIdx < 0 || nodeIdx >= (int) packNodeItems.size()) return;
                    const auto& item = packNodeItems[nodeIdx];
                    if (item.projectId.empty() && item.slug.empty()) return;
                    DownloadRoute sub;
                    sub.view = DownloadRoute::View::Project;
                    sub.source = item.source;
                    sub.kind = Addons::Kind::Mod;
                    sub.hit.id = !item.projectId.empty() ? item.projectId : item.slug;
                    sub.hit.slug = item.slug;
                    sub.hit.title = !item.title.empty() ? item.title : item.name;
                    sub.hit.iconUrl = item.iconUrl;
                    if (host.openRoute) host.openRoute(sub);
                };
            }

            void buildDepsTab() {
                depsPanel = &Add<exui::Panel>();
                depsPanel->SetVisible(false);
                depsVerCombo = &depsPanel->Add<exui::ComboBox>();
                depsVerCombo->OnSelectionChanged = [this](int idx) {
                    if (suppressCombo || idx < 0 || idx >= (int) depsVerIds.size()) return;
                    selectedVersionId = depsVerIds[idx];
                    lastDepsSig.clear();
                    Refresh();
                };
                depsTree = &depsPanel->Add<exui::TreeView>();
                depsTree->SetRowHeight(24);
                depsTree->OnDoubleClick = [this](int nodeIdx) {
                    if (nodeIdx < 0 || nodeIdx >= (int) depNodeTargets.size()) return;
                    const auto& t = depNodeTargets[nodeIdx];
                    if (t.projectId.empty()) return;
                    DownloadRoute sub;
                    sub.view = DownloadRoute::View::Project;
                    sub.source = t.source;
                    sub.kind = Addons::Kind::Mod;
                    sub.hit.id = t.projectId;
                    sub.hit.title = t.title;
                    if (host.openRoute) host.openRoute(sub);
                };
            }

            void rebuildTabsForKind() {
                tabKinds.clear();
                std::vector<exui::TabBar::Tab> items;
                auto addTab = [&](TabKind tk, I18n::key_id key) {
                    tabKinds.push_back(tk);
                    items.push_back({I18n::trw(key)});
                };
                addTab(TabKind::Overview, I18n::key("ui.downloads.project.tab_description"));
                addTab(TabKind::Versions, I18n::key("ui.downloads.project.tab_versions"));
                addTab(TabKind::Changelog, I18n::key("ui.downloads.project.tab_changelog"));
                addTab(TabKind::Gallery, I18n::key("ui.downloads.project.tab_gallery"));
                if (route.kind == Addons::Kind::Modpack) {
                    addTab(TabKind::PackContents, I18n::key("ui.exui.downloads.tab_pack_contents"));
                }
                addTab(TabKind::Dependencies, I18n::key("ui.downloads.project.tab_dependencies"));
                tabBar->SetTabs(std::move(items));
                if (activeTabIdx >= (int) tabKinds.size()) activeTabIdx = 0;
                tabBar->SetActive(activeTabIdx, false);
            }

            void switchTab(int idx) {
                if (idx < 0 || idx >= (int) tabKinds.size()) return;
                activeTabIdx = idx;
                tabBar->SetActive(idx, false);
                const TabKind k = tabKinds[idx];
                overviewPanel->SetVisible(k == TabKind::Overview);
                versionsPanel->SetVisible(k == TabKind::Versions);
                changelogPanel->SetVisible(k == TabKind::Changelog);
                galleryPanel->SetVisible(k == TabKind::Gallery);
                packPanel->SetVisible(k == TabKind::PackContents);
                depsPanel->SetVisible(k == TabKind::Dependencies);
                layout();
                Refresh();
            }

            void openPrimaryAuthor() {
                if (primaryAuthorId.empty() || !host.openRoute) return;
                DownloadRoute r;
                r.view = DownloadRoute::View::Author;
                r.source = route.source;
                r.authorKind = primaryAuthorKind;
                r.authorId = primaryAuthorId;
                r.authorName = primaryAuthorName;
                r.authorAvatar = primaryAuthorAvatar;
                host.openRoute(r);
            }

            void refreshHeader(const Projects::Detail& detail) {
                const std::string mainTitle = DownloadUi::displayTitle(route.hit.title, route.kind);
                const std::string secTitle = DownloadUi::secondaryTitle(route.hit.title, route.kind);
                std::wstring fullTitle = Platform::widen(mainTitle);
                if (!secTitle.empty()) fullTitle += L" (" + Platform::widen(secTitle) + L")";
                titleLabel->SetCaption(fullTitle);
                summaryLabel->SetCaption(Platform::widen(route.hit.description));

                // Resolve author for clickable link
                primaryAuthorId = route.hit.authorId;
                primaryAuthorName = route.hit.author;
                primaryAuthorAvatar.clear();
                primaryAuthorKind = route.source == Addons::Source::Modrinth ? Authors::Kind::ModrinthUser
                                                                             : Authors::Kind::CurseForge;
                if (!detail.members.empty()) {
                    const auto& m = detail.members.front();
                    primaryAuthorId = m.id;
                    primaryAuthorName = m.name;
                    primaryAuthorAvatar = m.avatar;
                    if (route.source == Addons::Source::Modrinth) {
                        primaryAuthorKind = m.organization ? Authors::Kind::ModrinthOrganization
                                                           : Authors::Kind::ModrinthUser;
                    }
                }
                authorLink->SetVisible(!primaryAuthorName.empty());
                authorLink->SetCaption(Platform::widen(primaryAuthorName));
                authorLink->SetEnabled(!primaryAuthorId.empty());

                std::wstring stats;
                if (route.hit.downloads > 0) {
                    stats = I18n::trwf(route.hit.downloads == 1 ? I18n::key("ui.downloads.author.downloads_one")
                                                                : I18n::key("ui.downloads.author.downloads_other"),
                                       Addons::count(route.hit.downloads));
                }
                if (!detail.license.empty()) {
                    if (!stats.empty()) stats += L"   ";
                    stats += Platform::widen(detail.license);
                }
                statsLabel->SetCaption(stats);

                // Platform switcher when available on multiple platforms
                const bool multiPlat = route.alternates.size() > 1;
                platformCombo->SetVisible(multiPlat);
                if (multiPlat) {
                    std::vector<std::wstring> labels;
                    int sel = 0;
                    for (size_t i = 0; i < route.alternates.size(); ++i) {
                        labels.push_back(Platform::widen(Addons::sourceName(route.alternates[i].source)));
                        if (route.alternates[i].source == route.source) sel = (int) i;
                    }
                    if (labels != shownAltLabels) {
                        suppressCombo = true;
                        shownAltLabels = labels;
                        platformCombo->SetItems(labels);
                        suppressCombo = false;
                    }
                    if (platformCombo->GetSelectedIndex() != sel) {
                        suppressCombo = true;
                        platformCombo->SetSelectedIndex(sel);
                        suppressCombo = false;
                    }
                }

                websiteBtn->SetCaption(I18n::trwf("ui.downloads.view_on_site", Addons::sourceName(route.source)));
                websiteBtn->SetVisible(!route.hit.pageUrl.empty());

                if (!route.hit.iconUrl.empty() && route.hit.iconUrl != shownIconUrl) {
                    if (auto bmp = DownloadUi::iconBitmap(route.hit.iconUrl)) {
                        shownIconUrl = route.hit.iconUrl;
                        iconBox->setBitmap(std::move(bmp));
                    }
                }
            }

            void refreshOverview(const Projects::Detail& detail) {
                origIntroBtn->SetVisible(hasMcmod);
                mcmodIntroBtn->SetVisible(hasMcmod);
                mcmodLink->SetVisible(hasMcmod && !mcmodRef.url.empty());
                if (hasMcmod) {
                    origIntroBtn->SetEnabled(introMode != IntroMode::Original);
                    mcmodIntroBtn->SetEnabled(introMode != IntroMode::Mcmod);
                    mcmodLink->SetCaption(
                            I18n::trwf("ui.downloads.view_on_site", I18n::tr("system.about.thanks.mcmod_name")));
                } else {
                    introMode = IntroMode::Original;
                }

                // Body text
                std::string sig = std::to_string((int) introMode) + ":" + std::to_string((int) detail.status) + ":" +
                        std::to_string(detail.bodyLoaded ? 1 : 0) + ":" + std::to_string(detail.body.size());
                if (introMode == IntroMode::Mcmod && hasMcmod) {
                    const auto& intro = Mcmod::intro(mcmodRef);
                    sig += ":mc:" + std::to_string((int) intro.status) + ":" + std::to_string(intro.content.size());
                    if (sig != lastIntroSig) {
                        lastIntroSig = sig;
                        if (intro.status == Addons::Status::Loading) {
                            introView->SetPlainText(I18n::trwf("ui.downloads.project.loading_wiki",
                                                               I18n::tr("system.about.thanks.mcmod_name")));
                        } else if (!intro.content.empty()) {
                            introView->SetMarkdown(intro.content,
                                                   intro.html ? Markdown::Format::Html : Markdown::Format::Markdown);
                        } else {
                            introView->SetPlainText(I18n::trw("ui.downloads.project.no_description"));
                        }
                    }
                } else if (sig != lastIntroSig) {
                    lastIntroSig = sig;
                    if (detail.status == Addons::Status::Loading && !detail.bodyLoaded) {
                        introView->SetPlainText(I18n::trw("ui.downloads.project.loading"));
                    } else if (detail.status == Addons::Status::Failed) {
                        introView->SetPlainText(I18n::trwf("ui.downloads.project.load_failed", detail.error));
                    } else if (!detail.body.empty()) {
                        introView->SetMarkdown(detail.body,
                                               detail.html ? Markdown::Format::Html : Markdown::Format::Markdown);
                    } else {
                        introView->SetPlainText(I18n::trw("ui.downloads.project.no_description"));
                    }
                }
                introView->RefreshImages();

                // Right compatibility & metadata sidebar
                std::string metaSig = std::to_string((int) detail.status) + ":" +
                        std::to_string(detail.members.size()) + ":" + std::to_string(detail.links.size()) + ":" +
                        std::to_string(detail.gameVersions.size()) + ":" + detail.license + ":" + detail.updated;
                if (metaSig != lastMetaSig) {
                    lastMetaSig = metaSig;
                    rebuildMetaSidebar(detail);
                }
                layoutOverview();
            }

            void rebuildMetaSidebar(const Projects::Detail& detail) {
                auto& content = metaScroll->GetContent();
                auto old = content.GetChildren();
                for (const auto& c : old) content.Remove(c.get());

                using exui::Layout;
                std::vector<Layout> rows;
                const std::string sep(I18n::tr("common.list_separator"));

                auto addHeading = [&](const std::wstring& text) {
                    auto& lbl = content.Add<exui::Label>(0, 0, 180, 22, text, 0xE6000000);
                    lbl.SetFont(exui::DisplayFontFamily(), 12.f, Gdiplus::FontStyleBold);
                    rows.push_back({lbl, 22});
                };
                auto addLine = [&](const std::wstring& text) {
                    auto& lbl = content.Add<exui::Label>(0, 0, 180, 20, text, MUTED);
                    lbl.SetMultiline(true);
                    lbl.SetAlignment(Gdiplus::StringAlignmentNear, Gdiplus::StringAlignmentNear);
                    const int estLines = std::max(1, (int) ((text.size() + 20) / 22));
                    rows.push_back({lbl, std::min(80, estLines * 18 + 2)});
                };

                // Compatibility
                addHeading(I18n::trw("ui.downloads.project.compatibility"));
                if (std::wstring env = formatEnvironment(detail.client, detail.server); !env.empty()) {
                    addLine(I18n::trw("ui.downloads.project.environment") + L": " + env);
                }
                if (!detail.loaders.empty()) {
                    std::string s;
                    for (const auto& l : detail.loaders) {
                        if (!s.empty()) s += sep;
                        s += Modrinth::label(l);
                    }
                    addLine(I18n::trw("ui.instances.new.loaders") + L": " + Platform::widen(s));
                }
                if (!detail.gameVersions.empty()) {
                    std::string gv = detail.gameVersions.front();
                    if (detail.gameVersions.size() > 1) {
                        gv += " - " + detail.gameVersions.back();
                    }
                    addLine(I18n::trw("ui.instances.new.game_version") + L": " + Platform::widen(gv));
                }
                if (!detail.license.empty()) {
                    addLine(I18n::trw("ui.downloads.project.license") + L": " + Platform::widen(detail.license));
                }
                if (!detail.updated.empty()) {
                    addLine(I18n::trw("ui.downloads.project.updated_date") + L": " +
                            Platform::widen(detail.updated.substr(0, 10)));
                }

                // Creators (clickable -> Author Page)
                if (!detail.members.empty()) {
                    addHeading(I18n::trw("ui.downloads.project.creators"));
                    for (const auto& m : detail.members) {
                        std::wstring cap = Platform::widen(m.name);
                        if (!m.role.empty()) cap += L" (" + Platform::widen(m.role) + L")";
                        auto& link = content.Add<exui::Hyperlink>(0, 0, 180, 20, cap);
                        link.SetColors(0xD20055AA, 0xFF0070DD, 0xD20055AA);
                        link.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                        Authors::Kind ak = route.source == Addons::Source::Modrinth
                                ? (m.organization ? Authors::Kind::ModrinthOrganization : Authors::Kind::ModrinthUser)
                                : Authors::Kind::CurseForge;
                        link.OnClick = [this, ak, m] {
                            if (m.id.empty() || !host.openRoute) return;
                            DownloadRoute r;
                            r.view = DownloadRoute::View::Author;
                            r.source = route.source;
                            r.authorKind = ak;
                            r.authorId = m.id;
                            r.authorName = m.name;
                            r.authorAvatar = m.avatar;
                            host.openRoute(r);
                        };
                        rows.push_back({link, 20});
                    }
                }

                // External links
                if (!detail.links.empty()) {
                    addHeading(I18n::trw("ui.downloads.project.links"));
                    for (const auto& l : detail.links) {
                        auto& link = content.Add<exui::Hyperlink>(0, 0, 180, 20, Platform::widen(l.label));
                        link.SetColors(0xD20055AA, 0xFF0070DD, 0xD20055AA);
                        link.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                        std::string u = l.url;
                        link.OnClick = [u] { Platform::openUrl(u); };
                        rows.push_back({link, 20});
                    }
                }

                // Copy Project ID
                if (!route.hit.id.empty()) {
                    auto& idBtn = content.Add<exui::Button>(0, 0, 140, 24,
                                                            I18n::trw("ui.downloads.project.project_id") + L": " +
                                                                    Platform::widen(route.hit.id));
                    std::string id = route.hit.id;
                    idBtn.OnClick = [id] {
                        Platform::setClipboardText(id);
                        Notices::add(Notices::Kind::Info, std::string(I18n::tr("ui.downloads.project.copied_id")),
                                     2500);
                    };
                    rows.push_back({idBtn, 26});
                }

                metaScroll->SetContentLayout(Layout::Column(std::move(rows), 4), {6, 4, 4, 8});
            }

            std::vector<const Addons::Version*> filteredVersions(const Addons::Versions& versions) const {
                const std::string activeLoader =
                        ProjectBrowser::hasLoaders(route.source, route.kind) ? loaderFilter : std::string();
                auto matched = ProjectBrowser::matching(versions.list, versionFilter, activeLoader);
                if (typeFilter == 0) return matched;
                std::vector<const Addons::Version*> out;
                for (const auto* v : matched) {
                    std::string low = blb::to_lower(v->type);
                    if ((typeFilter == 1 && low == "release") || (typeFilter == 2 && low == "beta") ||
                        (typeFilter == 3 && low == "alpha")) {
                        out.push_back(v);
                    }
                }
                return out;
            }

            const Addons::Version* findVersionById(const Addons::Versions& versions, const std::string& id) const {
                if (id.empty()) return nullptr;
                for (const auto& v : versions.list) {
                    if (v.id == id) return &v;
                }
                return nullptr;
            }

            void fillVersionFilters() {
                const bool useInst = ProjectBrowser::usesInstance(route.kind);
                verInstCombo->SetVisible(useInst);
                if (useInst) {
                    const std::string target = host.targetInstance ? host.targetInstance() : std::string();
                    std::vector<std::wstring> labels{I18n::trw("ui.downloads.instance.none")};
                    std::vector<std::string> keys;
                    int sel = 0;
                    for (const auto& e : Instances::list()) {
                        keys.push_back(e.key);
                        labels.push_back(Platform::widen(e.info.id));
                        if (e.key == target) sel = (int) keys.size();
                    }
                    if (labels != shownInstLabels || keys != instKeys) {
                        suppressCombo = true;
                        shownInstLabels = labels;
                        instKeys = std::move(keys);
                        verInstCombo->SetItems(labels);
                        suppressCombo = false;
                    }
                    if (verInstCombo->GetSelectedIndex() != sel) {
                        suppressCombo = true;
                        verInstCombo->SetSelectedIndex(sel);
                        suppressCombo = false;
                    }
                }

                // Game versions
                std::vector<std::wstring> vLabels{I18n::trw("ui.downloads.filter.all_versions")};
                std::vector<std::string> vKeys{std::string()};
                for (const auto& v : Catalog::minecraft().list) {
                    if (v.type == "release") {
                        vKeys.push_back(v.id);
                        vLabels.push_back(Platform::widen(v.id));
                    }
                }
                if (!versionFilter.empty() && std::find(vKeys.begin(), vKeys.end(), versionFilter) == vKeys.end()) {
                    vKeys.insert(vKeys.begin() + 1, versionFilter);
                    vLabels.insert(vLabels.begin() + 1, Platform::widen(versionFilter));
                }
                int vSel = 0;
                for (size_t i = 0; i < vKeys.size(); ++i) {
                    if (vKeys[i] == versionFilter) vSel = (int) i;
                }
                if (vLabels != shownVerFilterLabels || vKeys != verFilterChoices) {
                    suppressCombo = true;
                    shownVerFilterLabels = vLabels;
                    verFilterChoices = std::move(vKeys);
                    verGameCombo->SetItems(vLabels);
                    suppressCombo = false;
                }
                if (verGameCombo->GetSelectedIndex() != vSel) {
                    suppressCombo = true;
                    verGameCombo->SetSelectedIndex(vSel);
                    suppressCombo = false;
                }

                // Loaders
                const bool hasL = ProjectBrowser::hasLoaders(route.source, route.kind);
                verLoaderCombo->SetVisible(hasL);
                if (hasL) {
                    std::vector<std::wstring> lLabels{I18n::trw("ui.downloads.filter.all_loaders")};
                    std::vector<std::string> lKeys{std::string()};
                    int lSel = 0;
                    for (const auto& tag : ProjectBrowser::loaderTags(route.source, route.kind)) {
                        lKeys.push_back(tag);
                        lLabels.push_back(Platform::widen(Modrinth::label(tag)));
                        if (tag == loaderFilter) lSel = (int) lKeys.size() - 1;
                    }
                    if (lLabels != shownLoaderFilterLabels || lKeys != loaderFilterChoices) {
                        suppressCombo = true;
                        shownLoaderFilterLabels = lLabels;
                        loaderFilterChoices = std::move(lKeys);
                        verLoaderCombo->SetItems(lLabels);
                        suppressCombo = false;
                    }
                    if (verLoaderCombo->GetSelectedIndex() != lSel) {
                        suppressCombo = true;
                        verLoaderCombo->SetSelectedIndex(lSel);
                        suppressCombo = false;
                    }
                }
            }

            void refreshVersions(const Addons::Versions& versions) {
                fillVersionFilters();
                const std::string target = host.targetInstance ? host.targetInstance() : std::string();
                const auto matched = filteredVersions(versions);
                const std::string prefix = ProjectBrowser::sharedPrefix(versions.list);
                const std::string sep(I18n::tr("common.list_separator"));

                LiveForm::Rows rows;
                std::vector<std::string> ids;
                for (const Addons::Version* v : matched) {
                    std::string games = versionFilter;
                    if (games.empty() && !v->gameVersions.empty()) {
                        games = v->gameVersions.size() > 1
                                ? I18n::trf("ui.downloads.game_range_more", v->gameVersions.back())
                                : v->gameVersions.back();
                    }
                    std::string loadersStr;
                    for (const auto& l : v->loaders) {
                        if (!loadersStr.empty()) loadersStr += sep;
                        loadersStr += Modrinth::label(l);
                    }
                    std::wstring st;
                    const auto instState = ProjectInstaller::state(v->id, route.kind == Addons::Kind::World ? target : std::string());
                    if (instState == ProjectInstaller::State::Running) {
                        st = I18n::trwf("ui.exui.settings.java.installing_percent",
                                        (int) (ProjectInstaller::progress(v->id, route.kind == Addons::Kind::World ? target : std::string()) * 100));
                    } else if (instState == ProjectInstaller::State::Done ||
                               (!target.empty() && ProjectInstaller::installed(*v, route.kind, target))) {
                        st = I18n::trw("ui.downloads.status.installed");
                    } else if (instState == ProjectInstaller::State::Failed) {
                        st = I18n::trw("instances.installer.detail_failed");
                    }
                    rows.push_back({Platform::widen(ProjectBrowser::shortName(*v, prefix, route.hit.title)),
                                    DownloadUi::versionTypeLabel(v->type), Platform::widen(games),
                                    Platform::widen(loadersStr), Platform::widen(v->published.substr(0, 10)),
                                    std::move(st)});
                    ids.push_back(v->id);
                }
                const bool failed = versions.status == Addons::Status::Failed;
                verList->SetEmptyText(versions.status == Addons::Status::Loading
                                              ? I18n::trw("ui.downloads.versions.loading")
                                              : failed ? I18n::trwf("ui.downloads.versions.load_failed", versions.error)
                                                       : I18n::trw("ui.downloads.versions.empty"));
                LiveForm::fill(*verList, shownVerRows, shownVersionIds, std::move(rows), std::move(ids));
                if (!selectedVersionId.empty()) {
                    auto at = std::find(shownVersionIds.begin(), shownVersionIds.end(), selectedVersionId);
                    if (at != shownVersionIds.end() && verList->GetSelectedRow() != (int) (at - shownVersionIds.begin())) {
                        verList->SetSelectedRow((int) (at - shownVersionIds.begin()));
                    }
                } else if (verList->GetSelectedRow() < 0 && !shownVersionIds.empty()) {
                    verList->SetSelectedRow(0);
                    selectedVersionId = shownVersionIds.front();
                }
                verRetryBtn->SetVisible(failed);
                updateVersionBottomBar(versions);
            }

            void updateVersionBottomBar(const Addons::Versions& versions) {
                const std::string target = host.targetInstance ? host.targetInstance() : std::string();
                const int selRow = verList->GetSelectedRow();
                const std::string verId =
                        selRow >= 0 && selRow < (int) shownVersionIds.size() ? shownVersionIds[selRow] : std::string();
                const Addons::Version* v = findVersionById(versions, verId);

                const bool intoInstance = !ProjectInstaller::folder(route.kind).empty() || route.kind == Addons::Kind::World;
                const bool saveAs = intoInstance && Instances::find(target) == nullptr;
                const auto st = v ? ProjectInstaller::state(v->id, route.kind == Addons::Kind::World ? target : std::string())
                                  : ProjectInstaller::State::Idle;
                const bool exactInstalled = v && !saveAs &&
                        ((intoInstance && ProjectInstaller::installed(*v, route.kind, target)) ||
                         (route.kind == Addons::Kind::Modpack && st == ProjectInstaller::State::Done));
                const bool anotherModVersionInstalled = !exactInstalled && v && !saveAs &&
                        route.kind == Addons::Kind::Mod &&
                        isModInstalled(target, route.source, route.hit.id, nullptr);

                std::wstring info;
                if (!v) {
                    info = shownVersionIds.empty() ? L"" : I18n::trw("ui.exui.downloads.select_version");
                } else if (st == ProjectInstaller::State::Running) {
                    const int pct = (int) (ProjectInstaller::progress(
                                                   v->id, route.kind == Addons::Kind::World ? target : std::string()) *
                                           100);
                    info = I18n::trwf(saveAs ? I18n::key("instances.server_builds.progress_downloading_percent")
                                             : I18n::key("ui.exui.downloads.status_installing_percent"),
                                      pct);
                } else {
                    if (const auto* f = v->file()) {
                        info = Platform::widen(f->filename);
                        if (f->size > 0) info += L" (" + DownloadUi::formatBytes((uint64_t) f->size) + L")";
                    }
                    int reqCount = 0;
                    for (const auto& d : v->dependencies) {
                        if (isRequiredDep(d)) ++reqCount;
                    }
                    if (reqCount > 0) {
                        if (!info.empty()) info += L"   ";
                        info += I18n::trw("ui.downloads.project.tab_dependencies") + L": " + std::to_wstring(reqCount);
                    }
                    if (exactInstalled) {
                        if (!info.empty()) info += L"   ";
                        info += I18n::trw("ui.downloads.status.installed");
                    }
                }
                verDetailLabel->SetCaption(info);
                verActionBtn->SetCaption(I18n::trw(
                        saveAs                         ? I18n::key("system.platform.dialog.save_as")
                        : anotherModVersionInstalled   ? I18n::key("ui.exui.downloads.replace_installed")
                        : route.kind == Addons::Kind::Datapack ? I18n::key("common.download")
                                                               : I18n::key("common.install")));
                verActionBtn->SetEnabled(v != nullptr && !exactInstalled && st != ProjectInstaller::State::Running);
            }

            void installSelectedVersion() {
                const auto& versions = Addons::versions(route.source, route.hit.id);
                const int selRow = verList->GetSelectedRow();
                const std::string verId =
                        selRow >= 0 && selRow < (int) shownVersionIds.size() ? shownVersionIds[selRow] : std::string();
                const Addons::Version* chosen = findVersionById(versions, verId);
                if (!chosen) return;
                const Addons::Version copy = *chosen;
                const std::string target = host.targetInstance ? host.targetInstance() : std::string();
                HWND owner = host.hwnd ? host.hwnd() : nullptr;
                confirmAndInstallVersion(owner, copy, route.kind, route.hit.title, route.hit.iconUrl, target,
                                         versionFilter, loaderFilter, host.startModpackSetup);
                Refresh();
            }

            void syncVersionSelector(exui::ComboBox* combo, std::vector<std::string>& ids,
                                     std::vector<std::wstring>& shownLabels, const Addons::Versions& versions) {
                const std::string prefix = ProjectBrowser::sharedPrefix(versions.list);
                std::vector<std::string> nextIds;
                std::vector<std::wstring> nextLabels;
                int sel = 0;
                for (const auto& v : versions.list) {
                    nextIds.push_back(v.id);
                    std::wstring lbl = Platform::widen(ProjectBrowser::shortName(v, prefix, route.hit.title));
                    if (!v.published.empty()) lbl += L" (" + Platform::widen(v.published.substr(0, 10)) + L")";
                    nextLabels.push_back(std::move(lbl));
                    if (v.id == selectedVersionId) sel = (int) nextIds.size() - 1;
                }
                if (nextLabels != shownLabels || nextIds != ids) {
                    suppressCombo = true;
                    shownLabels = nextLabels;
                    ids = std::move(nextIds);
                    combo->SetItems(nextLabels);
                    suppressCombo = false;
                }
                if (!ids.empty() && combo->GetSelectedIndex() != sel) {
                    suppressCombo = true;
                    combo->SetSelectedIndex(sel);
                    suppressCombo = false;
                }
            }

            void refreshChangelog(const Addons::Versions& versions) {
                syncVersionSelector(changelogVerCombo, changelogVerIds, shownChangelogVerLabels, versions);
                const Addons::Version* v = findVersionById(versions, selectedVersionId);
                if (!v && !versions.list.empty()) v = &versions.list.front();
                if (!v) {
                    if (lastChangelogSig != "empty") {
                        lastChangelogSig = "empty";
                        changelogView->SetPlainText(versions.status == Addons::Status::Loading
                                                            ? I18n::trw("ui.downloads.versions.loading")
                                                            : I18n::trw("ui.downloads.versions.no_changelog"));
                    }
                    return;
                }
                const auto& log = Projects::changelog(*v);
                std::string sig = v->id + ":" + std::to_string((int) log.status) + ":" + std::to_string(log.text.size());
                if (sig != lastChangelogSig) {
                    lastChangelogSig = sig;
                    if (log.status == Addons::Status::Loading) {
                        changelogView->SetPlainText(I18n::trw("common.loading"));
                    } else if (!log.text.empty()) {
                        changelogView->SetMarkdown(log.text,
                                                   log.html ? Markdown::Format::Html : Markdown::Format::Markdown);
                    } else {
                        changelogView->SetPlainText(I18n::trw("ui.downloads.versions.no_changelog"));
                    }
                }
                changelogView->RefreshImages();
            }

            void stepGallery(int delta) {
                const auto& detail = Projects::detail(route.source, route.hit.id);
                if (detail.gallery.empty()) return;
                galleryIndex = (galleryIndex + delta + (int) detail.gallery.size()) % (int) detail.gallery.size();
                galleryList->SetSelectedRow(galleryIndex);
                loadedGalleryUrl.clear();
                Refresh();
            }

            void refreshGallery(const Projects::Detail& detail) {
                std::string sig = std::to_string((int) detail.status) + ":" + std::to_string(detail.gallery.size());
                if (sig != lastGallerySig) {
                    lastGallerySig = sig;
                    LiveForm::Rows rows;
                    for (size_t i = 0; i < detail.gallery.size(); ++i) {
                        std::wstring name = !detail.gallery[i].title.empty()
                                ? Platform::widen(detail.gallery[i].title)
                                : L"#" + std::to_wstring(i + 1);
                        rows.push_back({std::move(name)});
                    }
                    galleryList->SetEmptyText(detail.status == Addons::Status::Loading
                                                      ? I18n::trw("ui.downloads.gallery.loading")
                                                      : I18n::trw("ui.exui.downloads.gallery.empty"));
                    LiveForm::fill(*galleryList, shownGalleryRows, std::move(rows));
                    if (galleryIndex >= (int) detail.gallery.size()) galleryIndex = 0;
                    if (!detail.gallery.empty()) galleryList->SetSelectedRow(galleryIndex);
                }
                const bool hasImages = !detail.gallery.empty();
                galleryPrevBtn->SetEnabled(detail.gallery.size() > 1);
                galleryNextBtn->SetEnabled(detail.gallery.size() > 1);
                if (!hasImages) {
                    galleryCaption->SetCaption(L"");
                    galleryView->SetCaption(detail.status == Addons::Status::Loading
                                                    ? I18n::trw("ui.downloads.gallery.loading")
                                                    : I18n::trw("ui.exui.downloads.gallery.empty"));
                    return;
                }
                const auto& img = detail.gallery[std::clamp(galleryIndex, 0, (int) detail.gallery.size() - 1)];
                std::wstring cap = Platform::widen(img.title);
                if (!img.description.empty()) {
                    if (!cap.empty()) cap += L"  ";
                    cap += Platform::widen(img.description);
                }
                galleryCaption->SetCaption(cap);

                const std::string& targetUrl = !img.full.empty() ? img.full : img.thumb;
                const uint64_t gen = WebImageCache::generation();
                if (targetUrl != loadedGalleryUrl || gen != lastImgGen) {
                    lastImgGen = gen;
                    auto entry = WebImageCache::get(targetUrl, img.thumb);
                    if (entry.pixels) {
                        if (targetUrl != loadedGalleryUrl || !galleryView->HasImage()) {
                            loadedGalleryUrl = targetUrl;
                            auto bmp = exui::BitmapFromRgba(entry.pixels->width, entry.pixels->height,
                                                            entry.pixels->rgba);
                            galleryView->SetImage(std::move(bmp), true);
                        }
                    } else if (entry.failed) {
                        galleryView->SetImage(nullptr, true);
                        galleryView->SetCaption(I18n::trw("ui.exui.downloads.gallery.load_failed"));
                    } else {
                        galleryView->SetImage(nullptr, true);
                        galleryView->SetCaption(I18n::trw("ui.exui.downloads.gallery.loading_image"));
                    }
                }
            }

            void flattenPackFolder(const PackContents::Folder& folder, int parentIdx, const std::string& filter,
                                   std::vector<exui::TreeView::Node>& outNodes,
                                   std::vector<PackContents::Item>& outItems) {
                for (const auto& sub : folder.folders) {
                    std::vector<exui::TreeView::Node> subNodes;
                    std::vector<PackContents::Item> subItems;
                    const int folderIdx = (int) outNodes.size();
                    exui::TreeView::Node fNode;
                    fNode.parentIndex = parentIdx;
                    fNode.isFolder = true;
                    fNode.expanded = !filter.empty() || parentIdx < 0;
                    fNode.label = Platform::widen(sub.name) + L" (" + std::to_wstring(sub.total) + L")";
                    outNodes.push_back(std::move(fNode));
                    outItems.emplace_back();
                    const size_t before = outNodes.size();
                    flattenPackFolder(sub, folderIdx, filter, outNodes, outItems);
                    if (!filter.empty() && outNodes.size() == before) {
                        outNodes.pop_back();
                        outItems.pop_back();
                    }
                }
                for (const auto& item : folder.items) {
                    std::string disp = !item.title.empty() ? DownloadUi::displayTitle(item.title, Addons::Kind::Mod)
                                                           : item.name;
                    if (!filter.empty() && !blb::icontains(disp, filter) && !blb::icontains(item.name, filter) &&
                        !blb::icontains(item.title, filter)) {
                        continue;
                    }
                    exui::TreeView::Node n;
                    n.parentIndex = parentIdx;
                    n.label = Platform::widen(disp);
                    if (item.manual) {
                        n.status = I18n::trw("ui.downloads.pack.manual");
                        n.statusColor = WARN_COLOR;
                    } else if (item.bundled) {
                        n.status = I18n::trw("ui.downloads.pack.bundled");
                        n.statusColor = MUTED;
                    } else {
                        n.status = Platform::widen(item.version);
                        n.statusColor = MUTED;
                    }
                    if (item.size > 0) n.detail = DownloadUi::formatBytes((uint64_t) item.size);
                    if (!item.iconUrl.empty()) n.icon = DownloadUi::iconBitmap(item.iconUrl);
                    outNodes.push_back(std::move(n));
                    outItems.push_back(item);
                }
            }

            void refreshPackContents(const Addons::Versions& versions) {
                syncVersionSelector(packVerCombo, packVerIds, shownPackVerLabels, versions);
                const Addons::Version* v = findVersionById(versions, selectedVersionId);
                if (!v && !versions.list.empty()) v = &versions.list.front();
                if (!v) {
                    packStatus->SetCaption(L"");
                    packTree->SetEmptyText(I18n::trw("ui.downloads.pack.no_versions"));
                    return;
                }
                const auto& contents = PackContents::contents(*v);
                if (contents.status == Addons::Status::Loading) {
                    std::wstring msg = I18n::trw("ui.downloads.pack.loading");
                    if (contents.size > 0) {
                        msg += L" (" + std::to_wstring(contents.downloaded * 100 / contents.size) + L"%)";
                    }
                    packStatus->SetCaption(msg);
                    packTree->SetEmptyText(msg);
                    return;
                }
                if (contents.status == Addons::Status::Failed) {
                    std::wstring err = I18n::trwf("ui.downloads.pack.load_failed", contents.error);
                    packStatus->SetCaption(err);
                    packTree->SetEmptyText(err);
                    return;
                }

                const std::string filter = trimmed(packSearch->GetText());
                std::wstring summary;
                if (!contents.minecraft.empty()) summary = L"Minecraft " + Platform::widen(contents.minecraft);
                if (contents.mods > 0) {
                    if (!summary.empty()) summary += L"   ";
                    summary += I18n::trw("ui.downloads.kind.mod") + L": " + std::to_wstring(contents.mods);
                }
                if (contents.bundled > 0) {
                    if (!summary.empty()) summary += L"   ";
                    summary += I18n::trwf("ui.downloads.pack.bundled_count", contents.bundled);
                }
                packStatus->SetCaption(summary);

                std::string sig = v->id + ":" + filter + ":" + std::to_string(contents.root.total) + ":" +
                        std::to_string(contents.mods) + ":" + std::to_string(ModNames::revision());
                if (sig != lastPackSig) {
                    lastPackSig = sig;
                    std::vector<exui::TreeView::Node> nodes;
                    packNodeItems.clear();
                    flattenPackFolder(contents.root, -1, filter, nodes, packNodeItems);
                    packTree->SetEmptyText(filter.empty() ? I18n::trw("ui.downloads.pack.empty")
                                                          : I18n::trw("ui.downloads.pack.no_match"));
                    packTree->SetNodes(std::move(nodes), false);
                }
            }

            void appendDepNodes(Addons::Source src, const std::vector<Addons::Dependency>& deps, int parentIdx,
                                int depth, const std::string& gv, const std::string& ld,
                                std::set<std::string>& ancestors, std::vector<exui::TreeView::Node>& outNodes,
                                std::vector<DepTarget>& outTargets) {
                if (depth > 4) return;
                for (const auto& dep : deps) {
                    const std::string pid = dep.projectId;
                    const auto& resolved = Dependencies::resolve(src, dep, gv, ld);
                    const std::string finalPid = !pid.empty() ? pid : resolved.version.projectId;
                    const auto* brief = !finalPid.empty() ? Projects::brief(src, finalPid) : nullptr;
                    std::string title = brief && !brief->title.empty()
                            ? DownloadUi::displayTitle(brief->title, Addons::Kind::Mod)
                            : (!resolved.version.name.empty() ? resolved.version.name : finalPid);
                    if (title.empty()) title = dep.versionId;

                    const bool isCycle = !finalPid.empty() && ancestors.count(finalPid) > 0;
                    exui::TreeView::Node node;
                    node.parentIndex = parentIdx;
                    node.label = Platform::widen(title);
                    if (isCycle) {
                        node.status = I18n::trw("ui.downloads.dep.cycle");
                        node.statusColor = WARN_COLOR;
                    } else if (dep.incompatible) {
                        node.status = I18n::trw("ui.downloads.dep.incompatible");
                        node.statusColor = DANGER;
                    } else if (dep.embedded) {
                        node.status = I18n::trw("ui.downloads.dep.embedded");
                        node.statusColor = MUTED;
                    } else if (dep.required) {
                        node.status = I18n::trw("ui.downloads.dep.required");
                        node.statusColor = WARN_COLOR;
                    } else {
                        node.status = I18n::trw("ui.downloads.dep.optional");
                        node.statusColor = MUTED;
                    }
                    if (resolved.status == Addons::Status::Loading) {
                        node.detail = I18n::trw("common.loading");
                    } else if (resolved.status == Addons::Status::Failed) {
                        node.detail = I18n::trw("ui.downloads.dep.no_compatible");
                    } else {
                        node.detail = Platform::widen(!resolved.version.number.empty() ? resolved.version.number
                                                                                       : resolved.version.name);
                    }
                    if (brief && !brief->iconUrl.empty()) node.icon = DownloadUi::iconBitmap(brief->iconUrl);

                    const int myIdx = (int) outNodes.size();
                    const bool hasSub = !isCycle && !dep.incompatible && resolved.status == Addons::Status::Ready &&
                            !resolved.version.dependencies.empty() && depth < 4;
                    node.isFolder = hasSub;
                    node.expanded = true;
                    outNodes.push_back(std::move(node));
                    outTargets.push_back({src, finalPid, title});

                    if (hasSub) {
                        if (!finalPid.empty()) ancestors.insert(finalPid);
                        appendDepNodes(src, resolved.version.dependencies, myIdx, depth + 1, gv, ld, ancestors,
                                       outNodes, outTargets);
                        if (!finalPid.empty()) ancestors.erase(finalPid);
                    }
                }
            }

            void refreshDependencies(const Addons::Versions& versions) {
                syncVersionSelector(depsVerCombo, depsVerIds, shownDepsVerLabels, versions);
                const Addons::Version* v = findVersionById(versions, selectedVersionId);
                if (!v && !versions.list.empty()) v = &versions.list.front();
                if (!v) {
                    depsTree->SetEmptyText(I18n::trw("ui.downloads.deps.no_versions"));
                    return;
                }
                const std::string gv = pickPreferred(v->gameVersions, versionFilter, true);
                const std::string ld = pickPreferred(v->loaders, loaderFilter, false);

                std::vector<exui::TreeView::Node> nodes;
                std::vector<DepTarget> targets;
                std::set<std::string> ancestors{route.hit.id};
                appendDepNodes(route.source, v->dependencies, -1, 0, gv, ld, ancestors, nodes, targets);

                std::string sig = v->id + ":" + std::to_string(nodes.size()) + ":" + std::to_string(ModNames::revision());
                for (const auto& n : nodes) sig += "|" + Platform::narrow(n.label) + ":" + Platform::narrow(n.detail);
                if (sig != lastDepsSig) {
                    lastDepsSig = sig;
                    depNodeTargets = std::move(targets);
                    depsTree->SetEmptyText(I18n::trw("ui.downloads.deps.empty"));
                    depsTree->SetNodes(std::move(nodes), true);
                }
            }

            void layoutOverview() {
                const int w = overviewPanel->GetWidth(), h = overviewPanel->GetHeight();
                if (w <= 0 || h <= 0) return;
                const int pad = 10;
                const int sideW = std::clamp(w * 26 / 100, 195, 240);
                const int mainW = std::max(200, w - pad * 2 - sideW - 10);
                int topY = pad;
                if (hasMcmod) {
                    const int oW = DownloadUi::measureBtn(origIntroBtn, 78);
                    const int mW = DownloadUi::measureBtn(mcmodIntroBtn, 72);
                    origIntroBtn->SetBounds(pad, pad, oW, 24);
                    mcmodIntroBtn->SetBounds(pad + oW + 6, pad, mW, 24);
                    mcmodLink->SetBounds(pad + oW + mW + 16, pad, std::max(80, mainW - oW - mW - 20), 24);
                    topY = pad + 30;
                }
                introView->SetBounds(pad, topY, mainW, std::max(80, h - topY - pad));
                metaScroll->SetBounds(pad + mainW + 10, pad, sideW, std::max(80, h - pad * 2));
            }

            void layout() {
                const int w = GetWidth(), h = GetHeight();
                if (w <= 0 || h <= 0) return;
                const int pad = 12;

                // Header area (height = 68px)
                const int backW = DownloadUi::measureBtn(backBtn, 62);
                const int webW = DownloadUi::measureBtn(websiteBtn, 112);
                const int platW = route.alternates.size() > 1 ? 104 : 0;
                backBtn->SetBounds(pad, pad, backW, 28);
                iconBox->SetBounds(pad + backW + 10, pad, 48, 48);

                int rightX = w - pad;
                websiteBtn->SetBounds(rightX - webW, pad, webW, 28);
                rightX -= webW + 6;
                if (platW > 0) {
                    platformCombo->SetBounds(rightX - platW, pad, platW, 28);
                    rightX -= platW + 6;
                }

                const int textX = pad + backW + 10 + 48 + 10;
                const int textW = std::max(100, rightX - textX);
                titleLabel->SetBounds(textX, pad - 1, textW, 22);
                const int authW = std::min(160, std::max(60, textW / 2));
                authorLink->SetBounds(textX, pad + 22, authW, 18);
                statsLabel->SetBounds(textX + authW + 8, pad + 22, std::max(40, textW - authW - 8), 18);
                summaryLabel->SetBounds(textX, pad + 42, std::max(100, w - pad - textX), 18);

                // Flush TabBar
                const int tabY = pad + 64;
                const int tabH = 34;
                tabBar->SetBounds(0, tabY, w, tabH);

                const int bodyY = tabY + tabH;
                const int bodyH = std::max(100, h - bodyY);
                overviewPanel->SetBounds(0, bodyY, w, bodyH);
                versionsPanel->SetBounds(0, bodyY, w, bodyH);
                changelogPanel->SetBounds(0, bodyY, w, bodyH);
                galleryPanel->SetBounds(0, bodyY, w, bodyH);
                packPanel->SetBounds(0, bodyY, w, bodyH);
                depsPanel->SetBounds(0, bodyY, w, bodyH);

                layoutOverview();

                // Versions tab layout
                {
                    const int vp = 10;
                    const int innerW = std::max(200, w - vp * 2);
                    int x = vp;
                    if (ProjectBrowser::usesInstance(route.kind)) {
                        const int iw = std::clamp(innerW * 24 / 100, 140, 200);
                        verInstCombo->SetBounds(x, vp, iw, 28);
                        x += iw + 6;
                    }
                    verGameCombo->SetBounds(x, vp, 114, 28);
                    x += 120;
                    if (ProjectBrowser::hasLoaders(route.source, route.kind)) {
                        verLoaderCombo->SetBounds(x, vp, 112, 28);
                        x += 118;
                    }
                    verTypeCombo->SetBounds(x, vp, 94, 28);
                    const int refW = DownloadUi::measureBtn(verRefreshBtn, 68);
                    verRefreshBtn->SetBounds(w - vp - refW, vp, refW, 28);

                    const int botY = bodyH - vp - 28;
                    const int listY = vp + 34;
                    verList->SetBounds(vp, listY, innerW, std::max(80, botY - listY - 8));
                    const int ca = std::max(240, innerW - 22);
                    const int cType = 68, cGame = 88, cDate = 86, cStat = 88;
                    const int cLoad = 108;
                    verList->SetColumnWidth(0, std::max(120, ca - cType - cGame - cLoad - cDate - cStat));
                    verList->SetColumnWidth(1, cType);
                    verList->SetColumnWidth(2, cGame);
                    verList->SetColumnWidth(3, cLoad);
                    verList->SetColumnWidth(4, cDate);
                    verList->SetColumnWidth(5, cStat);

                    const int actW = DownloadUi::measureBtn(verActionBtn, 86);
                    const int retW = DownloadUi::measureBtn(verRetryBtn, 68);
                    verActionBtn->SetBounds(w - vp - actW, botY, actW, 28);
                    verRetryBtn->SetBounds(w - vp - actW - 6 - retW, botY, retW, 28);
                    verDetailLabel->SetBounds(vp, botY, std::max(80, innerW - actW - retW - 18), 28);
                }

                // Changelog tab layout
                {
                    const int vp = 10;
                    changelogVerCombo->SetBounds(vp, vp, std::min(340, std::max(180, w - vp * 2)), 28);
                    changelogView->SetBounds(vp, vp + 34, std::max(120, w - vp * 2), std::max(80, bodyH - vp * 2 - 34));
                }

                // Gallery tab layout
                {
                    const int vp = 10;
                    const int listW = std::clamp(w * 24 / 100, 150, 220);
                    const int botY = bodyH - vp - 28;
                    galleryList->SetBounds(vp, vp, listW, std::max(80, bodyH - vp * 2));
                    galleryList->SetColumnWidth(0, std::max(100, listW - 20));
                    const int rx = vp + listW + 10;
                    const int rw = std::max(120, w - rx - vp);
                    galleryView->SetBounds(rx, vp, rw, std::max(80, botY - vp - 8));
                    const int prevW = DownloadUi::measureBtn(galleryPrevBtn, 68);
                    const int nextW = DownloadUi::measureBtn(galleryNextBtn, 68);
                    galleryNextBtn->SetBounds(w - vp - nextW, botY, nextW, 28);
                    galleryPrevBtn->SetBounds(w - vp - nextW - 6 - prevW, botY, prevW, 28);
                    galleryCaption->SetBounds(rx, botY, std::max(60, rw - prevW - nextW - 16), 28);
                }

                // Pack contents tab layout
                {
                    const int vp = 10;
                    const int innerW = std::max(200, w - vp * 2);
                    const int comboW = std::clamp(innerW * 38 / 100, 240, 340);
                    packVerCombo->SetBounds(vp, vp, comboW, 28);
                    packSearch->SetBounds(vp + comboW + 6, vp, std::max(120, innerW - comboW - 6), 28);
                    packStatus->SetBounds(vp, vp + 34, innerW, 20);
                    const int sizeW = 84;
                    const int verW = std::clamp(innerW * 38 / 100, 220, 380);
                    packTree->SetColumns(I18n::trw("common.name"), I18n::trw("common.version"), verW,
                                         I18n::trw("common.size"), sizeW);
                    packTree->SetBounds(vp, vp + 58, innerW, std::max(80, bodyH - vp - 58 - vp));
                }

                // Dependencies tab layout
                {
                    const int vp = 10;
                    const int innerW = std::max(200, w - vp * 2);
                    depsVerCombo->SetBounds(vp, vp, std::min(340, innerW), 28);
                    const int depVerW = std::clamp(innerW * 28 / 100, 160, 280);
                    depsTree->SetColumns(I18n::trw("common.name"), I18n::trw("common.status"), 110,
                                         I18n::trw("common.version"), depVerW);
                    depsTree->SetBounds(vp, vp + 34, innerW, std::max(80, bodyH - vp * 2 - 34));
                }
            }
        };
    } // namespace

    void confirmAndInstallVersion(HWND parent, const Addons::Version& version, Addons::Kind kind,
                                  const std::string& title, const std::string& iconUrl,
                                  const std::string& instanceKey, const std::string& fallbackGameVersion,
                                  const std::string& fallbackLoader,
                                  const std::function<void(const ModpackSetup&)>& onModpack) {
        const Instances::Entry* entry = Instances::find(instanceKey);

        if (kind == Addons::Kind::Modpack) {
            auto setup = ModpackSetup::fromProject(version, title);
            if (!setup) return;
            if (Installer::running()) {
                message(parent, I18n::trw("ui.exui.downloads.busy_installing_modpack"),
                        I18n::trw("system.features.downloads"));
                return;
            }
            if (onModpack) onModpack(*setup);
            return;
        }

        if (kind == Addons::Kind::Datapack) {
            std::filesystem::path start = entry ? entry->gameDirectory / "saves" : Platform::exeDirectory();
            if (auto folder = Platform::pickFolder(start)) {
                ProjectInstaller::saveTo(version, *folder, title, iconUrl);
            }
            return;
        }

        if (kind == Addons::Kind::World) {
            if (entry) {
                ProjectInstaller::installWorld(version, title, instanceKey, iconUrl);
            } else {
                ProjectInstaller::saveAs(version, title, iconUrl);
            }
            return;
        }

        const bool saveAs = entry == nullptr;
        if (kind == Addons::Kind::Mod &&
            std::any_of(version.dependencies.begin(), version.dependencies.end(), isRequiredDep)) {
            std::string gv, ld;
            if (entry) {
                gv = entry->info.minecraft_version;
                ld = ProjectInstaller::loaderOf(instanceKey);
                ModManager::prepare(instanceKey);
                const bool allPresent = std::all_of(
                        version.dependencies.begin(), version.dependencies.end(), [&](const Addons::Dependency& dep) {
                            if (!isRequiredDep(dep)) return true;
                            std::string pid = ModManager::dependencyProject(dep);
                            return !pid.empty() && isModInstalled(instanceKey, version.source, pid, nullptr);
                        });
                if (allPresent) {
                    ProjectInstaller::install(version, kind, title, instanceKey, std::vector<Addons::Version>{},
                                              iconUrl);
                    return;
                }
            } else {
                gv = pickPreferred(version.gameVersions, fallbackGameVersion, true);
                ld = pickPreferred(version.loaders, fallbackLoader, false);
            }
            PrerequisitesDialog dlg;
            dlg.open(parent, version, title, iconUrl, saveAs, instanceKey, gv, ld);
            return;
        }

        if (saveAs) {
            ProjectInstaller::saveAs(version, title, iconUrl);
        } else {
            ProjectInstaller::install(version, kind, title, instanceKey, std::nullopt, iconUrl);
        }
    }

    std::shared_ptr<ProjectDetailDownloadPanel> createDownloadProjectPanel() {
        return std::make_shared<DownloadProjectPanelImpl>();
    }
} // namespace ForgottenMelody
