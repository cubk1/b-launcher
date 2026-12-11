#pragma once

#include <nlohmann/json.hpp>

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace b_launcher_base {
    class zip_writer;
}

namespace Customization {

    struct Server {
        std::string name;
        std::string address;
        std::string icon;
    };

    struct Login {
        std::string type;
        std::string server;
    };

    struct Link {
        std::string label;
        std::string url;
    };

    void load();
    void apply();
    std::optional<int> command();
    bool active();
    const std::string& by();
    const std::string& version();
    std::optional<std::string> read(const std::string& path);
    bool extract(const std::string& path, const std::filesystem::path& target);
    std::vector<std::string> files(const std::string& prefix);

    bool themeLocked();

    std::string windowTitle();
    std::string brandTitle();
    std::string iconImage();

    bool homepageLocked();
    std::string announcement();
    const std::vector<Link>& links();

    const std::vector<Server>& servers();
    std::string autoJoin();

    const std::vector<Login>& logins();
    bool loginAllowed(const std::string& type, const std::string& server);

    std::string modpack();
    std::string modpackInstance();
    bool singleInstance();

    std::vector<std::string> hiddenFeatures();
    bool featuresLocked();

    void enforceLocked(nlohmann::json& doc);

    bool updatesDisabled();

    const char* programExtension();
    bool writeProgram(const std::filesystem::path& pack, const std::filesystem::path& output, const std::string& ico,
                      std::string& error);
    bool addProgram(b_launcher_base::zip_writer& zip, const std::string& prefix, const std::string& name,
                    const std::filesystem::path& pack, const std::string& ico, std::string& error);
}
