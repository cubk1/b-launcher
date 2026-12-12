#include "ui/exui/Resources.h"
#include "ui/exui/Window.h"

#include <core/base/i18n.hpp>

#include <initializer_list>

namespace exui {
    using namespace Gdiplus;
    namespace {
        ULONG_PTR token = 0;
        std::string activeLocale{I18n::DEFAULT_LOCALE};
        std::wstring fontFamily = L"宋体";
        std::wstring displayFontFamily = L"微软雅黑";
        std::unique_ptr<Font> defaultFont;
        const wchar_t* appIconResource = nullptr;
        std::unique_ptr<Bitmap> skinCache[int(Skin::MenuCheckmark) + 1];
        std::unique_ptr<Bitmap> comboFrameCache;

        bool fontAvailable(const wchar_t* name) {
            FontFamily family(name);
            return family.GetLastStatus() == Ok;
        }

        std::wstring pickFirstAvailable(std::initializer_list<const wchar_t*> candidates) {
            for (const wchar_t* name : candidates) {
                if (fontAvailable(name)) {
                    return name;
                }
            }
            return {};
        }

        std::wstring systemFallbackFont() {
            NONCLIENTMETRICSW metrics{};
            metrics.cbSize = sizeof(metrics);
            std::wstring chosen = SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0)
                    ? metrics.lfCaptionFont.lfFaceName
                    : L"Segoe UI";
            if (chosen == L"Tahoma" || !fontAvailable(chosen.c_str())) {
                WCHAR genericName[LF_FACESIZE] = {};
                if (FontFamily::GenericSansSerif()->GetFamilyName(genericName) == Ok && genericName[0] != L'\0') {
                    chosen = genericName;
                } else {
                    chosen = L"Segoe UI";
                }
            }
            return chosen;
        }

        bool rebuildFonts() {
            if (!token) return true;
            if (activeLocale == "zh-HK") {
                fontFamily = pickFirstAvailable({L"Microsoft JhengHei UI", L"Microsoft JhengHei", L"PMingLiU",
                                                 L"Segoe UI"});
                displayFontFamily = pickFirstAvailable({L"Microsoft JhengHei UI", L"Microsoft JhengHei", L"Segoe UI"});
            } else if (activeLocale == "en-US") {
                fontFamily = pickFirstAvailable({L"Segoe UI", L"Arial"});
                displayFontFamily = pickFirstAvailable({L"Segoe UI", L"Arial"});
            } else {
                fontFamily = pickFirstAvailable({L"宋体"});
                displayFontFamily = pickFirstAvailable({L"微软雅黑", L"Microsoft YaHei UI", L"Segoe UI"});
            }
            if (fontFamily.empty()) {
                fontFamily = systemFallbackFont();
            }
            if (displayFontFamily.empty()) {
                displayFontFamily = fontFamily;
            }
            FontFamily resolved(fontFamily.c_str());
            defaultFont = std::make_unique<Font>(
                    resolved.GetLastStatus() == Ok ? &resolved : FontFamily::GenericSansSerif(), 12.0f,
                    FontStyleRegular, UnitPixel);
            return defaultFont->GetLastStatus() == Ok;
        }
    } // namespace

    bool Initialize(const wchar_t* appIcon) {
        if (token) return true;
        appIconResource = appIcon;
        GdiplusStartupInput input;
        if (GdiplusStartup(&token, &input, nullptr) != Ok) {
            token = 0;
            return false;
        }
        activeLocale = std::string(I18n::current_locale());
        if (!rebuildFonts() || !SkinBitmap(Skin::FrameAtlas) || !Window::RegisterWindowClass()) {
            Shutdown();
            return false;
        }
        return true;
    }
    void Shutdown() {
        ShutdownTextRenderer();
        defaultFont.reset();
        for (auto& cached : skinCache)
            cached.reset();
        comboFrameCache.reset();
        if (token) {
            GdiplusShutdown(token);
            token = 0;
        }
    }
    void SetLocale(std::string_view locale) {
        std::string next = I18n::normalize_locale(locale);
        if (next == activeLocale && (!token || defaultFont != nullptr)) {
            return;
        }
        activeLocale = std::move(next);
        rebuildFonts();
    }
    const std::wstring& DefaultFontFamily() {
        return fontFamily;
    }
    const std::wstring& DisplayFontFamily() {
        return displayFontFamily;
    }
    std::wstring_view ResolveFontFamily(std::wstring_view requested) {
        if (requested.empty() || requested == L"宋体") {
            return fontFamily;
        }
        if (requested == L"微软雅黑") {
            return displayFontFamily;
        }
        return requested;
    }
    const Font* DefaultFont() {
        return defaultFont.get();
    }
    Bitmap* SkinBitmap(Skin skin) {
        auto& cached = skinCache[int(skin)];
        if (!cached && token) cached = DecodeImage(SkinBytes(skin));
        return cached.get();
    }
    Bitmap* ComboFrameBitmap() {
        if (!comboFrameCache && token) {
            if (Bitmap* src = SkinBitmap(Skin::ComboButtonNormal)) {
                const int w = static_cast<int>(src->GetWidth());
                const int h = static_cast<int>(src->GetHeight());
                if (w > 0 && h > 0) {
                    auto copy = std::make_unique<Bitmap>(w, h, PixelFormat32bppPARGB);
                    Rect rect(0, 0, w, h);
                    BitmapData in{}, out{};
                    if (src->LockBits(&rect, ImageLockModeRead, PixelFormat32bppPARGB, &in) == Ok) {
                        if (copy->LockBits(&rect, ImageLockModeWrite, PixelFormat32bppPARGB, &out) == Ok) {
                            for (int y = 0; y < h; ++y) {
                                const auto* inRow = reinterpret_cast<const uint8_t*>(in.Scan0) +
                                        static_cast<ptrdiff_t>(y) * in.Stride;
                                auto* outRow = reinterpret_cast<uint8_t*>(out.Scan0) +
                                        static_cast<ptrdiff_t>(y) * out.Stride;
                                for (int x = 0; x < w * 4; ++x) {
                                    outRow[x] = static_cast<uint8_t>((static_cast<uint32_t>(inRow[x]) * 244u + 127u) /
                                                                     255u);
                                }
                            }
                            copy->UnlockBits(&out);
                            comboFrameCache = std::move(copy);
                        }
                        src->UnlockBits(&in);
                    }
                }
            }
        }
        return comboFrameCache ? comboFrameCache.get() : SkinBitmap(Skin::ComboButtonNormal);
    }
    HICON AppIcon(int size) {
        if (!appIconResource) return nullptr;
        return static_cast<HICON>(
                LoadImageW(GetModuleHandleW(nullptr), appIconResource, IMAGE_ICON, size, size, LR_SHARED));
    }

} // namespace exui
