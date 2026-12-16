#include "app/launch/DiscordRpc.h"
#include "app/launch/DiscordIpc.h"
#include "app/system/About.h"

#include <core/base/i18n.hpp>
#include <core/base/json.hpp>
#include <core/base/strings.hpp>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>

namespace DiscordRpc {

    namespace {
        using namespace std::chrono_literals;
        using Clock = std::chrono::steady_clock;
        using Json = nlohmann::json;

        // https://docs.discord.com/developers/topics/rpc#rpc-over-ipc
        constexpr size_t MAX_PAYLOAD = 64 * 1024;
        enum Opcode : uint32_t { Handshake = 0, Frame = 1, Close = 2, Ping = 3, Pong = 4 };
        enum class State { Offline, Connecting, Ready };

        State state = State::Offline;
        Clock::time_point nextPoll;
        Clock::time_point deadline;
        std::string incoming;
        std::optional<int> published;
        uint64_t publishedLanguage = 0;
        uint64_t nonce = 0;

        void appendWord(std::string& out, uint32_t word) {
            for (int shift = 0; shift < 32; shift += 8) {
                out.push_back(static_cast<char>(word >> shift));
            }
        }

        uint32_t readWord(const char* bytes) {
            uint32_t word = 0;
            for (int i = 0; i < 4; ++i) {
                word |= static_cast<uint32_t>(static_cast<unsigned char>(bytes[i])) << (8 * i);
            }
            return word;
        }

        bool send(Opcode opcode, std::string_view body) {
            std::string frame;
            frame.reserve(8 + body.size());
            appendWord(frame, opcode);
            appendWord(frame, static_cast<uint32_t>(body.size()));
            frame.append(body);
            return Ipc::write(frame);
        }

        bool handleFrame(uint32_t opcode, std::string_view body) {
            if (opcode == Ping) {
                return send(Pong, body);
            }
            if (opcode != Frame) {
                return opcode == Pong;
            }
            Json message = Json::parse(body, nullptr, false);
            if (!message.is_object()) {
                return false;
            }
            std::string event = b_launcher_base::json_text(message, "evt");
            if (event == "READY" && b_launcher_base::json_text(message, "cmd") == "DISPATCH") {
                state = State::Ready;
            }
            return event != "ERROR";
        }

        bool receive() {
            if (!Ipc::read(incoming)) {
                return false;
            }
            // Both transports are byte streams. Keep a partial header or payload for the next poll.
            std::string_view bytes(incoming);
            while (bytes.size() >= 8) {
                uint32_t size = readWord(bytes.data() + 4);
                if (size > MAX_PAYLOAD) {
                    return false;
                }
                if (bytes.size() < 8 + size) {
                    break;
                }
                if (!handleFrame(readWord(bytes.data()), bytes.substr(8, size))) {
                    return false;
                }
                bytes.remove_prefix(8 + size);
            }
            incoming.erase(0, incoming.size() - bytes.size());
            return true;
        }

        std::string label(std::string text) {
            for (char& ch : text) {
                if (static_cast<unsigned char>(ch) < 32) {
                    ch = ' ';
                }
            }
            std::string_view trimmed = b_launcher_base::trim(text);
            if (trimmed.size() <= 128) {
                return std::string(trimmed);
            }
            size_t end = 125;
            while (end > 0 && (trimmed[end] & 0xc0) == 0x80) {
                --end;
            }
            return std::string(trimmed.substr(0, end)) + "...";
        }

        Json presence(const Activity& activity) {
            if (activity.session == 0) {
                return {{"type", 0}, {"details", I18n::tr("launch.discord.browsing")}};
            }
            std::string name = label(std::string(activity.name));
            if (name.empty()) {
                name = "Minecraft";
            } else if (std::all_of(name.begin() + 1, name.end(), [](unsigned char ch) { return (ch & 0xc0) == 0x80; })) {
                // A single UTF-8 character is too short for Discord's details field.
                name = "Minecraft · " + name;
            }
            return {{"type", 0},
                    {"status_display_type", 2}, // Show details (the instance) in the member list.
                    {"details", name},
                    {"state", label("Minecraft " + std::string(activity.minecraft))},
                    {"timestamps", {{"start", activity.started}}}};
        }

        bool setActivity(const Json& activity) {
            Json request = {{"cmd", "SET_ACTIVITY"},
                            {"args", {{"pid", Ipc::processId()}, {"activity", activity}}},
                            {"nonce", std::to_string(++nonce)}};
            return send(Frame, request.dump(-1, ' ', false, Json::error_handler_t::replace));
        }

        bool publish(const Activity& activity) {
            const auto language = activity.session == 0 ? I18n::generation() : 0;
            if (published == activity.session && publishedLanguage == language) {
                return true;
            }
            if (!setActivity(presence(activity))) {
                return false;
            }
            published = activity.session;
            publishedLanguage = language;
            return true;
        }

        void disconnect() {
            if (state != State::Offline) {
                Ipc::close();
                state = State::Offline;
                published.reset();
                incoming.clear();
            }
        }
    }

    void poll(const Activity& activity, Clock::time_point now) {
        if (now < nextPoll) {
            return;
        }
        nextPoll = now + 250ms;
        if (state == State::Offline) {
            if (Ipc::connect()) {
                state = State::Connecting;
                deadline = now + 5s;
                const Json handshake = {{"v", 1}, {"client_id", About::DISCORD_CLIENT_ID}};
                if (send(Handshake, handshake.dump())) {
                    return;
                }
            }
        } else if (receive() && (state == State::Ready ? publish(activity) : now < deadline)) {
            return;
        }
        disconnect();
        nextPoll = now + 10s;
    }

    void clear() {
        if (published) {
            setActivity(nullptr);
        }
        disconnect();
        nextPoll = {};
    }
}
