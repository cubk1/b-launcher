#pragma once

#include <nlohmann/json.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace b_launcher_base
{

// Read a boolean member without coercing strings or numbers.
bool json_bool (const nlohmann::json &node, std::string_view key,
                bool fallback = false) noexcept;

// Read a string member, using the fallback for missing members or other types.
std::string json_text (const nlohmann::json &node, std::string_view key,
                       std::string_view fallback = {});

std::int64_t json_int (const nlohmann::json &node, std::string_view key,
                       std::int64_t fallback = 0) noexcept;

std::vector<std::string> json_strings (const nlohmann::json &node,
                                       std::string_view key);

}
