#include <core/base/i18n.hpp>
#include <core/base/EmbeddedLocales.h>
#include <core/base/strings.hpp>

#include <nlohmann/json.hpp>
#include <zlib.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace b_launcher_base::i18n
{

namespace
{

constexpr std::array<locale_info, 3> SUPPORTED = {{
    { "zh-CN", "language.zh_CN" },
    { "zh-HK", "language.zh_HK" },
    { "en-US", "language.en_US" },
}};

struct transparent_hash
{
  using is_transparent = void;

  std::size_t
  operator() (std::string_view value) const noexcept
  {
    return std::hash<std::string_view>{}(value);
  }

  std::size_t
  operator() (const std::string &value) const noexcept
  {
    return std::hash<std::string_view>{}(value);
  }
};

struct catalog
{
  std::string code;
  std::unordered_map<std::string, std::string, transparent_hash,
                     std::equal_to<>>
      entries;
};

bool
is_gzip (const unsigned char *data, std::size_t size)
{
  return data != nullptr && size >= 18 && data[0] == 0x1Fu && data[1] == 0x8Bu;
}

bool
inflate_gzip (const unsigned char *data, std::size_t size, std::string &out)
{
  out.clear ();
  if (!is_gzip (data, size) || size > static_cast<std::size_t> (UINT_MAX))
    return false;
  constexpr std::size_t MAX_OUTPUT = 16u * 1024u * 1024u;
  std::uint32_t hint = static_cast<std::uint32_t> (data[size - 4])
                       | (static_cast<std::uint32_t> (data[size - 3]) << 8)
                       | (static_cast<std::uint32_t> (data[size - 2]) << 16)
                       | (static_cast<std::uint32_t> (data[size - 1]) << 24);
  std::size_t initial = std::clamp<std::size_t> (hint, 4096u, 4u * 1024u * 1024u);
  out.resize (initial);

  z_stream stream{};
  stream.next_in = const_cast<Bytef *> (data);
  stream.avail_in = static_cast<uInt> (size);
  if (inflateInit2 (&stream, 16 + MAX_WBITS) != Z_OK)
    {
      out.clear ();
      return false;
    }
  int status = Z_OK;
  std::size_t written = 0;
  while (status == Z_OK)
    {
      if (written == out.size ())
        {
          if (out.size () >= MAX_OUTPUT)
            {
              status = Z_MEM_ERROR;
              break;
            }
          out.resize (std::min (MAX_OUTPUT, out.size () * 2));
        }
      stream.next_out = reinterpret_cast<Bytef *> (out.data () + written);
      stream.avail_out = static_cast<uInt> (out.size () - written);
      status = ::inflate (&stream, Z_NO_FLUSH);
      written = out.size () - stream.avail_out;
    }
  inflateEnd (&stream);
  if (status != Z_STREAM_END)
    {
      out.clear ();
      return false;
    }
  out.resize (written);
  return true;
}

struct store
{
  std::vector<catalog> catalogs;
  const catalog *fallback = nullptr;

  store ()
  {
    catalogs.reserve (EmbeddedLocales::count);
    for (unsigned int i = 0; i < EmbeddedLocales::count; ++i)
      {
        const EmbeddedLocales::File &file = EmbeddedLocales::files[i];
        std::string_view name = file.path != nullptr ? std::string_view (file.path)
                                                     : std::string_view ();
        if (!name.ends_with (".json"))
          continue;
        name.remove_suffix (5);
        std::string raw;
        std::string_view json_text;
        if (is_gzip (file.data, file.size))
          {
            if (!inflate_gzip (file.data, file.size, raw))
              continue;
            json_text = raw;
          }
        else if (file.data != nullptr)
          {
            json_text = std::string_view (
                reinterpret_cast<const char *> (file.data), file.size);
          }
        nlohmann::json parsed = nlohmann::json::parse (
            json_text.begin (), json_text.end (), nullptr, false);
        if (!parsed.is_object ())
          continue;
        catalog cat;
        cat.code = std::string (name);
        cat.entries.reserve (parsed.size ());
        for (auto it = parsed.begin (); it != parsed.end (); ++it)
          {
            if (it.value ().is_string ())
              cat.entries.emplace (it.key (), it.value ().get<std::string> ());
          }
        catalogs.push_back (std::move (cat));
      }
    for (const catalog &cat : catalogs)
      {
        if (cat.code == DEFAULT_LOCALE)
          {
            fallback = &cat;
            break;
          }
      }
    if (fallback == nullptr && !catalogs.empty ())
      fallback = &catalogs.front ();
  }

  const catalog *
  find (std::string_view code) const noexcept
  {
    for (const catalog &cat : catalogs)
      {
        if (cat.code == code)
          return &cat;
      }
    return fallback;
  }
};

const store &
locale_store ()
{
  static const store *instance = new store ();
  return *instance;
}

std::atomic<const catalog *> active_catalog{ nullptr };
std::atomic<std::uint64_t> locale_generation{ 1 };

const catalog *
current_catalog () noexcept
{
  const catalog *cat = active_catalog.load (std::memory_order_acquire);
  if (cat != nullptr)
    return cat;
  const store &s = locale_store ();
  const catalog *expected = nullptr;
  active_catalog.compare_exchange_strong (expected, s.fallback,
                                          std::memory_order_acq_rel);
  return active_catalog.load (std::memory_order_acquire);
}

}

std::span<const locale_info>
supported_locales () noexcept
{
  return SUPPORTED;
}

bool
is_supported_locale (std::string_view code) noexcept
{
  for (const locale_info &info : SUPPORTED)
    {
      if (info.code == code)
        return true;
    }
  return false;
}

std::string
normalize_locale (std::string_view tag)
{
  tag = trim (tag);
  if (tag.empty ())
    return std::string (DEFAULT_LOCALE);

  // Strip POSIX encoding (.UTF-8) and modifier (@euro) and list tail (:en).
  std::size_t cut = tag.find_first_of (".@:;");
  if (cut != std::string_view::npos)
    tag = tag.substr (0, cut);
  if (tag.empty ())
    return std::string (DEFAULT_LOCALE);

  std::string lowered = to_lower (tag);
  std::replace (lowered.begin (), lowered.end (), '_', '-');

  if (lowered == "c" || lowered == "posix")
    return "en-US";

  auto parts = split (lowered, '-');
  if (parts.empty ())
    return std::string (DEFAULT_LOCALE);

  if (parts[0] == "zh")
    {
      for (std::size_t i = 1; i < parts.size (); ++i)
        {
          std::string_view part = parts[i];
          if (part == "hk" || part == "tw" || part == "mo" || part == "hant")
            return "zh-HK";
          if (part == "cn" || part == "sg" || part == "hans")
            return "zh-CN";
        }
      return "zh-CN";
    }
  return "en-US";
}

void
set_locale (std::string_view locale_code)
{
  std::string normalized = is_supported_locale (locale_code)
                               ? std::string (locale_code)
                               : normalize_locale (locale_code);
  const store &s = locale_store ();
  const catalog *next = s.find (normalized);
  const catalog *prev = active_catalog.exchange (next, std::memory_order_acq_rel);
  if (prev != next)
    locale_generation.fetch_add (1, std::memory_order_acq_rel);
}

std::string_view
current_locale () noexcept
{
  const catalog *cat = current_catalog ();
  return cat != nullptr ? std::string_view (cat->code) : DEFAULT_LOCALE;
}

std::string_view
accept_language () noexcept
{
  return current_locale ();
}

std::uint64_t
generation () noexcept
{
  return locale_generation.load (std::memory_order_acquire);
}

std::string_view
tr (std::string_view key) noexcept
{
  const catalog *cat = current_catalog ();
  if (cat != nullptr)
    {
      auto it = cat->entries.find (key);
      if (it != cat->entries.end ())
        return it->second;
    }
  const catalog *fallback = locale_store ().fallback;
  if (fallback != nullptr && fallback != cat)
    {
      auto it = fallback->entries.find (key);
      if (it != fallback->entries.end ())
        return it->second;
    }
  return key;
}

std::wstring
utf8_to_wide (std::string_view text)
{
  std::wstring out;
  out.reserve (text.size ());
  std::size_t i = 0;
  while (i < text.size ())
    {
      unsigned char c = static_cast<unsigned char> (text[i]);
      std::uint32_t cp = 0xFFFDu;
      std::size_t extra = 0;
      if (c < 0x80u)
        {
          cp = c;
          extra = 0;
        }
      else if ((c & 0xE0u) == 0xC0u)
        {
          cp = c & 0x1Fu;
          extra = 1;
        }
      else if ((c & 0xF0u) == 0xE0u)
        {
          cp = c & 0x0Fu;
          extra = 2;
        }
      else if ((c & 0xF8u) == 0xF0u)
        {
          cp = c & 0x07u;
          extra = 3;
        }
      else
        {
          ++i;
          out.push_back (static_cast<wchar_t> (0xFFFDu));
          continue;
        }
      if (i + extra >= text.size ())
        {
          out.push_back (static_cast<wchar_t> (0xFFFDu));
          break;
        }
      bool valid = true;
      for (std::size_t k = 1; k <= extra; ++k)
        {
          unsigned char b = static_cast<unsigned char> (text[i + k]);
          if ((b & 0xC0u) != 0x80u)
            {
              valid = false;
              break;
            }
          cp = (cp << 6) | (b & 0x3Fu);
        }
      if (!valid || cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)
          || (extra == 1 && cp < 0x80u) || (extra == 2 && cp < 0x800u)
          || (extra == 3 && cp < 0x10000u))
        {
          ++i;
          out.push_back (static_cast<wchar_t> (0xFFFDu));
          continue;
        }
      i += 1 + extra;
      if constexpr (sizeof (wchar_t) == 2)
        {
          if (cp <= 0xFFFFu)
            {
              out.push_back (static_cast<wchar_t> (cp));
            }
          else
            {
              cp -= 0x10000u;
              out.push_back (static_cast<wchar_t> (0xD800u + (cp >> 10)));
              out.push_back (static_cast<wchar_t> (0xDC00u + (cp & 0x3FFu)));
            }
        }
      else
        {
          out.push_back (static_cast<wchar_t> (cp));
        }
    }
  return out;
}

}
