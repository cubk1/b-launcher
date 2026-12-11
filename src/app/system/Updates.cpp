#include "app/system/Updates.h"
#include "app/system/Customization.h"
#include "app/system/Features.h"
#include "app/system/AsyncTasks.h"
#include "app/system/About.h"
#include "app/system/Platform.h"
#include "app/system/Server.h"
#include "app/system/Notices.h"

#include <core/base/cancellation.hpp>
#include <core/base/i18n.hpp>
#include <core/base/json.hpp>
#include <core/network/http_client.hpp>

#include <algorithm>
#include <chrono>
#include <string>
#include <utility>
#include <vector>

namespace Updates {

    namespace blb = b_launcher_base;

    namespace {
        const std::string CONFIG_URL = Server::file("config.json");

        struct Result {
            bool ok = false;
            std::string version;
            std::string url;
            std::string error;
        };

        AsyncTasks tasks;
        State current = State::Idle;
        bool notifyFound = false;
        bool notifyFailure = false;
        std::string latestVersion;
        std::string downloadUrl = About::RELEASES_URL;

        std::vector<std::string> parts(const std::string& version) {
            std::vector<std::string> out;
            size_t i = 0;
            while (i < version.size() && (version[i] < '0' || version[i] > '9')) {
                i++;
            }
            while (i < version.size()) {
                size_t start = i;
                while (i < version.size() && version[i] >= '0' && version[i] <= '9') {
                    i++;
                }
                if (start == i) {
                    break;
                }
                while (start + 1 < i && version[start] == '0') {
                    start++;
                }
                out.push_back(version.substr(start, i - start));
                if (i >= version.size() || version[i] != '.') {
                    break;
                }
                i++;
            }
            return out;
        }

        bool newer(const std::string& candidate, const std::string& installed) {
            std::vector<std::string> a = parts(candidate);
            std::vector<std::string> b = parts(installed);
            size_t n = std::max(a.size(), b.size());
            a.resize(n, "0");
            b.resize(n, "0");
            for (size_t i = 0; i < n; i++) {
                if (a[i].size() != b[i].size()) {
                    return a[i].size() > b[i].size();
                }
                if (a[i] != b[i]) {
                    return a[i] > b[i];
                }
            }
            return false;
        }

        void complete(const Result& done) {
            if (!done.ok) {
                current = State::Failed;
                if (notifyFailure) {
                    Notices::add(Notices::Kind::Failed, I18n::trf("system.updates.check_failed", done.error), 5000);
                }
                return;
            }
            latestVersion = done.version;
            downloadUrl = done.url.empty() ? std::string(About::RELEASES_URL) : done.url;
            current = newer(done.version, About::VERSION) ? State::Available : State::Latest;
            if (current == State::Available && notifyFound) {
                Notices::add(Notices::Kind::Info, I18n::trf("system.updates.available_notice", latestVersion), 6000);
            }
        }
    }

    bool enabled() {
#if defined(BLB_NO_UPDATE_CHECK)
        return false;
#else
        return !Customization::updatesDisabled() && Features::enabled(Features::UPDATE_CHECK);
#endif
    }

    void check(bool found, bool failure) {
        if (!enabled() || current == State::Checking) {
            return;
        }
        current = State::Checking;
        notifyFound = found;
        notifyFailure = failure;
        tasks.run([](blb::cancellation_token token) -> AsyncTasks::Continuation {
            Result fetched;
            blb::net::http_request request;
            request.url = CONFIG_URL;
            request.headers.push_back({"User-Agent", Platform::USER_AGENT});
            request.timeout = std::chrono::seconds(15);
            auto response = blb::net::http_send(request, token);
            if (!response) {
                fetched.error = response.err().message;
            } else if (!response->ok()) {
                fetched.error = "HTTP " + std::to_string(response->status);
            } else {
                nlohmann::json doc = nlohmann::json::parse(response->body, nullptr, false);
                fetched.version = doc.is_object() ? blb::json_text(doc, "latest_version") : std::string();
                if (fetched.version.empty()) {
                    fetched.error = I18n::tr("system.updates.invalid_info");
                } else {
                    fetched.ok = true;
                    fetched.url = blb::json_text(doc, "download_url");
                    if (fetched.url.empty()) {
                        fetched.url = blb::json_text(doc, "url");
                    }
                }
            }
            return [fetched = std::move(fetched)] { complete(fetched); };
        }, [](const std::string& error) -> AsyncTasks::Continuation {
            return [error] {
                Result failed;
                failed.error = error;
                complete(failed);
            };
        });
    }

    State state() {
        return current;
    }

    const std::string& latest() {
        return latestVersion;
    }

    void openDownload() {
        Platform::openUrl(downloadUrl);
    }

    void poll() {
        tasks.poll();
    }

    void shutdown() {
        tasks.stop();
    }
}
