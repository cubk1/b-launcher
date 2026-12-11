#include "ui/exui/widgets/ImageView.h"
#include "ui/exui/widgets/Label.h"

#include <algorithm>
#include <cmath>

namespace exui {

    void ImageView::SetImage(std::unique_ptr<Gdiplus::Bitmap> value, bool resetView) {
        // Convert once when loading; GDI+ otherwise repeats this work on every pan.
        if (value && value->GetPixelFormat() != PixelFormat32bppPARGB) {
            if (auto prepared = CopyBitmap(*value)) value = std::move(prepared);
        }
        image = std::move(value);
        SetTabStop(image != nullptr);
        if (resetView) ResetView();
        else {
            ClampPan();
            NotifyViewChanged();
        }
        Invalidate();
    }

    void ImageView::ResetView() {
        zoom = 1;
        panX = panY = 0;
        dragging = false;
        NotifyViewChanged();
        Invalidate();
    }

    float ImageView::FitScale() const {
        if (!image || image->GetWidth() == 0 || image->GetHeight() == 0) return 1.0f;
        float width = (float) std::max(1, GetWidth() - 20);
        float height = (float) std::max(1, GetHeight() - 20);
        return std::min(width / (float) image->GetWidth(), height / (float) image->GetHeight());
    }

    float ImageView::GetDisplayScale() const {
        return FitScale() * zoom;
    }

    void ImageView::ToggleActualSize(int anchorX, int anchorY) {
        if (!image || image->GetWidth() == 0 || image->GetHeight() == 0) return;
        const float fit = FitScale();
        const float oneToOneZoom = fit > 0.0f ? std::clamp(1.0f / fit, 1.0f, 32.0f) : 1.0f;
        const float targetZoom = std::abs(zoom - 1.0f) < 0.05f
                ? (oneToOneZoom > 1.05f ? oneToOneZoom : 2.0f)
                : 1.0f;
        if (targetZoom == 1.0f) {
            ResetView();
            return;
        }
        const float cx = anchorX >= 0 ? (float) anchorX : GetWidth() * 0.5f;
        const float cy = anchorY >= 0 ? (float) anchorY : GetHeight() * 0.5f;
        const float ratio = targetZoom / zoom;
        panX = panX * ratio + (cx - GetWidth() * 0.5f) * (1.0f - ratio);
        panY = panY * ratio + (cy - GetHeight() * 0.5f) * (1.0f - ratio);
        zoom = targetZoom;
        ClampPan();
        NotifyViewChanged();
        Invalidate();
    }

    void ImageView::NotifyViewChanged() {
        if (OnViewChanged) OnViewChanged();
    }

    void ImageView::OnBoundsChanged() {
        ClampPan();
        NotifyViewChanged();
    }

    void ImageView::ClampPan() {
        if (!image || image->GetWidth() == 0 || image->GetHeight() == 0) return;
        float width = (float) std::max(0, GetWidth() - 20), height = (float) std::max(0, GetHeight() - 20);
        float scale = std::min(width / image->GetWidth(), height / image->GetHeight()) * zoom;
        float maxX = std::max(0.0f, (image->GetWidth() * scale - width) * 0.5f);
        float maxY = std::max(0.0f, (image->GetHeight() * scale - height) * 0.5f);
        panX = std::clamp(panX, -maxX, maxX);
        panY = std::clamp(panY, -maxY, maxY);
    }

    bool ImageView::OnMouseDown(int x, int y, UINT button) {
        if (!image || button != VK_LBUTTON) return false;
        dragging = true;
        dragPoint = {x, y};
        return true;
    }

    bool ImageView::OnMouseDoubleClick(int x, int y, UINT button) {
        if (!image || button != VK_LBUTTON) return false;
        dragging = false;
        ToggleActualSize(x, y);
        return true;
    }

    bool ImageView::OnMouseMove(int x, int y, UINT) {
        if (!image) return false;
        SetCursor(LoadCursorW(nullptr, zoom > 1 ? IDC_SIZEALL : IDC_ARROW));
        if (dragging) {
            float previousX = panX, previousY = panY;
            panX += x - dragPoint.x;
            panY += y - dragPoint.y;
            dragPoint = {x, y};
            ClampPan();
            if (panX != previousX || panY != previousY) Invalidate();
        }
        return true;
    }

    bool ImageView::OnMouseUp(int, int, UINT button) {
        if (button != VK_LBUTTON || !dragging) return false;
        dragging = false;
        Invalidate();
        return true;
    }

    void ImageView::OnMouseCancel() {
        if (!dragging) return;
        dragging = false;
        Invalidate();
    }

    bool ImageView::OnMouseWheel(int delta, int x, int y) {
        if (!image) return false;
        float next = std::clamp(zoom * std::pow(1.2f, (float) delta / WHEEL_DELTA), 1.0f, 32.0f);
        if (next == zoom) return true;
        float ratio = next / zoom;
        panX = panX * ratio + (x - GetWidth() * 0.5f) * (1 - ratio);
        panY = panY * ratio + (y - GetHeight() * 0.5f) * (1 - ratio);
        zoom = next;
        ClampPan();
        NotifyViewChanged();
        Invalidate();
        return true;
    }

    bool ImageView::OnKeyDown(UINT key, UINT) {
        if (key != '0' && key != VK_HOME) return false;
        ResetView();
        return true;
    }

    void ImageView::OnPaint(Gdiplus::Graphics& g) {
        using namespace Gdiplus;
        if (GetWidth() < 2 || GetHeight() < 2) return;
        SolidBrush background(Color(0xD2FFFFFF));
        Pen border(Color(0x50000000));
        g.FillRectangle(&background, Rect(0, 0, GetWidth(), GetHeight()));
        g.DrawRectangle(&border, Rect(0, 0, GetWidth() - 1, GetHeight() - 1));
        RectF content(10, 10, (REAL) std::max(0, GetWidth() - 20), (REAL) std::max(0, GetHeight() - 20));
        if (content.Width == 0 || content.Height == 0) return;
        if (image && image->GetWidth() > 0 && image->GetHeight() > 0) {
            ClampPan();
            float scale = std::min(content.Width / image->GetWidth(), content.Height / image->GetHeight()) * zoom;
            RectF target(content.X + (content.Width - image->GetWidth() * scale) * 0.5f + panX,
                         content.Y + (content.Height - image->GetHeight() * scale) * 0.5f + panY,
                         image->GetWidth() * scale, image->GetHeight() * scale);
            bool interactive = dragging && zoom > 1;
            RectF visible = target;
            RectF source(0, 0, (REAL) image->GetWidth(), (REAL) image->GetHeight());
            if (interactive) {
                // Crop before resampling; a clip alone still processes off-screen pixels.
                visible.Intersect(content);
                if (visible.IsEmptyArea()) return;
                source = {(visible.X - target.X) / scale, (visible.Y - target.Y) / scale,
                          visible.Width / scale, visible.Height / scale};
            }
            auto state = g.Save();
            g.SetClip(content, CombineModeIntersect);
            // Keep pointer movement cheap; release/cancel redraws the settled view finely.
            g.SetInterpolationMode(interactive ? InterpolationModeNearestNeighbor : InterpolationModeHighQualityBicubic);
            ImageAttributes attributes;
            attributes.SetWrapMode(WrapModeTileFlipXY);
            g.DrawImage(image.get(), visible, source.X, source.Y, source.Width, source.Height, UnitPixel,
                        &attributes);
            g.Restore(state);
        } else {
            StringFormat format;
            format.SetAlignment(StringAlignmentCenter);
            format.SetLineAlignment(StringAlignmentCenter);
            format.SetTrimming(StringTrimmingEllipsisCharacter);
            widget_detail::DrawText(g, *this, content, format, GetFontStyle(), GetTextColor());
        }
    }
}
