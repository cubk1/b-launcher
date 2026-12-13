#include <core/base/format.hpp>
#include <core/base/fs.hpp>
#include <core/base/strings.hpp>
#include <core/base/zip.hpp>

#include "core/base/win_util.hpp"

#include <mz.h>
#include <mz_os.h>
#include <mz_strm.h>
#include <mz_zip.h>
#include <mz_zip_rw.h>
#include <zlib.h>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#else
#include <iconv.h>
#endif

#include <cstdint>
#include <cstring>
#include <ctime>
#include <limits>
#include <optional>
#include <vector>

namespace b_launcher_base
{

namespace
{

error
zip_error (std::string_view what, std::int32_t code)
{
  return make_error (errc::zip, sformat ("{} (minizip {})", what, code));
}

bool
is_ascii (std::string_view text) noexcept
{
  for (unsigned char c : text)
    if (c >= 0x80)
      return false;
  return true;
}

bool
has_consecutive_high_bytes (std::string_view text) noexcept
{
  bool prev = false;
  for (unsigned char c : text)
    {
      bool high = c >= 0x80;
      if (high && prev)
        return true;
      prev = high;
    }
  return false;
}

std::size_t
utf8_seq_len (std::string_view text, std::size_t i) noexcept
{
  auto b0 = static_cast<unsigned char> (text[i]);
  if (b0 < 0x80)
    return 1;
  if (b0 >= 0xC2 && b0 <= 0xDF)
    {
      if (i + 1 < text.size ())
        {
          auto b1 = static_cast<unsigned char> (text[i + 1]);
          if ((b1 & 0xC0) == 0x80)
            return 2;
        }
      return 0;
    }
  if (b0 >= 0xE0 && b0 <= 0xEF)
    {
      if (i + 2 < text.size ())
        {
          auto b1 = static_cast<unsigned char> (text[i + 1]);
          auto b2 = static_cast<unsigned char> (text[i + 2]);
          if ((b2 & 0xC0) != 0x80)
            return 0;
          if (b0 == 0xE0 && (b1 < 0xA0 || b1 > 0xBF))
            return 0;
          if (b0 == 0xED && (b1 < 0x80 || b1 > 0x9F))
            return 0;
          if ((b1 & 0xC0) == 0x80)
            return 3;
        }
      return 0;
    }
  if (b0 >= 0xF0 && b0 <= 0xF4)
    {
      if (i + 3 < text.size ())
        {
          auto b1 = static_cast<unsigned char> (text[i + 1]);
          auto b2 = static_cast<unsigned char> (text[i + 2]);
          auto b3 = static_cast<unsigned char> (text[i + 3]);
          if ((b2 & 0xC0) != 0x80 || (b3 & 0xC0) != 0x80)
            return 0;
          if (b0 == 0xF0 && (b1 < 0x90 || b1 > 0xBF))
            return 0;
          if (b0 == 0xF4 && (b1 < 0x80 || b1 > 0x8F))
            return 0;
          if ((b1 & 0xC0) == 0x80)
            return 4;
        }
      return 0;
    }
  return 0;
}

bool
is_valid_utf8 (std::string_view text) noexcept
{
  std::size_t i = 0;
  while (i < text.size ())
    {
      auto len = utf8_seq_len (text, i);
      if (len == 0)
        return false;
      i += len;
    }
  return true;
}

std::string
sanitize_utf8 (std::string_view text)
{
  std::string out;
  out.reserve (text.size ());
  std::size_t i = 0;
  while (i < text.size ())
    {
      auto len = utf8_seq_len (text, i);
      if (len > 0)
        {
          out.append (text.substr (i, len));
          i += len;
        }
      else
        {
          out.append ("\xEF\xBF\xBD");
          ++i;
        }
    }
  return out;
}

std::uint16_t
read_u16 (std::string_view data, std::size_t at) noexcept
{
  return static_cast<std::uint16_t> (
      static_cast<unsigned char> (data[at])
      | (static_cast<unsigned char> (data[at + 1]) << 8));
}

std::uint32_t
read_u32 (std::string_view data, std::size_t at) noexcept
{
  return static_cast<std::uint32_t> (read_u16 (data, at))
         | (static_cast<std::uint32_t> (read_u16 (data, at + 2)) << 16);
}

std::optional<std::string>
unicode_path_extra (std::string_view raw, std::string_view extra)
{
  std::size_t pos = 0;
  while (pos + 4 <= extra.size ())
    {
      auto id = read_u16 (extra, pos);
      auto len = read_u16 (extra, pos + 2);
      if (len > extra.size () - (pos + 4))
        break;
      if (id == 0x7075 && len >= 5)
        {
          auto version = static_cast<unsigned char> (extra[pos + 4]);
          if (version == 1)
            {
              auto expected = read_u32 (extra, pos + 5);
              auto actual = static_cast<std::uint32_t> (crc32 (
                  0, reinterpret_cast<const Bytef *> (raw.data ()),
                  static_cast<uInt> (raw.size ())));
              auto utf8 = extra.substr (pos + 9, len - 5);
              if (actual == expected && !utf8.empty () && is_valid_utf8 (utf8))
                return std::string (utf8);
            }
        }
      pos += 4 + len;
    }
  return std::nullopt;
}

#if defined(_WIN32)
std::optional<std::string>
decode_windows_codepage (UINT cp, std::string_view raw)
{
  if (raw.size ()
      > static_cast<std::size_t> ((std::numeric_limits<int>::max) ()))
    return std::nullopt;
  int wlen = MultiByteToWideChar (cp, MB_ERR_INVALID_CHARS, raw.data (),
                                  static_cast<int> (raw.size ()), nullptr, 0);
  if (wlen <= 0)
    return std::nullopt;
  std::wstring wide (static_cast<std::size_t> (wlen), L'\0');
  if (MultiByteToWideChar (cp, MB_ERR_INVALID_CHARS, raw.data (),
                           static_cast<int> (raw.size ()), wide.data (), wlen)
      <= 0)
    return std::nullopt;
  return detail::wide_to_utf8 (wide);
}
#endif

std::optional<std::string>
decode_legacy (std::string_view raw)
{
  const bool prefer_mbcs = has_consecutive_high_bytes (raw);
#if defined(_WIN32)
  UINT acp = GetACP ();
  UINT candidates[8];
  std::size_t count = 0;
  auto push = [&] (UINT cp) {
    if (cp == 0 || cp == CP_UTF8 || count >= 8)
      return;
    for (std::size_t i = 0; i < count; ++i)
      if (candidates[i] == cp)
        return;
    candidates[count++] = cp;
  };
  auto push_cjk = [&] () {
    push (54936);
    push (936);
    push (950);
    push (932);
    push (949);
  };
  if (acp == 932)
    {
      push (932);
      push_cjk ();
      push (1252);
    }
  else if (acp == 936 || acp == 54936 || acp == 950 || acp == 949)
    {
      if (!prefer_mbcs)
        push (1252);
      if (acp == 950 || acp == 949)
        push (acp);
      push_cjk ();
      push (1252);
    }
  else if (acp == 1252 || acp == CP_UTF8 || acp == 0)
    {
      if (prefer_mbcs)
        {
          push_cjk ();
          push (1252);
        }
      else
        {
          push (1252);
          push_cjk ();
        }
    }
  else
    {
      push (acp);
      push_cjk ();
      push (1252);
    }
  for (std::size_t i = 0; i < count; ++i)
    if (auto converted = decode_windows_codepage (candidates[i], raw))
      return converted;
  return std::nullopt;
#elif defined(__APPLE__)
  constexpr CFStringEncoding mbcs_first[] = {
    kCFStringEncodingGB_18030_2000,
    kCFStringEncodingDOSChineseSimplif,
    kCFStringEncodingBig5_HKSCS_1999,
    kCFStringEncodingDOSJapanese,
    kCFStringEncodingDOSKorean,
    kCFStringEncodingWindowsLatin1,
  };
  constexpr CFStringEncoding latin_first[] = {
    kCFStringEncodingWindowsLatin1,
    kCFStringEncodingGB_18030_2000,
    kCFStringEncodingDOSChineseSimplif,
    kCFStringEncodingBig5_HKSCS_1999,
    kCFStringEncodingDOSJapanese,
    kCFStringEncodingDOSKorean,
  };
  const auto &encodings = prefer_mbcs ? mbcs_first : latin_first;
  for (CFStringEncoding enc : encodings)
    {
      CFStringRef str = CFStringCreateWithBytes (
          kCFAllocatorDefault, reinterpret_cast<const UInt8 *> (raw.data ()),
          static_cast<CFIndex> (raw.size ()), enc, false);
      if (!str)
        continue;
      CFIndex len = CFStringGetLength (str);
      CFIndex max_bytes
          = CFStringGetMaximumSizeForEncoding (len, kCFStringEncodingUTF8);
      if (max_bytes < 0)
        {
          CFRelease (str);
          continue;
        }
      std::string out (static_cast<std::size_t> (max_bytes) + 1, '\0');
      bool ok = CFStringGetCString (str, out.data (), max_bytes + 1,
                                    kCFStringEncodingUTF8);
      CFRelease (str);
      if (ok)
        {
          out.resize (std::strlen (out.c_str ()));
          if (is_valid_utf8 (out))
            return out;
        }
    }
  return std::nullopt;
#else
  constexpr const char *mbcs_first[]
      = { "GB18030", "GBK", "BIG5", "SHIFT_JIS", "EUC-KR", "CP1252" };
  constexpr const char *latin_first[]
      = { "CP1252", "GB18030", "GBK", "BIG5", "SHIFT_JIS", "EUC-KR" };
  const auto &encodings = prefer_mbcs ? mbcs_first : latin_first;
  for (const char *enc : encodings)
    {
      iconv_t cd = iconv_open ("UTF-8", enc);
      if (cd == reinterpret_cast<iconv_t> (-1))
        continue;
      std::string out (raw.size () * 4 + 16, '\0');
      char *in_ptr = const_cast<char *> (raw.data ());
      std::size_t in_left = raw.size ();
      char *out_ptr = out.data ();
      std::size_t out_left = out.size ();
      std::size_t rc = iconv (cd, &in_ptr, &in_left, &out_ptr, &out_left);
      if (rc == 0 && in_left == 0)
        rc = iconv (cd, nullptr, nullptr, &out_ptr, &out_left);
      iconv_close (cd);
      if (rc == 0 && in_left == 0)
        {
          out.resize (static_cast<std::size_t> (out_ptr - out.data ()));
          if (is_valid_utf8 (out))
            return out;
        }
    }
  return std::nullopt;
#endif
}

zip_entry
to_entry (const mz_zip_file *info)
{
  zip_entry entry;
  std::string_view raw = info->filename
                             ? std::string_view (info->filename,
                                                 info->filename_size > 0
                                                     ? info->filename_size
                                                     : std::strlen (
                                                         info->filename))
                             : std::string_view ();
  std::string_view extra
      = info->extrafield && info->extrafield_size > 0
            ? std::string_view (
                reinterpret_cast<const char *> (info->extrafield),
                info->extrafield_size)
            : std::string_view ();
  entry.name = decode_zip_name (raw, info->flag, extra);
  entry.size = static_cast<std::uint64_t> (info->uncompressed_size);
  entry.compressed_size = static_cast<std::uint64_t> (info->compressed_size);
  entry.crc = info->crc;
  entry.directory = !entry.name.empty () && entry.name.back () == '/';
  return entry;
}

}

std::string
decode_zip_name (std::string_view raw, std::uint16_t flags,
                 std::string_view extra)
{
  if (raw.empty () || is_ascii (raw))
    return std::string (raw);
  if ((flags & MZ_ZIP_FLAG_UTF8) == 0)
    if (auto upath = unicode_path_extra (raw, extra))
      return *upath;
  if (is_valid_utf8 (raw))
    return std::string (raw);
  if (auto legacy = decode_legacy (raw))
    return *legacy;
  return sanitize_utf8 (raw);
}

zip_reader::zip_reader (zip_reader &&other) noexcept
    : m_handle (other.m_handle)
    , m_memory (std::move (other.m_memory))
{
  other.m_handle = nullptr;
}

zip_reader &
zip_reader::operator= (zip_reader &&other) noexcept
{
  if (this != &other)
    {
      release ();
      m_handle = other.m_handle;
      m_memory = std::move (other.m_memory);
      other.m_handle = nullptr;
    }
  return *this;
}

zip_reader::~zip_reader ()
{
  release ();
}

void
zip_reader::release () noexcept
{
  if (!m_handle)
    return;
  mz_zip_reader_close (m_handle);
  mz_zip_reader_delete (&m_handle);
  m_handle = nullptr;
}

result<zip_reader>
zip_reader::open (const std::filesystem::path &path)
{
  zip_reader reader;
  reader.m_handle = mz_zip_reader_create ();
  if (!reader.m_handle)
    return make_error (errc::zip, "cannot create zip reader");
  auto utf8 = path_to_utf8 (path);
  auto rc = mz_zip_reader_open_file (reader.m_handle, utf8.c_str ());
  if (rc != MZ_OK)
    {
      auto e = zip_error (sformat ("cannot open zip '{}'", utf8), rc);
      if (!fs::exists (path))
        e.code = errc::not_found;
      return e;
    }
  return reader;
}

result<zip_reader>
zip_reader::open_memory (std::string data)
{
  zip_reader reader;
  reader.m_memory = std::make_unique<std::string> (std::move (data));
  reader.m_handle = mz_zip_reader_create ();
  if (!reader.m_handle)
    return make_error (errc::zip, "cannot create zip reader");
  auto rc = mz_zip_reader_open_buffer (
      reader.m_handle,
      reinterpret_cast<const std::uint8_t *> (reader.m_memory->data ()),
      static_cast<std::int32_t> (reader.m_memory->size ()), 0);
  if (rc != MZ_OK)
    return zip_error ("cannot open zip buffer", rc);
  return reader;
}

result<std::vector<zip_entry>>
zip_reader::entries ()
{
  std::vector<zip_entry> list;
  BLB_TRY (for_each ([&] (const zip_entry &entry, zip_reader &) {
    list.push_back (entry);
    return true;
  }));
  return list;
}

result<void>
zip_reader::for_each (
    const std::function<bool (const zip_entry &, zip_reader &)> &visit)
{
  auto rc = mz_zip_reader_goto_first_entry (m_handle);
  while (rc == MZ_OK)
    {
      mz_zip_file *info = nullptr;
      if (mz_zip_reader_entry_get_info (m_handle, &info) != MZ_OK || !info)
        return make_error (errc::zip, "cannot read zip entry info");
      if (!visit (to_entry (info), *this))
        return ok ();
      rc = mz_zip_reader_goto_next_entry (m_handle);
    }
  if (rc != MZ_END_OF_LIST)
    return zip_error ("cannot iterate zip", rc);
  return ok ();
}

result<void>
zip_reader::locate (std::string_view name)
{
  std::string key (name);
  if (!key.empty () && key.front () == '/')
    key.erase (0, 1);
  auto rc = mz_zip_reader_locate_entry (m_handle, key.c_str (), 0);
  if (rc == MZ_OK)
    return ok ();
  auto normalized = replace_all (key, "\\", "/");
  rc = mz_zip_reader_goto_first_entry (m_handle);
  while (rc == MZ_OK)
    {
      mz_zip_file *info = nullptr;
      if (mz_zip_reader_entry_get_info (m_handle, &info) == MZ_OK && info)
        {
          auto entry_name = replace_all (to_entry (info).name, "\\", "/");
          if (!entry_name.empty () && entry_name.front () == '/')
            entry_name.erase (0, 1);
          if (entry_name == normalized)
            return ok ();
        }
      rc = mz_zip_reader_goto_next_entry (m_handle);
    }
  return make_error (errc::not_found,
                     sformat ("zip entry '{}' not found", key));
}

bool
zip_reader::contains (std::string_view name)
{
  return locate (name).has_value ();
}

result<std::string>
zip_reader::read_current (std::size_t limit)
{
  auto length = mz_zip_reader_entry_save_buffer_length (m_handle);
  if (length < 0)
    return zip_error ("cannot get zip entry length", length);
  if (static_cast<std::size_t> (length) > limit)
    return make_error (errc::size_mismatch, "zip entry is too large");
  std::string data (static_cast<std::size_t> (length), '\0');
  if (length == 0)
    return data;
  auto rc = mz_zip_reader_entry_save_buffer (m_handle, data.data (), length);
  if (rc != MZ_OK)
    return zip_error ("cannot read zip entry", rc);
  return data;
}

result<void>
zip_reader::extract_current (const std::filesystem::path &target)
{
  if (target.has_parent_path ())
    BLB_TRY (fs::create_directories (target.parent_path ()));
  auto temp = fs::temp_sibling (target);
  BLB_TRY_ASSIGN (auto file,
                  fs::native_file::open (temp, fs::native_file::mode::write));
  auto rc = mz_zip_reader_entry_open (m_handle);
  if (rc != MZ_OK)
    {
      (void)file.close ();
      (void)fs::remove_file (temp);
      return zip_error ("cannot open zip entry", rc);
    }
  std::vector<char> buffer (256u << 10);
  result<void> written = ok ();
  std::int32_t read = 0;
  while ((read = mz_zip_reader_entry_read (
              m_handle, buffer.data (),
              static_cast<std::int32_t> (buffer.size ())))
         > 0)
    {
      written
          = file.write_all (buffer.data (), static_cast<std::size_t> (read));
      if (!written)
        break;
    }
  rc = mz_zip_reader_entry_close (m_handle);
  if (written)
    written = file.close ();
  else
    (void)file.close ();
  if (written && read >= 0 && rc == MZ_OK)
    written = fs::rename_file (temp, target);
  else if (written)
    written = zip_error ("cannot read zip entry", read < 0 ? read : rc);
  if (!written)
    (void)fs::remove_file (temp);
  return written;
}

result<std::string>
zip_reader::read (std::string_view name, std::size_t limit)
{
  BLB_TRY (locate (name));
  return read_current (limit);
}

zip_writer::zip_writer (zip_writer &&other) noexcept
    : m_handle (other.m_handle)
{
  other.m_handle = nullptr;
}

zip_writer &
zip_writer::operator= (zip_writer &&other) noexcept
{
  if (this != &other)
    {
      (void)close ();
      m_handle = other.m_handle;
      other.m_handle = nullptr;
    }
  return *this;
}

zip_writer::~zip_writer ()
{
  (void)close ();
}

result<zip_writer>
zip_writer::create (const std::filesystem::path &path)
{
  if (path.has_parent_path ())
    BLB_TRY (fs::create_directories (path.parent_path ()));
  (void)fs::remove_file (path);
  zip_writer writer;
  writer.m_handle = mz_zip_writer_create ();
  if (!writer.m_handle)
    return make_error (errc::zip, "cannot create zip writer");
  auto utf8 = path_to_utf8 (path);
  auto rc = mz_zip_writer_open_file (writer.m_handle, utf8.c_str (), 0, 0);
  if (rc != MZ_OK)
    return zip_error (sformat ("cannot create zip '{}'", utf8), rc);
  return writer;
}

bool
zip_writer::should_store (std::string_view name) noexcept
{
  auto dot = name.rfind ('.');
  if (dot == std::string_view::npos)
    return false;
  auto ext = to_lower (name.substr (dot + 1));
  for (auto stored : { "jar", "zip", "png", "jpg", "jpeg", "ogg", "mp3", "gz",
                       "xz", "7z", "mca", "disabled", "mrpack" })
    if (ext == stored)
      return true;
  return false;
}

result<void>
zip_writer::open_entry (std::string_view name, std::int64_t size,
                        std::int64_t modified, bool executable)
{
  if (!m_handle)
    return make_error (errc::zip, "zip writer is closed");
  std::string entry_name (name);
  mz_zip_file info {};
  info.filename = entry_name.c_str ();
  info.modified_date = static_cast<time_t> (modified);
  info.version_madeby = MZ_VERSION_MADEBY;
  if (executable)
    {
      info.version_madeby
          = (MZ_HOST_SYSTEM_UNIX << 8) | MZ_VERSION_MADEBY_ZIP_VERSION;
      info.external_fa = 0100755u << 16;
    }
  info.flag = MZ_ZIP_FLAG_UTF8;
  info.compression_method = should_store (name) ? MZ_COMPRESS_METHOD_STORE
                                                : MZ_COMPRESS_METHOD_DEFLATE;
  info.uncompressed_size = size;
  info.zip64 = size >= 0xffffffffLL ? MZ_ZIP64_FORCE : MZ_ZIP64_AUTO;
  auto rc = mz_zip_writer_entry_open (m_handle, &info);
  if (rc != MZ_OK)
    return zip_error (sformat ("cannot add '{}'", name), rc);
  return ok ();
}

result<void>
zip_writer::add_buffer (std::string_view name, std::string_view data)
{
  BLB_TRY (open_entry (name, static_cast<std::int64_t> (data.size ()),
                       std::time (nullptr)));
  std::size_t offset = 0;
  while (offset < data.size ())
    {
      auto chunk = std::min<std::size_t> (data.size () - offset, 1 << 20);
      auto rc = mz_zip_writer_entry_write (m_handle, data.data () + offset,
                                           static_cast<std::int32_t> (chunk));
      if (rc <= 0)
        {
          (void)mz_zip_writer_entry_close (m_handle);
          return zip_error (sformat ("cannot write '{}'", name),
                            rc < 0 ? rc : MZ_WRITE_ERROR);
        }
      offset += static_cast<std::size_t> (rc);
    }
  auto rc = mz_zip_writer_entry_close (m_handle);
  if (rc != MZ_OK)
    return zip_error (sformat ("cannot finish '{}'", name), rc);
  return ok ();
}

result<void>
zip_writer::add_file (std::string_view name,
                      const std::filesystem::path &source, bool executable)
{
  BLB_TRY_ASSIGN (auto file,
                  fs::native_file::open (source, fs::native_file::mode::read));
  BLB_TRY_ASSIGN (auto size, file.size ());
  BLB_TRY (open_entry (name, static_cast<std::int64_t> (size),
                       std::time (nullptr), executable));
  std::string buffer (1 << 20, '\0');
  for (;;)
    {
      auto rd = file.read (buffer.data (), buffer.size ());
      if (!rd)
        {
          (void)mz_zip_writer_entry_close (m_handle);
          return std::move (rd).err ();
        }
      auto n = *rd;
      if (n == 0)
        break;
      std::size_t written = 0;
      while (written < n)
        {
          auto rc = mz_zip_writer_entry_write (
              m_handle, buffer.data () + written,
              static_cast<std::int32_t> (n - written));
          if (rc <= 0)
            {
              (void)mz_zip_writer_entry_close (m_handle);
              return zip_error (sformat ("cannot write '{}'", name),
                                rc < 0 ? rc : MZ_WRITE_ERROR);
            }
          written += static_cast<std::size_t> (rc);
        }
    }
  auto rc = mz_zip_writer_entry_close (m_handle);
  if (rc != MZ_OK)
    return zip_error (sformat ("cannot finish '{}'", name), rc);
  return ok ();
}

result<void>
zip_writer::close ()
{
  if (!m_handle)
    return ok ();
  auto rc = mz_zip_writer_close (m_handle);
  mz_zip_writer_delete (&m_handle);
  m_handle = nullptr;
  if (rc != MZ_OK)
    return zip_error ("cannot finalize zip", rc);
  return ok ();
}

result<void>
zip_reader::extract (std::string_view name,
                     const std::filesystem::path &target)
{
  BLB_TRY (locate (name));
  return extract_current (target);
}

}
