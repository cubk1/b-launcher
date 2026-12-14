#include <core/base/format.hpp>
#include <core/base/fs.hpp>
#include <core/base/i18n.hpp>
#include <core/base/json.hpp>
#include <core/base/log.hpp>
#include <core/base/strings.hpp>
#include <core/java/java_runtime.hpp>
#include <core/network/http_client.hpp>

namespace b_launcher_base::java
{

namespace
{

constexpr log::logger s_log ("runtime");

}

std::string
mojang_platform (os_type os, cpu_arch arch)
{
  switch (os)
    {
    case os_type::windows:
      if (arch == cpu_arch::x86)
        return "windows-x86";
      if (arch == cpu_arch::arm64)
        return "windows-arm64";
      return "windows-x64";
    case os_type::osx:
      return arch == cpu_arch::arm64 ? "mac-os-arm64" : "mac-os";
    case os_type::linux:
      if (arch == cpu_arch::x86)
        return "linux-i386";
      if (arch == cpu_arch::arm64)
        return "linux-arm64";
      if (arch == cpu_arch::loongarch64)
        return "linux-loongarch64";
      if (arch == cpu_arch::riscv64)
        return "linux-riscv64";
      return "linux";
    case os_type::unknown:
      break;
    }
  return "unknown";
}

result<std::vector<runtime_entry>>
parse_runtime_index (std::string_view json)
{
  auto doc = nlohmann::json::parse (json, nullptr, false);
  if (doc.is_discarded () || !doc.is_object ())
    return make_error (errc::parse, "invalid runtime index");
  std::vector<runtime_entry> out;
  for (const auto &[platform_name, platform] : doc.items ())
    {
      if (!platform.is_object ())
        return make_error (errc::parse, "invalid runtime index");
      for (const auto &[component_name, component] : platform.items ())
        {
          if (!component.is_array ())
            return make_error (errc::parse, "invalid runtime index");
          for (const auto &item : component)
            {
              if (!item.is_object ())
                return make_error (errc::parse, "invalid runtime index");
              runtime_entry entry;
              entry.platform = platform_name;
              entry.component = component_name;
              if (auto m = item.find ("manifest");
                  m != item.end () && m->is_object ())
                {
                  entry.manifest_url = json_text (*m, "url");
                  entry.manifest_sha1 = json_text (*m, "sha1");
                  entry.manifest_size = json_int (*m, "size", 0);
                }
              if (auto v = item.find ("version");
                  v != item.end () && v->is_object ())
                {
                  entry.version = json_text (*v, "name");
                  entry.released = json_text (*v, "released");
                }
              out.push_back (std::move (entry));
            }
        }
    }
  return out;
}

result<std::vector<runtime_file>>
parse_runtime_manifest (std::string_view json)
{
  auto doc = nlohmann::json::parse (json, nullptr, false);
  if (doc.is_discarded () || !doc.is_object ())
    return make_error (errc::parse, "invalid runtime manifest");
  auto files = doc.find ("files");
  if (files == doc.end () || !files->is_object ())
    return make_error (errc::parse, "invalid runtime manifest");
  std::vector<runtime_file> out;
  out.reserve (files->size ());
  for (const auto &[path, value] : files->items ())
    {
      if (!fs::safe_relative (path))
        return make_error (errc::parse, "invalid runtime file path");
      if (!value.is_object ())
        return make_error (errc::parse, "invalid runtime manifest");
      runtime_file file;
      file.path = path;
      std::string type = json_text (value, "type");
      file.type = type == "directory" ? runtime_file_type::directory
                  : type == "link"    ? runtime_file_type::link
                                      : runtime_file_type::file;
      file.executable = json_bool (value, "executable");
      file.target = json_text (value, "target");
      if (auto downloads = value.find ("downloads");
          downloads != value.end () && downloads->is_object ())
        if (auto raw = downloads->find ("raw");
            raw != downloads->end () && raw->is_object ())
          {
            file.url = json_text (*raw, "url");
            file.sha1 = json_text (*raw, "sha1");
            file.size = json_int (*raw, "size", 0);
          }
      out.push_back (std::move (file));
    }
  return out;
}

result<std::vector<runtime_entry>>
fetch_runtime_index (const net::mirror_provider &mirror,
                     cancellation_token token)
{
  BLB_TRY_ASSIGN (auto body,
                  net::http_get (mirror.resolve (runtime_index_url), token));
  return parse_runtime_index (body);
}

std::filesystem::path
runtime_home (const meta::game_layout &layout, std::string_view component,
              std::string_view platform)
{
  auto base = layout.runtime () / path_from_utf8 (component)
              / path_from_utf8 (platform) / path_from_utf8 (component);
  if (platform.starts_with ("mac-os"))
    return base / "jre.bundle" / "Contents" / "Home";
  return base;
}

std::optional<error>
runtime_blocked (const std::vector<std::string> &wrapper)
{
  if (runs_generic_binaries () || !wrapper.empty ())
    return std::nullopt;
  return make_error (
      errc::java_not_found,
      std::string (i18n::tr ("core.java.nixos_runtime_blocked")));
}

result<java_installation>
install_runtime (install::game_installer &installer,
                 std::string_view component, progress_sink *sink,
                 cancellation_token token, std::optional<cpu_arch> arch,
                 const std::vector<std::string> &wrapper)
{
  if (auto blocked = runtime_blocked (wrapper))
    return *blocked;
  if (!fs::safe_component (component))
    return make_error (errc::invalid_argument, "invalid runtime component");
  const auto &platform_info = current_platform ();
  auto platform
      = mojang_platform (platform_info.os, arch.value_or (platform_info.arch));
  const auto &layout = installer.layout ();
  auto base = layout.runtime () / path_from_utf8 (component)
              / path_from_utf8 (platform) / path_from_utf8 (component);
  auto home = runtime_home (layout, component, platform);

  BLB_TRY_ASSIGN (auto index,
                  fetch_runtime_index (installer.mirror (), token));
  const runtime_entry *entry = nullptr;
  for (const auto &e : index)
    if (e.platform == platform && e.component == component)
      {
        entry = &e;
        break;
      }
  if (!entry || entry->manifest_url.empty ())
    return make_error (
        errc::java_not_found,
        sformat ("runtime '{}' is not available for {}", component, platform));

  BLB_TRY_ASSIGN (
      auto manifest_text,
      net::http_get (installer.mirror ().resolve (entry->manifest_url),
                     token));
  if (auto expected = parse_sha1 (entry->manifest_sha1);
      expected && sha1::digest (manifest_text) != *expected)
    return make_error (errc::checksum_mismatch, "runtime manifest mismatch");
  BLB_TRY_ASSIGN (auto files, parse_runtime_manifest (manifest_text));

  auto relative_base
      = sformat ("runtime/{}/{}/{}", component, platform, component);
  std::vector<install::planned_file> planned;
  for (const auto &file : files)
    {
      auto target = base / path_from_utf8 (file.path);
      if (file.type == runtime_file_type::directory)
        {
          BLB_TRY (fs::create_directories (target));
          continue;
        }
      if (file.type == runtime_file_type::link)
        continue;
      install::planned_file p;
      p.kind = install::file_kind::runtime;
      p.target = target;
      p.relative = relative_base + "/" + file.path;
      p.urls = installer.mirror ().resolve (file.url);
      p.sha1 = parse_sha1 (file.sha1);
      p.size = file.size;
      p.executable = file.executable;
      planned.push_back (std::move (p));
    }
  s_log.info ("installing {} {} ({} files)", component, entry->version,
              planned.size ());
  BLB_TRY (installer.ensure_files (planned, sink, token,
                                   sformat ("java:{}", component)));
#if !defined(_WIN32)
  for (const auto &file : files)
    {
      auto target = base / path_from_utf8 (file.path);
      if (file.type == runtime_file_type::link)
        {
          auto source = path_from_utf8 (file.target);
          if (file.target.find ('\0') != std::string::npos
              || !fs::is_inside (base, target.parent_path () / source))
            return make_error (errc::parse, "invalid runtime link target");
          BLB_TRY (fs::create_symlink (source, target));
        }
      else if (file.type == runtime_file_type::file && file.executable)
        (void)fs::set_executable (target);
    }
#endif
  BLB_TRY (
      fs::write_file_atomic (layout.runtime () / path_from_utf8 (component)
                                 / path_from_utf8 (platform) / ".version",
                             entry->version));
  BLB_TRY_ASSIGN (auto install, probe_java (home, true, token, wrapper));
  install.source = java_source::managed;
  return install;
}

}
