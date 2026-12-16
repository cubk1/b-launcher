#pragma once

#include <core/base/i18n.hpp>

#include <string>

// CMake gives the version; a build without it says 0.0.0.
#ifndef B_LAUNCHER_VERSION
#define B_LAUNCHER_VERSION "0.0.0"
#endif

#ifndef B_LAUNCHER_DISCORD_CLIENT_ID
#define B_LAUNCHER_DISCORD_CLIENT_ID "1581696690937790537"
#endif

namespace About {

    // The launcher and where it comes from, the same in both interfaces.
    inline constexpr const char* NAME = "B Launcher";
    // The name with the trademark sign, as the launcher shows it as a title.
    inline constexpr const char* BRAND = "B Launcher\xE2\x84\xA2";
    inline constexpr const char* VERSION = B_LAUNCHER_VERSION;
    inline constexpr const char* DISCORD_CLIENT_ID = B_LAUNCHER_DISCORD_CLIENT_ID;
    // For the 关于 page only: "v0.4.0 (abc1234)", or "v0.4.0" when the build has no git hash.
    std::string versionLabel();
    inline constexpr const char* AUTHOR = "cubk";
    inline constexpr const char* AUTHOR_URL = "https://cubk.cn/";
    inline constexpr const char* REPOSITORY = "cubk1/b-launcher";
    inline constexpr const char* REPOSITORY_URL = "https://github.com/cubk1/b-launcher";
    inline constexpr const char* RELEASES_URL = "https://github.com/cubk1/b-launcher/releases";

    struct Link {
        const char* name;
        const char* value;
        const char* url;
    };

    // What 关于 lists: the project, who it thanks and what it is built on.
    inline constexpr Link PROJECT[] = {
            {I18n::trKey("common.author").data(), AUTHOR, AUTHOR_URL},
            {"GitHub", REPOSITORY, REPOSITORY_URL},
    };
    inline constexpr Link THANKS[] = {
            {"BMCLAPI", I18n::trKey("system.about.thanks.bmclapi").data(), "https://www.bangbang93.com/"},
            {"PCL", I18n::trKey("system.about.thanks.pcl").data(), "https://github.com/Meloong-Git/PCL"},
            {I18n::trKey("system.about.thanks.mcmod_name").data(), I18n::trKey("system.about.thanks.mcmod").data(),
             "https://www.mcmod.cn/"},
    };
    inline constexpr Link CREDITS[] = {
            {"Dear ImGui", "MIT", "https://github.com/ocornut/imgui"},
            {"FreeType", "FreeType License", "https://freetype.org"},
            {"libcurl", "curl License", "https://curl.se"},
            {"zlib-ng", "zlib License", "https://github.com/zlib-ng/zlib-ng"},
            {"minizip-ng", "zlib License", "https://github.com/zlib-ng/minizip-ng"},
            {"JSON for Modern C++", "MIT", "https://github.com/nlohmann/json"},
            {"reproc", "MIT", "https://github.com/DaanDeMeyer/reproc"},
            {"stb", "MIT", "https://github.com/nothings/stb"},
            {"nanosvg", "zlib License", "https://github.com/memononen/nanosvg"},
            {"libzt", "BUSL-1.1", "https://github.com/zerotier/libzt"},
            {"Font Awesome Free", "SIL OFL 1.1", "https://fontawesome.com"},
            {"Duktape", "MIT", "https://duktape.org"},
    };
}
