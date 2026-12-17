#if !defined(__APPLE__)

#include "ui/imgui/gfx/vk/UiVK.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include <SDL3/SDL_vulkan.h>
#endif

namespace UiVK {

    namespace {
#if defined(_WIN32)
        HMODULE vulkanDll = nullptr;
#else
        bool sdlVulkanLoaded = false;
#endif
    } // namespace

    PFN_vkGetInstanceProcAddr GetInstanceProcAddr = nullptr;
    PFN_vkCreateInstance CreateInstance = nullptr;
    PFN_vkEnumerateInstanceExtensionProperties EnumerateInstanceExtensionProperties = nullptr;

    PFN_vkDestroyInstance DestroyInstance = nullptr;
    PFN_vkEnumeratePhysicalDevices EnumeratePhysicalDevices = nullptr;
    PFN_vkGetPhysicalDeviceProperties GetPhysicalDeviceProperties = nullptr;
    PFN_vkGetPhysicalDeviceMemoryProperties GetPhysicalDeviceMemoryProperties = nullptr;
    PFN_vkGetPhysicalDeviceQueueFamilyProperties GetPhysicalDeviceQueueFamilyProperties = nullptr;
    PFN_vkGetPhysicalDeviceFormatProperties GetPhysicalDeviceFormatProperties = nullptr;
    PFN_vkEnumerateDeviceExtensionProperties EnumerateDeviceExtensionProperties = nullptr;
    PFN_vkCreateDevice CreateDevice = nullptr;
    PFN_vkGetDeviceProcAddr GetDeviceProcAddr = nullptr;
    PFN_vkDestroySurfaceKHR DestroySurfaceKHR = nullptr;
    PFN_vkGetPhysicalDeviceSurfaceSupportKHR GetPhysicalDeviceSurfaceSupportKHR = nullptr;
    PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR GetPhysicalDeviceSurfaceCapabilitiesKHR = nullptr;
    PFN_vkGetPhysicalDeviceSurfaceFormatsKHR GetPhysicalDeviceSurfaceFormatsKHR = nullptr;
    PFN_vkGetPhysicalDeviceSurfacePresentModesKHR GetPhysicalDeviceSurfacePresentModesKHR = nullptr;
#if defined(_WIN32)
    PFN_vkCreateWin32SurfaceKHR CreateWin32SurfaceKHR = nullptr;
#endif

    PFN_vkDestroyDevice DestroyDevice = nullptr;
    PFN_vkGetDeviceQueue GetDeviceQueue = nullptr;
    PFN_vkDeviceWaitIdle DeviceWaitIdle = nullptr;
    PFN_vkQueueSubmit QueueSubmit = nullptr;
    PFN_vkQueueWaitIdle QueueWaitIdle = nullptr;
    PFN_vkQueuePresentKHR QueuePresentKHR = nullptr;
    PFN_vkCreateSwapchainKHR CreateSwapchainKHR = nullptr;
    PFN_vkDestroySwapchainKHR DestroySwapchainKHR = nullptr;
    PFN_vkGetSwapchainImagesKHR GetSwapchainImagesKHR = nullptr;
    PFN_vkAcquireNextImageKHR AcquireNextImageKHR = nullptr;
    PFN_vkCreateCommandPool CreateCommandPool = nullptr;
    PFN_vkDestroyCommandPool DestroyCommandPool = nullptr;
    PFN_vkResetCommandPool ResetCommandPool = nullptr;
    PFN_vkAllocateCommandBuffers AllocateCommandBuffers = nullptr;
    PFN_vkFreeCommandBuffers FreeCommandBuffers = nullptr;
    PFN_vkBeginCommandBuffer BeginCommandBuffer = nullptr;
    PFN_vkEndCommandBuffer EndCommandBuffer = nullptr;
    PFN_vkCreateFence CreateFence = nullptr;
    PFN_vkDestroyFence DestroyFence = nullptr;
    PFN_vkWaitForFences WaitForFences = nullptr;
    PFN_vkResetFences ResetFences = nullptr;
    PFN_vkCreateSemaphore CreateSemaphore = nullptr;
    PFN_vkDestroySemaphore DestroySemaphore = nullptr;
    PFN_vkCreateImage CreateImage = nullptr;
    PFN_vkDestroyImage DestroyImage = nullptr;
    PFN_vkGetImageMemoryRequirements GetImageMemoryRequirements = nullptr;
    PFN_vkBindImageMemory BindImageMemory = nullptr;
    PFN_vkCreateImageView CreateImageView = nullptr;
    PFN_vkDestroyImageView DestroyImageView = nullptr;
    PFN_vkCreateSampler CreateSampler = nullptr;
    PFN_vkDestroySampler DestroySampler = nullptr;
    PFN_vkCreateBuffer CreateBuffer = nullptr;
    PFN_vkDestroyBuffer DestroyBuffer = nullptr;
    PFN_vkGetBufferMemoryRequirements GetBufferMemoryRequirements = nullptr;
    PFN_vkBindBufferMemory BindBufferMemory = nullptr;
    PFN_vkAllocateMemory AllocateMemory = nullptr;
    PFN_vkFreeMemory FreeMemory = nullptr;
    PFN_vkMapMemory MapMemory = nullptr;
    PFN_vkUnmapMemory UnmapMemory = nullptr;
    PFN_vkCreateRenderPass CreateRenderPass = nullptr;
    PFN_vkDestroyRenderPass DestroyRenderPass = nullptr;
    PFN_vkCreateFramebuffer CreateFramebuffer = nullptr;
    PFN_vkDestroyFramebuffer DestroyFramebuffer = nullptr;
    PFN_vkCreateShaderModule CreateShaderModule = nullptr;
    PFN_vkDestroyShaderModule DestroyShaderModule = nullptr;
    PFN_vkCreateDescriptorSetLayout CreateDescriptorSetLayout = nullptr;
    PFN_vkDestroyDescriptorSetLayout DestroyDescriptorSetLayout = nullptr;
    PFN_vkCreateDescriptorPool CreateDescriptorPool = nullptr;
    PFN_vkDestroyDescriptorPool DestroyDescriptorPool = nullptr;
    PFN_vkAllocateDescriptorSets AllocateDescriptorSets = nullptr;
    PFN_vkFreeDescriptorSets FreeDescriptorSets = nullptr;
    PFN_vkUpdateDescriptorSets UpdateDescriptorSets = nullptr;
    PFN_vkCreatePipelineLayout CreatePipelineLayout = nullptr;
    PFN_vkDestroyPipelineLayout DestroyPipelineLayout = nullptr;
    PFN_vkCreateGraphicsPipelines CreateGraphicsPipelines = nullptr;
    PFN_vkDestroyPipeline DestroyPipeline = nullptr;
    PFN_vkCmdBeginRenderPass CmdBeginRenderPass = nullptr;
    PFN_vkCmdEndRenderPass CmdEndRenderPass = nullptr;
    PFN_vkCmdBindPipeline CmdBindPipeline = nullptr;
    PFN_vkCmdSetViewport CmdSetViewport = nullptr;
    PFN_vkCmdSetScissor CmdSetScissor = nullptr;
    PFN_vkCmdSetBlendConstants CmdSetBlendConstants = nullptr;
    PFN_vkCmdBindDescriptorSets CmdBindDescriptorSets = nullptr;
    PFN_vkCmdDraw CmdDraw = nullptr;
    PFN_vkCmdPipelineBarrier CmdPipelineBarrier = nullptr;
    PFN_vkCmdCopyBufferToImage CmdCopyBufferToImage = nullptr;
    PFN_vkCmdCopyImageToBuffer CmdCopyImageToBuffer = nullptr;
    PFN_vkCmdCopyImage CmdCopyImage = nullptr;
    PFN_vkCmdBlitImage CmdBlitImage = nullptr;

    PFN_vkVoidFunction getInstanceProc(VkInstance instance, const char* name) {
        return GetInstanceProcAddr != nullptr ? GetInstanceProcAddr(instance, name) : nullptr;
    }

    bool loadGlobal() {
#if defined(_WIN32)
        if (vulkanDll == nullptr) {
            vulkanDll = LoadLibraryW(L"vulkan-1.dll");
            if (vulkanDll == nullptr) {
                return false;
            }
        }
        GetInstanceProcAddr =
                reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(vulkanDll, "vkGetInstanceProcAddr"));
#else
        if (!sdlVulkanLoaded) {
            if (!SDL_Vulkan_LoadLibrary(nullptr)) {
                return false;
            }
            sdlVulkanLoaded = true;
        }
        GetInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_Vulkan_GetVkGetInstanceProcAddr());
#endif
        if (GetInstanceProcAddr == nullptr) {
            return false;
        }
        CreateInstance = reinterpret_cast<PFN_vkCreateInstance>(GetInstanceProcAddr(nullptr, "vkCreateInstance"));
        EnumerateInstanceExtensionProperties = reinterpret_cast<PFN_vkEnumerateInstanceExtensionProperties>(
                GetInstanceProcAddr(nullptr, "vkEnumerateInstanceExtensionProperties"));
        return CreateInstance != nullptr && EnumerateInstanceExtensionProperties != nullptr;
    }

    bool loadInstance(VkInstance instance) {
        if (GetInstanceProcAddr == nullptr || instance == VK_NULL_HANDLE) {
            return false;
        }
        bool ok = true;
#define LOAD_INST(fn)                                                                \
    fn = reinterpret_cast<PFN_vk##fn>(GetInstanceProcAddr(instance, "vk" #fn));     \
    ok = ok && (fn != nullptr)
        LOAD_INST(DestroyInstance);
        LOAD_INST(EnumeratePhysicalDevices);
        LOAD_INST(GetPhysicalDeviceProperties);
        LOAD_INST(GetPhysicalDeviceMemoryProperties);
        LOAD_INST(GetPhysicalDeviceQueueFamilyProperties);
        LOAD_INST(GetPhysicalDeviceFormatProperties);
        LOAD_INST(EnumerateDeviceExtensionProperties);
        LOAD_INST(CreateDevice);
        LOAD_INST(GetDeviceProcAddr);
        LOAD_INST(DestroySurfaceKHR);
        LOAD_INST(GetPhysicalDeviceSurfaceSupportKHR);
        LOAD_INST(GetPhysicalDeviceSurfaceCapabilitiesKHR);
        LOAD_INST(GetPhysicalDeviceSurfaceFormatsKHR);
        LOAD_INST(GetPhysicalDeviceSurfacePresentModesKHR);
#if defined(_WIN32)
        LOAD_INST(CreateWin32SurfaceKHR);
#endif
#undef LOAD_INST
        return ok;
    }

    bool loadDevice(VkDevice device) {
        if (GetDeviceProcAddr == nullptr || device == VK_NULL_HANDLE) {
            return false;
        }
        bool ok = true;
#define LOAD_DEV(fn)                                                           \
    fn = reinterpret_cast<PFN_vk##fn>(GetDeviceProcAddr(device, "vk" #fn));    \
    ok = ok && (fn != nullptr)
        LOAD_DEV(DestroyDevice);
        LOAD_DEV(GetDeviceQueue);
        LOAD_DEV(DeviceWaitIdle);
        LOAD_DEV(QueueSubmit);
        LOAD_DEV(QueueWaitIdle);
        LOAD_DEV(QueuePresentKHR);
        LOAD_DEV(CreateSwapchainKHR);
        LOAD_DEV(DestroySwapchainKHR);
        LOAD_DEV(GetSwapchainImagesKHR);
        LOAD_DEV(AcquireNextImageKHR);
        LOAD_DEV(CreateCommandPool);
        LOAD_DEV(DestroyCommandPool);
        LOAD_DEV(ResetCommandPool);
        LOAD_DEV(AllocateCommandBuffers);
        LOAD_DEV(FreeCommandBuffers);
        LOAD_DEV(BeginCommandBuffer);
        LOAD_DEV(EndCommandBuffer);
        LOAD_DEV(CreateFence);
        LOAD_DEV(DestroyFence);
        LOAD_DEV(WaitForFences);
        LOAD_DEV(ResetFences);
        LOAD_DEV(CreateSemaphore);
        LOAD_DEV(DestroySemaphore);
        LOAD_DEV(CreateImage);
        LOAD_DEV(DestroyImage);
        LOAD_DEV(GetImageMemoryRequirements);
        LOAD_DEV(BindImageMemory);
        LOAD_DEV(CreateImageView);
        LOAD_DEV(DestroyImageView);
        LOAD_DEV(CreateSampler);
        LOAD_DEV(DestroySampler);
        LOAD_DEV(CreateBuffer);
        LOAD_DEV(DestroyBuffer);
        LOAD_DEV(GetBufferMemoryRequirements);
        LOAD_DEV(BindBufferMemory);
        LOAD_DEV(AllocateMemory);
        LOAD_DEV(FreeMemory);
        LOAD_DEV(MapMemory);
        LOAD_DEV(UnmapMemory);
        LOAD_DEV(CreateRenderPass);
        LOAD_DEV(DestroyRenderPass);
        LOAD_DEV(CreateFramebuffer);
        LOAD_DEV(DestroyFramebuffer);
        LOAD_DEV(CreateShaderModule);
        LOAD_DEV(DestroyShaderModule);
        LOAD_DEV(CreateDescriptorSetLayout);
        LOAD_DEV(DestroyDescriptorSetLayout);
        LOAD_DEV(CreateDescriptorPool);
        LOAD_DEV(DestroyDescriptorPool);
        LOAD_DEV(AllocateDescriptorSets);
        LOAD_DEV(FreeDescriptorSets);
        LOAD_DEV(UpdateDescriptorSets);
        LOAD_DEV(CreatePipelineLayout);
        LOAD_DEV(DestroyPipelineLayout);
        LOAD_DEV(CreateGraphicsPipelines);
        LOAD_DEV(DestroyPipeline);
        LOAD_DEV(CmdBeginRenderPass);
        LOAD_DEV(CmdEndRenderPass);
        LOAD_DEV(CmdBindPipeline);
        LOAD_DEV(CmdSetViewport);
        LOAD_DEV(CmdSetScissor);
        LOAD_DEV(CmdSetBlendConstants);
        LOAD_DEV(CmdBindDescriptorSets);
        LOAD_DEV(CmdDraw);
        LOAD_DEV(CmdPipelineBarrier);
        LOAD_DEV(CmdCopyBufferToImage);
        LOAD_DEV(CmdCopyImageToBuffer);
        LOAD_DEV(CmdCopyImage);
        LOAD_DEV(CmdBlitImage);
#undef LOAD_DEV
        return ok;
    }

    void unload() {
        GetInstanceProcAddr = nullptr;
        CreateInstance = nullptr;
        EnumerateInstanceExtensionProperties = nullptr;
#if defined(_WIN32)
        if (vulkanDll != nullptr) {
            FreeLibrary(vulkanDll);
            vulkanDll = nullptr;
        }
#else
        if (sdlVulkanLoaded) {
            SDL_Vulkan_UnloadLibrary();
            sdlVulkanLoaded = false;
        }
#endif
    }

} // namespace UiVK

#endif // !__APPLE__
