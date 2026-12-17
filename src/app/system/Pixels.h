#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct Pixels {
    int width = 0;
    int height = 0;
    std::vector<unsigned char> rgba;
    bool dropAfterUpload = false;

    static std::shared_ptr<const Pixels> decode(const void* data, size_t size);
    static std::shared_ptr<const Pixels> decodePng(const void* data, size_t size, uint32_t maxSide);
    static Pixels resized(const Pixels& source, int x, int y, int w, int h, int width, int height);
    static std::string encodePng(const Pixels& pixels);
};
