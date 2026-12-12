#pragma once

#include "ui/exui/Widget.h"
#include "ui/exui/widgets/ScrollBar.h"
#include "ui/imgui/screens/shell/Markdown.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ForgottenMelody {

    // Scrollable retro rich-text / Markdown renderer backed by the shared
    // Markdown::parse AST and WebImageCache. Used for project descriptions,
    // MCMOD wiki intros, and version changelogs.
    class RichTextView : public exui::Widget {
    public:
        EXUI_WIDGET_TYPE(RichTextView, exui::Widget)

        RichTextView();
        RichTextView(int x, int y, int width, int height);

        void SetMarkdown(std::string_view text, Markdown::Format format = Markdown::Format::Markdown);
        void SetDocument(Markdown::Doc doc);
        void SetPlainText(std::wstring text);
        void SetEmptyText(std::wstring text);
        void SetPadding(int horizontal, int vertical);
        void ScrollTo(int pixels);
        int GetScrollPosition() const noexcept {
            return m_scrollY;
        }

        // Polls WebImageCache for newly decoded inline images and relayouts if needed.
        void RefreshImages();

        // Unwraps CurseForge /linkout?remoteUrl=... redirects and resolves site-relative links.
        static std::string ResolveLinkUrl(std::string_view url);

        std::function<void(const std::string&)> OnLinkClick;

        void OnPaint(Gdiplus::Graphics& g) override;
        void OnMouseLeave() override;
        void OnMouseCancel() override;
        bool OnMouseMove(int x, int y, UINT flags) override;
        bool OnMouseDown(int x, int y, UINT button) override;
        bool OnMouseUp(int x, int y, UINT button) override;
        bool OnMouseWheel(int delta, int x, int y) override;
        bool OnKeyDown(UINT vk, UINT flags) override;

    protected:
        void OnBoundsChanged() override;

    private:
        struct TextRun {
            Gdiplus::RectF rect;
            std::wstring text;
            std::wstring fontFamily;
            float fontSize = 12.f;
            int fontStyle = 0;
            Gdiplus::ARGB color = 0xE0000000;
            Gdiplus::ARGB bgColor = 0;
            int linkIndex = -1;
            bool underline = false;
            bool strike = false;
        };

        struct BoxItem {
            Gdiplus::RectF rect;
            Gdiplus::ARGB fill = 0;
            Gdiplus::ARGB border = 0;
            Gdiplus::ARGB leftAccent = 0;
        };

        struct ImageItem {
            Gdiplus::RectF rect;
            std::string src;
            int linkIndex = -1;
        };

        struct DetailsToggle {
            Gdiplus::RectF rect;
            Markdown::Block* block = nullptr;
            bool open = false;
        };

        struct LineItem {
            float x1 = 0, y1 = 0, x2 = 0, y2 = 0;
            Gdiplus::ARGB color = 0x30000000;
        };

        void Layout(Gdiplus::Graphics& g);
        void LayoutBlocks(Gdiplus::Graphics& g, std::list<Markdown::Block>& blocks, float left, float width, float& y);
        void LayoutSpans(Gdiplus::Graphics& g, const std::vector<Markdown::Span>& spans, float left, float width,
                         float& y, const std::wstring& baseFont, float baseSize, int baseStyle, Gdiplus::ARGB baseColor);
        void UpdateScrollBar();
        std::shared_ptr<Gdiplus::Bitmap> LookupImage(const std::string& src);
        int HitLink(int x, int y) const;
        int HitDetails(int x, int y) const;

        Markdown::Doc m_doc;
        std::wstring m_emptyText;
        int m_padX = 12, m_padY = 10;
        int m_scrollY = 0;
        int m_contentHeight = 0;
        int m_layoutWidth = -1;
        bool m_layoutDirty = true;
        bool m_vVisible = false;
        int m_hoveredLink = -1;
        int m_pressedLink = -1;
        int m_hoveredDetails = -1;
        uint64_t m_imageGen = 0;
        bool m_hasPendingImages = false;
        exui::ScrollBar* m_vScrollBar = nullptr;

        std::vector<BoxItem> m_boxes;
        std::vector<LineItem> m_lines;
        std::vector<TextRun> m_runs;
        std::vector<ImageItem> m_images;
        std::vector<DetailsToggle> m_details;
        std::map<std::string, std::shared_ptr<Gdiplus::Bitmap>> m_bitmaps;
    };

} // namespace ForgottenMelody
