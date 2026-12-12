#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/Dialogs.h"
#include "app/system/Pixels.h"
#include "app/system/Platform.h"
#include "ui/exui/Resources.h"
#include "ui/exui/widgets/Button.h"
#include "ui/exui/widgets/ComboBox.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ListView.h"
#include "ui/exui/widgets/ScrollPanel.h"

#include <core/base/i18n.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace ForgottenMelody {

    namespace {
        constexpr int BACKGROUND_ALPHA = 200;

        // EXUI's own timers use addresses as ids, so a small number never collides with them.
        constexpr UINT_PTR REFRESH_TIMER = 1;

        // The windows shown by runModal, the innermost last.
        std::vector<HWND> modals;

        class NameDialog : public exui::Form {
        public:
            enum : uint32_t { PROMPT = 1, NAME, SAVE, CANCEL };

            explicit NameDialog(std::function<std::wstring(const std::wstring&)> onSave) : save(std::move(onSave)) {}

            bool create(HWND parent, const std::wstring& title, const std::wstring& prompt, const std::wstring& name) {
                constexpr int pad = 15;
                constexpr int btnH = 30;
                const int promptWidth = measurePromptWidth(prompt);
                const int editWidth = 240;
                const int editX = pad + promptWidth + 8;
                const int width = std::max(editX + editWidth + pad, 340);
                const int height = 116;
                const exui::ControlSpec controls[] = {
                        {PROMPT, exui::ControlKind::Label, {pad, 36, promptWidth, 26}},
                        {NAME, exui::ControlKind::Edit, {editX, 36, editWidth, 26}},
                        {SAVE, exui::ControlKind::Button, {0, 0, 76, btnH}},
                        {CANCEL, exui::ControlKind::Button, {0, 0, 76, btnH}},
                };
                if (!createDialog(*this, parent, title, width, height,
                                  exui::CaptionButtonMask::Title | exui::CaptionButtonMask::Close)) {
                    return false;
                }
                AddControls(controls);
                SetText(PROMPT, prompt);
                SetText(NAME, name);
                SetDefaultAction(SAVE);
                SetEscapeCloses(true);
                applyLanguage();
                return true;
            }

        protected:
            void OnLanguageChanged() override {
                applyLanguage();
                InvalidateBackground();
            }

            void OnAction(uint32_t id) override {
                if (id == SAVE) {
                    commit();
                } else if (id == CANCEL) {
                    CloseWindow();
                }
            }

        private:
            std::function<std::wstring(const std::wstring&)> save;

            static int measurePromptWidth(const std::wstring& prompt) {
                int width = 80;
                if (prompt.empty() || !exui::DefaultFont()) {
                    return width;
                }
                Gdiplus::Bitmap scratch(1, 1, PixelFormat32bppPARGB);
                Gdiplus::Graphics g(&scratch);
                g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
                Gdiplus::StringFormat format(Gdiplus::StringFormatFlagsNoWrap);
                format.SetTrimming(Gdiplus::StringTrimmingNone);
                const float measuredW =
                        exui::MeasureCrispText(g, prompt, *exui::DefaultFont(), Gdiplus::RectF(0, 0, 0, 0), format)
                                .Width;
                if (measuredW > 0.f) {
                    width = std::clamp(static_cast<int>(std::ceil(measuredW)) + 8, 80, 180);
                }
                return width;
            }

            void applyLanguage() {
                UpdateText(SAVE, I18n::trw("ui.exui.dialog.save"));
                UpdateText(CANCEL, I18n::trw("common.cancel"));
                constexpr int pad = 15;
                constexpr int btnH = 30;
                const int btnY = GetHeight() - pad - btnH;
                const int cancelW = measureButtonWidth(FindControl(CANCEL), 76);
                const int saveW = measureButtonWidth(FindControl(SAVE), 76);
                FindControl(CANCEL)->SetBounds(GetWidth() - pad - cancelW, btnY, cancelW, btnH);
                FindControl(SAVE)->SetBounds(GetWidth() - pad - cancelW - 8 - saveW, btnY, saveW, btnH);
            }

            void commit() {
                std::wstring problem = save(Text(NAME));
                if (!problem.empty()) {
                    message(GetHwnd(), problem, GetTitle());
                    return;
                }
                CloseWindow();
            }
        };
    }

    // The 2014 launcher averages the skin without its bottom row and left column, yet divides by every pixel.
    COLORREF skinBaseColor(exui::Skin skin) {
        Gdiplus::Bitmap* bitmap = exui::SkinBitmap(skin);
        const int width = bitmap != nullptr ? (int) bitmap->GetWidth() : 0;
        const int height = bitmap != nullptr ? (int) bitmap->GetHeight() : 0;
        Gdiplus::Rect whole(0, 0, width, height);
        Gdiplus::BitmapData data;
        if (width <= 0 || height <= 0 ||
            bitmap->LockBits(&whole, Gdiplus::ImageLockModeRead, PixelFormat32bppRGB, &data) != Gdiplus::Ok) {
            return 0;
        }
        uint64_t r = 0, g = 0, b = 0;
        for (int y = 0; y + 1 < height; y++) {
            const auto* row = (const uint32_t*) ((const uint8_t*) data.Scan0 + (ptrdiff_t) y * data.Stride);
            for (int x = 1; x < width; x++) {
                r += (row[x] >> 16) & 255;
                g += (row[x] >> 8) & 255;
                b += row[x] & 255;
            }
        }
        bitmap->UnlockBits(&data);
        uint64_t count = (uint64_t) width * height;
        return RGB(r / count, g / count, b / count);
    }

    exui::WindowBackground messageBackground() {
        static const COLORREF base = skinBaseColor(exui::Skin::DialogBackground);
        exui::WindowBackground background;
        std::span<const uint8_t> skin = exui::SkinBytes(exui::Skin::DialogBackground);
        background.skinBytes.assign(skin.begin(), skin.end());
        background.baseColor = base;
        background.windowAlpha = 255;
        background.aeroEnabled = false;
        background.cornerRadius = 0;
        background.mode = exui::SkinBackgroundMode::BaseColorOnly;
        return background;
    }

    int message(HWND parent, const std::wstring& text, const std::wstring& title, exui::MsgBoxButtons buttons,
                const std::vector<std::wstring>& labels) {
        int pressed = exui::MsgBox::Show(parent, text, title, exui::MsgBoxIcon::None, buttons, labels, true,
                                         messageBackground());
        return exui::MsgBox::ResultCode(exui::MsgBox::Measure(text, exui::MsgBoxIcon::None, buttons, labels), pressed);
    }

    bool createDialog(exui::Window& window, HWND parent, const std::wstring& title, int width, int height,
                      uint32_t captionMask) {
        if (!window.CreateHostWindow(parent, title, width, height, exui::SkinBytes(exui::Skin::DialogBackground),
                                     0x808080, 7, captionMask, false)) {
            return false;
        }
        window.SetWindowAnimationTypes(exui::WindowAnimationKind::ZoomFade, exui::WindowAnimationKind::ZoomFade, false);
        window.SetWindowAlpha(BACKGROUND_ALPHA);
        window.SetEscapeCloses(true);
        return true;
    }

    void runModal(exui::Window& window, exui::Widget* focus) {
        window.ShowWindowWithAnimation();
        if (focus != nullptr) {
            window.SetFocusedWidget(focus);
        }
        struct ModalScope {
            explicit ModalScope(HWND hwnd) { modals.push_back(hwnd); }
            ~ModalScope() {
                if (!modals.empty()) {
                    modals.pop_back();
                }
            }
        } scope(window.GetHwnd());
        window.RunModalLoop(true);
    }

    HWND modalWindow(HWND fallback) {
        for (auto it = modals.rbegin(); it != modals.rend(); ++it) {
            if (*it != nullptr && IsWindow(*it)) {
                return *it;
            }
        }
        return fallback;
    }

    void askName(HWND parent, const std::wstring& title, const std::wstring& prompt, const std::wstring& name,
                 const std::function<std::wstring(const std::wstring&)>& save) {
        NameDialog dialog(save);
        if (dialog.create(parent, title, prompt, name)) {
            runModal(dialog, dialog.FindControl(NameDialog::NAME));
        }
    }

    std::shared_ptr<Gdiplus::Bitmap> bitmapFromPixels(const Pixels& pixels) {
        if (pixels.width <= 0 || pixels.height <= 0 ||
            pixels.rgba.size() < static_cast<size_t>(pixels.width) * pixels.height * 4) {
            return nullptr;
        }
        auto bmp = std::make_shared<Gdiplus::Bitmap>(pixels.width, pixels.height, PixelFormat32bppPARGB);
        if (bmp->GetLastStatus() != Gdiplus::Ok) return nullptr;
        Gdiplus::Rect rect(0, 0, pixels.width, pixels.height);
        Gdiplus::BitmapData data{};
        if (bmp->LockBits(&rect, Gdiplus::ImageLockModeWrite, PixelFormat32bppPARGB, &data) != Gdiplus::Ok) {
            return nullptr;
        }
        for (int y = 0; y < pixels.height; ++y) {
            const uint8_t* src = pixels.rgba.data() + static_cast<size_t>(y) * pixels.width * 4;
            auto* dst = reinterpret_cast<uint8_t*>(data.Scan0) + static_cast<ptrdiff_t>(y) * data.Stride;
            for (int x = 0; x < pixels.width; ++x) {
                const uint32_t r = src[x * 4 + 0];
                const uint32_t g = src[x * 4 + 1];
                const uint32_t b = src[x * 4 + 2];
                const uint32_t a = src[x * 4 + 3];
                dst[x * 4 + 0] = static_cast<uint8_t>((b * a + 127) / 255);
                dst[x * 4 + 1] = static_cast<uint8_t>((g * a + 127) / 255);
                dst[x * 4 + 2] = static_cast<uint8_t>((r * a + 127) / 255);
                dst[x * 4 + 3] = static_cast<uint8_t>(a);
            }
        }
        bmp->UnlockBits(&data);
        return bmp;
    }

    std::string trimmed(const std::wstring& text) {
        std::string value = Platform::narrow(text);
        value.erase(0, value.find_first_not_of(" \t"));
        value.erase(value.find_last_not_of(" \t") + 1);
        return value;
    }

    std::wstring readClipboardText(HWND owner) {
        if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !OpenClipboard(owner)) {
            return {};
        }
        std::wstring result;
        if (HANDLE handle = GetClipboardData(CF_UNICODETEXT)) {
            if (const auto* data = static_cast<const wchar_t*>(GlobalLock(handle))) {
                result = data;
                GlobalUnlock(handle);
            }
        }
        CloseClipboard();
        return result;
    }

    int measureWidgetWidth(const exui::Widget* widget) {
        return widget ? static_cast<int>(std::ceil(exui::widget_detail::UnboundedTextWidth(*widget))) : 0;
    }

    int measureButtonWidth(const exui::Widget* widget, int minWidth, int pad) {
        if (!widget) return minWidth;
        return std::max(minWidth, measureWidgetWidth(widget) + pad);
    }

    int measureCaptionWidth(const exui::Widget* sample, const std::wstring& text) {
        if (!sample || text.empty()) return 0;
        Gdiplus::Bitmap scratch(1, 1, PixelFormat32bppPARGB);
        Gdiplus::Graphics g(&scratch);
        auto font = exui::widget_detail::MakeFont(*sample, sample->GetFontStyle());
        if (!font) return 0;
        Gdiplus::StringFormat format(Gdiplus::StringFormatFlagsNoWrap);
        format.SetTrimming(Gdiplus::StringTrimmingNone);
        return static_cast<int>(std::ceil(
                exui::widget_detail::MeasureText(g, text, *font, Gdiplus::RectF(0, 0, 10000, 100), format).Width));
    }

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

    std::string formatBytes(uint64_t bytes) {
        char buf[32];
        if (bytes >= (1ull << 30)) {
            std::snprintf(buf, sizeof(buf), "%.2f GB", static_cast<double>(bytes) / 1073741824.0);
        } else if (bytes >= (1ull << 20)) {
            std::snprintf(buf, sizeof(buf), "%.1f MB", static_cast<double>(bytes) / 1048576.0);
        } else if (bytes >= 1024ull) {
            std::snprintf(buf, sizeof(buf), "%.0f KB", static_cast<double>(bytes) / 1024.0);
        } else {
            std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
        }
        return buf;
    }

    std::string formatSpeed(double bytesPerSecond) {
        if (bytesPerSecond <= 1.0) return {};
        return formatBytes(static_cast<uint64_t>(bytesPerSecond)) + "/s";
    }

    LiveForm::LiveForm() {
        SetBackgroundMode(exui::SkinBackgroundMode::Cover);
        SetWindowAlpha(BACKGROUND_ALPHA);
    }

    void LiveForm::startRefreshing() {
        refresh();
        SetTimer(GetHwnd(), REFRESH_TIMER, 100, nullptr);
    }

    LRESULT LiveForm::HandleMessage(UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_TIMER && wp == REFRESH_TIMER) {
            if (!IsInSizeMove()) {
                refresh();
            }
            return 0;
        }
        const LRESULT result = Form::HandleMessage(msg, wp, lp);
        if (msg == WM_EXITSIZEMOVE) {
            refresh();
        }
        return result;
    }

    RECT SectionedForm::contentRect() const {
        constexpr int edge = 15;
        constexpr int colGap = 12;
        const int curW = GetWidth();
        const int curH = GetHeight();
        const int bottom = curH - footerStripHeight;
        const int height = std::max(120, bottom - frameSpec.top);
        const int left = frameSpec.listWidth > 0 ? edge + frameSpec.listWidth + colGap : edge;
        const int right = curW - edge;
        return {left, frameSpec.top, left + std::max(120, right - left), frameSpec.top + height};
    }

    bool SectionedForm::createFrame(HWND parent, const std::wstring& caption, const std::wstring& title,
                                    std::vector<Section> list, const Frame& frame) {
        const exui::Skin skin = exui::Skin::DialogBackground;
        constexpr int edge = 15;
        constexpr int footerGap = 10;
        frameSpec = frame;
        footerStripHeight = std::max(edge + frame.doneHeight + footerGap, frame.height - frame.bottom);
        if (frame.resizable) {
            SetResizable(true, frame.minWidth > 0 ? frame.minWidth : 540, frame.minHeight > 0 ? frame.minHeight : 380);
        }
        if (!CreateHostWindow(parent, caption, frame.width, frame.height, exui::SkinBytes(skin), skinBaseColor(skin), 7,
                              frame.captionMask, false)) {
            return false;
        }
        SetWindowAnimationTypes(exui::WindowAnimationKind::ZoomFade, exui::WindowAnimationKind::ZoomFade, false);
        SetEscapeCloses(true);
        sections = std::move(list);
        subject = title;
        customDone = frame.done;

        const RECT area = contentRect();
        const int height = static_cast<int>(area.bottom - area.top);
        const int panelW = static_cast<int>(area.right - area.left);
        if (frame.listWidth > 0) {
            auto names = std::make_shared<exui::ListView>(edge, frame.top, frame.listWidth, height);
            names->SetHeaderVisible(false);
            names->SetRowHeight(30);
            names->InsertColumn(L"", std::max(60, frame.listWidth - 14));
            AddControl(SECTIONS, names);
            listSections(0);
        }
        const std::wstring doneCaption = customDone.empty() ? I18n::trw("common.close_action") : customDone;
        auto done = std::make_shared<exui::Button>(0, 0, frame.doneWidth, frame.doneHeight, doneCaption);
        done->SetFont(L"", 12.0f);
        AddControl(DONE, done);
        footerButtonWidth = std::max(frame.doneWidth, measureButtonWidth(done.get(), frame.doneWidth, 24));
        auto banner = std::make_shared<exui::Label>(22, 10, 200, 44, std::wstring(), 0xFEFFFFFF);
        banner->SetFont(exui::DisplayFontFamily(), 22, Gdiplus::FontStyleBold);
        banner->SetAutoGlowColor();
        banner->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        AddControl(TITLE, banner);
        auto backing = std::make_shared<exui::Label>(area.left, area.top, panelW, height, std::wstring());
        backing->SetBackgroundColor(0xD2FFFFFF);
        backing->SetBorderColor(0x50000000);
        AddControl(BACKING, backing);
        for (const Section& section : sections) {
            AddControl(section.panel, std::make_shared<exui::Panel>(area.left, area.top, panelW, height));
        }
        layoutFrame();
        return true;
    }

    void SectionedForm::layoutFrame() {
        if (!FindControl(BACKING) || !FindControl(DONE)) return;
        constexpr int edge = 15;
        const int curW = GetWidth();
        const int curH = GetHeight();
        const RECT area = contentRect();
        const int panelW = static_cast<int>(area.right - area.left);
        const int height = static_cast<int>(area.bottom - area.top);
        const int right = curW - edge;
        if (auto* names = FindControl(SECTIONS)) {
            names->SetBounds(edge, frameSpec.top, frameSpec.listWidth, height);
        }
        FindControl(BACKING)->SetBounds(area.left, area.top, panelW, height);
        for (const Section& section : sections) {
            if (auto* p = FindControl(section.panel)) {
                p->SetBounds(area.left, area.top, panelW, height);
            }
        }
        if (auto* banner = FindControl(TITLE)) {
            const int bannerY = frameSpec.top >= 58 ? 10 : std::max(4, (frameSpec.top - 44) / 2);
            const int bannerW = std::max(160, curW - 22 - bannerRightReserve());
            banner->SetBounds(22, bannerY, bannerW, 44);
        }
        const int doneY = curH - edge - frameSpec.doneHeight;
        FindControl(DONE)->SetBounds(right - footerButtonWidth, doneY, footerButtonWidth, frameSpec.doneHeight);
    }

    void SectionedForm::OnResized() {
        LiveForm::OnResized();
        if (!FindControl(BACKING) || !FindControl(DONE)) return;
        layoutFrame();
        frameResized();
    }

    void SectionedForm::setSectionVisible(int index, bool visible) {
        if (index < 0 || index >= (int) sections.size() || sections[index].visible == visible) return;
        sections[index].visible = visible;
        if (!visible && currentSection == index) {
            for (int i = 0; i < (int) sections.size(); ++i) {
                if (sections[i].visible) {
                    showSection(i);
                    return;
                }
            }
        }
        listSections(currentSection);
    }

    void SectionedForm::showSection(int index) {
        if (index < 0 || index >= (int) sections.size()) return;
        for (int i = 0; i < (int) sections.size(); i++) {
            FindControl(sections[i].panel)->SetVisible(i == index);
        }
        SetText(TITLE, subject.empty() ? sections[index].name : subject + L" - " + sections[index].name);
        currentSection = index;
        listSections(index);
        sectionShown(index);
    }

    void SectionedForm::listSections(int current) {
        auto* widget = FindControl(SECTIONS);
        auto* names = widget ? widget->As<exui::ListView>() : nullptr;
        if (names == nullptr || current < 0 || current >= (int) sections.size()) {
            return;
        }
        auto groupId = [](const Section& section) -> std::wstring {
            return section.groupKey.empty() ? section.group : Platform::widen(section.groupKey);
        };
        const std::wstring open = groupId(sections[current]);
        std::vector<std::wstring> labels;
        rowSections.clear();
        rowTargets.clear();
        std::wstring lastGroup;
        for (int i = 0; i < (int) sections.size(); i++) {
            const Section& section = sections[i];
            if (!section.visible) continue;
            const std::wstring key = groupId(section);
            if (!section.group.empty() && key != lastGroup) {
                labels.push_back(section.group);
                rowSections.push_back(-1);
                rowTargets.push_back(i);
                lastGroup = key;
            }
            if (!section.group.empty() && key != open) {
                continue;
            }
            labels.push_back(section.group.empty() ? section.name : L"    " + section.name);
            rowSections.push_back(i);
            rowTargets.push_back(i);
        }
        if (labels != shownRows) {
            names->ClearRows();
            for (const std::wstring& label : labels) {
                names->InsertRow({label});
            }
            shownRows = std::move(labels);
        }
        auto at = std::find(rowSections.begin(), rowSections.end(), current);
        int row = at == rowSections.end() ? -1 : (int) (at - rowSections.begin());
        if (names->GetSelectedRow() != row) {
            names->SetSelectedRow(row);
        }
    }

    void SectionedForm::setSubject(const std::wstring& title) {
        if (subject == title) return;
        subject = title;
        for (const Section& section : sections) {
            if (FindControl(section.panel)->IsVisible()) {
                UpdateText(TITLE, subject.empty() ? section.name : subject + L" - " + section.name);
                break;
            }
        }
    }

    void SectionedForm::retranslateFrame(const std::wstring& caption, const std::wstring& title,
                                         const std::vector<std::pair<std::wstring, std::wstring>>& sectionLabels,
                                         const std::wstring& doneCaption) {
        SetTitle(caption);
        subject = title;
        const size_t count = std::min(sections.size(), sectionLabels.size());
        for (size_t i = 0; i < count; i++) {
            sections[i].name = sectionLabels[i].first;
            sections[i].group = sectionLabels[i].second;
        }
        customDone = doneCaption;
        UpdateText(DONE, customDone.empty() ? I18n::trw("common.close_action") : customDone);
        footerButtonWidth = std::max(frameSpec.doneWidth, measureButtonWidth(FindControl(DONE), frameSpec.doneWidth, 24));
        if (auto* banner = FindControl(TITLE)) {
            banner->SetFont(exui::DisplayFontFamily(), 22, Gdiplus::FontStyleBold);
        }
        layoutFrame();
        shownRows.clear();
        if (currentSection >= 0 && currentSection < (int) sections.size()) {
            UpdateText(TITLE,
                       subject.empty() ? sections[currentSection].name : subject + L" - " + sections[currentSection].name);
            listSections(currentSection);
        }
        InvalidateBackground();
    }

    void SectionedForm::setFooterActions(std::vector<exui::Layout> actions) {
        const RECT bounds = FindControl(DONE)->GetBounds();
        actions.push_back(cell(DONE, footerButtonWidth));
        exui::Layout::Row(std::move(actions), 8).Apply({15, bounds.top, GetWidth() - 30, bounds.bottom - bounds.top});
    }

    void SectionedForm::setFooterActions(std::initializer_list<exui::Layout> actions) {
        std::vector<exui::Layout> list;
        list.reserve(actions.size() + 1);
        list.insert(list.end(), actions.begin(), actions.end());
        setFooterActions(std::move(list));
    }

    void SectionedForm::choose(uint32_t id, const std::vector<std::wstring>& options, int selected) {
        auto& combo = Control<exui::ComboBox>(id);
        for (const std::wstring& option : options) {
            combo.AddItem(option);
        }
        combo.SetSelectedIndex(selected);
    }

    exui::Layout SectionedForm::cell(uint32_t id, int extent, int crossExtent, exui::Layout::Align align) {
        return {*FindControl(id), extent, crossExtent, align};
    }

    exui::Layout SectionedForm::row(uint32_t label, std::vector<exui::Layout> fields, int height, int labelWidth,
                                   exui::Layout::Align labelAlign) {
        fields.insert(fields.begin(), cell(label, labelWidth, 26, labelAlign));
        return exui::Layout::Row(std::move(fields), 5, height);
    }

    exui::Layout SectionedForm::row(uint32_t label, std::initializer_list<exui::Layout> fields, int height,
                                   int labelWidth, exui::Layout::Align labelAlign) {
        std::vector<exui::Layout> list;
        list.reserve(fields.size() + 1);
        list.push_back(cell(label, labelWidth, 26, labelAlign));
        list.insert(list.end(), fields.begin(), fields.end());
        return exui::Layout::Row(std::move(list), 5, height);
    }

    exui::Layout SectionedForm::group(uint32_t id, std::vector<exui::Layout> rows, RECT padding, int gap) {
        return exui::Layout::Frame(*FindControl(id), exui::Layout::Column(std::move(rows), gap), padding);
    }

    exui::Layout SectionedForm::group(uint32_t id, std::initializer_list<exui::Layout> rows, RECT padding, int gap) {
        return exui::Layout::Frame(*FindControl(id), exui::Layout::Column(rows, gap), padding);
    }

    void SectionedForm::revealFocus(exui::ScrollPanel& page) {
        exui::Widget* now = GetFocusedWidget();
        if (now == focused) return;
        focused = now;
        if (now == nullptr) return;
        int top = now->GetY();
        auto* parent = now->GetParent();
        while (parent && parent != &page.GetContent()) {
            top += parent->GetY();
            parent = parent->GetParent();
        }
        if (!parent) return;
        int bottom = top + now->GetHeight();
        int view = page.GetHeight(), scrolled = page.GetScrollPosition();
        if (top < scrolled) page.ScrollTo(top - 30);
        else if (bottom > scrolled + view) page.ScrollTo(bottom - view + 12);
    }

    void SectionedForm::OnSelection(uint32_t id, int index) {
        if (id == SECTIONS && index >= 0 && index < (int) rowTargets.size()) {
            int target = rowTargets[index];
            auto groupId = [](const Section& section) -> std::wstring {
                return section.groupKey.empty() ? section.group : Platform::widen(section.groupKey);
            };
            if (rowSections[index] < 0 && groupId(sections[target]) == groupId(sections[currentSection])) {
                listSections(currentSection);
                return;
            }
            showSection(target);
        }
    }

    void SectionedForm::OnAction(uint32_t id) {
        if (id == DONE) {
            CloseWindow();
        }
    }

    void SectionedForm::OnLanguageChanged() {
        if (customDone.empty()) {
            UpdateText(DONE, I18n::trw("common.close_action"));
            footerButtonWidth =
                    std::max(frameSpec.doneWidth, measureButtonWidth(FindControl(DONE), frameSpec.doneWidth, 24));
            layoutFrame();
        }
        if (auto* banner = FindControl(TITLE)) {
            banner->SetFont(exui::DisplayFontFamily(), 22, Gdiplus::FontStyleBold);
        }
        shownRows.clear();
        if (currentSection >= 0 && currentSection < (int) sections.size()) {
            listSections(currentSection);
        }
        InvalidateBackground();
    }

    bool LiveForm::fill(exui::ListView& list, Rows& shown, Rows rows) {
        if (rows == shown) {
            return false;
        }
        bool sameShape = rows.size() == shown.size() &&
                std::equal(rows.begin(), rows.end(), shown.begin(),
                           [](const auto& next, const auto& now) { return next.size() == now.size(); });
        if (sameShape) {
            for (int row = 0; row < (int) rows.size(); row++) {
                for (int column = 0; column < (int) rows[row].size(); column++) {
                    if (rows[row][column] != shown[row][column]) {
                        list.SetCellText(row, column, rows[row][column]);
                    }
                }
            }
        } else {
            const int prevScrollY = list.GetScrollPosition();
            list.ClearRows();
            for (const auto& row : rows) {
                list.InsertRow(row);
            }
            if (prevScrollY > 0) {
                list.ScrollTo(prevScrollY);
            }
        }
        shown = std::move(rows);
        return true;
    }

    void LiveForm::fill(exui::ListView& list, Rows& shown, std::vector<std::string>& shownKeys, Rows rows,
                        std::vector<std::string> keys) {
        std::vector<std::string> kept = selectedKeys(list, shownKeys);
        if (fill(list, shown, std::move(rows)) || shownKeys != keys) {
            std::vector<int> again;
            for (const std::string& key : kept) {
                auto at = std::find(keys.begin(), keys.end(), key);
                if (at != keys.end()) {
                    again.push_back((int) (at - keys.begin()));
                }
            }
            list.SetSelectedRows(again);
        }
        shownKeys = std::move(keys);
    }

    std::string LiveForm::selectedKey(const exui::ListView& list, const std::vector<std::string>& shownKeys) {
        int row = list.GetSelectedRow();
        return row >= 0 && row < (int) shownKeys.size() ? shownKeys[row] : std::string();
    }

    std::vector<std::string> LiveForm::selectedKeys(const exui::ListView& list,
                                                    const std::vector<std::string>& shownKeys) {
        std::vector<std::string> keys;
        if (list.IsRowSelected(list.GetSelectedRow())) {
            if (std::string current = selectedKey(list, shownKeys); !current.empty()) keys.push_back(current);
        }
        for (int row : list.GetSelectedRows()) {
            if (row < (int) shownKeys.size() && !shownKeys[row].empty() &&
                std::find(keys.begin(), keys.end(), shownKeys[row]) == keys.end()) {
                keys.push_back(shownKeys[row]);
            }
        }
        return keys;
    }
}
