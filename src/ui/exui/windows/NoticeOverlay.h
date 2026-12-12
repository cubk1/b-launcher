#pragma once

#include "app/system/Notices.h"

#include <windows.h>

#include <memory>
#include <string>

namespace ForgottenMelody {

    // Non-activating retro frosted toast stack anchored to the top-center of
    // whichever EXUI window (main window or active dialog) is currently in front.
    class NoticeOverlay {
    public:
        NoticeOverlay();
        ~NoticeOverlay();
        NoticeOverlay(const NoticeOverlay&) = delete;
        NoticeOverlay& operator=(const NoticeOverlay&) = delete;

        void attach(HWND mainWindow);
        void shutdown();

        void add(Notices::Kind kind, const std::wstring& text, long long durationMs);
        std::string live(Notices::Kind kind, const std::wstring& text);
        void finish(const std::string& id, Notices::Kind kind, const std::wstring& text, long long durationMs);

        // Keeps position, Z-order and visibility synced with the active window.
        void tick();
        void onLanguageChanged();

    private:
        class SurfaceWindow;
        std::unique_ptr<SurfaceWindow> surface;
    };
}
