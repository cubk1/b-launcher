#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/LoginFailedDialog.h"
#include "app/launch/Game.h"
#include "app/system/Notices.h"
#include "app/system/Platform.h"
#include "ui/exui/Form.h"
#include "ui/exui/Graphics.h"
#include "ui/exui/Resources.h"
#include "ui/exui/widgets/Button.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/windows/Dialogs.h"

#include <core/base/i18n.hpp>

#include <algorithm>
#include <cmath>
#include <string>

namespace ForgottenMelody {
    namespace {
        constexpr int DIALOG_WIDTH = 540;
        constexpr int MARGIN = 16;
        constexpr int CARD_TOP = 36;
        constexpr int CARD_PAD_X = 16;
        constexpr int CARD_PAD_Y = 14;
        constexpr int SECTION_GAP = 10;
        constexpr int BUTTON_H = 30;
        constexpr int BUTTON_GAP = 8;

        int measureWrappedHeight(const std::wstring& text, int width) {
            if (text.empty() || !exui::DefaultFont()) {
                return 20;
            }
            Gdiplus::Bitmap scratch(1, 1, PixelFormat32bppPARGB);
            Gdiplus::Graphics g(&scratch);
            Gdiplus::StringFormat format;
            format.SetTrimming(Gdiplus::StringTrimmingNone);
            const auto rect = exui::MeasureCrispText(g, text, *exui::DefaultFont(),
                                                     Gdiplus::RectF(0.f, 0.f, static_cast<float>(std::max(1, width)),
                                                                    1000.f),
                                                     format);
            return std::max(20, static_cast<int>(std::ceil(rect.Height)) + 4);
        }

        int measureButtonWidth(const exui::Widget* widget, int minWidth) {
            if (!widget) return minWidth;
            const float w = exui::widget_detail::UnboundedTextWidth(*widget);
            return std::max(minWidth, static_cast<int>(std::ceil(w)) + 26);
        }

        std::wstring causeOf(const LoginCheck::Problem& problem) {
            switch (problem.reach) {
                case LoginCheck::Reach::Offline: return I18n::trw("ui.launch.login.cause_offline");
                case LoginCheck::Reach::LoginServer: return I18n::trw("ui.launch.login.cause_server");
                case LoginCheck::Reach::Reachable: break;
            }
            return I18n::trw("ui.launch.login.cause_reachable");
        }

        std::wstring hintOf(const LoginCheck::Problem& problem) {
            switch (problem.reach) {
                case LoginCheck::Reach::Offline: return I18n::trw("ui.launch.login.hint_offline");
                case LoginCheck::Reach::LoginServer: return I18n::trw("ui.launch.login.hint_server");
                case LoginCheck::Reach::Reachable: break;
            }
            return I18n::trw("ui.launch.login.hint_reachable");
        }

        class LoginFailedDialog : public exui::Form {
        public:
            enum : uint32_t {
                CARD = 1,
                CAUSE,
                HINT,
                OFFLINE_NOTE,
                REASON,
                COPY_ERROR,
                CANCEL,
                LAUNCH_OFFLINE,
                RETRY,
            };

            explicit LoginFailedDialog(LoginCheck::Problem value) : problem(std::move(value)) {}

            bool create(HWND parent) {
                const int innerW = DIALOG_WIDTH - 2 * MARGIN - 2 * CARD_PAD_X;
                const int causeH = measureWrappedHeight(causeOf(problem), innerW);
                const int hintH = measureWrappedHeight(hintOf(problem), innerW);
                const int noteH = measureWrappedHeight(I18n::trw("ui.launch.login.offline_note"), innerW);
                const bool hasReason = !problem.reason.empty();
                const int reasonRowH = hasReason ? (SECTION_GAP + 26) : 0;
                const int cardH = CARD_PAD_Y * 2 + causeH + SECTION_GAP + hintH + SECTION_GAP + noteH + reasonRowH;
                const int totalH = CARD_TOP + cardH + 12 + BUTTON_H + 14;

                if (!createDialog(*this, parent, I18n::trw("ui.launch.login.title"), DIALOG_WIDTH, totalH,
                                  exui::CaptionButtonMask::Title | exui::CaptionButtonMask::Close)) {
                    return false;
                }

                using exui::ControlKind;
                const exui::ControlSpec controls[] = {
                        {CARD, ControlKind::Label, {MARGIN, CARD_TOP, DIALOG_WIDTH - 2 * MARGIN, cardH}},
                        {CAUSE, ControlKind::Label, {}},
                        {HINT, ControlKind::Label, {}},
                        {OFFLINE_NOTE, ControlKind::Label, {}},
                        {REASON, ControlKind::Edit, {}},
                        {COPY_ERROR, ControlKind::Button, {}},
                        {CANCEL, ControlKind::Button, {}},
                        {LAUNCH_OFFLINE, ControlKind::Button, {}},
                        {RETRY, ControlKind::Button, {}},
                };
                AddControls(controls);

                auto& card = Control<exui::Label>(CARD);
                card.SetBackgroundColor(0xD2FFFFFF);
                card.SetBorderColor(0x50000000);

                for (uint32_t id : {CAUSE, HINT, OFFLINE_NOTE}) {
                    Control<exui::Label>(id).SetMultiline(true);
                }
                FindControl(CAUSE)->SetTextColor(0xD2000000);
                FindControl(HINT)->SetTextColor(0xB4000000);
                FindControl(OFFLINE_NOTE)->SetTextColor(0x96000000);

                auto& reason = Control<exui::EditBox>(REASON);
                reason.SetReadOnly(true);
                if (hasReason) {
                    const std::wstring wide = Platform::widen(problem.reason);
                    reason.SetText(wide);
                    reason.SetTooltipText(wide);
                }
                reason.SetVisible(hasReason);
                FindControl(COPY_ERROR)->SetVisible(hasReason);

                const bool offlineOnly = problem.reach == LoginCheck::Reach::Offline;
                FindControl(RETRY)->SetVisible(!offlineOnly);
                SetDefaultAction(offlineOnly ? LAUNCH_OFFLINE : RETRY);
                SetEscapeCloses(true);

                applyLanguage();
                layoutControls();
                return true;
            }

        protected:
            void OnLanguageChanged() override {
                applyLanguage();
                layoutControls();
                InvalidateBackground();
            }

            void OnAction(uint32_t id) override {
                if (id == COPY_ERROR) {
                    if (!problem.reason.empty() && Platform::setClipboardText(problem.reason)) {
                        Notices::add(Notices::Kind::Done, std::string(I18n::tr("ui.launch.login.copied_error")), 2000);
                    }
                } else if (id == CANCEL) {
                    CloseWindow();
                } else if (id == LAUNCH_OFFLINE) {
                    Game::launch(problem.instance, problem.test, problem.account, problem.server, true);
                    CloseWindow();
                } else if (id == RETRY) {
                    Game::launch(problem.instance, problem.test, problem.account, problem.server, false);
                    CloseWindow();
                }
            }

        private:
            LoginCheck::Problem problem;

            void applyLanguage() {
                SetTitle(I18n::trw("ui.launch.login.title"));
                UpdateText(CAUSE, causeOf(problem));
                UpdateText(HINT, hintOf(problem));
                UpdateText(OFFLINE_NOTE, I18n::trw("ui.launch.login.offline_note"));
                UpdateText(COPY_ERROR, I18n::trw("ui.launch.login.copy_error"));
                UpdateText(CANCEL, I18n::trw("ui.launch.cancel_launch"));
                UpdateText(LAUNCH_OFFLINE, I18n::trw("ui.launch.login.launch_offline"));
                UpdateText(RETRY, I18n::trw("common.retry"));
            }

            void layoutControls() {
                const int w = GetWidth();
                const int h = GetHeight();
                const int cardW = w - 2 * MARGIN;
                const int cardH = std::max(80, h - CARD_TOP - 12 - BUTTON_H - 14);
                FindControl(CARD)->SetBounds(MARGIN, CARD_TOP, cardW, cardH);

                const int x = MARGIN + CARD_PAD_X;
                const int innerW = cardW - 2 * CARD_PAD_X;
                int y = CARD_TOP + CARD_PAD_Y;

                const int causeH = measureWrappedHeight(Text(CAUSE), innerW);
                FindControl(CAUSE)->SetBounds(x, y, innerW, causeH);
                y += causeH + SECTION_GAP;

                const int hintH = measureWrappedHeight(Text(HINT), innerW);
                FindControl(HINT)->SetBounds(x, y, innerW, hintH);
                y += hintH + SECTION_GAP;

                const int noteH = measureWrappedHeight(Text(OFFLINE_NOTE), innerW);
                FindControl(OFFLINE_NOTE)->SetBounds(x, y, innerW, noteH);
                y += noteH;

                if (!problem.reason.empty()) {
                    y += SECTION_GAP;
                    const int copyW = measureButtonWidth(FindControl(COPY_ERROR), 96);
                    const int editW = std::max(120, innerW - copyW - BUTTON_GAP);
                    FindControl(REASON)->SetBounds(x, y, editW, 26);
                    FindControl(COPY_ERROR)->SetBounds(x + editW + BUTTON_GAP, y, copyW, 26);
                }

                const int btnY = CARD_TOP + cardH + 12;
                int rightX = w - MARGIN;
                if (FindControl(RETRY)->IsVisible()) {
                    const int retryW = measureButtonWidth(FindControl(RETRY), 84);
                    rightX -= retryW;
                    FindControl(RETRY)->SetBounds(rightX, btnY, retryW, BUTTON_H);
                    rightX -= BUTTON_GAP;
                }
                const int offlineW = measureButtonWidth(FindControl(LAUNCH_OFFLINE), 96);
                rightX -= offlineW;
                FindControl(LAUNCH_OFFLINE)->SetBounds(rightX, btnY, offlineW, BUTTON_H);
                rightX -= BUTTON_GAP;

                const int cancelW = measureButtonWidth(FindControl(CANCEL), 88);
                rightX -= cancelW;
                FindControl(CANCEL)->SetBounds(rightX, btnY, cancelW, BUTTON_H);
            }
        };
    }

    void showLoginFailed(HWND parent, const LoginCheck::Problem& problem) {
        LoginFailedDialog dialog(problem);
        if (dialog.create(parent)) {
            runModal(dialog);
        }
    }
}
