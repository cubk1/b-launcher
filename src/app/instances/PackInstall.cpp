#include "app/instances/PackInstall.h"

#include "app/instances/Installer.h"
#include "app/instances/Instances.h"
#include "app/instances/ModpackSetup.h"
#include "app/system/Config.h"
#include "app/system/Customization.h"
#include "app/system/Notices.h"

#include <core/base/i18n.hpp>
#include <core/base/json.hpp>
#include <core/base/platform.hpp>
#include <core/base/strings.hpp>
#include <core/modpack/modpack.hpp>

#include <filesystem>
#include <optional>
#include <string>

namespace PackInstall {

    namespace blb = b_launcher_base;

    namespace {
        bool started = false;
        bool chosen = false;

        const Instances::Entry* named(const std::string& name) {
            for (const Instances::Entry& entry : Instances::list()) {
                if (entry.info.id == name) {
                    return &entry;
                }
            }
            return nullptr;
        }

        void install(const std::string& name) {
            std::filesystem::path folder = blb::launcher_data_directory() / "customize";
            std::filesystem::path packName = blb::path_from_utf8(Customization::modpack()).filename();
            if (packName.empty()) {
                Notices::add(Notices::Kind::Failed,
                             I18n::trf("instances.pack_install.missing_modpack", Customization::modpack()), 5000);
                return;
            }
            std::filesystem::path file = folder / packName;
            if (!Customization::extract(Customization::modpack(), file)) {
                Notices::add(Notices::Kind::Failed,
                             I18n::trf("instances.pack_install.missing_modpack", Customization::modpack()), 5000);
                return;
            }
            auto manifest = blb::modpack::read_modpack(file);
            if (!manifest) {
                Notices::add(Notices::Kind::Failed,
                             std::string(I18n::tr("instances.pack_install.unrecognized_modpack")), 5000);
                return;
            }
            ModpackSetup setup = ModpackSetup::fromFile(file, *manifest);
            const Instances::Source* source = Instances::installSource(std::string());
            if (source == nullptr) {
                Notices::add(Notices::Kind::Failed, std::string(I18n::tr("instances.pack_install.no_game_folder")),
                             5000);
                return;
            }
            std::string problem = setup.pack.multimc ? Instances::checkId(source->key, name)
                                                     : Instances::checkInstallId(source->key, name);
            std::string id = problem.empty() ? name : Instances::freeId(source->key, name);
            Installer::startModpack(source->key, setup.pack, id);
            Config::data()["packModpackDone"] = true;
            Config::save();
            Notices::add(Notices::Kind::Info, I18n::trf("instances.pack_install.installing", id), 4000);
        }
    }

    void poll() {
        if (!Customization::active() || Instances::loading()) {
            return;
        }
        std::string name = Customization::modpackInstance();
        if (name.empty()) {
            return;
        }
        if (Customization::singleInstance() && !chosen) {
            if (const Instances::Entry* entry = named(name)) {
                if (Instances::selected() != entry->key) {
                    Instances::select(entry->key);
                }
                chosen = true;
            }
        }
        if (started || Customization::modpack().empty()) {
            return;
        }
        if (blb::json_bool(Config::data(), "packModpackDone") || named(name) != nullptr) {
            started = true;
            return;
        }
        if (Installer::running()) {
            return;
        }
        started = true;
        install(name);
    }
}
