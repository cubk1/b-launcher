#include "app/launch/DiscordIpc.h"
#include "app/launch/DiscordRpc.h"
#include "app/system/About.h"

#include <core/base/i18n.hpp>
#include <nlohmann/json.hpp>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {
    using namespace std::chrono_literals;
    using Json = nlohmann::json;

    void check(bool ok, const char* label) {
        if (!ok) {
            std::fprintf(stderr, "FAIL [%s]\n", label);
            std::exit(1);
        }
    }

    bool available = false;
    bool connected = false;
    int attempts = 0;
    std::string incoming;
    std::vector<std::string> sent;

    std::string packet(char opcode, std::string_view payload) {
        std::string header(8, '\0');
        header[0] = opcode;
        header[4] = static_cast<char>(payload.size());
        header[5] = static_cast<char>(payload.size() >> 8);
        return header + std::string(payload);
    }

    const std::string READY = packet(1, R"({"cmd":"DISPATCH","evt":"READY"})");

    Json lastPacket(char opcode) {
        check(!sent.empty() && sent.back().size() >= 8, "request header");
        auto body = sent.back().substr(8);
        check(sent.back() == packet(opcode, body), "frame opcode and length");
        return Json::parse(body);
    }

    Json lastRequest() {
        auto request = lastPacket(1);
        check(request.at("cmd") == "SET_ACTIVITY" && request.at("args").at("pid") == 42, "activity command");
        return request;
    }
}

// Link against an in-memory peer so tests never connect to a user's Discord.
namespace DiscordRpc::Ipc {
    unsigned int processId() {
        return 42;
    }

    bool connect() {
        ++attempts;
        connected = available;
        return connected;
    }

    bool read(std::string& buffer) {
        buffer += incoming;
        incoming.clear();
        return available;
    }

    bool write(std::string_view frame) {
        check(connected, "write while connected");
        sent.emplace_back(frame);
        return true;
    }

    void close() {
        connected = false;
    }
}

int main() {
    using namespace DiscordRpc;
    auto now = std::chrono::steady_clock::time_point{};
    I18n::set_locale("zh-CN");
    const Activity launcher{};
    const Activity first{1, "生存 \"Sky\"", "1.21.4", 1700000000};
    const Activity second{2, "B", "1.20.1", 1700000300};
    clear();
    check(attempts == 0, "disabled");
    poll(launcher, now);
    available = true;
    poll(launcher, now += 1s);
    check(attempts == 1 && sent.empty(), "back off while Discord is unavailable");
    poll(launcher, now += 10s);
    check(connected && sent.size() == 1, "connect when Discord starts later");
    check(lastPacket(0) == Json{{"v", 1}, {"client_id", About::DISCORD_CLIENT_ID}}, "handshake");

    incoming = READY.substr(0, 3);
    poll(launcher, now += 1s);
    incoming = READY.substr(3, 9);
    poll(launcher, now += 1s);
    check(sent.size() == 1, "no activity before complete READY");
    incoming = READY.substr(12) + packet(3, "ping");
    poll(launcher, now += 1s);
    check(sent.size() == 3 && sent[1] == packet(4, "ping"), "pong with original payload");
    const auto browsing = lastRequest().at("args").at("activity");
    check(browsing == Json{{"type", 0}, {"details", "正在浏览启动器"}}, "show launcher without game metadata");
    poll(launcher, now += 1s);
    check(sent.size() == 3, "no duplicate launcher updates");
    poll(first, now += 1s);
    check(sent.size() == 4 && attempts == 2, "switch to game on the same connection");
    auto request = lastRequest();
    auto activity = request.at("args").at("activity");
    check(activity == Json{{"type", 0}, {"status_display_type", 2}, {"details", first.name},
                           {"state", "Minecraft 1.21.4"}, {"timestamps", {{"start", first.started}}}},
          "only public instance details, version and game start time");
    incoming = packet(1, R"({"cmd":"SET_ACTIVITY","evt":null})");
    poll(first, now += 1s);
    check(sent.size() == 4, "no duplicate game updates");
    poll(second, now += 1s);
    auto changed = lastRequest();
    check(changed.at("nonce") != request.at("nonce") &&
                  changed.at("args").at("activity").at("details").get<std::string>().ends_with("B"),
          "switch sessions and handle single-character names");
    poll(first, now += 1s);
    check(lastRequest().at("args").at("activity") == activity, "restore earlier session with original start time");

    std::string longName(124, 'a');
    longName += "世界";
    poll({3, longName, "1.21", 1700000500}, now += 1s);
    check(lastRequest().at("args").at("activity").at("details") == std::string(124, 'a') + "...",
          "truncate on UTF-8 boundary");
    available = false;
    poll(first, now += 1s);
    check(!connected, "disconnect on read failure");
    available = true;
    poll(first, now += 10s);
    incoming = READY;
    poll(first, now += 1s);
    check(lastRequest().at("args").at("activity") == activity, "republish after reconnect");
    poll(launcher, now += 1s);
    check(connected && lastRequest().at("args").at("activity") == browsing, "restore launcher after last game exits");
    I18n::set_locale("en-US");
    poll(launcher, now += 1s);
    check(lastRequest().at("args").at("activity").at("details") == "Browsing the launcher", "refresh language");
    clear();
    check(!connected && lastRequest().at("args").at("activity").is_null(), "clear launcher before closing");
    poll(first, now);
    incoming = READY;
    poll(first, now += 1s);
    check(lastRequest().at("args").at("activity") == activity, "enable while playing");
    clear();
    check(!connected && lastRequest().at("args").at("activity").is_null(), "clear game before closing");
    auto count = sent.size();
    clear();
    check(sent.size() == count, "clear is idempotent");

    poll(first, now);
    poll(first, now += 6s);
    check(!connected && sent.size() == count + 1, "handshake timeout");
    poll(first, now += 10s);
    incoming = std::string("\x01\0\0\0\xff\xff\xff\xff", 8);
    poll(first, now += 1s);
    check(!connected && sent.size() == count + 2, "reject oversized frames");
    return 0;
}
