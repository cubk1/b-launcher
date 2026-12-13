#include "app/launch/Placeholders.h"
#include "app/accounts/Accounts.h"
#include "app/system/About.h"
#include "app/system/Config.h"
#include "app/system/Platform.h"

#include <core/base/fs.hpp>
#include <core/base/strings.hpp>
#include <core/meta/game_layout.hpp>

#include <cstdio>
#include <ctime>
#include <system_error>

namespace Placeholders {

    namespace blb = b_launcher_base;

    namespace {
        std::string replaceTag(std::string_view text, std::string_view token, std::string_view value) {
            if (token.empty() || text.find(token) == std::string_view::npos) {
                return std::string(text);
            }
            std::string out;
            out.reserve(text.size());
            size_t pos = 0;
            while (pos < text.size()) {
                size_t found = text.find(token, pos);
                if (found == std::string_view::npos) {
                    out.append(text.data() + pos, text.size() - pos);
                    break;
                }
                if (found > 0 && text[found - 1] == '$') {
                    out.append(text.data() + pos, found + token.size() - pos);
                    pos = found + token.size();
                    continue;
                }
                out.append(text.data() + pos, found - pos);
                out.append(value.data(), value.size());
                pos = found + token.size();
            }
            return out;
        }

        std::string replaceVariables(std::string_view text,
                                     const std::map<std::string, std::string, std::less<>>& variables) {
            constexpr std::string_view PREFIX = "{variable:";
            if (text.find(PREFIX) == std::string_view::npos) {
                return std::string(text);
            }
            std::string out;
            out.reserve(text.size());
            size_t pos = 0;
            while (pos < text.size()) {
                size_t start = text.find(PREFIX, pos);
                if (start == std::string_view::npos) {
                    out.append(text.data() + pos, text.size() - pos);
                    break;
                }
                if (start > 0 && text[start - 1] == '$') {
                    out.append(text.data() + pos, start + PREFIX.size() - pos);
                    pos = start + PREFIX.size();
                    continue;
                }
                size_t bodyStart = start + PREFIX.size();
                size_t end = text.find('}', bodyStart);
                if (end == std::string_view::npos) {
                    out.append(text.data() + pos, text.size() - pos);
                    break;
                }
                size_t nested = text.find('{', bodyStart);
                if (nested != std::string_view::npos && nested < end) {
                    out.append(text.data() + pos, start + 1 - pos);
                    pos = start + 1;
                    continue;
                }
                std::string_view body = text.substr(bodyStart, end - bodyStart);
                size_t colon = body.find(':');
                std::string_view name = colon == std::string_view::npos ? body : body.substr(0, colon);
                std::string_view fallback =
                        colon == std::string_view::npos ? std::string_view() : body.substr(colon + 1);
                if (name.empty()) {
                    out.append(text.data() + pos, end + 1 - pos);
                    pos = end + 1;
                    continue;
                }
                out.append(text.data() + pos, start - pos);
                auto found = variables.find(name);
                if (found != variables.end()) {
                    out.append(found->second);
                } else {
                    out.append(fallback.data(), fallback.size());
                }
                pos = end + 1;
            }
            return out;
        }

        std::filesystem::path normalizedAbsolute(const std::filesystem::path& path) {
            if (path.empty()) {
                return {};
            }
            return blb::fs::absolute(path).lexically_normal();
        }

        std::filesystem::path javaBinFolder(const std::filesystem::path& path) {
            if (path.empty()) {
                return {};
            }
            std::error_code error;
            if (std::filesystem::is_directory(path, error)) {
                std::filesystem::path bin = path / "bin";
                if (std::filesystem::is_directory(bin, error)) {
                    return bin;
                }
                return path;
            }
            return path.parent_path();
        }

        std::map<std::string, std::string, std::less<>> loadVariables() {
            std::map<std::string, std::string, std::less<>> out;
            const nlohmann::json& doc = Config::data();
            if (auto it = doc.find("homepageVariables"); it != doc.end() && it->is_object()) {
                for (auto entry = it->begin(); entry != it->end(); ++entry) {
                    if (entry.value().is_string()) {
                        out.emplace(entry.key(), entry.value().get<std::string>());
                    }
                }
            }
            return out;
        }
    }

    std::string folderPath(const std::filesystem::path& path) {
        std::filesystem::path full = normalizedAbsolute(path);
        if (full.empty()) {
            return {};
        }
        std::string text = Platform::display(full);
        while (text.size() > 1 && (text.back() == '\\' || text.back() == '/')) {
            if (text.size() == 3 && text[1] == ':') {
                break;
            }
            text.pop_back();
        }
#if defined(_WIN32)
        constexpr char sep = '\\';
#else
        constexpr char sep = '/';
#endif
        if (!text.empty() && text.back() != sep) {
            text.push_back(sep);
        }
        return text;
    }

    std::string filePath(const std::filesystem::path& path) {
        std::filesystem::path full = normalizedAbsolute(path);
        if (full.empty()) {
            return {};
        }
        return Platform::display(full);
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

    void setJava(Context& context, const std::filesystem::path& executable) {
        context.java = folderPath(javaBinFolder(executable));
    }

    void setAccount(Context& context, const blb::auth::account* account) {
        if (account == nullptr) {
            context.user.clear();
            context.uuid.clear();
            context.login.clear();
            return;
        }
        context.user = account->name;
        context.uuid = blb::to_lower(blb::auth::strip_uuid(account->uuid));
        context.login = Accounts::kindOf(*account);
    }

    Context forInstance(const Instances::Entry& entry, const blb::auth::account* account,
                        const std::filesystem::path& javaExecutable) {
        Context out;
        out.launcherVersion = About::VERSION;
        out.launcherName = About::NAME;
        out.path = folderPath(Platform::exeDirectory());
        out.pathWithName = filePath(Platform::executablePath());
        std::filesystem::path root;
        if (const Instances::Source* source = Instances::source(entry.source)) {
            root = source->root;
        }
        std::filesystem::path cache = root.empty() ? Platform::cacheDirectory() : blb::meta::game_layout(root).cache();
        out.pathTemp = folderPath(cache);

        stampNow(out);

        setJava(out, javaExecutable);
        out.minecraft = folderPath(root);
        out.versionPath = folderPath(entry.info.directory);
        out.versionIndie = folderPath(entry.gameDirectory);
        out.name = entry.info.id;
        out.version = entry.info.minecraft_version;
        for (const blb::install::loader_info& loader : entry.info.loaders) {
            switch (loader.type) {
                case blb::install::loader_type::forge: out.forge = loader.version; break;
                case blb::install::loader_type::fabric: out.fabric = loader.version; break;
                case blb::install::loader_type::legacy_fabric:
                    out.legacyFabric = loader.version;
                    if (out.fabric.empty()) {
                        out.fabric = loader.version;
                    }
                    break;
                case blb::install::loader_type::neoforge: out.neoforge = loader.version; break;
                case blb::install::loader_type::quilt: out.quilt = loader.version; break;
                case blb::install::loader_type::optifine: out.optifine = loader.version; break;
                case blb::install::loader_type::cleanroom: out.cleanroom = loader.version; break;
                case blb::install::loader_type::liteloader: out.liteloader = "true"; break;
                default: break;
            }
        }

        setAccount(out, account);
        out.variables = loadVariables();
        return out;
    }

    std::string replace(std::string_view text, const Context& context) {
        if (text.find('{') == std::string_view::npos) {
            return std::string(text);
        }
        struct Entry {
            std::string_view token;
            const std::string& value;
        };
        const Entry entries[] = {
                {"{launcher_version}", context.launcherVersion},
                {"{launcher_name}", context.launcherName},
                {"{path}", context.path},
                {"{path_with_name}", context.pathWithName},
                {"{path_temp}", context.pathTemp},
                {"{date}", context.date},
                {"{time}", context.time},
                {"{java}", context.java},
                {"{minecraft}", context.minecraft},
                {"{version_path}", context.versionPath},
                {"{verpath}", context.versionPath},
                {"{version_indie}", context.versionIndie},
                {"{verindie}", context.versionIndie},
                {"{name}", context.name},
                {"{version}", context.version},
                {"{forge}", context.forge},
                {"{fabric}", context.fabric},
                {"{neoforge}", context.neoforge},
                {"{quilt}", context.quilt},
                {"{optifine}", context.optifine},
                {"{cleanroom}", context.cleanroom},
                {"{legacy_fabric}", context.legacyFabric},
                {"{liteloader}", context.liteloader},
                {"{user}", context.user},
                {"{uuid}", context.uuid},
                {"{login}", context.login},
        };
        std::string out(text);
        for (const Entry& entry : entries) {
            out = replaceTag(out, entry.token, entry.value);
        }
        return replaceVariables(out, context.variables);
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

    std::vector<Item> preview(const Instances::Entry& entry) {
        const blb::instance::instance_settings& settings = entry.info.settings;
        const blb::auth::account* account = Accounts::pick(settings.login, settings.auth_server, settings.account);
        std::filesystem::path java = settings.java ? *settings.java : std::filesystem::path();
        Context ctx = forInstance(entry, account, java);
        bool autoJava = !settings.java;
        return {
                {Group::Basic, "{launcher_version}", "", I18n::key("launch.placeholders.desc.launcher_version"),
                 ctx.launcherVersion},
                {Group::Basic, "{launcher_name}", "", I18n::key("launch.placeholders.desc.launcher_name"),
                 ctx.launcherName},
                {Group::Basic, "{path}", "", I18n::key("launch.placeholders.desc.path"), ctx.path, true},
                {Group::Basic, "{path_with_name}", "", I18n::key("launch.placeholders.desc.path_with_name"),
                 ctx.pathWithName, true},
                {Group::Basic, "{path_temp}", "", I18n::key("launch.placeholders.desc.path_temp"), ctx.pathTemp, true},

                {Group::Time, "{date}", "", I18n::key("launch.placeholders.desc.date"), ctx.date},
                {Group::Time, "{time}", "", I18n::key("launch.placeholders.desc.time"), ctx.time},

                {Group::Minecraft, "{java}", "", I18n::key("launch.placeholders.desc.java"), ctx.java, true, autoJava},
                {Group::Minecraft, "{minecraft}", "", I18n::key("launch.placeholders.desc.minecraft"), ctx.minecraft,
                 true},
                {Group::Minecraft, "{verpath}", "{version_path}", I18n::key("launch.placeholders.desc.verpath"),
                 ctx.versionPath, true},
                {Group::Minecraft, "{verindie}", "{version_indie}", I18n::key("launch.placeholders.desc.verindie"),
                 ctx.versionIndie, true},
                {Group::Minecraft, "{name}", "", I18n::key("launch.placeholders.desc.name"), ctx.name},
                {Group::Minecraft, "{version}", "", I18n::key("launch.placeholders.desc.version"), ctx.version},
                {Group::Minecraft, "{forge}", "", I18n::key("launch.placeholders.desc.forge"), ctx.forge},
                {Group::Minecraft, "{fabric}", "", I18n::key("launch.placeholders.desc.fabric"), ctx.fabric},
                {Group::Minecraft, "{neoforge}", "", I18n::key("launch.placeholders.desc.neoforge"), ctx.neoforge},
                {Group::Minecraft, "{quilt}", "", I18n::key("launch.placeholders.desc.quilt"), ctx.quilt},
                {Group::Minecraft, "{optifine}", "", I18n::key("launch.placeholders.desc.optifine"), ctx.optifine},
                {Group::Minecraft, "{cleanroom}", "", I18n::key("launch.placeholders.desc.cleanroom"), ctx.cleanroom},
                {Group::Minecraft, "{legacy_fabric}", "", I18n::key("launch.placeholders.desc.legacy_fabric"),
                 ctx.legacyFabric},
                {Group::Minecraft, "{liteloader}", "", I18n::key("launch.placeholders.desc.liteloader"),
                 ctx.liteloader},

                {Group::Login, "{user}", "", I18n::key("launch.placeholders.desc.user"), ctx.user},
                {Group::Login, "{uuid}", "", I18n::key("launch.placeholders.desc.uuid"), ctx.uuid},
                {Group::Login, "{login}", "", I18n::key("launch.placeholders.desc.login"), ctx.login},

                {Group::Advanced, "{variable:name}", "{variable:name:default}",
                 I18n::key("launch.placeholders.desc.variable"), std::string(), false, false, true},
        };
    }
}
