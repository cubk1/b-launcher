#include "app/launch/Crashes.h"
#include "app/launch/AskAi.h"
#include "app/system/About.h"
#include "app/system/AsyncTasks.h"
#include "app/system/Config.h"
#include "app/system/Notices.h"
#include "app/system/Platform.h"

#include <core/base/fs.hpp>
#include <core/base/i18n.hpp>
#include <core/base/json.hpp>
#include <core/base/platform.hpp>
#include <core/base/strings.hpp>
#include <core/base/zip.hpp>
#include <core/network/http_client.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace Crashes {

    namespace blb = b_launcher_base;

    namespace {
        using Continuation = AsyncTasks::Continuation;

        constexpr size_t npos = std::string_view::npos;
        constexpr size_t REPORT_LIMIT = 512u << 10;
        constexpr size_t NATIVE_LIMIT = 256u << 10;
        constexpr size_t OUTPUT_LIMIT = 2u << 20;
        constexpr size_t FILE_LIMIT = 32u << 20;
        constexpr size_t SUMMARY_LIMIT = 400;
        constexpr size_t MAX_CAUSES = 3;
        constexpr size_t MAX_LINES = 4;
        constexpr int SUMMARY_SCAN = 3000;
        constexpr int64_t SLACK_SECONDS = 5;
        constexpr std::string_view MARKER = "#@!@# Game crashed! Crash report saved to: #@!@# ";
        const char* const SHARE_URL = "https://api.mclo.gs/1/log";
        constexpr size_t SHARE_BYTES = 8u << 20;
        constexpr size_t SHARE_LINES = 25000;

        AsyncTasks tasks;
        bool busy = false;

        bool has(std::string_view text, std::string_view needle) {
            return text.find(needle) != npos;
        }

        bool any(std::string_view text, std::initializer_list<std::string_view> needles) {
            return std::any_of(needles.begin(), needles.end(),
                               [text](std::string_view needle) { return has(text, needle); });
        }

        std::string upTo(std::string_view text, size_t at, std::string_view stops) {
            size_t end = text.find_first_of(stops, at);
            return std::string(blb::trim(text.substr(at, end == npos ? npos : end - at)));
        }

        std::string lineAfter(std::string_view text, std::string_view marker) {
            size_t at = text.find(marker);
            return at == npos ? std::string() : upTo(text, at + marker.size(), "\r\n");
        }

        std::string between(std::string_view text, std::string_view marker, char close) {
            size_t at = text.find(marker);
            const char stops[] = {close, '\r', '\n'};
            return at == npos ? std::string() : upTo(text, at + marker.size(), std::string_view(stops, 3));
        }

        int number(const std::string& text) {
            std::optional<std::int64_t> value = blb::parse_int(text);
            return value && *value > 0 && *value < 1000 ? (int) *value : 0;
        }

        std::string joined(const std::vector<std::string>& lines) {
            std::string out;
            for (const std::string& line : lines) {
                out += (out.empty() ? "" : "\n") + line;
            }
            return out;
        }

        std::string clip(std::string_view text, size_t limit) {
            if (text.size() <= limit) {
                return std::string(text);
            }
            size_t cut = limit;
            while (cut > 0 && ((unsigned char) text[cut] & 0xC0) == 0x80) {
                cut--;
            }
            return std::string(text.substr(0, cut)) + "…";
        }

        std::FILE* openBinary(const std::filesystem::path& file) {
#if defined(_WIN32)
            return _wfopen(file.c_str(), L"rb");
#else
            return std::fopen(file.c_str(), "rb");
#endif
        }

        std::string readHead(const std::filesystem::path& file, size_t limit) {
            if (file.empty() || limit == 0) {
                return {};
            }
            std::FILE* in = openBinary(file);
            if (in == nullptr) {
                return {};
            }
            std::string out(limit, '\0');
            size_t got = std::fread(out.data(), 1, limit, in);
            std::fclose(in);
            out.resize(got);
            return out;
        }

        std::string readTail(const std::filesystem::path& file, size_t limit) {
            if (file.empty() || limit == 0) {
                return {};
            }
            std::FILE* in = openBinary(file);
            if (in == nullptr) {
                return {};
            }
#if defined(_WIN32)
            if (_fseeki64(in, 0, SEEK_END) != 0) {
                std::fclose(in);
                return {};
            }
            long long size = _ftelli64(in);
            if (size <= 0) {
                std::fclose(in);
                return {};
            }
            long long from = size > (long long) limit ? size - (long long) limit : 0;
            if (_fseeki64(in, from, SEEK_SET) != 0) {
                std::fclose(in);
                return {};
            }
#else
            if (fseeko(in, 0, SEEK_END) != 0) {
                std::fclose(in);
                return {};
            }
            off_t size = ftello(in);
            if (size <= 0) {
                std::fclose(in);
                return {};
            }
            off_t from = size > (off_t) limit ? size - (off_t) limit : 0;
            if (fseeko(in, from, SEEK_SET) != 0) {
                std::fclose(in);
                return {};
            }
#endif
            std::string out((size_t) (size - from), '\0');
            size_t got = std::fread(out.data(), 1, out.size(), in);
            std::fclose(in);
            out.resize(got);
            return out;
        }

        void redact(std::string& text, const std::string& token) {
            if (token.size() < 16) {
                return;
            }
            for (size_t at = text.find(token); at != npos; at = text.find(token, at)) {
                text.replace(at, token.size(), "<access token>");
            }
        }

        int64_t floorOf(int64_t since) {
            return since - SLACK_SECONDS * blb::fs::mtime_ticks_per_second();
        }

        std::filesystem::path newest(const std::filesystem::path& folder, std::string_view prefix,
                                     std::string_view suffix, int64_t since) {
            std::filesystem::path best;
            int64_t bestTime = floorOf(since);
            for (const auto& [name, stat] : blb::fs::list_directory(folder)) {
                if (stat.is_directory || !name.starts_with(prefix) || !name.ends_with(suffix) ||
                    stat.mtime < bestTime) {
                    continue;
                }
                best = folder / blb::path_from_utf8(name);
                bestTime = stat.mtime;
            }
            return best;
        }

        bool fresh(const std::filesystem::path& file, int64_t since) {
            blb::fs::file_stat stat = blb::fs::stat(file);
            return stat.exists && !stat.is_directory && stat.mtime >= floorOf(since);
        }

        size_t findCrashMarker(std::string_view output) {
            size_t pos = output.size();
            while (pos > 0) {
                size_t at = output.rfind(MARKER, pos - 1);
                if (at == npos) {
                    return npos;
                }
                if (at == 0 || output[at - 1] == '\n' || output[at - 1] == '\r') {
                    return at;
                }
                pos = at;
            }
            return npos;
        }

        std::filesystem::path crashReportOf(const Launch& launch, std::string_view output) {
            std::filesystem::path reportsDir = launch.gameDirectory / "crash-reports";
            size_t at = findCrashMarker(output);
            if (at != npos) {
                std::filesystem::path file = blb::path_from_utf8(upTo(output, at + MARKER.size(), "\r\n"));
                if (!file.empty()) {
                    blb::fs::file_stat st = blb::fs::stat(file);
                    if (st.exists && !st.is_directory && !st.is_link && fresh(file, launch.since) &&
                        blb::fs::is_inside(blb::fs::real_path(reportsDir), blb::fs::real_path(file))) {
                        return file;
                    }
                }
            }
            return newest(reportsDir, "crash-", ".txt", launch.since);
        }

        std::filesystem::path errorLogOf(const Launch& launch) {
            if (launch.pid > 0) {
                std::filesystem::path file =
                        launch.gameDirectory / ("hs_err_pid" + std::to_string(launch.pid) + ".log");
                if (blb::fs::exists(file)) {
                    return file;
                }
            }
            return newest(launch.gameDirectory, "hs_err_pid", ".log", launch.since);
        }

        std::string frameOf(std::string_view native) {
            size_t at = native.find("# Problematic frame:");
            if (at == npos) {
                return {};
            }
            at = native.find('\n', at);
            if (at == npos) {
                return {};
            }
            std::string line = upTo(native, at + 1, "\r\n");
            size_t open = line.find('[');
            size_t close = line.find(']', open == std::string::npos ? 0 : open);
            if (open == std::string::npos || close == std::string::npos) {
                return {};
            }
            return line.substr(open + 1, close - open - 1);
        }

        bool driver(const std::string& module) {
            std::string name = blb::to_lower(module);
            for (std::string_view prefix :
                 {"atio6axx", "atioglxx", "atig6pxx", "atiumd",   "amdvlk",    "amdxc",     "ig4icd",
                  "ig7icd",   "ig75icd",  "ig8icd",   "ig9icd",   "ig11icd",   "igxelpicd", "igdumd",
                  "igd10",    "nvoglv",   "nvwgf",    "nvd3dum",  "libnvidia", "radeonsi",  "iris_dri",
                  "i965_dri", "libgl",    "opengl32", "vulkan-1", "libvulkan"}) {
                if (name.starts_with(prefix)) {
                    return true;
                }
            }
            return false;
        }

        std::vector<std::string> bullets(std::string_view text, std::string_view marker) {
            std::vector<std::string> out;
            size_t at = text.find(marker);
            size_t from = at == npos ? npos : text.find('\n', at);
            for (int scanned = 0; from != npos && out.size() < MAX_LINES && scanned < 40; scanned++) {
                size_t end = text.find('\n', from + 1);
                std::string_view line = blb::trim(text.substr(from + 1, end == npos ? npos : end - from - 1));
                from = end;
                if (line.starts_with("- ")) {
                    out.emplace_back(blb::trim(line.substr(2)));
                } else if (!line.empty() && !out.empty()) {
                    break;
                }
            }
            return out;
        }

        std::vector<std::string> forgeDependencies(std::string_view text) {
            std::vector<std::string> out;
            for (size_t at = text.find("Mod ID: '"); at != npos && out.size() < MAX_LINES;
                 at = text.find("Mod ID: '", at + 1)) {
                size_t end = text.find('\n', at);
                std::string_view line = text.substr(at, end == npos ? npos : end - at);
                std::string id = between(line, "Mod ID: '", '\'');
                std::string by = between(line, "Requested by: '", '\'');
                std::string range = between(line, "Expected range: '", '\'');
                std::string actual = between(line, "Actual version: '", '\'');
                if (id.empty() || by.empty()) {
                    continue;
                }
                std::string needed = range.empty() ? id : id + " " + range;
                std::string entry = actual.empty() || actual == "[MISSING]"
                        ? I18n::trf("launch.crash.forge_dep_missing", by, needed)
                        : I18n::trf("launch.crash.forge_dep_mismatch", by, needed, actual);
                if (std::find(out.begin(), out.end(), entry) == out.end()) {
                    out.push_back(entry);
                }
            }
            return out;
        }

        std::vector<std::string> requirements(std::string_view text) {
            std::vector<std::string> out;
            size_t from = 0;
            while (from < text.size() && out.size() < MAX_LINES) {
                size_t end = text.find('\n', from);
                std::string_view line = blb::trim(text.substr(from, end == npos ? npos : end - from));
                if (line.starts_with("Mod ") && has(line, " requires ")) {
                    std::string entry(line);
                    if (std::find(out.begin(), out.end(), entry) == out.end()) {
                        out.push_back(entry);
                    }
                }
                if (end == npos) {
                    break;
                }
                from = end + 1;
            }
            return out;
        }

        std::vector<Cause> diagnose(const Launch& launch, std::string_view crash, std::string_view native,
                                    std::string_view tail) {
            std::string text;
            text.reserve(crash.size() + native.size() + tail.size() + 2);
            text.append(crash).append("\n").append(native).append("\n").append(tail);
            std::string_view all(text);
            std::vector<Cause> out;
            auto add = [&out](std::string_view title, std::string_view detail) {
                if (out.size() >= MAX_CAUSES ||
                    std::any_of(out.begin(), out.end(), [&](const Cause& cause) { return cause.title == title; })) {
                    return;
                }
                out.push_back(Cause{std::string(title), std::string(detail)});
            };
            std::string major = launch.javaMajor > 0 ? std::to_string(launch.javaMajor) : std::string();

            if (has(all, "Manually triggered debug crash")) {
                add(I18n::tr("launch.crash.cause.debug_crash.title"),
                    I18n::tr("launch.crash.cause.debug_crash.detail"));
                return out;
            }
            std::string option = between(all, "Unrecognized VM option '", '\'');
            if (option.empty()) {
                option = lineAfter(all, "Unrecognized option: ");
            }
            if (!option.empty()) {
                add(I18n::tr("launch.crash.cause.unknown_vm_option.title"),
                    I18n::trf("launch.crash.cause.unknown_vm_option.detail", option));
            }
            if (any(all,
                    {"Could not reserve enough space for", "Invalid maximum heap size", "Invalid initial heap size",
                     "exceeds the maximum representable size"})) {
                if (launch.javaBits == 32) {
                    add(I18n::tr("launch.crash.cause.java32_memory.title"),
                        I18n::tr("launch.crash.cause.java32_memory.detail"));
                } else {
                    add(I18n::tr("launch.crash.cause.max_memory_too_high.title"),
                        I18n::tr("launch.crash.cause.max_memory_too_high.detail"));
                }
            }
            if (any(all,
                    {"There is insufficient memory for the Java Runtime Environment",
                     "Native memory allocation (malloc) failed", "Native memory allocation (mmap) failed"})) {
                add(I18n::tr("launch.crash.cause.system_memory_low.title"),
                    I18n::tr("launch.crash.cause.system_memory_low.detail"));
            }
            if (has(all, "java.lang.OutOfMemoryError")) {
                add(I18n::tr("launch.crash.cause.game_oom.title"),
                    launch.memoryMb > 0 ? I18n::trf("launch.crash.cause.game_oom.detail_with_mb", launch.memoryMb)
                                        : std::string(I18n::tr("launch.crash.cause.game_oom.detail")));
            }
            int required = 0;
            if (has(all, "UnsupportedClassVersionError")) {
                required = number(between(all, "class file version ", '.')) - 44;
                required = std::max(required, number(between(all, "Unsupported major.minor version ", '.')) - 44);
            }
            required = std::max(required, number(between(all, "compatibility level JAVA_", ' ')));
            if (required > 0) {
                add(I18n::tr("launch.crash.cause.java_too_old.title"),
                    major.empty() ? I18n::trf("launch.crash.cause.java_too_old.detail", required)
                                  : I18n::trf("launch.crash.cause.java_too_old.detail_with_current", required, major));
            }
            if (any(all, {"cannot be cast to class java.net.URLClassLoader", "Unsupported class file major version"})) {
                add(I18n::tr("launch.crash.cause.java_too_new.title"),
                    major.empty() ? std::string(I18n::tr("launch.crash.cause.java_too_new.detail"))
                                  : I18n::trf("launch.crash.cause.java_too_new.detail_with_current", major));
            }
            if (any(all,
                    {"Pixel format not accelerated", "GLFW error 65542", "GLFW error 65543",
                     "The driver does not appear to support OpenGL", "Couldn't set pixel format",
                     "No OpenGL context found in the current thread"})) {
                add(I18n::tr("launch.crash.cause.opengl_unsupported.title"),
                    I18n::tr("launch.crash.cause.opengl_unsupported.detail"));
            }
            std::string frame = frameOf(native);
            std::string module = frame.substr(0, frame.find('+'));
            if (!module.empty() && driver(module)) {
                add(I18n::tr("launch.crash.cause.gpu_driver_crash.title"),
                    I18n::trf("launch.crash.cause.gpu_driver_crash.detail", module));
            }
            if (any(all,
                    {"Mod resolution encountered an incompatible mod set", "Incompatible mods found!",
                     "Mod resolution failed"})) {
                std::vector<std::string> lines = bullets(all, "A potential solution has been determined");
                if (lines.empty()) {
                    lines = bullets(all, "Unmet dependency listing");
                }
                add(I18n::tr("launch.crash.cause.mod_conflict.title"),
                    lines.empty() ? std::string(I18n::tr("launch.crash.cause.mod_conflict.detail")) : joined(lines));
            }
            if (has(all, "Missing or unsupported mandatory dependencies")) {
                std::vector<std::string> lines = forgeDependencies(all);
                add(I18n::tr("launch.crash.cause.mod_missing_dep.title"),
                    lines.empty() ? std::string(I18n::tr("launch.crash.cause.mod_missing_dep.detail")) : joined(lines));
            } else if (std::string missing = lineAfter(all, "MissingModsException: "); !missing.empty()) {
                add(I18n::tr("launch.crash.cause.mod_missing_dep.title"), missing);
            } else if (has(all, "Currently, ") && has(all, " is not installed")) {
                std::vector<std::string> lines = requirements(all);
                if (!lines.empty()) {
                    add(I18n::tr("launch.crash.cause.mod_missing_dep.title"), joined(lines));
                }
            }
            if (any(all,
                    {"DuplicateModsFoundException", "Found duplicate mods", "Duplicate mods found",
                     "Found a duplicate mod"})) {
                add(I18n::tr("launch.crash.cause.duplicate_mods.title"),
                    I18n::tr("launch.crash.cause.duplicate_mods.detail"));
            }
            std::string mixin = between(all, "Mixin apply for mod ", ' ');
            if (mixin.empty() &&
                any(all,
                    {"MixinApplyError", "InvalidInjectionException", "Critical injection failure",
                     "MixinTransformerError"})) {
                std::string config = between(all, "in config [", ']');
                mixin = config.empty() ? std::string("?") : config.substr(0, config.find('.'));
            }
            if (!mixin.empty()) {
                add(I18n::tr("launch.crash.cause.mixin_failed.title"),
                    mixin != "?" ? I18n::trf("launch.crash.cause.mixin_failed.detail_named", mixin)
                                 : std::string(I18n::tr("launch.crash.cause.mixin_failed.detail")));
            }
            std::string failed = between(all, "Failed to create mod instance. ModID: ", ',');
            if (failed.empty()) {
                failed = lineAfter(all, "Caught exception from ");
            }
            if (!failed.empty()) {
                add(I18n::tr("launch.crash.cause.mod_load_failed.title"),
                    I18n::trf("launch.crash.cause.mod_load_failed.detail", failed));
            }
            std::string suspected = lineAfter(crash, "Suspected Mods: ");
            if (suspected.empty()) {
                suspected = lineAfter(crash, "Suspected Mod: ");
            }
            if (!suspected.empty() && !blb::iequals(suspected, "NONE") && !blb::icontains(suspected, "unknown")) {
                add(I18n::tr("launch.crash.cause.suspected_mods.title"), suspected);
            }
            if (any(all,
                    {"Invalid or corrupt jarfile", "java.util.zip.ZipException", "zip END header not found",
                     "error in opening zip file", "java.util.zip.ZipError"})) {
                add(I18n::tr("launch.crash.cause.corrupt_file.title"),
                    I18n::tr("launch.crash.cause.corrupt_file.detail"));
            }
            if (any(all,
                    {"Could not find or load main class", "ClassNotFoundException: net.minecraft.client.main.Main",
                     "ClassNotFoundException: net.fabricmc.loader.impl.launch.knot.KnotClient",
                     "ClassNotFoundException: cpw.mods.modlauncher.Launcher",
                     "ClassNotFoundException: cpw.mods.bootstraplauncher.BootstrapLauncher"})) {
                add(I18n::tr("launch.crash.cause.incomplete_game.title"),
                    I18n::tr("launch.crash.cause.incomplete_game.detail"));
            }
            if (any(all,
                    {"java.lang.UnsatisfiedLinkError", "Failed to locate library:", "no lwjgl in java.library.path"})) {
                add(I18n::tr("launch.crash.cause.native_lib_failed.title"),
                    I18n::tr("launch.crash.cause.native_lib_failed.detail"));
            }
            if (std::string denied = lineAfter(all, "java.nio.file.AccessDeniedException: "); !denied.empty()) {
                add(I18n::tr("launch.crash.cause.access_denied.title"),
                    I18n::trf("launch.crash.cause.access_denied.detail", denied));
            }
            if (any(all, {"Open J9 is not supported", "OpenJ9 is incompatible"})) {
                add(I18n::tr("launch.crash.cause.openj9.title"), I18n::tr("launch.crash.cause.openj9.detail"));
            }
            if (out.empty() && !native.empty()) {
                add(I18n::tr("launch.crash.cause.jvm_crash.title"),
                    module.empty() ? std::string(I18n::tr("launch.crash.cause.jvm_crash.detail"))
                                   : I18n::trf("launch.crash.cause.jvm_crash.detail_module", module));
            }
            if (out.empty() && launch.code == -1073741819) {
                add(I18n::tr("launch.crash.cause.access_violation.title"),
                    I18n::tr("launch.crash.cause.access_violation.detail"));
            }
            if (out.empty() && has(all, "Could not create the Java Virtual Machine")) {
                add(I18n::tr("launch.crash.cause.jvm_create_failed.title"),
                    I18n::tr("launch.crash.cause.jvm_create_failed.detail"));
            }
            return out;
        }

        bool exceptional(std::string_view line) {
            for (std::string_view word : {std::string_view("Exception"), std::string_view("Error")}) {
                for (size_t at = line.find(word); at != npos; at = line.find(word, at + word.size())) {
                    size_t end = at + word.size();
                    if (end < line.size() && line[end] != ':') {
                        continue;
                    }
                    size_t start = at;
                    while (start > 0) {
                        char c = line[start - 1];
                        if (!std::isalnum((unsigned char) c) && c != '.' && c != '_' && c != '$') {
                            break;
                        }
                        start--;
                    }
                    if (line.substr(start, at - start).find('.') != npos) {
                        return true;
                    }
                }
            }
            return false;
        }

        std::string summaryOf(std::string_view crash, std::string_view native, std::string_view tail) {
            if (size_t at = crash.find("Description: "); at != npos) {
                for (size_t from = crash.find('\n', at); from != npos;) {
                    size_t end = crash.find('\n', from + 1);
                    std::string_view line = blb::trim(crash.substr(from + 1, end == npos ? npos : end - from - 1));
                    if (!line.empty()) {
                        return clip(line, SUMMARY_LIMIT);
                    }
                    from = end;
                }
            }
            if (!native.empty()) {
                std::string error = lineAfter(native, "#  EXCEPTION_");
                if (!error.empty()) {
                    error = "EXCEPTION_" + error;
                } else if (std::string signal = lineAfter(native, "#  SIG"); !signal.empty()) {
                    error = "SIG" + signal;
                }
                error = error.substr(0, error.find(" at pc="));
                std::string frame = frameOf(native);
                if (!error.empty()) {
                    return clip(frame.empty() ? error : error + " " + frame, SUMMARY_LIMIT);
                }
            }
            size_t end = tail.size();
            for (int seen = 0; end > 0 && seen < SUMMARY_SCAN; seen++) {
                size_t start = tail.rfind('\n', end - 1);
                size_t from = start == npos ? 0 : start + 1;
                std::string_view line = blb::trim(tail.substr(from, end - from));
                if (!line.starts_with("at ") && !line.starts_with("[b-launcher]") && exceptional(line)) {
                    return clip(line, SUMMARY_LIMIT);
                }
                if (start == npos) {
                    break;
                }
                end = start;
            }
            return {};
        }

        std::tm localOf(std::chrono::system_clock::time_point at) {
            std::time_t time = std::chrono::system_clock::to_time_t(at);
            std::tm out{};
#if defined(_WIN32)
            localtime_s(&out, &time);
#else
            localtime_r(&time, &out);
#endif
            return out;
        }

        std::string stamp(std::chrono::system_clock::time_point at, const char* format) {
            std::tm local = localOf(at);
            char text[64];
            size_t size = std::strftime(text, sizeof(text), format, &local);
            return std::string(text, size);
        }

        std::string megabytes(uint64_t bytes) {
            return std::to_string(bytes >> 20) + " MB";
        }

        struct Excerpt {
            std::string title;
            std::string whole;
            std::vector<std::string> lines;
            bool fromEnd = false;
        };

        size_t encodedSize(std::string_view text) {
            size_t size = 0;
            for (unsigned char c : text) {
                bool plain = (c < 0x80 && std::isalnum(c)) || c == '-' || c == '_' || c == '.' || c == '~';
                size += plain ? 1 : 3;
            }
            return size;
        }

        Excerpt excerptOf(const Report& report) {
            Excerpt out;
            auto keep = [&out, &report](std::string_view line) {
                std::string text = clip(blb::trim(line), SUMMARY_LIMIT);
                redact(text, report.launch.token);
                if (!text.empty()) {
                    out.lines.push_back(std::move(text));
                }
            };
            std::string crash = readHead(report.crashReport, REPORT_LIMIT);
            if (!blb::trim(crash).empty()) {
                redact(crash, report.launch.token);
                out.title = std::string(I18n::tr("launch.crash.detail.crash_report"));
                out.whole = std::string(blb::trim(blb::replace_all(crash, "\r\n", "\n")));
                return out;
            }
            std::string native = readHead(report.errorLog, NATIVE_LIMIT);
            for (std::string_view line : blb::split(native, '\n')) {
                if (line.starts_with("---------------")) {
                    break;
                }
                std::string_view body = blb::trim(line);
                while (body.starts_with("#")) {
                    body = blb::trim(body.substr(1));
                }
                keep(body);
            }
            if (!out.lines.empty()) {
                out.title = std::string(I18n::tr("launch.crash.excerpt.jvm_log"));
                return out;
            }
            std::string_view tail(report.output);
            size_t end = tail.size();
            for (int seen = 0; end > 0 && seen < SUMMARY_SCAN; seen++) {
                size_t start = tail.rfind('\n', end - 1);
                size_t from = start == npos ? 0 : start + 1;
                std::string_view line = tail.substr(from, end - from);
                if (!blb::trim(line).starts_with("[b-launcher]")) {
                    keep(line);
                }
                if (start == npos) {
                    break;
                }
                end = start;
            }
            out.title = std::string(I18n::tr("launch.crash.excerpt.game_log_tail"));
            out.fromEnd = true;
            return out;
        }

        std::string duration(double seconds) {
            long long total = (long long) seconds;
            if (total < 60) {
                return I18n::trf("launch.crash.duration.seconds", total);
            }
            if (total < 3600) {
                return I18n::trf("common.duration_minutes_seconds", total / 60, total % 60);
            }
            return I18n::trf("launch.crash.duration.hours", total / 3600, total / 60 % 60);
        }

        std::string details(const Report& report) {
            const Launch& launch = report.launch;
            const blb::platform_info& host = blb::current_platform();
            std::string out = std::string(About::NAME) + " " + About::VERSION + "\n";
            auto line = [&out](std::string_view label, const std::string& value) {
                if (!value.empty()) {
                    out += I18n::trf("common.key_value", label, value);
                    out += '\n';
                }
            };
            line(I18n::tr("launch.crash.detail.time"), stamp(report.at, "%Y-%m-%d %H:%M:%S"));
            line(I18n::tr("launch.crash.detail.system"),
                 std::string(blb::os_name(host.os)) + " " + host.os_version + " " +
                         std::string(blb::arch_name(host.arch)));
            line(I18n::tr("launch.crash.detail.cpu"), I18n::trf("launch.crash.detail.cpu_threads", host.cpu_count));
            line(I18n::tr("launch.crash.detail.memory"),
                 I18n::trf("launch.crash.detail.memory_summary", megabytes(host.total_memory),
                           megabytes(blb::available_memory())));
            out += "\n";
            line(I18n::tr("launch.crash.detail.instance"), launch.name);
            line("Minecraft", launch.minecraft);
            line(I18n::tr("launch.crash.detail.loader"),
                 blb::join(launch.loaders, I18n::tr("launch.crash.list_separator")));
            line(I18n::tr("launch.crash.detail.game_dir"), blb::path_to_utf8(launch.gameDirectory));
            line("Java", launch.java);
            line(I18n::tr("launch.crash.detail.java_version"),
                 launch.javaVersion.empty() || launch.javaBits == 0
                         ? launch.javaVersion
                         : I18n::trf("launch.crash.java_bits", launch.javaVersion, launch.javaBits));
            line(I18n::tr("launch.crash.detail.max_memory"),
                 launch.memoryMb > 0 ? std::to_string(launch.memoryMb) + " MB" : std::string());
            line(I18n::tr("launch.crash.detail.exit_code"), exitText(launch.code));
            line(I18n::tr("launch.crash.detail.uptime"), duration(launch.uptime));
            line(I18n::tr("launch.crash.detail.crash_report"), blb::path_to_utf8(report.crashReport.filename()));
            if (!report.causes.empty()) {
                out += "\n" + std::string(I18n::tr("launch.crash.detail.causes_heading")) + "\n";
                for (const Cause& cause : report.causes) {
                    out += "- " + cause.title + "\n";
                    for (std::string_view part : blb::split(cause.detail, '\n')) {
                        out += "  " + std::string(part) + "\n";
                    }
                }
            }
            if (!report.summary.empty()) {
                out += "\n" + std::string(I18n::tr("launch.crash.detail.summary_heading")) + "\n" + report.summary +
                        "\n";
            }
            std::vector<std::string> mods;
            for (const auto& [name, stat] : blb::fs::list_directory(launch.gameDirectory / "mods")) {
                if (!stat.is_directory) {
                    mods.push_back(name);
                }
            }
            if (!mods.empty()) {
                std::sort(mods.begin(), mods.end());
                out += "\n" + I18n::trf("launch.crash.detail.mods_heading", mods.size()) + "\n";
                for (const std::string& name : mods) {
                    out += name + "\n";
                }
            }
            return out;
        }

        std::string bundle(const Report& report, const std::filesystem::path& target) {
            std::filesystem::path partial = blb::fs::temp_sibling(target);
            blb::result<blb::zip_writer> made = blb::zip_writer::create(partial);
            if (!made) {
                return made.err().message;
            }
            blb::zip_writer zip = std::move(*made);
            std::string problem;
            auto add = [&](const std::string& name, const std::string& data) {
                if (problem.empty()) {
                    if (blb::result<void> added = zip.add_buffer(name, data); !added) {
                        problem = added.err().message;
                    }
                }
            };
            auto attach = [&](const std::filesystem::path& file) {
                if (file.empty()) {
                    return;
                }
                std::string data = readTail(file, FILE_LIMIT);
                redact(data, report.launch.token);
                if (!data.empty()) {
                    add(blb::path_to_utf8(file.filename()), data);
                }
            };
            add("launcher-info.txt", details(report));
            add("game-output.log", report.output);
            attach(report.crashReport);
            attach(report.errorLog);
            for (const char* name : {"latest.log", "debug.log"}) {
                std::filesystem::path file = report.launch.gameDirectory / "logs" / name;
                if (fresh(file, report.launch.since)) {
                    attach(file);
                }
            }
            if (blb::result<void> closed = zip.close(); !closed && problem.empty()) {
                problem = closed.err().message;
            }
            if (problem.empty()) {
                if (blb::result<void> moved = blb::fs::rename_file(partial, target); !moved) {
                    problem = moved.err().message;
                }
            }
            if (!problem.empty()) {
                (void) blb::fs::remove_file(partial);
            }
            return problem;
        }

        struct Share {
            std::string_view titleKey;
            std::string content;
        };

        struct Shared {
            std::string_view titleKey;
            std::string link;
        };

        bool sharing = false;
        std::weak_ptr<const Report> sharingReport;
        std::weak_ptr<const Report> sharedReport;
        Shared shared;

        struct Inquiry {
            std::shared_ptr<const Report> report;
            std::string key;
            std::function<bool()> dialogOpen;
            Continuation open;
            std::chrono::steady_clock::time_point openAt;
        };
        Inquiry waiting;

        std::string opening(const Report& report) {
            const Launch& launch = report.launch;
            const blb::platform_info& host = blb::current_platform();
            std::string text = std::string(I18n::tr("launch.crash.ai.intro")) + "\n\n";
            std::string game = "Minecraft " + launch.minecraft;
            std::string_view sep = I18n::tr("launch.crash.list_separator");
            for (const std::string& loader : launch.loaders) {
                game += sep;
                game += loader;
            }
            text += I18n::trf("launch.crash.ai.game_version", game) + "\n";
            if (!launch.javaVersion.empty()) {
                std::string javaInfo = launch.javaBits > 0
                        ? I18n::trf("launch.crash.java_bits", launch.javaVersion, launch.javaBits)
                        : launch.javaVersion;
                text += (launch.memoryMb > 0 ? I18n::trf("launch.crash.ai.java_with_memory", javaInfo, launch.memoryMb)
                                             : I18n::trf("launch.crash.ai.java", javaInfo)) +
                        "\n";
            }
            std::string system = std::string(blb::os_name(host.os)) + " " + host.os_version + " " +
                    std::string(blb::arch_name(host.arch));
            text += I18n::trf("common.key_value", I18n::tr("launch.crash.detail.system"), system) + "\n";
            text += I18n::trf("common.key_value", I18n::tr("launch.crash.detail.exit_code"),
                              exitText(launch.code)) +
                    "\n";
            if (!report.causes.empty()) {
                text += std::string(I18n::tr("launch.crash.ai.diagnosis_heading")) + "\n";
                std::string_view detailSep = I18n::tr("launch.crash.ai.detail_separator");
                for (const Cause& cause : report.causes) {
                    text += I18n::trf("launch.crash.ai.cause_item", cause.title,
                                      blb::replace_all(cause.detail, "\n", detailSep)) +
                            "\n";
                }
            }
            return text;
        }

        std::string question(const Report& report, const Shared& link, size_t limit) {
            std::string text = opening(report);
            if (!link.link.empty()) {
                if (!report.summary.empty()) {
                    text += I18n::trf("launch.crash.ai.error_summary", report.summary) + "\n";
                }
                return text + "\n" + I18n::trf("launch.crash.ai.full_log_link", I18n::tr(link.titleKey), link.link) +
                        "\n";
            }
            Excerpt excerpt = excerptOf(report);
            std::string head = "\n" + I18n::trf("launch.crash.ai.excerpt_heading", excerpt.title) + "\n```\n";
            if (!excerpt.whole.empty()) {
                return text + head + excerpt.whole + "\n```\n";
            }
            if (!report.summary.empty()) {
                text += I18n::trf("launch.crash.ai.error_summary", report.summary) + "\n";
            }
            std::string foot = "\n```\n";
            size_t used = encodedSize(text) + encodedSize(head) + encodedSize(foot);
            std::vector<std::string> kept;
            for (const std::string& line : excerpt.lines) {
                size_t cost = encodedSize(line) + 3;
                if (used + cost > limit) {
                    break;
                }
                kept.push_back(line);
                used += cost;
            }
            if (excerpt.fromEnd) {
                std::reverse(kept.begin(), kept.end());
            }
            if (!kept.empty()) {
                text += head + blb::join(kept, "\n") + foot;
            }
            return text;
        }

        std::string fitted(std::string_view text, bool fromEnd) {
            size_t lines = 0;
            if (!fromEnd) {
                size_t end = 0;
                while (end < text.size() && lines < SHARE_LINES) {
                    size_t at = text.find('\n', end);
                    size_t next = at == npos ? text.size() : at + 1;
                    if (next > SHARE_BYTES) {
                        break;
                    }
                    end = next;
                    lines++;
                }
                return std::string(text.substr(0, end));
            }
            size_t start = text.size();
            if (start > 0 && text[start - 1] == '\n') {
                start--;
            }
            size_t keep = text.size();
            while (start > 0 && lines < SHARE_LINES) {
                size_t at = text.rfind('\n', start - 1);
                size_t from = at == npos ? 0 : at + 1;
                if (text.size() - from > SHARE_BYTES) {
                    break;
                }
                keep = from;
                lines++;
                if (at == npos) {
                    break;
                }
                start = at;
            }
            return std::string(text.substr(keep));
        }

        Share shareable(const Report& report) {
            std::string crash = readHead(report.crashReport, SHARE_BYTES);
            if (!blb::trim(crash).empty()) {
                redact(crash, report.launch.token);
                return {I18n::trKey("launch.crash.share.crash_report"), fitted(crash, false)};
            }
            return {I18n::trKey("launch.crash.share.game_log"), fitted(report.output, true)};
        }

        std::string upload(const std::string& content, blb::cancellation_token token) {
            nlohmann::json body = {{"content", content}, {"source", About::NAME}};
            blb::net::http_request request;
            request.method = "POST";
            request.url = SHARE_URL;
            request.headers = {{"Content-Type", "application/json"}, {"Accept", "application/json"}};
            request.body = body.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
            request.timeout = std::chrono::milliseconds(30000);
            blb::result<blb::net::http_response> response = blb::net::http_send(request, token);
            if (!response || !response->ok()) {
                return {};
            }
            nlohmann::json reply = nlohmann::json::parse(response->body, nullptr, false);
            if (reply.is_discarded() || !reply.is_object() || !blb::json_bool(reply, "success")) {
                return {};
            }
            std::string link = blb::json_text(reply, "url");
            return link.rfind("https://", 0) == 0 ? link : std::string();
        }

        void finish(const std::shared_ptr<const Report>& report, const Shared& result);

        void startShare(std::shared_ptr<const Report> report) {
            sharing = true;
            sharingReport = report;
            tasks.run(
                    [report](blb::cancellation_token token) -> Continuation {
                        Share share = shareable(*report);
                        Shared result{share.titleKey,
                                      share.content.empty() ? std::string() : upload(share.content, token)};
                        return [report, result] { finish(report, result); };
                    },
                    [report](const std::string&) -> Continuation { return [report] { finish(report, Shared{}); }; });
        }

        void sendQuestion(const Shared& result) {
            std::string prompt = question(*waiting.report, result, AskAi::budget(waiting.key));
            waiting.open = AskAi::ask(waiting.key, prompt);
            if (waiting.open) {
                waiting.dialogOpen = nullptr;
                waiting.openAt = std::chrono::steady_clock::now() + std::chrono::seconds(3);
            } else {
                cancelAsk();
            }
        }

        void finish(const std::shared_ptr<const Report>& report, const Shared& result) {
            sharing = false;
            sharingReport.reset();
            sharedReport = report;
            shared = result;
            if (!asking() || waiting.open) {
                return;
            }
            if (waiting.report != report) {
                startShare(waiting.report);
                return;
            }
            if (result.link.empty()) {
                Notices::add(Notices::Kind::Info, std::string(I18n::tr("launch.crash.upload_fallback")), 4000);
            }
            sendQuestion(result);
        }
    }

    std::shared_ptr<const Report> examine(Launch launch, std::string output) {
        if (launch.code == 0 && findCrashMarker(output) == npos) {
            return nullptr;
        }
        auto report = std::make_shared<Report>();
        report->at = std::chrono::system_clock::now();
        redact(output, launch.token);
        report->crashReport = crashReportOf(launch, output);
        report->errorLog = errorLogOf(launch);
        std::string crash = readHead(report->crashReport, REPORT_LIMIT);
        std::string native = readHead(report->errorLog, NATIVE_LIMIT);
        std::string_view tail(output);
        if (tail.size() > OUTPUT_LIMIT) {
            tail.remove_prefix(tail.size() - OUTPUT_LIMIT);
        }
        report->causes = diagnose(launch, crash, native, tail);
        report->summary = summaryOf(crash, native, tail);
        report->output = std::move(output);
        report->launch = std::move(launch);
        return report;
    }

    std::string exitText(int code) {
        if (code > -256 && code < 65536) {
            return std::to_string(code);
        }
        char hex[16];
        std::snprintf(hex, sizeof(hex), "0x%08X", (unsigned) code);
        return I18n::trf("common.paren_note", code, std::string_view(hex));
    }

    std::string fileName(const Report& report) {
        std::string name = blb::fs::filter_filename(report.launch.name, '_');
        return (name.empty() ? std::string("minecraft") : name) + "-crash-" + stamp(report.at, "%Y%m%d-%H%M%S") +
                ".zip";
    }

    bool autoUpload() {
        return blb::json_bool(Config::data(), "crashUpload", true);
    }

    void setAutoUpload(bool on) {
        Config::data()["crashUpload"] = on;
        Config::save();
    }

    void share(std::shared_ptr<const Report> report) {
        if (report == nullptr || sharing || uploadOf(report) == Upload::Done) {
            return;
        }
        startShare(std::move(report));
    }

    Upload uploadOf(const std::shared_ptr<const Report>& report) {
        if (report == nullptr) {
            return Upload::None;
        }
        if (sharing && sharingReport.lock() == report) {
            return Upload::Running;
        }
        if (sharedReport.lock() == report) {
            return shared.link.empty() ? Upload::Failed : Upload::Done;
        }
        return Upload::None;
    }

    std::string linkOf(const std::shared_ptr<const Report>& report) {
        return report != nullptr && sharedReport.lock() == report ? shared.link : std::string();
    }

    void ask(std::shared_ptr<const Report> report, const std::string& key, std::function<bool()> dialogOpen) {
        if (report == nullptr || asking() || !dialogOpen || !dialogOpen()) {
            return;
        }
        waiting = {report, key, std::move(dialogOpen), {}, {}};
        if (uploadOf(report) == Upload::Done) {
            sendQuestion(shared);
        } else if (!sharing) {
            startShare(std::move(report));
        }
    }

    void cancelAsk() {
        waiting = {};
    }

    bool asking() {
        return waiting.report != nullptr;
    }

    void save(std::shared_ptr<const Report> report, const std::filesystem::path& target) {
        if (busy || report == nullptr) {
            return;
        }
        busy = true;
        tasks.run(
                [report, target](blb::cancellation_token) -> Continuation {
                    std::string problem = bundle(*report, target);
                    return [problem, target] {
                        busy = false;
                        if (!problem.empty()) {
                            Notices::add(Notices::Kind::Failed, I18n::trf("launch.crash.export_failed", problem), 5000);
                            return;
                        }
                        Notices::add(Notices::Kind::Done, std::string(I18n::tr("launch.crash.exported")), 3000);
                        Platform::reveal(target);
                    };
                },
                [](const std::string& error) -> Continuation {
                    return [error] {
                        busy = false;
                        Notices::add(Notices::Kind::Failed, I18n::trf("launch.crash.export_failed", error), 5000);
                    };
                });
    }

    bool saving() {
        return busy;
    }

    void poll() {
        if (asking() && !waiting.open && !waiting.dialogOpen()) {
            cancelAsk();
        }
        tasks.poll();
        if (waiting.open && std::chrono::steady_clock::now() >= waiting.openAt) {
            Continuation open = std::move(waiting.open);
            cancelAsk();
            open();
        }
    }

    void shutdown() {
        cancelAsk();
        tasks.stop();
    }
}
