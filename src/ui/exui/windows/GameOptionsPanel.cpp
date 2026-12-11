#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/GameOptionsPanel.h"
#include "app/system/Platform.h"
#include "ui/exui/Layout.h"
#include "ui/exui/widgets/ComboBox.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/Slider.h"

#include <core/base/i18n.hpp>

#include <algorithm>
#include <cmath>

namespace ForgottenMelody {
    GameOptionsPanel::GameOptionsPanel() {
        m_paints = false;
        localeGeneration = I18n::generation();
        uint32_t nextSliderId = 1;
        for (const auto& spec : GameOptions::OPTIONS) {
            auto* label = &Add<exui::Label>(0, 0, 0, 0, I18n::trw(spec.label));
            if (spec.id == GameOptions::Option::GuiScale) {
                scaleLabel = label;
                scaleLabelKey = spec.label;
                continue;
            }
            auto* slider = &Add<exui::Slider>();
            slider->SetId(nextSliderId++);
            slider->SetRange(spec.low, spec.high);
            auto* valueLabel = &Add<exui::Label>();
            valueLabel->SetAlignment(Gdiplus::StringAlignmentFar, Gdiplus::StringAlignmentCenter);
            size_t rowIndex = sliderRows.size();
            sliderRows.push_back(SliderRow{spec.id, spec.label, spec.unit, label, slider, valueLabel});
            slider->OnChanged = [this, rowIndex](int value) {
                const SliderRow& row = sliderRows[rowIndex];
                row.value->SetCaption(std::to_wstring(value) + (!row.unit.empty() ? I18n::trw(row.unit) : L""));
            };
            slider->OnCommit = [this, id = spec.id](int value) { Save(id, value); };
        }
        scale = &Add<exui::ComboBox>();
        scale->SetId(nextSliderId);
        scale->OnSelectionChanged = [this](int index) {
            if (index >= 0 && index < (int) scales.size()) Save(GameOptions::Option::GuiScale, scales[index]);
        };
        status = &Add<exui::Label>();
        status->SetTextColor(0xD2C00000);
        status->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        status->SetVisible(false);
        UpdateMetrics();
    }

    void GameOptionsPanel::applyLanguage() {
        localeGeneration = I18n::generation();
        for (const SliderRow& row : sliderRows) {
            if (row.label != nullptr && row.labelKey != nullptr) {
                row.label->SetCaption(I18n::trw(row.labelKey));
            }
        }
        if (scaleLabel != nullptr && scaleLabelKey != nullptr) {
            scaleLabel->SetCaption(I18n::trw(scaleLabelKey));
        }
        UpdateMetrics();
        Refresh();
    }

    void GameOptionsPanel::SetFile(std::filesystem::path value) {
        if (file == value) return;
        for (const SliderRow& row : sliderRows) row.slider->CancelInteraction();
        file = std::move(value);
        error.clear();
        Refresh();
    }

    void GameOptionsPanel::Save(GameOptions::Option option, int value) {
        if (!IsEffectivelyVisible() || file.empty()) return;
        error = Platform::widen(GameOptions::setValue(file, option, value));
        Refresh();
    }

    void GameOptionsPanel::Refresh() {
        if (localeGeneration != I18n::generation()) {
            applyLanguage();
            return;
        }
        bool visible = IsEffectivelyVisible();
        bool running = !file.empty() && GameOptions::inUse(file);
        bool enabled = visible && !file.empty() && !running;
        for (const SliderRow& row : sliderRows) {
            auto& slider = *row.slider;
            if (!enabled) slider.CancelInteraction();
            if (slider.IsEnabled() != enabled) slider.SetEnabled(enabled);
            if (!slider.IsDragging()) slider.SetPosition(GameOptions::value(file, row.option));
            std::wstring text =
                    std::to_wstring(slider.GetPosition()) + (!row.unit.empty() ? I18n::trw(row.unit) : L"");
            if (row.value->GetCaption() != text) row.value->SetCaption(text);
        }
        int current = GameOptions::value(file, GameOptions::Option::GuiScale);
        scales = {0, 1, 2, 3, 4, 5, 6};
        if (current > 6) scales.push_back(current);
        std::vector<std::wstring> choices;
        for (int value : scales)
            choices.push_back(value == 0 ? I18n::trw("ui.settings.game.options.gui_scale_auto")
                                         : std::to_wstring(value) + L"x");
        scale->SetItems(choices);
        scale->SetSelectedIndex((int) (std::find(scales.begin(), scales.end(), current) - scales.begin()));
        if (scale->IsEnabled() != enabled) scale->SetEnabled(enabled);
        std::wstring text = running ? I18n::trw("ui.settings.game.options.in_use_note") : error;
        if (status->GetCaption() != text) status->SetCaption(text);
        status->SetTooltipText(text);
        bool statusVisible = !text.empty();
        bool changedVisibility = status->IsVisible() != statusVisible;
        status->SetVisible(statusVisible);
        if (changedVisibility) Arrange();
    }

    int GameOptionsPanel::PreferredHeight() const { return BASE_HEIGHT + (status->IsVisible() ? 30 : 0); }

    void GameOptionsPanel::UpdateMetrics() {
        int width = 95;
        for (const SliderRow& row : sliderRows) {
            if (row.label != nullptr) {
                width = std::max(width, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*row.label)) + 10);
            }
        }
        if (scaleLabel != nullptr) {
            width = std::max(width, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*scaleLabel)) + 10);
        }
        labelWidth = width;
    }

    void GameOptionsPanel::Arrange() {
        using exui::Layout;
        std::vector<Layout> rows;
        for (const SliderRow& row : sliderRows)
            rows.push_back(Layout::Row({{*row.label, labelWidth}, {*row.slider, 0, 26}, {*row.value, 80}}, 8, 30));
        if (scaleLabel != nullptr)
            rows.push_back(Layout::Row({{*scaleLabel, labelWidth}, {*scale, 200}, Layout::Row({})}, 8, 30));
        Layout::Column(std::move(rows), 7).Apply({0, 0, GetWidth(), BASE_HEIGHT});
        status->SetBounds(0, BASE_HEIGHT + 6, GetWidth(), 24);
    }
    void GameOptionsPanel::OnBoundsChanged() { Arrange(); }
}
