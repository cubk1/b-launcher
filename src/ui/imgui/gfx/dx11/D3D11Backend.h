#pragma once

#include "ui/imgui/gfx/GfxBackend.h"

#if defined(_WIN32)
namespace UiGfx {
    std::unique_ptr<Device> createD3D11Device(bool warp);
}
#endif
