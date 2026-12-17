#pragma once

#include <string>
#include <string_view>

namespace UiState {

    float motion(const std::string& id, float target, float speed = 16.0f);

    float motionFrom(const std::string& id, float target, float speed, float initial);

    float getOrDefault(const std::string& id, float fallback);
    bool contains(const std::string& id);
    void remove(const std::string& id);
    void removePrefix(std::string_view prefix);
    void put(const std::string& id, float value);

    void setFrozen(bool on);
    bool frozen();

    void beginFrame();
    void keepAnimating();
    bool animating();
}
