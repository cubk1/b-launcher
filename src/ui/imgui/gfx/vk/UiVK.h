#pragma once

#if !defined(__APPLE__)

#if !defined(VK_NO_PROTOTYPES)
#define VK_NO_PROTOTYPES
#endif
#if defined(_WIN32)
#if !defined(WIN32_LEAN_AND_MEAN)
#define WIN32_LEAN_AND_MEAN
#endif
#if !defined(NOMINMAX)
#define NOMINMAX
#endif
#if !defined(VK_USE_PLATFORM_WIN32_KHR)
#define VK_USE_PLATFORM_WIN32_KHR
#endif
#endif

#include <vulkan/vulkan.h>

namespace UiVK {

    bool loadGlobal();
    bool loadInstance(VkInstance instance);
    bool loadDevice(VkDevice device);
    void unload();

    PFN_vkVoidFunction getInstanceProc(VkInstance instance, const char* name);

    // Global
    extern PFN_vkGetInstanceProcAddr GetInstanceProcAddr;
    extern PFN_vkCreateInstance CreateInstance;
    extern PFN_vkEnumerateInstanceExtensionProperties EnumerateInstanceExtensionProperties;

    // Instance
    extern PFN_vkDestroyInstance DestroyInstance;
    extern PFN_vkEnumeratePhysicalDevices EnumeratePhysicalDevices;
    extern PFN_vkGetPhysicalDeviceProperties GetPhysicalDeviceProperties;
    extern PFN_vkGetPhysicalDeviceMemoryProperties GetPhysicalDeviceMemoryProperties;
    extern PFN_vkGetPhysicalDeviceQueueFamilyProperties GetPhysicalDeviceQueueFamilyProperties;
    extern PFN_vkGetPhysicalDeviceFormatProperties GetPhysicalDeviceFormatProperties;
    extern PFN_vkEnumerateDeviceExtensionProperties EnumerateDeviceExtensionProperties;
    extern PFN_vkCreateDevice CreateDevice;
    extern PFN_vkGetDeviceProcAddr GetDeviceProcAddr;
    extern PFN_vkDestroySurfaceKHR DestroySurfaceKHR;
    extern PFN_vkGetPhysicalDeviceSurfaceSupportKHR GetPhysicalDeviceSurfaceSupportKHR;
    extern PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR GetPhysicalDeviceSurfaceCapabilitiesKHR;
    extern PFN_vkGetPhysicalDeviceSurfaceFormatsKHR GetPhysicalDeviceSurfaceFormatsKHR;
    extern PFN_vkGetPhysicalDeviceSurfacePresentModesKHR GetPhysicalDeviceSurfacePresentModesKHR;
#if defined(_WIN32)
    extern PFN_vkCreateWin32SurfaceKHR CreateWin32SurfaceKHR;
#endif

    // Device
    extern PFN_vkDestroyDevice DestroyDevice;
    extern PFN_vkGetDeviceQueue GetDeviceQueue;
    extern PFN_vkDeviceWaitIdle DeviceWaitIdle;
    extern PFN_vkQueueSubmit QueueSubmit;
    extern PFN_vkQueueWaitIdle QueueWaitIdle;
    extern PFN_vkQueuePresentKHR QueuePresentKHR;
    extern PFN_vkCreateSwapchainKHR CreateSwapchainKHR;
    extern PFN_vkDestroySwapchainKHR DestroySwapchainKHR;
    extern PFN_vkGetSwapchainImagesKHR GetSwapchainImagesKHR;
    extern PFN_vkAcquireNextImageKHR AcquireNextImageKHR;
    extern PFN_vkCreateCommandPool CreateCommandPool;
    extern PFN_vkDestroyCommandPool DestroyCommandPool;
    extern PFN_vkResetCommandPool ResetCommandPool;
    extern PFN_vkAllocateCommandBuffers AllocateCommandBuffers;
    extern PFN_vkFreeCommandBuffers FreeCommandBuffers;
    extern PFN_vkBeginCommandBuffer BeginCommandBuffer;
    extern PFN_vkEndCommandBuffer EndCommandBuffer;
    extern PFN_vkCreateFence CreateFence;
    extern PFN_vkDestroyFence DestroyFence;
    extern PFN_vkWaitForFences WaitForFences;
    extern PFN_vkResetFences ResetFences;
    extern PFN_vkCreateSemaphore CreateSemaphore;
    extern PFN_vkDestroySemaphore DestroySemaphore;
    extern PFN_vkCreateImage CreateImage;
    extern PFN_vkDestroyImage DestroyImage;
    extern PFN_vkGetImageMemoryRequirements GetImageMemoryRequirements;
    extern PFN_vkBindImageMemory BindImageMemory;
    extern PFN_vkCreateImageView CreateImageView;
    extern PFN_vkDestroyImageView DestroyImageView;
    extern PFN_vkCreateSampler CreateSampler;
    extern PFN_vkDestroySampler DestroySampler;
    extern PFN_vkCreateBuffer CreateBuffer;
    extern PFN_vkDestroyBuffer DestroyBuffer;
    extern PFN_vkGetBufferMemoryRequirements GetBufferMemoryRequirements;
    extern PFN_vkBindBufferMemory BindBufferMemory;
    extern PFN_vkAllocateMemory AllocateMemory;
    extern PFN_vkFreeMemory FreeMemory;
    extern PFN_vkMapMemory MapMemory;
    extern PFN_vkUnmapMemory UnmapMemory;
    extern PFN_vkCreateRenderPass CreateRenderPass;
    extern PFN_vkDestroyRenderPass DestroyRenderPass;
    extern PFN_vkCreateFramebuffer CreateFramebuffer;
    extern PFN_vkDestroyFramebuffer DestroyFramebuffer;
    extern PFN_vkCreateShaderModule CreateShaderModule;
    extern PFN_vkDestroyShaderModule DestroyShaderModule;
    extern PFN_vkCreateDescriptorSetLayout CreateDescriptorSetLayout;
    extern PFN_vkDestroyDescriptorSetLayout DestroyDescriptorSetLayout;
    extern PFN_vkCreateDescriptorPool CreateDescriptorPool;
    extern PFN_vkDestroyDescriptorPool DestroyDescriptorPool;
    extern PFN_vkAllocateDescriptorSets AllocateDescriptorSets;
    extern PFN_vkFreeDescriptorSets FreeDescriptorSets;
    extern PFN_vkUpdateDescriptorSets UpdateDescriptorSets;
    extern PFN_vkCreatePipelineLayout CreatePipelineLayout;
    extern PFN_vkDestroyPipelineLayout DestroyPipelineLayout;
    extern PFN_vkCreateGraphicsPipelines CreateGraphicsPipelines;
    extern PFN_vkDestroyPipeline DestroyPipeline;
    extern PFN_vkCmdBeginRenderPass CmdBeginRenderPass;
    extern PFN_vkCmdEndRenderPass CmdEndRenderPass;
    extern PFN_vkCmdBindPipeline CmdBindPipeline;
    extern PFN_vkCmdSetViewport CmdSetViewport;
    extern PFN_vkCmdSetScissor CmdSetScissor;
    extern PFN_vkCmdSetBlendConstants CmdSetBlendConstants;
    extern PFN_vkCmdBindDescriptorSets CmdBindDescriptorSets;
    extern PFN_vkCmdDraw CmdDraw;
    extern PFN_vkCmdPipelineBarrier CmdPipelineBarrier;
    extern PFN_vkCmdCopyBufferToImage CmdCopyBufferToImage;
    extern PFN_vkCmdCopyImageToBuffer CmdCopyImageToBuffer;
    extern PFN_vkCmdCopyImage CmdCopyImage;
    extern PFN_vkCmdBlitImage CmdBlitImage;

} // namespace UiVK

#endif // !__APPLE__
