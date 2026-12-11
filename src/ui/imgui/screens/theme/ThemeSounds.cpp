#include "ui/imgui/screens/theme/ThemeSounds.h"

#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/screens/theme/ThemeStore.h"
#include "ui/imgui/theme/ThemePaintSpec.h"

#include <core/base/i18n.hpp>

#include <algorithm>
#include <cstdint>
#include <optional>

namespace ThemeSounds {

    namespace {
        constexpr size_t MAX_BYTES = (size_t) 1 << 20;
        static_assert(ThemePaintSpec::SOUND_KINDS == UiSound::KIND_COUNT);

        struct Issue {
            enum class Kind { Missing, TooLarge, InvalidWav };
            Kind kind;
            std::string path;
        };

        ThemePaintSpec::SoundSpec last[ThemePaintSpec::SOUND_KINDS];
        float lastVolume = -1.0f;
        bool synced = false;
        std::vector<Issue> rawIssues;
        std::vector<std::string> issues;
        std::uint64_t issuesGeneration = 0;
        bool issuesDirty = true;

        void apply(UiSound::Kind kind, const ThemePaintSpec::SoundSpec& sound, float volume) {
            if (sound.silent) {
                UiSound::silence(kind);
                return;
            }
            if (sound.source.empty()) {
                UiSound::restore(kind);
                return;
            }
            std::string owner;
            std::string path;
            std::optional<std::string> bytes;
            if (ThemePaintSpec::splitSource(sound.source, owner, path)) {
                bytes = ThemeStore::read(owner, path);
            }
            if (!bytes) {
                rawIssues.push_back({Issue::Kind::Missing, path});
            } else if (bytes->size() > MAX_BYTES) {
                rawIssues.push_back({Issue::Kind::TooLarge, path});
            } else if (!UiSound::theme(kind, (const unsigned char*) bytes->data(), (unsigned int) bytes->size(),
                                       volume)) {
                rawIssues.push_back({Issue::Kind::InvalidWav, path});
            } else {
                return;
            }
            UiSound::restore(kind);
        }
    }

    void sync() {
        const ThemePaintSpec::Spec& spec = ThemePaintSpec::current();
        if (synced && lastVolume == spec.soundVolume &&
            std::equal(std::begin(last), std::end(last), std::begin(spec.sounds))) {
            return;
        }
        synced = true;
        lastVolume = spec.soundVolume;
        std::copy(std::begin(spec.sounds), std::end(spec.sounds), std::begin(last));
        rawIssues.clear();
        issuesDirty = true;
        for (int kind = 0; kind < ThemePaintSpec::SOUND_KINDS; kind++) {
            apply((UiSound::Kind) kind, spec.sounds[kind], spec.soundVolume);
        }
    }

    const std::vector<std::string>& problems() {
        std::uint64_t generation = I18n::generation();
        if (issuesDirty || issuesGeneration != generation) {
            issuesGeneration = generation;
            issuesDirty = false;
            issues.clear();
            issues.reserve(rawIssues.size());
            for (const Issue& issue : rawIssues) {
                I18n::key_id key = issue.kind == Issue::Kind::Missing ? I18n::key("ui.theme.sounds.not_found")
                        : issue.kind == Issue::Kind::TooLarge         ? I18n::key("ui.theme.file_too_large")
                                                                      : I18n::key("ui.theme.sounds.invalid_wav");
                issues.push_back(I18n::trf(key, issue.path));
            }
        }
        return issues;
    }
}
