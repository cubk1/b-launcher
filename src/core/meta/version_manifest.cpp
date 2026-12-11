#include <core/base/format.hpp>
#include <core/base/json.hpp>
#include <core/base/log.hpp>
#include <core/meta/version_manifest.hpp>
#include <core/network/http_client.hpp>

namespace b_launcher_base::meta
{

const manifest_version *
version_manifest::find (std::string_view id) const
{
  for (const auto &v : versions)
    if (v.id == id)
      return &v;
  return nullptr;
}

result<version_manifest>
parse_version_manifest (std::string_view json)
{
  auto doc = nlohmann::json::parse (json, nullptr, false);
  if (doc.is_discarded () || !doc.is_object ())
    return make_error (errc::parse, "invalid version manifest");
  version_manifest manifest;
  if (auto latest = doc.find ("latest"); latest != doc.end ())
    {
      if (!latest->is_object ())
        return make_error (errc::parse, "invalid version manifest");
      manifest.latest_release = json_text (*latest, "release");
      manifest.latest_snapshot = json_text (*latest, "snapshot");
    }
  if (auto versions = doc.find ("versions"); versions != doc.end ())
    {
      if (!versions->is_array ())
        return make_error (errc::parse, "invalid version manifest");
      manifest.versions.reserve (versions->size ());
      for (const auto &entry : *versions)
        {
          if (!entry.is_object ())
            return make_error (errc::parse, "invalid version manifest");
          manifest_version v;
          v.id = json_text (entry, "id");
          v.type = json_text (entry, "type");
          v.url = json_text (entry, "url");
          v.time = json_text (entry, "time");
          v.release_time = json_text (entry, "releaseTime");
          v.sha1 = json_text (entry, "sha1");
          v.compliance_level
              = static_cast<int> (json_int (entry, "complianceLevel", 0));
          manifest.versions.push_back (std::move (v));
        }
    }
  return manifest;
}

result<version_manifest>
fetch_version_manifest (const net::mirror_provider &mirror,
                        cancellation_token token)
{
  auto urls = mirror.resolve (version_manifest_url);
  BLB_TRY_ASSIGN (auto body, net::http_get (urls, token));
  return parse_version_manifest (body);
}

}
