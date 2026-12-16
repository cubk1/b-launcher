#pragma once

#include <core/base/i18n.hpp>
#include <core/launcher/arguments.hpp>

#include <array>
#include <filesystem>
#include <string>

namespace LaunchDefaults {

    enum class Language { None, Chinese, English };

    struct LanguageOption {
        Language value;
        const char* label;
    };

    inline constexpr std::array<LanguageOption, 3> LANGUAGE_OPTIONS = {{
            {Language::None, I18n::trKey("launch.defaults.lang.none").data()},
            {Language::Chinese, I18n::trKey("launch.defaults.lang.chinese").data()},
            {Language::English, I18n::trKey("launch.defaults.lang.english").data()},
    }};

    struct GcOption {
        b_launcher_base::launch::gc_mode value;
        const char* label;
    };

    inline constexpr std::array<GcOption, 5> GC_OPTIONS = {{
            {b_launcher_base::launch::gc_mode::zgc, I18n::trKey("launch.defaults.gc.zgc").data()},
            {b_launcher_base::launch::gc_mode::generational_zgc,
             I18n::trKey("launch.defaults.gc.generational_zgc").data()},
            {b_launcher_base::launch::gc_mode::g1, I18n::trKey("launch.defaults.gc.g1").data()},
            {b_launcher_base::launch::gc_mode::tuned_g1, I18n::trKey("launch.defaults.gc.tuned_g1").data()},
            {b_launcher_base::launch::gc_mode::none, I18n::trKey("launch.defaults.gc.none").data()},
    }};

    Language language();
    void setLanguage(Language language);

    b_launcher_base::launch::gc_mode gc();
    void setGc(b_launcher_base::launch::gc_mode mode);

    std::string jvmArgs();
    void setJvmArgs(const std::string& text);
    std::string gameArgs();
    void setGameArgs(const std::string& text);
    std::string preLaunch();
    void setPreLaunch(const std::string& text);

    bool showLogs();
    void setShowLogs(bool on);

    bool discordRpc();
    void setDiscordRpc(bool on);

    bool mergeLogRepeats();
    void setMergeLogRepeats(bool on);
    bool wrapLogLines();
    void setWrapLogLines(bool on);

    void applyLanguage(Language language, const std::filesystem::path& gameDirectory, const std::string& minecraft,
                       const std::string& optionsFile);
}
