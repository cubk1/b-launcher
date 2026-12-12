#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/DownloadPanels.h"
#include "app/downloads/Aggregate.h"
#include "app/downloads/ProjectInstaller.h"
#include "app/instances/Instances.h"
#include "app/system/Platform.h"
#include "app/system/WebImageCache.h"
#include "ui/exui/Resources.h"
#include "ui/exui/Window.h"
#include "ui/exui/widgets/Button.h"
#include "ui/exui/widgets/ComboBox.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ScrollBar.h"

#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ForgottenMelody {

    namespace {
        constexpr Gdiplus::ARGB MUTED = 0x96000000;
        constexpr Gdiplus::ARGB DANGER = 0xFFB02020;

        std::optional<Addons::Kind> kindOfType(const std::string& type) {
            if (type == "mod") return Addons::Kind::Mod;
            if (type == "modpack") return Addons::Kind::Modpack;
            if (type == "resourcepack") return Addons::Kind::ResourcePack;
            if (type == "shader") return Addons::Kind::Shader;
            if (type == "datapack") return Addons::Kind::Datapack;
            if (type == "world") return Addons::Kind::World;
            return std::nullopt;
        }

        std::wstring typeDisplayLabel(const std::string& type) {
            if (type == "mod") return I18n::trw("ui.downloads.type.mod");
            if (type == "modpack") return I18n::trw("ui.downloads.kind.modpack");
            if (type == "resourcepack") return I18n::trw("ui.downloads.type.resourcepack");
            if (type == "shader") return I18n::trw("ui.downloads.type.shader");
            if (type == "datapack") return I18n::trw("ui.downloads.kind.datapack");
            if (type == "plugin") return I18n::trw("ui.downloads.type.plugin");
            return Platform::widen(type);
        }

        // Scrollable retro card-list for Aggregate Search results.
        class AggregateResultList : public exui::Widget {
        public:
            struct Row {
                std::wstring title;
                std::wstring subtitle;
                std::wstring summary;
                std::wstring downloads;
                std::wstring badges;
                std::string iconUrl;
            };

            std::function<void(int)> OnOpen;

            AggregateResultList() {
                SetTabStop(true);
                bar = &Add<exui::ScrollBar>();
                bar->SetVisible(false);
                bar->SetLineStep(ROW_H / 2);
                bar->OnScroll = [this](int pos) {
                    scroll = pos;
                    Invalidate();
                };
            }

            void setRows(std::vector<Row> next) {
                rows = std::move(next);
                std::erase_if(icons, [&](const auto& pair) {
                    return std::none_of(rows.begin(), rows.end(),
                                        [&](const Row& r) { return r.iconUrl == pair.first; });
                });
                scroll = 0;
                hovered = -1;
                selected = rows.empty() ? -1 : 0;
                layout();
                Invalidate();
            }

            void setEmptyMessage(std::wstring text) {
                if (text != emptyMsg) {
                    emptyMsg = std::move(text);
                    Invalidate();
                }
            }

            void pollIcons() {
                bool changed = false;
                for (const Row& r : rows) {
                    if (r.iconUrl.empty()) continue;
                    auto& bmp = icons[r.iconUrl];
                    if (!bmp) {
                        bmp = DownloadUi::iconBitmap(r.iconUrl);
                        if (bmp) changed = true;
                    }
                }
                if (changed) Invalidate();
            }

            int selectedIndex() const noexcept { return selected; }

            void OnPaint(Gdiplus::Graphics& g) override {
                using namespace Gdiplus;
                layout();
                SolidBrush bg(Color(0xD2FFFFFF));
                g.FillRectangle(&bg, 0, 0, GetWidth(), GetHeight());
                Pen border(Color(0x50000000));
                g.DrawRectangle(&border, 0, 0, GetWidth() - 1, GetHeight() - 1);

                const Rect view(INSET, INSET, std::max(0, GetWidth() - 2 * INSET - (bar->IsVisible() ? BAR_W : 0)),
                                std::max(0, GetHeight() - 2 * INSET));
                g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
                g.SetInterpolationMode(InterpolationModeBilinear);

                FontFamily dispFam(exui::DisplayFontFamily().c_str());
                FontFamily bodyFam(exui::DefaultFontFamily().c_str());
                const FontFamily* titleFam = dispFam.GetLastStatus() == Ok
                        ? &dispFam
                        : (bodyFam.GetLastStatus() == Ok ? &bodyFam : FontFamily::GenericSansSerif());
                const FontFamily* normFam =
                        bodyFam.GetLastStatus() == Ok ? &bodyFam : FontFamily::GenericSansSerif();
                Font titleFont(titleFam, 13.f, FontStyleBold, UnitPixel);
                Font bodyFont(normFam, 12.f, FontStyleRegular, UnitPixel);

                StringFormat leftFmt(StringFormatFlagsNoWrap);
                leftFmt.SetTrimming(StringTrimmingEllipsisCharacter);
                leftFmt.SetLineAlignment(StringAlignmentCenter);

                StringFormat rightFmt(StringFormatFlagsNoWrap);
                rightFmt.SetAlignment(StringAlignmentFar);
                rightFmt.SetLineAlignment(StringAlignmentCenter);

                const auto saved = g.Save();
                g.SetClip(view, CombineModeIntersect);

                if (rows.empty()) {
                    StringFormat center;
                    center.SetAlignment(StringAlignmentCenter);
                    center.SetLineAlignment(StringAlignmentCenter);
                    exui::DrawCrispText(g, emptyMsg, bodyFont,
                                        RectF((REAL) view.X, (REAL) view.Y, (REAL) view.Width, (REAL) view.Height),
                                        center, MUTED);
                    g.Restore(saved);
                    return;
                }

                const COLORREF accent = GetWindow() ? GetWindow()->GetBaseColor() : RGB(70, 130, 195);
                const BYTE ar = GetRValue(accent), ag = GetGValue(accent), ab = GetBValue(accent);
                SolidBrush selBrush(Color(0x66, ar, ag, ab));
                SolidBrush hoverBrush(Color(0x33, ar, ag, ab));
                constexpr ARGB inkColor = 0xEC000000;
                SolidBrush placeholder(Color(0x1C000000));
                Pen divider(Color(0x18000000));

                const int first = std::max(0, scroll / ROW_H);
                for (int i = first; i < (int) rows.size(); ++i) {
                    const int y = view.Y + i * ROW_H - scroll;
                    if (y >= view.GetBottom()) break;
                    if (i == selected) {
                        g.FillRectangle(&selBrush, view.X, y, view.Width, ROW_H);
                    } else if (i == hovered) {
                        g.FillRectangle(&hoverBrush, view.X, y, view.Width, ROW_H);
                    }
                    if (i > 0) g.DrawLine(&divider, view.X + 8, y, view.GetRight() - 8, y);

                    const Row& r = rows[i];
                    RectF iconRect((REAL) view.X + 10, (REAL) y + 10, (REAL) ICON, (REAL) ICON);
                    auto it = icons.find(r.iconUrl);
                    if (it != icons.end() && it->second) {
                        g.DrawImage(it->second.get(), iconRect);
                    } else {
                        g.FillRectangle(&placeholder, iconRect);
                    }

                    const REAL tx = (REAL) view.X + 10 + ICON + 10;
                    const REAL rightEdge = (REAL) view.GetRight() - 10;

                    const REAL dlW = 104.f;
                    exui::DrawCrispText(g, r.downloads, bodyFont, RectF(rightEdge - dlW, (REAL) y + 6, dlW, 20),
                                        rightFmt, MUTED);

                    RectF titleArea(tx, (REAL) y + 6, std::max(40.f, rightEdge - dlW - 8 - tx), 20);
                    const SizeF measured = exui::MeasureCrispText(g, r.title, titleFont, titleArea, leftFmt);
                    exui::DrawCrispText(g, r.title, titleFont, titleArea, leftFmt, inkColor);
                    if (!r.subtitle.empty()) {
                        const REAL subX = tx + std::min(measured.Width, titleArea.Width) + 8;
                        if (subX + 20 < titleArea.GetRight()) {
                            exui::DrawCrispText(g, r.subtitle, bodyFont,
                                                RectF(subX, (REAL) y + 6, titleArea.GetRight() - subX, 20), leftFmt,
                                                MUTED);
                        }
                    }

                    const REAL badgeW = 160.f;
                    exui::DrawCrispText(g, r.badges, bodyFont, RectF(rightEdge - badgeW, (REAL) y + 30, badgeW, 18),
                                        rightFmt, MUTED);
                    exui::DrawCrispText(g, r.summary, bodyFont,
                                        RectF(tx, (REAL) y + 30, std::max(40.f, rightEdge - badgeW - 8 - tx), 18),
                                        leftFmt, MUTED);
                }
                g.Restore(saved);
            }

            bool OnMouseMove(int x, int y, UINT) override {
                const int next = rowAt(x, y);
                if (next != hovered) {
                    hovered = next;
                    Invalidate();
                }
                return true;
            }
            void OnMouseLeave() override {
                if (hovered != -1) {
                    hovered = -1;
                    Invalidate();
                }
            }
            bool OnMouseDown(int x, int y, UINT button) override {
                if (button != VK_LBUTTON) return false;
                const int hit = rowAt(x, y);
                if (hit >= 0) {
                    selected = hit;
                    pressed = hit;
                    Invalidate();
                }
                return true;
            }
            bool OnMouseUp(int x, int y, UINT button) override {
                if (button != VK_LBUTTON) return false;
                const int p = pressed;
                pressed = -1;
                const int hit = rowAt(x, y);
                if (p >= 0 && hit == p && OnOpen) OnOpen(hit);
                return true;
            }
            bool OnMouseWheel(int delta, int, int) override {
                if (!bar->IsVisible()) return false;
                bar->ScrollBy(-delta * ROW_H / WHEEL_DELTA);
                return true;
            }
            bool OnKeyDown(UINT vk, UINT) override {
                if (rows.empty()) return false;
                if (vk == VK_UP) {
                    moveSelection(-1);
                    return true;
                }
                if (vk == VK_DOWN) {
                    moveSelection(1);
                    return true;
                }
                if (vk == VK_PRIOR) {
                    moveSelection(-std::max(1, (GetHeight() - 2 * INSET) / ROW_H));
                    return true;
                }
                if (vk == VK_NEXT) {
                    moveSelection(std::max(1, (GetHeight() - 2 * INSET) / ROW_H));
                    return true;
                }
                if (vk == VK_RETURN && selected >= 0 && OnOpen) {
                    OnOpen(selected);
                    return true;
                }
                return false;
            }

        protected:
            void OnBoundsChanged() override { layout(); }

        private:
            static constexpr int ROW_H = 56, ICON = 36, INSET = 2, BAR_W = 10;
            exui::ScrollBar* bar = nullptr;
            std::vector<Row> rows;
            std::map<std::string, std::shared_ptr<Gdiplus::Bitmap>> icons;
            std::wstring emptyMsg;
            int scroll = 0, hovered = -1, pressed = -1, selected = -1;

            void moveSelection(int delta) {
                selected = std::clamp((selected < 0 ? 0 : selected) + delta, 0, (int) rows.size() - 1);
                ensureVisible(selected);
                Invalidate();
            }

            void ensureVisible(int idx) {
                const int viewH = std::max(0, GetHeight() - 2 * INSET);
                const int top = idx * ROW_H;
                const int bottom = top + ROW_H;
                if (top < scroll) scroll = top;
                else if (bottom > scroll + viewH) scroll = bottom - viewH;
                layout();
            }

            int rowAt(int x, int y) const {
                const int right = GetWidth() - INSET - (bar->IsVisible() ? BAR_W : 0);
                if (x < INSET || x >= right || y < INSET || y >= GetHeight() - INSET) return -1;
                const int idx = (y - INSET + scroll) / ROW_H;
                return idx >= 0 && idx < (int) rows.size() ? idx : -1;
            }

            void layout() {
                const int viewH = std::max(0, GetHeight() - 2 * INSET);
                const int total = (int) rows.size() * ROW_H;
                const int maxScroll = std::max(0, total - viewH);
                scroll = std::clamp(scroll, 0, maxScroll);
                bar->SetVisible(maxScroll > 0);
                bar->SetBounds(GetWidth() - INSET - BAR_W, INSET, BAR_W, viewH);
                bar->SetRange(0, maxScroll, viewH);
                bar->SetPosition(scroll);
            }
        };

        class DownloadAggregatePanelImpl : public DownloadPanel {
        public:
            DownloadAggregatePanelImpl() {
                m_paints = false;
                searchBox = &Add<exui::EditBox>();
                instanceCombo = &Add<exui::ComboBox>();
                searchBtn = &Add<exui::Button>();
                refreshBtn = &Add<exui::Button>();
                statusLabel = &Add<exui::Label>();
                statusLabel->SetTextColor(MUTED);
                statusLabel->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                resultList = &Add<AggregateResultList>();

                searchBtn->OnClick = [this] { submitSearch(false); };
                refreshBtn->OnClick = [this] { submitSearch(true); };
                instanceCombo->OnSelectionChanged = [this](int idx) {
                    if (suppressInst) return;
                    std::string next = idx > 0 && idx <= (int) instKeys.size() ? instKeys[idx - 1] : std::string();
                    if (host.setTargetInstance) host.setTargetInstance(next);
                    if (!asked.empty()) {
                        lastResultSig.clear();
                        Refresh();
                    }
                };
                resultList->OnOpen = [this](int idx) { openItem(idx); };
                ApplyLanguage();
            }

            void Refresh() override {
                fillInstances();
                if (asked.empty()) {
                    if (!shownItems.empty()) {
                        shownItems.clear();
                        resultList->setRows({});
                    }
                    resultList->setEmptyMessage(I18n::trw("ui.downloads.aggregate.guide"));
                    statusLabel->SetTextColor(MUTED);
                    statusLabel->SetCaption(L"");
                    refreshBtn->SetEnabled(false);
                    return;
                }
                const Aggregate::Request req = buildRequest();
                const Aggregate::Results& res = Aggregate::search(req);
                refreshBtn->SetEnabled(res.status != Addons::Status::Loading);

                if (res.status == Addons::Status::Loading) {
                    std::wstring stepMsg = I18n::trw("ui.downloads.aggregate.organizing");
                    for (auto it = res.steps.rbegin(); it != res.steps.rend(); ++it) {
                        if (!it->done) {
                            stepMsg = I18n::trwf("ui.downloads.aggregate.step_searching", it->target, it->keyword);
                            break;
                        }
                    }
                    statusLabel->SetTextColor(MUTED);
                    statusLabel->SetCaption(stepMsg);
                    resultList->setEmptyMessage(stepMsg);
                } else if (res.status == Addons::Status::Failed) {
                    std::wstring err = I18n::trwf("ui.downloads.search_failed", res.error);
                    statusLabel->SetTextColor(DANGER);
                    statusLabel->SetCaption(err);
                    if (!shownItems.empty()) {
                        shownItems.clear();
                        resultList->setRows({});
                    }
                    resultList->setEmptyMessage(err);
                } else {
                    std::wstring msg = I18n::trwf(res.items.size() == 1 ? I18n::key("ui.downloads.aggregate.results_one")
                                                                        : I18n::key("ui.downloads.aggregate.results_other"),
                                                  res.items.size());
                    if (res.partial) {
                        msg += L" (" + I18n::trw("ui.downloads.aggregate.partial") + L")";
                    }
                    statusLabel->SetTextColor(MUTED);
                    statusLabel->SetCaption(msg);
                    resultList->setEmptyMessage(I18n::trw("ui.downloads.aggregate.no_results"));
                }

                // Rebuild rows when result items change.
                std::string sig = std::to_string((int) res.status) + ":" + std::to_string(res.items.size());
                if (!res.items.empty()) sig += ":" + res.items.front().title + ":" + res.items.back().title;
                if (sig != lastResultSig && res.status != Addons::Status::Failed) {
                    lastResultSig = sig;
                    shownItems = res.items;
                    std::vector<AggregateResultList::Row> rows;
                    rows.reserve(shownItems.size());
                    for (const auto& item : shownItems) {
                        std::wstring title = !item.zh.empty() && !ModNames::original() ? Platform::widen(item.zh)
                                                                                       : Platform::widen(item.title);
                        std::wstring sub;
                        if (!item.zh.empty() && item.zh != item.title) {
                            sub = ModNames::original() ? Platform::widen(item.zh) : Platform::widen(item.title);
                        }
                        std::wstring tLabel = typeDisplayLabel(item.type);
                        if (!tLabel.empty()) {
                            if (!sub.empty()) sub += L"  ";
                            sub += tLabel;
                        }
                        std::wstring badges;
                        bool hasMr = false, hasCf = false;
                        for (const auto& l : item.links) {
                            if (l.source == Addons::Source::Modrinth) hasMr = true;
                            if (l.source == Addons::Source::CurseForge) hasCf = true;
                        }
                        if (hasMr) badges += L"Modrinth";
                        if (hasCf) {
                            if (!badges.empty()) badges += L" / ";
                            badges += L"CurseForge";
                        }
                        if (!item.mcmodUrl.empty()) {
                            if (!badges.empty()) badges += L" / ";
                            badges += I18n::trw("system.about.thanks.mcmod_name");
                        }
                        std::wstring dl = item.downloads > 0
                                ? I18n::trwf(item.downloads == 1 ? I18n::key("ui.downloads.author.downloads_one")
                                                                 : I18n::key("ui.downloads.author.downloads_other"),
                                             Addons::count(item.downloads))
                                : L"";
                        rows.push_back({std::move(title), std::move(sub), Platform::widen(item.summary), std::move(dl),
                                        std::move(badges), item.iconUrl});
                    }
                    resultList->setRows(std::move(rows));
                }
                resultList->pollIcons();
            }

            void ApplyLanguage() override {
                searchBox->SetPlaceholder(I18n::trw("ui.downloads.aggregate.search_hint"));
                searchBox->SetTooltipText(I18n::trw("ui.downloads.aggregate.search_hint"));
                instanceCombo->SetTooltipText(I18n::trw("ui.exui.downloads.tooltip.target_instance"));
                searchBtn->SetCaption(I18n::trw("common.search"));
                refreshBtn->SetCaption(I18n::trw("common.refresh"));
                shownInstLabels.clear();
                lastResultSig.clear();
                layout();
            }

            bool HandleMessage(UINT msg, WPARAM wp, LPARAM, LRESULT& result) override {
                if (msg != WM_KEYDOWN) return false;
                auto* win = GetWindow();
                auto* focused = win ? win->GetFocusedWidget() : nullptr;
                if ((GetKeyState(VK_CONTROL) & 0x8000) != 0 && (wp == 'F' || wp == 'f')) {
                    searchBox->Focus();
                    result = 0;
                    return true;
                }
                if (wp == VK_RETURN && focused == searchBox) {
                    submitSearch(false);
                    result = 0;
                    return true;
                }
                if (wp == VK_ESCAPE && focused == searchBox && !searchBox->GetText().empty()) {
                    searchBox->SetText(L"");
                    asked.clear();
                    lastResultSig.clear();
                    Refresh();
                    result = 0;
                    return true;
                }
                return false;
            }

        protected:
            void OnBoundsChanged() override { layout(); }

        private:
            exui::EditBox* searchBox = nullptr;
            exui::ComboBox* instanceCombo = nullptr;
            exui::Button *searchBtn = nullptr, *refreshBtn = nullptr;
            exui::Label* statusLabel = nullptr;
            AggregateResultList* resultList = nullptr;

            std::string asked;
            std::string lastResultSig;
            std::vector<Aggregate::Item> shownItems;
            std::vector<std::string> instKeys;
            std::vector<std::wstring> shownInstLabels;
            bool suppressInst = false;

            Aggregate::Request buildRequest() const {
                Aggregate::Request req;
                req.text = asked;
                const std::string target = host.targetInstance ? host.targetInstance() : std::string();
                if (const Instances::Entry* entry = Instances::find(target)) {
                    req.gameVersion = entry->info.minecraft_version;
                    std::string loader = ProjectInstaller::loaderOf(target);
                    if (loader == "forge" || loader == "neoforge" || loader == "fabric" || loader == "quilt") {
                        req.loader = loader;
                    }
                }
                return req;
            }

            void submitSearch(bool forceRefresh) {
                std::string q = trimmed(searchBox->GetText());
                if (q.empty()) return;
                const bool same = q == asked;
                asked = q;
                lastResultSig.clear();
                Aggregate::Request req = buildRequest();
                if (forceRefresh || (same && Aggregate::search(req).status == Addons::Status::Failed)) {
                    Aggregate::refresh(req);
                }
                Refresh();
            }

            void fillInstances() {
                const std::string target = host.targetInstance ? host.targetInstance() : std::string();
                std::vector<std::wstring> labels{I18n::trw("ui.downloads.aggregate.search_all_versions")};
                std::vector<std::string> keys;
                int sel = 0;
                for (const auto& entry : Instances::list()) {
                    keys.push_back(entry.key);
                    labels.push_back(Platform::widen(entry.info.id));
                    if (entry.key == target) sel = (int) keys.size();
                }
                if (labels != shownInstLabels || keys != instKeys) {
                    suppressInst = true;
                    shownInstLabels = labels;
                    instKeys = std::move(keys);
                    instanceCombo->SetItems(labels);
                    suppressInst = false;
                }
                if (instanceCombo->GetSelectedIndex() != sel) {
                    suppressInst = true;
                    instanceCombo->SetSelectedIndex(sel);
                    suppressInst = false;
                }
            }

            void openItem(int idx) {
                if (idx < 0 || idx >= (int) shownItems.size()) return;
                const Aggregate::Item& item = shownItems[idx];
                if (item.links.empty()) {
                    if (!item.mcmodUrl.empty()) Platform::openUrl(item.mcmodUrl);
                    return;
                }
                const Aggregate::Link* primary = &item.links.front();
                for (const auto& l : item.links) {
                    if (l.downloads > primary->downloads) primary = &l;
                }
                DownloadRoute route;
                route.view = DownloadRoute::View::Project;
                route.source = primary->source;
                route.kind = kindOfType(item.type).value_or(Addons::Kind::Mod);
                route.hit.id = !primary->id.empty() ? primary->id : primary->slug;
                route.hit.slug = primary->slug;
                route.hit.title = item.title;
                route.hit.description = item.summary;
                route.hit.iconUrl = item.iconUrl;
                route.hit.pageUrl = primary->url;
                route.hit.downloads = primary->downloads > 0 ? primary->downloads : item.downloads;
                for (const auto& l : item.links) {
                    Addons::Hit h = route.hit;
                    h.id = !l.id.empty() ? l.id : l.slug;
                    h.slug = l.slug;
                    h.pageUrl = l.url;
                    h.downloads = l.downloads;
                    route.alternates.push_back({l.source, std::move(h)});
                }
                const Aggregate::Request req = buildRequest();
                route.versionFilter = req.gameVersion;
                route.loaderFilter = req.loader;
                if (host.openRoute) host.openRoute(route);
            }

            void layout() {
                const int w = GetWidth(), h = GetHeight();
                if (w <= 0 || h <= 0) return;
                const int pad = 12;
                const int innerW = std::max(200, w - pad * 2);

                const int instW = std::clamp(innerW * 24 / 100, 140, 210);
                const int searchW = DownloadUi::measureBtn(searchBtn, 68);
                const int refreshW = DownloadUi::measureBtn(refreshBtn, 68);
                const int boxW = std::max(120, innerW - instW - searchW - refreshW - 18);

                int x = pad;
                searchBox->SetBounds(x, pad, boxW, 28);
                x += boxW + 6;
                instanceCombo->SetBounds(x, pad, instW, 28);
                x += instW + 6;
                searchBtn->SetBounds(x, pad, searchW, 28);
                x += searchW + 6;
                refreshBtn->SetBounds(x, pad, refreshW, 28);

                statusLabel->SetBounds(pad, pad + 34, innerW, 20);
                const int listY = pad + 58;
                resultList->SetBounds(pad, listY, innerW, std::max(80, h - listY - pad));
            }
        };
    } // namespace

    std::shared_ptr<DownloadPanel> createDownloadAggregatePanel() {
        return std::make_shared<DownloadAggregatePanelImpl>();
    }
} // namespace ForgottenMelody
