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

namespace ForgottenMelody {
    GameOptionsPanel::GameOptionsPanel() {
        m_paints = true;
        uint32_t nextSliderId = 1;
        for (const auto& spec : GameOptions::OPTIONS) {
            auto* label = &Add<exui::Label>(0, 0, 0, 0, I18n::trw(spec.label));
            if (spec.id == GameOptions::Option::GuiScale) {
                scaleLabel = label;
                continue;
            }
            auto* slider = &Add<exui::Slider>();
            slider->SetId(nextSliderId++);
            slider->SetRange(spec.low, spec.high);
            auto* valueLabel = &Add<exui::Label>();
            valueLabel->SetAlignment(Gdiplus::StringAlignmentFar, Gdiplus::StringAlignmentCenter);
            size_t rowIndex = sliderRows.size();
            sliderRows.push_back(SliderRow{spec.id, spec.unit, label, slider, valueLabel});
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
        for (int value : scales) choices.push_back(value == 0 ? L"自动" : std::to_wstring(value) + L"x");
        scale->SetItems(choices);
        scale->SetSelectedIndex((int) (std::find(scales.begin(), scales.end(), current) - scales.begin()));
        if (scale->IsEnabled() != enabled) scale->SetEnabled(enabled);
        std::wstring text = running ? L"游戏正在使用这些设置，退出游戏后才能修改" : error;
        if (status->GetCaption() != text) status->SetCaption(text);
        status->SetTooltipText(text);
        status->SetVisible(!text.empty());
        Arrange();
    }

    int GameOptionsPanel::PreferredHeight() const { return BASE_HEIGHT + (status->IsVisible() ? 30 : 0); }

    void GameOptionsPanel::Arrange() {
        using exui::Layout;
        std::vector<Layout> rows;
        for (const SliderRow& row : sliderRows)
            rows.push_back(Layout::Row({{*row.label, 95}, {*row.slider, 0, 26}, {*row.value, 75}}, 8, 30));
        if (scaleLabel != nullptr)
            rows.push_back(Layout::Row({{*scaleLabel, 95}, {*scale, 200}, Layout::Row({})}, 8, 30));
        Layout::Column(std::move(rows), 7).Apply({0, 0, GetWidth(), BASE_HEIGHT});
        status->SetBounds(0, BASE_HEIGHT + 6, GetWidth(), 24);
    }
    void GameOptionsPanel::OnPaint(Gdiplus::Graphics&) { Arrange(); }
}
