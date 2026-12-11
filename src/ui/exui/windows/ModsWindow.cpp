#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/ModsWindow.h"
#include "ui/exui/windows/InstancesWindow.h"

namespace ForgottenMelody {

    void showMods(HWND parent, const std::string& instanceKey) {
        showInstances(parent, instanceKey, InstanceTab::Mods);
    }
}
