#pragma once

#include <core/base/cancellation.hpp>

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
            {"fallback", "只补全没有皮肤的玩家"},
            {"override", "强制使用自定义皮肤"},
    }};

    inline constexpr std::array<Option, 3> SKIN_SOURCES = {{
            {"mojang", "Mojang"},
            {"littleskin", "LittleSkin"},
            {"custom", "自定义"},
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
    std::string resolve(Plan& plan, b_launcher_base::cancellation_token token);
    std::filesystem::path jarIn(const std::filesystem::path& directory);
    std::vector<std::string> arguments(const std::filesystem::path& jar, const Plan& plan);
    std::string extract(const std::filesystem::path& jar);
}
