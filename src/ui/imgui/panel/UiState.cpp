#include "UiState.h"
#include "UiRender.h"
#include "../theme/ThemeStyle.h"

#include <cmath>
#include <cstdint>

namespace UiState {

    std::unordered_map<std::string, float> motionMap;

    namespace {
        bool moving = false;
        uint64_t frameCount = 0;
        std::unordered_map<std::string, uint64_t> motionTouched;
        constexpr size_t PRUNE_THRESHOLD = 2048;
        constexpr uint64_t PRUNE_INTERVAL = 300;
        constexpr uint64_t STALE_FRAMES = 600;
    }

    void beginFrame() {
        moving = false;
        frameCount++;
        if (motionMap.size() > PRUNE_THRESHOLD && frameCount % PRUNE_INTERVAL == 0) {
            for (auto it = motionMap.begin(); it != motionMap.end();) {
                auto touched = motionTouched.find(it->first);
                if (touched == motionTouched.end() || frameCount - touched->second > STALE_FRAMES) {
                    if (touched != motionTouched.end()) {
                        motionTouched.erase(touched);
                    }
                    it = motionMap.erase(it);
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
        motionTouched[id] = frameCount;
        if (!ThemeStyle::animations()) {
            motionMap[id] = target;
            return target;
        }
        auto it = motionMap.find(id);
        float current = it == motionMap.end() ? target : it->second;
        float value = UiRender::lerp(current, target, 1.0f - (float) std::exp(-speed * UiRender::deltaTime()));
        if (!std::isfinite(value) || std::fabs(value - target) < 0.0005f) {
            value = target;
        } else {
            moving = true;
        }
        motionMap[id] = value;
        return value;
    }

    float motionFrom(const std::string& id, float target, float speed, float initial) {
        if (still) {
            return target;
        }
        motionTouched[id] = frameCount;
        if (!ThemeStyle::animations()) {
            motionMap[id] = target;
            return target;
        }
        if (motionMap.find(id) == motionMap.end()) {
            motionMap[id] = initial;
            return initial;
        }
        return motion(id, target, speed);
    }

    float getOrDefault(const std::string& id, float fallback) {
        auto it = motionMap.find(id);
        if (it == motionMap.end()) {
            return fallback;
        }
        motionTouched[id] = frameCount;
        return it->second;
    }

    bool contains(const std::string& id) {
        return motionMap.find(id) != motionMap.end();
    }

    void remove(const std::string& id) {
        motionMap.erase(id);
        motionTouched.erase(id);
    }

    void put(const std::string& id, float value) {
        motionMap[id] = value;
        motionTouched[id] = frameCount;
    }
}
