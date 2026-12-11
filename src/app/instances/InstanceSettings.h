#pragma once

#include "app/instances/Instances.h"

#include <core/java/java_detect.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// The parts of an instance's settings that are typed or chosen, shared by both interfaces.
namespace InstanceSettings {

    struct Choice {
        const char* label;
        const char* key;
    };

    inline constexpr std::array<Choice, 4> VISIBILITY_OPTIONS = {{
            {"保持不变", ""},
            {"最小化", "minimize"},
            {"隐藏，游戏退出后恢复", "hide"},
            {"关闭启动器", "close"},
    }};

    inline constexpr std::array<Choice, 5> PRIORITY_OPTIONS = {{
            {"低", "low"},
            {"低于正常", "below-normal"},
            {"正常", ""},
            {"高于正常", "above-normal"},
            {"高", "high"},
    }};

    inline constexpr std::array<Choice, 5> LOGIN_OPTIONS = {{
            {"任意账户", ""},
            {"仅微软账户", "microsoft"},
            {"仅离线账户", "offline"},
            {"第三方登录：Authlib Injector", "yggdrasil"},
            {"第三方登录：统一通行证", "nide8"},
    }};

    // Editable arguments: quote empty/whitespace values and double literal quotes inside quoted values.
    // NAME=value items in one line, quoted like arguments; items without a name are dropped.
    std::string joinEnvironment(const std::vector<std::pair<std::string, std::string>>& variables);
    std::vector<std::pair<std::string, std::string>> splitEnvironment(const std::string& text);

    // A positive number of at most five digits, such as a window size.
    std::optional<int> parseSize(const std::string& text);
    // Megabytes of memory, at least 256; 0 when the text is not a size.
    uint32_t parseMegabytes(const std::string& text);
    // The memory an instance gets when it sets none: a quarter of the computer's, from 2 GB to 6 GB.
    uint32_t automaticMemory(uint32_t totalMb);

    // Whether the default isolation gives the instance a game directory of its own.
    bool isolatedByDefault(const Instances::Entry& entry);

    // The Java installations found, with names that tell them apart.
    struct JavaOption {
        std::string label;
        std::filesystem::path path;
    };
    std::vector<JavaOption> javaOptions();
    // Whether a chosen path is that installation: its java, its javaw or its home.
    bool isJava(const std::filesystem::path& chosen, const b_launcher_base::java::java_installation& java);

    // A suggested instance name for an imported modpack; still validated by Instances::checkId.
    std::string modpackName(const std::string& title);
    std::string optionsFile(const std::string& text);
    std::string versionOptionsFile(const std::string& minecraft);
}
