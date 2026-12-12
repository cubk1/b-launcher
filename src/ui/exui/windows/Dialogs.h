#pragma once

#include "ui/exui/Form.h"
#include "ui/exui/MsgBox.h"
#include "ui/exui/Skins.h"
#include "ui/exui/Window.h"

#include <cstdint>
#include <functional>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

struct Pixels;

namespace exui {
    class ListView;
    class ScrollPanel;
}

namespace ForgottenMelody {

    // The average color the 2014 launcher works out for a skin and uses as the base color of its window.
    COLORREF skinBaseColor(exui::Skin skin);

    // The background of the 2014 launcher's message boxes: the dialog skin's base color, square and opaque.
    exui::WindowBackground messageBackground();
    // A message box in that look. Returns the result code of the pressed button: 0 for 确认 or the leftmost
    // custom label, and the code of 取消 when the box is closed.
    int message(HWND parent, const std::wstring& text, const std::wstring& title,
                exui::MsgBoxButtons buttons = exui::MsgBoxButtons::Ok, const std::vector<std::wstring>& labels = {});

    // Creates a window with the 2014 dialog skin, preserving its background mode.
    // Uses the same background opacity as LiveForm.
    bool createDialog(exui::Window& window, HWND parent, const std::wstring& title, int width, int height,
                      uint32_t captionMask = exui::CaptionButtonMask::Title | exui::CaptionButtonMask::Close);
    // Shows window, focused on focus if given, and returns once it is closed. Other windows stay enabled, but their
    // input is dropped meanwhile.
    void runModal(exui::Window& window, exui::Widget* focus = nullptr);
    // The innermost window of runModal, the one that takes the input; fallback while there is none.
    HWND modalWindow(HWND fallback);

    // W06's strip without a caption: a prompt, the name and 保存 / 取消, Enter saving and Esc closing it. save returns
    // a problem to show, or nothing to close the strip.
    void askName(HWND parent, const std::wstring& title, const std::wstring& prompt, const std::wstring& name,
                 const std::function<std::wstring(const std::wstring&)>& save);

    // Converts an RGBA Pixels buffer into a premultiplied 32bpp GDI+ Bitmap.
    std::shared_ptr<Gdiplus::Bitmap> bitmapFromPixels(const Pixels& pixels);

    // The UTF-8 text of an edit box without the spaces around it.
    std::string trimmed(const std::wstring& text);
    // Reads plain Unicode text from the Windows clipboard, or returns empty.
    std::wstring readClipboardText(HWND owner = nullptr);

    // Shared EXUI measurement and formatting helpers (out-of-line to avoid per-TU duplication).
    int measureWidgetWidth(const exui::Widget* widget);
    int measureButtonWidth(const exui::Widget* widget, int minWidth = 80, int pad = 24);
    int measureCaptionWidth(const exui::Widget* sample, const std::wstring& text);
    int measureWrappedHeight(const std::wstring& text, int width);
    std::string formatBytes(uint64_t bytes);
    std::string formatSpeed(double bytesPerSecond);

    // A window that follows the services while it is open, refreshing ten times a second.
    // Its skin covers the window while preserving the image's aspect ratio.
    class LiveForm : public exui::Form {
    public:
        LiveForm();
        using Rows = std::vector<std::vector<std::wstring>>;

        // Shows rows in the list and returns whether they changed. As many rows as before are only rewritten, so
        // that the list keeps its selection and scroll while, say, a progress goes on.
        static bool fill(exui::ListView& list, Rows& shown, Rows rows);
        // The same for rows with a key each: the keys selected before stay selected wherever their rows went, and
        // those that are gone are no longer.
        static void fill(exui::ListView& list, Rows& shown, std::vector<std::string>& shownKeys, Rows rows,
                         std::vector<std::string> keys);
        // The key of the current row, or nothing.
        static std::string selectedKey(const exui::ListView& list, const std::vector<std::string>& shownKeys);
        // The keys of all selected rows, the current one first.
        static std::vector<std::string> selectedKeys(const exui::ListView& list,
                                                     const std::vector<std::string>& shownKeys);

    protected:
        virtual void refresh() = 0;
        void startRefreshing();
        LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp) override;
    };

    // The frame of the 2014 下载中心 window, for windows with sections: the sections listed on the left, the shown one
    // on a backing beside them and named on the banner, and a button below that closes it. The frame's ids are below
    // FIRST_CONTROL.
    class SectionedForm : public LiveForm {
    public:
        static constexpr uint32_t FIRST_CONTROL = 100;

        struct Section {
            std::wstring name;
            uint32_t panel;
            std::wstring group = {};
            std::string groupKey = {};
            bool visible = true;
        };

        // 下载中心's own measures by default, the backing reaching further down over the room its big button took: the
        // banner above top, the sections and the backing down to bottom, the list listWidth wide and the button that
        // closes the window below them at the right, done its caption. Without a list, a single section takes the
        // width.
        struct Frame {
            int width = 900, height = 600;
            int top = 60, bottom = 545;
            int listWidth = 194;
            int doneWidth = 80, doneHeight = 30;
            std::wstring done;
            bool resizable = false;
            int minWidth = 0, minHeight = 0;
            uint32_t captionMask = exui::CaptionButtonMask::Close;
        };

    protected:
        // Creates the window and an empty panel for each section, which spans the backing; title goes on the banner
        // before the section's name, if given.
        bool createFrame(HWND parent, const std::wstring& caption, const std::wstring& title, std::vector<Section> list,
                         const Frame& frame = {});
        void showSection(int index);
        void setSectionVisible(int index, bool visible);
        int activeSection() const noexcept { return currentSection; }
        RECT contentRect() const;
        void setSubject(const std::wstring& title);
        void retranslateFrame(const std::wstring& caption, const std::wstring& title,
                              const std::vector<std::pair<std::wstring, std::wstring>>& sectionLabels,
                              const std::wstring& doneCaption);
        // Places common actions before the frame's close button.
        void setFooterActions(std::vector<exui::Layout> actions);
        void setFooterActions(std::initializer_list<exui::Layout> actions);
        virtual int bannerRightReserve() const { return 120; }
        virtual void sectionShown(int) {}
        virtual void frameResized() {}
        // Fills a combo box with options and selects one.
        void choose(uint32_t id, const std::vector<std::wstring>& options, int selected);
        // Shared setting rows/groups; callers can select the spacing used by their form.
        exui::Layout cell(uint32_t id, int extent = 0, int crossExtent = 0,
                          exui::Layout::Align align = exui::Layout::Align::Center);
        exui::Layout row(uint32_t label, std::vector<exui::Layout> fields, int height = 26, int labelWidth = 95,
                         exui::Layout::Align labelAlign = exui::Layout::Align::Start);
        exui::Layout row(uint32_t label, std::initializer_list<exui::Layout> fields, int height = 26,
                         int labelWidth = 95, exui::Layout::Align labelAlign = exui::Layout::Align::Start);
        exui::Layout group(uint32_t id, std::vector<exui::Layout> rows, RECT padding = {20, 25, 20, 12}, int gap = 7);
        exui::Layout group(uint32_t id, std::initializer_list<exui::Layout> rows, RECT padding = {20, 25, 20, 12},
                           int gap = 7);
        void revealFocus(exui::ScrollPanel& page);
        void OnResized() override;
        void OnSelection(uint32_t id, int index) override;
        void OnAction(uint32_t id) override;
        void OnLanguageChanged() override;

    private:
        enum : uint32_t { SECTIONS = 1, DONE, TITLE, BACKING };

        void listSections(int current);
        void layoutFrame();

        Frame frameSpec;
        int footerStripHeight = 55;
        std::vector<Section> sections;
        std::vector<int> rowSections;
        std::vector<int> rowTargets;
        std::vector<std::wstring> shownRows;
        int currentSection = 0;
        std::wstring subject;
        std::wstring customDone;
        int footerButtonWidth = 80;
        exui::Widget* focused = nullptr;
    };
}
