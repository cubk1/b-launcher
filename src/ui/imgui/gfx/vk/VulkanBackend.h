#pragma once

#include "ui/imgui/gfx/GfxBackend.h"

#if !defined(__APPLE__)
namespace UiGfx {
    std::unique_ptr<Device> createVulkanDevice();
}
#endif
