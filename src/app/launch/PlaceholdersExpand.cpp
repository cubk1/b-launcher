// Pure placeholder expansion, kept apart from Placeholders.cpp (which needs Accounts/Instances/Config) so the
// unit test in tests/test_placeholders.cpp can link it on its own. Do not merge it back.
#include "app/launch/Placeholders.h"

#include <cstdio>
#include <ctime>

namespace Placeholders {

    namespace {
        const std::string* lookupToken(std::string_view token, const Context& context) {
            if (token == "launcher_version") return &context.launcherVersion;
            if (token == "launcher_name") return &context.launcherName;
            if (token == "path") return &context.path;
            if (token == "path_with_name") return &context.pathWithName;
            if (token == "path_temp") return &context.pathTemp;
            if (token == "date") return &context.date;
            if (token == "time") return &context.time;
            if (token == "java") return &context.java;
            if (token == "minecraft") return &context.minecraft;
            if (token == "version_path" || token == "verpath") return &context.versionPath;
            if (token == "version_indie" || token == "verindie") return &context.versionIndie;
            if (token == "name") return &context.name;
            if (token == "version") return &context.version;
            if (token == "forge") return &context.forge;
            if (token == "fabric") return &context.fabric;
            if (token == "neoforge") return &context.neoforge;
            if (token == "quilt") return &context.quilt;
            if (token == "optifine") return &context.optifine;
            if (token == "cleanroom") return &context.cleanroom;
            if (token == "legacy_fabric") return &context.legacyFabric;
            if (token == "liteloader") return &context.liteloader;
            if (token == "user") return &context.user;
            if (token == "uuid") return &context.uuid;
            if (token == "login") return &context.login;
            return nullptr;
        }
    }

    void stampNow(Context& context) {
        std::time_t now = std::time(nullptr);
        std::tm local{};
#if defined(_WIN32)
        localtime_s(&local, &now);
#else
        localtime_r(&now, &local);
#endif
        char date[32];
        std::snprintf(date, sizeof(date), "%d/%d/%d", local.tm_year + 1900, local.tm_mon + 1, local.tm_mday);
        char time[32];
        std::snprintf(time, sizeof(time), "%02d:%02d:%02d", local.tm_hour, local.tm_min, local.tm_sec);
        context.date = date;
        context.time = time;
    }

    std::string replace(std::string_view text, const Context& context) {
        if (text.find('{') == std::string_view::npos) {
            return std::string(text);
        }
        constexpr std::string_view VAR_PREFIX = "variable:";
        std::string out;
        out.reserve(text.size());
        size_t pos = 0;
        while (pos < text.size()) {
            size_t open = text.find('{', pos);
            if (open == std::string_view::npos) {
                out.append(text.data() + pos, text.size() - pos);
                break;
            }
            out.append(text.data() + pos, open - pos);
            if (open > 0 && text[open - 1] == '$') {
                out.push_back('{');
                pos = open + 1;
                continue;
            }
            size_t scan = open + 1;
            while (scan < text.size() && text[scan] != '}' && text[scan] != '{') {
                ++scan;
            }
            if (scan >= text.size()) {
                out.append(text.data() + open, text.size() - open);
                break;
            }
            if (text[scan] == '{') {
                out.append(text.data() + open, scan - open);
                pos = scan;
                continue;
            }
            std::string_view token = text.substr(open + 1, scan - open - 1);
            if (token.starts_with(VAR_PREFIX)) {
                std::string_view body = token.substr(VAR_PREFIX.size());
                size_t colon = body.find(':');
                std::string_view name = colon == std::string_view::npos ? body : body.substr(0, colon);
                std::string_view fallback =
                        colon == std::string_view::npos ? std::string_view() : body.substr(colon + 1);
                if (name.empty()) {
                    out.append(text.data() + open, scan - open + 1);
                } else if (auto found = context.variables.find(name); found != context.variables.end()) {
                    out.append(found->second);
                } else {
                    out.append(fallback.data(), fallback.size());
                }
            } else if (const std::string* value = lookupToken(token, context)) {
                out.append(*value);
            } else {
                out.append(text.data() + open, scan - open + 1);
            }
            pos = scan + 1;
        }
        return out;
    }

    I18n::key_id groupTitle(Group group) {
        switch (group) {
            case Group::Basic: return I18n::key("launch.placeholders.group.basic");
            case Group::Time: return I18n::key("launch.placeholders.group.time");
            case Group::Minecraft: return I18n::key("launch.placeholders.group.minecraft");
            case Group::Login: return I18n::key("launch.placeholders.group.login");
            case Group::Advanced: return I18n::key("launch.placeholders.group.advanced");
        }
        return I18n::key("launch.placeholders.group.basic");
    }

    std::string displayTag(const Item& item) {
        std::string tag = item.tag != nullptr ? item.tag : "";
        if (item.alias != nullptr && item.alias[0] != '\0') {
            tag += " / ";
            tag += item.alias;
        }
        return tag;
    }

    DisplayValue displayValue(const Item& item) {
        if (item.isVariable) {
            return {std::string(I18n::tr("ui.instances.placeholders.variable_hint")), true};
        }
        if (item.resolvedOnLaunch && item.value.empty()) {
            return {std::string(I18n::tr("ui.instances.placeholders.auto_java")), true};
        }
        if (item.value.empty()) {
            return {std::string(I18n::tr("ui.instances.placeholders.empty_value")), true};
        }
        return {item.value, false};
    }
}
