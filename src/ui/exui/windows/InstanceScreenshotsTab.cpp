#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/InstanceWorkbenchPanels.h"
#include "app/instances/Instances.h"
#include "app/instances/Screenshots.h"
#include "app/system/Platform.h"
#include "ui/exui/Layout.h"
#include "ui/exui/Resources.h"
#include "ui/exui/widgets/Button.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/ImageView.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ListView.h"
#include "ui/exui/windows/DeleteConfirm.h"
#include "ui/exui/windows/Dialogs.h"

#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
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

        class InstanceScreenshotsTab : public WorkbenchTab {
        public:
            InstanceScreenshotsTab() {
                m_paints = false;

                list = &Add<exui::ListView>();
                list->SetSingleSelection(false);
                list->SetRowHeight(26);
                list->InsertColumn(L"", 175);
                list->InsertColumn(L"", 65);

                preview = &Add<exui::ImageView>();
                nameLabel = &Add<exui::Label>();
                nameLabel->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                detailsLabel = &Add<exui::Label>();
                detailsLabel->SetTextColor(MUTED);
                detailsLabel->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                zoomLabel = &Add<exui::Label>();
                zoomLabel->SetTextColor(MUTED);
                zoomLabel->SetAlignment(Gdiplus::StringAlignmentFar, Gdiplus::StringAlignmentCenter);

                prevBtn = &Add<exui::Button>();
                posLabel = &Add<exui::Label>();
                posLabel->SetAlignment(Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter);
                fitBtn = &Add<exui::Button>();
                nextBtn = &Add<exui::Button>();

                statusLabel = &Add<exui::Label>();
                statusLabel->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                refreshBtn = &Add<exui::Button>();
                folderBtn = &Add<exui::Button>();
                revealBtn = &Add<exui::Button>();
                copyBtn = &Add<exui::Button>();
                removeBtn = &Add<exui::Button>();

                wireEvents();
                ApplyLanguage();
            }

            ~InstanceScreenshotsTab() override { Screenshots::forgetFullImage(); }

            void SetInstance(const std::string& instanceKey) override {
                if (key == instanceKey) return;
                key = instanceKey;
                seenSerial = -1;
                selectedOnce = false;
                previewKey.clear();
                shownPixels.reset();
                preview->SetImage(nullptr);
                Screenshots::forgetFullImage();
                rows.clear();
                shownKeys.clear();
                list->ClearRows();
                nextScan = {};
            }

            void OnActivated() override {
                if (!key.empty()) reload();
            }

            void OnDeactivated() override { Screenshots::forgetFullImage(); }

            std::wstring TabSuffix() const override {
                if (key.empty()) return {};
                const auto& shots = Screenshots::of(key);
                if (shots.loading || shots.entries.empty()) return {};
                return L"(" + std::to_wstring(shots.entries.size()) + L")";
            }

            bool HandleMessage(UINT msg, WPARAM wp, LPARAM, LRESULT& result) override {
                if (msg != WM_KEYDOWN) return false;
                auto* focused = GetWindow() ? GetWindow()->GetFocusedWidget() : nullptr;
                if (focused && focused->As<exui::EditBox>()) return false;

                const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                if (wp == VK_LEFT) {
                    step(-1);
                    result = 0;
                    return true;
                }
                if (wp == VK_RIGHT) {
                    step(1);
                    result = 0;
                    return true;
                }
                if (wp == VK_F5) {
                    reload();
                    result = 0;
                    return true;
                }
                if (wp == VK_DELETE) {
                    removeSelected();
                    result = 0;
                    return true;
                }
                if (ctrl && wp == 'C') {
                    if (auto shot = currentShot()) Screenshots::copy(shot->path);
                    result = 0;
                    return true;
                }
                if (wp == '0' || wp == VK_HOME) {
                    preview->ResetView();
                    updateZoomText();
                    result = 0;
                    return true;
                }
                return false;
            }

            void Refresh() override {
                const Instances::Entry* entry = Instances::find(key);
                if (!entry) return;

                const Screenshots::List& shots = Screenshots::of(key);
                auto now = std::chrono::steady_clock::now();
                if (now >= nextScan && !shots.loading) {
                    nextScan = now + std::chrono::seconds(5);
                    Screenshots::scan(key);
                }

                if (seenSerial != shots.serial || (rows.empty() && !shots.entries.empty())) {
                    LiveForm::Rows next;
                    std::vector<std::string> keys;
                    for (const auto& shot : shots.entries) {
                        next.push_back({Platform::widen(shot.filename), Platform::widen(formatBytesShort(shot.size))});
                        keys.push_back(blb::path_to_utf8(shot.path));
                    }
                    std::vector<std::string> prevSel = selectedPaths();
                    LiveForm::fill(*list, rows, std::move(next));
                    shownKeys = std::move(keys);
                    std::vector<int> nextSel;
                    for (const auto& p : prevSel) {
                        auto it = std::find(shownKeys.begin(), shownKeys.end(), p);
                        if (it != shownKeys.end()) nextSel.push_back((int) (it - shownKeys.begin()));
                    }
                    list->SetSelectedRows(nextSel);
                    seenSerial = shots.serial;
                    if (!selectedOnce && !shownKeys.empty()) {
                        list->SetSelectedRow(0);
                        selectedOnce = true;
                    }
                }

                list->SetEmptyText(I18n::trw(shots.loading ? I18n::key("ui.instances.screenshots.loading")
                                                           : I18n::key("ui.instances.screenshots.empty")));

                std::wstring st = shots.loading ? I18n::trw("ui.instances.screenshots.loading")
                        : shots.entries.empty() ? I18n::trw("ui.instances.screenshots.empty")
                                                : I18n::trwf(shots.entries.size() == 1
                                                                     ? I18n::key("ui.exui.instances.screenshots.count_one")
                                                                     : I18n::key("ui.exui.instances.screenshots.count_other"),
                                                             shots.entries.size());
                if (statusLabel->GetCaption() != st) statusLabel->SetCaption(st);
                statusLabel->SetTooltipText(st);
                updatePreview();
            }

            void ApplyLanguage() override {
                prevBtn->SetCaption(I18n::trw("ui.exui.instances.screenshots.previous"));
                fitBtn->SetCaption(I18n::trw("ui.instances.screenshots.fit_window"));
                nextBtn->SetCaption(I18n::trw("ui.exui.instances.screenshots.next"));
                refreshBtn->SetCaption(I18n::trw("common.refresh"));
                folderBtn->SetCaption(I18n::trw("common.open_folder"));
                revealBtn->SetCaption(I18n::trw("common.reveal_in_folder"));
                copyBtn->SetCaption(I18n::trw("ui.exui.instances.screenshots.copy_image"));
                removeBtn->SetCaption(I18n::trw("common.delete"));

                preview->SetTooltipText(I18n::trw("ui.exui.instances.screenshots.preview_tooltip"));
                refreshBtn->SetTooltipText(I18n::trw("ui.exui.instances.screenshots.refresh_tooltip"));
                copyBtn->SetTooltipText(I18n::trw("ui.exui.instances.screenshots.copy_tooltip"));
                list->SetColumnTitle(0, I18n::trw("ui.exui.instances.screenshots.col_file"));
                list->SetColumnTitle(1, I18n::trw("common.size"));
                rows.clear();
                seenSerial = -1;
                relayout();
            }

        protected:
            void OnBoundsChanged() override { relayout(); }

        private:
            std::string key, previewKey;
            LiveForm::Rows rows;
            std::vector<std::string> shownKeys;
            int seenSerial = -1;
            bool selectedOnce = false;
            std::chrono::steady_clock::time_point nextScan{};
            std::shared_ptr<const Pixels> shownPixels;

            exui::ListView* list = nullptr;
            exui::ImageView* preview = nullptr;
            exui::Label *nameLabel = nullptr, *detailsLabel = nullptr, *zoomLabel = nullptr, *posLabel = nullptr,
                        *statusLabel = nullptr;
            exui::Button *prevBtn = nullptr, *fitBtn = nullptr, *nextBtn = nullptr, *refreshBtn = nullptr,
                         *folderBtn = nullptr, *revealBtn = nullptr, *copyBtn = nullptr, *removeBtn = nullptr;

            HWND hostHwnd() const { return GetWindow() ? GetWindow()->GetHwnd() : nullptr; }

            std::vector<std::string> selectedPaths() const {
                std::vector<std::string> out;
                int cur = list->GetSelectedRow();
                if (list->IsRowSelected(cur) && cur >= 0 && cur < (int) shownKeys.size() && !shownKeys[cur].empty()) {
                    out.push_back(shownKeys[cur]);
                }
                for (int r : list->GetSelectedRows()) {
                    if (r >= 0 && r < (int) shownKeys.size() && !shownKeys[r].empty() &&
                        std::find(out.begin(), out.end(), shownKeys[r]) == out.end()) {
                        out.push_back(shownKeys[r]);
                    }
                }
                return out;
            }

            std::optional<Screenshots::Entry> currentShot() const {
                int row = list->GetSelectedRow();
                if (row < 0 || row >= (int) shownKeys.size()) return std::nullopt;
                const std::string& path = shownKeys[row];
                for (const auto& entry : Screenshots::of(key).entries) {
                    if (blb::path_to_utf8(entry.path) == path) return entry;
                }
                return std::nullopt;
            }

            std::vector<Screenshots::Entry> selectedShots() const {
                auto paths = selectedPaths();
                std::vector<Screenshots::Entry> out;
                for (const auto& entry : Screenshots::of(key).entries) {
                    std::string p = blb::path_to_utf8(entry.path);
                    if (std::find(paths.begin(), paths.end(), p) != paths.end()) out.push_back(entry);
                }
                return out;
            }

            void reload() {
                Screenshots::forgetFullImage();
                nextScan = std::chrono::steady_clock::now() + std::chrono::seconds(5);
                Screenshots::scan(key);
                Refresh();
            }

            void step(int delta) {
                if (list->GetRowCount() <= 0) return;
                int cur = list->GetSelectedRow();
                int next = std::clamp((cur < 0 ? 0 : cur) + delta, 0, list->GetRowCount() - 1);
                if (next != cur) {
                    list->SetSelectedRow(next);
                    list->EnsureRowVisible(next);
                    updatePreview();
                }
            }

            void removeSelected() {
                auto chosen = selectedShots();
                if (chosen.empty()) return;
                std::vector<ResourceDeleteItem> items;
                items.reserve(chosen.size());
                for (const auto& s : chosen) items.push_back({s.filename, s.path});
                if (deleteResourcesWithConfirm(
                            hostHwnd(), I18n::trw("ui.exui.instances.screenshots.delete_title"), items,
                            [this](const std::filesystem::path& path, bool perm) {
                                return Screenshots::remove(key, path, perm);
                            })) {
                    seenSerial = -1;
                    Refresh();
                }
            }

            void updateZoomText() {
                if (!preview->HasImage()) {
                    zoomLabel->SetCaption(L"");
                    return;
                }
                int pct = std::max(1, (int) std::lround(preview->GetDisplayScale() * 100.0f));
                std::wstring text = std::to_wstring(pct) + L"%";
                if (zoomLabel->GetCaption() != text) zoomLabel->SetCaption(text);
            }

            void updatePreview() {
                auto shot = currentShot();
                auto chosen = selectedShots();
                int row = list->GetSelectedRow();
                prevBtn->SetEnabled(shot && row > 0);
                nextBtn->SetEnabled(shot && row + 1 < list->GetRowCount());
                copyBtn->SetEnabled(shot.has_value());
                revealBtn->SetEnabled(shot.has_value());
                removeBtn->SetEnabled(!chosen.empty());

                std::string nextKey = shot ? blb::path_to_utf8(shot->path) + "#" + std::to_string(shot->modified) : "";
                if (previewKey != nextKey) {
                    previewKey = nextKey;
                    shownPixels.reset();
                    preview->SetImage(nullptr);
                    Screenshots::forgetFullImage();
                }

                if (!shot) {
                    nameLabel->SetCaption(L"");
                    detailsLabel->SetCaption(L"");
                    zoomLabel->SetCaption(L"");
                    posLabel->SetCaption(L"");
                    fitBtn->SetEnabled(false);
                    const I18n::key_id pk = Screenshots::of(key).loading
                            ? I18n::key("ui.instances.screenshots.loading")
                            : shownKeys.empty() ? I18n::key("ui.instances.screenshots.empty")
                                                : I18n::key("ui.exui.instances.screenshots.select_to_preview");
                    preview->SetCaption(I18n::trw(pk));
                    return;
                }

                auto full = Screenshots::fullImage(shot->path, shot->modified);
                auto pixels = full ? full : Screenshots::thumbnail(shot->path, shot->modified);
                fitBtn->SetEnabled(pixels != nullptr);
                bool failed = Screenshots::fullImageFailed(shot->path, shot->modified);
                if (shownPixels != pixels) {
                    shownPixels = pixels;
                    preview->SetImage(pixels ? exui::BitmapFromRgba(pixels->width, pixels->height, pixels->rgba)
                                             : nullptr,
                                      false);
                }
                preview->SetCaption(I18n::trw(failed ? I18n::key("ui.exui.instances.screenshots.preview_failed")
                                                     : I18n::key("ui.instances.screenshots.loading")));
                nameLabel->SetCaption(Platform::widen(shot->filename));
                nameLabel->SetTooltipText(Platform::widen(blb::path_to_utf8(shot->path)));

                std::wstring detail = full
                        ? std::to_wstring(full->width) + L" × " + std::to_wstring(full->height)
                        : I18n::trw(failed ? I18n::key("ui.exui.instances.screenshots.full_load_failed")
                                           : I18n::key("ui.exui.instances.screenshots.loading_full"));
                detail += L"   ";
                detail += Platform::widen(formatBytesShort(shot->size));
                if (detailsLabel->GetCaption() != detail) detailsLabel->SetCaption(detail);
                updateZoomText();
                posLabel->SetCaption(std::to_wstring(row + 1) + L" / " + std::to_wstring(shownKeys.size()));
            }

            void wireEvents() {
                list->OnSelectionChanged = [this](int) { updatePreview(); };
                preview->OnViewChanged = [this] { updateZoomText(); };
                prevBtn->OnClick = [this] { step(-1); };
                nextBtn->OnClick = [this] { step(1); };
                fitBtn->OnClick = [this] {
                    preview->ResetView();
                    updateZoomText();
                };
                refreshBtn->OnClick = [this] { reload(); };
                folderBtn->OnClick = [this] {
                    if (const Instances::Entry* entry = Instances::find(key)) {
                        std::filesystem::path folder = entry->gameDirectory / "screenshots";
                        std::error_code ec;
                        std::filesystem::create_directories(folder, ec);
                        if (ec || !Platform::open(folder)) {
                            message(hostHwnd(), I18n::trw("ui.exui.instances.screenshots.open_folder_failed"),
                                    I18n::trw("ui.instances.page.screenshots"));
                        }
                    }
                };
                revealBtn->OnClick = [this] {
                    if (auto shot = currentShot()) Platform::reveal(shot->path);
                };
                copyBtn->OnClick = [this] {
                    if (auto shot = currentShot()) Screenshots::copy(shot->path);
                };
                removeBtn->OnClick = [this] { removeSelected(); };
            }

            void relayout() {
                const int w = GetWidth(), h = GetHeight();
                if (w < 120 || h < 120) return;

                using exui::Layout;
                const int listW = std::clamp(w * 32 / 100, 210, 290);
                Layout::Column(
                        {
                                Layout::Row({{*list, listW},
                                             Layout::Column(
                                                     {
                                                             {*preview},
                                                             Layout::Row({{*nameLabel}, {*zoomLabel, 54}}, 6, 20),
                                                             {*detailsLabel, 20},
                                                             Layout::Row({{*prevBtn, btnW(prevBtn, 68)},
                                                                          {*posLabel},
                                                                          {*fitBtn, btnW(fitBtn, 86)},
                                                                          {*nextBtn, btnW(nextBtn, 68)}},
                                                                         6, 28),
                                                     },
                                                     6)},
                                            10),
                                Layout::Row({{*statusLabel},
                                             {*refreshBtn, btnW(refreshBtn, 62)},
                                             {*folderBtn, btnW(folderBtn, 82)},
                                             {*revealBtn, btnW(revealBtn, 98)},
                                             {*copyBtn, btnW(copyBtn, 78)},
                                             {*removeBtn, btnW(removeBtn, 62)}},
                                            6, 28),
                        },
                        8)
                        .Apply({12, 10, w - 24, h - 20});

                const int avail = std::max(120, list->GetWidth() - 20);
                const int sizeW = 64;
                list->SetColumnWidth(0, std::max(60, avail - sizeW));
                list->SetColumnWidth(1, sizeW);
            }
        };
    } // namespace

    std::shared_ptr<WorkbenchTab> createInstanceScreenshotsTab() {
        return std::make_shared<InstanceScreenshotsTab>();
    }
}
