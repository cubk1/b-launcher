#include "ui/imgui/theme/ThemeHooks.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiTheme.h"

#include <algorithm>
#include <cmath>

namespace ThemeHooks {

    namespace {
        FillFn fillHook = nullptr;
        SelectedFillFn selectedFillHook = nullptr;
        ButtonEffectFn buttonEffectHook = nullptr;
    }

    void setFill(FillFn fn) {
        fillHook = fn;
    }

    void setSelectedFill(SelectedFillFn fn) {
        selectedFillHook = fn;
    }

    void setButtonEffect(ButtonEffectFn fn) {
        buttonEffectHook = fn;
    }

    void fill(ThemePaintSpec::Region region, float x, float y, float w, float h, float radius, int cornerMask,
              uint32_t fallback) {
        if (fillHook != nullptr) {
            fillHook(region, x, y, w, h, radius, cornerMask, fallback);
            return;
        }
        UiRender::roundRect(x, y, w, h, radius, fallback, cornerMask);
    }

    void selectedFill(ThemePaintSpec::Region region, const std::string& id, float x, float y, float w, float h,
                      float radius, bool selected, bool hovered, float lit) {
        if (selectedFillHook != nullptr) {
            selectedFillHook(region, id, x, y, w, h, radius, selected, hovered, lit);
            return;
        }
        if (lit > 0.001f) {
            uint32_t base = UiTheme::navHover();
            uint32_t alpha = (uint32_t) std::clamp((int) std::lround(((base >> 24) & 0xFFu) * lit), 0, 255);
            UiRender::roundRect(x, y, w, h, radius, (alpha << 24) | (base & 0x00FFFFFFu));
        }
    }

    void buttonEffect(const std::string& id, const char* kind, float x, float y, float w, float h, float radius,
                      int cornerMask, uint32_t ink, bool hovered) {
        if (buttonEffectHook != nullptr) {
            buttonEffectHook(id, kind, x, y, w, h, radius, cornerMask, ink, hovered);
        }
    }
}
