#pragma once

#include "ui/imgui/gfx/GfxBackend.h"

namespace UiGfx {
    std::unique_ptr<Device> createOpenGLDevice();
}
