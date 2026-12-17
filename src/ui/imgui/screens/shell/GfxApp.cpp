#include "ui/imgui/screens/shell/GfxApp.h"

#include "app/system/Config.h"
#include "app/system/Notices.h"
#include "app/system/Platform.h"
#include "ui/imgui/gfx/GfxBackend.h"

#include <core/base/i18n.hpp>
#include <core/base/json.hpp>
#include <core/base/platform.hpp>

#include <string>

namespace GfxApp {

    namespace {
        constexpr const char* CONFIG_KEY = "graphicsBackend";
    } // namespace

    UiGfx::BackendId configuredBackend() {
        std::string raw = b_launcher_base::json_text(Config::data(), CONFIG_KEY, "auto");
        auto parsed = UiGfx::parseBackendId(raw);
        if (!parsed.has_value() || !UiGfx::isBackendSupportedOn(*parsed, UiGfx::currentHostPlatform())) {
            return UiGfx::BackendId::Auto;
        }
        return *parsed;
    }

    void setConfiguredBackend(UiGfx::BackendId id) {
        if (!UiGfx::isBackendSupportedOn(id, UiGfx::currentHostPlatform())) {
            id = UiGfx::BackendId::Auto;
        }
        Config::data()[CONFIG_KEY] = UiGfx::backendKey(id);
        Config::save();
    }

    bool hasCliOverride() {
        std::string arg = Platform::rendererArgument();
        if (arg.empty()) {
            return false;
        }
        auto parsed = UiGfx::parseBackendId(arg);
        return parsed.has_value() && UiGfx::isBackendSupportedOn(*parsed, UiGfx::currentHostPlatform());
    }

    UiGfx::BackendId requestedBackend() {
        std::string arg = Platform::rendererArgument();
        if (!arg.empty()) {
            if (auto parsed = UiGfx::parseBackendId(arg);
                parsed.has_value() && UiGfx::isBackendSupportedOn(*parsed, UiGfx::currentHostPlatform())) {
                return *parsed;
            }
        }
        return configuredBackend();
    }

    bool restartPending() {
        UiGfx::BackendId running = UiGfx::runningBackend();
        if (running == UiGfx::BackendId::Auto) {
            return false;
        }
        UiGfx::BackendId desired = configuredBackend();
        if (desired == UiGfx::BackendId::Auto) {
            std::vector<UiGfx::BackendId> defaults =
                    UiGfx::fallbackChain(UiGfx::BackendId::Auto, UiGfx::currentHostPlatform());
            return !defaults.empty() && defaults.front() != running;
        }
        return desired != running;
    }

    bool boot(const std::function<bool()>& createMainWindow) {
        std::filesystem::path sentinel = b_launcher_base::launcher_data_directory() / ".renderer-sentinel";
        return UiGfx::boot(requestedBackend(), sentinel, createMainWindow);
    }

    void postStartupNotice() {
        UiGfx::BackendId running = UiGfx::runningBackend();
        if (running == UiGfx::BackendId::Auto) {
            return;
        }
        std::string activeName(I18n::tr(UiGfx::backendLocaleKey(running)));
        if (auto crashed = UiGfx::takeCrashRecovery(); crashed.has_value() && *crashed != running) {
            std::string prevName(I18n::tr(UiGfx::backendLocaleKey(*crashed)));
            Notices::add(Notices::Kind::Failed,
                         I18n::trf("ui.settings.launcher.graphics_crash_fallback", prevName, activeName), 7000);
        } else if (auto failedReq = UiGfx::takeFallbackFromRequested(); failedReq.has_value()) {
            std::string reqName(I18n::tr(UiGfx::backendLocaleKey(*failedReq)));
            Notices::add(Notices::Kind::Info,
                         I18n::trf("ui.settings.launcher.graphics_init_fallback", reqName, activeName), 6000);
        }
    }

} // namespace GfxApp
