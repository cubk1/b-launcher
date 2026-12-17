#pragma once

#include "app/system/Pixels.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Platform {

    extern void* window;
    extern void* (*dialogOwner)();

    inline constexpr const char* USER_AGENT =
            "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/156.0.0.0 "
            "Safari/537.36";

    std::filesystem::path executablePath();
    std::filesystem::path exeDirectory();
    // exeDirectory() when it is writable, else the home folder (e.g. a package in /nix/store or /usr/bin).
    std::filesystem::path userDirectory();
    std::filesystem::path defaultMinecraft();
    std::filesystem::path cacheDirectory();
    bool open(const std::filesystem::path& path);
    bool openUrl(const std::string& url);
    bool webUrl(const std::string& url);
    std::wstring widen(const std::string& text);

    constexpr unsigned long long LAUNCH_MESSAGE = 0x424C4C4EULL;
    constexpr unsigned long long LAUNCH_QUIET_MESSAGE = 0x424C4C51ULL;

    struct Shortcut {
        std::filesystem::path file;
        std::string arguments;
        std::string description;
        std::filesystem::path icon;
        bool relative = false;
    };

    std::filesystem::path desktopDirectory();
    bool insideLauncher(const std::filesystem::path& path);
    std::optional<std::filesystem::path> pickShortcut(const std::filesystem::path& suggested);
    std::optional<std::filesystem::path> pickIcon(const std::filesystem::path& initial);
    std::string createShortcut(const Shortcut& shortcut);
    std::vector<unsigned char> iconPixels(const std::filesystem::path& file, int size);
    std::string launchArgument();
    bool headlessArgument();
    std::string uiArgument();
    std::string rendererArgument();
    // Starts the launcher again and closes the window; false when it could not be started.
    bool restart();
    // A launcher started by restart waits here until the previous one has exited.
    void waitForPrevious();
    bool forwardLaunch(const std::string& key, bool quiet);
    void claimLaunches();
    void pollLaunches();
    void claimTaskbar();
    std::string narrow(const std::wstring& text);
    void reveal(const std::filesystem::path& path);
    bool recycle(const std::filesystem::path& path);

    // The recycle bin can refuse a file on its size limit or when policy disables it, so the reason has to reach
    // the user.
    struct RecycleResult {
        bool ok = false;
        bool refused = false;
        bool tooLarge = false;
        std::string reason;
    };
    RecycleResult recycleDetailed(const std::filesystem::path& path);
#if defined(_WIN32)
    RecycleResult recycleAll(const std::vector<std::filesystem::path>& paths);
#endif

    struct RecycleSpace {
        bool known = false;
        unsigned long long usedBytes = 0;
        unsigned long long limitBytes = 0;
    };
    RecycleSpace recycleSpace(const std::filesystem::path& path);
    bool setClipboardImage(const Pixels& pixels);
    bool setClipboardText(const std::string& text);
    std::optional<std::filesystem::path> pickFolder(const std::filesystem::path& initial,
                                                    const wchar_t* title = nullptr);
    std::optional<std::filesystem::path> pickJava(const std::filesystem::path& initial);
    std::optional<std::filesystem::path> pickImage(const std::filesystem::path& initial);
    std::optional<std::filesystem::path> pickLogo(const std::filesystem::path& initial);
    std::optional<std::filesystem::path> pickSound(const std::filesystem::path& initial);
    std::vector<std::filesystem::path> pickFiles(const std::filesystem::path& initial, const wchar_t* title,
                                                 const wchar_t* typeName, const wchar_t* pattern);
    std::optional<std::filesystem::path> pickSavePack(const std::filesystem::path& suggested);
    std::optional<std::filesystem::path> pickSaveFile(const std::filesystem::path& suggested, const wchar_t* title,
                                                      void* owner = nullptr);
    std::optional<std::filesystem::path> pickSaveAs(const std::filesystem::path& suggested);

    struct Memory {
        uint32_t totalMb = 0;
        uint32_t availableMb = 0;
    };
    Memory memory();

    using Environment = std::vector<std::pair<std::string, std::string>>;
    std::string runCommand(const std::string& command, const Environment& environment,
                           const std::filesystem::path& directory, const std::function<bool()>& cancelled);
    std::string startCommand(const std::string& command, const Environment& environment,
                             const std::filesystem::path& directory);
    bool setPriority(int pid, int level);

    void minimizeWindow();
    void hideWindow();
    void showWindow();
    void raiseWindow();
    void closeWindow();
    void wakeMainLoop();
    void clearMainLoopWake();
    std::string display(const std::filesystem::path& path);
    std::string systemLocale();

    std::optional<std::string> loadValue(const std::string& name);
    bool storeValue(const std::string& name, const std::string& data, bool text);
}
