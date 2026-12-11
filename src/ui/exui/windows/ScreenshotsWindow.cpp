#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/ScreenshotsWindow.h"
#include "app/instances/Instances.h"
#include "app/instances/Screenshots.h"
#include "app/system/Platform.h"
#include "ui/exui/Resources.h"
#include "ui/exui/widgets/ImageView.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ListView.h"
#include "ui/exui/windows/Dialogs.h"

#include <core/base/format.hpp>
#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>

#include <algorithm>
#include <chrono>
#include <optional>

namespace ForgottenMelody {

    namespace {
        namespace blb = b_launcher_base;

        class ScreenshotsWindow : public LiveForm {
        public:
            enum : uint32_t { TITLE = 1, LIST, PREVIEW, NAME, DETAILS, PREVIOUS, POSITION, FIT, NEXT,
                              STATUS, REFRESH, FOLDER, REVEAL, COPY, REMOVE, DONE };

            explicit ScreenshotsWindow(std::string key) : key(std::move(key)) {}
            ~ScreenshotsWindow() override { Screenshots::forgetFullImage(); }

            bool create(HWND parent) {
                const Instances::Entry* entry = Instances::find(key);
                if (entry == nullptr || !createDialog(*this, parent, I18n::trw("ui.instances.page.screenshots"), 900, 570,
                        exui::CaptionButtonMask::Close | exui::CaptionButtonMask::Maximize)) return false;
                using exui::ControlKind;
                const exui::ControlSpec controls[] = {
                        {TITLE, ControlKind::Label, {}, I18n::trwf("ui.exui.instances.screenshots.heading", entry->info.id),
                         exui::DisplayFontFamily(), 16},
                        {LIST, ControlKind::List, {}},
                        {NAME, ControlKind::Label, {}},
                        {DETAILS, ControlKind::Label, {}},
                        {PREVIOUS, ControlKind::Button, {}},
                        {POSITION, ControlKind::Label, {}},
                        {FIT, ControlKind::Button, {}},
                        {NEXT, ControlKind::Button, {}},
                        {STATUS, ControlKind::Label, {}},
                        {REFRESH, ControlKind::Button, {}},
                        {FOLDER, ControlKind::Button, {}},
                        {REVEAL, ControlKind::Button, {}},
                        {COPY, ControlKind::Button, {}},
                        {REMOVE, ControlKind::Button, {}},
                        {DONE, ControlKind::Button, {}},
                };
                AddControls(controls);
                AddControl(PREVIEW, std::make_shared<exui::ImageView>());
                for (uint32_t id : {TITLE, NAME, DETAILS, STATUS}) {
                    Control<exui::Label>(id).SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                }
                Control<exui::Label>(POSITION).SetAlignment(Gdiplus::StringAlignmentCenter,
                                                           Gdiplus::StringAlignmentCenter);
                auto& list = Control<exui::ListView>(LIST);
                list.InsertColumn({}, 272);
                list.SetRowHeight(30);
                using exui::Layout;
                SetLayout(Layout::Column({
                        {*FindControl(TITLE), 26},
                        Layout::Row({
                                {*FindControl(LIST), 286},
                                Layout::Column({
                                        {*FindControl(PREVIEW)},
                                        {*FindControl(NAME), 22},
                                        {*FindControl(DETAILS), 22},
                                        Layout::Row({{*FindControl(PREVIOUS), 80}, {*FindControl(POSITION)},
                                                     {*FindControl(FIT), 104}, {*FindControl(NEXT), 76}}, 8, 30),
                                }),
                        }, 14),
                        Layout::Row({{*FindControl(STATUS)}, {*FindControl(REFRESH), 74},
                                     {*FindControl(FOLDER), 98}, {*FindControl(REVEAL), 112},
                                     {*FindControl(COPY), 90}, {*FindControl(REMOVE), 70},
                                     {*FindControl(DONE), 70}}, 8, 35),
                }, 12), {18, 36, 18, 14});
                applyLanguage();
                reload();
                startRefreshing();
                return true;
            }

        protected:
            void OnLanguageChanged() override {
                applyLanguage();
                rows.clear();
                seenSerial = -1;
                refresh();
                InvalidateBackground();
            }

            void refresh() override {
                const Instances::Entry* entry = Instances::find(key);
                if (entry == nullptr) {
                    CloseWindow();
                    return;
                }
                UpdateText(TITLE, I18n::trwf("ui.exui.instances.screenshots.heading", entry->info.id));
                const Screenshots::List& screenshots = Screenshots::of(key);
                auto now = std::chrono::steady_clock::now();
                if (now >= nextScan && !screenshots.loading) {
                    nextScan = now + std::chrono::seconds(5);
                    Screenshots::scan(key);
                }
                auto& list = Control<exui::ListView>(LIST);
                if (seenSerial != screenshots.serial || rows.empty()) {
                    Rows next;
                    std::vector<std::string> keys;
                    for (const Screenshots::Entry& shot : screenshots.entries) {
                        next.push_back({Platform::widen(shot.filename)});
                        keys.push_back(blb::path_to_utf8(shot.path));
                    }
                    fill(list, rows, shownKeys, std::move(next), std::move(keys));
                    seenSerial = screenshots.serial;
                    if (!selectedOnce && !shownKeys.empty()) {
                        list.SetSelectedRow(0);
                        selectedOnce = true;
                    }
                }
                std::wstring status = screenshots.loading ? I18n::trw("ui.instances.screenshots.loading")
                        : screenshots.entries.empty()     ? I18n::trw("ui.instances.screenshots.empty")
                                                          : I18n::trwf(screenshots.entries.size() == 1
                                                                               ? I18n::key("ui.exui.instances.screenshots.count_one")
                                                                               : I18n::key("ui.exui.instances.screenshots.count_other"),
                                                                       screenshots.entries.size());
                UpdateText(STATUS, status);
                FindControl(STATUS)->SetTooltipText(status);
                updatePreview();
            }

            void OnSelection(uint32_t id, int) override {
                if (id == LIST) updatePreview();
            }

            void OnAction(uint32_t id) override {
                if (id == DONE) { CloseWindow(); return; }
                if (id == REFRESH) { reload(); return; }
                if (id == FIT) { Control<exui::ImageView>(PREVIEW).ResetView(); return; }
                if (id == FOLDER) {
                    if (const Instances::Entry* entry = Instances::find(key)) {
                        std::filesystem::path folder = entry->gameDirectory / "screenshots";
                        std::error_code error;
                        std::filesystem::create_directories(folder, error);
                        if (error || !Platform::open(folder)) {
                            message(GetHwnd(), I18n::trw("ui.exui.instances.screenshots.open_folder_failed"),
                                    I18n::trw("ui.instances.page.screenshots"));
                        }
                    }
                    return;
                }
                if (id == PREVIOUS || id == NEXT) {
                    auto& list = Control<exui::ListView>(LIST);
                    int at = list.GetSelectedRow() + (id == PREVIOUS ? -1 : 1);
                    if (at >= 0 && at < list.GetRowCount()) {
                        list.SetSelectedRow(at);
                        list.EnsureRowVisible(at);
                        updatePreview();
                    }
                    return;
                }
                // A modal question can refresh/reorder the list, so keep the path by value.
                std::optional<Screenshots::Entry> shot = selected();
                if (!shot) return;
                if (id == COPY) Screenshots::copy(shot->path);
                if (id == REVEAL) Platform::reveal(shot->path);
                if (id == REMOVE && message(GetHwnd(), I18n::trwf("ui.exui.instances.screenshots.delete_confirm", shot->filename),
                        I18n::trw("ui.exui.instances.screenshots.delete_title"), exui::MsgBoxButtons::OkCancel,
                        {I18n::trw("common.cancel"), I18n::trw("common.delete")}) == 0) {
                    Deletion::Outcome outcome = Screenshots::remove(key, shot->path);
                    if (!outcome.ok) {
                        message(GetHwnd(), I18n::trwf("ui.exui.instances.delete_failed", outcome.reason),
                                I18n::trw("ui.exui.instances.screenshots.delete_title"));
                    }
                    refresh();
                }
            }

            LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp) override {
                if (msg == WM_KEYDOWN) {
                    if (wp == VK_ESCAPE) { CloseWindow(); return 0; }
                    if (wp == VK_F5) { OnAction(REFRESH); return 0; }
                    if (wp == VK_DELETE) { OnAction(REMOVE); return 0; }
                    if (wp == 'C' && (GetKeyState(VK_CONTROL) & 0x8000)) { OnAction(COPY); return 0; }
                }
                LRESULT result = LiveForm::HandleMessage(msg, wp, lp);
                if (msg == WM_GETMINMAXINFO && lp) {
                    auto& info = *reinterpret_cast<MINMAXINFO*>(lp);
                    info.ptMinTrackSize = {ToPhysical(820), ToPhysical(480)};
                }
                return result;
            }

        private:
            std::string key, previewKey;
            Rows rows;
            std::vector<std::string> shownKeys;
            int seenSerial = -1;
            bool selectedOnce = false;
            std::chrono::steady_clock::time_point nextScan;
            std::shared_ptr<const Pixels> shownPixels;

            void applyLanguage() {
                SetTitle(I18n::trw("ui.instances.page.screenshots"));
                FindControl(TITLE)->SetFont(exui::DisplayFontFamily(), 16);
                UpdateText(PREVIOUS, I18n::trw("ui.exui.instances.screenshots.previous"));
                UpdateText(FIT, I18n::trw("ui.instances.screenshots.fit_window"));
                UpdateText(NEXT, I18n::trw("ui.exui.instances.screenshots.next"));
                UpdateText(REFRESH, I18n::trw("common.refresh"));
                UpdateText(FOLDER, I18n::trw("common.open_folder"));
                UpdateText(REVEAL, I18n::trw("ui.instances.screenshots.reveal_in_folder"));
                UpdateText(COPY, I18n::trw("ui.exui.instances.screenshots.copy_image"));
                UpdateText(REMOVE, I18n::trw("common.delete"));
                UpdateText(DONE, I18n::trw("common.close_action"));
                FindControl(PREVIEW)->SetTooltipText(I18n::trw("ui.exui.instances.screenshots.preview_tooltip"));
                FindControl(REFRESH)->SetTooltipText(I18n::trw("ui.exui.instances.screenshots.refresh_tooltip"));
                FindControl(COPY)->SetTooltipText(I18n::trw("ui.exui.instances.screenshots.copy_tooltip"));
                FindControl(REMOVE)->SetTooltipText(I18n::trw("ui.exui.instances.screenshots.remove_tooltip"));
                Control<exui::ListView>(LIST).SetColumnTitle(0, I18n::trw("ui.exui.instances.screenshots.col_file"));
            }

            std::optional<Screenshots::Entry> selected() const {
                std::string path = selectedKey(Control<exui::ListView>(LIST), shownKeys);
                const auto& entries = Screenshots::of(key).entries;
                auto found = std::find_if(entries.begin(), entries.end(), [&](const auto& entry) {
                    return blb::path_to_utf8(entry.path) == path;
                });
                return found == entries.end() ? std::nullopt : std::optional<Screenshots::Entry>(*found);
            }

            void reload() {
                Screenshots::forgetFullImage();
                nextScan = std::chrono::steady_clock::now() + std::chrono::seconds(5);
                Screenshots::scan(key);
                refresh();
            }

            void updatePreview() {
                auto shot = selected();
                auto& list = Control<exui::ListView>(LIST);
                int row = list.GetSelectedRow();
                FindControl(PREVIOUS)->SetEnabled(shot && row > 0);
                FindControl(NEXT)->SetEnabled(shot && row + 1 < list.GetRowCount());
                for (uint32_t id : {COPY, REVEAL, REMOVE}) FindControl(id)->SetEnabled(shot.has_value());
                FindControl(FIT)->SetEnabled(shot.has_value());
                auto& preview = Control<exui::ImageView>(PREVIEW);
                std::string nextKey = shot ? blb::path_to_utf8(shot->path) + "#" + std::to_string(shot->modified) : "";
                if (previewKey != nextKey) {
                    previewKey = nextKey;
                    shownPixels.reset();
                    preview.SetImage(nullptr);
                    Screenshots::forgetFullImage();
                }
                if (!shot) {
                    UpdateText(NAME, L"");
                    UpdateText(DETAILS, L"");
                    UpdateText(POSITION, L"");
                    const I18n::key_id previewKeyId = Screenshots::of(key).loading
                            ? I18n::key("ui.instances.screenshots.loading")
                            : shownKeys.empty() ? I18n::key("ui.instances.screenshots.empty")
                                                : I18n::key("ui.exui.instances.screenshots.select_to_preview");
                    UpdateText(PREVIEW, I18n::trw(previewKeyId));
                    return;
                }
                auto full = Screenshots::fullImage(shot->path, shot->modified);
                auto pixels = full ? full : Screenshots::thumbnail(shot->path, shot->modified);
                FindControl(FIT)->SetEnabled(pixels != nullptr);
                bool failed = Screenshots::fullImageFailed(shot->path, shot->modified);
                if (shownPixels != pixels) {
                    shownPixels = pixels;
                    preview.SetImage(pixels ? exui::BitmapFromRgba(pixels->width, pixels->height, pixels->rgba) : nullptr,
                                     false);
                }
                UpdateText(PREVIEW, I18n::trw(failed ? I18n::key("ui.exui.instances.screenshots.preview_failed")
                                                     : I18n::key("ui.instances.screenshots.loading")));
                UpdateText(NAME, Platform::widen(shot->filename));
                FindControl(NAME)->SetTooltipText(Platform::widen(blb::path_to_utf8(shot->path)));
                std::string size = shot->size >= 1048576 ? blb::sformat("{:.1f} MB", shot->size / 1048576.0)
                                                        : blb::sformat("{:.1f} KB", shot->size / 1024.0);
                std::wstring detail = full
                        ? std::to_wstring(full->width) + L" × " + std::to_wstring(full->height)
                        : I18n::trw(failed ? I18n::key("ui.exui.instances.screenshots.full_load_failed")
                                           : I18n::key("ui.exui.instances.screenshots.loading_full"));
                UpdateText(DETAILS, detail + L"  ·  " + Platform::widen(size));
                UpdateText(POSITION, std::to_wstring(row + 1) + L" / " + std::to_wstring(shownKeys.size()));
            }
        };
    }

    void showScreenshots(HWND parent, const std::string& instanceKey) {
        ScreenshotsWindow window(instanceKey);
        if (window.create(parent)) runModal(window);
    }
}
