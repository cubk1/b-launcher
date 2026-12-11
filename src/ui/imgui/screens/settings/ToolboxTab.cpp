#include "ui/imgui/screens/settings/ToolboxTab.h"
#include "app/system/CustomDownload.h"
#include "app/system/Features.h"
#include "app/system/Notices.h"
#if defined(_WIN32)
#include "app/system/PclThemes.h"
#endif
#include "app/system/Platform.h"
#include "ui/imgui/screens/settings/LauncherBuilderPage.h"
#include "ui/imgui/screens/settings/ServerBuilderPage.h"
#include "ui/imgui/screens/shell/Dialog.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"

#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiPageTransition.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/value/Bind.h"
#include "ui/imgui/widget/TextFieldWidget.h"

#include <core/base/fs.hpp>
#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

namespace ToolboxTab {

    namespace blb = b_launcher_base;

    namespace {
        constexpr int VIEW_HOME = 0;
        constexpr int VIEW_BUILDER = 1;
        constexpr int VIEW_SERVER = 2;
        PageTransition views(VIEW_HOME);
        const char* const URL_OWNER = "settings#tools#url";
        const char* const FOLDER_OWNER = "settings#tools#folder";
        const char* const NAME_OWNER = "settings#tools#name";

        float labelOffset() {
            static constexpr I18n::key_id keys[] = {
                    I18n::key("ui.settings.toolbox.download_url"),
                    I18n::key("ui.settings.toolbox.save_to"),
                    I18n::key("ui.settings.toolbox.filename"),
            };
            float maxW = 0.0f;
            for (I18n::key_id key : keys) {
                maxW = std::max(maxW,
                                UiFont::width(std::string(I18n::tr(key)), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL));
            }
            return std::max(100.0f, 16.0f + maxW + 16.0f);
        }

        std::string urlText;
        std::string folderText;
        std::string nameText;
        bool folderInit = false;

        std::shared_ptr<TextBinding> urlValue() {
            static std::shared_ptr<TextBinding> value = [] {
                auto binding = std::make_shared<TextBinding>(
                        URL_OWNER, [] { return urlText; }, [](const std::string& text) { urlText = Ui::trim(text); },
                        "https://");
                binding->limit = 2048;
                return binding;
            }();
            return value;
        }

        std::shared_ptr<TextBinding> folderValue() {
            static std::shared_ptr<TextBinding> value = [] {
                auto binding = std::make_shared<TextBinding>(
                        FOLDER_OWNER, [] { return folderText; },
                        [](const std::string& text) { folderText = Ui::trim(text); }, "");
                binding->hintKey(std::string(I18n::trKey("ui.settings.toolbox.folder_hint")));
                binding->limit = 1024;
                return binding;
            }();
            return value;
        }

        std::shared_ptr<TextBinding> nameValue() {
            static std::shared_ptr<TextBinding> value = [] {
                auto binding = std::make_shared<TextBinding>(
                        NAME_OWNER, [] { return nameText; }, [](const std::string& text) { nameText = Ui::trim(text); },
                        "");
                binding->hintKey(std::string(I18n::trKey("ui.settings.toolbox.filename_hint")));
                binding->limit = 255;
                return binding;
            }();
            return value;
        }

        std::string liveUrl() {
            return Ui::trim(NewUi::textEditing == URL_OWNER ? UiInput::get(NewUi::INPUT_TEXT) : urlText);
        }

        std::string liveFolder() {
            return Ui::trim(NewUi::textEditing == FOLDER_OWNER ? UiInput::get(NewUi::INPUT_TEXT) : folderText);
        }

        std::string liveName() {
            return Ui::trim(NewUi::textEditing == NAME_OWNER ? UiInput::get(NewUi::INPUT_TEXT) : nameText);
        }

        void ensureFolderDefault() {
            if (!folderInit) {
                folderInit = true;
                folderText = Platform::display(Platform::userDirectory());
            }
        }

        void begin() {
            std::string url = liveUrl();
            std::string folder = liveFolder();
            std::string name = liveName();
            if (NewUi::textEditing == URL_OWNER || NewUi::textEditing == FOLDER_OWNER ||
                NewUi::textEditing == NAME_OWNER) {
                NewUi::cancelTextEdit();
            }
            urlText = url;
            folderText = folder;
            nameText = name;
            CustomDownload::Prepared prepared = CustomDownload::prepare(url, folder, name);
            if (!prepared.ok) {
                Notices::add(Notices::Kind::Failed, prepared.error, 4000);
                return;
            }
            const std::filesystem::path& target = prepared.target;
            if (prepared.exists) {
                Dialog::open("settings#tools#overwrite", 480.0f, 164.0f,
                             [url, target](float x, float y, float w, float h) {
                                 UiRender::textY(std::string(I18n::tr("ui.settings.toolbox.overwrite_title")),
                                                 x + 20.0f, y + 20.0f, 24.0f, UiTheme::textPrimary(), UiFont::MEDIUM,
                                                 Page::TITLE_SIZE);
                                 std::string path = UiFont::fitStart(Platform::display(target), UiFont::MEDIUM,
                                                                     UiWidgets::TEXT_CONTROL, w - 40.0f);
                                 UiRender::textY(path, x + 20.0f, y + 52.0f, 22.0f, UiTheme::textMuted(),
                                                 UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                                 UiRender::textY(std::string(I18n::tr("ui.settings.toolbox.overwrite_body")), x + 20.0f,
                                                 y + 78.0f, 22.0f, UiTheme::textMuted(), UiFont::MEDIUM,
                                                 UiWidgets::TEXT_CONTROL);
                                 float buttonY = y + h - 20.0f - Page::FIELD_H;
                                 std::string cancelText(I18n::tr("common.cancel"));
                                 std::string confirmText(I18n::tr("ui.settings.toolbox.overwrite_confirm"));
                                 float confirmW = std::max(100.0f, Page::buttonWidth(confirmText));
                                 float cancelW = std::max(72.0f, Page::buttonWidth(cancelText));
                                 float confirmX = x + w - 20.0f - confirmW;
                                 float cancelX = confirmX - 12.0f - cancelW;
                                 if (Page::button("settings#tools#overwrite#cancel", cancelText, cancelX, buttonY,
                                                  cancelW, false, false)) {
                                     Dialog::close();
                                     return;
                                 }
                                 if (Page::button("settings#tools#overwrite#confirm", confirmText, confirmX, buttonY,
                                                  confirmW, true, false)) {
                                     Dialog::close();
                                     CustomDownload::start(url, target);
                                 }
                             });
                return;
            }
            CustomDownload::start(url, target);
        }

        void pickFolder() {
            std::string folder = liveFolder();
            std::filesystem::path initial = folder.empty() ? Platform::userDirectory() : blb::path_from_utf8(folder);
            std::optional<std::filesystem::path> picked = Platform::pickFolder(initial);
            if (picked) {
                if (NewUi::textEditing == FOLDER_OWNER) {
                    NewUi::cancelTextEdit();
                }
                folderText = Platform::display(*picked);
            }
        }

        void urlRow(float fieldX, float rowY, bool blocked) {
            Page::label(std::string(I18n::tr("ui.settings.toolbox.download_url")), rowY);
            float fieldW = std::max(0.0f, Page::controlRight() - fieldX);
            TextFieldWidget field(urlValue());
            field.box(fieldX, rowY + Page::FIELD_Y, fieldW, Page::FIELD_H)
                    .bounds(fieldX, rowY + Page::FIELD_Y, fieldW, Page::FIELD_H)
                    .block(blocked || CustomDownload::busy());
            field.paint();
        }

        void folderRow(float fieldX, float rowY, bool blocked) {
            Page::label(std::string(I18n::tr("ui.settings.toolbox.save_to")), rowY);
            std::string pickLabel(I18n::tr("ui.settings.toolbox.browse"));
            float pickW = std::max(60.0f, Page::buttonWidth(pickLabel));
            float pickX = Page::controlRight() - pickW;
            bool pickPressed = Page::button("settings#tools#pick", pickLabel, pickX, rowY + Page::FIELD_Y, pickW, false,
                                            blocked || CustomDownload::busy());
            float fieldW = std::max(0.0f, pickX - 8.0f - fieldX);
            TextFieldWidget field(folderValue());
            field.box(fieldX, rowY + Page::FIELD_Y, fieldW, Page::FIELD_H)
                    .bounds(fieldX, rowY + Page::FIELD_Y, fieldW, Page::FIELD_H)
                    .block(blocked || CustomDownload::busy());
            field.paint();
            if (pickPressed) {
                pickFolder();
            }
        }

        void nameRow(float fieldX, float rowY, bool blocked) {
            Page::label(std::string(I18n::tr("ui.settings.toolbox.filename")), rowY);
            float fieldW = std::max(0.0f, Page::controlRight() - fieldX);
            TextFieldWidget field(nameValue());
            field.box(fieldX, rowY + Page::FIELD_Y, fieldW, Page::FIELD_H)
                    .bounds(fieldX, rowY + Page::FIELD_Y, fieldW, Page::FIELD_H)
                    .block(blocked || CustomDownload::busy());
            field.paint();
        }

        void buttonsRow(float rowY, bool blocked) {
            const CustomDownload::Status& status = CustomDownload::status();
            bool downloading =
                    status.state == CustomDownload::State::Probing || status.state == CustomDownload::State::Running;
            std::string actionText(I18n::tr(downloading ? I18n::key("ui.settings.toolbox.cancel_download")
                                                        : I18n::key("ui.settings.toolbox.start_download")));
            int actionGlyph = downloading ? 0xf00d : 0xf019;
            std::string openText(I18n::tr("common.open_folder"));
            float actionW = std::max(100.0f, Page::buttonWidth(actionText, actionGlyph));
            float openW = std::max(100.0f, Page::buttonWidth(openText, 0xf07c));
            float gap = 12.0f;
            float openX = Page::controlRight() - openW;
            float actionX = openX - gap - actionW;

            bool canAction = !blocked && (downloading || !liveUrl().empty());
            if (Page::button("settings#tools#action", actionText, actionX, rowY + Page::FIELD_Y, actionW, !downloading,
                             !canAction, actionGlyph)) {
                if (downloading) {
                    CustomDownload::cancel();
                } else {
                    begin();
                }
            }
            if (Page::button("settings#tools#open", openText, openX, rowY + Page::FIELD_Y, openW, false,
                             blocked || liveFolder().empty(), 0xf07c)) {
                std::filesystem::path folder = blb::path_from_utf8(liveFolder());
                std::error_code ec;
                if (std::filesystem::is_directory(folder, ec) && !ec) {
                    Platform::open(folder);
                } else {
                    Notices::add(Notices::Kind::Failed, std::string(I18n::tr("ui.settings.toolbox.folder_not_found")),
                                 3000);
                }
            }
        }

        void drawHome(bool covered) {
            ensureFolderDefault();
            const int downloadRows = 3;
            const float buttonBlockH = Page::ROW_H + 4.0f;
            const bool server = Features::enabled(Features::SERVER_BUILD);
            const int makeRows = server ? 2 : 1;
#if defined(_WIN32)
            float contentH = 3.0f * Page::CAPTION_H + (makeRows + downloadRows) * Page::ROW_H + buttonBlockH +
                    Page::ROW_H + 2.0f * Page::GAP;
#else
            float contentH =
                    2.0f * Page::CAPTION_H + (makeRows + downloadRows) * Page::ROW_H + buttonBlockH + Page::GAP;
#endif
            Page::Scroll body("settings#tools#home", Page::top(), MainWindow::height() - 14.0f, contentH);
            bool outside = body.begin();
            bool blocked = outside || covered;
            float y = body.top - body.offset;

            Page::caption(std::string(I18n::tr("ui.settings.toolbox.section_builders")), y);
            y += Page::CAPTION_H;
            Page::card(y, makeRows);
            if (Page::navRow("settings#tools#builder", std::string(I18n::tr("ui.settings.toolbox.custom_launcher")), "",
                             y, blocked, Page::rowCorners(0, makeRows), 0xf552)) {
                views.go(VIEW_BUILDER);
            }
            if (server &&
                Page::navRow("settings#tools#server", std::string(I18n::tr("system.features.server_build")), "",
                             y + Page::ROW_H, blocked, Page::rowCorners(1, makeRows), 0xf233)) {
                ServerBuilderPage::enter();
                views.go(VIEW_SERVER);
            }
            y += makeRows * Page::ROW_H + Page::GAP;

            Page::caption(std::string(I18n::tr("ui.settings.toolbox.section_custom_download")), y);
            y += Page::CAPTION_H;
            Page::card(y, 3);
            float fieldX = Page::columnLeft() + labelOffset();
            urlRow(fieldX, y, blocked);
            folderRow(fieldX, y + Page::ROW_H, blocked);
            nameRow(fieldX, y + 2 * Page::ROW_H, blocked);
            y += 3 * Page::ROW_H + 4.0f;
            buttonsRow(y, blocked);
            y += Page::ROW_H + Page::GAP;

#if defined(_WIN32)
            Page::caption("PCL2", y);
            y += Page::CAPTION_H;
            Page::card(y, 1);
            Page::label(std::string(I18n::tr("ui.settings.toolbox.pcl_unlock_themes")), y);
            std::string unlockLabel(I18n::tr("ui.settings.toolbox.pcl_unlock_button"));
            float unlockW = std::max(90.0f, Page::buttonWidth(unlockLabel, 0xf09c));
            float unlockX = Page::controlRight() - unlockW;
            if (Page::button("settings#tools#pcl", unlockLabel, unlockX, y + Page::FIELD_Y, unlockW, false, blocked,
                             0xf09c)) {
                PclThemes::unlock();
            }
#endif

            body.end();
        }
    }

    void draw(bool covered) {
        views.begin();
        if (views.page == VIEW_SERVER && !Features::enabled(Features::SERVER_BUILD)) {
            views.page = VIEW_HOME;
        }
        if (views.page == VIEW_BUILDER) {
            if (LauncherBuilderPage::draw(covered)) {
                views.go(VIEW_HOME);
            }
        } else if (views.page == VIEW_SERVER) {
            if (ServerBuilderPage::draw(covered)) {
                views.go(VIEW_HOME);
            }
        } else {
            drawHome(covered);
        }
        views.end();
    }

    void openBuilder() {
        views.page = VIEW_BUILDER;
        views.mix = 1.0f;
    }
}
