#include "UiImages.h"
#include "../gl/UiGL.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_NO_PSD
#define STBI_NO_TGA
#define STBI_NO_HDR
#define STBI_NO_PIC
#define STBI_NO_PNM
#define STBI_NO_LINEAR
#define STBI_NO_FAILURE_STRINGS
#include "stb_image.h"

namespace UiImages {

    uint32_t upload(const unsigned char* rgba, int width, int height) {
        if (!UiGL::loaded() && !UiGL::load()) {
            return 0;
        }
        GLuint id = 0;
        UiGL::GenTextures(1, &id);
        UiGL::BindTexture(UGL_TEXTURE_2D, id);
        UiGL::TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_MIN_FILTER, UGL_LINEAR);
        UiGL::TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_MAG_FILTER, UGL_LINEAR);
        UiGL::TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_WRAP_S, UGL_CLAMP_TO_EDGE);
        UiGL::TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_WRAP_T, UGL_CLAMP_TO_EDGE);
        UiGL::PixelStorei(UGL_UNPACK_ROW_LENGTH, 0);
        UiGL::PixelStorei(UGL_UNPACK_ALIGNMENT, 4);
        UiGL::TexImage2D(UGL_TEXTURE_2D, 0, UGL_RGBA8, width, height, 0, UGL_RGBA, UGL_UNSIGNED_BYTE, rgba);
        return id;
    }

    uint32_t uploadEncoded(const unsigned char* data, int size, int* width, int* height) {
        int w = 0;
        int h = 0;
        int channels = 0;
        unsigned char* pixels = stbi_load_from_memory(data, size, &w, &h, &channels, 4);
        if (pixels == nullptr) {
            return 0;
        }
        uint32_t texture = upload(pixels, w, h);
        stbi_image_free(pixels);
        if (width != nullptr) {
            *width = w;
        }
        if (height != nullptr) {
            *height = h;
        }
        return texture;
    }
}
