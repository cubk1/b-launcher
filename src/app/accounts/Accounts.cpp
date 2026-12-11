#include "app/accounts/Accounts.h"
#include "app/accounts/Avatars.h"
#include "app/system/Customization.h"
#include "app/accounts/LittleSkin.h"
#include "app/accounts/Looks.h"
#include "app/system/AsyncTasks.h"
#include "app/system/Config.h"
#include "app/system/Platform.h"
#include "app/system/Redirect.h"
#include "app/system/Notices.h"

#include <core/auth/offline.hpp>
#include <core/base/cancellation.hpp>
#include <core/base/fs.hpp>
#include <core/base/hash.hpp>
#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>
#include <core/network/http_client.hpp>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincrypt.h>
#endif

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <map>
#include <optional>
#include <set>

namespace Accounts {

    using MicrosoftClients::App;

    namespace {
        using Continuation = AsyncTasks::Continuation;

        constexpr std::chrono::minutes LOGIN_TIMEOUT{10};

        AsyncTasks tasks;

        std::vector<blb::auth::account> accounts;
        std::string currentKey;
        std::map<std::string, std::string> legacyKeys;
        std::set<std::string> busyKeys;
        std::set<std::string> expiredKeys;

        std::atomic<int> loginState{(int) Login::Idle};
        std::shared_ptr<blb::cancellation_source> loginCancel;

        ServerLogin serverState = ServerLogin::Idle;
        int serverRun = 0;
        std::shared_ptr<blb::cancellation_source> serverCancel;
        blb::auth::account pendingBase;
        std::optional<LittleSkin::Grant> pendingGrant;
        std::vector<blb::auth::yggdrasil_profile> profiles;

        std::vector<Found> foundList;
        bool scanStarted = false;
        bool scanRunning = false;

        struct Face {
            std::shared_ptr<const Pixels> pixels;
            bool requested = false;
        };
        std::map<std::string, Face> faces;

        const char* const STORE_VALUE = "Accounts";
        const char* const CREDENTIALS_VALUE = "Credentials";
        nlohmann::json credentials;
        bool credentialsLoaded = false;

        // Completions look up the current list, which a rescan may have replaced.
        void markImport(const std::string& token, Found::State state) {
            for (Found& found : foundList) {
                if (found.source.refreshToken == token) {
                    found.state = state;
                }
            }
        }

        void notify(const std::string& text, bool error) {
            Notices::add(error ? Notices::Kind::Failed : Notices::Kind::Done, text, error ? 5000 : 2500);
        }

        std::optional<std::string> protect(const std::string& plain, bool encrypt) {
#if defined(_WIN32)
            DATA_BLOB input = {(DWORD) plain.size(), (BYTE*) plain.data()};
            DATA_BLOB output = {};
            BOOL done = encrypt ? CryptProtectData(&input, L"b-launcher accounts", nullptr, nullptr, nullptr,
                                                   CRYPTPROTECT_UI_FORBIDDEN, &output)
                                : CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr,
                                                     CRYPTPROTECT_UI_FORBIDDEN, &output);
            if (!done) {
                return std::nullopt;
            }
            std::string out((const char*) output.pbData, output.cbData);
            LocalFree(output.pbData);
            return out;
#else
            (void) encrypt;
            return plain;
#endif
        }

        void load() {
            std::optional<std::string> sealed = Platform::loadValue(STORE_VALUE);
            if (!sealed) {
                return;
            }
            std::optional<std::string> plain = protect(*sealed, false);
            if (!plain) {
                Notices::add(Notices::Kind::Failed, std::string(I18n::tr("accounts.storage.read_failed")), 5000);
                return;
            }
            auto parsed = blb::auth::parse_accounts(*plain);
            if (parsed) {
                accounts = std::move(*parsed);
            } else {
                Notices::add(Notices::Kind::Failed, std::string(I18n::tr("accounts.storage.invalid_data")), 5000);
            }
        }

        void save() {
            std::optional<std::string> sealed = protect(blb::auth::serialize_accounts(accounts), true);
            if (!sealed) {
                notify(std::string(I18n::tr("accounts.storage.save_failed")), true);
                return;
            }
            if (!Platform::storeValue(STORE_VALUE, *sealed, false)) {
                notify(std::string(I18n::tr("accounts.storage.save_failed")), true);
            }
        }

        std::string credentialKey(blb::auth::account_type type, const std::string& server) {
            std::string address(blb::trim(server));
            while (!address.empty() && address.back() == '/') {
                address.pop_back();
            }
            return std::string(blb::auth::account_type_name(type)) + ":" + blb::to_lower(address);
        }

        nlohmann::json& storedCredentials() {
            if (credentialsLoaded) {
                return credentials;
            }
            credentialsLoaded = true;
            credentials = nlohmann::json::object();
            if (std::optional<std::string> sealed = Platform::loadValue(CREDENTIALS_VALUE)) {
                if (std::optional<std::string> plain = protect(*sealed, false)) {
                    nlohmann::json doc = nlohmann::json::parse(*plain, nullptr, false);
                    if (doc.is_object()) {
                        credentials = std::move(doc);
                    }
                }
            }
            return credentials;
        }

        void saveCredentials() {
            if (std::optional<std::string> sealed = protect(storedCredentials().dump(), true)) {
                (void) Platform::storeValue(CREDENTIALS_VALUE, *sealed, false);
            }
        }

        void saveCurrent() {
            Config::data()["account"] = currentKey;
            Config::save();
        }

        void put(const blb::auth::account& account, bool makeCurrent) {
            std::string key = keyOf(account);
            auto existing = std::find_if(accounts.begin(), accounts.end(),
                                         [&](const blb::auth::account& a) { return keyOf(a) == key; });
            if (existing != accounts.end()) {
                *existing = account;
            } else {
                accounts.push_back(account);
            }
            expiredKeys.erase(key);
            save();
            if (makeCurrent) {
                select(key);
            }
        }

        Continuation loginFailed(const blb::error& error) {
            return [error] {
                loginState = (int) Login::Idle;
                if (error.code != blb::errc::cancelled) {
                    notify(I18n::trf("accounts.login.failed", describe(error)), true);
                }
            };
        }

        blb::cancellation_token beginServerRun() {
            if (serverCancel) {
                serverCancel->cancel();
            }
            serverRun++;
            serverState = ServerLogin::Working;
            serverCancel = std::make_shared<blb::cancellation_source>();
            return serverCancel->token();
        }

        Continuation serverFailed(int run, const blb::error& error) {
            return [run, error] {
                if (run != serverRun || serverState != ServerLogin::Working) {
                    return;
                }
                serverState = profiles.empty() ? ServerLogin::Idle : ServerLogin::Choosing;
                if (error.code != blb::errc::cancelled) {
                    notify(I18n::trf("accounts.login.failed", describe(error)), true);
                }
            };
        }

        Continuation serverSucceeded(int run, const blb::auth::account& account) {
            return [run, account] {
                if (run != serverRun || serverState != ServerLogin::Working) {
                    return;
                }
                serverState = ServerLogin::Done;
                profiles.clear();
                pendingBase = blb::auth::account();
                pendingGrant.reset();
                put(account, true);
                notify(I18n::trf("accounts.login.signed_in", account.name), false);
            };
        }

        Continuation serverAdded(int run, const std::vector<blb::auth::account>& made,
                                 const std::optional<blb::error>& failure) {
            return [run, made, failure] {
                if (run != serverRun || serverState != ServerLogin::Working) {
                    return;
                }
                serverState = ServerLogin::Done;
                profiles.clear();
                pendingBase = blb::auth::account();
                pendingGrant.reset();
                for (size_t i = 0; i < made.size(); i++) {
                    put(made[i], i == 0);
                }
                if (failure && failure->code != blb::errc::cancelled) {
                    notify(I18n::trf("accounts.login.partial_added", made.size(), describe(*failure)), true);
                } else if (made.size() == 1) {
                    notify(I18n::trf("accounts.login.signed_in", made.front().name), false);
                } else {
                    notify(I18n::trf("accounts.login.added_count", made.size()), false);
                }
            };
        }

        void fetchFace(const std::string& url) {
            tasks.run(
                    [url](blb::cancellation_token token) -> Continuation {
                        std::shared_ptr<const Pixels> skin = Avatars::loadSkinImage(url, token);
                        std::shared_ptr<const Pixels> face = skin != nullptr ? Avatars::extractFace(*skin) : nullptr;
                        if (face == nullptr) {
                            return nullptr;
                        }
                        return [url, face] { faces[url].pixels = face; };
                    },
                    nullptr);
        }
    }

    void init() {
        load();
        nlohmann::json& doc = Config::data();
        legacyKeys.clear();
        auto aliases = doc.find("accountKeyAliases");
        if (aliases != doc.end() && aliases->is_object()) {
            for (const auto& [oldKey, newKey] : aliases->items()) {
                if (newKey.is_string()) legacyKeys[oldKey] = newKey.get<std::string>();
            }
        } else {
            // Bind old instance references to the account that existed before
            // server-scoped keys, not to a later login with the same UUID.
            for (const auto& account : accounts) {
                if (blb::auth::is_yggdrasil(account.type)) {
                    std::string old = std::string(blb::auth::account_type_name(account.type)) + ":" + account.uuid;
                    legacyKeys.emplace(old, keyOf(account));
                }
            }
            doc["accountKeyAliases"] = legacyKeys;
            Config::save();
        }
        auto saved = doc.find("account");
        currentKey = saved != doc.end() && saved->is_string() ? saved->get<std::string>() : std::string();
        if (auto migrated = legacyKeys.find(currentKey); migrated != legacyKeys.end()) {
            currentKey = migrated->second;
            saveCurrent();
        }
    }

    void poll() {
        tasks.poll();
    }

    void shutdown() {
        tasks.cancel();
        if (loginCancel) {
            loginCancel->cancel();
        }
        if (serverCancel) {
            serverCancel->cancel();
        }
        tasks.stop();
    }

    std::string keyOf(const blb::auth::account& account) {
        std::string key = std::string(blb::auth::account_type_name(account.type)) + ":" + account.uuid;
        if (!blb::auth::is_yggdrasil(account.type)) return key;
        std::string server(blb::trim(account.server));
        while (!server.empty() && server.back() == '/') server.pop_back();
        if (account.type == blb::auth::account_type::nide8) {
            server = blb::to_lower(server);
        } else {
            if (server.find("://") == std::string::npos) server = "https://" + server;
            auto path = server.find('/', server.find("://") + 3);
            // URI schemes and hosts are case-insensitive; API paths are not.
            server = blb::to_lower(server.substr(0, path)) +
                    (path == std::string::npos ? std::string() : server.substr(path));
        }
        return key + ":" + blb::to_hex(blb::sha1::digest(server));
    }

    const std::vector<blb::auth::account>& list() {
        return accounts;
    }

    const blb::auth::account* find(const std::string& key) {
        auto alias = legacyKeys.find(key);
        const std::string& wanted = alias == legacyKeys.end() ? key : alias->second;
        for (const blb::auth::account& account : accounts) {
            if (keyOf(account) == wanted) {
                return &account;
            }
        }
        return nullptr;
    }

    const blb::auth::account* current() {
        if (const blb::auth::account* chosen = find(currentKey)) {
            return chosen;
        }
        return accounts.empty() ? nullptr : &accounts.front();
    }

    void select(const std::string& key) {
        const auto* account = find(key);
        if (account == nullptr || keyOf(*account) == currentKey) {
            return;
        }
        currentKey = keyOf(*account);
        saveCurrent();
    }

    void remove(const std::string& key) {
        auto at = std::find_if(accounts.begin(), accounts.end(),
                               [&](const blb::auth::account& a) { return keyOf(a) == key; });
        if (at == accounts.end()) {
            return;
        }
        bool wasCurrent = current() == &*at;
        size_t index = (size_t) (at - accounts.begin());
        accounts.erase(at);
        expiredKeys.erase(key);
        save();
        Looks::forget(key);
        if (wasCurrent) {
            currentKey = accounts.empty() ? std::string() : keyOf(accounts[std::min(index, accounts.size() - 1)]);
            saveCurrent();
        }
    }

    bool canAddOffline() {
        if (!Customization::loginAllowed("offline", "")) {
            return false;
        }
        bool offlineOnly = !Customization::logins().empty() && !Customization::loginAllowed("microsoft", "");
        if (offlineOnly) {
            return true;
        }
        return std::any_of(accounts.begin(), accounts.end(), [](const blb::auth::account& a) {
            return a.type != blb::auth::account_type::offline;
        });
    }

    std::string addOffline(const std::string& typed) {
        std::string name(blb::trim(typed));
        if (!canAddOffline()) {
            return std::string(I18n::tr(Customization::loginAllowed("offline", "")
                                                ? "accounts.offline.require_microsoft"
                                                : "accounts.offline.disabled"));
        }
        if (name.empty()) {
            return std::string(I18n::tr("accounts.offline.enter_name"));
        }
        if (!blb::auth::valid_player_name(name)) {
            return std::string(I18n::tr("accounts.offline.invalid_name"));
        }
        auto account = blb::auth::offline_account(name);
        if (!account) {
            return account.err().message;
        }
        put(*account, true);
        return {};
    }

    Login login() {
        return (Login) loginState.load();
    }

    void startLogin() {
        if (login() != Login::Idle) {
            return;
        }
        auto redirect = std::make_shared<Redirect>();
        auto opened = redirect->open(MicrosoftClients::REDIRECT_PORT);
        if (!opened) {
            notify(I18n::trf("accounts.login.start_failed", opened.err().message), true);
            return;
        }
        blb::auth::microsoft_client client = MicrosoftClients::client(App::Launcher);
        std::string state = blb::random_bytes_hex(16);
        blb::auth::microsoft_authenticator authenticator(client);
        if (!Platform::openUrl(
                    authenticator.authorization_url(MicrosoftClients::REDIRECT_URI, state, blb::auth::pkce_pair{}))) {
            notify(std::string(I18n::tr("accounts.open_browser_failed")), true);
            return;
        }
        loginState = (int) Login::Browser;
        loginCancel = std::make_shared<blb::cancellation_source>();
        blb::cancellation_token token = loginCancel->token();
        tasks.run(
                [redirect, client, state, token](blb::cancellation_token) -> Continuation {
                    auto query = redirect->wait(MicrosoftClients::REDIRECT_PATH, token, LOGIN_TIMEOUT,
                                                [state](const Redirect::Query& query) {
                                                    auto found = query.find("state");
                                                    return found != query.end() && found->second == state;
                                                });
                    redirect->close();
                    if (!query) {
                        return loginFailed(query.err());
                    }
                    auto value = [&](const char* name) {
                        auto found = query->find(name);
                        return found != query->end() ? found->second : std::string();
                    };
                    if (!value("error").empty()) {
                        std::string detail = value("error_description");
                        return loginFailed(blb::make_error(value("error") == "access_denied" ? blb::errc::auth_declined
                                                                                             : blb::errc::auth,
                                                           detail.empty() ? value("error") : detail));
                    }
                    if (value("state") != state || value("code").empty()) {
                        return loginFailed(
                                blb::make_error(blb::errc::auth, std::string(I18n::tr("accounts.login.invalid_callback"))));
                    }
                    loginState = (int) Login::SigningIn;
                    blb::auth::microsoft_authenticator authenticator(client);
                    auto tokens = authenticator.exchange_code(value("code"), MicrosoftClients::REDIRECT_URI,
                                                              blb::auth::pkce_pair{}, token);
                    if (!tokens) {
                        return loginFailed(tokens.err());
                    }
                    auto account = authenticator.login(*tokens, token);
                    if (!account) {
                        return loginFailed(account.err());
                    }
                    blb::auth::account signedIn = *account;
                    return [signedIn, token] {
                        loginState = (int) Login::Idle;
                        if (token.is_cancelled()) {
                            return;
                        }
                        put(signedIn, true);
                        notify(I18n::trf("accounts.login.signed_in", signedIn.name), false);
                    };
                },
                [](const std::string& message) -> Continuation {
                    return loginFailed(blb::make_error(blb::errc::auth, message));
                });
    }

    void cancelLogin() {
        if (loginCancel) {
            loginCancel->cancel();
        }
    }

    ServerLogin serverLogin() {
        return serverState;
    }

    std::string serverLoginProblem(blb::auth::account_type type, const std::string& server,
                                   const std::string& username, const std::string& password) {
        bool nide8 = type == blb::auth::account_type::nide8;
        if (server.empty()) {
            return std::string(I18n::tr(nide8 ? "accounts.server.enter_nide8_id" : "accounts.server.enter_url"));
        }
        if (nide8 && !blb::auth::valid_nide8_id(server)) {
            return std::string(I18n::tr("accounts.server.invalid_nide8_id"));
        }
        if (username.empty()) {
            return std::string(I18n::tr("accounts.server.enter_username"));
        }
        return password.empty() ? std::string(I18n::tr("accounts.server.enter_password")) : std::string();
    }

    std::string registrationUrl(blb::auth::account_type type, const std::string& server) {
        if (type == blb::auth::account_type::nide8) {
            return blb::auth::valid_nide8_id(server) ? blb::auth::nide8_register_url(server) : std::string();
        }
        return blb::auth::same_yggdrasil_server(server, blb::auth::littleskin_api)
                ? std::string("https://littleskin.cn/auth/register") : std::string();
    }

    void startServerLogin(blb::auth::account_type type, const std::string& server, const std::string& username,
                          const std::string& password) {
        profiles.clear();
        pendingBase = blb::auth::account();
        pendingGrant.reset();
        blb::cancellation_token token = beginServerRun();
        int current = serverRun;
        tasks.run(
                [type, server, username, password, token, current](blb::cancellation_token) -> Continuation {
                    auto session = blb::auth::yggdrasil_login(type, server, username, password, token);
                    if (!session) {
                        return serverFailed(current, session.err());
                    }
                    if (session->ready()) {
                        return serverSucceeded(current, session->base);
                    }
                    blb::auth::yggdrasil_session waiting = *session;
                    return [current, waiting] {
                        if (current != serverRun || serverState != ServerLogin::Working) {
                            return;
                        }
                        pendingBase = waiting.base;
                        profiles = waiting.profiles;
                        serverState = ServerLogin::Choosing;
                    };
                },
                [current](const std::string& message) -> Continuation {
                    return serverFailed(current, blb::make_error(blb::errc::auth, message));
                });
    }

    void startBrowserLogin() {
        if (login() != Login::Idle) {
            notify(std::string(I18n::tr("accounts.login.microsoft_in_progress")), true);
            return;
        }
        std::string problem;
        std::shared_ptr<LittleSkin::Consent> consent = LittleSkin::askConsent(problem);
        if (consent == nullptr) {
            notify(problem, true);
            return;
        }
        profiles.clear();
        pendingBase = blb::auth::account();
        pendingGrant.reset();
        blb::cancellation_token token = beginServerRun();
        int current = serverRun;
        tasks.run(
                [consent, token, current](blb::cancellation_token) -> Continuation {
                    std::string problem;
                    std::optional<LittleSkin::Grant> grant = LittleSkin::awaitConsent(consent, token, problem);
                    if (!grant) {
                        return serverFailed(
                                current,
                                blb::make_error(problem.empty() ? blb::errc::cancelled : blb::errc::auth, problem));
                    }
                    auto resolved = blb::auth::resolve_yggdrasil(blb::auth::littleskin_api, token);
                    if (!resolved) {
                        return serverFailed(current, resolved.err());
                    }
                    blb::auth::account base;
                    base.type = blb::auth::account_type::yggdrasil;
                    base.server = resolved->api;
                    base.server_name = resolved->name;
                    auto found = blb::auth::yggdrasil_oauth_profiles(base, grant->access, token);
                    if (!found) {
                        return serverFailed(current, found.err());
                    }
                    if (found->empty()) {
                        return serverFailed(
                                current, blb::make_error(blb::errc::auth,
                                                         std::string(I18n::tr("accounts.server.no_profiles"))));
                    }
                    LittleSkin::Grant kept = *grant;
                    if (found->size() == 1) {
                        auto made = blb::auth::yggdrasil_oauth_select(base, kept.access, found->front(), token);
                        if (!made) {
                            return serverFailed(current, made.err());
                        }
                        blb::auth::account account = *made;
                        return [current, account, kept] {
                            if (current != serverRun || serverState != ServerLogin::Working) {
                                return;
                            }
                            LittleSkin::adopt(keyOf(account), kept);
                            serverSucceeded(current, account)();
                        };
                    }
                    std::vector<blb::auth::yggdrasil_profile> list = *found;
                    return [current, base, list, kept] {
                        if (current != serverRun || serverState != ServerLogin::Working) {
                            return;
                        }
                        pendingBase = base;
                        pendingGrant = kept;
                        profiles = list;
                        serverState = ServerLogin::Choosing;
                    };
                },
                [current](const std::string& message) -> Continuation {
                    return serverFailed(current, blb::make_error(blb::errc::auth, message));
                });
    }

    const std::vector<blb::auth::yggdrasil_profile>& serverProfiles() {
        return profiles;
    }

    blb::auth::account serverCandidate(size_t index) {
        blb::auth::account candidate;
        candidate.type = pendingBase.type;
        candidate.server = pendingBase.server;
        candidate.server_name = pendingBase.server_name;
        if (index < profiles.size()) {
            candidate.uuid = profiles[index].id;
            candidate.name = profiles[index].name;
        }
        return candidate;
    }

    void chooseProfile(size_t index) {
        if (serverState != ServerLogin::Choosing || index >= profiles.size()) {
            return;
        }
        blb::auth::account base = pendingBase;
        blb::auth::yggdrasil_profile profile = profiles[index];
        blb::cancellation_token token = beginServerRun();
        int current = serverRun;
        tasks.run(
                [base, profile, token, current](blb::cancellation_token) -> Continuation {
                    auto chosen = blb::auth::yggdrasil_select(base, profile, token);
                    if (!chosen) {
                        return serverFailed(current, chosen.err());
                    }
                    return serverSucceeded(current, *chosen);
                },
                [current](const std::string& message) -> Continuation {
                    return serverFailed(current, blb::make_error(blb::errc::auth, message));
                });
    }

    void chooseProfiles(const std::vector<size_t>& indices, const std::string& username, const std::string& password) {
        if (serverState != ServerLogin::Choosing) {
            return;
        }
        std::vector<blb::auth::yggdrasil_profile> picked;
        for (size_t index : indices) {
            if (index < profiles.size()) {
                picked.push_back(profiles[index]);
            }
        }
        if (picked.empty()) {
            return;
        }
        blb::auth::account base = pendingBase;
        blb::cancellation_token token = beginServerRun();
        int current = serverRun;
        if (pendingGrant) {
            LittleSkin::Grant grant = *pendingGrant;
            tasks.run(
                    [base, picked, grant, token, current](blb::cancellation_token) -> Continuation {
                        std::vector<blb::auth::account> made;
                        std::optional<blb::error> failure;
                        for (const blb::auth::yggdrasil_profile& profile : picked) {
                            auto chosen = blb::auth::yggdrasil_oauth_select(base, grant.access, profile, token);
                            if (!chosen) {
                                failure = chosen.err();
                                break;
                            }
                            made.push_back(*chosen);
                        }
                        if (made.empty()) {
                            return serverFailed(
                                    current,
                                    failure ? *failure
                                            : blb::make_error(
                                                      blb::errc::auth,
                                                      std::string(I18n::tr("accounts.server.select_profile_failed"))));
                        }
                        Continuation added = serverAdded(current, made, failure);
                        return [current, made, grant, added] {
                            if (current == serverRun && serverState == ServerLogin::Working) {
                                for (const blb::auth::account& account : made) {
                                    LittleSkin::adopt(keyOf(account), grant);
                                }
                            }
                            added();
                        };
                    },
                    [current](const std::string& message) -> Continuation {
                        return serverFailed(current, blb::make_error(blb::errc::auth, message));
                    });
            return;
        }
        tasks.run(
                [base, picked, username, password, token, current](blb::cancellation_token) -> Continuation {
                    std::vector<blb::auth::account> made;
                    std::optional<blb::error> failure;
                    for (size_t i = 0; i < picked.size(); i++) {
                        blb::auth::account from = base;
                        if (i > 0) {
                            auto session =
                                    blb::auth::yggdrasil_login(base.type, base.server, username, password, token);
                            if (!session) {
                                failure = session.err();
                                break;
                            }
                            if (session->ready() && session->base.uuid == picked[i].id) {
                                made.push_back(session->base);
                                continue;
                            }
                            from = session->base;
                        }
                        auto chosen = blb::auth::yggdrasil_select(from, picked[i], token);
                        if (!chosen) {
                            failure = chosen.err();
                            break;
                        }
                        made.push_back(*chosen);
                    }
                    if (made.empty()) {
                        return serverFailed(
                                current,
                                failure ? *failure
                                        : blb::make_error(
                                                  blb::errc::auth,
                                                  std::string(I18n::tr("accounts.server.select_profile_failed"))));
                    }
                    return serverAdded(current, made, failure);
                },
                [current](const std::string& message) -> Continuation {
                    return serverFailed(current, blb::make_error(blb::errc::auth, message));
                });
    }

    void cancelServerLogin() {
        if (serverCancel) {
            serverCancel->cancel();
        }
        serverRun++;
        serverState = ServerLogin::Idle;
        profiles.clear();
        pendingBase = blb::auth::account();
        pendingGrant.reset();
    }

    void finishServerLogin() {
        if (serverState == ServerLogin::Done) {
            serverState = ServerLogin::Idle;
        }
    }

    std::optional<Credential> rememberedLogin(blb::auth::account_type type, const std::string& server) {
        const nlohmann::json& all = storedCredentials();
        auto found = all.find(credentialKey(type, server));
        if (found == all.end() || !found->is_object()) {
            return std::nullopt;
        }
        Credential saved{found->value("username", std::string()), found->value("password", std::string())};
        if (saved.username.empty()) {
            return std::nullopt;
        }
        return saved;
    }

    std::optional<std::string> loadSealed(const std::string& name) {
        std::optional<std::string> sealed = Platform::loadValue(name);
        return sealed ? protect(*sealed, false) : std::nullopt;
    }

    bool storeSealed(const std::string& name, const std::string& data) {
        std::optional<std::string> sealed = protect(data, true);
        return sealed && Platform::storeValue(name, *sealed, false);
    }

    std::string updateOffline(const std::string& key, const std::string& name, const std::string& uuid,
                              std::string& updatedKey) {
        updatedKey = key;
        const blb::auth::account* existing = find(key);
        if (existing == nullptr || existing->type != blb::auth::account_type::offline) {
            return std::string(I18n::tr("accounts.offline.not_found"));
        }
        std::string trimmed(blb::trim(name));
        if (!blb::auth::valid_player_name(trimmed)) {
            return std::string(I18n::tr("accounts.offline.invalid_name_edit"));
        }
        std::string id = blb::auth::strip_uuid(blb::trim(uuid));
        auto made = blb::auth::offline_account(trimmed, id.empty() ? std::nullopt : std::optional<std::string>(id));
        if (!made) {
            return std::string(I18n::tr("accounts.offline.invalid_uuid"));
        }
        made->access_token = existing->access_token;
        std::string oldKey = keyOf(*existing);
        std::string newKey = keyOf(*made);
        if (newKey != oldKey && find(newKey) != nullptr) {
            return std::string(I18n::tr("accounts.offline.duplicate_uuid"));
        }
        bool wasCurrent = current() == existing;
        auto at = std::find_if(accounts.begin(), accounts.end(),
                               [&](const blb::auth::account& a) { return keyOf(a) == oldKey; });
        *at = *made;
        save();
        updatedKey = newKey;
        if (newKey == oldKey) {
            return std::string();
        }
        for (auto& [from, to] : legacyKeys) {
            if (to == oldKey) {
                to = newKey;
            }
        }
        legacyKeys[oldKey] = newKey;
        Config::data()["accountKeyAliases"] = legacyKeys;
        Config::save();
        expiredKeys.erase(oldKey);
        Looks::move(oldKey, newKey);
        if (wasCurrent) {
            currentKey = newKey;
            saveCurrent();
        }
        return std::string();
    }

    void rememberLogin(blb::auth::account_type type, const std::string& server, const std::string& username,
                       const std::string& password) {
        if (username.empty() || password.empty()) {
            return;
        }
        storedCredentials()[credentialKey(type, server)] = {{"username", username}, {"password", password}};
        saveCredentials();
    }

    void forgetLogin(blb::auth::account_type type, const std::string& server) {
        if (storedCredentials().erase(credentialKey(type, server)) != 0) {
            saveCredentials();
        }
    }

    std::string kindOf(const blb::auth::account& account) {
        switch (account.type) {
            case blb::auth::account_type::microsoft: return std::string(I18n::tr("accounts.kind.microsoft"));
            case blb::auth::account_type::yggdrasil:
                return account.server_name.empty() ? std::string(I18n::tr("accounts.kind.third_party"))
                                                   : account.server_name;
            case blb::auth::account_type::nide8: return std::string(I18n::tr("accounts.kind.nide8"));
            default: return std::string(I18n::tr("accounts.kind.offline"));
        }
    }

    const blb::auth::account* pick(const std::string& login, const std::string& server) {
        const blb::auth::account* chosen = current();
        if (chosen == nullptr || matches(*chosen, login, server)) {
            return chosen;
        }
        for (const blb::auth::account& account : accounts) {
            if (matches(account, login, server)) {
                return &account;
            }
        }
        return nullptr;
    }

    const blb::auth::account* pick(const std::string& login, const std::string& server, const std::string& preferred) {
        const blb::auth::account* wanted = preferred.empty() ? nullptr : find(preferred);
        if (wanted != nullptr && matches(*wanted, login, server)) {
            return wanted;
        }
        return pick(login, server);
    }

    bool matches(const blb::auth::account& account, const std::string& login, const std::string& server) {
        std::string wanted(blb::trim(server));
        if (login == "microsoft") {
            return account.type == blb::auth::account_type::microsoft;
        }
        if (login == "offline") {
            return account.type == blb::auth::account_type::offline;
        }
        if (login == "yggdrasil") {
            return account.type == blb::auth::account_type::yggdrasil &&
                    (wanted.empty() || blb::auth::same_yggdrasil_server(account.server, wanted));
        }
        if (login == "nide8") {
            return account.type == blb::auth::account_type::nide8 &&
                    (wanted.empty() || blb::iequals(account.server, wanted));
        }
        return true;
    }

    std::string requirement(const std::string& login, const std::string& server) {
        std::string wanted(blb::trim(server));
        if (login == "microsoft") {
            return std::string(I18n::tr("accounts.requirement.microsoft"));
        }
        if (login == "offline") {
            return std::string(I18n::tr("accounts.requirement.offline"));
        }
        if (login == "yggdrasil") {
            return wanted.empty() ? std::string(I18n::tr("accounts.requirement.yggdrasil"))
                                  : I18n::trf("accounts.requirement.yggdrasil_server", wanted);
        }
        if (login == "nide8") {
            return std::string(I18n::tr("accounts.requirement.nide8"));
        }
        return std::string(I18n::tr("accounts.requirement.any"));
    }

    void refresh(const std::string& key) {
        const blb::auth::account* account = find(key);
        if (account == nullptr || busy(key)) {
            return;
        }
        bool yggdrasil = blb::auth::is_yggdrasil(account->type);
        if (!yggdrasil && account->type != blb::auth::account_type::microsoft) {
            return;
        }
        busyKeys.insert(key);
        blb::auth::account saved = *account;
        blb::auth::microsoft_client client = MicrosoftClients::client(MicrosoftClients::of(saved.client_id));
        tasks.run(
                [key, saved, client, yggdrasil](blb::cancellation_token token) -> Continuation {
                    blb::auth::microsoft_authenticator authenticator(client);
                    auto result = yggdrasil ? blb::auth::yggdrasil_refresh(saved, token)
                                            : authenticator.refresh(saved, token);
                    if (!result) {
                        blb::error error = result.err();
                        return [key, error] {
                            busyKeys.erase(key);
                            if (error.code == blb::errc::cancelled) {
                                return;
                            }
                            if (error.code == blb::errc::auth_expired) {
                                expiredKeys.insert(key);
                            }
                            notify(I18n::trf("accounts.refresh.failed", describe(error)), true);
                        };
                    }
                    blb::auth::account fresh = *result;
                    return [key, fresh] {
                        busyKeys.erase(key);
                        if (find(key) != nullptr) {
                            put(fresh, false);
                            notify(I18n::trf("accounts.refresh.done", fresh.name), false);
                        }
                    };
                },
                [key](const std::string& message) -> Continuation {
                    return [key, message] {
                        busyKeys.erase(key);
                        notify(I18n::trf("accounts.refresh.failed", message), true);
                    };
                });
    }

    bool busy(const std::string& key) {
        return busyKeys.count(key) != 0;
    }

    bool expired(const std::string& key) {
        return expiredKeys.count(key) != 0;
    }

    const std::vector<Found>& found() {
        if (!scanStarted) {
            rescan();
        }
        return foundList;
    }

    bool scanning() {
        return scanRunning;
    }

    void rescan() {
        if (scanRunning) {
            return;
        }
        scanStarted = true;
        scanRunning = true;
        tasks.run(
                [](blb::cancellation_token) -> Continuation {
                    std::vector<Migrators::Found> sources = Migrators::scan();
                    return [sources] {
                        std::vector<Found> next;
                        for (const Migrators::Found& source : sources) {
                            Found entry{source, Found::State::Ready};
                            for (const Found& before : foundList) {
                                if (before.source.refreshToken == source.refreshToken) {
                                    entry.state = before.state;
                                }
                            }
                            next.push_back(entry);
                        }
                        foundList = std::move(next);
                        scanRunning = false;
                    };
                },
                [](const std::string&) -> Continuation { return [] { scanRunning = false; }; });
    }

    void import(size_t index) {
        if (index >= foundList.size() || foundList[index].state == Found::State::Importing ||
            foundList[index].state == Found::State::Imported) {
            return;
        }
        Found& entry = foundList[index];
        entry.state = Found::State::Importing;
        std::string refreshToken = entry.source.refreshToken;
        std::string launcher = entry.source.launcher;
        blb::auth::microsoft_client client = MicrosoftClients::client(entry.source.app);
        tasks.run(
                [refreshToken, launcher, client](blb::cancellation_token token) -> Continuation {
                    blb::auth::account seed;
                    seed.type = blb::auth::account_type::microsoft;
                    seed.refresh_token = refreshToken;
                    blb::auth::microsoft_authenticator authenticator(client);
                    auto result = authenticator.refresh(seed, token);
                    if (!result) {
                        blb::error error = result.err();
                        return [refreshToken, error, launcher] {
                            markImport(refreshToken, Found::State::Failed);
                            if (error.code != blb::errc::cancelled) {
                                notify(I18n::trf("accounts.import.failed", launcher, describe(error)), true);
                            }
                        };
                    }
                    blb::auth::account imported = *result;
                    return [refreshToken, imported] {
                        markImport(refreshToken, Found::State::Imported);
                        std::string key = keyOf(imported);
                        if (find(key) != nullptr && !expired(key)) {
                            notify(I18n::trf("accounts.import.already_exists", imported.name), false);
                            return;
                        }
                        put(imported, find(key) == nullptr && accounts.empty());
                        notify(I18n::trf("accounts.import.done", imported.name), false);
                    };
                },
                [refreshToken](const std::string&) -> Continuation {
                    return [refreshToken] {
                        markImport(refreshToken, Found::State::Failed);
                    };
                });
    }

    std::shared_ptr<const Pixels> face(const blb::auth::account& account) {
        if (account.type == blb::auth::account_type::offline || account.skin_url.empty()) {
            return nullptr;
        }
        Face& entry = faces[account.skin_url];
        if (!entry.requested) {
            entry.requested = true;
            fetchFace(account.skin_url);
        }
        return entry.pixels;
    }

    std::string formatUuid(const std::string& uuid) {
        return blb::auth::format_uuid(uuid);
    }

    std::string stripUuid(const std::string& uuid) {
        return blb::auth::strip_uuid(uuid);
    }

    std::string standardOfflineUuid(const std::string& name) {
        return blb::auth::format_uuid(blb::auth::offline_uuid(name));
    }

    std::string pclOfflineUuid(const std::string& name) {
        return blb::auth::format_uuid(blb::auth::pcl_offline_uuid(name));
    }

    std::string randomOfflineUuid() {
        std::string hex = blb::random_bytes_hex(16);
        hex[12] = '4';
        hex[16] = "89ab"[std::stoi(hex.substr(16, 1), nullptr, 16) % 4];
        return blb::auth::format_uuid(hex);
    }

    std::shared_ptr<blb::auth::microsoft_authenticator> authenticator(const blb::auth::account& account) {
        if (account.type != blb::auth::account_type::microsoft) {
            return nullptr;
        }
        return std::make_shared<blb::auth::microsoft_authenticator>(
                MicrosoftClients::client(MicrosoftClients::of(account.client_id)));
    }

    void refreshed(const blb::auth::account& account) {
        if (find(keyOf(account)) != nullptr) {
            put(account, false);
        }
    }

    void markExpired(const std::string& key) {
        if (find(key) != nullptr) {
            expiredKeys.insert(key);
        }
    }

    std::string describe(const blb::error& error) {
        switch (error.code) {
            case blb::errc::cancelled: return std::string(I18n::tr("accounts.error.cancelled"));
            case blb::errc::auth_declined: return std::string(I18n::tr("accounts.error.auth_declined"));
            case blb::errc::auth_expired: return std::string(I18n::tr("accounts.error.auth_expired"));
            case blb::errc::no_xbox_account: return std::string(I18n::tr("accounts.error.no_xbox_account"));
            case blb::errc::child_account: return std::string(I18n::tr("accounts.error.child_account"));
            case blb::errc::no_minecraft_profile: return std::string(I18n::tr("accounts.error.no_minecraft_profile"));
            case blb::errc::network: return I18n::trf("accounts.error.network", error.message);
            default: return error.message;
        }
    }
}
