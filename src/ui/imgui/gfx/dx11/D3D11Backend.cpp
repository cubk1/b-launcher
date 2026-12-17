#if defined(_WIN32)

#include "ui/imgui/gfx/dx11/D3D11Backend.h"

#include "ui/imgui/gfx/PrimPack.h"
#include "ui/imgui/gfx/TextureTable.h"
#include "ui/imgui/gfx/generated/ShaderBinDX11.inl"

#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d11_1.h>
#include <dxgi1_3.h>
#include <dcomp.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace UiGfx {

    namespace {

        template <typename T>
        void safeRelease(T*& ptr) {
            if (ptr != nullptr) {
                ptr->Release();
                ptr = nullptr;
            }
        }

        using PFN_D3D11CreateDevice = HRESULT(WINAPI*)(IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT,
                                                       const D3D_FEATURE_LEVEL*, UINT, UINT, ID3D11Device**,
                                                       D3D_FEATURE_LEVEL*, ID3D11DeviceContext**);
        using PFN_DCompositionCreateDevice = HRESULT(WINAPI*)(IDXGIDevice*, REFIID, void**);

        struct D3D11Tex {
            ID3D11Texture2D* tex = nullptr;
            ID3D11ShaderResourceView* srv = nullptr;
            WrapMode wrap = WrapMode::Clamp;
        };

        struct D3D11Device;

        class D3D11Surface final : public Surface {
        public:
            D3D11Device* dev = nullptr;
            HWND hwnd = nullptr;
            IDXGISwapChain* swapChain = nullptr;
            IDCompositionTarget* dcompTarget = nullptr;
            IDCompositionVisual* dcompVisual = nullptr;
            ID3D11Texture2D* backBuffer = nullptr;
            ID3D11RenderTargetView* rtv = nullptr;
            ID3D11Texture2D* resizeTex = nullptr;
            ID3D11RenderTargetView* resizeRtv = nullptr;
            ID3D11Texture2D* resizeStaging = nullptr;
            ID3D11Query* syncQuery = nullptr;
            int curW = 1;
            int curH = 1;
            int pendingW = 1;
            int pendingH = 1;
            int resizeAllocW = 0;
            int resizeAllocH = 0;
            int resizeCaptureW = 0;
            int resizeCaptureH = 0;
            bool capturingResize = false;
            bool usesDComp = false;
            bool flipModel = false;
            bool vsync = true;
            bool imguiReady = false;

            explicit D3D11Surface(D3D11Device* device) : dev(device) {}
            ~D3D11Surface() override;

            ID3D11Texture2D* activeColorTexture() const {
                return capturingResize ? resizeTex : backBuffer;
            }
            ID3D11RenderTargetView* activeRtv() const {
                return capturingResize ? resizeRtv : rtv;
            }
            int activeW() const {
                return capturingResize ? resizeCaptureW : curW;
            }
            int activeH() const {
                return capturingResize ? resizeCaptureH : curH;
            }

            bool init(const SurfaceCreateInfo& info);
            bool createBackBufferViews();
            void releaseBackBufferViews();
            bool applyPendingResize();
            void waitGpuIdle();

            void resize(int width, int height) override;
            void setVsync(bool enabled) override;
            bool supportsAlphaComposition() const override;
            bool nativeAlphaComposition() const override;
            bool initImGui() override;
            void newImGuiFrame() override;
            void shutdownImGui() override;
            bool renderFrame(const FrameClear& clear, ImDrawData* drawData, int cornerRadiusPx) override;
            bool cutCorners(int width, int height, float radius) override;
            void present() override;
            bool supportsResizeCapture() const override;
            bool beginResizeCapture(int width, int height) override;
            bool readResizeCaptureBgra(void* dstBgra, int dstStridePixels, int width, int height,
                                       bool& outTopDown) override;
            void endResizeCapture() override;
            void releaseResizeCapture() override;
            void clearHostTransparent() override;
            void presentImmediateSync() override;
            void trimMemory() override;
        };

        struct D3D11Device final : public Device {
            bool isWarp = false;
            HMODULE d3d11Mod = nullptr;
            HMODULE dcompMod = nullptr;

            ID3D11Device* d3d = nullptr;
            ID3D11DeviceContext* ctx = nullptr;
            ID3D11DeviceContext1* ctx1 = nullptr;
            IDXGIFactory1* factory1 = nullptr;
            IDXGIFactory2* factory2 = nullptr;
            IDCompositionDevice* dcomp = nullptr;

            // Built-in UI shaders
            ID3D11VertexShader* vsQuad = nullptr;
            ID3D11VertexShader* vsPos = nullptr;
            ID3D11VertexShader* vsRoundTex = nullptr;
            ID3D11VertexShader* vsFullscreen = nullptr;
            ID3D11PixelShader* ps[(size_t) PrimPack::ShaderId::Count]{};
            bool shadersOk = false;

            static constexpr UINT RING_CB_BYTES = 64u * 1024u;
            static constexpr UINT RING_CB_ALIGN = 256u; // 16 float4 constants (D3D11.1 offset granularity)
            ID3D11Buffer* vertexCB = nullptr;
            ID3D11Buffer* fragCB = nullptr;
            ID3D11Buffer* ringCB = nullptr;
            bool supportsCbOffset = false;

            struct QueuedDraw {
                PrimPack::ShaderId shader = PrimPack::ShaderId::RoundRect;
                PrimPack::BlendKind blend = PrimPack::BlendKind::Default;
                ID3D11ShaderResourceView* srv = nullptr;
                ID3D11SamplerState* smp = nullptr;
                UINT vFirst = 0;
                UINT vCount = 0;
                UINT fFirst = 0;
                UINT fCount = 0;
            };
            std::vector<QueuedDraw> batchDraws;
            std::vector<unsigned char> batchRingStaging;

            ID3D11BlendState* blendDefault = nullptr;
            ID3D11BlendState* blendAdditive = nullptr;
            ID3D11BlendState* blendMultiply = nullptr;
            ID3D11BlendState* blendScreen = nullptr;
            ID3D11BlendState* blendAddColor = nullptr;
            ID3D11BlendState* blendCornerMask = nullptr;
            ID3D11BlendState* blendDisabled = nullptr;
            ID3D11BlendState* blendSubpixel = nullptr;

            ID3D11RasterizerState* rastScissor = nullptr;
            ID3D11RasterizerState* rastNoScissor = nullptr;
            ID3D11DepthStencilState* depthDisabled = nullptr;
            ID3D11SamplerState* smpClamp = nullptr;
            ID3D11SamplerState* smpRepeat = nullptr;

            ID3D11Texture2D* dummyTex = nullptr;
            ID3D11ShaderResourceView* dummySrv = nullptr;

            // Blur / backdrop capture resources
            ID3D11Texture2D* captureTex = nullptr;
            ID3D11ShaderResourceView* captureSrv = nullptr;
            int captureW = 0;
            int captureH = 0;
            int captureFrame = -1;
            D3D11Surface* captureSurface = nullptr;
            bool captureValid = false;
            bool captureHasMipChain = false;
            bool captureHasMips = false;
            uint64_t captureGen = 0;

            ID3D11Texture2D* dualTex[6]{};
            ID3D11RenderTargetView* dualRtv[6]{};
            ID3D11ShaderResourceView* dualSrv[6]{};
            int dualW[6]{};
            int dualH[6]{};
            uint64_t dualGen = 0;
            int dualIterations = 0;
            float dualOffset = 0.0f;

            TextureTable<D3D11Tex> textures;
            D3D11Surface* activeSurface = nullptr;

            ~D3D11Device() override {
                shutdown();
            }

            bool init(bool warp) {
                isWarp = warp;
                d3d11Mod = LoadLibraryW(L"d3d11.dll");
                if (d3d11Mod == nullptr) {
                    return false;
                }
                auto createDeviceFn =
                        reinterpret_cast<PFN_D3D11CreateDevice>(GetProcAddress(d3d11Mod, "D3D11CreateDevice"));
                if (createDeviceFn == nullptr) {
                    return false;
                }

                D3D_DRIVER_TYPE driverType = warp ? D3D_DRIVER_TYPE_WARP : D3D_DRIVER_TYPE_HARDWARE;
                UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
                const D3D_FEATURE_LEVEL levels11_1[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0,
                                                        D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
                const D3D_FEATURE_LEVEL levels11_0[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1,
                                                        D3D_FEATURE_LEVEL_10_0};
                D3D_FEATURE_LEVEL obtained = D3D_FEATURE_LEVEL_11_0;
                HRESULT hr = createDeviceFn(nullptr, driverType, nullptr, flags, levels11_1, 4, D3D11_SDK_VERSION,
                                            &d3d, &obtained, &ctx);
                if (hr == E_INVALIDARG) {
                    hr = createDeviceFn(nullptr, driverType, nullptr, flags, levels11_0, 3, D3D11_SDK_VERSION, &d3d,
                                        &obtained, &ctx);
                }
                if (FAILED(hr) || d3d == nullptr || ctx == nullptr) {
                    return false;
                }
                D3D11_FEATURE_DATA_D3D11_OPTIONS opts = {};
                if (SUCCEEDED(d3d->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS, &opts, sizeof(opts))) &&
                    opts.ConstantBufferOffsetting != FALSE &&
                    SUCCEEDED(ctx->QueryInterface(__uuidof(ID3D11DeviceContext1), (void**) &ctx1)) &&
                    ctx1 != nullptr) {
                    supportsCbOffset = true;
                }

                IDXGIDevice* dxgiDevice = nullptr;
                IDXGIAdapter* adapter = nullptr;
                if (SUCCEEDED(d3d->QueryInterface(__uuidof(IDXGIDevice), (void**) &dxgiDevice))) {
                    if (SUCCEEDED(dxgiDevice->GetAdapter(&adapter))) {
                        adapter->GetParent(__uuidof(IDXGIFactory1), (void**) &factory1);
                        safeRelease(adapter);
                    }
                    if (factory1 != nullptr) {
                        factory1->QueryInterface(__uuidof(IDXGIFactory2), (void**) &factory2);
                    }
                    if (factory2 != nullptr) {
                        dcompMod = LoadLibraryW(L"dcomp.dll");
                        if (dcompMod != nullptr) {
                            auto dcompFn = reinterpret_cast<PFN_DCompositionCreateDevice>(
                                    GetProcAddress(dcompMod, "DCompositionCreateDevice"));
                            if (dcompFn != nullptr) {
                                dcompFn(dxgiDevice, __uuidof(IDCompositionDevice), (void**) &dcomp);
                            }
                        }
                    }
                    safeRelease(dxgiDevice);
                }
                if (factory1 == nullptr) {
                    return false;
                }
                if (!createPipelineObjects()) {
                    return false;
                }
                return true;
            }

            bool createPipelineObjects() {
                using namespace ShaderBinDX11;
                auto makeVS = [this](const unsigned char* bc, size_t sz, ID3D11VertexShader** out) {
                    return SUCCEEDED(d3d->CreateVertexShader(bc, sz, nullptr, out));
                };
                auto makePS = [this](const unsigned char* bc, size_t sz, PrimPack::ShaderId sid) {
                    return SUCCEEDED(d3d->CreatePixelShader(bc, sz, nullptr, &ps[(size_t) sid]));
                };

                bool ok = makeVS(VS_Quad_DXBC, sizeof(VS_Quad_DXBC), &vsQuad) &&
                        makeVS(VS_Pos_DXBC, sizeof(VS_Pos_DXBC), &vsPos) &&
                        makeVS(VS_RoundTex_DXBC, sizeof(VS_RoundTex_DXBC), &vsRoundTex) &&
                        makeVS(VS_Fullscreen_DXBC, sizeof(VS_Fullscreen_DXBC), &vsFullscreen) &&
                        makePS(PS_RoundRect_DXBC, sizeof(PS_RoundRect_DXBC), PrimPack::ShaderId::RoundRect) &&
                        makePS(PS_CornerMask_DXBC, sizeof(PS_CornerMask_DXBC), PrimPack::ShaderId::CornerMask) &&
                        makePS(PS_RoundTexture_DXBC, sizeof(PS_RoundTexture_DXBC), PrimPack::ShaderId::RoundTexture) &&
                        makePS(PS_RoundRing_DXBC, sizeof(PS_RoundRing_DXBC), PrimPack::ShaderId::RoundRing) &&
                        makePS(PS_Picker_DXBC, sizeof(PS_Picker_DXBC), PrimPack::ShaderId::Picker) &&
                        makePS(PS_Shadow_DXBC, sizeof(PS_Shadow_DXBC), PrimPack::ShaderId::Shadow) &&
                        makePS(PS_Bloom_DXBC, sizeof(PS_Bloom_DXBC), PrimPack::ShaderId::Bloom) &&
                        makePS(PS_RoundTex_DXBC, sizeof(PS_RoundTex_DXBC), PrimPack::ShaderId::RoundTex) &&
                        makePS(PS_Check_DXBC, sizeof(PS_Check_DXBC), PrimPack::ShaderId::Check) &&
                        makePS(PS_Arc_DXBC, sizeof(PS_Arc_DXBC), PrimPack::ShaderId::Arc) &&
                        makePS(PS_Icon_DXBC, sizeof(PS_Icon_DXBC), PrimPack::ShaderId::Icon) &&
                        makePS(PS_Shell_DXBC, sizeof(PS_Shell_DXBC), PrimPack::ShaderId::Shell) &&
                        makePS(PS_Paint_DXBC, sizeof(PS_Paint_DXBC), PrimPack::ShaderId::Paint) &&
                        makePS(PS_DualDown_DXBC, sizeof(PS_DualDown_DXBC), PrimPack::ShaderId::DualDown) &&
                        makePS(PS_DualUp_DXBC, sizeof(PS_DualUp_DXBC), PrimPack::ShaderId::DualUp) &&
                        makePS(PS_Blur_DXBC, sizeof(PS_Blur_DXBC), PrimPack::ShaderId::Blur);
                if (!ok) {
                    return false;
                }

                auto makeCB = [this](UINT bytes, ID3D11Buffer** out) {
                    D3D11_BUFFER_DESC desc = {};
                    desc.ByteWidth = (bytes + 15u) & ~15u;
                    desc.Usage = D3D11_USAGE_DYNAMIC;
                    desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
                    desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
                    return SUCCEEDED(d3d->CreateBuffer(&desc, nullptr, out));
                };
                if (!makeCB((UINT) sizeof(VertexUniforms), &vertexCB) ||
                    !makeCB((UINT) MAX_FRAG_UNIFORM_BYTES, &fragCB)) {
                    return false;
                }
                if (supportsCbOffset) {
                    if (!makeCB(RING_CB_BYTES, &ringCB)) {
                        supportsCbOffset = false;
                    }
                }

                auto makeBlend = [this](bool enable, D3D11_BLEND srcRgb, D3D11_BLEND dstRgb, D3D11_BLEND srcA,
                                        D3D11_BLEND dstA, ID3D11BlendState** out) {
                    D3D11_BLEND_DESC d = {};
                    d.RenderTarget[0].BlendEnable = enable ? TRUE : FALSE;
                    d.RenderTarget[0].SrcBlend = srcRgb;
                    d.RenderTarget[0].DestBlend = dstRgb;
                    d.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
                    d.RenderTarget[0].SrcBlendAlpha = srcA;
                    d.RenderTarget[0].DestBlendAlpha = dstA;
                    d.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
                    d.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
                    return SUCCEEDED(d3d->CreateBlendState(&d, out));
                };

                ok = makeBlend(true, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_ONE,
                               D3D11_BLEND_INV_SRC_ALPHA, &blendDefault) &&
                        makeBlend(true, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_ONE, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_ONE,
                                  &blendAdditive) &&
                        makeBlend(true, D3D11_BLEND_DEST_COLOR, D3D11_BLEND_ZERO, D3D11_BLEND_ZERO, D3D11_BLEND_ONE,
                                  &blendMultiply) &&
                        makeBlend(true, D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_COLOR, D3D11_BLEND_ZERO, D3D11_BLEND_ONE,
                                  &blendScreen) &&
                        makeBlend(true, D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_ONE,
                                  &blendAddColor) &&
                        makeBlend(true, D3D11_BLEND_ZERO, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_ZERO,
                                  D3D11_BLEND_SRC_ALPHA, &blendCornerMask) &&
                        makeBlend(false, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_ONE, D3D11_BLEND_ZERO,
                                  &blendDisabled) &&
                        makeBlend(true, D3D11_BLEND_BLEND_FACTOR, D3D11_BLEND_INV_SRC_COLOR, D3D11_BLEND_ONE,
                                  D3D11_BLEND_INV_SRC_ALPHA, &blendSubpixel);
                if (!ok) {
                    return false;
                }

                D3D11_RASTERIZER_DESC rd = {};
                rd.FillMode = D3D11_FILL_SOLID;
                rd.CullMode = D3D11_CULL_NONE;
                rd.DepthClipEnable = TRUE;
                rd.ScissorEnable = TRUE;
                if (FAILED(d3d->CreateRasterizerState(&rd, &rastScissor))) {
                    return false;
                }
                rd.ScissorEnable = FALSE;
                if (FAILED(d3d->CreateRasterizerState(&rd, &rastNoScissor))) {
                    return false;
                }

                D3D11_DEPTH_STENCIL_DESC dsd = {};
                dsd.DepthEnable = FALSE;
                dsd.StencilEnable = FALSE;
                if (FAILED(d3d->CreateDepthStencilState(&dsd, &depthDisabled))) {
                    return false;
                }

                auto makeSampler = [this](D3D11_TEXTURE_ADDRESS_MODE addr, ID3D11SamplerState** out) {
                    D3D11_SAMPLER_DESC sd = {};
                    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
                    sd.AddressU = addr;
                    sd.AddressV = addr;
                    sd.AddressW = addr;
                    sd.ComparisonFunc = D3D11_COMPARISON_ALWAYS;
                    sd.MinLOD = 0.0f;
                    sd.MaxLOD = D3D11_FLOAT32_MAX;
                    return SUCCEEDED(d3d->CreateSamplerState(&sd, out));
                };
                if (!makeSampler(D3D11_TEXTURE_ADDRESS_CLAMP, &smpClamp) ||
                    !makeSampler(D3D11_TEXTURE_ADDRESS_WRAP, &smpRepeat)) {
                    return false;
                }

                uint32_t zeroPixel = 0;
                D3D11_TEXTURE2D_DESC td = {};
                td.Width = 1;
                td.Height = 1;
                td.MipLevels = 1;
                td.ArraySize = 1;
                td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                td.SampleDesc.Count = 1;
                td.Usage = D3D11_USAGE_IMMUTABLE;
                td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
                D3D11_SUBRESOURCE_DATA init = {&zeroPixel, 4, 0};
                if (SUCCEEDED(d3d->CreateTexture2D(&td, &init, &dummyTex))) {
                    d3d->CreateShaderResourceView(dummyTex, nullptr, &dummySrv);
                }

                shadersOk = true;
                return true;
            }

            void releaseBlurResources() {
                safeRelease(captureSrv);
                safeRelease(captureTex);
                captureW = 0;
                captureH = 0;
                captureValid = false;
                captureHasMipChain = false;
                captureHasMips = false;
                captureSurface = nullptr;
                for (int i = 0; i < 6; i++) {
                    safeRelease(dualRtv[i]);
                    safeRelease(dualSrv[i]);
                    safeRelease(dualTex[i]);
                    dualW[i] = 0;
                    dualH[i] = 0;
                }
                dualGen = 0;
            }

            void uploadBuffer(ID3D11Buffer* buf, const void* data, size_t size) {
                D3D11_MAPPED_SUBRESOURCE mapped = {};
                if (SUCCEEDED(ctx->Map(buf, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
                    std::memcpy(mapped.pData, data, size);
                    ctx->Unmap(buf, 0);
                }
            }

            ID3D11BlendState* blendOf(PrimPack::BlendKind kind) const {
                switch (kind) {
                    case PrimPack::BlendKind::Additive: return blendAdditive;
                    case PrimPack::BlendKind::Multiply: return blendMultiply;
                    case PrimPack::BlendKind::Screen: return blendScreen;
                    case PrimPack::BlendKind::AddColor: return blendAddColor;
                    case PrimPack::BlendKind::CornerMask: return blendCornerMask;
                    case PrimPack::BlendKind::Disabled: return blendDisabled;
                    default: return blendDefault;
                }
            }

            ID3D11VertexShader* vertexShaderFor(PrimPack::ShaderId sid) const {
                switch (sid) {
                    case PrimPack::ShaderId::Shell:
                    case PrimPack::ShaderId::Paint: return vsPos;
                    case PrimPack::ShaderId::RoundTex: return vsRoundTex;
                    case PrimPack::ShaderId::DualDown:
                    case PrimPack::ShaderId::DualUp: return vsFullscreen;
                    default: return vsQuad;
                }
            }

            bool ensureCaptureTarget(int w, int h, bool withMips) {
                if (captureTex != nullptr && captureW == w && captureH == h &&
                    (!withMips || captureHasMipChain)) {
                    return true;
                }
                safeRelease(captureSrv);
                safeRelease(captureTex);
                captureW = 0;
                captureH = 0;
                captureValid = false;
                captureHasMipChain = false;
                captureHasMips = false;
                if (w <= 0 || h <= 0) {
                    return false;
                }
                D3D11_TEXTURE2D_DESC td = {};
                td.Width = (UINT) w;
                td.Height = (UINT) h;
                td.MipLevels = withMips ? 0u : 1u;
                td.ArraySize = 1;
                td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                td.SampleDesc.Count = 1;
                td.Usage = D3D11_USAGE_DEFAULT;
                td.BindFlags = withMips ? (D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET)
                                        : D3D11_BIND_SHADER_RESOURCE;
                td.MiscFlags = withMips ? D3D11_RESOURCE_MISC_GENERATE_MIPS : 0u;
                if (FAILED(d3d->CreateTexture2D(&td, nullptr, &captureTex))) {
                    return false;
                }
                if (FAILED(d3d->CreateShaderResourceView(captureTex, nullptr, &captureSrv))) {
                    safeRelease(captureTex);
                    return false;
                }
                captureW = w;
                captureH = h;
                captureHasMipChain = withMips;
                return true;
            }

            bool ensureDualLevel(int i, int w, int h) {
                w = std::max(1, w);
                h = std::max(1, h);
                if (dualTex[i] != nullptr && dualW[i] == w && dualH[i] == h) {
                    return true;
                }
                safeRelease(dualRtv[i]);
                safeRelease(dualSrv[i]);
                safeRelease(dualTex[i]);
                D3D11_TEXTURE2D_DESC td = {};
                td.Width = (UINT) w;
                td.Height = (UINT) h;
                td.MipLevels = 1;
                td.ArraySize = 1;
                td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                td.SampleDesc.Count = 1;
                td.Usage = D3D11_USAGE_DEFAULT;
                td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
                if (FAILED(d3d->CreateTexture2D(&td, nullptr, &dualTex[i]))) {
                    return false;
                }
                if (FAILED(d3d->CreateRenderTargetView(dualTex[i], nullptr, &dualRtv[i])) ||
                    FAILED(d3d->CreateShaderResourceView(dualTex[i], nullptr, &dualSrv[i]))) {
                    safeRelease(dualRtv[i]);
                    safeRelease(dualSrv[i]);
                    safeRelease(dualTex[i]);
                    return false;
                }
                dualW[i] = w;
                dualH[i] = h;
                return true;
            }

            bool captureScreen(int frame, bool forceRecapture, bool generateMips) {
                ID3D11Texture2D* srcTex = activeSurface != nullptr ? activeSurface->activeColorTexture() : nullptr;
                if (activeSurface == nullptr || srcTex == nullptr) {
                    return false;
                }
                if (forceRecapture) {
                    captureValid = false;
                    captureHasMips = false;
                }
                int w = activeSurface->activeW();
                int h = activeSurface->activeH();
                bool fresh = !(captureValid && captureFrame == frame && captureSurface == activeSurface &&
                               captureW == w && captureH == h && (!generateMips || captureHasMipChain));
                if (!fresh) {
                    if (generateMips && !captureHasMips && captureSrv != nullptr) {
                        ctx->GenerateMips(captureSrv);
                        captureHasMips = true;
                    }
                    return true;
                }
                if (!ensureCaptureTarget(w, h, generateMips)) {
                    return false;
                }
                ID3D11ShaderResourceView* nullSrv = nullptr;
                ctx->PSSetShaderResources(0, 1, &nullSrv);
                D3D11_BOX srcBox = {0, 0, 0, (UINT) w, (UINT) h, 1};
                ctx->CopySubresourceRegion(captureTex, 0, 0, 0, 0, srcTex, 0, &srcBox);
                captureHasMips = false;
                if (generateMips) {
                    ctx->GenerateMips(captureSrv);
                    captureHasMips = true;
                }
                captureValid = true;
                captureFrame = frame;
                captureSurface = activeSurface;
                captureGen++;
                return true;
            }

            bool updateDualKawase(int iterations, float offset) {
                if (dualGen == captureGen && dualIterations == iterations && dualOffset == offset &&
                    dualSrv[0] != nullptr) {
                    return true;
                }
                for (int i = 0; i < iterations; i++) {
                    if (!ensureDualLevel(i, captureW >> (i + 1), captureH >> (i + 1))) {
                        return false;
                    }
                }

                float zeroFactor[4] = {0, 0, 0, 0};
                ctx->OMSetBlendState(blendDisabled, zeroFactor, 0xFFFFFFFFu);
                ctx->RSSetState(rastNoScissor);
                ctx->VSSetShader(vsFullscreen, nullptr, 0);
                ctx->PSSetSamplers(0, 1, &smpClamp);

                ID3D11ShaderResourceView* nullSrv = nullptr;

                auto pass = [&](PrimPack::ShaderId sid, ID3D11ShaderResourceView* srcSrv, int srcW, int srcH,
                                int dstIdx) {
                    ctx->PSSetShaderResources(0, 1, &nullSrv);
                    ctx->OMSetRenderTargets(1, &dualRtv[dstIdx], nullptr);
                    D3D11_VIEWPORT vp = {0.0f, 0.0f, (float) dualW[dstIdx], (float) dualH[dstIdx], 0.0f, 1.0f};
                    ctx->RSSetViewports(1, &vp);
                    DualBlurUniforms u{};
                    u.halfPixelOffset[0] = 0.5f / (float) std::max(1, srcW);
                    u.halfPixelOffset[1] = 0.5f / (float) std::max(1, srcH);
                    u.halfPixelOffset[2] = offset;
                    uploadBuffer(fragCB, &u, sizeof(u));
                    ctx->PSSetConstantBuffers(1, 1, &fragCB);
                    ctx->PSSetShader(ps[(size_t) sid], nullptr, 0);
                    ctx->PSSetShaderResources(0, 1, &srcSrv);
                    ctx->Draw(6, 0);
                };

                ID3D11ShaderResourceView* src = captureSrv;
                int srcW = captureW;
                int srcH = captureH;
                for (int i = 0; i < iterations; i++) {
                    pass(PrimPack::ShaderId::DualDown, src, srcW, srcH, i);
                    src = dualSrv[i];
                    srcW = dualW[i];
                    srcH = dualH[i];
                }
                for (int i = iterations - 2; i >= 0; i--) {
                    pass(PrimPack::ShaderId::DualUp, dualSrv[i + 1], dualW[i + 1], dualH[i + 1], i);
                }

                ctx->PSSetShaderResources(0, 1, &nullSrv);
                dualGen = captureGen;
                dualIterations = iterations;
                dualOffset = offset;
                return true;
            }

            struct DrawStateCache {
                ID3D11BlendState* blend = nullptr;
                ID3D11VertexShader* vs = nullptr;
                ID3D11PixelShader* ps = nullptr;
                ID3D11ShaderResourceView* srv = nullptr;
                ID3D11SamplerState* smp = nullptr;
                bool boundDefaultCBs = false;

                void reset() {
                    blend = nullptr;
                    vs = nullptr;
                    ps = nullptr;
                    srv = nullptr;
                    smp = nullptr;
                    boundDefaultCBs = false;
                }
            };

            void resolvePacketTexture(const PrimPack::DrawPacket& pkt, ID3D11ShaderResourceView* overrideSrv,
                                      ID3D11ShaderResourceView*& outSrv, ID3D11SamplerState*& outSmp) {
                ID3D11ShaderResourceView* srv = overrideSrv;
                ID3D11SamplerState* smp = pkt.useRepeatSampler ? smpRepeat : smpClamp;
                if (srv == nullptr && pkt.texture != 0) {
                    if (const D3D11Tex* tex = textures.find(pkt.texture); tex != nullptr) {
                        srv = tex->srv;
                        if (tex->wrap == WrapMode::Repeat) {
                            smp = smpRepeat;
                        }
                    }
                }
                if (srv == nullptr && (pkt.shader == PrimPack::ShaderId::Paint ||
                                       pkt.shader == PrimPack::ShaderId::RoundTex ||
                                       pkt.shader == PrimPack::ShaderId::RoundTexture)) {
                    srv = dummySrv;
                }
                outSrv = srv;
                outSmp = smp;
            }

            void bindCommonState(PrimPack::ShaderId shader, PrimPack::BlendKind blendKind,
                                 ID3D11ShaderResourceView* srv, ID3D11SamplerState* smp, DrawStateCache& state) {
                ID3D11BlendState* b = blendOf(blendKind);
                if (b != state.blend) {
                    float zeroFactor[4] = {0, 0, 0, 0};
                    ctx->OMSetBlendState(b, zeroFactor, 0xFFFFFFFFu);
                    state.blend = b;
                }
                ID3D11VertexShader* v = vertexShaderFor(shader);
                if (v != state.vs) {
                    ctx->VSSetShader(v, nullptr, 0);
                    state.vs = v;
                }
                ID3D11PixelShader* p = ps[(size_t) shader];
                if (p != state.ps) {
                    ctx->PSSetShader(p, nullptr, 0);
                    state.ps = p;
                }
                if (srv != nullptr) {
                    if (srv != state.srv) {
                        ctx->PSSetShaderResources(0, 1, &srv);
                        state.srv = srv;
                    }
                    if (smp != state.smp) {
                        ctx->PSSetSamplers(0, 1, &smp);
                        state.smp = smp;
                    }
                }
            }

            void flushRingBatch(DrawStateCache& state) {
                if (batchDraws.empty()) {
                    return;
                }
                if (ctx1 != nullptr && ringCB != nullptr && !batchRingStaging.empty()) {
                    D3D11_MAPPED_SUBRESOURCE mapped = {};
                    if (SUCCEEDED(ctx->Map(ringCB, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
                        std::memcpy(mapped.pData, batchRingStaging.data(), batchRingStaging.size());
                        ctx->Unmap(ringCB, 0);
                        state.boundDefaultCBs = false;
                        for (const QueuedDraw& q : batchDraws) {
                            bindCommonState(q.shader, q.blend, q.srv, q.smp, state);
                            ctx1->VSSetConstantBuffers1(0, 1, &ringCB, &q.vFirst, &q.vCount);
                            ctx1->PSSetConstantBuffers1(1, 1, &ringCB, &q.fFirst, &q.fCount);
                            ctx->Draw(6, 0);
                        }
                    }
                }
                batchDraws.clear();
                batchRingStaging.clear();
            }

            void enqueueOrDrawPacket(const PrimPack::DrawPacket& pkt, DrawStateCache& state,
                                     ID3D11ShaderResourceView* overrideSrv = nullptr) {
                ID3D11ShaderResourceView* srv = nullptr;
                ID3D11SamplerState* smp = nullptr;
                resolvePacketTexture(pkt, overrideSrv, srv, smp);

                if (supportsCbOffset && ctx1 != nullptr && ringCB != nullptr) {
                    const UINT vBytes = (UINT) ((sizeof(VertexUniforms) + RING_CB_ALIGN - 1u) & ~(RING_CB_ALIGN - 1u));
                    const UINT fBytes = (UINT) ((pkt.fcbSize + RING_CB_ALIGN - 1u) & ~(RING_CB_ALIGN - 1u));
                    if (vBytes + fBytes <= RING_CB_BYTES) {
                        if (batchRingStaging.size() + vBytes + fBytes > RING_CB_BYTES) {
                            flushRingBatch(state);
                        }
                        const size_t vOff = batchRingStaging.size();
                        const size_t fOff = vOff + vBytes;
                        batchRingStaging.resize(fOff + fBytes);
                        std::memcpy(batchRingStaging.data() + vOff, &pkt.vcb, sizeof(VertexUniforms));
                        std::memcpy(batchRingStaging.data() + fOff, pkt.fcb, pkt.fcbSize);

                        QueuedDraw q;
                        q.shader = pkt.shader;
                        q.blend = pkt.blend;
                        q.srv = srv;
                        q.smp = smp;
                        q.vFirst = (UINT) (vOff / 16u);
                        q.vCount = vBytes / 16u;
                        q.fFirst = (UINT) (fOff / 16u);
                        q.fCount = fBytes / 16u;
                        batchDraws.push_back(q);
                        return;
                    }
                    flushRingBatch(state);
                }

                uploadBuffer(vertexCB, &pkt.vcb, sizeof(VertexUniforms));
                uploadBuffer(fragCB, pkt.fcb, pkt.fcbSize);
                bindCommonState(pkt.shader, pkt.blend, srv, smp, state);
                if (!state.boundDefaultCBs) {
                    ctx->VSSetConstantBuffers(0, 1, &vertexCB);
                    ctx->PSSetConstantBuffers(1, 1, &fragCB);
                    state.boundDefaultCBs = true;
                }
                ctx->Draw(6, 0);
            }

            void drawPacket(const PrimPack::DrawPacket& pkt, ID3D11ShaderResourceView* overrideSrv = nullptr) {
                DrawStateCache state;
                ID3D11ShaderResourceView* srv = nullptr;
                ID3D11SamplerState* smp = nullptr;
                resolvePacketTexture(pkt, overrideSrv, srv, smp);
                uploadBuffer(vertexCB, &pkt.vcb, sizeof(VertexUniforms));
                uploadBuffer(fragCB, pkt.fcb, pkt.fcbSize);
                bindCommonState(pkt.shader, pkt.blend, srv, smp, state);
                ctx->VSSetConstantBuffers(0, 1, &vertexCB);
                ctx->PSSetConstantBuffers(1, 1, &fragCB);
                ctx->Draw(6, 0);
            }

            bool drawCornerMask(int width, int height, float radius) {
                if (width <= 0 || height <= 0 || radius <= 0.0f) {
                    return true;
                }
                ID3D11RenderTargetView* targetRtv = activeSurface != nullptr ? activeSurface->activeRtv() : nullptr;
                if (!shadersOk || targetRtv == nullptr) {
                    return false;
                }
                float w = (float) width;
                float h = (float) height;
                float ortho[4];
                makeOrtho(ortho, 0.0f, w, 0.0f, h);

                PrimPack::DrawPacket pkt{};
                pkt.shader = PrimPack::ShaderId::CornerMask;
                pkt.blend = PrimPack::BlendKind::CornerMask;
                PrimPack::setRect(pkt.vcb, ortho, 0.0f, 0.0f, w, h);
                CornerMaskUniforms u{};
                u.rectSizeRadius[0] = w;
                u.rectSizeRadius[1] = h;
                u.rectSizeRadius[2] = radius;
                std::memcpy(pkt.fcb, &u, sizeof(u));
                pkt.fcbSize = sizeof(u);

                ctx->IASetInputLayout(nullptr);
                ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                ctx->OMSetRenderTargets(1, &targetRtv, nullptr);
                ctx->OMSetDepthStencilState(depthDisabled, 0);
                ctx->RSSetState(rastScissor);
                D3D11_VIEWPORT vp = {0.0f, 0.0f, w, h, 0.0f, 1.0f};
                ctx->RSSetViewports(1, &vp);

                uploadBuffer(vertexCB, &pkt.vcb, sizeof(VertexUniforms));
                uploadBuffer(fragCB, pkt.fcb, pkt.fcbSize);
                float zeroFactor[4] = {0, 0, 0, 0};
                ctx->OMSetBlendState(blendCornerMask, zeroFactor, 0xFFFFFFFFu);
                ctx->VSSetShader(vsQuad, nullptr, 0);
                ctx->VSSetConstantBuffers(0, 1, &vertexCB);
                ctx->PSSetShader(ps[(size_t) PrimPack::ShaderId::CornerMask], nullptr, 0);
                ctx->PSSetConstantBuffers(1, 1, &fragCB);

                int side = std::min({(int) std::ceil(radius) + 1, width, height});
                for (int corner = 0; corner < 4; corner++) {
                    LONG sx = (corner & 1) != 0 ? (LONG) (width - side) : 0;
                    LONG sy = (corner & 2) != 0 ? (LONG) (height - side) : 0;
                    D3D11_RECT sc = {sx, sy, sx + side, sy + side};
                    ctx->RSSetScissorRects(1, &sc);
                    ctx->Draw(6, 0);
                }
                return true;
            }

            // Device interface
            BackendId id() const override {
                return isWarp ? BackendId::Warp : BackendId::Direct3D11;
            }

            bool supportsCustomShaders() const override {
                return false;
            }

            bool supportsSubpixelText() const override {
                return blendSubpixel != nullptr;
            }

            bool prefersNoRedirectionBitmap() const override {
                return dcomp != nullptr;
            }

            bool paintBroken() const override {
                return !shadersOk || ps[(size_t) PrimPack::ShaderId::Paint] == nullptr;
            }

            std::unique_ptr<Surface> createSurface(const SurfaceCreateInfo& info) override {
                auto surface = std::make_unique<D3D11Surface>(this);
                if (!surface->init(info)) {
                    return nullptr;
                }
                return surface;
            }

            uint32_t createTexture(const TextureDesc& desc, const unsigned char* rgba) override {
                if (d3d == nullptr || ctx == nullptr || rgba == nullptr || desc.width <= 0 || desc.height <= 0) {
                    return 0;
                }
                D3D11_TEXTURE2D_DESC td = {};
                td.Width = (UINT) desc.width;
                td.Height = (UINT) desc.height;
                td.MipLevels = desc.generateMipmaps ? 0u : 1u;
                td.ArraySize = 1;
                td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                td.SampleDesc.Count = 1;
                td.Usage = D3D11_USAGE_DEFAULT;
                td.BindFlags = D3D11_BIND_SHADER_RESOURCE | (desc.generateMipmaps ? D3D11_BIND_RENDER_TARGET : 0u);
                td.MiscFlags = desc.generateMipmaps ? D3D11_RESOURCE_MISC_GENERATE_MIPS : 0u;

                D3D11Tex rec{};
                rec.wrap = desc.wrap;
                if (desc.generateMipmaps) {
                    if (FAILED(d3d->CreateTexture2D(&td, nullptr, &rec.tex))) {
                        return 0;
                    }
                    ctx->UpdateSubresource(rec.tex, 0, nullptr, rgba, (UINT) desc.width * 4u, 0);
                } else {
                    D3D11_SUBRESOURCE_DATA init = {rgba, (UINT) desc.width * 4u, 0};
                    if (FAILED(d3d->CreateTexture2D(&td, &init, &rec.tex))) {
                        return 0;
                    }
                }
                if (FAILED(d3d->CreateShaderResourceView(rec.tex, nullptr, &rec.srv))) {
                    safeRelease(rec.tex);
                    return 0;
                }
                if (desc.generateMipmaps) {
                    ctx->GenerateMips(rec.srv);
                }
                uint32_t handle = textures.insert(std::move(rec));
                if (handle == 0) {
                    safeRelease(rec.srv);
                    safeRelease(rec.tex);
                }
                return handle;
            }

            uint32_t createTextureMipChain(const MipLevel* levels, size_t count, WrapMode wrapMode) override {
                if (d3d == nullptr || levels == nullptr || count == 0 || levels[0].rgba == nullptr ||
                    levels[0].width <= 0 || levels[0].height <= 0) {
                    return 0;
                }
                D3D11_TEXTURE2D_DESC td = {};
                td.Width = (UINT) levels[0].width;
                td.Height = (UINT) levels[0].height;
                td.MipLevels = (UINT) count;
                td.ArraySize = 1;
                td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                td.SampleDesc.Count = 1;
                td.Usage = D3D11_USAGE_DEFAULT;
                td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

                std::vector<D3D11_SUBRESOURCE_DATA> init(count);
                for (size_t i = 0; i < count; i++) {
                    init[i].pSysMem = levels[i].rgba;
                    init[i].SysMemPitch = (UINT) levels[i].width * 4u;
                    init[i].SysMemSlicePitch = 0;
                }
                D3D11Tex rec{};
                rec.wrap = wrapMode;
                if (FAILED(d3d->CreateTexture2D(&td, init.data(), &rec.tex))) {
                    return 0;
                }
                if (FAILED(d3d->CreateShaderResourceView(rec.tex, nullptr, &rec.srv))) {
                    safeRelease(rec.tex);
                    return 0;
                }
                uint32_t handle = textures.insert(std::move(rec));
                if (handle == 0) {
                    safeRelease(rec.srv);
                    safeRelease(rec.tex);
                }
                return handle;
            }

            void destroyTexture(uint32_t handle) override {
                D3D11Tex rec{};
                if (textures.erase(handle, &rec)) {
                    safeRelease(rec.srv);
                    safeRelease(rec.tex);
                }
            }

            ImTextureRef imTextureRef(uint32_t handle) const override {
                const D3D11Tex* rec = textures.find(handle);
                if (rec == nullptr || rec->srv == nullptr) {
                    return ImTextureRef(ImTextureID_Invalid);
                }
                return ImTextureRef((ImTextureID) (intptr_t) rec->srv);
            }

            void executePrims(const ShaderUtil::Header& header, const ShaderUtil::Prim* prims, const float* extra,
                              const ImVec4& clipRect) override {
                ID3D11RenderTargetView* targetRtv = activeSurface != nullptr ? activeSurface->activeRtv() : nullptr;
                if (!shadersOk || targetRtv == nullptr) {
                    return;
                }
                int fbW = (int) (header.displaySizeX * header.fbScaleX);
                int fbH = (int) (header.displaySizeY * header.fbScaleY);
                if (fbW <= 0 || fbH <= 0) {
                    return;
                }
                float clipMinX = std::max(0.0f, (clipRect.x - header.displayPosX) * header.fbScaleX);
                float clipMinY = std::max(0.0f, (clipRect.y - header.displayPosY) * header.fbScaleY);
                float clipMaxX = std::min((float) fbW, (clipRect.z - header.displayPosX) * header.fbScaleX);
                float clipMaxY = std::min((float) fbH, (clipRect.w - header.displayPosY) * header.fbScaleY);
                if (clipMaxX <= clipMinX || clipMaxY <= clipMinY) {
                    return;
                }

                float unit = header.unit > 0.0f ? header.unit : 1.0f;
                float L = header.displayPosX / unit;
                float R = (header.displayPosX + header.displaySizeX) / unit;
                float T = header.displayPosY / unit;
                float B = (header.displayPosY + header.displaySizeY) / unit;
                float ortho[4];
                makeOrtho(ortho, L, R, T, B);

                D3D11_VIEWPORT mainVp = {0.0f, 0.0f, (float) fbW, (float) fbH, 0.0f, 1.0f};
                D3D11_RECT mainSc = {(LONG) clipMinX, (LONG) clipMinY, (LONG) clipMaxX, (LONG) clipMaxY};

                DrawStateCache state;
                auto bindMainTarget = [&]() {
                    ctx->IASetInputLayout(nullptr);
                    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                    ctx->OMSetRenderTargets(1, &targetRtv, nullptr);
                    ctx->OMSetDepthStencilState(depthDisabled, 0);
                    ctx->RSSetState(rastScissor);
                    ctx->RSSetViewports(1, &mainVp);
                    ctx->RSSetScissorRects(1, &mainSc);
                    state.reset();
                };

                bindMainTarget();
                batchDraws.clear();
                batchRingStaging.clear();

                for (int i = 0; i < header.count; i++) {
                    const ShaderUtil::Prim& p = prims[i];
                    if (p.kind == ShaderUtil::KAWASE) {
                        flushRingBatch(state);
                        if (!captureScreen(header.frame, p.i[1] != 0, false)) {
                            continue;
                        }
                        int iterations = 1;
                        float offset = 1.0f;
                        PrimPack::kawaseParams(p.f[5], iterations, offset);
                        if (!updateDualKawase(iterations, offset)) {
                            bindMainTarget();
                            continue;
                        }
                        bindMainTarget();
                        PrimPack::DrawPacket pkt =
                                PrimPack::packBlurPrim(p, extra, ortho, captureW, captureH, true);
                        enqueueOrDrawPacket(pkt, state, dualSrv[0]);
                        continue;
                    }
                    if (p.kind == ShaderUtil::BLUR) {
                        flushRingBatch(state);
                        if (!captureScreen(header.frame, p.i[1] != 0, true)) {
                            continue;
                        }
                        bindMainTarget();
                        PrimPack::DrawPacket pkt =
                                PrimPack::packBlurPrim(p, extra, ortho, captureW, captureH, false);
                        enqueueOrDrawPacket(pkt, state, captureSrv);
                        continue;
                    }
                    if (p.kind == ShaderUtil::CUSTOM) {
                        continue;
                    }
                    PrimPack::DrawPacket pkt = PrimPack::packSimplePrim(p, extra, ortho);
                    if (pkt.valid) {
                        enqueueOrDrawPacket(pkt, state);
                    }
                }
                flushRingBatch(state);

                ID3D11ShaderResourceView* nullSrv = nullptr;
                ctx->PSSetShaderResources(0, 1, &nullSrv);
            }

            void beginSubpixelText(const float rgb[3]) override {
                if (ctx != nullptr && blendSubpixel != nullptr) {
                    float factor[4] = {rgb[0], rgb[1], rgb[2], 1.0f};
                    ctx->OMSetBlendState(blendSubpixel, factor, 0xFFFFFFFFu);
                }
            }

            void endSubpixelText() override {
                if (ctx != nullptr && blendDefault != nullptr) {
                    float factor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
                    ctx->OMSetBlendState(blendDefault, factor, 0xFFFFFFFFu);
                }
            }

            void invalidateCapture() override {
                captureValid = false;
            }

            void shutdownShaders() override {
                releaseBlurResources();
            }

            void shutdown() override {
                releaseBlurResources();
                textures.forEach([](D3D11Tex& t) {
                    safeRelease(t.srv);
                    safeRelease(t.tex);
                });
                textures.clear();

                safeRelease(dummySrv);
                safeRelease(dummyTex);
                safeRelease(smpClamp);
                safeRelease(smpRepeat);
                safeRelease(depthDisabled);
                safeRelease(rastScissor);
                safeRelease(rastNoScissor);
                safeRelease(blendDefault);
                safeRelease(blendAdditive);
                safeRelease(blendMultiply);
                safeRelease(blendScreen);
                safeRelease(blendAddColor);
                safeRelease(blendCornerMask);
                safeRelease(blendDisabled);
                safeRelease(blendSubpixel);
                safeRelease(vertexCB);
                safeRelease(fragCB);
                safeRelease(ringCB);
                supportsCbOffset = false;
                batchDraws.clear();
                batchRingStaging.clear();
                safeRelease(vsQuad);
                safeRelease(vsPos);
                safeRelease(vsRoundTex);
                safeRelease(vsFullscreen);
                for (ID3D11PixelShader*& s : ps) {
                    safeRelease(s);
                }
                shadersOk = false;

                safeRelease(dcomp);
                safeRelease(factory2);
                safeRelease(factory1);
                safeRelease(ctx1);
                if (ctx != nullptr) {
                    ctx->ClearState();
                    ctx->Flush();
                    safeRelease(ctx);
                }
                safeRelease(d3d);

                if (dcompMod != nullptr) {
                    FreeLibrary(dcompMod);
                    dcompMod = nullptr;
                }
                if (d3d11Mod != nullptr) {
                    FreeLibrary(d3d11Mod);
                    d3d11Mod = nullptr;
                }
            }
        };

        // ====================================================================
        // D3D11Surface methods
        // ====================================================================

        D3D11Surface::~D3D11Surface() {
            if (imguiReady) {
                shutdownImGui();
            }
            if (dev != nullptr && dev->captureSurface == this) {
                dev->captureValid = false;
                dev->captureSurface = nullptr;
            }
            releaseResizeCapture();
            safeRelease(syncQuery);
            releaseBackBufferViews();
            safeRelease(dcompVisual);
            safeRelease(dcompTarget);
            safeRelease(swapChain);
            if (usesDComp && dev != nullptr && dev->dcomp != nullptr) {
                dev->dcomp->Commit();
            }
        }

        bool D3D11Surface::init(const SurfaceCreateInfo& info) {
            hwnd = (HWND) info.nativeWindow;
            if (hwnd == nullptr || dev == nullptr || dev->d3d == nullptr || dev->factory1 == nullptr) {
                return false;
            }
            curW = pendingW = std::max(1, info.width);
            curH = pendingH = std::max(1, info.height);
            vsync = info.vsync;

            // Preferred path for borderless windows: DirectComposition + premultiplied alpha flip-model swapchain.
            if (info.transparent && dev->dcomp != nullptr && dev->factory2 != nullptr) {
                DXGI_SWAP_CHAIN_DESC1 sd = {};
                sd.Width = (UINT) curW;
                sd.Height = (UINT) curH;
                sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                sd.SampleDesc.Count = 1;
                sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
                sd.BufferCount = 2;
                sd.Scaling = DXGI_SCALING_STRETCH;
                sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
                sd.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;

                IDXGISwapChain1* sc1 = nullptr;
                HRESULT hr = dev->factory2->CreateSwapChainForComposition(dev->d3d, &sd, nullptr, &sc1);
                if (FAILED(hr)) {
                    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
                    hr = dev->factory2->CreateSwapChainForComposition(dev->d3d, &sd, nullptr, &sc1);
                }
                if (SUCCEEDED(hr) && sc1 != nullptr) {
                    swapChain = sc1;
                    if (SUCCEEDED(dev->dcomp->CreateTargetForHwnd(hwnd, TRUE, &dcompTarget)) &&
                        SUCCEEDED(dev->dcomp->CreateVisual(&dcompVisual)) &&
                        SUCCEEDED(dcompVisual->SetContent(swapChain)) &&
                        SUCCEEDED(dcompTarget->SetRoot(dcompVisual)) && SUCCEEDED(dev->dcomp->Commit())) {
                        usesDComp = true;
                        flipModel = true;
                        return createBackBufferViews();
                    }
                    safeRelease(dcompVisual);
                    safeRelease(dcompTarget);
                    safeRelease(swapChain);
                }
            }

            // Standard HWND swapchain path (framed windows, or systems without DirectComposition).
            if (dev->factory2 != nullptr) {
                DXGI_SWAP_CHAIN_DESC1 sd = {};
                sd.Width = (UINT) curW;
                sd.Height = (UINT) curH;
                sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                sd.SampleDesc.Count = 1;
                sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
                sd.BufferCount = 2;
                sd.Scaling = DXGI_SCALING_NONE;
                sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
                sd.AlphaMode = DXGI_ALPHA_MODE_IGNORE;

                IDXGISwapChain1* sc1 = nullptr;
                HRESULT hr = dev->factory2->CreateSwapChainForHwnd(dev->d3d, hwnd, &sd, nullptr, nullptr, &sc1);
                if (FAILED(hr)) {
                    sd.Scaling = DXGI_SCALING_STRETCH;
                    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
                    hr = dev->factory2->CreateSwapChainForHwnd(dev->d3d, hwnd, &sd, nullptr, nullptr, &sc1);
                }
                if (SUCCEEDED(hr) && sc1 != nullptr) {
                    swapChain = sc1;
                    flipModel = true;
                }
            }
            if (swapChain == nullptr) {
                DXGI_SWAP_CHAIN_DESC sd = {};
                sd.BufferCount = 2;
                sd.BufferDesc.Width = (UINT) curW;
                sd.BufferDesc.Height = (UINT) curH;
                sd.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
                sd.OutputWindow = hwnd;
                sd.SampleDesc.Count = 1;
                sd.Windowed = TRUE;
                sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
                if (FAILED(dev->factory1->CreateSwapChain(dev->d3d, &sd, &swapChain))) {
                    return false;
                }
            }
            dev->factory1->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
            return createBackBufferViews();
        }

        bool D3D11Surface::createBackBufferViews() {
            releaseBackBufferViews();
            if (swapChain == nullptr || dev == nullptr || dev->d3d == nullptr) {
                return false;
            }
            if (FAILED(swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**) &backBuffer))) {
                return false;
            }
            if (FAILED(dev->d3d->CreateRenderTargetView(backBuffer, nullptr, &rtv))) {
                safeRelease(backBuffer);
                return false;
            }
            return true;
        }

        void D3D11Surface::releaseBackBufferViews() {
            safeRelease(rtv);
            safeRelease(backBuffer);
        }

        bool D3D11Surface::applyPendingResize() {
            if (pendingW <= 0 || pendingH <= 0) {
                return false;
            }
            if (pendingW == curW && pendingH == curH && rtv != nullptr) {
                return true;
            }
            if (dev == nullptr || dev->ctx == nullptr || swapChain == nullptr) {
                return false;
            }
            dev->ctx->OMSetRenderTargets(0, nullptr, nullptr);
            releaseBackBufferViews();
            if (dev->captureSurface == this) {
                dev->captureValid = false;
            }
            HRESULT hr = swapChain->ResizeBuffers(0, (UINT) pendingW, (UINT) pendingH, DXGI_FORMAT_UNKNOWN, 0);
            if (FAILED(hr)) {
                return false;
            }
            curW = pendingW;
            curH = pendingH;
            return createBackBufferViews();
        }

        void D3D11Surface::resize(int width, int height) {
            if (width > 0 && height > 0) {
                pendingW = width;
                pendingH = height;
            }
        }

        void D3D11Surface::setVsync(bool enabled) {
            vsync = enabled;
        }

        bool D3D11Surface::supportsAlphaComposition() const {
            return usesDComp;
        }

        bool D3D11Surface::nativeAlphaComposition() const {
            return usesDComp;
        }

        bool D3D11Surface::initImGui() {
            if (dev == nullptr || dev->d3d == nullptr || dev->ctx == nullptr) {
                return false;
            }
            ImGui_ImplWin32_Init(hwnd);
            ImGui_ImplDX11_Init(dev->d3d, dev->ctx);
            imguiReady = true;
            return true;
        }

        void D3D11Surface::newImGuiFrame() {
            ImGui_ImplDX11_NewFrame();
            ImGui_ImplWin32_NewFrame();
        }

        void D3D11Surface::shutdownImGui() {
            if (!imguiReady) {
                return;
            }
            ImGui_ImplDX11_Shutdown();
            ImGui_ImplWin32_Shutdown();
            imguiReady = false;
        }

        bool D3D11Surface::renderFrame(const FrameClear& clear, ImDrawData* drawData, int cornerRadiusPx) {
            if (capturingResize) {
                if (resizeRtv == nullptr || resizeCaptureW <= 0 || resizeCaptureH <= 0) {
                    return false;
                }
                dev->activeSurface = this;
                dev->ctx->OMSetRenderTargets(1, &resizeRtv, nullptr);
                D3D11_VIEWPORT vp = {0.0f, 0.0f, (float) resizeCaptureW, (float) resizeCaptureH, 0.0f, 1.0f};
                dev->ctx->RSSetViewports(1, &vp);
                const float color[4] = {clear.r, clear.g, clear.b, clear.a};
                dev->ctx->ClearRenderTargetView(resizeRtv, color);
                if (drawData != nullptr) {
                    ImGui_ImplDX11_RenderDrawData(drawData);
                }
                dev->activeSurface = nullptr;
                return true;
            }
            if (!applyPendingResize() || rtv == nullptr) {
                return false;
            }
            dev->activeSurface = this;
            dev->ctx->OMSetRenderTargets(1, &rtv, nullptr);
            D3D11_VIEWPORT vp = {0.0f, 0.0f, (float) curW, (float) curH, 0.0f, 1.0f};
            dev->ctx->RSSetViewports(1, &vp);
            const float color[4] = {clear.r, clear.g, clear.b, clear.a};
            dev->ctx->ClearRenderTargetView(rtv, color);
            if (drawData != nullptr) {
                ImGui_ImplDX11_RenderDrawData(drawData);
            }
            if (cornerRadiusPx > 0) {
                dev->drawCornerMask(curW, curH, (float) cornerRadiusPx);
            }
            dev->activeSurface = nullptr;
            return true;
        }

        bool D3D11Surface::cutCorners(int width, int height, float radius) {
            if (dev == nullptr) {
                return false;
            }
            dev->activeSurface = this;
            bool ok = dev->drawCornerMask(width, height, radius);
            dev->activeSurface = nullptr;
            return ok;
        }

        void D3D11Surface::waitGpuIdle() {
            if (dev == nullptr || dev->ctx == nullptr || dev->d3d == nullptr) {
                return;
            }
            if (syncQuery == nullptr) {
                D3D11_QUERY_DESC qd = {};
                qd.Query = D3D11_QUERY_EVENT;
                dev->d3d->CreateQuery(&qd, &syncQuery);
            }
            if (syncQuery != nullptr) {
                dev->ctx->End(syncQuery);
                dev->ctx->Flush();
                BOOL done = FALSE;
                for (int i = 0; i < 4000; i++) {
                    HRESULT hr = dev->ctx->GetData(syncQuery, &done, sizeof(done), 0);
                    if (hr == S_OK && done) {
                        break;
                    }
                    if (hr != S_FALSE) {
                        break;
                    }
                    SwitchToThread();
                }
            } else {
                dev->ctx->Flush();
            }
        }

        void D3D11Surface::present() {
            if (swapChain == nullptr) {
                return;
            }
            // The swap chain was bound & committed to the DirectComposition visual in init();
            // Present() updates the bound visual directly without redundant dcomp->Commit() calls.
            swapChain->Present(vsync ? 1u : 0u, 0u);
        }

        bool D3D11Surface::supportsResizeCapture() const {
            return true;
        }

        bool D3D11Surface::beginResizeCapture(int width, int height) {
            if (dev == nullptr || dev->d3d == nullptr || width <= 0 || height <= 0) {
                return false;
            }
            constexpr int MAX_DIM = D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION;
            if (width > MAX_DIM || height > MAX_DIM) {
                return false;
            }
            if (resizeTex == nullptr || resizeRtv == nullptr || resizeStaging == nullptr || width > resizeAllocW ||
                height > resizeAllocH) {
                int allocW = std::min(MAX_DIM, (std::max(width, resizeAllocW) + 255) / 256 * 256);
                int allocH = std::min(MAX_DIM, (std::max(height, resizeAllocH) + 255) / 256 * 256);
                releaseResizeCapture();
                if (dev->ctx != nullptr) {
                    dev->ctx->Flush();
                }

                D3D11_TEXTURE2D_DESC td = {};
                td.Width = (UINT) allocW;
                td.Height = (UINT) allocH;
                td.MipLevels = 1;
                td.ArraySize = 1;
                td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                td.SampleDesc.Count = 1;
                td.Usage = D3D11_USAGE_DEFAULT;
                td.BindFlags = D3D11_BIND_RENDER_TARGET;
                if (FAILED(dev->d3d->CreateTexture2D(&td, nullptr, &resizeTex)) ||
                    FAILED(dev->d3d->CreateRenderTargetView(resizeTex, nullptr, &resizeRtv))) {
                    releaseResizeCapture();
                    return false;
                }

                D3D11_TEXTURE2D_DESC sd = td;
                sd.Usage = D3D11_USAGE_STAGING;
                sd.BindFlags = 0;
                sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                if (FAILED(dev->d3d->CreateTexture2D(&sd, nullptr, &resizeStaging))) {
                    releaseResizeCapture();
                    return false;
                }
                resizeAllocW = allocW;
                resizeAllocH = allocH;
            }
            resizeCaptureW = width;
            resizeCaptureH = height;
            capturingResize = true;
            return true;
        }

        bool D3D11Surface::readResizeCaptureBgra(void* dstBgra, int dstStridePixels, int width, int height,
                                                 bool& outTopDown) {
            outTopDown = true;
            if (dev == nullptr || dev->ctx == nullptr || resizeTex == nullptr || resizeStaging == nullptr ||
                dstBgra == nullptr || width <= 0 || height <= 0 || width > resizeAllocW || height > resizeAllocH ||
                dstStridePixels < width) {
                return false;
            }
            D3D11_BOX box = {0, 0, 0, (UINT) width, (UINT) height, 1};
            dev->ctx->CopySubresourceRegion(resizeStaging, 0, 0, 0, 0, resizeTex, 0, &box);
            D3D11_MAPPED_SUBRESOURCE mapped = {};
            if (FAILED(dev->ctx->Map(resizeStaging, 0, D3D11_MAP_READ, 0, &mapped)) || mapped.pData == nullptr) {
                return false;
            }
            const auto* src = static_cast<const unsigned char*>(mapped.pData);
            auto* dst = static_cast<unsigned char*>(dstBgra);
            size_t rowBytes = (size_t) width * 4u;
            size_t dstPitch = (size_t) dstStridePixels * 4u;
            for (int y = 0; y < height; y++) {
                std::memcpy(dst + (size_t) y * dstPitch, src + (size_t) y * mapped.RowPitch, rowBytes);
            }
            dev->ctx->Unmap(resizeStaging, 0);
            return true;
        }

        void D3D11Surface::endResizeCapture() {
            capturingResize = false;
        }

        void D3D11Surface::releaseResizeCapture() {
            capturingResize = false;
            if (dev != nullptr && dev->captureSurface == this) {
                dev->captureValid = false;
            }
            safeRelease(resizeRtv);
            safeRelease(resizeTex);
            safeRelease(resizeStaging);
            resizeAllocW = 0;
            resizeAllocH = 0;
            resizeCaptureW = 0;
            resizeCaptureH = 0;
            if (dev != nullptr && dev->ctx != nullptr) {
                dev->ctx->Flush();
            }
        }

        void D3D11Surface::clearHostTransparent() {
            if (dev == nullptr || dev->ctx == nullptr || swapChain == nullptr || rtv == nullptr) {
                return;
            }
            const float zero[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            dev->ctx->OMSetRenderTargets(1, &rtv, nullptr);
            dev->ctx->ClearRenderTargetView(rtv, zero);
            swapChain->Present(0u, 0u);
            if (usesDComp && dev->dcomp != nullptr) {
                dev->dcomp->Commit();
            }
            waitGpuIdle();
        }

        void D3D11Surface::presentImmediateSync() {
            if (swapChain == nullptr) {
                return;
            }
            swapChain->Present(0u, 0u);
            if (usesDComp && dev != nullptr && dev->dcomp != nullptr) {
                dev->dcomp->Commit();
            }
            waitGpuIdle();
        }

        void D3D11Surface::trimMemory() {
            if (dev == nullptr) {
                return;
            }
            dev->releaseBlurResources();
            if (dev->ctx != nullptr) {
                dev->ctx->Flush();
            }
            if (dev->d3d != nullptr) {
                IDXGIDevice3* dxgi3 = nullptr;
                if (SUCCEEDED(dev->d3d->QueryInterface(__uuidof(IDXGIDevice3), (void**) &dxgi3)) && dxgi3 != nullptr) {
                    dxgi3->Trim();
                    dxgi3->Release();
                }
            }
        }

    } // namespace

    std::unique_ptr<Device> createD3D11Device(bool warp) {
        auto dev = std::make_unique<D3D11Device>();
        if (!dev->init(warp)) {
            return nullptr;
        }
        return dev;
    }

} // namespace UiGfx

#endif // _WIN32
