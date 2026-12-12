#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/DownloadPanels.h"
#include "app/downloads/Addons.h"
#include "app/downloads/ModNames.h"
#include "app/downloads/Modrinth.h"
#include "app/downloads/ProjectBrowser.h"
#include "app/downloads/ProjectInstaller.h"
#include "app/instances/Instances.h"
#include "app/system/Catalog.h"
#include "app/system/Platform.h"
#include "ui/exui/Layout.h"
#include "ui/exui/Resources.h"
#include "ui/exui/Skins.h"
#include "ui/exui/Window.h"
#include "ui/exui/widgets/Button.h"
#include "ui/exui/widgets/CheckRadio.h"
#include "ui/exui/widgets/ComboBox.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/GroupBox.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ScrollBar.h"
#include "ui/exui/widgets/ScrollPanel.h"

#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace ForgottenMelody {

    namespace {
        constexpr Gdiplus::ARGB MUTED = 0x96000000;

        enum class SourceMode { Both = 0, Modrinth = 1, CurseForge = 2 };

        std::vector<Addons::Source> activeSources(SourceMode mode, Addons::Kind kind) {
            std::vector<Addons::Source> out;
            if ((mode == SourceMode::Both || mode == SourceMode::Modrinth) &&
                ProjectBrowser::supports(Addons::Source::Modrinth, kind)) {
                out.push_back(Addons::Source::Modrinth);
            }
            if ((mode == SourceMode::Both || mode == SourceMode::CurseForge) &&
                ProjectBrowser::supports(Addons::Source::CurseForge, kind)) {
                out.push_back(Addons::Source::CurseForge);
            }
            return out;
        }

        std::string pickIdentity(const ProjectBrowser::MergedHit& mh) {
            return std::to_string((int) mh.primary) + ":" + mh.hit.id;
        }

        // Modal dialog for multi-select categories + Client/Server/Open-Source filters.
        class CatalogFiltersDialog : public exui::Form {
        public:
            struct State {
                std::vector<std::string> categories; // "mr:..." / "cf:..." keys
                bool client = false;
                bool server = false;
                bool openSource = false;
            };

            bool show(HWND parent, const std::vector<Addons::Source>& sources, Addons::Kind kind, State& state) {
                work = state;
                cats = ProjectBrowser::categories(sources, kind);
                showEnv = (kind == Addons::Kind::Mod || kind == Addons::Kind::Modpack);
                showOpenSource = std::find(sources.begin(), sources.end(), Addons::Source::Modrinth) != sources.end();

                SetResizable(true, 440, 340);
                if (!createDialog(*this, parent, I18n::trw("ui.exui.downloads.filters"), 520, 440,
                                  exui::CaptionButtonMask::Title | exui::CaptionButtonMask::Close)) {
                    return false;
                }

                scroll = &Add<exui::ScrollPanel>(0, 0, 200, 200);
                auto& content = scroll->GetContent();

                if (showEnv || showOpenSource) {
                    envGroup = &content.Add<exui::GroupBox>(0, 0, 100, 60,
                                                            I18n::trw("ui.downloads.project.environment"));
                    if (showEnv) {
                        clientCheck = &content.Add<exui::CheckBox>();
                        clientCheck->SetCaption(I18n::trw("ui.downloads.filter.client"));
                        clientCheck->SetChecked(work.client);
                        clientCheck->OnClick = [this] { work.client = clientCheck->IsChecked(); };

                        serverCheck = &content.Add<exui::CheckBox>();
                        serverCheck->SetCaption(I18n::trw("ui.downloads.filter.server"));
                        serverCheck->SetChecked(work.server);
                        serverCheck->OnClick = [this] { work.server = serverCheck->IsChecked(); };
                    }
                    if (showOpenSource) {
                        openSourceCheck = &content.Add<exui::CheckBox>();
                        openSourceCheck->SetCaption(I18n::trw("ui.downloads.filter.open_source"));
                        openSourceCheck->SetChecked(work.openSource);
                        openSourceCheck->OnClick = [this] { work.openSource = openSourceCheck->IsChecked(); };
                    }
                }

                catGroup = &content.Add<exui::GroupBox>(0, 0, 100, 100, I18n::trw("ui.downloads.filter.categories"));
                std::set<std::string> chosen(work.categories.begin(), work.categories.end());
                for (size_t i = 0; i < cats.size(); ++i) {
                    auto* chk = &content.Add<exui::CheckBox>();
                    chk->SetCaption(Platform::widen(cats[i].label));
                    bool on = false;
                    for (const auto& k : cats[i].keys) {
                        if (chosen.count(k)) {
                            on = true;
                            break;
                        }
                    }
                    chk->SetChecked(on);
                    catChecks.push_back(chk);
                }

                resetBtn = &Add<exui::Button>();
                resetBtn->SetCaption(I18n::trw("common.reset"));
                resetBtn->OnClick = [this] {
                    work.client = work.server = work.openSource = false;
                    if (clientCheck) clientCheck->SetChecked(false);
                    if (serverCheck) serverCheck->SetChecked(false);
                    if (openSourceCheck) openSourceCheck->SetChecked(false);
                    for (auto* chk : catChecks) chk->SetChecked(false);
                };

                okBtn = &Add<exui::Button>();
                okBtn->SetCaption(I18n::trw("common.ok"));
                okBtn->OnClick = [this] {
                    accepted = true;
                    CloseWindow();
                };

                cancelBtn = &Add<exui::Button>();
                cancelBtn->SetCaption(I18n::trw("common.cancel"));
                cancelBtn->OnClick = [this] { CloseWindow(); };

                buildScrollLayout();
                relayout();
                runModal(*this);
                if (!accepted) return false;

                work.categories.clear();
                for (size_t i = 0; i < cats.size() && i < catChecks.size(); ++i) {
                    if (catChecks[i]->IsChecked()) {
                        for (const auto& k : cats[i].keys) {
                            if (std::find(work.categories.begin(), work.categories.end(), k) == work.categories.end()) {
                                work.categories.push_back(k);
                            }
                        }
                    }
                }
                state = std::move(work);
                return true;
            }

        protected:
            void OnResized() override {
                exui::Form::OnResized();
                relayout();
            }

        private:
            State work;
            std::vector<ProjectBrowser::MergedCategory> cats;
            bool showEnv = false, showOpenSource = false, accepted = false;
            exui::ScrollPanel* scroll = nullptr;
            exui::GroupBox *envGroup = nullptr, *catGroup = nullptr;
            exui::CheckBox *clientCheck = nullptr, *serverCheck = nullptr, *openSourceCheck = nullptr;
            std::vector<exui::CheckBox*> catChecks;
            exui::Button *resetBtn = nullptr, *okBtn = nullptr, *cancelBtn = nullptr;

            void buildScrollLayout() {
                using exui::Layout;
                std::vector<Layout> blocks;
                if (envGroup) {
                    std::vector<Layout> row;
                    if (clientCheck) row.push_back({*clientCheck, 110, 26});
                    if (serverCheck) row.push_back({*serverCheck, 110, 26});
                    if (openSourceCheck) row.push_back({*openSourceCheck, 120, 26});
                    row.push_back(Layout::Row({}));
                    blocks.push_back(Layout::Frame(*envGroup, Layout::Row(std::move(row), 8, 26), {14, 24, 14, 10}));
                }
                std::vector<Layout> catRows;
                const int cols = 3;
                for (size_t i = 0; i < catChecks.size(); i += cols) {
                    std::vector<Layout> r;
                    for (int c = 0; c < cols; ++c) {
                        if (i + c < catChecks.size()) {
                            r.push_back({*catChecks[i + c], 0, 26});
                        } else {
                            r.push_back(Layout::Row({}));
                        }
                    }
                    catRows.push_back(Layout::Row(std::move(r), 8, 26));
                }
                if (catRows.empty()) {
                    catGroup->SetVisible(false);
                } else {
                    blocks.push_back(
                            Layout::Frame(*catGroup, Layout::Column(std::move(catRows), 6), {14, 24, 14, 12}));
                }
                scroll->SetContentLayout(Layout::Column(std::move(blocks), 10), {4, 4, 4, 8});
            }

            void relayout() {
                if (!scroll) return;
                const int w = GetWidth(), h = GetHeight();
                const int pad = 15;
                const int top = 36;
                const int btnH = 30;
                const int btnY = h - pad - btnH;
                scroll->SetBounds(pad, top, std::max(100, w - pad * 2), std::max(100, btnY - top - 10));
                const int resetW = DownloadUi::measureBtn(resetBtn, 76);
                const int okW = DownloadUi::measureBtn(okBtn, 76);
                const int cancelW = DownloadUi::measureBtn(cancelBtn, 76);
                resetBtn->SetBounds(pad, btnY, resetW, btnH);
                cancelBtn->SetBounds(w - pad - cancelW, btnY, cancelW, btnH);
                okBtn->SetBounds(w - pad - cancelW - 8 - okW, btnY, okW, btnH);
            }
        };

        // Retro scrollable project list with icons, theme selection, keyboard navigation, and optional batch checkboxes.
        class CatalogProjectList : public exui::Widget {
        public:
            struct Row {
                std::string key;
                std::wstring title;
                std::wstring secondary;
                std::wstring byline;
                std::wstring description;
                std::wstring downloads;
                std::wstring sources;
                std::string iconUrl;
            };

            std::function<void(int)> OnOpen;
            std::function<void(int)> OnTogglePick;

            CatalogProjectList() {
                SetTabStop(true);
                bar = &Add<exui::ScrollBar>();
                bar->SetVisible(false);
                bar->SetLineStep(ROW_H / 2);
                bar->OnScroll = [this](int pos) {
                    scroll = pos;
                    Invalidate();
                };
            }

            void setRows(std::vector<Row> next, bool resetScroll = true) {
                rows = std::move(next);
                std::erase_if(icons, [&](const auto& pair) {
                    return std::none_of(rows.begin(), rows.end(),
                                        [&](const Row& r) { return r.iconUrl == pair.first; });
                });
                if (resetScroll) scroll = 0;
                hovered = pressed = -1;
                if (selected >= (int) rows.size()) selected = rows.empty() ? -1 : (int) rows.size() - 1;
                if (selected < 0 && !rows.empty()) selected = 0;
                layout();
                Invalidate();
            }

            void setPickedKeys(std::set<std::string> keys, bool allowPick) {
                if (pickedKeys != keys || pickable != allowPick) {
                    pickedKeys = std::move(keys);
                    pickable = allowPick;
                    Invalidate();
                }
            }

            void setMessage(std::wstring text) {
                if (text != message) {
                    message = std::move(text);
                    Invalidate();
                }
            }

            void setStale(bool v) {
                if (v != stale) {
                    stale = v;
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

            void OnPaint(Gdiplus::Graphics& g) override {
                using namespace Gdiplus;
                layout();
                SolidBrush backing(Color(0xD2FFFFFF));
                g.FillRectangle(&backing, 0, 0, GetWidth(), GetHeight());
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

                StringFormat lineFmt(StringFormatFlagsNoWrap);
                lineFmt.SetTrimming(StringTrimmingEllipsisCharacter);
                lineFmt.SetLineAlignment(StringAlignmentCenter);

                StringFormat rightFmt(StringFormatFlagsNoWrap);
                rightFmt.SetAlignment(StringAlignmentFar);
                rightFmt.SetLineAlignment(StringAlignmentCenter);

                const auto saved = g.Save();
                g.SetClip(view, CombineModeIntersect);

                if (rows.empty()) {
                    StringFormat center;
                    center.SetAlignment(StringAlignmentCenter);
                    center.SetLineAlignment(StringAlignmentCenter);
                    exui::DrawCrispText(g, message, bodyFont,
                                        RectF((REAL) view.X, (REAL) view.Y, (REAL) view.Width, (REAL) view.Height),
                                        center, MUTED);
                    g.Restore(saved);
                    return;
                }

                const COLORREF accent = GetWindow() ? GetWindow()->GetBaseColor() : RGB(70, 130, 195);
                const BYTE ar = GetRValue(accent), ag = GetGValue(accent), ab = GetBValue(accent);
                SolidBrush selBrush(Color(0x66, ar, ag, ab));
                SolidBrush pickedBrush(Color(0x30, ar, ag, ab));
                SolidBrush hoverBrush(Color(0x33, ar, ag, ab));
                const ARGB inkColor = stale ? 0x60000000u : 0xEC000000u;
                const ARGB mutedColor = stale ? 0x40000000u : 0x96000000u;
                SolidBrush placeholder(Color(0x1C000000));
                Pen divider(Color(0x18000000));
                Pen boxPen(Color(0xA0000000), 1.0f);
                SolidBrush boxFill(Color(0xF8FFFFFF));
                SolidBrush checkFill(Color(0xFF1F6FB8));
                Pen checkMark(Color(0xFFFFFFFF), 1.8f);
                ensureCheckFrames();
                const int first = std::max(0, scroll / ROW_H);
                for (int i = first; i < (int) rows.size(); ++i) {
                    const int y = view.Y + i * ROW_H - scroll;
                    if (y >= view.GetBottom()) break;
                    const Row& r = rows[i];
                    const bool checked = pickable && pickedKeys.count(r.key) > 0;
                    if (!stale) {
                        if (i == selected) {
                            g.FillRectangle(&selBrush, view.X, y, view.Width, ROW_H);
                        } else if (checked) {
                            g.FillRectangle(&pickedBrush, view.X, y, view.Width, ROW_H);
                        } else if (i == hovered) {
                            g.FillRectangle(&hoverBrush, view.X, y, view.Width, ROW_H);
                        }
                    }
                    if (i > 0) g.DrawLine(&divider, view.X + 8, y, view.GetRight() - 8, y);

                    int leftX = view.X + 8;
                    if (pickable) {
                        const int frameIdx = (checked ? 2 : 0) + (i == hovered && !stale ? 1 : 0);
                        if (checkFrames[frameIdx]) {
                            const float bx = static_cast<float>(leftX + 1);
                            const float by = static_cast<float>(y + (ROW_H - 17) / 2);
                            g.DrawImage(checkFrames[frameIdx].get(), RectF(bx, by, 17.f, 17.f), 0, 0, 17, 17,
                                        UnitPixel);
                        } else {
                            const int bx = leftX + 2;
                            const int by = y + (ROW_H - 14) / 2;
                            if (checked) {
                                g.FillRectangle(&checkFill, bx, by, 14, 14);
                                g.DrawLine(&checkMark, bx + 3.f, by + 7.f, bx + 6.f, by + 10.f);
                                g.DrawLine(&checkMark, bx + 6.f, by + 10.f, bx + 11.f, by + 4.f);
                            } else {
                                g.FillRectangle(&boxFill, bx, by, 14, 14);
                                g.DrawRectangle(&boxPen, bx, by, 13, 13);
                            }
                        }
                        leftX += CHECK_COL_W;
                    }

                    RectF iconRect((REAL) leftX, (REAL) y + 8, (REAL) ICON, (REAL) ICON);
                    auto found = icons.find(r.iconUrl);
                    if (found != icons.end() && found->second) {
                        if (stale) {
                            ImageAttributes attrs;
                            ColorMatrix matrix = {{{1, 0, 0, 0, 0},
                                                   {0, 1, 0, 0, 0},
                                                   {0, 0, 1, 0, 0},
                                                   {0, 0, 0, 0.4f, 0},
                                                   {0, 0, 0, 0, 1}}};
                            attrs.SetColorMatrix(&matrix);
                            g.DrawImage(found->second.get(), iconRect, 0, 0, (REAL) found->second->GetWidth(),
                                        (REAL) found->second->GetHeight(), UnitPixel, &attrs);
                        } else {
                            g.DrawImage(found->second.get(), iconRect);
                        }
                    } else {
                        g.FillRectangle(&placeholder, iconRect);
                    }

                    const REAL tx = (REAL) leftX + ICON + 10;
                    const REAL rightEdge = (REAL) view.GetRight() - 10;
                    const REAL dlW = 104.f;
                    exui::DrawCrispText(g, r.downloads, bodyFont, RectF(rightEdge - dlW, (REAL) y + 6, dlW, 20),
                                        rightFmt, mutedColor);

                    RectF heading(tx, (REAL) y + 6, std::max(40.f, rightEdge - dlW - 8 - tx), 20);
                    const SizeF titleSz = exui::MeasureCrispText(g, r.title, titleFont, heading, lineFmt);
                    exui::DrawCrispText(g, r.title, titleFont, heading, lineFmt, inkColor);
                    REAL metaX = tx + std::min(titleSz.Width, heading.Width) + 8;
                    if (!r.secondary.empty() && metaX + 20 < heading.GetRight()) {
                        RectF secArea(metaX, (REAL) y + 6, heading.GetRight() - metaX, 20);
                        const SizeF secSz = exui::MeasureCrispText(g, r.secondary, bodyFont, secArea, lineFmt);
                        exui::DrawCrispText(g, r.secondary, bodyFont, secArea, lineFmt, mutedColor);
                        metaX += std::min(secSz.Width, secArea.Width) + 8;
                    }
                    if (!r.byline.empty() && metaX + 20 < heading.GetRight()) {
                        exui::DrawCrispText(g, r.byline, bodyFont,
                                            RectF(metaX, (REAL) y + 6, heading.GetRight() - metaX, 20), lineFmt,
                                            mutedColor);
                    }

                    const REAL srcW = 148.f;
                    exui::DrawCrispText(g, r.sources, bodyFont, RectF(rightEdge - srcW, (REAL) y + 29, srcW, 18),
                                        rightFmt, mutedColor);
                    exui::DrawCrispText(g, r.description, bodyFont,
                                        RectF(tx, (REAL) y + 29, std::max(40.f, rightEdge - srcW - 8 - tx), 18),
                                        lineFmt, mutedColor);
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
                if (button != VK_LBUTTON || stale) return false;
                const int hit = rowAt(x, y);
                if (hit >= 0) {
                    selected = hit;
                    pressed = hit;
                    pressedCheck = pickable && x >= INSET + 4 && x < INSET + 8 + CHECK_COL_W;
                    Invalidate();
                }
                return true;
            }
            bool OnMouseUp(int x, int y, UINT button) override {
                if (button != VK_LBUTTON || stale) return false;
                const int p = pressed;
                const bool wasCheck = pressedCheck;
                pressed = -1;
                pressedCheck = false;
                const int hit = rowAt(x, y);
                if (p >= 0 && hit == p) {
                    if (wasCheck) {
                        if (OnTogglePick) OnTogglePick(hit);
                    } else {
                        if (OnOpen) OnOpen(hit);
                    }
                }
                return true;
            }
            bool OnMouseWheel(int delta, int, int) override {
                if (!bar->IsVisible()) return false;
                bar->ScrollBy(-delta * ROW_H / WHEEL_DELTA);
                return true;
            }
            bool OnKeyDown(UINT vk, UINT) override {
                if (rows.empty() || stale) return false;
                if (vk == VK_UP) {
                    moveSel(-1);
                    return true;
                }
                if (vk == VK_DOWN) {
                    moveSel(1);
                    return true;
                }
                if (vk == VK_HOME) {
                    moveSel(-(int) rows.size());
                    return true;
                }
                if (vk == VK_END) {
                    moveSel((int) rows.size());
                    return true;
                }
                if (vk == VK_PRIOR) {
                    moveSel(-std::max(1, (GetHeight() - 2 * INSET) / ROW_H));
                    return true;
                }
                if (vk == VK_NEXT) {
                    moveSel(std::max(1, (GetHeight() - 2 * INSET) / ROW_H));
                    return true;
                }
                if (vk == VK_SPACE && pickable && selected >= 0) {
                    if (OnTogglePick) OnTogglePick(selected);
                    return true;
                }
                if (vk == VK_RETURN && selected >= 0) {
                    if (OnOpen) OnOpen(selected);
                    return true;
                }
                return false;
            }

        protected:
            void OnBoundsChanged() override { layout(); }

        private:
            static constexpr int ROW_H = 54, ICON = 36, INSET = 2, BAR_W = 10, CHECK_COL_W = 24;
            exui::ScrollBar* bar = nullptr;
            std::vector<Row> rows;
            std::map<std::string, std::shared_ptr<Gdiplus::Bitmap>> icons;
            std::unique_ptr<Gdiplus::Bitmap> checkFrames[4];
            bool checkFramesLoaded = false;

            void ensureCheckFrames() {
                if (checkFramesLoaded) return;
                checkFramesLoaded = true;
                if (auto* atlas = exui::SkinBitmap(exui::Skin::CheckSprites);
                    atlas && atlas->GetWidth() >= 68 && atlas->GetHeight() >= 17) {
                    for (int f = 0; f < 4; ++f) {
                        checkFrames[f].reset(atlas->Clone(f * 17, 0, 17, 17, PixelFormat32bppPARGB));
                    }
                }
            }
            std::set<std::string> pickedKeys;
            bool pickable = false;
            std::wstring message;
            bool stale = false;
            int scroll = 0, hovered = -1, pressed = -1, selected = -1;
            bool pressedCheck = false;

            void moveSel(int delta) {
                selected = std::clamp((selected < 0 ? 0 : selected) + delta, 0, (int) rows.size() - 1);
                const int viewH = std::max(0, GetHeight() - 2 * INSET);
                const int top = selected * ROW_H;
                const int bot = top + ROW_H;
                if (top < scroll) scroll = top;
                else if (bot > scroll + viewH) scroll = bot - viewH;
                layout();
                Invalidate();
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

        class DownloadCatalogPanelImpl : public CatalogDownloadPanel {
        public:
            DownloadCatalogPanelImpl() {
                m_paints = false;
                searchBox = &Add<exui::EditBox>();
                sourceCombo = &Add<exui::ComboBox>();
                instanceCombo = &Add<exui::ComboBox>();
                originalCheck = &Add<exui::CheckBox>();

                versionCombo = &Add<exui::ComboBox>();
                loaderCombo = &Add<exui::ComboBox>();
                sortCombo = &Add<exui::ComboBox>();
                filtersBtn = &Add<exui::Button>();

                resultsList = &Add<CatalogProjectList>();

                countLabel = &Add<exui::Label>();
                countLabel->SetTextColor(MUTED);
                batchInstallBtn = &Add<exui::Button>();
                batchInstallBtn->SetVisible(false);
                batchClearBtn = &Add<exui::Button>();
                batchClearBtn->SetVisible(false);
                retryBtn = &Add<exui::Button>();
                retryBtn->SetVisible(false);
                prevBtn = &Add<exui::Button>();
                pageLabel = &Add<exui::Label>();
                pageLabel->SetAlignment(Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter);
                pageLabel->SetTextColor(MUTED);
                nextBtn = &Add<exui::Button>();

                wireEvents();
                ApplyLanguage();
            }

            void SetKind(Addons::Kind nextKind) override {
                if (initialized && kind == nextKind) return;
                if (initialized) saveCurrentTab();
                kind = nextKind;
                initialized = true;
                restoreOrInitTab(kind);
                lastRenderedSig.clear();
                layout();
                Refresh();
            }

            void SyncTargetInstance() override {
                if (!initialized) return;
                if (ProjectBrowser::usesInstance(kind)) {
                    const std::string target = currentTarget();
                    if (target != lastSyncedTarget) {
                        lastSyncedTarget = target;
                        picked.clear();
                        if (!target.empty()) {
                            ProjectBrowser::followInstance(query, target);
                        } else {
                            query.gameVersion.clear();
                            query.loaders.clear();
                            query.page = 0;
                        }
                        lastRenderedSig.clear();
                    }
                }
            }

            void Refresh() override {
                if (!initialized) SetKind(Addons::Kind::Mod);

                // Check 400ms typing debounce
                if (typingPending && std::chrono::steady_clock::now() >= typingDue) {
                    commitSearchText();
                }

                // Sync ModNames original checkbox
                const bool showOrig = ModNames::applies(kind);
                originalCheck->SetVisible(showOrig);
                if (showOrig && originalCheck->IsChecked() != ModNames::original()) {
                    originalCheck->SetChecked(ModNames::original());
                }

                fillControls();
                updateFilterButtonCaption();
                runAndRenderSearch();
            }

            void ApplyLanguage() override {
                searchBox->SetPlaceholder(I18n::trw("ui.downloads.filter.search_hint"));
                searchBox->SetTooltipText(I18n::trw("ui.downloads.filter.search_hint"));
                instanceCombo->SetTooltipText(I18n::trw("ui.exui.downloads.tooltip.target_instance"));
                originalCheck->SetCaption(I18n::trw("ui.instances.mods.card_original_name"));
                batchClearBtn->SetCaption(I18n::trw("ui.downloads.catalog.clear_selection"));
                retryBtn->SetCaption(I18n::trw("common.retry"));
                prevBtn->SetCaption(I18n::trw("ui.exui.downloads.previous_page"));
                nextBtn->SetCaption(I18n::trw("ui.exui.downloads.next_page"));

                shownSourceLabels.clear();
                shownInstLabels.clear();
                shownVersionLabels.clear();
                shownLoaderLabels.clear();
                shownSortLabels.clear();
                lastRenderedSig.clear();
                updateFilterButtonCaption();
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
                    commitSearchText();
                    Refresh();
                    result = 0;
                    return true;
                }
                if (wp == VK_ESCAPE && focused == searchBox && !searchBox->GetText().empty()) {
                    searchBox->SetText(L"");
                    commitSearchText();
                    Refresh();
                    result = 0;
                    return true;
                }
                return false;
            }

        protected:
            void OnBoundsChanged() override { layout(); }

        private:
            struct TabMemory {
                bool ready = false;
                SourceMode sourceMode = SourceMode::Both;
                Addons::Query query;
                std::wstring typed;
                std::string targetAtSave;
                std::map<std::string, ProjectBrowser::MergedHit> picked;
            };

            exui::EditBox* searchBox = nullptr;
            exui::ComboBox *sourceCombo = nullptr, *instanceCombo = nullptr;
            exui::CheckBox* originalCheck = nullptr;
            exui::ComboBox *versionCombo = nullptr, *loaderCombo = nullptr, *sortCombo = nullptr;
            exui::Button* filtersBtn = nullptr;
            CatalogProjectList* resultsList = nullptr;
            exui::Label *countLabel = nullptr, *pageLabel = nullptr;
            exui::Button *batchInstallBtn = nullptr, *batchClearBtn = nullptr, *retryBtn = nullptr,
                         *prevBtn = nullptr, *nextBtn = nullptr;

            bool initialized = false;
            Addons::Kind kind = Addons::Kind::Mod;
            SourceMode sourceMode = SourceMode::Both;
            Addons::Query query;
            std::string lastSyncedTarget;
            std::map<Addons::Kind, TabMemory> tabStates;

            bool typingPending = false;
            std::chrono::steady_clock::time_point typingDue{};
            bool suppressCombo = false;

            std::vector<SourceMode> sourceModes;
            std::vector<std::wstring> shownSourceLabels;
            std::vector<std::string> instKeys;
            std::vector<std::wstring> shownInstLabels;
            std::vector<std::string> versionChoices;
            std::vector<std::wstring> shownVersionLabels;
            std::vector<std::string> loaderChoices;
            std::vector<std::wstring> shownLoaderLabels;
            std::vector<Addons::Sort> sortChoices;
            std::vector<std::wstring> shownSortLabels;

            ProjectBrowser::Merged shown;
            std::string lastRenderedSig;
            int lastModNameRev = -1;
            bool lastOriginalMode = false;
            std::map<std::string, ProjectBrowser::MergedHit> picked;

            std::string currentTarget() const { return host.targetInstance ? host.targetInstance() : std::string(); }

            void saveCurrentTab() {
                auto& mem = tabStates[kind];
                mem.ready = true;
                mem.sourceMode = sourceMode;
                mem.query = query;
                mem.typed = searchBox->GetText();
                mem.targetAtSave = currentTarget();
                mem.picked = picked;
            }

            void restoreOrInitTab(Addons::Kind k) {
                typingPending = false;
                auto it = tabStates.find(k);
                if (it != tabStates.end() && it->second.ready) {
                    const auto& mem = it->second;
                    sourceMode = mem.sourceMode;
                    query = mem.query;
                    query.kind = k;
                    searchBox->SetText(mem.typed);
                    picked = mem.targetAtSave == currentTarget() ? mem.picked
                                                                 : std::map<std::string, ProjectBrowser::MergedHit>{};
                    lastSyncedTarget = mem.targetAtSave;
                    SyncTargetInstance();
                } else {
                    sourceMode = ProjectBrowser::supports(Addons::Source::Modrinth, k) ? SourceMode::Both
                                                                                       : SourceMode::CurseForge;
                    query = Addons::Query();
                    query.kind = k;
                    query.sort = Addons::Sort::Relevance;
                    searchBox->SetText(L"");
                    picked.clear();
                    lastSyncedTarget = currentTarget();
                    if (ProjectBrowser::usesInstance(k) && !lastSyncedTarget.empty()) {
                        ProjectBrowser::followInstance(query, lastSyncedTarget);
                    }
                }
                if (!ProjectBrowser::supports(Addons::Source::Modrinth, k)) {
                    sourceMode = SourceMode::CurseForge;
                }
                shown = ProjectBrowser::Merged();
                resultsList->setRows({});
                resultsList->setStale(false);
                shownSourceLabels.clear();
                shownLoaderLabels.clear();
                shownSortLabels.clear();
            }

            void commitSearchText() {
                typingPending = false;
                std::string next = trimmed(searchBox->GetText());
                if (next != query.text) {
                    query.text = std::move(next);
                    query.page = 0;
                    lastRenderedSig.clear();
                }
            }

            void wireEvents() {
                searchBox->OnTextChanged = [this](const std::wstring&) {
                    typingPending = true;
                    typingDue = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
                };

                sourceCombo->OnSelectionChanged = [this](int idx) {
                    if (suppressCombo || idx < 0 || idx >= (int) sourceModes.size()) return;
                    // Switching platform preserves search text and resets page cleanly.
                    if (sourceMode != sourceModes[idx]) {
                        sourceMode = sourceModes[idx];
                        query.page = 0;
                        // Ensure current sort is supported by the selected source(s).
                        auto sources = activeSources(sourceMode, kind);
                        const auto& availSorts =
                                sources.size() == 1 ? ProjectBrowser::sorts(sources.front()) : ProjectBrowser::sorts();
                        if (std::none_of(availSorts.begin(), availSorts.end(),
                                         [&](const auto& s) { return s.sort == query.sort; }) &&
                            !availSorts.empty()) {
                            query.sort = availSorts.front().sort;
                        }
                        shownLoaderLabels.clear();
                        shownSortLabels.clear();
                        lastRenderedSig.clear();
                        Refresh();
                    }
                };

                instanceCombo->OnSelectionChanged = [this](int idx) {
                    if (suppressCombo) return;
                    std::string next = idx > 0 && idx <= (int) instKeys.size() ? instKeys[idx - 1] : std::string();
                    if (host.setTargetInstance) host.setTargetInstance(next);
                    lastSyncedTarget = next;
                    picked.clear();
                    if (!next.empty()) {
                        ProjectBrowser::followInstance(query, next);
                    } else {
                        query.gameVersion.clear();
                        query.loaders.clear();
                        query.page = 0;
                    }
                    lastRenderedSig.clear();
                    Refresh();
                };

                originalCheck->OnClick = [this] {
                    const bool v = originalCheck->IsChecked();
                    if (ModNames::original() != v) {
                        ModNames::setOriginal(v);
                        lastRenderedSig.clear();
                        Refresh();
                    }
                };

                versionCombo->OnSelectionChanged = [this](int idx) {
                    if (suppressCombo || idx < 0 || idx >= (int) versionChoices.size()) return;
                    if (query.gameVersion != versionChoices[idx]) {
                        query.gameVersion = versionChoices[idx];
                        query.page = 0;
                        lastRenderedSig.clear();
                        Refresh();
                    }
                };

                loaderCombo->OnSelectionChanged = [this](int idx) {
                    if (suppressCombo || idx < 0 || idx >= (int) loaderChoices.size()) return;
                    std::vector<std::string> next;
                    if (!loaderChoices[idx].empty()) next.push_back(loaderChoices[idx]);
                    if (query.loaders != next) {
                        query.loaders = std::move(next);
                        query.page = 0;
                        lastRenderedSig.clear();
                        Refresh();
                    }
                };

                sortCombo->OnSelectionChanged = [this](int idx) {
                    if (suppressCombo || idx < 0 || idx >= (int) sortChoices.size()) return;
                    if (query.sort != sortChoices[idx]) {
                        query.sort = sortChoices[idx];
                        query.page = 0;
                        lastRenderedSig.clear();
                        Refresh();
                    }
                };

                filtersBtn->OnClick = [this] {
                    CatalogFiltersDialog::State st{query.categories, query.client, query.server, query.openSource};
                    CatalogFiltersDialog dlg;
                    HWND owner = host.hwnd ? host.hwnd() : nullptr;
                    if (dlg.show(owner, activeSources(sourceMode, kind), kind, st)) {
                        query.categories = std::move(st.categories);
                        query.client = st.client;
                        query.server = st.server;
                        query.openSource = st.openSource;
                        query.page = 0;
                        lastRenderedSig.clear();
                        updateFilterButtonCaption();
                        layout();
                        Refresh();
                    }
                };

                resultsList->OnOpen = [this](int idx) {
                    if (idx < 0 || idx >= (int) shown.hits.size()) return;
                    const auto& mh = shown.hits[idx];
                    DownloadRoute route;
                    route.view = DownloadRoute::View::Project;
                    route.source = mh.primary;
                    route.kind = kind;
                    route.hit = mh.hit;
                    route.alternates = mh.found;
                    route.versionFilter = query.gameVersion;
                    route.loaderFilter = query.loaders.size() == 1 ? query.loaders.front() : std::string();
                    if (host.openRoute) host.openRoute(route);
                };

                resultsList->OnTogglePick = [this](int idx) {
                    if (idx < 0 || idx >= (int) shown.hits.size()) return;
                    const auto& mh = shown.hits[idx];
                    const std::string key = pickIdentity(mh);
                    if (picked.count(key)) picked.erase(key);
                    else picked[key] = mh;
                    syncBatchUi();
                };

                batchInstallBtn->OnClick = [this] { installPickedBatch(); };
                batchClearBtn->OnClick = [this] {
                    picked.clear();
                    syncBatchUi();
                };

                retryBtn->OnClick = [this] {
                    Addons::Query base = effectiveBaseQuery();
                    for (auto s : activeSources(sourceMode, kind)) {
                        Addons::refresh(s, DownloadUi::queryForSource(s, base));
                    }
                    lastRenderedSig.clear();
                    Refresh();
                };

                prevBtn->OnClick = [this] {
                    if (query.page > 0) {
                        --query.page;
                        lastRenderedSig.clear();
                        Refresh();
                    }
                };
                nextBtn->OnClick = [this] {
                    if (query.page + 1 < std::max(1, shown.pages)) {
                        ++query.page;
                        lastRenderedSig.clear();
                        Refresh();
                    }
                };
            }

            void installPickedBatch() {
                const std::string target = currentTarget();
                if (picked.empty() || Instances::find(target) == nullptr) return;
                std::vector<ProjectInstaller::Pick> picks;
                picks.reserve(picked.size());
                for (const auto& [k, mh] : picked) {
                    ProjectInstaller::Pick p;
                    p.title = mh.hit.title;
                    p.icon = mh.hit.iconUrl;
                    for (const auto& f : mh.found) {
                        p.projects.emplace_back(f.source, f.hit.id);
                    }
                    if (p.projects.empty()) p.projects.emplace_back(mh.primary, mh.hit.id);
                    picks.push_back(std::move(p));
                }
                ProjectInstaller::installAll(picks, kind, target);
                picked.clear();
                syncBatchUi();
            }

            void syncBatchUi() {
                const bool canBatch = ProjectBrowser::usesInstance(kind) && kind != Addons::Kind::Datapack &&
                        kind != Addons::Kind::World && Instances::find(currentTarget()) != nullptr;
                std::set<std::string> keys;
                if (canBatch) {
                    for (const auto& [k, _] : picked) keys.insert(k);
                } else if (!picked.empty()) {
                    picked.clear();
                }
                resultsList->setPickedKeys(std::move(keys), canBatch);
                const bool hasPicked = canBatch && !picked.empty();
                batchInstallBtn->SetVisible(hasPicked);
                batchClearBtn->SetVisible(hasPicked);
                countLabel->SetVisible(!hasPicked);
                if (hasPicked) {
                    batchInstallBtn->SetCaption(I18n::trwf("ui.exui.downloads.batch_install", picked.size()));
                    layoutBottomBar();
                }
            }

            int activeFilterCount() const {
                std::set<std::string> uniqueLabels;
                auto cats = ProjectBrowser::categories(activeSources(sourceMode, kind), kind);
                std::set<std::string> chosen(query.categories.begin(), query.categories.end());
                int count = 0;
                for (const auto& c : cats) {
                    for (const auto& k : c.keys) {
                        if (chosen.count(k)) {
                            ++count;
                            break;
                        }
                    }
                }
                if (query.client) ++count;
                if (query.server) ++count;
                if (query.openSource) ++count;
                return count;
            }

            void updateFilterButtonCaption() {
                const int n = activeFilterCount();
                filtersBtn->SetCaption(n > 0 ? I18n::trwf("ui.exui.downloads.filters_count", n)
                                             : I18n::trw("ui.exui.downloads.filters"));
            }

            void fillControls() {
                // 1. Sources combo
                std::vector<SourceMode> modes;
                std::vector<std::wstring> srcLabels;
                const bool hasMr = ProjectBrowser::supports(Addons::Source::Modrinth, kind);
                const bool hasCf = ProjectBrowser::supports(Addons::Source::CurseForge, kind);
                if (hasMr && hasCf) {
                    modes.push_back(SourceMode::Both);
                    srcLabels.push_back(I18n::trw("ui.downloads.filter.all_sources"));
                }
                if (hasMr) {
                    modes.push_back(SourceMode::Modrinth);
                    srcLabels.push_back(L"Modrinth");
                }
                if (hasCf) {
                    modes.push_back(SourceMode::CurseForge);
                    srcLabels.push_back(L"CurseForge");
                }
                int srcSel = 0;
                for (size_t i = 0; i < modes.size(); ++i) {
                    if (modes[i] == sourceMode) srcSel = (int) i;
                }
                if (srcLabels != shownSourceLabels || modes != sourceModes) {
                    suppressCombo = true;
                    shownSourceLabels = srcLabels;
                    sourceModes = std::move(modes);
                    sourceCombo->SetItems(srcLabels);
                    suppressCombo = false;
                }
                if (sourceCombo->GetSelectedIndex() != srcSel) {
                    suppressCombo = true;
                    sourceCombo->SetSelectedIndex(srcSel);
                    suppressCombo = false;
                }

                // 2. Target Instance combo
                const bool useInst = ProjectBrowser::usesInstance(kind);
                instanceCombo->SetVisible(useInst);
                if (useInst) {
                    const std::string target = currentTarget();
                    std::vector<std::wstring> labels{I18n::trw("ui.downloads.instance.none")};
                    std::vector<std::string> keys;
                    int sel = 0;
                    for (const auto& entry : Instances::list()) {
                        keys.push_back(entry.key);
                        labels.push_back(Platform::widen(entry.info.id));
                        if (entry.key == target) sel = (int) keys.size();
                    }
                    if (labels != shownInstLabels || keys != instKeys) {
                        suppressCombo = true;
                        shownInstLabels = labels;
                        instKeys = std::move(keys);
                        instanceCombo->SetItems(labels);
                        suppressCombo = false;
                    }
                    if (instanceCombo->GetSelectedIndex() != sel) {
                        suppressCombo = true;
                        instanceCombo->SetSelectedIndex(sel);
                        suppressCombo = false;
                    }
                }

                // 3. Game Versions combo
                std::vector<std::wstring> verLabels{I18n::trw("ui.downloads.filter.all_versions")};
                std::vector<std::string> vers{std::string()};
                for (const auto& v : Catalog::minecraft().list) {
                    if (v.type == "release") {
                        vers.push_back(v.id);
                        verLabels.push_back(Platform::widen(v.id));
                    }
                }
                if (!query.gameVersion.empty() &&
                    std::find(vers.begin(), vers.end(), query.gameVersion) == vers.end()) {
                    vers.insert(vers.begin() + 1, query.gameVersion);
                    verLabels.insert(verLabels.begin() + 1, Platform::widen(query.gameVersion));
                }
                int verSel = 0;
                for (size_t i = 0; i < vers.size(); ++i) {
                    if (vers[i] == query.gameVersion) verSel = (int) i;
                }
                if (verLabels != shownVersionLabels || vers != versionChoices) {
                    suppressCombo = true;
                    shownVersionLabels = verLabels;
                    versionChoices = std::move(vers);
                    versionCombo->SetItems(verLabels);
                    suppressCombo = false;
                }
                if (versionCombo->GetSelectedIndex() != verSel) {
                    suppressCombo = true;
                    versionCombo->SetSelectedIndex(verSel);
                    suppressCombo = false;
                }

                // 4. Loaders combo
                auto sources = activeSources(sourceMode, kind);
                auto tags = ProjectBrowser::loaderTagsOf(sources, kind);
                const bool showLoaders = !tags.empty();
                loaderCombo->SetVisible(showLoaders);
                if (showLoaders) {
                    std::vector<std::wstring> lLabels{I18n::trw("ui.downloads.filter.all_loaders")};
                    std::vector<std::string> lKeys{std::string()};
                    int lSel = 0;
                    const std::string curLoader = query.loaders.size() == 1 ? query.loaders.front() : std::string();
                    for (const auto& t : tags) {
                        lKeys.push_back(t);
                        lLabels.push_back(Platform::widen(Modrinth::label(t)));
                        if (t == curLoader) lSel = (int) lKeys.size() - 1;
                    }
                    if (lLabels != shownLoaderLabels || lKeys != loaderChoices) {
                        suppressCombo = true;
                        shownLoaderLabels = lLabels;
                        loaderChoices = std::move(lKeys);
                        loaderCombo->SetItems(lLabels);
                        suppressCombo = false;
                    }
                    if (loaderCombo->GetSelectedIndex() != lSel) {
                        suppressCombo = true;
                        loaderCombo->SetSelectedIndex(lSel);
                        suppressCombo = false;
                    }
                }

                // 5. Sorts combo
                const auto& sortOpts =
                        sources.size() == 1 ? ProjectBrowser::sorts(sources.front()) : ProjectBrowser::sorts();
                std::vector<std::wstring> sLabels;
                std::vector<Addons::Sort> sKeys;
                int sSel = 0;
                for (size_t i = 0; i < sortOpts.size(); ++i) {
                    sKeys.push_back(sortOpts[i].sort);
                    sLabels.push_back(Platform::widen(sortOpts[i].label));
                    if (sortOpts[i].sort == query.sort) sSel = (int) i;
                }
                if (sLabels != shownSortLabels || sKeys != sortChoices) {
                    suppressCombo = true;
                    shownSortLabels = sLabels;
                    sortChoices = std::move(sKeys);
                    sortCombo->SetItems(sLabels);
                    suppressCombo = false;
                }
                if (sortCombo->GetSelectedIndex() != sSel && !sKeys.empty()) {
                    suppressCombo = true;
                    sortCombo->SetSelectedIndex(sSel);
                    suppressCombo = false;
                }
            }

            Addons::Query effectiveBaseQuery(bool* outTranslating = nullptr) const {
                Addons::Query base = query;
                bool translating = false;
                if (ModNames::applies(kind)) {
                    ModNames::Rewrite rw = ModNames::rewrite(query.text);
                    translating = rw.waiting;
                    base.text = rw.text;
                }
                if (outTranslating) *outTranslating = translating;
                return base;
            }

            void runAndRenderSearch() {
                auto sources = activeSources(sourceMode, kind);
                bool translating = false;
                Addons::Query base = effectiveBaseQuery(&translating);

                std::vector<std::pair<Addons::Source, const Addons::Results*>> lists;
                for (auto s : sources) {
                    lists.push_back({s, &Addons::search(s, DownloadUi::queryForSource(s, base))});
                }
                ProjectBrowser::Merged merged = ProjectBrowser::merge(lists);

                bool named = true;
                if (merged.status == Addons::Status::Ready && ModNames::applies(kind) && !ModNames::original()) {
                    std::vector<Addons::Hit> hits;
                    hits.reserve(merged.hits.size());
                    for (const auto& mh : merged.hits) hits.push_back(mh.hit);
                    named = ModNames::resolved(hits);
                }
                const bool failed = merged.status == Addons::Status::Failed;
                const bool loading = !failed && (merged.status != Addons::Status::Ready || !named || translating);
                const bool ready = merged.status == Addons::Status::Ready && named && !translating;

                if (ready) {
                    std::string sig = std::to_string(merged.total) + ":" + std::to_string(merged.hits.size()) + ":" +
                            std::to_string(query.page) + ":" + std::to_string((int) sourceMode);
                    if (!merged.hits.empty()) {
                        sig += ":" + merged.hits.front().hit.id + ":" + merged.hits.back().hit.id;
                    }
                    const int nameRev = ModNames::revision();
                    const bool origMode = ModNames::original();
                    if (sig != lastRenderedSig || nameRev != lastModNameRev || origMode != lastOriginalMode) {
                        lastRenderedSig = sig;
                        lastModNameRev = nameRev;
                        lastOriginalMode = origMode;
                        shown = merged;
                        rebuildRows(true);
                    }
                } else if (failed && !shown.hits.empty()) {
                    shown = ProjectBrowser::Merged();
                    lastRenderedSig.clear();
                    resultsList->setRows({});
                }

                std::wstring emptyMsg;
                if (failed) {
                    emptyMsg = I18n::trwf("ui.downloads.search_failed", merged.error);
                } else if (loading) {
                    emptyMsg = sources.size() == 1
                            ? I18n::trwf("ui.exui.downloads.searching_source", Addons::sourceName(sources.front()))
                            : I18n::trw("ui.downloads.searching");
                } else {
                    emptyMsg = I18n::trw("ui.downloads.catalog.no_results");
                }
                resultsList->setMessage(std::move(emptyMsg));
                resultsList->setStale(!shown.hits.empty() && (loading || failed));
                resultsList->pollIcons();
                syncBatchUi();

                retryBtn->SetVisible(failed);
                const bool counted = !shown.hits.empty() || ready;
                countLabel->SetCaption(
                        counted ? I18n::trwf(shown.total == 1 ? I18n::key("ui.downloads.catalog.total_one")
                                                              : I18n::key("ui.downloads.catalog.total_other"),
                                             shown.total)
                                : L"");
                const int pages = std::max(1, shown.pages);
                pageLabel->SetCaption(
                        I18n::trwf("ui.exui.downloads.page_indicator", std::min(query.page, pages - 1) + 1, pages));
                prevBtn->SetEnabled(!loading && query.page > 0);
                nextBtn->SetEnabled(!loading && query.page + 1 < pages);
            }

            void rebuildRows(bool resetScroll) {
                std::vector<CatalogProjectList::Row> rows;
                rows.reserve(shown.hits.size());
                for (const auto& mh : shown.hits) {
                    const auto& h = mh.hit;
                    std::string mainTitle = DownloadUi::displayTitle(h.title, kind);
                    std::string secTitle = DownloadUi::secondaryTitle(h.title, kind);
                    std::string byline;
                    if (!h.author.empty()) byline = h.author;
                    int catLimit = 0;
                    for (const auto& cat : h.categories) {
                        if (++catLimit > 3) break;
                        std::string lbl = mh.primary == Addons::Source::Modrinth ? Modrinth::label(cat) : cat;
                        if (!byline.empty()) byline += "  ";
                        byline += lbl;
                    }
                    std::wstring srcs;
                    for (const auto& f : mh.found) {
                        if (!srcs.empty()) srcs += L" / ";
                        srcs += Platform::widen(Addons::sourceName(f.source));
                    }
                    std::wstring dl = I18n::trwf(h.downloads == 1 ? I18n::key("ui.downloads.author.downloads_one")
                                                                  : I18n::key("ui.downloads.author.downloads_other"),
                                                 Addons::count(h.downloads));
                    rows.push_back({pickIdentity(mh), Platform::widen(mainTitle), Platform::widen(secTitle),
                                    Platform::widen(byline), Platform::widen(h.description), std::move(dl),
                                    std::move(srcs), h.iconUrl});
                }
                resultsList->setRows(std::move(rows), resetScroll);
            }

            void layoutBottomBar() {
                const int w = GetWidth(), h = GetHeight();
                if (w <= 0 || h <= 0) return;
                const int pad = 12;
                const int botY = h - pad - 28;
                const int prevW = DownloadUi::measureBtn(prevBtn, 68);
                const int nextW = DownloadUi::measureBtn(nextBtn, 68);
                const int pageW = 94;
                const int retryW = DownloadUi::measureBtn(retryBtn, 68);

                nextBtn->SetBounds(w - pad - nextW, botY, nextW, 28);
                pageLabel->SetBounds(w - pad - nextW - 4 - pageW, botY, pageW, 28);
                prevBtn->SetBounds(w - pad - nextW - 4 - pageW - 4 - prevW, botY, prevW, 28);
                const int rightReserved = prevW + pageW + nextW + 16;

                retryBtn->SetBounds(w - pad - rightReserved - retryW, botY, retryW, 28);

                const int batchW = DownloadUi::measureBtn(batchInstallBtn, 110);
                const int clearW = DownloadUi::measureBtn(batchClearBtn, 78);
                batchInstallBtn->SetBounds(pad, botY, batchW, 28);
                batchClearBtn->SetBounds(pad + batchW + 6, botY, clearW, 28);
                countLabel->SetBounds(pad, botY, std::max(80, w - pad * 2 - rightReserved - retryW - 10), 28);
            }

            void layout() {
                const int w = GetWidth(), h = GetHeight();
                if (w <= 0 || h <= 0) return;
                const int pad = 12;
                const int innerW = std::max(240, w - pad * 2);

                // Row 1: Search | Platform | Target Instance (optional) | Original Name (optional)
                const bool useInst = ProjectBrowser::usesInstance(kind);
                const bool showOrig = ModNames::applies(kind);
                const int srcW = 112;
                const int instW = useInst ? std::clamp(innerW * 24 / 100, 140, 210) : 0;
                const int origW = showOrig
                        ? std::max(58, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*originalCheck)) + 28)
                        : 0;
                const int extra1 = srcW + 6 + (useInst ? instW + 6 : 0) + (showOrig ? origW + 6 : 0);
                const int searchW = std::max(120, innerW - extra1);

                int x = pad;
                searchBox->SetBounds(x, pad, searchW, 28);
                x += searchW + 6;
                sourceCombo->SetBounds(x, pad, srcW, 28);
                x += srcW + 6;
                if (useInst) {
                    instanceCombo->SetBounds(x, pad, instW, 28);
                    x += instW + 6;
                }
                if (showOrig) {
                    originalCheck->SetBounds(x, pad + 1, origW, 26);
                }

                // Row 2: Version | Loader (optional) | Sort | Filters
                const int r2Y = pad + 34;
                const bool showLoaders = !ProjectBrowser::loaderTagsOf(activeSources(sourceMode, kind), kind).empty();
                const int filterW = DownloadUi::measureBtn(filtersBtn, 72);
                const int sortW = 116;
                const int verW = 126;
                const int loadW = showLoaders ? 126 : 0;

                x = pad;
                versionCombo->SetBounds(x, r2Y, verW, 28);
                x += verW + 6;
                if (showLoaders) {
                    loaderCombo->SetBounds(x, r2Y, loadW, 28);
                    x += loadW + 6;
                }
                sortCombo->SetBounds(x, r2Y, sortW, 28);
                x += sortW + 6;
                filtersBtn->SetBounds(x, r2Y, filterW, 28);

                // Results list
                const int listY = r2Y + 34;
                const int botY = h - pad - 28;
                resultsList->SetBounds(pad, listY, innerW, std::max(80, botY - listY - 8));
                layoutBottomBar();
            }
        };
    } // namespace

    std::shared_ptr<CatalogDownloadPanel> createDownloadCatalogPanel() {
        return std::make_shared<DownloadCatalogPanelImpl>();
    }
} // namespace ForgottenMelody
