#include <core/base/format.hpp>
#include <core/base/fs.hpp>
#include <core/base/json.hpp>
#include <core/base/strings.hpp>
#include <core/meta/asset_index.hpp>

namespace b_launcher_base::meta
{

result<asset_index>
parse_asset_index (std::string_view json)
{
  auto doc = nlohmann::json::parse (json, nullptr, false);
  if (doc.is_discarded () || !doc.is_object ())
    return make_error (errc::parse, "invalid asset index");
  asset_index index;
  index.is_virtual = json_bool (doc, "virtual");
  index.map_to_resources = json_bool (doc, "map_to_resources");
  if (auto objects = doc.find ("objects"); objects != doc.end ())
    {
      if (!objects->is_object ())
        return make_error (errc::parse, "invalid asset index");
      index.objects.reserve (objects->size ());
      for (const auto &[name, body] : objects->items ())
        {
          if (!body.is_object ())
            return make_error (errc::parse, "invalid asset index");
          asset_object object;
          object.name = name;
          std::string hash = json_text (body, "hash");
          if (hash.empty () || !from_hex (hash, object.hash))
            return make_error (
                errc::parse, sformat ("asset '{}' has no hash", object.name));
          if (auto size = body.find ("size"); size != body.end ())
            {
              if (size->is_number_unsigned ())
                object.size = size->get<std::uint64_t> ();
              else if (size->is_number_integer ()
                       && size->get<std::int64_t> () >= 0)
                object.size
                    = static_cast<std::uint64_t> (size->get<std::int64_t> ());
            }
          index.objects.push_back (std::move (object));
        }
    }
  if (index.is_virtual || index.map_to_resources)
    for (const auto &object : index.objects)
      if (!fs::safe_relative (object.name))
        return make_error (errc::parse,
                           sformat ("invalid asset path '{}'", object.name));
  return index;
}

std::string
asset_object_path (const sha1_digest &hash)
{
  auto hex = to_hex (hash);
  return hex.substr (0, 2) + "/" + hex;
}

std::string
asset_object_url (const sha1_digest &hash)
{
  return std::string (asset_object_base_url) + asset_object_path (hash);
}

}
