#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/VersionSettingsWindow.h"
#include "ui/exui/windows/InstancesWindow.h"

namespace ForgottenMelody {

    void showVersionSettings(HWND parent, const std::string& key) {
        showInstances(parent, key, InstanceTab::General);
    }
}
