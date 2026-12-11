#include "app/system/Features.h"

#include "app/system/Config.h"
#include "app/system/Customization.h"

#include <core/base/i18n.hpp>

#include <algorithm>

namespace Features {

    namespace {
        bool showing = false;

        const std::vector<Info>& table() {
            static const std::vector<Info> list = {
                    {NEW_INSTANCE, "newInstance", I18n::trKey("system.features.new_instance").data(), GROUP_PAGES},
                    {DOWNLOADS, "downloads", I18n::trKey("system.features.downloads").data(), GROUP_PAGES},
                    {TRANSFERS, "transfers", I18n::trKey("system.features.transfers").data(), GROUP_PAGES},
                    {ACCOUNTS, "accounts", I18n::trKey("system.features.accounts").data(), GROUP_PAGES},
                    {MULTIPLAYER, "multiplayer", I18n::trKey("system.features.multiplayer").data(), GROUP_PAGES},
                    {VERSIONS, "versions", I18n::trKey("system.features.versions").data(), GROUP_PAGES},
                    {INSTANCE_EDIT, "instanceEdit", I18n::trKey("system.features.instance_edit").data(), GROUP_ACTIONS},
                    {INSTANCE_DELETE, "instanceDelete", I18n::trKey("system.features.instance_delete").data(),
                     GROUP_ACTIONS},
                    {MOD_UPDATES, "modUpdates", I18n::trKey("system.features.mod_updates").data(), GROUP_ACTIONS},
                    {TOOLBOX, "toolbox", I18n::trKey("system.features.toolbox").data(), GROUP_ACTIONS},
                    {JAVA, "java", I18n::trKey("system.features.java").data(), GROUP_ACTIONS},
                    {UPDATE_CHECK, "updateCheck", I18n::trKey("system.features.update_check").data(), GROUP_ACTIONS},
                    {THEMES, "themes", I18n::trKey("system.features.themes").data(), GROUP_ACTIONS},
                    {SERVER_BUILD, "serverBuild", I18n::trKey("system.features.server_build").data(), GROUP_ACTIONS},
                    {SECTION_LAUNCH, "section.launch", I18n::trKey("system.features.section_launch").data(),
                     GROUP_SETTINGS},
                    {SECTION_OPTIONS, "section.options", I18n::trKey("system.features.section_options").data(),
                     GROUP_SETTINGS},
                    {SECTION_KEYS, "section.keys", I18n::trKey("system.features.section_keys").data(), GROUP_SETTINGS},
                    {SECTION_PATCH, "section.patch", I18n::trKey("system.features.section_patch").data(),
                     GROUP_SETTINGS},
                    {SECTION_FOLDERS, "section.folders", I18n::trKey("system.features.section_folders").data(),
                     GROUP_SETTINGS},
                    {SECTION_LOOK, "section.look", I18n::trKey("system.features.section_look").data(), GROUP_SETTINGS},
                    {SECTION_WINDOW, "section.window", I18n::trKey("system.features.section_window").data(),
                     GROUP_SETTINGS},
                    {SECTION_HOME, "section.home", I18n::trKey("system.features.section_home").data(), GROUP_SETTINGS},
                    {SECTION_NETWORK, "section.network", I18n::trKey("system.features.section_network").data(),
                     GROUP_SETTINGS},
                    {SECTION_RESET, "section.reset", I18n::trKey("system.features.section_reset").data(),
                     GROUP_SETTINGS},
            };
            return list;
        }

        const char* keyOf(Feature feature) {
            for (const Info& info : table()) {
                if (info.id == feature) {
                    return info.key;
                }
            }
            return "";
        }

        bool listed(const nlohmann::json& list, const std::string& key) {
            return list.is_array() && std::any_of(list.begin(), list.end(), [&](const nlohmann::json& item) {
                       return item.is_string() && item.get<std::string>() == key;
                   });
        }

        bool packHides(Feature feature) {
            std::vector<std::string> hidden = Customization::hiddenFeatures();
            return std::find(hidden.begin(), hidden.end(), keyOf(feature)) != hidden.end();
        }

        bool userHides(Feature feature) {
            const nlohmann::json& doc = Config::data();
            auto it = doc.find("hiddenFeatures");
            if (it != doc.end() && it->is_array()) {
                return listed(*it, keyOf(feature));
            }
            return packHides(feature) && !Customization::featuresLocked();
        }
    }

    const std::vector<Info>& all() {
        return table();
    }

    bool locked(Feature feature) {
        return Customization::featuresLocked() && packHides(feature);
    }

    bool hidden(Feature feature) {
        return locked(feature) || userHides(feature);
    }

    bool enabled(Feature feature) {
        if (locked(feature)) {
            return false;
        }
        return showing || !userHides(feature);
    }

    void setHidden(Feature feature, bool hide) {
        if (locked(feature)) {
            return;
        }
        nlohmann::json list = nlohmann::json::array();
        for (const Info& info : table()) {
            bool now = info.id == feature ? hide : userHides(info.id);
            if (now) {
                list.push_back(info.key);
            }
        }
        Config::data()["hiddenFeatures"] = list;
        Config::save();
    }

    bool revealed() {
        return showing;
    }

    void toggleReveal() {
        showing = !showing;
    }

    bool anyHidden() {
        for (const Info& info : table()) {
            if (hidden(info.id)) {
                return true;
            }
        }
        return false;
    }
}
