#include "ui/imgui/screens/launch/LoginDialog.h"
#include "app/launch/Game.h"
#include "app/system/Notices.h"
#include "app/system/Platform.h"
#include "ui/imgui/screens/shell/Dialog.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"

#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"

#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace LoginDialog {

    namespace blb = b_launcher_base;

    namespace {
        const char* const DIALOG = "login";
        constexpr float WIDTH = 520.0f;
        constexpr float PAD = 24.0f;
        constexpr float LINE_H = 20.0f;
        constexpr float SECTION_GAP = 16.0f;
        constexpr float WINDOW_MARGIN = 48.0f;
        constexpr float EDGE = 12.0f;
        constexpr float BUTTON_GAP = 10.0f;
        constexpr float COPY_SIZE = 28.0f;
        constexpr float COPY_GAP = 6.0f;

        std::optional<LoginCheck::Problem> shown;

        std::vector<std::string> wrapped(const std::string& text, float width, size_t limit) {
            return Dialog::wrapText(text, width, limit);
        }

        float lines(const std::vector<std::string>& list, float x, float top, uint32_t color, bool draw) {
            for (const std::string& line : list) {
                if (draw) {
                    UiRender::textY(line, x, top, LINE_H, color, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                }
                top += LINE_H;
            }
            return top;
        }

        std::string causeOf(const LoginCheck::Problem& problem) {
            switch (problem.reach) {
                case LoginCheck::Reach::Offline:
                    return std::string(I18n::tr("ui.launch.login.cause_offline"));
                case LoginCheck::Reach::LoginServer:
                    return std::string(I18n::tr("ui.launch.login.cause_server"));
                case LoginCheck::Reach::Reachable:
                    break;
            }
            return std::string(I18n::tr("ui.launch.login.cause_reachable"));
        }

        std::string hintsOf(const LoginCheck::Problem& problem) {
            switch (problem.reach) {
                case LoginCheck::Reach::Offline:
                    return std::string(I18n::tr("ui.launch.login.hint_offline"));
                case LoginCheck::Reach::LoginServer:
                    return std::string(I18n::tr("ui.launch.login.hint_server"));
                case LoginCheck::Reach::Reachable:
                    break;
            }
            return std::string(I18n::tr("ui.launch.login.hint_reachable"));
        }

        std::string offlineNote() {
            return std::string(I18n::tr("ui.launch.login.offline_note"));
        }

        float header(const std::string& title, float left, float top, bool draw) {
            if (draw) {
                UiRender::textY(title, left, top, 24.0f, UiTheme::textPrimary(), UiFont::MEDIUM, Page::TITLE_SIZE);
            }
            return top + 24.0f + SECTION_GAP;
        }

        float text(const LoginCheck::Problem& problem, size_t cap, float left, float top, float inner, bool draw) {
            top = lines(wrapped(causeOf(problem), inner, cap), left, top, UiTheme::textSecondary(), draw) +
                  SECTION_GAP;
            top = lines(wrapped(hintsOf(problem), inner, cap), left, top, UiTheme::textSecondary(), draw) +
                  SECTION_GAP;
            top = lines(wrapped(offlineNote(), inner, cap), left, top, UiTheme::textSecondary(), draw);
            if (!problem.reason.empty()) {
                top += SECTION_GAP;

                float rowH = std::max(LINE_H, COPY_SIZE);
                if (draw) {
                    float textW = std::max(0.0f, inner - COPY_SIZE - COPY_GAP);
                    std::string reason =
                            UiFont::fitEnd(problem.reason, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, textW);
                    UiRender::textY(reason, left, top + (rowH - LINE_H) * 0.5f, LINE_H, UiTheme::textFaint(),
                                    UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                    if (Page::iconButton("login#copy", 0xf0c5, std::string(I18n::tr("ui.launch.login.copy_error")),
                                         left + inner - COPY_SIZE, top, false) &&
                        Platform::setClipboardText(problem.reason)) {
                        Notices::add(Notices::Kind::Done, std::string(I18n::tr("ui.launch.login.copied_error")), 2000);
                    }
                }
                top += rowH;
            }
            return top + SECTION_GAP;
        }

        void launch(const LoginCheck::Problem& problem, bool offline) {
            Game::launch(problem.instance, problem.test, problem.account, problem.server, offline);
            Dialog::close();
        }

        float buttonWidth() {
            static constexpr I18n::key_id LABELS[] = {
                    I18n::key("ui.launch.cancel_launch"),
                    I18n::key("ui.launch.login.launch_offline"),
                    I18n::key("common.retry"),
            };
            float width = 0.0f;
            for (I18n::key_id label : LABELS) {
                width = std::max(width, Page::buttonWidth(std::string(I18n::tr(label))));
            }
            return std::max(96.0f, width);
        }

        float buttons(const LoginCheck::Problem& problem, float left, float top, float inner, bool draw) {
            bool offlineOnly = problem.reach == LoginCheck::Reach::Offline;
            std::string cancel(I18n::tr("ui.launch.cancel_launch"));
            std::string offline(I18n::tr("ui.launch.login.launch_offline"));
            std::string retry(I18n::tr("common.retry"));
            float width = buttonWidth();
            float total = width * (offlineOnly ? 2.0f : 3.0f) + BUTTON_GAP * (offlineOnly ? 1.0f : 2.0f);
            bool grid = total > inner;
            float cell = (inner - BUTTON_GAP) * 0.5f;
            float height = grid ? (offlineOnly ? Page::FIELD_H : Page::FIELD_H * 2.0f + BUTTON_GAP) : Page::FIELD_H;
            if (!draw) {
                return top + height;
            }
            if (grid) {
                width = cell;
            }
            float cancelX = grid ? left : left + inner - total;
            float offlineX = grid ? left + cell + BUTTON_GAP : cancelX + width + BUTTON_GAP;
            float retryX = grid ? left : offlineX + width + BUTTON_GAP;
            float retryY = grid ? top + Page::FIELD_H + BUTTON_GAP : top;
            bool cancelled = Page::button("login#cancel", cancel, cancelX, top, width, false, false);
            bool offlineClicked = Page::button("login#offline", offline, offlineX, top, width, offlineOnly, false);
            bool retried =
                    offlineOnly ? false : Page::button("login#retry", retry, retryX, retryY, width, true, false);
            if (cancelled) {
                Dialog::close();
            } else if (offlineClicked) {
                launch(problem, true);
            } else if (retried) {
                launch(problem, false);
            }
            return top + height;
        }

        float paint(const LoginCheck::Problem& problem, size_t cap, float x, float y, float w, bool draw) {
            float left = x + PAD;
            float inner = w - 2.0f * PAD;
            float top = header(std::string(I18n::tr("ui.launch.login.title")), left, y + PAD, draw);
            top = text(problem, cap, left, top, inner, draw);
            return buttons(problem, left, top, inner, draw) + PAD - y;
        }

        size_t fitting(const LoginCheck::Problem& problem, float width) {
            float room = MainWindow::height() - WINDOW_MARGIN;
            for (size_t cap : {6u, 4u, 2u}) {
                if (paint(problem, cap, 0.0f, 0.0f, width, false) <= room) {
                    return cap;
                }
            }
            return 1;
        }

        float widthOf() {
            return std::min(WIDTH, MainWindow::width() - 2.0f * EDGE);
        }

        void body(float x, float y, float w, float h) {
            if (!shown) {
                Dialog::close();
                return;
            }
            LoginCheck::Problem problem = *shown;
            float needed = paint(problem, fitting(problem, w), x, y, w, true);
            float width = widthOf();
            if (std::abs(width - w) > 0.5f) {
                needed = paint(problem, fitting(problem, width), 0.0f, 0.0f, width, false);
            }
            if (std::abs(needed - h) > 0.5f || std::abs(width - w) > 0.5f) {
                Dialog::resize(DIALOG, width, needed);
            }
        }
    }

    void open(const LoginCheck::Problem& problem) {
        float width = widthOf();
        float height = paint(problem, fitting(problem, width), 0.0f, 0.0f, width, false);
        Dialog::open(DIALOG, width, height, body, [] { shown.reset(); });
        shown = problem;
    }
}
