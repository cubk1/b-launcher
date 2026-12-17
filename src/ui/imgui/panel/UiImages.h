#pragma once

#include <cstdint>

namespace UiImages {

    uint32_t upload(const unsigned char* rgba, int width, int height);
    uint32_t uploadEncoded(const unsigned char* data, int size, int* width, int* height);
    void destroy(uint32_t texture);
}
