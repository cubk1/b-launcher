#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/DownloadsWindow.h"
#include "app/downloads/Addons.h"
#include "app/downloads/Modrinth.h"
#include "app/downloads/ProjectInstaller.h"
#include "app/downloads/ProjectBrowser.h"
#include "app/instances/Installer.h"
#include "app/instances/ModpackSetup.h"
#include "app/instances/Instances.h"
#include "app/instances/InstanceSettings.h"
#include "app/system/Catalog.h"
#include "app/system/Config.h"
#include "app/system/Pixels.h"
#include "app/system/Platform.h"
#include "ui/exui/Resources.h"
#include "ui/exui/widgets/ComboBox.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ListView.h"
#include "ui/exui/widgets/ScrollBar.h"
#include "ui/exui/windows/Dialogs.h"
#include "ui/exui/windows/InstallControls.h"

#include <core/base/i18n.hpp>
#include <core/base/json.hpp>
#include <core/base/strings.hpp>
#include <core/modpack/modpack.hpp>

#include <algorithm>
#include <filesystem>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ForgottenMelody {

    namespace {
        using Addons::Kind;
        using Addons::Source;
        using exui::ControlKind;

        enum : uint32_t {
            NEW_PANEL = SectionedForm::FIRST_CONTROL,
            MOD_PANEL,
            MODPACK_PANEL,
            RESOURCE_PACK_PANEL,
            SHADER_PANEL,
            DATAPACK_PANEL,
            // The search, the same for every kind, and a project's page in its place.
            BROWSE,
            SEARCH_VIEW,
            PROJECT_VIEW,
            SOURCE,
            SEARCH,
            INSTANCE,
            VERSION,
            LOADER,
            CATEGORY,
            SORT,
            COUNT,
            RESULTS,
            RETRY,
            PREVIOUS,
            PAGE,
            NEXT,
            BACK,
            HEADER,
            WEBSITE,
            PROJECT_INSTANCE,
            PROJECT_VERSION,
            PROJECT_LOADER,
            VERSIONS,
            VERSIONS_RETRY,
            STATUS,
            ACTION,
            // 新建实例: a game version, then the instance and its loaders, and the install in their place.
            PICK_VIEW,
            SETUP_VIEW,
            PROGRESS_VIEW,
            GAME_SEARCH,
            RELEASES,
            SNAPSHOTS,
            APRIL_FOOLS,
            OLD_VERSIONS,
            GAME_REFRESH,
            IMPORT,
            GAMES,
            GAMES_RETRY,
            PICK_STATUS,
            NEXT_STEP,
            SETUP_BACK,
            SETUP_TITLE,
            LOADERS_REFRESH,
            NAME_LABEL,
            NAME,
            PLACE_LABEL,
            PLACE,
            // A name and a value on each of four rows.
            INFO,
            SETUP_STATUS = INFO + 8,
            INSTALL,
            LOADER_ROWS,
            PROGRESS = LOADER_ROWS + LoaderRows::ID_COUNT,
            FINISH = PROGRESS + InstallProgress::ID_COUNT,
        };

        struct KindInfo {
            Kind kind;
            I18n::key_id label;
            uint32_t panel;
        };
        // In the order of the default interface, after New Instance.
        constexpr KindInfo KINDS[] = {
                {Kind::Mod, I18n::key("ui.downloads.kind.mod"), MOD_PANEL},
                {Kind::Modpack, I18n::key("ui.downloads.kind.modpack"), MODPACK_PANEL},
                {Kind::ResourcePack, I18n::key("ui.downloads.kind.resourcepack"), RESOURCE_PACK_PANEL},
                {Kind::Shader, I18n::key("ui.downloads.kind.shader"), SHADER_PANEL},
                {Kind::Datapack, I18n::key("ui.downloads.kind.datapack"), DATAPACK_PANEL},
        };

        // LiveForm's refresh timer is 1.
        constexpr UINT_PTR SEARCH_TIMER = 2;
        // The search waits for a pause in the typing, as in the default interface.
        constexpr UINT TYPING_PAUSE_MS = 400;
        // The section shown last, for the rest of the run; 模组 at first.
        int lastSection = 1;

        // The results of a search, a project a row in the manner of the default interface: its icon, its title with
        // the author and the tags, the description below and the downloads at the right.
        class ProjectList : public exui::Widget {
        public:
            struct Row {
                std::wstring title, byline, description, downloads;
                std::string icon;
            };

            std::function<void(int)> OnOpen;

            ProjectList(int x, int y, int width, int height) {
                SetBounds(x, y, width, height);
                SetTabStop(true);
                bar = &Add<exui::ScrollBar>();
                bar->SetVisible(false);
                bar->SetLineStep(ROW_H / 2);
                bar->OnScroll = [this](int position) {
                    scroll = position;
                    Invalidate();
                };
            }

            void setRows(std::vector<Row> next) {
                rows = std::move(next);
                // Only the icons of these rows stay; others are made again from those Addons keeps.
                std::erase_if(icons, [&](const auto& icon) {
                    return std::none_of(rows.begin(), rows.end(),
                                        [&](const Row& row) { return row.icon == icon.first; });
                });
                scroll = 0;
                hovered = pressed = -1;
                layout();
                Invalidate();
            }

            // What the list says while it has no rows.
            void setMessage(const std::wstring& text) {
                if (text != message) {
                    message = text;
                    Invalidate();
                }
            }

            // Rows that the next search will replace look faded.
            void setStale(bool value) {
                if (value != stale) {
                    stale = value;
                    Invalidate();
                }
            }

            // Takes in the icons that arrived since the last call.
            void updateIcons() {
                bool arrived = false;
                for (const Row& row : rows) {
                    if (row.icon.empty()) {
                        continue;
                    }
                    auto& icon = icons[row.icon];
                    if (icon == nullptr) {
                        if (std::shared_ptr<const Pixels> pixels = Addons::icon(row.icon)) {
                            icon = exui::BitmapFromRgba(pixels->width, pixels->height, pixels->rgba);
                            arrived = arrived || icon != nullptr;
                        }
                    }
                }
                if (arrived) {
                    Invalidate();
                }
            }

            void OnPaint(Gdiplus::Graphics& g) override {
                using namespace Gdiplus;
                layout();
                SolidBrush backing(Color(0xD2FFFFFF));
                g.FillRectangle(&backing, 0, 0, GetWidth(), GetHeight());
                Pen border(Color(0x50000000));
                g.DrawRectangle(&border, 0, 0, GetWidth() - 1, GetHeight() - 1);
                const Rect view(INSET, INSET, GetWidth() - 2 * INSET - (bar->IsVisible() ? BAR_W : 0),
                                GetHeight() - 2 * INSET);
                g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
                g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
                // Use the active locale's display font rather than the window's body font: descriptions are mostly Latin.
                FontFamily preferred(exui::DisplayFontFamily().c_str());
                FontFamily fallback(exui::DefaultFontFamily().c_str());
                const FontFamily* family = preferred.GetLastStatus() == Ok
                        ? &preferred
                        : (fallback.GetLastStatus() == Ok ? &fallback : FontFamily::GenericSansSerif());
                Font title(family, 13, FontStyleBold, UnitPixel);
                Font text(family, 12, FontStyleRegular, UnitPixel);
                Font* body = &text;
                StringFormat line;
                line.SetFormatFlags(StringFormatFlagsNoWrap);
                line.SetTrimming(StringTrimmingEllipsisCharacter);
                line.SetLineAlignment(StringAlignmentCenter);
                StringFormat right;
                right.SetFormatFlags(StringFormatFlagsNoWrap);
                right.SetLineAlignment(StringAlignmentCenter);
                right.SetAlignment(StringAlignmentFar);
                const auto saved = g.Save();
                g.SetClip(view, CombineModeIntersect);
                if (rows.empty()) {
                    StringFormat centered;
                    centered.SetAlignment(StringAlignmentCenter);
                    centered.SetLineAlignment(StringAlignmentCenter);
                    SolidBrush muted(Color(0x96000000));
                    g.DrawString(message.c_str(), -1, body,
                                 RectF((REAL) view.X, (REAL) view.Y, (REAL) view.Width, (REAL) view.Height), &centered,
                                 &muted);
                    g.Restore(saved);
                    return;
                }
                const BYTE fade = stale ? 0x60 : 0xD2;
                SolidBrush ink(Color(fade, 0, 0, 0));
                SolidBrush muted(Color(stale ? 0x40 : 0x96, 0, 0, 0));
                SolidBrush hover(Color(0x18000000));
                SolidBrush placeholder(Color(0x18000000));
                Pen divider(Color(0x14000000));
                int first = scroll / ROW_H;
                for (int i = first; i < (int) rows.size(); i++) {
                    const Row& row = rows[i];
                    int y = view.Y + i * ROW_H - scroll;
                    if (y >= view.GetBottom()) {
                        break;
                    }
                    if (i == hovered && !stale) {
                        g.FillRectangle(&hover, view.X, y, view.Width, ROW_H);
                    }
                    if (i > 0) {
                        g.DrawLine(&divider, view.X + 8, y, view.GetRight() - 8, y);
                    }
                    RectF icon((REAL) view.X + 8, (REAL) y + 6, ICON, ICON);
                    auto found = icons.find(row.icon);
                    if (found != icons.end() && found->second != nullptr) {
                        ImageAttributes attributes;
                        ColorMatrix matrix = {{{1, 0, 0, 0, 0},
                                               {0, 1, 0, 0, 0},
                                               {0, 0, 1, 0, 0},
                                               {0, 0, 0, stale ? 0.4f : 1.0f, 0},
                                               {0, 0, 0, 0, 1}}};
                        attributes.SetColorMatrix(&matrix);
                        g.DrawImage(found->second.get(), icon, 0, 0, (REAL) found->second->GetWidth(),
                                    (REAL) found->second->GetHeight(), UnitPixel, &attributes);
                    } else {
                        g.FillRectangle(&placeholder, icon);
                    }
                    REAL textX = (REAL) view.X + 8 + ICON + 10;
                    REAL rightEdge = (REAL) view.GetRight() - 10;
                    RectF downloads(rightEdge - 115, (REAL) y + 5, 115, 20);
                    g.DrawString(row.downloads.c_str(), -1, body, downloads, &right, &muted);
                    RectF heading(textX, (REAL) y + 5, rightEdge - 121 - textX, 20);
                    RectF titleSize;
                    g.MeasureString(row.title.c_str(), -1, &title, heading, &line, &titleSize);
                    g.DrawString(row.title.c_str(), -1, &title, heading, &line, &ink);
                    RectF byline(textX + titleSize.Width + 6, (REAL) y + 5,
                                 std::max<REAL>(0, heading.GetRight() - textX - titleSize.Width - 6), 20);
                    g.DrawString(row.byline.c_str(), -1, body, byline, &line, &muted);
                    RectF description(textX, (REAL) y + 28, rightEdge - textX, 18);
                    g.DrawString(row.description.c_str(), -1, body, description, &line, &muted);
                }
                g.Restore(saved);
            }

            bool OnMouseMove(int, int y, UINT) override {
                int at = rowAt(y);
                if (at != hovered) {
                    hovered = at;
                    Invalidate();
                }
                return true;
            }

            void OnMouseLeave() override {
                hovered = -1;
                Invalidate();
                Widget::OnMouseLeave();
            }

            bool OnMouseDown(int, int y, UINT button) override {
                pressed = button == VK_LBUTTON && !stale ? rowAt(y) : -1;
                return true;
            }

            bool OnMouseUp(int, int y, UINT button) override {
                if (button == VK_LBUTTON && pressed >= 0 && rowAt(y) == pressed && OnOpen) {
                    OnOpen(pressed);
                }
                pressed = -1;
                return true;
            }

            bool OnMouseWheel(int delta, int, int) override {
                if (maxScroll() <= 0) {
                    return false;
                }
                scroll -= delta * ROW_H / WHEEL_DELTA;
                layout();
                Invalidate();
                return true;
            }

        private:
            static constexpr int ROW_H = 52, ICON = 40, INSET = 2, BAR_W = 10;

            exui::ScrollBar* bar = nullptr;
            std::vector<Row> rows;
            // The icons by address; empty until they arrive.
            std::map<std::string, std::unique_ptr<Gdiplus::Bitmap>> icons;
            std::wstring message;
            bool stale = false;
            int scroll = 0, hovered = -1, pressed = -1;

            int viewHeight() const {
                return std::max(0, GetHeight() - 2 * INSET);
            }

            int maxScroll() const {
                return std::max(0, (int) rows.size() * ROW_H - viewHeight());
            }

            void layout() {
                int most = maxScroll();
                scroll = std::clamp(scroll, 0, most);
                bar->SetVisible(most > 0);
                bar->SetBounds(GetWidth() - INSET - BAR_W, INSET, BAR_W, viewHeight());
                bar->SetRange(0, most, viewHeight());
                bar->SetPosition(scroll);
            }

            int rowAt(int y) const {
                if (y < INSET || y >= INSET + viewHeight()) {
                    return -1;
                }
                int at = (y - INSET + scroll) / ROW_H;
                return at < (int) rows.size() ? at : -1;
            }
        };

        // The top of a project's page: its icon, its title, the author and the downloads, and its description.
        class ProjectHeader : public exui::Widget {
        public:
            ProjectHeader(int x, int y, int width, int height) {
                SetBounds(x, y, width, height);
            }

            void show(const Addons::Hit& hit) {
                title = Platform::widen(hit.title);
                std::string line = hit.author.empty() ? std::string() : "by " + hit.author + "  -  ";
                std::string downloads = I18n::trf(hit.downloads == 1 ? I18n::key("ui.downloads.author.downloads_one")
                                                                     : I18n::key("ui.downloads.author.downloads_other"),
                                                  Addons::count(hit.downloads));
                byline = Platform::widen(line + downloads);
                description = Platform::widen(hit.description);
                if (iconUrl != hit.iconUrl) {
                    iconUrl = hit.iconUrl;
                    icon.reset();
                }
                Invalidate();
            }

            void updateIcon() {
                if (icon == nullptr && !iconUrl.empty()) {
                    if (std::shared_ptr<const Pixels> pixels = Addons::icon(iconUrl)) {
                        icon = exui::BitmapFromRgba(pixels->width, pixels->height, pixels->rgba);
                        Invalidate();
                    }
                }
            }

            void OnPaint(Gdiplus::Graphics& g) override {
                using namespace Gdiplus;
                g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
                g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
                RectF iconBox(0, 4, 40, 40);
                if (icon != nullptr) {
                    g.DrawImage(icon.get(), iconBox);
                } else {
                    SolidBrush placeholder(Color(0x18000000));
                    g.FillRectangle(&placeholder, iconBox);
                }
                FontFamily preferred(exui::DisplayFontFamily().c_str());
                FontFamily fallback(exui::DefaultFontFamily().c_str());
                const FontFamily* family = preferred.GetLastStatus() == Ok
                        ? &preferred
                        : (fallback.GetLastStatus() == Ok ? &fallback : FontFamily::GenericSansSerif());
                Font big(family, 16, FontStyleBold, UnitPixel);
                Font text(family, 12, FontStyleRegular, UnitPixel);
                StringFormat line;
                line.SetFormatFlags(StringFormatFlagsNoWrap);
                line.SetTrimming(StringTrimmingEllipsisCharacter);
                line.SetLineAlignment(StringAlignmentCenter);
                SolidBrush ink(Color(0xD2000000)), muted(Color(0x96000000));
                REAL width = (REAL) GetWidth() - 50;
                g.DrawString(title.c_str(), -1, &big, RectF(50, 0, width, 22), &line, &ink);
                g.DrawString(byline.c_str(), -1, &text, RectF(50, 22, width, 16), &line, &muted);
                g.DrawString(description.c_str(), -1, &text, RectF(50, 38, width, 16), &line, &muted);
            }

        private:
            std::wstring title, byline, description;
            std::string iconUrl;
            std::unique_ptr<Gdiplus::Bitmap> icon;
        };

        std::wstring versionTypeLabel(const std::string& type) {
            return I18n::trw(type == "beta"        ? I18n::key("instances.mod_manager.channel_beta")
                                     : type == "alpha" ? I18n::key("ui.downloads.version_type.alpha")
                                                       : I18n::key("ui.instances.new.kind_release"));
        }

        // The kinds of game versions listed, for the rest of the run; at first only releases.
        bool showReleases = true, showSnapshots = false, showAprilFools = false, showOld = false;

        std::wstring gameTypeLabel(const blb::meta::manifest_version& version) {
            switch (Catalog::kindOf(version)) {
                case Catalog::Kind::Release: return I18n::trw("ui.instances.new.kind_release");
                case Catalog::Kind::AprilFools: return I18n::trw("ui.instances.new.kind_april_fools");
                case Catalog::Kind::Old: return I18n::trw("instances.covers.stage_old");
                default: return I18n::trw("ui.instances.new.kind_snapshot");
            }
        }

        bool listedType(const blb::meta::manifest_version& version) {
            switch (Catalog::kindOf(version)) {
                case Catalog::Kind::Release: return showReleases;
                case Catalog::Kind::AprilFools: return showAprilFools;
                case Catalog::Kind::Old: return showOld;
                default: return showSnapshots;
            }
        }

        // 下载中心 in the frame of the 2014 window, its sections those of the default interface: 新建实例, then a
        // search of Modrinth or CurseForge for each kind of thing, which can follow the instance it is for, and the
        // page of a project with its versions.
        class DownloadsWindow : public SectionedForm {
        public:
            bool create(HWND parent) {
                const exui::ControlSpec CONTROLS[] = {
                        // A game version
                        {GAME_SEARCH, ControlKind::Edit, {225, 86, 95, 26}},
                        {RELEASES, ControlKind::Check, {324, 86, 78, 26}},
                        {SNAPSHOTS, ControlKind::Check, {404, 86, 86, 26}},
                        {APRIL_FOOLS, ControlKind::Check, {492, 86, 96, 26}},
                        {OLD_VERSIONS, ControlKind::Check, {590, 86, 88, 26}},
                        {GAME_REFRESH, ControlKind::Button, {682, 85, 70, 28}},
                        {IMPORT, ControlKind::Button, {758, 85, 112, 28}},
                        {GAMES, ControlKind::List, {225, 119, 645, 380}},
                        {.id = GAMES_RETRY,
                         .kind = ControlKind::Button,
                         .bounds = {507, 310, 80, 30},
                         .visible = false},
                        {PICK_STATUS, ControlKind::Label, {225, 510, 540, 26}},
                        {NEXT_STEP, ControlKind::Button, {779, 509, 90, 28}},
                        // The instance
                        {SETUP_BACK, ControlKind::Button, {225, 85, 60, 28}},
                        {SETUP_TITLE, ControlKind::Label, {295, 86, 425, 26}},
                        {LOADERS_REFRESH, ControlKind::Button, {730, 85, 140, 28}},
                        // In the columns of the loaders' rows.
                        {NAME_LABEL, ControlKind::Label, {225, 129, 115, 26}},
                        {NAME, ControlKind::Edit, {345, 129, 300, 26}},
                        {PLACE_LABEL, ControlKind::Label, {225, 163, 115, 26}},
                        {PLACE, ControlKind::Combo, {345, 162, 300, 28}},
                        {SETUP_STATUS, ControlKind::Label, {225, 510, 540, 26}},
                        {INSTALL, ControlKind::Button, {779, 509, 90, 28}},
                        {FINISH, ControlKind::Button, {779, 509, 90, 28}},
                        // The search
                        {SOURCE, ControlKind::Combo, {225, 85, 110, 28}},
                        {SEARCH, ControlKind::Edit, {341, 86, 300, 26}},
                        {INSTANCE, ControlKind::Combo, {647, 85, 222, 28}},
                        {VERSION, ControlKind::Combo, {225, 119, 120, 28}},
                        {LOADER, ControlKind::Combo, {351, 119, 120, 28}},
                        {CATEGORY, ControlKind::Combo, {477, 119, 150, 28}},
                        {SORT, ControlKind::Combo, {633, 119, 110, 28}},
                        {COUNT, ControlKind::Label, {749, 120, 120, 26}},
                        {PREVIOUS, ControlKind::Button, {401, 509, 84, 28}},
                        {PAGE, ControlKind::Label, {491, 510, 112, 26}},
                        {NEXT, ControlKind::Button, {609, 509, 84, 28}},
                        {.id = RETRY,
                         .kind = ControlKind::Button,
                         .bounds = {507, 340, 80, 30},
                         .visible = false},
                        // A project
                        {BACK, ControlKind::Button, {225, 85, 60, 28}},
                        {WEBSITE, ControlKind::Hyperlink, {731, 88, 138, 22}},
                        {PROJECT_INSTANCE, ControlKind::Combo, {225, 142, 222, 28}},
                        {PROJECT_VERSION, ControlKind::Combo, {453, 142, 120, 28}},
                        {PROJECT_LOADER, ControlKind::Combo, {579, 142, 120, 28}},
                        {VERSIONS, ControlKind::List, {225, 176, 645, 323}},
                        {.id = VERSIONS_RETRY,
                         .kind = ControlKind::Button,
                         .bounds = {507, 350, 80, 30},
                         .visible = false},
                        {STATUS, ControlKind::Label, {225, 510, 540, 26}},
                        {ACTION, ControlKind::Button, {779, 509, 90, 28}},
                };
                std::vector<Section> navSections = {{I18n::trw("system.features.new_instance"), NEW_PANEL}};
                for (const KindInfo& info : KINDS) {
                    navSections.push_back({I18n::trw(info.label), info.panel});
                }
                Frame frame;
                frame.done = I18n::trw("common.close_action");
                if (!createFrame(parent, I18n::trw("system.features.downloads"), L"", navSections, frame)) {
                    return false;
                }
                AddControl(BROWSE, std::make_shared<exui::Panel>(210, 75, 675, 470));
                AddControl(SEARCH_VIEW, std::make_shared<exui::Panel>(210, 75, 675, 470));
                AddControl(PROJECT_VIEW, std::make_shared<exui::Panel>(210, 75, 675, 470));
                auto list = std::make_shared<ProjectList>(225, 153, 645, 350);
                results = list.get();
                results->OnOpen = [this](int index) { openProject(index); };
                AddControl(RESULTS, list);
                auto top = std::make_shared<ProjectHeader>(295, 80, 430, 56);
                header = top.get();
                AddControl(HEADER, top);
                for (uint32_t id : {PICK_VIEW, SETUP_VIEW, PROGRESS_VIEW}) {
                    AddControl(id, std::make_shared<exui::Panel>(210, 75, 675, 470));
                }
                AddControls(CONTROLS);
                std::vector<exui::ControlSpec> info;
                for (int i = 0; i < 4; i++) {
                    info.push_back({.id = INFO + 2 * i,
                                    .kind = ControlKind::Label,
                                    .bounds = {225, 203 + i * LoaderRows::ROW_H, 115, 26}});
                    info.push_back({.id = INFO + 2 * i + 1,
                                    .kind = ControlKind::Label,
                                    .bounds = {345, 203 + i * LoaderRows::ROW_H, 524, 26}});
                }
                AddControls(info);
                AddControls(LoaderRows::controls(LOADER_ROWS, 225, 237, 645));
                AddControls(InstallProgress::controls(PROGRESS, 225, 85, 645, 414));
                MoveInto(PICK_VIEW,
                         {GAME_SEARCH, RELEASES, SNAPSHOTS, APRIL_FOOLS, OLD_VERSIONS, GAME_REFRESH, IMPORT, GAMES,
                          GAMES_RETRY, PICK_STATUS, NEXT_STEP});
                MoveInto(SETUP_VIEW,
                         {SETUP_BACK, SETUP_TITLE, LOADERS_REFRESH, NAME_LABEL, NAME, PLACE_LABEL, PLACE, SETUP_STATUS,
                          INSTALL});
                for (uint32_t id = INFO; id < SETUP_STATUS; id++) {
                    MoveInto(SETUP_VIEW, {id});
                }
                for (uint32_t id = LOADER_ROWS; id < PROGRESS; id++) {
                    MoveInto(SETUP_VIEW, {id});
                }
                for (uint32_t id = PROGRESS; id <= FINISH; id++) {
                    MoveInto(PROGRESS_VIEW, {id});
                }
                MoveInto(NEW_PANEL, {PICK_VIEW, SETUP_VIEW, PROGRESS_VIEW});
                loaders.create();
                progress.create();
                auto& games = Control<exui::ListView>(GAMES);
                games.InsertColumn(L"", 300);
                games.InsertColumn(L"", 120);
                games.InsertColumn(L"", 200);
                SetChecked(RELEASES, showReleases);
                SetChecked(SNAPSHOTS, showSnapshots);
                SetChecked(APRIL_FOOLS, showAprilFools);
                SetChecked(OLD_VERSIONS, showOld);
                Control<exui::EditBox>(GAME_SEARCH).OnTextChanged = [this](const std::wstring&) { refresh(); };
                MoveInto(SEARCH_VIEW,
                         {SOURCE, SEARCH, INSTANCE, VERSION, LOADER, CATEGORY, SORT, COUNT, RESULTS, RETRY, PREVIOUS,
                          PAGE, NEXT});
                MoveInto(PROJECT_VIEW,
                         {BACK, HEADER, WEBSITE, PROJECT_INSTANCE, PROJECT_VERSION, PROJECT_LOADER, VERSIONS,
                          VERSIONS_RETRY, STATUS, ACTION});
                MoveInto(BROWSE, {SEARCH_VIEW, PROJECT_VIEW});
                Control<exui::Label>(COUNT).SetAlignment(Gdiplus::StringAlignmentFar, Gdiplus::StringAlignmentCenter);
                Control<exui::Label>(PAGE).SetAlignment(Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter);
                Control<exui::Hyperlink>(WEBSITE).SetAlignment(Gdiplus::StringAlignmentFar,
                                                               Gdiplus::StringAlignmentCenter);
                Control<exui::EditBox>(SEARCH).OnTextChanged = [this](const std::wstring&) {
                    SetTimer(GetHwnd(), SEARCH_TIMER, TYPING_PAUSE_MS, nullptr);
                };
                auto& versions = Control<exui::ListView>(VERSIONS);
                versions.InsertColumn(L"", 195);
                versions.InsertColumn(L"", 64);
                versions.InsertColumn(L"", 96);
                versions.InsertColumn(L"", 92);
                versions.InsertColumn(L"", 88);
                versions.InsertColumn(L"", 96);
                UpdateOptions(SOURCE, {L"Modrinth", L"CurseForge"}, 0);
                applyLanguage();

                target = b_launcher_base::json_text(Config::data(), "downloadInstance", Instances::selected());
                showView(false);
                showSection(lastSection);
                startRefreshing();
                return true;
            }

            // 新建实例 set up for a modpack in a file.
            void showPack(const std::filesystem::path& file, const blb::modpack::pack_manifest& manifest) {
                openPack(ModpackSetup::fromFile(file, manifest), -1);
                showSection(0);
            }

            void showNewSection() {
                showSection(0);
            }

            void showDirectProject(const std::string& instanceKey, Addons::Source targetSource, Addons::Kind kind,
                                   const Addons::Hit& hit) {
                int sectionIndex = 1;
                for (int i = 0; i < (int) std::size(KINDS); ++i) {
                    if (KINDS[i].kind == kind) {
                        sectionIndex = i + 1;
                        break;
                    }
                }
                showSection(sectionIndex);
                source = targetSource;
                UpdateOptions(SOURCE, {L"Modrinth", L"CurseForge"}, source == Addons::Source::CurseForge ? 1 : 0);
                if (!instanceKey.empty()) {
                    chooseTarget(instanceKey);
                }
                project = hit;
                versionFilter = query.gameVersion;
                loaderFilter = query.loaders.size() == 1 ? query.loaders.front() : std::string();
                header->show(project);
                auto& website = Control<exui::Hyperlink>(WEBSITE);
                website.SetTargetUrl(Platform::widen(project.pageUrl));
                website.OnOpenTarget = [](std::wstring_view url) {
                    Platform::openUrl(Platform::narrow(std::wstring(url)));
                };
                SetText(WEBSITE, I18n::trwf("ui.downloads.view_on_site", Addons::sourceName(source)));
                website.SetVisible(!project.pageUrl.empty());
                shownVersions.clear();
                versionKeys.clear();
                Control<exui::ListView>(VERSIONS).ClearRows();
                showView(true);
                refresh();
            }

        protected:
            void refresh() override {
                // Followed in every section, so that an install that ends meanwhile is shown as it ended.
                progress.refresh();
                if (lastSection == 0) {
                    showNew();
                    return;
                }
                followTarget();
                if (viewingProject) {
                    showProject();
                } else {
                    fillFilters();
                    showResults();
                }
            }

            LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp) override {
                if (msg == WM_TIMER && wp == SEARCH_TIMER) {
                    search();
                    return 0;
                }
                if (msg == WM_KEYDOWN && wp == VK_RETURN && GetFocusedWidget() == FindControl(SEARCH)) {
                    search();
                    return 0;
                }
                return SectionedForm::HandleMessage(msg, wp, lp);
            }

            void OnSelection(uint32_t id, int index) override {
                if (id < FIRST_CONTROL) {
                    SectionedForm::OnSelection(id, index);
                    return;
                }
                if (index < 0) {
                    return;
                }
                if (loaders.select(id, index)) {
                    refresh();
                    return;
                }
                switch (id) {
                    case PLACE:
                        if (index < (int) placeKeys.size()) {
                            placeKey = placeKeys[index];
                        }
                        break;
                    case SOURCE: switchSource(index == 0 ? Source::Modrinth : Source::CurseForge); break;
                    case INSTANCE:
                    case PROJECT_INSTANCE:
                        chooseTarget(index > 0 && index <= (int) instanceKeys.size() ? instanceKeys[index - 1]
                                                                                     : std::string());
                        versionFilter = query.gameVersion;
                        loaderFilter = query.loaders.size() == 1 ? query.loaders.front() : std::string();
                        break;
                    case VERSION:
                        query.gameVersion = index < (int) versionChoices.size() ? versionChoices[index] : "";
                        query.page = 0;
                        break;
                    case PROJECT_VERSION:
                        versionFilter = index < (int) versionChoices.size() ? versionChoices[index] : "";
                        break;
                    case LOADER:
                        query.loaders.clear();
                        if (index > 0 && index <= (int) loaderTags().size()) {
                            query.loaders.push_back(loaderTags()[index - 1]);
                        }
                        query.page = 0;
                        break;
                    case PROJECT_LOADER:
                        loaderFilter = index > 0 && index <= (int) loaderTags().size() ? loaderTags()[index - 1] : "";
                        break;
                    case CATEGORY:
                        query.categories.clear();
                        if (index > 0 && index <= (int) categoryKeys.size()) {
                            query.categories.push_back(categoryKeys[index - 1]);
                        }
                        query.page = 0;
                        break;
                    case SORT:
                        if (index < (int) sorts().size()) {
                            query.sort = sorts()[index].sort;
                            query.page = 0;
                        }
                        break;
                }
                refresh();
            }

            void OnAction(uint32_t id) override {
                if (id < FIRST_CONTROL) {
                    SectionedForm::OnAction(id);
                    return;
                }
                switch (id) {
                    case PREVIOUS: query.page = std::max(0, query.page - 1); break;
                    case NEXT: query.page++; break;
                    case RETRY: Addons::refresh(source, query); break;
                    case BACK: showView(false); break;
                    case VERSIONS_RETRY: Addons::refreshVersions(source, project.id); break;
                    case ACTION: act(); break;
                    case RELEASES: showReleases = Checked(RELEASES); break;
                    case SNAPSHOTS: showSnapshots = Checked(SNAPSHOTS); break;
                    case APRIL_FOOLS: showAprilFools = Checked(APRIL_FOOLS); break;
                    case OLD_VERSIONS: showOld = Checked(OLD_VERSIONS); break;
                    case GAME_REFRESH:
                    case GAMES_RETRY: Catalog::refreshMinecraft(); break;
                    case IMPORT: importPack(); break;
                    case NEXT_STEP: chooseGame(); break;
                    case SETUP_BACK: leaveSetup(); break;
                    case LOADERS_REFRESH: loaders.reload(); break;
                    case INSTALL: install(); break;
                    case FINISH: finish(); break;
                }
                refresh();
            }

            void sectionShown(int index) override {
                lastSection = index;
                FindControl(BROWSE)->SetVisible(index > 0);
                if (index > 0) {
                    switchKind(KINDS[index - 1].kind);
                } else {
                    refresh();
                }
            }

            void OnLanguageChanged() override {
                applyLanguage();
                refresh();
                InvalidateBackground();
            }

        private:
            ProjectList* results = nullptr;
            ProjectHeader* header = nullptr;
            Source source = Source::Modrinth;
            Addons::Query query;
            // The instance things are downloaded for, and whether the search follows it yet.
            std::string target;
            bool followed = false;
            Addons::Results shown;
            // The project shown instead of the search, and the filters of its versions.
            bool viewingProject = false;
            Addons::Hit project;
            std::string versionFilter, loaderFilter;
            Rows shownVersions;
            std::vector<std::string> versionKeys;
            // What the combo boxes offer, behind their labels.
            std::vector<std::string> instanceKeys, versionChoices, categoryKeys;
            // 新建实例: the game version chosen or the modpack to install, and the section a modpack came from.
            bool settingUp = false;
            std::string minecraft;
            std::optional<ModpackSetup> modpack;
            int packSection = -1;
            LoaderRows loaders{*this, LOADER_ROWS};
            InstallProgress progress{*this, PROGRESS};
            Rows shownGames;
            std::vector<std::string> gameKeys, placeKeys;
            std::string placeKey;
            // The generated name last put in the name box, which follows the loaders until it is edited.
            std::wstring nameShown;

            bool hasLoaders() const {
                return ProjectBrowser::hasLoaders(source, query.kind);
            }

            void applyLanguage() {
                std::vector<std::pair<std::wstring, std::wstring>> sectionLabels = {
                        {I18n::trw("system.features.new_instance"), L""},
                };
                for (const KindInfo& info : KINDS) {
                    sectionLabels.emplace_back(I18n::trw(info.label), L"");
                }
                retranslateFrame(I18n::trw("system.features.downloads"), L"", sectionLabels,
                                 I18n::trw("common.close_action"));

                UpdateText(RELEASES, I18n::trw("ui.instances.new.kind_release"));
                UpdateText(SNAPSHOTS, I18n::trw("ui.instances.new.kind_snapshot"));
                UpdateText(APRIL_FOOLS, I18n::trw("ui.instances.new.kind_april_fools"));
                UpdateText(OLD_VERSIONS, I18n::trw("instances.covers.stage_old"));
                UpdateText(GAME_REFRESH, I18n::trw("common.refresh"));
                UpdateText(IMPORT, I18n::trw("ui.home.quick.import_modpack"));
                UpdateText(GAMES_RETRY, I18n::trw("common.retry"));
                UpdateText(NEXT_STEP, I18n::trw("ui.onboarding.next"));

                UpdateText(SETUP_BACK, I18n::trw("common.back"));
                UpdateText(LOADERS_REFRESH, I18n::trw("ui.exui.downloads.refresh_loaders"));
                UpdateText(NAME_LABEL, I18n::trw("common.name"));
                UpdateText(PLACE_LABEL, I18n::trw("ui.instances.new.install_location"));
                UpdateText(INSTALL, I18n::trw("common.install"));

                UpdateText(PREVIOUS, I18n::trw("ui.exui.downloads.previous_page"));
                UpdateText(NEXT, I18n::trw("ui.exui.downloads.next_page"));
                UpdateText(RETRY, I18n::trw("common.retry"));

                UpdateText(BACK, I18n::trw("common.back"));
                UpdateText(VERSIONS_RETRY, I18n::trw("common.retry"));
                UpdateText(WEBSITE, I18n::trwf("ui.downloads.view_on_site", Addons::sourceName(source)));

                auto& games = Control<exui::ListView>(GAMES);
                games.SetColumnTitle(0, I18n::trw("common.version"));
                games.SetColumnTitle(1, I18n::trw("common.type"));
                games.SetColumnTitle(2, I18n::trw("ui.exui.downloads.col_release_date"));

                auto& versions = Control<exui::ListView>(VERSIONS);
                versions.SetColumnTitle(0, I18n::trw("common.version"));
                versions.SetColumnTitle(1, I18n::trw("common.type"));
                versions.SetColumnTitle(2, I18n::trw("ui.instances.new.game_version"));
                versions.SetColumnTitle(3, I18n::trw("ui.instances.new.loaders"));
                versions.SetColumnTitle(4, I18n::trw("ui.exui.downloads.col_release_date"));
                versions.SetColumnTitle(5, I18n::trw("common.status"));

                FindControl(GAME_SEARCH)->SetTooltipText(I18n::trw("ui.exui.downloads.tooltip.game_search"));
                FindControl(NAME)->SetTooltipText(I18n::trw("ui.exui.downloads.tooltip.instance_name"));
                FindControl(PLACE)->SetTooltipText(I18n::trw("ui.exui.downloads.tooltip.install_location"));
                FindControl(SEARCH)->SetTooltipText(I18n::trw("ui.downloads.filter.search_hint"));
                const std::wstring targetTip = I18n::trw("ui.exui.downloads.tooltip.target_instance");
                for (uint32_t id : {INSTANCE, PROJECT_INSTANCE}) {
                    FindControl(id)->SetTooltipText(targetTip);
                }

                progress.applyLanguage();
                shown = Addons::Results();
                shownVersions.clear();
                shownGames.clear();
                if (viewingProject) {
                    header->show(project);
                }
            }

            const std::vector<std::string>& loaderTags() const {
                return ProjectBrowser::loaderTags(source, query.kind);
            }

            const std::vector<ProjectBrowser::SortOption>& sorts() const {
                return ProjectBrowser::sorts(source);
            }

            // The search and a project take turns in the same place.
            void showView(bool projectView) {
                viewingProject = projectView;
                FindControl(SEARCH_VIEW)->SetVisible(!projectView);
                FindControl(PROJECT_VIEW)->SetVisible(projectView);
            }

            // Like the default interface: the search takes the game version of the instance, and for mods its loader.
            void followInstance() {
                ProjectBrowser::followInstance(query, target);
            }

            void followTarget() {
                if (!followed && Instances::find(target) != nullptr) {
                    followed = true;
                    followInstance();
                }
                if (!target.empty() && Instances::find(target) == nullptr && !Instances::loading()) {
                    chooseTarget(std::string());
                }
            }

            void chooseTarget(const std::string& key) {
                target = key;
                Config::data()["downloadInstance"] = target;
                Config::save();
                followInstance();
            }

            void switchKind(Kind kind) {
                showView(false);
                if (query.kind == kind) {
                    return;
                }
                query.kind = kind;
                query.categories.clear();
                query.loaders.clear();
                query.gameVersion.clear();
                query.client = false;
                query.server = false;
                shown = Addons::Results();
                results->setRows({});
                followInstance();
                refresh();
            }

            void switchSource(Source next) {
                if (next == source) {
                    return;
                }
                Kind kind = query.kind;
                source = next;
                query = Addons::Query();
                query.kind = kind;
                query.sort = next == Source::CurseForge ? Addons::Sort::Popularity : Addons::Sort::Relevance;
                SetText(SEARCH, L"");
                KillTimer(GetHwnd(), SEARCH_TIMER);
                shown = Addons::Results();
                results->setRows({});
                followInstance();
            }

            void search() {
                KillTimer(GetHwnd(), SEARCH_TIMER);
                std::string text = trimmed(Text(SEARCH));
                if (text != query.text) {
                    query.text = text;
                    query.page = 0;
                    refresh();
                }
            }

            // The instances after "No Instance", the same two places alike.
            void fillInstances(uint32_t id) {
                std::vector<std::wstring> options = {I18n::trw("ui.downloads.instance.none")};
                instanceKeys.clear();
                int selected = 0;
                const std::vector<Instances::Entry>& list = Instances::list();
                std::unordered_map<std::string_view, size_t> nameCounts;
                nameCounts.reserve(list.size());
                for (const auto& entry : list) {
                    ++nameCounts[entry.info.id];
                }
                for (const Instances::Entry& entry : list) {
                    bool shared = nameCounts[entry.info.id] > 1;
                    std::wstring label = Platform::widen(entry.info.id);
                    if (shared) {
                        const Instances::Source* where = Instances::source(entry.source);
                        label = I18n::trwf("common.paren_note", entry.info.id,
                                           where != nullptr ? where->label : entry.source);
                    }
                    options.push_back(label);
                    instanceKeys.push_back(entry.key);
                    selected = entry.key == target ? (int) instanceKeys.size() : selected;
                }
                UpdateOptions(id, options, selected);
            }

            // The released game versions after "All Versions", with chosen among them even when it is not one.
            void fillVersions(uint32_t id, const std::string& chosen) {
                versionChoices = {""};
                std::vector<std::wstring> options = {I18n::trw("ui.downloads.filter.all_versions")};
                for (const auto& version : Catalog::minecraft().list) {
                    if (version.type == "release") {
                        versionChoices.push_back(version.id);
                    }
                }
                if (!chosen.empty() &&
                    std::find(versionChoices.begin(), versionChoices.end(), chosen) == versionChoices.end()) {
                    versionChoices.insert(versionChoices.begin() + 1, chosen);
                }
                for (size_t i = 1; i < versionChoices.size(); i++) {
                    options.push_back(Platform::widen(versionChoices[i]));
                }
                UpdateOptions(id, options,
                           (int) (std::find(versionChoices.begin(), versionChoices.end(), chosen) -
                                  versionChoices.begin()));
            }

            void fillLoaders(uint32_t id, const std::string& chosen) {
                std::vector<std::wstring> options = {I18n::trw("ui.downloads.filter.all_loaders")};
                int selected = 0;
                const auto& tags = loaderTags();
                for (size_t i = 0; i < tags.size(); i++) {
                    options.push_back(Platform::widen(Modrinth::label(tags[i])));
                    selected = chosen == tags[i] ? (int) i + 1 : selected;
                }
                UpdateOptions(id, options, selected);
            }

            // The filters of the kind and the source, laid out in a row without the ones that do not apply.
            void fillFilters() {
                bool instance = ProjectBrowser::usesInstance(query.kind);
                FindControl(INSTANCE)->SetVisible(instance);
                FindControl(SEARCH)->SetBounds(131, 11, instance ? 300 : 528, 26);
                if (instance) {
                    fillInstances(INSTANCE);
                }
                fillVersions(VERSION, query.gameVersion);
                int x = 15;
                FindControl(VERSION)->SetBounds(x, 44, 120, 28);
                x += 126;
                bool showLoaders = hasLoaders();
                FindControl(LOADER)->SetVisible(showLoaders);
                if (showLoaders) {
                    fillLoaders(LOADER, query.loaders.size() == 1 ? query.loaders.front() : std::string());
                    FindControl(LOADER)->SetBounds(x, 44, 120, 28);
                    x += 126;
                }

                std::vector<std::wstring> options = {I18n::trw("ui.exui.keys.all_categories")};
                categoryKeys.clear();
                int selected = 0;
                for (const Addons::Category& category : Addons::categories(source, query.kind)) {
                    // Modrinth knows its categories by name, CurseForge by id.
                    std::string key = source == Source::CurseForge ? category.id : category.name;
                    categoryKeys.push_back(key);
                    options.push_back(Platform::widen(source == Source::Modrinth ? Modrinth::label(category.name)
                                                                                 : category.name));
                    if (query.categories.size() == 1 && query.categories.front() == key) {
                        selected = (int) categoryKeys.size();
                    }
                }
                UpdateOptions(CATEGORY, options, selected);
                FindControl(CATEGORY)->SetBounds(x, 44, 150, 28);
                x += 156;

                options.clear();
                selected = 0;
                for (size_t i = 0; i < sorts().size(); i++) {
                    options.push_back(Platform::widen(sorts()[i].label));
                    selected = sorts()[i].sort == query.sort ? (int) i : selected;
                }
                UpdateOptions(SORT, options, selected);
                FindControl(SORT)->SetBounds(x, 44, 110, 28);
            }

            void showResults() {
                const Addons::Results& found = Addons::search(source, query);
                bool loading = found.status == Addons::Status::Loading;
                bool failed = found.status == Addons::Status::Failed;
                if (found.status == Addons::Status::Ready &&
                    (found.total != shown.total || found.hits != shown.hits)) {
                    shown = found;
                    std::vector<ProjectList::Row> rows;
                    for (const Addons::Hit& hit : shown.hits) {
                        std::string byline = hit.author.empty() ? std::string() : "by " + hit.author;
                        for (const std::string& category : hit.categories) {
                            byline += "  - " + (source == Source::Modrinth ? Modrinth::label(category) : category);
                        }
                        rows.push_back({Platform::widen(hit.title), Platform::widen(byline),
                                        Platform::widen(hit.description),
                                        I18n::trwf(hit.downloads == 1 ? I18n::key("ui.downloads.author.downloads_one")
                                                                      : I18n::key("ui.downloads.author.downloads_other"),
                                                   Addons::count(hit.downloads)),
                                        hit.iconUrl});
                    }
                    results->setRows(std::move(rows));
                }
                if (failed && !shown.hits.empty()) {
                    shown = Addons::Results();
                    results->setRows({});
                }
                const char* sourceName = Addons::sourceName(source);
                results->setMessage(failed    ? I18n::trwf("ui.downloads.search_failed", found.error)
                                    : loading ? I18n::trwf("ui.exui.downloads.searching_source", sourceName)
                                              : I18n::trw("ui.downloads.catalog.no_results"));
                results->setStale(loading || failed);
                results->updateIcons();
                FindControl(RETRY)->SetVisible(failed);

                bool counted = !shown.hits.empty() || found.status == Addons::Status::Ready;
                UpdateText(COUNT,
                           counted ? I18n::trwf(shown.total == 1 ? I18n::key("ui.downloads.catalog.total_one")
                                                                 : I18n::key("ui.downloads.catalog.total_other"),
                                                shown.total)
                                   : L"");
                int pages = std::max(1, (shown.total + Addons::PAGE_SIZE - 1) / Addons::PAGE_SIZE);
                UpdateText(PAGE, I18n::trwf("ui.exui.downloads.page_indicator", std::min(query.page, pages - 1) + 1,
                                            pages));
                FindControl(PREVIOUS)->SetEnabled(!loading && query.page > 0);
                FindControl(NEXT)->SetEnabled(!loading && query.page + 1 < pages);
            }

            void openProject(int index) {
                if (index < 0 || index >= (int) shown.hits.size()) {
                    return;
                }
                project = shown.hits[index];
                versionFilter = query.gameVersion;
                loaderFilter = query.loaders.size() == 1 ? query.loaders.front() : std::string();
                header->show(project);
                auto& website = Control<exui::Hyperlink>(WEBSITE);
                website.SetTargetUrl(Platform::widen(project.pageUrl));
                website.OnOpenTarget = [](std::wstring_view url) {
                    Platform::openUrl(Platform::narrow(std::wstring(url)));
                };
                SetText(WEBSITE, I18n::trwf("ui.downloads.view_on_site", Addons::sourceName(source)));
                website.SetVisible(!project.pageUrl.empty());
                shownVersions.clear();
                versionKeys.clear();
                Control<exui::ListView>(VERSIONS).ClearRows();
                showView(true);
                refresh();
            }

            const Addons::Version* selectedVersion() const {
                std::string id = selectedKey(Control<exui::ListView>(VERSIONS), versionKeys);
                for (const Addons::Version& version : Addons::versions(source, project.id).list) {
                    if (!id.empty() && version.id == id) {
                        return &version;
                    }
                }
                return nullptr;
            }

            void showProject() {
                header->updateIcon();
                bool instance = ProjectBrowser::usesInstance(query.kind);
                FindControl(PROJECT_INSTANCE)->SetVisible(instance);
                int x = 15;
                if (instance) {
                    fillInstances(PROJECT_INSTANCE);
                    x += 228;
                }
                fillVersions(PROJECT_VERSION, versionFilter);
                FindControl(PROJECT_VERSION)->SetBounds(x, 67, 120, 28);
                x += 126;
                FindControl(PROJECT_LOADER)->SetVisible(hasLoaders());
                if (hasLoaders()) {
                    fillLoaders(PROJECT_LOADER, loaderFilter);
                    FindControl(PROJECT_LOADER)->SetBounds(x, 67, 120, 28);
                }

                const Addons::Versions& versions = Addons::versions(source, project.id);
                std::string prefix = ProjectBrowser::sharedPrefix(versions.list);
                Rows rows;
                std::vector<std::string> keys;
                const std::string listSeparator(I18n::tr("common.list_separator"));
                for (const Addons::Version* version : ProjectBrowser::matching(versions.list, versionFilter, loaderFilter)) {
                    std::string games = versionFilter;
                    if (games.empty() && !version->gameVersions.empty()) {
                        games = version->gameVersions.size() > 1
                                ? I18n::trf("ui.downloads.game_range_more", version->gameVersions.back())
                                : version->gameVersions.back();
                    }
                    std::string loaderNames;
                    for (const std::string& tag : version->loaders) {
                        loaderNames += (loaderNames.empty() ? std::string() : listSeparator) + Modrinth::label(tag);
                    }
                    std::wstring state;
                    switch (ProjectInstaller::state(version->id)) {
                        case ProjectInstaller::State::Running:
                            state = I18n::trwf("ui.exui.settings.java.installing_percent",
                                               (int) (ProjectInstaller::progress(version->id) * 100));
                            break;
                        case ProjectInstaller::State::Done:
                            state = I18n::trw("ui.downloads.transfers.completed");
                            break;
                        case ProjectInstaller::State::Failed:
                            state = I18n::trw("instances.installer.detail_failed");
                            break;
                        default: break;
                    }
                    rows.push_back({Platform::widen(ProjectBrowser::shortName(*version, prefix, project.title)),
                                    versionTypeLabel(version->type), Platform::widen(games), Platform::widen(loaderNames),
                                    Platform::widen(version->published.substr(0, 10)), state});
                    keys.push_back(version->id);
                }
                bool failed = versions.status == Addons::Status::Failed;
                if (rows.empty()) {
                    std::wstring none = versions.status == Addons::Status::Loading
                            ? I18n::trw("ui.instances.new.versions_loading")
                            : failed ? I18n::trwf("ui.downloads.versions.load_failed", versions.error)
                                     : I18n::trw("ui.downloads.versions.empty");
                    rows.push_back({none, L"", L"", L"", L"", L""});
                    keys.emplace_back();
                }
                fill(Control<exui::ListView>(VERSIONS), shownVersions, versionKeys, std::move(rows), std::move(keys));
                FindControl(VERSIONS_RETRY)->SetVisible(failed);

                const Addons::Version* version = selectedVersion();
                bool intoInstance = !ProjectInstaller::folder(query.kind).empty();
                bool saveAs = intoInstance && Instances::find(target) == nullptr;
                ProjectInstaller::State state =
                        version != nullptr ? ProjectInstaller::state(version->id) : ProjectInstaller::State::Idle;
                bool installed = version != nullptr && !saveAs &&
                        ((intoInstance && ProjectInstaller::installed(*version, query.kind, target)) ||
                         (query.kind == Kind::Modpack && state == ProjectInstaller::State::Done));
                std::wstring status;
                if (version == nullptr) {
                    status = versionKeys.size() > 1 || !versionKeys.front().empty()
                            ? I18n::trw("ui.exui.downloads.select_version")
                            : L"";
                } else if (state == ProjectInstaller::State::Running) {
                    const int percent = (int) (ProjectInstaller::progress(version->id) * 100);
                    status = I18n::trwf(saveAs ? I18n::key("instances.server_builds.progress_downloading_percent")
                                               : I18n::key("ui.exui.downloads.status_installing_percent"),
                                        percent);
                } else if (installed) {
                    status = I18n::trw("ui.downloads.status.installed");
                }
                UpdateText(STATUS, status);
                UpdateText(ACTION,
                           I18n::trw(saveAs ? I18n::key("system.platform.dialog.save_as")
                                     : query.kind == Kind::Datapack ? I18n::key("common.download")
                                                                    : I18n::key("common.install")));
                FindControl(ACTION)->SetEnabled(version != nullptr && !installed &&
                                                state != ProjectInstaller::State::Running);
            }

            // New Instance shows the install while one goes on or until what it ended with is seen, otherwise the game
            // versions or, once one is chosen, the instance to make of it.
            void showNew() {
                bool installing = progress.active();
                FindControl(PICK_VIEW)->SetVisible(!installing && !settingUp);
                FindControl(SETUP_VIEW)->SetVisible(!installing && settingUp);
                FindControl(PROGRESS_VIEW)->SetVisible(installing);
                if (installing) {
                    UpdateText(FINISH,
                               I18n::trw(!progress.hasEnded()   ? I18n::key("common.cancel")
                                         : progress.succeeded() ? I18n::key("instances.installer.detail_done")
                                                                : I18n::key("common.back")));
                } else if (settingUp) {
                    showSetup();
                } else {
                    showGames();
                }
            }

            void showGames() {
                const Catalog::Versions& all = Catalog::minecraft();
                std::string text = trimmed(Text(GAME_SEARCH));
                Rows rows;
                std::vector<std::string> keys;
                for (const auto& version : all.list) {
                    if (listedType(version) && !version.id.empty() && blb::icontains(version.id, text)) {
                        rows.push_back({Platform::widen(version.id), gameTypeLabel(version),
                                        Platform::widen(version.release_time.substr(0, 10))});
                        keys.push_back(version.id);
                    }
                }
                size_t count = rows.size();
                bool failed = all.list.empty() && all.status == Catalog::Status::Failed;
                if (rows.empty()) {
                    std::wstring none = failed ? I18n::trwf("ui.instances.new.versions_failed", all.error)
                            : all.list.empty() ? I18n::trw("ui.instances.new.versions_loading")
                            : !text.empty()    ? I18n::trwf("ui.instances.new.no_search_results", text)
                                               : I18n::trw("ui.instances.new.no_matching_versions");
                    rows.push_back({none, L"", L""});
                    keys.emplace_back();
                }
                fill(Control<exui::ListView>(GAMES), shownGames, gameKeys, std::move(rows), std::move(keys));
                FindControl(GAMES_RETRY)->SetVisible(failed);
                UpdateText(PICK_STATUS,
                           count > 0 ? I18n::trwf(count == 1 ? I18n::key("instances.mod_manager.view_version_count_one")
                                                             : I18n::key("instances.mod_manager.view_version_count"),
                                                  count)
                                     : L"");
                FindControl(NEXT_STEP)->SetEnabled(!selectedKey(Control<exui::ListView>(GAMES), gameKeys).empty());
            }

            void chooseGame() {
                std::string chosen = selectedKey(Control<exui::ListView>(GAMES), gameKeys);
                if (chosen.empty()) {
                    return;
                }
                modpack.reset();
                packSection = -1;
                minecraft = chosen;
                loaders.reset(minecraft);
                startSetup();
            }

            // A modpack from a file, read as the default interface reads one dropped on it.
            void importPack() {
                std::wstring title = I18n::trw("ui.home.quick.import_modpack");
                std::wstring filter = I18n::trw("ui.downloads.kind.modpack");
                std::vector<std::filesystem::path> picked =
                        Platform::pickFiles(Platform::exeDirectory(), title.c_str(), filter.c_str(), L"*.zip;*.mrpack");
                if (picked.empty()) {
                    return;
                }
                auto manifest = blb::modpack::read_modpack(picked.front());
                if (!manifest) {
                    message(GetHwnd(), I18n::trwf("ui.exui.downloads.import_failed", manifest.err().message),
                            I18n::trw("ui.home.quick.import_modpack"));
                    return;
                }
                openPack(ModpackSetup::fromFile(picked.front(), *manifest), -1);
            }

            void openPack(const ModpackSetup& setup, int from) {
                modpack = setup;
                packSection = from;
                minecraft = setup.minecraft;
                startSetup();
            }

            void startSetup() {
                settingUp = true;
                nameShown = Platform::widen(generatedName());
                SetText(NAME, nameShown);
                refresh();
            }

            // Back to the game versions, or to the project a modpack came from.
            void leaveSetup() {
                settingUp = false;
                modpack.reset();
                int from = packSection;
                packSection = -1;
                if (from > 0) {
                    // Showing the section shows its search; the project is still the one the modpack came from.
                    showSection(from);
                    showView(true);
                }
            }

            std::string generatedName() const {
                if (modpack) {
                    return InstanceSettings::modpackName(modpack->title);
                }
                return loaders.defaultName();
            }

            // The game directory chosen, else the launcher's own one, else the first.
            const Instances::Source* targetSource() const {
                if (const Instances::Source* only = Instances::soleSource()) {
                    return only;
                }
                return Instances::installSource(placeKey);
            }

            void showSetup() {
                bool pack = modpack.has_value();
                bool multimc = pack && modpack->pack.multimc;
                UpdateText(SETUP_TITLE,
                           multimc ? I18n::trw("ui.instances.new.import_mmc_title")
                                   : pack ? I18n::trw("ui.instances.new.install_modpack_title")
                                          : I18n::trwf("ui.instances.new.create_version_title", minecraft));
                FindControl(LOADERS_REFRESH)->SetVisible(!pack);

                std::vector<std::wstring> places;
                placeKeys.clear();
                const Instances::Source* dest = targetSource();
                int selected = -1;
                for (const Instances::Source& entry : Instances::sources()) {
                    places.push_back(Platform::widen(entry.label));
                    placeKeys.push_back(entry.key);
                    selected = dest != nullptr && entry.key == dest->key ? (int) placeKeys.size() - 1 : selected;
                }
                UpdateOptions(PLACE, places, selected);
                bool choosePlace = Instances::soleSource() == nullptr;
                FindControl(PLACE_LABEL)->SetVisible(choosePlace);
                FindControl(PLACE)->SetVisible(choosePlace);
                int nameY = FindControl(PLACE_LABEL)->GetY() - (choosePlace ? 34 : 0);
                for (uint32_t id : {(uint32_t) NAME_LABEL, (uint32_t) NAME}) {
                    exui::Widget* control = FindControl(id);
                    control->SetBounds(control->GetX(), nameY, control->GetWidth(), control->GetHeight());
                }

                std::vector<std::pair<std::wstring, std::wstring>> info;
                if (pack) {
                    std::string names;
                    const std::string listSeparator(I18n::tr("common.list_separator"));
                    for (const std::string& loader : modpack->loaders) {
                        names += (names.empty() ? std::string() : listSeparator) + loader;
                    }
                    info = {{I18n::trw(multimc ? I18n::key("ui.instances.new.mmc_instance")
                                               : I18n::key("instances.installer.part_modpack")),
                             Platform::widen(modpack->title)},
                            {I18n::trw("common.version"), Platform::widen(modpack->version)},
                            {I18n::trw("ui.instances.new.game_version"),
                             minecraft.empty() ? I18n::trw("instances.modpack_setup.unknown_version")
                                               : L"Minecraft " + Platform::widen(minecraft)},
                            {I18n::trw("ui.instances.new.loaders"),
                             names.empty() ? I18n::trw("common.none") : Platform::widen(names)}};
                    loaders.hide();
                } else {
                    info = {{L"Minecraft", Platform::widen(minecraft)}};
                    loaders.refresh(true);
                }
                for (int i = 0; i < 4; i++) {
                    bool visible = i < (int) info.size();
                    FindControl(INFO + 2 * i)->SetVisible(visible);
                    FindControl(INFO + 2 * i + 1)->SetVisible(visible);
                    if (visible) {
                        UpdateText(INFO + 2 * i, info[i].first);
                        UpdateText(INFO + 2 * i + 1, info[i].second);
                    }
                }

                std::wstring generated = Platform::widen(generatedName());
                if (Text(NAME) == nameShown && generated != nameShown) {
                    SetText(NAME, generated);
                }
                nameShown = generated;
                std::string problem = dest == nullptr ? std::string(I18n::tr("ui.instances.new.no_game_dir"))
                        : multimc                     ? Instances::checkId(dest->key, trimmed(Text(NAME)))
                                                      : Instances::checkInstallId(dest->key, trimmed(Text(NAME)));
                UpdateText(SETUP_STATUS, Platform::widen(problem));
                FindControl(INSTALL)->SetEnabled(problem.empty());
            }

            void install() {
                const Instances::Source* dest = targetSource();
                if (dest == nullptr || Installer::running()) {
                    return;
                }
                std::string key = dest->key;
                std::string name = trimmed(Text(NAME));
                if (modpack) {
                    Installer::startModpack(key, modpack->pack, name);
                } else {
                    // An unchanged name is left to the installer, as in the default interface.
                    Installer::start(key, minecraft, loaders.requests(),
                                     name == generatedName() ? std::string() : name);
                }
            }

            // Cancels the install, or leaves what it ended with: for the game versions once it went well, otherwise
            // for the instance as it was set up.
            void finish() {
                if (!progress.hasEnded()) {
                    progress.cancel();
                    return;
                }
                if (progress.succeeded()) {
                    settingUp = false;
                    modpack.reset();
                    packSection = -1;
                }
                progress.dismiss();
            }

            // Installs the chosen version as the default interface does: a data pack is saved where one picks.
            void act() {
                const Addons::Version* chosen = selectedVersion();
                if (chosen == nullptr) {
                    return;
                }
                // The list may be fetched again under a dialog, so the version is copied before one opens.
                const Addons::Version version = *chosen;
                if (!ProjectInstaller::folder(query.kind).empty() && Instances::find(target) == nullptr) {
                    ProjectInstaller::saveAs(version, project.title);
                    return;
                }
                switch (query.kind) {
                    case Kind::Modpack: {
                        auto setup = ModpackSetup::fromProject(version, project.title);
                        if (!setup) {
                            break;
                        }
                        if (Installer::running()) {
                            message(GetHwnd(), I18n::trw("ui.exui.downloads.busy_installing_modpack"),
                                    I18n::trw("system.features.downloads"));
                            break;
                        }
                        openPack(*setup, lastSection);
                        showSection(0);
                        break;
                    }
                    case Kind::Datapack: {
                        const Instances::Entry* entry = Instances::find(target);
                        std::filesystem::path start =
                                entry != nullptr ? entry->gameDirectory / "saves" : Platform::exeDirectory();
                        if (std::optional<std::filesystem::path> folder = Platform::pickFolder(start)) {
                            ProjectInstaller::saveTo(version, *folder, project.title);
                        }
                        break;
                    }
                    default: ProjectInstaller::install(version, query.kind, project.title, target); break;
                }
            }
        };
    }

    void showDownloads(HWND parent) {
        DownloadsWindow window;
        if (window.create(parent)) {
            runModal(window);
        }
    }

    void showNewInstance(HWND parent) {
        DownloadsWindow window;
        if (window.create(parent)) {
            window.showNewSection();
            runModal(window);
        }
    }

    void showModpack(HWND parent, const std::filesystem::path& file,
                     const b_launcher_base::modpack::pack_manifest& manifest) {
        DownloadsWindow window;
        if (window.create(parent)) {
            window.showPack(file, manifest);
            runModal(window);
        }
    }

    void showDownloadProject(HWND parent, const std::string& instanceKey, Addons::Source source, Addons::Kind kind,
                             const Addons::Hit& hit) {
        DownloadsWindow window;
        if (window.create(parent)) {
            window.showDirectProject(instanceKey, source, kind, hit);
            runModal(window);
        }
    }
}
