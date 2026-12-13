#pragma once

#include <string>
#include <vector>

namespace ThemeSounds {

    void sync();
    bool themeOverrides(int kind);
    bool themeSilences(int kind);
    const std::vector<std::string>& problems();
}
