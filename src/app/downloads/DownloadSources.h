#pragma once

#include <core/base/i18n.hpp>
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
            {Kind::Assets, "Assets", I18n::trKey("downloads.sources.assets").data()},
            {Kind::Modrinth, "Modrinth", "Modrinth"},
            {Kind::CurseForge, "CurseForge", "CurseForge"},
    }};

    struct OrderOption {
        b_launcher_base::net::source_order value;
        const char* label;
    };

    inline constexpr std::array<OrderOption, 3> ORDERS = {{
            {b_launcher_base::net::source_order::mirror_first, I18n::trKey("downloads.sources.mirror_first").data()},
            {b_launcher_base::net::source_order::official_first,
             I18n::trKey("downloads.sources.official_first").data()},
            {b_launcher_base::net::source_order::official_only, I18n::trKey("downloads.sources.official_only").data()},
    }};

    b_launcher_base::net::source_order order(Kind kind);
    void setOrder(Kind kind, b_launcher_base::net::source_order value);

    std::shared_ptr<b_launcher_base::net::mirror_provider> provider();
    void apply();
}
