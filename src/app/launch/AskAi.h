#pragma once

#include <cstddef>
#include <functional>
#include <span>
#include <string>

namespace AskAi {

    struct Service {
        const char* key;
        const char* name;
        const char* icon;
        const char* home;
        size_t limit; // URL length, zero for clipboard-only services.
        bool prefill = true;
    };

    std::span<const Service> services();
    std::string nameOf(const std::string& key);
    std::string chosen();
    void setChosen(const std::string& key);
    size_t budget(const std::string& key);
    // Returns a deferred browser action when the user needs time to read the paste instructions.
    std::function<void()> ask(const std::string& key, const std::string& prompt);
}
