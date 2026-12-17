#include "UiState.h"
#include "UiRender.h"
#include "../theme/ThemeStyle.h"

#include <cmath>
#include <cstdint>
#include <unordered_map>

namespace UiState {

    namespace {
        struct MotionEntry {
            float value = 0.0f;
            uint64_t frame = 0;
        };

        bool moving = false;
        uint64_t frameCount = 0;
        std::unordered_map<std::string, MotionEntry> motions;
        constexpr size_t PRUNE_THRESHOLD = 2048;
        constexpr uint64_t PRUNE_INTERVAL = 300;
        constexpr uint64_t STALE_FRAMES = 600;
    }

    void beginFrame() {
        moving = false;
        frameCount++;
        if (motions.size() > PRUNE_THRESHOLD && frameCount % PRUNE_INTERVAL == 0) {
            for (auto it = motions.begin(); it != motions.end();) {
                if (frameCount - it->second.frame > STALE_FRAMES) {
                    it = motions.erase(it);
                } else {
                    ++it;
                }
            }
        }
    }

    void keepAnimating() {
        moving = true;
    }

    bool animating() {
        return moving;
    }

    static bool still = false;

    void setFrozen(bool on) {
        still = on;
    }

    bool frozen() {
        return still;
    }

    float motion(const std::string& id, float target, float speed) {
        if (still) {
            return target;
        }
        auto [it, inserted] = motions.try_emplace(id, MotionEntry{target, frameCount});
        MotionEntry& entry = it->second;
        entry.frame = frameCount;
        if (!ThemeStyle::animations()) {
            entry.value = target;
            return target;
        }
        float current = inserted ? target : entry.value;
        float value = UiRender::lerp(current, target, 1.0f - (float) std::exp(-speed * UiRender::deltaTime()));
        if (!std::isfinite(value) || std::fabs(value - target) < 0.0005f) {
            value = target;
        } else {
            moving = true;
        }
        entry.value = value;
        return value;
    }

    float motionFrom(const std::string& id, float target, float speed, float initial) {
        if (still) {
            return target;
        }
        auto [it, inserted] = motions.try_emplace(id, MotionEntry{initial, frameCount});
        MotionEntry& entry = it->second;
        entry.frame = frameCount;
        if (!ThemeStyle::animations()) {
            entry.value = target;
            return target;
        }
        if (inserted) {
            return initial;
        }
        float value = UiRender::lerp(entry.value, target, 1.0f - (float) std::exp(-speed * UiRender::deltaTime()));
        if (!std::isfinite(value) || std::fabs(value - target) < 0.0005f) {
            value = target;
        } else {
            moving = true;
        }
        entry.value = value;
        return value;
    }

    float getOrDefault(const std::string& id, float fallback) {
        auto it = motions.find(id);
        if (it == motions.end()) {
            return fallback;
        }
        it->second.frame = frameCount;
        return it->second.value;
    }

    bool contains(const std::string& id) {
        return motions.find(id) != motions.end();
    }

    void remove(const std::string& id) {
        motions.erase(id);
    }

    void removePrefix(std::string_view prefix) {
        for (auto it = motions.begin(); it != motions.end();) {
            if (it->first.size() >= prefix.size() && it->first.compare(0, prefix.size(), prefix) == 0) {
                it = motions.erase(it);
            } else {
                ++it;
            }
        }
    }

    void put(const std::string& id, float value) {
        motions[id] = MotionEntry{value, frameCount};
    }
}
