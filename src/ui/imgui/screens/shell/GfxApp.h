#pragma once

#include "ui/imgui/gfx/GfxSelection.h"

#include <functional>

namespace GfxApp {

    UiGfx::BackendId configuredBackend();
    void setConfiguredBackend(UiGfx::BackendId id);
    bool hasCliOverride();
    UiGfx::BackendId requestedBackend();
    bool restartPending();

    bool boot(const std::function<bool()>& createMainWindow);
    void postStartupNotice();

} // namespace GfxApp
