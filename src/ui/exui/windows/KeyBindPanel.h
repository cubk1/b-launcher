#pragma once

#include "ui/exui/Widget.h"
#include <cstdint>
#include <filesystem>

namespace exui { class Button; class CheckBox; class ComboBox; class EditBox; class Label; class ListView; class KeyBoard; }

namespace ForgottenMelody {
    class KeyBindPanel : public exui::Panel {
    public:
        enum : uint32_t { DEVICE = 1, GROUP, SEARCH, ALL_KEYS, BOARD, BINDINGS, CHANGE, UNBIND, CANCEL, STATUS, CONFLICTS, COPY };
        KeyBindPanel();
        void SetFile(std::filesystem::path file, bool legacy = false);
        void Refresh();
        void applyLanguage();
        bool HandleInput(UINT msg, WPARAM wp, LPARAM lp);

    protected:
        void OnBoundsChanged() override;

    private:
        exui::ComboBox *device, *group;
        exui::EditBox* search;
        exui::KeyBoard* board;
        exui::ListView* bindings;
        exui::Button *allKeys, *change, *unbind, *cancel;
        exui::Button* copy;
        exui::CheckBox* onlyConflicts;
        exui::Label *status, *searchLabel;
        std::filesystem::path file;
        bool legacy = false;
        bool savedNotice = false;
        std::string groupKey, keyFilter, capturing, notice;
        std::vector<std::string> groupKeys, rowKeys;
        std::vector<std::vector<std::wstring>> shown;
        uint64_t localeGeneration = 0;
        int deviceWidth = 70, groupWidth = 125, searchLabelWidth = 28;
        int onlyConflictsWidth = 74, allKeysWidth = 80;
        int changeWidth = 90, unbindWidth = 80, copyWidth = 80, cancelWidth = 90;
        int statusColumnWidth = 55;
        std::string Selected() const;
        void Assign(const std::string& key);
        void Capture();
        void CancelCapture();
        void UpdateMetrics();
        void Arrange();
    };

    void showKeyBinds(HWND parent, const std::string& instance);
}
