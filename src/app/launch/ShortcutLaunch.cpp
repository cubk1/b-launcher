#include "app/launch/ShortcutLaunch.h"
#include "app/instances/Instances.h"
#include "app/launch/Game.h"
#include "app/system/Interface.h"
#include "app/system/Platform.h"

#include <core/base/i18n.hpp>

#include <string>
#include <utility>

namespace ShortcutLaunch {

    namespace {
        std::string pending;
        bool pendingQuiet = false;
        std::optional<Outcome> done;
        bool shown = false;
    }

    void request(const std::string& key, bool quiet) {
        pending = key;
        pendingQuiet = quiet;
    }

    void forwarded(const std::string& key, bool quiet) {
        if (!key.empty()) request(key, quiet);
        if (!quiet) {
            shown = true;
            Platform::showWindow();
        }
    }

    bool receive(unsigned long long kind, const std::wstring& text) {
        if (kind != Platform::LAUNCH_MESSAGE && kind != Platform::LAUNCH_QUIET_MESSAGE) {
            return false;
        }
        forwarded(Platform::narrow(text), kind == Platform::LAUNCH_QUIET_MESSAGE);
        return true;
    }

    bool takeShown() {
        return std::exchange(shown, false);
    }

    void poll() {
        if (pending.empty() || Instances::loading()) {
            return;
        }
        std::string key = std::exchange(pending, std::string());
        std::string name = key.substr(key.find('/') + 1);
        bool launched = false;
        if (Instances::find(key) == nullptr) {
            Instances::notify(I18n::trf("launch.shortcut.not_found", name), true);
        } else if (Game::state(key) != Game::State::Idle) {
            Instances::notify(I18n::trf("launch.shortcut.already_running", name), true);
        } else {
            Instances::select(key);
            Interface::showInstance(key);
            launched = Game::launch(key) != 0;
        }
        done = Outcome{launched, pendingQuiet};
    }

    std::optional<Outcome> take() {
        return std::exchange(done, std::nullopt);
    }
}
