#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Appearance {

    struct Theme {
        std::string key;
        std::string label;
        bool builtIn = false;
    };

    const std::vector<Theme>& themes();
    void load();
    const Theme& theme();
    void setTheme(const std::string& key);

    uint32_t accent();
    void setAccent(uint32_t argb);
    uint32_t defaultAccent();

    const std::vector<int>& zooms();
    int zoom();
    void setZoom(int percent);

    bool backgroundImage();
    void setBackgroundImage(bool on);

    bool uiSounds();
    void setUiSounds(bool on);
    int uiSoundVolume();
    void setUiSoundVolume(int percent);
    std::string customSound(int kind);
    bool setCustomSound(int kind, const std::string& path, std::string* error = nullptr);
    int customSoundCount();
    bool hasCustomSoundSettings();
    void resetCustomSounds();
    uint64_t customSoundRevision();
    bool rememberWindow();
    void setRememberWindow(bool on);
    bool systemFrame();
    void setSystemFrame(bool on);
    bool systemFrameRunning();

    const char* defaultWindowTitle();
    std::string customWindowTitle();
    std::string windowTitle();
    void setWindowTitle(const std::string& title);
    const char* defaultBrandTitle();
    std::string customBrandTitle();
    std::string brandTitle();
    void setBrandTitle(const std::string& title);
}
