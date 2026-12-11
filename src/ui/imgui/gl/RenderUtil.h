#pragma once

#include <cstdint>

namespace RenderUtil {

    uint32_t imColor(uint32_t argb);

    void triangle(float x1, float y1, float x2, float y2, float x3, float y3, uint32_t color);
    void smoothTriangle(float x1, float y1, float x2, float y2, float x3, float y3, uint32_t color);
}
