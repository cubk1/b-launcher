#if !defined(_WIN32)

#include <core/base/format.hpp>
#include <core/base/fs.hpp>
#include <core/base/strings.hpp>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace b_launcher_base
{

namespace
{

error
os_error (std::string_view what, const fs::path &target, int code = errno)
{
  return make_error (errc::io,
                     sformat ("{} '{}': {}", what, path_to_utf8 (target),
                              std::strerror (code)));
}

std::int64_t
stat_mtime (const struct stat &st) noexcept
{
#if defined(__APPLE__)
  return static_cast<std::int64_t> (st.st_mtimespec.tv_sec) * 1000000000
         + st.st_mtimespec.tv_nsec;
#else
  return static_cast<std::int64_t> (st.st_mtim.tv_sec) * 1000000000
         + st.st_mtim.tv_nsec;
#endif
}

}

namespace fs
{

file_stat
stat (const path &target) noexcept
{
  file_stat out;
  struct stat st {};
  if (::lstat (target.c_str (), &st) != 0)
    return out;
  out.is_link = S_ISLNK (st.st_mode);
  if (out.is_link && ::stat (target.c_str (), &st) != 0)
    {
      out.exists = true;
      return out;
    }
  out.exists = true;
  out.is_directory = S_ISDIR (st.st_mode);
  out.size = static_cast<std::uint64_t> (st.st_size);
  out.mtime = stat_mtime (st);
  return out;
}

std::int64_t
mtime_now () noexcept
{
  struct timespec ts {};
  clock_gettime (CLOCK_REALTIME, &ts);
  return static_cast<std::int64_t> (ts.tv_sec) * 1000000000 + ts.tv_nsec;
}

std::int64_t
mtime_ticks_per_second () noexcept
{
  return 1000000000;
}

std::unordered_map<std::string, file_stat>
list_directory (const path &directory)
{
  std::unordered_map<std::string, file_stat> entries;
  DIR *dir = opendir (directory.c_str ());
  if (!dir)
    return entries;
  int fd = dirfd (dir);
  while (auto *entry = readdir (dir))
    {
      std::string_view name (entry->d_name);
      if (name == "." || name == "..")
        continue;
      struct stat st {};
      if (fstatat (fd, entry->d_name, &st, AT_SYMLINK_NOFOLLOW) != 0)
        continue;
      file_stat out;
      out.exists = true;
      out.is_link = S_ISLNK (st.st_mode);
      if (out.is_link)
        {
          struct stat target {};
          if (fstatat (fd, entry->d_name, &target, 0) == 0)
            st = target;
          else
            {
              entries.emplace (std::string (name), out);
              continue;
            }
        }
      out.is_directory = S_ISDIR (st.st_mode);
      out.size = static_cast<std::uint64_t> (st.st_size);
      out.mtime = stat_mtime (st);
      entries.emplace (std::string (name), out);
    }
  closedir (dir);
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
  if (::mkdir (directory.c_str (), 0755) == 0
      || (errno == EEXIST && fs::stat (directory).is_directory))
    return ok ();
  return os_error ("cannot create directory", directory);
}

result<void>
remove_file (const path &target)
{
  if (::unlink (target.c_str ()) == 0 || errno == ENOENT)
    return ok ();
  return os_error ("cannot remove", target);
}

result<void>
remove_all (const path &target)
{
  auto st = fs::stat (target);
  if (!st.exists && !st.is_link)
    return ok ();
  if (!st.is_directory || st.is_link)
    return fs::remove_file (target);
  for (const auto &[name, entry] : fs::list_directory (target))
    BLB_TRY (fs::remove_all (target / path_from_utf8 (name)));
  if (::rmdir (target.c_str ()) == 0 || errno == ENOENT)
    return ok ();
  return os_error ("cannot remove", target);
}

result<void>
rename_file (const path &from, const path &to)
{
  if (::rename (from.c_str (), to.c_str ()) == 0)
    return ok ();
  return os_error ("cannot rename", from);
}

result<void>
copy_file (const path &from, const path &to)
{
  if (to.has_parent_path ())
    BLB_TRY (fs::create_directories (to.parent_path ()));
  auto temp = temp_sibling (to);
  {
    BLB_TRY_ASSIGN (auto input,
                    native_file::open (from, native_file::mode::read));
    BLB_TRY_ASSIGN (auto output,
                    native_file::open (temp, native_file::mode::write));
    std::string buffer (1 << 20, '\0');
    for (;;)
      {
        auto n = input.read (buffer.data (), buffer.size ());
        if (!n)
          {
            (void)remove_file (temp);
            return std::move (n).err ();
          }
        if (*n == 0)
          break;
        if (auto w = output.write_all (buffer.data (), *n); !w)
          {
            (void)remove_file (temp);
            return w;
          }
      }
    BLB_TRY (output.close ());
    struct stat st {};
    if (::stat (from.c_str (), &st) == 0)
      ::chmod (temp.c_str (), st.st_mode & 07777);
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
  if (::link (from.c_str (), temp.c_str ()) == 0)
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
  struct stat st {};
  if (::stat (target.c_str (), &st) != 0)
    return os_error ("cannot stat", target);
  if (::chmod (target.c_str (), st.st_mode | S_IXUSR | S_IXGRP | S_IXOTH) != 0)
    return os_error ("cannot chmod", target);
  return ok ();
}

bool
same_volume (const path &a, const path &b) noexcept
{
  struct stat sa {};
  struct stat sb {};
  auto pa = fs::absolute (a);
  auto pb = fs::absolute (b);
  while (::stat (pa.c_str (), &sa) != 0)
    {
      if (!pa.has_parent_path () || pa == pa.parent_path ())
        return false;
      pa = pa.parent_path ();
    }
  while (::stat (pb.c_str (), &sb) != 0)
    {
      if (!pb.has_parent_path () || pb == pb.parent_path ())
        return false;
      pb = pb.parent_path ();
    }
  return sa.st_dev == sb.st_dev;
}

bool
same_file (const path &a, const path &b) noexcept
{
  struct stat sa {};
  struct stat sb {};
  if (::stat (a.c_str (), &sa) != 0 || ::stat (b.c_str (), &sb) != 0)
    return false;
  return sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
}

path
current_directory ()
{
  std::string buffer (4096, '\0');
  if (!::getcwd (buffer.data (), buffer.size ()))
    return path (".");
  buffer.resize (std::char_traits<char>::length (buffer.c_str ()));
  return path (buffer);
}

path
absolute (const path &target)
{
  if (target.empty ())
    return current_directory ();
  if (target.is_absolute ())
    return target.lexically_normal ();
  return (current_directory () / target).lexically_normal ();
}

path
real_path (const path &target)
{
  char *resolved = ::realpath (target.c_str (), nullptr);
  if (!resolved)
    return fs::absolute (target);
  path out (resolved);
  std::free (resolved);
  return out;
}

result<void>
create_symlink (const path &target, const path &link)
{
  (void)fs::remove_file (link);
  if (::symlink (target.c_str (), link.c_str ()) == 0)
    return ok ();
  return os_error ("cannot create link", link);
}

result<native_file>
native_file::open (const path &target, mode how)
{
  native_file file;
  int fd;
  if (how == mode::read)
    fd = ::open (target.c_str (), O_RDONLY | O_CLOEXEC);
  else
    {
      ::unlink (target.c_str ());
      fd = ::open (target.c_str (), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC,
                   0644);
    }
  if (fd < 0)
    {
      auto code = errno;
      auto e = os_error ("cannot open", target, code);
      if (code == ENOENT)
        e.code = errc::not_found;
      return e;
    }
#if defined(POSIX_FADV_SEQUENTIAL)
  if (how == mode::read)
    posix_fadvise (fd, 0, 0, POSIX_FADV_SEQUENTIAL);
#endif
  file.m_handle = fd;
  return file;
}

result<std::size_t>
native_file::read (void *buffer, std::size_t size)
{
  for (;;)
    {
      auto n = ::read (static_cast<int> (m_handle), buffer, size);
      if (n >= 0)
        return static_cast<std::size_t> (n);
      if (errno != EINTR)
        return make_error (errc::io, std::strerror (errno));
    }
}

result<void>
native_file::write_impl (const void *buffer, std::size_t size,
                         std::optional<std::uint64_t> offset)
{
  auto *bytes = static_cast<const char *> (buffer);
  while (size > 0)
    {
      auto wrote = offset ? ::pwrite (static_cast<int> (m_handle), bytes, size,
                                      static_cast<off_t> (*offset))
                          : ::write (static_cast<int> (m_handle), bytes, size);
      if (wrote < 0)
        {
          if (errno == EINTR)
            continue;
          return make_error (errc::io, std::strerror (errno));
        }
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
  if (::ftruncate (static_cast<int> (m_handle), static_cast<off_t> (size))
      != 0)
    return make_error (errc::io, std::strerror (errno));
  return ok ();
}

result<std::uint64_t>
native_file::size () const
{
  struct stat st {};
  if (::fstat (static_cast<int> (m_handle), &st) != 0)
    return make_error (errc::io, std::strerror (errno));
  return static_cast<std::uint64_t> (st.st_size);
}

result<void>
native_file::close ()
{
  if (m_handle == -1)
    return ok ();
  auto handle = m_handle;
  m_handle = -1;
  if (::close (static_cast<int> (handle)) != 0)
    return make_error (errc::io, std::strerror (errno));
  return ok ();
}

}

}

#endif
