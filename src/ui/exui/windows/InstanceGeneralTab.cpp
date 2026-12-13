#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/InstanceWorkbenchPanels.h"
#include "app/accounts/Accounts.h"
#include "app/instances/InstanceSettings.h"
#include "app/instances/Instances.h"
#include "app/launch/Game.h"
#include "app/launch/GameOptions.h"
#include "app/launch/LaunchDefaults.h"
#include "app/launch/Patches.h"
#include "app/launch/Placeholders.h"
#include "app/system/Catalog.h"
#include "app/system/Notices.h"
#include "app/system/Platform.h"
#include "ui/exui/Layout.h"
#include "ui/exui/widgets/Button.h"
#include "ui/exui/widgets/CheckRadio.h"
#include "ui/exui/widgets/ComboBox.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/GroupBox.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ListView.h"
#include "ui/exui/widgets/ScrollPanel.h"
#include "ui/exui/windows/Dialogs.h"
#include "ui/exui/windows/GameOptionsPanel.h"

#include <core/auth/yggdrasil.hpp>
#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace ForgottenMelody {

    namespace {
        namespace blb = b_launcher_base;
        using Settings = blb::instance::instance_settings;

        constexpr Gdiplus::ARGB MUTED = 0x96000000;
        constexpr Gdiplus::ARGB WARNING_INK = 0xFFC06000;
        constexpr uint32_t MEMORY_STEP = 256;
        constexpr uint32_t MEMORY_MIN = 512;

        int optionOf(std::span<const InstanceSettings::Choice> options, const std::string& key) {
            for (size_t i = 0; i < options.size(); ++i) {
                if (key == options[i].key) return (int) i;
            }
            return 0;
        }

        std::vector<std::wstring> optionLabels(std::span<const InstanceSettings::Choice> options) {
            std::vector<std::wstring> out;
            out.reserve(options.size());
            for (const auto& opt : options) out.push_back(I18n::trw(opt.label));
            return out;
        }

        int tristate(const std::optional<bool>& value) { return !value ? 0 : *value ? 1 : 2; }

        std::optional<bool> fromTristate(int index) {
            return index == 0 ? std::nullopt : std::optional<bool>(index == 1);
        }

        std::string gigabytes(uint32_t mb, bool unit = true) {
            char text[32];
            std::snprintf(text, sizeof(text), unit ? "%.1f GB" : "%.1f", mb / 1024.0);
            return text;
        }

        std::string accountLabel(const blb::auth::account& account) {
            auto base = [](const blb::auth::account& item) {
                return I18n::trf("common.paren_note", item.name, Accounts::kindOf(item));
            };
            std::string label = base(account);
            const auto& accounts = Accounts::list();
            if (std::count_if(accounts.begin(), accounts.end(), [&](const auto& item) { return base(item) == label; }) >
                1) {
                bool sameServer = std::count_if(accounts.begin(), accounts.end(), [&](const auto& item) {
                                      return base(item) == label && item.server == account.server;
                                  }) > 1;
                if (!account.server.empty()) label += " (" + account.server + ")";
                if (account.server.empty() || sameServer) label += " " + blb::auth::format_uuid(account.uuid);
            }
            return label;
        }

        int measureTextWidth(const exui::Widget& widget, const std::wstring& text) {
            return measureCaptionWidth(&widget, text);
        }

        // Visual RAM bar showing system used RAM (right, gray), allocated RAM (left, blue),
        // and over-available-RAM overlap (amber). Supports dragging to adjust manual allocation.
        class MemoryBar : public exui::Widget {
        public:
            EXUI_WIDGET_TYPE(MemoryBar, exui::Widget)

            MemoryBar() { SetTabStop(true); }

            void SetState(uint32_t total, uint32_t available, uint32_t alloc, bool isAuto) {
                if (dragging) return;
                if (total == totalMb && available == availableMb && alloc == allocationMb && isAuto == automatic) {
                    return;
                }
                totalMb = total;
                availableMb = available;
                allocationMb = alloc;
                automatic = isAuto;
                const uint32_t used = totalMb - std::min(availableMb, totalMb);
                SetTooltipText(I18n::trwf("ui.instances.page.memory_tooltip", gigabytes(used), gigabytes(availableMb)));
                Invalidate();
            }

            std::function<void(uint32_t)> OnDragValue;

            void OnPaint(Gdiplus::Graphics& g) override {
                using namespace Gdiplus;
                const int w = GetWidth(), h = GetHeight();
                if (w < 16 || h < 8) return;
                g.SetSmoothingMode(SmoothingModeAntiAlias);

                const float barX = 6.0f;
                const float barW = std::max(8.0f, (float) (w - 12));
                const float barH = 8.0f;
                const float barY = (h - barH) * 0.5f;
                const float total = (float) std::max(totalMb, 1024u);
                const uint32_t used = totalMb - std::min(availableMb, totalMb);
                const float usedW = barW * std::clamp(used / total, 0.0f, 1.0f);
                const float allocW = barW * std::clamp(allocationMb / total, 0.0f, 1.0f);
                const float usedX = barX + barW - usedW;

                exui::FillRoundedRect(g, {barX, barY, barW, barH}, 3.0f, 0xFFDCE4EA);
                if (usedW > 0.5f) {
                    exui::FillRoundedRect(g, {usedX, barY, usedW, barH}, 3.0f, 0xFF9BA7B0);
                }
                if (allocW > 0.5f) {
                    const ARGB allocColor = automatic ? 0x993585C6 : 0xFF287AC0;
                    exui::FillRoundedRect(g, {barX, barY, std::max(barH, allocW), barH}, 3.0f, allocColor);
                    const float allocEnd = barX + allocW;
                    if (usedW > 0.5f && allocEnd > usedX + 0.5f) {
                        const float overlapStart = std::max(barX, usedX);
                        const ARGB warnColor = automatic ? 0xB8E08A00 : 0xFFE08000;
                        exui::FillRoundedRect(g, {overlapStart, barY, allocEnd - overlapStart, barH}, 2.0f, warnColor);
                    }
                }
                exui::DrawRoundedRect(g, {barX, barY, barW, barH}, 3.0f, 0x50000000);

                if (!automatic || dragging || hovered || IsTabFocused()) {
                    const float cx = std::clamp(barX + allocW, barX, barX + barW);
                    const float cy = barY + barH * 0.5f;
                    const float r = dragging ? 6.0f : 5.0f;
                    SolidBrush knobFill{Color(0xFFFFFFFF)};
                    Pen knobPen{Color(dragging ? 0xFF1F6BB0 : 0xFF3A7CB5), 1.5f};
                    g.FillEllipse(&knobFill, cx - r, cy - r, r * 2.0f, r * 2.0f);
                    g.DrawEllipse(&knobPen, cx - r, cy - r, r * 2.0f, r * 2.0f);
                }
            }

            bool OnMouseMove(int x, int, UINT) override {
                SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32649)));
                if (!hovered) {
                    hovered = true;
                    Invalidate();
                }
                if (dragging) updateFromX(x);
                return true;
            }

            void OnMouseLeave() override {
                if (hovered) {
                    hovered = false;
                    Invalidate();
                }
            }

            bool OnMouseDown(int x, int, UINT button) override {
                if (button != VK_LBUTTON || !IsEnabled()) return false;
                dragging = true;
                updateFromX(x);
                Invalidate();
                return true;
            }

            bool OnMouseUp(int, int, UINT button) override {
                if (button != VK_LBUTTON || !dragging) return false;
                dragging = false;
                Invalidate();
                return true;
            }

            void OnMouseCancel() override {
                if (dragging) {
                    dragging = false;
                    Invalidate();
                }
            }

            bool OnKeyDown(UINT vk, UINT) override {
                if (!IsEnabled()) return false;
                int delta = 0;
                if (vk == VK_LEFT || vk == VK_DOWN) delta = -(int) MEMORY_STEP;
                else if (vk == VK_RIGHT || vk == VK_UP) delta = (int) MEMORY_STEP;
                else if (vk == VK_PRIOR) delta = -(int) (MEMORY_STEP * 4);
                else if (vk == VK_NEXT) delta = (int) (MEMORY_STEP * 4);
                else return false;
                const uint32_t top = std::max(MEMORY_MIN, totalMb / MEMORY_STEP * MEMORY_STEP);
                const int raw = (int) allocationMb + delta;
                const uint32_t next = (uint32_t) std::clamp(raw, (int) MEMORY_MIN, (int) top);
                if (next != allocationMb || automatic) {
                    allocationMb = next;
                    automatic = false;
                    Invalidate();
                    if (OnDragValue) OnDragValue(next);
                }
                return true;
            }

        private:
            void updateFromX(int x) {
                const float barX = 6.0f;
                const float barW = std::max(8.0f, (float) (GetWidth() - 12));
                const float total = (float) std::max(totalMb, 1024u);
                const uint32_t top = std::max(MEMORY_MIN, totalMb / MEMORY_STEP * MEMORY_STEP);
                const float frac = std::clamp((x - barX) / barW, 0.0f, 1.0f);
                uint32_t val = (uint32_t) std::lround(frac * total / MEMORY_STEP) * MEMORY_STEP;
                val = std::clamp(val, MEMORY_MIN, top);
                if (val != allocationMb || automatic) {
                    allocationMb = val;
                    automatic = false;
                    Invalidate();
                    if (OnDragValue) OnDragValue(val);
                }
            }

            uint32_t totalMb = 8192;
            uint32_t availableMb = 4096;
            uint32_t allocationMb = 2048;
            bool automatic = true;
            bool hovered = false;
            bool dragging = false;
        };

        class PlaceholdersDialog : public LiveForm {
        public:
            enum : uint32_t { NOTE = 1, LIST, COPY_BTN, COPY_ALIAS_BTN, CLOSE_BTN };

            explicit PlaceholdersDialog(std::string instanceKey) : key(std::move(instanceKey)) {}

            bool create(HWND parent) {
                constexpr int width = 720;
                constexpr int height = 470;
                SetResizable(true, 560, 380);
                if (!createDialog(*this, parent, I18n::trw("ui.instances.placeholders.title"), width, height,
                                  exui::CaptionButtonMask::Title | exui::CaptionButtonMask::Maximize |
                                          exui::CaptionButtonMask::Close)) {
                    return false;
                }
                static constexpr exui::BasicControl controls[] = {
                        {NOTE, exui::ControlKind::Label},
                        {LIST, exui::ControlKind::List},
                        {COPY_BTN, exui::ControlKind::Button},
                        {COPY_ALIAS_BTN, exui::ControlKind::Button},
                        {CLOSE_BTN, exui::ControlKind::Button},
                };
                AddControls(controls);
                FindControl(COPY_ALIAS_BTN)->SetVisible(false);
                auto& note = Control<exui::Label>(NOTE);
                note.SetMultiline(true);
                note.SetTextColor(MUTED);
                auto& list = Control<exui::ListView>(LIST);
                list.SetSingleSelection(true);
                list.SetRowHeight(26);
                list.SetThemeColor(skinBaseColor(exui::Skin::DialogBackground));
                list.InsertColumn(L"", 92);
                list.InsertColumn(L"", 196);
                list.InsertColumn(L"", 156);
                list.InsertColumn(L"", 220);
                list.OnSelectionChanged = [this](int row) {
                    updateSelectionButtons(row);
                    layout();
                };
                list.OnDoubleClick = [this](int row) { copyRow(row, false); };
                SetEscapeCloses(true);
                applyLanguage();
                populate(true);
                updateMetrics();
                layout();
                startRefreshing();
                return true;
            }

        protected:
            void OnResized() override {
                LiveForm::OnResized();
                layout();
            }

            void OnLanguageChanged() override {
                applyLanguage();
                populate(true);
                updateMetrics();
                layout();
                InvalidateBackground();
            }

            void refresh() override {
                const auto now = std::chrono::steady_clock::now();
                if (now < nextRefresh) return;
                nextRefresh = now + std::chrono::seconds(1);
                populate(false);
            }

            void OnAction(uint32_t id) override {
                if (id == CLOSE_BTN) {
                    CloseWindow();
                } else if (id == COPY_BTN) {
                    copyRow(Control<exui::ListView>(LIST).GetSelectedRow(), false);
                } else if (id == COPY_ALIAS_BTN) {
                    copyRow(Control<exui::ListView>(LIST).GetSelectedRow(), true);
                }
            }

        private:
            std::string key;
            std::vector<Placeholders::Item> items;
            std::vector<std::wstring> shownValues;
            std::vector<bool> shownMuted;
            std::chrono::steady_clock::time_point nextRefresh{};
            int cachedGroupW = 72;
            int cachedTagW = 140;
            int cachedCopyW = 96;
            int cachedAliasW = 0;
            int cachedCloseW = 76;
            int cachedNoteW = -1;
            int cachedNoteH = 20;

            void copyRow(int row, bool alias) {
                if (row < 0 || row >= (int) items.size()) return;
                const Placeholders::Item& item = items[(size_t) row];
                const char* raw = alias ? item.alias : item.tag;
                if (raw == nullptr || raw[0] == '\0') return;
                std::string tag = raw;
                if (Platform::setClipboardText(tag)) {
                    Notices::add(Notices::Kind::Info, I18n::trf("ui.instances.placeholders.copied", tag), 1800);
                }
            }

            void updateSelectionButtons(int row) {
                const bool valid = row >= 0 && row < (int) items.size();
                if (auto* btn = FindControl(COPY_BTN)) {
                    btn->SetEnabled(valid);
                }
                if (auto* aliasBtn = FindControl(COPY_ALIAS_BTN)) {
                    const bool hasAlias = valid && items[(size_t) row].alias != nullptr &&
                            items[(size_t) row].alias[0] != '\0';
                    aliasBtn->SetVisible(hasAlias);
                    if (hasAlias) {
                        UpdateText(COPY_ALIAS_BTN,
                                   I18n::trwf("ui.instances.placeholders.click_copy", items[(size_t) row].alias));
                        cachedAliasW = measureButtonWidth(aliasBtn, 110);
                    } else {
                        cachedAliasW = 0;
                    }
                }
            }

            void applyLanguage() {
                SetTitle(I18n::trw("ui.instances.placeholders.title"));
                UpdateText(NOTE, I18n::trw("ui.instances.placeholders.intro"));
                UpdateText(COPY_BTN, I18n::trw("ui.instances.placeholders.copy_tag"));
                UpdateText(CLOSE_BTN, I18n::trw("common.close_action"));
                auto& list = Control<exui::ListView>(LIST);
                list.SetColumnTitle(0, I18n::trw("ui.instances.placeholders.col_group"));
                list.SetColumnTitle(1, I18n::trw("ui.instances.placeholders.col_tag"));
                list.SetColumnTitle(2, I18n::trw("ui.instances.placeholders.col_desc"));
                list.SetColumnTitle(3, I18n::trw("ui.instances.placeholders.col_value"));
                cachedNoteW = -1;
            }

            void populate(bool rebuildAll) {
                const Instances::Entry* entry = Instances::find(key);
                if (!entry) return;
                std::vector<Placeholders::Item> next = Placeholders::preview(*entry);
                auto& list = Control<exui::ListView>(LIST);
                if (!rebuildAll && next.size() == items.size() && next.size() == shownValues.size()) {
                    for (size_t i = 0; i < next.size(); ++i) {
                        Placeholders::DisplayValue display = Placeholders::displayValue(next[i]);
                        std::wstring wide = Platform::widen(display.text);
                        if (wide != shownValues[i]) {
                            list.SetCellText((int) i, 3, wide);
                            shownValues[i] = std::move(wide);
                        }
                        if (display.muted != shownMuted[i]) {
                            list.SetCellTextColor((int) i, 3, display.muted ? MUTED : 0);
                            shownMuted[i] = display.muted;
                        }
                    }
                    items = std::move(next);
                    return;
                }
                int prev = list.GetSelectedRow();
                list.ClearRows();
                items = std::move(next);
                shownValues.clear();
                shownMuted.clear();
                shownValues.reserve(items.size());
                shownMuted.reserve(items.size());
                for (const Placeholders::Item& item : items) {
                    Placeholders::DisplayValue display = Placeholders::displayValue(item);
                    std::wstring wide = Platform::widen(display.text);
                    int row = list.InsertRow({I18n::trw(Placeholders::groupTitle(item.group)),
                                              Platform::widen(Placeholders::displayTag(item)),
                                              I18n::trw(item.description), wide});
                    if (display.muted) {
                        list.SetCellTextColor(row, 3, MUTED);
                    }
                    shownValues.push_back(std::move(wide));
                    shownMuted.push_back(display.muted);
                }
                if (!items.empty()) {
                    list.SetSelectedRow(prev >= 0 && prev < (int) items.size() ? prev : 0);
                }
                updateSelectionButtons(list.GetSelectedRow());
                nextRefresh = std::chrono::steady_clock::now() + std::chrono::seconds(1);
            }

            void updateMetrics() {
                auto& list = Control<exui::ListView>(LIST);
                int groupW = measureTextWidth(list, I18n::trw("ui.instances.placeholders.col_group"));
                int tagW = measureTextWidth(list, I18n::trw("ui.instances.placeholders.col_tag"));
                for (const Placeholders::Item& item : items) {
                    groupW = std::max(groupW,
                                      measureTextWidth(list, I18n::trw(Placeholders::groupTitle(item.group))));
                    tagW = std::max(tagW, measureTextWidth(list, Platform::widen(Placeholders::displayTag(item))));
                }
                cachedGroupW = groupW + 24;
                cachedTagW = tagW + 24;
                cachedCopyW = measureButtonWidth(FindControl(COPY_BTN), 96);
                cachedCloseW = measureButtonWidth(FindControl(CLOSE_BTN), 76);
                cachedNoteW = -1;
            }

            void layout() {
                constexpr int pad = 15;
                constexpr int top = 38;
                constexpr int btnH = 30;
                const int w = GetWidth();
                const int h = GetHeight();
                const int innerW = std::max(160, w - pad * 2);
                if (innerW != cachedNoteW) {
                    cachedNoteW = innerW;
                    cachedNoteH = std::max(20, measureWrappedHeight(Text(NOTE), innerW));
                }
                if (auto* note = FindControl(NOTE)) {
                    note->SetBounds(pad, top, innerW, cachedNoteH);
                }
                const int btnY = h - pad - btnH;
                const int listY = top + cachedNoteH + 8;
                const int listH = std::max(100, btnY - listY - 10);
                if (auto* listWidget = FindControl(LIST)) {
                    listWidget->SetBounds(pad, listY, innerW, listH);
                    auto& list = Control<exui::ListView>(LIST);
                    const int col0 = std::clamp(cachedGroupW, 72, std::max(72, innerW * 20 / 100));
                    const int col1 = std::clamp(cachedTagW, 140, std::max(140, innerW * 35 / 100));
                    const int remain = std::max(200, innerW - col0 - col1 - 20);
                    const int col2 = std::clamp(remain * 46 / 100, 120, std::max(120, remain - 120));
                    const int col3 = std::max(120, remain - col2);
                    list.SetColumnWidth(0, col0);
                    list.SetColumnWidth(1, col1);
                    list.SetColumnWidth(2, col2);
                    list.SetColumnWidth(3, col3);
                }
                if (auto* copy = FindControl(COPY_BTN)) {
                    copy->SetBounds(pad, btnY, cachedCopyW, btnH);
                }
                if (auto* close = FindControl(CLOSE_BTN)) {
                    close->SetBounds(w - pad - cachedCloseW, btnY, cachedCloseW, btnH);
                }
                if (auto* aliasBtn = FindControl(COPY_ALIAS_BTN); aliasBtn && aliasBtn->IsVisible()) {
                    const int aliasX = pad + cachedCopyW + 8;
                    const int maxAliasW = std::max(80, w - pad - cachedCloseW - 8 - aliasX);
                    aliasBtn->SetBounds(aliasX, btnY, std::min(cachedAliasW, maxAliasW), btnH);
                }
            }
        };

        class InstanceGeneralTab : public WorkbenchTab {
        public:
            InstanceGeneralTab() {
                m_paints = false;
                scroll = &Add<exui::ScrollPanel>(0, 0, 100, 100);
                auto& content = scroll->GetContent();

                auto addGroup = [&](exui::GroupBox*& out) { out = &content.Add<exui::GroupBox>(); };
                auto addLabel = [&](exui::Label*& out, std::wstring text = {}) {
                    out = &content.Add<exui::Label>(0, 0, 0, 0, std::move(text));
                };
                auto addCombo = [&](exui::ComboBox*& out) { out = &content.Add<exui::ComboBox>(); };
                auto addEdit = [&](exui::EditBox*& out) { out = &content.Add<exui::EditBox>(); };
                auto addCheck = [&](exui::CheckBox*& out) { out = &content.Add<exui::CheckBox>(); };
                auto addButton = [&](exui::Button*& out) { out = &content.Add<exui::Button>(); };

                // Game group
                addGroup(gameGroup);
                addLabel(dirLabel); addCombo(dirCombo);
                addLabel(javaLabel, L"Java"); addCombo(javaCombo);
                addLabel(visLabel); addCombo(visCombo);
                addLabel(prioLabel); addCombo(prioCombo);
                addLabel(logsLabel); addCombo(logsCombo);
                addLabel(patchLabel); addCombo(patchCombo);
                addLabel(optionsLabel); addEdit(optionsEdit); addButton(optionsPresetBtn);
                addLabel(customInfoLabel); addEdit(customInfoEdit); addButton(customInfoPlaceholdersBtn);
                addLabel(folderLabel); addButton(openGameDirBtn); addButton(openVerDirBtn);

                // Game options group
                addGroup(gameOptionsGroup);
                gameOptions = &content.Add<GameOptionsPanel>();

                // Memory group
                addGroup(memGroup);
                addCheck(autoMemCheck);
                addLabel(memStatusLabel);
                memStatusLabel->SetAlignment(Gdiplus::StringAlignmentFar, Gdiplus::StringAlignmentCenter);
                memStatusLabel->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                addLabel(maxMemLabel);
                addEdit(maxMemEdit);
                maxMemEdit->SetInputMode(exui::EditInputMode::Digits);
                addLabel(maxMemUnit, L"MB");
                memBar = &content.Add<MemoryBar>();

                // Window group
                addGroup(windowGroup);
                addLabel(sizeLabel);
                addEdit(widthEdit); widthEdit->SetInputMode(exui::EditInputMode::Digits);
                addLabel(timesLabel, L"×");
                timesLabel->SetAlignment(Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter);
                addEdit(heightEdit); heightEdit->SetInputMode(exui::EditInputMode::Digits);
                addLabel(sizeHintLabel);
                sizeHintLabel->SetTextColor(MUTED);
                sizeHintLabel->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                addCheck(fullscreenCheck);
                addLabel(windowTitleLabel); addEdit(windowTitleEdit); addButton(windowPlaceholdersBtn);

                // Account & server group
                addGroup(serverGroup);
                addLabel(loginLabel); addCombo(loginCombo);
                addLabel(accountLabelW); addCombo(accountCombo);
                addLabel(authLabel); addEdit(authEdit); addButton(authPresetBtn);
                addLabel(joinLabel); addEdit(joinEdit);

                // Notes group
                addGroup(otherGroup);
                addLabel(notesLabel);
                addEdit(notesEdit);
                notesEdit->SetMultiline(true);
                notesEdit->SetWordWrap(true);

                // Commands group
                addGroup(commandsGroup);
                addLabel(gameArgsLabel); addEdit(gameArgsEdit);
                addLabel(preLaunchLabel); addEdit(preLaunchEdit); addButton(preLaunchPickBtn);
                addLabel(wrapperLabel); addEdit(wrapperEdit); addButton(wrapperPickBtn);
                addLabel(postExitLabel); addEdit(postExitEdit); addButton(postExitPickBtn);
                addLabel(placeholdersHintLabel);
                placeholdersHintLabel->SetTextColor(MUTED);
                placeholdersHintLabel->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                addButton(placeholdersBtn);

                // JVM group
                addGroup(jvmGroup);
                addLabel(jvmLabel); addEdit(jvmEdit);
                addLabel(mainClassLabel); addEdit(mainClassEdit);
                addLabel(minMemLabel);
                addEdit(minMemEdit); minMemEdit->SetInputMode(exui::EditInputMode::Digits);
                addLabel(minMemUnit, L"MB");
                addLabel(envLabel); addEdit(envEdit);

                // Compatibility group
                addGroup(compatGroup);
                addCheck(noDefaultJvmCheck);
                addCheck(noIntegrityCheck);

                wireEvents();
                ApplyLanguage();
            }

            void SetInstance(const std::string& instanceKey) override {
                if (key == instanceKey && loadedRevision != 0) return;
                key = instanceKey;
                loadedRevision = 0;
                shownJavas.clear();
                shownAccounts.clear();
                if (const Instances::Entry* entry = Instances::find(key)) {
                    populate(*entry);
                }
            }

            void Refresh() override {
                const Instances::Entry* entry = Instances::find(key);
                if (!entry) return;
                if (entry->settingsRevision != loadedRevision) {
                    populate(*entry);
                }
                const Settings& settings = entry->info.settings;
                const bool automatic = settings.max_memory_mb == 0;
                maxMemEdit->SetEnabled(!automatic);

                const bool patchOn = Patches::enabled(settings.patch);
                optionsEdit->SetEnabled(patchOn);
                const std::string named = InstanceSettings::versionOptionsFile(entry->info.minecraft_version);
                optionsPresetBtn->SetEnabled(patchOn && !named.empty());
                std::string globalTitle = patchOn ? Patches::value("window.title") : std::string();
                std::wstring titlePlaceholder = globalTitle.empty() ? I18n::trw("ui.settings.game.patch.unchanged")
                                                                    : Platform::widen(globalTitle);
                windowTitleEdit->SetPlaceholder(titlePlaceholder);

                // Live memory readout (throttled to 1s)
                auto now = std::chrono::steady_clock::now();
                if (now >= nextMemRead) {
                    nextMemRead = now + std::chrono::seconds(1);
                    cachedMem = Platform::memory();
                }
                const uint32_t autoMb = InstanceSettings::automaticMemory(cachedMem.totalMb);
                const uint32_t allocMb = automatic ? autoMb : settings.max_memory_mb;
                const uint32_t usedMb = cachedMem.totalMb - std::min(cachedMem.availableMb, cachedMem.totalMb);
                const bool running = Game::state(key) != Game::State::Idle;
                std::wstring memText;
                Gdiplus::ARGB memColor = MUTED;
                if (!running && allocMb > cachedMem.availableMb) {
                    memText = I18n::trwf("ui.instances.page.memory_exceeds_available",
                                         gigabytes(allocMb - cachedMem.availableMb));
                    memColor = WARNING_INK;
                } else {
                    memText = I18n::trwf("ui.instances.page.memory_used", gigabytes(usedMb, false),
                                         gigabytes(cachedMem.totalMb));
                }
                if (memStatusLabel->GetCaption() != memText) memStatusLabel->SetCaption(memText);
                if (memStatusLabel->GetTextColor() != memColor) memStatusLabel->SetTextColor(memColor);
                memStatusLabel->SetTooltipText(memText);
                memBar->SetState(cachedMem.totalMb, cachedMem.availableMb, allocMb, automatic);

                // Auth server row visibility & dynamic labels
                const bool server = settings.login == "yggdrasil" || settings.login == "nide8";
                const bool nide8 = settings.login == "nide8";
                const std::wstring authCaption = I18n::trw(
                        nide8 ? I18n::key("ui.accounts.login.server_id") : I18n::key("ui.instances.page.auth_server"));
                if (authLabel->GetCaption() != authCaption) authLabel->SetCaption(authCaption);
                const std::wstring presetCaption = I18n::trw(
                        nide8 ? I18n::key("ui.accounts.login.nide8_admin") : I18n::key("ui.instances.page.use_littleskin"));
                if (authPresetBtn->GetCaption() != presetCaption) authPresetBtn->SetCaption(presetCaption);
                authEdit->SetPlaceholder(I18n::trw(nide8 ? I18n::key("ui.instances.page.nide8_id_hint")
                                                         : I18n::key("ui.instances.page.yggdrasil_url_hint")));

                // Embedded GameOptionsPanel
                const bool own = GameOptions::ownFile(*entry);
                gameOptions->SetVisible(own);
                gameOptions->SetFile(own ? GameOptions::fileOf(*entry) : std::filesystem::path());
                gameOptions->Refresh();
                const int optH = own ? gameOptions->PreferredHeight() : 0;

                // Refresh Java & Account lists if catalog or accounts changed
                if (javaLabels() != shownJavas) fillJava(settings);
                refreshAccounts(settings);

                if (!laidOut || server != withServer || optH != optionsHeight) {
                    optionsHeight = optH;
                    layoutContent(server);
                }
            }

            void ApplyLanguage() override {
                gameGroup->SetCaption(I18n::trw("ui.instances.page.section_game"));
                dirLabel->SetCaption(I18n::trw("ui.instances.page.game_dir"));
                visLabel->SetCaption(I18n::trw("ui.instances.page.launcher_visibility"));
                prioLabel->SetCaption(I18n::trw("ui.instances.page.process_priority"));
                logsLabel->SetCaption(I18n::trw("ui.instances.page.show_game_log"));
                patchLabel->SetCaption(I18n::trw("ui.instances.page.launcher_patch"));
                optionsLabel->SetCaption(I18n::trw("ui.instances.page.options_file"));
                optionsEdit->SetPlaceholder(L"options.txt");
                optionsPresetBtn->SetCaption(I18n::trw("ui.instances.page.name_by_version"));
                customInfoLabel->SetCaption(I18n::trw("ui.instances.page.custom_info"));
                customInfoEdit->SetPlaceholder(I18n::trw("ui.instances.page.custom_info_hint"));
                customInfoPlaceholdersBtn->SetCaption(I18n::trw("ui.instances.placeholders.title"));
                folderLabel->SetCaption(I18n::trw("ui.exui.workbench.general.folders_row"));
                openGameDirBtn->SetCaption(I18n::trw("ui.shell.instance.open_game_dir"));
                openVerDirBtn->SetCaption(I18n::trw("ui.instances.page.menu_open_version_dir"));

                gameOptionsGroup->SetCaption(I18n::trw("ui.instances.page.section_game_options"));
                gameOptions->applyLanguage();

                memGroup->SetCaption(I18n::trw("launch.crash.detail.memory"));
                autoMemCheck->SetCaption(I18n::trw("ui.instances.page.auto_memory"));
                maxMemLabel->SetCaption(I18n::trw("ui.instances.page.max_memory"));

                windowGroup->SetCaption(I18n::trw("system.features.section_window"));
                sizeLabel->SetCaption(I18n::trw("ui.instances.page.window_size"));
                widthEdit->SetPlaceholder(I18n::trw("common.default_label"));
                heightEdit->SetPlaceholder(I18n::trw("common.default_label"));
                sizeHintLabel->SetCaption(I18n::trw("ui.exui.version.window_size_hint"));
                fullscreenCheck->SetCaption(I18n::trw("ui.instances.page.fullscreen"));
                windowTitleLabel->SetCaption(I18n::trw("ui.settings.builder.window_title"));
                windowTitleEdit->SetPlaceholder(I18n::trw("ui.settings.game.patch.unchanged"));
                windowPlaceholdersBtn->SetCaption(I18n::trw("ui.instances.placeholders.title"));

                serverGroup->SetCaption(I18n::trw("ui.settings.server.tab_server"));
                loginLabel->SetCaption(I18n::trw("ui.instances.page.login_method"));
                accountLabelW->SetCaption(I18n::trw("ui.instances.page.launch_account"));
                joinLabel->SetCaption(I18n::trw("ui.instances.page.auto_join_server"));
                joinEdit->SetPlaceholder(I18n::trw("ui.multiplayer.server_address"));

                otherGroup->SetCaption(I18n::trw("launch.keys.group.other"));
                notesLabel->SetCaption(I18n::trw("ui.instances.page.notes"));
                notesEdit->SetPlaceholder(I18n::trw("common.none"));

                commandsGroup->SetCaption(I18n::trw("ui.instances.page.section_commands"));
                gameArgsLabel->SetCaption(I18n::trw("ui.instances.page.game_args"));
                preLaunchLabel->SetCaption(I18n::trw("ui.settings.game.launch.pre_launch"));
                wrapperLabel->SetCaption(I18n::trw("ui.instances.page.wrapper"));
                postExitLabel->SetCaption(I18n::trw("ui.instances.page.post_exit"));
                const std::wstring browse = I18n::trw("common.browse");
                preLaunchPickBtn->SetCaption(browse);
                wrapperPickBtn->SetCaption(browse);
                postExitPickBtn->SetCaption(browse);
                placeholdersHintLabel->SetCaption(I18n::trw("ui.instances.placeholders.exui_hint"));
                placeholdersBtn->SetCaption(I18n::trw("ui.instances.placeholders.title"));

                jvmGroup->SetCaption(I18n::trw("ui.instances.page.section_jvm"));
                jvmLabel->SetCaption(I18n::trw("ui.instances.page.jvm_args"));
                mainClassLabel->SetCaption(I18n::trw("ui.instances.page.main_class"));
                minMemLabel->SetCaption(I18n::trw("ui.instances.page.min_memory"));
                envLabel->SetCaption(I18n::trw("ui.instances.page.env_vars"));

                compatGroup->SetCaption(I18n::trw("ui.downloads.project.compatibility"));
                noDefaultJvmCheck->SetCaption(I18n::trw("ui.instances.page.no_default_jvm_args"));
                noIntegrityCheck->SetCaption(I18n::trw("ui.instances.page.skip_integrity"));

                if (const Instances::Entry* entry = Instances::find(key)) {
                    fillCombos(*entry);
                }
                updateMetrics();
                laidOut = false;
            }

        protected:
            void OnBoundsChanged() override {
                if (scroll) {
                    scroll->SetBounds(0, 0, GetWidth(), GetHeight());
                }
            }

        private:
            std::string key;
            uint64_t loadedRevision = 0;
            bool suppressEdit = false;
            bool laidOut = false;
            bool withServer = false;
            int optionsHeight = 0;
            int labelWidth = 104;
            int presetWidth = 128;
            int optPresetWidth = 104;
            int browseWidth = 64;
            int placeholdersWidth = 96;

            Platform::Memory cachedMem = Platform::memory();
            std::chrono::steady_clock::time_point nextMemRead{};

            std::vector<std::filesystem::path> javaPaths;
            std::vector<std::wstring> shownJavas;
            std::vector<std::string> accountKeys;
            std::vector<std::wstring> shownAccounts;

            exui::ScrollPanel* scroll = nullptr;
            exui::GroupBox *gameGroup = nullptr, *gameOptionsGroup = nullptr, *memGroup = nullptr,
                           *windowGroup = nullptr, *serverGroup = nullptr, *otherGroup = nullptr,
                           *commandsGroup = nullptr, *jvmGroup = nullptr, *compatGroup = nullptr;
            exui::Label *dirLabel = nullptr, *javaLabel = nullptr, *visLabel = nullptr, *prioLabel = nullptr,
                        *logsLabel = nullptr, *patchLabel = nullptr, *optionsLabel = nullptr,
                        *customInfoLabel = nullptr, *folderLabel = nullptr, *memStatusLabel = nullptr,
                        *maxMemLabel = nullptr, *maxMemUnit = nullptr, *sizeLabel = nullptr, *timesLabel = nullptr,
                        *sizeHintLabel = nullptr, *windowTitleLabel = nullptr, *loginLabel = nullptr,
                        *accountLabelW = nullptr, *authLabel = nullptr, *joinLabel = nullptr, *notesLabel = nullptr,
                        *gameArgsLabel = nullptr, *preLaunchLabel = nullptr, *wrapperLabel = nullptr,
                        *postExitLabel = nullptr, *placeholdersHintLabel = nullptr, *jvmLabel = nullptr,
                        *mainClassLabel = nullptr, *minMemLabel = nullptr, *minMemUnit = nullptr, *envLabel = nullptr;
            exui::ComboBox *dirCombo = nullptr, *javaCombo = nullptr, *visCombo = nullptr, *prioCombo = nullptr,
                           *logsCombo = nullptr, *patchCombo = nullptr, *loginCombo = nullptr, *accountCombo = nullptr;
            exui::EditBox *optionsEdit = nullptr, *customInfoEdit = nullptr, *maxMemEdit = nullptr,
                          *widthEdit = nullptr, *heightEdit = nullptr, *windowTitleEdit = nullptr, *authEdit = nullptr,
                          *joinEdit = nullptr, *notesEdit = nullptr, *gameArgsEdit = nullptr,
                          *preLaunchEdit = nullptr, *wrapperEdit = nullptr, *postExitEdit = nullptr, *jvmEdit = nullptr,
                          *mainClassEdit = nullptr, *minMemEdit = nullptr, *envEdit = nullptr;
            exui::Button *optionsPresetBtn = nullptr, *customInfoPlaceholdersBtn = nullptr, *openGameDirBtn = nullptr,
                         *openVerDirBtn = nullptr, *windowPlaceholdersBtn = nullptr, *authPresetBtn = nullptr,
                         *preLaunchPickBtn = nullptr, *wrapperPickBtn = nullptr, *postExitPickBtn = nullptr,
                         *placeholdersBtn = nullptr;
            exui::CheckBox *autoMemCheck = nullptr, *fullscreenCheck = nullptr, *noDefaultJvmCheck = nullptr,
                           *noIntegrityCheck = nullptr;
            GameOptionsPanel* gameOptions = nullptr;
            MemoryBar* memBar = nullptr;

            void edit(const std::function<void(Settings&)>& fn) {
                if (suppressEdit || key.empty()) return;
                Instances::editSettings(key, fn);
                if (const Instances::Entry* e = Instances::find(key)) {
                    loadedRevision = e->settingsRevision;
                }
            }

            void pickCommand(exui::EditBox* box) {
                std::wstring title = I18n::trw("common.browse");
                auto files = Platform::pickFiles(Platform::exeDirectory(), title.c_str(), L"*.*", L"*.*");
                if (files.empty()) return;
                std::string path = Platform::display(files.front());
                if (path.find(' ') != std::string::npos) path = "\"" + path + "\"";
                box->SetText(Platform::widen(path), true);
            }

            void openPlaceholders() {
                if (key.empty() || Instances::find(key) == nullptr) return;
                HWND owner = GetWindow() ? GetWindow()->GetHwnd() : nullptr;
                PlaceholdersDialog dialog(key);
                if (dialog.create(owner)) {
                    runModal(dialog);
                }
            }

            void wireEvents() {
                dirCombo->OnSelectionChanged = [this](int idx) {
                    if (idx >= 0) edit([idx](Settings& s) { s.isolated = fromTristate(idx); });
                };
                javaCombo->OnSelectionChanged = [this](int idx) {
                    if (idx >= 0) chooseJava(idx);
                };
                visCombo->OnSelectionChanged = [this](int idx) {
                    if (idx >= 0 && idx < (int) InstanceSettings::VISIBILITY_OPTIONS.size()) {
                        edit([idx](Settings& s) { s.launcher_visibility = InstanceSettings::VISIBILITY_OPTIONS[idx].key; });
                    }
                };
                prioCombo->OnSelectionChanged = [this](int idx) {
                    if (idx >= 0 && idx < (int) InstanceSettings::PRIORITY_OPTIONS.size()) {
                        edit([idx](Settings& s) { s.process_priority = InstanceSettings::PRIORITY_OPTIONS[idx].key; });
                    }
                };
                logsCombo->OnSelectionChanged = [this](int idx) {
                    if (idx >= 0) edit([idx](Settings& s) { s.show_logs = fromTristate(idx); });
                };
                patchCombo->OnSelectionChanged = [this](int idx) {
                    if (idx >= 0) {
                        edit([idx](Settings& s) { s.patch = fromTristate(idx); });
                        Refresh();
                    }
                };
                optionsEdit->OnTextChanged = [this](const std::wstring& typed) {
                    edit([&](Settings& s) { s.options_file = InstanceSettings::optionsFile(Platform::narrow(typed)); });
                };
                optionsPresetBtn->OnClick = [this] {
                    if (const Instances::Entry* entry = Instances::find(key)) {
                        std::string named = InstanceSettings::versionOptionsFile(entry->info.minecraft_version);
                        if (!named.empty()) optionsEdit->SetText(Platform::widen(named), true);
                    }
                };
                customInfoEdit->OnTextChanged = [this](const std::wstring& typed) {
                    edit([&](Settings& s) { s.custom_info = trimmed(typed); });
                };
                customInfoPlaceholdersBtn->OnClick = [this] { openPlaceholders(); };
                openGameDirBtn->OnClick = [this] {
                    if (const Instances::Entry* entry = Instances::find(key)) Platform::open(entry->gameDirectory);
                };
                openVerDirBtn->OnClick = [this] {
                    if (const Instances::Entry* entry = Instances::find(key)) Platform::open(entry->info.directory);
                };

                autoMemCheck->OnClick = [this] {
                    uint32_t mem = autoMemCheck->IsChecked() ? 0 : InstanceSettings::automaticMemory(cachedMem.totalMb);
                    edit([mem](Settings& s) { s.max_memory_mb = mem; });
                    suppressEdit = true;
                    maxMemEdit->SetText(mem != 0 ? std::to_wstring(mem) : L"");
                    suppressEdit = false;
                    Refresh();
                };
                maxMemEdit->OnTextChanged = [this](const std::wstring& typed) {
                    edit([&](Settings& s) { s.max_memory_mb = InstanceSettings::parseMegabytes(Platform::narrow(typed)); });
                };
                memBar->OnDragValue = [this](uint32_t val) {
                    edit([val](Settings& s) { s.max_memory_mb = val; });
                    suppressEdit = true;
                    autoMemCheck->SetChecked(false);
                    maxMemEdit->SetText(std::to_wstring(val));
                    suppressEdit = false;
                    Refresh();
                };

                widthEdit->OnTextChanged = [this](const std::wstring& typed) {
                    edit([&](Settings& s) { s.width = InstanceSettings::parseSize(trimmed(typed)); });
                };
                heightEdit->OnTextChanged = [this](const std::wstring& typed) {
                    edit([&](Settings& s) { s.height = InstanceSettings::parseSize(trimmed(typed)); });
                };
                fullscreenCheck->OnClick = [this] {
                    bool on = fullscreenCheck->IsChecked();
                    edit([on](Settings& s) { s.fullscreen = on; });
                };
                windowTitleEdit->OnTextChanged = [this](const std::wstring& typed) {
                    edit([&](Settings& s) { s.window_title = trimmed(typed); });
                };
                windowPlaceholdersBtn->OnClick = [this] { openPlaceholders(); };

                loginCombo->OnSelectionChanged = [this](int idx) {
                    if (idx >= 0 && idx < (int) InstanceSettings::LOGIN_OPTIONS.size()) {
                        std::string next = InstanceSettings::LOGIN_OPTIONS[idx].key;
                        edit([&](Settings& s) {
                            if (s.login != next) {
                                s.login = next;
                                s.auth_server.clear();
                            }
                        });
                        suppressEdit = true;
                        authEdit->SetText(L"");
                        suppressEdit = false;
                        shownAccounts.clear();
                        Refresh();
                    }
                };
                accountCombo->OnSelectionChanged = [this](int idx) {
                    if (suppressEdit || key.empty() || idx < 0 || idx >= (int) accountKeys.size()) return;
                    Game::setAccount(key, accountKeys[idx]);
                    if (const Instances::Entry* e = Instances::find(key)) loadedRevision = e->settingsRevision;
                };
                authEdit->OnTextChanged = [this](const std::wstring& typed) {
                    edit([&](Settings& s) { s.auth_server = trimmed(typed); });
                    shownAccounts.clear();
                };
                authPresetBtn->OnClick = [this] {
                    const Instances::Entry* entry = Instances::find(key);
                    if (entry && entry->info.settings.login == "nide8") {
                        Platform::openUrl(std::string(blb::auth::nide8_admin_url));
                    } else {
                        authEdit->SetText(Platform::widen(std::string(blb::auth::littleskin_api)), true);
                    }
                };
                joinEdit->OnTextChanged = [this](const std::wstring& typed) {
                    edit([&](Settings& s) { s.server = trimmed(typed); });
                };

                notesEdit->OnTextChanged = [this](const std::wstring& typed) {
                    edit([&](Settings& s) { s.notes = Platform::narrow(typed); });
                };

                gameArgsEdit->OnTextChanged = [this](const std::wstring& typed) {
                    edit([&](Settings& s) { s.game_args = blb::split_arguments(Platform::narrow(typed)); });
                };
                preLaunchEdit->OnTextChanged = [this](const std::wstring& typed) {
                    edit([&](Settings& s) { s.pre_launch = trimmed(typed); });
                };
                wrapperEdit->OnTextChanged = [this](const std::wstring& typed) {
                    edit([&](Settings& s) { s.wrapper = trimmed(typed); });
                };
                postExitEdit->OnTextChanged = [this](const std::wstring& typed) {
                    edit([&](Settings& s) { s.post_exit = trimmed(typed); });
                };
                preLaunchPickBtn->OnClick = [this] { pickCommand(preLaunchEdit); };
                wrapperPickBtn->OnClick = [this] { pickCommand(wrapperEdit); };
                postExitPickBtn->OnClick = [this] { pickCommand(postExitEdit); };
                placeholdersBtn->OnClick = [this] { openPlaceholders(); };

                jvmEdit->OnTextChanged = [this](const std::wstring& typed) {
                    edit([&](Settings& s) { s.jvm_args = blb::split_arguments(Platform::narrow(typed)); });
                };
                mainClassEdit->OnTextChanged = [this](const std::wstring& typed) {
                    edit([&](Settings& s) { s.main_class = trimmed(typed); });
                };
                minMemEdit->OnTextChanged = [this](const std::wstring& typed) {
                    edit([&](Settings& s) { s.min_memory_mb = InstanceSettings::parseMegabytes(Platform::narrow(typed)); });
                };
                envEdit->OnTextChanged = [this](const std::wstring& typed) {
                    edit([&](Settings& s) { s.environment = InstanceSettings::splitEnvironment(Platform::narrow(typed)); });
                };
                noDefaultJvmCheck->OnClick = [this] {
                    bool off = noDefaultJvmCheck->IsChecked();
                    edit([off](Settings& s) { s.default_jvm_args = !off; });
                };
                noIntegrityCheck->OnClick = [this] {
                    bool off = noIntegrityCheck->IsChecked();
                    edit([off](Settings& s) { s.check_integrity = !off; });
                };
            }

            std::vector<std::wstring> javaLabels() const {
                std::vector<std::wstring> labels;
                for (const auto& opt : InstanceSettings::javaOptions()) labels.push_back(Platform::widen(opt.label));
                return labels;
            }

            void fillJava(const Settings& settings) {
                shownJavas = javaLabels();
                std::vector<std::wstring> options{I18n::trw("ui.instances.page.auto_java")};
                javaPaths = {std::filesystem::path()};
                int selected = 0;
                const auto& found = Catalog::java().list;
                auto javas = InstanceSettings::javaOptions();
                for (size_t i = 0; i < javas.size(); ++i) {
                    options.push_back(Platform::widen(javas[i].label));
                    javaPaths.push_back(javas[i].path);
                    if (settings.java && i < found.size() && InstanceSettings::isJava(*settings.java, found[i])) {
                        selected = (int) i + 1;
                    }
                }
                if (settings.java && selected == 0) {
                    options.push_back(Platform::widen(Platform::display(*settings.java)));
                    javaPaths.push_back(*settings.java);
                    selected = (int) javaPaths.size() - 1;
                }
                options.push_back(I18n::trw("ui.instances.page.browse"));
                suppressEdit = true;
                javaCombo->SetItems(options);
                javaCombo->SetSelectedIndex(selected);
                suppressEdit = false;
            }

            void chooseJava(int index) {
                if (suppressEdit) return;
                const Instances::Entry* entry = Instances::find(key);
                if (!entry) return;
                if (index < (int) javaPaths.size()) {
                    std::optional<std::filesystem::path> chosen;
                    if (index > 0) chosen = javaPaths[index];
                    edit([&](Settings& s) { s.java = chosen; });
                    return;
                }
                std::filesystem::path initial = entry->info.settings.java.value_or(std::filesystem::path());
                if (auto picked = Platform::pickJava(initial)) {
                    edit([&](Settings& s) { s.java = *picked; });
                    Catalog::addJava(*picked);
                }
                if (const Instances::Entry* now = Instances::find(key)) fillJava(now->info.settings);
            }

            void refreshAccounts(const Settings& settings) {
                std::vector<std::string> keys{std::string()};
                std::vector<std::wstring> labels{I18n::trw("ui.instances.page.follow_account")};
                int selected = 0;
                for (const auto& account : Accounts::list()) {
                    if (!Accounts::matches(account, settings.login, settings.auth_server)) continue;
                    std::string ak = Accounts::keyOf(account);
                    if (!settings.account.empty() && ak == settings.account) {
                        selected = (int) keys.size();
                    }
                    keys.push_back(std::move(ak));
                    labels.push_back(Platform::widen(accountLabel(account)));
                }
                if (labels != shownAccounts || keys != accountKeys || accountCombo->GetSelectedIndex() != selected) {
                    suppressEdit = true;
                    accountKeys = std::move(keys);
                    shownAccounts = labels;
                    accountCombo->SetItems(labels);
                    accountCombo->SetSelectedIndex(selected);
                    suppressEdit = false;
                }
            }

            void fillCombos(const Instances::Entry& entry) {
                const Settings& settings = entry.info.settings;
                suppressEdit = true;
                std::string_view byDefault = I18n::tr(InstanceSettings::isolatedByDefault(entry)
                                                              ? I18n::key("ui.instances.page.isolated")
                                                              : I18n::key("ui.instances.page.shared_minecraft"));
                dirCombo->SetItems({I18n::trwf("ui.instances.page.follow_default", byDefault),
                                    I18n::trw("ui.instances.page.isolated"),
                                    I18n::trw("ui.instances.page.shared_minecraft")});
                dirCombo->SetSelectedIndex(tristate(settings.isolated));

                visCombo->SetItems(optionLabels(InstanceSettings::VISIBILITY_OPTIONS));
                visCombo->SetSelectedIndex(optionOf(InstanceSettings::VISIBILITY_OPTIONS, settings.launcher_visibility));

                prioCombo->SetItems(optionLabels(InstanceSettings::PRIORITY_OPTIONS));
                prioCombo->SetSelectedIndex(optionOf(InstanceSettings::PRIORITY_OPTIONS, settings.process_priority));

                std::string_view logsDef = I18n::tr(LaunchDefaults::showLogs() ? I18n::key("ui.instances.page.show")
                                                                               : I18n::key("ui.instances.page.hide"));
                logsCombo->SetItems({I18n::trwf("ui.instances.page.follow_global", logsDef),
                                     I18n::trw("ui.instances.page.show"), I18n::trw("ui.instances.page.hide")});
                logsCombo->SetSelectedIndex(tristate(settings.show_logs));

                std::string_view patchDef = I18n::tr(Patches::all() ? I18n::key("ui.instances.page.enable")
                                                                    : I18n::key("ui.instances.page.disable"));
                patchCombo->SetItems({I18n::trwf("ui.instances.page.follow_global", patchDef),
                                      I18n::trw("ui.instances.page.enable"), I18n::trw("ui.instances.page.disable")});
                patchCombo->SetSelectedIndex(tristate(settings.patch));

                loginCombo->SetItems(optionLabels(InstanceSettings::LOGIN_OPTIONS));
                loginCombo->SetSelectedIndex(optionOf(InstanceSettings::LOGIN_OPTIONS, settings.login));
                suppressEdit = false;

                fillJava(settings);
                refreshAccounts(settings);
            }

            void populate(const Instances::Entry& entry) {
                loadedRevision = entry.settingsRevision;
                const Settings& s = entry.info.settings;
                fillCombos(entry);

                suppressEdit = true;
                optionsEdit->SetText(Platform::widen(s.options_file));
                customInfoEdit->SetText(Platform::widen(s.custom_info));
                autoMemCheck->SetChecked(s.max_memory_mb == 0);
                maxMemEdit->SetText(s.max_memory_mb != 0 ? std::to_wstring(s.max_memory_mb) : L"");
                widthEdit->SetText(s.width ? std::to_wstring(*s.width) : L"");
                heightEdit->SetText(s.height ? std::to_wstring(*s.height) : L"");
                fullscreenCheck->SetChecked(s.fullscreen);
                windowTitleEdit->SetText(Platform::widen(s.window_title));
                authEdit->SetText(Platform::widen(s.auth_server));
                joinEdit->SetText(Platform::widen(s.server));
                notesEdit->SetText(Platform::widen(s.notes));
                gameArgsEdit->SetText(Platform::widen(blb::join_arguments(s.game_args)));
                preLaunchEdit->SetText(Platform::widen(s.pre_launch));
                wrapperEdit->SetText(Platform::widen(s.wrapper));
                postExitEdit->SetText(Platform::widen(s.post_exit));
                jvmEdit->SetText(Platform::widen(blb::join_arguments(s.jvm_args)));
                mainClassEdit->SetText(Platform::widen(s.main_class));
                minMemEdit->SetText(s.min_memory_mb != 0 ? std::to_wstring(s.min_memory_mb) : L"");
                envEdit->SetText(Platform::widen(InstanceSettings::joinEnvironment(s.environment)));
                noDefaultJvmCheck->SetChecked(!s.default_jvm_args);
                noIntegrityCheck->SetChecked(!s.check_integrity);
                suppressEdit = false;
                laidOut = false;
            }

            int checkWidth(const exui::CheckBox* box, int minW) const {
                if (!box) return minW;
                return std::max(minW, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*box)) + 34);
            }

            void updateMetrics() {
                int lw = 98;
                for (auto* lbl : {dirLabel, javaLabel, visLabel, prioLabel, logsLabel, patchLabel, optionsLabel,
                                  customInfoLabel, folderLabel, maxMemLabel, sizeLabel, windowTitleLabel, loginLabel,
                                  accountLabelW, joinLabel, notesLabel, gameArgsLabel, preLaunchLabel, wrapperLabel,
                                  postExitLabel, jvmLabel, mainClassLabel, minMemLabel, envLabel}) {
                    if (lbl) lw = std::max(lw, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*lbl)) + 10);
                }
                lw = std::max(lw, measureTextWidth(*authLabel, I18n::trw("ui.accounts.login.server_id")) + 10);
                lw = std::max(lw, measureTextWidth(*authLabel, I18n::trw("ui.instances.page.auth_server")) + 10);
                labelWidth = std::min(lw, 175);

                int preset = std::max(measureTextWidth(*authPresetBtn, I18n::trw("ui.accounts.login.nide8_admin")),
                                      measureTextWidth(*authPresetBtn, I18n::trw("ui.instances.page.use_littleskin")));
                presetWidth = std::max(120, preset + 22);
                optPresetWidth = std::max(96, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*optionsPresetBtn)) + 20);
                browseWidth = std::max(60, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*preLaunchPickBtn)) + 20);
                placeholdersWidth =
                        std::max(88, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*placeholdersBtn)) + 22);
            }

            void layoutContent(bool server) {
                using exui::Layout;
                laidOut = true;
                withServer = server;

                auto fieldRow = [&](exui::Label* lbl, std::vector<Layout> fields, int h = 28) {
                    fields.insert(fields.begin(), {*lbl, labelWidth, 26, Layout::Align::Center});
                    return Layout::Row(std::move(fields), 6, h);
                };
                auto grp = [](exui::GroupBox* box, std::vector<Layout> rows, RECT pad = {16, 24, 16, 12}) {
                    return Layout::Frame(*box, Layout::Column(std::move(rows), 7), pad);
                };

                const int openGameW =
                        std::max(106, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*openGameDirBtn)) + 20);
                const int openVerW =
                        std::max(114, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*openVerDirBtn)) + 20);

                std::vector<Layout> serverRows{
                        fieldRow(loginLabel, {{*loginCombo, 240, 26}}),
                        fieldRow(accountLabelW, {{*accountCombo, 300, 26}}),
                };
                auto authRow = fieldRow(authLabel, {{*authEdit, 0, 26}, {*authPresetBtn, presetWidth, 26}});
                authRow.SetVisible(server);
                if (server) serverRows.push_back(std::move(authRow));
                serverRows.push_back(fieldRow(joinLabel, {{*joinEdit, 300, 26}}));

                std::vector<Layout> groups{
                        grp(gameGroup,
                            {
                                    fieldRow(dirLabel, {{*dirCombo, 260, 26}}),
                                    fieldRow(javaLabel, {{*javaCombo, 0, 26}}),
                                    fieldRow(visLabel, {{*visCombo, 260, 26}}),
                                    fieldRow(prioLabel, {{*prioCombo, 260, 26}}),
                                    fieldRow(logsLabel, {{*logsCombo, 260, 26}}),
                                    fieldRow(patchLabel, {{*patchCombo, 260, 26}}),
                                    fieldRow(optionsLabel,
                                             {{*optionsEdit, 220, 26}, {*optionsPresetBtn, optPresetWidth, 26}}),
                                    fieldRow(customInfoLabel,
                                             {{*customInfoEdit, 0, 26},
                                              {*customInfoPlaceholdersBtn, placeholdersWidth, 26}}),
                                    fieldRow(folderLabel,
                                             {{*openGameDirBtn, openGameW, 26}, {*openVerDirBtn, openVerW, 26}}),
                            }),
                        grp(memGroup,
                            {
                                    Layout::Row({{*autoMemCheck, checkWidth(autoMemCheck, 160), 26},
                                                 {*memStatusLabel, 0, 26}},
                                                8, 26),
                                    fieldRow(maxMemLabel,
                                             {{*memBar, 0, 26}, {*maxMemEdit, 76, 26}, {*maxMemUnit, 26, 26}}),
                            }),
                        grp(windowGroup,
                            {
                                    fieldRow(sizeLabel,
                                             {{*widthEdit, 72, 26},
                                              {*timesLabel, 16, 26},
                                              {*heightEdit, 72, 26},
                                              {*sizeHintLabel, 0, 26}}),
                                    Layout::Row({{*fullscreenCheck, checkWidth(fullscreenCheck, 160), 26}}, 0, 26),
                                    fieldRow(windowTitleLabel,
                                             {{*windowTitleEdit, 0, 26},
                                              {*windowPlaceholdersBtn, placeholdersWidth, 26}}),
                            }),
                        grp(serverGroup, std::move(serverRows)),
                        grp(otherGroup, {fieldRow(notesLabel, {{*notesEdit}}, 68)}),
                        grp(commandsGroup,
                            {
                                    fieldRow(gameArgsLabel, {{*gameArgsEdit, 0, 26}}),
                                    fieldRow(preLaunchLabel,
                                             {{*preLaunchEdit, 0, 26}, {*preLaunchPickBtn, browseWidth, 26}}),
                                    fieldRow(wrapperLabel, {{*wrapperEdit, 0, 26}, {*wrapperPickBtn, browseWidth, 26}}),
                                    fieldRow(postExitLabel,
                                             {{*postExitEdit, 0, 26}, {*postExitPickBtn, browseWidth, 26}}),
                                    Layout::Row({{*placeholdersHintLabel, 0, 26, Layout::Align::Center},
                                                 {*placeholdersBtn, placeholdersWidth, 26}},
                                                6, 28),
                            }),
                        grp(jvmGroup,
                            {
                                    fieldRow(jvmLabel, {{*jvmEdit, 0, 26}}),
                                    fieldRow(mainClassLabel, {{*mainClassEdit, 0, 26}}),
                                    fieldRow(minMemLabel, {{*minMemEdit, 80, 26}, {*minMemUnit, 26, 26}}),
                                    fieldRow(envLabel, {{*envEdit, 0, 26}}),
                            }),
                        grp(compatGroup,
                            {
                                    Layout::Row({{*noDefaultJvmCheck, checkWidth(noDefaultJvmCheck, 220), 26}}, 0, 26),
                                    Layout::Row({{*noIntegrityCheck, checkWidth(noIntegrityCheck, 220), 26}}, 0, 26),
                            }),
                };

                gameOptionsGroup->SetVisible(optionsHeight > 0);
                if (optionsHeight > 0) {
                    groups.insert(groups.begin() + 1, grp(gameOptionsGroup, {{*gameOptions, optionsHeight}}));
                }
                scroll->SetContentLayout(Layout::Column(std::move(groups), 10), {12, 10, 4, 12});
            }
        };
    } // namespace

    std::shared_ptr<WorkbenchTab> createInstanceGeneralTab() {
        return std::make_shared<InstanceGeneralTab>();
    }
}
