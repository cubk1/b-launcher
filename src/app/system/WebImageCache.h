#pragma once

#include "app/system/Pixels.h"

#include <cstdint>
#include <memory>
#include <string>

// UI-agnostic asynchronous image loader/cache outputting RGBA Pixels.
// Shared disk cache with WebImages; safe on Windows, Linux, and macOS without OpenGL.
namespace WebImageCache {

    struct Entry {
        std::shared_ptr<const Pixels> pixels;
        bool done = false;
        bool failed = false;
    };

    // Requests or fetches an image by URL (or local path). Returns immediately;
    // call poll() regularly and watch generation() for updates.
    Entry get(const std::string& source, const std::string& fallback = {});

    // Drains decoded images from the worker thread onto the main thread.
    void poll();

    // Incremented whenever a new image finishes decoding or fails.
    uint64_t generation();

    // Stops the background worker and clears in-memory entries.
    void shutdown();

} // namespace WebImageCache
