#pragma once

#include "app/instances/Instances.h"

#include <core/auth/account.hpp>
#include <core/base/i18n.hpp>

#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace Placeholders {

    enum class Group { Basic, Time, Minecraft, Login, Advanced };

    struct Context {
        std::string launcherVersion;
        std::string launcherName;
        std::string path;
        std::string pathWithName;
        std::string pathTemp;

        std::string date;
        std::string time;

        std::string java;
        std::string minecraft;
        std::string versionPath;
        std::string versionIndie;
        std::string name;
        std::string version;
        std::string forge;
        std::string fabric;
        std::string neoforge;
        std::string quilt;
        std::string optifine;
        std::string cleanroom;
        std::string legacyFabric;
        std::string liteloader;

        std::string user;
        std::string uuid;
        std::string login;

        std::map<std::string, std::string, std::less<>> variables;
    };

    struct Item {
        Group group = Group::Basic;
        const char* tag = "";
        const char* alias = "";
        I18n::key_id description;
        std::string value;
        bool isPath = false;
        bool resolvedOnLaunch = false;
        bool isVariable = false;
    };

    struct DisplayValue {
        std::string text;
        bool muted = false;
    };

    std::string folderPath(const std::filesystem::path& path);
    std::string filePath(const std::filesystem::path& path);

    void stampNow(Context& context);
    void setJava(Context& context, const std::filesystem::path& executable);
    void setAccount(Context& context, const b_launcher_base::auth::account* account);

    Context forInstance(const Instances::Entry& entry, const b_launcher_base::auth::account* account = nullptr,
                        const std::filesystem::path& javaExecutable = std::filesystem::path());

    // Single-pass replacement: expands known tags and {variable:name[:default]} without re-scanning
    // substituted values, skips ${...} tokens, preserves unknown tags, and performs no shell escaping.
    std::string replace(std::string_view text, const Context& context);

    I18n::key_id groupTitle(Group group);
    std::string displayTag(const Item& item);
    DisplayValue displayValue(const Item& item);
    std::vector<Item> preview(const Instances::Entry& entry);
}
