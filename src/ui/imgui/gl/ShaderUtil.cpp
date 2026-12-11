#include "ShaderUtilInternal.h"
#include "ShaderSources.inl"
#include "IconShader.inl"
#include "../panel/UiRender.h"
#include "../theme/ThemeStyle.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace UiGL;

namespace ShaderUtil {

    namespace detail {

        std::vector<Prim> pendingPrims;
        std::vector<float> pendingExtra;
        std::unordered_map<void*, ContextObjects> contextObjects;
        std::string lastLog;
        float mvpFloats[16];
        int fbWidth;
        int fbHeight;

        namespace {
            Shader roundRectShader;
            bool roundRectFailed = false;
            Shader roundTextureShader;
            bool roundTextureFailed = false;
            Shader roundTexShader;
            bool roundTexFailed = false;
            Shader roundRingShader;
            bool roundRingFailed = false;
            Shader shadowShader;
            bool shadowFailed = false;
            Shader pickerShader;
            bool pickerFailed = false;
            Shader bloomShader;
            bool bloomFailed = false;
            Shader checkShader;
            bool checkFailed = false;
            Shader arcShader;
            bool arcFailed = false;
            Shader iconShader;
            bool iconFailed = false;
            Shader shellShader;
            bool shellFailed = false;
            Shader cornerMaskShader;
            bool cornerMaskFailed = false;
            Shader paintShader;
            bool paintFailed = false;
            GLuint shapeTexture = 0;

            GLuint compileStage(GLenum type, const char* const* sources, int count) {
                GLuint shader = CreateShader(type);
                ShaderSource(shader, count, sources, nullptr);
                CompileShader(shader);
                GLint status = 0;
                GetShaderiv(shader, UGL_COMPILE_STATUS, &status);
                if (status == 0) {
                    GLint length = 0;
                    GetShaderiv(shader, UGL_INFO_LOG_LENGTH, &length);
                    std::string log(length > 1 ? length : 1, '\0');
                    GetShaderInfoLog(shader, length, nullptr, &log[0]);
                    DeleteShader(shader);
                    fprintf(stderr, "[ShaderUtil] Compile failed: %s\n", log.c_str());
                    lastLog = log.c_str();
                    return 0;
                }
                return shader;
            }

            bool ensureRoundRectShader() {
                if (roundRectShader.program != 0) {
                    return true;
                }
                if (roundRectFailed) {
                    return false;
                }
                const char* const frag[] = {ROUND_RECT_FRAG_HEAD, ROUND_BOX_CORNERS, ROUND_RECT_FRAG_BODY};
                if (!compileShader(roundRectShader, QUAD_VERT, frag,
                                   {"u_proj", "u_rect", "u_rectSize", "u_color", "u_colorB", "u_gradient", "u_radius",
                                    "u_corner"})) {
                    roundRectFailed = true;
                    return false;
                }
                return true;
            }

            bool ensureCornerMaskShader() {
                if (cornerMaskShader.program != 0) {
                    return true;
                }
                if (cornerMaskFailed) {
                    return false;
                }
                if (!compileShader(cornerMaskShader, QUAD_VERT, CORNER_MASK_FRAG,
                                   {"u_proj", "u_rect", "u_rectSize", "u_radius"})) {
                    cornerMaskFailed = true;
                    return false;
                }
                return true;
            }

            bool ensureRoundTextureShader() {
                if (roundTextureShader.program != 0) {
                    return true;
                }
                if (roundTextureFailed) {
                    return false;
                }
                const char* const frag[] = {ROUND_TEXTURE_FRAG_HEAD, ROUND_BOX_CORNERS, ROUND_TEXTURE_FRAG_BODY};
                if (!compileShader(roundTextureShader, QUAD_VERT, frag,
                                   {"u_proj", "u_rect", "u_rectSize", "u_radius", "u_alpha", "u_fade", "u_fadeColor",
                                    "u_corner", "u_uvScale", "u_texture"})) {
                    roundTextureFailed = true;
                    return false;
                }
                return true;
            }

            bool ensureRoundRingShader() {
                if (roundRingShader.program != 0) {
                    return true;
                }
                if (roundRingFailed) {
                    return false;
                }
                const char* const frag[] = {ROUND_RING_FRAG_HEAD, ROUND_BOX_CORNERS, ROUND_RING_FRAG_BODY};
                if (!compileShader(roundRingShader, QUAD_VERT, frag,
                                   {"u_proj", "u_rect", "u_rectSize", "u_color", "u_color2", "u_radius", "u_thickness",
                                    "u_corner", "u_fadeEnd", "u_fadeAxis", "u_dash"})) {
                    roundRingFailed = true;
                    return false;
                }
                return true;
            }

            bool ensurePickerShader() {
                if (pickerShader.program != 0) {
                    return true;
                }
                if (pickerFailed) {
                    return false;
                }
                const char* const frag[] = {PICKER_FRAG_HEAD, ROUND_BOX_RADIUS, PICKER_FRAG_BODY};
                if (!compileShader(pickerShader, QUAD_VERT, frag,
                                   {"u_proj", "u_rect", "u_rectSize", "u_radius", "u_hue", "u_sat", "u_val", "u_mode",
                                    "u_alpha"})) {
                    pickerFailed = true;
                    return false;
                }
                return true;
            }

            bool ensureShadowShader() {
                if (shadowShader.program != 0) {
                    return true;
                }
                if (shadowFailed) {
                    return false;
                }
                const char* const frag[] = {SHADOW_FRAG_HEAD, ROUND_BOX_RADIUS, SHADOW_FRAG_BODY};
                if (!compileShader(shadowShader, QUAD_VERT, frag,
                                   {"u_proj", "u_rect", "u_rectSize", "u_shapeSize", "u_color", "u_radius",
                                    "u_spread"})) {
                    shadowFailed = true;
                    return false;
                }
                return true;
            }

            bool ensureBloomShader() {
                if (bloomShader.program != 0) {
                    return true;
                }
                if (bloomFailed) {
                    return false;
                }
                const char* const frag[] = {BLOOM_FRAG_HEAD, ROUND_BOX_CORNERS, BLOOM_FRAG_BODY};
                if (!compileShader(bloomShader, QUAD_VERT, frag,
                                   {"u_proj", "u_rect", "u_data", "u_count", "u_fill", "u_colored", "u_color",
                                    "u_radius", "u_spread", "u_intensity"})) {
                    bloomFailed = true;
                    return false;
                }
                return true;
            }

            bool ensureRoundTexShader() {
                if (roundTexShader.program != 0) {
                    return true;
                }
                if (roundTexFailed) {
                    return false;
                }
                const char* const frag[] = {ROUND_TEX_FRAG_HEAD, ROUND_BOX_CORNERS, ROUND_TEX_FRAG_BODY};
                if (!compileShader(roundTexShader, ROUND_TEX_VERT, frag,
                                   {"u_proj", "u_rect", "u_uv", "u_rectSize", "u_radius", "u_corner", "u_tint"})) {
                    roundTexFailed = true;
                    return false;
                }
                GLint locTex = GetUniformLocation(roundTexShader.program, "u_tex");
                UseProgram(roundTexShader.program);
                if (locTex >= 0) {
                    Uniform1i(locTex, 0);
                }
                UseProgram(0);
                return true;
            }

            bool ensureCheckShader() {
                if (checkShader.program != 0) {
                    return true;
                }
                if (checkFailed) {
                    return false;
                }
                if (!compileShader(checkShader, QUAD_VERT, CHECK_FRAG,
                                   {"u_proj", "u_rect", "u_color", "u_size", "u_thickness"})) {
                    checkFailed = true;
                    return false;
                }
                return true;
            }

            bool ensureArcShader() {
                if (arcShader.program != 0) {
                    return true;
                }
                if (arcFailed) {
                    return false;
                }
                if (!compileShader(arcShader, QUAD_VERT, ARC_FRAG,
                                   {"u_proj", "u_rect", "u_color", "u_radius", "u_thickness", "u_angles"})) {
                    arcFailed = true;
                    return false;
                }
                return true;
            }

            bool ensureIconShader() {
                if (iconShader.program != 0) {
                    return true;
                }
                if (iconFailed) {
                    return false;
                }
                const char* vert = QUAD_VERT;
                int parts = (int) (sizeof(ICON_FRAG_PARTS) / sizeof(ICON_FRAG_PARTS[0]));
                if (!compileShader(iconShader, &vert, 1, ICON_FRAG_PARTS, parts,
                                   {"u_proj", "u_rect", "u_tint", "u_icon"})) {
                    iconFailed = true;
                    return false;
                }
                return true;
            }

            bool ensureShellShader() {
                if (shellShader.program != 0) {
                    return true;
                }
                if (shellFailed) {
                    return false;
                }
                const char* const frag[] = {SHELL_FRAG_HEAD, ROUND_BOX_CORNERS, SHELL_FRAG_BODY};
                if (!compileShader(shellShader, POS_VERT, frag,
                                   {"u_proj", "u_rect", "u_plate", "u_plateRadii", "u_plateColor", "u_main",
                                    "u_mainRadii", "u_mainColor"})) {
                    shellFailed = true;
                    return false;
                }
                return true;
            }

            bool ensurePaintShader() {
                if (paintShader.program != 0) {
                    return true;
                }
                if (paintFailed) {
                    return false;
                }
                const char* const frag[] = {PAINT_FRAG_HEAD, ROUND_BOX_CORNERS, PAINT_FRAG_BODY};
                if (!compileShader(
                            paintShader, POS_VERT, frag,
                            {"u_proj",   "u_rect",      "u_shape",   "u_shapeRadii", "u_clip",   "u_clipRadii",
                             "u_hole",   "u_holeRadii", "u_kind",    "u_opacity",    "u_dither", "u_count",
                             "u_colors", "u_stops",     "u_axis",    "u_shift",      "u_cycle",  "u_frame",
                             "u_uv",     "u_tile",      "u_bounded", "u_tint",       "u_blend",  "u_texture"})) {
                    paintFailed = true;
                    return false;
                }
                return true;
            }

            void uploadBloomShape(float x, float y, float w, float h, float radius) {
                float data[16] = {x, y, w, h, radius, radius, radius, radius, 0, 0, 0, 0, 0, 0, 0, 0};
                if (shapeTexture == 0) {
                    GenTextures(1, &shapeTexture);
                }
                ActiveTexture(UGL_TEXTURE3);
                BindTexture(UGL_TEXTURE_2D, shapeTexture);
                TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_MIN_FILTER, UGL_NEAREST);
                TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_MAG_FILTER, UGL_NEAREST);
                BindBuffer(UGL_PIXEL_UNPACK_BUFFER, 0);
                PixelStorei(UGL_UNPACK_ROW_LENGTH, 0);
                PixelStorei(UGL_UNPACK_SKIP_PIXELS, 0);
                PixelStorei(UGL_UNPACK_SKIP_ROWS, 0);
                PixelStorei(UGL_UNPACK_ALIGNMENT, 4);
                TexImage2D(UGL_TEXTURE_2D, 0, UGL_RGBA32F, 4, 1, 0, UGL_RGBA, UGL_FLOAT, data);
                ActiveTexture(UGL_TEXTURE0);
                Uniform1i(bloomShader["u_data"], 3);
                Uniform1i(bloomShader["u_count"], 1);
                Uniform1f(bloomShader["u_colored"], 0.0f);
            }

            void drawRoundRect(const Prim& p) {
                if (!ensureRoundRectShader()) {
                    return;
                }
                defaultBlend();
                use(roundRectShader);
                const Shader& s = roundRectShader;
                Uniform4f(s["u_rect"], p.f[0], p.f[1], p.f[2], p.f[3]);
                Uniform2f(s["u_rectSize"], p.f[2], p.f[3]);
                uniformColor(s["u_color"], p.c[0]);
                uniformColor(s["u_colorB"], p.c[1]);
                Uniform1f(s["u_gradient"], p.f[5]);
                Uniform1f(s["u_radius"], p.f[4]);
                Uniform4f(s["u_corner"], p.f[8], p.f[7], p.f[6], p.f[9]);
                DrawArrays(UGL_TRIANGLES, 0, 6);
            }

            void drawRing(const Prim& p) {
                if (!ensureRoundRingShader()) {
                    return;
                }
                defaultBlend();
                use(roundRingShader);
                const Shader& s = roundRingShader;
                Uniform4f(s["u_rect"], p.f[0], p.f[1], p.f[2], p.f[3]);
                Uniform2f(s["u_rectSize"], p.f[2], p.f[3]);
                uniformColor(s["u_color"], p.c[0]);
                uniformColor(s["u_color2"], p.c[1]);
                Uniform1f(s["u_radius"], p.f[4]);
                Uniform1f(s["u_thickness"], std::max(0.5f, p.f[5]));
                uniformCorners(s["u_corner"], p.i[0]);
                Uniform1f(s["u_fadeEnd"], p.f[6]);
                Uniform1f(s["u_fadeAxis"], p.f[7]);
                Uniform2f(s["u_dash"], p.f[8], p.f[9]);
                DrawArrays(UGL_TRIANGLES, 0, 6);
            }

            void drawShadow(const Prim& p) {
                if (!ensureShadowShader()) {
                    return;
                }
                float spread = p.f[5];
                float pad = spread * 2.0f;
                float qx = p.f[0] - pad;
                float qy = p.f[1] - pad + p.f[6];
                float qw = p.f[2] + pad * 2.0f;
                float qh = p.f[3] + pad * 2.0f;
                defaultBlend();
                use(shadowShader);
                const Shader& s = shadowShader;
                Uniform4f(s["u_rect"], qx, qy, qw, qh);
                Uniform2f(s["u_rectSize"], qw, qh);
                Uniform2f(s["u_shapeSize"], p.f[2], p.f[3]);
                uniformColor(s["u_color"], p.c[0]);
                Uniform1f(s["u_radius"], p.f[4]);
                Uniform1f(s["u_spread"], std::max(1.0f, spread));
                DrawArrays(UGL_TRIANGLES, 0, 6);
            }

            void drawBloom(const Prim& p) {
                if (!ensureBloomShader()) {
                    return;
                }
                float spread = p.f[5];
                float pad = spread * 2.5f;
                float qx = p.f[0] - pad;
                float qy = p.f[1] - pad;
                float qw = p.f[2] + pad * 2.0f;
                float qh = p.f[3] + pad * 2.0f;
                uint32_t rgba = p.c[0];
                Enable(UGL_BLEND);
                BlendEquation(UGL_FUNC_ADD);
                if (cr(rgba) + cg(rgba) + cb(rgba) > 0.12f) {
                    BlendFunc(UGL_SRC_ALPHA, UGL_ONE);
                } else {
                    BlendFuncSeparate(UGL_SRC_ALPHA, UGL_ONE_MINUS_SRC_ALPHA, UGL_ONE, UGL_ONE_MINUS_SRC_ALPHA);
                }
                use(bloomShader);
                const Shader& s = bloomShader;
                Uniform4f(s["u_rect"], qx, qy, qw, qh);
                uploadBloomShape(p.f[0], p.f[1], p.f[2], p.f[3], p.f[4]);
                Uniform1f(s["u_fill"], 0.0f);
                uniformColor(s["u_color"], rgba);
                Uniform1f(s["u_radius"], p.f[4]);
                Uniform1f(s["u_spread"], std::max(1.0f, spread));
                Uniform1f(s["u_intensity"], std::max(0.0f, p.f[6]));
                DrawArrays(UGL_TRIANGLES, 0, 6);
                defaultBlend();
            }

            void drawPicker(const Prim& p) {
                if (!ensurePickerShader()) {
                    return;
                }
                defaultBlend();
                use(pickerShader);
                const Shader& s = pickerShader;
                Uniform4f(s["u_rect"], p.f[0], p.f[1], p.f[2], p.f[3]);
                Uniform2f(s["u_rectSize"], p.f[2], p.f[3]);
                Uniform1f(s["u_radius"], p.f[4]);
                Uniform1f(s["u_hue"], p.f[5]);
                Uniform1f(s["u_sat"], p.f[6]);
                Uniform1f(s["u_val"], p.f[7]);
                Uniform1f(s["u_mode"], p.f[8]);
                Uniform1f(s["u_alpha"], p.f[9]);
                DrawArrays(UGL_TRIANGLES, 0, 6);
            }

            void drawRoundTexture(const Prim& p) {
                if (!ensureRoundTextureShader()) {
                    return;
                }
                defaultBlend();
                ActiveTexture(UGL_TEXTURE0);
                BindTexture(UGL_TEXTURE_2D, p.tex);
                use(roundTextureShader);
                const Shader& s = roundTextureShader;
                float width = p.f[2];
                float fadeWidth = p.f[6];
                Uniform4f(s["u_rect"], p.f[0], p.f[1], p.f[2], p.f[3]);
                Uniform2f(s["u_rectSize"], p.f[2], p.f[3]);
                Uniform1f(s["u_radius"], p.f[4]);
                Uniform1f(s["u_alpha"], p.f[5]);
                Uniform1f(s["u_fade"], fadeWidth <= 0 ? 0.0f : fadeWidth / std::max(1.0f, width));
                uniformColor(s["u_fadeColor"], p.c[0]);
                uniformCorners(s["u_corner"], p.i[0]);
                Uniform2f(s["u_uvScale"], p.f[7], p.f[8]);
                Uniform1i(s["u_texture"], 0);
                DrawArrays(UGL_TRIANGLES, 0, 6);
            }

            void drawRoundTex(const Prim& p) {
                if (!ensureRoundTexShader()) {
                    return;
                }
                defaultBlend();
                ActiveTexture(UGL_TEXTURE0);
                BindTexture(UGL_TEXTURE_2D, p.tex);
                use(roundTexShader);
                const Shader& s = roundTexShader;
                Uniform4f(s["u_rect"], p.f[0], p.f[1], p.f[2], p.f[3]);
                Uniform4f(s["u_uv"], p.f[5], p.f[6], p.f[7], p.f[8]);
                Uniform2f(s["u_rectSize"], p.f[2], p.f[3]);
                Uniform1f(s["u_radius"], p.f[4]);
                uniformCorners(s["u_corner"], p.i[0]);
                uniformColor(s["u_tint"], p.c[0]);
                DrawArrays(UGL_TRIANGLES, 0, 6);
            }

            void drawCheck(const Prim& p) {
                if (!ensureCheckShader()) {
                    return;
                }
                float size = p.f[2];
                float thickness = p.f[3];
                float extent = size + thickness * 2.0f + 2.0f;
                defaultBlend();
                use(checkShader);
                const Shader& s = checkShader;
                Uniform4f(s["u_rect"], p.f[0] - extent * 0.5f, p.f[1] - extent * 0.5f, extent, extent);
                uniformColor(s["u_color"], p.c[0]);
                Uniform1f(s["u_size"], size);
                Uniform1f(s["u_thickness"], thickness);
                DrawArrays(UGL_TRIANGLES, 0, 6);
            }

            void drawArc(const Prim& p) {
                if (!ensureArcShader()) {
                    return;
                }
                float radius = p.f[2];
                float thickness = p.f[3];
                float extent = (radius + thickness + 2.0f) * 2.0f;
                defaultBlend();
                use(arcShader);
                const Shader& s = arcShader;
                Uniform4f(s["u_rect"], p.f[0] - extent * 0.5f, p.f[1] - extent * 0.5f, extent, extent);
                uniformColor(s["u_color"], p.c[0]);
                Uniform1f(s["u_radius"], radius);
                Uniform1f(s["u_thickness"], thickness);
                Uniform2f(s["u_angles"], (p.f[4] + p.f[5]) * 0.5f, std::fabs(p.f[5] - p.f[4]) * 0.5f);
                DrawArrays(UGL_TRIANGLES, 0, 6);
            }

            void drawIcon(const Prim& p) {
                if (!ensureIconShader()) {
                    return;
                }
                defaultBlend();
                use(iconShader);
                const Shader& s = iconShader;
                Uniform4f(s["u_rect"], p.f[0], p.f[1], p.f[2], p.f[2]);
                uniformColor(s["u_tint"], p.c[0]);
                Uniform1i(s["u_icon"], p.i[0]);
                DrawArrays(UGL_TRIANGLES, 0, 6);
            }

            float cornerRadius(int codes, int corner, float inner, float outer) {
                int code = (codes >> (corner * 2)) & 3;
                return code == 1 ? inner : code == 2 ? outer : 0.0f;
            }

            void shellFallback(const float* rect, int codes, float inner, float outer, uint32_t rgba) {
                float radius = std::max(inner, outer);
                float scale = radius > 0.0f ? 1.0f / radius : 0.0f;
                Prim pane = {};
                pane.kind = ROUND_RECT;
                pane.f[0] = rect[0];
                pane.f[1] = rect[1];
                pane.f[2] = rect[2];
                pane.f[3] = rect[3];
                pane.f[4] = radius;
                pane.f[6] = cornerRadius(codes, 0, inner, outer) * scale;
                pane.f[7] = cornerRadius(codes, 1, inner, outer) * scale;
                pane.f[8] = cornerRadius(codes, 2, inner, outer) * scale;
                pane.f[9] = cornerRadius(codes, 3, inner, outer) * scale;
                pane.c[0] = rgba;
                pane.c[1] = rgba;
                drawRoundRect(pane);
            }

            void drawShell(const Prim& p) {
                const float* plate = p.f;
                const float* main = p.f + 4;
                float inner = p.f[8];
                float outer = p.f[9];
                int plateCodes = p.i[0];
                int mainCodes = p.i[1];
                uint32_t plateRgba = p.c[0];
                uint32_t mainRgba = p.c[1];
                if (!ensureShellShader()) {
                    shellFallback(plate, plateCodes, inner, outer, plateRgba);
                    shellFallback(main, mainCodes, inner, outer, mainRgba);
                    return;
                }
                float x = std::min(plate[0], main[0]);
                float y = std::min(plate[1], main[1]);
                float right = std::max(plate[0] + plate[2], main[0] + main[2]);
                float bottom = std::max(plate[1] + plate[3], main[1] + main[3]);
                defaultBlend();
                use(shellShader);
                const Shader& s = shellShader;
                Uniform4f(s["u_rect"], x - 1.0f, y - 1.0f, right - x + 2.0f, bottom - y + 2.0f);
                Uniform4f(s["u_plate"], plate[0], plate[1], plate[2], plate[3]);
                Uniform4f(s["u_plateRadii"], cornerRadius(plateCodes, 3, inner, outer),
                          cornerRadius(plateCodes, 1, inner, outer), cornerRadius(plateCodes, 2, inner, outer),
                          cornerRadius(plateCodes, 0, inner, outer));
                uniformColor(s["u_plateColor"], plateRgba);
                Uniform4f(s["u_main"], main[0], main[1], main[2], main[3]);
                Uniform4f(s["u_mainRadii"], cornerRadius(mainCodes, 3, inner, outer),
                          cornerRadius(mainCodes, 1, inner, outer), cornerRadius(mainCodes, 2, inner, outer),
                          cornerRadius(mainCodes, 0, inner, outer));
                uniformColor(s["u_mainColor"], mainRgba);
                DrawArrays(UGL_TRIANGLES, 0, 6);
            }

            void paintBlend(int blend) {
                Enable(UGL_BLEND);
                BlendEquation(UGL_FUNC_ADD);
                if (blend == BLEND_MULTIPLY) {
                    BlendFuncSeparate(UGL_DST_COLOR, UGL_ZERO, UGL_ZERO, UGL_ONE);
                } else if (blend == BLEND_SCREEN) {
                    BlendFuncSeparate(UGL_ONE, UGL_ONE_MINUS_SRC_COLOR, UGL_ZERO, UGL_ONE);
                } else if (blend == BLEND_ADD) {
                    BlendFuncSeparate(UGL_ONE, UGL_ONE, UGL_ZERO, UGL_ONE);
                } else {
                    defaultBlend();
                }
            }

            void uniformShape(GLint rect, GLint radii, const float* v) {
                Uniform4f(rect, v[0], v[1], v[2], v[3]);
                Uniform4f(radii, v[7], v[5], v[6], v[4]);
            }

            Prim make(int kind) {
                Prim p;
                std::memset(&p, 0, sizeof(p));
                p.kind = kind;
                return p;
            }

            void submitShell(const float plate[4], int plateCorners, const float main[4], int mainCorners, float inner,
                             float outer, uint32_t plateRgba, uint32_t mainRgba) {
                Prim p = make(SHELL);
                for (int k = 0; k < 4; k++) {
                    p.f[k] = plate[k];
                    p.f[4 + k] = main[k];
                }
                p.f[8] = inner;
                p.f[9] = outer;
                p.i[0] = plateCorners;
                p.i[1] = mainCorners;
                p.c[0] = plateRgba;
                p.c[1] = mainRgba;
                submit(p);
            }

            void execute(const ImDrawList*, const ImDrawCmd* cmd) {
                if (!UiGL::loaded() && !UiGL::load()) {
                    return;
                }
                const Header* header = (const Header*) cmd->UserCallbackData;
                const Prim* prims = (const Prim*) (header + 1);
                const float* extra = (const float*) (prims + header->count);
                float unit = header->unit > 0.0f ? header->unit : 1.0f;
                float L = header->displayPosX / unit;
                float R = (header->displayPosX + header->displaySizeX) / unit;
                float T = header->displayPosY / unit;
                float B = (header->displayPosY + header->displaySizeY) / unit;
                float ortho[16] = {
                        2.0f / (R - L), 0.0f, 0.0f, 0.0f,  0.0f, 2.0f / (T - B),    0.0f,
                        0.0f,           0.0f, 0.0f, -1.0f, 0.0f, (R + L) / (L - R), (T + B) / (B - T),
                        0.0f,           1.0f,
                };
                std::memcpy(mvpFloats, ortho, sizeof(ortho));
                fbWidth = (int) (header->displaySizeX * header->fbScaleX);
                fbHeight = (int) (header->displaySizeY * header->fbScaleY);
                if (fbWidth <= 0 || fbHeight <= 0) {
                    return;
                }
                float clipMinX = (cmd->ClipRect.x - header->displayPosX) * header->fbScaleX;
                float clipMinY = (cmd->ClipRect.y - header->displayPosY) * header->fbScaleY;
                float clipMaxX = (cmd->ClipRect.z - header->displayPosX) * header->fbScaleX;
                float clipMaxY = (cmd->ClipRect.w - header->displayPosY) * header->fbScaleY;
                if (clipMaxX <= clipMinX || clipMaxY <= clipMinY) {
                    return;
                }
                Enable(UGL_SCISSOR_TEST);
                Scissor((int) clipMinX, (int) ((float) fbHeight - clipMaxY), (int) (clipMaxX - clipMinX),
                        (int) (clipMaxY - clipMinY));
                Disable(UGL_CULL_FACE);
                Disable(UGL_DEPTH_TEST);
                Disable(UGL_STENCIL_TEST);
                for (int i = 0; i < header->count; i++) {
                    const Prim& p = prims[i];
                    switch (p.kind) {
                        case ROUND_RECT: drawRoundRect(p); break;
                        case RING: drawRing(p); break;
                        case SHADOW: drawShadow(p); break;
                        case BLOOM: drawBloom(p); break;
                        case KAWASE: drawKawase(p, header->frame, extra); break;
                        case BLUR: drawGaussian(p, header->frame, extra); break;
                        case PICKER: drawPicker(p); break;
                        case ROUND_TEXTURE: drawRoundTexture(p); break;
                        case ROUND_TEX: drawRoundTex(p); break;
                        case CHECK: drawCheck(p); break;
                        case ARC: drawArc(p); break;
                        case ICON: drawIcon(p); break;
                        case SHELL: drawShell(p); break;
                        case PAINT: drawPaint(p, extra); break;
                        case CUSTOM: drawCustom(p, extra, header); break;
                        default: break;
                    }
                }
                UseProgram(0);
                BindVertexArray(0);
                ActiveTexture(UGL_TEXTURE0);
                defaultBlend();
            }
        }

        ContextObjects& currentObjects() {
            return contextObjects[currentContext()];
        }

        bool compileShader(Shader& out, const char* const* vertSrc, int vertCount, const char* const* fragSrc,
                           int fragCount, std::initializer_list<const char*> uniforms) {
            GLuint vs = compileStage(UGL_VERTEX_SHADER, vertSrc, vertCount);
            if (vs == 0) {
                return false;
            }
            GLuint fs = compileStage(UGL_FRAGMENT_SHADER, fragSrc, fragCount);
            if (fs == 0) {
                DeleteShader(vs);
                return false;
            }
            GLuint program = CreateProgram();
            AttachShader(program, vs);
            AttachShader(program, fs);
            LinkProgram(program);
            GLint status = 0;
            GetProgramiv(program, UGL_LINK_STATUS, &status);
            if (status == 0) {
                GLint length = 0;
                GetProgramiv(program, UGL_INFO_LOG_LENGTH, &length);
                std::string log(length > 1 ? length : 1, '\0');
                GetProgramInfoLog(program, length, nullptr, &log[0]);
                fprintf(stderr, "[ShaderUtil] Link failed: %s\n", log.c_str());
                lastLog = log.c_str();
                DeleteProgram(program);
                DeleteShader(vs);
                DeleteShader(fs);
                return false;
            }
            DetachShader(program, vs);
            DetachShader(program, fs);
            DeleteShader(vs);
            DeleteShader(fs);
            out.program = program;
            for (const char* uniform : uniforms) {
                out.loc[uniform] = GetUniformLocation(program, uniform);
            }
            return true;
        }

        bool compileShader(Shader& out, const char* vert, const char* frag,
                           std::initializer_list<const char*> uniforms) {
            return compileShader(out, &vert, 1, &frag, 1, uniforms);
        }

        void uniformColor(GLint location, uint32_t c) {
            Uniform4f(location, cr(c), cg(c), cb(c), ca(c));
        }

        void uniformCorners(GLint location, int cornerMask) {
            Uniform4f(location, (cornerMask & 4) != 0 ? 1.0f : 0.0f, (cornerMask & 2) != 0 ? 1.0f : 0.0f,
                      (cornerMask & 1) != 0 ? 1.0f : 0.0f, (cornerMask & 8) != 0 ? 1.0f : 0.0f);
        }

        void defaultBlend() {
            Enable(UGL_BLEND);
            BlendEquation(UGL_FUNC_ADD);
            BlendFuncSeparate(UGL_SRC_ALPHA, UGL_ONE_MINUS_SRC_ALPHA, UGL_ONE, UGL_ONE_MINUS_SRC_ALPHA);
        }

        GLuint contextVertexArray() {
            ContextObjects& objects = currentObjects();
            if (objects.vao == 0) {
                GenVertexArrays(1, &objects.vao);
            }
            return objects.vao;
        }

        void use(const Shader& shader) {
            UseProgram(shader.program);
            UniformMatrix4fv(shader["u_proj"], 1, UGL_FALSE, mvpFloats);
            BindVertexArray(contextVertexArray());
        }

        GLuint createGlowTexture(int w, int h) {
            GLuint id = 0;
            GenTextures(1, &id);
            ActiveTexture(UGL_TEXTURE0);
            BindTexture(UGL_TEXTURE_2D, id);
            TexImage2D(UGL_TEXTURE_2D, 0, UGL_RGBA8, w, h, 0, UGL_RGBA, UGL_UNSIGNED_BYTE, nullptr);
            TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_MIN_FILTER, UGL_LINEAR);
            TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_MAG_FILTER, UGL_LINEAR);
            TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_WRAP_S, UGL_CLAMP_TO_EDGE);
            TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_WRAP_T, UGL_CLAMP_TO_EDGE);
            return id;
        }

        Prim makeRect(int kind, float x, float y, float width, float height) {
            Prim p = make(kind);
            p.f[0] = x;
            p.f[1] = y;
            p.f[2] = width;
            p.f[3] = height;
            return p;
        }

        float styled(float radius, float width, float height) {
            return ThemeStyle::radius(radius, width, height, UiRender::transformW(1.0f));
        }

        void putShape(const Shape* shape) {
            if (shape == nullptr) {
                pendingExtra.insert(pendingExtra.end(), 8, 0.0f);
                return;
            }
            pendingExtra.insert(pendingExtra.end(), shape->rect, shape->rect + 4);
            pendingExtra.insert(pendingExtra.end(), shape->radii, shape->radii + 4);
        }

        void drawPaint(const Prim& p, const float* extra) {
            if (!ensurePaintShader()) {
                return;
            }
            const float* r = extra + p.i[0];
            int kind = (int) r[24];
            paintBlend(p.i[1]);
            use(paintShader);
            const Shader& s = paintShader;
            Uniform4f(s["u_rect"], p.f[0], p.f[1], p.f[2], p.f[3]);
            uniformShape(s["u_shape"], s["u_shapeRadii"], r);
            uniformShape(s["u_clip"], s["u_clipRadii"], r + 8);
            uniformShape(s["u_hole"], s["u_holeRadii"], r + 16);
            Uniform1i(s["u_kind"], kind);
            Uniform1f(s["u_opacity"], r[25]);
            Uniform1f(s["u_dither"], r[26]);
            Uniform1i(s["u_count"], (int) r[27]);
            Uniform4fv(s["u_colors"], PAINT_STOPS, r + 28);
            Uniform1fv(s["u_stops"], PAINT_STOPS, r + 60);
            Uniform4f(s["u_axis"], r[68], r[69], r[70], r[71]);
            Uniform1f(s["u_shift"], r[72]);
            Uniform1f(s["u_cycle"], r[73]);
            Uniform1f(s["u_tile"], r[74]);
            Uniform1f(s["u_bounded"], r[75]);
            Uniform4f(s["u_frame"], r[76], r[77], r[78], r[79]);
            Uniform4f(s["u_uv"], r[80], r[81], r[82], r[83]);
            Uniform4f(s["u_tint"], r[84], r[85], r[86], r[87]);
            Uniform1i(s["u_blend"], p.i[1]);
            Uniform1i(s["u_texture"], 4);
            ActiveTexture(UGL_TEXTURE4);
            BindTexture(UGL_TEXTURE_2D, kind == PAINT_IMAGE ? p.tex : 0);
            ActiveTexture(UGL_TEXTURE0);
            DrawArrays(UGL_TRIANGLES, 0, 6);
            if (kind == PAINT_IMAGE) {
                ActiveTexture(UGL_TEXTURE4);
                BindTexture(UGL_TEXTURE_2D, 0);
                ActiveTexture(UGL_TEXTURE0);
            }
            if (p.i[1] != BLEND_NORMAL) {
                defaultBlend();
            }
        }
    }

    void submit(const Prim& prim) {
        detail::pendingPrims.push_back(prim);
    }

    bool pending() {
        return !detail::pendingPrims.empty();
    }

    void flush(ImDrawList* drawList) {
        if (detail::pendingPrims.empty() || drawList == nullptr) {
            detail::pendingPrims.clear();
            detail::pendingExtra.clear();
            return;
        }
        ImGuiIO& io = ImGui::GetIO();
        ImGuiViewport* viewport = ImGui::GetMainViewport();
        Header header;
        header.displayPosX = viewport->Pos.x;
        header.displayPosY = viewport->Pos.y;
        header.displaySizeX = io.DisplaySize.x;
        header.displaySizeY = io.DisplaySize.y;
        header.fbScaleX = io.DisplayFramebufferScale.x;
        header.fbScaleY = io.DisplayFramebufferScale.y;
        header.unit = UiRender::unit();
        header.frame = ImGui::GetFrameCount();
        header.count = (int) detail::pendingPrims.size();
        header.extra = (int) detail::pendingExtra.size();
        size_t primBytes = sizeof(Prim) * detail::pendingPrims.size();
        std::vector<unsigned char> payload(sizeof(Header) + primBytes + sizeof(float) * detail::pendingExtra.size());
        std::memcpy(payload.data(), &header, sizeof(Header));
        std::memcpy(payload.data() + sizeof(Header), detail::pendingPrims.data(), primBytes);
        if (!detail::pendingExtra.empty()) {
            std::memcpy(payload.data() + sizeof(Header) + primBytes, detail::pendingExtra.data(),
                        sizeof(float) * detail::pendingExtra.size());
        }
        drawList->AddCallback(detail::execute, payload.data(), payload.size());
        drawList->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
        detail::pendingPrims.clear();
        detail::pendingExtra.clear();
    }

    void rect(float x, float y, float width, float height, uint32_t rgba) {
        roundRect(x, y, width, height, 0, rgba, 0);
    }

    void roundRect(float x, float y, float width, float height, float radius, uint32_t rgba) {
        roundRect(x, y, width, height, radius, rgba, 0xF);
    }

    void roundRect(float x, float y, float width, float height, float radius, uint32_t rgba, int cornerMask) {
        roundRect(x, y, width, height, radius, rgba, rgba, 0.0f, cornerMask);
    }

    void roundRect(float x, float y, float width, float height, float radius, uint32_t rgba, uint32_t rgbaB,
                   float gradient, int cornerMask) {
        roundRectRadii(x, y, width, height, radius, rgba, rgbaB, gradient, (cornerMask & 1) != 0 ? 1.0f : 0.0f,
                       (cornerMask & 2) != 0 ? 1.0f : 0.0f, (cornerMask & 4) != 0 ? 1.0f : 0.0f,
                       (cornerMask & 8) != 0 ? 1.0f : 0.0f);
    }

    void roundRectRadii(float x, float y, float width, float height, float radius, uint32_t rgba, uint32_t rgbaB,
                        float gradient, float topLeft, float topRight, float bottomLeft, float bottomRight) {
        Prim p = detail::makeRect(ROUND_RECT, x, y, width, height);
        p.f[4] = detail::styled(radius, width, height);
        p.f[5] = gradient;
        p.f[6] = topLeft;
        p.f[7] = topRight;
        p.f[8] = bottomLeft;
        p.f[9] = bottomRight;
        p.c[0] = rgba;
        p.c[1] = rgbaB;
        submit(p);
    }

    void roundRectRing(float x, float y, float width, float height, float radius, float thickness, uint32_t rgba,
                       int cornerMask) {
        roundRectRing(x, y, width, height, radius, thickness, rgba, rgba, cornerMask);
    }

    void roundRectRing(float x, float y, float width, float height, float radius, float thickness, uint32_t rgbaTop,
                       uint32_t rgbaBottom, int cornerMask) {
        roundRectRing(x, y, width, height, radius, thickness, rgbaTop, rgbaBottom, cornerMask, 1.0f, false);
    }

    void roundRectRing(float x, float y, float width, float height, float radius, float thickness, uint32_t rgbaTop,
                       uint32_t rgbaBottom, int cornerMask, float fadeEnd, bool horizontal) {
        roundRectRing(x, y, width, height, radius, thickness, rgbaTop, rgbaBottom, cornerMask, fadeEnd, horizontal,
                      0.0f, 0.0f);
    }

    void roundRectRing(float x, float y, float width, float height, float radius, float thickness, uint32_t rgbaTop,
                       uint32_t rgbaBottom, int cornerMask, float fadeEnd, bool horizontal, float dash, float gap) {
        Prim p = detail::makeRect(RING, x, y, width, height);
        p.f[4] = detail::styled(radius, width, height);
        p.f[5] = thickness;
        p.f[6] = fadeEnd;
        p.f[7] = horizontal ? 1.0f : 0.0f;
        p.f[8] = dash;
        p.f[9] = gap;
        p.c[0] = rgbaTop;
        p.c[1] = rgbaBottom;
        p.i[0] = cornerMask;
        submit(p);
    }

    void roundRectShadow(float x, float y, float width, float height, float radius, float spread, float offsetY,
                         uint32_t rgba) {
        Prim p = detail::makeRect(SHADOW, x, y, width, height);
        p.f[4] = detail::styled(radius, width, height);
        p.f[5] = spread;
        p.f[6] = offsetY;
        p.c[0] = rgba;
        submit(p);
    }

    void roundRectBloom(float x, float y, float width, float height, float radius, float spread, float intensity,
                        uint32_t rgba) {
        Prim p = detail::makeRect(BLOOM, x, y, width, height);
        p.f[4] = detail::styled(radius, width, height);
        p.f[5] = spread;
        p.f[6] = intensity;
        p.c[0] = rgba;
        submit(p);
    }

    void pickerSurface(float x, float y, float width, float height, float radius, float hue, int mode, float alpha) {
        pickerSurface(x, y, width, height, radius, hue, 1.0f, 1.0f, mode, alpha);
    }

    void pickerSurface(float x, float y, float width, float height, float radius, float hue, float sat, float val,
                       int mode, float alpha) {
        Prim p = detail::makeRect(PICKER, x, y, width, height);
        p.f[4] = detail::styled(radius, width, height);
        p.f[5] = hue;
        p.f[6] = sat;
        p.f[7] = val;
        p.f[8] = (float) mode;
        p.f[9] = alpha;
        submit(p);
    }

    void roundTexture(uint32_t texture, float x, float y, float width, float height, float radius, int cornerMask,
                      float alpha, float fadeWidth, uint32_t fadeRgba, float uvScaleX, float uvScaleY) {
        Prim p = detail::makeRect(ROUND_TEXTURE, x, y, width, height);
        p.f[4] = detail::styled(radius, width, height);
        p.f[5] = alpha;
        p.f[6] = fadeWidth;
        p.f[7] = uvScaleX;
        p.f[8] = uvScaleY;
        p.c[0] = fadeRgba;
        p.i[0] = cornerMask;
        p.tex = texture;
        submit(p);
    }

    void roundTex(float x, float y, float width, float height, float radius, uint32_t texture, float u0, float v0,
                  float u1, float v1, uint32_t tintRgba) {
        roundTex(x, y, width, height, radius, texture, u0, v0, u1, v1, tintRgba, 0xF);
    }

    void roundTex(float x, float y, float width, float height, float radius, uint32_t texture, float u0, float v0,
                  float u1, float v1, uint32_t tintRgba, int cornerMask) {
        Prim p = detail::makeRect(ROUND_TEX, x, y, width, height);
        p.f[4] = detail::styled(radius, width, height);
        p.f[5] = u0;
        p.f[6] = v0;
        p.f[7] = u1;
        p.f[8] = v1;
        p.c[0] = tintRgba;
        p.i[0] = cornerMask;
        p.tex = texture;
        submit(p);
    }

    void checkMark(float cx, float cy, float size, float thickness, uint32_t rgba) {
        Prim p = detail::make(CHECK);
        p.f[0] = cx;
        p.f[1] = cy;
        p.f[2] = size;
        p.f[3] = thickness;
        p.c[0] = rgba;
        submit(p);
    }

    void arc(float cx, float cy, float radius, float thickness, float from, float to, uint32_t rgba) {
        Prim p = detail::make(ARC);
        p.f[0] = cx;
        p.f[1] = cy;
        p.f[2] = radius;
        p.f[3] = thickness;
        p.f[4] = from;
        p.f[5] = to;
        p.c[0] = rgba;
        submit(p);
    }

    void icon(float x, float y, float size, int kind, uint32_t rgba) {
        Prim p = detail::make(ICON);
        p.f[0] = x;
        p.f[1] = y;
        p.f[2] = size;
        p.i[0] = kind;
        p.c[0] = rgba;
        submit(p);
    }

    void shell(float x, float y, float width, float height, float split, float radius, uint32_t plateRgba,
               uint32_t mainRgba) {
        shell(x, y, width, height, split, radius, plateRgba, mainRgba, radius);
    }

    void shell(float x, float y, float width, float height, float split, float radius, uint32_t plateRgba,
               uint32_t mainRgba, float outerRadius) {
        float inner = detail::styled(radius, width - split, height);
        float outer = detail::styled(outerRadius, width, height);
        float plate[4] = {x, y, split + inner * 2.0f, height};
        float main[4] = {x + split, y, width - split, height};
        detail::submitShell(plate, SHELL_OUTER << 0 | SHELL_OUTER << 4, main,
                            SHELL_INNER << 0 | SHELL_OUTER << 2 | SHELL_INNER << 4 | SHELL_OUTER << 6, inner, outer,
                            plateRgba, mainRgba);
    }

    void shellPanes(const float plate[4], int plateCorners, const float main[4], int mainCorners, float inner,
                    float outer, uint32_t plateRgba, uint32_t mainRgba) {
        float width = std::max(plate[0] + plate[2], main[0] + main[2]) - std::min(plate[0], main[0]);
        float height = std::max(plate[1] + plate[3], main[1] + main[3]) - std::min(plate[1], main[1]);
        detail::submitShell(plate, plateCorners, main, mainCorners, detail::styled(inner, main[2], main[3]),
                            detail::styled(outer, width, height), plateRgba, mainRgba);
    }

    float styledRadius(float radius, float width, float height) {
        return detail::styled(radius, width, height);
    }

    Shape roundShape(float x, float y, float width, float height, float radius, int cornerMask) {
        float r = detail::styled(radius, width, height);
        return {{x, y, width, height},
                {(cornerMask & 1) != 0 ? r : 0.0f, (cornerMask & 2) != 0 ? r : 0.0f, (cornerMask & 4) != 0 ? r : 0.0f,
                 (cornerMask & 8) != 0 ? r : 0.0f}};
    }

    Shape paneShape(const float rect[4], int codes, float inner, float outer) {
        return {{rect[0], rect[1], rect[2], rect[3]},
                {detail::cornerRadius(codes, 0, inner, outer), detail::cornerRadius(codes, 1, inner, outer),
                 detail::cornerRadius(codes, 2, inner, outer), detail::cornerRadius(codes, 3, inner, outer)}};
    }

    void paint(const Shape& shape, const Shape* clip, const Shape* hole, const Paint& paint) {
        float left = shape.rect[0];
        float top = shape.rect[1];
        float right = left + shape.rect[2];
        float bottom = top + shape.rect[3];
        if (clip != nullptr) {
            left = std::max(left, clip->rect[0]);
            top = std::max(top, clip->rect[1]);
            right = std::min(right, clip->rect[0] + clip->rect[2]);
            bottom = std::min(bottom, clip->rect[1] + clip->rect[3]);
        }
        if (right <= left || bottom <= top || paint.opacity <= 0.0f) {
            return;
        }
        Prim p = detail::makeRect(PAINT, left - 1.0f, top - 1.0f, right - left + 2.0f, bottom - top + 2.0f);
        p.i[0] = (int) detail::pendingExtra.size();
        p.i[1] = paint.blend;
        p.tex = paint.texture;
        detail::putShape(&shape);
        detail::putShape(clip);
        detail::putShape(hole);
        int count = std::clamp(paint.count, 1, PAINT_STOPS);
        detail::pendingExtra.insert(
                detail::pendingExtra.end(),
                {(float) paint.kind, std::min(1.0f, paint.opacity), paint.dither ? 1.0f : 0.0f, (float) count});
        for (int k = 0; k < PAINT_STOPS; k++) {
            uint32_t c = paint.colors[std::min(k, count - 1)];
            float a = detail::ca(c);
            detail::pendingExtra.insert(detail::pendingExtra.end(),
                                        {detail::cr(c) * a, detail::cg(c) * a, detail::cb(c) * a, a});
        }
        for (int k = 0; k < PAINT_STOPS; k++) {
            detail::pendingExtra.push_back(paint.stops[std::min(k, count - 1)]);
        }
        detail::pendingExtra.insert(detail::pendingExtra.end(), paint.axis, paint.axis + 4);
        detail::pendingExtra.insert(
                detail::pendingExtra.end(),
                {paint.shift, paint.cycle ? 1.0f : 0.0f, paint.tile ? 1.0f : 0.0f, paint.bounded ? 1.0f : 0.0f});
        detail::pendingExtra.insert(detail::pendingExtra.end(), paint.frame, paint.frame + 4);
        detail::pendingExtra.insert(detail::pendingExtra.end(), paint.uv, paint.uv + 4);
        detail::pendingExtra.insert(
                detail::pendingExtra.end(),
                {detail::cr(paint.tint), detail::cg(paint.tint), detail::cb(paint.tint), detail::ca(paint.tint)});
        submit(p);
    }

    bool paintBroken() {
        return detail::paintFailed;
    }

    bool cutCorners(int width, int height, float radius) {
        if (width <= 0 || height <= 0 || radius <= 0.0f) {
            return true;
        }
        if ((!UiGL::loaded() && !UiGL::load()) || !detail::ensureCornerMaskShader()) {
            return false;
        }
        float w = (float) width;
        float h = (float) height;
        float ortho[16] = {
                2.0f / w, 0.0f, 0.0f,  0.0f, 0.0f,  -2.0f / h, 0.0f, 0.0f,
                0.0f,     0.0f, -1.0f, 0.0f, -1.0f, 1.0f,      0.0f, 1.0f,
        };
        std::memcpy(detail::mvpFloats, ortho, sizeof(ortho));
        Viewport(0, 0, width, height);
        Disable(UGL_CULL_FACE);
        Disable(UGL_DEPTH_TEST);
        Disable(UGL_STENCIL_TEST);
        Enable(UGL_SCISSOR_TEST);
        Enable(UGL_BLEND);
        BlendEquation(UGL_FUNC_ADD);
        BlendFunc(UGL_ZERO, UGL_SRC_ALPHA);
        detail::use(detail::cornerMaskShader);
        const detail::Shader& s = detail::cornerMaskShader;
        Uniform4f(s["u_rect"], 0.0f, 0.0f, w, h);
        Uniform2f(s["u_rectSize"], w, h);
        Uniform1f(s["u_radius"], radius);
        int side = std::min({(int) std::ceil(radius) + 1, width, height});
        for (int corner = 0; corner < 4; corner++) {
            Scissor((corner & 1) != 0 ? width - side : 0, (corner & 2) != 0 ? height - side : 0, side, side);
            DrawArrays(UGL_TRIANGLES, 0, 6);
        }
        Disable(UGL_SCISSOR_TEST);
        UseProgram(0);
        BindVertexArray(0);
        detail::defaultBlend();
        return true;
    }

    void releaseContext(void* context) {
        if (context == nullptr) {
            return;
        }
        detail::releaseBlurContext(context);
        auto it = detail::contextObjects.find(context);
        if (it == detail::contextObjects.end()) {
            return;
        }
        if (UiGL::loaded() && currentContext() == context) {
            detail::ContextObjects& objects = it->second;
            if (objects.vao != 0 && DeleteVertexArrays != nullptr) {
                DeleteVertexArrays(1, &objects.vao);
            }
            for (GLuint fbo : objects.dualFbos) {
                if (fbo != 0) {
                    DeleteFramebuffers(1, &fbo);
                }
            }
            for (auto& entry : objects.custom) {
                if (entry.second.fbo != 0) {
                    DeleteFramebuffers(1, &entry.second.fbo);
                }
                if (entry.second.queries[0] != 0 && DeleteQueries != nullptr) {
                    DeleteQueries(3, entry.second.queries);
                }
            }
        }
        detail::contextObjects.erase(it);
    }

    void shutdown() {
        bool canDelete = UiGL::loaded() && currentContext() != nullptr;
        auto dropShader = [canDelete](detail::Shader& shader, bool& failed) {
            if (canDelete && shader.program != 0 && DeleteProgram != nullptr) {
                DeleteProgram(shader.program);
            }
            shader.program = 0;
            shader.loc.clear();
            failed = false;
        };
        dropShader(detail::roundRectShader, detail::roundRectFailed);
        dropShader(detail::roundTextureShader, detail::roundTextureFailed);
        dropShader(detail::roundTexShader, detail::roundTexFailed);
        dropShader(detail::roundRingShader, detail::roundRingFailed);
        dropShader(detail::shadowShader, detail::shadowFailed);
        dropShader(detail::pickerShader, detail::pickerFailed);
        dropShader(detail::bloomShader, detail::bloomFailed);
        dropShader(detail::checkShader, detail::checkFailed);
        dropShader(detail::arcShader, detail::arcFailed);
        dropShader(detail::iconShader, detail::iconFailed);
        dropShader(detail::shellShader, detail::shellFailed);
        dropShader(detail::cornerMaskShader, detail::cornerMaskFailed);
        dropShader(detail::paintShader, detail::paintFailed);
        if (canDelete && DeleteTextures != nullptr && detail::shapeTexture != 0) {
            DeleteTextures(1, &detail::shapeTexture);
        }
        detail::shapeTexture = 0;
        detail::shutdownBlur(canDelete);
        detail::shutdownCustom(canDelete);
        detail::pendingPrims.clear();
        detail::pendingExtra.clear();
    }
}
