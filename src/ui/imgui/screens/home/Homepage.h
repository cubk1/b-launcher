#pragma once

#include <string>
#include <vector>

namespace Homepage {

    constexpr int SOURCE_NONE = 0;
    constexpr int SOURCE_PRESET = 1;
    constexpr int SOURCE_FILE = 2;
    constexpr int SOURCE_URL = 3;
    constexpr int SOURCE_ANNOUNCEMENT = 4;

    int source();
    std::vector<std::string> optionIds();
    std::string currentOptionId();
    std::string optionLabel(const std::string& optionId);
    std::string presetOptionFor(const std::string& storedPreset);
    std::string storedPresetFor(const std::string& optionId);
    void chooseOption(const std::string& optionId);
    std::string choice();
    std::string url();
    void setUrl(const std::string& value);
    std::string file();
    void setFile(const std::string& value);
    void reload();
    bool launchShown();
    bool column(float& top, float& bottom);

    void draw(float left, float top, float right, float bottom, float reserve, bool blocked);
    void poll();
    void shutdown();
}
