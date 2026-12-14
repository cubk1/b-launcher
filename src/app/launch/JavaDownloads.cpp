#include "app/launch/JavaDownloads.h"
#include "app/system/AsyncTasks.h"
#include "app/system/Catalog.h"
#include "app/system/Platform.h"
#include "app/system/Server.h"
#include "app/system/Notices.h"
#include "app/system/Transfers.h"

#include <core/base/cancellation.hpp>
#include <core/base/fs.hpp>
#include <core/base/hash.hpp>
#include <core/base/i18n.hpp>
#include <core/base/platform.hpp>
#include <core/base/progress.hpp>
#include <core/base/strings.hpp>
#include <core/base/zip.hpp>
#include <core/java/java_runtime.hpp>
#include <core/network/download_client.hpp>
#include <core/network/http_client.hpp>

#include <core/base/json.hpp>

#if !defined(_WIN32)
#include <zlib.h>
#endif

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>

namespace JavaDownloads {

    namespace blb = b_launcher_base;

    namespace {
        using Continuation = AsyncTasks::Continuation;

        const std::string LIST_URL = Server::file("jdks.json");
#if !defined(_WIN32)

        const char* systemName() {
#if defined(__APPLE__)
            return "macOS";
#else
            return "linux";
#endif
        }
#endif

        const char* archName() {
            switch (blb::current_platform().arch) {
                case blb::cpu_arch::arm64: return "aarch64";
                case blb::cpu_arch::loongarch64: return "loongarch64";
                case blb::cpu_arch::riscv64: return "riscv64";
                case blb::cpu_arch::x86: return "x86";
                case blb::cpu_arch::arm32: return "arm32";
                default: return "x86_64";
            }
        }
        constexpr float DOWNLOAD_SHARE = 0.85f;

        struct Job {
            std::atomic<float> fraction{0.0f};
            State state = State::Running;
            uint64_t transfer = 0;
            blb::cancellation_source cancelling;
        };

        std::string coverOf(const Package& package) {
            static const std::pair<const char*, const char*> COVERS[] = {
                    {"Alibaba Dragonwell", "alibaba-dragonwell"},
                    {"Amazon Corretto", "amazon-corretto"},
                    {"Azul Zulu Community™", "azul-zulu"},
                    {"BellSoft Liberica JDK", "bellsoft-liberica"},
                    {"Eclipse Temurin", "eclipse-temurin"},
                    {"GraalVM Community Edition", "graalvm-ce"},
                    {"IBM Semeru", "ibm-semeru"},
                    {"JetBrains Runtime", "jetbrains-runtime"},
                    {"Microsoft OpenJDK", "microsoft-openjdk"},
                    {"Oracle GraalVM", "oracle-graalvm"},
                    {"Oracle OpenJDK", "oracle-openjdk"},
                    {"Oracle OpenJDK Early-Access", "oracle-openjdk-ea"},
                    {"Oracle Project Loom Early-Access", "oracle-loom-ea"},
                    {"Oracle Project Valhalla Early-Access", "oracle-valhalla-ea"},
                    {"SAP SapMachine", "sap-sapmachine"},
            };
            std::string name = package.vendor + " " + package.product;
            for (const auto& [label, cover] : COVERS) {
                if (name == label) {
                    return cover;
                }
            }
            return std::string();
        }

        void failed(Job& job) {
            job.state = State::Failed;
            Transfers::finish(job.transfer, Transfers::State::Failed);
        }

        AsyncTasks tasks;
        List current;
        bool started = false;
        std::map<std::string, std::shared_ptr<Job>> jobs;

        void run(AsyncTasks::Work work, std::function<void()> fail) {
            tasks.run(std::move(work), [fail = std::move(fail)](const std::string& text) -> Continuation {
                return [text, fail] {
                    fail();
                    Notices::add(Notices::Kind::Failed, I18n::trf("launch.java.err.download_error", text), 5000);
                };
            });
        }

        std::optional<uint64_t> count(const nlohmann::json& doc, const char* key,
                                      uint64_t maximum = std::numeric_limits<uint64_t>::max()) {
            auto it = doc.find(key);
            if (it == doc.end()) {
                return 0;
            }
            if (!it->is_number_integer() || (!it->is_number_unsigned() && it->get<int64_t>() < 0)) {
                return std::nullopt;
            }
            uint64_t value = it->get<uint64_t>();
            return value <= maximum ? std::optional<uint64_t>(value) : std::nullopt;
        }

        std::vector<Package> parse(const std::string& body, std::string& error) {
            nlohmann::json doc = nlohmann::json::parse(body, nullptr, false);
            auto jdks = doc.is_object() ? doc.find("jdks") : doc.end();
            if (!doc.is_object() || jdks == doc.end() || !jdks->is_array()) {
                error = std::string(I18n::tr("launch.java.err.invalid_list"));
                return {};
            }
            std::vector<Package> out;
            for (const nlohmann::json& jdk : *jdks) {
                auto packages = jdk.is_object() ? jdk.find("packages") : jdk.end();
                if (!jdk.is_object() || packages == jdk.end() || !packages->is_array()) {
                    continue;
                }
                auto major = count(jdk, "jdk_version_major", std::numeric_limits<int>::max());
                if (!major || *major == 0) {
                    continue;
                }
                for (const nlohmann::json& item : *packages) {
#if defined(_WIN32)
                    if (!item.is_object() || blb::json_text(item, "os") != "windows" ||
                        blb::json_text(item, "arch") != archName() || blb::json_text(item, "package_type") != "zip") {
                        continue;
                    }
#else
                    if (!item.is_object() || blb::json_text(item, "os") != systemName() ||
                        blb::json_text(item, "arch") != archName() || blb::json_text(item, "package_type") != "targz") {
                        continue;
                    }
#endif
                    Package package;
                    package.folder = blb::json_text(item, "install_folder_name");
                    package.url = blb::json_text(item, "url");
                    if (!blb::fs::safe_filename(package.folder) || package.url.empty()) {
                        continue;
                    }
                    package.vendor = blb::json_text(jdk, "vendor");
                    package.product = blb::json_text(jdk, "product");
                    package.flavour = blb::json_text(jdk, "flavour");
                    package.version = blb::json_text(jdk, "jdk_version");
                    package.major = (int) *major;
                    package.preview = blb::json_bool(jdk, "preview");
                    package.sha256 = blb::json_text(item, "sha256");
                    package.prefix = blb::json_text(item, "unpack_prefix_filter");
                    package.rootPrefix = blb::json_text(item, "package_root_prefix");
                    package.homePrefix = blb::json_text(item, "package_to_java_home_prefix");
                    auto archiveSize = count(item, "archive_size", std::numeric_limits<int64_t>::max());
                    auto unpackedSize = count(item, "unpacked_size");
                    if (!archiveSize || !unpackedSize) {
                        continue;
                    }
                    package.archiveSize = *archiveSize;
                    package.unpackedSize = *unpackedSize;
                    out.push_back(std::move(package));
                }
            }
            std::stable_sort(out.begin(), out.end(), [](const Package& a, const Package& b) {
                if (a.major != b.major) {
                    return a.major > b.major;
                }
                if (a.preview != b.preview) {
                    return !a.preview;
                }
                return name(a) < name(b);
            });
            return out;
        }

        bool verify(const std::filesystem::path& file, const std::string& expected) {
            if (expected.empty()) {
                return true;
            }
            auto digest = blb::sha256_file(file);
            return digest && blb::iequals(blb::to_hex(std::span<const std::uint8_t>(*digest)), expected);
        }

        std::string normalize(std::string path) {
            std::replace(path.begin(), path.end(), '\\', '/');
            while (path.rfind("./", 0) == 0) {
                path.erase(0, 2);
            }
            return path;
        }

        bool safePath(const std::string& path) {
            if (!blb::fs::safe_relative(path)) return false;
            for (auto part : blb::split(path, '/')) {
                if (!part.empty() && part != "." && !blb::fs::safe_component(part)) return false;
            }
            return true;
        }

#if !defined(_WIN32)
        uint64_t octal(const unsigned char* field, size_t length) {
            if (length == 0) {
                return 0;
            }
            if (field[0] & 0x80) {
                // Reject negative GNU base-256 values (sign bit extended with 0xFF).
                if (field[0] == 0xFF) {
                    return 0;
                }
                uint64_t value = field[0] & 0x7F;
                for (size_t i = 1; i < length; i++) {
                    if (value > (UINT64_MAX >> 8)) {
                        return UINT64_MAX;
                    }
                    value = (value << 8) | field[i];
                }
                return value;
            }
            size_t i = 0;
            while (i < length && (field[i] == ' ' || field[i] == '\0')) {
                i++;
            }
            uint64_t value = 0;
            for (; i < length && field[i] >= '0' && field[i] <= '7'; i++) {
                if (value > (UINT64_MAX >> 3)) {
                    return UINT64_MAX;
                }
                value = value * 8 + (uint64_t) (field[i] - '0');
            }
            return value;
        }

        std::string text(const unsigned char* field, size_t length) {
            size_t end = 0;
            while (end < length && field[end] != 0) {
                end++;
            }
            return std::string((const char*) field, end);
        }

        void paxField(const std::string& records, const char* key, std::string& out) {
            size_t at = 0;
            while (at < records.size()) {
                size_t space = records.find(' ', at);
                if (space == std::string::npos || space == at) {
                    return;
                }
                char* end = nullptr;
                unsigned long long parsed = std::strtoull(records.c_str() + at, &end, 10);
                if (end != records.c_str() + space || parsed == 0 || parsed > records.size() - at) {
                    return;
                }
                size_t length = (size_t) parsed;
                size_t headerLen = (space - at) + 1;
                if (length <= headerLen + 1) {
                    return;
                }
                std::string record = records.substr(space + 1, length - headerLen - 1);
                size_t equals = record.find('=');
                if (equals != std::string::npos && record.compare(0, equals, key) == 0) {
                    out = record.substr(equals + 1);
                }
                at += length;
            }
        }

        bool readFully(gzFile file, void* data, size_t size) {
            auto* bytes = (unsigned char*) data;
            while (size > 0) {
                int chunk = gzread(file, bytes, (unsigned) std::min<size_t>(size, 1 << 20));
                if (chunk <= 0) {
                    return false;
                }
                bytes += chunk;
                size -= (size_t) chunk;
            }
            return true;
        }

        std::string extractTar(const std::filesystem::path& archive, const Package& package,
                               const std::filesystem::path& target, Job& job, blb::cancellation_token token) {
            gzFile file = gzopen(archive.c_str(), "rb");
            if (file == nullptr) {
                return std::string(I18n::tr("launch.java.err.archive_open"));
            }
            gzbuffer(file, 1 << 17);
            std::string filter = normalize(package.prefix);
            std::string root = normalize(package.rootPrefix.empty() ? package.prefix : package.rootPrefix);
            while (!root.empty() && root.back() == '/') {
                root.pop_back();
            }
            while (!filter.empty() && filter.back() == '/') {
                filter.pop_back();
            }
            auto destinationRoot = blb::fs::absolute(target);
            std::string failure;
            std::string longName;
            std::string longLink;
            uint64_t done = 0;
            z_off_t consumed = 0;
            std::vector<char> buffer(1 << 16);
            unsigned char header[512];
            while (failure.empty()) {
                if (token.is_cancelled()) {
                    failure = std::string(I18n::tr("common.cancelled"));
                    break;
                }
                if (!readFully(file, header, sizeof(header))) {
                    failure = std::string(I18n::tr("launch.java.err.archive_incomplete"));
                    break;
                }
                if (std::all_of(header, header + sizeof(header), [](unsigned char c) { return c == 0; })) {
                    break;
                }
                constexpr uint64_t MAX_TAR_ENTRY = (uint64_t) 4 << 30;
                uint64_t size = octal(header + 124, 12);
                char type = (char) header[156];
                if (size > MAX_TAR_ENTRY) {
                    failure = std::string(I18n::tr("launch.java.err.archive_invalid"));
                    break;
                }
                uint64_t padded = (size + 511) / 512 * 512;
                if (type == 'L' || type == 'K' || type == 'x' || type == 'g') {
                    if (size > (1 << 20)) {
                        failure = std::string(I18n::tr("launch.java.err.archive_invalid"));
                        break;
                    }
                    std::string data((size_t) padded, '\0');
                    if (!readFully(file, data.data(), data.size())) {
                        failure = std::string(I18n::tr("launch.java.err.archive_incomplete"));
                        break;
                    }
                    data.resize((size_t) size);
                    if (type == 'L') {
                        longName = text((const unsigned char*) data.data(), data.size());
                    } else if (type == 'K') {
                        longLink = text((const unsigned char*) data.data(), data.size());
                    } else if (type == 'x') {
                        paxField(data, "path", longName);
                        paxField(data, "linkpath", longLink);
                    }
                    continue;
                }
                std::string name = longName.empty() ? text(header, 100) : longName;
                std::string link = longLink.empty() ? text(header + 157, 100) : longLink;
                if (longName.empty() && std::memcmp(header + 257, "ustar", 5) == 0 && header[345] != 0) {
                    name = text(header + 345, 155) + "/" + name;
                }
                longName.clear();
                longLink.clear();
                name = normalize(name);
                while (!name.empty() && name.back() == '/') {
                    name.pop_back();
                }
                bool wanted = filter.empty() || name == filter || name.rfind(filter + "/", 0) == 0;
                if (wanted && !root.empty()) {
                    wanted = name == root || name.rfind(root + "/", 0) == 0;
                    name = name == root ? std::string() : name.substr(std::min(name.size(), root.size() + 1));
                }
                bool regular = type == '0' || type == '\0' || type == '7';
                std::filesystem::path out = target / blb::path_from_utf8(name);
                if (wanted && !name.empty()) {
                    if (!safePath(name) || !blb::fs::is_inside(target, out)) {
                        failure = std::string(I18n::tr("launch.java.err.unsafe_path"));
                        break;
                    }
                    for (auto part = blb::fs::absolute(out).parent_path(); !part.empty(); part = part.parent_path()) {
                        if (blb::fs::stat(part).is_link) {
                            failure = std::string(I18n::tr("launch.java.err.symlink_path"));
                            break;
                        }
                        if (part == destinationRoot || part == part.root_path()) break;
                    }
                    if (!failure.empty()) {
                        break;
                    }
                }
                std::error_code error;
                if (!wanted || name.empty() || !regular) {
                    if (wanted && !name.empty() && type == '5') {
                        std::filesystem::create_directories(out, error);
                    } else if (wanted && !name.empty() && type == '1') {
                        std::string linked = normalize(link);
                        while (!linked.empty() && linked.back() == '/') {
                            linked.pop_back();
                        }
                        if (!root.empty() && (linked == root || linked.rfind(root + "/", 0) == 0)) {
                            linked = linked == root ? std::string() : linked.substr(std::min(linked.size(), root.size() + 1));
                        }
                        std::filesystem::path linkOut = target / blb::path_from_utf8(linked);
                        if (!linked.empty() && safePath(linked) && blb::fs::is_inside(target, linkOut) &&
                            !blb::fs::stat(linkOut).is_link) {
                            std::filesystem::create_directories(out.parent_path(), error);
                            std::filesystem::remove(out, error);
                            error.clear();
                            std::filesystem::create_hard_link(linkOut, out, error);
                            if (error) {
                                error.clear();
                                std::filesystem::copy_file(linkOut, out,
                                                           std::filesystem::copy_options::overwrite_existing, error);
                            }
                        }
                    } else if (wanted && !name.empty() && type == '2') {
                        std::filesystem::path resolved = (out.parent_path() / link).lexically_normal();
                        if (!link.empty() && link[0] != '/' && blb::fs::is_inside(target, resolved)) {
                            std::filesystem::create_directories(out.parent_path(), error);
                            std::filesystem::remove(out, error);
                            std::filesystem::create_symlink(link, out, error);
                        }
                    }
                    for (uint64_t left = padded; left > 0;) {
                        size_t chunk = (size_t) std::min<uint64_t>(left, buffer.size());
                        if (!readFully(file, buffer.data(), chunk)) {
                            failure = std::string(I18n::tr("launch.java.err.archive_incomplete"));
                            break;
                        }
                        left -= chunk;
                    }
                    continue;
                }
                std::filesystem::create_directories(out.parent_path(), error);
                if (blb::fs::stat(out).is_link) {
                    std::filesystem::remove(out, error);
                }
                std::FILE* written = std::fopen(out.c_str(), "wb");
                if (written == nullptr) {
                    failure = std::string(I18n::tr("launch.java.err.write_failed"));
                    break;
                }
                for (uint64_t left = padded; left > 0 && failure.empty();) {
                    size_t chunk = (size_t) std::min<uint64_t>(left, buffer.size());
                    if (!readFully(file, buffer.data(), chunk)) {
                        failure = std::string(I18n::tr("launch.java.err.archive_incomplete"));
                        break;
                    }
                    uint64_t used = padded - left;
                    size_t keep = used >= size ? 0 : (size_t) std::min<uint64_t>(chunk, size - used);
                    if (keep > 0 && std::fwrite(buffer.data(), 1, keep, written) != keep) {
                        failure = std::string(I18n::tr("launch.java.err.write_failed"));
                    }
                    left -= chunk;
                }
                if (std::fclose(written) != 0 && failure.empty()) {
                    failure = std::string(I18n::tr("launch.java.err.write_failed"));
                }
                std::filesystem::permissions(out, (std::filesystem::perms)(octal(header + 100, 8) & 0755),
                                             std::filesystem::perm_options::replace, error);
                done += size;
                z_off_t offset = gzoffset(file);
                Transfers::io(job.transfer, offset > consumed ? (uint64_t) (offset - consumed) : 0, size);
                consumed = std::max(consumed, offset);
                if (package.unpackedSize > 0) {
                    float share = std::min(1.0f, (float) ((double) done / (double) package.unpackedSize));
                    job.fraction = DOWNLOAD_SHARE + (1.0f - DOWNLOAD_SHARE) * share;
                    Transfers::fraction(job.transfer, share);
                }
            }
            gzclose(file);
            return failure;
        }
#else
        std::string extract(const std::filesystem::path& archive, const Package& package,
                            const std::filesystem::path& target, Job& job, blb::cancellation_token token) {
            auto zip = blb::zip_reader::open(archive);
            if (!zip) {
                return zip.err().message;
            }
            std::string root = normalize(package.prefix);
            if (!root.empty() && root.back() != '/') {
                root += '/';
            }
            uint64_t done = 0;
            std::string failure;
            auto destinationRoot = blb::fs::absolute(target);
            auto visited = zip->for_each([&](const blb::zip_entry& entry, blb::zip_reader& reader) -> bool {
                if (token.is_cancelled()) {
                    failure = std::string(I18n::tr("common.cancelled"));
                    return false;
                }
                std::string name = normalize(entry.name);
                if (!root.empty()) {
                    if (name.rfind(root, 0) != 0) {
                        return true;
                    }
                    name.erase(0, root.size());
                }
                name = normalize(std::move(name));
                if (name.empty() || (entry.directory && name == ".")) {
                    return true;
                }
                if (!safePath(name)) {
                    failure = std::string(I18n::tr("launch.java.err.unsafe_path"));
                    return false;
                }
                std::filesystem::path out = target / blb::path_from_utf8(name);
                if (!blb::fs::is_inside(target, out)) {
                    failure = std::string(I18n::tr("launch.java.err.path_outside"));
                    return false;
                }
                // Refuse existing reparse points, including a linked staging root.
                for (auto part = blb::fs::absolute(out); !part.empty(); part = part.parent_path()) {
                    if (blb::fs::stat(part).is_link) {
                        failure = std::string(I18n::tr("launch.java.err.symlink_path"));
                        return false;
                    }
                    if (part == destinationRoot || part == part.root_path()) break;
                }
                std::error_code error;
                if (entry.directory || name.back() == '/') {
                    std::filesystem::create_directories(out, error);
                    return true;
                }
                std::filesystem::create_directories(out.parent_path(), error);
                auto written = reader.extract_current(out);
                if (!written) {
                    failure = written.err().message;
                    return false;
                }
                done += entry.size;
                Transfers::io(job.transfer, entry.compressed_size, entry.size);
                if (package.unpackedSize > 0) {
                    float share = std::min(1.0f, (float) ((double) done / (double) package.unpackedSize));
                    job.fraction = DOWNLOAD_SHARE + (1.0f - DOWNLOAD_SHARE) * share;
                    Transfers::fraction(job.transfer, share);
                }
                return true;
            });
            if (!visited && failure.empty()) {
                failure = visited.err().message;
            }
            return failure;
        }
#endif

        std::filesystem::path homeOf(const Package& package) {
            std::filesystem::path home = root() / blb::path_from_utf8(package.folder);
            std::string prefix = normalize(package.homePrefix);
            if (!prefix.empty()) {
                home /= blb::path_from_utf8(prefix);
            }
            return home;
        }
    }

    bool available() {
        return !blb::java::runtime_blocked();
    }

    const List& list() {
        if (!started) {
            refresh();
        }
        return current;
    }

    void refresh() {
        if (!available()) {
            started = true;
            current.status = Status::Failed;
            current.packages.clear();
            current.error = blb::java::runtime_blocked()->message;
            return;
        }
        if (started && current.status == Status::Loading) {
            return;
        }
        started = true;
        current.status = Status::Loading;
        current.error.clear();
        run([](blb::cancellation_token token) -> Continuation {
            blb::net::http_request request;
            request.url = LIST_URL;
            request.headers.push_back({"User-Agent", Platform::USER_AGENT});
            request.timeout = std::chrono::seconds(30);
            auto response = blb::net::http_send(request, token);
            std::string error;
            std::vector<Package> packages;
            if (!response) {
                error = response.err().message;
            } else if (!response->ok()) {
                error = "HTTP " + std::to_string(response->status);
            } else {
                packages = parse(response->body, error);
            }
            return [packages, error] {
                current.packages = packages;
                current.error = error;
                current.status = error.empty() ? Status::Ready : Status::Failed;
            };
        }, [] { current.status = Status::Failed; current.error = std::string(I18n::tr("launch.java.err.list_read_failed")); });
    }

    std::string icon(const Package& package) {
        std::string out;
        for (char c : package.vendor) {
            if (std::isalnum((unsigned char) c)) {
                out.push_back((char) std::tolower((unsigned char) c));
            }
        }
        return out;
    }

    std::string name(const Package& package) {
        std::string out = package.vendor;
        if (!package.product.empty()) {
            out += (out.empty() ? "" : " ") + package.product;
        }
        if (!package.flavour.empty() && package.flavour.rfind("AdoptOpenJDK", 0) != 0) {
            out += " " + package.flavour;
        }
        return out;
    }

    bool installed(const Package& package) {
        std::error_code error;
        auto home = homeOf(package);
        const auto& known = Catalog::java().list;
        return std::any_of(known.begin(), known.end(), [&](const auto& java) {
            return std::filesystem::equivalent(home, java.home, error);
        });
    }

    bool busy() {
        for (const auto& [folder, job] : jobs) {
            if (job->state == State::Running) {
                return true;
            }
        }
        return false;
    }

    State state(const std::string& folder) {
        auto found = jobs.find(folder);
        return found != jobs.end() ? found->second->state : State::None;
    }

    float progress(const std::string& folder) {
        auto found = jobs.find(folder);
        return found != jobs.end() ? found->second->fraction.load() : 0.0f;
    }

    std::filesystem::path root() {
#if defined(_WIN32)
        const wchar_t* local = _wgetenv(L"LOCALAPPDATA");
        std::filesystem::path base =
                local != nullptr && *local != 0 ? std::filesystem::path(local) : Platform::exeDirectory();
#else
        return blb::launcher_data_directory() / "java";
#endif
#if defined(_WIN32)
        return base / L"b-launcher" / L"java";
#endif
    }

    void install(const Package& package) {
        if (!available()) {
            Notices::add(Notices::Kind::Failed, blb::java::runtime_blocked()->message, 5000);
            return;
        }
        if (package.archiveSize > (uint64_t) std::numeric_limits<int64_t>::max()) {
            Notices::add(Notices::Kind::Failed, std::string(I18n::tr("launch.java.err.invalid_size")), 5000);
            return;
        }
        if (!blb::fs::safe_filename(package.folder) ||
            (!package.homePrefix.empty() && !safePath(normalize(package.homePrefix)))) {
            Notices::add(Notices::Kind::Failed, std::string(I18n::tr("launch.java.err.invalid_path")), 5000);
            return;
        }
        if (state(package.folder) == State::Running) {
            return;
        }
        auto job = std::make_shared<Job>();
        jobs[package.folder] = job;
        Transfers::Spec spec;
        spec.kind = Transfers::Kind::Java;
        spec.title = name(package) + " " + package.version;
        spec.cover = coverOf(package);
        spec.folder = root() / blb::path_from_utf8(package.folder);
        spec.cancel = [job] { job->cancelling.cancel(); };
        job->transfer = Transfers::begin(std::move(spec));
        run(
                [package, job](blb::cancellation_token token) -> Continuation {
                    blb::cancellation_registration link = token.on_cancel([job] { job->cancelling.cancel(); });
                    token = job->cancelling.token();
                    std::filesystem::path base = root();
                    std::filesystem::path target = base / blb::path_from_utf8(package.folder);
                    std::filesystem::path temp = blb::fs::temp_sibling(target);
                    std::filesystem::path archive = temp;
                    archive += ".zip";
                    std::error_code ec;
                    std::filesystem::create_directories(base, ec);
                    std::filesystem::remove_all(temp, ec);
                    std::string error;

                    blb::net::download_task task;
                    task.urls = {package.url};
                    task.target = archive;
                    task.size = package.archiveSize > 0 ? (std::int64_t) package.archiveSize : -1;
                    uint64_t expected = package.archiveSize;
                    blb::function_progress_sink sink([job, expected](const blb::progress_event& event) {
                        uint64_t total = event.total_bytes > 0 ? event.total_bytes : expected;
                        if (total > 0) {
                            job->fraction =
                                    DOWNLOAD_SHARE * std::min(1.0f, (float) ((double) event.done_bytes / total));
                        }
                        Transfers::report(job->transfer, event);
                    });
                    {
                        blb::progress_tracker tracker(&sink, "java");
                        blb::net::download_client client;
                        blb::net::download_report report = client.run(std::span(&task, 1), &tracker, token);
                        if (!report.ok()) {
                            error = report.failures.empty() ? std::string(I18n::tr("launch.java.err.download_failed"))
                                                            : report.failures.front().reason.message;
                        }
                    }
                    if (error.empty()) {
                        Transfers::stage(job->transfer, std::string(I18n::tr("common.verifying")));
                    }
                    if (error.empty() && !verify(archive, package.sha256)) {
                        error = std::string(I18n::tr("launch.java.err.checksum_failed"));
                    }
                    if (error.empty()) {
                        Transfers::io(job->transfer, package.archiveSize, 0);
                    }
                    if (error.empty()) {
                        job->fraction = DOWNLOAD_SHARE;
                        Transfers::stage(job->transfer, std::string(I18n::tr("common.extracting")));
                        Transfers::fraction(job->transfer, 0.0f);
#if defined(_WIN32)
                        error = extract(archive, package, temp, *job, token);
#else
                        error = extractTar(archive, package, temp, *job, token);
#endif
                    }
                    std::filesystem::remove(archive, ec);
                    std::optional<blb::java::java_installation> installed;
                    std::filesystem::path home = temp;
                    if (error.empty()) {
                        std::string prefix = normalize(package.homePrefix);
                        if (!prefix.empty()) {
                            home /= blb::path_from_utf8(prefix);
                        }
#if defined(_WIN32)
                        if (!std::filesystem::exists(home / "bin" / "java.exe", ec)) {
                            error = I18n::trf("launch.java.err.missing_binary", "java.exe");
                        }
#else
                        if (!std::filesystem::exists(home / "bin" / "java", ec)) {
                            error = I18n::trf("launch.java.err.missing_binary", "java");
                        }
#endif
                        if (error.empty()) {
                            auto checked = blb::java::probe_java(home, true, token, {}, true);
                            if (checked) {
                                installed = *checked;
                            } else {
                                error = checked.err().message;
                            }
                        }
                    }
                    if (error.empty()) {
                        std::filesystem::remove_all(target, ec);
                        std::filesystem::rename(temp, target, ec);
                        if (ec) {
                            error = std::string(I18n::tr("launch.java.err.move_failed"));
                        }
                    }
                    if (!error.empty()) {
                        std::filesystem::remove_all(temp, ec);
                    } else {
                        // The probe ran in the temporary folder. Use the paths in the installed folder.
                        std::filesystem::path moved = homeOf(package);
                        installed->executable = moved / installed->executable.lexically_relative(home);
                        if (!installed->gui_executable.empty()) {
                            installed->gui_executable = moved / installed->gui_executable.lexically_relative(home);
                        }
                        installed->home = moved;
                        installed->source = blb::java::java_source::managed;
                    }
                    std::string label = name(package) + " " + package.version;
                    bool cancelled = job->cancelling.is_cancelled();
                    return [job, error, installed, label, cancelled] {
                        job->state = error.empty() ? State::Done : State::Failed;
                        if (error.empty()) {
                            job->fraction = 1.0f;
                            Transfers::finish(job->transfer, Transfers::State::Done);
                            Catalog::addJava(*installed);
                            Notices::add(Notices::Kind::Done, I18n::trf("launch.java.notice.installed", label), 3000);
                        } else if (cancelled) {
                            Transfers::finish(job->transfer, Transfers::State::Cancelled);
                        } else {
                            Transfers::finish(job->transfer, Transfers::State::Failed, error);
                            Notices::add(Notices::Kind::Failed,
                                         I18n::trf("launch.java.notice.install_failed", label, error), 5000);
                        }
                    };
                },
                [job] { failed(*job); });
    }

    void poll() {
        tasks.poll();
    }

    void shutdown() {
        tasks.stop();
    }
}
