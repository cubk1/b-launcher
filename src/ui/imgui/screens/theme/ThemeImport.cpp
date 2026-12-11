#include "ui/imgui/screens/theme/ThemeImport.h"

#include "app/system/Notices.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/shell/Dialog.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/theme/ThemeAssets.h"
#include "ui/imgui/screens/theme/ThemePreview.h"
#include "ui/imgui/screens/theme/ThemeRuntime.h"
#include "ui/imgui/screens/theme/ThemeShaders.h"
#include "ui/imgui/screens/theme/ThemeStore.h"

#include <core/base/fs.hpp>
#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>
#include <core/base/zip.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace ThemeImport {

    namespace blb = b_launcher_base;

    namespace {
        constexpr size_t MAX_FILES = 512;
        constexpr std::uint64_t MAX_TOTAL = (std::uint64_t) 64 << 20;
        constexpr std::uint64_t MAX_TEXT = (std::uint64_t) 1 << 20;
        constexpr std::uint64_t MAX_SOUND = (std::uint64_t) 1 << 20;
        const char* const ALLOWED[] = {".json", ".js",  ".png",  ".jpg", ".jpeg", ".ttf",
                                       ".otf",  ".ttc", ".glsl", ".txt", ".wav"};
        const char* const TEXTS[] = {".json", ".js", ".glsl", ".txt"};
        const char* const SOUNDS[] = {".wav"};
        const char* const REPLACE_DIALOG = "theme#replace";

        struct Staged {
            std::string id;
            std::string name;
        };

        struct Result {
            std::filesystem::path staging;
            std::vector<Staged> themes;
            std::string error;
        };

        std::thread worker;
        std::mutex lock;
        std::shared_ptr<Result> finished;
        bool working = false;

        std::filesystem::path staging;
        std::vector<Staged> conflicts;

        std::string watchedId;
        std::filesystem::file_time_type watchedStamp;
        bool watchChanged = false;
        std::chrono::steady_clock::time_point nextWatch;
        std::chrono::steady_clock::time_point changedAt;

        std::string lower(std::string text) {
            for (char& c : text) {
                if (c >= 'A' && c <= 'Z') {
                    c = (char) (c - 'A' + 'a');
                }
            }
            return text;
        }

        bool endsWith(const std::string& name, const char* const* list, size_t count) {
            std::string low = lower(name);
            for (size_t i = 0; i < count; i++) {
                if (low.ends_with(list[i])) {
                    return true;
                }
            }
            return false;
        }

        std::string sanitize(const std::string& raw) {
            std::string out;
            for (char c : lower(raw)) {
                bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
                out += ok ? c : '-';
            }
            while (!out.empty() && (out[0] == '.' || out[0] == '_' || out[0] == '-')) {
                out.erase(out.begin());
            }
            if (out.size() > 48) {
                out.resize(48);
            }
            return out.empty() ? std::string("theme") : out;
        }

        std::string unique(std::string id, const std::set<std::string>& taken,
                           const std::set<std::string>& builtIns) {
            if (builtIns.count(id) != 0) {
                id += "-user";
            }
            std::string next = id;
            for (int n = 2; taken.count(next) != 0; n++) {
                next = id + "-" + std::to_string(n);
            }
            return next;
        }

        std::vector<std::string> roots(const std::vector<blb::zip_entry>& files) {
            std::vector<std::string> out;
            for (const blb::zip_entry& entry : files) {
                if (entry.name == "theme.json") {
                    return {""};
                }
            }
            for (const blb::zip_entry& entry : files) {
                const std::string& name = entry.name;
                if (name.ends_with("/theme.json") && std::count(name.begin(), name.end(), '/') == 1) {
                    out.push_back(name.substr(0, name.size() - 10));
                }
            }
            return out;
        }

        Result work(const std::filesystem::path& zip, const std::set<std::string>& builtIns) {
            Result result;
            auto reader = blb::zip_reader::open(zip);
            if (!reader) {
                result.error = std::string(I18n::tr("ui.theme.import.open_archive_failed"));
                return result;
            }
            auto entries = reader->entries();
            if (!entries) {
                result.error = std::string(I18n::tr("ui.theme.import.read_archive_failed"));
                return result;
            }
            std::vector<blb::zip_entry> files;
            std::uint64_t total = 0;
            for (const blb::zip_entry& entry : *entries) {
                if (entry.directory) {
                    continue;
                }
                if (!blb::fs::safe_relative(entry.name)) {
                    result.error = std::string(I18n::tr("ui.theme.import.unsafe_path"));
                    return result;
                }
                if (entry.size > MAX_TOTAL || total > MAX_TOTAL - entry.size) {
                    result.error = std::string(I18n::tr("ui.theme.import.total_too_large"));
                    return result;
                }
                total += entry.size;
                files.push_back(entry);
            }
            if (files.size() > MAX_FILES) {
                result.error = std::string(I18n::tr("ui.theme.import.too_many_files"));
                return result;
            }
            std::vector<std::string> prefixes = roots(files);
            if (prefixes.empty()) {
                result.error = std::string(I18n::tr("ui.theme.import.missing_manifest"));
                return result;
            }
            std::set<std::string> taken;
            result.staging = ThemeStore::folder() / (".import-" + blb::random_bytes_hex(6));
            for (const std::string& prefix : prefixes) {
                std::string id =
                        sanitize(prefix.empty() ? blb::path_to_utf8(zip.stem()) : prefix.substr(0, prefix.size() - 1));
                id = unique(id, taken, builtIns);
                taken.insert(id);
                std::filesystem::path root = result.staging / id;
                std::string name = id;
                for (const blb::zip_entry& entry : files) {
                    if (entry.name.rfind(prefix, 0) != 0) {
                        continue;
                    }
                    std::string relative = entry.name.substr(prefix.size());
                    if (!endsWith(relative, ALLOWED, std::size(ALLOWED))) {
                        continue;
                    }
                    if ((endsWith(relative, TEXTS, std::size(TEXTS)) && entry.size > MAX_TEXT) ||
                        (endsWith(relative, SOUNDS, std::size(SOUNDS)) && entry.size > MAX_SOUND)) {
                        result.error = I18n::trf("ui.theme.file_too_large", relative);
                        return result;
                    }
                    std::filesystem::path target = root / blb::path_from_utf8(relative);
                    if (!blb::fs::is_inside(root, target)) {
                        result.error = std::string(I18n::tr("ui.theme.import.unsafe_path"));
                        return result;
                    }
                    std::error_code ec;
                    std::filesystem::create_directories(target.parent_path(), ec);
                    if (!reader->extract(entry.name, target)) {
                        result.error = I18n::trf("ui.theme.import.extract_file_failed", relative);
                        return result;
                    }
                    if (relative == "theme.json") {
                        auto text = blb::fs::read_file(target);
                        nlohmann::json doc =
                                text ? nlohmann::json::parse(*text, nullptr, false, true) : nlohmann::json();
                        auto label = doc.is_object() ? doc.find("name") : doc.end();
                        if (doc.is_object() && label != doc.end() && label->is_string()) {
                            name = label->get<std::string>();
                        }
                    }
                }
                result.themes.push_back({id, name});
            }
            return result;
        }

        void clearStaging() {
            if (!staging.empty()) {
                std::error_code ec;
                std::filesystem::remove_all(staging, ec);
                staging.clear();
            }
        }

        bool pendingReload = false;

        void refreshed(bool current, bool deferReload = false) {
            ThemeStore::rescan();
            ThemePreview::forget();
            if (current) {
                if (deferReload) {
                    pendingReload = true;
                } else {
                    ThemeShaders::reset();
                    ThemeAssets::reset();
                    ThemeRuntime::reload();
                }
            }
        }

        void install(const Staged& theme, bool replace, bool deferReload = false) {
            std::error_code ec;
            std::filesystem::path target = ThemeStore::folder() / theme.id;
            std::filesystem::path backup;
            bool hadTarget = replace && std::filesystem::exists(target, ec);
            if (hadTarget) {
                backup = ThemeStore::folder() / (".backup-" + blb::random_bytes_hex(6));
                std::filesystem::rename(target, backup, ec);
                if (ec) {
                    Notices::add(Notices::Kind::Failed, I18n::trf("ui.theme.import.install_failed", theme.name), 4000);
                    return;
                }
            }
            std::filesystem::rename(staging / theme.id, target, ec);
            if (ec) {
                if (hadTarget) {
                    std::error_code restoreEc;
                    std::filesystem::rename(backup, target, restoreEc);
                }
                Notices::add(Notices::Kind::Failed, I18n::trf("ui.theme.import.install_failed", theme.name), 4000);
                return;
            }
            if (hadTarget) {
                std::filesystem::remove_all(backup, ec);
            }
            refreshed(replace && ThemeRuntime::current() == theme.id, deferReload);
            Notices::add(Notices::Kind::Done, I18n::trf("ui.theme.import.imported_notice", theme.name), 3000);
        }

        void askNext();

        void replaceBody(float x, float y, float w, float h) {
            if (conflicts.empty()) {
                return;
            }
            const Staged& theme = conflicts.front();
            UiRender::textY(std::string(I18n::tr("ui.theme.import.replace_title")), x + 20.0f, y + 16.0f, 24.0f,
                            UiTheme::textPrimary(), UiFont::BOLD, UiWidgets::TEXT_TITLE);
            std::vector<std::string> lines = UiFont::wrap(I18n::trf("ui.theme.import.replace_prompt", theme.id),
                                                          UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, w - 40.0f);
            float lineY = y + 50.0f;
            float buttonY = y + h - 20.0f - Page::FIELD_H;
            for (size_t i = 0; i < lines.size() && i < 2 && lineY + 20.0f <= buttonY; i++) {
                std::string shown = i == 1 && lines.size() > 2
                        ? UiFont::fitEnd(lines[i] + "...", UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, w - 40.0f)
                        : lines[i];
                UiRender::textY(shown, x + 20.0f, lineY, 20.0f, UiTheme::textSecondary(), UiFont::MEDIUM,
                                UiWidgets::TEXT_CONTROL);
                lineY += 20.0f;
            }
            std::string skipText(I18n::tr("common.skip"));
            std::string okText(I18n::tr("ui.theme.import.replace_ok"));
            float okW = std::max(88.0f, Page::buttonWidth(okText));
            float skipW = std::max(84.0f, Page::buttonWidth(skipText));
            float okX = x + w - 20.0f - okW;
            float skipX = okX - 8.0f - skipW;
            if (Page::button("theme#replace#skip", skipText, skipX, buttonY, skipW, false, false)) {
                std::error_code ec;
                std::filesystem::remove_all(staging / theme.id, ec);
                conflicts.erase(conflicts.begin());
                Dialog::close();
                askNext();
                return;
            }
            if (Page::button("theme#replace#ok", okText, okX, buttonY, okW, true, false)) {
                Staged chosen = theme;
                conflicts.erase(conflicts.begin());
                install(chosen, true, true);
                Dialog::close();
                askNext();
            }
        }

        void askNext() {
            if (conflicts.empty()) {
                clearStaging();
                return;
            }
            Dialog::open(REPLACE_DIALOG, 440.0f, 152.0f, replaceBody, [] {
                if (!conflicts.empty() && !Dialog::isOpen(REPLACE_DIALOG)) {
                    for (const Staged& left : conflicts) {
                        std::error_code ec;
                        std::filesystem::remove_all(staging / left.id, ec);
                    }
                    conflicts.clear();
                    clearStaging();
                }
            });
        }

        std::filesystem::file_time_type newest(const std::filesystem::path& folder) {
            std::filesystem::file_time_type latest{};
            std::error_code ec;
            int seen = 0;
            for (std::filesystem::recursive_directory_iterator it(folder, ec), end; !ec && it != end && seen < 512;
                 it.increment(ec), seen++) {
                std::filesystem::file_time_type stamp = it->last_write_time(ec);
                if (!ec && stamp > latest) {
                    latest = stamp;
                }
            }
            return latest;
        }

        void watch() {
            const std::string& id = ThemeRuntime::current();
            if (id.empty() || ThemeStore::builtIn(id) || ThemeStore::find(id) == nullptr) {
                watchedId.clear();
                return;
            }
            auto now = std::chrono::steady_clock::now();
            if (now < nextWatch) {
                return;
            }
            nextWatch = now + std::chrono::milliseconds(500);
            const ThemeStore::Entry* entry = ThemeStore::find(id);
            std::error_code ec;
            std::filesystem::file_time_type latest = entry != nullptr && !entry->zip.empty()
                    ? std::filesystem::last_write_time(entry->zip, ec)
                    : newest(ThemeStore::folder() / id);
            if (id != watchedId) {
                watchedId = id;
                watchedStamp = latest;
                watchChanged = false;
                return;
            }
            if (latest != watchedStamp) {
                watchedStamp = latest;
                watchChanged = true;
                changedAt = now;
                return;
            }
            if (watchChanged && now - changedAt >= std::chrono::milliseconds(300)) {
                watchChanged = false;
                refreshed(true);
            }
        }
    }

    bool looksLikeTheme(const std::filesystem::path& zip) {
        auto reader = blb::zip_reader::open(zip);
        if (!reader) {
            return false;
        }
        auto entries = reader->entries();
        return entries && !roots(*entries).empty();
    }

    void start(const std::filesystem::path& zip) {
        if (working) {
            Notices::add(Notices::Kind::Failed, std::string(I18n::tr("ui.theme.import.busy")), 3000);
            return;
        }
        working = true;
        if (worker.joinable()) {
            worker.join();
        }
        std::set<std::string> builtIns;
        for (const ThemeStore::Entry& entry : ThemeStore::entries()) {
            if (entry.builtIn) {
                builtIns.insert(entry.id);
            }
        }
        worker = std::thread([zip, builtIns = std::move(builtIns)] {
            auto result = std::make_shared<Result>(work(zip, builtIns));
            std::lock_guard<std::mutex> guard(lock);
            finished = result;
        });
    }

    bool busy() {
        return working;
    }

    void poll() {
        if (pendingReload) {
            pendingReload = false;
            ThemeShaders::reset();
            ThemeAssets::reset();
            ThemeRuntime::reload();
        }
        std::shared_ptr<Result> result;
        {
            std::lock_guard<std::mutex> guard(lock);
            result.swap(finished);
        }
        if (result) {
            working = false;
            if (worker.joinable()) {
                worker.join();
            }
            if (!result->error.empty()) {
                std::error_code ec;
                std::filesystem::remove_all(result->staging, ec);
                Notices::add(Notices::Kind::Failed, I18n::trf("ui.theme.import.failed_notice", result->error), 5000);
            } else {
                clearStaging();
                staging = result->staging;
                conflicts.clear();
                for (const Staged& theme : result->themes) {
                    std::error_code ec;
                    if (std::filesystem::exists(ThemeStore::folder() / theme.id, ec)) {
                        conflicts.push_back(theme);
                    } else {
                        install(theme, false);
                    }
                }
                askNext();
            }
        }
        watch();
    }

    void shutdown() {
        if (worker.joinable()) {
            worker.join();
        }
        std::lock_guard<std::mutex> guard(lock);
        if (finished) {
            std::error_code ec;
            std::filesystem::remove_all(finished->staging, ec);
            finished.reset();
        }
        clearStaging();
    }
}
