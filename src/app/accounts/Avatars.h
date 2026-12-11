#pragma once

#include "app/system/Pixels.h"

#include <core/auth/account.hpp>
#include <core/base/cancellation.hpp>

#include <array>
#include <memory>
#include <string>

namespace Avatars {

    enum class Style { Bust, Head, Cube };

    struct StyleOption {
        Style value;
        const char* label;
    };

    inline constexpr std::array<StyleOption, 3> STYLE_OPTIONS = {{
            {Style::Bust, "上半身"},
            {Style::Head, "头部"},
            {Style::Cube, "立体头部"},
    }};

    Style style();
    void setStyle(Style style);
    std::shared_ptr<const Pixels> bust(const b_launcher_base::auth::account& account);
    std::shared_ptr<const Pixels> head(const b_launcher_base::auth::account& account);
    std::shared_ptr<const Pixels> cube(const b_launcher_base::auth::account& account);
    std::shared_ptr<const Pixels> loadSkinImage(const std::string& url, b_launcher_base::cancellation_token token);
    std::shared_ptr<const Pixels> extractFace(const Pixels& skin);
    void refresh(const std::string& key);
    void poll();
    void shutdown();
}
