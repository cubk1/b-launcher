#pragma once

#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace b_launcher_base
{

// Read a boolean member without coercing strings or numbers.
inline bool
json_bool (const nlohmann::json &node, std::string_view key,
           bool fallback = false)
{
  auto it = node.find (key);
  return it != node.end () && it->is_boolean () ? it->get<bool> () : fallback;
}

// Read a string member, using the fallback for missing members or other types.
inline std::string
json_text (const nlohmann::json &node, std::string_view key,
           std::string_view fallback = {})
{
  auto it = node.find (key);
  if (it == node.end () || !it->is_string ())
    return std::string (fallback);
  return it->get<std::string> ();
}

inline std::int64_t
json_int (const nlohmann::json &node, std::string_view key,
          std::int64_t fallback = 0)
{
  if (!node.is_object ())
    return fallback;
  auto it = node.find (key);
  if (it == node.end ())
    return fallback;
  if (it->is_number_unsigned ())
    {
      auto value = it->get<std::uint64_t> ();
      return value <= static_cast<std::uint64_t> (
                          std::numeric_limits<std::int64_t>::max ())
                 ? static_cast<std::int64_t> (value)
                 : fallback;
    }
  if (it->is_number_integer ())
    return it->get<std::int64_t> ();
  if (it->is_number_float ())
    {
      double value = it->get<double> ();
      double lower = static_cast<double> (
          std::numeric_limits<std::int64_t>::min ());
      if (std::isfinite (value) && value >= lower && value < -lower)
        return static_cast<std::int64_t> (value);
    }
  return fallback;
}

inline std::vector<std::string>
json_strings (const nlohmann::json &node, std::string_view key)
{
  std::vector<std::string> out;
  auto it = node.find (key);
  if (it != node.end () && it->is_array ())
    for (const auto &item : *it)
      if (item.is_string ())
        out.push_back (item.get<std::string> ());
  return out;
}

}
