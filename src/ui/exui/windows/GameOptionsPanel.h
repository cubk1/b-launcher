#pragma once

#include "ui/exui/Widget.h"
#include "app/launch/GameOptions.h"

namespace exui { class Slider; class ComboBox; class Label; }

namespace ForgottenMelody {
    // Shared rows for a directory's options.txt and an instance's private options file.
    class GameOptionsPanel : public exui::Panel {
    public:
        static constexpr int BASE_HEIGHT = 178;
        GameOptionsPanel();
        void SetFile(std::filesystem::path file);
        void Refresh();
        int PreferredHeight() const;
        void OnPaint(Gdiplus::Graphics&) override;

    private:
        struct SliderRow {
            GameOptions::Option option;
            std::string unit;
            exui::Label* label = nullptr;
            exui::Slider* slider = nullptr;
            exui::Label* value = nullptr;
        };
        std::vector<SliderRow> sliderRows;
        exui::Label* scaleLabel = nullptr;
        exui::ComboBox* scale = nullptr;
        exui::Label* status = nullptr;
        std::vector<int> scales;
        std::filesystem::path file;
        std::wstring error;
        void Save(GameOptions::Option option, int value);
        void Arrange();
    };
}
