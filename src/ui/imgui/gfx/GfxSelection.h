#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace UiGfx {

    enum class BackendId {
        Auto = 0,
        OpenGL,
        Direct3D11,
        Warp,
        Metal,
        Vulkan,
    };

    enum class HostPlatform {
        Windows,
        MacOS,
        Linux,
    };

    HostPlatform currentHostPlatform();

    std::optional<BackendId> parseBackendId(std::string_view text);
    const char* backendKey(BackendId id);
    const char* backendLocaleKey(BackendId id);
    bool isBackendSupportedOn(BackendId id, HostPlatform platform);

    // Options shown in the Settings dropdown for the given platform (starts with Auto).
    std::vector<BackendId> selectableBackends(HostPlatform platform);

    // Concrete ordered fallback candidates to attempt for the given request.
    // If crashed is set and another candidate exists, crashed is moved to the end (or skipped when Auto).
    std::vector<BackendId> fallbackChain(BackendId requested, HostPlatform platform,
                                         std::optional<BackendId> crashed = std::nullopt);

    std::optional<BackendId> readSentinel(const std::filesystem::path& path);
    bool armSentinel(const std::filesystem::path& path, BackendId id);
    void clearSentinel(const std::filesystem::path& path);

} // namespace UiGfx
