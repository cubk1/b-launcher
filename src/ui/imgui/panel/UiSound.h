#pragma once

#include <string>

namespace UiSound {

    enum Kind { PRESS, TICK, RELEASE, PAGE, PULSE, KIND_COUNT };

    extern bool enabled;

    void load(Kind kind, const unsigned char* wav, unsigned int size, float volume);
    bool theme(Kind kind, const unsigned char* wav, unsigned int size, float volume);
    bool validWav(const unsigned char* wav, unsigned int size);
    void silence(Kind kind);
    void restore(Kind kind);
    void setVolume(float gain);
    bool hasAnySound();
    void stopPlayback();
    void request(Kind kind);
    void requestDefault();
    void warmup();
    void flush();
    void shutdown();
    Kind forLabel(const std::string& label);
}
