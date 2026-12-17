// Single-source HLSL shaders compiled offline by tools/compile_shaders.py
// into DXBC (fxc, Direct3D 11) and SPIR-V (dxc -spirv -fvk-invert-y, Vulkan 1.0).

#ifdef __spirv__
#define VK_BIND(b, s) [[vk::binding(b, s)]]
#define VK_COMBINED [[vk::combinedImageSampler]]
#else
#define VK_BIND(b, s)
#define VK_COMBINED
#endif

// ============================================================================
// Common SDF helpers
// ============================================================================

float safePow(float x, float n) {
    return x > 0.0 ? pow(x, n) : 0.0;
}

float sdRoundBoxCorners(float2 p, float2 b, float4 r) {
    r.xy = (p.x > 0.0) ? r.xy : r.zw;
    r.x = (p.y > 0.0) ? r.x : r.y;
    float side = min(b.x, b.y);
    float pill = saturate((r.x / max(side, 1e-4) - 0.7) / 0.3);
    float rr = lerp(min(r.x * 1.5, side), r.x, pill);
    float n = lerp(4.0, 2.0, pill);
    float2 q = abs(p) - b + rr;
    float2 m = max(q, 0.0);
    float sp = safePow(m.x, n) + safePow(m.y, n);
    return min(max(q.x, q.y), 0.0) + safePow(sp, 1.0 / n) - rr;
}

float sdRoundBoxRadius(float2 p, float2 b, float r) {
    float side = min(b.x, b.y);
    float pill = saturate((r / max(side, 1e-4) - 0.7) / 0.3);
    float rr = lerp(min(r * 1.5, side), r, pill);
    float n = lerp(4.0, 2.0, pill);
    float2 q = abs(p) - b + rr;
    float2 m = max(q, 0.0);
    float sp = safePow(m.x, n) + safePow(m.y, n);
    return min(max(q.x, q.y), 0.0) + safePow(sp, 1.0 / n) - rr;
}

// ============================================================================
// Vertex Shaders (attributeless SV_VertexID)
// ============================================================================

#ifdef STAGE_VS
VK_BIND(0, 0) cbuffer VertexCB : register(b0) {
    float4 u_ortho;
    float4 u_rect;
    float4 u_uv;
};

static const float2 QUAD_CORNERS[6] = {
    float2(0.0, 1.0), float2(1.0, 1.0), float2(1.0, 0.0),
    float2(0.0, 1.0), float2(1.0, 0.0), float2(0.0, 0.0),
};

float4 orthoPos(float2 pos) {
    return float4(pos.x * u_ortho.x + u_ortho.z, pos.y * u_ortho.y + u_ortho.w, 0.0, 1.0);
}

struct VSOutUV {
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

VSOutUV VS_Quad(uint vid : SV_VertexID) {
    float2 c = QUAD_CORNERS[vid];
    VSOutUV o;
    o.pos = orthoPos(u_rect.xy + c * u_rect.zw);
    o.uv = c;
    return o;
}

VSOutUV VS_Pos(uint vid : SV_VertexID) {
    float2 p = u_rect.xy + QUAD_CORNERS[vid] * u_rect.zw;
    VSOutUV o;
    o.pos = orthoPos(p);
    o.uv = p;
    return o;
}

struct VSOutRoundTex {
    float4 pos   : SV_Position;
    float2 local : TEXCOORD0;
    float2 uv    : TEXCOORD1;
};

VSOutRoundTex VS_RoundTex(uint vid : SV_VertexID) {
    float2 c = QUAD_CORNERS[vid];
    VSOutRoundTex o;
    o.pos = orthoPos(u_rect.xy + c * u_rect.zw);
    o.local = c;
    o.uv = lerp(u_uv.xy, u_uv.zw, c);
    return o;
}

VSOutUV VS_Fullscreen(uint vid : SV_VertexID) {
    static const float2 FS_CORNERS[6] = {
        float2(0.0, 0.0), float2(1.0, 0.0), float2(1.0, 1.0),
        float2(0.0, 0.0), float2(1.0, 1.0), float2(0.0, 1.0),
    };
    float2 c = FS_CORNERS[vid];
    VSOutUV o;
    o.uv = c;
    // Top-down texture coordinates: uv=(0,0) -> top-left NDC (-1, +1).
    // On Vulkan, dxc -fvk-invert-y flips NDC y so (-1, +1) -> (-1, -1) (top-left).
    o.pos = float4(c.x * 2.0 - 1.0, 1.0 - c.y * 2.0, 0.0, 1.0);
    return o;
}
#endif

// ============================================================================
// Pixel Shaders
// ============================================================================

struct PSInUV {
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

struct PSInRoundTex {
    float4 pos   : SV_Position;
    float2 local : TEXCOORD0;
    float2 uv    : TEXCOORD1;
};

#ifdef PS_ROUND_RECT
VK_BIND(1, 0) cbuffer FragCB : register(b1) {
    float4 u_rectSizeRadiusGrad;
    float4 u_color;
    float4 u_colorB;
    float4 u_corner;
};

float4 main(PSInUV inp) : SV_Target {
    float2 rectSize = u_rectSizeRadiusGrad.xy;
    float radius = u_rectSizeRadiusGrad.z;
    float gradient = u_rectSizeRadiusGrad.w;
    float2 halfSize = rectSize * 0.5;
    float2 local = inp.uv * rectSize - halfSize;

    float4 cr = float4(u_corner.w, u_corner.y, u_corner.x, u_corner.z) * radius;
    float dist = sdRoundBoxCorners(local, halfSize, cr);
    float aa = max(length(float2(ddx(dist), ddy(dist))), 1e-5);
    float4 tint = lerp(u_color, u_colorB, gradient < 0.0 ? inp.uv.y : gradient * inp.uv.x);
    float alpha = saturate(0.5 - dist / aa) * tint.a;
    return float4(tint.rgb, alpha);
}
#endif

#ifdef PS_CORNER_MASK
VK_BIND(1, 0) cbuffer FragCB : register(b1) {
    float4 u_rectSizeRadius;
};

float4 main(PSInUV inp) : SV_Target {
    float2 rectSize = u_rectSizeRadius.xy;
    float radius = u_rectSizeRadius.z;
    float2 halfSize = rectSize * 0.5;
    float r = min(radius, min(halfSize.x, halfSize.y));
    float2 q = abs(inp.uv * rectSize - halfSize) - halfSize + r;
    float dist = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
    float aa = max(length(float2(ddx(dist), ddy(dist))), 1e-5);
    return float4(1.0, 1.0, 1.0, saturate(0.5 - dist / aa));
}
#endif

#ifdef PS_ROUND_TEXTURE
VK_BIND(1, 0) cbuffer FragCB : register(b1) {
    float4 u_rectSizeRadiusAlpha;
    float4 u_fadeUvScale;
    float4 u_fadeColor;
    float4 u_corner;
};
VK_COMBINED VK_BIND(0, 1) Texture2D u_tex : register(t0);
VK_COMBINED VK_BIND(0, 1) SamplerState u_smp : register(s0);

float4 main(PSInUV inp) : SV_Target {
    float2 rectSize = u_rectSizeRadiusAlpha.xy;
    float radius = u_rectSizeRadiusAlpha.z;
    float uAlpha = u_rectSizeRadiusAlpha.w;
    float fade = u_fadeUvScale.x;
    float2 uvScale = u_fadeUvScale.yz;

    float2 halfSize = rectSize * 0.5;
    float2 local = inp.uv * rectSize - halfSize;

    float4 cr = float4(u_corner.w, u_corner.y, u_corner.x, u_corner.z) * radius;
    float dist = sdRoundBoxCorners(local, halfSize, cr);
    float aa = max(length(float2(ddx(dist), ddy(dist))), 1e-5);
    float mask = saturate(0.5 - dist / aa);

    float2 uv = (inp.uv - 0.5) * uvScale + 0.5;
    float4 tex = u_tex.Sample(u_smp, uv);
    if (fade > 0.0) {
        float t = saturate(1.0 - inp.uv.x / fade);
        tex.rgb = lerp(tex.rgb, u_fadeColor.rgb, t * u_fadeColor.a);
        tex.a = lerp(tex.a, u_fadeColor.a, t);
    }
    return float4(tex.rgb, tex.a * mask * uAlpha);
}
#endif

#ifdef PS_ROUND_RING
VK_BIND(1, 0) cbuffer FragCB : register(b1) {
    float4 u_rectSizeRadiusThick;
    float4 u_color;
    float4 u_color2;
    float4 u_corner;
    float4 u_fadeDash;
};

float perimeter(float2 p, float2 size, float r) {
    float w = size.x - 2.0 * r;
    float h = size.y - 2.0 * r;
    float a = 1.5707963 * r;
    if (p.x > size.x - r && p.y < r) {
        return w + r * (atan2(p.y - r, p.x - size.x + r) + 1.5707963);
    }
    if (p.x > size.x - r && p.y > size.y - r) {
        return w + a + h + r * atan2(p.y - size.y + r, p.x - size.x + r);
    }
    if (p.x < r && p.y > size.y - r) {
        return 2.0 * w + h + 2.0 * a + r * (atan2(p.y - size.y + r, p.x - r) - 1.5707963);
    }
    if (p.x < r && p.y < r) {
        float t = atan2(p.y - r, p.x - r);
        return 2.0 * w + 2.0 * h + 3.0 * a + r * (t + 6.2831853 * step(t, 0.0) - 3.1415926);
    }
    float top = p.y;
    float right = size.x - p.x;
    float bottom = size.y - p.y;
    float left = p.x;
    float edge = min(min(top, right), min(bottom, left));
    if (edge == top) return p.x - r;
    if (edge == right) return w + a + p.y - r;
    if (edge == bottom) return w + a + h + a + size.x - r - p.x;
    return 2.0 * w + h + 3.0 * a + size.y - r - p.y;
}

float4 main(PSInUV inp) : SV_Target {
    float2 rectSize = u_rectSizeRadiusThick.xy;
    float radius = u_rectSizeRadiusThick.z;
    float thickness = u_rectSizeRadiusThick.w;
    float fadeEnd = u_fadeDash.x;
    float fadeAxis = u_fadeDash.y;
    float2 dash = u_fadeDash.zw;

    float2 halfSize = rectSize * 0.5;
    float2 local = inp.uv * rectSize - halfSize;

    float4 cr = float4(u_corner.w, u_corner.y, u_corner.x, u_corner.z) * radius;
    float dist = sdRoundBoxCorners(local, halfSize, cr);
    float ring = abs(dist + thickness * 0.5) - thickness * 0.5;
    float aa = max(length(float2(ddx(dist), ddy(dist))), 1e-5);
    float4 tint = lerp(u_color, u_color2, saturate(lerp(inp.uv.y, inp.uv.x, fadeAxis) / max(fadeEnd, 1e-4)));
    float alpha = saturate(0.5 - ring / aa) * tint.a;
    if (dash.x > 0.0) {
        float r = clamp(radius - thickness * 0.5, 0.0, min(rectSize.x, rectSize.y) * 0.5);
        float2 inset = float2(thickness * 0.5, thickness * 0.5);
        float2 path = rectSize - inset * 2.0;
        float total = 2.0 * (path.x - 2.0 * r) + 2.0 * (path.y - 2.0 * r) + 6.2831853 * r;
        float count = max(1.0, floor(total / (dash.x + dash.y) + 0.5));
        float phase = perimeter(inp.uv * rectSize - inset, path, r) / (total / count);
        float on = dash.x / (dash.x + dash.y);
        float f = frac(phase);
        float soft = max(fwidth(phase), 1e-4);
        alpha *= saturate((on - f) / soft + 0.5) * saturate(f / soft + 0.5);
    }
    return float4(tint.rgb, alpha);
}
#endif

#ifdef PS_PICKER
VK_BIND(1, 0) cbuffer FragCB : register(b1) {
    float4 u_rectSizeRadiusAlpha;
    float4 u_hsvMode;
};

float3 hsv2rgb(float3 c) {
    float4 K = float4(1.0, 2.0 / 3.0, 1.0 / 3.0, 3.0);
    float3 p = abs(frac(c.xxx + K.xyz) * 6.0 - K.www);
    return c.z * lerp(K.xxx, saturate(p - K.xxx), c.y);
}

float4 main(PSInUV inp) : SV_Target {
    float2 rectSize = u_rectSizeRadiusAlpha.xy;
    float radius = u_rectSizeRadiusAlpha.z;
    float uAlpha = u_rectSizeRadiusAlpha.w;
    float hue = u_hsvMode.x;
    float sat = u_hsvMode.y;
    float val = u_hsvMode.z;
    float mode = u_hsvMode.w;

    float2 halfSize = rectSize * 0.5;
    float2 local = inp.uv * rectSize - halfSize;
    float dist = sdRoundBoxRadius(local, halfSize, radius);
    float aa = max(length(float2(ddx(dist), ddy(dist))), 1e-5);
    float mask = saturate(0.5 - dist / aa);

    float3 rgb;
    if (mode < 0.5) {
        rgb = hsv2rgb(float3(hue, inp.uv.x, 1.0 - inp.uv.y));
    } else if (mode < 1.5) {
        rgb = hsv2rgb(float3(inp.uv.x, 1.0, 1.0));
    } else {
        float2 cell = floor(inp.uv * rectSize / 5.0);
        float sum = cell.x + cell.y;
        float checker = (sum - 2.0 * floor(sum * 0.5)) < 0.5 ? 0.78 : 0.58;
        float3 base = hsv2rgb(float3(hue, sat, val));
        rgb = lerp(float3(checker, checker, checker), base, inp.uv.x);
    }
    return float4(rgb, mask * uAlpha);
}
#endif

#ifdef PS_SHADOW
VK_BIND(1, 0) cbuffer FragCB : register(b1) {
    float4 u_rectShapeSize;
    float4 u_color;
    float4 u_radiusSpread;
};

float4 main(PSInUV inp) : SV_Target {
    float2 rectSize = u_rectShapeSize.xy;
    float2 shapeSize = u_rectShapeSize.zw;
    float radius = u_radiusSpread.x;
    float spread = u_radiusSpread.y;

    float2 halfSize = rectSize * 0.5;
    float2 local = inp.uv * rectSize - halfSize;
    float dist = sdRoundBoxRadius(local, shapeSize * 0.5, radius);
    float falloff = 1.0 - smoothstep(-spread * 0.35, spread, dist);
    falloff = falloff * falloff;
    return float4(u_color.rgb, u_color.a * falloff);
}
#endif

#ifdef PS_BLOOM
VK_BIND(1, 0) cbuffer FragCB : register(b1) {
    float4 u_rect;
    float4 u_shapeRect;
    float4 u_shapeRadii;
    float4 u_color;
    float4 u_spreadIntensity;
};

float sdShape(float2 p) {
    float2 extent = u_shapeRect.zw * 0.5;
    float2 local = p - u_shapeRect.xy - extent;
    float m = min(extent.x, extent.y);
    return sdRoundBoxCorners(local, extent, min(u_shapeRadii, float4(m, m, m, m)));
}

float energy(float2 p, float spread) {
    float falloff = 1.0 - smoothstep(-spread * 0.25, spread, sdShape(p));
    return falloff * falloff;
}

float4 main(PSInUV inp) : SV_Target {
    float spread = u_spreadIntensity.x;
    float intensity = u_spreadIntensity.y;
    float2 local = u_rect.xy + inp.uv * u_rect.zw;
    float inside = sdShape(local);
    float2 tap = float2(spread * 0.28, spread * 0.28);

    float sum = energy(local + float2(-tap.x * 2.0, 0.0), spread);
    sum += energy(local + float2(-tap.x, tap.y), spread) * 2.0;
    sum += energy(local + float2(0.0, tap.y * 2.0), spread);
    sum += energy(local + float2(tap.x, tap.y), spread) * 2.0;
    sum += energy(local + float2(tap.x * 2.0, 0.0), spread);
    sum += energy(local + float2(tap.x, -tap.y), spread) * 2.0;
    sum += energy(local + float2(0.0, -tap.y * 2.0), spread);
    sum += energy(local + float2(-tap.x, -tap.y), spread) * 2.0;

    float bloom = saturate((sum / 12.0) * intensity);
    float aa = max(fwidth(inside), 1e-5);
    bloom *= saturate(0.5 + inside / aa);
    return float4(u_color.rgb, u_color.a * bloom);
}
#endif

#ifdef PS_ROUND_TEX
VK_BIND(1, 0) cbuffer FragCB : register(b1) {
    float4 u_rectSizeRadius;
    float4 u_corner;
    float4 u_tint;
};
VK_COMBINED VK_BIND(0, 1) Texture2D u_tex : register(t0);
VK_COMBINED VK_BIND(0, 1) SamplerState u_smp : register(s0);

float4 main(PSInRoundTex inp) : SV_Target {
    float2 rectSize = u_rectSizeRadius.xy;
    float radius = u_rectSizeRadius.z;
    float2 halfSize = rectSize * 0.5;
    float2 local = inp.local * rectSize - halfSize;

    float4 cr = float4(u_corner.w, u_corner.y, u_corner.x, u_corner.z) * radius;
    float dist = sdRoundBoxCorners(local, halfSize, cr);
    float aa = max(length(float2(ddx(dist), ddy(dist))), 1e-5);
    float mask = saturate(0.5 - dist / aa);
    if (mask < 0.001) discard;

    float4 texel = u_tex.Sample(u_smp, inp.uv);
    return float4(texel.rgb * u_tint.rgb, texel.a * mask * u_tint.a);
}
#endif

#ifdef PS_CHECK
VK_BIND(1, 0) cbuffer FragCB : register(b1) {
    float4 u_rect;
    float4 u_color;
    float4 u_sizeThick;
};

float segment(float2 p, float2 a, float2 b) {
    float2 pa = p - a;
    float2 ba = b - a;
    float h = saturate(dot(pa, ba) / dot(ba, ba));
    return length(pa - ba * h);
}

float4 main(PSInUV inp) : SV_Target {
    float uSize = u_sizeThick.x;
    float uThick = u_sizeThick.y;
    float2 p = (inp.uv - 0.5) * u_rect.zw;
    float2 a = float2(-0.40, 0.00) * uSize;
    float2 b = float2(-0.12, 0.28) * uSize;
    float2 c = float2(0.42, -0.30) * uSize;
    float dist = min(segment(p, a, b), segment(p, b, c)) - uThick * 0.5;
    float aa = max(length(float2(ddx(dist), ddy(dist))), 1e-5);
    float alpha = saturate(0.5 - dist / aa) * u_color.a;
    if (alpha < 0.001) discard;
    return float4(u_color.rgb, alpha);
}
#endif

#ifdef PS_ARC
VK_BIND(1, 0) cbuffer FragCB : register(b1) {
    float4 u_rect;
    float4 u_color;
    float4 u_radThickAngles;
};

float4 main(PSInUV inp) : SV_Target {
    float uRadius = u_radThickAngles.x;
    float uThick = u_radThickAngles.y;
    float2 uAngles = u_radThickAngles.zw;
    float2 p = (inp.uv - 0.5) * u_rect.zw;
    float2 dir = float2(cos(uAngles.x), sin(uAngles.x));
    float2 q = float2(abs(p.y * dir.x - p.x * dir.y), dot(p, dir));
    float2 sc = float2(sin(uAngles.y), cos(uAngles.y));
    float dist = (sc.y * q.x > sc.x * q.y ? length(q - sc * uRadius) : abs(length(q) - uRadius)) - uThick * 0.5;
    float aa = max(length(float2(ddx(dist), ddy(dist))), 1e-5);
    float alpha = saturate(0.5 - dist / aa) * u_color.a;
    if (alpha < 0.001) discard;
    return float4(u_color.rgb, alpha);
}
#endif

#ifdef PS_SHELL
VK_BIND(1, 0) cbuffer FragCB : register(b1) {
    float4 u_plate;
    float4 u_plateRadii;
    float4 u_plateColor;
    float4 u_mainRect;
    float4 u_mainRadii;
    float4 u_mainColor;
};

float shellCoverage(float2 vPos, float4 rect, float4 radii) {
    float2 extent = rect.zw * 0.5;
    float dist = sdRoundBoxCorners(vPos - rect.xy - extent, extent, radii);
    float aa = max(length(float2(ddx(dist), ddy(dist))), 1e-5);
    return saturate(0.5 - dist / aa);
}

float4 main(PSInUV inp) : SV_Target {
    float2 vPos = inp.uv;
    float mainCoverage = shellCoverage(vPos, u_mainRect, u_mainRadii);
    float mainAlpha = mainCoverage * u_mainColor.a;
    float plateAlpha = shellCoverage(vPos, u_plate, u_plateRadii) * u_plateColor.a * (1.0 - mainCoverage);
    float alpha = mainAlpha + plateAlpha;
    if (alpha < 0.001) discard;
    return float4((u_mainColor.rgb * mainAlpha + u_plateColor.rgb * plateAlpha) / alpha, alpha);
}
#endif

#ifdef PS_PAINT
VK_BIND(1, 0) cbuffer FragCB : register(b1) {
    float4 u_shape;
    float4 u_shapeRadii;
    float4 u_clip;
    float4 u_clipRadii;
    float4 u_hole;
    float4 u_holeRadii;
    float4 u_meta; // kind, opacity, dither, count
    float4 u_colors[8];
    float4 u_stops[2];
    float4 u_axis;
    float4 u_shiftCycleTileBounded;
    float4 u_frame;
    float4 u_uv;
    float4 u_tint;
    float4 u_blendInfo;
};
VK_COMBINED VK_BIND(0, 1) Texture2D u_tex : register(t0);
VK_COMBINED VK_BIND(0, 1) SamplerState u_smp : register(s0);

float getStop(int idx) {
    float4 vec = (idx < 4) ? u_stops[0] : u_stops[1];
    int c = idx & 3;
    if (c == 0) return vec.x;
    if (c == 1) return vec.y;
    if (c == 2) return vec.z;
    return vec.w;
}

float paintCoverage(float2 vPos, float4 rect, float4 radii) {
    float2 extent = rect.zw * 0.5;
    float dist = sdRoundBoxCorners(vPos - rect.xy - extent, extent, radii);
    float aa = max(length(float2(ddx(dist), ddy(dist))), 1e-5);
    return saturate(0.5 - dist / aa);
}

float4 paintRamp(float t) {
    float uShift = u_shiftCycleTileBounded.x;
    float uCycle = u_shiftCycleTileBounded.y;
    int uCount = (int) round(u_meta.w);
    t = uCycle > 0.5 ? frac(t - uShift) : saturate(t);
    float4 color = u_colors[0];
    [unroll]
    for (int i = 1; i < 8; i++) {
        if (i >= uCount) break;
        float from = getStop(i - 1);
        float span = max(getStop(i) - from, 1e-5);
        color = lerp(color, u_colors[i], saturate((t - from) / span));
    }
    return color;
}

float4 samplePaintImage(float2 vPos) {
    float uTile = u_shiftCycleTileBounded.z;
    float uBounded = u_shiftCycleTileBounded.w;
    float2 uv = (vPos - u_frame.xy) / max(u_frame.zw, float2(1e-5, 1e-5)) * u_uv.xy + u_uv.zw;
    float inside = 1.0;
    if (uTile < 0.5) {
        if (uBounded > 0.5) {
            inside = step(0.0, uv.x) * step(uv.x, 1.0) * step(0.0, uv.y) * step(uv.y, 1.0);
        }
        uint tw = 1, th = 1;
        u_tex.GetDimensions(tw, th);
        float2 halfTexel = 0.5 / max(float2((float) tw, (float) th), float2(1.0, 1.0));
        uv = clamp(uv, halfTexel, 1.0 - halfTexel);
    }
    float4 texel = u_tex.Sample(u_smp, uv) * u_tint;
    return float4(texel.rgb * texel.a, texel.a) * inside;
}

float4 main(PSInUV inp) : SV_Target {
    float2 vPos = inp.uv;
    float cover = paintCoverage(vPos, u_shape, u_shapeRadii);
    if (u_clip.z > 0.0) {
        cover *= paintCoverage(vPos, u_clip, u_clipRadii);
    }
    if (u_hole.z > 0.0) {
        cover *= 1.0 - paintCoverage(vPos, u_hole, u_holeRadii);
    }
    if (cover < 0.001) discard;

    int kind = (int) round(u_meta.x);
    float uOpacity = u_meta.y;
    float uDither = u_meta.z;
    int uBlend = (int) round(u_blendInfo.x);

    float4 color;
    if (kind == 1) {
        float2 axis = u_axis.zw - u_axis.xy;
        color = paintRamp(dot(vPos - u_axis.xy, axis) / max(dot(axis, axis), 1e-5));
    } else if (kind == 2) {
        color = paintRamp(length(vPos - u_axis.xy) / max(u_axis.z, 1e-5));
    } else if (kind == 3) {
        color = samplePaintImage(vPos);
    } else {
        color = u_colors[0];
    }
    float alpha = color.a * cover * uOpacity;
    if (alpha < 0.001) discard;
    float3 rgb = color.rgb / max(color.a, 1e-5);
    if (uDither > 0.5) {
        float noise = frac(52.9829189 * frac(dot(inp.pos.xy, float2(0.06711056, 0.00583715))));
        rgb += (noise - 0.5) / 255.0;
    }
    if (uBlend == 1) {
        return float4(lerp(float3(1.0, 1.0, 1.0), rgb, alpha), 1.0);
    } else if (uBlend == 2 || uBlend == 3) {
        return float4(rgb * alpha, alpha);
    }
    return float4(rgb, alpha);
}
#endif

#ifdef PS_DUAL_DOWN
VK_BIND(1, 0) cbuffer FragCB : register(b1) {
    float4 u_halfPixelOffset;
};
VK_COMBINED VK_BIND(0, 1) Texture2D u_tex : register(t0);
VK_COMBINED VK_BIND(0, 1) SamplerState u_smp : register(s0);

float4 main(PSInUV inp) : SV_Target {
    float2 o = u_halfPixelOffset.xy * u_halfPixelOffset.z;
    float4 sum = u_tex.SampleLevel(u_smp, inp.uv, 0.0) * 4.0;
    sum += u_tex.SampleLevel(u_smp, inp.uv - o, 0.0);
    sum += u_tex.SampleLevel(u_smp, inp.uv + o, 0.0);
    sum += u_tex.SampleLevel(u_smp, inp.uv + float2(o.x, -o.y), 0.0);
    sum += u_tex.SampleLevel(u_smp, inp.uv - float2(o.x, -o.y), 0.0);
    return float4((sum / 8.0).rgb, 1.0);
}
#endif

#ifdef PS_DUAL_UP
VK_BIND(1, 0) cbuffer FragCB : register(b1) {
    float4 u_halfPixelOffset;
};
VK_COMBINED VK_BIND(0, 1) Texture2D u_tex : register(t0);
VK_COMBINED VK_BIND(0, 1) SamplerState u_smp : register(s0);

float4 main(PSInUV inp) : SV_Target {
    float2 o = u_halfPixelOffset.xy * u_halfPixelOffset.z;
    float4 sum = u_tex.SampleLevel(u_smp, inp.uv + float2(-o.x * 2.0, 0.0), 0.0);
    sum += u_tex.SampleLevel(u_smp, inp.uv + float2(-o.x, o.y), 0.0) * 2.0;
    sum += u_tex.SampleLevel(u_smp, inp.uv + float2(0.0, o.y * 2.0), 0.0);
    sum += u_tex.SampleLevel(u_smp, inp.uv + float2(o.x, o.y), 0.0) * 2.0;
    sum += u_tex.SampleLevel(u_smp, inp.uv + float2(o.x * 2.0, 0.0), 0.0);
    sum += u_tex.SampleLevel(u_smp, inp.uv + float2(o.x, -o.y), 0.0) * 2.0;
    sum += u_tex.SampleLevel(u_smp, inp.uv + float2(0.0, -o.y * 2.0), 0.0);
    sum += u_tex.SampleLevel(u_smp, inp.uv + float2(-o.x, -o.y), 0.0) * 2.0;
    return float4((sum / 12.0).rgb, 1.0);
}
#endif

#ifdef PS_BLUR
VK_BIND(1, 0) cbuffer FragCB : register(b1) {
    float4 u_screenRectSize;
    float4 u_radiusBlurGammaDirect;
    float4 u_corner;
    float4 u_tint;
    float4 u_rect;
    float4 u_hole;
    float4 u_holeRadii;
};
VK_COMBINED VK_BIND(0, 1) Texture2D u_tex : register(t0);
VK_COMBINED VK_BIND(0, 1) SamplerState u_smp : register(s0);

float4 sampleBlurred(float2 uv, float radius, float2 screenSize) {
    float sigma = max(radius, 0.5);
    float lod = clamp(floor(log2(sigma)) - 1.0, 0.0, 6.0);
    float scale = exp2(lod);
    float sigmaLod = sigma / scale;
    float2 texel = scale / screenSize;

    float support = min(ceil(sigmaLod * 2.0), 8.0);
    int iSupport = (int) support;
    float supportSq = support * support;
    float twoSigmaSq = 2.0 * sigmaLod * sigmaLod;

    float4 sum = float4(0.0, 0.0, 0.0, 0.0);
    float norm = 0.0;
    [loop]
    for (int oy = -iSupport; oy <= iSupport; oy++) {
        [loop]
        for (int ox = -iSupport; ox <= iSupport; ox++) {
            float fx = (float) ox;
            float fy = (float) oy;
            float d2 = fx * fx + fy * fy;
            if (d2 > supportSq) continue;
            float k = exp(-d2 / twoSigmaSq);
            float2 offset = float2(fx, fy) * texel;
            sum += k * u_tex.SampleLevel(u_smp, saturate(uv + offset), lod);
            norm += k;
        }
    }
    return sum / max(norm, 1e-5);
}

float4 main(PSInUV inp) : SV_Target {
    float2 screenSize = u_screenRectSize.xy;
    float2 rectSize = u_screenRectSize.zw;
    float radius = u_radiusBlurGammaDirect.x;
    float blurRadius = u_radiusBlurGammaDirect.y;
    float direct = u_radiusBlurGammaDirect.w;

    float2 halfSize = rectSize * 0.5;
    float2 local = inp.uv * rectSize - halfSize;

    float4 cr = float4(u_corner.w, u_corner.y, u_corner.x, u_corner.z) * radius;
    float dist = sdRoundBoxCorners(local, halfSize, cr);
    float aa = max(length(float2(ddx(dist), ddy(dist))), 1e-5);
    float maskAlpha = saturate(0.5 - dist / aa);
    if (u_hole.z > 0.0) {
        float2 holeExtent = u_hole.zw * 0.5;
        float2 pos = u_rect.xy + inp.uv * u_rect.zw;
        float holeDist = sdRoundBoxCorners(pos - u_hole.xy - holeExtent, holeExtent, u_holeRadii);
        float holeAa = max(length(float2(ddx(holeDist), ddy(holeDist))), 1e-5);
        maskAlpha *= 1.0 - saturate(0.5 - holeDist / holeAa);
    }
    if (maskAlpha < 0.001) discard;

    float2 screenUV = inp.pos.xy / screenSize;
    float4 blurred = direct > 0.5 ? u_tex.Sample(u_smp, screenUV) : sampleBlurred(screenUV, blurRadius, screenSize);
    return float4(blurred.rgb * u_tint.rgb, maskAlpha * u_tint.a);
}
#endif

#ifdef PS_ICON
VK_BIND(1, 0) cbuffer FragCB : register(b1) {
    float4 u_tint;
    float4 u_iconInfo;
};

// ICON_DATA_PLACEHOLDER

float polyClaude(float2 p) {
    float d = 1e9;
    int w = 0;
    int start = 0;
    int end = CLAUDE_ENDS[0];
    [loop]
    for (int i = start; i < end; i++) {
        float2 a = CLAUDE[i];
        float2 b = CLAUDE[i + 1 == end ? start : i + 1];
        float2 e = b - a;
        float ee = dot(e, e);
        if (ee == 0.0) continue;
        float2 pa = p - a;
        float2 q = pa - e * saturate(dot(pa, e) / ee);
        d = min(d, dot(q, q));
        float c = e.x * pa.y - e.y * pa.x;
        if (a.y <= p.y) {
            if (b.y > p.y && c > 0.0) w++;
        } else if (b.y <= p.y && c < 0.0) {
            w--;
        }
    }
    return (w != 0 ? -1.0 : 1.0) * sqrt(d);
}

float polyCodex(float2 p) {
    float d = 1e9;
    int w = 0;
    int start = 0;
    [loop]
    for (int s = 0; s < 8; s++) {
        int end = CODEX_ENDS[s];
        [loop]
        for (int i = start; i < end; i++) {
            float2 a = CODEX[i];
            float2 b = CODEX[i + 1 == end ? start : i + 1];
            float2 e = b - a;
            float ee = dot(e, e);
            if (ee == 0.0) continue;
            float2 pa = p - a;
            float2 q = pa - e * saturate(dot(pa, e) / ee);
            d = min(d, dot(q, q));
            float c = e.x * pa.y - e.y * pa.x;
            if (a.y <= p.y) {
                if (b.y > p.y && c > 0.0) w++;
            } else if (b.y <= p.y && c < 0.0) {
                w--;
            }
        }
        start = end;
    }
    return (w != 0 ? -1.0 : 1.0) * sqrt(d);
}

float iconBox(float2 p, float2 a, float2 b) {
    float2 c = (a + b) * 0.5;
    float2 q = abs(p - c) - (b - a) * 0.5;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0);
}

float iconCover(float sd) {
    float aa = max(fwidth(sd), 1e-5);
    return saturate(0.5 - sd / aa);
}

float4 iconOver(float4 dst, float3 color, float alpha) {
    return float4(color * alpha + dst.rgb * (1.0 - alpha), alpha + dst.a * (1.0 - alpha));
}

float4 main(PSInUV inp) : SV_Target {
    float2 p = inp.uv;
    float4 col = float4(0.0, 0.0, 0.0, 0.0);
    int iconKind = (int) round(u_iconInfo.x);
    if (iconKind == 0) {
        col = iconOver(col, float3(0.851, 0.467, 0.341), iconCover(polyClaude(p)));
    } else if (iconKind == 1) {
        col = iconOver(col, u_tint.rgb, iconCover(polyCodex(p)));
    } else if (iconKind == 2) {
        float2 v = p * 1024.0;
        float frame = max(iconBox(v, float2(102.4, 0.0), float2(921.6, 1024.0)),
                          -iconBox(v, float2(307.2, 204.8), float2(716.8, 819.2))) / 1024.0;
        col = iconOver(col, u_tint.rgb, iconCover(frame));
        col = iconOver(col, u_tint.rgb, iconCover(iconBox(v, float2(307.2, 409.6), float2(716.8, 819.2)) / 1024.0) * 0.5);
    } else {
        float2 q = p * 800.0;
        float pink = min(iconBox(q, float2(165.29, 165.29), float2(517.36, 282.65)),
                         iconBox(q, float2(400.0, 282.65), float2(517.36, 400.0))) / 800.0;
        float blue = min(iconBox(q, float2(165.29, 282.65), float2(282.65, 634.72)),
                         iconBox(q, float2(282.65, 400.0), float2(400.0, 517.36))) / 800.0;
        float yellow = iconBox(q, float2(517.36, 400.0), float2(634.72, 634.72)) / 800.0;
        col = iconOver(col, float3(0.941, 0.565, 0.510), iconCover(pink));
        col = iconOver(col, float3(0.302, 0.604, 0.749), iconCover(blue));
        col = iconOver(col, float3(0.945, 0.745, 0.345), iconCover(yellow));
    }
    float alpha = col.a * u_tint.a;
    if (alpha < 0.002) discard;
    return float4(col.rgb / max(col.a, 1e-4), alpha);
}
#endif
