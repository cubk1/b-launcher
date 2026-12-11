#pragma once

#include "ui/exui/Widget.h"
#include "app/launch/GameOptions.h"

#include <cstdint>

namespace exui { class Slider; class ComboBox; class Label; }

namespace ForgottenMelody {
    // Shared rows for a directory's options.txt and an instance's private options file.
    class GameOptionsPanel : public exui::Panel {
    public:
        static constexpr int BASE_HEIGHT = 178;
        GameOptionsPanel();
        void SetFile(std::filesystem::path file);
        void Refresh();
        void applyLanguage();
        int PreferredHeight() const;

    protected:
        void OnBoundsChanged() override;

    private:
        struct SliderRow {
            GameOptions::Option option;
            const char* labelKey = nullptr;
            std::string unit;
            exui::Label* label = nullptr;
            exui::Slider* slider = nullptr;
            exui::Label* value = nullptr;
        };
        std::vector<SliderRow> sliderRows;
        const char* scaleLabelKey = nullptr;
        exui::Label* scaleLabel = nullptr;
        exui::ComboBox* scale = nullptr;
        exui::Label* status = nullptr;
        std::vector<int> scales;
        std::filesystem::path file;
        std::wstring error;
        int labelWidth = 95;
        uint64_t localeGeneration = 0;
        void Save(GameOptions::Option option, int value);
        void UpdateMetrics();
        void Arrange();
    };
}
