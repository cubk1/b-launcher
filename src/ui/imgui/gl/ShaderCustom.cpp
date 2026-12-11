#include "ShaderUtilInternal.h"
#include "ShaderSources.inl"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <deque>

using namespace UiGL;

namespace ShaderUtil {

    namespace detail {

        namespace {
            struct CustomProgram {
                std::string key;
                std::string source;
                Shader shader;
                bool tried = false;
                CustomInfo info;
                int finishSamples = 0;
                GLuint texture = 0;
                uint64_t textureGen = 0;
                int targetW = 0;
                int targetH = 0;
            };

            std::deque<CustomProgram> customPrograms;

            bool ensureCustom(CustomProgram& program) {
                if (program.shader.program != 0) {
                    return true;
                }
                if (program.tried) {
                    return false;
                }
                program.tried = true;
                lastLog.clear();
                std::string roundBox = ROUND_BOX_CORNERS;
                size_t at = roundBox.find("sdRoundBox");
                if (at != std::string::npos) {
                    roundBox.replace(at, 10, "blb_sdRoundBox");
                }
                std::string post = roundBox + CUSTOM_POSTLUDE;
                const char* frag[] = {CUSTOM_PRELUDE, program.source.c_str(), post.c_str()};
                const char* vert = POS_VERT;
                if (!compileShader(program.shader, &vert, 1, frag, 3,
                                   {"u_proj",        "u_rect",        "u_time",     "u_size",     "u_mouse",
                                    "u_accent",      "u_tokens",      "u_texture0", "u_texture1", "u_texture2",
                                    "u_texture3",    "u_backdropTexture", "u_hasBackdrop", "u_backdropMap",
                                    "u_scale",       "u_shape",       "u_shapeRadii", "u_clip",   "u_clipRadii",
                                    "u_opacity",     "u_cover"})) {
                    program.info.failed = true;
                    program.info.log = lastLog.empty() ? std::string("compile failed") : lastLog;
                    return false;
                }
                program.info.compiled = true;
                return true;
            }

            void sampleCustom(CustomProgram& program, float ms) {
                program.info.gpuMs = program.info.samples == 0 ? ms : program.info.gpuMs * 0.8f + ms * 0.2f;
                program.info.samples++;
            }

            template <typename Draw>
            void timed(int slot, CustomProgram& program, Draw draw) {
                if (GenQueries != nullptr && BeginQuery != nullptr && EndQuery != nullptr &&
                    GetQueryObjectiv != nullptr && GetQueryObjectui64v != nullptr) {
                    CustomContext& cc = currentObjects().custom[slot];
                    if (cc.queries[0] == 0) {
                        GenQueries(3, cc.queries);
                    }
                    for (int k = 0; k < 3; k++) {
                        if (!cc.waiting[k]) {
                            continue;
                        }
                        GLint ready = 0;
                        GetQueryObjectiv(cc.queries[k], UGL_QUERY_RESULT_AVAILABLE, &ready);
                        if (ready != 0) {
                            GLuint64 nanos = 0;
                            GetQueryObjectui64v(cc.queries[k], UGL_QUERY_RESULT, &nanos);
                            sampleCustom(program, (float) ((double) nanos / 1.0e6));
                            cc.waiting[k] = false;
                        }
                    }
                    int qslot = cc.head;
                    if (!cc.waiting[qslot]) {
                        BeginQuery(UGL_TIME_ELAPSED, cc.queries[qslot]);
                        draw();
                        EndQuery(UGL_TIME_ELAPSED);
                        cc.waiting[qslot] = true;
                        cc.head = (qslot + 1) % 3;
                        return;
                    }
                    draw();
                    return;
                }
                if (Finish != nullptr && program.finishSamples < 20) {
                    Finish();
                    auto start = std::chrono::steady_clock::now();
                    draw();
                    Finish();
                    sampleCustom(
                            program,
                            std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count());
                    program.finishSamples++;
                    return;
                }
                draw();
            }

            GLuint ensureCustomTarget(int slot, CustomProgram& program, int w, int h) {
                CustomContext& cc = currentObjects().custom[slot];
                if (program.texture == 0 || program.targetW != w || program.targetH != h) {
                    if (program.texture != 0) {
                        DeleteTextures(1, &program.texture);
                    }
                    program.texture = createGlowTexture(w, h);
                    program.targetW = w;
                    program.targetH = h;
                    program.textureGen++;
                }
                if (cc.fbo == 0) {
                    GenFramebuffers(1, &cc.fbo);
                }
                if (cc.attachedGen != program.textureGen) {
                    GLint previousDraw = 0;
                    GLint previousRead = 0;
                    GetIntegerv(UGL_DRAW_FRAMEBUFFER_BINDING, &previousDraw);
                    GetIntegerv(UGL_READ_FRAMEBUFFER_BINDING, &previousRead);
                    BindFramebuffer(UGL_FRAMEBUFFER, cc.fbo);
                    FramebufferTexture2D(UGL_FRAMEBUFFER, UGL_COLOR_ATTACHMENT0, UGL_TEXTURE_2D, program.texture, 0);
                    cc.attachedGen = program.textureGen;
                    BindFramebuffer(UGL_DRAW_FRAMEBUFFER, (GLuint) previousDraw);
                    BindFramebuffer(UGL_READ_FRAMEBUFFER, (GLuint) previousRead);
                }
                return cc.fbo;
            }
        }

        void drawCustom(const Prim& p, const float* extra, const Header* header) {
            int slot = p.i[1];
            if (slot < 0 || slot >= (int) customPrograms.size()) {
                return;
            }
            CustomProgram& program = customPrograms[(size_t) slot];
            if (!ensureCustom(program)) {
                return;
            }
            const float* r = extra + p.i[0];
            const float* shape = r;
            const float* clip = r + 8;
            bool backdrop = r[18] > 0.5f;
            bool half = r[19] > 0.5f;
            const float* textures = r + 54;
            if (backdrop) {
                captureScreen(header->frame);
            }
            const Shader& s = program.shader;
            UseProgram(s.program);
            BindVertexArray(contextVertexArray());
            Uniform1f(s["u_time"], r[16]);
            Uniform2f(s["u_size"], shape[2], shape[3]);
            Uniform2f(s["u_mouse"], r[20], r[21]);
            Uniform4fv(s["u_tokens"], 8, r + 22);
            Uniform4f(s["u_accent"], r[22 + 20], r[22 + 21], r[22 + 22], r[22 + 23]);
            Uniform4f(s["u_shape"], shape[0], shape[1], shape[2], shape[3]);
            Uniform4f(s["u_shapeRadii"], shape[7], shape[5], shape[6], shape[4]);
            Uniform4f(s["u_clip"], clip[0], clip[1], clip[2], clip[3]);
            Uniform4f(s["u_clipRadii"], clip[7], clip[5], clip[6], clip[4]);
            Uniform1f(s["u_opacity"], r[17]);
            const char* names[4] = {"u_texture0", "u_texture1", "u_texture2", "u_texture3"};
            for (int k = 0; k < 4; k++) {
                uint32_t texId = 0;
                static_assert(sizeof(texId) == sizeof(textures[k]));
                std::memcpy(&texId, &textures[k], sizeof(texId));
                ActiveTexture(UGL_TEXTURE4 + k);
                BindTexture(UGL_TEXTURE_2D, (GLuint) texId);
                Uniform1i(s[names[k]], 4 + k);
            }
            float unit = header->unit > 0.0f ? header->unit : 1.0f;
            Uniform1f(s["u_hasBackdrop"], backdrop ? 1.0f : 0.0f);
            if (backdrop) {
                ActiveTexture(UGL_TEXTURE1);
                BindTexture(UGL_TEXTURE_2D, captureTexture());
                Uniform1i(s["u_backdropTexture"], 1);
                Uniform4f(s["u_backdropMap"], unit * header->fbScaleX / (float) fbWidth,
                          -unit * header->fbScaleY / (float) fbHeight,
                          -header->displayPosX * header->fbScaleX / (float) fbWidth,
                          1.0f + header->displayPosY * header->fbScaleY / (float) fbHeight);
            }
            ActiveTexture(UGL_TEXTURE0);
            if (!half) {
                UniformMatrix4fv(s["u_proj"], 1, UGL_FALSE, mvpFloats);
                Uniform4f(s["u_rect"], p.f[0], p.f[1], p.f[2], p.f[3]);
                Uniform1f(s["u_cover"], 1.0f);
                Uniform1f(s["u_scale"], 1.0f);
                defaultBlend();
                timed(slot, program, [] { DrawArrays(UGL_TRIANGLES, 0, 6); });
            } else {
                int w = std::max(1, (int) std::ceil(shape[2] * unit * header->fbScaleX * 0.5f));
                int h = std::max(1, (int) std::ceil(shape[3] * unit * header->fbScaleY * 0.5f));
                GLint previousFbo = 0;
                GLint previousRead = 0;
                GLint viewport[4];
                GLint scissorBox[4];
                GetIntegerv(UGL_DRAW_FRAMEBUFFER_BINDING, &previousFbo);
                GetIntegerv(UGL_READ_FRAMEBUFFER_BINDING, &previousRead);
                GetIntegerv(UGL_VIEWPORT, viewport);
                GetIntegerv(UGL_SCISSOR_BOX, scissorBox);
                bool scissor = IsEnabled(UGL_SCISSOR_TEST) != 0;
                GLuint customFbo = ensureCustomTarget(slot, program, w, h);
                UseProgram(s.program);
                BindFramebuffer(UGL_FRAMEBUFFER, customFbo);
                Viewport(0, 0, w, h);
                Disable(UGL_SCISSOR_TEST);
                Disable(UGL_BLEND);
                float left = shape[0];
                float right = shape[0] + shape[2];
                float top = shape[1];
                float bottom = shape[1] + shape[3];
                float ortho[16] = {2.0f / (right - left),
                                   0.0f,
                                   0.0f,
                                   0.0f,
                                   0.0f,
                                   2.0f / (top - bottom),
                                   0.0f,
                                   0.0f,
                                   0.0f,
                                   0.0f,
                                   -1.0f,
                                   0.0f,
                                   (right + left) / (left - right),
                                   (top + bottom) / (bottom - top),
                                   0.0f,
                                   1.0f};
                UniformMatrix4fv(s["u_proj"], 1, UGL_FALSE, ortho);
                Uniform4f(s["u_rect"], shape[0], shape[1], shape[2], shape[3]);
                Uniform1f(s["u_cover"], 0.0f);
                Uniform1f(s["u_scale"], 0.5f);
                timed(slot, program, [] { DrawArrays(UGL_TRIANGLES, 0, 6); });
                BindFramebuffer(UGL_DRAW_FRAMEBUFFER, (GLuint) previousFbo);
                BindFramebuffer(UGL_READ_FRAMEBUFFER, (GLuint) previousRead);
                Viewport(viewport[0], viewport[1], viewport[2], viewport[3]);
                if (scissor) {
                    Enable(UGL_SCISSOR_TEST);
                    Scissor(scissorBox[0], scissorBox[1], scissorBox[2], scissorBox[3]);
                }
                defaultBlend();
                float record[88] = {};
                std::copy(shape, shape + 8, record);
                std::copy(clip, clip + 8, record + 8);
                record[24] = (float) PAINT_IMAGE;
                record[25] = 1.0f;
                record[27] = 1.0f;
                record[76] = shape[0];
                record[77] = shape[1];
                record[78] = shape[2];
                record[79] = shape[3];
                record[80] = 1.0f;
                record[81] = -1.0f;
                record[82] = 0.0f;
                record[83] = 1.0f;
                record[84] = 1.0f;
                record[85] = 1.0f;
                record[86] = 1.0f;
                record[87] = 1.0f;
                Prim composite = p;
                composite.kind = PAINT;
                composite.i[0] = 0;
                composite.i[1] = BLEND_NORMAL;
                composite.tex = program.texture;
                drawPaint(composite, record);
            }
            for (int k = 0; k < 4; k++) {
                ActiveTexture(UGL_TEXTURE4 + k);
                BindTexture(UGL_TEXTURE_2D, 0);
            }
            if (backdrop) {
                ActiveTexture(UGL_TEXTURE1);
                BindTexture(UGL_TEXTURE_2D, 0);
            }
            ActiveTexture(UGL_TEXTURE0);
        }

        void shutdownCustom(bool canDelete) {
            for (CustomProgram& program : customPrograms) {
                if (canDelete) {
                    if (program.shader.program != 0 && DeleteProgram != nullptr) {
                        DeleteProgram(program.shader.program);
                    }
                    if (program.texture != 0 && DeleteTextures != nullptr) {
                        DeleteTextures(1, &program.texture);
                    }
                }
            }
            customPrograms.clear();
        }
    }

    int customSlot(const std::string& key, const std::string& source) {
        for (size_t i = 0; i < detail::customPrograms.size(); i++) {
            if (detail::customPrograms[i].key == key) {
                return (int) i;
            }
        }
        detail::CustomProgram program;
        program.key = key;
        program.source = source;
        detail::customPrograms.push_back(std::move(program));
        return (int) detail::customPrograms.size() - 1;
    }

    const CustomInfo& customInfo(int slot) {
        static const CustomInfo none;
        return slot >= 0 && slot < (int) detail::customPrograms.size()
                ? detail::customPrograms[(size_t) slot].info
                : none;
    }

    void custom(const Shape& shape, const Shape* clip, const Custom& custom) {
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
        if (right <= left || bottom <= top || custom.opacity <= 0.0f || custom.slot < 0) {
            return;
        }
        Prim p = detail::makeRect(CUSTOM, left - 1.0f, top - 1.0f, right - left + 2.0f, bottom - top + 2.0f);
        p.i[0] = (int) detail::pendingExtra.size();
        p.i[1] = custom.slot;
        detail::putShape(&shape);
        detail::putShape(clip);
        detail::pendingExtra.insert(detail::pendingExtra.end(),
                                    {custom.time, std::min(1.0f, custom.opacity), custom.backdrop ? 1.0f : 0.0f,
                                     custom.halfRes ? 1.0f : 0.0f, custom.mouse[0], custom.mouse[1]});
        for (uint32_t token : custom.tokens) {
            detail::pendingExtra.insert(detail::pendingExtra.end(),
                                        {detail::cr(token), detail::cg(token), detail::cb(token), detail::ca(token)});
        }
        for (uint32_t texture : custom.textures) {
            float bits = 0.0f;
            static_assert(sizeof(bits) == sizeof(texture));
            std::memcpy(&bits, &texture, sizeof(bits));
            detail::pendingExtra.push_back(bits);
        }
        submit(p);
    }
}
