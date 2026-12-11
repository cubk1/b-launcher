#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/InstanceWorkbenchPanels.h"
#include "app/instances/Exports.h"
#include "app/instances/FileTree.h"
#include "app/instances/Instances.h"
#include "app/instances/Shortcuts.h"
#include "app/system/EmbeddedIcons.h"
#include "app/system/Pixels.h"
#include "app/system/Platform.h"
#include "ui/exui/Layout.h"
#include "ui/exui/widgets/Button.h"
#include "ui/exui/widgets/CheckRadio.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/GroupBox.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ProgressBar.h"
#include "ui/exui/widgets/TreeView.h"
#include "ui/exui/windows/Dialogs.h"

#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>
#include <core/installer/loader.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ForgottenMelody {

    namespace {
        namespace blb = b_launcher_base;
        constexpr Gdiplus::ARGB MUTED = 0x96000000;

        int btnW(const exui::Widget* w, int minW) {
            if (!w) return minW;
            return std::max(minW, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*w)) + 20);
        }

        std::wstring filePurpose(const FileTree::Node& node) {
            if (node.path.find('/') != std::string::npos) return {};
            const std::string name = blb::to_lower(node.name);
            if (node.directory) {
                if (name == "mods") return I18n::trw("ui.downloads.kind.mod");
                if (name == "config") return I18n::trw("ui.instances.mod_configs");
                if (name == "defaultconfigs") return I18n::trw("ui.instances.tree.purpose_default_configs");
                if (name == "resourcepacks") return I18n::trw("ui.downloads.kind.resourcepack");
                if (name == "shaderpacks") return I18n::trw("ui.instances.tree.purpose_shader_packs");
                if (name == "saves") return I18n::trw("ui.instances.tree.purpose_saves");
                if (name == "screenshots") return I18n::trw("ui.instances.screenshots.title");
                return {};
            }
            if (name == "options.txt") return I18n::trw("ui.instances.page.section_game_options");
            if (name == "servers.dat") return I18n::trw("ui.instances.tree.purpose_server_list");
            return {};
        }

        exui::TreeView::CheckState toTreeCheck(FileTree::Mark mark) {
            switch (mark) {
                case FileTree::Mark::ON: return exui::TreeView::CheckState::Checked;
                case FileTree::Mark::PARTIAL: return exui::TreeView::CheckState::Partial;
                default: return exui::TreeView::CheckState::Unchecked;
            }
        }

        struct EncodedIcon {
            const unsigned char* data = nullptr;
            unsigned int size = 0;
        };

        EncodedIcon loaderIconBytes(blb::install::loader_type type) {
            using blb::install::loader_type;
            switch (type) {
                case loader_type::forge: return {EmbeddedIcons::forge, EmbeddedIcons::forgeSize};
                case loader_type::neoforge: return {EmbeddedIcons::neoforge, EmbeddedIcons::neoforgeSize};
                case loader_type::cleanroom: return {EmbeddedIcons::cleanroom, EmbeddedIcons::cleanroomSize};
                case loader_type::fabric:
                case loader_type::fabric_api: return {EmbeddedIcons::fabric, EmbeddedIcons::fabricSize};
                case loader_type::legacy_fabric:
                case loader_type::legacy_fabric_api:
                    return {EmbeddedIcons::legacyFabric, EmbeddedIcons::legacyFabricSize};
                case loader_type::quilt:
                case loader_type::quilt_api: return {EmbeddedIcons::quilt, EmbeddedIcons::quiltSize};
                case loader_type::optifine: return {EmbeddedIcons::optifine, EmbeddedIcons::optifineSize};
                case loader_type::liteloader: return {EmbeddedIcons::liteloader, EmbeddedIcons::liteloaderSize};
            }
            return {};
        }

        EncodedIcon instanceIconBytes(const Instances::Entry& entry) {
            for (const auto& l : entry.info.loaders) {
                if (blb::install::is_primary_loader(l.type)) {
                    if (auto icon = loaderIconBytes(l.type); icon.data != nullptr) return icon;
                }
            }
            for (const auto& l : entry.info.loaders) {
                if (auto icon = loaderIconBytes(l.type); icon.data != nullptr) return icon;
            }
            return {EmbeddedIcons::vanilla, EmbeddedIcons::vanillaSize};
        }

        std::shared_ptr<Gdiplus::Bitmap> launcherIconBitmap() {
            static std::shared_ptr<Gdiplus::Bitmap> cached = []() -> std::shared_ptr<Gdiplus::Bitmap> {
                HICON icon = reinterpret_cast<HICON>(
                        LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR));
                if (!icon) return nullptr;
                std::unique_ptr<Gdiplus::Bitmap> raw(Gdiplus::Bitmap::FromHICON(icon));
                DestroyIcon(icon);
                if (!raw || raw->GetLastStatus() != Gdiplus::Ok) return nullptr;
                return std::shared_ptr<Gdiplus::Bitmap>(raw.release());
            }();
            return cached;
        }

        // Small framed icon preview box for shortcut creation.
        class IconPreviewBox : public exui::Widget {
        public:
            EXUI_WIDGET_TYPE(IconPreviewBox, exui::Widget)

            void SetBitmap(std::shared_ptr<Gdiplus::Bitmap> bmp) {
                if (bitmap == bmp) return;
                bitmap = std::move(bmp);
                Invalidate();
            }

            void OnPaint(Gdiplus::Graphics& g) override {
                using namespace Gdiplus;
                const int w = GetWidth(), h = GetHeight();
                if (w < 4 || h < 4) return;
                SolidBrush bg{Color(0xD8FFFFFF)};
                Pen border{Color(0x50000000)};
                g.FillRectangle(&bg, 0, 0, w, h);
                g.DrawRectangle(&border, 0, 0, w - 1, h - 1);
                if (!bitmap || bitmap->GetWidth() == 0 || bitmap->GetHeight() == 0) return;

                const int pad = 6;
                const float availW = (float) std::max(1, w - pad * 2);
                const float availH = (float) std::max(1, h - pad * 2);
                const float scale = std::min(availW / (float) bitmap->GetWidth(), availH / (float) bitmap->GetHeight());
                const float drawW = bitmap->GetWidth() * scale;
                const float drawH = bitmap->GetHeight() * scale;
                const float dx = (w - drawW) * 0.5f;
                const float dy = (h - drawH) * 0.5f;
                g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
                g.DrawImage(bitmap.get(), RectF(dx, dy, drawW, drawH));
            }

        private:
            std::shared_ptr<Gdiplus::Bitmap> bitmap;
        };

        class InstanceExportTab : public WorkbenchTab {
        public:
            InstanceExportTab() {
                m_paints = false;

                // Export Modpack section
                exportGroup = &Add<exui::GroupBox>();
                nameLabel = &Add<exui::Label>();
                nameEdit = &Add<exui::EditBox>();
                verLabel = &Add<exui::Label>();
                verEdit = &Add<exui::EditBox>();
                authorLabel = &Add<exui::Label>();
                authorEdit = &Add<exui::EditBox>();
                summaryLabel = &Add<exui::Label>();
                summaryEdit = &Add<exui::EditBox>();

                fileTree = &Add<exui::TreeView>();
                fileTree->SetRowHeight(24);
                refreshTreeBtn = &Add<exui::Button>();
                bundleCheck = &Add<exui::CheckBox>();

                exportStatus = &Add<exui::Label>();
                exportStatus->SetTextColor(MUTED);
                exportStatus->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                exportProgress = &Add<exui::ProgressBar>();
                exportProgress->SetRange(0, 1000);
                exportProgress->SetVisible(false);
                exportBtn = &Add<exui::Button>();

                // Shortcut section
                shortcutGroup = &Add<exui::GroupBox>();
                iconPreview = &Add<IconPreviewBox>();
                iconLabel = &Add<exui::Label>();
                launcherRadio = &Add<exui::RadioButton>();
                instanceRadio = &Add<exui::RadioButton>();
                customRadio = &Add<exui::RadioButton>();
                fileLabel = &Add<exui::Label>();
                fileEdit = &Add<exui::EditBox>();
                pickIconBtn = &Add<exui::Button>();
                headlessCheck = &Add<exui::CheckBox>();
                createShortcutBtn = &Add<exui::Button>();

                wireEvents();
                ApplyLanguage();
            }

            void SetInstance(const std::string& instanceKey) override {
                if (key == instanceKey) return;
                key = instanceKey;
                iconCacheKey.clear();
                cachedIcon.reset();
                treeBuilt = false;
                if (!key.empty()) loadInstance();
            }

            void OnActivated() override {
                if (!key.empty() && !treeBuilt) {
                    rebuildFileTree(false);
                }
            }

            void Refresh() override {
                const Instances::Entry* entry = Instances::find(key);
                if (!entry) return;

                if (!treeBuilt) rebuildFileTree(false);

                const bool valid = entry->info.valid;
                const bool running = Exports::running();
                const bool mine = running && Exports::runningKey() == key;

                std::wstring st = mine ? Platform::widen(Exports::status())
                        : running      ? I18n::trw("ui.instances.export.another_exporting")
                                       : std::wstring();
                if (exportStatus->GetCaption() != st) exportStatus->SetCaption(st);
                exportStatus->SetTooltipText(st);

                const bool progVisChanged = exportProgress->IsVisible() != mine;
                exportProgress->SetVisible(mine);
                if (mine) {
                    const float frac = Exports::progress();
                    exportProgress->SetIndeterminate(frac < 0.0f);
                    if (frac >= 0.0f) {
                        exportProgress->SetPosition((int) (std::clamp(frac, 0.0f, 1.0f) * 1000.0f));
                    }
                }
                if (progVisChanged) relayout();

                exportBtn->SetCaption(I18n::trw(mine ? I18n::key("common.cancel") : I18n::key("common.export")));
                exportBtn->SetEnabled(mine || (!running && valid));

                const bool editEnabled = !mine && valid;
                for (exui::Widget* w :
                     std::initializer_list<exui::Widget*>{nameEdit, verEdit, authorEdit, summaryEdit, fileTree,
                                                          refreshTreeBtn, bundleCheck}) {
                    w->SetEnabled(editEnabled);
                }

                // Shortcut state & live icon preview
                const Shortcuts::Draft& draft = Shortcuts::draft(key);
                const bool custom = draft.icon == Shortcuts::Icon::Custom;
                fileLabel->SetEnabled(custom);
                fileEdit->SetEnabled(custom);
                pickIconBtn->SetEnabled(custom);
                updateIconPreview(*entry, draft);
            }

            void ApplyLanguage() override {
                exportGroup->SetCaption(I18n::trw("system.platform.dialog.export_modpack"));
                nameLabel->SetCaption(I18n::trw("common.name"));
                nameEdit->SetPlaceholder(I18n::trw("ui.instances.export.name_hint"));
                verLabel->SetCaption(I18n::trw("common.version"));
                verEdit->SetPlaceholder(L"1.0.0");
                verEdit->SetTooltipText(I18n::trw("ui.exui.instances.export.version_tooltip"));
                authorLabel->SetCaption(I18n::trw("common.author"));
                authorEdit->SetPlaceholder(I18n::trw("common.none"));
                summaryLabel->SetCaption(I18n::trw("ui.instances.export.summary"));
                summaryEdit->SetPlaceholder(I18n::trw("common.none"));

                fileTree->SetColumns(I18n::trw("common.files"), I18n::trw("common.details"), 110);
                fileTree->SetEmptyText(I18n::trw("ui.instances.tree.empty"));
                refreshTreeBtn->SetCaption(I18n::trw("common.refresh"));
                bundleCheck->SetCaption(I18n::trw("ui.instances.export.bundle_files"));

                shortcutGroup->SetCaption(I18n::trw("ui.instances.shortcut.title"));
                iconLabel->SetCaption(I18n::trw("ui.instances.shortcut.icon"));
                launcherRadio->SetCaption(I18n::trw("ui.instances.shortcut.icon_launcher"));
                launcherRadio->SetTooltipText(I18n::trw("ui.exui.instances.shortcut.launcher_icon_tooltip"));
                instanceRadio->SetCaption(I18n::trw("ui.instances.shortcut.icon_instance"));
                instanceRadio->SetTooltipText(I18n::trw("ui.exui.instances.shortcut.instance_icon_tooltip"));
                customRadio->SetCaption(I18n::trw("ui.instances.shortcut.icon_custom"));
                fileLabel->SetCaption(I18n::trw("ui.instances.shortcut.icon_file"));
                fileEdit->SetTooltipText(I18n::trw("ui.exui.instances.shortcut.icon_file_tooltip"));
                pickIconBtn->SetCaption(I18n::trw("ui.instances.page.browse"));
                headlessCheck->SetCaption(I18n::trw("ui.instances.shortcut.headless"));
                createShortcutBtn->SetCaption(I18n::trw("ui.instances.shortcut.create"));

                if (treeBuilt) rebuildFileTree(true);
                relayout();
            }

        protected:
            void OnBoundsChanged() override { relayout(); }

        private:
            std::string key;
            bool suppressEdit = false;
            bool treeBuilt = false;
            std::vector<std::string> treePaths;

            std::string iconCacheKey;
            std::shared_ptr<Gdiplus::Bitmap> cachedIcon;

            exui::GroupBox *exportGroup = nullptr, *shortcutGroup = nullptr;
            exui::Label *nameLabel = nullptr, *verLabel = nullptr, *authorLabel = nullptr, *summaryLabel = nullptr,
                        *exportStatus = nullptr;
            exui::EditBox *nameEdit = nullptr, *verEdit = nullptr, *authorEdit = nullptr, *summaryEdit = nullptr;
            exui::TreeView* fileTree = nullptr;
            exui::Button *refreshTreeBtn = nullptr, *exportBtn = nullptr;
            exui::CheckBox* bundleCheck = nullptr;
            exui::ProgressBar* exportProgress = nullptr;

            IconPreviewBox* iconPreview = nullptr;
            exui::Label *iconLabel = nullptr, *fileLabel = nullptr;
            exui::RadioButton *launcherRadio = nullptr, *instanceRadio = nullptr, *customRadio = nullptr;
            exui::EditBox* fileEdit = nullptr;
            exui::Button *pickIconBtn = nullptr, *createShortcutBtn = nullptr;
            exui::CheckBox* headlessCheck = nullptr;

            void loadInstance() {
                suppressEdit = true;
                const Exports::Options& opt = Exports::options(key);
                nameEdit->SetText(Platform::widen(opt.name));
                verEdit->SetText(Platform::widen(opt.version));
                authorEdit->SetText(Platform::widen(opt.author));
                summaryEdit->SetText(Platform::widen(opt.summary));
                bundleCheck->SetChecked(opt.bundle_files);

                const Shortcuts::Draft& draft = Shortcuts::draft(key);
                selectIconRadio(draft.icon);
                fileEdit->SetText(draft.custom.wstring());
                headlessCheck->SetChecked(draft.headless);
                suppressEdit = false;
                rebuildFileTree(false);
            }

            void selectIconRadio(Shortcuts::Icon mode) {
                launcherRadio->SetChecked(mode == Shortcuts::Icon::Launcher);
                instanceRadio->SetChecked(mode == Shortcuts::Icon::Instance);
                customRadio->SetChecked(mode == Shortcuts::Icon::Custom);
            }

            void flattenFileTree(FileTree::Tree& tree, const FileTree::Rules& rules, const std::string& dirPath,
                                 int parentIdx, std::vector<exui::TreeView::Node>& out) {
                for (const FileTree::Node& node : tree.children(dirPath)) {
                    const int idx = (int) out.size();
                    exui::TreeView::Node tn;
                    tn.parentIndex = parentIdx;
                    tn.isFolder = node.directory;
                    tn.expanded = node.directory && tree.open(node.path);
                    tn.checkable = true;
                    tn.check = toTreeCheck(FileTree::mark(rules, node.path));
                    tn.label = Platform::widen(node.name);
                    tn.status = filePurpose(node);
                    tn.statusColor = MUTED;
                    out.push_back(std::move(tn));
                    treePaths.push_back(node.path);
                    if (node.directory && tree.open(node.path)) {
                        flattenFileTree(tree, rules, node.path, idx, out);
                    }
                }
            }

            void rebuildFileTree(bool preserveScroll) {
                if (key.empty() || !Instances::find(key)) return;
                FileTree::Tree& tree = Exports::tree(key);
                const auto& picks = Exports::options(key).picks;
                std::vector<exui::TreeView::Node> nodes;
                treePaths.clear();
                flattenFileTree(tree, picks, std::string(), -1, nodes);
                fileTree->SetNodes(std::move(nodes), preserveScroll);
                treeBuilt = true;
            }

            void updateIconPreview(const Instances::Entry& entry, const Shortcuts::Draft& draft) {
                std::string cacheKey;
                if (draft.icon == Shortcuts::Icon::Launcher) {
                    cacheKey = "launcher";
                } else if (draft.icon == Shortcuts::Icon::Instance) {
                    cacheKey = "instance:" + entry.key + ":" + std::to_string(entry.info.loaders.size());
                    for (const auto& l : entry.info.loaders) cacheKey += ":" + std::to_string((int) l.type);
                } else {
                    cacheKey = "custom:" + blb::path_to_utf8(draft.custom);
                }
                if (cacheKey == iconCacheKey) return;
                iconCacheKey = cacheKey;

                std::shared_ptr<Gdiplus::Bitmap> bmp;
                if (draft.icon == Shortcuts::Icon::Launcher) {
                    bmp = launcherIconBitmap();
                } else if (draft.icon == Shortcuts::Icon::Instance) {
                    EncodedIcon enc = instanceIconBytes(entry);
                    if (enc.data && enc.size > 0) {
                        if (auto px = Pixels::decode(enc.data, enc.size)) {
                            bmp = bitmapFromPixels(*px);
                        }
                    }
                } else if (!draft.custom.empty()) {
                    std::vector<unsigned char> rgba = Shortcuts::pixels(draft.custom, 48);
                    if (rgba.size() >= 48u * 48u * 4u) {
                        Pixels px;
                        px.width = 48;
                        px.height = 48;
                        px.rgba = std::move(rgba);
                        bmp = bitmapFromPixels(px);
                    }
                }
                cachedIcon = std::move(bmp);
                iconPreview->SetBitmap(cachedIcon);
            }

            void wireEvents() {
                auto bindText = [this](exui::EditBox* box, std::string Exports::Options::* member) {
                    box->OnTextChanged = [this, member](const std::wstring& typed) {
                        if (suppressEdit || key.empty()) return;
                        Exports::options(key).*member = trimmed(typed);
                        Exports::save(key);
                    };
                };
                bindText(nameEdit, &Exports::Options::name);
                bindText(verEdit, &Exports::Options::version);
                bindText(authorEdit, &Exports::Options::author);
                bindText(summaryEdit, &Exports::Options::summary);

                fileTree->OnExpandToggled = [this](int idx, bool expanded) {
                    if (key.empty() || idx < 0 || idx >= (int) treePaths.size()) return;
                    Exports::tree(key).setOpen(treePaths[idx], expanded);
                    rebuildFileTree(true);
                };
                fileTree->OnCheckToggled = [this](int idx, exui::TreeView::CheckState) {
                    if (key.empty() || idx < 0 || idx >= (int) treePaths.size()) return;
                    if (Exports::running() && Exports::runningKey() == key) return;
                    FileTree::Tree& tree = Exports::tree(key);
                    auto& opt = Exports::options(key);
                    tree.toggle(opt.picks, treePaths[idx]);
                    Exports::save(key);
                    rebuildFileTree(true);
                };
                refreshTreeBtn->OnClick = [this] {
                    if (key.empty()) return;
                    Exports::tree(key).refresh();
                    rebuildFileTree(true);
                };
                bundleCheck->OnClick = [this] {
                    if (suppressEdit || key.empty()) return;
                    Exports::options(key).bundle_files = bundleCheck->IsChecked();
                    Exports::save(key);
                };
                exportBtn->OnClick = [this] {
                    if (key.empty()) return;
                    if (Exports::running() && Exports::runningKey() == key) Exports::cancel();
                    else Exports::start(key);
                    Refresh();
                };

                auto setIconMode = [this](Shortcuts::Icon mode) {
                    if (key.empty()) return;
                    Shortcuts::draft(key).icon = mode;
                    selectIconRadio(mode);
                    Refresh();
                };
                launcherRadio->OnClick = [setIconMode] { setIconMode(Shortcuts::Icon::Launcher); };
                instanceRadio->OnClick = [setIconMode] { setIconMode(Shortcuts::Icon::Instance); };
                customRadio->OnClick = [setIconMode] { setIconMode(Shortcuts::Icon::Custom); };

                fileEdit->OnTextChanged = [this](const std::wstring& typed) {
                    if (suppressEdit || key.empty()) return;
                    Shortcuts::draft(key).custom = Platform::widen(trimmed(typed));
                    iconCacheKey.clear();
                    Refresh();
                };
                pickIconBtn->OnClick = [this] {
                    if (key.empty()) return;
                    const auto& custom = Shortcuts::draft(key).custom;
                    std::filesystem::path start = custom.empty() ? Platform::exeDirectory() : custom;
                    if (auto picked = Platform::pickIcon(start)) {
                        fileEdit->SetText(picked->wstring(), true);
                    }
                };
                headlessCheck->OnClick = [this] {
                    if (suppressEdit || key.empty()) return;
                    Shortcuts::draft(key).headless = headlessCheck->IsChecked();
                };
                createShortcutBtn->OnClick = [this] {
                    if (!key.empty()) Shortcuts::create(key);
                };
            }

            void relayout() {
                const int w = GetWidth(), h = GetHeight();
                if (w < 160 || h < 200) return;

                using exui::Layout;
                const int pad = 12;
                const int shortcutH = 148;
                const int exportH = std::max(210, h - shortcutH - 28);

                // Export group
                const int bundleW =
                        std::max(140, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*bundleCheck)) + 34);
                std::vector<Layout> exportFooter;
                if (exportProgress->IsVisible()) {
                    exportFooter.push_back(Layout::Column({{*exportStatus, 16}, {*exportProgress, 10}}, 3));
                } else {
                    exportFooter.push_back({*exportStatus, 0, 26});
                }
                exportFooter.push_back({*exportBtn, btnW(exportBtn, 78), 28});

                Layout::Frame(
                        *exportGroup,
                        Layout::Column(
                                {
                                        Layout::Row({{*nameLabel, 50, 26}, {*nameEdit, 0, 26}, {*verLabel, 50, 26},
                                                     {*verEdit, 0, 26}},
                                                    6, 26),
                                        Layout::Row({{*authorLabel, 50, 26}, {*authorEdit, 0, 26},
                                                     {*summaryLabel, 50, 26}, {*summaryEdit, 0, 26}},
                                                    6, 26),
                                        {*fileTree},
                                        Layout::Row({{*bundleCheck, bundleW, 26}, Layout::Row({}),
                                                     {*refreshTreeBtn, btnW(refreshTreeBtn, 66), 26}},
                                                    8, 26),
                                        Layout::Row(std::move(exportFooter), 8, 28),
                                },
                                6),
                        {14, 24, 14, 12})
                        .Apply({pad, 10, w - pad * 2, exportH});

                // Shortcut group
                const int radioW1 =
                        std::max(84, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*launcherRadio)) + 28);
                const int radioW2 =
                        std::max(84, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*instanceRadio)) + 28);
                const int radioW3 =
                        std::max(84, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*customRadio)) + 28);
                const int headlessW =
                        std::max(140, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*headlessCheck)) + 34);

                Layout::Frame(
                        *shortcutGroup,
                        Layout::Row(
                                {
                                        {*iconPreview, 64, 64, Layout::Align::Center},
                                        Layout::Column(
                                                {
                                                        Layout::Row({{*iconLabel, 58, 26}, {*launcherRadio, radioW1, 26},
                                                                     {*instanceRadio, radioW2, 26},
                                                                     {*customRadio, radioW3, 26}},
                                                                    6, 26),
                                                        Layout::Row({{*fileLabel, 58, 26}, {*fileEdit, 0, 26},
                                                                     {*pickIconBtn, btnW(pickIconBtn, 66), 26}},
                                                                    6, 26),
                                                        Layout::Row({{*headlessCheck, headlessW, 28}, Layout::Row({}),
                                                                     {*createShortcutBtn, btnW(createShortcutBtn, 96), 28}},
                                                                    8, 28),
                                                },
                                                6),
                                },
                                12),
                        {14, 24, 14, 12})
                        .Apply({pad, 10 + exportH + 8, w - pad * 2, shortcutH});
            }
        };
    } // namespace

    std::shared_ptr<WorkbenchTab> createInstanceExportTab() {
        return std::make_shared<InstanceExportTab>();
    }
}
