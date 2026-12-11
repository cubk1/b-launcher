#pragma once

#include "ui/imgui/theme/ThemePaintSpec.h"

#include <cstdint>
#include <string>

namespace ThemeHooks {

    using FillFn = void (*)(ThemePaintSpec::Region region, float x, float y, float w, float h, float radius,
                            int cornerMask, uint32_t fallback);
    using SelectedFillFn = void (*)(ThemePaintSpec::Region region, const std::string& id, float x, float y, float w,
                                    float h, float radius, bool selected, bool hovered, float lit);
    using ButtonEffectFn = void (*)(const std::string& id, const char* kind, float x, float y, float w, float h,
                                    float radius, int cornerMask, uint32_t ink, bool hovered);

    void setFill(FillFn fn);
    void setSelectedFill(SelectedFillFn fn);
    void setButtonEffect(ButtonEffectFn fn);

    void fill(ThemePaintSpec::Region region, float x, float y, float w, float h, float radius, int cornerMask,
              uint32_t fallback);
    void selectedFill(ThemePaintSpec::Region region, const std::string& id, float x, float y, float w, float h,
                      float radius, bool selected, bool hovered, float lit);
    void buttonEffect(const std::string& id, const char* kind, float x, float y, float w, float h, float radius,
                      int cornerMask, uint32_t ink, bool hovered);
}
