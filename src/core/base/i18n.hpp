#pragma once

#include <core/base/format.hpp>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>

namespace b_launcher_base::i18n
{

inline constexpr std::string_view DEFAULT_LOCALE = "zh-CN";

inline constexpr std::uint32_t
fnv1a_32 (std::string_view text) noexcept
{
  std::uint32_t h = 2166136261u;
  for (char c : text)
    {
      h ^= static_cast<unsigned char> (c);
      h *= 16777619u;
    }
  return h;
}

struct key_id
{
  std::uint32_t value = 0;

  constexpr key_id () noexcept = default;
  explicit constexpr key_id (std::uint32_t hash) noexcept : value (hash) {}

  template <std::size_t N>
  consteval key_id (const char (&literal)[N]) noexcept
      : value (N <= 1 ? 0u : fnv1a_32 (std::string_view (literal, N - 1)))
  {
  }

  constexpr bool
  empty () const noexcept
  {
    return value == 0;
  }

  explicit constexpr
  operator bool () const noexcept
  {
    return value != 0;
  }

  constexpr bool operator== (const key_id &) const noexcept = default;
};

// Compile-time hashed translation key (dead-strips the literal from .rdata).
template <std::size_t N>
inline consteval key_id
key (const char (&literal)[N]) noexcept
{
  return key_id (literal);
}

// Marks a deferred string translation key literal (for tables that may mix
// translation keys with raw display strings).
inline constexpr std::string_view
trKey (std::string_view k) noexcept
{
  return k;
}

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

// Lock-free, zero-allocation lookup by compile-time key_id or string literal.
// String literals bind via key_id's consteval constructor so the literal itself
// is not emitted into .rdata. Falls back active -> zh-CN -> empty.
std::string_view tr (key_id id) noexcept;

// Runtime string lookup (for dynamic keys or mixed key/literal tables).
// Falls back active -> zh-CN -> text itself.
std::string_view tr_runtime (std::string_view text) noexcept;

namespace detail
{

inline std::string_view
to_string_view (const char *text) noexcept
{
  return text != nullptr ? std::string_view (text) : std::string_view ();
}

template <typename T>
  requires (!std::is_same_v<std::remove_cvref_t<T>, const char *>
            && !std::is_same_v<std::remove_cvref_t<T>, char *>)
inline std::string_view
to_string_view (const T &text) noexcept
{
  return std::string_view (text);
}

template <typename T>
concept runtime_key_text
    = std::convertible_to<const T &, std::string_view>
      && !std::is_array_v<std::remove_reference_t<T>>
      && !std::is_null_pointer_v<std::remove_cvref_t<T>>;

}

template <detail::runtime_key_text T>
inline std::string_view
tr (const T &text) noexcept
{
  return tr_runtime (detail::to_string_view (text));
}

template <typename... Args>
std::string
trf (key_id id, const Args &...args)
{
  return sformat (tr (id), args...);
}

template <detail::runtime_key_text T, typename... Args>
std::string
trf (const T &text, const Args &...args)
{
  return sformat (tr_runtime (detail::to_string_view (text)), args...);
}

std::wstring utf8_to_wide (std::string_view text);

inline std::wstring
trw (key_id id)
{
  return utf8_to_wide (tr (id));
}

template <detail::runtime_key_text T>
inline std::wstring
trw (const T &text)
{
  return utf8_to_wide (tr_runtime (detail::to_string_view (text)));
}

template <typename... Args>
std::wstring
trwf (key_id id, const Args &...args)
{
  return utf8_to_wide (trf (id, args...));
}

template <detail::runtime_key_text T, typename... Args>
std::wstring
trwf (const T &text, const Args &...args)
{
  return utf8_to_wide (trf (text, args...));
}

}

namespace I18n = b_launcher_base::i18n;
