#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/DownloadPanels.h"
#include "app/downloads/Addons.h"
#include "app/downloads/Authors.h"
#include "app/downloads/ModNames.h"
#include "app/system/Platform.h"
#include "ui/exui/Resources.h"
#include "ui/exui/Window.h"
#include "ui/exui/widgets/Button.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ListView.h"

#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

namespace ForgottenMelody {

    namespace {
        namespace blb = b_launcher_base;
        constexpr Gdiplus::ARGB MUTED = 0x96000000;

        std::wstring kindDisplayName(Addons::Kind kind) {
            switch (kind) {
                case Addons::Kind::Mod: return I18n::trw("ui.downloads.kind.mod");
                case Addons::Kind::Modpack: return I18n::trw("ui.downloads.kind.modpack");
                case Addons::Kind::ResourcePack: return I18n::trw("ui.downloads.kind.resourcepack");
                case Addons::Kind::Shader: return I18n::trw("ui.downloads.kind.shader");
                case Addons::Kind::Datapack: return I18n::trw("ui.downloads.kind.datapack");
                case Addons::Kind::World: return I18n::trw("ui.downloads.kind.world");
            }
            return {};
        }

        class AvatarBox : public exui::Widget {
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

        class DownloadAuthorPanelImpl : public AuthorDownloadPanel {
        public:
            DownloadAuthorPanelImpl() {
                m_paints = false;
                backBtn = &Add<exui::Button>();
                backBtn->OnClick = [this] {
                    if (host.goBack) host.goBack();
                };
                avatarBox = &Add<AvatarBox>();

                nameLabel = &Add<exui::Label>();
                nameLabel->SetFont(exui::DisplayFontFamily(), 15.f, Gdiplus::FontStyleBold);
                nameLabel->SetTextColor(0xE6000000);
                nameLabel->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

                metaLabel = &Add<exui::Label>();
                metaLabel->SetTextColor(MUTED);
                metaLabel->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

                bioLabel = &Add<exui::Label>();
                bioLabel->SetTextColor(MUTED);
                bioLabel->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

                websiteBtn = &Add<exui::Button>();
                websiteBtn->OnClick = [this] {
                    if (!profileUrl.empty()) Platform::openUrl(profileUrl);
                };

                searchBox = &Add<exui::EditBox>();
                searchBox->OnTextChanged = [this](const std::wstring&) {
                    lastSig.clear();
                    Refresh();
                };
                refreshBtn = &Add<exui::Button>();
                refreshBtn->OnClick = [this] {
                    Authors::refresh(route.authorKind, route.authorId);
                    lastSig.clear();
                    Refresh();
                };

                list = &Add<exui::ListView>();
                list->InsertColumn(L"", 240);
                list->InsertColumn(L"", 88);
                list->InsertColumn(L"", 100);
                list->InsertColumn(L"", 96);
                list->SetRowHeight(26);
                list->OnDoubleClick = [this](int row) { openProjectRow(row); };

                ApplyLanguage();
            }

            void OpenRoute(const DownloadRoute& nextRoute) override {
                route = nextRoute;
                profileUrl.clear();
                shownAvatarUrl.clear();
                avatarBox->setBitmap(nullptr);
                searchBox->SetText(L"");
                lastSig.clear();
                shownRows.clear();
                shownProjects.clear();
                list->ClearRows();
                Refresh();
            }

            void Refresh() override {
                if (route.authorId.empty()) return;
                const auto& profile =
                        Authors::profile(route.authorKind, route.authorId, route.authorName, route.authorAvatar);

                const std::string displayName = !profile.name.empty() ? profile.name : route.authorName;
                nameLabel->SetCaption(Platform::widen(displayName));

                std::wstring meta;
                if (!profile.projects.empty()) {
                    meta = I18n::trwf(profile.projects.size() == 1 ? I18n::key("ui.downloads.author.projects_one")
                                                                   : I18n::key("ui.downloads.author.projects_other"),
                                      profile.projects.size());
                }
                if (profile.downloads > 0) {
                    if (!meta.empty()) meta += L"   ";
                    meta += I18n::trwf(profile.downloads == 1 ? I18n::key("ui.downloads.author.downloads_one")
                                                              : I18n::key("ui.downloads.author.downloads_other"),
                                       Addons::count(profile.downloads));
                }
                if (!profile.joined.empty()) {
                    if (!meta.empty()) meta += L"   ";
                    meta += I18n::trwf("ui.downloads.author.joined", profile.joined.substr(0, 10));
                }
                metaLabel->SetCaption(meta);
                bioLabel->SetCaption(Platform::widen(profile.bio));

                profileUrl = profile.url;
                websiteBtn->SetVisible(!profileUrl.empty());

                const std::string avatarUrl = !profile.avatar.empty() ? profile.avatar : route.authorAvatar;
                if (!avatarUrl.empty() && avatarUrl != shownAvatarUrl) {
                    if (auto bmp = DownloadUi::iconBitmap(avatarUrl)) {
                        shownAvatarUrl = avatarUrl;
                        avatarBox->setBitmap(std::move(bmp));
                    }
                }

                const std::string query = trimmed(searchBox->GetText());
                std::string sig = std::to_string((int) profile.status) + ":" + std::to_string(profile.projects.size()) +
                        ":" + query + ":" + std::to_string(ModNames::revision());
                if (sig != lastSig) {
                    lastSig = sig;
                    LiveForm::Rows rows;
                    shownProjects.clear();
                    for (const auto& p : profile.projects) {
                        std::string title = DownloadUi::displayTitle(p.hit.title, p.kind);
                        if (!query.empty() && !blb::icontains(title, query) && !blb::icontains(p.hit.title, query) &&
                            !blb::icontains(p.hit.description, query)) {
                            continue;
                        }
                        rows.push_back({Platform::widen(title), kindDisplayName(p.kind),
                                        p.hit.downloads > 0 ? Platform::widen(Addons::count(p.hit.downloads)) : L"",
                                        Platform::widen(p.updated.substr(0, 10))});
                        shownProjects.push_back(p);
                    }
                    list->SetEmptyText(profile.status == Addons::Status::Loading
                                               ? I18n::trw("ui.downloads.author.loading")
                                               : profile.status == Addons::Status::Failed
                                               ? I18n::trwf("ui.downloads.author.load_failed", profile.error)
                                               : I18n::trw("ui.downloads.author.empty"));
                    LiveForm::fill(*list, shownRows, std::move(rows));
                }
            }

            void ApplyLanguage() override {
                backBtn->SetCaption(I18n::trw("common.back"));
                websiteBtn->SetCaption(I18n::trw("ui.downloads.project.links"));
                searchBox->SetPlaceholder(I18n::trw("ui.downloads.filter.search_hint"));
                refreshBtn->SetCaption(I18n::trw("common.refresh"));
                list->SetColumnTitle(0, I18n::trw("common.name"));
                list->SetColumnTitle(1, I18n::trw("common.type"));
                list->SetColumnTitle(2, I18n::trw("ui.downloads.versions.col_downloads"));
                list->SetColumnTitle(3, I18n::trw("ui.downloads.versions.col_published"));
                lastSig.clear();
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
                if (wp == VK_RETURN && focused == list) {
                    openProjectRow(list->GetSelectedRow());
                    result = 0;
                    return true;
                }
                return false;
            }

        protected:
            void OnBoundsChanged() override { layout(); }

        private:
            DownloadRoute route;
            std::string profileUrl, shownAvatarUrl, lastSig;
            exui::Button *backBtn = nullptr, *websiteBtn = nullptr, *refreshBtn = nullptr;
            AvatarBox* avatarBox = nullptr;
            exui::Label *nameLabel = nullptr, *metaLabel = nullptr, *bioLabel = nullptr;
            exui::EditBox* searchBox = nullptr;
            exui::ListView* list = nullptr;
            LiveForm::Rows shownRows;
            std::vector<Authors::Project> shownProjects;

            void openProjectRow(int row) {
                if (row < 0 || row >= (int) shownProjects.size()) return;
                const auto& p = shownProjects[row];
                if (route.authorKind == Authors::Kind::Mcmod) {
                    if (!p.hit.pageUrl.empty()) Platform::openUrl(p.hit.pageUrl);
                    return;
                }
                DownloadRoute sub;
                sub.view = DownloadRoute::View::Project;
                sub.source = route.authorKind == Authors::Kind::CurseForge ? Addons::Source::CurseForge
                                                                           : Addons::Source::Modrinth;
                sub.kind = p.kind;
                sub.hit = p.hit;
                if (host.openRoute) host.openRoute(sub);
            }

            void layout() {
                const int w = GetWidth(), h = GetHeight();
                if (w <= 0 || h <= 0) return;
                const int pad = 12;
                const int backW = DownloadUi::measureBtn(backBtn, 62);
                const int webW = DownloadUi::measureBtn(websiteBtn, 72);
                backBtn->SetBounds(pad, pad, backW, 28);
                avatarBox->SetBounds(pad + backW + 10, pad, 48, 48);
                websiteBtn->SetBounds(w - pad - webW, pad, webW, 28);

                const int tx = pad + backW + 10 + 48 + 10;
                const int tw = std::max(100, w - pad - webW - 8 - tx);
                nameLabel->SetBounds(tx, pad - 1, tw, 22);
                metaLabel->SetBounds(tx, pad + 22, tw, 18);
                bioLabel->SetBounds(tx, pad + 42, std::max(100, w - pad - tx), 18);

                const int barY = pad + 66;
                const int refW = DownloadUi::measureBtn(refreshBtn, 68);
                searchBox->SetBounds(pad, barY, std::max(120, w - pad * 2 - refW - 6), 28);
                refreshBtn->SetBounds(w - pad - refW, barY, refW, 28);

                const int listY = barY + 34;
                list->SetBounds(pad, listY, std::max(120, w - pad * 2), std::max(80, h - listY - pad));
                const int ca = std::max(200, w - pad * 2 - 22);
                const int cType = 84, cDl = 92, cDate = 94;
                list->SetColumnWidth(0, std::max(120, ca - cType - cDl - cDate));
                list->SetColumnWidth(1, cType);
                list->SetColumnWidth(2, cDl);
                list->SetColumnWidth(3, cDate);
            }
        };
    } // namespace

    std::shared_ptr<AuthorDownloadPanel> createDownloadAuthorPanel() {
        return std::make_shared<DownloadAuthorPanelImpl>();
    }
} // namespace ForgottenMelody
