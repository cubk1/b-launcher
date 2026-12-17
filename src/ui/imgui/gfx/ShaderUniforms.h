#pragma once

#include <cstddef>
#include <cstdint>

namespace UiGfx {

    // Shared 16-byte-aligned uniform layouts matching ui_shaders.hlsl (DX11/Vulkan) and ui_shaders.metal (Metal).
    struct alignas(16) VertexUniforms {
        float ortho[4]; // scaleX, scaleY, offsetX, offsetY
        float rect[4];  // x, y, w, h
        float uv[4];    // u0, v0, u1, v1 (used by VS_RoundTex)
    };
    static_assert(sizeof(VertexUniforms) == 48, "VertexUniforms must be 48 bytes");

    struct alignas(16) RoundRectUniforms {
        float rectSizeRadiusGrad[4]; // rectW, rectH, radius, gradient
        float color[4];
        float colorB[4];
        float corner[4];
    };
    static_assert(sizeof(RoundRectUniforms) == 64);

    struct alignas(16) CornerMaskUniforms {
        float rectSizeRadius[4]; // rectW, rectH, radius, 0
    };
    static_assert(sizeof(CornerMaskUniforms) == 16);

    struct alignas(16) RoundTextureUniforms {
        float rectSizeRadiusAlpha[4]; // rectW, rectH, radius, alpha
        float fadeUvScale[4];         // fade, uvScaleX, uvScaleY, 0
        float fadeColor[4];
        float corner[4];
    };
    static_assert(sizeof(RoundTextureUniforms) == 64);

    struct alignas(16) RoundRingUniforms {
        float rectSizeRadiusThick[4]; // rectW, rectH, radius, thickness
        float color[4];
        float color2[4];
        float corner[4];
        float fadeDash[4]; // fadeEnd, fadeAxis, dashX, dashY
    };
    static_assert(sizeof(RoundRingUniforms) == 80);

    struct alignas(16) PickerUniforms {
        float rectSizeRadiusAlpha[4]; // rectW, rectH, radius, alpha
        float hsvMode[4];             // hue, sat, val, mode
    };
    static_assert(sizeof(PickerUniforms) == 32);

    struct alignas(16) ShadowUniforms {
        float rectShapeSize[4]; // rectW, rectH, shapeW, shapeH
        float color[4];
        float radiusSpread[4]; // radius, spread, 0, 0
    };
    static_assert(sizeof(ShadowUniforms) == 48);

    struct alignas(16) BloomUniforms {
        float rect[4];
        float shapeRect[4];
        float shapeRadii[4];
        float color[4];
        float spreadIntensity[4]; // spread, intensity, 0, 0
    };
    static_assert(sizeof(BloomUniforms) == 80);

    struct alignas(16) RoundTexUniforms {
        float rectSizeRadius[4]; // rectW, rectH, radius, 0
        float corner[4];
        float tint[4];
    };
    static_assert(sizeof(RoundTexUniforms) == 48);

    struct alignas(16) CheckUniforms {
        float rect[4];
        float color[4];
        float sizeThick[4]; // size, thickness, 0, 0
    };
    static_assert(sizeof(CheckUniforms) == 48);

    struct alignas(16) ArcUniforms {
        float rect[4];
        float color[4];
        float radThickAngles[4]; // radius, thickness, angleCenter, angleHalf
    };
    static_assert(sizeof(ArcUniforms) == 48);

    struct alignas(16) IconUniforms {
        float tint[4];
        float iconInfo[4]; // iconKind (float), 0, 0, 0
    };
    static_assert(sizeof(IconUniforms) == 32);

    struct alignas(16) ShellUniforms {
        float plate[4];
        float plateRadii[4];
        float plateColor[4];
        float mainRect[4];
        float mainRadii[4];
        float mainColor[4];
    };
    static_assert(sizeof(ShellUniforms) == 96);

    struct alignas(16) PaintUniforms {
        float shape[4];
        float shapeRadii[4];
        float clip[4];
        float clipRadii[4];
        float hole[4];
        float holeRadii[4];
        float meta[4]; // kind, opacity, dither, count
        float colors[8][4];
        float stops[2][4]; // 8 stops packed into 2 float4s
        float axis[4];
        float shiftCycleTileBounded[4]; // shift, cycle, tile, bounded
        float frame[4];
        float uv[4];
        float tint[4];
        float blendInfo[4]; // blend, 0, 0, 0
    };
    static_assert(sizeof(PaintUniforms) == 368);

    struct alignas(16) DualBlurUniforms {
        float halfPixelOffset[4]; // halfPixelX, halfPixelY, offset, 0
    };
    static_assert(sizeof(DualBlurUniforms) == 16);

    struct alignas(16) BlurUniforms {
        float screenRectSize[4];        // screenW, screenH, rectW, rectH
        float radiusBlurGammaDirect[4]; // radius, blurRadius, gamma, direct
        float corner[4];
        float tint[4];
        float rect[4];
        float hole[4];
        float holeRadii[4];
    };
    static_assert(sizeof(BlurUniforms) == 112);

    inline constexpr size_t MAX_FRAG_UNIFORM_BYTES = sizeof(PaintUniforms);

    inline void packColor(float out[4], uint32_t argb) {
        out[0] = ((argb >> 16) & 0xFFu) / 255.0f;
        out[1] = ((argb >> 8) & 0xFFu) / 255.0f;
        out[2] = (argb & 0xFFu) / 255.0f;
        out[3] = ((argb >> 24) & 0xFFu) / 255.0f;
    }

    inline void packCorners(float out[4], int cornerMask) {
        out[0] = (cornerMask & 4) ? 1.0f : 0.0f; // BL
        out[1] = (cornerMask & 2) ? 1.0f : 0.0f; // TR
        out[2] = (cornerMask & 1) ? 1.0f : 0.0f; // TL
        out[3] = (cornerMask & 8) ? 1.0f : 0.0f; // BR
    }

    inline void makeOrtho(float out[4], float left, float right, float top, float bottom) {
        out[0] = 2.0f / (right - left);
        out[1] = 2.0f / (top - bottom);
        out[2] = (right + left) / (left - right);
        out[3] = (top + bottom) / (bottom - top);
    }

} // namespace UiGfx
