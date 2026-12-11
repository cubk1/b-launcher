#pragma once

#include <array>
#include <functional>
#include <string>
#include <string_view>

namespace Language {

    struct Option {
        const char* code;
        const char* labelKey;
    };

    inline constexpr std::array<Option, 4> OPTIONS = {{
            {"auto", "language.auto"},
            {"zh-CN", "language.zh_CN"},
            {"zh-HK", "language.zh_HK"},
            {"en-US", "language.en_US"},
    }};

    void init();
    std::string setting();
    std::string_view active();
    void set(const std::string& code);
    void onChange(std::function<void()> listener);
    void clearListeners();
}
