#include "app/system/Connectivity.h"

#include <core/network/http_client.hpp>

#include <string>
#include <vector>

namespace Connectivity {

    namespace {
        namespace blb = b_launcher_base;
        const std::vector<std::string>& internetHosts() {
            static const std::vector<std::string> hosts = {
                    "8.8.8.8",
                    "1.2.4.8",
                    "223.5.5.5",
            };
            return hosts;
        }

        constexpr unsigned short DNS_PORT = 53;

        bool answered(const std::string& url, std::chrono::milliseconds timeout, blb::cancellation_token token) {
            if (token.is_cancelled()) {
                return false;
            }
            blb::net::http_request request;
            request.method = "HEAD";
            request.url = url;
            request.timeout = timeout;
            request.follow_redirects = true;
            request.max_response_size = 4096;
            auto response = blb::net::http_send(request, token);
            return response.has_value();
        }
    }

    bool answers(const std::string& url, std::chrono::milliseconds timeout, blb::cancellation_token token) {
        return !url.empty() && answered(url, timeout, token);
    }

    bool answers(const std::vector<std::string>& urls, std::chrono::milliseconds timeout,
                 blb::cancellation_token token) {
        for (const std::string& url : urls) {
            if (token.is_cancelled()) {
                return false;
            }
            if (answered(url, timeout, token)) {
                return true;
            }
        }
        return false;
    }

    bool internet(std::chrono::milliseconds timeout, blb::cancellation_token token) {
        for (const std::string& host : internetHosts()) {
            if (token.is_cancelled()) {
                return false;
            }
            if (blb::net::tcp_reachable(host, DNS_PORT, timeout, token)) {
                return true;
            }
        }
        return false;
    }
}
