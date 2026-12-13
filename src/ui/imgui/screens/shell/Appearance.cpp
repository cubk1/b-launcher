#include "ui/imgui/screens/shell/Appearance.h"
#include "app/system/About.h"
#include "app/system/Config.h"
#include "app/system/Customization.h"
#include "ui/imgui/screens/shell/EmbeddedSounds.h"
#include "ui/imgui/screens/theme/ThemeRuntime.h"
#include "ui/imgui/screens/theme/ThemeSounds.h"
#include "ui/imgui/screens/theme/ThemeStore.h"
#include "ui/imgui/theme/ThemePaintSpec.h"

#include "ui/imgui/panel/UiSound.h"

#include <core/base/fs.hpp>
#include <core/base/i18n.hpp>
#include <core/base/json.hpp>
#include <core/base/strings.hpp>
#include <algorithm>
#include <cstdio>
#include <charconv>

namespace Appearance {

    namespace {
        constexpr uint32_t DEFAULT_ACCENT = 0xFF4F7DFFu;
        constexpr size_t MAX_CUSTOM_SOUND_BYTES = (size_t) 4 << 20;
        constexpr const char* SOUND_KEYS[UiSound::KIND_COUNT] = {"press", "tick", "release", "page", "pulse"};

        const char* const DEFAULT_THEME = "plain";

        std::vector<Theme> listed;
        Theme shown;
        uint64_t soundRevision = 1;

        std::string text(const char* key, const std::string& fallback) {
            return b_launcher_base::json_text(Config::data(), key, fallback);
        }

        std::string hex(uint32_t argb) {
            char out[8];
            std::snprintf(out, sizeof(out), "#%06X", argb & 0x00FFFFFFu);
            return out;
        }

        bool parseHex(const std::string& value, uint32_t& argb) {
            if (value.size() != 7 || value[0] != '#') {
                return false;
            }
            uint32_t rgb = 0;
            const char* end = value.data() + value.size();
            auto parsed = std::from_chars(value.data() + 1, end, rgb, 16);
            if (parsed.ec != std::errc() || parsed.ptr != end) {
                return false;
            }
            argb = 0xFF000000u | rgb;
            return true;
        }

    }

    const std::vector<Theme>& themes() {
        ThemeStore::rescanIfStale();
        listed.clear();
        for (const ThemeStore::Entry& entry : ThemeStore::entries()) {
            listed.push_back({entry.id, entry.name, entry.builtIn});
        }
        return listed;
    }

    void load() {
        ThemeStore::rescan();
        uint32_t color = DEFAULT_ACCENT;
        parseHex(text("accent", ""), color);
        ThemeRuntime::setUserAccent(color);
        std::string saved = text("theme", DEFAULT_THEME);
        ThemeRuntime::install(ThemeStore::find(saved) != nullptr ? saved : std::string(DEFAULT_THEME));
        ThemeRuntime::commit();
        const float volume = 0.32f;
        UiSound::load(UiSound::PRESS, EmbeddedSounds::press, EmbeddedSounds::pressSize, volume);
        UiSound::load(UiSound::TICK, EmbeddedSounds::tick, EmbeddedSounds::tickSize, volume);
        UiSound::load(UiSound::RELEASE, EmbeddedSounds::release, EmbeddedSounds::releaseSize, volume);
        UiSound::load(UiSound::PAGE, EmbeddedSounds::page, EmbeddedSounds::pageSize, volume);
        UiSound::load(UiSound::PULSE, EmbeddedSounds::pulse, EmbeddedSounds::pulseSize, volume);
        UiSound::enabled = uiSounds();
        UiSound::setVolume((float) uiSoundVolume() / 100.0f);
        ThemeSounds::sync();
        UiSound::warmup();
    }

    const Theme& theme() {
        const ThemeStore::Entry* entry = ThemeStore::find(ThemeRuntime::current());
        shown = entry != nullptr ? Theme{entry->id, entry->name, entry->builtIn}
                                 : Theme{ThemeRuntime::current(), ThemeRuntime::current(), false};
        return shown;
    }

    void setTheme(const std::string& key) {
        if (Customization::themeLocked() || key == ThemeRuntime::current() || ThemeStore::find(key) == nullptr) {
            return;
        }
        ThemeRuntime::install(key);
        Config::data()["theme"] = key;
        Config::save();
    }

    uint32_t accent() {
        return ThemeRuntime::userAccent();
    }

    void setAccent(uint32_t argb) {
        ThemeRuntime::setUserAccent(0xFF000000u | argb);
        Config::data()["accent"] = hex(argb);
        Config::save();
    }

    uint32_t defaultAccent() {
        return DEFAULT_ACCENT;
    }

    const std::vector<int>& zooms() {
        static const std::vector<int> options = {75, 100, 125, 150, 175, 200};
        return options;
    }

    int zoom() {
        const nlohmann::json& doc = Config::data();
        auto value = doc.find("zoom");
        int percent = value != doc.end() && value->is_number_integer() ? value->get<int>() : 100;
        return percent < 75 ? 75 : percent > 200 ? 200 : percent;
    }

    void setZoom(int percent) {
        percent = percent < 75 ? 75 : percent > 200 ? 200 : percent;
        if (percent == zoom()) {
            return;
        }
        Config::data()["zoom"] = percent;
        Config::save();
    }

    bool backgroundImage() {
        const nlohmann::json& doc = Config::data();
        auto it = doc.find("backgroundImage");
        if (it != doc.end() && it->is_boolean()) {
            return it->get<bool>();
        }
        return ThemePaintSpec::current().background.enabled == 1;
    }

    void setBackgroundImage(bool on) {
        Config::data()["backgroundImage"] = on;
        Config::save();
    }

    bool uiSounds() {
        return b_launcher_base::json_bool(Config::data(), "uiSounds", true);
    }

    void setUiSounds(bool on) {
        UiSound::enabled = on;
        Config::data()["uiSounds"] = on;
        Config::save();
        if (!on) {
            UiSound::stopPlayback();
        } else {
            UiSound::warmup();
        }
    }

    int uiSoundVolume() {
        const nlohmann::json& doc = Config::data();
        auto value = doc.find("uiSoundVolume");
        int percent = value != doc.end() && value->is_number_integer() ? value->get<int>() : 100;
        return std::clamp(percent, 0, 200);
    }

    void setUiSoundVolume(int percent) {
        percent = std::clamp(percent, 0, 200);
        if (percent == uiSoundVolume()) {
            return;
        }
        if (percent == 100) {
            Config::data().erase("uiSoundVolume");
        } else {
            Config::data()["uiSoundVolume"] = percent;
        }
        UiSound::setVolume((float) percent / 100.0f);
        Config::save();
    }

    std::string customSound(int kind) {
        if (kind < 0 || kind >= UiSound::KIND_COUNT) {
            return {};
        }
        const nlohmann::json& doc = Config::data();
        auto it = doc.find("uiCustomSounds");
        if (it == doc.end() || !it->is_object()) {
            return {};
        }
        return b_launcher_base::json_text(*it, SOUND_KEYS[kind], "");
    }

    bool setCustomSound(int kind, const std::string& path, std::string* error) {
        if (kind < 0 || kind >= UiSound::KIND_COUNT) {
            return false;
        }
        if (!path.empty()) {
            auto bytes = b_launcher_base::fs::read_file(b_launcher_base::path_from_utf8(path));
            if (!bytes) {
                if (error != nullptr) {
                    *error = std::string(I18n::tr("ui.settings.launcher.sound_read_failed"));
                }
                return false;
            }
            if (bytes->size() > MAX_CUSTOM_SOUND_BYTES) {
                if (error != nullptr) {
                    *error = std::string(I18n::tr("ui.settings.launcher.sound_too_large"));
                }
                return false;
            }
            if (!UiSound::validWav((const unsigned char*) bytes->data(), (unsigned int) bytes->size())) {
                if (error != nullptr) {
                    *error = std::string(I18n::tr("ui.settings.launcher.sound_invalid_wav"));
                }
                return false;
            }
        }
        nlohmann::json& doc = Config::data();
        if (path.empty()) {
            if (auto it = doc.find("uiCustomSounds"); it != doc.end() && it->is_object()) {
                it->erase(SOUND_KEYS[kind]);
                if (it->empty()) {
                    doc.erase(it);
                }
            }
        } else {
            if (!doc.contains("uiCustomSounds") || !doc["uiCustomSounds"].is_object()) {
                doc["uiCustomSounds"] = nlohmann::json::object();
            }
            doc["uiCustomSounds"][SOUND_KEYS[kind]] = path;
        }
        Config::save();
        ++soundRevision;
        ThemeSounds::sync();
        return true;
    }

    int customSoundCount() {
        int count = 0;
        for (int kind = 0; kind < UiSound::KIND_COUNT; kind++) {
            if (!customSound(kind).empty()) {
                count++;
            }
        }
        return count;
    }

    bool hasCustomSoundSettings() {
        return uiSoundVolume() != 100 || customSoundCount() > 0;
    }

    void resetCustomSounds() {
        nlohmann::json& doc = Config::data();
        bool changed = false;
        if (doc.contains("uiCustomSounds")) {
            doc.erase("uiCustomSounds");
            changed = true;
        }
        if (doc.contains("uiSoundVolume")) {
            doc.erase("uiSoundVolume");
            changed = true;
        }
        UiSound::setVolume(1.0f);
        if (changed) {
            Config::save();
        }
        ++soundRevision;
        ThemeSounds::sync();
    }

    uint64_t customSoundRevision() {
        return soundRevision;
    }

    bool rememberWindow() {
        return b_launcher_base::json_bool(Config::data(), "rememberWindow", true);
    }

    void setRememberWindow(bool on) {
        Config::data()["rememberWindow"] = on;
        Config::save();
    }

    bool systemFrame() {
        return b_launcher_base::json_bool(Config::data(), "systemFrame");
    }

    void setSystemFrame(bool on) {
        Config::data()["systemFrame"] = on;
        Config::save();
    }

    bool systemFrameRunning() {
        static const bool running = systemFrame();
        return running;
    }

    const char* defaultWindowTitle() {
        return About::NAME;
    }

    std::string customWindowTitle() {
        return text("windowTitle", "");
    }

    std::string windowTitle() {
        std::string custom = customWindowTitle();
        if (custom.empty() && !Customization::windowTitle().empty()) {
            return Customization::windowTitle();
        }
        return custom.empty() ? std::string(defaultWindowTitle()) : custom;
    }

    void setWindowTitle(const std::string& title) {
        Config::data()["windowTitle"] = title;
        Config::save();
    }

    const char* defaultBrandTitle() {
        return About::BRAND;
    }

    std::string customBrandTitle() {
        return text("brandTitle", "");
    }

    std::string brandTitle() {
        std::string custom = customBrandTitle();
        if (custom.empty() && !Customization::brandTitle().empty()) {
            return Customization::brandTitle();
        }
        return custom.empty() ? std::string(defaultBrandTitle()) : custom;
    }

    void setBrandTitle(const std::string& title) {
        Config::data()["brandTitle"] = title;
        Config::save();
    }
}
