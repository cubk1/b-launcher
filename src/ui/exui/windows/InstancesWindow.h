#pragma once

#include <windows.h>

#include <string>

namespace ForgottenMelody {

    enum class InstanceTab : int {
        General = 0,
        Mods = 1,
        Loaders = 2,
        PackUpdate = 3,
        KeyBinds = 4,
        Screenshots = 5,
        Export = 6,
    };

    // Opens the resizable integrated Instance Workbench; returns once it is closed.
    void showInstances(HWND parent, std::string initialKey = {}, InstanceTab initialTab = InstanceTab::General);
}
