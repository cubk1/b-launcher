#include "ui/exui/Resources.h"
#include <d2d1.h>
#include <dwrite.h>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace exui {
    using namespace Gdiplus;

    Surface::~Surface() {
        Reset();
    }
    void Surface::Reset() {
        m_bitmap.reset();
        if (m_dc && m_previous) SelectObject(m_dc, m_previous);
        if (m_dib) DeleteObject(m_dib);
        if (m_dc) DeleteDC(m_dc);
        m_dc = nullptr;
        m_dib = nullptr;
        m_previous = nullptr;
        m_bits = nullptr;
        m_width = m_height = 0;
        m_allocWidth = m_allocHeight = 0;
    }
    bool Surface::Resize(int width, int height) {
        if (width == m_width && height == m_height && m_bitmap) return true;
        if (width <= 0 || height <= 0 || width > (std::numeric_limits<int>::max)() / 4) {
            Reset();
            return false;
        }
        const bool fits = m_dib && m_bits && width <= m_allocWidth && height <= m_allocHeight;
        const bool shrink = fits && m_allocWidth > 256 && m_allocHeight > 256 &&
                (static_cast<int64_t>(width) * height * 4 < static_cast<int64_t>(m_allocWidth) * m_allocHeight);
        if (fits && !shrink) {
            m_width = width;
            m_height = height;
            m_bitmap = std::make_unique<Bitmap>(width, height, m_allocWidth * 4, PixelFormat32bppPARGB,
                                                reinterpret_cast<BYTE*>(m_bits));
            if (m_bitmap->GetLastStatus() != Ok) {
                Reset();
                return false;
            }
            return true;
        }
        Reset();
        auto bucket = [](int v) {
            const int step = v >= 128 ? 128 : 32;
            const int rounded = ((v + step - 1) / step) * step;
            return rounded > 0 ? rounded : v;
        };
        const int allocW = std::min(bucket(width), (std::numeric_limits<int>::max)() / 4);
        const int allocH = bucket(height);
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = allocW;
        info.bmiHeader.biHeight = -allocH;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        m_dc = CreateCompatibleDC(nullptr);
        if (!m_dc) return false;
        m_dib = CreateDIBSection(m_dc, &info, DIB_RGB_COLORS, reinterpret_cast<void**>(&m_bits), nullptr, 0);
        if (!m_dib || !m_bits) {
            Reset();
            return false;
        }
        m_previous = SelectObject(m_dc, m_dib);
        if (!m_previous || m_previous == HGDI_ERROR) {
            m_previous = nullptr;
            Reset();
            return false;
        }
        m_width = width;
        m_height = height;
        m_allocWidth = allocW;
        m_allocHeight = allocH;
        m_bitmap = std::make_unique<Bitmap>(width, height, allocW * 4, PixelFormat32bppPARGB,
                                            reinterpret_cast<BYTE*>(m_bits));
        if (m_bitmap->GetLastStatus() != Ok) {
            Reset();
            return false;
        }
        return true;
    }
    std::span<std::uint32_t> Surface::Pixels() noexcept {
        return {m_bits, static_cast<size_t>(m_allocWidth) * m_height};
    }
    std::span<const std::uint32_t> Surface::Pixels() const noexcept {
        return {m_bits, static_cast<size_t>(m_allocWidth) * m_height};
    }
    bool Surface::CopyFrom(const Surface& other) {
        if (this == &other) return m_bitmap != nullptr;
        if (!other.GetBitmap() || !Resize(other.Width(), other.Height())) return false;
        GdiFlush();
        if (m_allocWidth == other.m_allocWidth) {
            std::memcpy(m_bits, other.m_bits,
                        static_cast<size_t>(m_allocWidth) * m_height * sizeof(std::uint32_t));
        } else {
            const size_t rowBytes = static_cast<size_t>(m_width) * sizeof(std::uint32_t);
            for (int y = 0; y < m_height; ++y) {
                std::memcpy(m_bits + static_cast<size_t>(y) * m_allocWidth,
                            other.m_bits + static_cast<size_t>(y) * other.m_allocWidth, rowBytes);
            }
        }
        return true;
    }
    void DrawWithOpacity(Graphics& g, Bitmap& bitmap, const Rect& destination, uint8_t opacity) {
        if (!opacity) return;
        ColorMatrix matrix{};
        for (int i = 0; i < 5; ++i)
            matrix.m[i][i] = 1;
        matrix.m[3][3] = opacity / 255.f;
        ImageAttributes attributes;
        attributes.SetColorMatrix(&matrix);
        g.DrawImage(&bitmap, destination, 0, 0, bitmap.GetWidth(), bitmap.GetHeight(), UnitPixel, &attributes);
    }

    std::unique_ptr<Bitmap> DecodeImage(std::span<const uint8_t> bytes) {
        if (bytes.empty()) return nullptr;
        const auto& complete = bytes;
        HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, complete.size());
        if (!memory) return nullptr;
        void* data = GlobalLock(memory);
        if (!data) {
            GlobalFree(memory);
            return nullptr;
        }
        std::memcpy(data, complete.data(), complete.size());
        GlobalUnlock(memory);
        IStream* stream = nullptr;
        if (FAILED(CreateStreamOnHGlobal(memory, TRUE, &stream))) {
            GlobalFree(memory);
            return nullptr;
        }
        std::unique_ptr<Bitmap> decoded(Bitmap::FromStream(stream));
        std::unique_ptr<Bitmap> result;
        if (decoded && decoded->GetLastStatus() == Ok) result = CopyBitmap(*decoded);
        decoded.reset();
        stream->Release();
        return result && result->GetLastStatus() == Ok ? std::move(result) : nullptr;
    }

    std::unique_ptr<Bitmap> CopyBitmap(Bitmap& source) {
        const int w = static_cast<int>(source.GetWidth()), h = static_cast<int>(source.GetHeight());
        if (w <= 0 || h <= 0) return {};
        auto copy = std::make_unique<Bitmap>(w, h, PixelFormat32bppPARGB);
        Rect rect(0, 0, w, h);
        BitmapData input{}, output{};
        if (source.LockBits(&rect, ImageLockModeRead, PixelFormat32bppPARGB, &input) != Ok) return {};
        if (copy->LockBits(&rect, ImageLockModeWrite, PixelFormat32bppPARGB, &output) != Ok) {
            source.UnlockBits(&input);
            return {};
        }
        for (int y = 0; y < h; ++y)
            std::memcpy(static_cast<BYTE*>(output.Scan0) + static_cast<ptrdiff_t>(y) * output.Stride,
                        static_cast<const BYTE*>(input.Scan0) + static_cast<ptrdiff_t>(y) * input.Stride,
                        static_cast<size_t>(w) * 4);
        copy->UnlockBits(&output);
        source.UnlockBits(&input);
        if (source.GetHorizontalResolution() > 0 && source.GetVerticalResolution() > 0)
            copy->SetResolution(source.GetHorizontalResolution(), source.GetVerticalResolution());
        return copy;
    }

    std::unique_ptr<Bitmap> BitmapFromRgba(int width, int height, std::span<const uint8_t> rgba) {
        if (width <= 0 || height <= 0 || rgba.size() < (size_t) width * height * 4) return nullptr;
        auto bitmap = std::make_unique<Bitmap>(width, height, PixelFormat32bppARGB);
        Rect all(0, 0, width, height);
        BitmapData data{};
        if (bitmap->LockBits(&all, ImageLockModeWrite, PixelFormat32bppARGB, &data) != Ok) return nullptr;
        for (int y = 0; y < height; y++) {
            auto* row = (uint8_t*) data.Scan0 + (ptrdiff_t) y * data.Stride;
            for (int x = 0; x < width; x++) {
                const uint8_t* p = &rgba[((size_t) y * width + x) * 4];
                row[x * 4] = p[2];
                row[x * 4 + 1] = p[1];
                row[x * 4 + 2] = p[0];
                row[x * 4 + 3] = p[3];
            }
        }
        bitmap->UnlockBits(&data);
        return bitmap;
    }

    RectF Adjust(RectF r, float dx, float dy, float dw, float dh) {
        return {r.X + dx, r.Y + dy, r.Width + dw, r.Height + dh};
    }
    void RoundedRectPath(GraphicsPath& path, const RectF& r, float d) {
        path.Reset();
        if (r.Width <= 0 || r.Height <= 0) return;
        if (d <= 0) {
            path.AddRectangle(RectF(r.X, r.Y, r.Width - 1, r.Height - 1));
            return;
        }
        const float right = r.X + r.Width - d - 1, bottom = r.Y + r.Height - d - 1;
        path.AddArc(r.X, r.Y, d, d, 180, 90);
        path.AddArc(right, r.Y, d, d, 270, 90);
        path.AddArc(right, bottom, d, d, 0, 90);
        path.AddArc(r.X, bottom, d, d, 90, 90);
        path.CloseFigure();
    }
    void DrawRoundedRect(Graphics& g, const RectF& r, float d, ARGB color, float width) {
        GraphicsPath path;
        RoundedRectPath(path, r, d);
        Pen pen(Color(color), width);
        g.DrawPath(&pen, &path);
    }
    void FillRoundedRect(Graphics& g, const RectF& r, float d, ARGB color) {
        GraphicsPath path;
        RoundedRectPath(path, r, d);
        SolidBrush brush{Color(color)};
        g.FillPath(&brush, &path);
    }
    void FillGradient(Graphics& g, const RectF& r, ARGB start, ARGB end, LinearGradientMode mode) {
        if (r.Width <= 1 || r.Height <= 1) return;
        LinearGradientBrush brush(r, Color(start), Color(end), mode);
        brush.SetWrapMode(WrapModeTileFlipXY);
        g.FillRectangle(&brush, RectF(r.X, r.Y, r.Width - 1, r.Height - 1));
    }
    void FillGradientRoundedRect(Graphics& g, const RectF& r, float d, const PointF& p1, const PointF& p2, ARGB start,
                                 ARGB end) {
        if (r.Width <= 1 || r.Height <= 1 || (p1.X == p2.X && p1.Y == p2.Y)) return;
        LinearGradientBrush brush(p1, p2, Color(start), Color(end));
        brush.SetWrapMode(WrapModeTileFlipXY);
        if (d > 0) {
            GraphicsPath path;
            RoundedRectPath(path, r, d);
            g.FillPath(&brush, &path);
        } else {
            g.FillRectangle(&brush, RectF(r.X, r.Y, r.Width - 1, r.Height - 1));
        }
    }
    void DrawBorder(Graphics& g, const RectF& r, ARGB mode, ARGB color, float width) {
        if (!mode || r.Width <= 0 || r.Height <= 0) return;
        const float x = r.X, y = r.Y, right = x + r.Width - 1, bottom = y + r.Height - 1;
        if (mode == 1 || mode == 2) {
            Pen top(Color(mode == 1 ? 0xA0000000U : 0xF5FFFFFFU), mode == 1 ? width : width / 2);
            Pen lower(Color(mode == 1 ? 0xF5FFFFFFU : 0xA8000000U), mode == 1 ? width / 2 : width);
            g.DrawLine(&top, x, y, right - (mode == 2 ? 1 : 0), y);
            g.DrawLine(&top, x, y, x, bottom - (mode == 2 ? 1 : 0));
            g.DrawLine(&lower, x, bottom, right, bottom);
            g.DrawLine(&lower, right, y, right, bottom - 1);
        } else {
            // Without a color, solid lines are gray and dashed (focus) lines translucent black.
            Pen pen(Color(mode == 3 || mode == 4 ? (color ? color
                                                            : mode == 4 ? 0x78000000U
                                                                        : ToArgb(0x646464))
                                                 : mode),
                    width);
            if (mode == 4) pen.SetDashStyle(DashStyleDash);
            g.DrawRectangle(&pen, RectF(x, y, r.Width - 1, r.Height - 1));
        }
    }
    void DrawNineGrid(Graphics& g, Image* image, const Rect& src, const Rect& dst, int left, int top, int right,
                      int bottom) {
        if (!image || src.Width <= 0 || src.Height <= 0 || dst.Width <= 0 || dst.Height <= 0) return;
        // The corners keep their size even when the middle part would be negative.
        const int sx[]{src.X, src.X + left, src.GetRight() - right, src.GetRight()};
        const int sy[]{src.Y, src.Y + top, src.GetBottom() - bottom, src.GetBottom()};
        const int dx[]{dst.X, dst.X + left, dst.GetRight() - right, dst.GetRight()};
        const int dy[]{dst.Y, dst.Y + top, dst.GetBottom() - bottom, dst.GetBottom()};
        for (int y = 0; y < 3; ++y)
            for (int x = 0; x < 3; ++x) {
                g.DrawImage(image, Rect(dx[x], dy[y], dx[x + 1] - dx[x], dy[y + 1] - dy[y]), sx[x], sy[y],
                            sx[x + 1] - sx[x], sy[y + 1] - sy[y], UnitPixel);
            }
    }
    void DrawEdgeFade(Graphics& g, RectF r, COLORREF color, int extent, int inset, bool fadeTop, bool fadeLeft,
                      bool fadeBottom, bool fadeRight) {
        r.X += inset;
        r.Y += inset;
        const int w = static_cast<int>(double(r.Width) - extent <= 1e-7 ? r.Width / 2 : extent);
        const int h = static_cast<int>(double(r.Height) - extent <= 1e-7 ? r.Height / 2 : extent);
        const ARGB solid = ToArgb(color), transparent = ToArgb(color, 0);
        if (fadeTop) FillGradient(g, RectF(r.X - inset, r.Y - inset, r.Width, float(h)), solid, transparent);
        if (fadeLeft)
            FillGradient(g, RectF(r.X - inset, r.Y - inset, float(w), r.Height), solid, transparent,
                         LinearGradientModeHorizontal);
        if (fadeBottom) FillGradient(g, RectF(r.X, r.Y + r.Height - h, r.Width, float(h + 1)), transparent, solid);
        if (fadeRight)
            FillGradient(g, RectF(r.X + r.Width - w, r.Y, float(w + 1), r.Height), transparent, solid,
                         LinearGradientModeHorizontal);
    }
    namespace {
        template <class T>
        struct ComRef {
            T* ptr = nullptr;
            ComRef() = default;
            ~ComRef() {
                Reset();
            }
            ComRef(const ComRef&) = delete;
            ComRef& operator=(const ComRef&) = delete;
            ComRef(ComRef&& other) noexcept : ptr(std::exchange(other.ptr, nullptr)) {}
            ComRef& operator=(ComRef&& other) noexcept {
                if (this != &other) {
                    Reset();
                    ptr = std::exchange(other.ptr, nullptr);
                }
                return *this;
            }
            void Reset() noexcept {
                if (ptr) {
                    ptr->Release();
                    ptr = nullptr;
                }
            }
            T* Get() const noexcept {
                return ptr;
            }
            T** Put() noexcept {
                Reset();
                return &ptr;
            }
            T* operator->() const noexcept {
                return ptr;
            }
            explicit operator bool() const noexcept {
                return ptr != nullptr;
            }
        };

        struct DwFormatKey {
            std::wstring family;
            int sizeTenthsPx = 0;
            bool bold = false;
            bool italic = false;
            bool operator==(const DwFormatKey& other) const noexcept {
                return sizeTenthsPx == other.sizeTenthsPx && bold == other.bold && italic == other.italic &&
                        family == other.family;
            }
        };

        struct DwFormatEntry {
            DwFormatKey key;
            ComRef<IDWriteTextFormat> format;
            ComRef<IDWriteInlineObject> ellipsis;
        };

        bool IsSimSunFamily(std::wstring_view family) {
            return family == L"\u5b8b\u4f53" || family == L"SimSun" || family == L"\u65b0\u5b8b\u4f53" ||
                    family == L"NSimSun";
        }

        bool UseGdiClassicMode(const DwFormatKey& key) {
            return IsSimSunFamily(key.family) && !key.bold && !key.italic && key.sizeTenthsPx <= 165;
        }

        const wchar_t* LocaleForFont(std::wstring_view family) {
            if (family.find(L"JhengHei") != std::wstring_view::npos ||
                family.find(L"MingLiU") != std::wstring_view::npos) {
                return L"zh-HK";
            }
            if (family == L"\u5b8b\u4f53" || family == L"\u5fae\u8f6f\u96c5\u9ed1" ||
                family.find(L"SimSun") != std::wstring_view::npos ||
                family.find(L"YaHei") != std::wstring_view::npos) {
                return L"zh-CN";
            }
            return L"en-US";
        }

        // DirectWrite + Direct2D grayscale renderer for premultiplied PARGB surfaces.
        // Holds no GDI+ objects; explicitly released via ShutdownTextRenderer().
        class CrispTextCache {
        public:
            ~CrispTextCache() {
                Shutdown();
            }

            bool EnsureInitialized() {
                if (dwFactory && d2dFactory) return true;
                if (initFailed) return false;
                if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                               reinterpret_cast<IUnknown**>(dwFactory.Put())))) {
                    initFailed = true;
                    return false;
                }
                if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2dFactory.Put()))) {
                    dwFactory.Reset();
                    initFailed = true;
                    return false;
                }
                ComRef<IDWriteRenderingParams> baseParams;
                if (SUCCEEDED(dwFactory->CreateRenderingParams(baseParams.Put()))) {
                    const float gamma = std::clamp(baseParams->GetGamma(), 1.7f, 2.0f);
                    const float contrast = std::max(0.5f, baseParams->GetEnhancedContrast());
                    dwFactory->CreateCustomRenderingParams(gamma, contrast, 0.0f, baseParams->GetPixelGeometry(),
                                                           DWRITE_RENDERING_MODE_DEFAULT, renderingParams.Put());
                    dwFactory->CreateCustomRenderingParams(gamma, contrast, 0.0f, baseParams->GetPixelGeometry(),
                                                           DWRITE_RENDERING_MODE_GDI_CLASSIC,
                                                           gdiClassicParams.Put());
                }
                return true;
            }

            bool EnsureTarget() {
                if (!EnsureInitialized()) return false;
                if (rt && brush) return true;
                rt.Reset();
                brush.Reset();
                const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
                        D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.f, 96.f);
                if (FAILED(d2dFactory->CreateDCRenderTarget(&props, rt.Put()))) return false;
                rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
                if (renderingParams) rt->SetTextRenderingParams(renderingParams.Get());
                rtUsingClassic = false;
                if (FAILED(rt->CreateSolidColorBrush(D2D1::ColorF(0.f, 0.f, 0.f, 1.f), brush.Put()))) {
                    rt.Reset();
                    return false;
                }
                return true;
            }

            void InvalidateTarget() {
                brush.Reset();
                rt.Reset();
            }

            DwFormatEntry* GetFormat(const Font& font, float scaleY) {
                if (!EnsureInitialized()) return nullptr;
                FontFamily family;
                WCHAR face[LF_FACESIZE] = {};
                if (font.GetFamily(&family) != Ok || family.GetFamilyName(face) != Ok || face[0] == L'\0') {
                    wcsncpy_s(face, DefaultFontFamily().c_str(), _TRUNCATE);
                }
                float size = font.GetSize();
                if (font.GetUnit() == UnitPoint) size = size * 96.f / 72.f;
                const float physPx = std::max(1.f, size * scaleY);
                const int sizeTenths = std::max(10, static_cast<int>(std::lround(physPx * 10.f)));
                const int style = font.GetStyle();
                DwFormatKey key{face, sizeTenths, (style & FontStyleBold) != 0, (style & FontStyleItalic) != 0};
                for (size_t i = 0; i < formats.size(); ++i) {
                    if (formats[i].key == key) {
                        if (i > 0) std::swap(formats[0], formats[i]);
                        return &formats[0];
                    }
                }
                DwFormatEntry entry;
                entry.key = std::move(key);
                const DWRITE_FONT_WEIGHT weight = entry.key.bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL;
                const DWRITE_FONT_STYLE dwStyle =
                        entry.key.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL;
                if (FAILED(dwFactory->CreateTextFormat(entry.key.family.c_str(), nullptr, weight, dwStyle,
                                                       DWRITE_FONT_STRETCH_NORMAL, entry.key.sizeTenthsPx / 10.f,
                                                       LocaleForFont(entry.key.family), entry.format.Put()))) {
                    return nullptr;
                }
                dwFactory->CreateEllipsisTrimmingSign(entry.format.Get(), entry.ellipsis.Put());
                constexpr size_t kMaxFormats = 48;
                if (formats.size() >= kMaxFormats) formats.pop_back();
                formats.insert(formats.begin(), std::move(entry));
                return &formats[0];
            }

            bool EnsureScratch(int w, int h) {
                if (w <= 0 || h <= 0) return false;
                if (scratchDc && scratchDib && scratchBits && w <= allocW && h <= allocH) return true;
                const int nextW = std::max(allocW, ((w + 63) / 64) * 64);
                const int nextH = std::max(allocH, ((h + 31) / 32) * 32);
                ResetScratch();
                BITMAPINFO info{};
                info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                info.bmiHeader.biWidth = nextW;
                info.bmiHeader.biHeight = -nextH;
                info.bmiHeader.biPlanes = 1;
                info.bmiHeader.biBitCount = 32;
                info.bmiHeader.biCompression = BI_RGB;
                scratchDc = CreateCompatibleDC(nullptr);
                if (!scratchDc) return false;
                scratchDib = CreateDIBSection(scratchDc, &info, DIB_RGB_COLORS, reinterpret_cast<void**>(&scratchBits),
                                              nullptr, 0);
                if (!scratchDib || !scratchBits) {
                    ResetScratch();
                    return false;
                }
                scratchOldBmp = SelectObject(scratchDc, scratchDib);
                if (!scratchOldBmp || scratchOldBmp == HGDI_ERROR) {
                    scratchOldBmp = nullptr;
                    ResetScratch();
                    return false;
                }
                allocW = nextW;
                allocH = nextH;
                return true;
            }

            void Shutdown() {
                formats.clear();
                brush.Reset();
                rt.Reset();
                gdiClassicParams.Reset();
                renderingParams.Reset();
                d2dFactory.Reset();
                dwFactory.Reset();
                ResetScratch();
                initFailed = false;
            }

            ComRef<IDWriteFactory> dwFactory;
            ComRef<ID2D1Factory> d2dFactory;
            ComRef<IDWriteRenderingParams> renderingParams;
            ComRef<IDWriteRenderingParams> gdiClassicParams;
            ComRef<ID2D1DCRenderTarget> rt;
            ComRef<ID2D1SolidColorBrush> brush;
            bool rtUsingClassic = false;
            HDC scratchDc = nullptr;
            uint32_t* scratchBits = nullptr;
            int allocW = 0, allocH = 0;

        private:
            void ResetScratch() {
                if (scratchDc && scratchOldBmp) SelectObject(scratchDc, scratchOldBmp);
                if (scratchDib) DeleteObject(scratchDib);
                if (scratchDc) DeleteDC(scratchDc);
                scratchDc = nullptr;
                scratchDib = nullptr;
                scratchOldBmp = nullptr;
                scratchBits = nullptr;
                allocW = allocH = 0;
            }

            HBITMAP scratchDib = nullptr;
            HGDIOBJ scratchOldBmp = nullptr;
            std::vector<DwFormatEntry> formats;
            bool initFailed = false;
        };

        CrispTextCache& TextCache() {
            static CrispTextCache cache;
            return cache;
        }

        bool ExtractAxisAlignedTransform(const Graphics& g, float& scaleX, float& scaleY, float& tx, float& ty) {
            Matrix matrix;
            if (g.GetTransform(&matrix) != Ok) {
                scaleX = scaleY = 1.f;
                tx = ty = 0.f;
                return true;
            }
            REAL m[6] = {1.f, 0.f, 0.f, 1.f, 0.f, 0.f};
            matrix.GetElements(m);
            if (std::fabs(m[1]) > 1e-4f || std::fabs(m[2]) > 1e-4f || m[0] <= 0.f || m[3] <= 0.f) return false;
            scaleX = m[0];
            scaleY = m[3];
            tx = m[4];
            ty = m[5];
            return true;
        }

        // Strips '&' hotkey prefixes when requested and records the mnemonic index to underline.
        std::wstring_view PrepareDisplayText(std::wstring_view raw, const StringFormat& format, std::wstring& storage,
                                             std::optional<UINT32>& mnemonicIndex) {
            mnemonicIndex.reset();
            const HotkeyPrefix mode = format.GetHotkeyPrefix();
            if (mode == HotkeyPrefixNone || raw.find(L'&') == std::wstring_view::npos) return raw;
            storage.clear();
            storage.reserve(raw.size());
            for (size_t i = 0; i < raw.size(); ++i) {
                if (raw[i] == L'&' && i + 1 < raw.size()) {
                    ++i;
                    if (raw[i] == L'&') {
                        storage.push_back(L'&');
                    } else {
                        if (mode == HotkeyPrefixShow) mnemonicIndex = static_cast<UINT32>(storage.size());
                        storage.push_back(raw[i]);
                    }
                } else {
                    storage.push_back(raw[i]);
                }
            }
            return storage;
        }

        ComRef<IDWriteTextLayout> BuildTextLayout(CrispTextCache& cache, DwFormatEntry& entry,
                                                  std::wstring_view text, const Font& font, const StringFormat& format,
                                                  float maxWidth, float maxHeight,
                                                  std::optional<UINT32> mnemonicIndex) {
            ComRef<IDWriteTextLayout> layout;
            const HRESULT hr = UseGdiClassicMode(entry.key)
                    ? cache.dwFactory->CreateGdiCompatibleTextLayout(
                              text.data(), static_cast<UINT32>(text.size()), entry.format.Get(), maxWidth, maxHeight,
                              1.0f, nullptr, FALSE, layout.Put())
                    : cache.dwFactory->CreateTextLayout(text.data(), static_cast<UINT32>(text.size()),
                                                        entry.format.Get(), maxWidth, maxHeight, layout.Put());
            if (FAILED(hr)) {
                return layout;
            }
            const int fmtFlags = format.GetFormatFlags();
            const bool noWrap = (fmtFlags & StringFormatFlagsNoWrap) != 0;
            layout->SetWordWrapping(noWrap ? DWRITE_WORD_WRAPPING_NO_WRAP : DWRITE_WORD_WRAPPING_WRAP);
            switch (format.GetAlignment()) {
                case StringAlignmentCenter: layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER); break;
                case StringAlignmentFar: layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING); break;
                default: layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING); break;
            }
            switch (format.GetLineAlignment()) {
                case StringAlignmentCenter: layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER); break;
                case StringAlignmentFar: layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_FAR); break;
                default: layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR); break;
            }
            DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_NONE, 0, 0};
            IDWriteInlineObject* trimSign = nullptr;
            switch (format.GetTrimming()) {
                case StringTrimmingEllipsisCharacter:
                    trim.granularity = DWRITE_TRIMMING_GRANULARITY_CHARACTER;
                    trimSign = entry.ellipsis.Get();
                    break;
                case StringTrimmingEllipsisWord:
                    trim.granularity = DWRITE_TRIMMING_GRANULARITY_WORD;
                    trimSign = entry.ellipsis.Get();
                    break;
                case StringTrimmingEllipsisPath:
                    trim.granularity = DWRITE_TRIMMING_GRANULARITY_CHARACTER;
                    trim.delimiter = L'\\';
                    trim.delimiterCount = 1;
                    trimSign = entry.ellipsis.Get();
                    break;
                default: break;
            }
            layout->SetTrimming(&trim, trimSign);
            const DWRITE_TEXT_RANGE all{0, static_cast<UINT32>(text.size())};
            const int style = font.GetStyle();
            if (style & FontStyleUnderline) layout->SetUnderline(TRUE, all);
            if (style & FontStyleStrikeout) layout->SetStrikethrough(TRUE, all);
            if (mnemonicIndex && *mnemonicIndex < text.size()) {
                layout->SetUnderline(TRUE, {*mnemonicIndex, 1});
            }
            return layout;
        }
    } // namespace

    void ShutdownTextRenderer() {
        TextCache().Shutdown();
    }

    SizeF MeasureCrispText(Graphics& g, std::wstring_view text, const Font& font, const RectF& bounds,
                           const StringFormat& format) {
        if (text.empty()) return {};
        float scaleX = 1.f, scaleY = 1.f, tx = 0.f, ty = 0.f;
        if (!ExtractAxisAlignedTransform(g, scaleX, scaleY, tx, ty)) {
            RectF measured;
            if (g.MeasureString(text.data(), static_cast<INT>(text.size()), &font, bounds, &format, &measured) != Ok)
                return {};
            return {measured.Width, measured.Height};
        }
        auto& cache = TextCache();
        auto* entry = cache.GetFormat(font, scaleY);
        if (!entry) return {};
        std::wstring cleaned;
        std::optional<UINT32> mnemonic;
        const std::wstring_view display = PrepareDisplayText(text, format, cleaned, mnemonic);
        if (display.empty()) return {};
        const bool noWrap = (format.GetFormatFlags() & StringFormatFlagsNoWrap) != 0;
        const float maxW = (!noWrap && bounds.Width > 0.f && bounds.Width < 1e6f) ? bounds.Width * scaleX : 1e6f;
        auto layout = BuildTextLayout(cache, *entry, display, font, format, maxW, 1e6f, mnemonic);
        if (!layout) return {};
        DWRITE_TEXT_METRICS metrics{};
        if (FAILED(layout->GetMetrics(&metrics))) return {};
        const bool keepTrailing = (format.GetFormatFlags() & StringFormatFlagsMeasureTrailingSpaces) != 0;
        float w = keepTrailing ? metrics.widthIncludingTrailingWhitespace : metrics.width;
        if (w <= 0.f && metrics.widthIncludingTrailingWhitespace > 0.f) w = metrics.widthIncludingTrailingWhitespace;
        if ((font.GetStyle() & FontStyleItalic) != 0 && w > 0.f) {
            DWRITE_OVERHANG_METRICS overhang{};
            if (SUCCEEDED(layout->GetOverhangMetrics(&overhang)) && overhang.right > 0.f) {
                w += std::min(overhang.right, 6.f * scaleX);
            }
        }
        return {w / scaleX, metrics.height / scaleY};
    }

    std::vector<float> MeasureCrispCaretStops(Graphics& g, std::wstring_view line, const Font& font) {
        std::vector<float> stops(line.size() + 1, 0.f);
        if (line.empty()) return stops;
        float scaleX = 1.f, scaleY = 1.f, tx = 0.f, ty = 0.f;
        if (!ExtractAxisAlignedTransform(g, scaleX, scaleY, tx, ty)) scaleX = scaleY = 1.f;
        auto& cache = TextCache();
        auto* entry = cache.GetFormat(font, scaleY);
        if (!entry) return stops;
        StringFormat format(StringFormatFlagsNoWrap | StringFormatFlagsMeasureTrailingSpaces);
        format.SetTrimming(StringTrimmingNone);
        auto layout = BuildTextLayout(cache, *entry, line, font, format, 1e6f, 1e6f, std::nullopt);
        if (!layout) return stops;
        UINT32 count = 0;
        layout->GetClusterMetrics(nullptr, 0, &count);
        if (count == 0) return stops;
        std::vector<DWRITE_CLUSTER_METRICS> clusters(count);
        if (FAILED(layout->GetClusterMetrics(clusters.data(), count, &count))) return stops;
        float x = 0.f;
        size_t pos = 0;
        for (UINT32 i = 0; i < count && pos < line.size(); ++i) {
            x += clusters[i].width;
            const UINT16 len = std::max<UINT16>(1, clusters[i].length);
            for (UINT16 k = 0; k < len && pos < line.size(); ++k) {
                stops[pos + 1] = std::max(stops[pos], x / scaleX);
                ++pos;
            }
        }
        while (pos < line.size()) {
            stops[pos + 1] = stops[pos];
            ++pos;
        }
        return stops;
    }

    void DrawCrispText(Graphics& g, std::wstring_view text, const Font& font, const RectF& rect,
                       const StringFormat& format, ARGB textColor) {
        if (text.empty() || rect.Width <= 0.f || rect.Height <= 0.f || (textColor >> 24) == 0) return;
        float scaleX = 1.f, scaleY = 1.f, tx = 0.f, ty = 0.f;
        if (!ExtractAxisAlignedTransform(g, scaleX, scaleY, tx, ty)) {
            SolidBrush brush{Color(textColor)};
            g.DrawString(text.data(), static_cast<INT>(text.size()), &font, rect, &format, &brush);
            return;
        }
        auto& cache = TextCache();
        auto* entry = cache.GetFormat(font, scaleY);
        if (!entry || !cache.EnsureTarget()) {
            SolidBrush brush{Color(textColor)};
            g.DrawString(text.data(), static_cast<INT>(text.size()), &font, rect, &format, &brush);
            return;
        }

        std::wstring cleaned;
        std::optional<UINT32> mnemonic;
        const std::wstring_view display = PrepareDisplayText(text, format, cleaned, mnemonic);
        if (display.empty()) return;

        const int rx = static_cast<int>(std::floor(rect.X * scaleX + tx + 0.5f));
        const int ry = static_cast<int>(std::floor(rect.Y * scaleY + ty + 0.5f));
        const int rw = std::max(1, static_cast<int>(std::ceil(rect.Width * scaleX)));
        const int rh = std::max(1, static_cast<int>(std::ceil(rect.Height * scaleY)));

        const auto saved = g.Save();
        g.ResetTransform();
        RectF clipF;
        if (g.GetVisibleClipBounds(&clipF) != Ok || clipF.Width <= 0.f || clipF.Height <= 0.f) {
            g.Restore(saved);
            return;
        }
        const int cx0 = static_cast<int>(std::floor(clipF.X));
        const int cy0 = static_cast<int>(std::floor(clipF.Y));
        const int cx1 = static_cast<int>(std::ceil(clipF.GetRight()));
        const int cy1 = static_cast<int>(std::ceil(clipF.GetBottom()));

        const int fmtFlags = format.GetFormatFlags();
        const bool noClip = (fmtFlags & StringFormatFlagsNoClip) != 0;
        const bool italic = (font.GetStyle() & FontStyleItalic) != 0;
        const int italicPad = (italic && format.GetTrimming() == StringTrimmingNone)
                ? std::max(2, static_cast<int>(std::ceil(3.f * scaleX)))
                : 0;
        const int bx0 = std::max(cx0, noClip ? cx0 : rx - 2);
        const int by0 = std::max(cy0, noClip ? cy0 : ry - 2);
        const int bx1 = std::min(cx1, noClip ? cx1 : rx + rw + italicPad + 2);
        const int by1 = std::min(cy1, noClip ? cy1 : ry + rh + 2);
        const int bw = bx1 - bx0;
        const int bh = by1 - by0;
        if (bw <= 0 || bh <= 0) {
            g.Restore(saved);
            return;
        }
        if (bw > 4096 || bh > 4096 || !cache.EnsureScratch(bw, bh)) {
            g.Restore(saved);
            SolidBrush brush{Color(textColor)};
            g.DrawString(text.data(), static_cast<INT>(text.size()), &font, rect, &format, &brush);
            return;
        }

        const float layoutW = float(rw + (format.GetAlignment() == StringAlignmentNear ? italicPad : 0));
        auto layout = BuildTextLayout(cache, *entry, display, font, format, layoutW, float(rh), mnemonic);
        if (!layout) {
            g.Restore(saved);
            return;
        }

        RECT bindRc{0, 0, bw, bh};
        if (FAILED(cache.rt->BindDC(cache.scratchDc, &bindRc))) {
            cache.InvalidateTarget();
            g.Restore(saved);
            return;
        }
        const float a = static_cast<float>((textColor >> 24) & 0xFFu) / 255.f;
        const float r = static_cast<float>((textColor >> 16) & 0xFFu) / 255.f;
        const float gr = static_cast<float>((textColor >> 8) & 0xFFu) / 255.f;
        const float b = static_cast<float>(textColor & 0xFFu) / 255.f;
        cache.brush->SetColor(D2D1::ColorF(r, gr, b, a));

        const bool wantClassic = UseGdiClassicMode(entry->key);
        if (wantClassic != cache.rtUsingClassic) {
            auto& params = wantClassic ? cache.gdiClassicParams : cache.renderingParams;
            if (params) cache.rt->SetTextRenderingParams(params.Get());
            cache.rtUsingClassic = wantClassic;
        }
        cache.rt->BeginDraw();
        cache.rt->Clear(D2D1::ColorF(0.f, 0.f, 0.f, 0.f));
        const D2D1_DRAW_TEXT_OPTIONS opts = noClip ? D2D1_DRAW_TEXT_OPTIONS_NONE : D2D1_DRAW_TEXT_OPTIONS_CLIP;
        cache.rt->DrawTextLayout(D2D1::Point2F(float(rx - bx0), float(ry - by0)), layout.Get(), cache.brush.Get(),
                                 opts);
        const HRESULT hr = cache.rt->EndDraw();
        if (hr == D2DERR_RECREATE_TARGET) cache.InvalidateTarget();
        GdiFlush();
        if (FAILED(hr)) {
            g.Restore(saved);
            return;
        }

        Bitmap layer(bw, bh, cache.allocW * 4, PixelFormat32bppPARGB, reinterpret_cast<BYTE*>(cache.scratchBits));
        g.SetInterpolationMode(InterpolationModeNearestNeighbor);
        g.SetPixelOffsetMode(PixelOffsetModeDefault);
        g.DrawImage(&layer, Rect(bx0, by0, bw, bh), 0, 0, bw, bh, UnitPixel);
        g.Restore(saved);
    }

    void DrawGlowText(Graphics& g, std::wstring_view text, const Font& font, const RectF& r, const StringFormat& format,
                      ARGB foreground, ARGB glow, float scale) {
        if (text.empty() || r.Width <= 0 || r.Height <= 0) return;
        if (!glow) {
            DrawCrispText(g, text, font, r, format, foreground);
            return;
        }
        const auto saved = g.Save();
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        g.SetTextContrast(0);
        float glowW = r.Width;
        if (format.GetAlignment() == StringAlignmentNear && (format.GetFormatFlags() & StringFormatFlagsNoWrap)) {
            const SizeF measured = MeasureCrispText(g, text, font, RectF(0, 0, r.Width, r.Height), format);
            if (measured.Width > 0) {
                glowW = std::min(r.Width, std::ceil(measured.Width) + 4.f);
            }
        }
        const int w = int(glowW + 7), h = int(r.Height + 7);
        const int sw = scale > 0 ? int(w / scale) : 0, sh = scale > 0 ? int(h / scale) : 0;
        if (sw > 0 && sh > 0) {
            Bitmap full(w, h, PixelFormat32bppARGB), shrunk(sw, sh, PixelFormat32bppARGB);
            {
                Graphics halo(&full);
                halo.Clear(Color(0));
                halo.SetSmoothingMode(SmoothingModeAntiAlias);
                constexpr int ox[]{5, 3, 4, 4, 4}, oy[]{4, 4, 3, 5, 4};
                for (int i = 0; i < 5; ++i)
                    DrawCrispText(halo, text, font, RectF(float(ox[i]), float(oy[i]), glowW, r.Height), format, glow);
            }
            {
                Graphics shrink(&shrunk);
                shrink.Clear(Color(0));
                shrink.SetSmoothingMode(SmoothingModeAntiAlias);
                shrink.SetCompositingQuality(CompositingQualityGammaCorrected);
                shrink.SetInterpolationMode(InterpolationModeHighQualityBilinear);
                shrink.DrawImage(&full, RectF(0, 0, float(sw), float(sh)), 0, 0, float(w), float(h), UnitPixel);
            }
            g.DrawImage(&shrunk, RectF(r.X - 4, r.Y - 4, glowW + 7, r.Height + 7), 0, 0, float(sw), float(sh),
                        UnitPixel);
        }
        DrawCrispText(g, text, font, r, format, foreground);
        g.Restore(saved);
    }

    void DrawGlowText(Graphics& g, std::wstring_view text, std::wstring_view family, float size, int style,
                      const RectF& r, ARGB foreground, ARGB glow, StringAlignment hAlign, StringAlignment vAlign,
                      int flags, float scale) {
        if (size <= 0) return;
        // Font() would silently substitute a generic family for a missing one.
        const std::wstring name(ResolveFontFamily(family));
        FontFamily requested(name.empty() ? DefaultFontFamily().c_str() : name.c_str());
        FontFamily fallback(DefaultFontFamily().c_str());
        Font font(requested.GetLastStatus() == Ok ? &requested : &fallback, size, style, UnitPixel);
        const Font* used = font.GetLastStatus() == Ok ? &font : DefaultFont();
        if (!used) return;
        StringFormat format(flags);
        format.SetTrimming(StringTrimmingNone);
        format.SetAlignment(hAlign);
        format.SetLineAlignment(vAlign);
        DrawGlowText(g, text, *used, r, format, foreground, glow, scale);
    }

    void DrawGlassFrame(Graphics& g, float w, float h, int style, bool active) {
        const RectF r(0, 0, w, h);
        if (style == 0) return;
        const ARGB fill = active ? 0x6EFFFFFF : 0x3CFFFFFF;
        if (style == 1) {
            FillRoundedRect(g, Adjust(r, 2, 2, -4, -4), 4, fill);
            DrawRoundedRect(g, r, 4, 0x5A000000);
            DrawRoundedRect(g, Adjust(r, 1, 1, -2, -2), 4, 0x50FFFFFF);
        } else {
            SolidBrush brush{Color(fill)};
            g.FillRectangle(&brush, RectF(2, 2, w - 4, h - 4));
            if (style == 2) {
                for (int i = 0; i < 2; ++i) {
                    const BYTE alpha = i ? 50 : 90;
                    Pen dark(Color(alpha, 0, 0, 0)), light(Color(alpha, 255, 255, 255));
                    const float edge = float(i);
                    g.DrawLine(&dark, edge, edge, w - edge - 1, edge);
                    g.DrawLine(&dark, edge, edge, edge, h - edge - 1);
                    g.DrawLine(&light, edge, h - edge - 1, w - edge - 1, h - edge - 1);
                    g.DrawLine(&light, w - edge - 1, edge, w - edge - 1, h - edge - 1);
                }
            } else if (style == 3) {
                DrawBorder(g, r, 0x5A000000);
                DrawBorder(g, Adjust(r, 1, 1, -2, -2), 0x50FFFFFF);
            }
        }
    }
    void DrawButtonFrame(Graphics& g, float w, float h, int state, COLORREF base, bool focused) {
        // A light body under a gradient of the base color that deepens with the state.
        const auto saved = g.Save();
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        const RectF whole(0, 0, w, h), r(0, 0, w - 1, h - 1);
        GraphicsPath clip;
        RoundedRectPath(clip, whole, 4);
        g.SetClip(&clip, CombineModeIntersect);
        FillRoundedRect(g, r, 3, 0xCCECECEC);
        const uint8_t first = state == 2 ? 153 : state == 1 ? 21 : 0;
        const uint8_t last = state == 2 ? 21 : state == 1 ? 153 : 102;
        FillGradient(g, r, ToArgb(base, first), ToArgb(base, last));
        g.Restore(saved);
        const auto outlines = g.Save();
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        DrawRoundedRect(g, r, 3, state ? 0x46000000 : 0x50000000);
        DrawRoundedRect(g, Adjust(r, 1, 1, -2, -2), 3, 0x33FFFFFF);
        Pen shadow(Color(state == 2 ? 0x0A000000U : state == 1 ? 0x1E000000U : 0x19000000U));
        g.DrawLine(&shadow, 1.0f, h - 1, w - 3, h - 1);
        if (focused) DrawBorder(g, RectF(3, 3, w - 6, h - 6), 4, 0x78000000);
        g.Restore(outlines);
    }
} // namespace exui
