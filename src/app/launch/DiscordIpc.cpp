#include "app/launch/DiscordIpc.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace DiscordRpc::Ipc {

    namespace {
        constexpr int SLOT_COUNT = 10;
        constexpr size_t READ_SIZE = 8192;
    }

#if defined(_WIN32)
    namespace {
        HANDLE pipe = INVALID_HANDLE_VALUE;
    }

    unsigned int processId() {
        return GetCurrentProcessId();
    }

    bool connect() {
        for (int i = 0; i < SLOT_COUNT; ++i) {
            std::wstring path = LR"(\\.\pipe\discord-ipc-)" + std::to_wstring(i);
            pipe = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                               SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
            if (pipe == INVALID_HANDLE_VALUE) {
                continue;
            }
            DWORD mode = PIPE_READMODE_BYTE | PIPE_NOWAIT;
            if (SetNamedPipeHandleState(pipe, &mode, nullptr, nullptr)) {
                return true;
            }
            close();
        }
        return false;
    }

    bool read(std::string& buffer) {
        char bytes[READ_SIZE];
        DWORD count = 0;
        if (!ReadFile(pipe, bytes, sizeof(bytes), &count, nullptr)) {
            return GetLastError() == ERROR_NO_DATA;
        }
        buffer.append(bytes, count);
        return true;
    }

    bool write(std::string_view frame) {
        DWORD count = 0;
        return WriteFile(pipe, frame.data(), static_cast<DWORD>(frame.size()), &count, nullptr) && count == frame.size();
    }

    void close() {
        if (pipe != INVALID_HANDLE_VALUE) {
            CloseHandle(pipe);
            pipe = INVALID_HANDLE_VALUE;
        }
    }
#else
    namespace {
        int fd = -1;

        bool connectIn(const std::string& directory) {
            for (int i = 0; i < SLOT_COUNT; ++i) {
                std::string path = directory + "/discord-ipc-" + std::to_string(i);
                sockaddr_un address{};
                struct stat info{};
                if (path.size() >= sizeof(address.sun_path) || stat(path.c_str(), &info) != 0 ||
                    !S_ISSOCK(info.st_mode) || info.st_uid != geteuid()) {
                    continue;
                }
                address.sun_family = AF_UNIX;
                std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
                fd = socket(AF_UNIX, SOCK_STREAM, 0);
                if (fd < 0) {
                    return false;
                }
#if defined(SO_NOSIGPIPE)
                int nosigpipe = 1;
                (void)setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &nosigpipe, sizeof(nosigpipe));
#endif
                if (fcntl(fd, F_SETFD, FD_CLOEXEC) == 0 && fcntl(fd, F_SETFL, O_NONBLOCK) == 0 &&
                    ::connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0) {
                    return true;
                }
                close();
            }
            return false;
        }
    }

    unsigned int processId() {
        return static_cast<unsigned int>(getpid());
    }

    bool connect() {
        for (const char* key : {"XDG_RUNTIME_DIR", "TMPDIR", "TMP", "TEMP"}) {
            const char* path = std::getenv(key);
            if (!path || path[0] != '/') {
                continue;
            }
            std::string directory(path);
            while (!directory.empty() && directory.back() == '/') {
                directory.pop_back();
            }
            if (connectIn(directory)) {
                return true;
            }
#if defined(__linux__)
            if (std::strcmp(key, "XDG_RUNTIME_DIR") == 0 &&
                (connectIn(directory + "/app/com.discordapp.Discord") || connectIn(directory + "/snap.discord"))) {
                return true;
            }
#endif
        }
        return connectIn("/tmp");
    }

    bool read(std::string& buffer) {
        char bytes[READ_SIZE];
        ssize_t count = recv(fd, bytes, sizeof(bytes), 0);
        if (count < 0) {
            return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
        }
        buffer.append(bytes, static_cast<size_t>(count));
        return count != 0;
    }

    bool write(std::string_view frame) {
#if defined(MSG_NOSIGNAL)
        constexpr int flags = MSG_NOSIGNAL;
#else
        constexpr int flags = 0;
#endif
        return send(fd, frame.data(), frame.size(), flags) == static_cast<ssize_t>(frame.size());
    }

    void close() {
        if (fd >= 0) {
            ::close(fd);
            fd = -1;
        }
    }
#endif
}
