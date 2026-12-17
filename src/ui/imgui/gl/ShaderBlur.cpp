#include "ShaderUtilInternal.h"
#include "ShaderSources.inl"
#include "../gfx/GfxBackend.h"

#include <algorithm>
#include <cmath>

using namespace UiGL;

namespace ShaderUtil {

    std::vector<Prim> blurQueue;

    namespace detail {

        namespace {
            bool captureValid = false;
            int captureFrame = -1;
            void* captureContext = nullptr;

            Shader blurShader;
            bool blurFailed = false;
            Shader dualDownShader;
            Shader dualUpShader;
            bool dualFailed = false;

            GLuint captureTextureId = 0;
            int captureWidth = 0;
            int captureHeight = 0;
            int captureGeneration = 0;
            bool captureHasMipChain = false;
            bool captureHasMips = false;
            GLuint dualTextures[6] = {};
            uint64_t dualTextureGen[6] = {};
            int dualWidths[6] = {};
            int dualHeights[6] = {};
            int dualGeneration = -1;
            int dualIterations = 0;
            float dualOffset = 0.0f;

            bool ensureDualKawase() {
                if (dualDownShader.program != 0 && dualUpShader.program != 0) {
                    return true;
                }
                if (dualFailed) {
                    return false;
                }
                if (!compileShader(dualDownShader, FULLSCREEN_VERT, DUAL_DOWN_FRAG,
                                   {"u_source", "u_halfPixel", "u_offset"}) ||
                    !compileShader(dualUpShader, FULLSCREEN_VERT, DUAL_UP_FRAG,
                                   {"u_source", "u_halfPixel", "u_offset"})) {
                    dualFailed = true;
                    return false;
                }
                return true;
            }

            bool ensureBlurShader() {
                if (blurShader.program != 0) {
                    return true;
                }
                if (blurFailed) {
                    return false;
                }
                const char* const frag[] = {BLUR_FRAG_HEAD, ROUND_BOX_CORNERS, BLUR_FRAG_BODY};
                if (!compileShader(blurShader, QUAD_VERT, frag,
                                   {"u_proj", "u_rect", "u_screenSize", "u_rectSize", "u_radius", "u_corner",
                                    "u_blurRadius", "u_gamma", "u_tint", "u_direct", "u_hole", "u_holeRadii"})) {
                    blurFailed = true;
                    return false;
                }
                GLint locScreen = GetUniformLocation(blurShader.program, "u_screen");
                UseProgram(blurShader.program);
                if (locScreen >= 0) {
                    Uniform1i(locScreen, 0);
                }
                UseProgram(0);
                return true;
            }

            void ensureCaptureTexture(int w, int h, bool withMips) {
                if (captureTextureId != 0 && captureWidth == w && captureHeight == h &&
                    (!withMips || captureHasMipChain)) {
                    return;
                }
                if (captureTextureId != 0) {
                    DeleteTextures(1, &captureTextureId);
                }
                GenTextures(1, &captureTextureId);
                ActiveTexture(UGL_TEXTURE0);
                BindTexture(UGL_TEXTURE_2D, captureTextureId);
                int mipLevels = 1;
                if (withMips) {
                    int mw = w, mh = h;
                    while (mw > 1 || mh > 1) {
                        mw = std::max(1, mw / 2);
                        mh = std::max(1, mh / 2);
                        mipLevels++;
                    }
                }
                int lw = w, lh = h;
                for (int i = 0; i < mipLevels; i++) {
                    TexImage2D(UGL_TEXTURE_2D, i, UGL_RGBA8, lw, lh, 0, UGL_RGBA, UGL_UNSIGNED_BYTE, nullptr);
                    lw = std::max(1, lw / 2);
                    lh = std::max(1, lh / 2);
                }
                TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_MIN_FILTER,
                              withMips ? UGL_LINEAR_MIPMAP_LINEAR : UGL_LINEAR);
                TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_MAG_FILTER, UGL_LINEAR);
                TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_WRAP_S, UGL_CLAMP_TO_EDGE);
                TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_WRAP_T, UGL_CLAMP_TO_EDGE);
                TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_BASE_LEVEL, 0);
                TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_MAX_LEVEL, mipLevels - 1);
                captureWidth = w;
                captureHeight = h;
                captureHasMipChain = withMips;
                captureHasMips = false;
            }

            void ensureDualTargets(int width, int height, int levels) {
                GLint previousDraw = 0;
                GLint previousRead = 0;
                GetIntegerv(UGL_DRAW_FRAMEBUFFER_BINDING, &previousDraw);
                GetIntegerv(UGL_READ_FRAMEBUFFER_BINDING, &previousRead);
                ContextObjects& objects = currentObjects();
                bool bound = false;
                for (int i = 0; i < levels; i++) {
                    int w = std::max(1, width >> (i + 1));
                    int h = std::max(1, height >> (i + 1));
                    if (dualTextures[i] == 0 || dualWidths[i] != w || dualHeights[i] != h) {
                        if (dualTextures[i] != 0) {
                            DeleteTextures(1, &dualTextures[i]);
                        }
                        dualTextures[i] = createGlowTexture(w, h);
                        dualWidths[i] = w;
                        dualHeights[i] = h;
                        dualTextureGen[i]++;
                    }
                    if (objects.dualFbos[i] == 0) {
                        GenFramebuffers(1, &objects.dualFbos[i]);
                    }
                    if (objects.dualAttachedGen[i] != dualTextureGen[i]) {
                        BindFramebuffer(UGL_FRAMEBUFFER, objects.dualFbos[i]);
                        FramebufferTexture2D(UGL_FRAMEBUFFER, UGL_COLOR_ATTACHMENT0, UGL_TEXTURE_2D, dualTextures[i],
                                             0);
                        objects.dualAttachedGen[i] = dualTextureGen[i];
                        bound = true;
                    }
                }
                if (bound) {
                    BindFramebuffer(UGL_DRAW_FRAMEBUFFER, (GLuint) previousDraw);
                    BindFramebuffer(UGL_READ_FRAMEBUFFER, (GLuint) previousRead);
                }
            }

            void dualPass(const Shader& shader, GLuint source, int sourceWidth, int sourceHeight, int target,
                          float offset) {
                BindFramebuffer(UGL_FRAMEBUFFER, currentObjects().dualFbos[target]);
                Viewport(0, 0, dualWidths[target], dualHeights[target]);
                UseProgram(shader.program);
                Uniform1i(shader["u_source"], 0);
                Uniform2f(shader["u_halfPixel"], 0.5f / sourceWidth, 0.5f / sourceHeight);
                Uniform1f(shader["u_offset"], offset);
                ActiveTexture(UGL_TEXTURE0);
                BindTexture(UGL_TEXTURE_2D, source);
                BindVertexArray(contextVertexArray());
                DrawArrays(UGL_TRIANGLES, 0, 6);
            }

            void updateDualKawase(int iterations, float offset) {
                if (dualGeneration == captureGeneration && dualIterations == iterations && dualOffset == offset) {
                    return;
                }
                GLint previousFbo = 0;
                GLint previousRead = 0;
                GLint viewport[4];
                GetIntegerv(UGL_DRAW_FRAMEBUFFER_BINDING, &previousFbo);
                GetIntegerv(UGL_READ_FRAMEBUFFER_BINDING, &previousRead);
                GetIntegerv(UGL_VIEWPORT, viewport);
                bool scissor = IsEnabled(UGL_SCISSOR_TEST) != 0;
                GLint scissorBox[4];
                GetIntegerv(UGL_SCISSOR_BOX, scissorBox);
                Disable(UGL_SCISSOR_TEST);
                Disable(UGL_BLEND);
                Disable(UGL_DEPTH_TEST);
                ensureDualTargets(captureWidth, captureHeight, iterations);
                dualPass(dualDownShader, captureTextureId, captureWidth, captureHeight, 0, offset);
                for (int i = 1; i < iterations; i++) {
                    dualPass(dualDownShader, dualTextures[i - 1], dualWidths[i - 1], dualHeights[i - 1], i, offset);
                }
                for (int i = iterations - 2; i >= 0; i--) {
                    dualPass(dualUpShader, dualTextures[i + 1], dualWidths[i + 1], dualHeights[i + 1], i, offset);
                }
                UseProgram(0);
                BindVertexArray(0);
                BindFramebuffer(UGL_DRAW_FRAMEBUFFER, (GLuint) previousFbo);
                BindFramebuffer(UGL_READ_FRAMEBUFFER, (GLuint) previousRead);
                Viewport(viewport[0], viewport[1], viewport[2], viewport[3]);
                if (scissor) {
                    Enable(UGL_SCISSOR_TEST);
                    Scissor(scissorBox[0], scissorBox[1], scissorBox[2], scissorBox[3]);
                }
                defaultBlend();
                dualGeneration = captureGeneration;
                dualIterations = iterations;
                dualOffset = offset;
            }

            void blurHole(const Shader& s, const Prim& p, const float* extra) {
                if (p.i[2] != 2) {
                    return;
                }
                const float* hole = extra + (int) p.f[7];
                Uniform4f(s["u_hole"], hole[0], hole[1], hole[2], hole[3]);
                Uniform4f(s["u_holeRadii"], hole[7], hole[5], hole[6], hole[4]);
            }

            void clearHole(const Shader& s, const Prim& p) {
                if (p.i[2] == 2) {
                    Uniform4f(s["u_hole"], 0.0f, 0.0f, 0.0f, 0.0f);
                }
            }
        }

        GLuint captureTexture() {
            return captureTextureId;
        }

        void captureScreen(int frame, bool needMips) {
            void* context = currentContext();
            bool upToDate = captureValid && captureFrame == frame && captureContext == context &&
                    captureWidth == fbWidth && captureHeight == fbHeight && (!needMips || captureHasMipChain);
            if (upToDate) {
                if (needMips && !captureHasMips && captureTextureId != 0) {
                    ActiveTexture(UGL_TEXTURE0);
                    BindTexture(UGL_TEXTURE_2D, captureTextureId);
                    GenerateMipmap(UGL_TEXTURE_2D);
                    captureHasMips = true;
                }
                return;
            }
            GLint drawFbo = 0;
            GLint readFbo = 0;
            GetIntegerv(UGL_DRAW_FRAMEBUFFER_BINDING, &drawFbo);
            GetIntegerv(UGL_READ_FRAMEBUFFER_BINDING, &readFbo);
            ensureCaptureTexture(fbWidth, fbHeight, needMips);
            BindFramebuffer(UGL_READ_FRAMEBUFFER, (GLuint) drawFbo);
            ActiveTexture(UGL_TEXTURE0);
            BindTexture(UGL_TEXTURE_2D, captureTextureId);
            bool scissor = IsEnabled(UGL_SCISSOR_TEST) != 0;
            Disable(UGL_SCISSOR_TEST);
            CopyTexSubImage2D(UGL_TEXTURE_2D, 0, 0, 0, 0, 0, fbWidth, fbHeight);
            if (scissor) {
                Enable(UGL_SCISSOR_TEST);
            }
            captureHasMips = false;
            if (needMips) {
                GenerateMipmap(UGL_TEXTURE_2D);
                captureHasMips = true;
            }
            BindFramebuffer(UGL_READ_FRAMEBUFFER, (GLuint) readFbo);
            captureGeneration++;
            captureValid = true;
            captureFrame = frame;
            captureContext = context;
        }

        void drawGaussian(const Prim& p, int frame, const float* extra) {
            if (!ensureBlurShader()) {
                return;
            }
            if (p.i[1] != 0) {
                captureValid = false;
            }
            captureScreen(frame, true);
            uint32_t tint = p.c[0];
            defaultBlend();
            ActiveTexture(UGL_TEXTURE0);
            BindTexture(UGL_TEXTURE_2D, captureTextureId);
            use(blurShader);
            const Shader& s = blurShader;
            Uniform4f(s["u_rect"], p.f[0], p.f[1], p.f[2], p.f[3]);
            Uniform2f(s["u_screenSize"], (float) captureWidth, (float) captureHeight);
            Uniform2f(s["u_rectSize"], p.f[2], p.f[3]);
            Uniform1f(s["u_radius"], p.f[4]);
            if (p.i[2] != 0) {
                Uniform4f(s["u_corner"], p.f[10], p.f[9], p.f[8], p.f[11]);
            } else {
                uniformCorners(s["u_corner"], p.i[0]);
            }
            Uniform1f(s["u_blurRadius"], std::max(1.0f, p.f[5] / 2.0f));
            Uniform1f(s["u_gamma"], p.f[6]);
            uniformColor(s["u_tint"], tint);
            Uniform1f(s["u_direct"], 0.0f);
            blurHole(s, p, extra);
            DrawArrays(UGL_TRIANGLES, 0, 6);
            clearHole(s, p);
        }

        void drawKawase(const Prim& p, int frame, const float* extra) {
            if (!ensureDualKawase() || !ensureBlurShader()) {
                Prim fallback = p;
                fallback.kind = BLUR;
                fallback.f[6] = 6.0f;
                drawGaussian(fallback, frame, extra);
                return;
            }
            if (p.i[1] != 0) {
                captureValid = false;
            }
            captureScreen(frame);
            float strength = p.f[5];
            int iterations = std::max(
                    1,
                    std::min(5, (int) std::lround((float) (std::log(std::max(2.0f, strength)) / std::log(2.0)) - 1.0f)));
            float offset = std::max(0.5f, std::min(3.0f, strength / (float) (1 << (iterations + 1)) * 1.5f));
            updateDualKawase(iterations, offset);
            defaultBlend();
            ActiveTexture(UGL_TEXTURE0);
            BindTexture(UGL_TEXTURE_2D, dualTextures[0]);
            use(blurShader);
            const Shader& s = blurShader;
            Uniform4f(s["u_rect"], p.f[0], p.f[1], p.f[2], p.f[3]);
            Uniform2f(s["u_screenSize"], (float) captureWidth, (float) captureHeight);
            Uniform2f(s["u_rectSize"], p.f[2], p.f[3]);
            Uniform1f(s["u_radius"], p.f[4]);
            if (p.i[2] != 0) {
                Uniform4f(s["u_corner"], p.f[10], p.f[9], p.f[8], p.f[11]);
            } else {
                uniformCorners(s["u_corner"], p.i[0]);
            }
            uniformColor(s["u_tint"], p.c[0]);
            Uniform1f(s["u_direct"], 1.0f);
            blurHole(s, p, extra);
            DrawArrays(UGL_TRIANGLES, 0, 6);
            clearHole(s, p);
            Uniform1f(s["u_direct"], 0.0f);
        }

        void releaseBlurContext(void* context) {
            if (captureContext == context) {
                captureValid = false;
                captureContext = nullptr;
            }
        }

        void resetBlurCapture() {
            captureValid = false;
            captureHasMips = false;
        }

        void releaseBlurResources() {
            if (DeleteTextures != nullptr) {
                if (captureTextureId != 0) {
                    DeleteTextures(1, &captureTextureId);
                }
                for (GLuint& id : dualTextures) {
                    if (id != 0) {
                        DeleteTextures(1, &id);
                    }
                }
            }
            captureTextureId = 0;
            captureWidth = 0;
            captureHeight = 0;
            captureValid = false;
            captureHasMipChain = false;
            captureHasMips = false;
            captureContext = nullptr;
            for (int i = 0; i < 6; i++) {
                dualTextures[i] = 0;
                dualTextureGen[i]++;
                dualWidths[i] = 0;
                dualHeights[i] = 0;
            }
            dualGeneration = -1;
        }

        void shutdownBlur(bool canDelete) {
            auto drop = [canDelete](Shader& shader, bool& failed) {
                if (canDelete && shader.program != 0 && DeleteProgram != nullptr) {
                    DeleteProgram(shader.program);
                }
                shader.program = 0;
                shader.proj = -1;
                shader.loc.clear();
                failed = false;
            };
            drop(blurShader, blurFailed);
            if (canDelete && dualDownShader.program != 0 && DeleteProgram != nullptr) {
                DeleteProgram(dualDownShader.program);
            }
            dualDownShader.program = 0;
            dualDownShader.proj = -1;
            dualDownShader.loc.clear();
            drop(dualUpShader, dualFailed);
            if (canDelete && DeleteTextures != nullptr) {
                if (captureTextureId != 0) {
                    DeleteTextures(1, &captureTextureId);
                }
                for (GLuint& id : dualTextures) {
                    if (id != 0) {
                        DeleteTextures(1, &id);
                    }
                }
            }
            captureTextureId = 0;
            captureWidth = 0;
            captureHeight = 0;
            captureValid = false;
            captureContext = nullptr;
            for (int i = 0; i < 6; i++) {
                dualTextures[i] = 0;
                dualWidths[i] = 0;
                dualHeights[i] = 0;
            }
            dualGeneration = -1;
            blurQueue.clear();
        }
    }

    void kawaseBlur(float x, float y, float w, float h, float cornerRadius, float strength, uint32_t tintRgba,
                    int cornerMask, bool recapture) {
        Prim p = detail::makeRect(KAWASE, x, y, w, h);
        p.f[4] = detail::styled(cornerRadius, w, h);
        p.f[5] = strength;
        p.c[0] = tintRgba;
        p.i[0] = cornerMask;
        p.i[1] = recapture ? 1 : 0;
        submit(p);
    }

    void kawaseBlur(const Shape& shape, const Shape* hole, float strength, uint32_t tintRgba, bool recapture) {
        Prim p = detail::makeRect(KAWASE, shape.rect[0], shape.rect[1], shape.rect[2], shape.rect[3]);
        p.f[4] = 1.0f;
        p.f[5] = strength;
        p.f[8] = shape.radii[0];
        p.f[9] = shape.radii[1];
        p.f[10] = shape.radii[2];
        p.f[11] = shape.radii[3];
        p.c[0] = tintRgba;
        p.i[0] = 0xF;
        p.i[1] = recapture ? 1 : 0;
        p.i[2] = 1;
        if (hole != nullptr) {
            p.i[2] = 2;
            p.f[7] = (float) detail::pendingExtra.size();
            detail::putShape(hole);
        }
        submit(p);
    }

    void queueBlur(float x, float y, float w, float h, float cornerRadius, float blurRadius, uint32_t tintRgba,
                   int cornerMask, float gamma) {
        if (w <= 0.0f || h <= 0.0f) {
            return;
        }
        Prim p = detail::makeRect(BLUR, x, y, w, h);
        p.f[4] = detail::styled(cornerRadius, w, h);
        p.f[5] = blurRadius;
        p.f[6] = gamma;
        p.c[0] = tintRgba;
        p.i[0] = cornerMask;
        blurQueue.push_back(p);
    }

    void queueBlur(float x, float y, float w, float h, float cornerRadius, float blurRadius, uint32_t tintRgba,
                   int cornerMask, float gamma, bool recapture) {
        size_t before = blurQueue.size();
        queueBlur(x, y, w, h, cornerRadius, blurRadius, tintRgba, cornerMask, gamma);
        if (recapture && blurQueue.size() > before) {
            blurQueue.back().i[1] = 1;
        }
    }

    void flushBlur() {
        for (size_t i = 0; i < blurQueue.size(); i++) {
            submit(blurQueue[i]);
        }
        blurQueue.clear();
    }

    void invalidateCapture() {
        if (UiGfx::Device* dev = UiGfx::device(); dev != nullptr) {
            dev->invalidateCapture();
            return;
        }
        detail::resetBlurCapture();
    }
}
