#include "ui/imgui/screens/multiplayer/MultiplayerScreen.h"
#include "ui/imgui/screens/shell/Dialog.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "app/instances/Instances.h"
#include "app/launch/Game.h"
#include "app/multiplayer/Multiplayer.h"
#include "app/multiplayer/RoomApi.h"

#include "ui/imgui/menu/MenuItems.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/Notifications.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiPageTransition.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"

#include "imgui.h"

#include <core/base/i18n.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

namespace MultiplayerScreen {

    namespace {
        using Multiplayer::Role;
        using Multiplayer::Stage;

        constexpr int VIEW_HOME = 0;
        constexpr int VIEW_WAIT = 1;
        constexpr int VIEW_ROOM = 2;

        constexpr float CODE_SIZE = 18.0f;
        constexpr float BUTTON_MIN = 96.0f;
        constexpr float ICON_INSET = 20.0f;
        constexpr float WELCOME_W = 360.0f;
        constexpr float OPTION_H = 56.0f;
        constexpr float OPTION_ICON = 32.0f;
        constexpr float LINE_H = 20.0f;
        constexpr float DIALOG_W = 380.0f;
        constexpr float DIALOG_PAD = 24.0f;
        constexpr float JOIN_H = 236.0f;
        constexpr float PORT_H = 214.0f;
        constexpr float BOX_W = 42.0f;
        constexpr float BOX_H = 52.0f;
        constexpr float BOX_GAP = 8.0f;
        constexpr float BOX_TEXT = 22.0f;
        constexpr int CODE_LENGTH = 6;
        constexpr int PORT_LENGTH = 5;
        constexpr int ROOM_LIMIT = 10;
        const char* const CODE_INPUT = "multiplayer#codeInput";
        const char* const PORT_INPUT = "multiplayer#portInput";
        const char* const JOIN_DIALOG = "multiplayer#join";
        const char* const PORT_DIALOG = "multiplayer#port";

        PageTransition views(VIEW_HOME);
        bool waiting = false;
        int waitSerial = 0;
        std::string joinNotice;
        std::string noticeFor;
        double shakeAt = -10.0;

        uint32_t onlineColor() {
            return UiTheme::success();
        }

        float paragraph(const std::string& text, float x, float y, float w, uint32_t color, bool centred) {
            std::vector<std::string> lines = UiFont::wrap(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, w);
            for (size_t i = 0; i < lines.size(); i++) {
                float lineX = x;
                if (centred) {
                    lineX = x + (w - UiFont::width(lines[i], UiFont::MEDIUM, UiWidgets::TEXT_CONTROL)) * 0.5f;
                }
                UiRender::textY(lines[i], lineX, y + i * LINE_H, LINE_H, color, UiFont::MEDIUM,
                                UiWidgets::TEXT_CONTROL);
            }
            return lines.size() * LINE_H;
        }

        float paragraphHeight(const std::string& text, float w) {
            return UiFont::wrap(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, w).size() * LINE_H;
        }

        bool dimButton(const std::string& id, const std::string& text, float x, float y, float w, bool primary,
                       bool ready, bool blocked, int glyph) {
            float saved = UiRender::alphaMul;
            if (!ready) {
                UiRender::alphaMul = saved * 0.5f;
            }
            bool pressed = Page::button(id, text, x, y, w, primary, blocked || !ready, glyph);
            UiRender::alphaMul = saved;
            return pressed && ready;
        }

        float labelRight(const std::string& label) {
            return Page::left() + 16.0f + UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 16.0f;
        }

        void explain(const std::string& id, const std::string& text, float rowY, float right, bool blocked) {
            if (!blocked && NewUi::hit(Page::left(), rowY, right - Page::left(), Page::ROW_H)) {
                NewUi::markDoc(id, text, Page::left() + 6.0f, rowY + Page::ROW_H + 10.0f);
            }
        }

        void valueText(const std::string& text, float right, float left, float rowY, uint32_t color) {
            std::string shown =
                    UiFont::fitEnd(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, std::max(0.0f, right - left));
            float w = UiFont::width(shown, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            UiRender::textY(shown, right - w, rowY, Page::ROW_H, color, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
        }

        void hint(const std::string& text, float right, float rowY) {
            float left = Page::left() + 16.0f;
            std::string shown =
                    UiFont::fitEnd(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, std::max(0.0f, right - left));
            UiRender::textY(shown, left, rowY, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
        }

        std::string digits(const std::string& text, size_t limit) {
            std::string out;
            for (char c : text) {
                if (c >= '0' && c <= '9' && out.size() < limit) {
                    out.push_back(c);
                }
            }
            return out;
        }

        std::string cleanInput(const char* id, size_t limit) {
            if (!UiInput::isFocused(id)) {
                UiInput::focus(id, (int) limit);
            }
            std::string raw = UiInput::get(id);
            std::string clean = digits(raw, limit);
            if (clean != raw) {
                UiInput::set(id, clean);
            }
            return clean;
        }

        bool enterPressed() {
            return ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
        }

        bool blink() {
            UiState::keepAnimating();
            return std::fmod(ImGui::GetTime(), 1.06) < 0.53;
        }

        void caret(float x, float y, float h) {
            if (blink()) {
                UiRender::rect(x - 0.75f, y, 1.5f, h, UiTheme::textPrimary());
            }
        }

        std::string worldName(const LanWorlds::World& world) {
            return world.name.empty() ? std::string(I18n::tr("ui.multiplayer.lan_world_fallback")) : world.name;
        }

        void startHosting(int picked, int typed) {
            if (picked > 0) {
                Multiplayer::pick(picked);
            }
            Multiplayer::type(typed);
            Multiplayer::host();
            waiting = false;
        }

        void serviceLine(float cx, float y, float maxW, bool blocked) {
            const Multiplayer::Service& service = Multiplayer::service();
            std::string text;
            uint32_t dot = 0;
            uint32_t ink = UiTheme::textMuted();
            if (!service.known) {
                text = std::string(I18n::tr("ui.multiplayer.service.checking"));
            } else if (!service.reachable) {
                text = std::string(I18n::tr("ui.multiplayer.service.unreachable"));
                dot = UiTheme::danger();
            } else if (service.maintenance) {
                text = service.message.empty() ? std::string(I18n::tr("ui.multiplayer.service.maintenance"))
                                               : service.message;
                dot = UiTheme::danger();
                ink = UiTheme::danger();
            } else {
                text = I18n::trf("ui.multiplayer.service.availability", service.available, service.total);
                dot = service.available > 0 ? onlineColor() : UiTheme::danger();
            }
            float lead = dot != 0 ? 15.0f : 18.0f;
            std::string shown = UiFont::fitEnd(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, maxW - lead);
            float shownW = UiFont::width(shown, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            float x = cx - (lead + shownW) * 0.5f;
            float cy = y + LINE_H * 0.5f;
            if (dot != 0) {
                UiRender::circle(x + 3.5f, cy, 3.5f, dot);
            } else {
                Page::spinner(x + 5.0f, cy, 5.0f, UiTheme::accent());
            }
            UiRender::textY(shown, x + lead, y, LINE_H, ink, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            if (!blocked && shown != text && NewUi::hit(x + lead, y, shownW, LINE_H)) {
                Page::tooltip(text, x + lead, y, shownW, LINE_H);
            }
        }

        bool optionRow(const std::string& id, int glyph, const std::string& label, const std::string& note, float x,
                       float y, float w, float h, int index, int count, bool enabled, bool blocked) {
            bool live = enabled && !blocked;
            bool hovered = live && NewUi::hit(x, y, w, h);
            float hover = UiState::motion(id + "#hover", hovered ? 1.0f : 0.0f, 20.0f);
            if (hover > 0.001f) {
                UiRender::roundRect(x, y, w, h, 12.0f, UiTheme::overlay(Ui::round(14 * hover)),
                                    Page::rowCorners(index, count));
            }
            float saved = UiRender::alphaMul;
            if (!enabled) {
                UiRender::alphaMul = saved * 0.5f;
            }
            float iconX = x + 14.0f;
            float iconY = y + (h - OPTION_ICON) * 0.5f;
            if (glyph != 0) {
                UiRender::roundRect(iconX, iconY, OPTION_ICON, OPTION_ICON, 8.0f, UiTheme::accentSoft(36));
                UiWidgets::icon(Ui::glyph(glyph), iconX + OPTION_ICON * 0.5f, iconY + OPTION_ICON * 0.5f,
                                UiTheme::accentText(), 13.0f);
            }
            float textX = glyph != 0 ? iconX + OPTION_ICON + 14.0f : x + 16.0f;
            float right = x + w - 16.0f;
            float centerY = y + h * 0.5f;
            UiWidgets::icon(Ui::glyph(0xf054), right - 4.0f, centerY,
                            UiRender::mix(UiTheme::textMuted(), UiTheme::textPrimary(), hover), 9.0f);
            float noteRight = right - 20.0f;
            if (!note.empty()) {
                float noteW = UiFont::width(note, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                UiRender::textY(note, noteRight - noteW, y, h, UiTheme::textMuted(), UiFont::MEDIUM,
                                UiWidgets::TEXT_CONTROL);
                noteRight -= noteW + 12.0f;
            }
            std::string shown =
                    UiFont::fitEnd(label, UiFont::MEDIUM, UiWidgets::TEXT_BODY, std::max(0.0f, noteRight - textX));
            UiRender::textY(shown, textX, y, h, UiTheme::textPrimary(), UiFont::MEDIUM, UiWidgets::TEXT_BODY);
            UiRender::alphaMul = saved;
            if (live && NewUi::click(x, y, w, h)) {
                UiSound::request(UiSound::PAGE);
                return true;
            }
            return false;
        }

        float dialogWidth(const std::string& title, const std::string& text) {
            float titleW = UiFont::width(title, UiFont::MEDIUM, Page::TITLE_SIZE);
            float textW = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            float needed = std::max(titleW, textW) + 2.0f * DIALOG_PAD;
            float limit = std::max(DIALOG_W, MainWindow::width() - 48.0f);
            return std::min(limit, std::max(DIALOG_W, std::ceil(needed)));
        }

        void dialogHeader(const std::string& title, const std::string& text, float x, float y, float w) {
            std::string shownTitle = UiFont::fitEnd(title, UiFont::MEDIUM, Page::TITLE_SIZE, w - 2.0f * DIALOG_PAD);
            UiRender::textY(shownTitle, x + DIALOG_PAD, y + 20.0f, 24.0f, UiTheme::textPrimary(), UiFont::MEDIUM,
                            Page::TITLE_SIZE);
            std::string shown = UiFont::fitEnd(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, w - 2.0f * DIALOG_PAD);
            UiRender::textY(shown, x + DIALOG_PAD, y + 48.0f, LINE_H, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
        }

        bool dialogButtons(const std::string& id, const std::string& confirm, int glyph, bool ready, float x, float y,
                           float w, float h) {
            float buttonY = y + h - DIALOG_PAD - Page::FIELD_H;
            float confirmW = std::max(88.0f, Page::buttonWidth(confirm, glyph));
            float confirmX = x + w - DIALOG_PAD - confirmW;
            const std::string cancel(I18n::tr("common.cancel"));
            float cancelW = std::max(72.0f, Page::buttonWidth(cancel));
            if (Page::button(id + "#cancel", cancel, confirmX - 8.0f - cancelW, buttonY, cancelW, false, false)) {
                Dialog::close();
                return false;
            }
            bool pressed = dimButton(id + "#confirm", confirm, confirmX, buttonY, confirmW, true, ready, false, glyph);
            return pressed || (ready && enterPressed());
        }

        void blurInput(const char* id) {
            if (UiInput::isFocused(id)) {
                UiInput::blur();
            }
        }

        float shakeOffset() {
            double elapsed = ImGui::GetTime() - shakeAt;
            if (elapsed < 0.0 || elapsed >= 0.5) {
                return 0.0f;
            }
            UiState::keepAnimating();
            return (float) (std::sin(elapsed * 42.0) * 7.0 * std::exp(-elapsed * 7.0));
        }

        void finishJoin(const std::string& code) {
            blurInput(CODE_INPUT);
            Dialog::close();
            Multiplayer::forgetLookup();
            UiInput::set(CODE_INPUT, std::string());
            joinNotice.clear();
            Multiplayer::join(code);
        }

        void joinBody(float x, float y, float w, float h) {
            dialogHeader(std::string(I18n::tr("ui.multiplayer.join_room")),
                         std::string(I18n::tr("ui.multiplayer.join_hint")), x, y, w);
            std::string code = cleanInput(CODE_INPUT, CODE_LENGTH);
            const Multiplayer::Lookup& lookup = Multiplayer::lookup();
            bool complete = (int) code.size() == CODE_LENGTH;
            if (!complete && !lookup.code.empty()) {
                Multiplayer::forgetLookup();
            } else if (complete && lookup.code != code) {
                Multiplayer::check(code);
            } else if (complete && lookup.done && lookup.exists) {
                finishJoin(code);
                return;
            } else if (complete && lookup.done && lookup.error.empty()) {
                joinNotice = I18n::trf("ui.multiplayer.room_not_found", code);
                noticeFor.clear();
                shakeAt = ImGui::GetTime();
                Multiplayer::forgetLookup();
                UiInput::set(CODE_INPUT, std::string());
                code.clear();
                complete = false;
            } else if (complete && lookup.done) {
                joinNotice = lookup.error;
                noticeFor = code;
            }
            if (!joinNotice.empty() && code != noticeFor) {
                joinNotice.clear();
            }
            bool checking = complete && lookup.checking && lookup.code == code;
            bool retryable = complete && lookup.done && !lookup.error.empty() && lookup.code == code;

            bool focused = UiInput::isFocused(CODE_INPUT);
            float total = CODE_LENGTH * BOX_W + (CODE_LENGTH - 1) * BOX_GAP;
            float boxesX = x + (w - total) * 0.5f + shakeOffset();
            float boxesY = y + 86.0f;
            int filled = (int) code.size();
            for (int i = 0; i < CODE_LENGTH; i++) {
                float boxX = boxesX + i * (BOX_W + BOX_GAP);
                bool active = focused && !checking && (i == filled || (filled == CODE_LENGTH && i == CODE_LENGTH - 1));
                float lit = UiState::motion("multiplayer#box#" + std::to_string(i), active ? 1.0f : 0.0f, 18.0f);
                UiRender::roundRect(boxX, boxesY, BOX_W, BOX_H, 10.0f, UiTheme::surfaceRaised());
                UiRender::outline(boxX, boxesY, BOX_W, BOX_H, 10.0f,
                                  UiRender::mix(UiTheme::border(UiTheme::outlineSoft()), UiTheme::accent(), lit));
                if (i < filled) {
                    std::string digit(1, code[(size_t) i]);
                    float digitW = UiFont::width(digit, UiFont::MEDIUM, BOX_TEXT);
                    UiRender::textY(digit, boxX + (BOX_W - digitW) * 0.5f, boxesY, BOX_H,
                                    checking ? UiTheme::textMuted() : UiTheme::textPrimary(), UiFont::MEDIUM, BOX_TEXT);
                } else if (active) {
                    caret(boxX + BOX_W * 0.5f, boxesY + 15.0f, BOX_H - 30.0f);
                }
            }

            float cx = x + w * 0.5f;
            float noticeY = boxesY + BOX_H + 12.0f;
            if (checking) {
                const std::string text(I18n::tr("multiplayer.stage.finding"));
                float textW = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                float startX = cx - (textW + 18.0f) * 0.5f;
                Page::spinner(startX + 5.0f, noticeY + LINE_H * 0.5f, 5.0f, UiTheme::accent());
                UiRender::textY(text, startX + 18.0f, noticeY, LINE_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                UiWidgets::TEXT_CONTROL);
            } else if (!joinNotice.empty()) {
                std::string shown =
                        UiFont::fitEnd(joinNotice, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, w - 2.0f * DIALOG_PAD);
                Page::centredText(shown, cx, noticeY, LINE_H, UiTheme::danger(), UiWidgets::TEXT_CONTROL);
            }

            if (dialogButtons("multiplayer#join",
                              std::string(I18n::tr(retryable ? I18n::key("common.retry")
                                                             : I18n::key("ui.multiplayer.join"))),
                              retryable ? 0xf2f1 : 0xf2f6, complete && !checking, x, y, w, h)) {
                Multiplayer::check(code);
            }
        }

        void openJoin() {
            Multiplayer::forgetLookup();
            joinNotice.clear();
            noticeFor.clear();
            shakeAt = -10.0;
            std::string pasted = Ui::trim(UiInput::clipboard());
            UiInput::set(CODE_INPUT, RoomApi::validCode(pasted) ? pasted : std::string());
            float w = dialogWidth(std::string(I18n::tr("ui.multiplayer.join_room")),
                                  std::string(I18n::tr("ui.multiplayer.join_hint")));
            Dialog::open(JOIN_DIALOG, w, JOIN_H, joinBody, [] {
                blurInput(CODE_INPUT);
                Multiplayer::forgetLookup();
            });
            UiInput::focus(CODE_INPUT, CODE_LENGTH);
        }

        void portBody(float x, float y, float w, float h) {
            dialogHeader(std::string(I18n::tr("ui.multiplayer.manual_port")),
                         std::string(I18n::tr("ui.multiplayer.port_hint")), x, y, w);
            std::string port = cleanInput(PORT_INPUT, PORT_LENGTH);
            int value = port.empty() ? 0 : std::stoi(port);
            bool valid = value > 0 && value <= 65535;
            bool focused = UiInput::isFocused(PORT_INPUT);
            float fieldX = x + DIALOG_PAD;
            float fieldY = y + 86.0f;
            float fieldW = w - 2.0f * DIALOG_PAD;
            float lit = UiState::motion("multiplayer#portField", focused ? 1.0f : 0.0f, 18.0f);
            UiRender::roundRect(fieldX, fieldY, fieldW, BOX_H, 10.0f, UiTheme::surfaceRaised());
            UiRender::outline(fieldX, fieldY, fieldW, BOX_H, 10.0f,
                              UiRender::mix(UiTheme::border(UiTheme::outlineSoft()), UiTheme::accent(), lit));
            float textX = fieldX + 16.0f;
            if (port.empty() && !focused) {
                UiRender::textY(std::string(I18n::tr("ui.multiplayer.port_placeholder")), textX, fieldY, BOX_H,
                                UiTheme::textFaint(), UiFont::MEDIUM, BOX_TEXT);
            } else {
                UiRender::textY(port, textX, fieldY, BOX_H, UiTheme::textPrimary(), UiFont::MEDIUM, BOX_TEXT);
            }
            if (focused) {
                caret(textX + UiFont::width(port, UiFont::MEDIUM, BOX_TEXT) + 1.0f, fieldY + 15.0f, BOX_H - 30.0f);
            }
            if (dialogButtons("multiplayer#port", std::string(I18n::tr("ui.multiplayer.create_room")), 0xf067, valid, x,
                              y, w, h)) {
                blurInput(PORT_INPUT);
                Dialog::close();
                startHosting(0, value);
                UiInput::set(PORT_INPUT, std::string());
            }
        }

        void openPort() {
            UiInput::set(PORT_INPUT, std::string());
            float w = dialogWidth(std::string(I18n::tr("ui.multiplayer.manual_port")),
                                  std::string(I18n::tr("ui.multiplayer.port_hint")));
            Dialog::open(PORT_DIALOG, w, PORT_H, portBody, [] { blurInput(PORT_INPUT); });
            UiInput::focus(PORT_INPUT, PORT_LENGTH);
        }

        void homeView(bool blocked) {
            float cx = Page::left() + Page::width() * 0.5f;
            float middle = MainWindow::height() * 0.5f;
            if (!Multiplayer::available()) {
                Page::centredText(std::string(I18n::tr("multiplayer.zt.unavailable")), cx, middle - 12.0f, 24.0f,
                                  UiTheme::textMuted(), UiWidgets::TEXT_BODY);
                return;
            }
            float cardH = 2 * OPTION_H;
            float total = 24.0f + 22.0f + cardH;
            float y = std::max(Page::top(), middle - total * 0.5f);
            Page::centredText(std::string(I18n::tr("system.features.multiplayer")), cx, y, 24.0f, UiTheme::textPrimary(),
                              Page::TITLE_SIZE);
            y += 24.0f + 22.0f;
            float x = cx - WELCOME_W * 0.5f;
            Page::listCard(x, y, WELCOME_W, OPTION_H, 2);
            const Multiplayer::Service& service = Multiplayer::service();
            bool hostable = Multiplayer::canHost();
            std::string note = hostable
                    ? std::string()
                    : std::string(I18n::tr(service.maintenance ? I18n::key("ui.multiplayer.service.maintenance_short")
                                                               : I18n::key("ui.multiplayer.service.unavailable_short")));
            if (optionRow("multiplayer#create", 0xf233, std::string(I18n::tr("ui.multiplayer.create_room")), note, x, y,
                          WELCOME_W, OPTION_H, 0, 2, hostable, blocked)) {
                waiting = true;
                waitSerial = Multiplayer::worldsSerial();
            }
            if (optionRow("multiplayer#enter", 0xf2f6, std::string(I18n::tr("ui.multiplayer.join_room")), std::string(),
                          x, y + OPTION_H, WELCOME_W, OPTION_H, 1, 2, true, blocked)) {
                openJoin();
            }
            serviceLine(cx, MainWindow::height() - 28.0f - LINE_H, Page::width(), blocked);
        }

        void waitView(bool blocked) {
            float cx = Page::left() + Page::width() * 0.5f;
            float middle = MainWindow::height() * 0.5f;
            bool fresh = Multiplayer::worldsSerial() != waitSerial;
            std::vector<LanWorlds::World> worlds = fresh ? Multiplayer::worlds() : std::vector<LanWorlds::World>();
            bool hostable = Multiplayer::canHost();
            if (worlds.size() == 1 && hostable) {
                startHosting(worlds.front().port, 0);
                return;
            }
            float textW = WELCOME_W + 40.0f;
            const std::string waitText(I18n::tr("ui.multiplayer.wait_hint"));
            float textH = paragraphHeight(waitText, textW);
            int rows = (int) worlds.size();
            float listH = rows > 1 ? 18.0f + rows * Page::ROW_H : 0.0f;
            float total = 28.0f + 18.0f + 24.0f + 10.0f + textH + listH + 22.0f + LINE_H + 22.0f + Page::FIELD_H;
            float y = std::max(Page::top(), middle - total * 0.5f);

            UiRender::circle(cx, y + 14.0f, 14.0f, UiTheme::accentSoft(36));
            UiWidgets::icon(Ui::glyph(0xf6ff), cx, y + 14.0f, UiTheme::accentText(), 12.0f);
            y += 28.0f + 18.0f;
            Page::centredText(std::string(I18n::tr("ui.multiplayer.wait_title")), cx, y, 24.0f, UiTheme::textPrimary(),
                              Page::TITLE_SIZE);
            y += 24.0f + 10.0f;
            y += paragraph(waitText, cx - textW * 0.5f, y, textW, UiTheme::textMuted(), true);

            if (rows > 1) {
                y += 18.0f;
                float x = cx - WELCOME_W * 0.5f;
                Page::listCard(x, y, WELCOME_W, Page::ROW_H, rows);
                for (int i = 0; i < rows; i++) {
                    const LanWorlds::World& world = worlds[(size_t) i];
                    if (optionRow("multiplayer#world#" + std::to_string(world.port), 0, worldName(world),
                                  I18n::trf("ui.multiplayer.port_label", world.port), x, y + i * Page::ROW_H, WELCOME_W,
                                  Page::ROW_H, i, rows, hostable, blocked)) {
                        startHosting(world.port, 0);
                        return;
                    }
                }
                y += rows * Page::ROW_H;
            }

            y += 22.0f;
            if (!hostable) {
                serviceLine(cx, y, Page::width(), blocked);
            } else {
                std::string status(I18n::tr(rows > 1 ? I18n::key("ui.multiplayer.multiple_worlds")
                                                     : I18n::key("ui.multiplayer.waiting_world")));
                float statusW = UiFont::width(status, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                float statusX = cx - (statusW + 18.0f) * 0.5f;
                if (rows > 1) {
                    Page::centredText(status, cx, y, LINE_H, UiTheme::textMuted(), UiWidgets::TEXT_CONTROL);
                } else {
                    Page::spinner(statusX + 5.0f, y + LINE_H * 0.5f, 5.0f, UiTheme::accent());
                    UiRender::textY(status, statusX + 18.0f, y, LINE_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                    UiWidgets::TEXT_CONTROL);
                }
            }
            y += LINE_H + 22.0f;

            const std::string back(I18n::tr("common.back"));
            const std::string manual(I18n::tr("ui.multiplayer.manual_port"));
            float backW = std::max(72.0f, Page::buttonWidth(back, 0xf053));
            float manualW = Page::buttonWidth(manual, 0xf11c);
            float buttonsX = cx - (backW + 8.0f + manualW) * 0.5f;
            if (Page::button("multiplayer#wait#back", back, buttonsX, y, backW, false, blocked, 0xf053) ||
                Page::escape(blocked)) {
                waiting = false;
            }
            if (dimButton("multiplayer#wait#manual", manual, buttonsX + backW + 8.0f, y, manualW, false, hostable,
                          blocked, 0xf11c)) {
                openPort();
            }
        }

        void codeRow(const Multiplayer::State& state, float rowY, bool blocked) {
            const std::string label(I18n::tr("ui.multiplayer.room_code"));
            Page::label(label, rowY);
            if (state.code.empty()) {
                valueText(std::string(I18n::tr(state.stage == Stage::Failed
                                                       ? I18n::key("ui.multiplayer.code_not_created")
                                                       : I18n::key("ui.multiplayer.code_assigning"))),
                          Page::controlRight(), labelRight(label), rowY, UiTheme::textMuted());
                return;
            }
            float copyX = Page::controlRight() - ICON_INSET;
            if (Page::iconButton("multiplayer#copyCode", 0xf0c5, std::string(I18n::tr("ui.multiplayer.copy_code")),
                                 copyX, rowY + 6.0f, blocked)) {
                UiInput::setClipboard(state.code);
                Notifications::add(Notifications::INFO, std::string(I18n::tr("ui.multiplayer.code_copied")), 2500);
            }
            float w = UiFont::width(state.code, UiFont::MEDIUM, CODE_SIZE);
            UiRender::textY(state.code, copyX - 4.0f - w, rowY, Page::ROW_H, UiTheme::textPrimary(), UiFont::MEDIUM,
                            CODE_SIZE);
        }

        void statusRow(const Multiplayer::State& state, float rowY) {
            const std::string label(I18n::tr("ui.multiplayer.status"));
            Page::label(label, rowY);
            bool failed = state.stage == Stage::Failed;
            bool ready = state.stage == Stage::Ready;
            std::string text = Multiplayer::stageText();
            bool live = ready && (state.role == Role::Guest || state.published);
            if (live && state.role == Role::Host) {
                text = state.links > 0
                        ? I18n::trf(state.links == 1 ? I18n::key("ui.multiplayer.status_host_links_one")
                                                     : I18n::key("ui.multiplayer.status_host_links"),
                                    text, state.links)
                        : I18n::trf("ui.multiplayer.status_host_waiting", text);
            }
            float right = Page::controlRight();
            float cy = rowY + Page::ROW_H * 0.5f;
            if (!ready && !failed) {
                Page::spinner(right - 6.0f, cy, 6.0f, UiTheme::accent());
                right -= 22.0f;
            }
            valueText(text, right, labelRight(label), rowY, failed ? UiTheme::danger() : UiTheme::textSecondary());
        }

        void addressRow(const Multiplayer::State& state, float rowY, bool blocked) {
            const std::string label(I18n::tr("ui.multiplayer.server_address"));
            Page::label(label, rowY);
            float left = labelRight(label);
            if (state.address.empty()) {
                valueText(std::string(I18n::tr("ui.multiplayer.address_pending")), Page::controlRight(), left, rowY,
                          UiTheme::textMuted());
            } else {
                float copyX = Page::controlRight() - ICON_INSET;
                if (Page::iconButton("multiplayer#copyAddress", 0xf0c5,
                                     std::string(I18n::tr("ui.multiplayer.copy_address")), copyX, rowY + 6.0f,
                                     blocked)) {
                    UiInput::setClipboard(state.address);
                    Notifications::add(Notifications::INFO, std::string(I18n::tr("ui.multiplayer.address_copied")),
                                       2500);
                }
                valueText(state.address, copyX - 4.0f, left, rowY, UiTheme::textPrimary());
            }
            explain("multiplayer#address#doc", std::string(I18n::tr("ui.multiplayer.address_doc")), rowY, left,
                    blocked);
        }

        void playRow(const Multiplayer::State& state, float rowY, bool blocked) {
            const std::string label(I18n::tr("ui.multiplayer.enter_game"));
            Page::label(label, rowY);
            const Instances::Entry* entry = Instances::find(Instances::selected());
            bool ready = state.stage == Stage::Ready && !state.address.empty() && entry != nullptr;
            const std::string text(I18n::tr("ui.multiplayer.launch_and_join"));
            float w = std::max(BUTTON_MIN, Page::buttonWidth(text, 0xf04b));
            float left = labelRight(label);
            valueText(entry != nullptr ? entry->info.id : std::string(I18n::tr("ui.multiplayer.no_instance_selected")),
                      Page::controlRight() - w - 12.0f, left, rowY, UiTheme::textMuted());
            if (dimButton("multiplayer#play", text, Page::controlRight() - w, rowY + Page::FIELD_Y, w, true, ready,
                          blocked, 0xf04b)) {
                Game::launch(entry->key, false, std::string(), state.address);
            }
            explain("multiplayer#play#doc", std::string(I18n::tr("ui.multiplayer.play_doc")), rowY, left, blocked);
        }

        int roomRows(const Multiplayer::State& state) {
            return state.role == Role::Host ? 2 : 4;
        }

        float roomCard(const Multiplayer::State& state, float y, bool blocked) {
            bool hosting = state.role == Role::Host;
            Page::caption(std::string(I18n::tr(hosting ? I18n::key("ui.multiplayer.your_room")
                                                       : I18n::key("ui.multiplayer.joined_room"))),
                          y);
            float rowY = y + Page::CAPTION_H;
            int rows = roomRows(state);
            Page::card(rowY, rows);
            codeRow(state, rowY, blocked);
            statusRow(state, rowY + Page::ROW_H);
            if (!hosting) {
                addressRow(state, rowY + 2 * Page::ROW_H, blocked);
                playRow(state, rowY + 3 * Page::ROW_H, blocked);
            }
            return rowY + rows * Page::ROW_H;
        }

        void memberMenu(const Multiplayer::Member& member, float rightEdge, float y) {
            std::string device = member.device;
            float menuW = 150.0f;
            menuW = std::max(menuW, UiFont::width(std::string(I18n::tr("ui.multiplayer.kick_member")), UiFont::MEDIUM,
                                                  UiWidgets::TEXT_CONTROL) +
                                            60.0f);
            menuW = std::max(menuW, UiFont::width(std::string(I18n::tr("ui.multiplayer.ban_member")), UiFont::MEDIUM,
                                                  UiWidgets::TEXT_CONTROL) +
                                            60.0f);
            NewUi::openMenu(
                    "multiplayer#member#menu",
                    [device] {
                        MenuItems items;
                        items.push_back(ActionMenuItem::make(std::string(I18n::tr("ui.multiplayer.kick_member")),
                                                             0xf2f5, [device] { Multiplayer::kick(device, false); }));
                        items.push_back(ActionMenuItem::make(std::string(I18n::tr("ui.multiplayer.ban_member")), 0xf05e,
                                                             [device] { Multiplayer::kick(device, true); })
                                                ->dangerous()
                                                ->confirmFirst());
                        return items;
                    },
                    rightEdge - menuW, y, menuW);
        }

        void memberRow(const Multiplayer::Member& member, float rowY, bool manage, bool blocked) {
            float cy = rowY + Page::ROW_H * 0.5f;
            UiWidgets::icon(Ui::glyph(member.host ? 0xf521 : 0xf108), Page::left() + 24.0f, cy,
                            UiTheme::textSecondary(), 12.0f);
            float x = Page::left() + 44.0f;
            std::string name = member.name.empty() ? I18n::trf("multiplayer.device_label", member.device) : member.name;
            name = UiFont::fitEnd(name, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, Page::width() * 0.45f);
            UiRender::textY(name, x, rowY, Page::ROW_H, member.online ? UiTheme::textPrimary() : UiTheme::textMuted(),
                            UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            x += UiFont::width(name, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 8.0f;
            if (member.host) {
                x += Page::tag(std::string(I18n::tr("ui.multiplayer.tag_host")), x, rowY, UiTheme::accentSoft(40),
                               UiTheme::accentText()) +
                        4.0f;
            }
            if (member.self) {
                x += Page::tag(std::string(I18n::tr("ui.multiplayer.tag_self")), x, rowY, UiTheme::surfaceRaised(),
                               UiTheme::textSecondary()) +
                        4.0f;
            }
            float right = Page::controlRight();
            if (manage && !member.self) {
                float menuX = right - ICON_INSET;
                if (Page::iconButton("multiplayer#member#" + member.device, 0xf142,
                                     std::string(I18n::tr("ui.multiplayer.manage_member")), menuX, rowY + 6.0f,
                                     blocked)) {
                    memberMenu(member, menuX + 28.0f, rowY + 34.0f);
                }
                right = menuX - 4.0f;
            }
            if (!member.online) {
                valueText(std::string(I18n::tr("ui.multiplayer.member_offline")), right, x + 8.0f, rowY,
                          UiTheme::textMuted());
            }
        }

        float membersCard(const Multiplayer::State& state, float y, bool blocked) {
            int count = (int) state.members.size();
            Page::caption(I18n::trf("ui.multiplayer.members_caption", count, ROOM_LIMIT), y);
            float rowY = y + Page::CAPTION_H;
            int rows = std::max(1, count);
            bool manage = state.role == Role::Host && state.stage == Stage::Ready;
            Page::card(rowY, rows);
            if (count == 0) {
                hint(std::string(I18n::tr("ui.multiplayer.no_members")), Page::controlRight(), rowY);
            }
            for (int i = 0; i < count; i++) {
                float memberY = rowY + i * Page::ROW_H;
                if (Page::shown(memberY)) {
                    memberRow(state.members[i], memberY, manage, blocked);
                }
            }
            return rowY + rows * Page::ROW_H;
        }

        std::vector<std::string> detailLines(const std::string& detail) {
            std::vector<std::string> out;
            size_t from = 0;
            while (from <= detail.size()) {
                size_t end = detail.find('\n', from);
                std::string line = detail.substr(from, end == std::string::npos ? std::string::npos : end - from);
                if (!line.empty()) {
                    out.push_back(line);
                }
                if (end == std::string::npos) {
                    break;
                }
                from = end + 1;
            }
            return out;
        }

        float errorTextWidth() {
            return Page::width() - 32.0f - 34.0f;
        }

        float errorHeight(const Multiplayer::State& state) {
            std::vector<std::string> lines = detailLines(state.detail);
            float h = 0.0f;
            for (size_t i = 0; i < lines.size(); i++) {
                h += paragraphHeight(lines[i], errorTextWidth()) + (i > 0 ? 6.0f : 0.0f);
            }
            return std::max(Page::ROW_H, h + 28.0f);
        }

        void errorCard(const Multiplayer::State& state, float y, bool blocked) {
            Page::caption(std::string(I18n::tr("ui.multiplayer.error_details")), y);
            float top = y + Page::CAPTION_H;
            float h = errorHeight(state);
            Page::card(Page::left(), top, Page::width(), h);
            std::vector<std::string> lines = detailLines(state.detail);
            float textY = top + 14.0f;
            for (size_t i = 0; i < lines.size(); i++) {
                bool technical = lines.size() > 1 && i + 1 == lines.size();
                textY += paragraph(lines[i], Page::left() + 16.0f, textY, errorTextWidth(),
                                   technical ? UiTheme::textMuted() : UiTheme::textSecondary(), false) +
                        6.0f;
            }
            if (Page::iconButton("multiplayer#copyError", 0xf0c5, std::string(I18n::tr("ui.multiplayer.copy_error")),
                                 Page::controlRight() - ICON_INSET, top + 6.0f, blocked)) {
                UiInput::setClipboard(state.error + "\n" + state.detail);
                Notifications::add(Notifications::INFO, std::string(I18n::tr("ui.multiplayer.error_copied")), 2500);
            }
        }

        void roomView(const Multiplayer::State& state, bool covered) {
            Page::title(std::string(I18n::tr("system.features.multiplayer")), Page::left(), Page::top());
            bool hosting = state.role == Role::Host;
            bool failed = state.stage == Stage::Failed;
            bool closing = state.stage == Stage::Closing;
            float buttonTop = MainWindow::height() - 28.0f - Page::FIELD_H;
            int members = std::max(1, (int) state.members.size());
            float lower = failed ? errorHeight(state) : members * Page::ROW_H;
            float content = 2 * Page::CAPTION_H + roomRows(state) * Page::ROW_H + Page::GAP + lower;
            Page::Scroll body("multiplayer#body", Page::top() + 40.0f, buttonTop - 14.0f, content);
            bool outside = body.begin();
            bool blocked = outside || covered;
            float y = body.top - body.offset;
            y = roomCard(state, y, blocked) + Page::GAP;
            if (failed) {
                errorCard(state, y, blocked);
            } else {
                membersCard(state, y, blocked);
            }
            body.end();

            if (failed) {
                const std::string retry(I18n::tr("common.retry"));
                const std::string back(I18n::tr("common.back"));
                float retryW = std::max(BUTTON_MIN, Page::buttonWidth(retry, 0xf2f1));
                float backW = std::max(BUTTON_MIN, Page::buttonWidth(back, 0xf053));
                float retryX = Page::right() - retryW;
                if (Page::button("multiplayer#back", back, retryX - 8.0f - backW, buttonTop, backW, false, covered,
                                 0xf053) ||
                    Page::escape(covered)) {
                    Multiplayer::dismiss();
                }
                if (dimButton("multiplayer#retry", retry, retryX, buttonTop, retryW, true, Multiplayer::canRetry(),
                              covered, 0xf2f1)) {
                    Multiplayer::retry();
                }
                return;
            }
            I18n::key_id textKey = closing
                    ? (hosting ? I18n::key("ui.multiplayer.closing") : I18n::key("ui.multiplayer.leaving"))
                    : (hosting ? I18n::key("ui.multiplayer.close_room") : I18n::key("ui.multiplayer.leave_room"));
            std::string text(I18n::tr(textKey));
            float w = std::max(BUTTON_MIN, Page::buttonWidth(text, 0xf2f5));
            if (Page::button("multiplayer#leave", text, Page::right() - w, buttonTop, w, false, covered || closing,
                             0xf2f5)) {
                Multiplayer::leave();
            }
        }
    }

    void draw() {
        bool covered = NewUi::overlayCoversMouse();
        const Multiplayer::State& state = Multiplayer::state();
        bool inRoom = state.role != Role::None;
        if (inRoom || !Multiplayer::available()) {
            waiting = false;
        }
        if (Multiplayer::available()) {
            Multiplayer::warmUp();
            if (!inRoom) {
                Multiplayer::watchService();
            }
            if (waiting || state.role == Role::Host) {
                Multiplayer::watchWorlds();
            }
        }
        views.go(inRoom ? VIEW_ROOM : waiting ? VIEW_WAIT : VIEW_HOME);
        views.begin();
        if (views.page == VIEW_ROOM) {
            roomView(state, covered);
        } else if (views.page == VIEW_WAIT) {
            waitView(covered);
        } else {
            homeView(covered);
        }
        views.end();
    }
}
