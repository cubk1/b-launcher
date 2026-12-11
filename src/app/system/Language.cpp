#include "app/system/Language.h"
#include "app/system/Config.h"
#include "app/system/Platform.h"

#include <core/base/i18n.hpp>
#include <core/base/json.hpp>

#include <mutex>
#include <vector>

namespace Language {

    namespace blb = b_launcher_base;

    namespace {
        std::mutex listenerLock;
        std::vector<std::function<void()>> listeners;

        bool validSetting(std::string_view code) {
            for (const Option& option : OPTIONS) {
                if (code == option.code) {
                    return true;
                }
            }
            return false;
        }

        std::string resolve(std::string_view code) {
            if (code == "auto" || !blb::i18n::is_supported_locale(code)) {
                return blb::i18n::normalize_locale(Platform::systemLocale());
            }
            return std::string(code);
        }

        void notify() {
            std::vector<std::function<void()>> copy;
            {
                std::lock_guard<std::mutex> guard(listenerLock);
                copy = listeners;
            }
            for (const auto& listener : copy) {
                if (listener) {
                    listener();
                }
            }
        }
    }

    void init() {
        std::string configured = setting();
        blb::i18n::set_locale(resolve(configured));
        notify();
    }

    std::string setting() {
        std::string value = blb::json_text(Config::data(), "language", "auto");
        return validSetting(value) ? value : std::string("auto");
    }

    std::string_view active() {
        return blb::i18n::current_locale();
    }

    void set(const std::string& code) {
        std::string next = validSetting(code) ? code : std::string("auto");
        bool configChanged = blb::json_text(Config::data(), "language", "auto") != next;
        if (configChanged) {
            Config::data()["language"] = next;
            Config::save();
        }
        std::uint64_t before = blb::i18n::generation();
        blb::i18n::set_locale(resolve(next));
        if (blb::i18n::generation() != before) {
            notify();
        }
    }

    void onChange(std::function<void()> listener) {
        if (!listener) {
            return;
        }
        std::lock_guard<std::mutex> guard(listenerLock);
        listeners.push_back(std::move(listener));
    }

    void clearListeners() {
        std::lock_guard<std::mutex> guard(listenerLock);
        listeners.clear();
    }
}
