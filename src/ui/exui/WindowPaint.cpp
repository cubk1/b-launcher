#include "ui/exui/Window.h"
#include "ui/exui/widgets/CaptionButton.h"

namespace exui {
    using namespace Gdiplus;

    namespace {
        // Four soft rings around translucent windows.
        void PaintShadow(Graphics& g, int w, int h, bool rounded) {
            constexpr int diameters[]{10, 12, 15, 18}, sharp[]{1, 4, 7, 11};
            constexpr BYTE alphas[]{60, 35, 15, 5};
            for (int i = 0; i < 4; ++i)
                DrawRoundedRect(g, RectF(float(5 - i), float(5 - i), float(w - 10 + i * 2), float(h - 10 + i * 2)),
                                float(rounded ? diameters[i] : sharp[i]), ARGB(alphas[i]) << 24);
        }

        void ClipToFrame(Graphics& g, int w, int h, int corner) {
            const HRGN region = CreateRoundRectRgn(6, 6, w - 5, h - 5, corner ? 4 : 0, corner ? 4 : 0);
            if (!region) return;
            Region clip(region);
            g.SetClip(&clip, CombineModeIntersect);
            DeleteObject(region);
        }

        void DrawCover(Graphics& g, Bitmap& bitmap, const RectF& bounds, bool fastQuality = false) {
            if (bounds.Width <= 0 || bounds.Height <= 0 || bitmap.GetWidth() == 0 || bitmap.GetHeight() == 0) return;
            float scale = std::max(bounds.Width / bitmap.GetWidth(), bounds.Height / bitmap.GetHeight());
            float width = bounds.Width / scale, height = bounds.Height / scale;
            ImageAttributes attributes;
            attributes.SetWrapMode(WrapModeTileFlipXY);
            auto saved = g.Save();
            g.SetInterpolationMode(fastQuality ? InterpolationModeLowQuality : InterpolationModeBilinear);
            g.DrawImage(&bitmap, bounds, (bitmap.GetWidth() - width) * 0.5f, (bitmap.GetHeight() - height) * 0.5f,
                        width, height, UnitPixel, &attributes);
            g.Restore(saved);
        }
        ARGB Unpremultiply(ARGB pixel) noexcept {
            const uint32_t a = (pixel >> 24) & 255;
            if (a == 0 || a == 255) return pixel;
            const uint32_t r = std::min<uint32_t>(255, (((pixel >> 16) & 255) * 255 + a / 2) / a);
            const uint32_t g = std::min<uint32_t>(255, (((pixel >> 8) & 255) * 255 + a / 2) / a);
            const uint32_t b = std::min<uint32_t>(255, ((pixel & 255) * 255 + a / 2) / a);
            return (a << 24) | (r << 16) | (g << 8) | b;
        }
    } // namespace

    // Pre-multiplies m_skin by alpha ONCE so resizing/repainting never pays the GDI+ ColorMatrix penalty.
    Bitmap* Window::ResolveSkinBitmap(int alpha) {
        if (!m_skin) return nullptr;
        if (alpha >= 255) return m_skin.get();
        if (m_alphaSkin && m_alphaSkinValue == alpha) return m_alphaSkin.get();
        const int w = static_cast<int>(m_skin->GetWidth());
        const int h = static_cast<int>(m_skin->GetHeight());
        if (w <= 0 || h <= 0) return m_skin.get();
        auto scaled = std::make_unique<Bitmap>(w, h, PixelFormat32bppPARGB);
        Rect rect(0, 0, w, h);
        BitmapData src{}, dst{};
        if (m_skin->LockBits(&rect, ImageLockModeRead, PixelFormat32bppPARGB, &src) != Ok) return m_skin.get();
        if (scaled->LockBits(&rect, ImageLockModeWrite, PixelFormat32bppPARGB, &dst) != Ok) {
            m_skin->UnlockBits(&src);
            return m_skin.get();
        }
        const uint32_t factor = static_cast<uint32_t>(std::clamp(alpha, 0, 255));
        for (int y = 0; y < h; ++y) {
            const auto* inRow = reinterpret_cast<const uint8_t*>(src.Scan0) + static_cast<ptrdiff_t>(y) * src.Stride;
            auto* outRow = reinterpret_cast<uint8_t*>(dst.Scan0) + static_cast<ptrdiff_t>(y) * dst.Stride;
            for (int x = 0; x < w * 4; ++x) {
                outRow[x] = static_cast<uint8_t>((static_cast<uint32_t>(inRow[x]) * factor + 127u) / 255u);
            }
        }
        scaled->UnlockBits(&dst);
        m_skin->UnlockBits(&src);
        m_alphaSkin = std::move(scaled);
        m_alphaSkinValue = alpha;
        return m_alphaSkin.get();
    }

    // Base color and skin, before the window alpha is applied.
    void Window::PaintSkin(Graphics& g, Bitmap* skinBitmap, bool fastQuality) {
        const auto saved = g.Save();
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        const Rect whole(0, 0, skinBitmap ? int(skinBitmap->GetWidth()) : 0,
                         skinBitmap ? int(skinBitmap->GetHeight()) : 0);
        if (m_cornerRadius == 1) {
            // A bare popup surface: no base fill and no frame inset.
            if (skinBitmap && m_skinMode == SkinBackgroundMode::NineGrid)
                DrawNineGrid(g, skinBitmap, whole, {0, 0, m_width, m_height}, m_skinMargins.left, m_skinMargins.top,
                             m_skinMargins.right, m_skinMargins.bottom);
            else if (skinBitmap && m_skinMode == SkinBackgroundMode::Cover)
                DrawCover(g, *skinBitmap, RectF(0, 0, (REAL) m_width, (REAL) m_height), fastQuality);
            else if (skinBitmap)
                g.DrawImage(skinBitmap, 0, 0);
            g.Restore(saved);
            return;
        }
        ClipToFrame(g, m_width, m_height, m_cornerRadius);
        const RectF content(5, 5, float(m_width - 10), float(m_height - 10));
        const bool directAlphaSkin =
                skinBitmap && (m_skinMode == SkinBackgroundMode::Cover || m_skinMode == SkinBackgroundMode::Stretch);
        if (!directAlphaSkin) {
            // Without a skin the base color carries the window alpha itself.
            SolidBrush base{Color(ToArgb(m_baseColor, skinBitmap ? 255 : uint8_t(m_windowAlpha)))};
            g.FillRectangle(&base, content);
        }
        if (skinBitmap) {
            switch (m_skinMode) {
                case SkinBackgroundMode::Stretch: {
                    ImageAttributes attributes;
                    attributes.SetWrapMode(WrapModeTileFlipXY);
                    g.SetInterpolationMode(fastQuality ? InterpolationModeLowQuality : InterpolationModeBilinear);
                    g.DrawImage(skinBitmap, content, 0.f, 0.f, float(whole.Width), float(whole.Height), UnitPixel,
                                &attributes);
                    break;
                }
                case SkinBackgroundMode::Cover: DrawCover(g, *skinBitmap, content, fastQuality); break;
                case SkinBackgroundMode::Tile: {
                    TextureBrush brush(skinBitmap, WrapModeTile);
                    brush.TranslateTransform(5, 5);
                    g.FillRectangle(&brush, content);
                    break;
                }
                case SkinBackgroundMode::NineGrid:
                    DrawNineGrid(g, skinBitmap, whole, Rect(5, 5, m_width - 10, m_height - 10), m_skinMargins.left,
                                 m_skinMargins.top, m_skinMargins.right, m_skinMargins.bottom);
                    break;
                case SkinBackgroundMode::EdgeFade: {
                    // Natural size at the top left; the bottom and right edges fade into the base color.
                    const RectF natural(5, 5, float(whole.Width), float(whole.Height));
                    g.DrawImage(skinBitmap, natural);
                    DrawEdgeFade(g, RectF(0, 0, natural.Width, natural.Height), m_baseColor, 100, 6, false, false, true,
                                 true);
                    break;
                }
                case SkinBackgroundMode::BaseColorOnly: break;
            }
        }
        g.Restore(saved);
    }

    // Skin, icon, frame, shadow and title: everything under the widgets.
    void Window::PaintScene(Graphics& g, bool includeForeground) {
        g.Clear(Color(0));
        const bool framed = m_cornerRadius != 1;
        const bool fastQuality = m_inSizeMove;
        g.SetSmoothingMode(fastQuality ? SmoothingModeHighSpeed : SmoothingModeAntiAlias);
        const bool singlePassAlpha =
                m_skin && (m_skinMode == SkinBackgroundMode::Cover || m_skinMode == SkinBackgroundMode::Stretch);
        if (m_windowAlpha < 255 && framed && m_skin && !singlePassAlpha) {
            // Composite modes that mix baseColor + skin (EdgeFade/Tile/NineGrid) fade via a layer.
            Bitmap layer(PhysicalWidth(), PhysicalHeight(), PixelFormat32bppPARGB);
            {
                Graphics lg(&layer);
                lg.Clear(Color(0));
                if (m_scale != 1) {
                    lg.ScaleTransform(m_scale, m_scale);
                    lg.SetInterpolationMode(fastQuality ? InterpolationModeLowQuality : InterpolationModeBilinear);
                }
                PaintSkin(lg, m_skin.get(), fastQuality);
            }
            ColorMatrix matrix{};
            for (int i = 0; i < 5; ++i)
                matrix.m[i][i] = 1;
            matrix.m[3][3] = m_windowAlpha / 255.f;
            ImageAttributes attributes;
            attributes.SetColorMatrix(&matrix);
            g.DrawImage(&layer, RectF(0, 0, float(m_width), float(m_height)), 0, 0, float(PhysicalWidth()),
                        float(PhysicalHeight()), UnitPixel, &attributes);
        } else {
            Bitmap* skinBitmap =
                    (m_windowAlpha < 255 && framed && singlePassAlpha) ? ResolveSkinBitmap(m_windowAlpha) : m_skin.get();
            PaintSkin(g, skinBitmap, fastQuality);
        }
        const auto frame = g.Save();
        if (framed) ClipToFrame(g, m_width, m_height, m_cornerRadius);
        if (framed && (m_captionMask & CaptionButtonMask::Icon) && m_icon) {
            // GDI draws the icon straight onto the premultiplied DIB.
            g.Flush(FlushIntentionSync);
            DrawIconEx(m_scene.GetDC(), ToPhysical(11), ToPhysical(11), m_icon, ToPhysical(16), ToPhysical(16), 0,
                       nullptr, DI_NORMAL);
            GdiFlush();
        }
        PaintClientBackground(g);
        if (framed) {
            DrawRoundedRect(g, RectF(6, 6, float(m_width - 12), float(m_height - 12)), m_cornerRadius ? 7.f : 0.f,
                            0x66000000);
            DrawRoundedRect(g, RectF(7, 7, float(m_width - 14), float(m_height - 14)), m_cornerRadius ? 6.f : 0.f,
                            0x66FFFFFF);
        }
        g.Restore(frame);
        if (m_windowAlpha < 255 && framed) {
            const auto shadow = g.Save();
            g.SetSmoothingMode(fastQuality ? SmoothingModeHighSpeed : SmoothingModeAntiAlias);
            PaintShadow(g, m_width, m_height, m_cornerRadius != 0);
            g.Restore(shadow);
        }
        if ((m_captionMask & CaptionButtonMask::Title) && !m_title.empty()) {
            // Flush so ContrastTextColor can sample m_scene directly without copying millions of pixels.
            g.Flush(FlushIntentionSync);
            PaintTitle(g);
        }
        if (includeForeground) PaintClientForeground(g);
    }

    void Window::PaintTitle(Graphics& g) {
        if (!(m_captionMask & CaptionButtonMask::Title) || m_title.empty()) return;
        const int x = (m_captionMask & CaptionButtonMask::Icon) ? 29 : 11;
        const int right = m_captionButtons.empty() ? m_width - 5 : m_captionButtons.back()->GetX();
        const RectF rect(float(x), 11, float(std::max(0, right - x)), 18);
        const ARGB color = ContrastTextColor(rect, 0xFAFFFFFF);
        DrawGlowText(g, m_title, DefaultFontFamily(), 12, FontStyleRegular, rect, color, GlowColorFor(color));
    }

    // Samples nine points of the background under rect directly from m_scene.
    ARGB Window::ContrastTextColor(const RectF& rect, ARGB color) const {
        int dark = 0;
        const int width = m_scene.Width(), height = m_scene.Height();
        if (width > 0 && height > 0 && m_scene.GetBitmap() && m_scene.Stride() >= width) {
            for (double fy : {0.2, 0.5, 0.8})
                for (double fx : {0.2, 0.5, 0.8}) {
                    const int x = ToPhysical(float(static_cast<int>(rect.X + rect.Width * fx)));
                    const int y = ToPhysical(float(static_cast<int>(rect.Y + rect.Height * fy)));
                    if (x >= 0 && y >= 0 && x < width && y < height && IsDark(Unpremultiply(m_scene.PixelAt(x, y))))
                        ++dark;
                }
        }
        return ToArgb(dark > 4 ? 0xFFFFFF : 0, static_cast<uint8_t>(color >> 24));
    }

    void Window::RequestFrame() {
        m_frameDirty = true;
        if (m_hwnd) InvalidateRect(m_hwnd, nullptr, FALSE);
    }

    void Window::RenderFrame(bool includeWidgets, bool present) {
        if (m_rendering) return;
        // During a window effect the captured image is shown; nothing is drawn live.
        if (m_animator.IsActive()) {
            if (present) Present();
            return;
        }
        if (!m_canvas.Resize(PhysicalWidth(), PhysicalHeight())) return;
        m_rendering = true;
        if (m_sceneDirty || m_scene.Width() != m_canvas.Width() || m_scene.Height() != m_canvas.Height() ||
            m_sceneHasForeground != includeWidgets) {
            m_sceneDirty = false;
            if (m_scene.Resize(m_canvas.Width(), m_canvas.Height())) {
                Graphics g(m_scene.GetBitmap());
                if (m_scale != 1) {
                    g.ScaleTransform(m_scale, m_scale);
                    g.SetInterpolationMode(m_inSizeMove ? InterpolationModeLowQuality
                                                        : InterpolationModeHighQualityBicubic);
                }
                PaintScene(g, includeWidgets);
                g.Flush(FlushIntentionSync);
            }
            m_sceneHasForeground = includeWidgets;
        }
        m_frameDirty = false; // widgets may invalidate themselves again while painting
        m_canvas.CopyFrom(m_scene);
        const RECT all{0, 0, m_canvas.Width(), m_canvas.Height()};
        m_chrome->Composite(m_canvas.GetDC(), m_scale, {0, 0}, all);
        if (includeWidgets) m_root->Composite(m_canvas.GetDC(), m_scale, {0, 0}, all);
        if (present)
            Present();
        else
            GdiFlush();
        m_rendering = false;
    }

    void Window::Present() {
        if (m_animator.IsOpeningPrepared()) {
            PresentSurface(m_animator.Presentation());
            return;
        }
        const Surface* source = &m_canvas;
        if (m_animator.IsActive()) {
            if (m_aeroEnabled && m_cornerRadius != 1)
                if (const auto region = m_animator.PendingBlurRegion(PhysicalWidth(), PhysicalHeight(), m_scale))
                    ApplyBlurBehind(true, *region, ToPhysical(6));
            if (const auto* composed = m_animator.Compose(PhysicalWidth(), PhysicalHeight(), m_scale))
                source = composed;
        }
        PresentSurface(*source);
    }

    void Window::PresentSurface(const Surface& surface, const POINT* destination) {
        GdiFlush();
        if (!m_hwnd) return;
        // A null destination keeps the position; no screen DC is needed per frame.
        POINT origin{};
        POINT dst = destination ? *destination : POINT{};
        SIZE size{surface.Width(), surface.Height()};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        struct Guard {
            bool& flag;
            bool prev;
            explicit Guard(bool& f) : flag(f), prev(f) { flag = true; }
            ~Guard() { flag = prev; }
        } guard(m_presentingResize);
        UpdateLayeredWindow(m_hwnd, nullptr, destination ? &dst : nullptr, &size, surface.GetDC(), &origin, 0, &blend,
                            ULW_ALPHA);
    }

    std::unique_ptr<Bitmap> Window::RenderToBitmap() {
        RenderFrame();
        return m_canvas.GetBitmap() ? CopyBitmap(*m_canvas.GetBitmap()) : nullptr;
    }

    std::unique_ptr<Bitmap> Window::RenderPresentationToBitmap() {
        RenderFrame();
        auto* bitmap = m_animator.IsActive() ? m_animator.Presentation().GetBitmap() : m_canvas.GetBitmap();
        return bitmap ? CopyBitmap(*bitmap) : nullptr;
    }

} // namespace exui
