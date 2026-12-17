#include "UiImages.h"
#include "../gfx/GfxBackend.h"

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
        UiGfx::Device* dev = UiGfx::device();
        if (dev == nullptr || rgba == nullptr || width <= 0 || height <= 0) {
            return 0;
        }
        UiGfx::TextureDesc desc;
        desc.width = width;
        desc.height = height;
        desc.wrap = UiGfx::WrapMode::Clamp;
        desc.filter = UiGfx::FilterMode::Linear;
        desc.generateMipmaps = false;
        return dev->createTexture(desc, rgba);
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

    void destroy(uint32_t texture) {
        if (texture == 0) {
            return;
        }
        if (UiGfx::Device* dev = UiGfx::device(); dev != nullptr) {
            dev->destroyTexture(texture);
        }
    }
}
