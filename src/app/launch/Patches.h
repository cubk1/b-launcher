#pragma once

#include <core/base/cancellation.hpp>
#include <core/base/i18n.hpp>

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Patches {

    struct Option {
        const char* value;
        const char* label;
    };

    inline constexpr std::array<Option, 2> SKIN_MODES = {{
            {"fallback", I18n::trKey("launch.patch.skin_mode.fallback").data()},
            {"override", I18n::trKey("launch.patch.skin_mode.override").data()},
    }};

    inline constexpr std::array<Option, 3> SKIN_SOURCES = {{
            {"mojang", "Mojang"},
            {"littleskin", "LittleSkin"},
            {"custom", I18n::trKey("common.custom").data()},
    }};

    bool all();
    void setAll(bool on);
    bool enabled(const std::optional<bool>& instance);

    std::string value(const std::string& key);
    void setValue(const std::string& key, const std::string& value);
    bool flag(const std::string& key);
    void setFlag(const std::string& key, bool on);
    std::optional<std::filesystem::path> pickImage(const std::string& current, bool png,
                                                   const std::filesystem::path& fallbackDirectory);

    struct Plan {
        std::vector<std::pair<std::string, std::string>> values;
        std::string player;
    };

    Plan plan();
    Plan windowTitlePlan(const std::string& title);
    void setPlanValue(Plan& plan, const std::string& key, const std::string& value);
    std::string resolve(Plan& plan, b_launcher_base::cancellation_token token);
    std::filesystem::path jarIn(const std::filesystem::path& directory);
    std::vector<std::string> arguments(const std::filesystem::path& jar, const Plan& plan);
    std::string extract(const std::filesystem::path& jar);
}
