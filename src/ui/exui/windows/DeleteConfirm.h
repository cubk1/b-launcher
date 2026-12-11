#pragma once

#include "app/system/Deletion.h"

#include <windows.h>

#include <filesystem>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace ForgottenMelody {

    struct ResourceDeleteItem {
        std::string displayName;
        std::filesystem::path path;
    };

    // Deletes an instance honoring Deletion::mode(), showing dependents warnings,
    // and falling back to permanent-delete confirmation if the recycle bin refuses.
    void deleteInstanceWithConfirm(HWND parent, const std::string& key,
                                   std::function<void(bool removed)> done = nullptr);

    // Deletes one or more resource files (mods, screenshots) honoring Deletion::mode()
    // and Deletion::confirmPermanent(), with recycle-failure fallback confirmation.
    // Returns true if at least one item was deleted.
    bool deleteResourcesWithConfirm(
            HWND parent, const std::wstring& dialogTitle, const std::vector<ResourceDeleteItem>& items,
            const std::function<Deletion::Outcome(const std::filesystem::path&, bool permanently)>& erase);

    // Formats a byte count into a short human-readable string (e.g. "12.4 MB").
    std::string formatBytesShort(uint64_t bytes);
}
