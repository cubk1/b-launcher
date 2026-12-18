#include <metal_stdlib>
using namespace metal;

static inline float safePow(float x, float n) {
    return x > 0.0f ? pow(x, n) : 0.0f;
}

static inline float sdRoundBoxCorners(float2 p, float2 b, float4 r) {
    float2 rxy = (p.x > 0.0f) ? float2(r.xy) : float2(r.zw);
    float rx = (p.y > 0.0f) ? rxy.x : rxy.y;
    float side = min(b.x, b.y);
    float pill = saturate((rx / max(side, 1e-4f) - 0.7f) / 0.3f);
    float rr = mix(min(rx * 1.5f, side), rx, pill);
    float n = mix(4.0f, 2.0f, pill);
    float2 q = abs(p) - b + rr;
    float2 m = max(q, float2(0.0f));
    float sp = safePow(m.x, n) + safePow(m.y, n);
    return min(max(q.x, q.y), 0.0f) + safePow(sp, 1.0f / n) - rr;
}

static inline float sdRoundBoxRadius(float2 p, float2 b, float r) {
    float side = min(b.x, b.y);
    float pill = saturate((r / max(side, 1e-4f) - 0.7f) / 0.3f);
    float rr = mix(min(r * 1.5f, side), r, pill);
    float n = mix(4.0f, 2.0f, pill);
    float2 q = abs(p) - b + rr;
    float2 m = max(q, float2(0.0f));
    float sp = safePow(m.x, n) + safePow(m.y, n);
    return min(max(q.x, q.y), 0.0f) + safePow(sp, 1.0f / n) - rr;
}

struct VertexUniforms {
    float4 u_ortho;
    float4 u_rect;
    float4 u_uv;
};

struct VSOutUV {
    float4 pos [[position]];
    float2 uv;
};

struct VSOutRoundTex {
    float4 pos [[position]];
    float2 local;
    float2 uv;
};

constant float2 QUAD_CORNERS[6] = {
    float2(0.0f, 1.0f), float2(1.0f, 1.0f), float2(1.0f, 0.0f),
    float2(0.0f, 1.0f), float2(1.0f, 0.0f), float2(0.0f, 0.0f),
};

constant float2 FS_CORNERS[6] = {
    float2(0.0f, 0.0f), float2(1.0f, 0.0f), float2(1.0f, 1.0f),
    float2(0.0f, 0.0f), float2(1.0f, 1.0f), float2(0.0f, 1.0f),
};

static inline float4 orthoPos(float4 o, float2 p) {
    return float4(p.x * o.x + o.z, p.y * o.y + o.w, 0.0f, 1.0f);
}

vertex VSOutUV vs_quad(uint vid [[vertex_id]], constant VertexUniforms& u [[buffer(0)]]) {
    float2 c = QUAD_CORNERS[vid];
    VSOutUV out;
    out.pos = orthoPos(u.u_ortho, u.u_rect.xy + c * u.u_rect.zw);
    out.uv = c;
    return out;
}

vertex VSOutUV vs_pos(uint vid [[vertex_id]], constant VertexUniforms& u [[buffer(0)]]) {
    float2 p = u.u_rect.xy + QUAD_CORNERS[vid] * u.u_rect.zw;
    VSOutUV out;
    out.pos = orthoPos(u.u_ortho, p);
    out.uv = p;
    return out;
}

vertex VSOutRoundTex vs_round_tex(uint vid [[vertex_id]], constant VertexUniforms& u [[buffer(0)]]) {
    float2 c = QUAD_CORNERS[vid];
    VSOutRoundTex out;
    out.pos = orthoPos(u.u_ortho, u.u_rect.xy + c * u.u_rect.zw);
    out.local = c;
    out.uv = mix(u.u_uv.xy, u.u_uv.zw, c);
    return out;
}

vertex VSOutUV vs_fullscreen(uint vid [[vertex_id]]) {
    float2 c = FS_CORNERS[vid];
    VSOutUV out;
    out.uv = c;
    out.pos = float4(c.x * 2.0f - 1.0f, 1.0f - c.y * 2.0f, 0.0f, 1.0f);
    return out;
}

struct RoundRectUniforms {
    float4 rectSizeRadiusGrad;
    float4 color;
    float4 colorB;
    float4 corner;
};

fragment float4 fs_round_rect(VSOutUV inp [[stage_in]], constant RoundRectUniforms& u [[buffer(1)]]) {
    float2 rectSize = u.rectSizeRadiusGrad.xy;
    float radius = u.rectSizeRadiusGrad.z;
    float gradient = u.rectSizeRadiusGrad.w;
    float2 halfSize = rectSize * 0.5f;
    float2 local = inp.uv * rectSize - halfSize;

    float4 cr = float4(u.corner.w, u.corner.y, u.corner.x, u.corner.z) * radius;
    float dist = sdRoundBoxCorners(local, halfSize, cr);
    float aa = max(length(float2(dfdx(dist), dfdy(dist))), 1e-5f);
    float4 tint = mix(u.color, u.colorB, float4(gradient < 0.0f ? inp.uv.y : gradient * inp.uv.x));
    float alpha = saturate(0.5f - dist / aa) * tint.a;
    return float4(tint.rgb, alpha);
}

struct CornerMaskUniforms {
    float4 rectSizeRadius;
};

fragment float4 fs_corner_mask(VSOutUV inp [[stage_in]], constant CornerMaskUniforms& u [[buffer(1)]]) {
    float2 rectSize = u.rectSizeRadius.xy;
    float radius = u.rectSizeRadius.z;
    float2 halfSize = rectSize * 0.5f;
    float r = min(radius, min(halfSize.x, halfSize.y));
    float2 q = abs(inp.uv * rectSize - halfSize) - halfSize + r;
    float dist = length(max(q, float2(0.0f))) + min(max(q.x, q.y), 0.0f) - r;
    float aa = max(length(float2(dfdx(dist), dfdy(dist))), 1e-5f);
    return float4(1.0f, 1.0f, 1.0f, saturate(0.5f - dist / aa));
}

struct RoundTextureUniforms {
    float4 rectSizeRadiusAlpha;
    float4 fadeUvScale;
    float4 fadeColor;
    float4 corner;
};

fragment float4 fs_round_texture(VSOutUV inp [[stage_in]], constant RoundTextureUniforms& u [[buffer(1)]],
                                 texture2d<float> tex [[texture(0)]], sampler smp [[sampler(0)]]) {
    float2 rectSize = u.rectSizeRadiusAlpha.xy;
    float radius = u.rectSizeRadiusAlpha.z;
    float uAlpha = u.rectSizeRadiusAlpha.w;
    float fade = u.fadeUvScale.x;
    float2 uvScale = u.fadeUvScale.yz;

    float2 halfSize = rectSize * 0.5f;
    float2 local = inp.uv * rectSize - halfSize;

    float4 cr = float4(u.corner.w, u.corner.y, u.corner.x, u.corner.z) * radius;
    float dist = sdRoundBoxCorners(local, halfSize, cr);
    float aa = max(length(float2(dfdx(dist), dfdy(dist))), 1e-5f);
    float mask = saturate(0.5f - dist / aa);

    float2 uv = (inp.uv - 0.5f) * uvScale + 0.5f;
    float4 tcol = tex.sample(smp, uv);
    if (fade > 0.0f) {
        float t = saturate(1.0f - inp.uv.x / fade);
        tcol.rgb = mix(tcol.rgb, u.fadeColor.rgb, float3(t * u.fadeColor.a));
        tcol.a = mix(tcol.a, u.fadeColor.a, t);
    }
    return float4(tcol.rgb, tcol.a * mask * uAlpha);
}

struct RoundRingUniforms {
    float4 rectSizeRadiusThick;
    float4 color;
    float4 color2;
    float4 corner;
    float4 fadeDash;
};

static inline float perimeter(float2 p, float2 size, float r) {
    float w = size.x - 2.0f * r;
    float h = size.y - 2.0f * r;
    float a = 1.5707963f * r;
    if (p.x > size.x - r && p.y < r) {
        return w + r * (atan2(p.y - r, p.x - size.x + r) + 1.5707963f);
    }
    if (p.x > size.x - r && p.y > size.y - r) {
        return w + a + h + r * atan2(p.y - size.y + r, p.x - size.x + r);
    }
    if (p.x < r && p.y > size.y - r) {
        return 2.0f * w + h + 2.0f * a + r * (atan2(p.y - size.y + r, p.x - r) - 1.5707963f);
    }
    if (p.x < r && p.y < r) {
        float t = atan2(p.y - r, p.x - r);
        return 2.0f * w + 2.0f * h + 3.0f * a + r * (t + 6.2831853f * step(t, 0.0f) - 3.1415926f);
    }
    float top = p.y;
    float right = size.x - p.x;
    float bottom = size.y - p.y;
    float left = p.x;
    float edge = min(min(top, right), min(bottom, left));
    if (edge == top) return p.x - r;
    if (edge == right) return w + a + p.y - r;
    if (edge == bottom) return w + a + h + a + size.x - r - p.x;
    return 2.0f * w + h + 3.0f * a + size.y - r - p.y;
}

fragment float4 fs_round_ring(VSOutUV inp [[stage_in]], constant RoundRingUniforms& u [[buffer(1)]]) {
    float2 rectSize = u.rectSizeRadiusThick.xy;
    float radius = u.rectSizeRadiusThick.z;
    float thickness = u.rectSizeRadiusThick.w;
    float fadeEnd = u.fadeDash.x;
    float fadeAxis = u.fadeDash.y;
    float2 dash = u.fadeDash.zw;

    float2 halfSize = rectSize * 0.5f;
    float2 local = inp.uv * rectSize - halfSize;

    float4 cr = float4(u.corner.w, u.corner.y, u.corner.x, u.corner.z) * radius;
    float dist = sdRoundBoxCorners(local, halfSize, cr);
    float ring = abs(dist + thickness * 0.5f) - thickness * 0.5f;
    float aa = max(length(float2(dfdx(dist), dfdy(dist))), 1e-5f);
    float4 tint = mix(u.color, u.color2, float4(saturate(mix(inp.uv.y, inp.uv.x, fadeAxis) / max(fadeEnd, 1e-4f))));
    float alpha = saturate(0.5f - ring / aa) * tint.a;
    if (dash.x > 0.0f) {
        float r = clamp(radius - thickness * 0.5f, 0.0f, min(rectSize.x, rectSize.y) * 0.5f);
        float2 inset = float2(thickness * 0.5f);
        float2 path = rectSize - inset * 2.0f;
        float total = 2.0f * (path.x - 2.0f * r) + 2.0f * (path.y - 2.0f * r) + 6.2831853f * r;
        float count = max(1.0f, floor(total / (dash.x + dash.y) + 0.5f));
        float phase = perimeter(inp.uv * rectSize - inset, path, r) / (total / count);
        float on = dash.x / (dash.x + dash.y);
        float f = fract(phase);
        float soft = max(fwidth(phase), 1e-4f);
        alpha *= saturate((on - f) / soft + 0.5f) * saturate(f / soft + 0.5f);
    }
    return float4(tint.rgb, alpha);
}

struct PickerUniforms {
    float4 rectSizeRadiusAlpha;
    float4 hsvMode;
};

static inline float3 hsv2rgb(float3 c) {
    float4 K = float4(1.0f, 2.0f / 3.0f, 1.0f / 3.0f, 3.0f);
    float3 p = abs(fract(c.xxx + K.xyz) * 6.0f - K.www);
    return c.z * mix(K.xxx, saturate(p - K.xxx), float3(c.y));
}

fragment float4 fs_picker(VSOutUV inp [[stage_in]], constant PickerUniforms& u [[buffer(1)]]) {
    float2 rectSize = u.rectSizeRadiusAlpha.xy;
    float radius = u.rectSizeRadiusAlpha.z;
    float uAlpha = u.rectSizeRadiusAlpha.w;
    float hue = u.hsvMode.x;
    float sat = u.hsvMode.y;
    float val = u.hsvMode.z;
    float mode = u.hsvMode.w;

    float2 halfSize = rectSize * 0.5f;
    float2 local = inp.uv * rectSize - halfSize;
    float dist = sdRoundBoxRadius(local, halfSize, radius);
    float aa = max(length(float2(dfdx(dist), dfdy(dist))), 1e-5f);
    float mask = saturate(0.5f - dist / aa);

    float3 rgb;
    if (mode < 0.5f) {
        rgb = hsv2rgb(float3(hue, inp.uv.x, 1.0f - inp.uv.y));
    } else if (mode < 1.5f) {
        rgb = hsv2rgb(float3(inp.uv.x, 1.0f, 1.0f));
    } else {
        float2 cell = floor(inp.uv * rectSize / 5.0f);
        float sum = cell.x + cell.y;
        float checker = (sum - 2.0f * floor(sum * 0.5f)) < 0.5f ? 0.78f : 0.58f;
        float3 base = hsv2rgb(float3(hue, sat, val));
        rgb = mix(float3(checker), base, float3(inp.uv.x));
    }
    return float4(rgb, mask * uAlpha);
}

struct ShadowUniforms {
    float4 rectShapeSize;
    float4 color;
    float4 radiusSpread;
};

fragment float4 fs_shadow(VSOutUV inp [[stage_in]], constant ShadowUniforms& u [[buffer(1)]]) {
    float2 rectSize = u.rectShapeSize.xy;
    float2 shapeSize = u.rectShapeSize.zw;
    float radius = u.radiusSpread.x;
    float spread = u.radiusSpread.y;

    float2 halfSize = rectSize * 0.5f;
    float2 local = inp.uv * rectSize - halfSize;
    float dist = sdRoundBoxRadius(local, shapeSize * 0.5f, radius);
    float falloff = 1.0f - smoothstep(-spread * 0.35f, spread, dist);
    falloff = falloff * falloff;
    return float4(u.color.rgb, u.color.a * falloff);
}

struct BloomUniforms {
    float4 rect;
    float4 shapeRect;
    float4 shapeRadii;
    float4 color;
    float4 spreadIntensity;
};

static inline float bloomSdShape(float2 p, float4 shapeRect, float4 shapeRadii) {
    float2 extent = shapeRect.zw * 0.5f;
    float2 local = p - shapeRect.xy - extent;
    return sdRoundBoxCorners(local, extent, min(shapeRadii, float4(min(extent.x, extent.y))));
}

static inline float bloomEnergy(float2 p, float spread, float4 shapeRect, float4 shapeRadii) {
    float falloff = 1.0f - smoothstep(-spread * 0.25f, spread, bloomSdShape(p, shapeRect, shapeRadii));
    return falloff * falloff;
}

fragment float4 fs_bloom(VSOutUV inp [[stage_in]], constant BloomUniforms& u [[buffer(1)]]) {
    float spread = u.spreadIntensity.x;
    float intensity = u.spreadIntensity.y;
    float2 local = u.rect.xy + inp.uv * u.rect.zw;
    float inside = bloomSdShape(local, u.shapeRect, u.shapeRadii);
    float2 tap = float2(spread * 0.28f);

    float sum = bloomEnergy(local + float2(-tap.x * 2.0f, 0.0f), spread, u.shapeRect, u.shapeRadii);
    sum += bloomEnergy(local + float2(-tap.x, tap.y), spread, u.shapeRect, u.shapeRadii) * 2.0f;
    sum += bloomEnergy(local + float2(0.0f, tap.y * 2.0f), spread, u.shapeRect, u.shapeRadii);
    sum += bloomEnergy(local + float2(tap.x, tap.y), spread, u.shapeRect, u.shapeRadii) * 2.0f;
    sum += bloomEnergy(local + float2(tap.x * 2.0f, 0.0f), spread, u.shapeRect, u.shapeRadii);
    sum += bloomEnergy(local + float2(tap.x, -tap.y), spread, u.shapeRect, u.shapeRadii) * 2.0f;
    sum += bloomEnergy(local + float2(0.0f, -tap.y * 2.0f), spread, u.shapeRect, u.shapeRadii);
    sum += bloomEnergy(local + float2(-tap.x, -tap.y), spread, u.shapeRect, u.shapeRadii) * 2.0f;

    float bloom = saturate((sum / 12.0f) * intensity);
    float aa = max(fwidth(inside), 1e-5f);
    bloom *= saturate(0.5f + inside / aa);
    return float4(u.color.rgb, u.color.a * bloom);
}

struct RoundTexUniforms {
    float4 rectSizeRadius;
    float4 corner;
    float4 tint;
};

fragment float4 fs_round_tex(VSOutRoundTex inp [[stage_in]], constant RoundTexUniforms& u [[buffer(1)]],
                             texture2d<float> tex [[texture(0)]], sampler smp [[sampler(0)]]) {
    float2 rectSize = u.rectSizeRadius.xy;
    float radius = u.rectSizeRadius.z;
    float2 halfSize = rectSize * 0.5f;
    float2 local = inp.local * rectSize - halfSize;

    float4 cr = float4(u.corner.w, u.corner.y, u.corner.x, u.corner.z) * radius;
    float dist = sdRoundBoxCorners(local, halfSize, cr);
    float aa = max(length(float2(dfdx(dist), dfdy(dist))), 1e-5f);
    float mask = saturate(0.5f - dist / aa);
    if (mask < 0.001f) discard_fragment();

    float4 texel = tex.sample(smp, inp.uv);
    return float4(texel.rgb * u.tint.rgb, texel.a * mask * u.tint.a);
}

struct CheckUniforms {
    float4 rect;
    float4 color;
    float4 sizeThick;
};

static inline float checkSegment(float2 p, float2 a, float2 b) {
    float2 pa = p - a;
    float2 ba = b - a;
    float h = saturate(dot(pa, ba) / dot(ba, ba));
    return length(pa - ba * h);
}

fragment float4 fs_check(VSOutUV inp [[stage_in]], constant CheckUniforms& u [[buffer(1)]]) {
    float uSize = u.sizeThick.x;
    float uThick = u.sizeThick.y;
    float2 p = (inp.uv - 0.5f) * u.rect.zw;
    float2 a = float2(-0.40f, 0.00f) * uSize;
    float2 b = float2(-0.12f, 0.28f) * uSize;
    float2 c = float2(0.42f, -0.30f) * uSize;
    float dist = min(checkSegment(p, a, b), checkSegment(p, b, c)) - uThick * 0.5f;
    float aa = max(length(float2(dfdx(dist), dfdy(dist))), 1e-5f);
    float alpha = saturate(0.5f - dist / aa) * u.color.a;
    if (alpha < 0.001f) discard_fragment();
    return float4(u.color.rgb, alpha);
}

struct ArcUniforms {
    float4 rect;
    float4 color;
    float4 radThickAngles;
};

fragment float4 fs_arc(VSOutUV inp [[stage_in]], constant ArcUniforms& u [[buffer(1)]]) {
    float uRadius = u.radThickAngles.x;
    float uThick = u.radThickAngles.y;
    float2 uAngles = u.radThickAngles.zw;
    float2 p = (inp.uv - 0.5f) * u.rect.zw;
    float2 dir = float2(cos(uAngles.x), sin(uAngles.x));
    float2 q = float2(abs(p.y * dir.x - p.x * dir.y), dot(p, dir));
    float2 sc = float2(sin(uAngles.y), cos(uAngles.y));
    float dist = (sc.y * q.x > sc.x * q.y ? length(q - sc * uRadius) : abs(length(q) - uRadius)) - uThick * 0.5f;
    float aa = max(length(float2(dfdx(dist), dfdy(dist))), 1e-5f);
    float alpha = saturate(0.5f - dist / aa) * u.color.a;
    if (alpha < 0.001f) discard_fragment();
    return float4(u.color.rgb, alpha);
}

struct ShellUniforms {
    float4 plate;
    float4 plateRadii;
    float4 plateColor;
    float4 mainRect;
    float4 mainRadii;
    float4 mainColor;
};

static inline float shapeCoverage(float2 vPos, float4 rect, float4 radii) {
    float2 extent = rect.zw * 0.5f;
    float dist = sdRoundBoxCorners(vPos - rect.xy - extent, extent, radii);
    float aa = max(length(float2(dfdx(dist), dfdy(dist))), 1e-5f);
    return saturate(0.5f - dist / aa);
}

fragment float4 fs_shell(VSOutUV inp [[stage_in]], constant ShellUniforms& u [[buffer(1)]]) {
    float2 vPos = inp.uv;
    float mainCoverage = shapeCoverage(vPos, u.mainRect, u.mainRadii);
    float mainAlpha = mainCoverage * u.mainColor.a;
    float plateAlpha = shapeCoverage(vPos, u.plate, u.plateRadii) * u.plateColor.a * (1.0f - mainCoverage);
    float alpha = mainAlpha + plateAlpha;
    if (alpha < 0.001f) discard_fragment();
    return float4((u.mainColor.rgb * mainAlpha + u.plateColor.rgb * plateAlpha) / alpha, alpha);
}

struct PaintUniforms {
    float4 shape;
    float4 shapeRadii;
    float4 clip;
    float4 clipRadii;
    float4 hole;
    float4 holeRadii;
    float4 meta;
    float4 colors[8];
    float4 stops[2];
    float4 axis;
    float4 shiftCycleTileBounded;
    float4 frame;
    float4 uv;
    float4 tint;
    float4 blendInfo;
};

static inline float getStop(constant PaintUniforms& u, int idx) {
    float4 vec = (idx < 4) ? u.stops[0] : u.stops[1];
    int c = idx & 3;
    if (c == 0) return vec.x;
    if (c == 1) return vec.y;
    if (c == 2) return vec.z;
    return vec.w;
}

static inline float4 paintRamp(constant PaintUniforms& u, float t) {
    float uShift = u.shiftCycleTileBounded.x;
    float uCycle = u.shiftCycleTileBounded.y;
    int uCount = (int) round(u.meta.w);
    t = uCycle > 0.5f ? fract(t - uShift) : saturate(t);
    float4 color = u.colors[0];
    for (int i = 1; i < 8; i++) {
        if (i >= uCount) break;
        float from = getStop(u, i - 1);
        float span = max(getStop(u, i) - from, 1e-5f);
        color = mix(color, u.colors[i], float4(saturate((t - from) / span)));
    }
    return color;
}

fragment float4 fs_paint(VSOutUV inp [[stage_in]], constant PaintUniforms& u [[buffer(1)]],
                         texture2d<float> tex [[texture(0)]], sampler smp [[sampler(0)]]) {
    float2 vPos = inp.uv;
    float cover = shapeCoverage(vPos, u.shape, u.shapeRadii);
    if (u.clip.z > 0.0f) cover *= shapeCoverage(vPos, u.clip, u.clipRadii);
    if (u.hole.z > 0.0f) cover *= 1.0f - shapeCoverage(vPos, u.hole, u.holeRadii);
    if (cover < 0.001f) discard_fragment();

    int kind = (int) round(u.meta.x);
    float uOpacity = u.meta.y;
    float uDither = u.meta.z;
    int uBlend = (int) round(u.blendInfo.x);

    float4 color;
    if (kind == 1) {
        float2 axis = u.axis.zw - u.axis.xy;
        color = paintRamp(u, dot(vPos - u.axis.xy, axis) / max(dot(axis, axis), 1e-5f));
    } else if (kind == 2) {
        color = paintRamp(u, length(vPos - u.axis.xy) / max(u.axis.z, 1e-5f));
    } else if (kind == 3) {
        float uTile = u.shiftCycleTileBounded.z;
        float uBounded = u.shiftCycleTileBounded.w;
        float2 uv = (vPos - u.frame.xy) / max(u.frame.zw, float2(1e-5f)) * u.uv.xy + u.uv.zw;
        float inside = 1.0f;
        if (uTile < 0.5f) {
            if (uBounded > 0.5f) {
                inside = step(0.0f, uv.x) * step(uv.x, 1.0f) * step(0.0f, uv.y) * step(uv.y, 1.0f);
            }
            float2 halfTexel = 0.5f / max(float2((float) tex.get_width(), (float) tex.get_height()), float2(1.0f));
            uv = clamp(uv, halfTexel, 1.0f - halfTexel);
        }
        float4 texel = tex.sample(smp, uv) * u.tint;
        color = float4(texel.rgb * texel.a, texel.a) * inside;
    } else {
        color = u.colors[0];
    }

    float alpha = color.a * cover * uOpacity;
    if (alpha < 0.001f) discard_fragment();
    float3 rgb = color.rgb / max(color.a, 1e-5f);
    if (uDither > 0.5f) {
        float noise = fract(52.9829189f * fract(dot(inp.pos.xy, float2(0.06711056f, 0.00583715f))));
        rgb += (noise - 0.5f) / 255.0f;
    }
    if (uBlend == 1) return float4(mix(float3(1.0f), rgb, float3(alpha)), 1.0f);
    if (uBlend == 2 || uBlend == 3) return float4(rgb * alpha, alpha);
    return float4(rgb, alpha);
}

struct DualBlurUniforms {
    float4 halfPixelOffset;
};

fragment float4 fs_dual_down(VSOutUV inp [[stage_in]], constant DualBlurUniforms& u [[buffer(1)]],
                             texture2d<float> tex [[texture(0)]], sampler smp [[sampler(0)]]) {
    float2 o = u.halfPixelOffset.xy * u.halfPixelOffset.z;
    float4 sum = tex.sample(smp, inp.uv, level(0.0f)) * 4.0f;
    sum += tex.sample(smp, inp.uv - o, level(0.0f));
    sum += tex.sample(smp, inp.uv + o, level(0.0f));
    sum += tex.sample(smp, inp.uv + float2(o.x, -o.y), level(0.0f));
    sum += tex.sample(smp, inp.uv - float2(o.x, -o.y), level(0.0f));
    return float4((sum / 8.0f).rgb, 1.0f);
}

fragment float4 fs_dual_up(VSOutUV inp [[stage_in]], constant DualBlurUniforms& u [[buffer(1)]],
                           texture2d<float> tex [[texture(0)]], sampler smp [[sampler(0)]]) {
    float2 o = u.halfPixelOffset.xy * u.halfPixelOffset.z;
    float4 sum = tex.sample(smp, inp.uv + float2(-o.x * 2.0f, 0.0f), level(0.0f));
    sum += tex.sample(smp, inp.uv + float2(-o.x, o.y), level(0.0f)) * 2.0f;
    sum += tex.sample(smp, inp.uv + float2(0.0f, o.y * 2.0f), level(0.0f));
    sum += tex.sample(smp, inp.uv + float2(o.x, o.y), level(0.0f)) * 2.0f;
    sum += tex.sample(smp, inp.uv + float2(o.x * 2.0f, 0.0f), level(0.0f));
    sum += tex.sample(smp, inp.uv + float2(o.x, -o.y), level(0.0f)) * 2.0f;
    sum += tex.sample(smp, inp.uv + float2(0.0f, -o.y * 2.0f), level(0.0f));
    sum += tex.sample(smp, inp.uv + float2(-o.x, -o.y), level(0.0f)) * 2.0f;
    return float4((sum / 12.0f).rgb, 1.0f);
}

struct BlurUniforms {
    float4 screenRectSize;
    float4 radiusBlurGammaDirect;
    float4 corner;
    float4 tint;
    float4 rect;
    float4 hole;
    float4 holeRadii;
};

static inline float4 sampleBlurred(texture2d<float> tex, sampler smp, float2 uv, float radius, float2 screenSize) {
    float sigma = max(radius, 0.5f);
    float lod = clamp(floor(log2(sigma)) - 1.0f, 0.0f, 6.0f);
    float scale = exp2(lod);
    float sigmaLod = sigma / scale;
    float2 texel = scale / screenSize;

    float support = min(ceil(sigmaLod * 2.0f), 8.0f);
    int iSupport = (int) support;
    float supportSq = support * support;
    float twoSigmaSq = 2.0f * sigmaLod * sigmaLod;

    float4 sum = float4(0.0f);
    float norm = 0.0f;
    for (int oy = -iSupport; oy <= iSupport; oy++) {
        for (int ox = -iSupport; ox <= iSupport; ox++) {
            float fx = (float) ox;
            float fy = (float) oy;
            float d2 = fx * fx + fy * fy;
            if (d2 > supportSq) continue;
            float k = exp(-d2 / twoSigmaSq);
            float2 offset = float2(fx, fy) * texel;
            sum += k * tex.sample(smp, saturate(uv + offset), level(lod));
            norm += k;
        }
    }
    return sum / max(norm, 1e-5f);
}

fragment float4 fs_blur(VSOutUV inp [[stage_in]], constant BlurUniforms& u [[buffer(1)]],
                        texture2d<float> tex [[texture(0)]], sampler smp [[sampler(0)]]) {
    float2 screenSize = u.screenRectSize.xy;
    float2 rectSize = u.screenRectSize.zw;
    float radius = u.radiusBlurGammaDirect.x;
    float blurRadius = u.radiusBlurGammaDirect.y;
    float direct = u.radiusBlurGammaDirect.w;

    float2 halfSize = rectSize * 0.5f;
    float2 local = inp.uv * rectSize - halfSize;

    float4 cr = float4(u.corner.w, u.corner.y, u.corner.x, u.corner.z) * radius;
    float dist = sdRoundBoxCorners(local, halfSize, cr);
    float aa = max(length(float2(dfdx(dist), dfdy(dist))), 1e-5f);
    float maskAlpha = saturate(0.5f - dist / aa);
    if (u.hole.z > 0.0f) {
        float2 holeExtent = u.hole.zw * 0.5f;
        float2 pos = u.rect.xy + inp.uv * u.rect.zw;
        float holeDist = sdRoundBoxCorners(pos - u.hole.xy - holeExtent, holeExtent, u.holeRadii);
        float holeAa = max(length(float2(dfdx(holeDist), dfdy(holeDist))), 1e-5f);
        maskAlpha *= 1.0f - saturate(0.5f - holeDist / holeAa);
    }
    if (maskAlpha < 0.001f) discard_fragment();

    float2 screenUV = inp.pos.xy / screenSize;
    float4 blurred = direct > 0.5f ? tex.sample(smp, screenUV) : sampleBlurred(tex, smp, screenUV, blurRadius, screenSize);
    return float4(blurred.rgb * u.tint.rgb, maskAlpha * u.tint.a);
}

struct IconUniforms {
    float4 tint;
    float4 iconInfo;
};

// ICON_DATA_PLACEHOLDER

static inline float polyClaude(float2 p) {
    float d = 1e9f;
    int w = 0;
    int start = 0;
    int end = CLAUDE_ENDS[0];
    for (int i = start; i < end; i++) {
        float2 a = CLAUDE[i];
        float2 b = CLAUDE[i + 1 == end ? start : i + 1];
        float2 e = b - a;
        float ee = dot(e, e);
        if (ee == 0.0f) continue;
        float2 pa = p - a;
        float2 q = pa - e * saturate(dot(pa, e) / ee);
        d = min(d, dot(q, q));
        float c = e.x * pa.y - e.y * pa.x;
        if (a.y <= p.y) {
            if (b.y > p.y && c > 0.0f) w++;
        } else if (b.y <= p.y && c < 0.0f) {
            w--;
        }
    }
    return (w != 0 ? -1.0f : 1.0f) * sqrt(d);
}

static inline float polyCodex(float2 p) {
    float d = 1e9f;
    int w = 0;
    int start = 0;
    for (int s = 0; s < 8; s++) {
        int end = CODEX_ENDS[s];
        for (int i = start; i < end; i++) {
            float2 a = CODEX[i];
            float2 b = CODEX[i + 1 == end ? start : i + 1];
            float2 e = b - a;
            float ee = dot(e, e);
            if (ee == 0.0f) continue;
            float2 pa = p - a;
            float2 q = pa - e * saturate(dot(pa, e) / ee);
            d = min(d, dot(q, q));
            float c = e.x * pa.y - e.y * pa.x;
            if (a.y <= p.y) {
                if (b.y > p.y && c > 0.0f) w++;
            } else if (b.y <= p.y && c < 0.0f) {
                w--;
            }
        }
        start = end;
    }
    return (w != 0 ? -1.0f : 1.0f) * sqrt(d);
}

static inline float iconBox(float2 p, float2 a, float2 b) {
    float2 c = (a + b) * 0.5f;
    float2 q = abs(p - c) - (b - a) * 0.5f;
    return length(max(q, float2(0.0f))) + min(max(q.x, q.y), 0.0f);
}

static inline float iconCover(float sd) {
    float aa = max(fwidth(sd), 1e-5f);
    return saturate(0.5f - sd / aa);
}

static inline float4 iconOver(float4 dst, float3 color, float alpha) {
    return float4(color * alpha + dst.rgb * (1.0f - alpha), alpha + dst.a * (1.0f - alpha));
}

fragment float4 fs_icon(VSOutUV inp [[stage_in]], constant IconUniforms& u [[buffer(1)]]) {
    float2 p = inp.uv;
    float4 col = float4(0.0f);
    int iconKind = (int) round(u.iconInfo.x);
    if (iconKind == 0) {
        col = iconOver(col, float3(0.851f, 0.467f, 0.341f), iconCover(polyClaude(p)));
    } else if (iconKind == 1) {
        col = iconOver(col, u.tint.rgb, iconCover(polyCodex(p)));
    } else if (iconKind == 2) {
        float2 v = p * 1024.0f;
        float frame = max(iconBox(v, float2(102.4f, 0.0f), float2(921.6f, 1024.0f)),
                          -iconBox(v, float2(307.2f, 204.8f), float2(716.8f, 819.2f))) / 1024.0f;
        col = iconOver(col, u.tint.rgb, iconCover(frame));
        col = iconOver(col, u.tint.rgb, iconCover(iconBox(v, float2(307.2f, 409.6f), float2(716.8f, 819.2f)) / 1024.0f) * 0.5f);
    } else {
        float2 q = p * 800.0f;
        float pink = min(iconBox(q, float2(165.29f, 165.29f), float2(517.36f, 282.65f)),
                         iconBox(q, float2(400.0f, 282.65f), float2(517.36f, 400.0f))) / 800.0f;
        float blue = min(iconBox(q, float2(165.29f, 282.65f), float2(282.65f, 634.72f)),
                         iconBox(q, float2(282.65f, 400.0f), float2(400.0f, 517.36f))) / 800.0f;
        float yellow = iconBox(q, float2(517.36f, 400.0f), float2(634.72f, 634.72f)) / 800.0f;
        col = iconOver(col, float3(0.941f, 0.565f, 0.510f), iconCover(pink));
        col = iconOver(col, float3(0.302f, 0.604f, 0.749f), iconCover(blue));
        col = iconOver(col, float3(0.945f, 0.745f, 0.345f), iconCover(yellow));
    }
    float alpha = col.a * u.tint.a;
    if (alpha < 0.002f) discard_fragment();
    return float4(col.rgb / max(col.a, 1e-4f), alpha);
}
