#include "app/launch/Placeholders.h"
#include "app/accounts/Accounts.h"
#include "app/system/About.h"
#include "app/system/Config.h"
#include "app/system/Platform.h"

#include <core/base/fs.hpp>
#include <core/base/strings.hpp>
#include <core/meta/game_layout.hpp>

#include <system_error>

namespace Placeholders {

    namespace blb = b_launcher_base;

    namespace {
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
