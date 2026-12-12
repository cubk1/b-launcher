#pragma once

#include <windows.h>

#include <memory>

namespace Crashes {
    struct Report;
}

namespace ForgottenMelody {
    void showCrashDialog(HWND parent, std::shared_ptr<const Crashes::Report> report);
}
