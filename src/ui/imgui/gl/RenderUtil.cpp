#include "RenderUtil.h"
#include "../panel/UiRender.h"

#include "imgui.h"
#include "imgui_internal.h"

#include <algorithm>
#include <cmath>

namespace RenderUtil {

    uint32_t imColor(uint32_t argb) {
        return ((argb >> 24) & 0xFF) << IM_COL32_A_SHIFT | ((argb >> 16) & 0xFF) << IM_COL32_R_SHIFT |
                ((argb >> 8) & 0xFF) << IM_COL32_G_SHIFT | (argb & 0xFF) << IM_COL32_B_SHIFT;
    }

    static ImVec2 screen(float x, float y) {
        float u = UiRender::unit();
        return ImVec2(x * u, y * u);
    }

    static ImVec2 whiteUv() {
        return ImGui::GetDrawListSharedData()->TexUvWhitePixel;
    }

    void triangle(float x1, float y1, float x2, float y2, float x3, float y3, uint32_t color) {
        UiRender::flush();
        ImDrawList* dl = UiRender::drawList();
        if (dl == nullptr) {
            return;
        }
        ImVec2 uv = whiteUv();
        ImU32 col = imColor(color);
        dl->PrimReserve(3, 3);
        unsigned int base = dl->_VtxCurrentIdx;
        dl->PrimWriteVtx(screen(x1, y1), uv, col);
        dl->PrimWriteVtx(screen(x2, y2), uv, col);
        dl->PrimWriteVtx(screen(x3, y3), uv, col);
        dl->PrimWriteIdx((ImDrawIdx) base);
        dl->PrimWriteIdx((ImDrawIdx) (base + 1));
        dl->PrimWriteIdx((ImDrawIdx) (base + 2));
    }

    void smoothTriangle(float x1, float y1, float x2, float y2, float x3, float y3, uint32_t color) {
        float sideA = (float) std::hypot(x3 - x2, y3 - y2);
        float sideB = (float) std::hypot(x1 - x3, y1 - y3);
        float sideC = (float) std::hypot(x2 - x1, y2 - y1);
        float perimeter = sideA + sideB + sideC;
        float area = std::fabs((x2 - x1) * (y3 - y1) - (x3 - x1) * (y2 - y1)) * 0.5f;
        if (perimeter < 1.0E-4f || area < 1.0E-6f) {
            return;
        }
        float centerX = (sideA * x1 + sideB * x2 + sideC * x3) / perimeter;
        float centerY = (sideA * y1 + sideB * y2 + sideC * y3) / perimeter;
        float inradius = 2.0f * area / perimeter;
        float feather = 0.5f / UiRender::pixelScale();
        float inner = std::max(0.0f, inradius - feather) / inradius;
        float outer = (inradius + feather) / inradius;
        float pointX[3] = {x1, x2, x3};
        float pointY[3] = {y1, y2, y3};
        uint32_t clear = color & 0x00FFFFFFu;
        UiRender::flush();
        ImDrawList* dl = UiRender::drawList();
        if (dl == nullptr) {
            return;
        }
        ImVec2 uv = whiteUv();
        ImU32 col = imColor(color);
        ImU32 transparent = imColor(clear);
        dl->PrimReserve(3 + 18, 3 + 18);
        unsigned int base = dl->_VtxCurrentIdx;
        for (int i = 0; i < 3; i++) {
            dl->PrimWriteVtx(screen(centerX + (pointX[i] - centerX) * inner, centerY + (pointY[i] - centerY) * inner),
                             uv, col);
        }
        dl->PrimWriteIdx((ImDrawIdx) base);
        dl->PrimWriteIdx((ImDrawIdx) (base + 1));
        dl->PrimWriteIdx((ImDrawIdx) (base + 2));
        for (int i = 0; i < 3; i++) {
            int next = (i + 1) % 3;
            float innerX0 = centerX + (pointX[i] - centerX) * inner;
            float innerY0 = centerY + (pointY[i] - centerY) * inner;
            float innerX1 = centerX + (pointX[next] - centerX) * inner;
            float innerY1 = centerY + (pointY[next] - centerY) * inner;
            float outerX0 = centerX + (pointX[i] - centerX) * outer;
            float outerY0 = centerY + (pointY[i] - centerY) * outer;
            float outerX1 = centerX + (pointX[next] - centerX) * outer;
            float outerY1 = centerY + (pointY[next] - centerY) * outer;
            unsigned int at = dl->_VtxCurrentIdx;
            dl->PrimWriteVtx(screen(innerX0, innerY0), uv, col);
            dl->PrimWriteVtx(screen(innerX1, innerY1), uv, col);
            dl->PrimWriteVtx(screen(outerX1, outerY1), uv, transparent);
            dl->PrimWriteVtx(screen(innerX0, innerY0), uv, col);
            dl->PrimWriteVtx(screen(outerX1, outerY1), uv, transparent);
            dl->PrimWriteVtx(screen(outerX0, outerY0), uv, transparent);
            for (int k = 0; k < 6; k++) {
                dl->PrimWriteIdx((ImDrawIdx) (at + k));
            }
        }
    }
}
