#pragma once

namespace ShaderUtil::detail {

    inline constexpr const char* ROUND_BOX_CORNERS = R"GLSL(float sdRoundBox(vec2 p, vec2 b, vec4 r) {
    r.xy = (p.x > 0.0) ? r.xy : r.zw;
    r.x  = (p.y > 0.0) ? r.x  : r.y;
    float side = min(b.x, b.y);
    float pill = clamp((r.x / max(side, 1e-4) - 0.7) / 0.3, 0.0, 1.0);
    float rr = mix(min(r.x * 1.5, side), r.x, pill);
    float n = mix(4.0, 2.0, pill);
    vec2 q = abs(p) - b + rr;
    vec2 m = max(q, 0.0);
    return min(max(q.x, q.y), 0.0) + pow(pow(m.x, n) + pow(m.y, n), 1.0 / n) - rr;
}
)GLSL";

    inline constexpr const char* ROUND_BOX_RADIUS = R"GLSL(float sdRoundBox(vec2 p, vec2 b, float r) {
    float side = min(b.x, b.y);
    float pill = clamp((r / max(side, 1e-4) - 0.7) / 0.3, 0.0, 1.0);
    float rr = mix(min(r * 1.5, side), r, pill);
    float n = mix(4.0, 2.0, pill);
    vec2 q = abs(p) - b + rr;
    vec2 m = max(q, 0.0);
    return min(max(q.x, q.y), 0.0) + pow(pow(m.x, n) + pow(m.y, n), 1.0 / n) - rr;
}
)GLSL";

    inline constexpr const char* QUAD_VERT = R"GLSL(#version 150 core

uniform mat4 u_proj;
uniform vec4 u_rect;

out vec2 v_uv;

void main() {
    vec2 corners[6] = vec2[6](
        vec2(0.0, 1.0), vec2(1.0, 1.0), vec2(1.0, 0.0),
        vec2(0.0, 1.0), vec2(1.0, 0.0), vec2(0.0, 0.0)
    );
    vec2 corner = corners[gl_VertexID];
    gl_Position = u_proj * vec4(u_rect.xy + corner * u_rect.zw, 0.0, 1.0);
    v_uv = corner;
}
)GLSL";

    inline constexpr const char* POS_VERT = R"GLSL(#version 150 core

uniform mat4 u_proj;
uniform vec4 u_rect;

out vec2 v_pos;

void main() {
    vec2 corners[6] = vec2[6](
        vec2(0.0, 1.0), vec2(1.0, 1.0), vec2(1.0, 0.0),
        vec2(0.0, 1.0), vec2(1.0, 0.0), vec2(0.0, 0.0)
    );
    vec2 pos = u_rect.xy + corners[gl_VertexID] * u_rect.zw;
    gl_Position = u_proj * vec4(pos, 0.0, 1.0);
    v_pos = pos;
}
)GLSL";

    inline constexpr const char* FULLSCREEN_VERT = R"GLSL(#version 150 core

out vec2 v_uv;

void main() {
    vec2 corners[6] = vec2[6](
        vec2(0.0, 0.0), vec2(1.0, 0.0), vec2(1.0, 1.0),
        vec2(0.0, 0.0), vec2(1.0, 1.0), vec2(0.0, 1.0)
    );
    vec2 corner = corners[gl_VertexID];
    v_uv = corner;
    gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";

    inline constexpr const char* CUSTOM_PRELUDE = R"GLSL(#version 150 core

uniform float u_time;
uniform vec2 u_size;
uniform vec2 u_mouse;
uniform vec4 u_accent;
uniform vec4 u_tokens[8];
uniform sampler2D u_texture0;
uniform sampler2D u_texture1;
uniform sampler2D u_texture2;
uniform sampler2D u_texture3;
uniform sampler2D u_backdropTexture;
uniform float u_hasBackdrop;
uniform vec4 u_backdropMap;
uniform float u_scale;
uniform vec4 u_shape;

in vec2 v_pos;
out vec4 fragColor;

vec4 backdrop(vec2 uv) {
    if (u_hasBackdrop < 0.5) {
        return vec4(0.0);
    }
    vec2 pos = u_shape.xy + uv * u_shape.zw;
    return texture(u_backdropTexture, vec2(pos.x * u_backdropMap.x + u_backdropMap.z,
                                           pos.y * u_backdropMap.y + u_backdropMap.w));
}
#line 0
)GLSL";

    inline constexpr const char* CUSTOM_POSTLUDE = R"GLSL(
uniform vec4 u_shapeRadii;
uniform vec4 u_clip;
uniform vec4 u_clipRadii;
uniform float u_opacity;
uniform float u_cover;

float blb_coverage(vec4 rect, vec4 radii) {
    vec2 extent = rect.zw * 0.5;
    float dist = blb_sdRoundBox(v_pos - rect.xy - extent, extent, radii);
    float aa = max(length(vec2(dFdx(dist), dFdy(dist))), 1e-5);
    return clamp(0.5 - dist / aa, 0.0, 1.0);
}

void main() {
    vec2 local = v_pos - u_shape.xy;
    vec4 color = effect(local / max(u_shape.zw, vec2(1e-5)), local);
    float cover = 1.0;
    if (u_cover > 0.5) {
        cover = blb_coverage(u_shape, u_shapeRadii);
        if (u_clip.z > 0.0) {
            cover *= blb_coverage(u_clip, u_clipRadii);
        }
    }
    float alpha = clamp(color.a, 0.0, 1.0) * cover * u_opacity;
    if (u_cover > 0.5 && alpha < 0.001) discard;
    fragColor = vec4(color.rgb, alpha);
}
)GLSL";

    inline constexpr const char* DUAL_DOWN_FRAG = R"GLSL(#version 150 core

uniform sampler2D u_source;
uniform vec2  u_halfPixel;
uniform float u_offset;

in vec2 v_uv;
out vec4 fragColor;

void main() {
    vec2 o = u_halfPixel * u_offset;
    vec4 sum = textureLod(u_source, v_uv, 0.0) * 4.0;
    sum += textureLod(u_source, v_uv - o, 0.0);
    sum += textureLod(u_source, v_uv + o, 0.0);
    sum += textureLod(u_source, v_uv + vec2(o.x, -o.y), 0.0);
    sum += textureLod(u_source, v_uv - vec2(o.x, -o.y), 0.0);
    fragColor = vec4((sum / 8.0).rgb, 1.0);
}
)GLSL";

    inline constexpr const char* DUAL_UP_FRAG = R"GLSL(#version 150 core

uniform sampler2D u_source;
uniform vec2  u_halfPixel;
uniform float u_offset;

in vec2 v_uv;
out vec4 fragColor;

void main() {
    vec2 o = u_halfPixel * u_offset;
    vec4 sum = textureLod(u_source, v_uv + vec2(-o.x * 2.0, 0.0), 0.0);
    sum += textureLod(u_source, v_uv + vec2(-o.x, o.y), 0.0) * 2.0;
    sum += textureLod(u_source, v_uv + vec2(0.0, o.y * 2.0), 0.0);
    sum += textureLod(u_source, v_uv + vec2(o.x, o.y), 0.0) * 2.0;
    sum += textureLod(u_source, v_uv + vec2(o.x * 2.0, 0.0), 0.0);
    sum += textureLod(u_source, v_uv + vec2(o.x, -o.y), 0.0) * 2.0;
    sum += textureLod(u_source, v_uv + vec2(0.0, -o.y * 2.0), 0.0);
    sum += textureLod(u_source, v_uv + vec2(-o.x, -o.y), 0.0) * 2.0;
    fragColor = vec4((sum / 12.0).rgb, 1.0);
}
)GLSL";

    inline constexpr const char* BLUR_FRAG_HEAD = R"GLSL(#version 150 core

uniform sampler2D u_screen;
uniform vec2  u_screenSize;
uniform vec2  u_rectSize;
uniform float u_radius;
uniform vec4  u_corner;
uniform float u_blurRadius;
uniform float u_gamma;
uniform vec4  u_tint;
uniform float u_direct;
uniform vec4  u_rect;
uniform vec4  u_hole;
uniform vec4  u_holeRadii;

in vec2 v_uv;
out vec4 fragColor;

vec4 sampleBlurred(vec2 uv, float radius, float gamma) {
    float sigma = max(radius, 0.5);
    float lod = clamp(floor(log2(sigma)) - 1.0, 0.0, 6.0);
    float scale = exp2(lod);
    float sigmaLod = sigma / scale;
    vec2 texel = scale / u_screenSize;

    float support = min(ceil(sigmaLod * 2.0), 8.0);
    float twoSigmaSq = 2.0 * sigmaLod * sigmaLod;

    vec4 sum = vec4(0.0);
    float norm = 0.0;
    for (float oy = -support; oy <= support; oy += 1.0) {
        for (float ox = -support; ox <= support; ox += 1.0) {
            float d2 = ox * ox + oy * oy;
            if (d2 > support * support) continue;
            float k = exp(-d2 / twoSigmaSq);
            vec2 offset = vec2(ox, oy) * texel;
            sum += k * textureLod(u_screen, clamp(uv + offset, 0.0, 1.0), lod);
            norm += k;
        }
    }
    return sum / max(norm, 1e-5);
}

)GLSL";

    inline constexpr const char* BLUR_FRAG_BODY = R"GLSL(
void main() {
    vec2 halfSize = u_rectSize * 0.5;
    vec2 local = v_uv * u_rectSize - halfSize;

    vec4 cr = vec4(u_corner.w, u_corner.y, u_corner.x, u_corner.z) * u_radius;
    float dist = sdRoundBox(local, halfSize, cr);
    float aa = max(length(vec2(dFdx(dist), dFdy(dist))), 1e-5);
    float maskAlpha = clamp(0.5 - dist / aa, 0.0, 1.0);
    if (u_hole.z > 0.0) {
        vec2 holeExtent = u_hole.zw * 0.5;
        vec2 pos = u_rect.xy + v_uv * u_rect.zw;
        float holeDist = sdRoundBox(pos - u_hole.xy - holeExtent, holeExtent, u_holeRadii);
        float holeAa = max(length(vec2(dFdx(holeDist), dFdy(holeDist))), 1e-5);
        maskAlpha *= 1.0 - clamp(0.5 - holeDist / holeAa, 0.0, 1.0);
    }
    if (maskAlpha < 0.001) discard;

    vec2 screenUV = gl_FragCoord.xy / u_screenSize;
    vec4 blurred = u_direct > 0.5 ? texture(u_screen, screenUV) : sampleBlurred(screenUV, u_blurRadius, u_gamma);

    fragColor = vec4(blurred.rgb * u_tint.rgb, maskAlpha * u_tint.a);
}
)GLSL";

    inline constexpr const char* ROUND_RECT_FRAG_HEAD = R"GLSL(#version 150 core

uniform vec2  u_rectSize;
uniform vec4  u_color;
uniform vec4  u_colorB;
uniform float u_gradient;
uniform float u_radius;
uniform vec4  u_corner;

in vec2 v_uv;
out vec4 fragColor;

)GLSL";

    inline constexpr const char* ROUND_RECT_FRAG_BODY = R"GLSL(
void main() {
    vec2 halfSize = u_rectSize * 0.5;
    vec2 local = v_uv * u_rectSize - halfSize;

    vec4 cr = vec4(u_corner.w, u_corner.y, u_corner.x, u_corner.z) * u_radius;
    float dist = sdRoundBox(local, halfSize, cr);
    float aa = max(length(vec2(dFdx(dist), dFdy(dist))), 1e-5);
    vec4 tint = mix(u_color, u_colorB, u_gradient < 0.0 ? v_uv.y : u_gradient * v_uv.x);
    float alpha = clamp(0.5 - dist / aa, 0.0, 1.0) * tint.a;

    fragColor = vec4(tint.rgb, alpha);
}
)GLSL";

    // Circular corners like the DWM corners of Windows 11. The superellipse of sdRoundBox has a
    // visibly sharper tip at a window's small radius.
    inline constexpr const char* CORNER_MASK_FRAG = R"GLSL(#version 150 core

uniform vec2  u_rectSize;
uniform float u_radius;

in vec2 v_uv;
out vec4 fragColor;

void main() {
    vec2 halfSize = u_rectSize * 0.5;
    float r = min(u_radius, min(halfSize.x, halfSize.y));
    vec2 q = abs(v_uv * u_rectSize - halfSize) - halfSize + r;
    float dist = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
    float aa = max(length(vec2(dFdx(dist), dFdy(dist))), 1e-5);
    fragColor = vec4(1.0, 1.0, 1.0, clamp(0.5 - dist / aa, 0.0, 1.0));
}
)GLSL";

    inline constexpr const char* ROUND_TEXTURE_FRAG_HEAD = R"GLSL(#version 150 core

uniform sampler2D u_texture;
uniform vec2  u_rectSize;
uniform float u_radius;
uniform float u_alpha;
uniform float u_fade;
uniform vec4  u_fadeColor;
uniform vec4  u_corner;
uniform vec2  u_uvScale;

in vec2 v_uv;
out vec4 fragColor;

)GLSL";

    inline constexpr const char* ROUND_TEXTURE_FRAG_BODY = R"GLSL(
void main() {
    vec2 halfSize = u_rectSize * 0.5;
    vec2 local = v_uv * u_rectSize - halfSize;

    vec4 cr = vec4(u_corner.w, u_corner.y, u_corner.x, u_corner.z) * u_radius;
    float dist = sdRoundBox(local, halfSize, cr);
    float aa = max(length(vec2(dFdx(dist), dFdy(dist))), 1e-5);
    float mask = clamp(0.5 - dist / aa, 0.0, 1.0);

    vec2 uv = (v_uv - 0.5) * u_uvScale + 0.5;
    vec4 tex = texture(u_texture, uv);
    if (u_fade > 0.0) {
        float t = clamp(1.0 - v_uv.x / u_fade, 0.0, 1.0);
        tex.rgb = mix(tex.rgb, u_fadeColor.rgb, t * u_fadeColor.a);
        tex.a = mix(tex.a, u_fadeColor.a, t);
    }

    fragColor = vec4(tex.rgb, tex.a * mask * u_alpha);
}
)GLSL";

    inline constexpr const char* ROUND_RING_FRAG_HEAD = R"GLSL(#version 150 core

uniform vec2  u_rectSize;
uniform vec4  u_color;
uniform vec4  u_color2;
uniform float u_radius;
uniform float u_thickness;
uniform vec4  u_corner;
uniform float u_fadeEnd;
uniform float u_fadeAxis;
uniform vec2  u_dash;

in vec2 v_uv;
out vec4 fragColor;

float perimeter(vec2 p, vec2 size, float r) {
    float w = size.x - 2.0 * r;
    float h = size.y - 2.0 * r;
    float a = 1.5707963 * r;
    if (p.x > size.x - r && p.y < r) {
        return w + r * (atan(p.y - r, p.x - size.x + r) + 1.5707963);
    }
    if (p.x > size.x - r && p.y > size.y - r) {
        return w + a + h + r * atan(p.y - size.y + r, p.x - size.x + r);
    }
    if (p.x < r && p.y > size.y - r) {
        return 2.0 * w + h + 2.0 * a + r * (atan(p.y - size.y + r, p.x - r) - 1.5707963);
    }
    if (p.x < r && p.y < r) {
        float t = atan(p.y - r, p.x - r);
        return 2.0 * w + 2.0 * h + 3.0 * a + r * (t + 6.2831853 * step(t, 0.0) - 3.1415926);
    }
    float top = p.y;
    float right = size.x - p.x;
    float bottom = size.y - p.y;
    float left = p.x;
    float edge = min(min(top, right), min(bottom, left));
    if (edge == top) {
        return p.x - r;
    }
    if (edge == right) {
        return w + a + p.y - r;
    }
    if (edge == bottom) {
        return w + a + h + a + size.x - r - p.x;
    }
    return 2.0 * w + h + 3.0 * a + size.y - r - p.y;
}

)GLSL";

    inline constexpr const char* ROUND_RING_FRAG_BODY = R"GLSL(
void main() {
    vec2 halfSize = u_rectSize * 0.5;
    vec2 local = v_uv * u_rectSize - halfSize;

    vec4 cr = vec4(u_corner.w, u_corner.y, u_corner.x, u_corner.z) * u_radius;
    float dist = sdRoundBox(local, halfSize, cr);
    float ring = abs(dist + u_thickness * 0.5) - u_thickness * 0.5;
    float aa = max(length(vec2(dFdx(dist), dFdy(dist))), 1e-5);
    vec4 tint = mix(u_color, u_color2, clamp(mix(v_uv.y, v_uv.x, u_fadeAxis) / max(u_fadeEnd, 1e-4), 0.0, 1.0));
    float alpha = clamp(0.5 - ring / aa, 0.0, 1.0) * tint.a;
    if (u_dash.x > 0.0) {
        float r = clamp(u_radius - u_thickness * 0.5, 0.0, min(u_rectSize.x, u_rectSize.y) * 0.5);
        vec2 inset = vec2(u_thickness * 0.5);
        vec2 path = u_rectSize - inset * 2.0;
        float total = 2.0 * (path.x - 2.0 * r) + 2.0 * (path.y - 2.0 * r) + 6.2831853 * r;
        float count = max(1.0, floor(total / (u_dash.x + u_dash.y) + 0.5));
        float phase = perimeter(v_uv * u_rectSize - inset, path, r) / (total / count);
        float on = u_dash.x / (u_dash.x + u_dash.y);
        float f = fract(phase);
        float soft = max(fwidth(phase), 1e-4);
        alpha *= clamp((on - f) / soft + 0.5, 0.0, 1.0) * clamp(f / soft + 0.5, 0.0, 1.0);
    }

    fragColor = vec4(tint.rgb, alpha);
}
)GLSL";

    inline constexpr const char* PICKER_FRAG_HEAD = R"GLSL(#version 150 core

uniform vec2  u_rectSize;
uniform float u_radius;
uniform float u_hue;
uniform float u_sat;
uniform float u_val;
uniform float u_mode;
uniform float u_alpha;

in vec2 v_uv;
out vec4 fragColor;

)GLSL";

    inline constexpr const char* PICKER_FRAG_BODY = R"GLSL(
vec3 hsv2rgb(vec3 c) {
    vec4 K = vec4(1.0, 2.0 / 3.0, 1.0 / 3.0, 3.0);
    vec3 p = abs(fract(c.xxx + K.xyz) * 6.0 - K.www);
    return c.z * mix(K.xxx, clamp(p - K.xxx, 0.0, 1.0), c.y);
}

void main() {
    vec2 halfSize = u_rectSize * 0.5;
    vec2 local = v_uv * u_rectSize - halfSize;
    float dist = sdRoundBox(local, halfSize, u_radius);
    float aa = max(length(vec2(dFdx(dist), dFdy(dist))), 1e-5);
    float mask = clamp(0.5 - dist / aa, 0.0, 1.0);

    vec3 rgb;
    if (u_mode < 0.5) {
        rgb = hsv2rgb(vec3(u_hue, v_uv.x, 1.0 - v_uv.y));
    } else if (u_mode < 1.5) {
        rgb = hsv2rgb(vec3(v_uv.x, 1.0, 1.0));
    } else {
        vec2 cell = floor(v_uv * u_rectSize / 5.0);
        float checker = mod(cell.x + cell.y, 2.0) < 0.5 ? 0.78 : 0.58;
        vec3 base = hsv2rgb(vec3(u_hue, u_sat, u_val));
        rgb = mix(vec3(checker), base, v_uv.x);
    }
    fragColor = vec4(rgb, mask * u_alpha);
}
)GLSL";

    inline constexpr const char* SHADOW_FRAG_HEAD = R"GLSL(#version 150 core

uniform vec2  u_rectSize;
uniform vec2  u_shapeSize;
uniform vec4  u_color;
uniform float u_radius;
uniform float u_spread;

in vec2 v_uv;
out vec4 fragColor;

)GLSL";

    inline constexpr const char* SHADOW_FRAG_BODY = R"GLSL(
void main() {
    vec2 halfSize = u_rectSize * 0.5;
    vec2 local = v_uv * u_rectSize - halfSize;
    float dist = sdRoundBox(local, u_shapeSize * 0.5, u_radius);
    float falloff = 1.0 - smoothstep(-u_spread * 0.35, u_spread, dist);
    falloff = falloff * falloff;
    fragColor = vec4(u_color.rgb, u_color.a * falloff);
}
)GLSL";

    inline constexpr const char* BLOOM_FRAG_HEAD = R"GLSL(#version 150 core

uniform vec4  u_rect;
uniform sampler2D u_data;
uniform int   u_count;
uniform float u_fill;
uniform float u_colored;
uniform vec4  u_color;
uniform float u_radius;
uniform float u_spread;
uniform float u_intensity;

in vec2 v_uv;
out vec4 fragColor;

)GLSL";

    inline constexpr const char* BLOOM_FRAG_BODY = R"GLSL(
vec4 shapeData(int index, int field) {
    return texelFetch(u_data, ivec2(field, index), 0);
}

float sdShapeIndex(vec2 p, out int index) {
    float dist = 1e9;
    index = 0;
    for (int i = 0; i < u_count; i++) {
        vec4 rect = shapeData(i, 0);
        vec2 extent = rect.zw * 0.5;
        vec2 local = p - rect.xy - extent;
        vec4 r = shapeData(i, 1);
        float d;
        if (r.x < -0.5) {
            vec2 q = abs(local) - extent;
            float box = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0);
            d = max(box, r.w - length(p - r.yz));
        } else {
            d = sdRoundBox(local, extent, min(r, vec4(min(extent.x, extent.y))));
        }
        if (d < dist) {
            dist = d;
            index = i;
        }
    }
    return dist;
}

float sdShape(vec2 p) {
    int index;
    return sdShapeIndex(p, index);
}

vec4 shapeColor(vec2 p, int index) {
    vec4 s = shapeData(index, 0);
    float t = clamp((p.y - s.y) / max(s.w, 1e-4), 0.0, 1.0);
    return mix(shapeData(index, 2), shapeData(index, 3), t);
}

float energy(vec2 p, float spread) {
    float falloff = 1.0 - smoothstep(-spread * 0.25, spread, sdShape(p));
    return falloff * falloff;
}

void main() {
    vec2 local = u_rect.xy + v_uv * u_rect.zw;
    int nearest;
    float inside = sdShapeIndex(local, nearest);
    vec4 base = u_colored > 0.5 ? shapeColor(local, nearest) : vec4(u_color.rgb, 1.0);
    if (u_fill > 0.5) {
        float edge = max(fwidth(inside), 1e-5);
        float coverage = clamp(0.5 - inside / edge, 0.0, 1.0);
        if (coverage <= 0.0) discard;
        float alpha = u_colored > 0.5 ? base.a : u_color.a;
        fragColor = vec4(base.rgb, alpha * coverage);
        return;
    }
    vec2 tap = vec2(u_spread * 0.28);

    float sum = energy(local + vec2(-tap.x * 2.0, 0.0), u_spread);
    sum += energy(local + vec2(-tap.x, tap.y), u_spread) * 2.0;
    sum += energy(local + vec2(0.0, tap.y * 2.0), u_spread);
    sum += energy(local + vec2(tap.x, tap.y), u_spread) * 2.0;
    sum += energy(local + vec2(tap.x * 2.0, 0.0), u_spread);
    sum += energy(local + vec2(tap.x, -tap.y), u_spread) * 2.0;
    sum += energy(local + vec2(0.0, -tap.y * 2.0), u_spread);
    sum += energy(local + vec2(-tap.x, -tap.y), u_spread) * 2.0;

    float bloom = sum / 12.0;
    bloom = clamp(bloom * u_intensity, 0.0, 1.0);
    float aa = max(fwidth(inside), 1e-5);
    bloom *= clamp(0.5 + inside / aa, 0.0, 1.0);
    fragColor = vec4(base.rgb, u_color.a * base.a * bloom);
}
)GLSL";

    inline constexpr const char* ROUND_TEX_VERT = R"GLSL(#version 150 core

uniform mat4 u_proj;
uniform vec4 u_rect;
uniform vec4 u_uv;

out vec2 v_local;
out vec2 v_uv;

void main() {
    vec2 corners[6] = vec2[6](
        vec2(0.0, 1.0), vec2(1.0, 1.0), vec2(1.0, 0.0),
        vec2(0.0, 1.0), vec2(1.0, 0.0), vec2(0.0, 0.0)
    );
    vec2 corner = corners[gl_VertexID];
    vec2 pos = u_rect.xy + corner * u_rect.zw;
    gl_Position = u_proj * vec4(pos, 0.0, 1.0);
    v_local = corner;
    v_uv = mix(u_uv.xy, u_uv.zw, corner);
}
)GLSL";

    inline constexpr const char* ROUND_TEX_FRAG_HEAD = R"GLSL(#version 150 core

uniform sampler2D u_tex;
uniform vec2  u_rectSize;
uniform float u_radius;
uniform vec4  u_corner;
uniform vec4  u_tint;

in vec2 v_local;
in vec2 v_uv;
out vec4 fragColor;

)GLSL";

    inline constexpr const char* ROUND_TEX_FRAG_BODY = R"GLSL(
void main() {
    vec2 halfSize = u_rectSize * 0.5;
    vec2 local = v_local * u_rectSize - halfSize;

    vec4 cr = vec4(u_corner.w, u_corner.y, u_corner.x, u_corner.z) * u_radius;
    float dist = sdRoundBox(local, halfSize, cr);
    float aa = max(length(vec2(dFdx(dist), dFdy(dist))), 1e-5);
    float mask = clamp(0.5 - dist / aa, 0.0, 1.0);
    if (mask < 0.001) discard;

    vec4 texel = texture(u_tex, v_uv);
    fragColor = vec4(texel.rgb * u_tint.rgb, texel.a * mask * u_tint.a);
}
)GLSL";

    inline constexpr const char* CHECK_FRAG = R"GLSL(#version 150 core

uniform vec4  u_rect;
uniform vec4  u_color;
uniform float u_size;
uniform float u_thickness;

in vec2 v_uv;
out vec4 fragColor;

float segment(vec2 p, vec2 a, vec2 b) {
    vec2 pa = p - a;
    vec2 ba = b - a;
    float h = clamp(dot(pa, ba) / dot(ba, ba), 0.0, 1.0);
    return length(pa - ba * h);
}

void main() {
    vec2 p = (v_uv - 0.5) * u_rect.zw;
    vec2 a = vec2(-0.40, 0.00) * u_size;
    vec2 b = vec2(-0.12, 0.28) * u_size;
    vec2 c = vec2(0.42, -0.30) * u_size;
    float dist = min(segment(p, a, b), segment(p, b, c)) - u_thickness * 0.5;
    float aa = max(length(vec2(dFdx(dist), dFdy(dist))), 1e-5);
    float alpha = clamp(0.5 - dist / aa, 0.0, 1.0) * u_color.a;
    if (alpha < 0.001) discard;
    fragColor = vec4(u_color.rgb, alpha);
}
)GLSL";

    inline constexpr const char* ARC_FRAG = R"GLSL(#version 150 core

uniform vec4  u_rect;
uniform vec4  u_color;
uniform float u_radius;
uniform float u_thickness;
uniform vec2  u_angles;

in vec2 v_uv;
out vec4 fragColor;

void main() {
    vec2 p = (v_uv - 0.5) * u_rect.zw;
    vec2 dir = vec2(cos(u_angles.x), sin(u_angles.x));
    vec2 q = vec2(abs(p.y * dir.x - p.x * dir.y), dot(p, dir));
    vec2 sc = vec2(sin(u_angles.y), cos(u_angles.y));
    float dist = (sc.y * q.x > sc.x * q.y ? length(q - sc * u_radius) : abs(length(q) - u_radius)) - u_thickness * 0.5;
    float aa = max(length(vec2(dFdx(dist), dFdy(dist))), 1e-5);
    float alpha = clamp(0.5 - dist / aa, 0.0, 1.0) * u_color.a;
    if (alpha < 0.001) discard;
    fragColor = vec4(u_color.rgb, alpha);
}
)GLSL";

    inline constexpr const char* SHELL_FRAG_HEAD = R"GLSL(#version 150 core

uniform vec4 u_plate;
uniform vec4 u_plateRadii;
uniform vec4 u_plateColor;
uniform vec4 u_main;
uniform vec4 u_mainRadii;
uniform vec4 u_mainColor;

in vec2 v_pos;
out vec4 fragColor;

)GLSL";

    inline constexpr const char* SHELL_FRAG_BODY = R"GLSL(
float coverage(vec4 rect, vec4 radii) {
    vec2 extent = rect.zw * 0.5;
    float dist = sdRoundBox(v_pos - rect.xy - extent, extent, radii);
    float aa = max(length(vec2(dFdx(dist), dFdy(dist))), 1e-5);
    return clamp(0.5 - dist / aa, 0.0, 1.0);
}

void main() {
    float mainCoverage = coverage(u_main, u_mainRadii);
    float mainAlpha = mainCoverage * u_mainColor.a;
    float plateAlpha = coverage(u_plate, u_plateRadii) * u_plateColor.a * (1.0 - mainCoverage);
    float alpha = mainAlpha + plateAlpha;
    if (alpha < 0.001) discard;
    fragColor = vec4((u_mainColor.rgb * mainAlpha + u_plateColor.rgb * plateAlpha) / alpha, alpha);
}
)GLSL";

    inline constexpr const char* PAINT_FRAG_HEAD = R"GLSL(#version 150 core

uniform vec4 u_shape;
uniform vec4 u_shapeRadii;
uniform vec4 u_clip;
uniform vec4 u_clipRadii;
uniform vec4 u_hole;
uniform vec4 u_holeRadii;
uniform int u_kind;
uniform float u_opacity;
uniform float u_dither;
uniform int u_count;
uniform vec4 u_colors[8];
uniform float u_stops[8];
uniform vec4 u_axis;
uniform float u_shift;
uniform float u_cycle;
uniform vec4 u_frame;
uniform vec4 u_uv;
uniform float u_tile;
uniform float u_bounded;
uniform vec4 u_tint;
uniform int u_blend;
uniform sampler2D u_texture;

in vec2 v_pos;
out vec4 fragColor;

)GLSL";

    inline constexpr const char* PAINT_FRAG_BODY = R"GLSL(
float coverage(vec4 rect, vec4 radii) {
    vec2 extent = rect.zw * 0.5;
    float dist = sdRoundBox(v_pos - rect.xy - extent, extent, radii);
    float aa = max(length(vec2(dFdx(dist), dFdy(dist))), 1e-5);
    return clamp(0.5 - dist / aa, 0.0, 1.0);
}

vec4 ramp(float t) {
    t = u_cycle > 0.5 ? fract(t - u_shift) : clamp(t, 0.0, 1.0);
    vec4 color = u_colors[0];
    for (int i = 1; i < 8; i++) {
        if (i >= u_count) {
            break;
        }
        float from = u_stops[i - 1];
        float span = max(u_stops[i] - from, 1e-5);
        color = mix(color, u_colors[i], clamp((t - from) / span, 0.0, 1.0));
    }
    return color;
}

vec4 sampleImage() {
    vec2 uv = (v_pos - u_frame.xy) / max(u_frame.zw, vec2(1e-5)) * u_uv.xy + u_uv.zw;
    float inside = 1.0;
    if (u_tile < 0.5) {
        if (u_bounded > 0.5) {
            inside = step(0.0, uv.x) * step(uv.x, 1.0) * step(0.0, uv.y) * step(uv.y, 1.0);
        }
        vec2 halfTexel = 0.5 / vec2(textureSize(u_texture, 0));
        uv = clamp(uv, halfTexel, 1.0 - halfTexel);
    }
    vec4 texel = texture(u_texture, uv) * u_tint;
    return vec4(texel.rgb * texel.a, texel.a) * inside;
}

void main() {
    float cover = coverage(u_shape, u_shapeRadii);
    if (u_clip.z > 0.0) {
        cover *= coverage(u_clip, u_clipRadii);
    }
    if (u_hole.z > 0.0) {
        cover *= 1.0 - coverage(u_hole, u_holeRadii);
    }
    if (cover < 0.001) discard;
    vec4 color;
    if (u_kind == 1) {
        vec2 axis = u_axis.zw - u_axis.xy;
        color = ramp(dot(v_pos - u_axis.xy, axis) / max(dot(axis, axis), 1e-5));
    } else if (u_kind == 2) {
        color = ramp(length(v_pos - u_axis.xy) / max(u_axis.z, 1e-5));
    } else if (u_kind == 3) {
        color = sampleImage();
    } else {
        color = u_colors[0];
    }
    float alpha = color.a * cover * u_opacity;
    if (alpha < 0.001) discard;
    vec3 rgb = color.rgb / max(color.a, 1e-5);
    if (u_dither > 0.5) {
        float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
        rgb += (noise - 0.5) / 255.0;
    }
    if (u_blend == 1) {
        fragColor = vec4(mix(vec3(1.0), rgb, alpha), 1.0);
    } else if (u_blend == 2 || u_blend == 3) {
        fragColor = vec4(rgb * alpha, alpha);
    } else {
        fragColor = vec4(rgb, alpha);
    }
}
)GLSL";
}
