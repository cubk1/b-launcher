#include "ui/imgui/screens/shell/MainWindowInternal.h"

#include "app/accounts/Accounts.h"
#include "app/instances/Instances.h"
#include "app/launch/LoginCheck.h"
#include "app/multiplayer/Multiplayer.h"
#include "app/system/Config.h"
#include "app/system/Customization.h"
#include "app/system/Features.h"
#include "app/system/Interface.h"
#include "app/system/Notices.h"
#include "app/system/Platform.h"
#include "app/system/Transfers.h"
#include "ui/imgui/overlay/UiOverlays.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/Notifications.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/accounts/AccountsScreen.h"
#include "ui/imgui/screens/downloads/DownloadButton.h"
#include "ui/imgui/screens/downloads/DownloadsScreen.h"
#include "ui/imgui/screens/downloads/TransfersScreen.h"
#include "ui/imgui/screens/home/Homepage.h"
#include "ui/imgui/screens/home/HomeWidgets.h"
#include "ui/imgui/screens/instances/InstancePage.h"
#include "ui/imgui/screens/instances/NewInstanceScreen.h"
#include "ui/imgui/screens/launch/CrashDialog.h"
#include "ui/imgui/screens/launch/LaunchButton.h"
#include "ui/imgui/screens/launch/LoginDialog.h"
#include "ui/imgui/screens/launch/LogWindow.h"
#include "ui/imgui/screens/multiplayer/MultiplayerScreen.h"
#include "ui/imgui/screens/onboarding/Onboarding.h"
#include "ui/imgui/screens/settings/SettingsScreen.h"
#include "ui/imgui/screens/shell/Appearance.h"
#include "ui/imgui/screens/shell/Compact.h"
#include "ui/imgui/screens/shell/Drop.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/versions/VersionsScreen.h"
#include "ui/imgui/value/Bind.h"
#include "ui/imgui/widget/SelectWidget.h"

#include "imgui.h"

#include <core/base/i18n.hpp>
#include <core/base/json.hpp>

#include <algorithm>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace MainWindow {

    bool closeRequested = false;
    bool minimizeRequested = false;
    float cornerRadius = 0.0f;
    bool maximizeRequested = false;

    namespace detail {

        PageTransition pages(PAGE_HOME);
        float layoutWidth = MIN_WIDTH;
        float layoutHeight = MIN_HEIGHT;
        bool layoutMaximized = false;
        ShellLayout::Spec spec;
        bool topbarShown = false;
        bool launchColumn = false;
        float titleH = TITLE_HEIGHT;
        float openW = SIDEBAR_WIDTH;
        float openItemW = SIDEBAR_WIDTH - 16.0f;
        float fold = 0.0f;
        float sideW = SIDEBAR_WIDTH;
        float itemW = SIDEBAR_WIDTH - 16.0f;
        float searchY = 50.0f;
        float listTop = 86.0f;
        float fullListW = SIDEBAR_WIDTH - 16.0f;
        float listW = SIDEBAR_WIDTH - 16.0f;
        bool previewing = false;
        std::vector<Rect> titleControls;

        const Destination HOME_DESTINATION = {"nav#home", 0xf015, I18n::key("ui.shell.nav.home"), PAGE_HOME};

        namespace {

            constexpr float LAUNCH_MARGIN = 28.0f;
            constexpr float BANNER_H = 48.0f;
            constexpr float BANNER_GAP = 12.0f;

            std::unordered_map<std::string, int> instancePages;
            int nextInstancePage = INSTANCE_PAGES;

            const Destination DESTINATIONS[] = {
                    {"nav#new", 0xf067, I18n::key("system.features.new_instance"), PAGE_NEW_INSTANCE},
                    {"nav#downloads", 0xf019, I18n::key("system.features.downloads"), PAGE_DOWNLOADS},
                    {"nav#accounts", 0xf007, I18n::key("system.features.accounts"), PAGE_ACCOUNTS},
                    {"nav#multiplayer", 0xf6ff, I18n::key("system.features.multiplayer"), PAGE_MULTIPLAYER},
                    {"nav#settings", 0xf013, I18n::key("ui.shell.nav.settings"), PAGE_SETTINGS},
            };

            const Notifications::Style& noticeStyle(Notices::Kind kind) {
                switch (kind) {
                    case Notices::Kind::Done: return Notifications::DONE;
                    case Notices::Kind::Failed: return Notifications::FAILED;
                    default: return Notifications::INFO;
                }
            }

            void summon() {
                if (Compact::active()) {
                    Compact::reveal();
                } else {
                    Platform::raiseWindow();
                }
            }

            bool pageAllowed(int page) {
                switch (page) {
                    case PAGE_NEW_INSTANCE:
                        return Features::enabled(Features::NEW_INSTANCE) && !Customization::singleInstance();
                    case PAGE_EDIT_LOADERS: return Features::enabled(Features::INSTANCE_EDIT);
                    case PAGE_DOWNLOADS: return Features::enabled(Features::DOWNLOADS);
                    case PAGE_TRANSFERS: return Features::enabled(Features::TRANSFERS);
                    case PAGE_ACCOUNTS: return Features::enabled(Features::ACCOUNTS);
                    case PAGE_MULTIPLAYER: return Features::enabled(Features::MULTIPLAYER);
                    case PAGE_VERSIONS: return Features::enabled(Features::VERSIONS);
                    default: return true;
                }
            }

            void followList() {
                if (Instances::loading() || !Instances::activity().empty()) {
                    return;
                }
                const std::vector<Instances::Entry>& instances = Instances::list();
                if (Instances::find(Instances::selected()) == nullptr) {
                    Instances::select(instances.empty() ? std::string() : instances.front().key);
                }
                if (pages.page >= INSTANCE_PAGES) {
                    std::string shown = shownInstance();
                    if (shown.empty() || Instances::find(shown) == nullptr) {
                        pages.go(PAGE_HOME);
                    }
                }
            }

            float setupBanner(float y) {
                bool visible = Onboarding::suggested() && !Onboarding::drawing();
                float shown = UiState::motion("home#setupBanner", visible ? 1.0f : 0.0f, 14.0f);
                if (shown <= 0.001f) {
                    return 0.0f;
                }
                float eased = shown * shown * (3.0f - 2.0f * shown);
                float x = Page::left();
                float w = Page::width();
                float saved = UiRender::alphaMul;
                UiRender::alphaMul = saved * eased;
                UiRender::scissor(x - 2.0f, y - 2.0f, w + 4.0f, (BANNER_H + 4.0f) * eased);
                bool blocked = !visible || NewUi::overlayCoversMouse();
                UiRender::roundRect(x, y, w, BANNER_H, 12.0f, UiTheme::accentSoft(30));
                UiRender::outline(x, y, w, BANNER_H, 12.0f, (UiTheme::accent() & 0x00FFFFFFu) | 0x59000000u);
                UiWidgets::icon(Ui::glyph(0xf0d0), x + 22.0f, y + BANNER_H * 0.5f, UiTheme::accentText(), 12.0f);
                float closeX = x + w - 10.0f - 28.0f;
                if (Page::iconButton("home#setupBanner#close", 0xf00d,
                                     std::string(I18n::tr("ui.shell.setup_banner.dismiss")), closeX,
                                     y + (BANNER_H - 28.0f) * 0.5f, blocked)) {
                    Onboarding::dismiss();
                }
                std::string action(I18n::tr("ui.shell.setup_banner.start"));
                float actionW = std::max(88.0f, Page::buttonWidth(action, 0xf061));
                float actionX = closeX - 8.0f - actionW;
                if (Page::button("home#setupBanner#start", action, actionX, y + (BANNER_H - Page::FIELD_H) * 0.5f,
                                 actionW, true, blocked, 0xf061)) {
                    Onboarding::start();
                }
                std::string text = UiFont::fitEnd(std::string(I18n::tr("ui.shell.setup_banner.prompt")), UiFont::MEDIUM,
                                                  UiWidgets::TEXT_CONTROL,
                                                  std::max(0.0f, actionX - 16.0f - (x + 40.0f)));
                UiRender::textY(text, x + 40.0f, y, BANNER_H, UiTheme::textPrimary(), UiFont::MEDIUM,
                                UiWidgets::TEXT_CONTROL);
                UiRender::unscissor();
                UiRender::alphaMul = saved;
                return (BANNER_H + BANNER_GAP) * eased;
            }

            void homeExtras(bool floating) {
                bool blocked = NewUi::overlayCoversMouse();
                float y = height() - 14.0f - Page::FIELD_H - 8.0f;
                float x = Page::left();
                const std::vector<Customization::Link>& links = Customization::links();
                for (size_t i = 0; i < links.size(); i++) {
                    const Customization::Link& link = links[i];
                    std::string label = link.label.empty() ? link.url : link.label;
                    float w = Page::buttonWidth(label, 0xf0c1);
                    if (x + w > Page::right()) {
                        break;
                    }
                    if (Page::button("home#link#" + std::to_string(i), label, x, y, w, false, blocked, 0xf0c1)) {
                        Platform::openUrl(link.url);
                    }
                    x += w + 8.0f;
                }
                const std::vector<Customization::Server>& servers = Customization::servers();
                if (Customization::autoJoin() != "choose" || servers.empty()) {
                    return;
                }
                const float w = 210.0f;
                float sx = floating ? width() - Page::RIGHT_MARGIN - w : Page::right() - w;
                float sy = floating ? height() - LAUNCH_MARGIN - LaunchButton::SIZE - 12.0f - Page::FIELD_H : y;
                auto choice = std::make_shared<ModeBinding>(
                        "home#server",
                        [] {
                            std::string chosen = b_launcher_base::json_text(Config::data(), "packServer");
                            for (const Customization::Server& server : Customization::servers()) {
                                if (server.address == chosen) {
                                    return server.name.empty() ? server.address : server.name;
                                }
                            }
                            const Customization::Server& first = Customization::servers().front();
                            return first.name.empty() ? first.address : first.name;
                        },
                        [](const std::string& picked) {
                            for (const Customization::Server& server : Customization::servers()) {
                                if ((server.name.empty() ? server.address : server.name) == picked) {
                                    Config::data()["packServer"] = server.address;
                                    Config::save();
                                }
                            }
                        },
                        [] {
                            std::vector<std::string> names;
                            for (const Customization::Server& server : Customization::servers()) {
                                names.push_back(server.name.empty() ? server.address : server.name);
                            }
                            return names;
                        });
                SelectWidget widget("home#server", choice);
                widget.bounds(sx, sy, w, Page::FIELD_H).block(blocked);
                widget.paint();
            }

            void featureShortcut() {
                if (!ImGui::IsKeyPressed(ImGuiKey_F12, false) || !Features::anyHidden()) {
                    return;
                }
                Features::toggleReveal();
                Notices::add(Notices::Kind::Info,
                             std::string(I18n::tr(Features::revealed() ? I18n::key("ui.shell.features.revealed")
                                                                       : I18n::key("ui.shell.features.hidden"))),
                             2500);
            }

            void content() {
                pages.begin();
                if (pages.page == PAGE_HOME) {
                    drawHome();
                } else if (pages.page >= INSTANCE_PAGES) {
                    InstancePage::draw(shownInstance());
                } else if (pages.page == PAGE_SETTINGS) {
                    SettingsScreen::draw();
                } else if (pages.page == PAGE_NEW_INSTANCE || pages.page == PAGE_EDIT_LOADERS) {
                    NewInstanceScreen::draw();
                } else if (pages.page == PAGE_ACCOUNTS) {
                    AccountsScreen::draw();
                } else if (pages.page == PAGE_DOWNLOADS) {
                    DownloadsScreen::draw();
                    DownloadButton::draw(width() - DownloadButton::MARGIN - DownloadButton::SIZE,
                                         height() - DownloadButton::MARGIN - DownloadButton::SIZE);
                } else if (pages.page == PAGE_TRANSFERS) {
                    TransfersScreen::draw();
                } else if (pages.page == PAGE_MULTIPLAYER) {
                    MultiplayerScreen::draw();
                } else if (pages.page == PAGE_VERSIONS) {
                    VersionsScreen::draw();
                }
                pages.end();
            }

            void shell() {
                float outer = cornerRadius;
                drawFrame(outer);
                drawDecorations(false, outer);
                if (topbarShown) {
                    drawTopbar();
                }
                drawSidebar();
                content();
                if (pages.page != PAGE_HOME && NewUi::takeEscape()) {
                    pages.go(PAGE_HOME);
                }

                // Every page but the home page offers the way back in the title bar, where no page keeps its own
                // controls.
                if (pages.page != PAGE_HOME && !topbarShown) {
                    std::string back(I18n::tr("ui.shell.back_home"));
                    float backW = std::max(76.0f, Page::buttonWidth(back, 0xf015));
                    float backY = (titleH - Page::FIELD_H) * 0.5f;
                    titleControls.push_back({sideW + 20.0f, backY, backW, Page::FIELD_H});
                    if (Page::button("topbar#home", back, sideW + 20.0f, backY, backW, false,
                                     NewUi::overlayCoversMouse(), 0xf015)) {
                        pages.go(PAGE_HOME);
                    }
                }

                drawDecorations(true, outer);
                Drop::draw(width(), height());
            }
        }

        int pageOf(const std::string& id) {
            auto found = instancePages.find(id);
            if (found != instancePages.end()) {
                return found->second;
            }
            int page = nextInstancePage++;
            instancePages[id] = page;
            return page;
        }

        std::vector<const Destination*> shownDestinations() {
            std::vector<const Destination*> out;
            for (const Destination& to : DESTINATIONS) {
                if (pageAllowed(to.page)) {
                    out.push_back(&to);
                }
            }
            return out;
        }

        std::string destinationNote(int page) {
            if (page == PAGE_TRANSFERS) {
                int transferring = Transfers::running();
                return transferring > 0 ? std::to_string(transferring) : std::string();
            }
            if (page == PAGE_ACCOUNTS) {
                const b_launcher_base::auth::account* account = Accounts::current();
                return account != nullptr ? account->name : std::string();
            }
            if (page == PAGE_MULTIPLAYER) {
                return Multiplayer::active() ? Multiplayer::state().code : std::string();
            }
            return std::string();
        }

        void arrive(int page, int from) {
            if (page == PAGE_NEW_INSTANCE) {
                if (from != PAGE_NEW_INSTANCE) {
                    NewInstanceScreen::reset();
                } else {
                    NewInstanceScreen::leaveModpack();
                }
            } else if (page == PAGE_DOWNLOADS) {
                DownloadsScreen::openFor(Instances::selected());
            } else if (page == PAGE_ACCOUNTS && from != PAGE_ACCOUNTS) {
                AccountsScreen::reset();
            } else if (page == PAGE_SETTINGS && from != PAGE_SETTINGS) {
                SettingsScreen::reset();
            }
        }

        void drawHome() {
            bool floating = !Homepage::launchShown() && !launchColumn;
            float reserve = floating ? LaunchButton::SIZE + 22.0f : DownloadButton::inset();
            float top = contentTop() + setupBanner(contentTop());
            Homepage::draw(Page::left(), top, Page::right(), height() - 14.0f, reserve, NewUi::overlayCoversMouse());
            if (floating) {
                float buttonX = width() - Page::RIGHT_MARGIN - LaunchButton::SIZE;
                float buttonY = height() - LAUNCH_MARGIN - LaunchButton::SIZE;
                float downloadX = LaunchButton::besideX(buttonX);
                LaunchButton::draw(buttonX, buttonY);
                DownloadButton::draw(downloadX, buttonY);
                float statusRight = UiRender::lerp(buttonX - 14.0f, downloadX - 14.0f, DownloadButton::shown());
                LaunchButton::drawStatus(statusRight, height() - LAUNCH_MARGIN);
            } else {
                DownloadButton::draw(width() - DownloadButton::MARGIN - DownloadButton::SIZE,
                                     height() - DownloadButton::MARGIN - DownloadButton::SIZE);
            }
            if (Customization::active()) {
                homeExtras(floating);
            }
        }
    }

    void init() {
        Notices::show({
                [](Notices::Kind kind, const std::string& text, long long durationMs) {
                    Notifications::add(detail::noticeStyle(kind), text, durationMs);
                },
                [](Notices::Kind kind, const std::string& text) {
                    return Notifications::live(detail::noticeStyle(kind), text);
                },
                [](const std::string& id, Notices::Kind kind, const std::string& text, long long durationMs) {
                    Notifications::finish(id, detail::noticeStyle(kind), text, durationMs);
                },
        });
        Interface::connect({
                [] { LogWindow::open(); },
                [](const std::string& login, const std::string& authServer) {
                    showAccounts();
                    if (login == "yggdrasil") {
                        AccountsScreen::openServerLogin(b_launcher_base::auth::account_type::yggdrasil, authServer,
                                                        std::string());
                    } else if (login == "nide8") {
                        AccountsScreen::openServerLogin(b_launcher_base::auth::account_type::nide8, authServer,
                                                        std::string());
                    }
                },
                [](const std::string&, bool) {},
                [](const std::string&) { showHome(); },
                [](std::shared_ptr<const Crashes::Report> report) {
                    detail::summon();
                    CrashDialog::open(std::move(report));
                },
                [](const LoginCheck::Problem& problem) {
                    detail::summon();
                    LoginDialog::open(problem);
                },
                detail::summon,
        });
    }

    void setSize(float w, float h, bool isMaximized) {
        bool compact = Compact::active();
        detail::spec = ShellLayout::current();
        detail::layoutWidth = compact ? w : std::max(MIN_WIDTH, w);
        detail::layoutHeight = compact ? h : std::max(MIN_HEIGHT, h);
        detail::layoutMaximized = isMaximized;
    }

    float width() {
        return detail::layoutWidth;
    }

    float height() {
        return detail::layoutHeight;
    }

    float titleHeight() {
        return detail::titleH;
    }

    float contentTop() {
        return detail::topbarShown ? detail::titleH + 12.0f : detail::titleH;
    }

    Rect panel() {
        if (detail::topbarShown) {
            return {detail::sideW, detail::titleH, detail::layoutWidth - detail::sideW,
                    detail::layoutHeight - detail::titleH};
        }
        return {detail::sideW, 0.0f, detail::layoutWidth - detail::sideW, detail::layoutHeight};
    }

    float sidebarWidth() {
        return detail::sideW;
    }

    bool maximized() {
        return detail::layoutMaximized;
    }

    bool launchColumnShown() {
        return detail::launchColumn;
    }

    void showHome() {
        detail::pages.go(detail::PAGE_HOME);
    }

    void showSettings() {
        Compact::request(false);
        if (detail::pages.page != detail::PAGE_SETTINGS) {
            SettingsScreen::reset();
        }
        detail::pages.go(detail::PAGE_SETTINGS);
    }

    void showAccounts() {
        Compact::request(false);
        if (detail::pages.page != detail::PAGE_ACCOUNTS) {
            AccountsScreen::reset();
        }
        detail::pages.go(detail::PAGE_ACCOUNTS);
    }

    void showNewInstance() {
        Compact::request(false);
        detail::pages.go(detail::PAGE_NEW_INSTANCE);
    }

    void startNewInstance() {
        if (detail::pages.page != detail::PAGE_NEW_INSTANCE) {
            NewInstanceScreen::reset();
        } else {
            NewInstanceScreen::leaveModpack();
        }
        showNewInstance();
    }

    void showDownloads() {
        Compact::request(false);
        detail::pages.go(detail::PAGE_DOWNLOADS);
    }

    void showTransfers() {
        Compact::request(false);
        detail::pages.go(detail::PAGE_TRANSFERS);
    }

    void showVersions() {
        Compact::request(false);
        VersionsScreen::open();
        detail::pages.go(detail::PAGE_VERSIONS);
    }

    void showLoaderEdit() {
        Compact::request(false);
        detail::pages.go(detail::PAGE_EDIT_LOADERS);
    }

    void openVersionSettings(const std::string& id) {
        Compact::request(false);
        Instances::select(id);
        if (detail::pages.page != detail::pageOf(id)) {
            InstancePage::reset();
        }
        detail::pages.go(detail::pageOf(id));
    }

    std::string shownInstance() {
        if (detail::pages.page < detail::INSTANCE_PAGES) {
            return std::string();
        }
        for (const auto& entry : detail::instancePages) {
            if (entry.second == detail::pages.page) {
                return entry.first;
            }
        }
        return std::string();
    }

    void renamed(const std::string& from, const std::string& to) {
        auto found = detail::instancePages.find(from);
        if (found == detail::instancePages.end()) {
            return;
        }
        int page = found->second;
        detail::instancePages.erase(found);
        detail::instancePages[to] = page;
    }

    std::string pageName() {
        switch (detail::pages.page) {
            case detail::PAGE_HOME: return "home";
            case detail::PAGE_NEW_INSTANCE: return "new";
            case detail::PAGE_SETTINGS: return "settings";
            case detail::PAGE_ACCOUNTS: return "accounts";
            case detail::PAGE_DOWNLOADS: return "downloads";
            case detail::PAGE_EDIT_LOADERS: return "loaders";
            case detail::PAGE_MULTIPLAYER: return "multiplayer";
            case detail::PAGE_VERSIONS: return "versions";
            case detail::PAGE_TRANSFERS: return "transfers";
            default: return "instance";
        }
    }

    void draw() {
        UiRender::reset();
        detail::countFrame();
        detail::titleControls.clear();
        if (!Onboarding::covering()) {
            detail::unfold();
            detail::followList();
            detail::handleSearchShortcut();
            detail::featureShortcut();
            if (!detail::pageAllowed(detail::pages.page)) {
                detail::pages.go(detail::PAGE_HOME);
            }
            Compact::shortcut();
            detail::shell();
        }
        if (Onboarding::drawing()) {
            Onboarding::draw();
        }
        // Keep notifications visible and expiring while the guide covers the shell.
        bool underTitle =
                Onboarding::drawing() || (detail::pages.page == detail::PAGE_HOME && HomeWidgets::alignBottom());
        bool floating = detail::pages.page == detail::PAGE_HOME && !Homepage::launchShown() && !detail::launchColumn;
        float inset = floating ? detail::LAUNCH_MARGIN + LaunchButton::SIZE : 0.0f;
        if (!floating && DownloadButton::shown() > 0.5f &&
            (detail::pages.page == detail::PAGE_HOME || detail::pages.page == detail::PAGE_DOWNLOADS)) {
            inset = DownloadButton::MARGIN + DownloadButton::SIZE;
        }
        float columnTop = 0.0f;
        float columnBottom = 0.0f;
        if (detail::pages.page == detail::PAGE_HOME && !underTitle && !floating &&
            Homepage::column(columnTop, columnBottom) && columnBottom + 8.0f > height() - Notifications::clearance()) {
            inset = Notifications::insetAbove(height(), columnTop);
        }
        // Clip the slide-in to the content area so it stays clear of the scrollbar.
        bool besideList = detail::pages.page == detail::PAGE_NEW_INSTANCE && !underTitle && Notifications::active();
        float right = besideList ? Page::right() : width();
        if (besideList) {
            UiRender::scissor(0.0f, 0.0f, right, height());
        }
        Notifications::render(right, height(), inset, underTitle, detail::titleH + 6.0f);
        if (besideList) {
            UiRender::unscissor();
        }
        detail::drawWindowButtons(true);
    }

    bool isDragArea(float x, float y) {
        if (Compact::active() || NewUi::popupOpen || !UiOverlays::isEmpty()) {
            return false;
        }
        if (y < 0 || y >= detail::titleH) {
            return false;
        }
        if (Appearance::systemFrameRunning() && x < detail::sideW) {
            return false;
        }
        for (const Rect& rect : detail::titleControls) {
            if (x >= rect.x && x < rect.x + rect.w && y >= rect.y && y < rect.y + rect.h) {
                return false;
            }
        }
        return true;
    }
}
