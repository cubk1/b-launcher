#pragma once

#include <string>
#include <string_view>

namespace DiscordRpc::Ipc {

    unsigned int processId();
    bool connect();
    // Non-blocking. A read with no available data succeeds without appending anything.
    bool read(std::string& buffer);
    bool write(std::string_view frame);
    void close();
}
