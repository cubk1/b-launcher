#pragma once

#include "ui/imgui/gfx/ShaderUniforms.h"
#include "ui/imgui/gl/ShaderUtil.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace UiGfx::PrimPack {

    enum class BlendKind : uint8_t {
        Default = 0,
        Additive = 1,
        Multiply = 2,
        Screen = 3,
        AddColor = 4,
        CornerMask = 5,
        Disabled = 6,
    };

    enum class ShaderId : uint8_t {
        RoundRect = 0,
        CornerMask,
        RoundTexture,
        RoundRing,
        Picker,
        Shadow,
        Bloom,
        RoundTex,
        Check,
        Arc,
        Icon,
        Shell,
        Paint,
        DualDown,
        DualUp,
        Blur,
        Count,
    };

    struct DrawPacket {
        VertexUniforms vcb{};
        unsigned char fcb[MAX_FRAG_UNIFORM_BYTES]{};
        size_t fcbSize = 0;
        uint32_t texture = 0;
        ShaderId shader = ShaderId::RoundRect;
        BlendKind blend = BlendKind::Default;
        bool useRepeatSampler = false;
        bool valid = false;
    };

    inline float cornerRadiusCode(int codes, int corner, float inner, float outer) {
        int code = (codes >> (corner * 2)) & 3;
        return code == 1 ? inner : code == 2 ? outer : 0.0f;
    }

    inline void packShape(float rectOut[4], float radiiOut[4], const float* v) {
        rectOut[0] = v[0];
        rectOut[1] = v[1];
        rectOut[2] = v[2];
        rectOut[3] = v[3];
        radiiOut[0] = v[7];
        radiiOut[1] = v[5];
        radiiOut[2] = v[6];
        radiiOut[3] = v[4];
    }

    inline void setRect(VertexUniforms& vcb, const float ortho[4], float x, float y, float w, float h) {
        std::memcpy(vcb.ortho, ortho, sizeof(float) * 4);
        vcb.rect[0] = x;
        vcb.rect[1] = y;
        vcb.rect[2] = w;
        vcb.rect[3] = h;
        vcb.uv[0] = 0.0f;
        vcb.uv[1] = 0.0f;
        vcb.uv[2] = 1.0f;
        vcb.uv[3] = 1.0f;
    }

    inline DrawPacket packSimplePrim(const ShaderUtil::Prim& p, const float* extra, const float ortho[4]) {
        DrawPacket out{};
        switch (p.kind) {
            case ShaderUtil::ROUND_RECT: {
                out.shader = ShaderId::RoundRect;
                out.blend = BlendKind::Default;
                setRect(out.vcb, ortho, p.f[0], p.f[1], p.f[2], p.f[3]);
                RoundRectUniforms u{};
                u.rectSizeRadiusGrad[0] = p.f[2];
                u.rectSizeRadiusGrad[1] = p.f[3];
                u.rectSizeRadiusGrad[2] = p.f[4];
                u.rectSizeRadiusGrad[3] = p.f[5];
                packColor(u.color, p.c[0]);
                packColor(u.colorB, p.c[1]);
                u.corner[0] = p.f[8];
                u.corner[1] = p.f[7];
                u.corner[2] = p.f[6];
                u.corner[3] = p.f[9];
                std::memcpy(out.fcb, &u, sizeof(u));
                out.fcbSize = sizeof(u);
                out.valid = true;
                break;
            }
            case ShaderUtil::RING: {
                out.shader = ShaderId::RoundRing;
                out.blend = BlendKind::Default;
                setRect(out.vcb, ortho, p.f[0], p.f[1], p.f[2], p.f[3]);
                RoundRingUniforms u{};
                u.rectSizeRadiusThick[0] = p.f[2];
                u.rectSizeRadiusThick[1] = p.f[3];
                u.rectSizeRadiusThick[2] = p.f[4];
                u.rectSizeRadiusThick[3] = std::max(0.5f, p.f[5]);
                packColor(u.color, p.c[0]);
                packColor(u.color2, p.c[1]);
                packCorners(u.corner, p.i[0]);
                u.fadeDash[0] = p.f[6];
                u.fadeDash[1] = p.f[7];
                u.fadeDash[2] = p.f[8];
                u.fadeDash[3] = p.f[9];
                std::memcpy(out.fcb, &u, sizeof(u));
                out.fcbSize = sizeof(u);
                out.valid = true;
                break;
            }
            case ShaderUtil::SHADOW: {
                out.shader = ShaderId::Shadow;
                out.blend = BlendKind::Default;
                float spread = p.f[5];
                float pad = spread * 2.0f;
                float qx = p.f[0] - pad;
                float qy = p.f[1] - pad + p.f[6];
                float qw = p.f[2] + pad * 2.0f;
                float qh = p.f[3] + pad * 2.0f;
                setRect(out.vcb, ortho, qx, qy, qw, qh);
                ShadowUniforms u{};
                u.rectShapeSize[0] = qw;
                u.rectShapeSize[1] = qh;
                u.rectShapeSize[2] = p.f[2];
                u.rectShapeSize[3] = p.f[3];
                packColor(u.color, p.c[0]);
                u.radiusSpread[0] = p.f[4];
                u.radiusSpread[1] = std::max(1.0f, spread);
                std::memcpy(out.fcb, &u, sizeof(u));
                out.fcbSize = sizeof(u);
                out.valid = true;
                break;
            }
            case ShaderUtil::BLOOM: {
                out.shader = ShaderId::Bloom;
                float spread = p.f[5];
                float pad = spread * 2.5f;
                float qx = p.f[0] - pad;
                float qy = p.f[1] - pad;
                float qw = p.f[2] + pad * 2.0f;
                float qh = p.f[3] + pad * 2.0f;
                float col[4];
                packColor(col, p.c[0]);
                out.blend = (col[0] + col[1] + col[2] > 0.12f) ? BlendKind::Additive : BlendKind::Default;
                setRect(out.vcb, ortho, qx, qy, qw, qh);
                BloomUniforms u{};
                u.rect[0] = qx;
                u.rect[1] = qy;
                u.rect[2] = qw;
                u.rect[3] = qh;
                u.shapeRect[0] = p.f[0];
                u.shapeRect[1] = p.f[1];
                u.shapeRect[2] = p.f[2];
                u.shapeRect[3] = p.f[3];
                u.shapeRadii[0] = p.f[4];
                u.shapeRadii[1] = p.f[4];
                u.shapeRadii[2] = p.f[4];
                u.shapeRadii[3] = p.f[4];
                std::memcpy(u.color, col, sizeof(col));
                u.spreadIntensity[0] = std::max(1.0f, spread);
                u.spreadIntensity[1] = std::max(0.0f, p.f[6]);
                std::memcpy(out.fcb, &u, sizeof(u));
                out.fcbSize = sizeof(u);
                out.valid = true;
                break;
            }
            case ShaderUtil::PICKER: {
                out.shader = ShaderId::Picker;
                out.blend = BlendKind::Default;
                setRect(out.vcb, ortho, p.f[0], p.f[1], p.f[2], p.f[3]);
                PickerUniforms u{};
                u.rectSizeRadiusAlpha[0] = p.f[2];
                u.rectSizeRadiusAlpha[1] = p.f[3];
                u.rectSizeRadiusAlpha[2] = p.f[4];
                u.rectSizeRadiusAlpha[3] = p.f[9];
                u.hsvMode[0] = p.f[5];
                u.hsvMode[1] = p.f[6];
                u.hsvMode[2] = p.f[7];
                u.hsvMode[3] = p.f[8];
                std::memcpy(out.fcb, &u, sizeof(u));
                out.fcbSize = sizeof(u);
                out.valid = true;
                break;
            }
            case ShaderUtil::ROUND_TEXTURE: {
                out.shader = ShaderId::RoundTexture;
                out.blend = BlendKind::Default;
                out.texture = p.tex;
                setRect(out.vcb, ortho, p.f[0], p.f[1], p.f[2], p.f[3]);
                RoundTextureUniforms u{};
                u.rectSizeRadiusAlpha[0] = p.f[2];
                u.rectSizeRadiusAlpha[1] = p.f[3];
                u.rectSizeRadiusAlpha[2] = p.f[4];
                u.rectSizeRadiusAlpha[3] = p.f[5];
                float fadeWidth = p.f[6];
                u.fadeUvScale[0] = fadeWidth <= 0.0f ? 0.0f : fadeWidth / std::max(1.0f, p.f[2]);
                u.fadeUvScale[1] = p.f[7];
                u.fadeUvScale[2] = p.f[8];
                packColor(u.fadeColor, p.c[0]);
                packCorners(u.corner, p.i[0]);
                std::memcpy(out.fcb, &u, sizeof(u));
                out.fcbSize = sizeof(u);
                out.valid = true;
                break;
            }
            case ShaderUtil::ROUND_TEX: {
                out.shader = ShaderId::RoundTex;
                out.blend = BlendKind::Default;
                out.texture = p.tex;
                setRect(out.vcb, ortho, p.f[0], p.f[1], p.f[2], p.f[3]);
                out.vcb.uv[0] = p.f[5];
                out.vcb.uv[1] = p.f[6];
                out.vcb.uv[2] = p.f[7];
                out.vcb.uv[3] = p.f[8];
                RoundTexUniforms u{};
                u.rectSizeRadius[0] = p.f[2];
                u.rectSizeRadius[1] = p.f[3];
                u.rectSizeRadius[2] = p.f[4];
                packCorners(u.corner, p.i[0]);
                packColor(u.tint, p.c[0]);
                std::memcpy(out.fcb, &u, sizeof(u));
                out.fcbSize = sizeof(u);
                out.valid = true;
                break;
            }
            case ShaderUtil::CHECK: {
                out.shader = ShaderId::Check;
                out.blend = BlendKind::Default;
                float size = p.f[2];
                float thickness = p.f[3];
                float extent = size + thickness * 2.0f + 2.0f;
                float qx = p.f[0] - extent * 0.5f;
                float qy = p.f[1] - extent * 0.5f;
                setRect(out.vcb, ortho, qx, qy, extent, extent);
                CheckUniforms u{};
                u.rect[0] = qx;
                u.rect[1] = qy;
                u.rect[2] = extent;
                u.rect[3] = extent;
                packColor(u.color, p.c[0]);
                u.sizeThick[0] = size;
                u.sizeThick[1] = thickness;
                std::memcpy(out.fcb, &u, sizeof(u));
                out.fcbSize = sizeof(u);
                out.valid = true;
                break;
            }
            case ShaderUtil::ARC: {
                out.shader = ShaderId::Arc;
                out.blend = BlendKind::Default;
                float radius = p.f[2];
                float thickness = p.f[3];
                float extent = (radius + thickness + 2.0f) * 2.0f;
                float qx = p.f[0] - extent * 0.5f;
                float qy = p.f[1] - extent * 0.5f;
                setRect(out.vcb, ortho, qx, qy, extent, extent);
                ArcUniforms u{};
                u.rect[0] = qx;
                u.rect[1] = qy;
                u.rect[2] = extent;
                u.rect[3] = extent;
                packColor(u.color, p.c[0]);
                u.radThickAngles[0] = radius;
                u.radThickAngles[1] = thickness;
                u.radThickAngles[2] = (p.f[4] + p.f[5]) * 0.5f;
                u.radThickAngles[3] = std::fabs(p.f[5] - p.f[4]) * 0.5f;
                std::memcpy(out.fcb, &u, sizeof(u));
                out.fcbSize = sizeof(u);
                out.valid = true;
                break;
            }
            case ShaderUtil::ICON: {
                out.shader = ShaderId::Icon;
                out.blend = BlendKind::Default;
                setRect(out.vcb, ortho, p.f[0], p.f[1], p.f[2], p.f[2]);
                IconUniforms u{};
                packColor(u.tint, p.c[0]);
                u.iconInfo[0] = (float) p.i[0];
                std::memcpy(out.fcb, &u, sizeof(u));
                out.fcbSize = sizeof(u);
                out.valid = true;
                break;
            }
            case ShaderUtil::SHELL: {
                out.shader = ShaderId::Shell;
                out.blend = BlendKind::Default;
                const float* plate = p.f;
                const float* mainR = p.f + 4;
                float inner = p.f[8];
                float outer = p.f[9];
                int plateCodes = p.i[0];
                int mainCodes = p.i[1];
                float x = std::min(plate[0], mainR[0]);
                float y = std::min(plate[1], mainR[1]);
                float right = std::max(plate[0] + plate[2], mainR[0] + mainR[2]);
                float bottom = std::max(plate[1] + plate[3], mainR[1] + mainR[3]);
                setRect(out.vcb, ortho, x - 1.0f, y - 1.0f, right - x + 2.0f, bottom - y + 2.0f);
                ShellUniforms u{};
                std::memcpy(u.plate, plate, sizeof(float) * 4);
                u.plateRadii[0] = cornerRadiusCode(plateCodes, 3, inner, outer);
                u.plateRadii[1] = cornerRadiusCode(plateCodes, 1, inner, outer);
                u.plateRadii[2] = cornerRadiusCode(plateCodes, 2, inner, outer);
                u.plateRadii[3] = cornerRadiusCode(plateCodes, 0, inner, outer);
                packColor(u.plateColor, p.c[0]);
                std::memcpy(u.mainRect, mainR, sizeof(float) * 4);
                u.mainRadii[0] = cornerRadiusCode(mainCodes, 3, inner, outer);
                u.mainRadii[1] = cornerRadiusCode(mainCodes, 1, inner, outer);
                u.mainRadii[2] = cornerRadiusCode(mainCodes, 2, inner, outer);
                u.mainRadii[3] = cornerRadiusCode(mainCodes, 0, inner, outer);
                packColor(u.mainColor, p.c[1]);
                std::memcpy(out.fcb, &u, sizeof(u));
                out.fcbSize = sizeof(u);
                out.valid = true;
                break;
            }
            case ShaderUtil::PAINT: {
                out.shader = ShaderId::Paint;
                const float* r = extra + p.i[0];
                int kind = (int) r[24];
                if (p.i[1] == ShaderUtil::BLEND_MULTIPLY) {
                    out.blend = BlendKind::Multiply;
                } else if (p.i[1] == ShaderUtil::BLEND_SCREEN) {
                    out.blend = BlendKind::Screen;
                } else if (p.i[1] == ShaderUtil::BLEND_ADD) {
                    out.blend = BlendKind::AddColor;
                } else {
                    out.blend = BlendKind::Default;
                }
                out.texture = (kind == ShaderUtil::PAINT_IMAGE) ? p.tex : 0u;
                out.useRepeatSampler = (r[74] > 0.5f);
                setRect(out.vcb, ortho, p.f[0], p.f[1], p.f[2], p.f[3]);
                PaintUniforms u{};
                packShape(u.shape, u.shapeRadii, r);
                packShape(u.clip, u.clipRadii, r + 8);
                packShape(u.hole, u.holeRadii, r + 16);
                u.meta[0] = r[24];
                u.meta[1] = r[25];
                u.meta[2] = r[26];
                u.meta[3] = r[27];
                std::memcpy(u.colors, r + 28, sizeof(float) * 32);
                std::memcpy(u.stops, r + 60, sizeof(float) * 8);
                std::memcpy(u.axis, r + 68, sizeof(float) * 4);
                u.shiftCycleTileBounded[0] = r[72];
                u.shiftCycleTileBounded[1] = r[73];
                u.shiftCycleTileBounded[2] = r[74];
                u.shiftCycleTileBounded[3] = r[75];
                std::memcpy(u.frame, r + 76, sizeof(float) * 4);
                std::memcpy(u.uv, r + 80, sizeof(float) * 4);
                std::memcpy(u.tint, r + 84, sizeof(float) * 4);
                u.blendInfo[0] = (float) p.i[1];
                std::memcpy(out.fcb, &u, sizeof(u));
                out.fcbSize = sizeof(u);
                out.valid = true;
                break;
            }
            default: break;
        }
        return out;
    }

    inline DrawPacket packBlurPrim(const ShaderUtil::Prim& p, const float* extra, const float ortho[4],
                                   int captureWidth, int captureHeight, bool directKawase) {
        DrawPacket out{};
        out.shader = ShaderId::Blur;
        out.blend = BlendKind::Default;
        setRect(out.vcb, ortho, p.f[0], p.f[1], p.f[2], p.f[3]);
        BlurUniforms u{};
        u.screenRectSize[0] = (float) std::max(1, captureWidth);
        u.screenRectSize[1] = (float) std::max(1, captureHeight);
        u.screenRectSize[2] = p.f[2];
        u.screenRectSize[3] = p.f[3];
        u.radiusBlurGammaDirect[0] = p.f[4];
        u.radiusBlurGammaDirect[1] = std::max(1.0f, p.f[5] / 2.0f);
        u.radiusBlurGammaDirect[2] = p.f[6];
        u.radiusBlurGammaDirect[3] = directKawase ? 1.0f : 0.0f;
        if (p.i[2] != 0) {
            u.corner[0] = p.f[10];
            u.corner[1] = p.f[9];
            u.corner[2] = p.f[8];
            u.corner[3] = p.f[11];
        } else {
            packCorners(u.corner, p.i[0]);
        }
        packColor(u.tint, p.c[0]);
        u.rect[0] = p.f[0];
        u.rect[1] = p.f[1];
        u.rect[2] = p.f[2];
        u.rect[3] = p.f[3];
        if (p.i[2] == 2 && extra != nullptr) {
            const float* hole = extra + (int) p.f[7];
            packShape(u.hole, u.holeRadii, hole);
        }
        std::memcpy(out.fcb, &u, sizeof(u));
        out.fcbSize = sizeof(u);
        out.valid = true;
        return out;
    }

    inline void kawaseParams(float strength, int& iterations, float& offset) {
        iterations = std::max(
                1, std::min(5, (int) std::lround((float) (std::log(std::max(2.0f, strength)) / std::log(2.0)) - 1.0f)));
        offset = std::max(0.5f, std::min(3.0f, strength / (float) (1 << (iterations + 1)) * 1.5f));
    }

} // namespace UiGfx::PrimPack
