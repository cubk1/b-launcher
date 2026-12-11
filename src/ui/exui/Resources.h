#pragma once
#include "ui/exui/Graphics.h"
#include "ui/exui/Skins.h"
#include <string>
#include <string_view>

namespace exui {

    // Starts GDI+ and loads the shared resources; repeated calls do nothing.
    // appIcon names an icon resource of the executable, used by every window.
    bool Initialize(const wchar_t* appIcon = nullptr);
    // Destroy all windows and surfaces first.
    void Shutdown();
    // Switches EXUI's default and display font families for the active locale.
    void SetLocale(std::string_view locale);

    HICON AppIcon(int size);
    // Active locale's body font (宋体 for zh-CN, Microsoft JhengHei UI for zh-HK, Segoe UI for en-US).
    const std::wstring& DefaultFontFamily();
    // Active locale's display/heading font (微软雅黑 for zh-CN, Microsoft JhengHei UI for zh-HK, Segoe UI for en-US).
    const std::wstring& DisplayFontFamily();
    // Maps legacy hardcoded Chinese font names (宋体 / 微软雅黑) or empty names to the active locale font.
    std::wstring_view ResolveFontFamily(std::wstring_view requested);
    const Gdiplus::Font* DefaultFont();
    // Decoded once per Initialize.
    Gdiplus::Bitmap* SkinBitmap(Skin skin);
    // Pre-multiplied 244-alpha copy of Skin::ComboButtonNormal, owned until Shutdown.
    Gdiplus::Bitmap* ComboFrameBitmap();

} // namespace exui
