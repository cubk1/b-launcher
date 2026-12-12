#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/DownloadPanels.h"
#include "app/downloads/Addons.h"
#include "app/instances/Covers.h"
#include "app/instances/Instances.h"
#include "app/launch/JavaDownloads.h"
#include "app/system/Catalog.h"
#include "app/system/Platform.h"
#include "app/system/Transfers.h"
#include "ui/exui/Window.h"
#include "ui/exui/widgets/Button.h"
#include "ui/exui/widgets/ComboBox.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ListView.h"
#include "ui/exui/widgets/Menu.h"

#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace ForgottenMelody {

    namespace {
        namespace blb = b_launcher_base;
        constexpr Gdiplus::ARGB MUTED = 0x96000000;
        constexpr Gdiplus::ARGB DANGER = 0xFFCC2222;
        constexpr Gdiplus::ARGB ACCENT_DONE = 0xFF1F7A3E;

        // =========================================================================
        // Java Downloads Panel
        // =========================================================================
        class DownloadJavaPanelImpl : public DownloadPanel {
        public:
            enum MenuCmd : int { CMD_INSTALL = 1, CMD_OPEN_FOLDER };

            DownloadJavaPanelImpl() {
                m_paints = false;

                searchBox = &Add<exui::EditBox>();
                searchBox->OnTextChanged = [this](const std::wstring&) { Refresh(); };

                majorCombo = &Add<exui::ComboBox>();
                majorCombo->OnSelectionChanged = [this](int index) {
                    if (index >= 0 && index < static_cast<int>(majorOptions.size())) {
                        selectedMajor = majorOptions[index];
                        Refresh();
                    }
                };

                openFolderBtn = &Add<exui::Button>();
                openFolderBtn->OnClick = [this] { openJavaRoot(); };

                refreshBtn = &Add<exui::Button>();
                refreshBtn->OnClick = [this] {
                    JavaDownloads::refresh();
                    Refresh();
                };

                list = &Add<exui::ListView>();
                list->SetSingleSelection(true);
                list->SetRowHeight(26);
                list->InsertColumn(L"", 240);
                list->InsertColumn(L"", 110);
                list->InsertColumn(L"", 130);
                list->InsertColumn(L"", 84);
                list->InsertColumn(L"", 110);
                list->OnSelectionChanged = [this](int) { updateButtons(); };
                list->OnDoubleClick = [this](int row) { installRow(row); };
                list->OnRightClick = [this](int row, POINT screenPt) { showContextMenu(row, screenPt); };

                statusLabel = &Add<exui::Label>();
                statusLabel->SetTextColor(MUTED);
                statusLabel->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

                retryBtn = &Add<exui::Button>();
                retryBtn->SetVisible(false);
                retryBtn->OnClick = [this] {
                    JavaDownloads::refresh();
                    Refresh();
                };

                installBtn = &Add<exui::Button>();
                installBtn->OnClick = [this] { installRow(list->GetSelectedRow()); };

                contextMenu.OnCommand = [this](int cmd) {
                    if (cmd == CMD_INSTALL) {
                        installByFolder(menuFolder);
                    } else if (cmd == CMD_OPEN_FOLDER) {
                        openJavaRoot();
                    }
                };

                ApplyLanguage();
            }

            void ApplyLanguage() override {
                searchBox->SetPlaceholder(I18n::trw("common.search"));
                openFolderBtn->SetCaption(I18n::trw("common.open_folder"));
                refreshBtn->SetCaption(I18n::trw("ui.downloads.java.refresh"));
                retryBtn->SetCaption(I18n::trw("common.retry"));
                installBtn->SetCaption(I18n::trw("common.install"));

                list->SetColumnTitle(0, I18n::trw("common.name"));
                list->SetColumnTitle(1, I18n::trw("ui.exui.downloads.java.col_vendor"));
                list->SetColumnTitle(2, I18n::trw("common.version"));
                list->SetColumnTitle(3, I18n::trw("common.size"));
                list->SetColumnTitle(4, I18n::trw("common.status"));

                openFolderBtnW = DownloadUi::measureBtn(openFolderBtn, 88);
                refreshBtnW = DownloadUi::measureBtn(refreshBtn, 82);
                retryBtnW = DownloadUi::measureBtn(retryBtn, 70);
                installBtnW = std::max(DownloadUi::measureBtn(installBtn, 84),
                                       static_cast<int>(std::ceil(measureTextWidth(
                                               I18n::trw("ui.downloads.status.installed")))) +
                                               24);

                majorOptions.clear();
                shownRows.clear();
                layoutControls();
            }

            void OnActivated() override { Refresh(); }

            void Refresh() override {
                const JavaDownloads::List& data = JavaDownloads::list();
                const bool loading = data.status == JavaDownloads::Status::Loading;
                refreshBtn->SetEnabled(!loading);
                majorCombo->SetEnabled(!loading);

                // Rebuild major version choices when package list changes.
                std::set<int, std::greater<int>> majors;
                for (const JavaDownloads::Package& pkg : data.packages) {
                    if (pkg.major > 0) majors.insert(pkg.major);
                }
                std::vector<int> nextMajors;
                nextMajors.push_back(0);
                for (int m : majors) nextMajors.push_back(m);
                if (nextMajors != majorOptions) {
                    majorOptions = std::move(nextMajors);
                    std::vector<std::wstring> labels;
                    labels.reserve(majorOptions.size());
                    labels.push_back(I18n::trw("ui.exui.downloads.java.all_major"));
                    int selIdx = 0;
                    for (size_t i = 1; i < majorOptions.size(); ++i) {
                        labels.push_back(L"Java " + std::to_wstring(majorOptions[i]));
                        if (majorOptions[i] == selectedMajor) selIdx = static_cast<int>(i);
                    }
                    if (selectedMajor != 0 && selIdx == 0) selectedMajor = 0;
                    majorCombo->SetItems(labels);
                    majorCombo->SetSelectedIndex(selIdx);
                }

                // Filter packages by major version and search query.
                const std::string needle = blb::to_lower(trimmed(searchBox->GetText()));
                std::vector<JavaDownloads::Package> filtered;
                for (const JavaDownloads::Package& pkg : data.packages) {
                    if (selectedMajor != 0 && pkg.major != selectedMajor) continue;
                    if (!needle.empty()) {
                        std::string hay = blb::to_lower(JavaDownloads::name(pkg) + " " + pkg.vendor + " " +
                                                        pkg.version + " " + pkg.folder);
                        if (hay.find(needle) == std::string::npos) continue;
                    }
                    filtered.push_back(pkg);
                }

                // Empty text state.
                std::wstring emptyMsg;
                if (filtered.empty()) {
                    if (loading) {
                        emptyMsg = I18n::trw("ui.downloads.java.loading");
                    } else if (!JavaDownloads::available()) {
                        emptyMsg = Platform::widen(data.error);
                    } else if (data.status == JavaDownloads::Status::Failed) {
                        emptyMsg = I18n::trwf("ui.downloads.java.load_failed", data.error);
                    } else if (data.packages.empty()) {
                        emptyMsg = I18n::trw("ui.downloads.java.empty");
                    } else {
                        emptyMsg = I18n::trw("ui.downloads.java.none_for_version");
                    }
                }
                list->SetEmptyText(emptyMsg);

                // Remember currently selected folder to keep selection stable.
                std::string prevFolder = selectedFolder();

                LiveForm::Rows rows;
                rows.reserve(filtered.size());
                std::vector<Gdiplus::ARGB> rowColors;
                rowColors.reserve(filtered.size());

                for (const JavaDownloads::Package& pkg : filtered) {
                    const JavaDownloads::State st = JavaDownloads::state(pkg.folder);
                    const bool isInstalled = st == JavaDownloads::State::Done || JavaDownloads::installed(pkg);
                    std::wstring verText = pkg.preview
                            ? I18n::trwf("common.paren_note", pkg.version, I18n::tr("ui.downloads.java.preview"))
                            : Platform::widen(pkg.version);
                    std::wstring sizeText =
                            pkg.archiveSize > 0 ? DownloadUi::formatBytes(pkg.archiveSize) : std::wstring();
                    std::wstring stText;
                    Gdiplus::ARGB stColor = 0;
                    if (st == JavaDownloads::State::Running) {
                        int pct = static_cast<int>(std::lround(std::clamp(JavaDownloads::progress(pkg.folder), 0.f, 1.f) *
                                                               100.f));
                        stText = I18n::trwf("ui.exui.downloads.status_installing_percent", pct);
                    } else if (isInstalled) {
                        stText = I18n::trw("ui.downloads.status.installed");
                        stColor = ACCENT_DONE;
                    } else if (st == JavaDownloads::State::Failed) {
                        stText = I18n::trw("instances.installer.detail_failed");
                        stColor = DANGER;
                    }
                    rows.push_back({Platform::widen(JavaDownloads::name(pkg)), Platform::widen(pkg.vendor),
                                    std::move(verText), std::move(sizeText), std::move(stText)});
                    rowColors.push_back(stColor);
                }

                visiblePackages = std::move(filtered);
                const bool changed = LiveForm::fill(*list, shownRows, std::move(rows));

                // Sync selection back to previous folder if order changed.
                if (changed && !prevFolder.empty()) {
                    int nextSel = -1;
                    for (int i = 0; i < static_cast<int>(visiblePackages.size()); ++i) {
                        if (visiblePackages[i].folder == prevFolder) {
                            nextSel = i;
                            break;
                        }
                    }
                    list->SetSelectedRow(nextSel);
                }

                // Update vendor icons & status cell colors.
                for (int i = 0; i < static_cast<int>(visiblePackages.size()); ++i) {
                    list->SetCellTextColor(i, 4, rowColors[i]);
                    const std::string iconKey = JavaDownloads::icon(visiblePackages[i]);
                    if (!iconKey.empty()) {
                        auto it = vendorBitmaps.find(iconKey);
                        if (it == vendorBitmaps.end()) {
                            if (auto px = Covers::icon(iconKey, 18, false)) {
                                auto bmp = bitmapFromPixels(*px);
                                vendorBitmaps.emplace(iconKey, bmp);
                                list->SetRowIcon(i, bmp);
                            }
                        } else {
                            list->SetRowIcon(i, it->second);
                        }
                    }
                }

                const bool showRetry = data.status == JavaDownloads::Status::Failed && JavaDownloads::available();
                if (retryBtn->IsVisible() != showRetry) {
                    retryBtn->SetVisible(showRetry);
                    layoutControls();
                }

                if (data.status == JavaDownloads::Status::Failed && !data.error.empty()) {
                    statusLabel->SetTextColor(DANGER);
                    statusLabel->SetCaption(I18n::trwf("ui.downloads.java.load_failed", data.error));
                    statusLabel->SetTooltipText(statusLabel->GetCaption());
                } else if (!JavaDownloads::available() && !data.error.empty()) {
                    statusLabel->SetTextColor(DANGER);
                    statusLabel->SetCaption(Platform::widen(data.error));
                    statusLabel->SetTooltipText(statusLabel->GetCaption());
                } else {
                    statusLabel->SetTextColor(MUTED);
                    updateButtons();
                }
            }

            bool HandleMessage(UINT msg, WPARAM wp, LPARAM, LRESULT& out) override {
                if (msg != WM_KEYDOWN) return false;
                auto* win = GetWindow();
                auto* focused = win ? win->GetFocusedWidget() : nullptr;
                const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                if (ctrl && (wp == 'F' || wp == 'f')) {
                    if (win) win->SetFocusedWidget(searchBox);
                    out = 0;
                    return true;
                }
                if (wp == VK_ESCAPE && focused == searchBox && !searchBox->GetText().empty()) {
                    searchBox->SetText(L"");
                    Refresh();
                    out = 0;
                    return true;
                }
                if (wp == VK_RETURN && focused == list) {
                    installRow(list->GetSelectedRow());
                    out = 0;
                    return true;
                }
                return false;
            }

        protected:
            void OnBoundsChanged() override { layoutControls(); }

        private:
            exui::EditBox* searchBox = nullptr;
            exui::ComboBox* majorCombo = nullptr;
            exui::Button* openFolderBtn = nullptr;
            exui::Button* refreshBtn = nullptr;
            exui::ListView* list = nullptr;
            exui::Label* statusLabel = nullptr;
            exui::Button* retryBtn = nullptr;
            exui::Button* installBtn = nullptr;

            exui::Menu contextMenu;
            std::string menuFolder;

            std::vector<int> majorOptions;
            int selectedMajor = 0;
            std::vector<JavaDownloads::Package> visiblePackages;
            LiveForm::Rows shownRows;
            std::map<std::string, std::shared_ptr<Gdiplus::Bitmap>> vendorBitmaps;

            int openFolderBtnW = 88;
            int refreshBtnW = 82;
            int retryBtnW = 70;
            int installBtnW = 84;

            float measureTextWidth(const std::wstring& text) const {
                exui::Label probe(0, 0, 0, 0, text);
                return exui::widget_detail::UnboundedTextWidth(probe);
            }

            std::string selectedFolder() const {
                int row = list->GetSelectedRow();
                if (row >= 0 && row < static_cast<int>(visiblePackages.size())) {
                    return visiblePackages[row].folder;
                }
                return {};
            }

            void openJavaRoot() const {
                std::filesystem::path dir = JavaDownloads::root();
                std::error_code ec;
                std::filesystem::create_directories(dir, ec);
                Platform::open(dir);
            }

            void installRow(int row) {
                if (row < 0 || row >= static_cast<int>(visiblePackages.size())) return;
                const JavaDownloads::Package& pkg = visiblePackages[row];
                const JavaDownloads::State st = JavaDownloads::state(pkg.folder);
                if (st == JavaDownloads::State::Running || st == JavaDownloads::State::Done ||
                    JavaDownloads::installed(pkg)) {
                    return;
                }
                JavaDownloads::install(pkg);
                Refresh();
            }

            void installByFolder(const std::string& folder) {
                for (int i = 0; i < static_cast<int>(visiblePackages.size()); ++i) {
                    if (visiblePackages[i].folder == folder) {
                        installRow(i);
                        return;
                    }
                }
            }

            void showContextMenu(int row, POINT screenPt) {
                if (row < 0 || row >= static_cast<int>(visiblePackages.size())) return;
                const JavaDownloads::Package& pkg = visiblePackages[row];
                menuFolder = pkg.folder;
                const JavaDownloads::State st = JavaDownloads::state(pkg.folder);
                const bool canInstall = st != JavaDownloads::State::Running && st != JavaDownloads::State::Done &&
                        !JavaDownloads::installed(pkg);
                std::vector<exui::MenuItem> items;
                items.push_back({CMD_INSTALL, I18n::trw("common.install"), canInstall});
                items.push_back({CMD_OPEN_FOLDER, I18n::trw("common.open_folder"), true});
                contextMenu.SetItems(std::move(items));
                if (host.hwnd) contextMenu.Show(host.hwnd(), screenPt);
            }

            void updateButtons() {
                int row = list->GetSelectedRow();
                if (row < 0 || row >= static_cast<int>(visiblePackages.size())) {
                    installBtn->SetCaption(I18n::trw("common.install"));
                    installBtn->SetEnabled(false);
                    if (JavaDownloads::list().status == JavaDownloads::Status::Ready) {
                        statusLabel->SetCaption(L"");
                        statusLabel->SetTooltipText(L"");
                    }
                    return;
                }
                const JavaDownloads::Package& pkg = visiblePackages[row];
                const JavaDownloads::State st = JavaDownloads::state(pkg.folder);
                const bool isInstalled = st == JavaDownloads::State::Done || JavaDownloads::installed(pkg);
                if (st == JavaDownloads::State::Running) {
                    int pct = static_cast<int>(std::lround(std::clamp(JavaDownloads::progress(pkg.folder), 0.f, 1.f) *
                                                           100.f));
                    installBtn->SetCaption(I18n::trw("common.install"));
                    installBtn->SetEnabled(false);
                    statusLabel->SetCaption(I18n::trwf("ui.exui.downloads.status_installing_percent", pct));
                } else if (isInstalled) {
                    installBtn->SetCaption(I18n::trw("ui.downloads.status.installed"));
                    installBtn->SetEnabled(false);
                    statusLabel->SetCaption(Platform::widen(pkg.folder));
                } else {
                    installBtn->SetCaption(I18n::trw("common.install"));
                    installBtn->SetEnabled(true);
                    statusLabel->SetCaption(Platform::widen(pkg.folder));
                }
                statusLabel->SetTooltipText(statusLabel->GetCaption());
            }

            void layoutControls() {
                const int w = GetWidth();
                const int h = GetHeight();
                if (w <= 0 || h <= 0) return;

                constexpr int PAD = 12;
                constexpr int GAP = 6;
                constexpr int TOP_H = 28;
                constexpr int BOT_H = 28;

                // Top bar: [Search (flex)] [Major Combo 136] [Open Folder] [Refresh]
                const int comboW = 136;
                int rightX = w - PAD;
                rightX -= refreshBtnW;
                refreshBtn->SetBounds(rightX, PAD, refreshBtnW, TOP_H);
                rightX -= GAP + openFolderBtnW;
                openFolderBtn->SetBounds(rightX, PAD, openFolderBtnW, TOP_H);
                rightX -= GAP + comboW;
                majorCombo->SetBounds(rightX, PAD, comboW, TOP_H);
                const int searchW = std::max(100, rightX - GAP - PAD);
                searchBox->SetBounds(PAD, PAD + 1, searchW, 26);

                // Main ListView
                const int listTop = PAD + TOP_H + 8;
                const int botY = h - PAD - BOT_H;
                const int listH = std::max(80, botY - 8 - listTop);
                list->SetBounds(PAD, listTop, std::max(120, w - PAD * 2), listH);

                const int avail = std::max(260, w - PAD * 2 - 18);
                const int vendorW = 112;
                const int verW = 132;
                const int sizeW = 80;
                const int statusW = 110;
                const int nameW = std::max(140, avail - vendorW - verW - sizeW - statusW);
                list->SetColumnWidth(0, nameW);
                list->SetColumnWidth(1, vendorW);
                list->SetColumnWidth(2, verW);
                list->SetColumnWidth(3, sizeW);
                list->SetColumnWidth(4, statusW);

                // Bottom bar: [statusLabel (flex)] [Retry (opt)] [Install]
                int bx = w - PAD;
                bx -= installBtnW;
                installBtn->SetBounds(bx, botY, installBtnW, BOT_H);
                if (retryBtn->IsVisible()) {
                    bx -= GAP + retryBtnW;
                    retryBtn->SetBounds(bx, botY, retryBtnW, BOT_H);
                }
                statusLabel->SetBounds(PAD, botY + 1, std::max(40, bx - GAP - PAD), 26);
            }
        };

        // =========================================================================
        // Transfers Queue Panel
        // =========================================================================
        class DownloadTransfersPanelImpl : public DownloadPanel {
        public:
            enum MenuCmd : int { CMD_GO_INSTANCE = 1, CMD_OPEN_FOLDER, CMD_CANCEL, CMD_REMOVE };

            DownloadTransfersPanelImpl() {
                m_paints = false;

                dlStatLabel = &Add<exui::Label>();
                dlStatLabel->SetTextColor(0xD2000000);
                dlStatLabel->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

                readStatLabel = &Add<exui::Label>();
                readStatLabel->SetTextColor(MUTED);
                readStatLabel->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

                writeStatLabel = &Add<exui::Label>();
                writeStatLabel->SetTextColor(MUTED);
                writeStatLabel->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

                clearBtn = &Add<exui::Button>();
                clearBtn->OnClick = [this] {
                    Transfers::clear();
                    Refresh();
                };

                list = &Add<exui::ListView>();
                list->SetSingleSelection(true);
                list->SetRowHeight(28);
                list->InsertColumn(L"", 240);
                list->InsertColumn(L"", 170);
                list->InsertColumn(L"", 220);
                list->OnSelectionChanged = [this](int) { updateActions(); };
                list->OnDoubleClick = [this](int row) { activateRow(row); };
                list->OnRightClick = [this](int row, POINT screenPt) { showContextMenu(row, screenPt); };

                detailLabel = &Add<exui::Label>();
                detailLabel->SetTextColor(MUTED);
                detailLabel->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

                goInstanceBtn = &Add<exui::Button>();
                goInstanceBtn->OnClick = [this] {
                    if (const Transfers::Task* t = selectedTask(); t && isVisitable(*t)) {
                        if (host.openInstanceWorkbench) host.openInstanceWorkbench(t->instance);
                    }
                };

                openFolderBtn = &Add<exui::Button>();
                openFolderBtn->OnClick = [this] {
                    if (const Transfers::Task* t = selectedTask(); t && isOpenable(*t)) {
                        Platform::reveal(t->folder);
                    }
                };

                cancelBtn = &Add<exui::Button>();
                cancelBtn->OnClick = [this] {
                    if (const Transfers::Task* t = selectedTask();
                        t && t->state == Transfers::State::Running && t->cancellable) {
                        Transfers::cancel(t->id);
                        Refresh();
                    }
                };

                removeBtn = &Add<exui::Button>();
                removeBtn->OnClick = [this] {
                    if (const Transfers::Task* t = selectedTask(); t && t->state != Transfers::State::Running) {
                        Transfers::remove(t->id);
                        Refresh();
                    }
                };

                contextMenu.OnCommand = [this](int cmd) { handleMenuCommand(cmd); };

                ApplyLanguage();
            }

            void ApplyLanguage() override {
                clearBtn->SetCaption(I18n::trw("ui.downloads.transfers.clear_completed"));
                goInstanceBtn->SetCaption(I18n::trw("ui.downloads.transfers.go_to_instance"));
                openFolderBtn->SetCaption(I18n::trw("common.open_folder"));
                cancelBtn->SetCaption(I18n::trw("common.cancel"));
                removeBtn->SetCaption(I18n::trw("common.remove"));

                list->SetColumnTitle(0, I18n::trw("common.name"));
                list->SetColumnTitle(1, I18n::trw("ui.exui.downloads.transfers.col_stage"));
                list->SetColumnTitle(2, I18n::trw("ui.exui.downloads.transfers.col_speed"));
                list->SetEmptyText(I18n::trw("ui.downloads.transfers.empty"));

                clearBtnW = DownloadUi::measureBtn(clearBtn, 92);
                goInstanceBtnW = DownloadUi::measureBtn(goInstanceBtn, 82);
                openFolderBtnW = DownloadUi::measureBtn(openFolderBtn, 84);
                cancelBtnW = DownloadUi::measureBtn(cancelBtn, 68);
                removeBtnW = DownloadUi::measureBtn(removeBtn, 68);

                shownRows.clear();
                layoutControls();
            }

            void OnActivated() override { Refresh(); }

            void Refresh() override {
                const std::vector<Transfers::Task>& all = Transfers::list();

                double totalDl = 0.0;
                double totalRead = 0.0;
                double totalWrite = 0.0;
                std::vector<Transfers::Task> running;
                std::vector<Transfers::Task> finished;
                for (const Transfers::Task& t : all) {
                    if (t.state == Transfers::State::Running) {
                        totalDl += t.download.speed;
                        totalRead += t.read.speed;
                        totalWrite += t.write.speed;
                        running.push_back(t);
                    } else {
                        finished.push_back(t);
                    }
                }
                std::reverse(finished.begin(), finished.end());

                dlStatLabel->SetCaption(I18n::trw("ui.exui.downloads.transfers.stat_download") + L"  " +
                                        DownloadUi::formatSpeed(totalDl));
                readStatLabel->SetCaption(I18n::trw("ui.downloads.transfers.stat_read") + L"  " +
                                          DownloadUi::formatSpeed(totalRead));
                writeStatLabel->SetCaption(I18n::trw("ui.downloads.transfers.stat_write") + L"  " +
                                           DownloadUi::formatSpeed(totalWrite));
                clearBtn->SetEnabled(!finished.empty());

                // Remember previously selected task id.
                uint64_t prevId = selectedTaskId();

                std::vector<Transfers::Task> ordered;
                ordered.reserve(running.size() + finished.size());
                for (auto& t : running) ordered.push_back(std::move(t));
                for (auto& t : finished) ordered.push_back(std::move(t));

                LiveForm::Rows rows;
                rows.reserve(ordered.size());
                std::vector<Gdiplus::ARGB> stageColors;
                stageColors.reserve(ordered.size());

                for (const Transfers::Task& t : ordered) {
                    std::wstring stage;
                    std::wstring detail;
                    Gdiplus::ARGB stageColor = 0;

                    if (t.state == Transfers::State::Running) {
                        stage = !t.stage.empty()
                                ? Platform::widen(t.stage)
                                : I18n::trw(t.total > 0 ? I18n::key("common.downloading")
                                                        : I18n::key("common.preparing"));
                        detail = formatRunningProgress(t);
                    } else if (t.state == Transfers::State::Done) {
                        stage = I18n::trw("ui.downloads.transfers.completed");
                        stageColor = ACCENT_DONE;
                        std::wstring elapsed =
                                I18n::trwf("ui.downloads.transfers.elapsed",
                                           Platform::narrow(DownloadUi::formatDuration(t.elapsed())));
                        detail = t.done > 0 ? (DownloadUi::formatBytes(t.done) + L"  " + elapsed) : elapsed;
                    } else if (t.state == Transfers::State::Cancelled) {
                        stage = I18n::trw("common.cancelled");
                        stageColor = MUTED;
                    } else {
                        stage = t.error.empty() ? I18n::trw("instances.installer.detail_failed")
                                                : I18n::trwf("ui.downloads.transfers.failed_reason", t.error);
                        stageColor = DANGER;
                    }

                    rows.push_back({Platform::widen(t.title), std::move(stage), std::move(detail)});
                    stageColors.push_back(stageColor);
                }

                visibleTasks = std::move(ordered);
                const bool changed = LiveForm::fill(*list, shownRows, std::move(rows));

                if (changed && prevId != 0) {
                    int nextSel = -1;
                    for (int i = 0; i < static_cast<int>(visibleTasks.size()); ++i) {
                        if (visibleTasks[i].id == prevId) {
                            nextSel = i;
                            break;
                        }
                    }
                    list->SetSelectedRow(nextSel);
                }

                for (int i = 0; i < static_cast<int>(visibleTasks.size()); ++i) {
                    list->SetCellTextColor(i, 1, stageColors[i]);
                    if (auto bmp = taskIcon(visibleTasks[i])) {
                        list->SetRowIcon(i, bmp);
                    }
                }

                updateActions();
            }

            bool HandleMessage(UINT msg, WPARAM wp, LPARAM, LRESULT& out) override {
                if (msg != WM_KEYDOWN) return false;
                auto* win = GetWindow();
                if (!win || win->GetFocusedWidget() != list) return false;
                if (wp == VK_RETURN) {
                    activateRow(list->GetSelectedRow());
                    out = 0;
                    return true;
                }
                if (wp == VK_DELETE) {
                    if (const Transfers::Task* t = selectedTask(); t && t->state != Transfers::State::Running) {
                        Transfers::remove(t->id);
                        Refresh();
                        out = 0;
                        return true;
                    }
                }
                return false;
            }

        protected:
            void OnBoundsChanged() override { layoutControls(); }

        private:
            exui::Label* dlStatLabel = nullptr;
            exui::Label* readStatLabel = nullptr;
            exui::Label* writeStatLabel = nullptr;
            exui::Button* clearBtn = nullptr;
            exui::ListView* list = nullptr;
            exui::Label* detailLabel = nullptr;
            exui::Button* goInstanceBtn = nullptr;
            exui::Button* openFolderBtn = nullptr;
            exui::Button* cancelBtn = nullptr;
            exui::Button* removeBtn = nullptr;

            exui::Menu contextMenu;
            uint64_t menuTaskId = 0;

            std::vector<Transfers::Task> visibleTasks;
            LiveForm::Rows shownRows;
            std::map<std::string, std::shared_ptr<Gdiplus::Bitmap>> iconCache;

            int clearBtnW = 92;
            int goInstanceBtnW = 82;
            int openFolderBtnW = 84;
            int cancelBtnW = 68;
            int removeBtnW = 68;

            static bool isOpenable(const Transfers::Task& t) {
                std::error_code ec;
                return !t.folder.empty() && std::filesystem::exists(t.folder, ec);
            }

            static bool isVisitable(const Transfers::Task& t) {
                return t.state == Transfers::State::Done && !t.instance.empty() &&
                        Instances::find(t.instance) != nullptr;
            }

            static std::wstring formatRunningProgress(const Transfers::Task& t) {
                std::wstring out;
                auto appendPart = [&](const std::wstring& part) {
                    if (part.empty()) return;
                    if (!out.empty()) out += L"  ";
                    out += part;
                };
                const float p = t.progress();
                if (p >= 0.0f) {
                    appendPart(std::to_wstring(static_cast<int>(std::lround(std::clamp(p, 0.f, 1.f) * 100.f))) + L"%");
                }
                if (t.total > 0) {
                    appendPart(DownloadUi::formatBytes(std::min(t.done, t.total)) + L" / " +
                               DownloadUi::formatBytes(t.total));
                } else if (t.done > 0) {
                    appendPart(DownloadUi::formatBytes(t.done));
                }
                if (t.download.speed > 1.0) {
                    appendPart(DownloadUi::formatSpeed(t.download.speed));
                }
                const double rem = t.remaining();
                if (rem >= 0.0) {
                    appendPart(I18n::trwf("ui.downloads.transfers.remaining",
                                          Platform::narrow(DownloadUi::formatDuration(rem))));
                }
                return out;
            }

            std::shared_ptr<Gdiplus::Bitmap> taskIcon(const Transfers::Task& t) {
                if (!t.icon.empty()) {
                    auto it = iconCache.find(t.icon);
                    if (it != iconCache.end()) return it->second;
                    if (auto bmp = DownloadUi::iconBitmap(t.icon)) {
                        iconCache.emplace(t.icon, bmp);
                        return bmp;
                    }
                }
                std::string coverKey = !t.cover.empty() ? t.cover
                        : !t.minecraft.empty()          ? Covers::keyOf(t.minecraft)
                                                        : std::string();
                if (!coverKey.empty()) {
                    std::string cacheKey = "cover:" + coverKey;
                    auto it = iconCache.find(cacheKey);
                    if (it != iconCache.end()) return it->second;
                    if (auto px = Covers::thumb(coverKey, 24)) {
                        auto bmp = bitmapFromPixels(*px);
                        iconCache.emplace(cacheKey, bmp);
                        return bmp;
                    }
                }
                return nullptr;
            }

            uint64_t selectedTaskId() const {
                int row = list->GetSelectedRow();
                if (row >= 0 && row < static_cast<int>(visibleTasks.size())) return visibleTasks[row].id;
                return 0;
            }

            const Transfers::Task* selectedTask() const {
                int row = list->GetSelectedRow();
                if (row >= 0 && row < static_cast<int>(visibleTasks.size())) return &visibleTasks[row];
                return nullptr;
            }

            const Transfers::Task* findTask(uint64_t id) const {
                for (const auto& t : visibleTasks) {
                    if (t.id == id) return &t;
                }
                return nullptr;
            }

            void activateRow(int row) {
                if (row < 0 || row >= static_cast<int>(visibleTasks.size())) return;
                const Transfers::Task& t = visibleTasks[row];
                if (isVisitable(t) && host.openInstanceWorkbench) {
                    host.openInstanceWorkbench(t.instance);
                } else if (isOpenable(t)) {
                    Platform::reveal(t.folder);
                }
            }

            void showContextMenu(int row, POINT screenPt) {
                if (row < 0 || row >= static_cast<int>(visibleTasks.size())) return;
                const Transfers::Task& t = visibleTasks[row];
                menuTaskId = t.id;
                std::vector<exui::MenuItem> items;
                if (isVisitable(t)) {
                    items.push_back({CMD_GO_INSTANCE, I18n::trw("ui.downloads.transfers.go_to_instance"), true});
                }
                if (isOpenable(t)) {
                    items.push_back({CMD_OPEN_FOLDER, I18n::trw("common.open_containing_folder"), true});
                }
                if (t.state == Transfers::State::Running && t.cancellable) {
                    items.push_back({CMD_CANCEL, I18n::trw("common.cancel"), true});
                }
                if (t.state != Transfers::State::Running) {
                    items.push_back({CMD_REMOVE, I18n::trw("common.remove_from_list"), true});
                }
                if (items.empty()) return;
                contextMenu.SetItems(std::move(items));
                if (host.hwnd) contextMenu.Show(host.hwnd(), screenPt);
            }

            void handleMenuCommand(int cmd) {
                const Transfers::Task* t = findTask(menuTaskId);
                if (!t) return;
                switch (cmd) {
                    case CMD_GO_INSTANCE:
                        if (isVisitable(*t) && host.openInstanceWorkbench) host.openInstanceWorkbench(t->instance);
                        break;
                    case CMD_OPEN_FOLDER:
                        if (isOpenable(*t)) Platform::reveal(t->folder);
                        break;
                    case CMD_CANCEL:
                        if (t->state == Transfers::State::Running && t->cancellable) {
                            Transfers::cancel(t->id);
                            Refresh();
                        }
                        break;
                    case CMD_REMOVE:
                        if (t->state != Transfers::State::Running) {
                            Transfers::remove(t->id);
                            Refresh();
                        }
                        break;
                }
            }

            void updateActions() {
                const Transfers::Task* t = selectedTask();
                goInstanceBtn->SetEnabled(t && isVisitable(*t));
                openFolderBtn->SetEnabled(t && isOpenable(*t));
                cancelBtn->SetEnabled(t && t->state == Transfers::State::Running && t->cancellable);
                removeBtn->SetEnabled(t && t->state != Transfers::State::Running);

                if (!t) {
                    detailLabel->SetTextColor(MUTED);
                    detailLabel->SetCaption(L"");
                    detailLabel->SetTooltipText(L"");
                    return;
                }
                if (t->state == Transfers::State::Failed && !t->error.empty()) {
                    detailLabel->SetTextColor(DANGER);
                    detailLabel->SetCaption(I18n::trwf("ui.downloads.transfers.failed_reason", t->error));
                } else if (!t->folder.empty()) {
                    detailLabel->SetTextColor(MUTED);
                    detailLabel->SetCaption(Platform::widen(Platform::display(t->folder)));
                } else {
                    detailLabel->SetTextColor(MUTED);
                    detailLabel->SetCaption(Platform::widen(t->stage));
                }
                detailLabel->SetTooltipText(detailLabel->GetCaption());
            }

            void layoutControls() {
                const int w = GetWidth();
                const int h = GetHeight();
                if (w <= 0 || h <= 0) return;

                constexpr int PAD = 12;
                constexpr int GAP = 6;
                constexpr int TOP_H = 28;
                constexpr int BOT_H = 28;

                // Top telemetry strip: [Download speed] [Read speed] [Write speed] ... [Clear Completed]
                clearBtn->SetBounds(w - PAD - clearBtnW, PAD, clearBtnW, TOP_H);
                const int statsW = std::max(120, w - PAD * 2 - clearBtnW - GAP);
                const int colW = std::max(80, std::min(165, statsW / 3));
                dlStatLabel->SetBounds(PAD, PAD + 1, colW, 26);
                readStatLabel->SetBounds(PAD + colW + 8, PAD + 1, colW, 26);
                writeStatLabel->SetBounds(PAD + (colW + 8) * 2, PAD + 1, std::max(60, statsW - (colW + 8) * 2), 26);

                // Main ListView
                const int listTop = PAD + TOP_H + 8;
                const int botY = h - PAD - BOT_H;
                const int listH = std::max(80, botY - 8 - listTop);
                list->SetBounds(PAD, listTop, std::max(120, w - PAD * 2), listH);

                const int avail = std::max(260, w - PAD * 2 - 18);
                const int stageW = std::min(200, std::max(130, avail * 26 / 100));
                const int speedW = std::min(260, std::max(160, avail * 34 / 100));
                const int nameW = std::max(140, avail - stageW - speedW);
                list->SetColumnWidth(0, nameW);
                list->SetColumnWidth(1, stageW);
                list->SetColumnWidth(2, speedW);

                // Bottom bar: [detailLabel] [Go Instance] [Open Folder] [Cancel] [Remove]
                int bx = w - PAD;
                bx -= removeBtnW;
                removeBtn->SetBounds(bx, botY, removeBtnW, BOT_H);
                bx -= GAP + cancelBtnW;
                cancelBtn->SetBounds(bx, botY, cancelBtnW, BOT_H);
                bx -= GAP + openFolderBtnW;
                openFolderBtn->SetBounds(bx, botY, openFolderBtnW, BOT_H);
                bx -= GAP + goInstanceBtnW;
                goInstanceBtn->SetBounds(bx, botY, goInstanceBtnW, BOT_H);
                detailLabel->SetBounds(PAD, botY + 1, std::max(40, bx - GAP - PAD), 26);
            }
        };
    } // namespace

    std::shared_ptr<DownloadPanel> createDownloadJavaPanel() {
        return std::make_shared<DownloadJavaPanelImpl>();
    }

    std::shared_ptr<DownloadPanel> createDownloadTransfersPanel() {
        return std::make_shared<DownloadTransfersPanelImpl>();
    }

} // namespace ForgottenMelody
