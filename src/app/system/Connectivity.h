#pragma once

#include <core/base/cancellation.hpp>

#include <chrono>
#include <string>
#include <vector>

namespace Connectivity {
    bool answers(const std::string& url, std::chrono::milliseconds timeout = std::chrono::seconds(3),
                 b_launcher_base::cancellation_token token = {});
    bool answers(const std::vector<std::string>& urls, std::chrono::milliseconds timeout = std::chrono::seconds(3),
                 b_launcher_base::cancellation_token token = {});
    bool internet(std::chrono::milliseconds timeout = std::chrono::seconds(3),
                  b_launcher_base::cancellation_token token = {});
}
