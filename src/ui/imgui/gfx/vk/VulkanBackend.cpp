#if !defined(__APPLE__)

#include "ui/imgui/gfx/vk/VulkanBackend.h"

#include "ui/imgui/gfx/PrimPack.h"
#include "ui/imgui/gfx/TextureTable.h"
#include "ui/imgui/gfx/generated/ShaderBinVK.inl"
#include "ui/imgui/gfx/vk/UiVK.h"

#include "imgui_impl_vulkan.h"

#if defined(_WIN32)
#include "imgui_impl_win32.h"
#else
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include "imgui_impl_sdl3.h"
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <unordered_map>
#include <vector>

namespace UiGfx {

    namespace {

        constexpr uint32_t MAX_FRAMES = 2;
        constexpr VkDeviceSize UBO_RING_BYTES = 512u * 1024u;
        constexpr VkDeviceSize TEX_BLOCK_BYTES = 2u * 1024u * 1024u;
        constexpr VkDeviceSize TEX_POOL_MAX_ALLOC = 512u * 1024u;
        constexpr VkDeviceSize STAGING_RETAIN_MAX = 512u * 1024u;

        bool shaderSamplesTexture(PrimPack::ShaderId sid) {
            switch (sid) {
                case PrimPack::ShaderId::Paint:
                case PrimPack::ShaderId::RoundTex:
                case PrimPack::ShaderId::RoundTexture:
                case PrimPack::ShaderId::Blur:
                case PrimPack::ShaderId::DualDown:
                case PrimPack::ShaderId::DualUp: return true;
                default: return false;
            }
        }

        uint32_t mipCountFor(uint32_t w, uint32_t h) {
            uint32_t levels = 1;
            uint32_t side = std::max(w, h);
            while (side > 1) {
                side >>= 1;
                levels++;
            }
            return levels;
        }

        VkDeviceSize alignUp(VkDeviceSize v, VkDeviceSize align) {
            return align <= 1 ? v : ((v + align - 1) / align) * align;
        }

        struct VkTex {
            VkImage image = VK_NULL_HANDLE;
            VkDeviceMemory memory = VK_NULL_HANDLE;
            VkDeviceSize memOffset = 0;
            VkDeviceSize memSize = 0;
            int memBlockIdx = -1;
            VkImageView view = VK_NULL_HANDLE;
            VkDescriptorSet descSet = VK_NULL_HANDLE;
            WrapMode wrap = WrapMode::Clamp;
            uint32_t width = 0;
            uint32_t height = 0;
            uint32_t mipLevels = 1;
        };

        struct TexMemSpan {
            VkDeviceSize offset = 0;
            VkDeviceSize size = 0;
        };

        struct TexMemBlock {
            VkDeviceMemory memory = VK_NULL_HANDLE;
            uint32_t memType = 0;
            VkDeviceSize capacity = 0;
            std::vector<TexMemSpan> freeSpans;
            uint32_t liveAllocs = 0;
        };

        struct RetiredTex {
            VkTex tex;
            uint64_t retireEpoch = 0;
        };

        struct ImageTarget {
            VkImage image = VK_NULL_HANDLE;
            VkDeviceMemory memory = VK_NULL_HANDLE;
            VkImageView view = VK_NULL_HANDLE;
            VkFramebuffer fb = VK_NULL_HANDLE;
            VkDescriptorSet descSet = VK_NULL_HANDLE;
            VkFormat format = VK_FORMAT_UNDEFINED;
            uint32_t width = 0;
            uint32_t height = 0;
            uint32_t mipLevels = 1;
            VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
        };

        struct PipelineKey {
            VkFormat format;
            uint8_t shader;
            uint8_t blend;
            bool operator==(const PipelineKey& o) const {
                return format == o.format && shader == o.shader && blend == o.blend;
            }
        };

        struct PipelineKeyHash {
            size_t operator()(const PipelineKey& k) const {
                return ((size_t) k.format << 16) ^ ((size_t) k.shader << 4) ^ (size_t) k.blend;
            }
        };

        struct VulkanDevice;

        struct FrameData {
            VkCommandPool cmdPool = VK_NULL_HANDLE;
            VkCommandBuffer cmdBuf = VK_NULL_HANDLE;
            VkSemaphore imageAvailable = VK_NULL_HANDLE;
            VkFence inFlight = VK_NULL_HANDLE;
            VkBuffer uboBuf = VK_NULL_HANDLE;
            VkDeviceMemory uboMem = VK_NULL_HANDLE;
            unsigned char* uboMapped = nullptr;
            VkDescriptorSet set0 = VK_NULL_HANDLE;
            VkDeviceSize uboOffset = 0;
        };

        class VulkanSurface final : public Surface {
        public:
            VulkanDevice* dev = nullptr;
            void* nativeWindow = nullptr;
            VkSurfaceKHR vkSurface = VK_NULL_HANDLE;
            VkSwapchainKHR swapchain = VK_NULL_HANDLE;
            VkFormat swapFormat = VK_FORMAT_B8G8R8A8_UNORM;
            VkExtent2D swapExtent{1, 1};
            VkCompositeAlphaFlagBitsKHR compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
            bool alphaSupported = false;
            bool swapTransferSrc = false;

            std::vector<VkImage> swapImages;
            std::vector<VkImageView> swapViews;
            std::vector<VkFramebuffer> swapFramebuffers;
            std::vector<VkSemaphore> renderFinishedSems;

            ImageTarget offscreen; // Used only if swapchain lacks TRANSFER_SRC
            ImageTarget resizeTarget;
            VkBuffer resizeReadBuf = VK_NULL_HANDLE;
            VkDeviceMemory resizeReadMem = VK_NULL_HANDLE;
            unsigned char* resizeReadMapped = nullptr;
            VkDeviceSize resizeReadBytes = 0;
            uint32_t resizeCaptureW = 0;
            uint32_t resizeCaptureH = 0;
            bool capturingResize = false;

            VkRenderPass clearPass = VK_NULL_HANDLE;
            VkRenderPass loadPass = VK_NULL_HANDLE;

            FrameData frames[MAX_FRAMES]{};
            uint32_t frameIdx = 0;
            uint32_t acquiredImageIdx = 0;
            bool frameAcquired = false;

            int pendingW = 1;
            int pendingH = 1;
            bool transparent = false;
            bool vsync = true;
            bool swapchainDirty = false;
            bool imguiReady = false;

            explicit VulkanSurface(VulkanDevice* device) : dev(device) {}
            ~VulkanSurface() override;

            bool init(const SurfaceCreateInfo& info);
            bool createRenderPasses();
            void destroyRenderPasses();
            bool createSwapchain();
            void destroySwapchain();
            bool createFrameResources();
            void destroyFrameResources();
            bool ensureSwapchainReady();

            VkImage activeTargetImage() const {
                if (capturingResize) {
                    return resizeTarget.image;
                }
                return swapTransferSrc ? swapImages[acquiredImageIdx] : offscreen.image;
            }
            VkFramebuffer activeTargetFramebuffer() const {
                if (capturingResize) {
                    return resizeTarget.fb;
                }
                return swapTransferSrc ? swapFramebuffers[acquiredImageIdx] : offscreen.fb;
            }
            VkExtent2D activeTargetExtent() const {
                if (capturingResize) {
                    return {resizeCaptureW, resizeCaptureH};
                }
                return swapExtent;
            }

            void resize(int width, int height) override;
            void setVsync(bool enabled) override;
            bool supportsAlphaComposition() const override;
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

        struct VulkanDevice final : public Device {
            VkInstance instance = VK_NULL_HANDLE;
            VkPhysicalDevice physDevice = VK_NULL_HANDLE;
            VkDevice device = VK_NULL_HANDLE;
            uint32_t queueFamily = 0;
            VkQueue queue = VK_NULL_HANDLE;
            VkPhysicalDeviceMemoryProperties memProps{};
            VkDeviceSize uboAlign = 256;

            VkDescriptorPool descPool = VK_NULL_HANDLE;
            VkDescriptorSetLayout set0Layout = VK_NULL_HANDLE;
            VkDescriptorSetLayout set1Layout = VK_NULL_HANDLE;
            VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
            VkPipelineLayout subpixelLayout = VK_NULL_HANDLE;

            VkSampler smpClamp = VK_NULL_HANDLE;
            VkSampler smpRepeat = VK_NULL_HANDLE;

            VkCommandPool transferPool = VK_NULL_HANDLE;
            VkFence transferFence = VK_NULL_HANDLE;

            VkShaderModule vsQuad = VK_NULL_HANDLE;
            VkShaderModule vsPos = VK_NULL_HANDLE;
            VkShaderModule vsRoundTex = VK_NULL_HANDLE;
            VkShaderModule vsFullscreen = VK_NULL_HANDLE;
            VkShaderModule ps[(size_t) PrimPack::ShaderId::Count]{};
            VkShaderModule imguiSubpixelVs = VK_NULL_HANDLE;
            VkShaderModule imguiSubpixelPs = VK_NULL_HANDLE;
            bool shadersOk = false;

            std::unordered_map<PipelineKey, VkPipeline, PipelineKeyHash> pipelines;
            std::unordered_map<VkFormat, VkPipeline> subpixelPipelines;
            VkRenderPass kawasePass = VK_NULL_HANDLE;

            VkTex dummyTex{};
            TextureTable<VkTex> textures;
            std::vector<RetiredTex> retiredTextures;
            std::vector<TexMemBlock> texMemBlocks;
            VkBuffer uploadStagingBuf = VK_NULL_HANDLE;
            VkDeviceMemory uploadStagingMem = VK_NULL_HANDLE;
            unsigned char* uploadStagingMapped = nullptr;
            VkDeviceSize uploadStagingCap = 0;
            uint64_t submitEpoch = 0;

            // Backdrop capture & Dual-Kawase offscreen targets
            ImageTarget capture{};
            int captureFrame = -1;
            VulkanSurface* captureSurface = nullptr;
            bool captureValid = false;
            bool captureHasMips = false;
            uint64_t captureGen = 0;

            ImageTarget dual[6]{};
            uint64_t dualGen = 0;
            int dualIterations = 0;
            float dualOffset = 0.0f;

            // Active frame state (during VulkanSurface::renderFrame)
            VulkanSurface* activeSurface = nullptr;
            FrameData* activeFrame = nullptr;

            ~VulkanDevice() override {
                shutdown();
            }

            static PFN_vkVoidFunction imguiLoader(const char* name, void* userData) {
                return UiVK::getInstanceProc(static_cast<VkInstance>(userData), name);
            }

            uint32_t findMemoryType(uint32_t typeBits, VkMemoryPropertyFlags props) const {
                for (uint32_t i = 0; i < memProps.memoryTypeCount; i++) {
                    if ((typeBits & (1u << i)) != 0 && (memProps.memoryTypes[i].propertyFlags & props) == props) {
                        return i;
                    }
                }
                return UINT32_MAX;
            }

            bool formatSupportsLinearBlit(VkFormat fmt) const {
                VkFormatProperties fp{};
                UiVK::GetPhysicalDeviceFormatProperties(physDevice, fmt, &fp);
                VkFormatFeatureFlags need = VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT |
                        VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT;
                return (fp.optimalTilingFeatures & need) == need;
            }

            bool init() {
                if (!UiVK::loadGlobal()) {
                    return false;
                }

                // Collect required instance extensions
                std::vector<const char*> instExts;
#if defined(_WIN32)
                instExts.push_back(VK_KHR_SURFACE_EXTENSION_NAME);
                instExts.push_back(VK_KHR_WIN32_SURFACE_EXTENSION_NAME);
#else
                Uint32 sdlExtCount = 0;
                const char* const* sdlExts = SDL_Vulkan_GetInstanceExtensions(&sdlExtCount);
                if (sdlExts == nullptr || sdlExtCount == 0) {
                    return false;
                }
                for (Uint32 i = 0; i < sdlExtCount; i++) {
                    instExts.push_back(sdlExts[i]);
                }
#endif

                VkApplicationInfo appInfo{};
                appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
                appInfo.pApplicationName = "B Launcher";
                appInfo.applicationVersion = VK_MAKE_VERSION(0, 7, 0);
                appInfo.pEngineName = "UiGfx";
                appInfo.engineVersion = 1;
                appInfo.apiVersion = VK_API_VERSION_1_0;

                VkInstanceCreateInfo ici{};
                ici.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
                ici.pApplicationInfo = &appInfo;
                ici.enabledExtensionCount = (uint32_t) instExts.size();
                ici.ppEnabledExtensionNames = instExts.data();

                if (UiVK::CreateInstance(&ici, nullptr, &instance) != VK_SUCCESS || instance == VK_NULL_HANDLE) {
                    return false;
                }
                if (!UiVK::loadInstance(instance)) {
                    return false;
                }
                if (!ImGui_ImplVulkan_LoadFunctions(VK_API_VERSION_1_0, imguiLoader, instance)) {
                    return false;
                }

                if (!pickPhysicalDevice()) {
                    return false;
                }

                float priority = 1.0f;
                VkDeviceQueueCreateInfo qci{};
                qci.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
                qci.queueFamilyIndex = queueFamily;
                qci.queueCount = 1;
                qci.pQueuePriorities = &priority;

                const char* devExts[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
                VkDeviceCreateInfo dci{};
                dci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
                dci.queueCreateInfoCount = 1;
                dci.pQueueCreateInfos = &qci;
                dci.enabledExtensionCount = 1;
                dci.ppEnabledExtensionNames = devExts;

                if (UiVK::CreateDevice(physDevice, &dci, nullptr, &device) != VK_SUCCESS || device == VK_NULL_HANDLE) {
                    return false;
                }
                if (!UiVK::loadDevice(device)) {
                    return false;
                }
                UiVK::GetDeviceQueue(device, queueFamily, 0, &queue);
                UiVK::GetPhysicalDeviceMemoryProperties(physDevice, &memProps);

                VkPhysicalDeviceProperties props{};
                UiVK::GetPhysicalDeviceProperties(physDevice, &props);
                uboAlign = std::max<VkDeviceSize>(16, props.limits.minUniformBufferOffsetAlignment);

                if (!createDeviceObjects()) {
                    return false;
                }
                return true;
            }

            bool pickPhysicalDevice() {
                uint32_t count = 0;
                if (UiVK::EnumeratePhysicalDevices(instance, &count, nullptr) != VK_SUCCESS || count == 0) {
                    return false;
                }
                std::vector<VkPhysicalDevice> devs(count);
                UiVK::EnumeratePhysicalDevices(instance, &count, devs.data());

                int bestScore = -1;
                for (VkPhysicalDevice pd : devs) {
                    // Check VK_KHR_swapchain support
                    uint32_t extCount = 0;
                    UiVK::EnumerateDeviceExtensionProperties(pd, nullptr, &extCount, nullptr);
                    std::vector<VkExtensionProperties> exts(extCount);
                    UiVK::EnumerateDeviceExtensionProperties(pd, nullptr, &extCount, exts.data());
                    bool hasSwapchain = false;
                    for (const auto& e : exts) {
                        if (std::strcmp(e.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0) {
                            hasSwapchain = true;
                            break;
                        }
                    }
                    if (!hasSwapchain) {
                        continue;
                    }

                    uint32_t qCount = 0;
                    UiVK::GetPhysicalDeviceQueueFamilyProperties(pd, &qCount, nullptr);
                    std::vector<VkQueueFamilyProperties> qprops(qCount);
                    UiVK::GetPhysicalDeviceQueueFamilyProperties(pd, &qCount, qprops.data());
                    uint32_t chosenQ = UINT32_MAX;
                    for (uint32_t i = 0; i < qCount; i++) {
                        if ((qprops[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0) {
                            chosenQ = i;
                            break;
                        }
                    }
                    if (chosenQ == UINT32_MAX) {
                        continue;
                    }

                    VkPhysicalDeviceProperties p{};
                    UiVK::GetPhysicalDeviceProperties(pd, &p);
                    int score = 10;
                    if (p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) {
                        score = 100;
                    } else if (p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) {
                        score = 80;
                    } else if (p.deviceType == VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU) {
                        score = 40;
                    } else if (p.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU) {
                        score = 20;
                    }
                    // Prefer native hardware ICDs over software or translation layers (e.g. Mesa Dozen on D3D12).
                    if (std::strstr(p.deviceName, "Microsoft Direct3D12") != nullptr ||
                        std::strstr(p.deviceName, "llvmpipe") != nullptr ||
                        std::strstr(p.deviceName, "SwiftShader") != nullptr ||
                        std::strstr(p.deviceName, "lavapipe") != nullptr) {
                        score -= 70;
                    }
                    if (score > bestScore) {
                        bestScore = score;
                        physDevice = pd;
                        queueFamily = chosenQ;
                    }
                }
                return physDevice != VK_NULL_HANDLE;
            }

            bool createShaderMod(const uint32_t* words, size_t byteSize, VkShaderModule* out) {
                VkShaderModuleCreateInfo ci{};
                ci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
                ci.codeSize = byteSize;
                ci.pCode = words;
                return UiVK::CreateShaderModule(device, &ci, nullptr, out) == VK_SUCCESS;
            }

            bool createDeviceObjects() {
                // Descriptor pool shared across ImGui_ImplVulkan (main + log window) and UiGfx textures/UBOs.
                VkDescriptorPoolSize poolSizes[] = {
                        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 512},
                        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 32},
                };
                VkDescriptorPoolCreateInfo dpci{};
                dpci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
                dpci.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
                dpci.maxSets = 544;
                dpci.poolSizeCount = 2;
                dpci.pPoolSizes = poolSizes;
                if (UiVK::CreateDescriptorPool(device, &dpci, nullptr, &descPool) != VK_SUCCESS) {
                    return false;
                }

                // Set 0: Dynamic UBOs (b0 VS + b1 FS)
                VkDescriptorSetLayoutBinding b0[2]{};
                b0[0].binding = 0;
                b0[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
                b0[0].descriptorCount = 1;
                b0[0].stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
                b0[1].binding = 1;
                b0[1].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
                b0[1].descriptorCount = 1;
                b0[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
                VkDescriptorSetLayoutCreateInfo l0{};
                l0.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
                l0.bindingCount = 2;
                l0.pBindings = b0;
                if (UiVK::CreateDescriptorSetLayout(device, &l0, nullptr, &set0Layout) != VK_SUCCESS) {
                    return false;
                }

                // Set 1: Single CombinedImageSampler (compatible with ImGui_ImplVulkan's set 0 layout)
                VkDescriptorSetLayoutBinding b1{};
                b1.binding = 0;
                b1.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                b1.descriptorCount = 1;
                b1.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
                VkDescriptorSetLayoutCreateInfo l1{};
                l1.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
                l1.bindingCount = 1;
                l1.pBindings = &b1;
                if (UiVK::CreateDescriptorSetLayout(device, &l1, nullptr, &set1Layout) != VK_SUCCESS) {
                    return false;
                }

                VkDescriptorSetLayout layouts[] = {set0Layout, set1Layout};
                VkPipelineLayoutCreateInfo plci{};
                plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
                plci.setLayoutCount = 2;
                plci.pSetLayouts = layouts;
                if (UiVK::CreatePipelineLayout(device, &plci, nullptr, &pipelineLayout) != VK_SUCCESS) {
                    return false;
                }

                // Subpixel pipeline layout matching ImGui_ImplVulkan (1 combined image sampler + 16B VS push constants)
                VkPushConstantRange pcr{};
                pcr.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
                pcr.offset = 0;
                pcr.size = 16;
                VkPipelineLayoutCreateInfo splci{};
                splci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
                splci.setLayoutCount = 1;
                splci.pSetLayouts = &set1Layout;
                splci.pushConstantRangeCount = 1;
                splci.pPushConstantRanges = &pcr;
                if (UiVK::CreatePipelineLayout(device, &splci, nullptr, &subpixelLayout) != VK_SUCCESS) {
                    return false;
                }

                auto makeSampler = [this](VkSamplerAddressMode mode, VkSampler* out) {
                    VkSamplerCreateInfo sci{};
                    sci.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
                    sci.magFilter = VK_FILTER_LINEAR;
                    sci.minFilter = VK_FILTER_LINEAR;
                    sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
                    sci.addressModeU = mode;
                    sci.addressModeV = mode;
                    sci.addressModeW = mode;
                    sci.minLod = 0.0f;
                    sci.maxLod = 16.0f;
                    sci.maxAnisotropy = 1.0f;
                    return UiVK::CreateSampler(device, &sci, nullptr, out) == VK_SUCCESS;
                };
                if (!makeSampler(VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, &smpClamp) ||
                    !makeSampler(VK_SAMPLER_ADDRESS_MODE_REPEAT, &smpRepeat)) {
                    return false;
                }

                VkCommandPoolCreateInfo cpci{};
                cpci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
                cpci.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT | VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
                cpci.queueFamilyIndex = queueFamily;
                if (UiVK::CreateCommandPool(device, &cpci, nullptr, &transferPool) != VK_SUCCESS) {
                    return false;
                }
                VkFenceCreateInfo fci{};
                fci.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
                if (UiVK::CreateFence(device, &fci, nullptr, &transferFence) != VK_SUCCESS) {
                    return false;
                }

                // Offscreen Kawase render pass (always B8G8R8A8_UNORM, transitions directly to SHADER_READ_ONLY_OPTIMAL)
                VkAttachmentDescription att{};
                att.format = VK_FORMAT_B8G8R8A8_UNORM;
                att.samples = VK_SAMPLE_COUNT_1_BIT;
                att.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
                att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                att.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
                att.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
                att.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
                att.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
                VkSubpassDescription sub{};
                sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
                sub.colorAttachmentCount = 1;
                sub.pColorAttachments = &ref;
                VkSubpassDependency deps[2]{};
                deps[0].srcSubpass = VK_SUBPASS_EXTERNAL;
                deps[0].dstSubpass = 0;
                deps[0].srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT;
                deps[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
                deps[0].srcAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
                deps[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
                deps[1].srcSubpass = 0;
                deps[1].dstSubpass = VK_SUBPASS_EXTERNAL;
                deps[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
                deps[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
                deps[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
                deps[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
                VkRenderPassCreateInfo rpci{};
                rpci.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
                rpci.attachmentCount = 1;
                rpci.pAttachments = &att;
                rpci.subpassCount = 1;
                rpci.pSubpasses = &sub;
                rpci.dependencyCount = 2;
                rpci.pDependencies = deps;
                if (UiVK::CreateRenderPass(device, &rpci, nullptr, &kawasePass) != VK_SUCCESS) {
                    return false;
                }

                // Shader modules
                using namespace ShaderBinVK;
                bool ok = createShaderMod(VS_Quad_SPV, sizeof(VS_Quad_SPV), &vsQuad) &&
                        createShaderMod(VS_Pos_SPV, sizeof(VS_Pos_SPV), &vsPos) &&
                        createShaderMod(VS_RoundTex_SPV, sizeof(VS_RoundTex_SPV), &vsRoundTex) &&
                        createShaderMod(VS_Fullscreen_SPV, sizeof(VS_Fullscreen_SPV), &vsFullscreen) &&
                        createShaderMod(PS_RoundRect_SPV, sizeof(PS_RoundRect_SPV),
                                        &ps[(size_t) PrimPack::ShaderId::RoundRect]) &&
                        createShaderMod(PS_CornerMask_SPV, sizeof(PS_CornerMask_SPV),
                                        &ps[(size_t) PrimPack::ShaderId::CornerMask]) &&
                        createShaderMod(PS_RoundTexture_SPV, sizeof(PS_RoundTexture_SPV),
                                        &ps[(size_t) PrimPack::ShaderId::RoundTexture]) &&
                        createShaderMod(PS_RoundRing_SPV, sizeof(PS_RoundRing_SPV),
                                        &ps[(size_t) PrimPack::ShaderId::RoundRing]) &&
                        createShaderMod(PS_Picker_SPV, sizeof(PS_Picker_SPV),
                                        &ps[(size_t) PrimPack::ShaderId::Picker]) &&
                        createShaderMod(PS_Shadow_SPV, sizeof(PS_Shadow_SPV),
                                        &ps[(size_t) PrimPack::ShaderId::Shadow]) &&
                        createShaderMod(PS_Bloom_SPV, sizeof(PS_Bloom_SPV), &ps[(size_t) PrimPack::ShaderId::Bloom]) &&
                        createShaderMod(PS_RoundTex_SPV, sizeof(PS_RoundTex_SPV),
                                        &ps[(size_t) PrimPack::ShaderId::RoundTex]) &&
                        createShaderMod(PS_Check_SPV, sizeof(PS_Check_SPV), &ps[(size_t) PrimPack::ShaderId::Check]) &&
                        createShaderMod(PS_Arc_SPV, sizeof(PS_Arc_SPV), &ps[(size_t) PrimPack::ShaderId::Arc]) &&
                        createShaderMod(PS_Icon_SPV, sizeof(PS_Icon_SPV), &ps[(size_t) PrimPack::ShaderId::Icon]) &&
                        createShaderMod(PS_Shell_SPV, sizeof(PS_Shell_SPV), &ps[(size_t) PrimPack::ShaderId::Shell]) &&
                        createShaderMod(PS_Paint_SPV, sizeof(PS_Paint_SPV), &ps[(size_t) PrimPack::ShaderId::Paint]) &&
                        createShaderMod(PS_DualDown_SPV, sizeof(PS_DualDown_SPV),
                                        &ps[(size_t) PrimPack::ShaderId::DualDown]) &&
                        createShaderMod(PS_DualUp_SPV, sizeof(PS_DualUp_SPV),
                                        &ps[(size_t) PrimPack::ShaderId::DualUp]) &&
                        createShaderMod(PS_Blur_SPV, sizeof(PS_Blur_SPV), &ps[(size_t) PrimPack::ShaderId::Blur]) &&
                        createShaderMod(IMGUI_VK_VS_SPV, sizeof(IMGUI_VK_VS_SPV), &imguiSubpixelVs) &&
                        createShaderMod(IMGUI_VK_PS_SPV, sizeof(IMGUI_VK_PS_SPV), &imguiSubpixelPs);
                if (!ok) {
                    return false;
                }

                // 1x1 transparent dummy texture
                unsigned char zero[4] = {0, 0, 0, 0};
                MipLevel lvl{zero, 1, 1};
                if (!uploadTextureInternal(&lvl, 1, WrapMode::Clamp, false, dummyTex)) {
                    return false;
                }

                shadersOk = true;
                return true;
            }

            VkDescriptorSet allocTextureDescSet(VkImageView view, WrapMode wrap) {
                VkDescriptorSetAllocateInfo ai{};
                ai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
                ai.descriptorPool = descPool;
                ai.descriptorSetCount = 1;
                ai.pSetLayouts = &set1Layout;
                VkDescriptorSet ds = VK_NULL_HANDLE;
                if (UiVK::AllocateDescriptorSets(device, &ai, &ds) != VK_SUCCESS) {
                    return VK_NULL_HANDLE;
                }
                VkDescriptorImageInfo dii{};
                dii.sampler = wrap == WrapMode::Repeat ? smpRepeat : smpClamp;
                dii.imageView = view;
                dii.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                VkWriteDescriptorSet w{};
                w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                w.dstSet = ds;
                w.dstBinding = 0;
                w.descriptorCount = 1;
                w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                w.pImageInfo = &dii;
                UiVK::UpdateDescriptorSets(device, 1, &w, 0, nullptr);
                return ds;
            }

            bool allocTexMemory(const VkMemoryRequirements& req, uint32_t memType, VkTex& out) {
                if (req.size > TEX_POOL_MAX_ALLOC) {
                    VkMemoryAllocateInfo mai{};
                    mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
                    mai.allocationSize = req.size;
                    mai.memoryTypeIndex = memType;
                    if (UiVK::AllocateMemory(device, &mai, nullptr, &out.memory) != VK_SUCCESS) {
                        return false;
                    }
                    out.memOffset = 0;
                    out.memSize = req.size;
                    out.memBlockIdx = -1;
                    return true;
                }
                auto tryBlock = [&](int idx) -> bool {
                    TexMemBlock& blk = texMemBlocks[(size_t) idx];
                    if (blk.memory == VK_NULL_HANDLE || blk.memType != memType) {
                        return false;
                    }
                    for (size_t i = 0; i < blk.freeSpans.size(); i++) {
                        VkDeviceSize spanStart = blk.freeSpans[i].offset;
                        VkDeviceSize spanEnd = spanStart + blk.freeSpans[i].size;
                        VkDeviceSize aligned = alignUp(spanStart, req.alignment);
                        if (aligned + req.size <= spanEnd) {
                            VkDeviceSize tailStart = aligned + req.size;
                            blk.freeSpans.erase(blk.freeSpans.begin() + (ptrdiff_t) i);
                            if (aligned > spanStart) {
                                blk.freeSpans.insert(blk.freeSpans.begin() + (ptrdiff_t) i,
                                                     {spanStart, aligned - spanStart});
                                i++;
                            }
                            if (tailStart < spanEnd) {
                                blk.freeSpans.insert(blk.freeSpans.begin() + (ptrdiff_t) i,
                                                     {tailStart, spanEnd - tailStart});
                            }
                            blk.liveAllocs++;
                            out.memory = blk.memory;
                            out.memOffset = aligned;
                            out.memSize = req.size;
                            out.memBlockIdx = idx;
                            return true;
                        }
                    }
                    return false;
                };
                for (int i = 0; i < (int) texMemBlocks.size(); i++) {
                    if (tryBlock(i)) {
                        return true;
                    }
                }
                VkDeviceSize cap = std::max(TEX_BLOCK_BYTES, req.size);
                VkMemoryAllocateInfo mai{};
                mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
                mai.allocationSize = cap;
                mai.memoryTypeIndex = memType;
                VkDeviceMemory mem = VK_NULL_HANDLE;
                if (UiVK::AllocateMemory(device, &mai, nullptr, &mem) != VK_SUCCESS) {
                    return false;
                }
                int slot = -1;
                for (int i = 0; i < (int) texMemBlocks.size(); i++) {
                    if (texMemBlocks[(size_t) i].memory == VK_NULL_HANDLE) {
                        slot = i;
                        break;
                    }
                }
                if (slot < 0) {
                    slot = (int) texMemBlocks.size();
                    texMemBlocks.emplace_back();
                }
                TexMemBlock& blk = texMemBlocks[(size_t) slot];
                blk.memory = mem;
                blk.memType = memType;
                blk.capacity = cap;
                blk.freeSpans = {{0, cap}};
                blk.liveAllocs = 0;
                return tryBlock(slot);
            }

            void freeTexMemory(VkTex& t) {
                if (t.memory == VK_NULL_HANDLE) {
                    return;
                }
                if (t.memBlockIdx < 0 || t.memBlockIdx >= (int) texMemBlocks.size()) {
                    UiVK::FreeMemory(device, t.memory, nullptr);
                    return;
                }
                TexMemBlock& blk = texMemBlocks[(size_t) t.memBlockIdx];
                if (blk.memory == VK_NULL_HANDLE) {
                    return;
                }
                if (blk.liveAllocs > 0) {
                    blk.liveAllocs--;
                }
                if (blk.liveAllocs == 0) {
                    UiVK::FreeMemory(device, blk.memory, nullptr);
                    blk = TexMemBlock{};
                    return;
                }
                auto pos = std::lower_bound(blk.freeSpans.begin(), blk.freeSpans.end(), t.memOffset,
                                            [](const TexMemSpan& s, VkDeviceSize off) { return s.offset < off; });
                auto it = blk.freeSpans.insert(pos, {t.memOffset, t.memSize});
                if (it != blk.freeSpans.begin()) {
                    auto prev = std::prev(it);
                    if (prev->offset + prev->size == it->offset) {
                        prev->size += it->size;
                        blk.freeSpans.erase(it);
                        it = prev;
                    }
                }
                auto next = std::next(it);
                if (next != blk.freeSpans.end() && it->offset + it->size == next->offset) {
                    it->size += next->size;
                    blk.freeSpans.erase(next);
                }
            }

            void releaseUploadStaging() {
                if (uploadStagingMapped != nullptr && uploadStagingMem != VK_NULL_HANDLE) {
                    UiVK::UnmapMemory(device, uploadStagingMem);
                }
                if (uploadStagingBuf != VK_NULL_HANDLE) {
                    UiVK::DestroyBuffer(device, uploadStagingBuf, nullptr);
                }
                if (uploadStagingMem != VK_NULL_HANDLE) {
                    UiVK::FreeMemory(device, uploadStagingMem, nullptr);
                }
                uploadStagingBuf = VK_NULL_HANDLE;
                uploadStagingMem = VK_NULL_HANDLE;
                uploadStagingMapped = nullptr;
                uploadStagingCap = 0;
            }

            bool ensureUploadStaging(VkDeviceSize needBytes, VkBuffer& outBuf, unsigned char*& outMapped,
                                     VkDeviceMemory& tempMem, VkBuffer& tempBuf) {
                tempBuf = VK_NULL_HANDLE;
                tempMem = VK_NULL_HANDLE;
                if (needBytes <= STAGING_RETAIN_MAX) {
                    if (uploadStagingBuf == VK_NULL_HANDLE || uploadStagingCap < needBytes) {
                        releaseUploadStaging();
                        VkDeviceSize allocSz = alignUp(std::max<VkDeviceSize>(needBytes, 64u * 1024u), 64u * 1024u);
                        VkBufferCreateInfo bci{};
                        bci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
                        bci.size = allocSz;
                        bci.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
                        bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
                        if (UiVK::CreateBuffer(device, &bci, nullptr, &uploadStagingBuf) != VK_SUCCESS) {
                            return false;
                        }
                        VkMemoryRequirements breq{};
                        UiVK::GetBufferMemoryRequirements(device, uploadStagingBuf, &breq);
                        uint32_t smemIdx = findMemoryType(
                                breq.memoryTypeBits,
                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
                        if (smemIdx == UINT32_MAX) {
                            releaseUploadStaging();
                            return false;
                        }
                        VkMemoryAllocateInfo smai{};
                        smai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
                        smai.allocationSize = breq.size;
                        smai.memoryTypeIndex = smemIdx;
                        void* mapped = nullptr;
                        if (UiVK::AllocateMemory(device, &smai, nullptr, &uploadStagingMem) != VK_SUCCESS ||
                            UiVK::BindBufferMemory(device, uploadStagingBuf, uploadStagingMem, 0) != VK_SUCCESS ||
                            UiVK::MapMemory(device, uploadStagingMem, 0, allocSz, 0, &mapped) != VK_SUCCESS) {
                            releaseUploadStaging();
                            return false;
                        }
                        uploadStagingMapped = static_cast<unsigned char*>(mapped);
                        uploadStagingCap = allocSz;
                    }
                    outBuf = uploadStagingBuf;
                    outMapped = uploadStagingMapped;
                    return true;
                }
                VkBufferCreateInfo bci{};
                bci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
                bci.size = needBytes;
                bci.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
                bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
                if (UiVK::CreateBuffer(device, &bci, nullptr, &tempBuf) != VK_SUCCESS) {
                    return false;
                }
                VkMemoryRequirements breq{};
                UiVK::GetBufferMemoryRequirements(device, tempBuf, &breq);
                uint32_t smemIdx = findMemoryType(
                        breq.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
                if (smemIdx == UINT32_MAX) {
                    UiVK::DestroyBuffer(device, tempBuf, nullptr);
                    tempBuf = VK_NULL_HANDLE;
                    return false;
                }
                VkMemoryAllocateInfo smai{};
                smai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
                smai.allocationSize = breq.size;
                smai.memoryTypeIndex = smemIdx;
                void* mapped = nullptr;
                if (UiVK::AllocateMemory(device, &smai, nullptr, &tempMem) != VK_SUCCESS ||
                    UiVK::BindBufferMemory(device, tempBuf, tempMem, 0) != VK_SUCCESS ||
                    UiVK::MapMemory(device, tempMem, 0, needBytes, 0, &mapped) != VK_SUCCESS) {
                    if (tempBuf != VK_NULL_HANDLE) {
                        UiVK::DestroyBuffer(device, tempBuf, nullptr);
                        tempBuf = VK_NULL_HANDLE;
                    }
                    if (tempMem != VK_NULL_HANDLE) {
                        UiVK::FreeMemory(device, tempMem, nullptr);
                        tempMem = VK_NULL_HANDLE;
                    }
                    return false;
                }
                outBuf = tempBuf;
                outMapped = static_cast<unsigned char*>(mapped);
                return true;
            }

            void freeVkTex(VkTex& t) {
                if (t.descSet != VK_NULL_HANDLE && descPool != VK_NULL_HANDLE) {
                    UiVK::FreeDescriptorSets(device, descPool, 1, &t.descSet);
                }
                if (t.view != VK_NULL_HANDLE) {
                    UiVK::DestroyImageView(device, t.view, nullptr);
                }
                if (t.image != VK_NULL_HANDLE) {
                    UiVK::DestroyImage(device, t.image, nullptr);
                }
                freeTexMemory(t);
                t = VkTex{};
            }

            void destroyImageTarget(ImageTarget& t) {
                if (t.descSet != VK_NULL_HANDLE && descPool != VK_NULL_HANDLE) {
                    UiVK::FreeDescriptorSets(device, descPool, 1, &t.descSet);
                }
                if (t.fb != VK_NULL_HANDLE) {
                    UiVK::DestroyFramebuffer(device, t.fb, nullptr);
                }
                if (t.view != VK_NULL_HANDLE) {
                    UiVK::DestroyImageView(device, t.view, nullptr);
                }
                if (t.image != VK_NULL_HANDLE) {
                    UiVK::DestroyImage(device, t.image, nullptr);
                }
                if (t.memory != VK_NULL_HANDLE) {
                    UiVK::FreeMemory(device, t.memory, nullptr);
                }
                t = ImageTarget{};
            }

            bool createImageTarget(ImageTarget& t, uint32_t w, uint32_t h, VkFormat fmt, uint32_t mips,
                                   VkImageUsageFlags usage, VkRenderPass rpForFb, bool createDesc) {
                destroyImageTarget(t);
                if (w == 0 || h == 0) {
                    return false;
                }
                VkImageCreateInfo ici{};
                ici.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
                ici.imageType = VK_IMAGE_TYPE_2D;
                ici.format = fmt;
                ici.extent = {w, h, 1};
                ici.mipLevels = mips;
                ici.arrayLayers = 1;
                ici.samples = VK_SAMPLE_COUNT_1_BIT;
                ici.tiling = VK_IMAGE_TILING_OPTIMAL;
                ici.usage = usage;
                ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
                ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
                if (UiVK::CreateImage(device, &ici, nullptr, &t.image) != VK_SUCCESS) {
                    return false;
                }
                VkMemoryRequirements req{};
                UiVK::GetImageMemoryRequirements(device, t.image, &req);
                uint32_t memIdx = findMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
                if (memIdx == UINT32_MAX) {
                    destroyImageTarget(t);
                    return false;
                }
                VkMemoryAllocateInfo mai{};
                mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
                mai.allocationSize = req.size;
                mai.memoryTypeIndex = memIdx;
                if (UiVK::AllocateMemory(device, &mai, nullptr, &t.memory) != VK_SUCCESS ||
                    UiVK::BindImageMemory(device, t.image, t.memory, 0) != VK_SUCCESS) {
                    destroyImageTarget(t);
                    return false;
                }
                VkImageViewCreateInfo ivci{};
                ivci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
                ivci.image = t.image;
                ivci.viewType = VK_IMAGE_VIEW_TYPE_2D;
                ivci.format = fmt;
                ivci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, mips, 0, 1};
                if (UiVK::CreateImageView(device, &ivci, nullptr, &t.view) != VK_SUCCESS) {
                    destroyImageTarget(t);
                    return false;
                }
                if (rpForFb != VK_NULL_HANDLE) {
                    VkFramebufferCreateInfo fbci{};
                    fbci.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
                    fbci.renderPass = rpForFb;
                    fbci.attachmentCount = 1;
                    fbci.pAttachments = &t.view;
                    fbci.width = w;
                    fbci.height = h;
                    fbci.layers = 1;
                    if (UiVK::CreateFramebuffer(device, &fbci, nullptr, &t.fb) != VK_SUCCESS) {
                        destroyImageTarget(t);
                        return false;
                    }
                }
                if (createDesc) {
                    t.descSet = allocTextureDescSet(t.view, WrapMode::Clamp);
                    if (t.descSet == VK_NULL_HANDLE) {
                        destroyImageTarget(t);
                        return false;
                    }
                }
                t.format = fmt;
                t.width = w;
                t.height = h;
                t.mipLevels = mips;
                t.layout = VK_IMAGE_LAYOUT_UNDEFINED;
                return true;
            }

            static void cmdBarrier(VkCommandBuffer cmd, VkImage image, VkImageLayout oldLayout, VkImageLayout newLayout,
                                   VkPipelineStageFlags srcStage, VkPipelineStageFlags dstStage,
                                   VkAccessFlags srcAccess, VkAccessFlags dstAccess, uint32_t baseMip = 0,
                                   uint32_t levelCount = 1) {
                VkImageMemoryBarrier b{};
                b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                b.srcAccessMask = srcAccess;
                b.dstAccessMask = dstAccess;
                b.oldLayout = oldLayout;
                b.newLayout = newLayout;
                b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                b.image = image;
                b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, baseMip, levelCount, 0, 1};
                UiVK::CmdPipelineBarrier(cmd, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &b);
            }

            static void cmdGenerateMips(VkCommandBuffer cmd, VkImage image, uint32_t w, uint32_t h, uint32_t mipLevels) {
                int32_t mipW = (int32_t) w;
                int32_t mipH = (int32_t) h;
                for (uint32_t i = 1; i < mipLevels; i++) {
                    cmdBarrier(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                               VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, i - 1, 1);

                    VkImageBlit blit{};
                    blit.srcOffsets[0] = {0, 0, 0};
                    blit.srcOffsets[1] = {mipW, mipH, 1};
                    blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i - 1, 0, 1};
                    int32_t nextW = std::max(1, mipW >> 1);
                    int32_t nextH = std::max(1, mipH >> 1);
                    blit.dstOffsets[0] = {0, 0, 0};
                    blit.dstOffsets[1] = {nextW, nextH, 1};
                    blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i, 0, 1};

                    UiVK::CmdBlitImage(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image,
                                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);

                    cmdBarrier(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT,
                               VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                               VK_ACCESS_SHADER_READ_BIT, i - 1, 1);
                    mipW = nextW;
                    mipH = nextH;
                }
                cmdBarrier(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                           VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                           VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, mipLevels - 1, 1);
            }

            bool uploadTextureInternal(const MipLevel* levels, size_t count, WrapMode wrap, bool genMips, VkTex& out) {
                if (levels == nullptr || count == 0 || levels[0].rgba == nullptr || levels[0].width <= 0 ||
                    levels[0].height <= 0) {
                    return false;
                }
                uint32_t w = (uint32_t) levels[0].width;
                uint32_t h = (uint32_t) levels[0].height;
                bool canBlit = genMips && count == 1 && formatSupportsLinearBlit(VK_FORMAT_R8G8B8A8_UNORM);
                uint32_t mipLevels = canBlit ? mipCountFor(w, h) : (uint32_t) std::min<size_t>(count, mipCountFor(w, h));

                VkDeviceSize totalBytes = 0;
                std::vector<VkDeviceSize> offsets(count);
                for (size_t i = 0; i < (canBlit ? 1u : mipLevels); i++) {
                    offsets[i] = totalBytes;
                    totalBytes += (VkDeviceSize) levels[i].width * (VkDeviceSize) levels[i].height * 4u;
                }

                // Reusable (or temporary for large textures) staging buffer
                VkBuffer stagingBuf = VK_NULL_HANDLE;
                unsigned char* mapped = nullptr;
                VkBuffer tempBuf = VK_NULL_HANDLE;
                VkDeviceMemory tempMem = VK_NULL_HANDLE;
                auto cleanStaging = [&]() {
                    if (tempMem != VK_NULL_HANDLE) {
                        UiVK::UnmapMemory(device, tempMem);
                    }
                    if (tempBuf != VK_NULL_HANDLE) {
                        UiVK::DestroyBuffer(device, tempBuf, nullptr);
                        tempBuf = VK_NULL_HANDLE;
                    }
                    if (tempMem != VK_NULL_HANDLE) {
                        UiVK::FreeMemory(device, tempMem, nullptr);
                        tempMem = VK_NULL_HANDLE;
                    }
                };
                if (!ensureUploadStaging(totalBytes, stagingBuf, mapped, tempMem, tempBuf)) {
                    return false;
                }
                for (size_t i = 0; i < (canBlit ? 1u : mipLevels); i++) {
                    size_t sz = (size_t) levels[i].width * (size_t) levels[i].height * 4u;
                    std::memcpy(mapped + offsets[i], levels[i].rgba, sz);
                }

                // Device-local image
                VkImageCreateInfo ici{};
                ici.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
                ici.imageType = VK_IMAGE_TYPE_2D;
                ici.format = VK_FORMAT_R8G8B8A8_UNORM;
                ici.extent = {w, h, 1};
                ici.mipLevels = mipLevels;
                ici.arrayLayers = 1;
                ici.samples = VK_SAMPLE_COUNT_1_BIT;
                ici.tiling = VK_IMAGE_TILING_OPTIMAL;
                ici.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                        (canBlit ? VK_IMAGE_USAGE_TRANSFER_SRC_BIT : 0u);
                ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
                ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
                if (UiVK::CreateImage(device, &ici, nullptr, &out.image) != VK_SUCCESS) {
                    cleanStaging();
                    return false;
                }
                VkMemoryRequirements ireq{};
                UiVK::GetImageMemoryRequirements(device, out.image, &ireq);
                uint32_t imemIdx = findMemoryType(ireq.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
                if (imemIdx == UINT32_MAX) {
                    freeVkTex(out);
                    cleanStaging();
                    return false;
                }
                if (!allocTexMemory(ireq, imemIdx, out) ||
                    UiVK::BindImageMemory(device, out.image, out.memory, out.memOffset) != VK_SUCCESS) {
                    freeVkTex(out);
                    cleanStaging();
                    return false;
                }

                // Upload via one-shot transfer command buffer
                UiVK::ResetCommandPool(device, transferPool, 0);
                VkCommandBuffer cmd = VK_NULL_HANDLE;
                VkCommandBufferAllocateInfo cbai{};
                cbai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
                cbai.commandPool = transferPool;
                cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
                cbai.commandBufferCount = 1;
                if (UiVK::AllocateCommandBuffers(device, &cbai, &cmd) != VK_SUCCESS) {
                    freeVkTex(out);
                    cleanStaging();
                    return false;
                }
                VkCommandBufferBeginInfo cbi{};
                cbi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
                cbi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
                UiVK::BeginCommandBuffer(cmd, &cbi);

                cmdBarrier(cmd, out.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                           VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                           VK_ACCESS_TRANSFER_WRITE_BIT, 0, mipLevels);

                for (size_t i = 0; i < (canBlit ? 1u : mipLevels); i++) {
                    VkBufferImageCopy region{};
                    region.bufferOffset = offsets[i];
                    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, (uint32_t) i, 0, 1};
                    region.imageExtent = {(uint32_t) levels[i].width, (uint32_t) levels[i].height, 1};
                    UiVK::CmdCopyBufferToImage(cmd, stagingBuf, out.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                                               &region);
                }

                if (canBlit && mipLevels > 1) {
                    cmdGenerateMips(cmd, out.image, w, h, mipLevels);
                } else {
                    cmdBarrier(cmd, out.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                               VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT,
                               VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                               VK_ACCESS_SHADER_READ_BIT, 0, mipLevels);
                }
                UiVK::EndCommandBuffer(cmd);

                UiVK::ResetFences(device, 1, &transferFence);
                VkSubmitInfo si{};
                si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
                si.commandBufferCount = 1;
                si.pCommandBuffers = &cmd;
                UiVK::QueueSubmit(queue, 1, &si, transferFence);
                UiVK::WaitForFences(device, 1, &transferFence, VK_TRUE, UINT64_MAX);
                UiVK::FreeCommandBuffers(device, transferPool, 1, &cmd);
                cleanStaging();

                VkImageViewCreateInfo ivci{};
                ivci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
                ivci.image = out.image;
                ivci.viewType = VK_IMAGE_VIEW_TYPE_2D;
                ivci.format = VK_FORMAT_R8G8B8A8_UNORM;
                ivci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, mipLevels, 0, 1};
                if (UiVK::CreateImageView(device, &ivci, nullptr, &out.view) != VK_SUCCESS) {
                    freeVkTex(out);
                    return false;
                }
                out.descSet = allocTextureDescSet(out.view, wrap);
                if (out.descSet == VK_NULL_HANDLE) {
                    freeVkTex(out);
                    return false;
                }
                out.wrap = wrap;
                out.width = w;
                out.height = h;
                out.mipLevels = mipLevels;
                return true;
            }

            void collectRetiredTextures(bool forceAll) {
                retiredTextures.erase(std::remove_if(retiredTextures.begin(), retiredTextures.end(),
                                                     [&](RetiredTex& rt) {
                                                         if (!forceAll && rt.retireEpoch + 3 > submitEpoch) {
                                                             return false;
                                                         }
                                                         freeVkTex(rt.tex);
                                                         return true;
                                                     }),
                                      retiredTextures.end());
            }

            void releaseBlurResources() {
                if (device != VK_NULL_HANDLE) {
                    UiVK::DeviceWaitIdle(device);
                }
                destroyImageTarget(capture);
                captureValid = false;
                captureHasMips = false;
                captureSurface = nullptr;
                for (int i = 0; i < 6; i++) {
                    destroyImageTarget(dual[i]);
                }
                dualGen = 0;
            }

            VkShaderModule vertexModuleFor(PrimPack::ShaderId sid) const {
                switch (sid) {
                    case PrimPack::ShaderId::Shell:
                    case PrimPack::ShaderId::Paint: return vsPos;
                    case PrimPack::ShaderId::RoundTex: return vsRoundTex;
                    case PrimPack::ShaderId::DualDown:
                    case PrimPack::ShaderId::DualUp: return vsFullscreen;
                    default: return vsQuad;
                }
            }

            VkPipeline getPipeline(VkFormat fmt, VkRenderPass rp, PrimPack::ShaderId sid, PrimPack::BlendKind blend) {
                PipelineKey key{fmt, (uint8_t) sid, (uint8_t) blend};
                if (auto it = pipelines.find(key); it != pipelines.end()) {
                    return it->second;
                }
                VkShaderModule vm = vertexModuleFor(sid);
                VkShaderModule fm = ps[(size_t) sid];
                if (vm == VK_NULL_HANDLE || fm == VK_NULL_HANDLE || rp == VK_NULL_HANDLE) {
                    return VK_NULL_HANDLE;
                }

                VkPipelineShaderStageCreateInfo stages[2]{};
                stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
                stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
                stages[0].module = vm;
                stages[0].pName = sid == PrimPack::ShaderId::Shell || sid == PrimPack::ShaderId::Paint ? "VS_Pos"
                        : sid == PrimPack::ShaderId::RoundTex                                          ? "VS_RoundTex"
                        : sid == PrimPack::ShaderId::DualDown || sid == PrimPack::ShaderId::DualUp     ? "VS_Fullscreen"
                                                                                                       : "VS_Quad";
                stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
                stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
                stages[1].module = fm;
                stages[1].pName = "main";

                VkPipelineVertexInputStateCreateInfo vi{};
                vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;

                VkPipelineInputAssemblyStateCreateInfo ia{};
                ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
                ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

                VkPipelineViewportStateCreateInfo vp{};
                vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
                vp.viewportCount = 1;
                vp.scissorCount = 1;

                VkPipelineRasterizationStateCreateInfo rs{};
                rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
                rs.polygonMode = VK_POLYGON_MODE_FILL;
                rs.cullMode = VK_CULL_MODE_NONE;
                rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
                rs.lineWidth = 1.0f;

                VkPipelineMultisampleStateCreateInfo ms{};
                ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
                ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

                VkPipelineColorBlendAttachmentState ba{};
                ba.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT |
                        VK_COLOR_COMPONENT_A_BIT;
                if (blend == PrimPack::BlendKind::Disabled) {
                    ba.blendEnable = VK_FALSE;
                } else {
                    ba.blendEnable = VK_TRUE;
                    ba.colorBlendOp = VK_BLEND_OP_ADD;
                    ba.alphaBlendOp = VK_BLEND_OP_ADD;
                    switch (blend) {
                        case PrimPack::BlendKind::Additive:
                            ba.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
                            ba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
                            ba.srcAlphaBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
                            ba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
                            break;
                        case PrimPack::BlendKind::Multiply:
                            ba.srcColorBlendFactor = VK_BLEND_FACTOR_DST_COLOR;
                            ba.dstColorBlendFactor = VK_BLEND_FACTOR_ZERO;
                            ba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
                            ba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
                            break;
                        case PrimPack::BlendKind::Screen:
                            ba.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
                            ba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
                            ba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
                            ba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
                            break;
                        case PrimPack::BlendKind::AddColor:
                            ba.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
                            ba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
                            ba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
                            ba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
                            break;
                        case PrimPack::BlendKind::CornerMask:
                            ba.srcColorBlendFactor = VK_BLEND_FACTOR_ZERO;
                            ba.dstColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
                            ba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
                            ba.dstAlphaBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
                            break;
                        default:
                            ba.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
                            ba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
                            ba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
                            ba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
                            break;
                    }
                }
                VkPipelineColorBlendStateCreateInfo cb{};
                cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
                cb.attachmentCount = 1;
                cb.pAttachments = &ba;

                VkDynamicState dynStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
                VkPipelineDynamicStateCreateInfo ds{};
                ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
                ds.dynamicStateCount = 2;
                ds.pDynamicStates = dynStates;

                VkGraphicsPipelineCreateInfo pci{};
                pci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
                pci.stageCount = 2;
                pci.pStages = stages;
                pci.pVertexInputState = &vi;
                pci.pInputAssemblyState = &ia;
                pci.pViewportState = &vp;
                pci.pRasterizationState = &rs;
                pci.pMultisampleState = &ms;
                pci.pColorBlendState = &cb;
                pci.pDynamicState = &ds;
                pci.layout = pipelineLayout;
                pci.renderPass = rp;

                VkPipeline pipe = VK_NULL_HANDLE;
                if (UiVK::CreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &pci, nullptr, &pipe) == VK_SUCCESS) {
                    pipelines[key] = pipe;
                }
                return pipe;
            }

            VkPipeline getSubpixelPipeline(VkFormat fmt, VkRenderPass rp) {
                if (auto it = subpixelPipelines.find(fmt); it != subpixelPipelines.end()) {
                    return it->second;
                }
                if (imguiSubpixelVs == VK_NULL_HANDLE || imguiSubpixelPs == VK_NULL_HANDLE || rp == VK_NULL_HANDLE) {
                    return VK_NULL_HANDLE;
                }

                VkPipelineShaderStageCreateInfo stages[2]{};
                stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
                stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
                stages[0].module = imguiSubpixelVs;
                stages[0].pName = "main";
                stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
                stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
                stages[1].module = imguiSubpixelPs;
                stages[1].pName = "main";

                VkVertexInputBindingDescription vbd{};
                vbd.binding = 0;
                vbd.stride = sizeof(ImDrawVert);
                vbd.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

                VkVertexInputAttributeDescription vad[3]{};
                vad[0] = {0, 0, VK_FORMAT_R32G32_SFLOAT, (uint32_t) offsetof(ImDrawVert, pos)};
                vad[1] = {1, 0, VK_FORMAT_R32G32_SFLOAT, (uint32_t) offsetof(ImDrawVert, uv)};
                vad[2] = {2, 0, VK_FORMAT_R8G8B8A8_UNORM, (uint32_t) offsetof(ImDrawVert, col)};

                VkPipelineVertexInputStateCreateInfo vi{};
                vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
                vi.vertexBindingDescriptionCount = 1;
                vi.pVertexBindingDescriptions = &vbd;
                vi.vertexAttributeDescriptionCount = 3;
                vi.pVertexAttributeDescriptions = vad;

                VkPipelineInputAssemblyStateCreateInfo ia{};
                ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
                ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

                VkPipelineViewportStateCreateInfo vp{};
                vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
                vp.viewportCount = 1;
                vp.scissorCount = 1;

                VkPipelineRasterizationStateCreateInfo rs{};
                rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
                rs.polygonMode = VK_POLYGON_MODE_FILL;
                rs.cullMode = VK_CULL_MODE_NONE;
                rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
                rs.lineWidth = 1.0f;

                VkPipelineMultisampleStateCreateInfo ms{};
                ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
                ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

                VkPipelineColorBlendAttachmentState ba{};
                ba.blendEnable = VK_TRUE;
                ba.srcColorBlendFactor = VK_BLEND_FACTOR_CONSTANT_COLOR;
                ba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
                ba.colorBlendOp = VK_BLEND_OP_ADD;
                ba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
                ba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
                ba.alphaBlendOp = VK_BLEND_OP_ADD;
                ba.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT |
                        VK_COLOR_COMPONENT_A_BIT;

                VkPipelineColorBlendStateCreateInfo cb{};
                cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
                cb.attachmentCount = 1;
                cb.pAttachments = &ba;

                VkDynamicState dynStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR,
                                              VK_DYNAMIC_STATE_BLEND_CONSTANTS};
                VkPipelineDynamicStateCreateInfo ds{};
                ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
                ds.dynamicStateCount = 3;
                ds.pDynamicStates = dynStates;

                VkGraphicsPipelineCreateInfo pci{};
                pci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
                pci.stageCount = 2;
                pci.pStages = stages;
                pci.pVertexInputState = &vi;
                pci.pInputAssemblyState = &ia;
                pci.pViewportState = &vp;
                pci.pRasterizationState = &rs;
                pci.pMultisampleState = &ms;
                pci.pColorBlendState = &cb;
                pci.pDynamicState = &ds;
                pci.layout = subpixelLayout;
                pci.renderPass = rp;

                VkPipeline pipe = VK_NULL_HANDLE;
                if (UiVK::CreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &pci, nullptr, &pipe) == VK_SUCCESS) {
                    subpixelPipelines[fmt] = pipe;
                }
                return pipe;
            }

            bool allocUboSlice(const void* data, size_t size, uint32_t& outOffset) {
                if (activeFrame == nullptr || activeFrame->uboMapped == nullptr) {
                    return false;
                }
                VkDeviceSize off = alignUp(activeFrame->uboOffset, uboAlign);
                if (off + size > UBO_RING_BYTES) {
                    return false;
                }
                std::memcpy(activeFrame->uboMapped + off, data, size);
                activeFrame->uboOffset = off + alignUp(size, uboAlign);
                outOffset = (uint32_t) off;
                return true;
            }

            void drawPacket(const PrimPack::DrawPacket& pkt, VkPipeline& boundPipe, VkDescriptorSet& boundSet1,
                            VkDescriptorSet overrideTex = VK_NULL_HANDLE) {
                if (activeSurface == nullptr || activeFrame == nullptr) {
                    return;
                }
                VkPipeline pipe = getPipeline(activeSurface->swapFormat, activeSurface->clearPass, pkt.shader, pkt.blend);
                if (pipe == VK_NULL_HANDLE) {
                    return;
                }
                uint32_t offV = 0, offF = 0;
                if (!allocUboSlice(&pkt.vcb, sizeof(VertexUniforms), offV) ||
                    !allocUboSlice(pkt.fcb, pkt.fcbSize, offF)) {
                    return;
                }
                VkCommandBuffer cmd = activeFrame->cmdBuf;
                if (pipe != boundPipe) {
                    UiVK::CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
                    boundPipe = pipe;
                }
                uint32_t dynOffsets[2] = {offV, offF};
                UiVK::CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 0, 1,
                                            &activeFrame->set0, 2, dynOffsets);

                if (shaderSamplesTexture(pkt.shader)) {
                    VkDescriptorSet texDs = overrideTex;
                    if (texDs == VK_NULL_HANDLE && pkt.texture != 0) {
                        if (const VkTex* rec = textures.find(pkt.texture); rec != nullptr) {
                            texDs = rec->descSet;
                        }
                    }
                    if (texDs == VK_NULL_HANDLE) {
                        texDs = dummyTex.descSet;
                    }
                    if (texDs != VK_NULL_HANDLE && texDs != boundSet1) {
                        UiVK::CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 1, 1, &texDs,
                                                    0, nullptr);
                        boundSet1 = texDs;
                    }
                }
                UiVK::CmdDraw(cmd, 6, 1, 0, 0);
            }

            bool captureAndBlur(int frame, bool forceRecapture, bool wantKawase, int iterations, float offset, int fbW,
                                int fbH, const VkRect2D& mainScissor) {
                if (activeSurface == nullptr || activeFrame == nullptr) {
                    return false;
                }
                if (forceRecapture) {
                    captureValid = false;
                    captureHasMips = false;
                }
                VkExtent2D targetExt = activeSurface->activeTargetExtent();
                uint32_t w = targetExt.width;
                uint32_t h = targetExt.height;
                VkFormat fmt = activeSurface->swapFormat;
                bool canBlitMips = formatSupportsLinearBlit(fmt);
                bool wantMips = !wantKawase && canBlitMips;
                bool needCapture = !(captureValid && captureFrame == frame && captureSurface == activeSurface &&
                                     capture.width == w && capture.height == h && capture.format == fmt &&
                                     (!wantMips || capture.mipLevels > 1u));
                bool needMips = wantMips && (needCapture || !captureHasMips);
                bool needKawase = wantKawase &&
                        (needCapture || dualGen != captureGen || dualIterations != iterations ||
                         dualOffset != offset || dual[0].descSet == VK_NULL_HANDLE);

                if (!needCapture && !needMips && !needKawase) {
                    return true;
                }

                // Allocate capture/dual targets if size changed (wait idle once on resize so old descriptors aren't in flight)
                bool needAllocCapture = needCapture && (capture.image == VK_NULL_HANDLE || capture.width != w ||
                                                        capture.height != h || capture.format != fmt ||
                                                        (wantMips && capture.mipLevels <= 1u));
                bool needAllocDual = false;
                if (needKawase) {
                    for (int i = 0; i < iterations; i++) {
                        uint32_t dw = std::max(1u, w >> (i + 1));
                        uint32_t dh = std::max(1u, h >> (i + 1));
                        if (dual[i].image == VK_NULL_HANDLE || dual[i].width != dw || dual[i].height != dh) {
                            needAllocDual = true;
                        }
                    }
                }
                if (needAllocCapture || needAllocDual) {
                    UiVK::DeviceWaitIdle(device);
                }
                if (needAllocCapture) {
                    uint32_t mips = wantMips ? mipCountFor(w, h) : 1u;
                    VkImageUsageFlags usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                            (wantMips ? VK_IMAGE_USAGE_TRANSFER_SRC_BIT : 0u);
                    if (!createImageTarget(capture, w, h, fmt, mips, usage, VK_NULL_HANDLE, true)) {
                        return false;
                    }
                }
                if (needAllocDual) {
                    for (int i = 0; i < iterations; i++) {
                        uint32_t dw = std::max(1u, w >> (i + 1));
                        uint32_t dh = std::max(1u, h >> (i + 1));
                        if (dual[i].image == VK_NULL_HANDLE || dual[i].width != dw || dual[i].height != dh) {
                            if (!createImageTarget(dual[i], dw, dh, VK_FORMAT_B8G8R8A8_UNORM, 1,
                                                   VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                                   kawasePass, true)) {
                                return false;
                            }
                        }
                    }
                }

                VkCommandBuffer cmd = activeFrame->cmdBuf;
                // End active main render pass before image copy / offscreen passes!
                UiVK::CmdEndRenderPass(cmd);

                if (needCapture) {
                    VkImage srcImg = activeSurface->activeTargetImage();
                    cmdBarrier(cmd, srcImg, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                               VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                               VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                               VK_ACCESS_TRANSFER_READ_BIT, 0, 1);

                    cmdBarrier(cmd, capture.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                               VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                               VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_SHADER_READ_BIT,
                               VK_ACCESS_TRANSFER_WRITE_BIT, 0, capture.mipLevels);

                    VkImageCopy ic{};
                    ic.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                    ic.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                    ic.extent = {w, h, 1};
                    UiVK::CmdCopyImage(cmd, srcImg, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, capture.image,
                                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &ic);

                    cmdBarrier(cmd, srcImg, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT,
                               VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                               VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT, 0, 1);

                    if (needMips && capture.mipLevels > 1) {
                        cmdGenerateMips(cmd, capture.image, w, h, capture.mipLevels);
                        captureHasMips = true;
                    } else {
                        cmdBarrier(cmd, capture.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                   VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                                   VK_ACCESS_SHADER_READ_BIT, 0, capture.mipLevels);
                        captureHasMips = false;
                    }
                    capture.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                    captureValid = true;
                    captureFrame = frame;
                    captureSurface = activeSurface;
                    captureGen++;
                } else if (needMips && capture.mipLevels > 1) {
                    cmdBarrier(cmd, capture.image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                               VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_SHADER_READ_BIT,
                               VK_ACCESS_TRANSFER_WRITE_BIT, 0, capture.mipLevels);
                    cmdGenerateMips(cmd, capture.image, w, h, capture.mipLevels);
                    captureHasMips = true;
                }

                if (needKawase) {
                    VkPipeline downPipe = getPipeline(VK_FORMAT_B8G8R8A8_UNORM, kawasePass,
                                                      PrimPack::ShaderId::DualDown, PrimPack::BlendKind::Disabled);
                    VkPipeline upPipe = getPipeline(VK_FORMAT_B8G8R8A8_UNORM, kawasePass, PrimPack::ShaderId::DualUp,
                                                    PrimPack::BlendKind::Disabled);
                    if (downPipe != VK_NULL_HANDLE && upPipe != VK_NULL_HANDLE) {
                        VertexUniforms dummyV{};
                        uint32_t dummyVOff = 0;
                        if (allocUboSlice(&dummyV, sizeof(dummyV), dummyVOff)) {
                            auto runPass = [&](VkPipeline pipe, VkDescriptorSet srcDs, uint32_t srcW, uint32_t srcH,
                                               int dstIdx) {
                                DualBlurUniforms u{};
                                u.halfPixelOffset[0] = 0.5f / (float) std::max(1u, srcW);
                                u.halfPixelOffset[1] = 0.5f / (float) std::max(1u, srcH);
                                u.halfPixelOffset[2] = offset;
                                uint32_t fOff = 0;
                                if (!allocUboSlice(&u, sizeof(u), fOff)) {
                                    return;
                                }
                                VkRenderPassBeginInfo rpbi{};
                                rpbi.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
                                rpbi.renderPass = kawasePass;
                                rpbi.framebuffer = dual[dstIdx].fb;
                                rpbi.renderArea = {{0, 0}, {dual[dstIdx].width, dual[dstIdx].height}};
                                UiVK::CmdBeginRenderPass(cmd, &rpbi, VK_SUBPASS_CONTENTS_INLINE);

                                VkViewport vp{0.0f, 0.0f, (float) dual[dstIdx].width, (float) dual[dstIdx].height, 0.0f,
                                              1.0f};
                                VkRect2D sc{{0, 0}, {dual[dstIdx].width, dual[dstIdx].height}};
                                UiVK::CmdSetViewport(cmd, 0, 1, &vp);
                                UiVK::CmdSetScissor(cmd, 0, 1, &sc);
                                UiVK::CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
                                uint32_t dynOffs[2] = {dummyVOff, fOff};
                                UiVK::CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 0, 1,
                                                            &activeFrame->set0, 2, dynOffs);
                                UiVK::CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 1, 1,
                                                            &srcDs, 0, nullptr);
                                UiVK::CmdDraw(cmd, 6, 1, 0, 0);
                                UiVK::CmdEndRenderPass(cmd);
                            };

                            VkDescriptorSet srcDs = capture.descSet;
                            uint32_t srcW = capture.width;
                            uint32_t srcH = capture.height;
                            for (int i = 0; i < iterations; i++) {
                                runPass(downPipe, srcDs, srcW, srcH, i);
                                srcDs = dual[i].descSet;
                                srcW = dual[i].width;
                                srcH = dual[i].height;
                            }
                            for (int i = iterations - 2; i >= 0; i--) {
                                runPass(upPipe, dual[i + 1].descSet, dual[i + 1].width, dual[i + 1].height, i);
                            }
                            dualGen = captureGen;
                            dualIterations = iterations;
                            dualOffset = offset;
                        }
                    }
                }

                // Re-open main render pass with LOAD_OP_LOAD!
                VkRenderPassBeginInfo rpbi{};
                rpbi.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
                rpbi.renderPass = activeSurface->loadPass;
                rpbi.framebuffer = activeSurface->activeTargetFramebuffer();
                rpbi.renderArea = {{0, 0}, activeSurface->activeTargetExtent()};
                UiVK::CmdBeginRenderPass(cmd, &rpbi, VK_SUBPASS_CONTENTS_INLINE);

                VkViewport vp{0.0f, 0.0f, (float) fbW, (float) fbH, 0.0f, 1.0f};
                UiVK::CmdSetViewport(cmd, 0, 1, &vp);
                UiVK::CmdSetScissor(cmd, 0, 1, &mainScissor);
                return true;
            }

            bool drawCornerMask(int width, int height, float radius) {
                if (width <= 0 || height <= 0 || radius <= 0.0f) {
                    return true;
                }
                if (!shadersOk || activeSurface == nullptr || activeFrame == nullptr) {
                    return false;
                }
                VkPipeline pipe = getPipeline(activeSurface->swapFormat, activeSurface->clearPass,
                                              PrimPack::ShaderId::CornerMask, PrimPack::BlendKind::CornerMask);
                if (pipe == VK_NULL_HANDLE) {
                    return false;
                }
                float w = (float) width;
                float h = (float) height;
                float ortho[4];
                makeOrtho(ortho, 0.0f, w, 0.0f, h);

                VertexUniforms vcb{};
                PrimPack::setRect(vcb, ortho, 0.0f, 0.0f, w, h);
                CornerMaskUniforms fcb{};
                fcb.rectSizeRadius[0] = w;
                fcb.rectSizeRadius[1] = h;
                fcb.rectSizeRadius[2] = radius;
                uint32_t offV = 0, offF = 0;
                if (!allocUboSlice(&vcb, sizeof(vcb), offV) || !allocUboSlice(&fcb, sizeof(fcb), offF)) {
                    return false;
                }

                VkCommandBuffer cmd = activeFrame->cmdBuf;
                VkViewport vp{0.0f, 0.0f, w, h, 0.0f, 1.0f};
                UiVK::CmdSetViewport(cmd, 0, 1, &vp);
                UiVK::CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
                uint32_t dynOffs[2] = {offV, offF};
                UiVK::CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 0, 1,
                                            &activeFrame->set0, 2, dynOffs);

                int side = std::min({(int) std::ceil(radius) + 1, width, height});
                for (int corner = 0; corner < 4; corner++) {
                    VkRect2D sc{{(corner & 1) != 0 ? width - side : 0, (corner & 2) != 0 ? height - side : 0},
                                {(uint32_t) side, (uint32_t) side}};
                    UiVK::CmdSetScissor(cmd, 0, 1, &sc);
                    UiVK::CmdDraw(cmd, 6, 1, 0, 0);
                }
                return true;
            }

            // Device interface
            BackendId id() const override {
                return BackendId::Vulkan;
            }

            bool supportsCustomShaders() const override {
                return false;
            }

            bool supportsSubpixelText() const override {
                return imguiSubpixelVs != VK_NULL_HANDLE && imguiSubpixelPs != VK_NULL_HANDLE;
            }

            bool subpixelNeedsResetState() const override {
                return false;
            }

            bool paintBroken() const override {
                return !shadersOk;
            }

            std::unique_ptr<Surface> createSurface(const SurfaceCreateInfo& info) override {
                auto s = std::make_unique<VulkanSurface>(this);
                if (!s->init(info)) {
                    return nullptr;
                }
                return s;
            }

            uint32_t createTexture(const TextureDesc& desc, const unsigned char* rgba) override {
                if (device == VK_NULL_HANDLE || rgba == nullptr || desc.width <= 0 || desc.height <= 0) {
                    return 0;
                }
                MipLevel lvl{rgba, desc.width, desc.height};
                VkTex rec{};
                if (!uploadTextureInternal(&lvl, 1, desc.wrap, desc.generateMipmaps, rec)) {
                    return 0;
                }
                uint32_t handle = textures.insert(std::move(rec));
                if (handle == 0) {
                    freeVkTex(rec);
                }
                return handle;
            }

            uint32_t createTextureMipChain(const MipLevel* levels, size_t count, WrapMode wrapMode) override {
                if (device == VK_NULL_HANDLE || levels == nullptr || count == 0) {
                    return 0;
                }
                VkTex rec{};
                if (!uploadTextureInternal(levels, count, wrapMode, false, rec)) {
                    return 0;
                }
                uint32_t handle = textures.insert(std::move(rec));
                if (handle == 0) {
                    freeVkTex(rec);
                }
                return handle;
            }

            void destroyTexture(uint32_t handle) override {
                VkTex rec{};
                if (textures.erase(handle, &rec)) {
                    retiredTextures.push_back({rec, submitEpoch});
                }
            }

            ImTextureRef imTextureRef(uint32_t handle) const override {
                const VkTex* rec = textures.find(handle);
                if (rec == nullptr || rec->descSet == VK_NULL_HANDLE) {
                    return ImTextureRef(ImTextureID_Invalid);
                }
                return ImTextureRef((ImTextureID) (intptr_t) rec->descSet);
            }

            void executePrims(const ShaderUtil::Header& header, const ShaderUtil::Prim* prims, const float* extra,
                              const ImVec4& clipRect) override {
                if (!shadersOk || activeSurface == nullptr || activeFrame == nullptr) {
                    return;
                }
                int fbW = (int) (header.displaySizeX * header.fbScaleX);
                int fbH = (int) (header.displaySizeY * header.fbScaleY);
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

                VkViewport vp{0.0f, 0.0f, (float) fbW, (float) fbH, 0.0f, 1.0f};
                VkRect2D sc{{clipMinX, clipMinY}, {(uint32_t) (clipMaxX - clipMinX), (uint32_t) (clipMaxY - clipMinY)}};
                VkCommandBuffer cmd = activeFrame->cmdBuf;
                UiVK::CmdSetViewport(cmd, 0, 1, &vp);
                UiVK::CmdSetScissor(cmd, 0, 1, &sc);

                VkPipeline boundPipe = VK_NULL_HANDLE;
                VkDescriptorSet boundSet1 = VK_NULL_HANDLE;
                for (int i = 0; i < header.count; i++) {
                    const ShaderUtil::Prim& p = prims[i];
                    if (p.kind == ShaderUtil::KAWASE) {
                        int iterations = 1;
                        float offset = 1.0f;
                        PrimPack::kawaseParams(p.f[5], iterations, offset);
                        if (!captureAndBlur(header.frame, p.i[1] != 0, true, iterations, offset, fbW, fbH, sc)) {
                            continue;
                        }
                        boundPipe = VK_NULL_HANDLE;
                        boundSet1 = VK_NULL_HANDLE;
                        PrimPack::DrawPacket pkt = PrimPack::packBlurPrim(p, extra, ortho, (int) capture.width,
                                                                          (int) capture.height, true);
                        drawPacket(pkt, boundPipe, boundSet1, dual[0].descSet);
                        continue;
                    }
                    if (p.kind == ShaderUtil::BLUR) {
                        if (!captureAndBlur(header.frame, p.i[1] != 0, false, 1, 1.0f, fbW, fbH, sc)) {
                            continue;
                        }
                        boundPipe = VK_NULL_HANDLE;
                        boundSet1 = VK_NULL_HANDLE;
                        PrimPack::DrawPacket pkt = PrimPack::packBlurPrim(p, extra, ortho, (int) capture.width,
                                                                          (int) capture.height, false);
                        drawPacket(pkt, boundPipe, boundSet1, capture.descSet);
                        continue;
                    }
                    if (p.kind == ShaderUtil::CUSTOM) {
                        continue;
                    }
                    PrimPack::DrawPacket pkt = PrimPack::packSimplePrim(p, extra, ortho);
                    if (pkt.valid) {
                        drawPacket(pkt, boundPipe, boundSet1);
                    }
                }
            }

            void beginSubpixelText(const float rgb[3]) override {
                if (activeSurface == nullptr || activeFrame == nullptr) {
                    return;
                }
                VkPipeline pipe = getSubpixelPipeline(activeSurface->swapFormat, activeSurface->clearPass);
                if (pipe == VK_NULL_HANDLE) {
                    return;
                }
                VkCommandBuffer cmd = activeFrame->cmdBuf;
                UiVK::CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
                const float constants[4] = {rgb[0], rgb[1], rgb[2], 1.0f};
                UiVK::CmdSetBlendConstants(cmd, constants);
            }

            void endSubpixelText() override {
                if (activeFrame != nullptr) {
                    if (auto* rs = static_cast<ImGui_ImplVulkan_RenderState*>(
                                ImGui::GetPlatformIO().Renderer_RenderState);
                        rs != nullptr && rs->Pipeline != VK_NULL_HANDLE) {
                        UiVK::CmdBindPipeline(activeFrame->cmdBuf, VK_PIPELINE_BIND_POINT_GRAPHICS, rs->Pipeline);
                    }
                }
            }

            void invalidateCapture() override {
                captureValid = false;
                captureHasMips = false;
            }

            void shutdownShaders() override {
                releaseBlurResources();
            }

            void shutdown() override {
                if (device != VK_NULL_HANDLE) {
                    UiVK::DeviceWaitIdle(device);
                }
                releaseBlurResources();
                releaseUploadStaging();
                collectRetiredTextures(true);
                textures.forEach([this](VkTex& t) { freeVkTex(t); });
                textures.clear();
                freeVkTex(dummyTex);
                for (TexMemBlock& blk : texMemBlocks) {
                    if (blk.memory != VK_NULL_HANDLE) {
                        UiVK::FreeMemory(device, blk.memory, nullptr);
                    }
                }
                texMemBlocks.clear();

                for (auto& [k, p] : pipelines) {
                    if (p != VK_NULL_HANDLE) {
                        UiVK::DestroyPipeline(device, p, nullptr);
                    }
                }
                pipelines.clear();
                for (auto& [k, p] : subpixelPipelines) {
                    if (p != VK_NULL_HANDLE) {
                        UiVK::DestroyPipeline(device, p, nullptr);
                    }
                }
                subpixelPipelines.clear();

                auto dropMod = [this](VkShaderModule& m) {
                    if (m != VK_NULL_HANDLE) {
                        UiVK::DestroyShaderModule(device, m, nullptr);
                        m = VK_NULL_HANDLE;
                    }
                };
                dropMod(vsQuad);
                dropMod(vsPos);
                dropMod(vsRoundTex);
                dropMod(vsFullscreen);
                for (VkShaderModule& m : ps) {
                    dropMod(m);
                }
                dropMod(imguiSubpixelVs);
                dropMod(imguiSubpixelPs);

                if (kawasePass != VK_NULL_HANDLE) {
                    UiVK::DestroyRenderPass(device, kawasePass, nullptr);
                    kawasePass = VK_NULL_HANDLE;
                }
                if (transferFence != VK_NULL_HANDLE) {
                    UiVK::DestroyFence(device, transferFence, nullptr);
                    transferFence = VK_NULL_HANDLE;
                }
                if (transferPool != VK_NULL_HANDLE) {
                    UiVK::DestroyCommandPool(device, transferPool, nullptr);
                    transferPool = VK_NULL_HANDLE;
                }
                if (smpClamp != VK_NULL_HANDLE) {
                    UiVK::DestroySampler(device, smpClamp, nullptr);
                    smpClamp = VK_NULL_HANDLE;
                }
                if (smpRepeat != VK_NULL_HANDLE) {
                    UiVK::DestroySampler(device, smpRepeat, nullptr);
                    smpRepeat = VK_NULL_HANDLE;
                }
                if (pipelineLayout != VK_NULL_HANDLE) {
                    UiVK::DestroyPipelineLayout(device, pipelineLayout, nullptr);
                    pipelineLayout = VK_NULL_HANDLE;
                }
                if (subpixelLayout != VK_NULL_HANDLE) {
                    UiVK::DestroyPipelineLayout(device, subpixelLayout, nullptr);
                    subpixelLayout = VK_NULL_HANDLE;
                }
                if (set0Layout != VK_NULL_HANDLE) {
                    UiVK::DestroyDescriptorSetLayout(device, set0Layout, nullptr);
                    set0Layout = VK_NULL_HANDLE;
                }
                if (set1Layout != VK_NULL_HANDLE) {
                    UiVK::DestroyDescriptorSetLayout(device, set1Layout, nullptr);
                    set1Layout = VK_NULL_HANDLE;
                }
                if (descPool != VK_NULL_HANDLE) {
                    UiVK::DestroyDescriptorPool(device, descPool, nullptr);
                    descPool = VK_NULL_HANDLE;
                }
                if (device != VK_NULL_HANDLE) {
                    UiVK::DestroyDevice(device, nullptr);
                    device = VK_NULL_HANDLE;
                }
                if (instance != VK_NULL_HANDLE) {
                    UiVK::DestroyInstance(instance, nullptr);
                    instance = VK_NULL_HANDLE;
                }
                physDevice = VK_NULL_HANDLE;
                queue = VK_NULL_HANDLE;
                shadersOk = false;
                UiVK::unload();
            }
        };

        // ====================================================================
        // VulkanSurface methods
        // ====================================================================

        VulkanSurface::~VulkanSurface() {
            if (imguiReady) {
                shutdownImGui();
            }
            if (dev != nullptr && dev->device != VK_NULL_HANDLE) {
                UiVK::DeviceWaitIdle(dev->device);
            }
            if (dev != nullptr && dev->captureSurface == this) {
                dev->captureValid = false;
                dev->captureHasMips = false;
                dev->captureSurface = nullptr;
            }
            releaseResizeCapture();
            destroyFrameResources();
            destroySwapchain();
            destroyRenderPasses();
            if (vkSurface != VK_NULL_HANDLE && dev != nullptr && dev->instance != VK_NULL_HANDLE) {
                UiVK::DestroySurfaceKHR(dev->instance, vkSurface, nullptr);
                vkSurface = VK_NULL_HANDLE;
            }
        }

        bool VulkanSurface::init(const SurfaceCreateInfo& info) {
            nativeWindow = info.nativeWindow;
            if (nativeWindow == nullptr || dev == nullptr || dev->device == VK_NULL_HANDLE) {
                return false;
            }
            pendingW = std::max(1, info.width);
            pendingH = std::max(1, info.height);
            transparent = info.transparent;
            vsync = info.vsync;

#if defined(_WIN32)
            VkWin32SurfaceCreateInfoKHR sci{};
            sci.sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
            sci.hinstance = GetModuleHandleW(nullptr);
            sci.hwnd = (HWND) nativeWindow;
            if (UiVK::CreateWin32SurfaceKHR(dev->instance, &sci, nullptr, &vkSurface) != VK_SUCCESS) {
                return false;
            }
#else
            if (!SDL_Vulkan_CreateSurface((SDL_Window*) nativeWindow, dev->instance, nullptr, &vkSurface)) {
                return false;
            }
#endif
            VkBool32 supported = VK_FALSE;
            if (UiVK::GetPhysicalDeviceSurfaceSupportKHR(dev->physDevice, dev->queueFamily, vkSurface, &supported) !=
                        VK_SUCCESS ||
                supported == VK_FALSE) {
                return false;
            }

            // Pick preferred UNORM format (non-sRGB, matching ImGui linear-blended 8-bit colors)
            uint32_t fmtCount = 0;
            UiVK::GetPhysicalDeviceSurfaceFormatsKHR(dev->physDevice, vkSurface, &fmtCount, nullptr);
            if (fmtCount == 0) {
                return false;
            }
            std::vector<VkSurfaceFormatKHR> fmts(fmtCount);
            UiVK::GetPhysicalDeviceSurfaceFormatsKHR(dev->physDevice, vkSurface, &fmtCount, fmts.data());
            swapFormat = fmts[0].format;
            for (const auto& f : fmts) {
                if (f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM) {
                    swapFormat = f.format;
                    break;
                }
            }

            if (!createRenderPasses() || !createSwapchain() || !createFrameResources()) {
                return false;
            }
            return true;
        }

        bool VulkanSurface::createRenderPasses() {
            auto makePass = [this](VkAttachmentLoadOp loadOp, VkImageLayout initialLayout, VkRenderPass* out) {
                VkAttachmentDescription att{};
                att.format = swapFormat;
                att.samples = VK_SAMPLE_COUNT_1_BIT;
                att.loadOp = loadOp;
                att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                att.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
                att.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
                att.initialLayout = initialLayout;
                att.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

                VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
                VkSubpassDescription sub{};
                sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
                sub.colorAttachmentCount = 1;
                sub.pColorAttachments = &ref;

                VkSubpassDependency dep{};
                dep.srcSubpass = VK_SUBPASS_EXTERNAL;
                dep.dstSubpass = 0;
                dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT;
                dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
                dep.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_READ_BIT;
                dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT;

                VkRenderPassCreateInfo rpci{};
                rpci.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
                rpci.attachmentCount = 1;
                rpci.pAttachments = &att;
                rpci.subpassCount = 1;
                rpci.pSubpasses = &sub;
                rpci.dependencyCount = 1;
                rpci.pDependencies = &dep;
                return UiVK::CreateRenderPass(dev->device, &rpci, nullptr, out) == VK_SUCCESS;
            };
            return makePass(VK_ATTACHMENT_LOAD_OP_CLEAR, VK_IMAGE_LAYOUT_UNDEFINED, &clearPass) &&
                    makePass(VK_ATTACHMENT_LOAD_OP_LOAD, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, &loadPass);
        }

        void VulkanSurface::destroyRenderPasses() {
            if (dev == nullptr || dev->device == VK_NULL_HANDLE) {
                return;
            }
            if (clearPass != VK_NULL_HANDLE) {
                UiVK::DestroyRenderPass(dev->device, clearPass, nullptr);
                clearPass = VK_NULL_HANDLE;
            }
            if (loadPass != VK_NULL_HANDLE) {
                UiVK::DestroyRenderPass(dev->device, loadPass, nullptr);
                loadPass = VK_NULL_HANDLE;
            }
        }

        bool VulkanSurface::createSwapchain() {
            VkSurfaceCapabilitiesKHR caps{};
            if (UiVK::GetPhysicalDeviceSurfaceCapabilitiesKHR(dev->physDevice, vkSurface, &caps) != VK_SUCCESS) {
                return false;
            }
            uint32_t w = (uint32_t) std::max(1, pendingW);
            uint32_t h = (uint32_t) std::max(1, pendingH);
            if (caps.currentExtent.width != UINT32_MAX && caps.currentExtent.width > 0 &&
                caps.currentExtent.height > 0) {
                w = caps.currentExtent.width;
                h = caps.currentExtent.height;
            } else {
                w = std::clamp(w, caps.minImageExtent.width, caps.maxImageExtent.width);
                h = std::clamp(h, caps.minImageExtent.height, caps.maxImageExtent.height);
            }
            if (w == 0 || h == 0) {
                return false;
            }

            uint32_t imgCount = std::max(2u, caps.minImageCount);
            if (caps.maxImageCount > 0 && imgCount > caps.maxImageCount) {
                imgCount = caps.maxImageCount;
            }

            if (transparent && (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR) != 0) {
                compositeAlpha = VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR;
                alphaSupported = true;
            } else if (transparent &&
                       (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR) != 0) {
                compositeAlpha = VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR;
                alphaSupported = true;
            } else if ((caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) != 0) {
                compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
                alphaSupported = false;
            } else {
                compositeAlpha = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
                alphaSupported = false;
            }

            swapTransferSrc = (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0;
            VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
            if (swapTransferSrc) {
                usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
            } else if ((caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT) != 0) {
                usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
            }

            VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
            if (!vsync) {
                uint32_t pmCount = 0;
                UiVK::GetPhysicalDeviceSurfacePresentModesKHR(dev->physDevice, vkSurface, &pmCount, nullptr);
                std::vector<VkPresentModeKHR> pms(pmCount);
                UiVK::GetPhysicalDeviceSurfacePresentModesKHR(dev->physDevice, vkSurface, &pmCount, pms.data());
                for (VkPresentModeKHR pm : pms) {
                    if (pm == VK_PRESENT_MODE_IMMEDIATE_KHR || pm == VK_PRESENT_MODE_MAILBOX_KHR) {
                        presentMode = pm;
                        if (pm == VK_PRESENT_MODE_IMMEDIATE_KHR) {
                            break;
                        }
                    }
                }
            }

            VkSwapchainCreateInfoKHR sci{};
            sci.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
            sci.surface = vkSurface;
            sci.minImageCount = imgCount;
            sci.imageFormat = swapFormat;
            sci.imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
            sci.imageExtent = {w, h};
            sci.imageArrayLayers = 1;
            sci.imageUsage = usage;
            sci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
            sci.preTransform = (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) != 0
                    ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR
                    : caps.currentTransform;
            sci.compositeAlpha = compositeAlpha;
            sci.presentMode = presentMode;
            sci.clipped = VK_TRUE;
            sci.oldSwapchain = swapchain;

            VkSwapchainKHR newSc = VK_NULL_HANDLE;
            if (UiVK::CreateSwapchainKHR(dev->device, &sci, nullptr, &newSc) != VK_SUCCESS) {
                return false;
            }
            if (swapchain != VK_NULL_HANDLE) {
                destroySwapchain();
            }
            swapchain = newSc;
            swapExtent = {w, h};

            uint32_t actualCount = 0;
            UiVK::GetSwapchainImagesKHR(dev->device, swapchain, &actualCount, nullptr);
            swapImages.resize(actualCount);
            UiVK::GetSwapchainImagesKHR(dev->device, swapchain, &actualCount, swapImages.data());

            swapViews.resize(actualCount, VK_NULL_HANDLE);
            swapFramebuffers.resize(actualCount, VK_NULL_HANDLE);
            renderFinishedSems.resize(actualCount, VK_NULL_HANDLE);

            for (uint32_t i = 0; i < actualCount; i++) {
                VkImageViewCreateInfo ivci{};
                ivci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
                ivci.image = swapImages[i];
                ivci.viewType = VK_IMAGE_VIEW_TYPE_2D;
                ivci.format = swapFormat;
                ivci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                if (UiVK::CreateImageView(dev->device, &ivci, nullptr, &swapViews[i]) != VK_SUCCESS) {
                    return false;
                }
                VkFramebufferCreateInfo fbci{};
                fbci.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
                fbci.renderPass = clearPass;
                fbci.attachmentCount = 1;
                fbci.pAttachments = &swapViews[i];
                fbci.width = w;
                fbci.height = h;
                fbci.layers = 1;
                if (UiVK::CreateFramebuffer(dev->device, &fbci, nullptr, &swapFramebuffers[i]) != VK_SUCCESS) {
                    return false;
                }
                VkSemaphoreCreateInfo smci{};
                smci.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
                if (UiVK::CreateSemaphore(dev->device, &smci, nullptr, &renderFinishedSems[i]) != VK_SUCCESS) {
                    return false;
                }
            }

            if (!swapTransferSrc) {
                if (!dev->createImageTarget(offscreen, w, h, swapFormat, 1,
                                            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                                            clearPass, false)) {
                    return false;
                }
            }

            swapchainDirty = false;
            return true;
        }

        void VulkanSurface::destroySwapchain() {
            if (dev == nullptr || dev->device == VK_NULL_HANDLE) {
                return;
            }
            dev->destroyImageTarget(offscreen);
            for (VkSemaphore s : renderFinishedSems) {
                if (s != VK_NULL_HANDLE) {
                    UiVK::DestroySemaphore(dev->device, s, nullptr);
                }
            }
            renderFinishedSems.clear();
            for (VkFramebuffer fb : swapFramebuffers) {
                if (fb != VK_NULL_HANDLE) {
                    UiVK::DestroyFramebuffer(dev->device, fb, nullptr);
                }
            }
            swapFramebuffers.clear();
            for (VkImageView v : swapViews) {
                if (v != VK_NULL_HANDLE) {
                    UiVK::DestroyImageView(dev->device, v, nullptr);
                }
            }
            swapViews.clear();
            swapImages.clear();
            if (swapchain != VK_NULL_HANDLE) {
                UiVK::DestroySwapchainKHR(dev->device, swapchain, nullptr);
                swapchain = VK_NULL_HANDLE;
            }
        }

        bool VulkanSurface::createFrameResources() {
            for (uint32_t i = 0; i < MAX_FRAMES; i++) {
                FrameData& fd = frames[i];
                VkCommandPoolCreateInfo cpci{};
                cpci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
                cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
                cpci.queueFamilyIndex = dev->queueFamily;
                if (UiVK::CreateCommandPool(dev->device, &cpci, nullptr, &fd.cmdPool) != VK_SUCCESS) {
                    return false;
                }
                VkCommandBufferAllocateInfo cbai{};
                cbai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
                cbai.commandPool = fd.cmdPool;
                cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
                cbai.commandBufferCount = 1;
                if (UiVK::AllocateCommandBuffers(dev->device, &cbai, &fd.cmdBuf) != VK_SUCCESS) {
                    return false;
                }
                VkSemaphoreCreateInfo sci{};
                sci.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
                if (UiVK::CreateSemaphore(dev->device, &sci, nullptr, &fd.imageAvailable) != VK_SUCCESS) {
                    return false;
                }
                VkFenceCreateInfo fci{};
                fci.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
                fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
                if (UiVK::CreateFence(dev->device, &fci, nullptr, &fd.inFlight) != VK_SUCCESS) {
                    return false;
                }

                // Dynamic UBO ring buffer
                VkBufferCreateInfo bci{};
                bci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
                bci.size = UBO_RING_BYTES;
                bci.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
                bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
                if (UiVK::CreateBuffer(dev->device, &bci, nullptr, &fd.uboBuf) != VK_SUCCESS) {
                    return false;
                }
                VkMemoryRequirements req{};
                UiVK::GetBufferMemoryRequirements(dev->device, fd.uboBuf, &req);
                uint32_t memIdx = dev->findMemoryType(
                        req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
                if (memIdx == UINT32_MAX) {
                    return false;
                }
                VkMemoryAllocateInfo mai{};
                mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
                mai.allocationSize = req.size;
                mai.memoryTypeIndex = memIdx;
                if (UiVK::AllocateMemory(dev->device, &mai, nullptr, &fd.uboMem) != VK_SUCCESS ||
                    UiVK::BindBufferMemory(dev->device, fd.uboBuf, fd.uboMem, 0) != VK_SUCCESS) {
                    return false;
                }
                void* mapped = nullptr;
                if (UiVK::MapMemory(dev->device, fd.uboMem, 0, UBO_RING_BYTES, 0, &mapped) != VK_SUCCESS) {
                    return false;
                }
                fd.uboMapped = static_cast<unsigned char*>(mapped);

                VkDescriptorSetAllocateInfo dsai{};
                dsai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
                dsai.descriptorPool = dev->descPool;
                dsai.descriptorSetCount = 1;
                dsai.pSetLayouts = &dev->set0Layout;
                if (UiVK::AllocateDescriptorSets(dev->device, &dsai, &fd.set0) != VK_SUCCESS) {
                    return false;
                }

                VkDescriptorBufferInfo dbi[2]{};
                dbi[0] = {fd.uboBuf, 0, sizeof(VertexUniforms)};
                dbi[1] = {fd.uboBuf, 0, MAX_FRAG_UNIFORM_BYTES};
                VkWriteDescriptorSet writes[2]{};
                for (int b = 0; b < 2; b++) {
                    writes[b].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                    writes[b].dstSet = fd.set0;
                    writes[b].dstBinding = (uint32_t) b;
                    writes[b].descriptorCount = 1;
                    writes[b].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
                    writes[b].pBufferInfo = &dbi[b];
                }
                UiVK::UpdateDescriptorSets(dev->device, 2, writes, 0, nullptr);
            }
            return true;
        }

        void VulkanSurface::destroyFrameResources() {
            if (dev == nullptr || dev->device == VK_NULL_HANDLE) {
                return;
            }
            for (uint32_t i = 0; i < MAX_FRAMES; i++) {
                FrameData& fd = frames[i];
                if (fd.set0 != VK_NULL_HANDLE && dev->descPool != VK_NULL_HANDLE) {
                    UiVK::FreeDescriptorSets(dev->device, dev->descPool, 1, &fd.set0);
                }
                if (fd.uboMapped != nullptr && fd.uboMem != VK_NULL_HANDLE) {
                    UiVK::UnmapMemory(dev->device, fd.uboMem);
                }
                if (fd.uboBuf != VK_NULL_HANDLE) {
                    UiVK::DestroyBuffer(dev->device, fd.uboBuf, nullptr);
                }
                if (fd.uboMem != VK_NULL_HANDLE) {
                    UiVK::FreeMemory(dev->device, fd.uboMem, nullptr);
                }
                if (fd.inFlight != VK_NULL_HANDLE) {
                    UiVK::DestroyFence(dev->device, fd.inFlight, nullptr);
                }
                if (fd.imageAvailable != VK_NULL_HANDLE) {
                    UiVK::DestroySemaphore(dev->device, fd.imageAvailable, nullptr);
                }
                if (fd.cmdPool != VK_NULL_HANDLE) {
                    UiVK::DestroyCommandPool(dev->device, fd.cmdPool, nullptr);
                }
                fd = FrameData{};
            }
        }

        bool VulkanSurface::ensureSwapchainReady() {
            if (pendingW <= 0 || pendingH <= 0) {
                return false;
            }
            if (!swapchainDirty && swapchain != VK_NULL_HANDLE && (int) swapExtent.width == pendingW &&
                (int) swapExtent.height == pendingH) {
                return true;
            }
            UiVK::DeviceWaitIdle(dev->device);
            if (dev->captureSurface == this) {
                dev->captureValid = false;
                dev->captureHasMips = false;
            }
            if (!createSwapchain()) {
                return false;
            }
            if (imguiReady) {
                ImGui_ImplVulkan_SetMinImageCount(std::max<uint32_t>(2u, (uint32_t) swapImages.size()));
            }
            return true;
        }

        void VulkanSurface::resize(int width, int height) {
            if (width > 0 && height > 0 && (width != pendingW || height != pendingH)) {
                pendingW = width;
                pendingH = height;
                swapchainDirty = true;
            }
        }

        void VulkanSurface::setVsync(bool enabled) {
            if (vsync != enabled) {
                vsync = enabled;
                swapchainDirty = true;
            }
        }

        bool VulkanSurface::supportsAlphaComposition() const {
            return alphaSupported;
        }

        bool VulkanSurface::initImGui() {
            if (dev == nullptr || dev->device == VK_NULL_HANDLE || clearPass == VK_NULL_HANDLE) {
                return false;
            }
#if defined(_WIN32)
            ImGui_ImplWin32_Init(nativeWindow);
#else
            ImGui_ImplSDL3_InitForVulkan((SDL_Window*) nativeWindow);
#endif
            ImGui_ImplVulkan_InitInfo initInfo{};
            initInfo.ApiVersion = VK_API_VERSION_1_0;
            initInfo.Instance = dev->instance;
            initInfo.PhysicalDevice = dev->physDevice;
            initInfo.Device = dev->device;
            initInfo.QueueFamily = dev->queueFamily;
            initInfo.Queue = dev->queue;
            initInfo.DescriptorPool = dev->descPool;
            initInfo.MinImageCount = std::max<uint32_t>(2u, (uint32_t) swapImages.size());
            initInfo.ImageCount = std::max<uint32_t>(2u, (uint32_t) swapImages.size());
            initInfo.MinAllocationSize = 64u * 1024u;
            initInfo.PipelineInfoMain.RenderPass = clearPass;
            initInfo.PipelineInfoMain.Subpass = 0;
            initInfo.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
            if (!ImGui_ImplVulkan_Init(&initInfo)) {
#if defined(_WIN32)
                ImGui_ImplWin32_Shutdown();
#else
                ImGui_ImplSDL3_Shutdown();
#endif
                return false;
            }
            imguiReady = true;
            return true;
        }

        void VulkanSurface::newImGuiFrame() {
            ImGui_ImplVulkan_NewFrame();
#if defined(_WIN32)
            ImGui_ImplWin32_NewFrame();
#else
            ImGui_ImplSDL3_NewFrame();
#endif
        }

        void VulkanSurface::shutdownImGui() {
            if (!imguiReady) {
                return;
            }
            if (dev != nullptr && dev->device != VK_NULL_HANDLE) {
                UiVK::DeviceWaitIdle(dev->device);
            }
            ImGui_ImplVulkan_Shutdown();
#if defined(_WIN32)
            ImGui_ImplWin32_Shutdown();
#else
            ImGui_ImplSDL3_Shutdown();
#endif
            imguiReady = false;
        }

        bool VulkanSurface::renderFrame(const FrameClear& clear, ImDrawData* drawData, int cornerRadiusPx) {
            frameAcquired = false;
            if (dev == nullptr || dev->device == VK_NULL_HANDLE) {
                return false;
            }
            FrameData& fd = frames[frameIdx];
            UiVK::WaitForFences(dev->device, 1, &fd.inFlight, VK_TRUE, UINT64_MAX);
            dev->collectRetiredTextures(false);

            if (capturingResize) {
                if (resizeTarget.image == VK_NULL_HANDLE || resizeTarget.fb == VK_NULL_HANDLE ||
                    resizeReadBuf == VK_NULL_HANDLE || resizeCaptureW == 0 || resizeCaptureH == 0) {
                    return false;
                }
                if (drawData != nullptr && drawData->Textures != nullptr) {
                    for (ImTextureData* tex : *drawData->Textures) {
                        if (tex->Status != ImTextureStatus_OK) {
                            ImGui_ImplVulkan_UpdateTexture(tex);
                        }
                    }
                }
                UiVK::ResetFences(dev->device, 1, &fd.inFlight);
                UiVK::ResetCommandPool(dev->device, fd.cmdPool, 0);
                fd.uboOffset = 0;

                VkCommandBufferBeginInfo cbi{};
                cbi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
                cbi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
                UiVK::BeginCommandBuffer(fd.cmdBuf, &cbi);

                VkClearValue clearVal{};
                clearVal.color.float32[0] = clear.r;
                clearVal.color.float32[1] = clear.g;
                clearVal.color.float32[2] = clear.b;
                clearVal.color.float32[3] = clear.a;

                VkRenderPassBeginInfo rpbi{};
                rpbi.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
                rpbi.renderPass = clearPass;
                rpbi.framebuffer = resizeTarget.fb;
                rpbi.renderArea = {{0, 0}, {resizeCaptureW, resizeCaptureH}};
                rpbi.clearValueCount = 1;
                rpbi.pClearValues = &clearVal;
                UiVK::CmdBeginRenderPass(fd.cmdBuf, &rpbi, VK_SUBPASS_CONTENTS_INLINE);

                dev->activeSurface = this;
                dev->activeFrame = &fd;
                if (drawData != nullptr) {
                    ImGui_ImplVulkan_RenderDrawData(drawData, fd.cmdBuf);
                }
                dev->activeFrame = nullptr;
                dev->activeSurface = nullptr;
                UiVK::CmdEndRenderPass(fd.cmdBuf);

                VulkanDevice::cmdBarrier(fd.cmdBuf, resizeTarget.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                         VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                         VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                         VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, 0, 1);

                VkBufferImageCopy bic{};
                bic.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                bic.imageExtent = {resizeCaptureW, resizeCaptureH, 1};
                UiVK::CmdCopyImageToBuffer(fd.cmdBuf, resizeTarget.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                           resizeReadBuf, 1, &bic);

                UiVK::EndCommandBuffer(fd.cmdBuf);

                VkSubmitInfo si{};
                si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
                si.commandBufferCount = 1;
                si.pCommandBuffers = &fd.cmdBuf;
                if (UiVK::QueueSubmit(dev->queue, 1, &si, fd.inFlight) != VK_SUCCESS) {
                    return false;
                }
                UiVK::WaitForFences(dev->device, 1, &fd.inFlight, VK_TRUE, UINT64_MAX);
                dev->submitEpoch++;
                return true;
            }

            if (!ensureSwapchainReady()) {
                return false;
            }

            VkResult acq = UiVK::AcquireNextImageKHR(dev->device, swapchain, UINT64_MAX, fd.imageAvailable,
                                                     VK_NULL_HANDLE, &acquiredImageIdx);
            if (acq == VK_ERROR_OUT_OF_DATE_KHR) {
                swapchainDirty = true;
                if (!ensureSwapchainReady()) {
                    return false;
                }
                acq = UiVK::AcquireNextImageKHR(dev->device, swapchain, UINT64_MAX, fd.imageAvailable, VK_NULL_HANDLE,
                                                &acquiredImageIdx);
            }
            if (acq != VK_SUCCESS && acq != VK_SUBOPTIMAL_KHR) {
                return false;
            }
            if (acq == VK_SUBOPTIMAL_KHR) {
                swapchainDirty = true;
            }

            // Update ImGui font atlas textures BEFORE starting the render pass!
            if (drawData != nullptr && drawData->Textures != nullptr) {
                for (ImTextureData* tex : *drawData->Textures) {
                    if (tex->Status != ImTextureStatus_OK) {
                        ImGui_ImplVulkan_UpdateTexture(tex);
                    }
                }
            }

            UiVK::ResetFences(dev->device, 1, &fd.inFlight);
            UiVK::ResetCommandPool(dev->device, fd.cmdPool, 0);
            fd.uboOffset = 0;

            VkCommandBufferBeginInfo cbi{};
            cbi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
            cbi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
            UiVK::BeginCommandBuffer(fd.cmdBuf, &cbi);

            VkClearValue clearVal{};
            clearVal.color.float32[0] = clear.r;
            clearVal.color.float32[1] = clear.g;
            clearVal.color.float32[2] = clear.b;
            clearVal.color.float32[3] = clear.a;

            VkRenderPassBeginInfo rpbi{};
            rpbi.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
            rpbi.renderPass = clearPass;
            rpbi.framebuffer = activeTargetFramebuffer();
            rpbi.renderArea = {{0, 0}, swapExtent};
            rpbi.clearValueCount = 1;
            rpbi.pClearValues = &clearVal;
            UiVK::CmdBeginRenderPass(fd.cmdBuf, &rpbi, VK_SUBPASS_CONTENTS_INLINE);

            dev->activeSurface = this;
            dev->activeFrame = &fd;
            if (drawData != nullptr) {
                ImGui_ImplVulkan_RenderDrawData(drawData, fd.cmdBuf);
            }
            if (cornerRadiusPx > 0) {
                dev->drawCornerMask((int) swapExtent.width, (int) swapExtent.height, (float) cornerRadiusPx);
            }
            dev->activeFrame = nullptr;
            dev->activeSurface = nullptr;

            UiVK::CmdEndRenderPass(fd.cmdBuf);

            VkImage presentImg = swapImages[acquiredImageIdx];
            if (!swapTransferSrc) {
                VulkanDevice::cmdBarrier(fd.cmdBuf, offscreen.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                         VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                         VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                         VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, 0, 1);
                VulkanDevice::cmdBarrier(fd.cmdBuf, presentImg, VK_IMAGE_LAYOUT_UNDEFINED,
                                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, VK_ACCESS_TRANSFER_WRITE_BIT, 0, 1);
                VkImageCopy ic{};
                ic.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                ic.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                ic.extent = {swapExtent.width, swapExtent.height, 1};
                UiVK::CmdCopyImage(fd.cmdBuf, offscreen.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, presentImg,
                                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &ic);
                VulkanDevice::cmdBarrier(fd.cmdBuf, presentImg, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                         VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                         VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, 0, 0, 1);
            } else {
                VulkanDevice::cmdBarrier(fd.cmdBuf, presentImg, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                         VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                         VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, 0,
                                         0, 1);
            }

            UiVK::EndCommandBuffer(fd.cmdBuf);

            VkPipelineStageFlags waitStage = swapTransferSrc ? VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT
                                                             : VK_PIPELINE_STAGE_TRANSFER_BIT;
            VkSemaphore signalSem = renderFinishedSems[acquiredImageIdx];
            VkSubmitInfo si{};
            si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
            si.waitSemaphoreCount = 1;
            si.pWaitSemaphores = &fd.imageAvailable;
            si.pWaitDstStageMask = &waitStage;
            si.commandBufferCount = 1;
            si.pCommandBuffers = &fd.cmdBuf;
            si.signalSemaphoreCount = 1;
            si.pSignalSemaphores = &signalSem;
            if (UiVK::QueueSubmit(dev->queue, 1, &si, fd.inFlight) != VK_SUCCESS) {
                return false;
            }
            dev->submitEpoch++;
            frameAcquired = true;
            return true;
        }

        bool VulkanSurface::cutCorners(int width, int height, float radius) {
            return dev != nullptr && dev->drawCornerMask(width, height, radius);
        }

        void VulkanSurface::present() {
            if (!frameAcquired || swapchain == VK_NULL_HANDLE) {
                return;
            }
            VkSemaphore waitSem = renderFinishedSems[acquiredImageIdx];
            VkPresentInfoKHR pi{};
            pi.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
            pi.waitSemaphoreCount = 1;
            pi.pWaitSemaphores = &waitSem;
            pi.swapchainCount = 1;
            pi.pSwapchains = &swapchain;
            pi.pImageIndices = &acquiredImageIdx;
            VkResult res = UiVK::QueuePresentKHR(dev->queue, &pi);
            if (res == VK_ERROR_OUT_OF_DATE_KHR || res == VK_SUBOPTIMAL_KHR) {
                swapchainDirty = true;
            }
            frameAcquired = false;
            frameIdx = (frameIdx + 1u) % MAX_FRAMES;
        }

        bool VulkanSurface::supportsResizeCapture() const {
#if defined(_WIN32)
            return true;
#else
            return false;
#endif
        }

        bool VulkanSurface::beginResizeCapture(int width, int height) {
            if (dev == nullptr || dev->device == VK_NULL_HANDLE || clearPass == VK_NULL_HANDLE || width <= 0 ||
                height <= 0) {
                return false;
            }
            uint32_t w = (uint32_t) width;
            uint32_t h = (uint32_t) height;
            if (resizeTarget.image == VK_NULL_HANDLE || resizeTarget.fb == VK_NULL_HANDLE || w > resizeTarget.width ||
                h > resizeTarget.height || resizeTarget.format != swapFormat) {
                uint32_t allocW = (std::max(w, resizeTarget.width) + 255u) / 256u * 256u;
                uint32_t allocH = (std::max(h, resizeTarget.height) + 255u) / 256u * 256u;
                VkDeviceSize needBytes = (VkDeviceSize) allocW * (VkDeviceSize) allocH * 4u;
                releaseResizeCapture();
                if (!dev->createImageTarget(resizeTarget, allocW, allocH, swapFormat, 1,
                                            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                                            clearPass, false)) {
                    releaseResizeCapture();
                    return false;
                }
                VkBufferCreateInfo bci{};
                bci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
                bci.size = needBytes;
                bci.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
                bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
                if (UiVK::CreateBuffer(dev->device, &bci, nullptr, &resizeReadBuf) != VK_SUCCESS) {
                    releaseResizeCapture();
                    return false;
                }
                VkMemoryRequirements req{};
                UiVK::GetBufferMemoryRequirements(dev->device, resizeReadBuf, &req);
                uint32_t memIdx = dev->findMemoryType(
                        req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
                if (memIdx == UINT32_MAX) {
                    releaseResizeCapture();
                    return false;
                }
                VkMemoryAllocateInfo mai{};
                mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
                mai.allocationSize = req.size;
                mai.memoryTypeIndex = memIdx;
                void* mapped = nullptr;
                if (UiVK::AllocateMemory(dev->device, &mai, nullptr, &resizeReadMem) != VK_SUCCESS ||
                    UiVK::BindBufferMemory(dev->device, resizeReadBuf, resizeReadMem, 0) != VK_SUCCESS ||
                    UiVK::MapMemory(dev->device, resizeReadMem, 0, needBytes, 0, &mapped) != VK_SUCCESS) {
                    releaseResizeCapture();
                    return false;
                }
                resizeReadMapped = static_cast<unsigned char*>(mapped);
                resizeReadBytes = needBytes;
            }
            resizeCaptureW = w;
            resizeCaptureH = h;
            capturingResize = true;
            return true;
        }

        bool VulkanSurface::readResizeCaptureBgra(void* dstBgra, int dstStridePixels, int width, int height,
                                                  bool& outTopDown) {
            outTopDown = true;
            if (resizeReadMapped == nullptr || dstBgra == nullptr || width <= 0 || height <= 0 ||
                (uint32_t) width != resizeCaptureW || (uint32_t) height != resizeCaptureH ||
                dstStridePixels < width) {
                return false;
            }
            size_t need = (size_t) width * (size_t) height * 4u;
            if (need > (size_t) resizeReadBytes) {
                return false;
            }
            const unsigned char* src = resizeReadMapped;
            auto* dst = static_cast<unsigned char*>(dstBgra);
            size_t srcPitch = (size_t) width * 4u;
            size_t dstPitch = (size_t) dstStridePixels * 4u;
            bool swapRB = (swapFormat == VK_FORMAT_R8G8B8A8_UNORM || swapFormat == VK_FORMAT_R8G8B8A8_SRGB);
            for (int y = 0; y < height; y++) {
                const unsigned char* sRow = src + (size_t) y * srcPitch;
                unsigned char* dRow = dst + (size_t) y * dstPitch;
                if (!swapRB) {
                    std::memcpy(dRow, sRow, srcPitch);
                } else {
                    for (int x = 0; x < width; x++) {
                        dRow[x * 4 + 0] = sRow[x * 4 + 2];
                        dRow[x * 4 + 1] = sRow[x * 4 + 1];
                        dRow[x * 4 + 2] = sRow[x * 4 + 0];
                        dRow[x * 4 + 3] = sRow[x * 4 + 3];
                    }
                }
            }
            return true;
        }

        void VulkanSurface::endResizeCapture() {
            capturingResize = false;
        }

        void VulkanSurface::releaseResizeCapture() {
            capturingResize = false;
            if (dev != nullptr && dev->device != VK_NULL_HANDLE) {
                if (resizeTarget.image != VK_NULL_HANDLE || resizeReadBuf != VK_NULL_HANDLE) {
                    UiVK::DeviceWaitIdle(dev->device);
                }
                if (dev->captureSurface == this) {
                    dev->captureValid = false;
                    dev->captureHasMips = false;
                }
                dev->destroyImageTarget(resizeTarget);
                if (resizeReadMapped != nullptr && resizeReadMem != VK_NULL_HANDLE) {
                    UiVK::UnmapMemory(dev->device, resizeReadMem);
                }
                if (resizeReadBuf != VK_NULL_HANDLE) {
                    UiVK::DestroyBuffer(dev->device, resizeReadBuf, nullptr);
                }
                if (resizeReadMem != VK_NULL_HANDLE) {
                    UiVK::FreeMemory(dev->device, resizeReadMem, nullptr);
                }
            }
            resizeReadMapped = nullptr;
            resizeReadBuf = VK_NULL_HANDLE;
            resizeReadMem = VK_NULL_HANDLE;
            resizeReadBytes = 0;
            resizeCaptureW = 0;
            resizeCaptureH = 0;
        }

        void VulkanSurface::clearHostTransparent() {
            // Win32 Vulkan swapchains use opaque composite alpha and rely on regionCorners.
        }

        void VulkanSurface::presentImmediateSync() {
            present();
            if (dev != nullptr && dev->device != VK_NULL_HANDLE) {
                UiVK::DeviceWaitIdle(dev->device);
            }
        }

        void VulkanSurface::trimMemory() {
            if (dev == nullptr || dev->device == VK_NULL_HANDLE) {
                return;
            }
            UiVK::DeviceWaitIdle(dev->device);
            dev->collectRetiredTextures(true);
            dev->releaseBlurResources();
            dev->releaseUploadStaging();
        }

    } // namespace

    std::unique_ptr<Device> createVulkanDevice() {
        auto dev = std::make_unique<VulkanDevice>();
        if (!dev->init()) {
            return nullptr;
        }
        return dev;
    }

} // namespace UiGfx

#endif // !__APPLE__
