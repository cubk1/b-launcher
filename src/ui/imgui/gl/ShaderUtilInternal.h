#pragma once

#include "ShaderUtil.h"
#include "UiGL.h"
#include "imgui.h"

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <unordered_map>
#include <vector>

namespace ShaderUtil::detail {

    struct Shader {
        GLuint program = 0;
        std::vector<std::pair<std::string, GLint>> loc;
        GLint proj = -1;
        GLint operator[](const char* name) const {
            for (const auto& entry : loc) {
                if (entry.first == name) {
                    return entry.second;
                }
            }
            return -1;
        }
    };

    struct CustomContext {
        GLuint fbo = 0;
        uint64_t attachedGen = 0;
        GLuint queries[3] = {};
        bool waiting[3] = {};
        int head = 0;
    };

    struct ContextObjects {
        GLuint vao = 0;
        GLuint dualFbos[6] = {};
        uint64_t dualAttachedGen[6] = {};
        std::unordered_map<int, CustomContext> custom;
    };

    extern std::vector<Prim> pendingPrims;
    extern std::vector<float> pendingExtra;
    extern std::unordered_map<void*, ContextObjects> contextObjects;
    extern std::string lastLog;
    extern float mvpFloats[16];
    extern int fbWidth;
    extern int fbHeight;

    ContextObjects& currentObjects();

    bool compileShader(Shader& out, const char* const* vertSrc, int vertCount, const char* const* fragSrc,
                       int fragCount, std::initializer_list<const char*> uniforms);
    bool compileShader(Shader& out, const char* vert, const char* frag, std::initializer_list<const char*> uniforms);

    template <size_t N>
    inline bool compileShader(Shader& out, const char* vert, const char* const (&frag)[N],
                              std::initializer_list<const char*> uniforms) {
        return compileShader(out, &vert, 1, frag, (int) N, uniforms);
    }

    inline float cr(uint32_t c) {
        return ((c >> 16) & 0xFF) / 255.0f;
    }
    inline float cg(uint32_t c) {
        return ((c >> 8) & 0xFF) / 255.0f;
    }
    inline float cb(uint32_t c) {
        return (c & 0xFF) / 255.0f;
    }
    inline float ca(uint32_t c) {
        return ((c >> 24) & 0xFF) / 255.0f;
    }

    void uniformColor(GLint location, uint32_t c);
    void uniformCorners(GLint location, int cornerMask);
    void defaultBlend();
    GLuint contextVertexArray();
    void use(const Shader& shader);
    GLuint createGlowTexture(int w, int h);
    Prim makeRect(int kind, float x, float y, float width, float height);
    float styled(float radius, float width, float height);
    void putShape(const Shape* shape);
    void drawPaint(const Prim& p, const float* extra);

    // Implemented in ShaderBlur.cpp.
    GLuint captureTexture();
    void captureScreen(int frame, bool needMips = false);
    void drawGaussian(const Prim& p, int frame, const float* extra);
    void drawKawase(const Prim& p, int frame, const float* extra);
    void releaseBlurContext(void* context);
    void releaseBlurResources();
    void resetBlurCapture();
    void shutdownBlur(bool canDelete);

    // Implemented in ShaderCustom.cpp.
    void drawCustom(const Prim& p, const float* extra, const Header* header);
    void shutdownCustom(bool canDelete);

    // OpenGL execution hooks called by OpenGLBackend.
    void executeOpenGL(const Header& header, const Prim* prims, const float* extra, const ImVec4& clipRect);
    bool cutCornersOpenGL(int width, int height, float radius);
    bool paintBrokenOpenGL();
    void shutdownOpenGL();
}
