#include "ui/imgui/gfx/FrameDigest.h"
#include "ui/imgui/gfx/GfxSelection.h"
#include "ui/imgui/gfx/PrimPack.h"
#include "ui/imgui/gfx/ShaderUniforms.h"
#include "ui/imgui/gfx/TextureTable.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace {

    int failures = 0;

    void check(bool cond, const char* expr, int line) {
        if (!cond) {
            std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
            failures++;
        }
    }

#define CHECK(expr) check((expr), #expr, __LINE__)

    void testParsing() {
        using namespace UiGfx;
        CHECK(parseBackendId("") == BackendId::Auto);
        CHECK(parseBackendId("  AUTO ") == BackendId::Auto);
        CHECK(parseBackendId("opengl") == BackendId::OpenGL);
        CHECK(parseBackendId("GL") == BackendId::OpenGL);
        CHECK(parseBackendId("d3d11") == BackendId::Direct3D11);
        CHECK(parseBackendId("DX11") == BackendId::Direct3D11);
        CHECK(parseBackendId("direct3d11") == BackendId::Direct3D11);
        CHECK(parseBackendId("warp") == BackendId::Warp);
        CHECK(parseBackendId("software") == BackendId::Warp);
        CHECK(parseBackendId("metal") == BackendId::Metal);
        CHECK(parseBackendId("vulkan") == BackendId::Vulkan);
        CHECK(parseBackendId("vk") == BackendId::Vulkan);
        CHECK(!parseBackendId("direct3d9").has_value());
        CHECK(!parseBackendId("unknown").has_value());

        for (BackendId id : {BackendId::Auto, BackendId::OpenGL, BackendId::Direct3D11, BackendId::Warp,
                             BackendId::Metal, BackendId::Vulkan}) {
            CHECK(parseBackendId(backendKey(id)) == id);
            CHECK(backendLocaleKey(id) != nullptr && backendLocaleKey(id)[0] != '\0');
        }
    }

    void testPlatformSupportAndFallback() {
        using namespace UiGfx;
        // Windows default chain: D3D11 -> OpenGL -> WARP
        auto winAuto = fallbackChain(BackendId::Auto, HostPlatform::Windows);
        CHECK((winAuto == std::vector<BackendId>{BackendId::Direct3D11, BackendId::OpenGL, BackendId::Warp}));

        // Windows explicit Vulkan: Vulkan -> D3D11 -> OpenGL -> WARP
        auto winVk = fallbackChain(BackendId::Vulkan, HostPlatform::Windows);
        CHECK((winVk ==
               std::vector<BackendId>{BackendId::Vulkan, BackendId::Direct3D11, BackendId::OpenGL, BackendId::Warp}));

        // Windows crash recovery from D3D11: demotes D3D11 to last resort -> OpenGL -> WARP -> D3D11
        auto winCrash = fallbackChain(BackendId::Auto, HostPlatform::Windows, BackendId::Direct3D11);
        CHECK((winCrash == std::vector<BackendId>{BackendId::OpenGL, BackendId::Warp, BackendId::Direct3D11}));

        // Windows crash recovery from explicit OpenGL -> tries D3D11 -> WARP -> OpenGL
        auto winGlCrash = fallbackChain(BackendId::OpenGL, HostPlatform::Windows, BackendId::OpenGL);
        CHECK((winGlCrash == std::vector<BackendId>{BackendId::Direct3D11, BackendId::Warp, BackendId::OpenGL}));

        // macOS default chain: Metal -> OpenGL
        auto macAuto = fallbackChain(BackendId::Auto, HostPlatform::MacOS);
        CHECK((macAuto == std::vector<BackendId>{BackendId::Metal, BackendId::OpenGL}));

        auto macCrash = fallbackChain(BackendId::Auto, HostPlatform::MacOS, BackendId::Metal);
        CHECK((macCrash == std::vector<BackendId>{BackendId::OpenGL, BackendId::Metal}));

        // Unsupported explicit request on macOS (e.g. D3D11) is ignored cleanly
        auto macBad = fallbackChain(BackendId::Direct3D11, HostPlatform::MacOS);
        CHECK((macBad == std::vector<BackendId>{BackendId::Metal, BackendId::OpenGL}));

        // Linux default chain: OpenGL -> Vulkan
        auto linAuto = fallbackChain(BackendId::Auto, HostPlatform::Linux);
        CHECK((linAuto == std::vector<BackendId>{BackendId::OpenGL, BackendId::Vulkan}));

        auto linVk = fallbackChain(BackendId::Vulkan, HostPlatform::Linux);
        CHECK((linVk == std::vector<BackendId>{BackendId::Vulkan, BackendId::OpenGL}));

        CHECK(isBackendSupportedOn(BackendId::Direct3D11, HostPlatform::Windows));
        CHECK(!isBackendSupportedOn(BackendId::Direct3D11, HostPlatform::Linux));
        CHECK(!isBackendSupportedOn(BackendId::Metal, HostPlatform::Windows));
        CHECK(isBackendSupportedOn(BackendId::Metal, HostPlatform::MacOS));
        CHECK(isBackendSupportedOn(BackendId::Vulkan, HostPlatform::Windows));
        CHECK(isBackendSupportedOn(BackendId::Vulkan, HostPlatform::Linux));
        CHECK(!isBackendSupportedOn(BackendId::Vulkan, HostPlatform::MacOS));
    }

    void testSentinel() {
        using namespace UiGfx;
        std::filesystem::path tmp = std::filesystem::temp_directory_path() / "b-launcher-test-gfx-sentinel";
        std::error_code ec;
        std::filesystem::remove_all(tmp, ec);
        std::filesystem::path sentinel = tmp / ".renderer-sentinel";

        CHECK(!readSentinel(sentinel).has_value());
        CHECK(!armSentinel(sentinel, BackendId::Auto));
        CHECK(armSentinel(sentinel, BackendId::Vulkan));
        CHECK(readSentinel(sentinel) == BackendId::Vulkan);

        CHECK(armSentinel(sentinel, BackendId::Direct3D11));
        CHECK(readSentinel(sentinel) == BackendId::Direct3D11);

        clearSentinel(sentinel);
        CHECK(!readSentinel(sentinel).has_value());
        std::filesystem::remove_all(tmp, ec);
    }

    void testTextureTable() {
        using namespace UiGfx;
        TextureTable<int> table;
        CHECK(table.activeCount() == 0);
        CHECK(table.find(0) == nullptr);

        uint32_t h1 = table.insert(101);
        uint32_t h2 = table.insert(202);
        CHECK(h1 != 0 && h2 != 0 && h1 != h2);
        CHECK(table.activeCount() == 2);
        CHECK(table.find(h1) != nullptr && *table.find(h1) == 101);
        CHECK(table.find(h2) != nullptr && *table.find(h2) == 202);

        int removed = 0;
        CHECK(table.erase(h1, &removed));
        CHECK(removed == 101);
        CHECK(table.activeCount() == 1);
        CHECK(table.find(h1) == nullptr);
        CHECK(!table.erase(h1)); // Double-erase safely ignored

        // Slot reuse must yield a new generation handle so stale h1 stays invalid
        uint32_t h3 = table.insert(303);
        CHECK(h3 != 0 && h3 != h1);
        CHECK((h3 & TextureTable<int>::INDEX_MASK) == (h1 & TextureTable<int>::INDEX_MASK));
        CHECK(table.find(h1) == nullptr);
        CHECK(table.find(h3) != nullptr && *table.find(h3) == 303);
    }

    void testUniformsAndPack() {
        using namespace UiGfx;
        float col[4]{};
        packColor(col, 0x80FF8040u);
        CHECK(std::fabs(col[0] - 1.0f) < 1e-4f);
        CHECK(std::fabs(col[1] - (128.0f / 255.0f)) < 1e-4f);
        CHECK(std::fabs(col[2] - (64.0f / 255.0f)) < 1e-4f);
        CHECK(std::fabs(col[3] - (128.0f / 255.0f)) < 1e-4f);

        float ortho[4]{};
        makeOrtho(ortho, 0.0f, 800.0f, 0.0f, 600.0f);
        // Top-left (0, 0) -> (-1, +1); bottom-right (800, 600) -> (+1, -1)
        CHECK(std::fabs(0.0f * ortho[0] + ortho[2] - (-1.0f)) < 1e-4f);
        CHECK(std::fabs(0.0f * ortho[1] + ortho[3] - (1.0f)) < 1e-4f);
        CHECK(std::fabs(800.0f * ortho[0] + ortho[2] - (1.0f)) < 1e-4f);
        CHECK(std::fabs(600.0f * ortho[1] + ortho[3] - (-1.0f)) < 1e-4f);

        int iters = 0;
        float off = 0.0f;
        PrimPack::kawaseParams(20.0f, iters, off);
        CHECK(iters >= 1 && iters <= 5);
        CHECK(off >= 0.5f && off <= 3.0f);
    }

    void testFrameDigest() {
        using namespace UiGfx;

        // DigestBuilder determinism & 1-bit avalanche across chunk and tail sizes
        auto hashBuf = [](const std::vector<unsigned char>& buf) {
            DigestBuilder b;
            b.feedBytes(buf.data(), buf.size());
            return b.finish();
        };
        std::vector<unsigned char> data(67);
        for (size_t i = 0; i < data.size(); i++) {
            data[i] = (unsigned char) (i * 17u + 3u);
        }
        Digest128 d1 = hashBuf(data);
        Digest128 d2 = hashBuf(data);
        CHECK(d1.valid && d1 == d2);

        data[33] ^= 0x01u;
        Digest128 dMid = hashBuf(data);
        CHECK(dMid != d1);
        data[33] ^= 0x01u;

        data[66] ^= 0x80u;
        Digest128 dTail = hashBuf(data);
        CHECK(dTail != d1);
        data[66] ^= 0x80u;

        Digest128 empty = hashBuf({});
        CHECK(empty.valid && empty != d1);

        // feedShaderUtilPayload: Header::frame must be ignored; Prim & extra changes must register;
        // ShaderUtil::CUSTOM and truncated buffers must return false (force present).
        auto packPayload = [](int frame, int kind, uint32_t color, float extraVal) {
            ShaderUtil::Header header{};
            header.displayPosX = 0.0f;
            header.displayPosY = 0.0f;
            header.displaySizeX = 1280.0f;
            header.displaySizeY = 720.0f;
            header.fbScaleX = 1.0f;
            header.fbScaleY = 1.0f;
            header.unit = 1.0f;
            header.frame = frame;
            header.count = 1;
            header.extra = 1;

            ShaderUtil::Prim prim{};
            prim.kind = kind;
            prim.f[0] = 10.0f;
            prim.f[1] = 20.0f;
            prim.f[2] = 100.0f;
            prim.f[3] = 40.0f;
            prim.c[0] = color;

            std::vector<unsigned char> buf(sizeof(header) + sizeof(prim) + sizeof(float));
            std::memcpy(buf.data(), &header, sizeof(header));
            std::memcpy(buf.data() + sizeof(header), &prim, sizeof(prim));
            std::memcpy(buf.data() + sizeof(header) + sizeof(prim), &extraVal, sizeof(extraVal));
            return buf;
        };

        auto pFrame1 = packPayload(1, ShaderUtil::ROUND_RECT, 0xFF112233u, 0.5f);
        auto pFrame999 = packPayload(999, ShaderUtil::ROUND_RECT, 0xFF112233u, 0.5f);
        auto pDiffColor = packPayload(1, ShaderUtil::ROUND_RECT, 0xFF112234u, 0.5f);
        auto pDiffExtra = packPayload(1, ShaderUtil::ROUND_RECT, 0xFF112233u, 0.75f);
        auto pCustom = packPayload(1, ShaderUtil::CUSTOM, 0xFF112233u, 0.5f);

        DigestBuilder hA, hB, hColor, hExtra, hCustom, hTrunc;
        CHECK(feedShaderUtilPayload(hA, pFrame1.data(), pFrame1.size()));
        CHECK(feedShaderUtilPayload(hB, pFrame999.data(), pFrame999.size()));
        CHECK(feedShaderUtilPayload(hColor, pDiffColor.data(), pDiffColor.size()));
        CHECK(feedShaderUtilPayload(hExtra, pDiffExtra.data(), pDiffExtra.size()));
        CHECK(!feedShaderUtilPayload(hCustom, pCustom.data(), pCustom.size()));
        CHECK(!feedShaderUtilPayload(hTrunc, pFrame1.data(), pFrame1.size() - 1));
        CHECK(!feedShaderUtilPayload(hTrunc, nullptr, 0));

        CHECK(hA.finish() == hB.finish());
        CHECK(hA.finish() != hColor.finish());
        CHECK(hA.finish() != hExtra.finish());

        // PresentGate state transitions
        PresentGate gate;
        Digest128 sigA = hA.finish();
        Digest128 sigB = hColor.finish();
        Digest128 invalid{};

        CHECK(gate.shouldPresent(sigA, false)); // First frame must present
        gate.commitPresented(sigA);
        CHECK(!gate.shouldPresent(sigA, false)); // Identical frame skipped
        CHECK(gate.shouldPresent(sigA, true));   // Explicit force overrides skip
        CHECK(!gate.shouldPresent(sigA, false)); // Force did not poison stored digest
        CHECK(gate.shouldPresent(sigB, false));  // Different digest presents
        CHECK(gate.shouldPresent(invalid, false));

        gate.invalidate();
        CHECK(gate.shouldPresent(sigA, false)); // Invalidation forces next present
        gate.commitPresented(sigA);
        CHECK(!gate.shouldPresent(sigA, false));

        gate.reset();
        CHECK(gate.shouldPresent(sigA, false));
    }

} // namespace

int main() {
    testParsing();
    testPlatformSupportAndFallback();
    testSentinel();
    testTextureTable();
    testUniformsAndPack();
    testFrameDigest();
    if (failures > 0) {
        std::fprintf(stderr, "%d test failure(s)\n", failures);
        return 1;
    }
    std::printf("test_gfx: all checks passed\n");
    return 0;
}
