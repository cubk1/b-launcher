#include "app/system/Customization.h"
#include "app/system/Config.h"

#include <core/base/fs.hpp>
#include <core/base/hash.hpp>
#include <core/base/i18n.hpp>
#include <core/base/platform.hpp>
#include <core/base/process.hpp>
#include <core/base/strings.hpp>
#include <core/base/zip.hpp>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#elif defined(__APPLE__)
#include <crt_externs.h>
#include <mach-o/dyld.h>
#endif

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <string>

namespace Customization {

    namespace blb = b_launcher_base;

    namespace {
        constexpr char MAGIC[8] = {'B', 'L', 'B', 'P', 'A', 'C', 'K', '1'};
        constexpr size_t TRAILER = 8 + 8 + 8 + 32;

        struct Setting {
            nlohmann::json value;
            bool locked = false;
        };

        struct State {
            bool active = false;
            std::unique_ptr<blb::zip_reader> zip;
            std::vector<std::string> names;
            std::vector<std::string> problems;
            std::string by;
            std::string version;
            std::string theme;
            bool themeLocked = false;
            std::string windowTitle;
            std::string brandTitle;
            std::string logo;
            std::string icon;
            std::string iconImage;
            std::string homepageType;
            std::string homepageValue;
            bool homepageLocked = false;
            std::string announcement;
            std::vector<Link> links;
            std::vector<Server> servers;
            std::string autoJoin;
            std::vector<Login> logins;
            std::string modpack;
            std::string modpackInstance;
            bool singleInstance = false;
            std::vector<std::string> hidden;
            bool featuresLocked = false;
            std::map<std::string, Setting> settings;
            bool updatesDisabled = false;
        };

        State state;

        std::filesystem::path selfPath() {
#if defined(_WIN32)
            wchar_t buffer[MAX_PATH * 4];
            DWORD length = GetModuleFileNameW(nullptr, buffer, (DWORD) (sizeof(buffer) / sizeof(buffer[0])));
            return length == 0 ? std::filesystem::path() : std::filesystem::path(std::wstring(buffer, length));
#elif defined(__APPLE__)
            uint32_t size = 0;
            _NSGetExecutablePath(nullptr, &size);
            std::string buffer(size, '\0');
            if (_NSGetExecutablePath(buffer.data(), &size) != 0) {
                return {};
            }
            return std::filesystem::path(buffer.c_str());
#else
            std::error_code error;
            return std::filesystem::read_symlink("/proc/self/exe", error);
#endif
        }

        std::uint64_t readU64(const unsigned char* data) {
            std::uint64_t value = 0;
            for (int i = 7; i >= 0; i--) {
                value = (value << 8) | data[i];
            }
            return value;
        }

#if !defined(__APPLE__)
        void writeU64(std::string& out, std::uint64_t value) {
            for (int i = 0; i < 8; i++) {
                out.push_back((char) ((value >> (i * 8)) & 0xFF));
            }
        }
#endif

        struct BinaryFile {
            std::FILE* handle = nullptr;

            BinaryFile(const std::filesystem::path& path, const char* mode) {
#if defined(_WIN32)
                wchar_t wideMode[8] = {};
                for (size_t i = 0; i + 1 < std::size(wideMode) && mode[i] != '\0'; i++) {
                    wideMode[i] = (wchar_t) (unsigned char) mode[i];
                }
                handle = _wfopen(path.c_str(), wideMode);
#else
                handle = std::fopen(path.c_str(), mode);
#endif
            }
            ~BinaryFile() { close(); }
            BinaryFile(const BinaryFile&) = delete;
            BinaryFile& operator=(const BinaryFile&) = delete;

            explicit operator bool() const { return handle != nullptr; }

            bool seek(std::uint64_t offset, int origin = SEEK_SET) {
                if (handle == nullptr) {
                    return false;
                }
#if defined(_WIN32)
                return _fseeki64(handle, (long long) offset, origin) == 0;
#else
                return fseeko(handle, (off_t) offset, origin) == 0;
#endif
            }

            std::uint64_t tell() const {
                if (handle == nullptr) {
                    return 0;
                }
#if defined(_WIN32)
                long long pos = _ftelli64(handle);
#else
                off_t pos = ftello(handle);
#endif
                return pos > 0 ? (std::uint64_t) pos : 0;
            }

            size_t read(void* dst, size_t count) {
                return handle != nullptr ? std::fread(dst, 1, count, handle) : 0;
            }

            bool write(const void* src, size_t count) {
                return handle != nullptr && std::fwrite(src, 1, count, handle) == count;
            }

            bool close() {
                if (handle == nullptr) {
                    return true;
                }
                int rc = std::fclose(handle);
                handle = nullptr;
                return rc == 0;
            }
        };

        bool trailerOf(const std::filesystem::path& file, std::uint64_t& offset, std::uint64_t& length,
                       std::string* digest) {
            BinaryFile in(file, "rb");
            if (!in || !in.seek(0, SEEK_END)) {
                return false;
            }
            std::uint64_t size = in.tell();
            if (size < TRAILER) {
                return false;
            }
            unsigned char tail[TRAILER];
            if (!in.seek(size - TRAILER) || in.read(tail, TRAILER) != TRAILER || std::memcmp(tail, MAGIC, 8) != 0) {
                return false;
            }
            offset = readU64(tail + 8);
            length = readU64(tail + 16);
            if (length == 0 || length > size - TRAILER || offset != size - TRAILER - length) {
                return false;
            }
            if (digest != nullptr) {
                digest->assign((const char*) tail + 24, 32);
            }
            return true;
        }

        bool verifyAppended(const std::filesystem::path& exe, std::uint64_t offset, std::uint64_t length,
                            const std::string& digest) {
            if (length > ((std::uint64_t) 256 << 20)) {
                return false;
            }
            BinaryFile in(exe, "rb");
            if (!in || !in.seek(offset)) {
                return false;
            }
            blb::sha256 hasher;
            char buffer[64 * 1024];
            std::uint64_t left = length;
            while (left > 0) {
                size_t chunk = (size_t) std::min<std::uint64_t>(left, sizeof(buffer));
                if (in.read(buffer, chunk) != chunk) {
                    return false;
                }
                hasher.update(buffer, chunk);
                left -= chunk;
            }
            blb::sha256_digest sum = hasher.finish();
            if (std::memcmp(sum.data(), digest.data(), 32) != 0) {
                state.problems.emplace_back(I18n::tr("system.customization.checksum_failed"));
                return false;
            }
            return true;
        }

        std::optional<std::string> appended(const std::filesystem::path& exe, std::uint64_t offset,
                                            std::uint64_t length) {
            if (length > ((std::uint64_t) 256 << 20)) {
                return std::nullopt;
            }
            BinaryFile in(exe, "rb");
            if (!in || !in.seek(offset)) {
                return std::nullopt;
            }
            std::string bytes((size_t) length, '\0');
            if (in.read(bytes.data(), (size_t) length) != (size_t) length) {
                return std::nullopt;
            }
            return bytes;
        }

        std::string text(const nlohmann::json& doc, const char* key) {
            auto it = doc.find(key);
            return it != doc.end() && it->is_string() ? it->get<std::string>() : std::string();
        }

        bool flag(const nlohmann::json& doc, const char* key) {
            auto it = doc.find(key);
            return it != doc.end() && it->is_boolean() && it->get<bool>();
        }

        void parse(const nlohmann::json& doc) {
            state.by = text(doc, "by");
            state.version = text(doc, "version");
            auto theme = doc.find("theme");
            if (theme != doc.end() && theme->is_string()) {
                state.theme = theme->get<std::string>();
            } else if (theme != doc.end() && theme->is_object()) {
                state.theme = text(*theme, "id");
                state.themeLocked = flag(*theme, "lock");
            }
            auto branding = doc.find("branding");
            if (branding != doc.end() && branding->is_object()) {
                state.windowTitle = text(*branding, "windowTitle");
                state.brandTitle = text(*branding, "brandTitle");
                state.logo = text(*branding, "logo");
                state.icon = text(*branding, "icon");
                state.iconImage = text(*branding, "iconImage");
            }
            auto home = doc.find("homepage");
            if (home != doc.end() && home->is_object()) {
                state.homepageType = text(*home, "type");
                state.homepageValue = text(*home, "value");
                state.homepageLocked = flag(*home, "lock");
                state.announcement = text(*home, "announcement");
                auto links = home->find("links");
                if (links != home->end() && links->is_array()) {
                    for (const nlohmann::json& link : *links) {
                        if (link.is_object() && !text(link, "url").empty()) {
                            state.links.push_back({text(link, "label"), text(link, "url")});
                        }
                    }
                }
            }
            auto servers = doc.find("servers");
            if (servers != doc.end() && servers->is_array()) {
                for (const nlohmann::json& server : *servers) {
                    if (server.is_object() && !text(server, "address").empty()) {
                        state.servers.push_back({text(server, "name"), text(server, "address"), text(server, "icon")});
                    }
                }
            }
            state.autoJoin = text(doc, "autoJoin");
            auto logins = doc.find("logins");
            if (logins != doc.end() && logins->is_array()) {
                for (const nlohmann::json& login : *logins) {
                    if (login.is_string()) {
                        state.logins.push_back({login.get<std::string>(), std::string()});
                    } else if (login.is_object() && !text(login, "type").empty()) {
                        state.logins.push_back({text(login, "type"), text(login, "server")});
                    }
                }
            }
            auto modpack = doc.find("modpack");
            if (modpack != doc.end() && modpack->is_object()) {
                state.modpack = text(*modpack, "source");
                state.modpackInstance = text(*modpack, "instance");
                state.singleInstance = flag(*modpack, "single");
            }
            auto features = doc.find("features");
            if (features != doc.end() && features->is_object()) {
                auto hidden = features->find("hidden");
                if (hidden != features->end() && hidden->is_array()) {
                    for (const nlohmann::json& item : *hidden) {
                        if (item.is_string()) {
                            state.hidden.push_back(item.get<std::string>());
                        }
                    }
                }
                state.featuresLocked = flag(*features, "lock");
            }
            auto settings = doc.find("settings");
            if (settings != doc.end() && settings->is_object()) {
                for (auto entry = settings->begin(); entry != settings->end(); ++entry) {
                    Setting setting;
                    if (entry.value().is_object() && entry.value().contains("value")) {
                        setting.value = entry.value()["value"];
                        setting.locked = flag(entry.value(), "lock");
                    } else {
                        setting.value = entry.value();
                    }
                    state.settings[entry.key()] = std::move(setting);
                }
            }
            auto updates = doc.find("updates");
            state.updatesDisabled = updates != doc.end() && updates->is_boolean() && !updates->get<bool>();
        }

        bool adopt(blb::zip_reader zip) {
            auto config = zip.read("customize.json");
            if (!config) {
                state.problems.emplace_back(I18n::tr("system.customization.missing_manifest"));
                return false;
            }
            nlohmann::json doc = nlohmann::json::parse(*config, nullptr, false, true);
            if (!doc.is_object()) {
                state.problems.emplace_back(I18n::tr("system.customization.invalid_manifest"));
                return false;
            }
            auto entries = zip.entries();
            if (entries) {
                for (const blb::zip_entry& entry : *entries) {
                    if (!entry.directory && blb::fs::safe_relative(entry.name)) {
                        state.names.push_back(entry.name);
                    }
                }
            }
            state.zip = std::make_unique<blb::zip_reader>(std::move(zip));
            state.active = true;
            parse(doc);
            return true;
        }

        bool openFile(const std::filesystem::path& file) {
            auto zip = blb::zip_reader::open(file);
            if (!zip) {
                state.problems.emplace_back(I18n::tr("system.customization.open_failed"));
                return false;
            }
            return adopt(std::move(*zip));
        }

        bool openAppended(const std::filesystem::path& exe) {
            std::uint64_t offset = 0;
            std::uint64_t length = 0;
            std::string digest;
            if (!trailerOf(exe, offset, length, &digest) || !verifyAppended(exe, offset, length, digest)) {
                return false;
            }
            if (auto zip = blb::zip_reader::open(exe)) {
                return adopt(std::move(*zip));
            }
            std::optional<std::string> bytes = appended(exe, offset, length);
            if (!bytes) {
                return false;
            }
            auto zip = blb::zip_reader::open_memory(std::move(*bytes));
            if (!zip) {
                state.problems.emplace_back(I18n::tr("system.customization.open_failed"));
                return false;
            }
            return adopt(std::move(*zip));
        }

        std::filesystem::path besideFile(const std::filesystem::path& exe) {
#if defined(__APPLE__)
            std::filesystem::path folder = exe.parent_path();
            if (folder.filename() == "MacOS") {
                return folder.parent_path() / "Resources" / "customize.blbpack";
            }
#endif
            return exe.parent_path() / "customize.blbpack";
        }

        std::filesystem::path tempFile(const std::string& suffix) {
            std::error_code ec;
            return std::filesystem::temp_directory_path(ec) / ("blbpack-" + blb::random_bytes_hex(6) + suffix);
        }

        bool collect(const std::filesystem::path& source, std::filesystem::path& pack, bool& temporary,
                     std::string& error) {
            std::error_code ec;
            temporary = false;
            pack = source;
            if (std::filesystem::is_directory(source, ec)) {
                std::filesystem::path temp = tempFile(".zip");
                auto writer = blb::zip_writer::create(temp);
                if (!writer) {
                    error = I18n::tr("system.customization.create_temp_failed");
                    return false;
                }
                for (std::filesystem::recursive_directory_iterator it(source, ec), end; !ec && it != end;
                     it.increment(ec)) {
                    if (!it->is_regular_file(ec)) {
                        continue;
                    }
                    std::string name = blb::path_to_utf8(std::filesystem::relative(it->path(), source, ec));
                    std::replace(name.begin(), name.end(), '\\', '/');
                    if (!writer->add_file(name, it->path())) {
                        error = I18n::trf("system.customization.pack_entry_failed", name);
                        return false;
                    }
                }
                if (!writer->close()) {
                    error = I18n::tr("system.customization.write_pack_failed");
                    std::filesystem::remove(temp, ec);
                    return false;
                }
                pack = temp;
                temporary = true;
            }
            auto zip = blb::zip_reader::open(pack);
            if (!zip || !zip->contains("customize.json")) {
                error = I18n::tr("system.customization.missing_manifest");
                if (temporary) {
                    std::filesystem::remove(pack, ec);
                }
                return false;
            }
            return true;
        }

#if !defined(__APPLE__)
        bool copyBytes(BinaryFile& in, BinaryFile& out, std::uint64_t count, blb::sha256* sum) {
            std::string buffer(1 << 20, '\0');
            while (count > 0) {
                size_t chunk = (size_t) std::min<std::uint64_t>(count, buffer.size());
                if (in.read(buffer.data(), chunk) != chunk) {
                    return false;
                }
                if (sum != nullptr) {
                    sum->update(buffer.data(), chunk);
                }
                if (!out.write(buffer.data(), chunk)) {
                    return false;
                }
                count -= (std::uint64_t) chunk;
            }
            return true;
        }
#endif

#if defined(_WIN32)
        bool upxPacked(const std::filesystem::path& exe) {
            BinaryFile in(exe, "rb");
            std::string head(4096, '\0');
            head.resize(in.read(head.data(), head.size()));
            return head.find("UPX!") != std::string::npos;
        }

#pragma pack(push, 2)
        struct IconEntry {
            BYTE width;
            BYTE height;
            BYTE colors;
            BYTE reserved;
            WORD planes;
            WORD bits;
            DWORD size;
            DWORD offset;
        };
        struct GroupEntry {
            BYTE width;
            BYTE height;
            BYTE colors;
            BYTE reserved;
            WORD planes;
            WORD bits;
            DWORD size;
            WORD id;
        };
#pragma pack(pop)

        struct GroupName {
            std::wstring text;
            WORD id = 0;
            WORD language = 0;
            bool found = false;
        };

        bool replaceIcon(const std::filesystem::path& exe, const std::string& ico, std::string& error) {
            if (ico.size() < 6 + sizeof(IconEntry)) {
                error = I18n::tr("system.customization.invalid_icon");
                return false;
            }
            WORD count = *(const WORD*) (ico.data() + 4);
            if (count == 0 || ico.size() < 6 + count * sizeof(IconEntry)) {
                error = I18n::tr("system.customization.invalid_icon");
                return false;
            }
            GroupName group;
            HMODULE module = LoadLibraryExW(exe.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
            if (module != nullptr) {
                EnumResourceNamesW(
                        module, MAKEINTRESOURCEW(14),
                        [](HMODULE, LPCWSTR, LPWSTR name, LONG_PTR param) -> BOOL {
                            auto* out = (GroupName*) param;
                            if (IS_INTRESOURCE(name)) {
                                out->id = (WORD) (ULONG_PTR) name;
                            } else {
                                out->text = name;
                            }
                            out->found = true;
                            return FALSE;
                        },
                        (LONG_PTR) &group);
                if (group.found) {
                    LPCWSTR name = group.text.empty() ? MAKEINTRESOURCEW(group.id) : group.text.c_str();
                    EnumResourceLanguagesW(
                            module, MAKEINTRESOURCEW(14), name,
                            [](HMODULE, LPCWSTR, LPCWSTR, WORD language, LONG_PTR param) -> BOOL {
                                ((GroupName*) param)->language = language;
                                return FALSE;
                            },
                            (LONG_PTR) &group);
                }
                FreeLibrary(module);
            }
            if (!group.found) {
                group.id = 1;
                group.language = MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL);
            }
            HANDLE update = BeginUpdateResourceW(exe.c_str(), FALSE);
            if (update == nullptr) {
                error = I18n::tr("system.customization.update_icon_failed");
                return false;
            }
            const IconEntry* entries = (const IconEntry*) (ico.data() + 6);
            std::string directory(6 + count * sizeof(GroupEntry), '\0');
            std::memcpy(directory.data(), ico.data(), 6);
            for (WORD i = 0; i < count; i++) {
                const IconEntry& entry = entries[i];
                if ((size_t) entry.offset + entry.size > ico.size()) {
                    EndUpdateResourceW(update, TRUE);
                    error = I18n::tr("system.customization.invalid_icon");
                    return false;
                }
                WORD id = (WORD) (200 + i);
                if (!UpdateResourceW(update, MAKEINTRESOURCEW(3), MAKEINTRESOURCEW(id), group.language,
                                     (LPVOID) (ico.data() + entry.offset), entry.size)) {
                    EndUpdateResourceW(update, TRUE);
                    error = I18n::tr("system.customization.update_icon_failed");
                    return false;
                }
                GroupEntry out = {entry.width,  entry.height, entry.colors, entry.reserved,
                                  entry.planes, entry.bits,   entry.size,   id};
                std::memcpy(directory.data() + 6 + i * sizeof(GroupEntry), &out, sizeof(out));
            }
            LPCWSTR name = group.text.empty() ? MAKEINTRESOURCEW(group.id) : group.text.c_str();
            if (!UpdateResourceW(update, MAKEINTRESOURCEW(14), name, group.language, directory.data(),
                                 (DWORD) directory.size())) {
                EndUpdateResourceW(update, TRUE);
                error = I18n::tr("system.customization.update_icon_failed");
                return false;
            }
            if (!EndUpdateResourceW(update, FALSE)) {
                error = I18n::tr("system.customization.update_icon_failed");
                return false;
            }
            return true;
        }
#endif

#if !defined(__APPLE__)
        bool copyProgram(const std::filesystem::path& output, const std::string& ico, std::string& error) {
            std::filesystem::path exe = selfPath();
            std::error_code ec;
            std::uint64_t size = (std::uint64_t) std::filesystem::file_size(exe, ec);
            if (ec) {
                error = I18n::tr("system.customization.read_launcher_failed");
                return false;
            }
            std::uint64_t offset = 0;
            std::uint64_t length = 0;
            if (trailerOf(exe, offset, length, nullptr)) {
                size = offset;
            }
            {
                BinaryFile in(exe, "rb");
                BinaryFile out(output, "wb");
                if (!in || !out || !copyBytes(in, out, size, nullptr) || !out.close()) {
                    error = I18n::trf("common.write_file_failed", blb::path_to_utf8(output));
                    return false;
                }
            }
#if defined(_WIN32)
            if (!ico.empty() && !upxPacked(exe) && !replaceIcon(output, ico, error)) {
                return false;
            }
#else
            (void) ico;
            (void) blb::fs::set_executable(output);
#endif
            return true;
        }
#endif

        int makePack(const std::filesystem::path& source, const std::filesystem::path& output, std::string& error) {
            std::filesystem::path pack;
            bool temporary = false;
            if (!collect(source, pack, temporary, error)) {
                return 1;
            }
            std::string ico;
            if (auto zip = blb::zip_reader::open(pack)) {
                auto config = zip->read("customize.json");
                nlohmann::json doc = config ? nlohmann::json::parse(*config, nullptr, false, true) : nlohmann::json();
                auto branding = doc.is_object() ? doc.find("branding") : doc.end();
                if (doc.is_object() && branding != doc.end() && branding->is_object()) {
                    std::string iconPath = text(*branding, "icon");
                    if (!iconPath.empty() && blb::fs::safe_relative(iconPath)) {
                        if (auto data = zip->read(iconPath)) {
                            ico = std::move(*data);
                        }
                    }
                }
            }
            bool ok = writeProgram(pack, output, ico, error);
            if (temporary) {
                std::error_code ec;
                std::filesystem::remove(pack, ec);
            }
            return ok ? 0 : 1;
        }
    }

    void load() {
        if (state.active || !state.problems.empty()) {
            return;
        }
        std::filesystem::path exe = selfPath();
        if (exe.empty()) {
            return;
        }
        std::uint64_t offset = 0;
        std::uint64_t length = 0;
        if (trailerOf(exe, offset, length, nullptr) && openAppended(exe)) {
            return;
        }
        std::filesystem::path beside = besideFile(exe);
        std::error_code ec;
        if (std::filesystem::is_regular_file(beside, ec)) {
            openFile(beside);
        }
    }

    void apply() {
        if (!state.active) {
            return;
        }
        nlohmann::json& doc = Config::data();
        bool changed = false;
        auto put = [&](const std::string& key, const nlohmann::json& value, bool force) {
            if ((force || !doc.contains(key)) && doc[key] != value) {
                doc[key] = value;
                changed = true;
            }
        };
        for (const auto& [key, setting] : state.settings) {
            put(key, setting.value, setting.locked);
        }
        if (!state.theme.empty()) {
            put("theme", state.theme, state.themeLocked);
        }
        std::error_code ec;
        std::filesystem::path folder = blb::launcher_data_directory() / "customize";
        auto extract = [&](const std::string& name, const std::string& target) -> std::string {
            std::optional<std::string> data = read(name);
            if (!data) {
                state.problems.push_back(I18n::trf("system.customization.missing_asset", name));
                return {};
            }
            std::filesystem::create_directories(folder, ec);
            std::filesystem::path file = folder / blb::path_from_utf8(target);
            return blb::fs::write_file(file, *data) ? blb::path_to_utf8(file) : std::string();
        };
        if (!state.logo.empty()) {
            std::string ext = blb::path_to_utf8(blb::path_from_utf8(state.logo).extension());
            std::string file = extract(state.logo, "logo" + ext);
            if (!file.empty()) {
                put("logoPath", file, false);
            }
        }
        if (state.homepageType == "file" && !state.homepageValue.empty()) {
            std::string file = extract(state.homepageValue, "home.xaml");
            if (!file.empty()) {
                put("homepage", "file", state.homepageLocked);
                put("homepageFile", file, state.homepageLocked);
            }
        } else if (state.homepageType == "url" && !state.homepageValue.empty()) {
            put("homepage", "url", state.homepageLocked);
            put("homepageUrl", state.homepageValue, state.homepageLocked);
        } else if (state.homepageType == "preset" && !state.homepageValue.empty()) {
            put("homepage", "preset", state.homepageLocked);
            put("homepagePreset", state.homepageValue, state.homepageLocked);
        } else if (state.homepageType == "announcement") {
            put("homepage", "announcement", state.homepageLocked);
        } else if (state.homepageType == "none") {
            put("homepage", "none", state.homepageLocked);
        }
        if (changed) {
            Config::save();
        }
    }

    std::optional<int> command() {
        std::vector<std::string> args;
#if defined(_WIN32)
        int count = 0;
        LPWSTR* list = CommandLineToArgvW(GetCommandLineW(), &count);
        for (int i = 0; list != nullptr && i < count; i++) {
            int size = WideCharToMultiByte(CP_UTF8, 0, list[i], -1, nullptr, 0, nullptr, nullptr);
            std::string arg(size > 0 ? (size_t) size - 1 : 0, '\0');
            WideCharToMultiByte(CP_UTF8, 0, list[i], -1, arg.data(), size, nullptr, nullptr);
            args.push_back(arg);
        }
        if (list != nullptr) {
            LocalFree(list);
        }
#elif defined(__APPLE__)
        int count = *_NSGetArgc();
        char** list = *_NSGetArgv();
        for (int i = 0; i < count; i++) {
            args.push_back(list[i]);
        }
#else
        if (std::FILE* in = std::fopen("/proc/self/cmdline", "rb")) {
            std::string arg;
            int ch = 0;
            while ((ch = std::fgetc(in)) != EOF) {
                if (ch == '\0') {
                    args.push_back(std::move(arg));
                    arg.clear();
                } else {
                    arg.push_back((char) ch);
                }
            }
            if (!arg.empty()) {
                args.push_back(std::move(arg));
            }
            std::fclose(in);
        }
#endif
        auto at = std::find(args.begin(), args.end(), "--make-pack");
        if (at == args.end()) {
            return std::nullopt;
        }
        std::string source = at + 1 != args.end() ? *(at + 1) : std::string();
        auto out = std::find(args.begin(), args.end(), "--out");
        std::string target = out != args.end() && out + 1 != args.end() ? *(out + 1) : std::string();
        std::string error;
        int code = 1;
        if (source.empty() || target.empty()) {
            error = I18n::tr("system.customization.cli_usage");
        } else {
            code = makePack(blb::path_from_utf8(source), blb::path_from_utf8(target), error);
        }
        std::string message = code == 0 ? I18n::trf("system.customization.cli_created", target)
                                        : I18n::trf("system.customization.cli_failed", error);
#if defined(_WIN32)
        bool quiet = std::find(args.begin(), args.end(), "--quiet") != args.end();
        int size = MultiByteToWideChar(CP_UTF8, 0, message.c_str(), -1, nullptr, 0);
        std::wstring wide((size_t) std::max(size, 1), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, message.c_str(), -1, wide.data(), size);
        if (AttachConsole(ATTACH_PARENT_PROCESS)) {
            HANDLE console = GetStdHandle(code == 0 ? STD_OUTPUT_HANDLE : STD_ERROR_HANDLE);
            std::wstring line = L"\n" + std::wstring(wide.c_str()) + L"\n";
            DWORD written = 0;
            WriteConsoleW(console, line.c_str(), (DWORD) line.size(), &written, nullptr);
            FreeConsole();
        } else if (!quiet) {
            MessageBoxW(nullptr, wide.c_str(), L"B Launcher", code == 0 ? MB_ICONINFORMATION : MB_ICONERROR);
        }
#else
        std::fprintf(code == 0 ? stdout : stderr, "%s\n", message.c_str());
#endif
        return code;
    }

    bool active() {
        return state.active;
    }

    const std::string& by() {
        return state.by;
    }

    const std::string& version() {
        return state.version;
    }

    std::optional<std::string> read(const std::string& path) {
        if (!state.active || !blb::fs::safe_relative(path)) {
            return std::nullopt;
        }
        auto data = state.zip->read(path);
        if (!data) {
            return std::nullopt;
        }
        return *data;
    }

    bool extract(const std::string& path, const std::filesystem::path& target) {
        if (!state.active || !blb::fs::safe_relative(path)) {
            return false;
        }
        return (bool) state.zip->extract(path, target);
    }

    std::vector<std::string> files(const std::string& prefix) {
        std::vector<std::string> out;
        for (const std::string& name : state.names) {
            if (name.rfind(prefix, 0) == 0) {
                out.push_back(name);
            }
        }
        return out;
    }

    bool themeLocked() {
        return state.active && state.themeLocked && !state.theme.empty();
    }

    std::string windowTitle() {
        return state.windowTitle;
    }

    std::string brandTitle() {
        return state.brandTitle;
    }

    std::string iconImage() {
        return state.iconImage;
    }

    bool homepageLocked() {
        return state.active && state.homepageLocked;
    }

    std::string announcement() {
        return state.announcement;
    }

    const std::vector<Link>& links() {
        return state.links;
    }

    const std::vector<Server>& servers() {
        return state.servers;
    }

    std::string autoJoin() {
        return state.autoJoin;
    }

    const std::vector<Login>& logins() {
        return state.logins;
    }

    bool loginAllowed(const std::string& type, const std::string& server) {
        if (!state.active || state.logins.empty()) {
            return true;
        }
        for (const Login& login : state.logins) {
            if (login.type != type) {
                continue;
            }
            if (login.server.empty() || server.empty()) {
                return true;
            }
            std::string a = login.server;
            std::string b = server;
            while (!a.empty() && a.back() == '/') {
                a.pop_back();
            }
            while (!b.empty() && b.back() == '/') {
                b.pop_back();
            }
            if (a == b) {
                return true;
            }
        }
        return false;
    }

    std::string modpack() {
        return state.modpack;
    }

    std::string modpackInstance() {
        return state.modpackInstance;
    }

    bool singleInstance() {
        return state.active && state.singleInstance;
    }

    std::vector<std::string> hiddenFeatures() {
        return state.hidden;
    }

    bool featuresLocked() {
        return state.active && state.featuresLocked;
    }

    void enforceLocked(nlohmann::json& doc) {
        if (!state.active || !doc.is_object()) {
            return;
        }
        for (const auto& [key, setting] : state.settings) {
            if (setting.locked) {
                doc[key] = setting.value;
            }
        }
        if (state.themeLocked && !state.theme.empty()) {
            doc["theme"] = state.theme;
        }
    }

    bool updatesDisabled() {
        return state.active && state.updatesDisabled;
    }

    const char* programExtension() {
#if defined(_WIN32)
        return ".exe";
#elif defined(__APPLE__)
        return ".zip";
#else
        return "";
#endif
    }

    bool writeProgram(const std::filesystem::path& pack, const std::filesystem::path& output, const std::string& ico,
                      std::string& error) {
        std::error_code ec;
        std::uint64_t packSize = (std::uint64_t) std::filesystem::file_size(pack, ec);
        if (ec || packSize == 0) {
            error = I18n::tr("system.customization.read_pack_failed");
            return false;
        }
        std::filesystem::path partial = blb::fs::temp_sibling(output);
        auto fail = [&](const std::string& message) {
            if (error.empty()) {
                error = message;
            }
            std::filesystem::remove(partial, ec);
            return false;
        };
#if defined(__APPLE__)
        {
            auto writer = blb::zip_writer::create(partial);
            if (!writer || !addProgram(*writer, std::string(), blb::path_to_utf8(output.stem()), pack, ico, error) ||
                !writer->close()) {
                return fail(I18n::trf("common.write_file_failed", blb::path_to_utf8(output)));
            }
        }
#else
        if (!copyProgram(partial, ico, error)) {
            return fail(I18n::trf("common.write_file_failed", blb::path_to_utf8(output)));
        }
        std::uint64_t base = (std::uint64_t) std::filesystem::file_size(partial, ec);
        blb::sha256 sum;
        {
            BinaryFile in(pack, "rb");
            BinaryFile out(partial, "ab");
            if (!in || !out || !copyBytes(in, out, packSize, &sum)) {
                out.close();
                return fail(I18n::trf("common.write_file_failed", blb::path_to_utf8(output)));
            }
            blb::sha256_digest digest = sum.finish();
            std::string trailer(MAGIC, MAGIC + 8);
            writeU64(trailer, base);
            writeU64(trailer, packSize);
            trailer.append((const char*) digest.data(), digest.size());
            bool wrote = out.write(trailer.data(), trailer.size());
            if (!out.close() || !wrote) {
                return fail(I18n::trf("common.write_file_failed", blb::path_to_utf8(output)));
            }
        }
#endif
        if (!blb::fs::rename_file(partial, output)) {
            return fail(I18n::trf("common.write_file_failed", blb::path_to_utf8(output)));
        }
        return true;
    }

    bool addProgram(blb::zip_writer& zip, const std::string& prefix, const std::string& name,
                    const std::filesystem::path& pack, const std::string& ico, std::string& error) {
        std::error_code ec;
#if defined(__APPLE__)
        (void) ico;
        std::filesystem::path app = selfPath().parent_path().parent_path().parent_path();
        if (app.extension() != ".app") {
            error = I18n::tr("system.customization.app_bundle_not_found");
            return false;
        }
        std::filesystem::path staging = tempFile("");
        std::filesystem::path copy = staging / blb::path_from_utf8(name + ".app");
        std::filesystem::create_directories(staging, ec);
        std::filesystem::copy(app, copy, std::filesystem::copy_options::recursive, ec);
        if (!ec) {
            std::filesystem::copy_file(pack, copy / "Contents" / "Resources" / "customize.blbpack",
                                       std::filesystem::copy_options::overwrite_existing, ec);
        }
        if (ec) {
            std::filesystem::remove_all(staging, ec);
            error = I18n::tr("system.customization.copy_launcher_failed");
            return false;
        }
        blb::process_options sign;
        sign.args = {"codesign", "--force", "--deep", "--sign", "-", blb::path_to_utf8(copy)};
        (void) blb::run_process(sign);
        bool ok = true;
        for (std::filesystem::recursive_directory_iterator it(staging, ec), end; ok && !ec && it != end;
             it.increment(ec)) {
            if (!it->is_regular_file(ec)) {
                continue;
            }
            std::string entry = blb::path_to_utf8(std::filesystem::relative(it->path(), staging, ec));
            auto perms = std::filesystem::status(it->path(), ec).permissions();
            bool executable = (perms & std::filesystem::perms::owner_exec) != std::filesystem::perms::none;
            ok = (bool) zip.add_file(prefix + entry, it->path(), executable);
        }
        std::filesystem::remove_all(staging, ec);
        if (!ok) {
            error = I18n::tr("system.customization.write_launcher_failed");
        }
        return ok;
#else
        std::filesystem::path program = tempFile(programExtension());
        bool ok = copyProgram(program, ico, error);
#if defined(_WIN32)
        ok = ok && (bool) zip.add_file(prefix + name + programExtension(), program);
#else
        ok = ok && (bool) zip.add_file(prefix + name, program, true);
#endif
        ok = ok && (bool) zip.add_file(prefix + "customize.blbpack", pack);
        std::filesystem::remove(program, ec);
        if (!ok && error.empty()) {
            error = I18n::tr("system.customization.write_launcher_failed");
        }
        return ok;
#endif
    }
}
