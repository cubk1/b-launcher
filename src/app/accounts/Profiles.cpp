#include "app/accounts/Profiles.h"
#include "app/accounts/Accounts.h"
#include "app/accounts/Avatars.h"
#include "app/system/AsyncTasks.h"
#include "app/system/Notices.h"
#include "app/system/Platform.h"

#include <core/auth/offline.hpp>
#include <core/base/fs.hpp>
#include <core/base/i18n.hpp>
#include <core/base/json.hpp>
#include <core/base/strings.hpp>
#include <core/network/http_client.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <optional>
#include <string_view>

namespace Profiles {

    namespace blb = b_launcher_base;

    namespace {
        using Continuation = AsyncTasks::Continuation;
        using json = nlohmann::json;

        const char* const BASE = "https://api.minecraftservices.com/minecraft/profile";
        const char* const JOIN = "https://sessionserver.mojang.com/session/minecraft/join";
        const char* const OPTIFINE_CAPES = "http://s.optifine.net/capes/";
        const char* const OPTIFINE_EDITOR = "https://optifine.net/capeChange";
        constexpr int CAPE_SCALE = 8;
        constexpr int RENAME_DAYS = 30;

        AsyncTasks tasks;
        std::map<std::string, Profile> profiles;
        std::map<std::string, uint64_t> loadVersions;
        std::map<std::string, NameCheck> checks;
        const NameCheck noCheck;

        struct Image {
            bool requested = false;
            std::shared_ptr<const Pixels> pixels;
            bool failed = false;
        };
        std::map<std::string, Image> images;

        struct Session {
            blb::auth::account account;
            std::shared_ptr<blb::auth::microsoft_authenticator> auth;
            bool renewed = false;
            bool expired = false;
        };

        std::optional<Session> sessionOf(const std::string& key) {
            const blb::auth::account* account = Accounts::find(key);
            if (account == nullptr || account->type != blb::auth::account_type::microsoft) {
                return std::nullopt;
            }
            return Session{*account, Accounts::authenticator(*account)};
        }

        std::optional<blb::error> renew(Session& session, blb::cancellation_token token) {
            if (session.auth == nullptr) {
                session.expired = true;
                return blb::make_error(blb::errc::auth_expired,
                                       std::string(I18n::tr("accounts.profile.auth_expired_short")));
            }
            auto fresh = session.auth->refresh(session.account, token);
            if (!fresh) {
                session.expired = fresh.err().code == blb::errc::auth_expired;
                return fresh.err();
            }
            session.account = *fresh;
            session.renewed = true;
            return std::nullopt;
        }

        blb::result<blb::net::http_response> call(Session& session, const std::string& method, const std::string& path,
                                                  const std::string& body, const std::string& type,
                                                  blb::cancellation_token token) {
            if (!session.renewed && session.account.needs_refresh()) {
                if (std::optional<blb::error> failed = renew(session, token)) {
                    return *failed;
                }
            }
            for (;;) {
                blb::net::http_request request;
                request.method = method;
                request.url = std::string(BASE) + path;
                request.headers.push_back({"Authorization", "Bearer " + session.account.access_token});
                request.headers.push_back({"Accept", "application/json"});
                if (!type.empty()) {
                    request.headers.push_back({"Content-Type", type});
                }
                request.body = body;
                auto response = blb::net::http_send(request, token);
                if (!response) {
                    return response.err();
                }
                if (response->status == 401 && !session.renewed) {
                    if (std::optional<blb::error> failed = renew(session, token)) {
                        return *failed;
                    }
                    continue;
                }
                if (response->status == 401) {
                    session.expired = true;
                }
                return response;
            }
        }

        std::string problemOf(const blb::net::http_response& response, const std::string& invalid,
                              const std::string& forbidden) {
            json doc = json::parse(response.body, nullptr, false);
            std::string detail;
            if (doc.is_object()) {
                if (auto details = doc.find("details"); details != doc.end() && details->is_object()) {
                    detail = blb::json_text(*details, "status");
                }
                if (detail.empty()) {
                    detail = blb::json_text(doc, "errorMessage");
                }
            }
            if (detail == "DUPLICATE") {
                return std::string(I18n::tr("accounts.profile.name_taken"));
            }
            if (detail == "NOT_ALLOWED") {
                return std::string(I18n::tr("accounts.profile.name_not_allowed"));
            }
            switch (response.status) {
                case 400:
                    if (!invalid.empty()) {
                        return invalid;
                    }
                    break;
                case 401: return std::string(I18n::tr("accounts.error.auth_expired"));
                case 403:
                    if (!forbidden.empty()) {
                        return forbidden;
                    }
                    break;
                case 404: return std::string(I18n::tr("accounts.profile.no_minecraft"));
                case 429: return std::string(I18n::tr("accounts.profile.rate_limited"));
                default: break;
            }
            return detail.empty() ? I18n::trf("accounts.profile.http_status", response.status)
                                  : I18n::trf("accounts.profile.http_status_detail", response.status, detail);
        }

        std::string dayAfter(const std::string& stamp, int days) {
            int year = 0;
            int month = 0;
            int day = 0;
            if (std::sscanf(stamp.c_str(), "%d-%d-%d", &year, &month, &day) != 3) {
                return std::string();
            }
            std::chrono::year_month_day date{std::chrono::year(year), std::chrono::month((unsigned) month),
                                             std::chrono::day((unsigned) day)};
            if (!date.ok()) {
                return std::string();
            }
            std::chrono::year_month_day later{std::chrono::sys_days(date) + std::chrono::days(days)};
            char text[16];
            std::snprintf(text, sizeof(text), "%04d-%02u-%02u", (int) later.year(), (unsigned) later.month(),
                          (unsigned) later.day());
            return text;
        }

        std::string today() {
            std::chrono::year_month_day now{std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now())};
            char text[16];
            std::snprintf(text, sizeof(text), "%04d-%02u-%02u", (int) now.year(), (unsigned) now.month(),
                          (unsigned) now.day());
            return text;
        }

        std::string_view skinTextureId(std::string_view url) {
            constexpr std::string_view path = "/texture/";
            size_t at = url.find(path);
            if (at == std::string_view::npos) return {};
            std::string_view origin = url.substr(0, at);
            if (!blb::iequals(origin, "https://textures.minecraft.net") &&
                !blb::iequals(origin, "http://textures.minecraft.net")) {
                return {};
            }
            std::string_view hash = url.substr(at + path.size());
            if (hash.size() > 128 || hash.find_first_not_of("0123456789abcdefABCDEF") != std::string_view::npos) {
                return {};
            }
            return hash;
        }

        bool parse(const std::string& body, Profile& out) {
            json doc = json::parse(body, nullptr, false);
            if (!doc.is_object() || blb::json_text(doc, "name").empty()) {
                return false;
            }
            out.name = blb::json_text(doc, "name");
            out.skinUrl.clear();
            out.slim.reset();
            if (auto skins = doc.find("skins"); skins != doc.end() && skins->is_array()) {
                for (const json& skin : *skins) {
                    if (skin.is_object() && blb::json_text(skin, "state") == "ACTIVE") {
                        out.skinUrl = blb::json_text(skin, "url");
                        if (skinTextureId(out.skinUrl).empty()) {
                            out.skinUrl.clear();
                            break;
                        }
                        std::string variant = blb::to_lower(blb::json_text(skin, "variant"));
                        if (variant == "classic" || variant == "slim") {
                            out.slim = variant == "slim";
                        }
                        break;
                    }
                }
            }
            out.capes.clear();
            if (auto capes = doc.find("capes"); capes != doc.end() && capes->is_array()) {
                for (const json& cape : *capes) {
                    if (cape.is_object() && !blb::json_text(cape, "id").empty()) {
                        out.capes.push_back(Cape{blb::json_text(cape, "id"), blb::json_text(cape, "alias"),
                                                 blb::json_text(cape, "url"),
                                                 blb::json_text(cape, "state") == "ACTIVE"});
                    }
                }
            }
            return true;
        }

        void settle(const std::string& key, const Session& session, const Profile* profile) {
            const blb::auth::account* account = Accounts::find(key);
            if (account == nullptr) {
                return;
            }
            blb::auth::account updated = session.renewed ? session.account : *account;
            if (profile != nullptr) {
                updated.name = profile->name;
                updated.skin_url = profile->skinUrl;
            }
            if (session.renewed || updated.name != account->name || updated.skin_url != account->skin_url) {
                Accounts::refreshed(updated);
            }
            // Saving refreshed credentials clears the old expiry marker. Apply
            // the final response's authentication state after that write.
            if (session.expired) {
                Accounts::markExpired(key);
            }
        }

        void lookOptiFine(const std::string& key, const std::string& name);

        bool currentLoad(const std::string& key, uint64_t version) {
            auto found = loadVersions.find(key);
            return found != loadVersions.end() && found->second == version && Accounts::find(key) != nullptr;
        }

        void load(const std::string& key) {
            uint64_t version = ++loadVersions[key];
            Profile& entry = profiles[key];
            std::optional<Session> found = sessionOf(key);
            if (!found) {
                entry.status = Status::Failed;
                entry.error = std::string(I18n::tr("accounts.profile.microsoft_only"));
                return;
            }
            entry.status = Status::Loading;
            entry.error.clear();
            tasks.run(
                    [key, version, session = *found](blb::cancellation_token token) mutable -> Continuation {
                        Profile out;
                        std::string problem;
                        auto response = call(session, "GET", std::string(), std::string(), std::string(), token);
                        if (!response) {
                            problem = Accounts::describe(response.err());
                        } else if (!response->ok()) {
                            problem = problemOf(*response, std::string(), std::string());
                        } else if (!parse(response->body, out)) {
                            problem = std::string(I18n::tr("accounts.profile.invalid_content"));
                        }
                        if (problem.empty()) {
                            auto change = call(session, "GET", "/namechange", std::string(), std::string(), token);
                            json doc = change && change->ok() ? json::parse(change->body, nullptr, false) : json();
                            if (doc.is_object()) {
                                auto allowed = doc.find("nameChangeAllowed");
                                out.renameAllowed =
                                        allowed == doc.end() || !allowed->is_boolean() || allowed->get<bool>();
                                if (!out.renameAllowed) {
                                    out.renameAfter = dayAfter(blb::json_text(doc, "changedAt"), RENAME_DAYS);
                                }
                            }
                        }
                        return [key, version, session, out, problem] {
                            if (!currentLoad(key, version)) return;
                            Profile& entry = profiles[key];
                            if (!problem.empty()) {
                                entry.status = Status::Failed;
                                entry.error = problem;
                                settle(key, session, nullptr);
                                return;
                            }
                            bool skinChanged = entry.slim != out.slim ||
                                    !blb::iequals(skinTextureId(entry.skinUrl), skinTextureId(out.skinUrl));
                            std::string working = entry.working;
                            entry = out;
                            entry.working = working;
                            entry.status = Status::Ready;
                            settle(key, session, &entry);
                            if (skinChanged) {
                                Avatars::refresh(key);
                            }
                            lookOptiFine(key, entry.name);
                        };
                    },
                    [key, version](const std::string& error) -> Continuation {
                        return [key, version, error] {
                            if (!currentLoad(key, version)) return;
                            profiles[key].status = Status::Failed;
                            profiles[key].error = error;
                        };
                    });
        }

        struct Change {
            std::string working;
            std::string method;
            std::string path;
            std::string body;
            std::string type;
            std::string invalid;
            std::string forbidden;
            std::string done;
            std::function<void(Profile&)> after;
            std::optional<bool> expectedSlim = std::nullopt;
            std::string skinUrl = {};
        };

        Change skinChange(std::string done) {
            return Change{"skin",        "POST",          "/skins",
                          std::string(), std::string(),   std::string(I18n::tr("accounts.profile.skin_rejected")),
                          std::string(), std::move(done), nullptr};
        }

        void setSkinBody(Change& request, const std::string& data, bool slim) {
            std::string boundary = "----BLauncher" + blb::random_bytes_hex(12);
            request.type = "multipart/form-data; boundary=" + boundary;
            request.body = "--" + boundary + "\r\nContent-Disposition: form-data; name=\"variant\"\r\n\r\n" +
                    (slim ? "slim" : "classic") + "\r\n--" + boundary +
                    "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"skin.png\"\r\n"
                    "Content-Type: image/png\r\n\r\n" +
                    data + "\r\n--" + boundary + "--\r\n";
        }

        blb::result<blb::net::http_response> sendChange(Session& session, Change& request,
                                                        blb::cancellation_token token) {
            if (!request.skinUrl.empty()) {
                // URL-based skin changes can return HTTP 403. Upload the original PNG without re-encoding it.
                std::string_view hash = skinTextureId(request.skinUrl);
                if (hash.empty() || !request.expectedSlim.has_value()) {
                    return blb::make_error(blb::errc::parse, std::string(I18n::tr("accounts.profile.invalid_content")));
                }
                blb::net::http_request texture;
                texture.url = "https://textures.minecraft.net/texture/" + std::string(hash);
                texture.follow_redirects = false;
                texture.max_response_size = 1024 * 1024;
                auto response = blb::net::http_send(texture, token);
                if (!response) {
                    auto code = response.err().code;
                    if (code == blb::errc::cancelled) return response.err();
                    auto message = code == blb::errc::size_mismatch
                            ? I18n::key("accounts.profile.invalid_skin_response")
                            : I18n::key("accounts.profile.skin_download_failed");
                    return blb::make_error(blb::errc::unknown, std::string(I18n::tr(message)));
                }
                if (!response->ok()) {
                    return blb::make_error(blb::errc::http_status,
                                           std::string(I18n::tr("accounts.profile.skin_download_failed")));
                }
                const std::string& data = response->body;
                auto decoded = Pixels::decodePng(data.data(), data.size(), 64);
                if (!decoded || decoded->width != 64 || (decoded->height != 64 && decoded->height != 32)) {
                    return blb::make_error(blb::errc::parse,
                                           std::string(I18n::tr("accounts.profile.invalid_skin_response")));
                }
                setSkinBody(request, data, *request.expectedSlim);
            }
            return call(session, request.method, request.path, request.body, request.type, token);
        }

        void change(const std::string& key, Change request) {
            Profile& entry = profiles[key];
            std::optional<Session> found = sessionOf(key);
            if (!entry.working.empty() || entry.status != Status::Ready || !found) {
                return;
            }
            entry.working = request.working;
            // A read started before this mutation must not restore old profile data.
            ++loadVersions[key];
            tasks.run(
                    [key, request, session = *found](blb::cancellation_token token) mutable -> Continuation {
                        auto response = sendChange(session, request, token);
                        std::string problem;
                        Profile out;
                        bool parsed = false;
                        if (!response) {
                            problem = Accounts::describe(response.err());
                        } else if (!response->ok()) {
                            problem = problemOf(*response, request.invalid, request.forbidden);
                        } else {
                            parsed = parse(response->body, out);
                            // A successful POST may omit the updated profile or still show the previous model.
                            if (request.expectedSlim.has_value() && (!parsed || out.slim != request.expectedSlim)) {
                                auto check = call(session, "GET", "", "", "", token);
                                if (!check) {
                                    problem = Accounts::describe(check.err());
                                } else if (!check->ok()) {
                                    problem = problemOf(*check, "", "");
                                } else if (!parse(check->body, out) || out.slim != request.expectedSlim) {
                                    problem = I18n::tr("accounts.profile.skin_model_unconfirmed");
                                } else {
                                    parsed = true;
                                }
                            }
                        }
                        return [key, request, session, out, parsed, problem] {
                            auto foundEntry = profiles.find(key);
                            if (foundEntry != profiles.end()) {
                                foundEntry->second.working.clear();
                            }
                            if (Accounts::find(key) == nullptr || foundEntry == profiles.end()) {
                                return;
                            }
                            Profile& entry = foundEntry->second;
                            if (!problem.empty()) {
                                settle(key, session, nullptr);
                                Notices::add(Notices::Kind::Failed, problem, 5000);
                                return;
                            }
                            if (parsed) {
                                entry.name = out.name;
                                entry.skinUrl = out.skinUrl;
                                entry.slim = out.slim;
                                entry.capes = out.capes;
                            }
                            if (request.after) {
                                request.after(entry);
                            }
                            settle(key, session, parsed ? &entry : nullptr);
                            if (request.working == "skin") {
                                Avatars::refresh(key);
                            }
                            Notices::add(Notices::Kind::Done, request.done, 3000);
                            if (!parsed) {
                                load(key);
                            }
                        };
                    },
                    [key](const std::string& error) -> Continuation {
                        return [key, error] {
                            if (auto foundEntry = profiles.find(key); foundEntry != profiles.end()) {
                                foundEntry->second.working.clear();
                            }
                            if (Accounts::find(key) != nullptr) {
                                Notices::add(Notices::Kind::Failed, error, 5000);
                            }
                        };
                    });
        }

        uint32_t unitOf(const Pixels& source) {
            if (source.width % 46 == 0 && source.height % 22 == 0) {
                return (uint32_t) std::max(1, source.width / 46);
            }
            return (uint32_t) std::max(1, source.width / 64);
        }

        const unsigned char* at(const Pixels& source, int x, int y) {
            return source.rgba.data() + ((size_t) y * source.width + x) * 4;
        }

        std::shared_ptr<const Pixels> enlarge(const std::vector<unsigned char>& rgba, int width, int height,
                                              int scale) {
            auto out = std::make_shared<Pixels>();
            out->width = width * scale;
            out->height = height * scale;
            out->rgba.resize((size_t) out->width * out->height * 4);
            for (int y = 0; y < out->height; y++) {
                for (int x = 0; x < out->width; x++) {
                    const unsigned char* from = rgba.data() + ((size_t) (y / scale) * width + x / scale) * 4;
                    std::copy(from, from + 4, out->rgba.data() + ((size_t) y * out->width + x) * 4);
                }
            }
            return out;
        }

        std::shared_ptr<const Pixels> capeImage(const Pixels& source) {
            if (source.width < 22 || source.height < 17) {
                return nullptr;
            }
            int unit = (int) unitOf(source);
            std::vector<unsigned char> front((size_t) 10 * 16 * 4);
            for (int y = 0; y < 16; y++) {
                for (int x = 0; x < 10; x++) {
                    int sx = (1 + x) * unit;
                    int sy = (1 + y) * unit;
                    if (sx >= source.width || sy >= source.height) {
                        continue;
                    }
                    const unsigned char* from = at(source, sx, sy);
                    std::copy(from, from + 4, front.data() + ((size_t) y * 10 + x) * 4);
                }
            }
            return enlarge(front, 10, 16, CAPE_SCALE);
        }

        void lookOptiFine(const std::string& key, const std::string& name) {
            Profile& entry = profiles[key];
            std::string url = std::string(OPTIFINE_CAPES) + name + ".png";
            entry.optifine = OptiFine::Checking;
            entry.optifineUrl = url;
            tasks.run(
                    [key, url](blb::cancellation_token token) -> Continuation {
                        blb::net::http_request request;
                        request.url = url;
                        request.timeout = std::chrono::milliseconds(15000);
                        auto response = blb::net::http_send(request, token);
                        OptiFine state = OptiFine::Failed;
                        std::shared_ptr<const Pixels> made;
                        if (response && response->status == 404) {
                            state = OptiFine::None;
                        } else if (response && response->ok()) {
                            std::shared_ptr<const Pixels> decoded =
                                    Pixels::decode(response->body.data(), response->body.size());
                            made = decoded != nullptr ? capeImage(*decoded) : nullptr;
                            state = made != nullptr ? OptiFine::Owned : OptiFine::Failed;
                        }
                        return [key, url, state, made] {
                            Profile& entry = profiles[key];
                            if (entry.optifineUrl != url) {
                                return;
                            }
                            entry.optifine = state;
                            if (made != nullptr) {
                                images["cape:" + url] = Image{true, made};
                            }
                        };
                    },
                    [key, url](const std::string&) -> Continuation {
                        return [key, url] {
                            if (profiles[key].optifineUrl == url) {
                                profiles[key].optifine = OptiFine::Failed;
                            }
                        };
                    });
        }

        std::shared_ptr<const Pixels> image(const std::string& id, const std::string& url,
                                            std::function<std::shared_ptr<const Pixels>(const Pixels&)> make) {
            if (url.empty()) {
                return nullptr;
            }
            Image& entry = images[id];
            if (!entry.requested) {
                entry.requested = true;
                tasks.run(
                        [id, url, make](blb::cancellation_token token) -> Continuation {
                            auto data = blb::net::http_get(url, token);
                            std::shared_ptr<const Pixels> source =
                                    data ? Pixels::decode(data->data(), data->size()) : nullptr;
                            std::shared_ptr<const Pixels> made = source != nullptr ? make(*source) : nullptr;
                            return [id, made] { images[id] = Image{true, made, made == nullptr}; };
                        },
                        [id](const std::string&) -> Continuation {
                            return [id] { images[id].failed = true; };
                        });
            }
            return entry.pixels;
        }

        std::string_view skinModelName(bool slim) {
            return I18n::tr(slim ? I18n::key("accounts.profile.skin_model_slim")
                                 : I18n::key("accounts.profile.skin_model_classic"));
        }
    }

    bool validName(const std::string& name) {
        return blb::auth::valid_player_name(name);
    }

    const Profile& of(const std::string& key) {
        if (profiles.find(key) == profiles.end()) {
            load(key);
        }
        return profiles[key];
    }

    bool sameSkinTexture(const std::string& first, const std::string& second) {
        std::string_view hash = skinTextureId(first);
        return !hash.empty() && blb::iequals(hash, skinTextureId(second));
    }

    std::optional<bool> cachedSkinModel(const std::string& key, const std::string& skinUrl) {
        auto found = profiles.find(key);
        if (found == profiles.end() || !sameSkinTexture(found->second.skinUrl, skinUrl)) {
            return std::nullopt;
        }
        return found->second.slim;
    }

    void reload(const std::string& key) {
        if (profiles[key].working.empty()) {
            // Retry failures on an explicit reload; keep successful and in-flight images.
            std::erase_if(images, [](const auto& item) { return item.second.failed; });
            load(key);
        }
    }

    void uploadSkin(const std::string& key, const std::filesystem::path& file, std::optional<bool> slimOverride) {
        auto data = blb::fs::read_file(file);
        if (!data) {
            Notices::add(Notices::Kind::Failed, I18n::trf("accounts.profile.read_skin_failed", data.err().message),
                         5000);
            return;
        }
        std::shared_ptr<const Pixels> decoded = Pixels::decode(data->data(), data->size());
        if (decoded == nullptr || decoded->width != 64 || (decoded->height != 64 && decoded->height != 32)) {
            Notices::add(Notices::Kind::Failed, std::string(I18n::tr("accounts.profile.invalid_skin_size")), 5000);
            return;
        }
        bool slim = false;
        if (slimOverride.has_value()) {
            slim = *slimOverride;
        } else {
            slim = decoded->height == 64;
            for (int y = 20; y < 32 && slim; y++) {
                for (int x = 54; x < 56 && slim; x++) {
                    slim = at(*decoded, x, y)[3] == 0;
                }
            }
        }
        Change request = skinChange(std::string(
                I18n::tr(slim ? "accounts.profile.skin_updated_slim" : "accounts.profile.skin_updated_classic")));
        setSkinBody(request, *data, slim);
        change(key, std::move(request));
    }

    std::string skinModelAction(const Profile& profile) {
        if (profile.skinUrl.empty()) {
            return std::string(I18n::tr("ui.accounts.profile.upload_skin_first"));
        }
        if (!profile.slim.has_value()) {
            return std::string(I18n::tr("ui.accounts.profile.unknown_skin_model"));
        }
        return I18n::trf("ui.accounts.profile.switch_skin_model", skinModelName(!*profile.slim));
    }

    bool canSwitchSkinModel(const std::string& key) {
        auto found = profiles.find(key);
        if (found == profiles.end()) return false;
        const Profile& profile = found->second;
        const auto* account = Accounts::find(key);
        return account && account->type == blb::auth::account_type::microsoft && !Accounts::expired(key) &&
                !Accounts::busy(key) && profile.status == Status::Ready && profile.working.empty() &&
                !profile.skinUrl.empty() && profile.slim.has_value();
    }

    void switchSkinModel(const std::string& key) {
        if (!canSwitchSkinModel(key)) return;
        const Profile& profile = of(key);
        bool slim = !*profile.slim;
        Change request = skinChange(I18n::trf("accounts.profile.skin_model_switched", skinModelName(slim)));
        request.expectedSlim = slim;
        request.skinUrl = profile.skinUrl;
        change(key, std::move(request));
    }

    void resetSkin(const std::string& key) {
        change(key,
               Change{"skin", "DELETE", "/skins/active", std::string(), std::string(), std::string(), std::string(),
                      std::string(I18n::tr("accounts.profile.skin_reset")), nullptr});
    }

    void setCape(const std::string& key, const std::string& capeId) {
        if (capeId.empty()) {
            change(key,
                   Change{"cape:", "DELETE", "/capes/active", std::string(), std::string(), std::string(),
                          std::string(), std::string(I18n::tr("accounts.profile.cape_hidden")), nullptr});
            return;
        }
        std::string alias;
        for (const Cape& cape : of(key).capes) {
            if (cape.id == capeId) {
                alias = cape.alias;
            }
        }
        json body = {{"capeId", capeId}};
        change(key,
               Change{"cape:" + capeId, "PUT", "/capes/active", body.dump(), "application/json", std::string(),
                      std::string(I18n::tr("accounts.profile.cape_forbidden")),
                      alias.empty() ? std::string(I18n::tr("accounts.profile.cape_updated"))
                                    : I18n::trf("accounts.profile.cape_equipped", alias),
                      nullptr});
    }

    const NameCheck& nameCheck(const std::string& key) {
        auto found = checks.find(key);
        return found != checks.end() ? found->second : noCheck;
    }

    void checkName(const std::string& key, const std::string& name) {
        NameCheck& check = checks[key];
        check.name = name;
        check.error.clear();
        if (!validName(name)) {
            check.state = Check::Invalid;
            return;
        }
        std::optional<Session> found = sessionOf(key);
        if (!found) {
            check.state = Check::Failed;
            check.error = std::string(I18n::tr("accounts.profile.rename_microsoft_only"));
            return;
        }
        check.state = Check::Checking;
        tasks.run(
                [key, name, session = *found](blb::cancellation_token token) mutable -> Continuation {
                    auto response =
                            call(session, "GET", "/name/" + name + "/available", std::string(), std::string(), token);
                    Check state = Check::Failed;
                    std::string error;
                    if (!response) {
                        error = Accounts::describe(response.err());
                    } else if (!response->ok()) {
                        error = problemOf(*response, std::string(I18n::tr("accounts.profile.invalid_username")),
                                          std::string());
                    } else {
                        json doc = json::parse(response->body, nullptr, false);
                        std::string status = doc.is_object() ? blb::json_text(doc, "status") : std::string();
                        state = status == "AVAILABLE"     ? Check::Available
                                : status == "DUPLICATE"   ? Check::Taken
                                : status == "NOT_ALLOWED" ? Check::Invalid
                                                          : Check::Failed;
                        if (state == Check::Failed) {
                            error = std::string(I18n::tr("accounts.profile.name_check_failed"));
                        }
                    }
                    return [key, name, session, state, error] {
                        settle(key, session, nullptr);
                        NameCheck& check = checks[key];
                        if (check.name != name) {
                            return;
                        }
                        check.state = state;
                        check.error = error;
                    };
                },
                [key, name](const std::string& error) -> Continuation {
                    return [key, name, error] {
                        NameCheck& check = checks[key];
                        if (check.name == name) {
                            check.state = Check::Failed;
                            check.error = error;
                        }
                    };
                });
    }

    void forgetName(const std::string& key) {
        checks.erase(key);
    }

    void rename(const std::string& key, const std::string& name) {
        if (!validName(name)) {
            return;
        }
        change(key,
               Change{"name", "PUT", "/name/" + name, std::string(), std::string(),
                      std::string(I18n::tr("accounts.profile.invalid_username")),
                      std::string(I18n::tr("accounts.profile.rename_cooldown")),
                      I18n::trf("accounts.profile.renamed", name), [key](Profile& profile) {
                          profile.renameAllowed = false;
                          profile.renameAfter = dayAfter(today(), RENAME_DAYS);
                          checks.erase(key);
                          lookOptiFine(key, profile.name);
                      }});
    }

    void checkOptiFine(const std::string& key) {
        const Profile& profile = of(key);
        if (profile.status == Status::Ready && !profile.name.empty()) {
            lookOptiFine(key, profile.name);
        }
    }

    void manageOptiFine(const std::string& key) {
        Profile& entry = profiles[key];
        std::optional<Session> found = sessionOf(key);
        if (!entry.working.empty() || !found) {
            return;
        }
        entry.working = "optifine";
        std::string notice = Notices::live(Notices::Kind::Info, std::string(I18n::tr("accounts.profile.optifine_verifying")));
        tasks.run(
                [key, notice, session = *found](blb::cancellation_token token) mutable -> Continuation {
                    std::string serverId = blb::random_bytes_hex(16);
                    std::string problem;
                    if (!session.renewed && session.account.needs_refresh()) {
                        if (std::optional<blb::error> failed = renew(session, token)) {
                            problem = Accounts::describe(*failed);
                        }
                    }
                    for (int attempt = 0; attempt < 2 && problem.empty(); attempt++) {
                        json body = {{"accessToken", session.account.access_token},
                                     {"selectedProfile", session.account.uuid},
                                     {"serverId", serverId}};
                        blb::net::http_request request;
                        request.method = "POST";
                        request.url = JOIN;
                        request.body = body.dump();
                        request.headers.push_back({"Content-Type", "application/json"});
                        request.timeout = std::chrono::milliseconds(15000);
                        auto response = blb::net::http_send(request, token);
                        if (!response) {
                            problem = Accounts::describe(response.err());
                        } else if (response->ok()) {
                            break;
                        } else if ((response->status == 401 || response->status == 403) && !session.renewed) {
                            if (std::optional<blb::error> failed = renew(session, token)) {
                                problem = Accounts::describe(*failed);
                            }
                        } else {
                            if (response->status == 401 || response->status == 403) {
                                session.expired = true;
                            }
                            problem = I18n::trf("accounts.profile.optifine_mojang_rejected", response->status);
                        }
                    }
                    std::string url = std::string(OPTIFINE_EDITOR) + "?u=" + session.account.uuid +
                            "&n=" + session.account.name + "&s=" + serverId;
                    return [key, notice, session, problem, url] {
                        profiles[key].working.clear();
                        settle(key, session, nullptr);
                        if (!problem.empty()) {
                            Notices::finish(notice, Notices::Kind::Failed,
                                            I18n::trf("accounts.profile.optifine_open_failed", problem), 5000);
                        } else if (!Platform::openUrl(url)) {
                            Notices::finish(notice, Notices::Kind::Failed,
                                            std::string(I18n::tr("common.open_browser_failed")), 4000);
                        } else {
                            Notices::finish(notice, Notices::Kind::Done,
                                            std::string(I18n::tr("accounts.profile.optifine_opened")), 3000);
                        }
                    };
                },
                [key, notice](const std::string& error) -> Continuation {
                    return [key, notice, error] {
                        profiles[key].working.clear();
                        Notices::finish(notice, Notices::Kind::Failed,
                                        I18n::trf("accounts.profile.optifine_open_failed", error), 5000);
                    };
                });
    }

    std::shared_ptr<const Pixels> capeFront(const std::string& url) {
        return image("cape:" + url, url, capeImage);
    }

    std::shared_ptr<const Pixels> capeFront(const Pixels& source) {
        return capeImage(source);
    }

    bool capeFrontFailed(const std::string& url) {
        auto found = images.find("cape:" + url);
        return found != images.end() && found->second.failed;
    }

    void poll() {
        tasks.poll();
    }

    void shutdown() {
        tasks.stop();
    }
}
