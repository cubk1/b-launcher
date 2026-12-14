#pragma once

#include <core/base/i18n.hpp>
#include <core/instance/instance_manager.hpp>

#include <array>
#include <filesystem>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Instances {

    namespace blb = b_launcher_base;

    struct Source {
        std::string key;
        std::string label;
        std::filesystem::path root;
        bool exists = false;
        bool custom = false;
        // Kept out of the sidebar list; still listed in the version picker, launched and updated.
        bool hidden = false;
    };

    struct Entry {
        std::string key;
        std::string source;
        blb::instance::instance info;
        bool isolated = false;
        std::filesystem::path gameDirectory;
        uint64_t settingsRevision = 0;
    };

    void init();
    void poll();
    void shutdown();

    bool loading();
    const std::string& activity();
    // What is being done to an instance, such as 正在删除; empty when nothing is.
    std::string activityOf(const std::string& key);
    const std::vector<Source>& sources();
    const Source* source(const std::string& key);
    // Prefer the chosen source, then an existing local source, then the first.
    const Source* installSource(const std::string& preferred);
    const Source* soleSource();
    const std::vector<Entry>& list();
    const Entry* find(const std::string& key);
    bool hasModLoader(const Entry& entry);
    std::string keyOf(const std::string& source, const std::string& id);

    const std::string& selected();
    void select(const std::string& key);
    void arrange(const std::string& source, const std::vector<std::string>& keys);

    struct IsolationOption {
        blb::instance::isolation_mode value;
        const char* label;
    };

    inline constexpr std::array<IsolationOption, 3> ISOLATION_OPTIONS = {{
            {blb::instance::isolation_mode::none, I18n::trKey("instances.isolation.none").data()},
            {blb::instance::isolation_mode::modded, I18n::trKey("instances.isolation.modded").data()},
            {blb::instance::isolation_mode::all, I18n::trKey("instances.isolation.all").data()},
    }};

    blb::instance::isolation_mode isolation();
    void setIsolation(blb::instance::isolation_mode mode);
    bool inheritVanilla();
    void setInheritVanilla(bool on);
    std::vector<std::string> dependents(const std::string& key);
    void refresh();
    void refresh(std::function<void()> done);
    void readLoaders(const std::string& key,
                     std::function<void(blb::result<std::vector<blb::install::loader_info>>)> done);
    void createFolder(const std::string& source);
    std::string addFolder(const std::filesystem::path& folder);
    bool importing();
    void importFolder(const std::filesystem::path& folder);
    void removeFolder(const std::string& source);
    void setHidden(const std::string& source, bool hidden);
    // Moves a game folder up (-1) or down (1) in the sidebar.
    void moveSource(const std::string& source, int delta);

    void editSettings(const std::string& key, const std::function<void(blb::instance::instance_settings&)>& edit);

    using Done = std::function<void(const std::string& error)>;
    void rename(const std::string& key, const std::string& to, Done done = nullptr);
    void duplicate(const std::string& key, const std::string& to, Done done = nullptr);
    void remove(const std::string& key, Done done = nullptr);

    struct Removal {
        bool ok = false;
        bool recycled = false;
        bool needsPermanent = false;
        bool tooLarge = false;
        std::string reason;
    };
    using RemoveDone = std::function<void(const Removal& removal)>;
    // A recycle bin failure is only reported; nothing is deleted permanently.
    void removeToRecycle(const std::string& key, RemoveDone done = nullptr);
    void removePermanent(const std::string& key, Done done = nullptr);

    std::string checkId(const std::string& source, const std::string& id);
    std::string checkInstallId(const std::string& source, const std::string& id);
    std::string freeId(const std::string& source, const std::string& base);

    void notify(const std::string& text, bool error);
}
