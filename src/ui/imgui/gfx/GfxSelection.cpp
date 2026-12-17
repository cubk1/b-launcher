#include "ui/imgui/gfx/GfxSelection.h"

#include <core/base/fs.hpp>

#include <algorithm>
#include <cctype>
#include <system_error>

namespace UiGfx {

    namespace {
        std::string lowerTrimmed(std::string_view text) {
            size_t begin = 0;
            while (begin < text.size() && std::isspace((unsigned char) text[begin])) {
                begin++;
            }
            size_t end = text.size();
            while (end > begin && std::isspace((unsigned char) text[end - 1])) {
                end--;
            }
            std::string out;
            out.reserve(end - begin);
            for (size_t i = begin; i < end; i++) {
                out.push_back((char) std::tolower((unsigned char) text[i]));
            }
            return out;
        }

        void pushUnique(std::vector<BackendId>& list, BackendId id) {
            if (std::find(list.begin(), list.end(), id) == list.end()) {
                list.push_back(id);
            }
        }
    } // namespace

    HostPlatform currentHostPlatform() {
#if defined(_WIN32)
        return HostPlatform::Windows;
#elif defined(__APPLE__)
        return HostPlatform::MacOS;
#else
        return HostPlatform::Linux;
#endif
    }

    std::optional<BackendId> parseBackendId(std::string_view text) {
        std::string s = lowerTrimmed(text);
        if (s.empty() || s == "auto" || s == "default") {
            return BackendId::Auto;
        }
        if (s == "opengl" || s == "gl" || s == "opengl3") {
            return BackendId::OpenGL;
        }
        if (s == "d3d11" || s == "dx11" || s == "direct3d11" || s == "directx11") {
            return BackendId::Direct3D11;
        }
        if (s == "warp" || s == "software" || s == "sw") {
            return BackendId::Warp;
        }
        if (s == "metal" || s == "mtl") {
            return BackendId::Metal;
        }
        if (s == "vulkan" || s == "vk") {
            return BackendId::Vulkan;
        }
        return std::nullopt;
    }

    const char* backendKey(BackendId id) {
        switch (id) {
            case BackendId::Auto: return "auto";
            case BackendId::OpenGL: return "opengl";
            case BackendId::Direct3D11: return "d3d11";
            case BackendId::Warp: return "warp";
            case BackendId::Metal: return "metal";
            case BackendId::Vulkan: return "vulkan";
        }
        return "auto";
    }

    const char* backendLocaleKey(BackendId id) {
        switch (id) {
            case BackendId::Auto: return "ui.settings.launcher.graphics_auto";
            case BackendId::OpenGL: return "ui.settings.launcher.graphics_opengl";
            case BackendId::Direct3D11: return "ui.settings.launcher.graphics_d3d11";
            case BackendId::Warp: return "ui.settings.launcher.graphics_warp";
            case BackendId::Metal: return "ui.settings.launcher.graphics_metal";
            case BackendId::Vulkan: return "ui.settings.launcher.graphics_vulkan";
        }
        return "ui.settings.launcher.graphics_auto";
    }

    bool isBackendSupportedOn(BackendId id, HostPlatform platform) {
        switch (id) {
            case BackendId::Auto: return true;
            case BackendId::OpenGL: return true;
            case BackendId::Direct3D11:
            case BackendId::Warp: return platform == HostPlatform::Windows;
            case BackendId::Metal: return platform == HostPlatform::MacOS;
            case BackendId::Vulkan: return platform == HostPlatform::Windows || platform == HostPlatform::Linux;
        }
        return false;
    }

    std::vector<BackendId> selectableBackends(HostPlatform platform) {
        switch (platform) {
            case HostPlatform::Windows:
                return {BackendId::Auto, BackendId::Direct3D11, BackendId::Vulkan, BackendId::OpenGL, BackendId::Warp};
            case HostPlatform::MacOS: return {BackendId::Auto, BackendId::Metal, BackendId::OpenGL};
            case HostPlatform::Linux: return {BackendId::Auto, BackendId::OpenGL, BackendId::Vulkan};
        }
        return {BackendId::Auto, BackendId::OpenGL};
    }

    std::vector<BackendId> fallbackChain(BackendId requested, HostPlatform platform, std::optional<BackendId> crashed) {
        std::vector<BackendId> chain;
        if (requested != BackendId::Auto && isBackendSupportedOn(requested, platform)) {
            pushUnique(chain, requested);
        }
        switch (platform) {
            case HostPlatform::Windows:
                pushUnique(chain, BackendId::Direct3D11);
                pushUnique(chain, BackendId::OpenGL);
                pushUnique(chain, BackendId::Warp);
                break;
            case HostPlatform::MacOS:
                pushUnique(chain, BackendId::Metal);
                pushUnique(chain, BackendId::OpenGL);
                break;
            case HostPlatform::Linux:
                pushUnique(chain, BackendId::OpenGL);
                pushUnique(chain, BackendId::Vulkan);
                break;
        }
        if (crashed.has_value() && *crashed != BackendId::Auto && chain.size() > 1) {
            auto it = std::find(chain.begin(), chain.end(), *crashed);
            if (it != chain.end()) {
                BackendId bad = *it;
                chain.erase(it);
                // Keep crashed backend only as absolute last resort so startup still succeeds if others are absent.
                chain.push_back(bad);
            }
        }
        return chain;
    }

    std::optional<BackendId> readSentinel(const std::filesystem::path& path) {
        auto text = b_launcher_base::fs::read_file(path);
        if (!text.has_value()) {
            return std::nullopt;
        }
        auto parsed = parseBackendId(text.value());
        if (!parsed.has_value() || *parsed == BackendId::Auto) {
            return std::nullopt;
        }
        return parsed;
    }

    bool armSentinel(const std::filesystem::path& path, BackendId id) {
        if (id == BackendId::Auto) {
            return false;
        }
        std::error_code ec;
        if (path.has_parent_path()) {
            std::filesystem::create_directories(path.parent_path(), ec);
        }
        return b_launcher_base::fs::write_file(path, std::string(backendKey(id)) + "\n").has_value();
    }

    void clearSentinel(const std::filesystem::path& path) {
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }

} // namespace UiGfx
