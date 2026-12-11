#include <core/base/fs.hpp>
#include <core/base/strings.hpp>

#include <cwctype>

namespace b_launcher_base::fs
{

bool
exists (const path &target) noexcept
{
  return fs::stat (target).exists;
}

result<std::string>
read_file (const path &target)
{
  BLB_TRY_ASSIGN (auto file,
                  native_file::open (target, native_file::mode::read));
  BLB_TRY_ASSIGN (auto size, file.size ());
  std::string data (static_cast<std::size_t> (size), '\0');
  std::size_t offset = 0;
  while (offset < data.size ())
    {
      BLB_TRY_ASSIGN (
          auto n, file.read (data.data () + offset, data.size () - offset));
      if (n == 0)
        break;
      offset += n;
    }
  data.resize (offset);
  return data;
}

result<void>
write_file (const path &target, std::string_view data)
{
  if (target.has_parent_path ())
    BLB_TRY (fs::create_directories (target.parent_path ()));
  BLB_TRY_ASSIGN (auto file,
                  native_file::open (target, native_file::mode::write));
  BLB_TRY (file.write_all (data.data (), data.size ()));
  return file.close ();
}

result<void>
write_file_atomic (const path &target, std::string_view data)
{
  auto temp = temp_sibling (target);
  if (auto r = write_file (temp, data); !r)
    {
      (void)remove_file (temp);
      return r;
    }
  if (auto r = rename_file (temp, target); !r)
    {
      (void)remove_file (temp);
      return r;
    }
  return ok ();
}

path
temp_sibling (const path &target)
{
  auto name = target.filename ();
  name += ".";
  name += random_bytes_hex (4);
  name += ".part";
  return target.parent_path () / name;
}

bool
safe_relative (std::string_view relative) noexcept
{
  if (relative.empty () || relative.front () == '/'
      || relative.front () == '\\'
      || relative.find (':') != std::string_view::npos
      || relative.find ('\0') != std::string_view::npos)
    return false;
  std::size_t start = 0;
  while (start <= relative.size ())
    {
      auto end = relative.find_first_of ("/\\", start);
      if (end == std::string_view::npos)
        end = relative.size ();
      if (relative.substr (start, end - start) == "..")
        return false;
      start = end + 1;
    }
  return true;
}

namespace
{

bool
filename_character (unsigned char c) noexcept
{
  return c >= 32 && std::string_view ("/\\:*?\"<>|").find (c)
                        == std::string_view::npos;
}

}

component_error
check_component (std::string_view name) noexcept
{
  if (name.empty ())
    return component_error::empty;
  if (name == "." || name == "..")
    return component_error::dot;
  for (unsigned char c : name)
    if (!filename_character (c))
      return component_error::invalid_character;
  if (name.back () == '.' || name.back () == ' ')
    return component_error::trailing_dot_or_space;
  return component_error::none;
}

bool
safe_component (std::string_view name) noexcept
{
  return check_component (name) == component_error::none;
}

bool
safe_filename (std::string_view name) noexcept
{
  if (!safe_component (name) || name.find ('\x7f') != std::string_view::npos)
    return false;
  auto stem = name.substr (0, name.find ('.'));
  for (auto device : { "con", "prn", "aux", "nul", "conin$", "conout$" })
    if (iequals (stem, device))
      return false;
  return !(stem.size () == 4
           && (iequals (stem.substr (0, 3), "com")
               || iequals (stem.substr (0, 3), "lpt"))
           && stem[3] >= '1' && stem[3] <= '9');
}

std::string
filter_filename (std::string_view name, char replacement)
{
  std::string out;
  out.reserve (name.size ());
  for (unsigned char c : name)
    if (filename_character (c))
      out += static_cast<char> (c);
    else if (replacement != '\0')
      out += replacement;
  return out;
}

bool
is_inside (const path &root, const path &target)
{
  auto relative
      = fs::path_key (target).lexically_relative (fs::path_key (root));
  if (relative.empty () || relative.is_absolute ())
    return false;
  const path first = *relative.begin ();
  return first != path ("..") && first != path (".");
}

path
path_key (const path &target)
{
  auto text = fs::absolute (target).lexically_normal ().native ();
#if defined(_WIN32)
  for (auto &c : text)
    c = static_cast<wchar_t> (std::towlower (c));
#endif
  return path (std::move (text));
}

result<void>
copy_tree (const path &from, const path &to)
{
  BLB_TRY (fs::create_directories (to));
  for (const auto &[name, entry] : fs::list_directory (from))
    {
      auto source = from / path_from_utf8 (name);
      auto target = to / path_from_utf8 (name);
      if (entry.is_directory && !entry.is_link)
        BLB_TRY (fs::copy_tree (source, target));
      else if (!entry.is_directory)
        BLB_TRY (fs::copy_file (source, target));
    }
  return ok ();
}

native_file::native_file (native_file &&other) noexcept
    : m_handle (other.m_handle)
{
  other.m_handle = -1;
}

native_file &
native_file::operator= (native_file &&other) noexcept
{
  if (this != &other)
    {
      (void)close ();
      m_handle = other.m_handle;
      other.m_handle = -1;
    }
  return *this;
}

native_file::~native_file ()
{
  (void)close ();
}

result<void>
native_file::write_all (const void *buffer, std::size_t size)
{
  return write_impl (buffer, size, std::nullopt);
}

result<void>
native_file::write_at (std::uint64_t offset, const void *buffer,
                       std::size_t size)
{
  return write_impl (buffer, size, offset);
}

bool
native_file::is_open () const noexcept
{
  return m_handle != -1;
}

}
