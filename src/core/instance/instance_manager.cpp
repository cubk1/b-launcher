#include <core/base/format.hpp>
#include <core/base/fs.hpp>
#include <core/base/json.hpp>
#include <core/base/log.hpp>
#include <core/base/strings.hpp>
#include <core/instance/instance_manager.hpp>
#include <core/meta/version.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <limits>

namespace b_launcher_base::instance
{

namespace
{

using json = nlohmann::json;
constexpr log::logger s_log ("instance");

bool
valid_id (std::string_view id)
{
  return id.size () <= 128 && fs::safe_component (id);
}

json
settings_to_json (const instance_settings &s)
{
  json out = json::object ();
  if (s.isolated)
    out["isolated"] = *s.isolated;
  if (s.java)
    out["java"] = path_to_utf8 (*s.java);
  if (s.max_memory_mb)
    out["maxMemory"] = s.max_memory_mb;
  if (s.min_memory_mb)
    out["minMemory"] = s.min_memory_mb;
  if (!s.jvm_args.empty ())
    out["jvmArgs"] = s.jvm_args;
  if (!s.game_args.empty ())
    out["gameArgs"] = s.game_args;
  if (!s.main_class.empty ())
    out["mainClass"] = s.main_class;
  if (s.width)
    out["width"] = *s.width;
  if (s.height)
    out["height"] = *s.height;
  if (s.fullscreen)
    out["fullscreen"] = true;
  if (!s.window_title.empty ())
    out["windowTitle"] = s.window_title;
  if (!s.custom_info.empty ())
    out["customInfo"] = s.custom_info;
  if (!s.server.empty ())
    out["server"] = s.server;
  if (!s.login.empty ())
    out["login"] = s.login;
  if (!s.auth_server.empty ())
    out["authServer"] = s.auth_server;
  if (!s.account.empty ())
    out["account"] = s.account;
  if (!s.notes.empty ())
    out["notes"] = s.notes;
  if (!s.wrapper.empty ())
    out["wrapper"] = s.wrapper;
  if (!s.pre_launch.empty ())
    out["preLaunch"] = s.pre_launch;
  if (!s.post_exit.empty ())
    out["postExit"] = s.post_exit;
  if (!s.environment.empty ())
    {
      json env = json::object ();
      for (const auto &[key, value] : s.environment)
        env[key] = value;
      out["environment"] = std::move (env);
    }
  if (!s.default_jvm_args)
    out["noDefaultJvmArgs"] = true;
  if (!s.check_integrity)
    out["skipIntegrity"] = true;
  if (!s.launcher_visibility.empty ())
    out["launcherVisibility"] = s.launcher_visibility;
  if (!s.process_priority.empty ())
    out["processPriority"] = s.process_priority;
  if (s.show_logs)
    out["showLogs"] = *s.show_logs;
  if (s.patch)
    out["patch"] = *s.patch;
  if (!s.options_file.empty ())
    out["optionsFile"] = s.options_file;
  return out;
}

result<std::uint32_t>
memory_from_json (const json &doc, const char *key)
{
  auto it = doc.find (key);
  if (it == doc.end ())
    return 0u;
  if (!it->is_number_integer ()
      || (!it->is_number_unsigned () && it->get<std::int64_t> () < 0)
      || it->get<std::uint64_t> () > std::numeric_limits<std::uint32_t>::max ())
    return make_error (errc::parse,
                       sformat ("{} must be an integer between 0 and {}", key,
                                std::numeric_limits<std::uint32_t>::max ()));
  return it->get<std::uint32_t> ();
}

result<std::optional<int>>
dimension_from_json (const json &doc, const char *key)
{
  auto value = doc.find (key);
  if (value == doc.end () || value->is_null ())
    return std::optional<int> ();
  if (!value->is_number_integer ()
      || (!value->is_number_unsigned () && value->get<std::int64_t> () <= 0)
      || value->get<std::uint64_t> () == 0
      || value->get<std::uint64_t> ()
             > static_cast<std::uint64_t> (std::numeric_limits<int>::max ()))
    return make_error (errc::parse,
                       sformat ("{} must be a positive integer", key));
  return std::optional<int> (value->get<int> ());
}

result<instance_settings>
settings_from_json (const json &doc)
{
  instance_settings s;
  if (!doc.is_object ())
    return s;
  if (auto it = doc.find ("isolated"); it != doc.end () && it->is_boolean ())
    s.isolated = it->get<bool> ();
  if (auto it = doc.find ("java"); it != doc.end () && it->is_string ())
    s.java = path_from_utf8 (it->get<std::string> ());
  BLB_TRY_ASSIGN (s.max_memory_mb, memory_from_json (doc, "maxMemory"));
  BLB_TRY_ASSIGN (s.min_memory_mb, memory_from_json (doc, "minMemory"));
  s.jvm_args = json_strings (doc, "jvmArgs");
  s.game_args = json_strings (doc, "gameArgs");
  s.main_class = doc.value ("mainClass", std::string ());
  BLB_TRY_ASSIGN (s.width, dimension_from_json (doc, "width"));
  BLB_TRY_ASSIGN (s.height, dimension_from_json (doc, "height"));
  s.fullscreen = doc.value ("fullscreen", false);
  if (auto it = doc.find ("windowTitle"); it != doc.end () && it->is_string ())
    s.window_title = it->get<std::string> ();
  if (auto it = doc.find ("customInfo"); it != doc.end () && it->is_string ())
    s.custom_info = it->get<std::string> ();
  s.server = doc.value ("server", std::string ());
  s.login = doc.value ("login", std::string ());
  s.auth_server = doc.value ("authServer", std::string ());
  s.account = doc.value ("account", std::string ());
  s.notes = doc.value ("notes", std::string ());
  s.wrapper = doc.value ("wrapper", std::string ());
  s.pre_launch = doc.value ("preLaunch", std::string ());
  s.post_exit = doc.value ("postExit", std::string ());
  if (auto it = doc.find ("environment"); it != doc.end () && it->is_object ())
    for (const auto &[key, value] : it->items ())
      if (value.is_string ())
        s.environment.emplace_back (key, value.get<std::string> ());
  s.default_jvm_args = !doc.value ("noDefaultJvmArgs", false);
  s.check_integrity = !doc.value ("skipIntegrity", false);
  s.launcher_visibility = doc.value ("launcherVisibility", std::string ());
  s.process_priority = doc.value ("processPriority", std::string ());
  if (auto it = doc.find ("showLogs"); it != doc.end () && it->is_boolean ())
    s.show_logs = it->get<bool> ();
  if (auto it = doc.find ("patch"); it != doc.end () && it->is_boolean ())
    s.patch = it->get<bool> ();
  if (auto it = doc.find ("optionsFile"); it != doc.end () && it->is_string ())
    s.options_file = it->get<std::string> ();
  return s;
}

}

std::string_view
isolation_name (isolation_mode mode) noexcept
{
  switch (mode)
    {
    case isolation_mode::none:
      return "none";
    case isolation_mode::all:
      return "all";
    case isolation_mode::modded:
      return "modded";
    }
  return "modded";
}

std::optional<isolation_mode>
parse_isolation (std::string_view text) noexcept
{
  for (auto mode :
       { isolation_mode::none, isolation_mode::all, isolation_mode::modded })
    if (text == isolation_name (mode))
      return mode;
  return std::nullopt;
}

instance_manager::instance_manager (meta::game_layout layout,
                                    isolation_mode mode)
    : m_layout (std::move (layout))
    , m_mode (mode)
{
}

const meta::game_layout &
instance_manager::layout () const noexcept
{
  return m_layout;
}

isolation_mode
instance_manager::isolation () const noexcept
{
  return m_mode;
}

void
instance_manager::set_isolation (isolation_mode mode) noexcept
{
  m_mode = mode;
}

bool
instance_manager::exists (std::string_view id) const
{
  return valid_id (id) && meta::find_version_json (m_layout, id).has_value ();
}

result<instance>
instance_manager::get (std::string_view id) const
{
  if (!valid_id (id))
    return make_error (errc::invalid_argument,
                       sformat ("invalid instance id '{}'", id));
  if (!exists (id))
    return make_error (errc::version_not_found,
                       sformat ("instance '{}' does not exist", id));
  instance out;
  out.id = std::string (id);
  out.directory = m_layout.version_dir (id);
  bool isolated_libraries = false;
  auto resolved = meta::resolve_version (m_layout, id);
  if (!resolved)
    {
      out.valid = false;
      out.problem = resolved.err ().message;
      out.chain = { std::string (id) };
      if (auto raw = meta::load_version (m_layout, id))
        {
          isolated_libraries = raw->isolated_libraries;
          if (raw->inherits_from == id)
            out.minecraft_version = std::string (id);
        }
    }
  else
    {
      out.minecraft_version = resolved->minecraft ();
      out.type = resolved->type;
      out.release_time = resolved->release_time;
      out.main_class = resolved->main_class;
      out.loaders = install::detect_loaders (*resolved);
      out.chain = resolved->chain;
      isolated_libraries = resolved->isolated_libraries;
    }
  out.loader_edit_locked = isolated_libraries;
  if (auto settings = load_settings (id))
    out.settings = std::move (*settings);
  else
    {
      out.valid = false;
      if (!out.problem.empty ())
        out.problem += "; ";
      out.problem += settings.err ().message;
    }
  return out;
}

std::vector<instance>
instance_manager::list () const
{
  std::vector<instance> out;
  for (const auto &[name, st] : fs::list_directory (m_layout.versions ()))
    {
      if (!st.is_directory || !exists (name))
        continue;
      if (auto value = get (name))
        out.push_back (std::move (*value));
    }
  std::sort (out.begin (), out.end (),
             [] (const auto &a, const auto &b) { return a.id < b.id; });
  return out;
}

bool
instance_manager::is_isolated (const instance &value) const noexcept
{
  if (value.settings.isolated)
    return *value.settings.isolated;
  switch (m_mode)
    {
    case isolation_mode::none:
      return false;
    case isolation_mode::all:
      return true;
    case isolation_mode::modded:
      return value.modded ();
    }
  return false;
}

std::filesystem::path
instance_manager::game_directory (const instance &value) const
{
  return is_isolated (value) ? value.directory : m_layout.root ();
}

result<instance_settings>
instance_manager::load_settings (std::string_view id) const
{
  if (!valid_id (id))
    return make_error (errc::invalid_argument, "invalid instance id");
  auto file = m_layout.version_dir (id) / settings_file;
  auto text = fs::read_file (file);
  if (!text)
    {
      if (text.err ().code == errc::not_found)
        return instance_settings {};
      return text.err ();
    }
  auto doc = json::parse (*text, nullptr, false);
  if (doc.is_discarded () || !doc.is_object ())
    return make_error (errc::parse, "invalid instance settings");
  try
    {
      return settings_from_json (doc);
    }
  catch (const json::exception &e)
    {
      return make_error (errc::parse,
                         sformat ("invalid instance settings: {}", e.what ()));
    }
}

result<void>
instance_manager::save_settings (std::string_view id,
                                 const instance_settings &settings) const
{
  if (!valid_id (id))
    return make_error (errc::invalid_argument, "invalid instance id");
  if (!exists (id))
    return make_error (errc::version_not_found,
                       sformat ("instance '{}' does not exist", id));
  return fs::write_file_atomic (
      m_layout.version_dir (id) / settings_file,
      settings_to_json (settings).dump (2, ' ', false,
                                        json::error_handler_t::replace));
}

result<void>
instance_manager::rename (std::string_view from, std::string_view to) const
{
  if (!valid_id (from))
    return make_error (errc::invalid_argument,
                       sformat ("invalid instance id '{}'", from));
  if (!valid_id (to))
    return make_error (errc::invalid_argument,
                       sformat ("invalid instance id '{}'", to));
  if (from == to)
    return ok ();
  if (!exists (from))
    return make_error (errc::version_not_found,
                       sformat ("instance '{}' does not exist", from));
  if (fs::exists (m_layout.version_dir (to)))
    return make_error (errc::already_exists,
                       sformat ("instance '{}' already exists", to));
  BLB_TRY_ASSIGN (auto version, meta::load_version (m_layout, from));
  if (version.client_version.empty ())
    if (auto resolved = meta::resolve_version (m_layout, from))
      version.client_version = resolved->minecraft ();
  auto source_json = meta::find_version_json (m_layout, from);
  auto source_jar = meta::find_version_jar_in (m_layout.version_dir (from), from);
  auto old_json_name = source_json
                           ? source_json->filename ()
                           : path_from_utf8 (std::string (from) + ".json");
  BLB_TRY (fs::rename_file (m_layout.version_dir (from),
                            m_layout.version_dir (to)));
  auto dir = m_layout.version_dir (to);
  auto old_json = dir / old_json_name;
  auto new_json = m_layout.version_json (to);
  auto new_jar = m_layout.version_jar (to);
  std::optional<std::filesystem::path> renamed_jar;
  if (source_jar)
    {
      auto old_jar = dir / source_jar->filename ();
      if (fs::exists (old_jar)
          && (!fs::same_file (old_jar, new_jar)
              || old_jar.filename () != new_jar.filename ()))
        {
          if (auto r = fs::rename_file (old_jar, new_jar); !r)
            {
              (void)fs::rename_file (m_layout.version_dir (to),
                                     m_layout.version_dir (from));
              return r;
            }
          renamed_jar = old_jar;
        }
    }
  version.id = std::string (to);
  if (version.jar == from)
    version.jar = std::string (to);
  if (auto r = meta::save_version (m_layout, version); !r)
    {
      if (renamed_jar)
        (void)fs::rename_file (new_jar, *renamed_jar);
      (void)fs::rename_file (m_layout.version_dir (to),
                             m_layout.version_dir (from));
      return r;
    }
  if (!fs::same_file (old_json, new_json))
    (void)fs::remove_file (old_json);
  for (const auto &[name, st] : fs::list_directory (m_layout.versions ()))
    {
      if (!st.is_directory || name == to)
        continue;
      auto child_json = meta::find_version_json (m_layout, name);
      auto child = meta::load_version (m_layout, name);
      if (!child)
        continue;
      bool changed = false;
      if (child->inherits_from == from)
        {
          child->inherits_from = std::string (to);
          changed = true;
        }
      if (child->jar == from)
        {
          child->jar = std::string (to);
          changed = true;
        }
      if (changed)
        {
          BLB_TRY (meta::save_version (m_layout, *child));
          if (child_json
              && !fs::same_file (*child_json, m_layout.version_json (name)))
            (void)fs::remove_file (*child_json);
        }
    }
  s_log.info ("renamed instance {} to {}", from, to);
  return ok ();
}

result<void>
instance_manager::remove (std::string_view id) const
{
  if (!valid_id (id) || !exists (id))
    return make_error (errc::version_not_found,
                       sformat ("instance '{}' does not exist", id));
  return fs::remove_all (m_layout.version_dir (id));
}

result<void>
instance_manager::duplicate (std::string_view from, std::string_view to,
                             bool copy_game_files) const
{
  if (!valid_id (to))
    return make_error (errc::invalid_argument,
                       sformat ("invalid instance id '{}'", to));
  if (fs::exists (m_layout.version_dir (to)))
    return make_error (errc::already_exists,
                       sformat ("instance '{}' already exists", to));
  BLB_TRY_ASSIGN (auto source, get (from));
  BLB_TRY_ASSIGN (auto version, meta::load_version (m_layout, from));
  if (version.client_version.empty ())
    version.client_version = source.minecraft_version;
  auto source_json = meta::find_version_json (m_layout, from);
  auto source_jar = meta::find_version_jar_in (source.directory, from);
  auto source_json_name
      = source_json ? path_to_utf8 (source_json->filename ()) : std::string ();
  auto source_jar_name
      = source_jar ? path_to_utf8 (source_jar->filename ()) : std::string ();
  auto target_dir = m_layout.version_dir (to);
  BLB_TRY (fs::create_directories (target_dir));
  if (copy_game_files && is_isolated (source))
    {
      for (const auto &[text, entry] : fs::list_directory (source.directory))
        {
          if (iequals (text, std::string (from) + ".json")
              || iequals (text, std::string (from) + ".jar")
              || (!source_json_name.empty ()
                  && iequals (text, source_json_name))
              || (!source_jar_name.empty ()
                  && iequals (text, source_jar_name))
              || iequals (text, "natives")
              || (text.size () >= 8
                  && iequals (std::string_view (text).substr (0, 8),
                              "natives-"))
              || iequals (text, "launch.args") || entry.is_link)
            continue;
          auto name = path_from_utf8 (text);
          if (entry.is_directory)
            BLB_TRY (
                fs::copy_tree (source.directory / name, target_dir / name));
          else
            BLB_TRY (
                fs::copy_file (source.directory / name, target_dir / name));
        }
    }
  if (source_jar && fs::exists (*source_jar))
    BLB_TRY (fs::copy_file (*source_jar, m_layout.version_jar (to)));
  version.id = std::string (to);
  if (version.jar == from)
    version.jar = std::string (to);
  BLB_TRY (meta::save_version (m_layout, version));
  return save_settings (to, source.settings);
}

launch::launch_settings
instance_manager::launch_settings_for (const instance &value) const
{
  launch::launch_settings out;
  out.version_id = value.id;
  out.game_directory = game_directory (value);
  out.java = value.settings.java;
  out.max_memory_mb = value.settings.max_memory_mb;
  out.min_memory_mb = value.settings.min_memory_mb;
  out.jvm_args = value.settings.jvm_args;
  out.game_args = value.settings.game_args;
  out.main_class = value.settings.main_class;
  out.width = value.settings.width;
  out.height = value.settings.height;
  out.fullscreen = value.settings.fullscreen;
  out.version_type = value.settings.custom_info;
  out.server = value.settings.server;
  out.wrapper = split_arguments (value.settings.wrapper);
  out.environment = value.settings.environment;
  out.default_jvm_tuning = value.settings.default_jvm_args;
  out.check_integrity = value.settings.check_integrity;
  return out;
}

}
