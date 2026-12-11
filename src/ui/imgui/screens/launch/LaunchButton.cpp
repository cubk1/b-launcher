#include "ui/imgui/screens/launch/LaunchButton.h"
#include "app/accounts/Accounts.h"
#include "app/launch/Game.h"
#include "app/instances/Instances.h"
#include "ui/imgui/screens/accounts/AccountsScreen.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/Textures.h"

#include "ui/imgui/gl/ShaderUtil.h"
#include "ui/imgui/menu/MenuItems.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/screens/theme/ThemeEffects.h"
#include "ui/imgui/screens/theme/ThemePaint.h"
#include "ui/imgui/panel/UiWidgets.h"

#include <core/base/i18n.hpp>

#include "imgui.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace LaunchButton {

    namespace {
        constexpr float RADIUS = 14.0f;
        constexpr float STATUS_MAX_W = 520.0f;
        constexpr float TAU = 6.28318531f;
        constexpr float RING = 11.0f;
        constexpr float STROKE = 2.6f;

        float pivotX(float x) {
            return x * UiRender::uiScale + UiRender::offsetX;
        }

        float pivotY(float y) {
            return y * UiRender::uiScale + UiRender::offsetY;
        }

        template <typename Paint>
        void morph(float cx, float cy, float amount, Paint paint) {
            if (amount < 0.01f) {
                return;
            }
            float savedAlpha = UiRender::alphaMul;
            float savedScale = UiRender::scaleFactor;
            float savedPivotX = UiRender::pivotX;
            float savedPivotY = UiRender::pivotY;
            UiRender::alphaMul = savedAlpha * amount;
            UiRender::scaleFactor = savedScale * UiRender::lerp(0.4f, 1.0f, amount);
            UiRender::pivotX = pivotX(cx);
            UiRender::pivotY = pivotY(cy);
            paint();
            UiRender::alphaMul = savedAlpha;
            UiRender::scaleFactor = savedScale;
            UiRender::pivotX = savedPivotX;
            UiRender::pivotY = savedPivotY;
        }

        void ring(float cx, float cy, float from, float to, uint32_t color) {
            ShaderUtil::arc(UiRender::transformX(cx), UiRender::transformY(cy), UiRender::transformW(RING),
                            UiRender::transformW(STROKE), from, to, UiRender::applyAlpha(color));
        }

        constexpr float CARD_RADIUS = 12.0f;
        constexpr float STEP_H = 26.0f;
        constexpr float CARD_PAD = 8.0f;
        constexpr float CARD_BLUR = 12.0f;

        void marker(Game::Step::Status status, float cx, float cy) {
            float x = UiRender::transformX(cx);
            float y = UiRender::transformY(cy);
            switch (status) {
                case Game::Step::Status::Waiting:
                    ShaderUtil::arc(x, y, UiRender::transformW(4.5f), UiRender::transformW(1.4f), 0.0f, TAU,
                                    UiRender::applyAlpha(UiTheme::textFaint()));
                    break;
                case Game::Step::Status::Running: {
                    float from = 0.0f;
                    float to = 0.0f;
                    Page::spinnerArc(from, to);
                    ShaderUtil::arc(x, y, UiRender::transformW(4.5f), UiRender::transformW(1.6f), 0.0f, TAU,
                                    UiRender::applyAlpha((UiTheme::accent() & 0x00FFFFFFu) | 0x40000000u));
                    ShaderUtil::arc(x, y, UiRender::transformW(4.5f), UiRender::transformW(1.6f), from, to,
                                    UiRender::applyAlpha(UiTheme::accent()));
                    break;
                }
                case Game::Step::Status::Done: UiWidgets::check(cx, cy, UiTheme::accent(), 9.0f); break;
                case Game::Step::Status::Failed:
                    UiWidgets::icon(Ui::glyph(0xf00d), cx, cy, UiTheme::danger(), 9.0f);
                    break;
            }
        }

        constexpr float MENU_W = 220.0f;
        constexpr float MENU_ROW = 32.0f;

        std::string hint(Game::State state, const Instances::Entry* entry, bool signedOut, size_t running) {
            std::string name = entry != nullptr ? entry->info.id : std::string();
            switch (state) {
                case Game::State::Idle:
                    if (signedOut) {
                        return std::string(I18n::tr("ui.launch.button.sign_in_first"));
                    }
                    return name.empty() ? std::string(I18n::tr("ui.launch.button.no_instance"))
                                        : I18n::trf("ui.launch.button.launch_instance", name);
                case Game::State::Preparing: return std::string(I18n::tr("ui.launch.cancel_launch"));
                case Game::State::Running:
                    return running > 1 ? I18n::trf("ui.launch.button.stop_instance_many", name, running)
                                       : I18n::trf("ui.launch.button.stop_instance", name);
            }
            return std::string();
        }

        std::string duration(double seconds) {
            int total = (int) seconds;
            char text[24];
            if (total >= 3600) {
                std::snprintf(text, sizeof(text), "%d:%02d:%02d", total / 3600, total / 60 % 60, total % 60);
            } else {
                std::snprintf(text, sizeof(text), "%d:%02d", total / 60, total % 60);
            }
            return text;
        }

        void tip(const std::string& text, float right, float y) {
            float tipW = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 22.0f;
            NewUi::tooltipText = text;
            NewUi::tooltipX = UiRender::clamp(right - tipW, 6.0f, std::max(6.0f, MainWindow::width() - tipW - 6.0f));
            NewUi::tooltipY = y - 34.0f;
        }

        void stopMenu(const std::string& key, float right, float top) {
            size_t count = Game::sessionsOf(key).size() + 1;
            NewUi::openMenu(
                    "launch#stop#menu",
                    [key] {
                        MenuItems items;
                        for (const Game::Session& session : Game::sessionsOf(key)) {
                            if (session.state != Game::State::Running) {
                                continue;
                            }
                            int id = session.id;
                            items.push_back(ActionMenuItem::make(
                                                    I18n::trf("ui.launch.button.stop_instance", session.account), 0xf04d,
                                                    [id] { Game::stop(id); })
                                                    ->keys(I18n::trf("ui.launch.button.uptime",
                                                                     duration(session.uptime))));
                        }
                        items.push_back(
                                ActionMenuItem::make(std::string(I18n::tr("ui.launch.button.stop_all")), 0xf00d,
                                                     [key] { Game::stop(key); })
                                        ->dangerous());
                        return items;
                    },
                    right - MENU_W, top - 6.0f - count * MENU_ROW - 8.0f, MENU_W);
        }

        std::vector<const b_launcher_base::auth::account*> suitable(const Instances::Entry& entry) {
            std::vector<const b_launcher_base::auth::account*> out;
            for (const b_launcher_base::auth::account& account : Accounts::list()) {
                if (Accounts::matches(account, entry.info.settings.login, entry.info.settings.auth_server)) {
                    out.push_back(&account);
                }
            }
            return out;
        }

        void launchMenu(const std::string& key, float left, float top, float bottom) {
            const Instances::Entry* entry = Instances::find(key);
            if (entry == nullptr) {
                return;
            }
            float menuH = (suitable(*entry).size() + 1) * MENU_ROW + 8.0f;
            float menuY = bottom + 6.0f + menuH <= MainWindow::height() - 8.0f ? bottom + 6.0f : top - 6.0f - menuH;
            NewUi::openMenu(
                    "launch#more#menu",
                    [key] {
                        MenuItems items;
                        const Instances::Entry* found = Instances::find(key);
                        if (found == nullptr) {
                            return items;
                        }
                        for (const b_launcher_base::auth::account* account : suitable(*found)) {
                            std::string accountKey = Accounts::keyOf(*account);
                            std::shared_ptr<ActionMenuItem> item =
                                    ActionMenuItem::make(account->name, 0xf007,
                                                         [key, accountKey] { Game::launch(key, false, accountKey); })
                                            ->keys(Game::inUse(accountKey)
                                                           ? std::string(I18n::tr("ui.launch.button.in_use"))
                                                           : Accounts::kindOf(*account));
                            uint32_t face = Textures::of(Accounts::face(*account));
                            if (face != 0) {
                                item->image(face, 4.0f);
                            }
                            items.push_back(item);
                        }
                        items.push_back(ActionMenuItem::make(std::string(I18n::tr("ui.accounts.login.add_account")),
                                                             0xf234, [] {
                                                                 MainWindow::showAccounts();
                                                                 AccountsScreen::openAdd();
                                                             }));
                        return items;
                    },
                    left, menuY, MENU_W);
        }

        float moreButton(const Instances::Entry& entry, float right, float y, float shown) {
            if (shown < 0.01f) {
                return right;
            }
            const float size = SIZE;
            float x = right - size;
            float cx = x + size * 0.5f;
            float cy = y + size * 0.5f;
            bool hovered = shown > 0.99f && !NewUi::overlayCoversMouse() && NewUi::hit(x, y, size, size);
            float hover = UiState::motion("launch#more#hover", hovered ? 1.0f : 0.0f, 18.0f);
            float press = UiState::motion("launch#more#press", hovered && NewUi::mouseDown ? 1.0f : 0.0f, 26.0f);
            float savedAlpha = UiRender::alphaMul;
            float savedScale = UiRender::scaleFactor;
            float savedPivotX = UiRender::pivotX;
            float savedPivotY = UiRender::pivotY;
            UiRender::pivotX = pivotX(cx);
            UiRender::pivotY = pivotY(cy);
            UiRender::scaleFactor = savedScale * UiRender::lerp(0.6f, 1.0f, shown) * UiRender::lerp(1.0f, 0.94f, press);
            UiRender::alphaMul = savedAlpha * shown;
            UiRender::shadow(x, y, size, size, RADIUS, 12.0f, 4.0f, UiTheme::shadow());
            UiRender::roundRect(x, y, size, size, RADIUS,
                                UiRender::mix(UiTheme::surface(), UiTheme::surfaceRaised(), hover));
            UiRender::outline(x, y, size, size, RADIUS, UiTheme::border(UiTheme::outlineSoft()));
            UiWidgets::icon(Ui::glyph(0xf067), cx, cy,
                            UiRender::mix(UiTheme::textSecondary(), UiTheme::accentText(), hover), 16.0f);
            UiRender::alphaMul = savedAlpha;
            UiRender::scaleFactor = savedScale;
            UiRender::pivotX = savedPivotX;
            UiRender::pivotY = savedPivotY;
            if (hovered) {
                tip(I18n::trf("ui.launch.button.launch_another", entry.info.id), right, y);
            }
            if (shown > 0.99f && NewUi::click(x, y, size, size)) {
                UiSound::request(UiSound::TICK);
                launchMenu(entry.key, x, y, y + size);
            }
            return right - (size + GAP) * shown;
        }
    }

    void launchAnother(const std::string& key, float left, float top, float bottom) {
        launchMenu(key, left, top, bottom);
    }

    void start(const std::string& key) {
        const Instances::Entry* entry = Instances::find(key);
        if (entry == nullptr || !entry->info.valid || Game::state(key) != Game::State::Idle) {
            return;
        }
        if (Accounts::current() == nullptr) {
            UiSound::request(UiSound::PAGE);
            MainWindow::showAccounts();
            return;
        }
        UiSound::request(UiSound::PULSE);
        Game::launch(key);
    }

    void progressRing(const std::string& id, float cx, float cy, uint32_t color, float value) {
        float known = UiState::motion(id + "#known", value >= 0.0f ? 1.0f : 0.0f, 8.0f);
        float shown = UiState::motion(id + "#fraction", std::max(0.0f, value), 10.0f);
        ring(cx, cy, 0.0f, TAU, (color & 0x00FFFFFFu) | 0x47000000u);
        float spinFrom = 0.0f;
        float spinTo = 0.0f;
        Page::spinnerArc(spinFrom, spinTo);
        float from = UiRender::lerp(spinFrom - TAU * 0.25f, -TAU * 0.25f, known);
        float to = UiRender::lerp(spinTo - TAU * 0.25f, -TAU * 0.25f + std::max(0.02f, shown) * TAU, known);
        ring(cx, cy, from, to, color);
    }

    float besideX(float buttonX) {
        return buttonX - GAP - SIZE - (SIZE + GAP) * UiState::getOrDefault("launch#more", 0.0f);
    }

    void drawStatus(float right, float bottom) {
        static std::vector<Game::Step> shown;
        static uint64_t shownLocale = 0;
        std::string key = Instances::selected();
        bool preparing = Game::state(key) == Game::State::Preparing;
        uint64_t localeGen = I18n::generation();
        if (preparing) {
            shown = Game::steps(key);
            shownLocale = localeGen;
        } else if (shownLocale != localeGen) {
            shown.clear();
            shownLocale = localeGen;
        }
        float visible = UiState::motion("launch#status", preparing ? 1.0f : 0.0f, 12.0f);
        if (visible < 0.01f || shown.empty()) {
            return;
        }
        float x = std::max(Page::left(), right - STATUS_MAX_W);
        float w = right - x;
        float h = shown.size() * STEP_H + CARD_PAD * 2.0f;
        float rise = visible > 0.995f ? 0.0f : (1.0f - visible) * 10.0f;
        float y = bottom - h + rise;
        float savedAlpha = UiRender::alphaMul;
        UiRender::alphaMul = savedAlpha * visible;

        uint32_t blurTint = ((uint32_t) Ui::round(255.0f * UiRender::alphaMul) << 24) | 0x00FFFFFFu;
        ShaderUtil::queueBlur(UiRender::transformX(x), UiRender::transformY(y), UiRender::transformW(w),
                              UiRender::transformW(h), UiRender::transformW(CARD_RADIUS), CARD_BLUR, blurTint, 0xF,
                              6.0f);
        ShaderUtil::flushBlur();
        float fillAlpha = UiTheme::scalar(UiTheme::GLASS_FILL);
        UiRender::roundRect(x, y, w, h, CARD_RADIUS,
                            (UiTheme::surface() & 0x00FFFFFFu) | ((uint32_t) Ui::round(255.0f * fillAlpha) << 24));

        float rowY = y + CARD_PAD;
        float avail = std::max(0.0f, w - 40.0f - 16.0f);
        for (const Game::Step& step : shown) {
            float cy = rowY + STEP_H * 0.5f;
            marker(step.status, x + 24.0f, cy);
            uint32_t tint = step.status == Game::Step::Status::Running ? UiTheme::textPrimary()
                    : step.status == Game::Step::Status::Waiting       ? UiTheme::textMuted()
                                                                       : UiTheme::textSecondary();
            std::string detail;
            float detailW = 0.0f;
            float labelRoom = avail;
            if (!step.detail.empty()) {
                float rawLabelW = UiFont::width(step.label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                float rawDetailW = UiFont::width(step.detail, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                if (rawLabelW + 12.0f + rawDetailW <= avail) {
                    detail = step.detail;
                    detailW = rawDetailW;
                } else {
                    float reservedLabel = std::min(rawLabelW, avail * 0.45f);
                    float maxDetailW = std::max(0.0f, avail - reservedLabel - 12.0f);
                    detail = UiFont::fitEnd(step.detail, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, maxDetailW);
                    detailW = UiFont::width(detail, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                }
                labelRoom = std::max(0.0f, avail - detailW - 12.0f);
            }
            std::string label = UiFont::fitEnd(step.label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, labelRoom);
            UiRender::textY(label, x + 40.0f, rowY, STEP_H, tint, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            if (!detail.empty()) {
                UiRender::textY(detail, x + w - 16.0f - detailW, rowY, STEP_H, UiTheme::textMuted(),
                                UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            }
            rowY += STEP_H;
        }
        UiRender::alphaMul = savedAlpha;
    }

    void draw(float x, float y) {
        const float size = SIZE;
        std::string key = Instances::selected();
        Game::State state = Game::state(key);
        const Instances::Entry* entry = Instances::find(key);
        size_t running = 0;
        for (const Game::Session& session : Game::sessionsOf(key)) {
            running += session.state == Game::State::Running ? 1 : 0;
        }
        bool signedOut = state == Game::State::Idle && Accounts::current() == nullptr;
        bool usable = state != Game::State::Idle || signedOut || (entry != nullptr && entry->info.valid);
        bool hovered = !NewUi::overlayCoversMouse() && NewUi::hit(x, y, size, size);
        float hover = UiState::motion("launch#hover", usable && hovered ? 1.0f : 0.0f, 18.0f);
        float press = UiState::motion("launch#press", usable && hovered && NewUi::mouseDown ? 1.0f : 0.0f, 26.0f);
        float play = UiState::motion("launch#play", state == Game::State::Idle && !signedOut ? 1.0f : 0.0f, 14.0f);
        float login = UiState::motion("launch#login", signedOut ? 1.0f : 0.0f, 14.0f);
        float busy = UiState::motion("launch#busy", state == Game::State::Preparing ? 1.0f : 0.0f, 14.0f);
        float stop = UiState::motion("launch#stop", state == Game::State::Running ? 1.0f : 0.0f, 14.0f);
        float enabled = UiState::motion("launch#enabled", usable ? 1.0f : 0.0f, 14.0f);
        float more =
                UiState::motion("launch#more", state == Game::State::Running && entry != nullptr ? 1.0f : 0.0f, 14.0f);

        float cx = x + size * 0.5f;
        float cy = y + size * 0.5f;
        float savedAlpha = UiRender::alphaMul;
        float savedScale = UiRender::scaleFactor;
        float savedPivotX = UiRender::pivotX;
        float savedPivotY = UiRender::pivotY;
        UiRender::pivotX = pivotX(cx);
        UiRender::pivotY = pivotY(cy);
        UiRender::scaleFactor = savedScale * UiRender::lerp(1.0f, 0.94f, press);
        UiRender::alphaMul = savedAlpha * UiRender::lerp(0.45f, 1.0f, enabled);

        float glow = UiRender::lerp(0.3f, 0.45f, hover) * enabled;
        UiRender::bloom(x, y, size, size, RADIUS, 10.0f, 1.0f,
                        (UiTheme::accent() & 0x00FFFFFFu) | ((uint32_t) Ui::round(255.0f * glow) << 24));
        ThemePaint::primaryFill(x, y, size, size, RADIUS, 0.10f * hover);
        uint32_t ink = UiTheme::tokenOr(UiTheme::PRIMARY_TEXT, UiTheme::onAccent());
        ThemeEffects::button("launch#button", "primary", x, y, size, size, RADIUS, 0xF, ink, usable && hovered);
        float fraction = Game::progress(key);
        morph(cx + 1.5f, cy, play, [&] { UiWidgets::icon(Ui::glyph(0xf04b), cx + 1.5f, cy, ink, 17.0f); });
        morph(cx, cy, login, [&] { UiWidgets::icon(Ui::glyph(0xf090), cx, cy, ink, 16.0f); });
        morph(cx, cy, busy, [&] { progressRing("launch", cx, cy, ink, fraction); });
        morph(cx, cy, stop, [&] { UiWidgets::icon(Ui::glyph(0xf04d), cx, cy, ink, 15.0f); });

        UiRender::alphaMul = savedAlpha;
        UiRender::scaleFactor = savedScale;
        UiRender::pivotX = savedPivotX;
        UiRender::pivotY = savedPivotY;

        float left = x - GAP;
        if (entry != nullptr) {
            moreButton(*entry, left, y, more);
        }

        if (hovered) {
            tip(hint(state, entry, signedOut, running), x + size, y);
        }
        if (usable && NewUi::click(x, y, size, size)) {
            UiSound::request(state == Game::State::Idle ? (signedOut ? UiSound::PAGE : UiSound::PULSE)
                                                        : UiSound::RELEASE);
            switch (state) {
                case Game::State::Idle:
                    if (signedOut) {
                        MainWindow::showAccounts();
                    } else {
                        Game::launch(key);
                    }
                    break;
                case Game::State::Preparing: Game::cancel(key); break;
                case Game::State::Running:
                    if (running > 1) {
                        stopMenu(key, x + size, y);
                    } else {
                        Game::stop(key);
                    }
                    break;
            }
        }
    }
}
