#if defined(_WIN32)

#include <core/base/format.hpp>
#include <core/base/fs.hpp>
#include <core/base/strings.hpp>

#include "core/base/win_util.hpp"

#include <windows.h>

namespace b_launcher_base
{

namespace detail
{

std::wstring
utf8_to_wide (std::string_view text)
{
  if (text.empty ())
    return {};
  int size = MultiByteToWideChar (CP_UTF8, 0, text.data (),
                                  static_cast<int> (text.size ()), nullptr, 0);
  std::wstring out (static_cast<std::size_t> (size), L'\0');
  MultiByteToWideChar (CP_UTF8, 0, text.data (),
                       static_cast<int> (text.size ()), out.data (), size);
  return out;
}

std::string
wide_to_utf8 (std::wstring_view text)
{
  if (text.empty ())
    return {};
  int size = WideCharToMultiByte (CP_UTF8, 0, text.data (),
                                  static_cast<int> (text.size ()), nullptr, 0,
                                  nullptr, nullptr);
  std::string out (static_cast<std::size_t> (size), '\0');
  WideCharToMultiByte (CP_UTF8, 0, text.data (),
                       static_cast<int> (text.size ()), out.data (), size,
                       nullptr, nullptr);
  return out;
}

std::wstring
native_path (const std::filesystem::path &path, bool extended)
{
  std::wstring text = path.native ();
  for (auto &c : text)
    if (c == L'/')
      c = L'\\';
  if ((!extended && text.size () < 240) || text.starts_with (L"\\\\?\\"))
    return text;
  text = path.lexically_normal ().native ();
  for (auto &c : text)
    if (c == L'/')
      c = L'\\';
  if (text.starts_with (L"\\\\?\\"))
    return text;
  if (text.starts_with (L"\\\\"))
    return L"\\\\?\\UNC\\" + text.substr (2);
  if (text.size () > 2 && text[1] == L':' && text[2] == L'\\')
    return L"\\\\?\\" + text;
  return text;
}

std::string
last_error_message (unsigned long code)
{
  wchar_t *buffer = nullptr;
  auto length = FormatMessageW (
      FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM
          | FORMAT_MESSAGE_IGNORE_INSERTS,
      nullptr, code, 0, reinterpret_cast<wchar_t *> (&buffer), 0, nullptr);
  std::string text;
  if (length && buffer)
    {
      text = wide_to_utf8 (std::wstring_view (buffer, length));
      LocalFree (buffer);
    }
  while (!text.empty () && (text.back () == '\n' || text.back () == '\r'))
    text.pop_back ();
  return sformat ("{} (code {})", text, code);
}

}

namespace
{

error
os_error (std::string_view what, const fs::path &target,
          unsigned long code = GetLastError ())
{
  return make_error (errc::io,
                     sformat ("{} '{}': {}", what, path_to_utf8 (target),
                              detail::last_error_message (code)));
}

std::int64_t
filetime_value (const FILETIME &ft) noexcept
{
  return static_cast<std::int64_t> (
      (static_cast<std::uint64_t> (ft.dwHighDateTime) << 32)
      | ft.dwLowDateTime);
}

HANDLE
as_handle (std::intptr_t value) noexcept
{
  return reinterpret_cast<HANDLE> (value);
}

}

namespace fs
{

file_stat
stat (const path &target) noexcept
{
  file_stat out;
  WIN32_FILE_ATTRIBUTE_DATA data;
  auto wide = detail::native_path (target);
  if (!GetFileAttributesExW (wide.c_str (), GetFileExInfoStandard, &data))
    return out;
  out.exists = true;
  out.is_directory = data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY;
  out.is_link = data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT;
  out.size = (static_cast<std::uint64_t> (data.nFileSizeHigh) << 32)
             | data.nFileSizeLow;
  out.mtime = filetime_value (data.ftLastWriteTime);
  return out;
}

std::int64_t
mtime_now () noexcept
{
  FILETIME ft;
  GetSystemTimeAsFileTime (&ft);
  return filetime_value (ft);
}

std::int64_t
mtime_ticks_per_second () noexcept
{
  return 10000000;
}

std::unordered_map<std::string, file_stat>
list_directory (const path &directory)
{
  std::unordered_map<std::string, file_stat> entries;
  auto pattern = detail::native_path (directory / L"*");
  WIN32_FIND_DATAW data;
  HANDLE handle = FindFirstFileExW (pattern.c_str (), FindExInfoBasic, &data,
                                    FindExSearchNameMatch, nullptr,
                                    FIND_FIRST_EX_LARGE_FETCH);
  if (handle == INVALID_HANDLE_VALUE)
    return entries;
  do
    {
      std::wstring_view name (data.cFileName);
      if (name == L"." || name == L"..")
        continue;
      file_stat st;
      st.exists = true;
      st.is_directory = data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY;
      st.is_link = data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT;
      st.size = (static_cast<std::uint64_t> (data.nFileSizeHigh) << 32)
                | data.nFileSizeLow;
      st.mtime = filetime_value (data.ftLastWriteTime);
      entries.emplace (detail::wide_to_utf8 (name), st);
    }
  while (FindNextFileW (handle, &data));
  FindClose (handle);
  return entries;
}

result<void>
create_directories (const path &directory)
{
  if (directory.empty () || fs::stat (directory).is_directory)
    return ok ();
  auto parent = directory.parent_path ();
  if (directory.has_relative_path () && parent != directory)
    BLB_TRY (fs::create_directories (parent));
  auto wide = detail::native_path (directory);
  if (CreateDirectoryW (wide.c_str (), nullptr))
    return ok ();
  auto code = GetLastError ();
  if (code == ERROR_ALREADY_EXISTS && fs::stat (directory).is_directory)
    return ok ();
  return os_error ("cannot create directory", directory, code);
}

result<void>
remove_file (const path &target)
{
  auto wide = detail::native_path (target);
  if (DeleteFileW (wide.c_str ()))
    return ok ();
  auto code = GetLastError ();
  if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND)
    return ok ();
  if (code == ERROR_ACCESS_DENIED)
    {
      SetFileAttributesW (wide.c_str (), FILE_ATTRIBUTE_NORMAL);
      if (DeleteFileW (wide.c_str ()))
        return ok ();
      code = GetLastError ();
    }
  return os_error ("cannot remove", target, code);
}

result<void>
remove_all (const path &target)
{
  auto st = fs::stat (target);
  if (!st.exists && !st.is_link)
    return ok ();
  if (!st.is_directory || st.is_link)
    {
      if (st.is_directory)
        {
          auto wide = detail::native_path (target);
          if (RemoveDirectoryW (wide.c_str ()))
            return ok ();
          return os_error ("cannot remove", target);
        }
      return fs::remove_file (target);
    }
  for (const auto &[name, entry] : fs::list_directory (target))
    BLB_TRY (fs::remove_all (target / path_from_utf8 (name)));
  auto wide = detail::native_path (target);
  if (RemoveDirectoryW (wide.c_str ()))
    return ok ();
  auto code = GetLastError ();
  if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND)
    return ok ();
  return os_error ("cannot remove", target, code);
}

result<void>
rename_file (const path &from, const path &to)
{
  auto wfrom = detail::native_path (from);
  auto wto = detail::native_path (to);
  if (MoveFileExW (wfrom.c_str (), wto.c_str (),
                   MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED))
    return ok ();
  return os_error ("cannot rename", from);
}

result<void>
copy_file (const path &from, const path &to)
{
  if (to.has_parent_path ())
    BLB_TRY (fs::create_directories (to.parent_path ()));
  auto temp = temp_sibling (to);
  auto wfrom = detail::native_path (from);
  auto wtemp = detail::native_path (temp);
  if (!CopyFileW (wfrom.c_str (), wtemp.c_str (), FALSE))
    {
      auto code = GetLastError ();
      (void)remove_file (temp);
      return os_error ("cannot copy", from, code);
    }
  if (auto r = rename_file (temp, to); !r)
    {
      (void)remove_file (temp);
      return r;
    }
  return ok ();
}

result<link_result>
link_or_copy (const path &from, const path &to)
{
  if (fs::same_file (from, to))
    return link_result::hard_link;
  if (to.has_parent_path ())
    BLB_TRY (fs::create_directories (to.parent_path ()));
  auto temp = temp_sibling (to);
  auto wfrom = detail::native_path (from);
  auto wtemp = detail::native_path (temp);
  if (CreateHardLinkW (wtemp.c_str (), wfrom.c_str (), nullptr))
    {
      if (auto r = rename_file (temp, to); r)
        return link_result::hard_link;
      (void)fs::remove_file (temp);
    }
  BLB_TRY (fs::copy_file (from, to));
  return link_result::copied;
}

result<void>
set_executable (const path &target)
{
  (void)target;
  return ok ();
}

bool
same_volume (const path &a, const path &b) noexcept
{
  auto ra = fs::absolute (a).root_name ().native ();
  auto rb = fs::absolute (b).root_name ().native ();
  return _wcsicmp (ra.c_str (), rb.c_str ()) == 0;
}

bool
same_file (const path &a, const path &b) noexcept
{
  auto identity = [] (const path &p, BY_HANDLE_FILE_INFORMATION &info) {
    auto wide = detail::native_path (p);
    HANDLE handle = CreateFileW (
        wide.c_str (), FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
      return false;
    bool ok = GetFileInformationByHandle (handle, &info);
    CloseHandle (handle);
    return ok;
  };
  BY_HANDLE_FILE_INFORMATION ia;
  BY_HANDLE_FILE_INFORMATION ib;
  if (!identity (a, ia) || !identity (b, ib))
    return false;
  return ia.dwVolumeSerialNumber == ib.dwVolumeSerialNumber
         && ia.nFileIndexHigh == ib.nFileIndexHigh
         && ia.nFileIndexLow == ib.nFileIndexLow;
}

path
current_directory ()
{
  auto size = GetCurrentDirectoryW (0, nullptr);
  std::wstring buffer (size, L'\0');
  size = GetCurrentDirectoryW (size, buffer.data ());
  buffer.resize (size);
  return path (buffer);
}

path
absolute (const path &target)
{
  if (target.empty ())
    return current_directory ();
  auto wide = target.native ();
  auto size = GetFullPathNameW (wide.c_str (), 0, nullptr, nullptr);
  if (size == 0)
    return target.lexically_normal ();
  std::wstring buffer (size, L'\0');
  size = GetFullPathNameW (wide.c_str (), size, buffer.data (), nullptr);
  buffer.resize (size);
  return path (buffer).lexically_normal ();
}

path
real_path (const path &target)
{
  auto wide = detail::native_path (target);
  HANDLE handle = CreateFileW (
      wide.c_str (), FILE_READ_ATTRIBUTES,
      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
      OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
  if (handle == INVALID_HANDLE_VALUE)
    return fs::absolute (target);
  std::wstring buffer (1024, L'\0');
  auto size = GetFinalPathNameByHandleW (handle, buffer.data (),
                                         static_cast<DWORD> (buffer.size ()),
                                         FILE_NAME_NORMALIZED);
  CloseHandle (handle);
  if (size == 0 || size >= buffer.size ())
    return fs::absolute (target);
  buffer.resize (size);
  if (buffer.starts_with (L"\\\\?\\UNC\\"))
    buffer = L"\\\\" + buffer.substr (8);
  else if (buffer.starts_with (L"\\\\?\\"))
    buffer = buffer.substr (4);
  return path (buffer);
}

result<void>
create_symlink (const path &target, const path &link)
{
  (void)fs::remove_file (link);
  auto wtarget = target.native ();
  auto wlink = detail::native_path (link);
  if (CreateSymbolicLinkW (wlink.c_str (), wtarget.c_str (),
                           SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE))
    return ok ();
  return os_error ("cannot create link", link);
}

result<native_file>
native_file::open (const path &target, mode how)
{
  native_file file;
  auto wide = detail::native_path (target);
  HANDLE handle;
  if (how == mode::read)
    handle = CreateFileW (
        wide.c_str (), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN,
        nullptr);
  else
    {
      DeleteFileW (wide.c_str ());
      handle = CreateFileW (wide.c_str (), GENERIC_WRITE, FILE_SHARE_READ,
                            nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                            nullptr);
    }
  if (handle == INVALID_HANDLE_VALUE)
    {
      auto code = GetLastError ();
      auto e = os_error ("cannot open", target, code);
      if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND)
        e.code = errc::not_found;
      return e;
    }
  file.m_handle = reinterpret_cast<std::intptr_t> (handle);
  return file;
}

result<std::size_t>
native_file::read (void *buffer, std::size_t size)
{
  DWORD got = 0;
  DWORD want = size > 0x40000000 ? 0x40000000 : static_cast<DWORD> (size);
  if (!ReadFile (as_handle (m_handle), buffer, want, &got, nullptr))
    return make_error (errc::io, detail::last_error_message (GetLastError ()));
  return static_cast<std::size_t> (got);
}

result<void>
native_file::write_impl (const void *buffer, std::size_t size,
                         std::optional<std::uint64_t> offset)
{
  auto *bytes = static_cast<const char *> (buffer);
  while (size > 0)
    {
      OVERLAPPED at {};
      if (offset)
        {
          at.Offset = static_cast<DWORD> (*offset & 0xFFFFFFFFu);
          at.OffsetHigh = static_cast<DWORD> (*offset >> 32);
        }
      DWORD wrote = 0;
      DWORD want = size > 0x40000000 ? 0x40000000 : static_cast<DWORD> (size);
      if (!WriteFile (as_handle (m_handle), bytes, want, &wrote,
                      offset ? &at : nullptr))
        return make_error (errc::io,
                           detail::last_error_message (GetLastError ()));
      bytes += wrote;
      size -= static_cast<std::size_t> (wrote);
      if (offset)
        *offset += static_cast<std::uint64_t> (wrote);
    }
  return ok ();
}

result<void>
native_file::resize (std::uint64_t size)
{
  FILE_END_OF_FILE_INFO info {};
  info.EndOfFile.QuadPart = static_cast<LONGLONG> (size);
  if (!SetFileInformationByHandle (as_handle (m_handle), FileEndOfFileInfo,
                                   &info, sizeof info))
    return make_error (errc::io, detail::last_error_message (GetLastError ()));
  return ok ();
}

result<std::uint64_t>
native_file::size () const
{
  LARGE_INTEGER value;
  if (!GetFileSizeEx (as_handle (m_handle), &value))
    return make_error (errc::io, detail::last_error_message (GetLastError ()));
  return static_cast<std::uint64_t> (value.QuadPart);
}

result<void>
native_file::close ()
{
  if (m_handle == -1)
    return ok ();
  auto handle = m_handle;
  m_handle = -1;
  if (!CloseHandle (as_handle (handle)))
    return make_error (errc::io, detail::last_error_message (GetLastError ()));
  return ok ();
}

}

}

#endif
