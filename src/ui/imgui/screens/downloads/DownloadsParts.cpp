#include "ui/imgui/screens/downloads/DownloadsParts.h"
#include "ui/imgui/screens/downloads/DownloadsScreenInternal.h"
#include "ui/imgui/screens/downloads/Prerequisites.h"
#include "ui/imgui/screens/downloads/SourceMarks.h"
#include "ui/imgui/screens/home/WebImages.h"
#include "ui/imgui/screens/instances/NewInstanceScreen.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "app/downloads/ModNames.h"
#include "app/downloads/Modrinth.h"
#include "app/downloads/ProjectBrowser.h"
#include "app/downloads/ProjectInstaller.h"
#include "app/instances/Instances.h"
#include "app/instances/ModManager.h"
#include "app/system/Catalog.h"
#include "app/system/Platform.h"

#include "ui/imgui/gl/ShaderUtil.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/value/Bind.h"

#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <optional>
#include <string_view>

namespace DownloadsParts {

    namespace {
        long long daysFromCivil(int y, unsigned m, unsigned d) {
            y -= m <= 2;
            const int era = (y >= 0 ? y : y - 399) / 400;
            const unsigned yoe = (unsigned) (y - era * 400);
            const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
            const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
            return (long long) era * 146097 + (long long) doe - 719468;
        }

        bool parseTime(const std::string& iso, long long& seconds) {
            int y = 0;
            int mo = 0;
            int d = 0;
            int h = 0;
            int mi = 0;
            int s = 0;
            if (std::sscanf(iso.c_str(), "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &s) < 3 || mo < 1 || mo > 12) {
                return false;
            }
            seconds = daysFromCivil(y, (unsigned) mo, (unsigned) d) * 86400LL + h * 3600LL + mi * 60LL + s;
            return true;
        }
    }

    void webImage(const std::string& url, float x, float y, float w, float h, float radius, bool cover) {
        const WebImages::Image& image = WebImages::get(url);
        if (image.texture == 0 || image.width <= 0 || image.height <= 0 || w <= 0.0f || h <= 0.0f) {
            UiRender::roundRect(x, y, w, h, radius, UiTheme::surfaceRaised());
            return;
        }
        float nw = (float) image.width;
        float nh = (float) image.height;
        float dx = x;
        float dy = y;
        float dw = w;
        float dh = h;
        float u0 = 0.0f;
        float v0 = 0.0f;
        float u1 = 1.0f;
        float v1 = 1.0f;
        if (cover) {
            float s = std::max(w / nw, h / nh);
            float uSpan = w / (nw * s);
            float vSpan = h / (nh * s);
            u0 = (1.0f - uSpan) * 0.5f;
            u1 = u0 + uSpan;
            v0 = (1.0f - vSpan) * 0.5f;
            v1 = v0 + vSpan;
        } else {
            float s = std::min(w / nw, h / nh);
            dw = nw * s;
            dh = nh * s;
            dx = x + (w - dw) * 0.5f;
            dy = y + (h - dh) * 0.5f;
        }
        if (radius > 0.0f) {
            ShaderUtil::roundTex(UiRender::transformX(dx), UiRender::transformY(dy), UiRender::transformW(dw),
                                 UiRender::transformW(dh), UiRender::transformW(radius), image.texture, u0, v0, u1, v1,
                                 UiRender::applyAlpha(0xFFFFFFFFu));
        } else {
            UiRender::texture(image.texture, dx, dy, dw, dh, u0, v0, u1, v1);
        }
    }

    std::string relativeTime(const std::string& iso) {
        long long then = 0;
        if (!parseTime(iso, then)) {
            return shortDate(iso);
        }
        long long now =
                std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
                        .count();
        long long diff = std::max(0LL, now - then);
        if (diff < 60) {
            return std::string(I18n::tr("ui.downloads.time.just_now"));
        }
        if (diff < 3600) {
            return I18n::trf("ui.downloads.time.minutes_ago", diff / 60);
        }
        if (diff < 86400) {
            return I18n::trf("ui.downloads.time.hours_ago", diff / 3600);
        }
        if (diff < 86400LL * 30) {
            return I18n::trf("ui.downloads.time.days_ago", diff / 86400);
        }
        if (diff < 86400LL * 365) {
            return I18n::trf("ui.downloads.time.months_ago", diff / (86400LL * 30));
        }
        return I18n::trf("ui.downloads.time.years_ago", diff / (86400LL * 365));
    }

    std::string shortDate(const std::string& iso) {
        return iso.substr(0, std::min<size_t>(10, iso.size()));
    }

    std::vector<std::string> gameRanges(const std::vector<std::string>& versions) {
        std::vector<std::string> out;
        if (versions.empty()) {
            return out;
        }
        std::vector<std::string> releases;
        for (const auto& version : Catalog::minecraft().list) {
            if (version.type == "release") {
                releases.push_back(version.id);
            }
        }
        std::map<std::string, int> index;
        for (size_t i = 0; i < releases.size(); i++) {
            index.emplace(releases[i], (int) i);
        }
        std::vector<int> found;
        for (const std::string& version : versions) {
            auto it = index.find(version);
            if (it != index.end()) {
                found.push_back(it->second);
            }
        }
        if (found.empty()) {
            out.push_back(versions.size() == 1 ? versions.front() : versions.front() + "–" + versions.back());
            return out;
        }
        std::sort(found.begin(), found.end());
        found.erase(std::unique(found.begin(), found.end()), found.end());
        std::vector<std::pair<int, int>> groups;
        for (int i : found) {
            if (!groups.empty() && groups.back().second + 1 == i) {
                groups.back().second = i;
            } else {
                groups.emplace_back(i, i);
            }
        }
        for (const auto& [newest, oldest] : groups) {
            out.push_back(newest == oldest ? releases[(size_t) newest]
                                           : releases[(size_t) oldest] + "–" + releases[(size_t) newest]);
        }
        return out;
    }

    std::string gameRange(const std::vector<std::string>& versions, size_t limit) {
        if (versions.empty()) {
            return std::string();
        }
        std::vector<std::string> releases;
        for (const auto& version : Catalog::minecraft().list) {
            if (version.type == "release") {
                releases.push_back(version.id);
            }
        }
        std::map<std::string, int> index;
        for (size_t i = 0; i < releases.size(); i++) {
            index.emplace(releases[i], (int) i);
        }
        std::vector<int> found;
        for (const std::string& version : versions) {
            auto it = index.find(version);
            if (it != index.end()) {
                found.push_back(it->second);
            }
        }
        if (found.empty()) {
            return versions.size() == 1 ? versions.front() : versions.front() + "–" + versions.back();
        }
        std::sort(found.begin(), found.end());
        found.erase(std::unique(found.begin(), found.end()), found.end());
        std::vector<std::pair<int, int>> groups;
        for (int i : found) {
            if (!groups.empty() && groups.back().second + 1 == i) {
                groups.back().second = i;
            } else {
                groups.emplace_back(i, i);
            }
        }
        std::string out;
        std::string_view sep = I18n::tr("common.list_separator");
        for (size_t g = 0; g < groups.size(); g++) {
            if (g == limit) {
                out = I18n::trf("ui.downloads.game_range_more", out);
                break;
            }
            if (g > 0) {
                out += sep;
            }
            const auto& [newest, oldest] = groups[g];
            out += newest == oldest ? releases[(size_t) newest]
                                    : releases[(size_t) oldest] + "–" + releases[(size_t) newest];
        }
        return out;
    }

    const char* versionTypeLabel(const std::string& type) {
        if (type == "beta") {
            return I18n::tr("instances.mod_manager.channel_beta").data();
        }
        if (type == "alpha") {
            return I18n::tr("ui.downloads.version_type.alpha").data();
        }
        return I18n::tr("ui.instances.new.kind_release").data();
    }

    void typeTag(const std::string& type, float x, float centreY, float limit) {
        uint32_t ink = UiTheme::textSecondary();
        uint32_t fill = UiTheme::surfaceRaised();
        if (type == "beta" || type == "alpha") {
            ink = type == "beta" ? UiTheme::warningInk() : UiTheme::danger();
            fill = (ink & 0x00FFFFFFu) | 0x2E000000u;
        }
        tag(versionTypeLabel(type), x, centreY, limit, fill, ink);
    }

    namespace {
        bool segmentIconed(const Segment& item) {
            return item.glyph != 0 || item.mark != 0;
        }

        void segmentIcon(const Segment& item, float cx, float cy, uint32_t rest, float near) {
            if (item.mark == 0) {
                UiWidgets::icon(Ui::glyph(item.glyph), cx, cy, UiRender::mix(rest, UiTheme::accentText(), near), 11.0f);
                return;
            }
            const float size = 13.0f;
            float x = cx - size * 0.5f;
            float y = cy - size * 0.5f;
            if (item.mark == MARK_MCMOD) {
                SourceMarks::mcmod(x, y, size, rest);
                SourceMarks::mcmodColored(x, y, size, near);
                return;
            }
            Addons::Source source =
                    item.mark == MARK_CURSEFORGE ? Addons::Source::CurseForge : Addons::Source::Modrinth;
            SourceMarks::draw(source, x, y, size, UiRender::mix(rest, SourceMarks::brand(source), near));
        }

        float segmentWidth(const Segment& item, bool iconOnly = false) {
            if (iconOnly && segmentIconed(item)) {
                return 40.0f;
            }
            float w = 24.0f + UiFont::width(item.label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            if (segmentIconed(item)) {
                w += 20.0f;
            }
            if (item.count > 0) {
                w += 5.0f + UiFont::width(std::to_string(item.count), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            }
            return w;
        }
    }

    float segmentsWidth(const std::vector<Segment>& items) {
        float total = 4.0f;
        for (const Segment& item : items) {
            total += segmentWidth(item);
        }
        return total;
    }

    int segments(const std::string& owner, int current, const std::vector<Segment>& items, float x, float y,
                 bool covered, float maxWidth) {
        if (items.empty()) {
            return current;
        }
        const float h = SEGMENT_H;
        bool compact = maxWidth > 0.0f && segmentsWidth(items) > maxWidth;
        std::vector<float> starts;
        std::vector<float> widths;
        float cursor = x + 2.0f;
        int index = 0;
        for (size_t i = 0; i < items.size(); i++) {
            float w = segmentWidth(items[i], compact && items[i].id != current);
            starts.push_back(cursor);
            widths.push_back(w);
            cursor += w;
            if (items[i].id == current) {
                index = (int) i;
            }
        }
        std::string base = "downloads#segments#" + owner;
        int count = (int) items.size();
        UiRender::roundRect(x, y, cursor + 2.0f - x, h, 8.0f, UiTheme::surfaceRaised());
        float slide = std::clamp(UiState::motion(base + "#slide", (float) index, 16.0f), 0.0f, (float) (count - 1));
        int lower = std::min((int) slide, count - 1);
        int upper = std::min(lower + 1, count - 1);
        float blend = slide - (float) lower;
        float pillX = UiRender::lerp(starts[(size_t) lower], starts[(size_t) upper], blend);
        float pillW = UiRender::lerp(widths[(size_t) lower], widths[(size_t) upper], blend);
        UiRender::roundRect(pillX, y + 2.0f, pillW, h - 4.0f, 6.0f, UiTheme::surface());
        UiRender::outline(pillX, y + 2.0f, pillW, h - 4.0f, 6.0f, UiTheme::border(UiTheme::outlineSoft()));
        int next = current;
        for (size_t i = 0; i < items.size(); i++) {
            const Segment& item = items[i];
            float sx = starts[i];
            float w = widths[i];
            bool hovered = !covered && NewUi::hit(sx, y, w, h);
            float near = 1.0f - std::clamp(std::fabs(slide - (float) i), 0.0f, 1.0f);
            uint32_t rest = hovered ? UiTheme::textSecondary() : UiTheme::textMuted();
            float tx = sx + 12.0f;
            bool iconOnly = compact && item.id != current && segmentIconed(item);
            if (iconOnly) {
                segmentIcon(item, sx + w * 0.5f, y + h * 0.5f, rest, near);
                if (hovered) {
                    Page::tooltip(item.label, sx, y, w, h);
                }
                if (!covered && NewUi::click(sx, y, w, h)) {
                    UiSound::request(UiSound::TICK);
                    next = item.id;
                }
                continue;
            }
            if (segmentIconed(item)) {
                segmentIcon(item, tx + 7.0f, y + h * 0.5f, rest, near);
                tx += 20.0f;
            }
            UiRender::textY(item.label, tx, y, h, UiRender::mix(rest, UiTheme::textPrimary(), near), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
            if (item.count > 0) {
                float cx = tx + UiFont::width(item.label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 5.0f;
                UiRender::textY(std::to_string(item.count), cx, y, h, UiTheme::textFaint(), UiFont::MEDIUM,
                                UiWidgets::TEXT_SMALL);
            }
            if (!covered && item.id != current && NewUi::click(sx, y, w, h)) {
                UiSound::request(UiSound::TICK);
                next = item.id;
            }
        }
        return next;
    }

    float sectionTitle(const std::string& text, float x, float y, float w) {
        UiRender::textY(UiFont::fitEnd(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, w), x, y, 24.0f,
                        UiTheme::textPrimary(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
        return 28.0f;
    }

    using Addons::Kind;
    using Addons::Source;

    float mainX() {
        return DownloadsScreen::detail::mainX();
    }

    float mainW() {
        return DownloadsScreen::detail::mainW();
    }

    float tag(const std::string& text, float x, float centreY, float limit, uint32_t fill, uint32_t ink) {
        return DownloadsScreen::detail::tag(text, x, centreY, limit, fill, ink);
    }

    void message(const std::string& text, uint32_t color, float top, float bottom, bool loading) {
        DownloadsScreen::detail::message(text, color, top, bottom, loading);
    }

    void projectIcon(const std::string& url, float x, float y, float size, Kind kind) {
        DownloadsScreen::detail::projectIcon(url, x, y, size, kind);
    }

    uint32_t loaderImage(const std::string& loader) {
        return DownloadsScreen::detail::loaderImage(loader);
    }

    void progressRing(const std::string& id, float cx, float cy, float fraction) {
        DownloadsScreen::detail::progressRing(id, cx, cy, fraction);
    }

    void select(const std::string& id, const std::shared_ptr<Choice>& choice, float x, float y, float w, bool blocked) {
        DownloadsScreen::detail::select(id, choice, x, y, w, blocked);
    }

    void instancePicker(float x, float y, float w, bool blocked) {
        DownloadsScreen::detail::instancePicker(x, y, w, blocked);
    }

    std::shared_ptr<Choice> versionChoice() {
        return DownloadsScreen::detail::versionChoice("downloads#versionFilter",
                                                      &DownloadsScreen::detail::state.versionFilter, false);
    }

    std::shared_ptr<Choice> loaderChoice(Source source, Kind kind) {
        auto choice = std::make_shared<ModeBinding>(
                "downloads#loaderFilter",
                [] {
                    return DownloadsScreen::detail::state.loaderFilter.empty()
                            ? std::string(DownloadsScreen::detail::ANY_LOADER_OPTION)
                            : DownloadsScreen::detail::state.loaderFilter;
                },
                [](const std::string& option) {
                    DownloadsScreen::detail::state.loaderFilter =
                            option == DownloadsScreen::detail::ANY_LOADER_OPTION ? std::string() : option;
                },
                [source, kind] {
                    std::vector<std::string> tags = {DownloadsScreen::detail::ANY_LOADER_OPTION};
                    for (const std::string& loader : ProjectBrowser::loaderTags(source, kind)) {
                        tags.push_back(loader);
                    }
                    return tags;
                });
        choice->labelWith([](const std::string& option) {
            return option == DownloadsScreen::detail::ANY_LOADER_OPTION
                    ? std::string(I18n::tr("ui.downloads.filter.all_loaders"))
                    : Modrinth::label(option);
        });
        choice->icon(DownloadsScreen::detail::ANY_LOADER_OPTION, 0xf12e);
        for (const std::string& loader : ProjectBrowser::loaderTags(source, kind)) {
            if (uint32_t image = loaderImage(loader)) {
                choice->image(loader, image);
            } else {
                choice->icon(loader, 0xf12e);
            }
        }
        return choice;
    }

    std::string& versionFilter() {
        return DownloadsScreen::detail::state.versionFilter;
    }

    std::string& loaderFilter() {
        return DownloadsScreen::detail::state.loaderFilter;
    }

    const std::string& target() {
        return DownloadsScreen::detail::state.target;
    }

    std::string displayTitle(const std::string& title, Kind kind) {
        std::string chinese = ModNames::applies(kind) ? ModNames::zh(title) : std::string();
        return chinese.empty() || ModNames::original() ? title : chinese;
    }

    std::string otherTitle(const std::string& title, Kind kind) {
        std::string chinese = ModNames::applies(kind) ? ModNames::zh(title) : std::string();
        if (chinese.empty()) {
            return std::string();
        }
        return ModNames::original() ? chinese : title;
    }

    void versionAction(const Addons::Version& version, const Route& route, float right, float rowY, float rowH,
                       bool primary, bool blocked) {
        const std::string& owner = DownloadsScreen::detail::state.target;
        float centreY = rowY + rowH * 0.5f;
        Kind kind = route.kind;
        std::string taskTarget = kind == Kind::World ? owner : std::string();
        ProjectInstaller::State state = ProjectInstaller::state(version.id, taskTarget);
        if (state == ProjectInstaller::State::Running) {
            progressRing(version.id, right - 20.0f, centreY, ProjectInstaller::progress(version.id, taskTarget));
            return;
        }
        bool intoInstance = !ProjectInstaller::folder(kind).empty() || kind == Kind::World;
        bool saveAs = intoInstance && Instances::find(owner) == nullptr;
        if (!saveAs &&
            ((intoInstance && ProjectInstaller::installed(version, kind, owner)) ||
             ((kind == Kind::Modpack || kind == Kind::World) && state == ProjectInstaller::State::Done))) {
            std::string done = std::string(I18n::tr("ui.downloads.status.installed"));
            float doneW = UiFont::width(done, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            UiRender::textY(done, right - doneW, rowY, rowH, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
            UiWidgets::check(right - doneW - 12.0f, centreY, UiTheme::accent(), 9.0f);
            return;
        }
        bool replace = false;
        if (!saveAs && kind == Kind::Mod && Instances::find(owner) != nullptr) {
            ModManager::prepare(owner);
            replace = Prerequisites::installed(owner, version.source, version.projectId, nullptr);
        }
        std::string text = std::string(I18n::tr(
                saveAs                   ? I18n::key("system.platform.dialog.save_as")
                : kind == Kind::Datapack ? I18n::key("common.download")
                : replace                ? I18n::key("ui.theme.import.replace_ok")
                                         : I18n::key("ui.instances.new.install")));
        int glyph = saveAs ? 0xf0c7 : replace ? 0xf2f1 : 0xf019;
        float w = Page::buttonWidth(text, glyph);
        float x = right - w;
        std::string id = std::string("downloads#install#") + (primary ? "head#" : "") + version.id;
        if (!Page::button(id, text, x, rowY + (rowH - Page::FIELD_H) * 0.5f, w, primary, blocked, glyph)) {
            return;
        }
        const std::string& title = route.hit.title;
        const std::string& icon = route.hit.iconUrl;
        if (kind == Kind::Mod && Prerequisites::needed(version)) {
            Prerequisites::open(version, title, saveAs, owner, icon);
            return;
        }
        if (saveAs) {
            ProjectInstaller::saveAs(version, title, icon);
            return;
        }
        switch (kind) {
            case Kind::Modpack: {
                auto setup = ModpackSetup::fromProject(version, title);
                if (setup) {
                    setup->pack.iconUrl = icon;
                    NewInstanceScreen::openModpack(*setup);
                    MainWindow::showNewInstance();
                }
                break;
            }
            case Kind::Datapack: {
                const Instances::Entry* entry = Instances::find(owner);
                std::filesystem::path start =
                        entry != nullptr ? entry->gameDirectory / "saves" : Platform::userDirectory();
                if (std::optional<std::filesystem::path> folder = Platform::pickFolder(start)) {
                    ProjectInstaller::saveTo(version, *folder, title, icon);
                }
                break;
            }
            case Kind::World: ProjectInstaller::installWorld(version, title, owner, icon); break;
            default: ProjectInstaller::install(version, kind, title, owner, std::nullopt, icon); break;
        }
    }

    bool projectRow(const std::string& id, const Addons::Hit& hit, Kind kind, Source source, float x, float y, float w,
                    int index, int count, bool blocked) {
        return DownloadsScreen::detail::projectRow(id, hit, kind, source, x, y, w, index, count, blocked);
    }

    void push(const Route& route) {
        DownloadsScreen::detail::pushRoute(route);
    }

    void back() {
        DownloadsScreen::detail::popRoute();
    }

    void openProject(Source source, Kind kind, const Addons::Hit& hit) {
        Route route;
        route.source = source;
        route.kind = kind;
        route.hit = hit;
        push(route);
    }

    void openAuthor(Authors::Kind kind, const std::string& id, const std::string& name, const std::string& avatar,
                    Source source) {
        if (id.empty()) {
            return;
        }
        Route route;
        route.view = View::Author;
        route.source = source;
        route.author = kind;
        route.authorId = id;
        route.authorName = name;
        route.authorAvatar = avatar;
        push(route);
    }

    void openMcmod(const Mcmod::Ref& ref) {
        if (ref.id > 0) {
            DownloadsScreen::detail::state.pendingMcmod = ref;
        }
    }

    void follow(const std::string& url) {
        std::string rest = url;
        size_t scheme = rest.find("://");
        if (scheme != std::string::npos) {
            rest = rest.substr(scheme + 3);
        }
        rest = rest.substr(0, rest.find_first_of("?#"));
        size_t slash = rest.find('/');
        std::string host = b_launcher_base::to_lower(rest.substr(0, slash));
        std::vector<std::string> parts;
        if (slash != std::string::npos) {
            std::string path = rest.substr(slash + 1);
            size_t start = 0;
            while (start <= path.size()) {
                size_t end = path.find('/', start);
                std::string part = path.substr(start, end == std::string::npos ? std::string::npos : end - start);
                if (!part.empty()) {
                    parts.push_back(part);
                }
                if (end == std::string::npos) {
                    break;
                }
                start = end + 1;
            }
        }
        if ((host == "modrinth.com" || host == "www.modrinth.com") && parts.size() >= 2) {
            const std::string& type = parts[0];
            if (type == "user") {
                openAuthor(Authors::Kind::ModrinthUser, parts[1], parts[1], std::string(), Source::Modrinth);
                return;
            }
            if (type == "organization") {
                openAuthor(Authors::Kind::ModrinthOrganization, parts[1], parts[1], std::string(), Source::Modrinth);
                return;
            }
            if (type == "mod" || type == "modpack" || type == "resourcepack" || type == "shader" ||
                type == "datapack" || type == "plugin" || type == "project") {
                DownloadsScreen::detail::openSlug(Source::Modrinth, Modrinth::kindOf(type), parts[1]);
                return;
            }
        }
        if ((host == "curseforge.com" || host == "www.curseforge.com") && parts.size() >= 3 &&
            parts[0] == "minecraft") {
            static const std::map<std::string, Kind> classes = {
                    {"mc-mods", Kind::Mod},    {"modpacks", Kind::Modpack},    {"texture-packs", Kind::ResourcePack},
                    {"shaders", Kind::Shader}, {"data-packs", Kind::Datapack}, {"worlds", Kind::World},
            };
            auto found = classes.find(parts[1]);
            if (found != classes.end()) {
                DownloadsScreen::detail::state.pendingSlug = parts[2];
                DownloadsScreen::detail::state.pendingKind = found->second;
                DownloadsScreen::detail::state.pendingUrl = url;
                return;
            }
        }
        if ((host == "mcmod.cn" || host == "www.mcmod.cn") && parts.size() >= 2 &&
            (parts[0] == "class" || parts[0] == "modpack")) {
            Mcmod::Ref ref;
            ref.id = std::atoll(parts[1].c_str());
            ref.type = parts[0] == "class" ? "mod" : "modpack";
            ref.url = url;
            if (ref.id > 0) {
                openMcmod(ref);
                return;
            }
        }
        Platform::openUrl(url);
    }
}
