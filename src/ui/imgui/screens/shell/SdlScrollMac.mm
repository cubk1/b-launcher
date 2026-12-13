#include "ui/imgui/screens/shell/SdlScrollMac.h"

#import <AppKit/AppKit.h>

namespace SdlScrollMac {

    bool readPreciseDelta(float& dx, float& dy) {
        if (NSApp == nil) {
            return false;
        }
        NSEvent* event = [NSApp currentEvent];
        if (event == nil || [event type] != NSEventTypeScrollWheel || ![event hasPreciseScrollingDeltas]) {
            return false;
        }
        dx = (float) [event scrollingDeltaX];
        dy = (float) [event scrollingDeltaY];
        return true;
    }
}
