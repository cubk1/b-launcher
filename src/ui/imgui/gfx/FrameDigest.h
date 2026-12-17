#pragma once

#include "ui/imgui/gl/ShaderUtil.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

struct ImDrawData;

namespace UiGfx {

    struct Digest128 {
        uint64_t lo = 0;
        uint64_t hi = 0;
        bool valid = false;

        bool operator==(const Digest128& other) const {
            return valid && other.valid && lo == other.lo && hi == other.hi;
        }
        bool operator!=(const Digest128& other) const {
            return !(*this == other);
        }
    };

    // Fast non-cryptographic 128-bit streaming digest for frame dirty-checking.
    class DigestBuilder {
    public:
        void feedBytes(const void* data, size_t size) {
            totalBytes += size;
            if (size == 0 || data == nullptr) {
                return;
            }
            const auto* p = static_cast<const unsigned char*>(data);
            while (size >= 16) {
                uint64_t w0 = 0;
                uint64_t w1 = 0;
                std::memcpy(&w0, p, 8);
                std::memcpy(&w1, p + 8, 8);
                s0 = mix(s0 ^ w0, PRIME0);
                s1 = mix(s1 ^ w1, PRIME1);
                p += 16;
                size -= 16;
            }
            if (size >= 8) {
                uint64_t w0 = 0;
                std::memcpy(&w0, p, 8);
                s0 = mix(s0 ^ w0, PRIME0);
                p += 8;
                size -= 8;
            }
            if (size > 0) {
                uint64_t tail = 0;
                std::memcpy(&tail, p, size);
                tail |= (uint64_t) size << 56;
                s1 = mix(s1 ^ tail, PRIME1);
            }
        }

        template <typename T>
        void feedPod(const T& value) {
            static_assert(std::is_trivially_copyable_v<T>);
            feedBytes(&value, sizeof(T));
        }

        void feedTag(uint64_t tag) {
            s0 = mix(s0 ^ tag, PRIME0);
            s1 = mix(s1 ^ (tag * 0x9E3779B97F4A7C15ull), PRIME1);
        }

        Digest128 finish() const {
            uint64_t a = fmix64(s0 ^ totalBytes);
            uint64_t b = fmix64(s1 ^ (totalBytes * 0xBF58476D1CE4E5B9ull) ^ a);
            a = fmix64(a ^ b);
            return Digest128{a, b, true};
        }

    private:
        static constexpr uint64_t PRIME0 = 0x9E3779B185EBCA87ull;
        static constexpr uint64_t PRIME1 = 0xC2B2AE3D27D4EB4Full;

        static uint64_t rotl64(uint64_t x, int r) {
            return (x << r) | (x >> (64 - r));
        }

        static uint64_t mix(uint64_t x, uint64_t mul) {
            x *= mul;
            x = rotl64(x, 31);
            return x * 0x94D049BB133111EBull;
        }

        static uint64_t fmix64(uint64_t x) {
            x ^= x >> 30;
            x *= 0xBF58476D1CE4E5B9ull;
            x ^= x >> 27;
            x *= 0x94D049BB133111EBull;
            x ^= x >> 31;
            return x;
        }

        uint64_t s0 = 0x243F6A8885A308D3ull;
        uint64_t s1 = 0x13198A2E03707344ull;
        uint64_t totalBytes = 0;
    };

    // Hashes a packed ShaderUtil::flush() callback payload while ignoring Header::frame.
    // Returns false when the payload is malformed or contains a ShaderUtil::CUSTOM prim
    // (which can vary with shader time and must force a present).
    inline bool feedShaderUtilPayload(DigestBuilder& h, const unsigned char* data, size_t size) {
        if (data == nullptr || size < sizeof(ShaderUtil::Header)) {
            return false;
        }
        ShaderUtil::Header header{};
        std::memcpy(&header, data, sizeof(header));
        if (header.count < 0 || header.extra < 0) {
            return false;
        }
        const size_t primBytes = (size_t) header.count * sizeof(ShaderUtil::Prim);
        const size_t extraBytes = (size_t) header.extra * sizeof(float);
        if (primBytes / sizeof(ShaderUtil::Prim) != (size_t) header.count ||
            extraBytes / sizeof(float) != (size_t) header.extra) {
            return false;
        }
        if (sizeof(ShaderUtil::Header) + primBytes + extraBytes > size) {
            return false;
        }

        h.feedTag(0x534844525041594Cull); // "SHDRPAYL"
        h.feedPod(header.displayPosX);
        h.feedPod(header.displayPosY);
        h.feedPod(header.displaySizeX);
        h.feedPod(header.displaySizeY);
        h.feedPod(header.fbScaleX);
        h.feedPod(header.fbScaleY);
        h.feedPod(header.unit);
        h.feedPod(header.count);
        h.feedPod(header.extra);

        const unsigned char* primPtr = data + sizeof(ShaderUtil::Header);
        for (int i = 0; i < header.count; i++) {
            ShaderUtil::Prim prim{};
            std::memcpy(&prim, primPtr + (size_t) i * sizeof(ShaderUtil::Prim), sizeof(prim));
            if (prim.kind == ShaderUtil::CUSTOM) {
                return false;
            }
        }
        if (primBytes > 0) {
            h.feedBytes(primPtr, primBytes);
        }
        if (extraBytes > 0) {
            h.feedBytes(primPtr + primBytes, extraBytes);
        }
        return true;
    }

    // Tracks the last presented frame digest so identical frames skip redundant GPU render + swap.
    class PresentGate {
    public:
        void invalidate() {
            dirty = true;
        }

        void reset() {
            last = {};
            dirty = true;
        }

        bool shouldPresent(const Digest128& next, bool force) const {
            return force || dirty || !next.valid || !last.valid || next != last;
        }

        void commitPresented(const Digest128& presented) {
            last = presented;
            dirty = !presented.valid;
        }

    private:
        Digest128 last{};
        bool dirty = true;
    };

    struct FrameSignature {
        Digest128 digest{};
        bool forcePresent = false;
    };

    FrameSignature hashDrawData(const ImDrawData* drawData, int width, int height, float clearR, float clearG,
                                float clearB, float clearA, int cornerRadiusPx);

} // namespace UiGfx
