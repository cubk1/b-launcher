#pragma once

#include <zlib.h>

#include <algorithm>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace UiGzip {

    inline bool isGzip(const unsigned char* data, size_t size) {
        return data != nullptr && size >= 18 && data[0] == 0x1Fu && data[1] == 0x8Bu;
    }

    inline bool inflate(const unsigned char* data, size_t size, std::vector<unsigned char>& out) {
        out.clear();
        if (!isGzip(data, size) || size > (size_t) UINT_MAX) {
            return false;
        }
        constexpr size_t MAX_OUTPUT = 16u * 1024u * 1024u;
        uint32_t hint = (uint32_t) data[size - 4] | ((uint32_t) data[size - 3] << 8) |
                ((uint32_t) data[size - 2] << 16) | ((uint32_t) data[size - 1] << 24);
        size_t initial = std::clamp<size_t>(hint, 4096u, 4u * 1024u * 1024u);
        out.resize(initial);

        z_stream stream{};
        stream.next_in = (Bytef*) data;
        stream.avail_in = (uInt) size;
        if (inflateInit2(&stream, 16 + MAX_WBITS) != Z_OK) {
            out.clear();
            return false;
        }
        int status = Z_OK;
        size_t written = 0;
        while (status == Z_OK) {
            if (written == out.size()) {
                if (out.size() >= MAX_OUTPUT) {
                    status = Z_MEM_ERROR;
                    break;
                }
                out.resize(std::min(MAX_OUTPUT, out.size() * 2));
            }
            stream.next_out = out.data() + written;
            stream.avail_out = (uInt) (out.size() - written);
            status = ::inflate(&stream, Z_NO_FLUSH);
            written = out.size() - stream.avail_out;
        }
        inflateEnd(&stream);
        if (status != Z_STREAM_END) {
            out.clear();
            return false;
        }
        out.resize(written);
        return true;
    }
}
