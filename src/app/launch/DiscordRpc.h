#pragma once

#include <chrono>
#include <ctime>
#include <string_view>

namespace DiscordRpc {

    // A default activity represents the launcher. Running game session IDs start at 1.
    struct Activity {
        int session = 0;
        std::string_view name;
        std::string_view minecraft;
        std::time_t started = 0;
    };

    void poll(const Activity& activity = {}, std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now());
    void clear();
}
