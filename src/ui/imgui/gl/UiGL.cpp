#include "UiGL.h"

#if !defined(_WIN32)
#include <SDL3/SDL_video.h>
#endif

namespace UiGL {

    GLuint(UGL_APIENTRY* CreateShader)(GLenum) = nullptr;
    void(UGL_APIENTRY* ShaderSource)(GLuint, GLsizei, const GLchar* const*, const GLint*) = nullptr;
    void(UGL_APIENTRY* CompileShader)(GLuint) = nullptr;
    void(UGL_APIENTRY* GetShaderiv)(GLuint, GLenum, GLint*) = nullptr;
    void(UGL_APIENTRY* GetShaderInfoLog)(GLuint, GLsizei, GLsizei*, GLchar*) = nullptr;
    void(UGL_APIENTRY* DeleteShader)(GLuint) = nullptr;
    GLuint(UGL_APIENTRY* CreateProgram)() = nullptr;
    void(UGL_APIENTRY* AttachShader)(GLuint, GLuint) = nullptr;
    void(UGL_APIENTRY* DetachShader)(GLuint, GLuint) = nullptr;
    void(UGL_APIENTRY* LinkProgram)(GLuint) = nullptr;
    void(UGL_APIENTRY* GetProgramiv)(GLuint, GLenum, GLint*) = nullptr;
    void(UGL_APIENTRY* GetProgramInfoLog)(GLuint, GLsizei, GLsizei*, GLchar*) = nullptr;
    void(UGL_APIENTRY* DeleteProgram)(GLuint) = nullptr;
    void(UGL_APIENTRY* UseProgram)(GLuint) = nullptr;
    GLint(UGL_APIENTRY* GetUniformLocation)(GLuint, const GLchar*) = nullptr;
    void(UGL_APIENTRY* Uniform1f)(GLint, GLfloat) = nullptr;
    void(UGL_APIENTRY* Uniform2f)(GLint, GLfloat, GLfloat) = nullptr;
    void(UGL_APIENTRY* Uniform4f)(GLint, GLfloat, GLfloat, GLfloat, GLfloat) = nullptr;
    void(UGL_APIENTRY* Uniform1i)(GLint, GLint) = nullptr;
    void(UGL_APIENTRY* Uniform1fv)(GLint, GLsizei, const GLfloat*) = nullptr;
    void(UGL_APIENTRY* Uniform4fv)(GLint, GLsizei, const GLfloat*) = nullptr;
    void(UGL_APIENTRY* Uniform3f)(GLint, GLfloat, GLfloat, GLfloat) = nullptr;
    void(UGL_APIENTRY* Uniform1iv)(GLint, GLsizei, const GLint*) = nullptr;
    void(UGL_APIENTRY* Finish)() = nullptr;
    void(UGL_APIENTRY* GenQueries)(GLsizei, GLuint*) = nullptr;
    void(UGL_APIENTRY* DeleteQueries)(GLsizei, const GLuint*) = nullptr;
    void(UGL_APIENTRY* BeginQuery)(GLenum, GLuint) = nullptr;
    void(UGL_APIENTRY* EndQuery)(GLenum) = nullptr;
    void(UGL_APIENTRY* GetQueryObjectiv)(GLuint, GLenum, GLint*) = nullptr;
    void(UGL_APIENTRY* GetQueryObjectui64v)(GLuint, GLenum, GLuint64*) = nullptr;
    void(UGL_APIENTRY* UniformMatrix4fv)(GLint, GLsizei, GLboolean, const GLfloat*) = nullptr;
    void(UGL_APIENTRY* GenVertexArrays)(GLsizei, GLuint*) = nullptr;
    void(UGL_APIENTRY* BindVertexArray)(GLuint) = nullptr;
    void(UGL_APIENTRY* DeleteVertexArrays)(GLsizei, const GLuint*) = nullptr;
    void(UGL_APIENTRY* GenFramebuffers)(GLsizei, GLuint*) = nullptr;
    void(UGL_APIENTRY* BindFramebuffer)(GLenum, GLuint) = nullptr;
    void(UGL_APIENTRY* FramebufferTexture2D)(GLenum, GLenum, GLenum, GLuint, GLint) = nullptr;
    void(UGL_APIENTRY* DeleteFramebuffers)(GLsizei, const GLuint*) = nullptr;
    GLenum(UGL_APIENTRY* CheckFramebufferStatus)(GLenum) = nullptr;
    void(UGL_APIENTRY* BlitFramebuffer)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint,
                                       GLbitfield, GLenum) = nullptr;
    void(UGL_APIENTRY* GenerateMipmap)(GLenum) = nullptr;
    void(UGL_APIENTRY* ActiveTexture)(GLenum) = nullptr;
    void(UGL_APIENTRY* BlendFuncSeparate)(GLenum, GLenum, GLenum, GLenum) = nullptr;
    void(UGL_APIENTRY* BlendEquation)(GLenum) = nullptr;
    void(UGL_APIENTRY* BlendColor)(GLfloat, GLfloat, GLfloat, GLfloat) = nullptr;
    void(UGL_APIENTRY* BindBuffer)(GLenum, GLuint) = nullptr;

    void(UGL_APIENTRY* GenTextures)(GLsizei, GLuint*) = nullptr;
    void(UGL_APIENTRY* DeleteTextures)(GLsizei, const GLuint*) = nullptr;
    void(UGL_APIENTRY* BindTexture)(GLenum, GLuint) = nullptr;
    void(UGL_APIENTRY* TexImage2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum,
                                   const void*) = nullptr;
    void(UGL_APIENTRY* TexSubImage2D)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum,
                                      const void*) = nullptr;
    void(UGL_APIENTRY* TexParameteri)(GLenum, GLenum, GLint) = nullptr;
    void(UGL_APIENTRY* CopyTexSubImage2D)(GLenum, GLint, GLint, GLint, GLint, GLint, GLsizei, GLsizei) = nullptr;
    void(UGL_APIENTRY* DrawArrays)(GLenum, GLint, GLsizei) = nullptr;
    void(UGL_APIENTRY* Viewport)(GLint, GLint, GLsizei, GLsizei) = nullptr;
    void(UGL_APIENTRY* Scissor)(GLint, GLint, GLsizei, GLsizei) = nullptr;
    void(UGL_APIENTRY* GetIntegerv)(GLenum, GLint*) = nullptr;
    void(UGL_APIENTRY* Enable)(GLenum) = nullptr;
    void(UGL_APIENTRY* Disable)(GLenum) = nullptr;
    GLboolean(UGL_APIENTRY* IsEnabled)(GLenum) = nullptr;
    void(UGL_APIENTRY* BlendFunc)(GLenum, GLenum) = nullptr;
    void(UGL_APIENTRY* PixelStorei)(GLenum, GLint) = nullptr;
    void(UGL_APIENTRY* ClearColor)(GLfloat, GLfloat, GLfloat, GLfloat) = nullptr;
    void(UGL_APIENTRY* Clear)(GLbitfield) = nullptr;
    void(UGL_APIENTRY* ReadPixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*) = nullptr;

    static bool loadedFlag = false;

    void* extensionProc(const char* name) {
#if defined(_WIN32)
        PROC proc = wglGetProcAddress(name);
        auto value = reinterpret_cast<INT_PTR>(proc);
        return value == 0 || value == 1 || value == 2 || value == 3 || value == -1
                ? nullptr : reinterpret_cast<void*>(proc);
#else
        return reinterpret_cast<void*>(SDL_GL_GetProcAddress(name));
#endif
    }

#if defined(_WIN32)
    static void* defaultLoader(const char* name) {
        void* proc = extensionProc(name);
        if (proc == nullptr) {
            static HMODULE module = LoadLibraryA("opengl32.dll");
            proc = module ? (void*) GetProcAddress(module, name) : nullptr;
        }
        return proc;
    }
#else
    static void* defaultLoader(const char* name) {
        return extensionProc(name);
    }
#endif

    void* currentContext() {
#if defined(_WIN32)
        return wglGetCurrentContext();
#else
        return SDL_GL_GetCurrentContext();
#endif
    }

    template <typename T>
    static bool bind(T& target, LoaderFn loader, const char* name) {
        target = reinterpret_cast<T>(loader(name));
        return target != nullptr;
    }

    bool load(LoaderFn loader) {
        if (loadedFlag) {
            return true;
        }
        LoaderFn fn = loader ? loader : defaultLoader;
        bool ok = true;
        ok &= bind(CreateShader, fn, "glCreateShader");
        ok &= bind(ShaderSource, fn, "glShaderSource");
        ok &= bind(CompileShader, fn, "glCompileShader");
        ok &= bind(GetShaderiv, fn, "glGetShaderiv");
        ok &= bind(GetShaderInfoLog, fn, "glGetShaderInfoLog");
        ok &= bind(DeleteShader, fn, "glDeleteShader");
        ok &= bind(CreateProgram, fn, "glCreateProgram");
        ok &= bind(AttachShader, fn, "glAttachShader");
        ok &= bind(DetachShader, fn, "glDetachShader");
        ok &= bind(LinkProgram, fn, "glLinkProgram");
        ok &= bind(GetProgramiv, fn, "glGetProgramiv");
        ok &= bind(GetProgramInfoLog, fn, "glGetProgramInfoLog");
        ok &= bind(DeleteProgram, fn, "glDeleteProgram");
        ok &= bind(UseProgram, fn, "glUseProgram");
        ok &= bind(GetUniformLocation, fn, "glGetUniformLocation");
        ok &= bind(Uniform1f, fn, "glUniform1f");
        ok &= bind(Uniform2f, fn, "glUniform2f");
        ok &= bind(Uniform4f, fn, "glUniform4f");
        ok &= bind(Uniform1i, fn, "glUniform1i");
        ok &= bind(Uniform1fv, fn, "glUniform1fv");
        ok &= bind(Uniform4fv, fn, "glUniform4fv");
        ok &= bind(Uniform3f, fn, "glUniform3f");
        ok &= bind(Uniform1iv, fn, "glUniform1iv");
        bind(Finish, fn, "glFinish");
        bind(GenQueries, fn, "glGenQueries");
        bind(DeleteQueries, fn, "glDeleteQueries");
        bind(BeginQuery, fn, "glBeginQuery");
        bind(EndQuery, fn, "glEndQuery");
        bind(GetQueryObjectiv, fn, "glGetQueryObjectiv");
        bind(GetQueryObjectui64v, fn, "glGetQueryObjectui64v");
        ok &= bind(UniformMatrix4fv, fn, "glUniformMatrix4fv");
        ok &= bind(GenVertexArrays, fn, "glGenVertexArrays");
        ok &= bind(BindVertexArray, fn, "glBindVertexArray");
        bind(DeleteVertexArrays, fn, "glDeleteVertexArrays");
        ok &= bind(GenFramebuffers, fn, "glGenFramebuffers");
        ok &= bind(BindFramebuffer, fn, "glBindFramebuffer");
        ok &= bind(FramebufferTexture2D, fn, "glFramebufferTexture2D");
        ok &= bind(DeleteFramebuffers, fn, "glDeleteFramebuffers");
        // Optional: live resizing falls back to the normal rendering path.
        bind(CheckFramebufferStatus, fn, "glCheckFramebufferStatus");
        bind(BlitFramebuffer, fn, "glBlitFramebuffer");
        ok &= bind(GenerateMipmap, fn, "glGenerateMipmap");
        ok &= bind(ActiveTexture, fn, "glActiveTexture");
        ok &= bind(BlendFuncSeparate, fn, "glBlendFuncSeparate");
        ok &= bind(BlendEquation, fn, "glBlendEquation");
        ok &= bind(BlendColor, fn, "glBlendColor");
        ok &= bind(BindBuffer, fn, "glBindBuffer");
        ok &= bind(GenTextures, fn, "glGenTextures");
        ok &= bind(DeleteTextures, fn, "glDeleteTextures");
        ok &= bind(BindTexture, fn, "glBindTexture");
        ok &= bind(TexImage2D, fn, "glTexImage2D");
        ok &= bind(TexSubImage2D, fn, "glTexSubImage2D");
        ok &= bind(TexParameteri, fn, "glTexParameteri");
        ok &= bind(CopyTexSubImage2D, fn, "glCopyTexSubImage2D");
        ok &= bind(DrawArrays, fn, "glDrawArrays");
        ok &= bind(Viewport, fn, "glViewport");
        ok &= bind(Scissor, fn, "glScissor");
        ok &= bind(GetIntegerv, fn, "glGetIntegerv");
        ok &= bind(Enable, fn, "glEnable");
        ok &= bind(Disable, fn, "glDisable");
        ok &= bind(IsEnabled, fn, "glIsEnabled");
        ok &= bind(BlendFunc, fn, "glBlendFunc");
        ok &= bind(PixelStorei, fn, "glPixelStorei");
        ok &= bind(ClearColor, fn, "glClearColor");
        ok &= bind(Clear, fn, "glClear");
        ok &= bind(ReadPixels, fn, "glReadPixels");
        loadedFlag = ok;
        return ok;
    }

    bool loaded() {
        return loadedFlag;
    }
}
