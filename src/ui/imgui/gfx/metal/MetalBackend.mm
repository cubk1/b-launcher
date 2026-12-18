#if defined(__APPLE__)

#include "ui/imgui/gfx/metal/MetalBackend.h"

#include "ui/imgui/gfx/PrimPack.h"
#include "ui/imgui/gfx/TextureTable.h"
#include "ui/imgui/gfx/generated/ShaderSrcMTL.inl"

#include "imgui_impl_metal.h"
#include "imgui_impl_sdl3.h"

#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_metal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace UiGfx {

    namespace {

        using MtlDevice = id<MTLDevice>;
        using MtlCommandQueue = id<MTLCommandQueue>;
        using MtlLibrary = id<MTLLibrary>;
        using MtlFunction = id<MTLFunction>;
        using MtlDepthStencilState = id<MTLDepthStencilState>;
        using MtlSamplerState = id<MTLSamplerState>;
        using MtlTexture = id<MTLTexture>;
        using MtlRenderPipelineState = id<MTLRenderPipelineState>;
        using MtlCommandBuffer = id<MTLCommandBuffer>;
        using MtlRenderCommandEncoder = id<MTLRenderCommandEncoder>;
        using MtlBlitCommandEncoder = id<MTLBlitCommandEncoder>;
        using MtlDrawable = id<CAMetalDrawable>;

        struct MetalTex {
            MtlTexture tex = nil;
            WrapMode wrap = WrapMode::Clamp;
        };

        NSUInteger mipCountFor(int w, int h) {
            NSUInteger levels = 1;
            int side = std::max(w, h);
            while (side > 1) {
                side >>= 1;
                levels++;
            }
            return levels;
        }

        struct MetalDevice;

        class MetalSurface final : public Surface {
        public:
            MetalDevice* dev = nullptr;
            SDL_Window* window = nullptr;
            SDL_MetalView view = nullptr;
            CAMetalLayer* layer = nil;
            MtlDrawable currentDrawable = nil;
            MtlCommandBuffer currentCmdBuf = nil;
            int curW = 1;
            int curH = 1;
            bool transparent = false;
            bool vsync = true;
            bool imguiReady = false;

            explicit MetalSurface(MetalDevice* device) : dev(device) {}
            ~MetalSurface() override;

            bool init(const SurfaceCreateInfo& info);
            void resize(int width, int height) override;
            void setVsync(bool enabled) override;
            bool supportsAlphaComposition() const override;
            bool initImGui() override;
            void newImGuiFrame() override;
            void shutdownImGui() override;
            bool renderFrame(const FrameClear& clear, ImDrawData* drawData, int cornerRadiusPx) override;
            void present() override;
            void trimMemory() override;
        };

        struct MetalDevice final : public Device {
            MtlDevice mtlDevice = nil;
            MtlCommandQueue queue = nil;
            MtlLibrary library = nil;
            MtlLibrary imguiSubpixelLib = nil;

            MtlDepthStencilState depthDisabled = nil;
            MtlSamplerState smpClamp = nil;
            MtlSamplerState smpRepeat = nil;
            MtlTexture dummyTex = nil;

            // Pipeline cache indexed by [ShaderId][BlendKind]
            MtlRenderPipelineState pipelines[(size_t) PrimPack::ShaderId::Count][7]{};
            MtlRenderPipelineState subpixelPso = nil;
            bool shadersOk = false;

            // Backdrop capture & Dual-Kawase textures
            MtlTexture captureTex = nil;
            int captureW = 0;
            int captureH = 0;
            int captureFrame = -1;
            MetalSurface* captureSurface = nullptr;
            bool captureValid = false;
            bool captureHasMipChain = false;
            bool captureHasMips = false;
            uint64_t captureGen = 0;

            MtlTexture dualTex[6]{};
            int dualW[6]{};
            int dualH[6]{};
            uint64_t dualGen = 0;
            int dualIterations = 0;
            float dualOffset = 0.0f;

            // Active frame state (valid during MetalSurface::renderFrame)
            MetalSurface* activeSurface = nullptr;
            MtlCommandBuffer activeCmdBuf = nil;
            MtlRenderCommandEncoder activeEncoder = nil;
            MtlTexture activeDrawableTex = nil;

            TextureTable<MetalTex> textures;

            ~MetalDevice() override {
                shutdownImpl();
            }

            bool init() {
                @autoreleasepool {
                    mtlDevice = MTLCreateSystemDefaultDevice();
                    if (mtlDevice == nil) {
                        std::fprintf(stderr, "[MetalBackend] MTLCreateSystemDefaultDevice returned nil\n");
                        return false;
                    }
                    queue = [mtlDevice newCommandQueue];
                    if (queue == nil) {
                        std::fprintf(stderr, "[MetalBackend] newCommandQueue returned nil\n");
                        return false;
                    }
                    if (!createPipelineObjects()) {
                        return false;
                    }
                    return true;
                }
            }

            static void configureBlend(MTLRenderPipelineColorAttachmentDescriptor* att, PrimPack::BlendKind blend) {
                if (blend == PrimPack::BlendKind::Disabled) {
                    att.blendingEnabled = NO;
                    return;
                }
                att.blendingEnabled = YES;
                att.rgbBlendOperation = MTLBlendOperationAdd;
                att.alphaBlendOperation = MTLBlendOperationAdd;
                switch (blend) {
                    case PrimPack::BlendKind::Additive:
                        att.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
                        att.destinationRGBBlendFactor = MTLBlendFactorOne;
                        att.sourceAlphaBlendFactor = MTLBlendFactorSourceAlpha;
                        att.destinationAlphaBlendFactor = MTLBlendFactorOne;
                        break;
                    case PrimPack::BlendKind::Multiply:
                        att.sourceRGBBlendFactor = MTLBlendFactorDestinationColor;
                        att.destinationRGBBlendFactor = MTLBlendFactorZero;
                        att.sourceAlphaBlendFactor = MTLBlendFactorZero;
                        att.destinationAlphaBlendFactor = MTLBlendFactorOne;
                        break;
                    case PrimPack::BlendKind::Screen:
                        att.sourceRGBBlendFactor = MTLBlendFactorOne;
                        att.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceColor;
                        att.sourceAlphaBlendFactor = MTLBlendFactorZero;
                        att.destinationAlphaBlendFactor = MTLBlendFactorOne;
                        break;
                    case PrimPack::BlendKind::AddColor:
                        att.sourceRGBBlendFactor = MTLBlendFactorOne;
                        att.destinationRGBBlendFactor = MTLBlendFactorOne;
                        att.sourceAlphaBlendFactor = MTLBlendFactorZero;
                        att.destinationAlphaBlendFactor = MTLBlendFactorOne;
                        break;
                    case PrimPack::BlendKind::CornerMask:
                        att.sourceRGBBlendFactor = MTLBlendFactorZero;
                        att.destinationRGBBlendFactor = MTLBlendFactorSourceAlpha;
                        att.sourceAlphaBlendFactor = MTLBlendFactorZero;
                        att.destinationAlphaBlendFactor = MTLBlendFactorSourceAlpha;
                        break;
                    default:
                        att.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
                        att.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
                        att.sourceAlphaBlendFactor = MTLBlendFactorOne;
                        att.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
                        break;
                }
            }

            static NSString* vertexFnName(PrimPack::ShaderId sid) {
                switch (sid) {
                    case PrimPack::ShaderId::Shell:
                    case PrimPack::ShaderId::Paint: return @"vs_pos";
                    case PrimPack::ShaderId::RoundTex: return @"vs_round_tex";
                    case PrimPack::ShaderId::DualDown:
                    case PrimPack::ShaderId::DualUp: return @"vs_fullscreen";
                    default: return @"vs_quad";
                }
            }

            static NSString* fragmentFnName(PrimPack::ShaderId sid) {
                switch (sid) {
                    case PrimPack::ShaderId::RoundRect: return @"fs_round_rect";
                    case PrimPack::ShaderId::CornerMask: return @"fs_corner_mask";
                    case PrimPack::ShaderId::RoundTexture: return @"fs_round_texture";
                    case PrimPack::ShaderId::RoundRing: return @"fs_round_ring";
                    case PrimPack::ShaderId::Picker: return @"fs_picker";
                    case PrimPack::ShaderId::Shadow: return @"fs_shadow";
                    case PrimPack::ShaderId::Bloom: return @"fs_bloom";
                    case PrimPack::ShaderId::RoundTex: return @"fs_round_tex";
                    case PrimPack::ShaderId::Check: return @"fs_check";
                    case PrimPack::ShaderId::Arc: return @"fs_arc";
                    case PrimPack::ShaderId::Icon: return @"fs_icon";
                    case PrimPack::ShaderId::Shell: return @"fs_shell";
                    case PrimPack::ShaderId::Paint: return @"fs_paint";
                    case PrimPack::ShaderId::DualDown: return @"fs_dual_down";
                    case PrimPack::ShaderId::DualUp: return @"fs_dual_up";
                    case PrimPack::ShaderId::Blur: return @"fs_blur";
                    default: return @"fs_round_rect";
                }
            }

            MtlRenderPipelineState getPipeline(PrimPack::ShaderId sid, PrimPack::BlendKind blend) {
                size_t si = (size_t) sid;
                size_t bi = (size_t) blend;
                if (si >= (size_t) PrimPack::ShaderId::Count || bi >= 7 || library == nil) {
                    return nil;
                }
                if (pipelines[si][bi] != nil) {
                    return pipelines[si][bi];
                }
                @autoreleasepool {
                    MtlFunction vf = [library newFunctionWithName:vertexFnName(sid)];
                    MtlFunction ff = [library newFunctionWithName:fragmentFnName(sid)];
                    if (vf == nil || ff == nil) {
                        std::fprintf(stderr, "[MetalBackend] Missing shader function: vs=%s fs=%s\n",
                                     [vertexFnName(sid) UTF8String], [fragmentFnName(sid) UTF8String]);
                        return nil;
                    }
                    MTLRenderPipelineDescriptor* desc = [[MTLRenderPipelineDescriptor alloc] init];
                    desc.vertexFunction = vf;
                    desc.fragmentFunction = ff;
                    desc.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
                    configureBlend(desc.colorAttachments[0], blend);
                    NSError* err = nil;
                    MtlRenderPipelineState pso = [mtlDevice newRenderPipelineStateWithDescriptor:desc error:&err];
                    if (pso == nil) {
                        std::fprintf(stderr, "[MetalBackend] Failed to create pipeline (%s/%s): %s\n",
                                     [vertexFnName(sid) UTF8String], [fragmentFnName(sid) UTF8String],
                                     err != nil ? [[err localizedDescription] UTF8String] : "unknown error");
                    }
                    pipelines[si][bi] = pso;
                    return pso;
                }
            }

            bool createPipelineObjects() {
                std::string fullSrc;
                for (size_t i = 0; i < ShaderSrcMTL::PART_COUNT; i++) {
                    fullSrc += ShaderSrcMTL::PARTS[i];
                }
                NSString* src = [[NSString alloc] initWithBytes:fullSrc.data()
                                                         length:fullSrc.size()
                                                       encoding:NSUTF8StringEncoding];
                NSError* err = nil;
                library = [mtlDevice newLibraryWithSource:src options:nil error:&err];
                if (library == nil) {
                    std::fprintf(stderr, "[MetalBackend] Failed to compile shader library: %s\n",
                                 err != nil ? [[err localizedDescription] UTF8String] : "unknown error");
                    return false;
                }

                MTLDepthStencilDescriptor* dsd = [[MTLDepthStencilDescriptor alloc] init];
                dsd.depthWriteEnabled = NO;
                dsd.depthCompareFunction = MTLCompareFunctionAlways;
                depthDisabled = [mtlDevice newDepthStencilStateWithDescriptor:dsd];

                auto makeSampler = [this](MTLSamplerAddressMode addr) {
                    MTLSamplerDescriptor* sd = [[MTLSamplerDescriptor alloc] init];
                    sd.minFilter = MTLSamplerMinMagFilterLinear;
                    sd.magFilter = MTLSamplerMinMagFilterLinear;
                    sd.mipFilter = MTLSamplerMipFilterLinear;
                    sd.sAddressMode = addr;
                    sd.tAddressMode = addr;
                    return [mtlDevice newSamplerStateWithDescriptor:sd];
                };
                smpClamp = makeSampler(MTLSamplerAddressModeClampToEdge);
                smpRepeat = makeSampler(MTLSamplerAddressModeRepeat);

                MTLStorageMode texStorage =
                        mtlDevice.hasUnifiedMemory ? MTLStorageModeShared : MTLStorageModeManaged;
                MTLTextureDescriptor* td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                              width:1
                                                                                             height:1
                                                                                          mipmapped:NO];
                td.usage = MTLTextureUsageShaderRead;
                td.storageMode = texStorage;
                dummyTex = [mtlDevice newTextureWithDescriptor:td];
                uint32_t zero = 0;
                [dummyTex replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:&zero bytesPerRow:4];

                // Compile subpixel-text PSO matching ImGui's vertex layout & shaders with MTLBlendFactorBlendColor.
                NSString* spSrc = @""
                                   "#include <metal_stdlib>\n"
                                   "using namespace metal;\n"
                                   "struct Uniforms { float4x4 projectionMatrix; };\n"
                                   "struct VertexIn { float2 position [[attribute(0)]]; float2 texCoords [[attribute(1)]]; uchar4 color [[attribute(2)]]; };\n"
                                   "struct VertexOut { float4 position [[position]]; float2 texCoords; float4 color; };\n"
                                   "vertex VertexOut sp_vs(VertexIn in [[stage_in]], constant Uniforms& u [[buffer(1)]]) {\n"
                                   "    VertexOut out;\n"
                                   "    out.position = u.projectionMatrix * float4(in.position, 0, 1);\n"
                                   "    out.texCoords = in.texCoords;\n"
                                   "    out.color = float4(in.color) / float4(255.0);\n"
                                   "    return out;\n"
                                   "}\n"
                                   "fragment half4 sp_fs(VertexOut in [[stage_in]], texture2d<half, access::sample> tex [[texture(0)]]) {\n"
                                   "    constexpr sampler s(coord::normalized, min_filter::linear, mag_filter::linear, mip_filter::linear);\n"
                                   "    return half4(in.color) * tex.sample(s, in.texCoords);\n"
                                   "}\n";
                imguiSubpixelLib = [mtlDevice newLibraryWithSource:spSrc options:nil error:&err];
                if (imguiSubpixelLib != nil) {
                    MtlFunction vf = [imguiSubpixelLib newFunctionWithName:@"sp_vs"];
                    MtlFunction ff = [imguiSubpixelLib newFunctionWithName:@"sp_fs"];
                    if (vf != nil && ff != nil) {
                        MTLVertexDescriptor* vd = [MTLVertexDescriptor vertexDescriptor];
                        vd.attributes[0].offset = offsetof(ImDrawVert, pos);
                        vd.attributes[0].format = MTLVertexFormatFloat2;
                        vd.attributes[0].bufferIndex = 0;
                        vd.attributes[1].offset = offsetof(ImDrawVert, uv);
                        vd.attributes[1].format = MTLVertexFormatFloat2;
                        vd.attributes[1].bufferIndex = 0;
                        vd.attributes[2].offset = offsetof(ImDrawVert, col);
                        vd.attributes[2].format = MTLVertexFormatUChar4;
                        vd.attributes[2].bufferIndex = 0;
                        vd.layouts[0].stepRate = 1;
                        vd.layouts[0].stepFunction = MTLVertexStepFunctionPerVertex;
                        vd.layouts[0].stride = sizeof(ImDrawVert);

                        MTLRenderPipelineDescriptor* pd = [[MTLRenderPipelineDescriptor alloc] init];
                        pd.vertexFunction = vf;
                        pd.fragmentFunction = ff;
                        pd.vertexDescriptor = vd;
                        pd.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
                        pd.colorAttachments[0].blendingEnabled = YES;
                        pd.colorAttachments[0].rgbBlendOperation = MTLBlendOperationAdd;
                        pd.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorBlendColor;
                        pd.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceColor;
                        pd.colorAttachments[0].alphaBlendOperation = MTLBlendOperationAdd;
                        pd.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorOne;
                        pd.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
                        subpixelPso = [mtlDevice newRenderPipelineStateWithDescriptor:pd error:&err];
                    }
                }

                shadersOk = (getPipeline(PrimPack::ShaderId::RoundRect, PrimPack::BlendKind::Default) != nil &&
                             getPipeline(PrimPack::ShaderId::Paint, PrimPack::BlendKind::Default) != nil);
                return shadersOk;
            }

            void releaseBlurResources() {
                captureTex = nil;
                captureW = 0;
                captureH = 0;
                captureValid = false;
                captureHasMipChain = false;
                captureHasMips = false;
                captureSurface = nullptr;
                for (int i = 0; i < 6; i++) {
                    dualTex[i] = nil;
                    dualW[i] = 0;
                    dualH[i] = 0;
                }
                dualGen = 0;
            }

            bool ensureCaptureTex(int w, int h, bool withMips) {
                if (captureTex != nil && captureW == w && captureH == h && (!withMips || captureHasMipChain)) {
                    return true;
                }
                captureTex = nil;
                captureW = 0;
                captureH = 0;
                captureValid = false;
                captureHasMipChain = false;
                captureHasMips = false;
                if (w <= 0 || h <= 0) {
                    return false;
                }
                MTLTextureDescriptor* td =
                        [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                           width:(NSUInteger) w
                                                                          height:(NSUInteger) h
                                                                       mipmapped:withMips ? YES : NO];
                // generateMipmapsForTexture requires RenderTarget usage in addition to ShaderRead.
                td.usage = withMips ? (MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget)
                                    : MTLTextureUsageShaderRead;
                td.storageMode = MTLStorageModePrivate;
                captureTex = [mtlDevice newTextureWithDescriptor:td];
                if (captureTex == nil) {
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
                if (dualTex[i] != nil && dualW[i] == w && dualH[i] == h) {
                    return true;
                }
                MTLTextureDescriptor* td =
                        [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                           width:(NSUInteger) w
                                                                          height:(NSUInteger) h
                                                                       mipmapped:NO];
                td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
                td.storageMode = MTLStorageModePrivate;
                dualTex[i] = [mtlDevice newTextureWithDescriptor:td];
                if (dualTex[i] == nil) {
                    return false;
                }
                dualW[i] = w;
                dualH[i] = h;
                return true;
            }

            void reopenMainEncoder(int fbW, int fbH, const MTLScissorRect& sc) {
                MTLRenderPassDescriptor* rpd = [MTLRenderPassDescriptor renderPassDescriptor];
                rpd.colorAttachments[0].texture = activeDrawableTex;
                rpd.colorAttachments[0].loadAction = MTLLoadActionLoad;
                rpd.colorAttachments[0].storeAction = MTLStoreActionStore;
                activeEncoder = [activeCmdBuf renderCommandEncoderWithDescriptor:rpd];
                if (auto* rs = static_cast<ImGui_ImplMetal_RenderState*>(ImGui::GetPlatformIO().Renderer_RenderState)) {
                    rs->CommandEncoder = activeEncoder;
                }
                MTLViewport vp = {0.0, 0.0, (double) fbW, (double) fbH, 0.0, 1.0};
                [activeEncoder setViewport:vp];
                [activeEncoder setScissorRect:sc];
                [activeEncoder setDepthStencilState:depthDisabled];
                [activeEncoder setCullMode:MTLCullModeNone];
            }

            bool captureAndBlur(int frame, bool forceRecapture, bool wantKawase, int iterations, float offset, int fbW,
                                int fbH, const MTLScissorRect& sc) {
                if (activeCmdBuf == nil || activeDrawableTex == nil || activeSurface == nullptr) {
                    return false;
                }
                if (forceRecapture) {
                    captureValid = false;
                    captureHasMips = false;
                }
                int w = (int) activeDrawableTex.width;
                int h = (int) activeDrawableTex.height;
                bool wantMips = !wantKawase;
                bool needCapture = !(captureValid && captureFrame == frame && captureSurface == activeSurface &&
                                     captureW == w && captureH == h && (!wantMips || captureHasMipChain));
                bool needMips = wantMips && (needCapture || !captureHasMips);
                bool needKawase = wantKawase &&
                        (needCapture || dualGen != captureGen || dualIterations != iterations ||
                         dualOffset != offset || dualTex[0] == nil);

                if (!needCapture && !needMips && !needKawase) {
                    return true;
                }
                if (needCapture && !ensureCaptureTex(w, h, wantMips)) {
                    return false;
                }
                if (needKawase) {
                    for (int i = 0; i < iterations; i++) {
                        if (!ensureDualLevel(i, w >> (i + 1), h >> (i + 1))) {
                            return false;
                        }
                    }
                }

                // End active main encoder before blit & offscreen passes.
                if (activeEncoder != nil) {
                    [activeEncoder endEncoding];
                    activeEncoder = nil;
                }

                if (needCapture || needMips) {
                    MtlBlitCommandEncoder blit = [activeCmdBuf blitCommandEncoder];
                    if (needCapture) {
                        [blit copyFromTexture:activeDrawableTex
                                  sourceSlice:0
                                  sourceLevel:0
                                 sourceOrigin:MTLOriginMake(0, 0, 0)
                                   sourceSize:MTLSizeMake((NSUInteger) w, (NSUInteger) h, 1)
                                    toTexture:captureTex
                             destinationSlice:0
                             destinationLevel:0
                            destinationOrigin:MTLOriginMake(0, 0, 0)];
                        captureValid = true;
                        captureHasMips = false;
                        captureFrame = frame;
                        captureSurface = activeSurface;
                        captureGen++;
                    }
                    if (needMips && captureTex.mipmapLevelCount > 1) {
                        [blit generateMipmapsForTexture:captureTex];
                        captureHasMips = true;
                    }
                    [blit endEncoding];
                }

                if (needKawase) {
                    MtlRenderPipelineState downPso =
                            getPipeline(PrimPack::ShaderId::DualDown, PrimPack::BlendKind::Disabled);
                    MtlRenderPipelineState upPso =
                            getPipeline(PrimPack::ShaderId::DualUp, PrimPack::BlendKind::Disabled);
                    if (downPso != nil && upPso != nil) {
                        auto runPass = [&](MtlRenderPipelineState pso, MtlTexture srcTex, int srcW, int srcH,
                                           int dstIdx) {
                            MTLRenderPassDescriptor* rpd = [MTLRenderPassDescriptor renderPassDescriptor];
                            rpd.colorAttachments[0].texture = dualTex[dstIdx];
                            rpd.colorAttachments[0].loadAction = MTLLoadActionDontCare;
                            rpd.colorAttachments[0].storeAction = MTLStoreActionStore;
                            MtlRenderCommandEncoder enc = [activeCmdBuf renderCommandEncoderWithDescriptor:rpd];
                            MTLViewport vp = {0.0, 0.0, (double) dualW[dstIdx], (double) dualH[dstIdx], 0.0, 1.0};
                            [enc setViewport:vp];
                            [enc setRenderPipelineState:pso];
                            [enc setDepthStencilState:depthDisabled];
                            [enc setCullMode:MTLCullModeNone];
                            DualBlurUniforms u{};
                            u.halfPixelOffset[0] = 0.5f / (float) std::max(1, srcW);
                            u.halfPixelOffset[1] = 0.5f / (float) std::max(1, srcH);
                            u.halfPixelOffset[2] = offset;
                            [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
                            [enc setFragmentTexture:srcTex atIndex:0];
                            [enc setFragmentSamplerState:smpClamp atIndex:0];
                            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
                            [enc endEncoding];
                        };

                        MtlTexture src = captureTex;
                        int srcW = captureW;
                        int srcH = captureH;
                        for (int i = 0; i < iterations; i++) {
                            runPass(downPso, src, srcW, srcH, i);
                            src = dualTex[i];
                            srcW = dualW[i];
                            srcH = dualH[i];
                        }
                        for (int i = iterations - 2; i >= 0; i--) {
                            runPass(upPso, dualTex[i + 1], dualW[i + 1], dualH[i + 1], i);
                        }
                        dualGen = captureGen;
                        dualIterations = iterations;
                        dualOffset = offset;
                    }
                }

                reopenMainEncoder(fbW, fbH, sc);
                return activeEncoder != nil;
            }

            struct EncoderState {
                MtlRenderPipelineState pso = nil;
                MtlTexture tex = nil;
                MtlSamplerState smp = nil;

                void reset() {
                    pso = nil;
                    tex = nil;
                    smp = nil;
                }
            };

            void drawPacket(const PrimPack::DrawPacket& pkt, EncoderState& state, MtlTexture overrideTex = nil) {
                MtlRenderPipelineState pso = getPipeline(pkt.shader, pkt.blend);
                if (pso == nil || activeEncoder == nil) {
                    return;
                }
                if (pso != state.pso) {
                    [activeEncoder setRenderPipelineState:pso];
                    state.pso = pso;
                }
                [activeEncoder setVertexBytes:&pkt.vcb length:sizeof(VertexUniforms) atIndex:0];
                [activeEncoder setFragmentBytes:pkt.fcb length:pkt.fcbSize atIndex:1];

                MtlTexture tex = overrideTex;
                MtlSamplerState smp = pkt.useRepeatSampler ? smpRepeat : smpClamp;
                if (tex == nil && pkt.texture != 0) {
                    if (const MetalTex* rec = textures.find(pkt.texture); rec != nullptr) {
                        tex = rec->tex;
                        if (rec->wrap == WrapMode::Repeat) {
                            smp = smpRepeat;
                        }
                    }
                }
                if (tex == nil && (pkt.shader == PrimPack::ShaderId::Paint ||
                                   pkt.shader == PrimPack::ShaderId::RoundTex ||
                                   pkt.shader == PrimPack::ShaderId::RoundTexture ||
                                   pkt.shader == PrimPack::ShaderId::Blur ||
                                   pkt.shader == PrimPack::ShaderId::DualDown ||
                                   pkt.shader == PrimPack::ShaderId::DualUp)) {
                    tex = dummyTex;
                }
                if (tex != nil) {
                    if (tex != state.tex) {
                        [activeEncoder setFragmentTexture:tex atIndex:0];
                        state.tex = tex;
                    }
                    if (smp != state.smp) {
                        [activeEncoder setFragmentSamplerState:smp atIndex:0];
                        state.smp = smp;
                    }
                }
                [activeEncoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
            }

            // Device interface
            BackendId id() const override {
                return BackendId::Metal;
            }

            bool supportsCustomShaders() const override {
                return false;
            }

            bool supportsSubpixelText() const override {
                return subpixelPso != nil;
            }

            bool subpixelNeedsResetState() const override {
                return true;
            }

            bool paintBroken() const override {
                return !shadersOk;
            }

            std::unique_ptr<Surface> createSurface(const SurfaceCreateInfo& info) override {
                auto s = std::make_unique<MetalSurface>(this);
                if (!s->init(info)) {
                    return nullptr;
                }
                return s;
            }

            uint32_t createTexture(const TextureDesc& desc, const unsigned char* rgba) override {
                if (mtlDevice == nil || rgba == nullptr || desc.width <= 0 || desc.height <= 0) {
                    return 0;
                }
                @autoreleasepool {
                    MTLTextureDescriptor* td =
                            [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                               width:(NSUInteger) desc.width
                                                                              height:(NSUInteger) desc.height
                                                                           mipmapped:desc.generateMipmaps ? YES : NO];
                    td.usage = desc.generateMipmaps ? (MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget)
                                                    : MTLTextureUsageShaderRead;
                    td.storageMode = mtlDevice.hasUnifiedMemory ? MTLStorageModeShared : MTLStorageModeManaged;
                    MtlTexture tex = [mtlDevice newTextureWithDescriptor:td];
                    if (tex == nil) {
                        return 0;
                    }
                    [tex replaceRegion:MTLRegionMake2D(0, 0, (NSUInteger) desc.width, (NSUInteger) desc.height)
                           mipmapLevel:0
                             withBytes:rgba
                           bytesPerRow:(NSUInteger) desc.width * 4u];
                    if (desc.generateMipmaps && tex.mipmapLevelCount > 1 && queue != nil) {
                        MtlCommandBuffer cmd = [queue commandBuffer];
                        MtlBlitCommandEncoder blit = [cmd blitCommandEncoder];
                        [blit generateMipmapsForTexture:tex];
                        [blit endEncoding];
                        [cmd commit];
                    }
                    MetalTex rec{tex, desc.wrap};
                    return textures.insert(std::move(rec));
                }
            }

            uint32_t createTextureMipChain(const MipLevel* levels, size_t count, WrapMode wrapMode) override {
                if (mtlDevice == nil || levels == nullptr || count == 0 || levels[0].rgba == nullptr ||
                    levels[0].width <= 0 || levels[0].height <= 0) {
                    return 0;
                }
                @autoreleasepool {
                    NSUInteger maxMips = mipCountFor(levels[0].width, levels[0].height);
                    NSUInteger actual = std::min((NSUInteger) count, maxMips);
                    MTLTextureDescriptor* td =
                            [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                               width:(NSUInteger) levels[0].width
                                                                              height:(NSUInteger) levels[0].height
                                                                           mipmapped:actual > 1 ? YES : NO];
                    td.mipmapLevelCount = actual;
                    td.usage = MTLTextureUsageShaderRead;
                    td.storageMode = mtlDevice.hasUnifiedMemory ? MTLStorageModeShared : MTLStorageModeManaged;
                    MtlTexture tex = [mtlDevice newTextureWithDescriptor:td];
                    if (tex == nil) {
                        return 0;
                    }
                    for (NSUInteger i = 0; i < actual; i++) {
                        [tex replaceRegion:MTLRegionMake2D(0, 0, (NSUInteger) levels[i].width,
                                                           (NSUInteger) levels[i].height)
                               mipmapLevel:i
                                 withBytes:levels[i].rgba
                               bytesPerRow:(NSUInteger) levels[i].width * 4u];
                    }
                    MetalTex rec{tex, wrapMode};
                    return textures.insert(std::move(rec));
                }
            }

            void destroyTexture(uint32_t handle) override {
                MetalTex rec{};
                textures.erase(handle, &rec);
            }

            ImTextureRef imTextureRef(uint32_t handle) const override {
                const MetalTex* rec = textures.find(handle);
                if (rec == nullptr || rec->tex == nil) {
                    return ImTextureRef(ImTextureID_Invalid);
                }
                return ImTextureRef((ImTextureID) (intptr_t) (__bridge void*) rec->tex);
            }

            void executePrims(const ShaderUtil::Header& header, const ShaderUtil::Prim* prims, const float* extra,
                              const ImVec4& clipRect) override {
                if (!shadersOk || activeEncoder == nil) {
                    return;
                }
                int fbW = (int) (header.displaySizeX * header.fbScaleX);
                int fbH = (int) (header.displaySizeY * header.fbScaleY);
                if (activeDrawableTex != nil) {
                    fbW = std::min(fbW, (int) activeDrawableTex.width);
                    fbH = std::min(fbH, (int) activeDrawableTex.height);
                }
                if (fbW <= 0 || fbH <= 0) {
                    return;
                }
                int clipMinX = std::max(0, (int) ((clipRect.x - header.displayPosX) * header.fbScaleX));
                int clipMinY = std::max(0, (int) ((clipRect.y - header.displayPosY) * header.fbScaleY));
                int clipMaxX = std::min(fbW, (int) ((clipRect.z - header.displayPosX) * header.fbScaleX));
                int clipMaxY = std::min(fbH, (int) ((clipRect.w - header.displayPosY) * header.fbScaleY));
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

                MTLScissorRect sc = {(NSUInteger) clipMinX, (NSUInteger) clipMinY, (NSUInteger) (clipMaxX - clipMinX),
                                     (NSUInteger) (clipMaxY - clipMinY)};
                MTLViewport vp = {0.0, 0.0, (double) fbW, (double) fbH, 0.0, 1.0};
                [activeEncoder setViewport:vp];
                [activeEncoder setScissorRect:sc];
                [activeEncoder setDepthStencilState:depthDisabled];
                [activeEncoder setCullMode:MTLCullModeNone];

                EncoderState encState;
                for (int i = 0; i < header.count; i++) {
                    const ShaderUtil::Prim& p = prims[i];
                    if (p.kind == ShaderUtil::KAWASE) {
                        int iterations = 1;
                        float offset = 1.0f;
                        PrimPack::kawaseParams(p.f[5], iterations, offset);
                        if (!captureAndBlur(header.frame, p.i[1] != 0, true, iterations, offset, fbW, fbH, sc)) {
                            continue;
                        }
                        encState.reset();
                        PrimPack::DrawPacket pkt =
                                PrimPack::packBlurPrim(p, extra, ortho, captureW, captureH, true);
                        drawPacket(pkt, encState, dualTex[0]);
                        continue;
                    }
                    if (p.kind == ShaderUtil::BLUR) {
                        if (!captureAndBlur(header.frame, p.i[1] != 0, false, 1, 1.0f, fbW, fbH, sc)) {
                            continue;
                        }
                        encState.reset();
                        PrimPack::DrawPacket pkt =
                                PrimPack::packBlurPrim(p, extra, ortho, captureW, captureH, false);
                        drawPacket(pkt, encState, captureTex);
                        continue;
                    }
                    if (p.kind == ShaderUtil::CUSTOM) {
                        continue;
                    }
                    PrimPack::DrawPacket pkt = PrimPack::packSimplePrim(p, extra, ortho);
                    if (pkt.valid) {
                        drawPacket(pkt, encState);
                    }
                }
            }

            void beginSubpixelText(const float rgb[3]) override {
                if (activeEncoder != nil && subpixelPso != nil) {
                    [activeEncoder setRenderPipelineState:subpixelPso];
                    [activeEncoder setBlendColorRed:rgb[0] green:rgb[1] blue:rgb[2] alpha:1.0f];
                }
            }

            void endSubpixelText() override {
                // ImDrawCallback_ResetRenderState immediately restores ImGui's normal pipeline.
            }

            void invalidateCapture() override {
                captureValid = false;
            }

            void shutdownShaders() override {
                releaseBlurResources();
            }

            void shutdownImpl() {
                releaseBlurResources();
                textures.clear();
                for (size_t i = 0; i < (size_t) PrimPack::ShaderId::Count; i++) {
                    for (size_t j = 0; j < 7; j++) {
                        pipelines[i][j] = nil;
                    }
                }
                subpixelPso = nil;
                dummyTex = nil;
                smpClamp = nil;
                smpRepeat = nil;
                depthDisabled = nil;
                imguiSubpixelLib = nil;
                library = nil;
                queue = nil;
                mtlDevice = nil;
                shadersOk = false;
            }

            void shutdown() override {
                shutdownImpl();
            }
        };

        // ====================================================================
        // MetalSurface methods
        // ====================================================================

        MetalSurface::~MetalSurface() {
            if (imguiReady) {
                shutdownImGui();
            }
            if (dev != nullptr && dev->captureSurface == this) {
                dev->captureValid = false;
                dev->captureSurface = nullptr;
            }
            currentDrawable = nil;
            currentCmdBuf = nil;
            layer = nil;
            if (view != nullptr) {
                SDL_Metal_DestroyView(view);
                view = nullptr;
            }
            window = nullptr;
        }

        bool MetalSurface::init(const SurfaceCreateInfo& info) {
            window = (SDL_Window*) info.nativeWindow;
            if (window == nullptr || dev == nullptr || dev->mtlDevice == nil) {
                return false;
            }
            curW = std::max(1, info.width);
            curH = std::max(1, info.height);
            transparent = info.transparent;
            vsync = info.vsync;

            view = SDL_Metal_CreateView(window);
            if (view == nullptr) {
                std::fprintf(stderr, "[MetalBackend] SDL_Metal_CreateView failed: %s\n", SDL_GetError());
                return false;
            }
            layer = (__bridge CAMetalLayer*) SDL_Metal_GetLayer(view);
            if (layer == nil) {
                std::fprintf(stderr, "[MetalBackend] SDL_Metal_GetLayer returned nil\n");
                SDL_Metal_DestroyView(view);
                view = nullptr;
                return false;
            }
            layer.device = dev->mtlDevice;
            layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
            layer.opaque = transparent ? NO : YES;
            layer.framebufferOnly = NO; // Required for backdrop blit capture (Kawase/Gaussian blur).
            layer.displaySyncEnabled = vsync ? YES : NO;
            layer.drawableSize = CGSizeMake((CGFloat) curW, (CGFloat) curH);
            return true;
        }

        void MetalSurface::resize(int width, int height) {
            if (width > 0 && height > 0) {
                curW = width;
                curH = height;
                if (layer != nil) {
                    layer.drawableSize = CGSizeMake((CGFloat) curW, (CGFloat) curH);
                }
            }
        }

        void MetalSurface::setVsync(bool enabled) {
            vsync = enabled;
            if (layer != nil) {
                layer.displaySyncEnabled = vsync ? YES : NO;
            }
        }

        bool MetalSurface::supportsAlphaComposition() const {
            return true;
        }

        bool MetalSurface::initImGui() {
            if (dev == nullptr || dev->mtlDevice == nil || window == nullptr) {
                return false;
            }
            ImGui_ImplSDL3_InitForMetal(window);
            ImGui_ImplMetal_Init(dev->mtlDevice);
            imguiReady = true;
            return true;
        }

        void MetalSurface::newImGuiFrame() {
            ImGui_ImplSDL3_NewFrame();
        }

        void MetalSurface::shutdownImGui() {
            if (!imguiReady) {
                return;
            }
            ImGui_ImplMetal_Shutdown();
            ImGui_ImplSDL3_Shutdown();
            imguiReady = false;
        }

        bool MetalSurface::renderFrame(const FrameClear& clear, ImDrawData* drawData, int /*cornerRadiusPx*/) {
            if (layer == nil || dev == nullptr || dev->queue == nil || curW <= 0 || curH <= 0) {
                return false;
            }
            @autoreleasepool {
                CGSize wantSize = CGSizeMake((CGFloat) curW, (CGFloat) curH);
                if (layer.drawableSize.width != wantSize.width || layer.drawableSize.height != wantSize.height) {
                    layer.drawableSize = wantSize;
                }
                currentDrawable = [layer nextDrawable];
                if (currentDrawable == nil) {
                    return false;
                }
                currentCmdBuf = [dev->queue commandBuffer];
                if (currentCmdBuf == nil) {
                    currentDrawable = nil;
                    return false;
                }

                MTLRenderPassDescriptor* rpd = [MTLRenderPassDescriptor renderPassDescriptor];
                rpd.colorAttachments[0].texture = currentDrawable.texture;
                rpd.colorAttachments[0].loadAction = MTLLoadActionClear;
                rpd.colorAttachments[0].storeAction = MTLStoreActionStore;
                rpd.colorAttachments[0].clearColor = MTLClearColorMake(clear.r, clear.g, clear.b, clear.a);

                ImGui_ImplMetal_NewFrame(rpd);

                id<MTLRenderCommandEncoder> encoder = [currentCmdBuf renderCommandEncoderWithDescriptor:rpd];
                dev->activeSurface = this;
                dev->activeCmdBuf = currentCmdBuf;
                dev->activeEncoder = encoder;
                dev->activeDrawableTex = currentDrawable.texture;

                if (drawData != nullptr) {
                    ImGui_ImplMetal_RenderDrawData(drawData, currentCmdBuf, encoder);
                }

                if (dev->activeEncoder != nil) {
                    [dev->activeEncoder endEncoding];
                }
                dev->activeEncoder = nil;
                dev->activeDrawableTex = nil;
                dev->activeCmdBuf = nil;
                dev->activeSurface = nullptr;
                return true;
            }
        }

        void MetalSurface::present() {
            @autoreleasepool {
                if (currentCmdBuf != nil && currentDrawable != nil) {
                    [currentCmdBuf presentDrawable:currentDrawable];
                    [currentCmdBuf commit];
                }
                currentDrawable = nil;
                currentCmdBuf = nil;
            }
        }

        void MetalSurface::trimMemory() {
            if (dev != nullptr) {
                dev->releaseBlurResources();
            }
        }

    } // namespace

    std::unique_ptr<Device> createMetalDevice() {
        auto dev = std::make_unique<MetalDevice>();
        if (!dev->init()) {
            return nullptr;
        }
        return dev;
    }

} // namespace UiGfx

#endif // __APPLE__
