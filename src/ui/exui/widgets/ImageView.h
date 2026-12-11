#pragma once

#include "ui/exui/Widget.h"
#include <functional>

namespace exui {

    // Fits the whole image without changing its aspect ratio. Caption is shown
    // when no image is available, for empty/loading/error states.
    class ImageView : public Widget {
    public:
        EXUI_WIDGET_TYPE(ImageView, Widget)
        void SetImage(std::unique_ptr<Gdiplus::Bitmap> image, bool resetView = true);
        void ResetView();
        void ToggleActualSize(int anchorX = -1, int anchorY = -1);
        float GetZoom() const noexcept { return zoom; }
        float GetDisplayScale() const;
        bool HasImage() const noexcept { return image != nullptr; }

        std::function<void()> OnViewChanged;

        void OnPaint(Gdiplus::Graphics& graphics) override;
        bool OnMouseDown(int x, int y, UINT button) override;
        bool OnMouseDoubleClick(int x, int y, UINT button) override;
        bool OnMouseMove(int x, int y, UINT flags) override;
        bool OnMouseUp(int x, int y, UINT button) override;
        bool OnMouseWheel(int delta, int x, int y) override;
        bool OnKeyDown(UINT key, UINT flags) override;
        void OnMouseCancel() override;

    protected:
        void OnBoundsChanged() override;

    private:
        float FitScale() const;
        void ClampPan();
        void NotifyViewChanged();
        std::unique_ptr<Gdiplus::Bitmap> image;
        float zoom = 1, panX = 0, panY = 0;
        POINT dragPoint{};
        bool dragging = false;
    };
}
