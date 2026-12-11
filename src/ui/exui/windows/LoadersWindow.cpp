#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/LoadersWindow.h"
#include "ui/exui/windows/InstancesWindow.h"

namespace ForgottenMelody {

    void showLoaders(HWND parent, const std::string& instanceKey) {
        showInstances(parent, instanceKey, InstanceTab::Loaders);
    }
}
