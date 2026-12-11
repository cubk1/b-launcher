#include "ui/imgui/screens/home/QuickActions.h"
#include "ui/imgui/screens/home/HomeOptions.h"
#include "ui/imgui/screens/home/HomeWidgets.h"
#include "ui/imgui/screens/accounts/AccountsScreen.h"
#include "ui/imgui/screens/downloads/DownloadsScreen.h"
#include "app/system/Features.h"
#include "app/instances/Drops.h"
#include "app/instances/Instances.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "app/system/Platform.h"

#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/Notifications.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"

#include <core/base/i18n.hpp>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace QuickActions {

    namespace {
        constexpr float ROW_H = 48.0f;
        constexpr float ICON_X = 26.0f;
        constexpr float TEXT_X = 46.0f;
        const char* const SECTION = "quickActions";

        using Action = HomeOptions::Item;

        const Action ACTIONS[] = {
                {"newInstance", I18n::trKey("ui.versions.download_game").data(), 0xf019},
                {"switchVersion", I18n::trKey("ui.home.switch_version").data(), 0xf362},
                {"addAccount", I18n::trKey("ui.accounts.login.add_account").data(), 0xf234},
                {"downloadMods", I18n::trKey("ui.home.quick.download_mods").data(), 0xf12e},
                {"downloadModpacks", I18n::trKey("ui.home.quick.download_modpacks").data(), 0xf187},
                {"importModpack", I18n::trKey("ui.home.quick.import_modpack").data(), 0xf56f},
                {"openFolder", I18n::trKey("ui.shell.instance.open_game_dir").data(), 0xf07c},
        };

        HomeOptions options(SECTION, ACTIONS, {"newInstance", "addAccount", "downloadMods"},
                            std::string(I18n::trKey("common.close")));

        class TranslatedChoice final : public Choice {
        public:
            TranslatedChoice(HomeOptions& targetGroup, std::shared_ptr<Choice> wrapped, I18n::key_id fallbackKey)
                : Choice(wrapped->owner), group_(targetGroup), inner_(std::move(wrapped)), emptyKey_(fallbackKey) {}

            std::vector<std::string> options() override { return inner_->options(); }
            bool multi() override { return inner_->multi(); }
            bool selected(const std::string& option) override { return inner_->selected(option); }
            void choose(const std::string& option) override { inner_->choose(option); }
            bool reorderable() override { return inner_->reorderable(); }
            void reorder(int from, int to) override { inner_->reorder(from, to); }
            std::string optionIcon(const std::string& option) override { return inner_->optionIcon(option); }

            std::string optionLabel(const std::string& option) override { return std::string(I18n::tr(option)); }

            std::string label() override {
                std::string sep(I18n::tr("common.list_separator"));
                std::string out;
                for (const Action* item : group_.shown()) {
                    out += (out.empty() ? std::string() : sep) + std::string(I18n::tr(item->label));
                }
                return out.empty() ? std::string(I18n::tr(emptyKey_)) : out;
            }

        private:
            HomeOptions& group_;
            std::shared_ptr<Choice> inner_;
            I18n::key_id emptyKey_;
        };

        void perform(const std::string& id) {
            if (id == "newInstance") {
                MainWindow::startNewInstance();
            } else if (id == "switchVersion") {
                if (Features::enabled(Features::VERSIONS)) {
                    MainWindow::showVersions();
                }
            } else if (id == "addAccount") {
                MainWindow::showAccounts();
                AccountsScreen::openAdd();
            } else if (id == "downloadMods") {
                DownloadsScreen::open(Addons::Kind::Mod);
            } else if (id == "downloadModpacks") {
                DownloadsScreen::open(Addons::Kind::Modpack);
            } else if (id == "importModpack") {
                std::wstring title = I18n::trw("ui.home.quick.import_modpack");
                std::wstring filter = I18n::trw("ui.downloads.kind.modpack");
                std::vector<std::filesystem::path> picked =
                        Platform::pickFiles(Platform::userDirectory(), title.c_str(), filter.c_str(), L"*.zip;*.mrpack");
                if (!picked.empty()) {
                    Drops::importPack(picked.front());
                }
            } else if (id == "openFolder") {
                const Instances::Entry* entry = Instances::find(Instances::selected());
                if (entry == nullptr) {
                    Notifications::add(Notifications::FAILED,
                                       std::string(I18n::tr("ui.home.quick.no_instance_selected")), 2500);
                } else {
                    Platform::open(entry->gameDirectory);
                }
            }
        }

        void row(const Action& action, float x, float y, float w, int index, int count, bool blocked) {
            std::string id = std::string("home#quick#") + action.id;
            bool hovered = !blocked && NewUi::hit(x, y, w, ROW_H);
            float hover = UiState::motion(id, hovered ? 1.0f : 0.0f, 20.0f);
            if (hover > 0.001f) {
                int corners = Page::rowCorners(index, count);
                UiRender::roundRect(x, y, w, ROW_H, 12.0f, UiTheme::overlay(Ui::round(14 * hover)), corners);
            }
            UiWidgets::icon(Ui::glyph(action.glyph), x + ICON_X, y + ROW_H * 0.5f, UiTheme::textPrimary(), 13.0f);
            std::string label = UiFont::fitEnd(std::string(I18n::tr(action.label)), UiFont::MEDIUM,
                                               UiWidgets::TEXT_CONTROL, std::max(0.0f, w - TEXT_X - 32.0f));
            UiRender::textY(label, x + TEXT_X, y, ROW_H, UiTheme::textPrimary(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
            UiWidgets::icon(Ui::glyph(0xf054), x + w - 20.0f, y + ROW_H * 0.5f,
                            UiRender::mix(UiTheme::textMuted(), UiTheme::textPrimary(), hover), 9.0f);
            if (!blocked && NewUi::click(x, y, w, ROW_H)) {
                UiSound::request(UiSound::PAGE);
                perform(action.id);
            }
        }
    }

    std::shared_ptr<Choice> choice() {
        return std::make_shared<TranslatedChoice>(options, options.choice(), I18n::key("common.close"));
    }

    float height() {
        return options.shown().size() * ROW_H;
    }

    void draw(float x, float y, float w, bool blocked) {
        std::vector<const Action*> list = options.shown();
        if (list.empty()) {
            return;
        }
        HomeWidgets::panel(x, y, w, list.size() * ROW_H);
        for (size_t i = 1; i < list.size(); i++) {
            UiRender::hLine(x + 14.0f, x + w - 14.0f, y + i * ROW_H, UiTheme::rowDivider(UiTheme::outlineSoft()));
        }
        for (size_t i = 0; i < list.size(); i++) {
            row(*list[i], x, y + i * ROW_H, w, (int) i, (int) list.size(), blocked);
        }
    }
}
