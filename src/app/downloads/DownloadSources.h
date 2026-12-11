#pragma once

#include <core/network/mirror_provider.hpp>

#include <array>
#include <memory>

namespace DownloadSources {

    enum class Kind { Minecraft, Assets, Modrinth, CurseForge };

    struct KindOption {
        Kind kind;
        const char* key;
        const char* label;
    };

    inline constexpr std::array<KindOption, 4> KINDS = {{
            {Kind::Minecraft, "Minecraft", "Minecraft"},
            {Kind::Assets, "Assets", "资源文件"},
            {Kind::Modrinth, "Modrinth", "Modrinth"},
            {Kind::CurseForge, "CurseForge", "CurseForge"},
    }};

    struct OrderOption {
        b_launcher_base::net::source_order value;
        const char* label;
    };

    inline constexpr std::array<OrderOption, 3> ORDERS = {{
            {b_launcher_base::net::source_order::mirror_first, "镜像源优先"},
            {b_launcher_base::net::source_order::official_first, "官方源优先"},
            {b_launcher_base::net::source_order::official_only, "仅官方源"},
    }};

    b_launcher_base::net::source_order order(Kind kind);
    void setOrder(Kind kind, b_launcher_base::net::source_order value);

    std::shared_ptr<b_launcher_base::net::mirror_provider> provider();
    void apply();
}
