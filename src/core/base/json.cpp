#include <core/base/json.hpp>

#include <cmath>
#include <limits>

namespace b_launcher_base
{

bool
json_bool (const nlohmann::json &node, std::string_view key,
           bool fallback) noexcept
{
  if (!node.is_object ())
    return fallback;
  auto it = node.find (key);
  if (it == node.end ())
    return fallback;
  if (const auto *val = it->get_ptr<const nlohmann::json::boolean_t *> ())
    return *val;
  return fallback;
}

std::string
json_text (const nlohmann::json &node, std::string_view key,
           std::string_view fallback)
{
  if (!node.is_object ())
    return std::string (fallback);
  auto it = node.find (key);
  if (it != node.end ())
    if (const auto *val = it->get_ptr<const nlohmann::json::string_t *> ())
      return *val;
  return std::string (fallback);
}

std::int64_t
json_int (const nlohmann::json &node, std::string_view key,
          std::int64_t fallback) noexcept
{
  if (!node.is_object ())
    return fallback;
  auto it = node.find (key);
  if (it == node.end ())
    return fallback;
  if (const auto *u
      = it->get_ptr<const nlohmann::json::number_unsigned_t *> ())
    {
      return *u <= static_cast<nlohmann::json::number_unsigned_t> (
                       std::numeric_limits<std::int64_t>::max ())
                 ? static_cast<std::int64_t> (*u)
                 : fallback;
    }
  if (const auto *s = it->get_ptr<const nlohmann::json::number_integer_t *> ())
    return static_cast<std::int64_t> (*s);
  if (const auto *d = it->get_ptr<const nlohmann::json::number_float_t *> ())
    {
      double value = static_cast<double> (*d);
      double lower = static_cast<double> (
          std::numeric_limits<std::int64_t>::min ());
      if (std::isfinite (value) && value >= lower && value < -lower)
        return static_cast<std::int64_t> (value);
    }
  return fallback;
}

std::vector<std::string>
json_strings (const nlohmann::json &node, std::string_view key)
{
  std::vector<std::string> out;
  if (!node.is_object ())
    return out;
  auto it = node.find (key);
  if (it != node.end ())
    if (const auto *arr = it->get_ptr<const nlohmann::json::array_t *> ())
      {
        out.reserve (arr->size ());
        for (const auto &item : *arr)
          if (const auto *s
              = item.get_ptr<const nlohmann::json::string_t *> ())
            out.push_back (*s);
      }
  return out;
}

}
