#include "ui/imgui/screens/home/Homepage.h"
#include "app/system/Customization.h"
#include "app/system/AsyncTasks.h"
#include "app/accounts/Accounts.h"
#include "app/system/About.h"
#include "app/system/Config.h"
#include "app/launch/Game.h"
#include "app/instances/Instances.h"
#include "ui/imgui/screens/shell/Appearance.h"
#include "ui/imgui/screens/shell/Logo.h"
#include "ui/imgui/screens/home/HomeWidgets.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "app/system/Platform.h"
#include "app/system/Server.h"
#include "ui/imgui/screens/home/WebImages.h"
#include "ui/imgui/screens/home/XamlView.h"

#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/Notifications.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"

#include "imgui.h"

#include <core/base/cancellation.hpp>
#include <core/base/fs.hpp>
#include <core/base/hash.hpp>
#include <core/base/i18n.hpp>
#include <core/base/json.hpp>
#include <core/base/strings.hpp>
#include <core/network/http_client.hpp>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#else
#include "app/system/PlatformPosix.h"

#include <unistd.h>
#endif

#include <algorithm>
#include <chrono>
#include <ctime>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace Homepage {

    namespace blb = b_launcher_base;

    namespace {
        using Continuation = AsyncTasks::Continuation;

        struct Preset {
            const char* id;
            const char* legacyName;
            I18n::key_id labelKey;
            const char* url;
        };

        const Preset PRESETS[] = {
                {"preset:news", "Minecraft 新闻", I18n::key("ui.home.preset.news"), "https://news.bugjump.net/"},
                {"preset:modpack_daily", "每日整合包推荐", I18n::key("ui.home.preset.modpack_daily"),
                 "https://pclsub.sodamc.com/"},
                {"preset:skin_daily", "Minecraft 皮肤推荐", I18n::key("ui.home.preset.skin_daily"),
                 "https://forgepixel.com/pcl_sub_file"},
                {"preset:modpack_engine", "整合包推荐引擎", I18n::key("ui.home.preset.modpack_engine"),
                 "https://qawsedrftgyhujiko.fun/pcl2/Custom.xaml"},
        };
        constexpr int PRESET_COUNT = (int) (sizeof(PRESETS) / sizeof(PRESETS[0]));
        const char* const OPTION_NONE = "none";
        const char* const OPTION_ANNOUNCEMENT = "announcement";
        const char* const OPTION_FILE = "file";
        const char* const OPTION_URL = "url";
        const std::string ANNOUNCEMENT_URL = Server::file("announcement.xaml");

        int findPreset(const std::string& name) {
            for (int i = 0; i < PRESET_COUNT; i++) {
                if (name == PRESETS[i].id || name == PRESETS[i].legacyName) {
                    return i;
                }
            }
            return -1;
        }

        int preset() {
            int found = findPreset(blb::json_text(Config::data(), "homepagePreset"));
            return found >= 0 ? found : 0;
        }
        constexpr float HEADER_H = 36.0f;
        constexpr float TOP_PAD = 12.0f;
        constexpr float TOP_GAP = 10.0f;
        constexpr float QUICK_GAP = 28.0f;
        constexpr float BOTTOM_PAD = 14.0f;
        constexpr float LOGO_MIN = 96.0f;
        constexpr double URL_SETTLE = 0.8;

        float columnTop = -1.0f;
        float columnBottom = -1.0f;

        float logoFaint() {
            return UiTheme::scalar(Appearance::backgroundImage() ? UiTheme::LOGO_FAINT_IMAGE
                                                                 : UiTheme::LOGO_FAINT_PLAIN);
        }

        struct View {
            std::string id;
            std::string title;
            std::string location;
            std::string text;
            std::string error;
            bool loading = false;
            std::unique_ptr<XamlView::Document> doc;
        };

        struct Modal {
            std::string title;
            std::string text;
            std::string confirm;
            std::function<void()> action;
        };

        AsyncTasks tasks;

        std::vector<std::unique_ptr<View>> views;
        bool started = false;
        int serial = 0;
        int homeRequest = 0;
        double reloadAt = -1.0;
        std::map<std::string, std::string> variables;
        bool variablesLoaded = false;
        std::deque<Modal> modals;

        void perform(const std::vector<XamlView::Action>& actions);

        void notify(const std::string& text, bool error) {
            Notifications::add(error ? Notifications::FAILED : Notifications::INFO, text, error ? 5000 : 2500);
        }

        void run(AsyncTasks::Work work) {
            tasks.run(std::move(work), [](const std::string& text) -> Continuation {
                return [text] { notify(I18n::trf("ui.home.page.error", text), true); };
            });
        }

        std::string lower(std::string text) {
            std::transform(text.begin(), text.end(), text.begin(),
                           [](unsigned char c) { return (char) std::tolower(c); });
            return text;
        }

        bool remote(const std::string& address) {
            std::string head = lower(address.substr(0, 8));
            return head.rfind("http://", 0) == 0 || head.rfind("https://", 0) == 0;
        }

        std::filesystem::path cacheFile(const std::string& address) {
            std::filesystem::path cache = Platform::cacheDirectory();
            if (cache.empty()) {
                return {};
            }
            return cache / "homepage" / (blb::to_hex(blb::sha1::digest(address)) + ".xaml");
        }

        std::optional<std::string> fetch(const std::string& address, blb::cancellation_token token,
                                         std::string& error) {
            blb::net::http_request request;
            request.url = address;
            request.headers.push_back({"User-Agent", Platform::USER_AGENT});
            request.timeout = std::chrono::seconds(30);
            auto response = blb::net::http_send(request, token);
            if (!response) {
                error = response.err().message;
                return std::nullopt;
            }
            if (!response->ok()) {
                error = "HTTP " + std::to_string(response->status);
                return std::nullopt;
            }
            return std::move(response->body);
        }

        void loadVariables() {
            if (variablesLoaded) {
                return;
            }
            variablesLoaded = true;
            const nlohmann::json& doc = Config::data();
            if (auto it = doc.find("homepageVariables"); it != doc.end() && it->is_object()) {
                for (auto entry = it->begin(); entry != it->end(); ++entry) {
                    if (entry.value().is_string()) {
                        variables[entry.key()] = entry.value().get<std::string>();
                    }
                }
            }
        }

        void saveVariables() {
            Config::data()["homepageVariables"] = variables;
            Config::save();
        }

        std::string escape(const std::string& value) {
            std::string out;
            for (char c : value) {
                switch (c) {
                    case '&': out += "&amp;"; break;
                    case '<': out += "&lt;"; break;
                    case '>': out += "&gt;"; break;
                    case '"': out += "&quot;"; break;
                    case '\'': out += "&apos;"; break;
                    default: out += c; break;
                }
            }
            return out;
        }

        std::optional<std::string> mark(const std::string& inner) {
            if (inner.rfind("variable:", 0) == 0) {
                std::string rest = inner.substr(9);
                size_t colon = rest.find(':');
                std::string name = rest.substr(0, colon);
                std::string fallback = colon == std::string::npos ? std::string() : rest.substr(colon + 1);
                auto found = variables.find(name);
                return found != variables.end() ? found->second : fallback;
            }
            if (inner == "user") {
                const blb::auth::account* account = Accounts::current();
                return account != nullptr ? account->name : std::string();
            }
            if (inner == "cur_version" || inner == "version") {
                const Instances::Entry* entry = Instances::find(Instances::selected());
                return entry != nullptr ? entry->info.id : std::string();
            }
            if (inner == "date" || inner == "time") {
                std::time_t now = std::time(nullptr);
                std::tm local{};
#if defined(_WIN32)
                localtime_s(&local, &now);
#else
                localtime_r(&now, &local);
#endif
                char text[32];
                std::strftime(text, sizeof(text), inner == "date" ? "%Y/%m/%d" : "%H:%M:%S", &local);
                return std::string(text);
            }
            if (inner == "path") {
                return blb::path_to_utf8(Platform::exeDirectory());
            }
            return std::nullopt;
        }

        std::string replaceMarks(const std::string& text) {
            std::string out;
            out.reserve(text.size());
            size_t i = 0;
            while (i < text.size()) {
                if (text[i] == '{') {
                    size_t end = text.find('}', i);
                    if (end != std::string::npos && end - i < 256) {
                        if (std::optional<std::string> value = mark(text.substr(i + 1, end - i - 1))) {
                            out += escape(*value);
                            i = end + 1;
                            continue;
                        }
                    }
                }
                out += text[i++];
            }
            return out;
        }

        void rebuild(View& view) {
            auto doc = std::make_unique<XamlView::Document>();
            view.error.clear();
            if (!doc->load(replaceMarks(view.text), view.id + "#" + std::to_string(++serial))) {
                view.error = I18n::trf(view.title.empty() ? I18n::key("ui.home.page.invalid_home")
                                                          : I18n::key("ui.home.page.invalid_page"),
                                       doc->error());
                view.doc.reset();
                return;
            }
            view.doc = std::move(doc);
        }

        View& home() {
            if (views.empty()) {
                views.push_back(std::make_unique<View>());
                views.front()->id = "home";
            }
            return *views.front();
        }

        void loadHome() {
            View& view = home();
            view.error.clear();
            view.loading = false;
            int request = ++homeRequest;
            int kind = source();
            if (kind == SOURCE_NONE) {
                view.text.clear();
                view.location.clear();
                view.doc.reset();
                return;
            }
            if (kind == SOURCE_FILE) {
                std::string path = file();
                view.location = path;
                if (path.empty()) {
                    view.doc.reset();
                    view.error = std::string(I18n::tr("ui.home.page.no_local_file"));
                    return;
                }
                auto data = blb::fs::read_file(blb::path_from_utf8(path));
                if (!data) {
                    view.doc.reset();
                    view.error = I18n::trf("ui.home.page.read_failed", path);
                    return;
                }
                view.text = std::move(*data);
                rebuild(view);
                return;
            }
            std::string address = kind == SOURCE_PRESET ? std::string(PRESETS[preset()].url)
                    : kind == SOURCE_ANNOUNCEMENT
                    ? (Customization::announcement().empty() ? std::string(ANNOUNCEMENT_URL)
                                                             : Customization::announcement())
                    : Ui::trim(url());
            if (address != view.location) {
                view.doc.reset();
                view.text.clear();
            }
            view.location = address;
            if (address.empty()) {
                view.doc.reset();
                view.error = std::string(I18n::tr("ui.home.page.no_url"));
                return;
            }
            std::filesystem::path cached = cacheFile(address);
            if (!view.doc && !cached.empty()) {
                if (auto data = blb::fs::read_file(cached)) {
                    view.text = std::move(*data);
                    rebuild(view);
                }
            }
            view.loading = true;
            run([address, cached, request](blb::cancellation_token token) -> Continuation {
                std::string error;
                std::optional<std::string> data = fetch(address, token, error);
                if (data && !cached.empty() && blb::fs::create_directories(cached.parent_path())) {
                    (void) blb::fs::write_file_atomic(cached, *data);
                }
                return [data = std::move(data), error = std::move(error), request]() mutable {
                    if (request != homeRequest || views.empty()) {
                        return;
                    }
                    View& view = *views.front();
                    view.loading = false;
                    if (!data) {
                        if (!view.doc) {
                            view.error = I18n::trf("ui.home.page.load_home_failed", error);
                        }
                        return;
                    }
                    if (*data != view.text || !view.doc) {
                        view.text = std::move(*data);
                        rebuild(view);
                    }
                };
            });
        }

        bool isJsonPage(const std::string& address) {
            size_t end = address.find('?');
            if (end == std::string::npos) end = address.size();
            return end > 5 && lower(address.substr(end - 5, 5)) == ".json";
        }

        std::string pageUrl(const std::string& json) {
            size_t query = json.find('?');
            std::string path = json.substr(0, query);
            std::string rest = query == std::string::npos ? std::string() : json.substr(query);
            if (isJsonPage(json)) {
                path = path.substr(0, path.size() - 5) + ".xaml";
            }
            return path + rest;
        }

        void openHelp(const std::string& target) {
            std::string address = Ui::trim(target);
            if (!remote(address)) {
                notify(I18n::trf("ui.home.page.unsupported_builtin_help", address), false);
                return;
            }
            auto view = std::make_unique<View>();
            view->id = "help" + std::to_string(++serial);
            view->title = std::string(I18n::tr("ui.home.page.loading"));
            view->location = address;
            view->loading = true;
            std::string id = view->id;
            views.push_back(std::move(view));
            bool json = isJsonPage(address);
            run([address, id, json](blb::cancellation_token token) -> Continuation {
                std::string error;
                std::string title;
                std::vector<XamlView::Action> redirect;
                std::string page = address;
                if (json) {
                    if (std::optional<std::string> meta = fetch(address, token, error)) {
                        nlohmann::json doc = nlohmann::json::parse(*meta, nullptr, false);
                        if (doc.is_object()) {
                            title = blb::json_text(doc, "Title");
                            if (blb::json_bool(doc, "IsEvent") &&
                                !blb::json_text(doc, "EventType").empty()) {
                                redirect.push_back(XamlView::Action{blb::json_text(doc, "EventType"), blb::json_text(doc, "EventData")});
                            }
                        }
                    }
                    page = pageUrl(address);
                }
                std::optional<std::string> data;
                if (redirect.empty()) {
                    data = fetch(page, token, error);
                }
                return [id, title = std::move(title), data = std::move(data),
                        error = std::move(error), redirect = std::move(redirect)]() mutable {
                    for (size_t i = 0; i < views.size(); i++) {
                        if (views[i]->id != id) {
                            continue;
                        }
                        if (!redirect.empty()) {
                            views.erase(views.begin() + (long long) i);
                            perform(redirect);
                            return;
                        }
                        View& view = *views[i];
                        view.loading = false;
                        view.title = title.empty() ? std::string(I18n::tr("ui.home.page.help")) : std::move(title);
                        if (!data) {
                            view.error = I18n::trf("ui.home.page.load_page_failed", error);
                            return;
                        }
                        view.text = std::move(*data);
                        rebuild(view);
                        return;
                    }
                };
            });
        }

        void showModal(const std::string& title, const std::string& text, const std::string& confirm,
                       std::function<void()> action) {
            if (modals.size() >= 16) {
                return;
            }
            modals.push_back(Modal{title, text, confirm, std::move(action)});
        }

        void launch(const std::string& data) {
            std::string version = Ui::trim(data.substr(0, data.find('|')));
            const Instances::Entry* chosen = nullptr;
            const Instances::Entry* current = Instances::find(Instances::selected());
            if (version.empty() || (current != nullptr && current->info.id == version)) {
                chosen = current;
            }
            if (chosen == nullptr) {
                for (const Instances::Entry& entry : Instances::list()) {
                    if (entry.info.id == version) {
                        chosen = &entry;
                        break;
                    }
                }
            }
            if (chosen == nullptr) {
                notify(I18n::trf("ui.home.action.version_not_found", version), true);
                return;
            }
            if (Game::state(chosen->key) != Game::State::Idle) {
                notify(I18n::trf("launch.shortcut.already_running", chosen->info.id), false);
                return;
            }
            Instances::select(chosen->key);
            Game::launch(chosen->key);
        }

        void download(const std::string& data) {
            size_t bar = data.find('|');
            std::string address = Ui::trim(data.substr(0, bar));
            std::string name = bar == std::string::npos ? std::string() : Ui::trim(data.substr(bar + 1));
            if (address.empty()) {
                return;
            }
            if (!Platform::webUrl(address)) {
                notify(std::string(I18n::tr("ui.home.action.unsupported_download_url")), true);
                return;
            }
            if (name.empty()) {
                std::string path = address.substr(0, address.find('?'));
                size_t slash = path.find_last_of('/');
                name = slash == std::string::npos ? path : path.substr(slash + 1);
            }
            name = blb::fs::filter_filename(name);
            if (!blb::fs::safe_filename(name)) {
                name = "download";
            }
            std::wstring saveTitle = I18n::trw("ui.home.action.save_file_title");
            std::optional<std::filesystem::path> target =
                    Platform::pickSaveFile(Platform::userDirectory() / blb::path_from_utf8(name), saveTitle.c_str());
            if (!target) {
                return;
            }
            notify(I18n::trf("ui.home.action.download_started", name), false);
            std::filesystem::path path = *target;
            run([address, path](blb::cancellation_token token) -> Continuation {
                std::string error;
                std::optional<std::string> bytes = fetch(address, token, error);
                bool ok = bytes && blb::fs::write_file_atomic(path, *bytes);
                if (bytes && !ok) {
                    error = std::string(I18n::tr("ui.home.action.write_failed"));
                }
                std::string shown = Platform::display(path);
                return [ok, error = std::move(error), shown = std::move(shown)] {
                    notify(ok ? I18n::trf("ui.home.action.saved_to", shown) : I18n::trf("common.download_failed", error),
                           !ok);
                };
            });
        }

        void runFile(const std::string& data) {
            size_t bar = data.find('|');
            std::string path = Ui::trim(data.substr(0, bar));
            std::string args = bar == std::string::npos ? std::string() : Ui::trim(data.substr(bar + 1));
            if (path.empty()) {
                return;
            }
            std::string command = path + (args.empty() ? std::string() : " " + args);
            showModal(std::string(I18n::tr("ui.home.modal.run_title")),
                      I18n::trf("ui.home.modal.run_prompt", command),
                      std::string(I18n::tr("ui.home.modal.run_confirm")),
                      [path, args] {
#if defined(_WIN32)
                          std::wstring file = blb::path_from_utf8(path).wstring();
                          std::wstring parameters = Platform::widen(args);
                          ShellExecuteW(nullptr, L"open", file.c_str(),
                                        parameters.empty() ? nullptr : parameters.c_str(), nullptr, SW_SHOWNORMAL);
#else
                        if (access(path.c_str(), X_OK) != 0) {
                            Platform::open(blb::path_from_utf8(path));
                            return;
                        }
                        std::vector<std::string> command{path};
                        for (std::string& arg : blb::split_arguments(args)) {
                            command.push_back(std::move(arg));
                        }
                        Platform::spawnDetached(command);
#endif
                      });
        }

        std::string unescape(const std::string& text) {
            std::string out;
            for (size_t i = 0; i < text.size(); i++) {
                if (text[i] == '\\' && i + 1 < text.size() && text[i + 1] == 'n') {
                    out += '\n';
                    i++;
                } else {
                    out += text[i];
                }
            }
            return out;
        }

        void perform(const std::vector<XamlView::Action>& actions) {
            bool refresh = false;
            for (const XamlView::Action& action : actions) {
                std::string type = Ui::trim(action.type);
                const std::string& data = action.data;
                if (type == "打开网页") {
                    Platform::openUrl(Ui::trim(data));
                } else if (type == "复制文本") {
                    UiInput::setClipboard(data);
                    notify(std::string(I18n::tr("instances.screenshots.copied")), false);
                } else if (type == "弹出窗口") {
                    size_t bar = data.find('|');
                    std::string title =
                            bar == std::string::npos ? std::string(I18n::tr("ui.home.modal.notice_title"))
                                                     : data.substr(0, bar);
                    std::string text = bar == std::string::npos ? data : data.substr(bar + 1);
                    showModal(unescape(title), unescape(text), std::string(), nullptr);
                } else if (type == "刷新主页") {
                    if (views.size() > 1) {
                        refresh = true;
                    } else {
                        loadHome();
                    }
                } else if (type == "刷新页面" || type == "刷新帮助") {
                    refresh = true;
                } else if (type == "修改变量" || type == "写入变量") {
                    size_t bar = data.find('|');
                    std::string name = Ui::trim(data.substr(0, bar));
                    if (!name.empty()) {
                        std::string rest = bar == std::string::npos ? std::string() : data.substr(bar + 1);
                        variables[name] = rest.substr(0, rest.find('|'));
                        saveVariables();
                    }
                } else if (type == "启动游戏") {
                    launch(data);
                } else if (type == "下载文件") {
                    download(data);
                } else if (type == "打开文件" || type == "执行命令") {
                    runFile(data);
                } else if (type == "打开帮助") {
                    openHelp(data);
                } else if (type == "切换页面") {
                    std::string page = Ui::trim(data.substr(0, data.find('|')));
                    if (page == "1") {
                        MainWindow::showDownloads();
                    }
                } else if (type == "内存优化" || type == "清理垃圾") {
                    std::string feature(I18n::tr(type == "内存优化" ? I18n::key("ui.home.action.feature_memory_optimize")
                                                                    : I18n::key("ui.home.action.feature_cleanup")));
                    notify(I18n::trf("ui.home.action.no_feature", std::string(About::NAME), feature), false);
                } else if (!type.empty()) {
                    notify(I18n::trf("ui.home.action.unsupported_event", type), false);
                }
            }
            if (refresh && !views.empty() && !views.back()->text.empty()) {
                rebuild(*views.back());
            }
        }

        void drawModal(bool blocked) {
            if (modals.empty()) {
                return;
            }
            const Modal& modal = modals.front();
            MainWindow::Rect panel = MainWindow::panel();
            float panelW = panel.w;
            UiRender::roundRect(panel.x, panel.y, panelW, panel.h, 14.0f, UiTheme::modalScrim(), 1 | 4);
            float w = std::min(420.0f, panelW - 48.0f);
            std::vector<std::string> lines;
            size_t start = 0;
            while (start <= modal.text.size()) {
                size_t end = modal.text.find('\n', start);
                std::string line = modal.text.substr(start, end == std::string::npos ? std::string::npos : end - start);
                std::vector<std::string> wrapped = UiFont::wrap(line, UiFont::MEDIUM, UiWidgets::TEXT_BODY, w - 40.0f);
                if (wrapped.empty()) {
                    wrapped.push_back(std::string());
                }
                lines.insert(lines.end(), wrapped.begin(), wrapped.end());
                if (end == std::string::npos) {
                    break;
                }
                start = end + 1;
            }
            const float lineH = 21.0f;
            float h = 20.0f + 24.0f + 8.0f + lines.size() * lineH + 18.0f + Page::FIELD_H + 18.0f;
            float x = panel.x + (panelW - w) * 0.5f;
            float y = std::max(panel.y + 20.0f, panel.y + (panel.h - h) * 0.5f);
            UiRender::roundRect(x, y, w, h, 12.0f, UiTheme::surface());
            UiRender::outline(x, y, w, h, 12.0f, UiTheme::border(UiTheme::outlineSoft()));
            UiRender::textY(UiFont::fitEnd(modal.title, UiFont::BOLD, 15.0f, w - 40.0f), x + 20.0f, y + 20.0f, 24.0f,
                            UiTheme::textPrimary(), UiFont::BOLD, 15.0f);
            float ty = y + 20.0f + 24.0f + 8.0f;
            for (const std::string& line : lines) {
                UiRender::textY(line, x + 20.0f, ty, lineH, UiTheme::textSecondary(), UiFont::MEDIUM,
                                UiWidgets::TEXT_BODY);
                ty += lineH;
            }
            float by = y + h - 18.0f - Page::FIELD_H;
            float right = x + w - 20.0f;
            bool close = false;
            std::function<void()> pendingAction;
            if (modal.action) {
                std::string cancel(I18n::tr("common.cancel"));
                float confirmW = std::max(72.0f, Page::buttonWidth(modal.confirm));
                float cancelW = std::max(72.0f, Page::buttonWidth(cancel));
                if (Page::button("homepage#modal#confirm", modal.confirm, right - confirmW, by, confirmW, true,
                                 blocked)) {
                    pendingAction = modal.action;
                    close = true;
                }
                if (Page::button("homepage#modal#cancel", cancel, right - confirmW - 8.0f - cancelW, by, cancelW, false,
                                 blocked)) {
                    close = true;
                }
            } else {
                std::string ok(I18n::tr("ui.home.modal.ok"));
                float okW = std::max(72.0f, Page::buttonWidth(ok));
                if (Page::button("homepage#modal#ok", ok, right - okW, by, okW, true, blocked)) {
                    close = true;
                }
            }
            if (!blocked && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
                close = true;
            }
            if (close) {
                modals.pop_front();
                if (pendingAction) {
                    pendingAction();
                }
            }
        }

        bool backButton(float x, float y, bool blocked) {
            const float size = 28.0f;
            bool hovered = !blocked && NewUi::hit(x, y, size, size);
            float lit = UiState::motion("homepage#back", hovered ? 1.0f : 0.0f, 18.0f);
            if (lit > 0.001f) {
                UiRender::roundRect(x, y, size, size, 8.0f, UiTheme::overlay(Ui::round(14 * lit)));
            }
            UiWidgets::icon(Ui::glyph(0xf053), x + size * 0.5f, y + size * 0.5f,
                            UiRender::mix(UiTheme::textSecondary(), UiTheme::textPrimary(), lit), 11.0f);
            return Page::escape(blocked) || (!blocked && NewUi::click(x, y, size, size));
        }
    }

    int source() {
        const nlohmann::json& doc = Config::data();
        std::string value = blb::json_text(doc, "homepage", "none");
        if (value == "none") {
            return SOURCE_NONE;
        }
        if (value == "file") {
            return SOURCE_FILE;
        }
        if (value == "url") {
            return SOURCE_URL;
        }
        if (value == "announcement") {
            return SOURCE_ANNOUNCEMENT;
        }
        return SOURCE_PRESET;
    }

    std::vector<std::string> optionIds() {
        std::vector<std::string> out = {OPTION_NONE, OPTION_ANNOUNCEMENT};
        for (const Preset& item : PRESETS) {
            out.push_back(item.id);
        }
        out.push_back(OPTION_FILE);
        out.push_back(OPTION_URL);
        return out;
    }

    std::string currentOptionId() {
        switch (source()) {
            case SOURCE_NONE: return OPTION_NONE;
            case SOURCE_ANNOUNCEMENT: return OPTION_ANNOUNCEMENT;
            case SOURCE_FILE: return OPTION_FILE;
            case SOURCE_URL: return OPTION_URL;
            default: return PRESETS[preset()].id;
        }
    }

    std::string optionLabel(const std::string& optionId) {
        if (optionId == OPTION_NONE) {
            return std::string(I18n::tr("common.none"));
        }
        if (optionId == OPTION_ANNOUNCEMENT) {
            return std::string(I18n::tr("ui.home.source.announcement"));
        }
        if (optionId == OPTION_FILE) {
            return std::string(I18n::tr("ui.home.source.file"));
        }
        if (optionId == OPTION_URL) {
            return std::string(I18n::tr("ui.home.source.url"));
        }
        int found = findPreset(optionId);
        return found >= 0 ? std::string(I18n::tr(PRESETS[found].labelKey)) : optionId;
    }

    std::string presetOptionFor(const std::string& storedPreset) {
        int found = findPreset(storedPreset);
        return found >= 0 ? std::string(PRESETS[found].id) : storedPreset;
    }

    std::string storedPresetFor(const std::string& optionId) {
        int found = findPreset(optionId);
        return found >= 0 ? std::string(PRESETS[found].legacyName) : optionId;
    }

    std::string choice() {
        return optionLabel(currentOptionId());
    }

    void chooseOption(const std::string& optionId) {
        if (Customization::homepageLocked()) {
            return;
        }
        nlohmann::json& doc = Config::data();
        if (optionId == OPTION_NONE) {
            doc["homepage"] = "none";
        } else if (optionId == OPTION_ANNOUNCEMENT) {
            doc["homepage"] = "announcement";
        } else if (optionId == OPTION_FILE) {
            doc["homepage"] = "file";
        } else if (optionId == OPTION_URL) {
            doc["homepage"] = "url";
        } else {
            doc["homepage"] = "preset";
            doc["homepagePreset"] = storedPresetFor(optionId);
        }
        Config::save();
        reload();
    }

    std::string url() {
        return blb::json_text(Config::data(), "homepageUrl");
    }

    void setUrl(const std::string& value) {
        if (Customization::homepageLocked() || value == url()) {
            return;
        }
        Config::data()["homepageUrl"] = value;
        Config::save();
        if (source() == SOURCE_URL) {
            reloadAt = ImGui::GetTime() + URL_SETTLE;
        }
    }

    std::string file() {
        return blb::json_text(Config::data(), "homepageFile");
    }

    void setFile(const std::string& value) {
        if (Customization::homepageLocked()) {
            return;
        }
        Config::data()["homepageFile"] = value;
        Config::save();
        reload();
    }

    void reload() {
        reloadAt = -1.0;
        if (!started) {
            return;
        }
        WebImages::retryFailed();
        views.resize(std::min<size_t>(views.size(), 1));
        modals.clear();
        loadHome();
    }

    bool launchShown() {
        return source() == SOURCE_NONE && views.size() <= 1 && HomeWidgets::launchWidget();
    }

    bool column(float& top, float& bottom) {
        if (columnTop < 0.0f) {
            return false;
        }
        top = columnTop;
        bottom = columnBottom;
        return true;
    }

    void draw(float left, float top, float right, float bottom, float reserve, bool blocked) {
        columnTop = -1.0f;
        if (!started) {
            started = true;
            loadVariables();
            loadHome();
        }
        if (reloadAt >= 0.0 && ImGui::GetTime() >= reloadAt) {
            reload();
        }
        bool announcement = source() == SOURCE_ANNOUNCEMENT;
        if (announcement || (views.size() <= 1 && source() == SOURCE_NONE)) {
            MainWindow::Rect panel = MainWindow::panel();
            float panelLeft = panel.x;
            float panelRight = panel.x + panel.w;
            float cx = (panelLeft + panelRight) * 0.5f;
            bool covered = blocked || !modals.empty();
            if (!announcement) {
                float columnW = HomeWidgets::width(left, right);
                float listH = HomeWidgets::height(columnW);
                float columnX = cx - columnW * 0.5f;
                float floor = listH > 0.0f ? bottom - reserve : bottom;
                float gap = listH > 0.0f ? QUICK_GAP : 0.0f;
                bool logo = !HomeWidgets::launchWidget() && floor - top - listH - gap >= LOGO_MIN + TOP_PAD;
                if (logo || listH <= 0.0f) {
                    float size = std::clamp(std::min(panelRight - panelLeft, floor - top - listH - gap) * 0.46f,
                                            LOGO_MIN, 360.0f);
                    float logoY = (top + floor - size - gap - listH) * 0.5f - 8.0f;
                    Logo::brand(cx - size * 0.5f, logoY, size, logoFaint());
                    if (listH > 0.0f) {
                        HomeWidgets::draw(columnX, logoY + size + gap, columnW, covered);
                    }
                } else if (listH + 2.0f * TOP_PAD > floor - top) {
                    Page::Scroll body("homepage#widgets", top, bottom, listH + 2.0f * TOP_PAD + reserve, left,
                                      right - left);
                    bool outside = body.begin();
                    HomeWidgets::draw(columnX, body.top - body.offset + TOP_PAD, columnW, covered || outside);
                    body.end();
                } else {
                    bool low = HomeWidgets::alignBottom();
                    float y = low ? std::max(top + TOP_PAD, floor - BOTTOM_PAD - listH)
                                  : top + std::max(TOP_PAD, (floor - top - listH) * 0.5f);
                    float space = y - top;
                    if (low && space >= LOGO_MIN + 2.0f * TOP_PAD) {
                        float size = std::clamp(std::min(panelRight - panelLeft, space) * 0.46f, LOGO_MIN, 360.0f);
                        Logo::brand(cx - size * 0.5f, top + (space - size) * 0.5f, size, logoFaint());
                    }
                    HomeWidgets::draw(columnX, y, columnW, covered);
                    columnTop = y;
                    columnBottom = y + listH;
                }
                if (!modals.empty()) {
                    drawModal(blocked);
                }
                return;
            }
            float size = std::clamp(std::min(panelRight - panelLeft, bottom - top) * 0.46f, LOGO_MIN, 360.0f);
            float logoY = (top + bottom - size) * 0.5f - 8.0f;
            Logo::brand(cx - size * 0.5f, logoY, size, logoFaint());
        }
        if (views.empty()) {
            return;
        }
        bool covered = blocked || !modals.empty();
        View& view = *views.back();
        float contentTop = top + TOP_GAP;
        if (views.size() > 1) {
            if (backButton(left - 4.0f, top + 4.0f, covered)) {
                views.pop_back();
                return;
            }
            std::string title = UiFont::fitEnd(view.title, UiFont::MEDIUM, UiWidgets::TEXT_TITLE,
                                               std::max(0.0f, right - left - 40.0f));
            UiRender::textY(title, left + 32.0f, top + 4.0f, 28.0f, UiTheme::textPrimary(), UiFont::MEDIUM,
                            UiWidgets::TEXT_TITLE);
            contentTop = top + HEADER_H + TOP_GAP;
        }
        float width = right - left;
        if (view.doc) {
            view.doc->glass = announcement;
            float contentH = view.doc->measure(width);
            Page::Scroll body("homepage#" + view.id, contentTop, bottom, contentH + TOP_PAD + reserve, left, width);
            bool outside = body.begin();
            std::vector<XamlView::Action> actions =
                    view.doc->draw(left, body.top - body.offset + TOP_PAD, body.top, body.bottom, covered || outside);
            body.end();
            if (!actions.empty()) {
                perform(actions);
            }
        } else if (view.loading) {
            Page::spinner(left + width * 0.5f, (contentTop + bottom - reserve) * 0.5f, 10.0f, UiTheme::accent());
        } else if (!view.error.empty()) {
            float middle = (contentTop + bottom - reserve) * 0.5f;
            std::vector<std::string> lines =
                    UiFont::wrap(view.error, UiFont::MEDIUM, UiWidgets::TEXT_BODY, std::max(40.0f, width - 40.0f));
            float y = middle - lines.size() * 11.0f - 18.0f;
            for (const std::string& line : lines) {
                float lineW = UiFont::width(line, UiFont::MEDIUM, UiWidgets::TEXT_BODY);
                UiRender::textY(line, left + (width - lineW) * 0.5f, y, 22.0f, UiTheme::textMuted(), UiFont::MEDIUM,
                                UiWidgets::TEXT_BODY);
                y += 22.0f;
            }
            if (source() != SOURCE_NONE) {
                std::string retry(I18n::tr("common.retry"));
                float w = std::max(72.0f, Page::buttonWidth(retry));
                if (Page::button("homepage#retry", retry, left + (width - w) * 0.5f, y + 12.0f, w, false, covered)) {
                    if (views.size() > 1) {
                        std::string location = view.location;
                        views.pop_back();
                        openHelp(location);
                    } else {
                        loadHome();
                    }
                }
            }
        }
        if (!modals.empty()) {
            drawModal(blocked);
        }
    }

    void poll() {
        WebImages::poll();
        tasks.poll();
    }

    void shutdown() {
        tasks.stop();
        WebImages::shutdown();
    }
}
