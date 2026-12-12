#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/CrashDialog.h"
#include "app/launch/AskAi.h"
#include "app/launch/Crashes.h"
#include "app/launch/GameLog.h"
#include "app/system/Notices.h"
#include "app/system/Platform.h"
#include "ui/exui/Graphics.h"
#include "ui/exui/Resources.h"
#include "ui/exui/widgets/Button.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/Menu.h"
#include "ui/exui/windows/Dialogs.h"
#include "ui/exui/windows/LogWindow.h"

#include <core/base/i18n.hpp>
#include <qrcodegen.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace ForgottenMelody {

    namespace {
        constexpr int DIALOG_WIDTH = 620;
        constexpr int DIALOG_HEIGHT = 490;
        constexpr int MIN_WIDTH = 520;
        constexpr int MIN_HEIGHT = 380;
        constexpr int MARGIN = 16;
        constexpr int TOP_BAR = 36;
        constexpr int CARD_PAD_X = 14;
        constexpr int CARD_PAD_Y = 12;
        constexpr int CARD_GAP = 10;
        constexpr int LINK_CARD_H = 124;
        constexpr int QR_SIZE = 100;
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
            const auto rect = exui::MeasureCrispText(
                    g, text, *exui::DefaultFont(),
                    Gdiplus::RectF(0.f, 0.f, static_cast<float>(std::max(1, width)), 1000.f), format);
            return std::max(20, static_cast<int>(std::ceil(rect.Height)) + 4);
        }

        int measureButtonWidth(const exui::Widget* widget, int minWidth) {
            if (!widget) return minWidth;
            const float w = exui::widget_detail::UnboundedTextWidth(*widget);
            return std::max(minWidth, static_cast<int>(std::ceil(w)) + 24);
        }

        std::wstring formatCauses(const Crashes::Report& report) {
            if (report.causes.empty()) {
                return I18n::trw("ui.launch.crash.no_cause");
            }
            std::string text;
            for (size_t i = 0; i < report.causes.size(); ++i) {
                if (i > 0) text += "\n\n";
                text += report.causes[i].title;
                if (!report.causes[i].detail.empty()) {
                    text += "\n" + report.causes[i].detail;
                }
            }
            return Platform::widen(text);
        }

        class QrCodeWidget : public exui::Widget {
        public:
            EXUI_WIDGET_TYPE(QrCodeWidget, exui::Widget)

            void setState(Crashes::Upload uploadState, const std::string& url) {
                if (state == uploadState && encodedUrl == url) {
                    return;
                }
                state = uploadState;
                if (state == Crashes::Upload::Done && encodedUrl != url) {
                    encode(url);
                } else if (state != Crashes::Upload::Done) {
                    encodedUrl.clear();
                    qrSize = 0;
                    modules.clear();
                }
                Invalidate();
            }

            void OnPaint(Gdiplus::Graphics& g) override {
                const int w = GetWidth();
                const int h = GetHeight();
                if (w <= 0 || h <= 0) return;

                const Gdiplus::Rect rect(0, 0, w, h);
                if (state == Crashes::Upload::Done && qrSize > 0) {
                    Gdiplus::SolidBrush bg(Gdiplus::Color(0xFFFFFFFF));
                    g.FillRectangle(&bg, rect);
                    Gdiplus::Pen border(Gdiplus::Color(0x40000000), 1.0f);
                    g.DrawRectangle(&border, 0, 0, w - 1, h - 1);

                    const int side = std::min(w, h);
                    const int module = std::max(1, side / (qrSize + 8));
                    const int gridPx = module * qrSize;
                    const int ox = (w - gridPx) / 2;
                    const int oy = (h - gridPx) / 2;

                    Gdiplus::SolidBrush ink(Gdiplus::Color(0xFF000000));
                    for (int row = 0; row < qrSize; ++row) {
                        int run = -1;
                        for (int col = 0; col <= qrSize; ++col) {
                            const bool dark = col < qrSize && modules[(size_t) row * qrSize + col] != 0;
                            if (dark && run < 0) {
                                run = col;
                            } else if (!dark && run >= 0) {
                                g.FillRectangle(&ink, ox + run * module, oy + row * module, (col - run) * module,
                                                module);
                                run = -1;
                            }
                        }
                    }
                    return;
                }

                Gdiplus::SolidBrush bg(Gdiplus::Color(0xB8FFFFFF));
                g.FillRectangle(&bg, rect);
                Gdiplus::Pen border(Gdiplus::Color(0x38000000), 1.0f);
                g.DrawRectangle(&border, 0, 0, w - 1, h - 1);

                const std::wstring symbol = state == Crashes::Upload::Running ? L"…" : L"!";
                if (const Gdiplus::Font* font = exui::DefaultFont()) {
                    Gdiplus::StringFormat fmt;
                    fmt.SetAlignment(Gdiplus::StringAlignmentCenter);
                    fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                    exui::DrawCrispText(g, symbol, *font, Gdiplus::RectF(0.f, 0.f, (float) w, (float) h), fmt,
                                        state == Crashes::Upload::Running ? 0x96000000 : 0xB4B00000);
                }
            }

        private:
            void encode(const std::string& url) {
                encodedUrl = url;
                qrSize = 0;
                modules.clear();
                if (url.empty()) return;
                std::vector<uint8_t> temp(qrcodegen_BUFFER_LEN_MAX);
                std::vector<uint8_t> qr(qrcodegen_BUFFER_LEN_MAX);
                if (!qrcodegen_encodeText(url.c_str(), temp.data(), qr.data(), qrcodegen_Ecc_MEDIUM,
                                          qrcodegen_VERSION_MIN, qrcodegen_VERSION_MAX, qrcodegen_Mask_AUTO, true)) {
                    return;
                }
                qrSize = qrcodegen_getSize(qr.data());
                modules.resize((size_t) qrSize * qrSize);
                for (int y = 0; y < qrSize; ++y) {
                    for (int x = 0; x < qrSize; ++x) {
                        modules[(size_t) y * qrSize + x] = qrcodegen_getModule(qr.data(), x, y) ? 1 : 0;
                    }
                }
            }

            Crashes::Upload state = Crashes::Upload::None;
            std::string encodedUrl;
            int qrSize = 0;
            std::vector<uint8_t> modules;
        };

        class CrashDialog : public LiveForm {
        public:
            enum : uint32_t {
                CAUSE_CARD = 1,
                HINT,
                META,
                CAUSES_HEADING,
                CAUSES_BOX,
                LINK_CARD,
                QR_CODE,
                LINK_HEADING,
                LINK_URL,
                LINK_STATUS,
                LINK_ACTION,
                VIEW_LOG,
                ASK_AI,
                EXPORT_REPORT,
                CLOSE_BTN,
            };

            explicit CrashDialog(std::shared_ptr<const Crashes::Report> value) : report(std::move(value)) {}

            bool create(HWND parent) {
                if (report == nullptr) return false;
                SetResizable(true, MIN_WIDTH, MIN_HEIGHT);
                if (!createDialog(*this, parent, I18n::trw("ui.launch.crash.title"), DIALOG_WIDTH, DIALOG_HEIGHT,
                                  exui::CaptionButtonMask::Title | exui::CaptionButtonMask::Close)) {
                    return false;
                }

                using exui::ControlKind;
                const exui::ControlSpec controls[] = {
                        {CAUSE_CARD, ControlKind::Label, {}},
                        {HINT, ControlKind::Label, {}},
                        {META, ControlKind::Label, {}},
                        {CAUSES_HEADING, ControlKind::Label, {}},
                        {CAUSES_BOX, ControlKind::Edit, {}},
                        {LINK_CARD, ControlKind::Label, {}},
                        {LINK_HEADING, ControlKind::Label, {}},
                        {LINK_URL, ControlKind::Hyperlink, {}},
                        {LINK_STATUS, ControlKind::Label, {}},
                        {LINK_ACTION, ControlKind::Button, {}},
                        {VIEW_LOG, ControlKind::Button, {}},
                        {ASK_AI, ControlKind::Button, {}},
                        {EXPORT_REPORT, ControlKind::Button, {}},
                        {CLOSE_BTN, ControlKind::Button, {}},
                };
                AddControls(controls);

                auto qrPtr = std::make_shared<QrCodeWidget>();
                qr = qrPtr.get();
                AddControl(QR_CODE, qrPtr);

                for (uint32_t cardId : {CAUSE_CARD, LINK_CARD}) {
                    auto& card = Control<exui::Label>(cardId);
                    card.SetBackgroundColor(0xD2FFFFFF);
                    card.SetBorderColor(0x50000000);
                }

                auto& hint = Control<exui::Label>(HINT);
                hint.SetMultiline(true);
                hint.SetTextColor(0x96000000);

                auto& meta = Control<exui::Label>(META);
                meta.SetTextColor(0xB4000000);
                meta.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

                auto& heading = Control<exui::Label>(CAUSES_HEADING);
                heading.SetTextColor(0xD2000000);

                auto& box = Control<exui::EditBox>(CAUSES_BOX);
                box.SetMultiline(true);
                box.SetWordWrap(true);
                box.SetReadOnly(true);
                box.SetBackgroundColor(0x88FFFFFF);
                box.SetBorderColor(0x38000000);

                Control<exui::Label>(LINK_HEADING).SetTextColor(0x96000000);

                auto& url = Control<exui::Hyperlink>(LINK_URL);
                url.SetColors(0xD20055B3, 0xD20072E5, 0xD20055B3);
                url.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                url.OnOpenTarget = [](std::wstring_view target) {
                    if (!target.empty()) {
                        Platform::openUrl(Platform::narrow(std::wstring(target)));
                    }
                };

                auto& linkStatus = Control<exui::Label>(LINK_STATUS);
                linkStatus.SetTextColor(0xB4000000);
                linkStatus.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

                aiMenu.OnCommand = [this](int cmd) {
                    std::span<const AskAi::Service> services = AskAi::services();
                    if (cmd >= 1 && (size_t) cmd <= services.size()) {
                        Crashes::ask(report, services[(size_t) cmd - 1].key);
                        refresh();
                    }
                };

                SetEscapeCloses(true);
                applyLanguage();
                refresh();
                layoutControls();
                startRefreshing();
                return true;
            }

        protected:
            void OnResized() override {
                LiveForm::OnResized();
                layoutControls();
            }

            void OnLanguageChanged() override {
                applyLanguage();
                refresh();
                layoutControls();
                InvalidateBackground();
            }

            void refresh() override {
                if (report == nullptr) return;
                const Crashes::Upload upload = Crashes::uploadOf(report);
                const std::string link = Crashes::linkOf(report);
                const bool asking = Crashes::asking();
                const bool saving = Crashes::saving();
                const std::string chosen = AskAi::chosen();

                bool needLayout = false;
                const bool showLinkCard = upload != Crashes::Upload::None;
                if (showLinkCard != lastLinkCardVisible) {
                    lastLinkCardVisible = showLinkCard;
                    needLayout = true;
                }

                FindControl(LINK_CARD)->SetVisible(showLinkCard);
                if (qr != nullptr) {
                    qr->SetVisible(showLinkCard);
                    qr->setState(upload, link);
                }
                FindControl(LINK_HEADING)->SetVisible(showLinkCard);

                const bool done = upload == Crashes::Upload::Done && !link.empty();
                const bool failed = upload == Crashes::Upload::Failed;
                auto& linkUrl = Control<exui::Hyperlink>(LINK_URL);
                linkUrl.SetVisible(showLinkCard && done);
                if (done) {
                    const std::wstring wideUrl = Platform::widen(link);
                    if (linkUrl.GetCaption() != wideUrl) {
                        linkUrl.SetCaption(wideUrl);
                        linkUrl.SetTargetUrl(wideUrl);
                        linkUrl.SetTooltipText(wideUrl);
                    }
                }

                auto& linkStatus = Control<exui::Label>(LINK_STATUS);
                linkStatus.SetVisible(showLinkCard && !done);
                if (showLinkCard && !done) {
                    UpdateText(LINK_STATUS,
                               I18n::trw(upload == Crashes::Upload::Running
                                                 ? I18n::key("ui.launch.crash.uploading_mclogs")
                                                 : I18n::key("ui.launch.crash.upload_mclogs_failed")));
                }

                auto* linkAction = FindControl(LINK_ACTION);
                const bool showAction = showLinkCard && (done || failed);
                linkAction->SetVisible(showAction);
                if (showAction) {
                    const std::wstring actionText = I18n::trw(
                            done ? I18n::key("ui.launch.crash.copy_link") : I18n::key("ui.launch.crash.retry_upload"));
                    if (Text(LINK_ACTION) != actionText) {
                        UpdateText(LINK_ACTION, actionText);
                        needLayout = true;
                    }
                }

                const std::wstring askCaption = asking
                        ? I18n::trw("ui.launch.crash.uploading")
                        : (chosen.empty() ? I18n::trw("ui.launch.crash.ask_ai")
                                          : I18n::trwf("ui.launch.crash.ask_service", AskAi::nameOf(chosen)));
                if (Text(ASK_AI) != askCaption) {
                    UpdateText(ASK_AI, askCaption);
                    needLayout = true;
                }
                if (FindControl(ASK_AI)->IsEnabled() == asking) {
                    FindControl(ASK_AI)->SetEnabled(!asking);
                }

                const std::wstring exportCaption = I18n::trw(
                        saving ? I18n::key("ui.launch.crash.exporting") : I18n::key("ui.launch.crash.export_report"));
                if (Text(EXPORT_REPORT) != exportCaption) {
                    UpdateText(EXPORT_REPORT, exportCaption);
                    needLayout = true;
                }
                if (FindControl(EXPORT_REPORT)->IsEnabled() == saving) {
                    FindControl(EXPORT_REPORT)->SetEnabled(!saving);
                }

                if (needLayout) {
                    layoutControls();
                }
            }

            void OnAction(uint32_t id) override {
                if (report == nullptr) return;
                if (id == CLOSE_BTN) {
                    CloseWindow();
                    return;
                }
                if (id == VIEW_LOG) {
                    GameLog::show(report->launch.log);
                    showLog();
                    return;
                }
                if (id == EXPORT_REPORT) {
                    if (Crashes::saving()) return;
                    if (std::optional<std::filesystem::path> target = Platform::pickSaveAs(
                                Platform::desktopDirectory() / Platform::widen(Crashes::fileName(*report)))) {
                        Crashes::save(report, *target);
                        refresh();
                    }
                    return;
                }
                if (id == ASK_AI) {
                    if (Crashes::asking()) return;
                    const std::string chosen = AskAi::chosen();
                    if (!chosen.empty()) {
                        Crashes::ask(report, chosen);
                        refresh();
                        return;
                    }
                    std::span<const AskAi::Service> services = AskAi::services();
                    if (services.empty()) return;
                    std::vector<exui::MenuItem> items;
                    items.reserve(services.size());
                    for (size_t i = 0; i < services.size(); ++i) {
                        items.push_back({static_cast<int>(i + 1), Platform::widen(services[i].name), true});
                    }
                    aiMenu.SetItems(std::move(items));
                    POINT pt{};
                    if (const auto* btn = FindControl(ASK_AI)) {
                        pt = {ToPhysical((float) btn->GetX()), ToPhysical((float) (btn->GetY() + btn->GetHeight() + 2))};
                        ClientToScreen(GetHwnd(), &pt);
                    } else {
                        GetCursorPos(&pt);
                    }
                    aiMenu.Show(GetHwnd(), pt);
                    return;
                }
                if (id == LINK_ACTION) {
                    const Crashes::Upload upload = Crashes::uploadOf(report);
                    if (upload == Crashes::Upload::Done) {
                        const std::string link = Crashes::linkOf(report);
                        if (!link.empty() && Platform::setClipboardText(link)) {
                            Notices::add(Notices::Kind::Done, std::string(I18n::tr("ui.launch.crash.copied_log_link")),
                                         2000);
                        }
                    } else if (upload == Crashes::Upload::Failed) {
                        Crashes::share(report);
                        refresh();
                    }
                }
            }

        private:
            std::shared_ptr<const Crashes::Report> report;
            QrCodeWidget* qr = nullptr;
            exui::Menu aiMenu;
            bool lastLinkCardVisible = false;

            void applyLanguage() {
                SetTitle(I18n::trw("ui.launch.crash.title"));
                UpdateText(HINT, I18n::trw("ui.exui.main.crash_export_hint"));

                std::string meta = I18n::trf("common.key_value", I18n::tr("launch.crash.detail.instance"),
                                             report->launch.name);
                meta += "   ";
                meta += I18n::trf("common.key_value", I18n::tr("launch.crash.detail.exit_code"),
                                  Crashes::exitText(report->launch.code));
                UpdateText(META, Platform::widen(meta));

                const bool hasCauses = !report->causes.empty();
                FindControl(CAUSES_HEADING)->SetVisible(hasCauses);
                UpdateText(CAUSES_HEADING, I18n::trw("ui.launch.crash.possible_causes"));
                Control<exui::EditBox>(CAUSES_BOX).SetText(formatCauses(*report));

                UpdateText(LINK_HEADING, I18n::trw("ui.launch.crash.log_link"));
                UpdateText(VIEW_LOG, I18n::trw("ui.launch.crash.view_log"));
                UpdateText(CLOSE_BTN, I18n::trw("common.close_action"));
            }

            void layoutControls() {
                if (!FindControl(CAUSE_CARD) || !FindControl(CLOSE_BTN)) return;
                const int w = GetWidth();
                const int h = GetHeight();
                const int cardW = std::max(240, w - 2 * MARGIN);
                const int btnY = h - 14 - BUTTON_H;
                const int cardsBottom = btnY - 12;

                const bool showLink = lastLinkCardVisible;
                const int causeCardH = std::max(
                        130, cardsBottom - TOP_BAR - (showLink ? (LINK_CARD_H + CARD_GAP) : 0));
                FindControl(CAUSE_CARD)->SetBounds(MARGIN, TOP_BAR, cardW, causeCardH);

                const int innerX = MARGIN + CARD_PAD_X;
                const int innerW = std::max(120, cardW - 2 * CARD_PAD_X);
                int y = TOP_BAR + CARD_PAD_Y;

                const int hintH = measureWrappedHeight(Text(HINT), innerW);
                FindControl(HINT)->SetBounds(innerX, y, innerW, hintH);
                y += hintH + 6;

                FindControl(META)->SetBounds(innerX, y, innerW, 20);
                y += 24;

                if (FindControl(CAUSES_HEADING)->IsVisible()) {
                    FindControl(CAUSES_HEADING)->SetBounds(innerX, y, innerW, 20);
                    y += 22;
                }

                const int boxH = std::max(48, TOP_BAR + causeCardH - CARD_PAD_Y - y);
                FindControl(CAUSES_BOX)->SetBounds(innerX, y, innerW, boxH);

                if (showLink) {
                    const int linkTop = TOP_BAR + causeCardH + CARD_GAP;
                    FindControl(LINK_CARD)->SetBounds(MARGIN, linkTop, cardW, LINK_CARD_H);
                    if (qr != nullptr) {
                        qr->SetBounds(innerX, linkTop + (LINK_CARD_H - QR_SIZE) / 2, QR_SIZE, QR_SIZE);
                    }
                    const int textX = innerX + QR_SIZE + 14;
                    const int textW = std::max(100, MARGIN + cardW - CARD_PAD_X - textX);
                    const int contentY = linkTop + 18;
                    FindControl(LINK_HEADING)->SetBounds(textX, contentY, textW, 20);
                    FindControl(LINK_URL)->SetBounds(textX, contentY + 24, textW, 22);
                    FindControl(LINK_STATUS)->SetBounds(textX, contentY + 24, textW, 22);
                    const int actionW = measureButtonWidth(FindControl(LINK_ACTION), 96);
                    FindControl(LINK_ACTION)->SetBounds(textX, contentY + 54, std::min(actionW, textW), 28);
                }

                // Bottom action strip: View Log + Ask AI on the left; Export + Close on the right.
                const int logW = measureButtonWidth(FindControl(VIEW_LOG), 88);
                const int askW = measureButtonWidth(FindControl(ASK_AI), 84);
                const int exportW = measureButtonWidth(FindControl(EXPORT_REPORT), 110);
                const int closeW = measureButtonWidth(FindControl(CLOSE_BTN), 76);

                int leftX = MARGIN;
                FindControl(VIEW_LOG)->SetBounds(leftX, btnY, logW, BUTTON_H);
                leftX += logW + BUTTON_GAP;
                FindControl(ASK_AI)->SetBounds(leftX, btnY, askW, BUTTON_H);

                int rightX = w - MARGIN;
                rightX -= closeW;
                FindControl(CLOSE_BTN)->SetBounds(rightX, btnY, closeW, BUTTON_H);
                rightX -= BUTTON_GAP + exportW;
                FindControl(EXPORT_REPORT)->SetBounds(rightX, btnY, exportW, BUTTON_H);
            }
        };
    }

    void showCrashDialog(HWND parent, std::shared_ptr<const Crashes::Report> report) {
        if (report == nullptr) return;
        CrashDialog dialog(std::move(report));
        if (dialog.create(parent)) {
            runModal(dialog);
        }
    }
}
