#include "app/launch/AskAi.h"
#include "app/system/Config.h"
#include "app/system/Notices.h"
#include "app/system/Platform.h"

#include <core/base/i18n.hpp>
#include <core/base/json.hpp>
#include <core/base/strings.hpp>

#include <algorithm>
#include <string>

namespace AskAi {

    namespace blb = b_launcher_base;

    namespace {
        const char* const KEY = "crashAi";
        constexpr size_t MARGIN = 200;
        constexpr size_t CLIPBOARD_BUDGET = 30000;

        constexpr Service SERVICES[] = {
                {"chatgpt", "ChatGPT", "openai", "https://chatgpt.com/", 30000},
                {"claude", "Claude", "claude", "https://claude.ai/new", 7000},
                {"gemini", "Gemini", "gemini", "https://gemini.google.com/", 0, false},
                {"grok", "Grok", "grok", "https://grok.com/", 7000},
                {"deepseek", "DeepSeek", "deepseek", "https://chat.deepseek.com/", 8000},
                {"kimi", "Kimi", "kimi", "https://www.kimi.com/", 14000},
        };

        const Service* find(const std::string& key) {
            for (const Service& service : SERVICES) {
                if (key == service.key) {
                    return &service;
                }
            }
            return nullptr;
        }

        std::string urlOf(const std::string& key, const std::string& prompt) {
            std::string text = blb::url_encode(prompt);
            if (key == "chatgpt") {
                return "https://chatgpt.com/?q=" + text;
            }
            if (key == "grok") {
                return "https://grok.com/?q=" + text;
            }
            if (key == "claude") {
                return "https://claude.ai/new?q=" + text;
            }
            if (key == "deepseek") {
                return "https://chat.deepseek.com/?q=" + text + "&autosend=1&thinking=1";
            }
            if (key == "kimi") {
                return "https://www.kimi.com/_prefill_chat?prefill_prompt=" + text + "&send_immediately=true";
            }
            return {};
        }

        bool open(const std::string& url) {
            if (Platform::openUrl(url)) {
                return true;
            }
            Notices::add(Notices::Kind::Failed, std::string(I18n::tr("common.open_browser_failed")), 4000);
            return false;
        }
    }

    std::span<const Service> services() {
        return SERVICES;
    }

    std::string nameOf(const std::string& key) {
        const Service* service = find(key);
        return service != nullptr ? service->name : std::string();
    }

    std::string chosen() {
        std::string key = blb::json_text(Config::data(), KEY);
        return find(key) != nullptr ? key : std::string();
    }

    void setChosen(const std::string& key) {
        if (key.empty()) {
            Config::data().erase(KEY);
        } else {
            Config::data()[KEY] = key;
        }
        Config::save();
    }

    size_t budget(const std::string& key) {
        const Service* service = find(key);
        if (service == nullptr) {
            return 0;
        }
        if (!service->prefill) {
            return CLIPBOARD_BUDGET;
        }
        return service->limit > MARGIN ? service->limit - MARGIN : 0;
    }

    std::function<void()> ask(const std::string& key, const std::string& prompt) {
        const Service* service = find(key);
        if (service == nullptr) {
            return {};
        }
        if (service->prefill) {
            std::string url = urlOf(key, prompt);
            if (!url.empty() && url.size() <= service->limit) {
                open(url);
                return {};
            }
        }
        if (!Platform::setClipboardText(prompt)) {
            Notices::add(Notices::Kind::Failed, std::string(I18n::tr("common.copy_failed")), 4000);
            return {};
        }
        if (!service->prefill) {
            Notices::add(Notices::Kind::Info, I18n::trf("launch.ai.copied", service->name), 8000);
            return [service] { open(service->home); };
        }
        if (open(service->home)) {
            Notices::add(Notices::Kind::Info, std::string(I18n::tr("launch.ai.copied_too_long")), 8000);
        }
        return {};
    }
}
