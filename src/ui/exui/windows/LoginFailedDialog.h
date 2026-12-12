#pragma once

#include "app/launch/LoginCheck.h"

#include <windows.h>

namespace ForgottenMelody {
    void showLoginFailed(HWND parent, const LoginCheck::Problem& problem);
}
