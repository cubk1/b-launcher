#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/KeyBindCopyWindow.h"
#include "app/instances/Instances.h"
#include "app/launch/GameOptions.h"
#include "app/launch/KeyBinds.h"
#include "app/system/Platform.h"
#include "ui/exui/windows/Dialogs.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ListView.h"

#include <core/base/fs.hpp>
#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>
#include <algorithm>
#include <cmath>
#include <tuple>

namespace ForgottenMelody {
    namespace {
        namespace blb = b_launcher_base;
        std::string pathKey(const std::filesystem::path& path) {
            return blb::to_lower(blb::path_to_utf8(blb::fs::absolute(path).lexically_normal()));
        }

        class KeyBindCopyWindow : public SectionedForm {
        public:
            enum : uint32_t { PAGE = FIRST_CONTROL, SOURCE, TARGETS, RESULT, SELECT_ALL, COPY };
            explicit KeyBindCopyWindow(std::filesystem::path file) : source(std::move(file)) {}
            bool create(HWND parent) {
                Frame frame;
                frame.width = 740;
                frame.height = 520;
                frame.top = 60;
                frame.bottom = 465;
                frame.listWidth = 0;
                frame.resizable = true;
                frame.minWidth = 580;
                frame.minHeight = 380;
                frame.captionMask = exui::CaptionButtonMask::Maximize | exui::CaptionButtonMask::Close;
                frame.done = I18n::trw("common.cancel");
                std::wstring title = I18n::trw("ui.exui.keys.copy.title");
                if (!createFrame(parent, title, L"", {{title, PAGE}}, frame)) return false;
                static constexpr exui::BasicControl controls[] = {
                        {SOURCE, exui::ControlKind::Label},
                        {TARGETS, exui::ControlKind::List},
                        {RESULT, exui::ControlKind::Label},
                        {SELECT_ALL, exui::ControlKind::Button},
                        {COPY, exui::ControlKind::Button},
                };
                AddControls(controls);
                MoveInto(PAGE, {SOURCE, TARGETS, RESULT});
                FindControl(SOURCE)->SetTooltipText(source.wstring());
                Control<exui::Label>(SOURCE).SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                auto& list = Control<exui::ListView>(TARGETS);
                list.SetSingleSelection(false);
                list.InsertColumn(L"", 380);
                list.InsertColumn(L"", 150);
                list.InsertColumn(L"", 125);
                Control<exui::Label>(RESULT).SetMultiline(true);
                Control<exui::Label>(RESULT).SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                built = true;
                applyLanguage();
                showSection(0); startRefreshing(); return true;
            }
        protected:
            void frameResized() override {
                if (built) layoutPage();
            }
            void OnLanguageChanged() override {
                applyLanguage();
                refresh();
            }
            void refresh() override {
                decltype(previousInput) input;
                for (const auto& entry : Instances::list()) {
                    auto file = GameOptions::fileOf(entry);
                    std::string label = entry.info.id;
                    if (!GameOptions::ownFile(entry)) {
                        const auto* directory = Instances::source(entry.source);
                        label = I18n::trf("launch.keys.copy.shared_options", directory ? directory->label : label);
                    }
                    input.emplace_back(std::move(file), std::move(label), entry.info.minecraft_version);
                }
                // File identity checks are needed when the target set changes, and once more before copying.
                if (reloadTargets || input != previousInput) {
                    reloadTargets = false;
                    previousInput = std::move(input);
                    destinations.clear(); targetRows.clear(); targetKeys.clear();
                    for (const KeyBinds::CopyTarget& item : KeyBinds::copyTargets(source)) {
                        targetRows.push_back({Platform::widen(item.label), Platform::widen(item.version), L""});
                        targetKeys.push_back(pathKey(item.file));
                        destinations.push_back({item.file, item.legacy});
                    }
                }
                Rows rows = targetRows;
                auto keys = targetKeys;
                const std::wstring inUse = I18n::trw("ui.exui.keys.copy.in_use");
                for (size_t i = 0; i < destinations.size(); ++i)
                    rows[i][2] = GameOptions::inUse(destinations[i].file) ? inUse : L"";
                bool empty = rows.empty();
                if (empty) { rows.push_back({I18n::trw("ui.exui.keys.copy.empty"), L"", L""}); keys.emplace_back(); }
                auto& list = Control<exui::ListView>(TARGETS);
                fill(list, shown, shownKeys, std::move(rows), std::move(keys));
                auto selected = list.GetSelectedRows();
                bool ready = !selected.empty() && !empty;
                for (int row : selected)
                    ready = ready && row >= 0 && row < (int) destinations.size() && !GameOptions::inUse(destinations[row].file);
                FindControl(SELECT_ALL)->SetEnabled(!empty);
                FindControl(COPY)->SetEnabled(ready);
            }
            void OnSelection(uint32_t id, int index) override {
                if (id == TARGETS) refresh();
                else SectionedForm::OnSelection(id, index);
            }
            void OnAction(uint32_t id) override {
                if (id == SELECT_ALL) {
                    auto& list = Control<exui::ListView>(TARGETS);
                    std::vector<int> all;
                    for (int i = 0; i < (int) destinations.size(); ++i) {
                        if (!GameOptions::inUse(destinations[i].file)) all.push_back(i);
                    }
                    list.SetSelectedRows(all);
                    refresh();
                    return;
                }
                if (id != COPY) { SectionedForm::OnAction(id); return; }
                reloadTargets = true;
                refresh();
                if (!FindControl(COPY)->IsEnabled()) return;
                std::vector<KeyBinds::Target> chosen;
                for (int row : Control<exui::ListView>(TARGETS).GetSelectedRows()) chosen.push_back(destinations[row]);
                std::string error = KeyBinds::copy(source, chosen);
                if (error.empty()) { CloseWindow(); return; }
                UpdateText(RESULT, Platform::widen(error));
                FindControl(RESULT)->SetTooltipText(Platform::widen(error));
            }
        private:
            void layoutPage() {
                auto* page = FindControl(PAGE);
                if (!page) return;
                exui::Layout::Column({cell(SOURCE, 26), cell(TARGETS), cell(RESULT, 48)}, 8)
                        .Apply({15, 10, std::max(160, page->GetWidth() - 30), std::max(120, page->GetHeight() - 20)});
                auto& list = Control<exui::ListView>(TARGETS);
                const int avail = std::max(280, list.GetWidth() - 20);
                const int colVer = std::clamp(avail * 22 / 100, 110, 180);
                const int colStatus = std::clamp(avail * 18 / 100, 100, 160);
                const int colTarget = std::max(140, avail - colVer - colStatus);
                list.SetColumnWidth(0, colTarget);
                list.SetColumnWidth(1, colVer);
                list.SetColumnWidth(2, colStatus);
                const int selectAllWidth = measureButtonWidth(FindControl(SELECT_ALL), 76);
                const int copyWidth = measureButtonWidth(FindControl(COPY), 100);
                setFooterActions({cell(SELECT_ALL, selectAllWidth), exui::Layout::Row({}), cell(COPY, copyWidth)});
            }

            void applyLanguage() {
                std::wstring title = I18n::trw("ui.exui.keys.copy.title");
                retranslateFrame(title, L"", {{title, L""}}, I18n::trw("common.cancel"));
                std::string sourceDisplay =
                        blb::path_to_utf8(source.parent_path().filename()) + "/" + blb::path_to_utf8(source.filename());
                UpdateText(SOURCE, I18n::trwf("ui.exui.keys.copy.source", sourceDisplay));
                UpdateText(SELECT_ALL, I18n::trw("ui.panel.edit.select_all"));
                UpdateText(COPY, I18n::trw("ui.exui.keys.copy.copy_selected"));
                auto& list = Control<exui::ListView>(TARGETS);
                list.SetColumnTitle(0, I18n::trw("ui.exui.keys.copy.col_target"));
                list.SetColumnTitle(1, I18n::trw("common.version"));
                list.SetColumnTitle(2, I18n::trw("common.status"));
                if (built) layoutPage();
                reloadTargets = true;
            }

            std::filesystem::path source;
            Rows shown;
            std::vector<std::string> shownKeys;
            std::vector<KeyBinds::Target> destinations;
            std::vector<std::tuple<std::filesystem::path, std::string, std::string>> previousInput;
            Rows targetRows;
            std::vector<std::string> targetKeys;
            bool reloadTargets = false;
            bool built = false;
        };
    }
    void showCopyKeyBinds(HWND parent, const std::filesystem::path& source) {
        KeyBindCopyWindow window(source);
        if (window.create(parent)) runModal(window);
    }
}
