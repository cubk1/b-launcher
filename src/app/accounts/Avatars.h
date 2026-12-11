#pragma once

#include "app/system/Pixels.h"

#include <core/auth/account.hpp>
#include <core/base/cancellation.hpp>
#include <core/base/i18n.hpp>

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
            {Style::Bust, I18n::trKey("accounts.avatar.bust").data()},
            {Style::Head, I18n::trKey("accounts.avatar.head").data()},
            {Style::Cube, I18n::trKey("accounts.avatar.cube").data()},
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
