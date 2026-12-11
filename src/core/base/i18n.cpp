#include <core/base/i18n.hpp>
#include <core/base/EmbeddedLocales.h>
#include <core/base/strings.hpp>

#if !defined(BLB_PACKED_LOCALES)
#include <nlohmann/json.hpp>
#include <unordered_map>
#endif

#include <zlib.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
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

struct span_entry
{
  std::uint32_t offset = 0;
  std::uint32_t length = 0;
};

struct hash_slot
{
  std::uint32_t hash = 0;
  std::uint32_t index = 0;
};

struct catalog
{
  std::string code;
  std::vector<span_entry> entries;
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

#if defined(BLB_PACKED_LOCALES)

bool
read_varint (const char *buf, std::size_t size, std::size_t &pos,
             std::uint32_t &out) noexcept
{
  std::uint32_t value = 0;
  unsigned int shift = 0;
  while (pos < size && shift < 35)
    {
      unsigned char byte = static_cast<unsigned char> (buf[pos++]);
      value |= static_cast<std::uint32_t> (byte & 0x7Fu) << shift;
      if ((byte & 0x80u) == 0)
        {
          out = value;
          return true;
        }
      shift += 7;
    }
  return false;
}

bool
read_cstr_span (const char *buf, std::size_t size, std::size_t &pos,
                span_entry &out) noexcept
{
  if (pos >= size)
    return false;
  const void *nul = std::memchr (buf + pos, '\0', size - pos);
  if (nul == nullptr)
    return false;
  const std::size_t end = static_cast<std::size_t> (
      static_cast<const char *> (nul) - buf);
  out.offset = static_cast<std::uint32_t> (pos);
  out.length = static_cast<std::uint32_t> (end - pos);
  pos = end + 1;
  return true;
}

#endif

struct store
{
  std::string owned_arena;
  const char *arena_data = nullptr;
  std::size_t arena_size = 0;
  std::vector<hash_slot> slots;
  std::vector<catalog> catalogs;
  const catalog *fallback = nullptr;

  store ()
  {
#if defined(BLB_PACKED_LOCALES)
    load_packed ();
#else
    load_json_tree ();
#endif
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

#if defined(BLB_PACKED_LOCALES)
  void
  load_packed ()
  {
    if (EmbeddedLocales::packedSize == 0)
      return;
    if (is_gzip (EmbeddedLocales::packed, EmbeddedLocales::packedSize))
      {
        if (!inflate_gzip (EmbeddedLocales::packed,
                           EmbeddedLocales::packedSize, owned_arena))
          return;
        arena_data = owned_arena.data ();
        arena_size = owned_arena.size ();
      }
    else
      {
        arena_data = reinterpret_cast<const char *> (EmbeddedLocales::packed);
        arena_size = EmbeddedLocales::packedSize;
      }

    if (arena_size < 6 || std::memcmp (arena_data, "BLOC", 4) != 0)
      return;
    const unsigned char version = static_cast<unsigned char> (arena_data[4]);
    const unsigned char locale_count
        = static_cast<unsigned char> (arena_data[5]);
    if (version != 1 || locale_count == 0)
      return;

    std::size_t pos = 6;
    std::uint32_t key_count = 0;
    if (!read_varint (arena_data, arena_size, pos, key_count)
        || key_count > 1000000u)
      return;

    catalogs.resize (locale_count);
    for (unsigned char l = 0; l < locale_count; ++l)
      {
        span_entry code_span;
        if (!read_cstr_span (arena_data, arena_size, pos, code_span))
          {
            catalogs.clear ();
            return;
          }
        catalogs[l].code.assign (arena_data + code_span.offset,
                                 code_span.length);
      }

    const std::size_t hash_bytes = static_cast<std::size_t> (key_count) * 4u;
    if (pos + hash_bytes > arena_size)
      {
        catalogs.clear ();
        return;
      }
    slots.resize (key_count);
    for (std::uint32_t i = 0; i < key_count; ++i)
      {
        const unsigned char *p
            = reinterpret_cast<const unsigned char *> (arena_data + pos);
        const std::uint32_t h = static_cast<std::uint32_t> (p[0])
                                | (static_cast<std::uint32_t> (p[1]) << 8)
                                | (static_cast<std::uint32_t> (p[2]) << 16)
                                | (static_cast<std::uint32_t> (p[3]) << 24);
        slots[i] = hash_slot{ h, i };
        pos += 4;
      }
    std::sort (slots.begin (), slots.end (),
               [] (const hash_slot &a, const hash_slot &b) {
                 return a.hash < b.hash;
               });

    for (unsigned char l = 0; l < locale_count; ++l)
      {
        catalogs[l].entries.resize (key_count);
        for (std::uint32_t i = 0; i < key_count; ++i)
          {
            span_entry s;
            if (!read_cstr_span (arena_data, arena_size, pos, s))
              {
                catalogs.clear ();
                slots.clear ();
                return;
              }
            if (l > 0 && s.length == 0)
              catalogs[l].entries[i] = catalogs[0].entries[i];
            else
              catalogs[l].entries[i] = s;
          }
      }
  }
#else
  void
  load_json_tree ()
  {
    std::vector<std::pair<std::string, nlohmann::json>> parsed_files;
    parsed_files.reserve (EmbeddedLocales::count);
    std::unordered_map<std::uint32_t, std::uint32_t> hash_to_index;

    for (unsigned int i = 0; i < EmbeddedLocales::count; ++i)
      {
        const EmbeddedLocales::File &file = EmbeddedLocales::files[i];
        std::string_view name = file.path != nullptr
                                    ? std::string_view (file.path)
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
        for (auto it = parsed.begin (); it != parsed.end (); ++it)
          {
            if (!it.value ().is_string ())
              continue;
            const std::uint32_t h = fnv1a_32 (it.key ());
            if (h != 0 && hash_to_index.find (h) == hash_to_index.end ())
              {
                const std::uint32_t idx
                    = static_cast<std::uint32_t> (slots.size ());
                hash_to_index.emplace (h, idx);
                slots.push_back (hash_slot{ h, idx });
              }
          }
        parsed_files.emplace_back (std::string (name), std::move (parsed));
      }

    std::sort (slots.begin (), slots.end (),
               [] (const hash_slot &a, const hash_slot &b) {
                 return a.hash < b.hash;
               });

    const std::size_t key_count = slots.size ();
    catalogs.reserve (parsed_files.size ());
    for (const auto &[code, obj] : parsed_files)
      {
        catalog cat;
        cat.code = code;
        cat.entries.resize (key_count);
        for (auto it = obj.begin (); it != obj.end (); ++it)
          {
            if (!it.value ().is_string ())
              continue;
            auto found = hash_to_index.find (fnv1a_32 (it.key ()));
            if (found == hash_to_index.end ())
              continue;
            const std::string &val = it.value ().get_ref<const std::string &> ();
            const std::uint32_t offset
                = static_cast<std::uint32_t> (owned_arena.size ());
            owned_arena.append (val);
            owned_arena.push_back ('\0');
            cat.entries[found->second]
                = span_entry{ offset, static_cast<std::uint32_t> (val.size ()) };
          }
        catalogs.push_back (std::move (cat));
      }

    arena_data = owned_arena.data ();
    arena_size = owned_arena.size ();

    // Fill missing entries from base locale.
    const catalog *base = nullptr;
    for (const catalog &cat : catalogs)
      {
        if (cat.code == DEFAULT_LOCALE)
          {
            base = &cat;
            break;
          }
      }
    if (base != nullptr)
      {
        for (catalog &cat : catalogs)
          {
            if (&cat == base)
              continue;
            for (std::size_t i = 0; i < key_count; ++i)
              {
                if (cat.entries[i].length == 0)
                  cat.entries[i] = base->entries[i];
              }
          }
      }
  }
#endif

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

  std::string_view
  lookup (const catalog *cat, key_id id) const noexcept
  {
    if (cat == nullptr || id.value == 0 || slots.empty ()
        || arena_data == nullptr)
      return {};
    auto it = std::lower_bound (
        slots.begin (), slots.end (), id.value,
        [] (const hash_slot &slot, std::uint32_t target) {
          return slot.hash < target;
        });
    if (it == slots.end () || it->hash != id.value)
      return {};
    const std::uint32_t idx = it->index;
    if (idx >= cat->entries.size ())
      return {};
    const span_entry &entry = cat->entries[idx];
    if (entry.length == 0)
      return {};
    return std::string_view (arena_data + entry.offset, entry.length);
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
  const catalog *prev
      = active_catalog.exchange (next, std::memory_order_acq_rel);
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
tr (key_id id) noexcept
{
  const store &s = locale_store ();
  const catalog *cat = current_catalog ();
  std::string_view hit = s.lookup (cat, id);
  if (!hit.empty ())
    return hit;
  if (s.fallback != nullptr && s.fallback != cat)
    return s.lookup (s.fallback, id);
  return {};
}

std::string_view
tr_runtime (std::string_view text) noexcept
{
  if (text.empty ())
    return text;
  std::string_view hit = tr (key_id (fnv1a_32 (text)));
  return hit.empty () ? text : hit;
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
