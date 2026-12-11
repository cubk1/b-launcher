#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/KeyBindPanel.h"
#include "app/instances/Instances.h"
#include "app/launch/GameOptions.h"
#include "app/launch/KeyBinds.h"
#include "app/system/Platform.h"
#include "ui/exui/widgets/Button.h"
#include "ui/exui/widgets/CheckRadio.h"
#include "ui/exui/widgets/ComboBox.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/KeyBoard.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ListView.h"
#include "ui/exui/windows/Dialogs.h"
#include "ui/exui/windows/InstancesWindow.h"
#include "ui/exui/windows/KeyBindCopyWindow.h"

#include <core/base/i18n.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

namespace ForgottenMelody {
    namespace {
        bool inside(const exui::Widget& widget, POINT point) {
            auto origin = widget.GetWindowOrigin();
            return widget.IsEffectivelyVisible() && widget.Contains(point.x - origin.x, point.y - origin.y);
        }

        int measureTextWidth(const exui::Widget& widget, const std::wstring& text) {
            if (text.empty()) return 0;
            Gdiplus::Bitmap scratch(1, 1, PixelFormat32bppPARGB);
            Gdiplus::Graphics g(&scratch);
            auto font = exui::widget_detail::MakeFont(widget, widget.GetFontStyle());
            if (!font) return 0;
            Gdiplus::StringFormat format(Gdiplus::StringFormatFlagsNoWrap);
            format.SetTrimming(Gdiplus::StringTrimmingNone);
            return (int) std::ceil(exui::widget_detail::MeasureText(
                    g, text, *font, Gdiplus::RectF(0, 0, 10000, 100), format).Width);
        }
    }

    KeyBindPanel::KeyBindPanel() {
        m_paints = false;
        device = &Add<exui::ComboBox>(); device->SetId(DEVICE);
        group = &Add<exui::ComboBox>(); group->SetId(GROUP);
        search = &Add<exui::EditBox>(); search->SetId(SEARCH);
        searchLabel = &Add<exui::Label>(0, 0, 0, 0, L"");
        allKeys = &Add<exui::Button>(0, 0, 0, 0, L""); allKeys->SetId(ALL_KEYS);
        board = &Add<exui::KeyBoard>(); board->SetId(BOARD); board->SetFont(L"Segoe UI", 10);
        bindings = &Add<exui::ListView>(); bindings->SetId(BINDINGS);
        change = &Add<exui::Button>(0, 0, 0, 0, L""); change->SetId(CHANGE);
        unbind = &Add<exui::Button>(0, 0, 0, 0, L""); unbind->SetId(UNBIND);
        cancel = &Add<exui::Button>(0, 0, 0, 0, L""); cancel->SetId(CANCEL);
        status = &Add<exui::Label>(); status->SetId(STATUS);
        copy = &Add<exui::Button>(0, 0, 0, 0, L""); copy->SetId(COPY);
        onlyConflicts = &Add<exui::CheckBox>(0, 0, 0, 0, L""); onlyConflicts->SetId(CONFLICTS);
        status->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        device->OnSelectionChanged = [this](int index) { CancelCapture(); board->SetMouse(index == 1); keyFilter.clear(); Refresh(); };
        group->OnSelectionChanged = [this](int index) {
            CancelCapture();
            groupKey = index >= 0 && index < (int) groupKeys.size() ? groupKeys[index] : "";
            keyFilter.clear(); Refresh();
        };
        search->OnTextChanged = [this](const std::wstring&) { CancelCapture(); Refresh(); };
        allKeys->OnClick = [this] { CancelCapture(); keyFilter.clear(); Refresh(); };
        board->OnPick = [this](const std::string& key) {
            if (!capturing.empty()) Assign(key);
            else { keyFilter = keyFilter == key ? "" : key; Refresh(); }
        };
        board->TooltipForKey = [this](const std::string& keyName) -> std::wstring {
            if (file.empty() || keyName.empty()) return {};
            const auto& table = KeyBinds::table(file);
            std::wstring tip = Platform::widen(KeyBinds::keyLabel(keyName));
            std::vector<std::wstring> actions;
            for (const auto& binding : table.bindings) {
                if (!groupKey.empty() && binding.group != groupKey) continue;
                if (binding.key == keyName) {
                    actions.push_back(Platform::widen(binding.name));
                }
            }
            if (!actions.empty()) {
                constexpr size_t MAX_SHOW = 6;
                const size_t shownCount = std::min(actions.size(), MAX_SHOW);
                for (size_t i = 0; i < shownCount; ++i) {
                    tip += L"\n";
                    tip += actions[i];
                }
                if (actions.size() > MAX_SHOW) {
                    tip += L"\n… +" + std::to_wstring(actions.size() - MAX_SHOW);
                }
            }
            return tip;
        };
        bindings->InsertColumn(L"", 260);
        bindings->InsertColumn(L"", 155);
        bindings->InsertColumn(L"", 210);
        bindings->InsertColumn(L"", 55);
        bindings->OnSelectionChanged = [this](int) {
            CancelCapture();
            notice.clear();
            savedNotice = false;
            if (keyFilter.empty() && !file.empty()) {
                std::string sel = Selected();
                const auto& table = KeyBinds::table(file);
                for (const auto& binding : table.bindings) {
                    if (binding.id == sel && KeyBinds::bound(binding.key)) {
                        bool isMouseKey = binding.key.starts_with("key.mouse.");
                        int wantedDevice = isMouseKey ? 1 : 0;
                        if (device->GetSelectedIndex() != wantedDevice) {
                            device->SetSelectedIndex(wantedDevice);
                            board->SetMouse(isMouseKey);
                        }
                        break;
                    }
                }
            }
            Refresh();
        };
        bindings->OnDoubleClick = [this](int) { Capture(); };
        change->OnClick = [this] { Capture(); };
        unbind->OnClick = [this] { capturing = Selected(); Assign(KeyBinds::UNBOUND); };
        cancel->OnClick = [this] { CancelCapture(); Refresh(); };
        onlyConflicts->OnClick = [this] { CancelCapture(); Refresh(); };
        copy->OnClick = [this] {
            auto keep = weak_from_this().lock();
            CancelCapture();
            if (!file.empty()) showCopyKeyBinds(GetWindow()->GetHwnd(), file);
            if (GetWindow()) Refresh();
        };
        cancel->SetVisible(false);
        applyLanguage();
    }

    void KeyBindPanel::applyLanguage() {
        localeGeneration = I18n::generation();
        searchLabel->SetCaption(I18n::trw("common.search"));
        allKeys->SetCaption(I18n::trw("ui.exui.keys.all_keys"));
        change->SetCaption(I18n::trw("ui.exui.keys.change"));
        unbind->SetCaption(I18n::trw("ui.settings.keys.popover.unbind"));
        cancel->SetCaption(I18n::trw("ui.exui.keys.cancel_capture"));
        copy->SetCaption(I18n::trw("ui.exui.keys.copy_to"));
        onlyConflicts->SetCaption(I18n::trw("ui.exui.keys.conflicts_only"));
        search->SetPlaceholder(I18n::trw("ui.exui.keys.search_tooltip"));
        search->SetTooltipText(I18n::trw("ui.exui.keys.search_tooltip"));
        int selectedDevice = device->GetSelectedIndex();
        device->SetItems({I18n::trw("ui.settings.keys.tab.keyboard"), I18n::trw("ui.settings.keys.tab.mouse")});
        device->SetSelectedIndex(selectedDevice >= 0 ? selectedDevice : 0);
        bindings->SetColumnTitle(0, I18n::trw("ui.exui.keys.col_action"));
        bindings->SetColumnTitle(1, I18n::trw("ui.exui.keys.col_key"));
        bindings->SetColumnTitle(2, I18n::trw("ui.exui.keys.col_category"));
        bindings->SetColumnTitle(3, I18n::trw("common.status"));
        UpdateMetrics();
        if (IsEffectivelyVisible()) Refresh();
        else Arrange();
    }

    void KeyBindPanel::SetFile(std::filesystem::path value, bool old) {
        if (file == value && legacy == old) return;
        file = std::move(value); legacy = old;
        CancelCapture(); groupKey.clear(); keyFilter.clear(); notice.clear(); savedNotice = false;
        rowKeys.clear(); shown.clear(); bindings->ClearRows();
        Refresh();
    }

    std::string KeyBindPanel::Selected() const {
        int row = bindings->GetSelectedRow();
        return row >= 0 && row < (int) rowKeys.size() ? rowKeys[row] : "";
    }

    void KeyBindPanel::CancelCapture() { capturing.clear(); }

    void KeyBindPanel::Capture() {
        if (file.empty() || GameOptions::inUse(file)) return;
        capturing = Selected(); notice.clear(); savedNotice = false;
        if (!capturing.empty()) board->Focus();
        Refresh();
    }

    void KeyBindPanel::Assign(const std::string& key) {
        std::string id = std::exchange(capturing, {});
        if (file.empty() || id.empty()) return;
        const auto& table = KeyBinds::table(file);
        if (std::none_of(table.bindings.begin(), table.bindings.end(), [&](const auto& binding) { return binding.id == id; })) {
            Refresh(); return;
        }
        notice = KeyBinds::assign(file, id, key, legacy);
        savedNotice = notice.empty();
        Refresh();
    }

    void KeyBindPanel::Refresh() {
        if (localeGeneration != I18n::generation()) {
            applyLanguage();
            return;
        }
        if (!IsEffectivelyVisible()) { CancelCapture(); return; }
        bool available = !file.empty();
        static const KeyBinds::Table empty;
        const auto& table = available ? KeyBinds::table(file) : empty;
        bool locked = available && GameOptions::inUse(file);
        if (locked) CancelCapture();
        std::vector<std::wstring> labels{I18n::trw("ui.exui.keys.all_categories")};
        groupKeys = {""};
        for (const auto& item : table.groups) { labels.push_back(Platform::widen(item.label)); groupKeys.push_back(item.id); }
        auto chosen = std::find(groupKeys.begin(), groupKeys.end(), groupKey);
        if (chosen == groupKeys.end()) { groupKey.clear(); chosen = groupKeys.begin(); }
        group->SetItems(labels); group->SetSelectedIndex((int) (chosen - groupKeys.begin()));
        std::string query = trimmed(search->GetText()), selected = Selected(), selectedKey;
        bool selectedConflict = false;
        std::vector<std::vector<std::wstring>> rows;
        std::vector<std::string> keys;
        std::map<std::string, int> counts;
        const std::wstring conflictLabel = I18n::trw("ui.exui.keys.conflict");
        for (const auto& binding : table.bindings) {
            if (binding.id == selected) {
                selectedKey = binding.key;
                selectedConflict = binding.conflict;
            }
            if (!groupKey.empty() && binding.group != groupKey) continue;
            if (KeyBinds::bound(binding.key)) {
                auto& count = counts[binding.key];
                if (binding.conflict) count = -1;
                else if (count >= 0) ++count;
            }
            if (onlyConflicts->IsChecked() && !binding.conflict) continue;
            if ((!keyFilter.empty() && binding.key != keyFilter) || !KeyBinds::matches(binding, query)) continue;
            rows.push_back({Platform::widen(binding.name), Platform::widen(KeyBinds::bindingLabel(binding)),
                            Platform::widen(binding.category), binding.conflict ? conflictLabel : L""});
            keys.push_back(binding.id);
        }
        bool any = !keys.empty();
        if (!any) {
            rows.push_back({I18n::trw(!available               ? I18n::key("ui.settings.game.folders.empty")
                                      : table.bindings.empty() ? I18n::key("ui.settings.keys.empty_uncreated")
                                                               : I18n::key("ui.exui.keys.no_match")),
                            L"", L"", L""});
            keys.emplace_back();
        }
        bool changed = keys != rowKeys;
        if (LiveForm::fill(*bindings, shown, std::move(rows)) || changed) {
            rowKeys = std::move(keys);
            auto at = std::find(rowKeys.begin(), rowKeys.end(), selected);
            bindings->SetSelectedRow(!selected.empty() && at != rowKeys.end() ? (int) (at - rowKeys.begin()) : -1);
            if (Selected() != selected) {
                selectedConflict = false;
            }
        }
        board->SetKeys(std::move(counts), keyFilter.empty() ? selectedKey : keyFilter);
        bool capture = !capturing.empty();
        change->SetEnabled(available && !locked && !Selected().empty() && !capture);
        unbind->SetEnabled(change->IsEnabled());
        bool captureChanged = cancel->IsVisible() != capture;
        cancel->SetVisible(capture);
        change->SetVisible(!capture);
        unbind->SetVisible(!capture);
        copy->SetVisible(!capture);
        allKeys->SetEnabled(!keyFilter.empty());
        copy->SetEnabled(available && !table.bindings.empty() && !capture);
        std::wstring text = locked ? I18n::trw("ui.exui.keys.in_use")
                : capture ? I18n::trw("ui.exui.keys.capture_prompt")
                : savedNotice ? I18n::trw("ui.exui.keys.saved")
                : !notice.empty() ? Platform::widen(notice)
                : table.naming ? I18n::trw("ui.exui.keys.loading_mod_names")
                : selectedConflict ? I18n::trw("ui.exui.keys.conflict_hint")
                : !keyFilter.empty()
                        ? I18n::trwf("common.key_value", I18n::tr("ui.exui.keys.col_key"), KeyBinds::keyLabel(keyFilter))
                        : L"";
        if (status->GetCaption() != text) status->SetCaption(text);
        status->SetTooltipText(text.empty() ? file.wstring() : text);
        if (captureChanged) Arrange();
    }

    bool KeyBindPanel::HandleInput(UINT msg, WPARAM wp, LPARAM lp) {
        if (!IsEffectivelyVisible()) { CancelCapture(); return false; }
        if (msg == WM_KILLFOCUS || (msg == WM_ACTIVATE && LOWORD(wp) == WA_INACTIVE)) { CancelCapture(); Refresh(); return false; }
        if (capturing.empty()) return false;
        if (file.empty() || GameOptions::inUse(file)) { CancelCapture(); Refresh(); return false; }
        if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) {
            if (lp & (1LL << 30)) return true;
            std::string key = wp == VK_ESCAPE ? KeyBinds::UNBOUND : exui::KeyBoard::KeyOf((UINT) wp, lp);
            if (!key.empty()) Assign(key);
            return true;
        }
        if (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_MBUTTONDOWN || msg == WM_XBUTTONDOWN) {
            POINT point{};
            point.x = (int) (static_cast<short>(LOWORD(lp)) / GetWindow()->GetScale());
            point.y = (int) (static_cast<short>(HIWORD(lp)) / GetWindow()->GetScale());
            if (!inside(*this, point)) { CancelCapture(); Refresh(); return false; }
            if (inside(*cancel, point) || (msg == WM_LBUTTONDOWN && inside(*board, point))) return false;
            Assign(msg == WM_LBUTTONDOWN ? "key.mouse.left" : msg == WM_RBUTTONDOWN ? "key.mouse.right"
                    : msg == WM_MBUTTONDOWN ? "key.mouse.middle" : HIWORD(wp) == XBUTTON1 ? "key.mouse.4" : "key.mouse.5");
            return true;
        }
        return msg == WM_CHAR || msg == WM_SYSCHAR;
    }

    void KeyBindPanel::UpdateMetrics() {
        int deviceText = std::max(measureTextWidth(*device, I18n::trw("ui.settings.keys.tab.keyboard")),
                                  measureTextWidth(*device, I18n::trw("ui.settings.keys.tab.mouse")));
        deviceWidth = std::max(70, deviceText + 34);
        groupWidth = std::max(125, measureTextWidth(*group, I18n::trw("ui.exui.keys.all_categories")) + 36);
        searchLabelWidth = std::max(28, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*searchLabel)) + 6);
        onlyConflictsWidth = std::max(74, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*onlyConflicts)) + 32);
        allKeysWidth = std::max(80, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*allKeys)) + 20);
        changeWidth = std::max(90, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*change)) + 22);
        unbindWidth = std::max(80, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*unbind)) + 22);
        copyWidth = std::max(80, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*copy)) + 22);
        cancelWidth = std::max(90, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*cancel)) + 22);
        int statusText = std::max(measureTextWidth(*bindings, I18n::trw("common.status")),
                                  measureTextWidth(*bindings, I18n::trw("ui.exui.keys.conflict")));
        statusColumnWidth = std::max(55, statusText + 18);
    }

    void KeyBindPanel::Arrange() {
        using exui::Layout;
        int width = GetWidth(), height = GetHeight();
        int boardHeight = std::min(190, (int) ((width - 12) / 23.0 * 6.25));
        Layout::Row({{*device, deviceWidth},
                     {*group, groupWidth},
                     {*searchLabel, searchLabelWidth},
                     {*search},
                     {*onlyConflicts, onlyConflictsWidth},
                     {*allKeys, allKeysWidth}},
                    6)
                .Apply({0, 0, width, 28});
        board->SetBounds(0, 34, width, boardHeight);
        bindings->SetBounds(0, 40 + boardHeight, width, std::max(50, height - boardHeight - 78));
        int columns = std::max(0, width - 16);
        int statusCol = std::min(statusColumnWidth, columns / 4);
        bindings->SetColumnWidth(0, columns * 40 / 100);
        bindings->SetColumnWidth(1, columns * 26 / 100);
        bindings->SetColumnWidth(2, std::max(0, columns - columns * 40 / 100 - columns * 26 / 100 - statusCol));
        bindings->SetColumnWidth(3, statusCol);
        Layout::Row({{*status}, {*change, changeWidth}, {*unbind, unbindWidth}, {*copy, copyWidth}}, 6)
                .Apply({0, height - 30, width, 30});
        cancel->SetBounds(width - cancelWidth, height - 30, cancelWidth, 30);
        change->SetVisible(capturing.empty()); unbind->SetVisible(capturing.empty());
        copy->SetVisible(capturing.empty());
    }
    void KeyBindPanel::OnBoundsChanged() { Arrange(); }

    void showKeyBinds(HWND parent, const std::string& instance) {
        showInstances(parent, instance, InstanceTab::KeyBinds);
    }
}
