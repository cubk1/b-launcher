#pragma once

#include <core/base/format.hpp>

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace b_launcher_base::i18n
{

inline constexpr std::string_view DEFAULT_LOCALE = "zh-CN";

struct locale_info
{
  std::string_view code;
  std::string_view label_key;
};

std::span<const locale_info> supported_locales () noexcept;

// Maps any BCP-47 / POSIX locale tag (e.g. "zh-Hant-HK", "zh_TW.UTF-8",
// "zh-Hans-CN", "en_US.UTF-8") to a supported locale code.
// Empty tags fall back to DEFAULT_LOCALE.
std::string normalize_locale (std::string_view tag);

bool is_supported_locale (std::string_view code) noexcept;

void set_locale (std::string_view locale_code);
std::string_view current_locale () noexcept;
std::string_view accept_language () noexcept;
std::uint64_t generation () noexcept;

// Marks a deferred translation key literal for static validation.
inline constexpr std::string_view
trKey (std::string_view key) noexcept
{
  return key;
}

// Lock-free, zero-allocation lookup. Falls back active -> zh-CN -> key.
std::string_view tr (std::string_view key) noexcept;

template <typename... Args>
std::string
trf (std::string_view key, const Args &...args)
{
  return sformat (tr (key), args...);
}

std::wstring utf8_to_wide (std::string_view text);

inline std::wstring
trw (std::string_view key)
{
  return utf8_to_wide (tr (key));
}

template <typename... Args>
std::wstring
trwf (std::string_view key, const Args &...args)
{
  return utf8_to_wide (trf (key, args...));
}

}

namespace I18n = b_launcher_base::i18n;
