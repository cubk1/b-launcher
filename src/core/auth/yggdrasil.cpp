#include <core/auth/yggdrasil.hpp>
#include <core/base/format.hpp>
#include <core/base/fs.hpp>
#include <core/base/hash.hpp>
#include <core/base/i18n.hpp>
#include <core/base/json.hpp>
#include <core/base/log.hpp>
#include <core/base/platform.hpp>
#include <core/base/strings.hpp>
#include <core/network/http_client.hpp>

#include <nlohmann/json.hpp>

namespace b_launcher_base::auth
{

namespace
{

using json = nlohmann::json;

constexpr log::logger s_log ("yggdrasil");
constexpr std::string_view nide8_root = "https://auth.mc-user.com:233/";
constexpr std::string_view nide8_jar_url
    = "https://login.mc-user.com:233/index/jar";
constexpr std::string_view authlib_sources[] = {
  "https://bmclapi2.bangbang93.com/mirrors/authlib-injector/artifact/"
  "latest.json",
  "https://authlib-injector.yushi.moe/artifact/latest.json",
};

std::string
trim_slash (std::string url)
{
  while (!url.empty () && url.back () == '/')
    url.pop_back ();
  return url;
}

std::string
normalize_url (std::string_view input)
{
  std::string url (trim (input));
  if (url.empty ())
    return url;
  if (url.find ("://") == std::string::npos)
    url = "https://" + url;
  return url;
}

std::string
origin_of (std::string_view url)
{
  auto scheme = url.find ("://");
  auto start = scheme == std::string_view::npos ? 0 : scheme + 3;
  return std::string (url.substr (0, url.find ('/', start)));
}

std::string
resolve_location (std::string_view base, std::string_view location)
{
  if (location.find ("://") != std::string_view::npos)
    return std::string (location);
  if (location.starts_with ("//"))
    return std::string (base.substr (0, base.find ("://") + 1))
           + std::string (location);
  if (location.starts_with ('/'))
    return origin_of (base) + std::string (location);
  std::string dir (base);
  auto scheme = dir.find ("://");
  auto slash = dir.rfind ('/');
  if (slash == std::string::npos
      || (scheme != std::string::npos && slash < scheme + 3))
    dir += '/';
  else
    dir.erase (slash + 1);
  return dir + std::string (location);
}

result<net::http_response>
post_json (const std::string &url, const json &body, cancellation_token token)
{
  return net::http_post_json (
      url, body.dump (),
      { { "Accept-Language", std::string (i18n::accept_language ()) } },
      token);
}

error
server_error (const net::http_response &response, std::string_view fallback)
{
  auto doc = json::parse (response.body, nullptr, false);
  std::string message;
  if (!doc.is_discarded () && doc.is_object ())
    message = json_text (doc, "errorMessage");
  if (message.empty ())
    message
        = i18n::trf ("core.yggdrasil.http_fallback", fallback, response.status);
  return make_error (errc::auth, message);
}

result<json>
object_of (const net::http_response &response)
{
  auto doc = json::parse (response.body, nullptr, false);
  if (doc.is_discarded () || !doc.is_object ())
    return make_error (
        errc::auth,
        i18n::trf ("core.yggdrasil.invalid_response", response.status));
  return doc;
}

yggdrasil_profile
profile_of (const json &doc)
{
  return { strip_uuid (json_text (doc, "id")), json_text (doc, "name") };
}

std::string
fetch_skin (const std::string &api, const std::string &uuid,
            cancellation_token token)
{
  auto body = net::http_get (
      api + "/sessionserver/session/minecraft/profile/" + uuid, token);
  if (!body)
    return {};
  auto doc = json::parse (*body, nullptr, false);
  if (doc.is_discarded () || !doc.is_object ())
    return {};
  auto properties = doc.find ("properties");
  if (properties == doc.end () || !properties->is_array ())
    return {};
  for (const auto &property : *properties)
    {
      if (!property.is_object () || json_text (property, "name") != "textures")
        continue;
      auto decoded = base64_decode (json_text (property, "value"));
      if (!decoded)
        return {};
      auto textures = json::parse (*decoded, nullptr, false);
      if (textures.is_discarded () || !textures.is_object ())
        return {};
      auto all = textures.find ("textures");
      if (all == textures.end () || !all->is_object ())
        return {};
      auto skin = all->find ("SKIN");
      if (skin == all->end () || !skin->is_object ())
        return {};
      return json_text (*skin, "url");
    }
  return {};
}

account
with_profile (account a, const yggdrasil_profile &profile,
              cancellation_token token)
{
  bool same = a.uuid == profile.id;
  a.uuid = profile.id;
  if (!profile.name.empty ())
    a.name = profile.name;
  auto skin = fetch_skin (yggdrasil_api (a), a.uuid, token);
  if (!skin.empty () || !same)
    a.skin_url = skin;
  return a;
}

result<account>
refresh_with (const account &current, const yggdrasil_profile *profile,
              cancellation_token token)
{
  json body
      = { { "accessToken", current.access_token }, { "requestUser", true } };
  if (!current.client_token.empty ())
    body["clientToken"] = current.client_token;
  if (profile)
    body["selectedProfile"]
        = { { "id", profile->id }, { "name", profile->name } };
  BLB_TRY_ASSIGN (auto response,
                  post_json (yggdrasil_api (current) + "/authserver/refresh",
                             body, token));
  if (!response.ok ())
    {
      auto e
          = server_error (response, i18n::tr ("core.yggdrasil.refresh_failed"));
      if (response.status == 401 || response.status == 403)
        e.code = errc::auth_expired;
      return e;
    }
  BLB_TRY_ASSIGN (auto doc, object_of (response));
  account out = current;
  out.access_token = json_text (doc, "accessToken");
  auto client = json_text (doc, "clientToken");
  if (!client.empty ())
    out.client_token = client;
  if (out.access_token.empty ())
    return make_error (errc::auth,
                       std::string (i18n::tr ("core.yggdrasil.no_access_token")));
  auto selected = doc.find ("selectedProfile");
  if (selected != doc.end () && selected->is_object ()
      && !json_text (*selected, "id").empty ())
    return with_profile (std::move (out), profile_of (*selected), token);
  yggdrasil_profile kept
      = profile ? *profile : yggdrasil_profile { out.uuid, out.name };
  return with_profile (std::move (out), kept, token);
}

result<std::filesystem::path>
authlib_jar (const std::filesystem::path &directory, cancellation_token token)
{
  auto jar = directory / "authlib-injector.jar";
  if (fs::exists (jar))
    return jar;
  error last = make_error (
      errc::network,
      std::string (i18n::tr ("core.yggdrasil.authlib_download_failed")));
  for (auto source : authlib_sources)
    {
      BLB_TRY (token.check ());
      auto text = net::http_get (source, token);
      if (!text)
        {
          last = text.err ();
          continue;
        }
      auto doc = json::parse (*text, nullptr, false);
      if (doc.is_discarded () || !doc.is_object ())
        continue;
      auto url = json_text (doc, "download_url");
      std::string expected;
      if (auto sums = doc.find ("checksums");
          sums != doc.end () && sums->is_object ())
        expected = json_text (*sums, "sha256");
      if (url.empty ())
        continue;
      auto data = net::http_get (url, token);
      if (!data)
        {
          last = data.err ();
          continue;
        }
      auto digest = sha256::digest (data->data (), data->size ());
      if (!expected.empty ()
          && !iequals (to_hex (std::span<const std::uint8_t> (digest)),
                       expected))
        {
          last = make_error (
              errc::checksum_mismatch,
              std::string (
                  i18n::tr ("core.yggdrasil.authlib_checksum_failed")));
          continue;
        }
      BLB_TRY (fs::create_directories (directory));
      BLB_TRY (fs::write_file_atomic (jar, *data));
      s_log.info ("downloaded authlib-injector {}", json_text (doc, "version"));
      return jar;
    }
  return last;
}

result<std::filesystem::path>
nide8_jar (const std::filesystem::path &directory, const std::string &metadata,
           cancellation_token token)
{
  auto jar = directory / "nide8auth.jar";
  std::string expected;
  auto doc = json::parse (metadata, nullptr, false);
  if (!doc.is_discarded () && doc.is_object ())
    expected = json_text (doc, "jarHash");
  if (fs::exists (jar))
    {
      if (expected.empty ())
        return jar;
      if (auto data = fs::read_file (jar);
          data && iequals (to_hex (sha1::digest (*data)), expected))
        return jar;
    }
  BLB_TRY_ASSIGN (auto data, net::http_get (nide8_jar_url, token));
  if (!expected.empty () && !iequals (to_hex (sha1::digest (data)), expected))
    return make_error (
        errc::checksum_mismatch,
        std::string (i18n::tr ("core.yggdrasil.nide8_checksum_failed")));
  BLB_TRY (fs::create_directories (directory));
  BLB_TRY (fs::write_file_atomic (jar, data));
  s_log.info ("downloaded nide8auth.jar");
  return jar;
}

}

bool
is_yggdrasil (account_type type) noexcept
{
  return type == account_type::yggdrasil || type == account_type::nide8;
}

bool
valid_nide8_id (std::string_view id) noexcept
{
  if (id.size () != 32)
    return false;
  for (char c : id)
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')
          || (c >= 'A' && c <= 'F')))
      return false;
  return true;
}

std::string
nide8_api (std::string_view server_id)
{
  return std::string (nide8_root) + std::string (trim (server_id));
}

std::string
nide8_register_url (std::string_view server_id)
{
  return "https://login.mc-user.com:233/" + std::string (trim (server_id))
         + "/register";
}

std::string
yggdrasil_api (const account &a)
{
  return a.type == account_type::nide8 ? nide8_api (a.server) : a.server;
}

bool
same_yggdrasil_server (std::string_view a, std::string_view b)
{
  auto canonical = [] (std::string_view input) {
    auto url = trim_slash (normalize_url (input));
    if (url.empty ())
      return url;
    auto separator = url.find ("://");
    auto scheme = to_lower (url.substr (0, separator));
    if (scheme != "http" && scheme != "https")
      return std::string ();
    auto begin = separator + 3;
    auto end = url.find_first_of ("/?#", begin);
    auto authority = to_lower (url.substr (begin, end == std::string::npos
                                                    ? end : end - begin));
    auto port = scheme == "https" ? ":443" : ":80";
    if (authority.ends_with (port))
      authority.resize (authority.size () - std::char_traits<char>::length (port));
    if (authority.empty ())
      return std::string ();
    // Only scheme/host are case-insensitive. Separate API paths on one host
    // may belong to different authentication services.
    return scheme + "://" + authority
           + (end == std::string::npos ? std::string () : url.substr (end));
  };
  auto left = canonical (a);
  auto right = canonical (b);
  if (left.empty () || right.empty ())
    return false;
  return left == right;
}

result<yggdrasil_server>
resolve_yggdrasil (std::string_view input, cancellation_token token)
{
  std::string url = normalize_url (input);
  if (url.empty ())
    return make_error (
        errc::invalid_argument,
        std::string (i18n::tr ("core.yggdrasil.enter_server_url")));
  net::http_request request;
  request.url = url;
  BLB_TRY_ASSIGN (auto response, net::http_send (request, token));
  std::string base
      = response.effective_url.empty () ? url : response.effective_url;
  auto location = response.header ("X-Authlib-Injector-API-Location");
  if (!location.empty ())
    {
      auto api = resolve_location (base, location);
      if (api != base)
        {
          request.url = api;
          BLB_TRY_ASSIGN (response, net::http_send (request, token));
          base = response.effective_url.empty () ? api
                                                 : response.effective_url;
        }
    }
  if (!response.ok ())
    return make_error (
        errc::auth,
        i18n::trf ("core.yggdrasil.connect_failed_http", response.status));
  auto doc = json::parse (response.body, nullptr, false);
  if (doc.is_discarded () || !doc.is_object ()
      || (!doc.contains ("meta") && !doc.contains ("signaturePublickey")
          && !doc.contains ("skinDomains")))
    return make_error (
        errc::auth,
        std::string (i18n::tr ("core.yggdrasil.not_yggdrasil_server")));
  yggdrasil_server out;
  out.api = trim_slash (base);
  out.metadata = response.body;
  if (auto meta = doc.find ("meta"); meta != doc.end () && meta->is_object ())
    {
      out.name = json_text (*meta, "serverName");
      if (auto links = meta->find ("links");
          links != meta->end () && links->is_object ())
        {
          out.homepage = json_text (*links, "homepage");
          out.register_url = json_text (*links, "register");
        }
    }
  return out;
}

result<yggdrasil_session>
yggdrasil_login (account_type type, std::string_view server,
                 std::string_view username, std::string_view password,
                 cancellation_token token)
{
  account base;
  base.type = type;
  if (type == account_type::nide8)
    {
      std::string id (trim (server));
      if (!valid_nide8_id (id))
        return make_error (
            errc::invalid_argument,
            std::string (i18n::tr ("core.yggdrasil.invalid_nide8_id")));
      base.server = id;
      if (auto metadata = net::http_get (nide8_api (id), token))
        {
          auto doc = json::parse (*metadata, nullptr, false);
          if (!doc.is_discarded () && doc.is_object ())
            if (auto meta = doc.find ("meta");
                meta != doc.end () && meta->is_object ())
              base.server_name = json_text (*meta, "serverName");
        }
    }
  else
    {
      BLB_TRY_ASSIGN (auto resolved, resolve_yggdrasil (server, token));
      base.server = resolved.api;
      base.server_name = resolved.name;
    }
  base.username = std::string (trim (username));
  base.client_token = random_bytes_hex (16);
  json body = { { "agent", { { "name", "Minecraft" }, { "version", 1 } } },
                { "username", base.username },
                { "password", std::string (password) },
                { "clientToken", base.client_token },
                { "requestUser", true } };
  BLB_TRY_ASSIGN (auto response,
                  post_json (yggdrasil_api (base) + "/authserver/authenticate",
                             body, token));
  if (!response.ok ())
    return server_error (
        response, response.status == 403
                      ? i18n::tr ("core.yggdrasil.invalid_credentials")
                      : i18n::tr ("core.yggdrasil.login_failed"));
  BLB_TRY_ASSIGN (auto doc, object_of (response));
  base.access_token = json_text (doc, "accessToken");
  auto client = json_text (doc, "clientToken");
  if (!client.empty ())
    base.client_token = client;
  if (base.access_token.empty ())
    return make_error (
        errc::auth,
        std::string (i18n::tr ("core.yggdrasil.no_access_token")));
  yggdrasil_session session;
  if (auto list = doc.find ("availableProfiles");
      list != doc.end () && list->is_array ())
    for (const auto &entry : *list)
      if (entry.is_object ())
        {
          auto profile = profile_of (entry);
          if (!profile.id.empty ())
            session.profiles.push_back (std::move (profile));
        }
  auto selected = doc.find ("selectedProfile");
  if (selected != doc.end () && selected->is_object ()
      && !json_text (*selected, "id").empty ())
    {
      session.base
          = with_profile (std::move (base), profile_of (*selected), token);
      return session;
    }
  if (session.profiles.empty ())
    return make_error (
        errc::auth,
        std::string (i18n::tr (type == account_type::nide8
                                   ? i18n::key ("core.yggdrasil.nide8_not_joined")
                                   : i18n::key ("core.yggdrasil.no_profiles"))));
  if (session.profiles.size () == 1)
    {
      BLB_TRY_ASSIGN (
          session.base,
          yggdrasil_select (base, session.profiles.front (), token));
      return session;
    }
  session.base = std::move (base);
  return session;
}

result<account>
yggdrasil_select (const account &base, const yggdrasil_profile &profile,
                  cancellation_token token)
{
  return refresh_with (base, &profile, token);
}

namespace
{

net::http_request
oauth_request (const account &base, std::string_view bearer,
               std::string_view method, std::string_view path)
{
  net::http_request request;
  request.method = std::string (method);
  request.url = yggdrasil_api (base) + std::string (path);
  request.timeout = std::chrono::milliseconds (20000);
  request.headers.push_back (
      { "Authorization", "Bearer " + std::string (bearer) });
  request.headers.push_back ({ "Accept", "application/json" });
  return request;
}

}

result<std::vector<yggdrasil_profile>>
yggdrasil_oauth_profiles (const account &base, std::string_view bearer,
                          cancellation_token token)
{
  BLB_TRY_ASSIGN (auto response,
                  net::http_send (oauth_request (base, bearer, "GET",
                                                 "/sessionserver/session/"
                                                 "minecraft/profile"),
                                  token));
  if (!response.ok ())
    return server_error (
        response, i18n::tr ("core.yggdrasil.oauth_profiles_read_failed"));
  auto doc = json::parse (response.body, nullptr, false);
  if (doc.is_discarded () || !doc.is_array ())
    return make_error (
        errc::auth,
        std::string (i18n::tr ("core.yggdrasil.oauth_no_profiles_reauth")));
  std::vector<yggdrasil_profile> out;
  for (const auto &entry : doc)
    if (entry.is_object ())
      {
        auto profile = profile_of (entry);
        if (!profile.id.empty ())
          out.push_back (std::move (profile));
      }
  return out;
}

result<account>
yggdrasil_oauth_select (const account &base, std::string_view bearer,
                        const yggdrasil_profile &profile,
                        cancellation_token token)
{
  auto request = oauth_request (base, bearer, "POST", "/authserver/oauth");
  request.headers.push_back ({ "Content-Type", "application/json" });
  request.body = json ({ { "uuid", profile.id } }).dump ();
  BLB_TRY_ASSIGN (auto response, net::http_send (request, token));
  if (!response.ok ())
    {
      auto e = server_error (response,
                             i18n::tr ("core.yggdrasil.oauth_token_failed"));
      if (response.status == 401)
        e.code = errc::auth_expired;
      return e;
    }
  BLB_TRY_ASSIGN (auto doc, object_of (response));
  account out = base;
  out.access_token = json_text (doc, "accessToken");
  out.client_token = json_text (doc, "clientToken");
  if (out.access_token.empty ())
    {
      auto message = json_text (doc, "message");
      return make_error (
          errc::auth,
          message.empty ()
              ? std::string (i18n::tr ("core.yggdrasil.no_access_token"))
              : message);
    }
  auto selected = doc.find ("selectedProfile");
  if (selected != doc.end () && selected->is_object ()
      && !json_text (*selected, "id").empty ())
    return with_profile (std::move (out), profile_of (*selected), token);
  return with_profile (std::move (out), profile, token);
}

result<account>
yggdrasil_refresh (const account &current, cancellation_token token)
{
  if (!is_yggdrasil (current.type))
    return current;
  return refresh_with (current, nullptr, token);
}

result<account>
yggdrasil_ensure (const account &current, cancellation_token token)
{
  if (!is_yggdrasil (current.type))
    return current;
  json body = { { "accessToken", current.access_token } };
  if (!current.client_token.empty ())
    body["clientToken"] = current.client_token;
  BLB_TRY_ASSIGN (auto response,
                  post_json (yggdrasil_api (current) + "/authserver/validate",
                             body, token));
  if (response.ok ())
    return current;
  s_log.info ("token of {} is no longer valid, refreshing", current.name);
  return refresh_with (current, nullptr, token);
}

result<std::vector<std::string>>
yggdrasil_agent (const account &a, const std::filesystem::path &directory,
                 cancellation_token token)
{
  std::vector<std::string> out;
  if (a.type == account_type::nide8)
    {
      auto metadata = net::http_get (nide8_api (a.server), token);
      BLB_TRY_ASSIGN (
          auto jar,
          nide8_jar (directory, metadata ? *metadata : std::string (), token));
      out.push_back ("-javaagent:" + path_to_native (jar) + "=" + a.server);
      out.emplace_back ("-Dnide8auth.client=true");
      return out;
    }
  BLB_TRY_ASSIGN (auto jar, authlib_jar (directory, token));
  auto metadata = net::http_get (a.server, token);
  if (!metadata)
    return make_error (
        metadata.err ().code,
        i18n::trf ("core.yggdrasil.third_party_connect_failed",
                   metadata.err ().message));
  if (current_platform ().os == os_type::windows)
    out.emplace_back ("-Djavax.net.ssl.trustStoreType=WINDOWS-ROOT");
  out.push_back ("-javaagent:" + path_to_native (jar) + "=" + a.server);
  out.emplace_back ("-Dauthlibinjector.side=client");
  out.push_back (
      "-Dauthlibinjector.yggdrasil.prefetched="
      + base64_encode (std::span<const std::uint8_t> (
          reinterpret_cast<const std::uint8_t *> (metadata->data ()),
          metadata->size ())));
  return out;
}

}
