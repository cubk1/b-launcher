#include "ui/imgui/screens/settings/SettingsScreenInternal.h"
#include "ui/imgui/screens/shell/GfxApp.h"
#include "ui/imgui/gfx/GfxBackend.h"
#include "ui/imgui/screens/settings/SettingsScreen.h"
#include "ui/imgui/screens/home/HomeWidgets.h"
#include "ui/imgui/screens/home/Homepage.h"
#include "ui/imgui/screens/home/QuickActions.h"
#include "ui/imgui/screens/onboarding/Onboarding.h"
#include "ui/imgui/screens/settings/ThemeManager.h"
#include "ui/imgui/screens/shell/Appearance.h"
#include "ui/imgui/screens/shell/Background.h"
#include "ui/imgui/screens/shell/Compact.h"
#include "ui/imgui/screens/shell/Dialog.h"
#include "ui/imgui/screens/shell/Logo.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/Textures.h"
#include "ui/imgui/screens/theme/ThemeRuntime.h"
#include "ui/imgui/screens/theme/ThemeSounds.h"
#include "app/accounts/Avatars.h"
#include "app/downloads/DownloadSources.h"
#include "app/downloads/ModNames.h"
#include "app/launch/ServerList.h"
#include "app/system/Config.h"
#include "app/system/Customization.h"
#include "app/system/Deletion.h"
#include "app/system/Features.h"
#include "app/system/Language.h"
#include "app/system/Network.h"
#include "app/system/Notices.h"
#include "app/system/Platform.h"
#include "app/system/Services.h"

#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>

#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/value/Bind.h"
#include "ui/imgui/widget/SliderWidget.h"
#include "ui/imgui/widget/SwatchWidget.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace SettingsScreen::detail {

    namespace blb = b_launcher_base;

    namespace {
        using Page::FIELD_H;

        bool dangerButton(const std::string& id, const std::string& text, float x, float y, float w, int glyph,
                          bool blocked) {
            bool hovered = !blocked && NewUi::hit(x, y, w, FIELD_H);
            float lit = UiState::motion(id + "#hover", hovered ? 1.0f : 0.0f, 18.0f);
            uint32_t red = UiTheme::danger() & 0x00FFFFFFu;
            UiRender::roundRect(x, y, w, FIELD_H, 7.0f, red | ((uint32_t) Ui::round(72.0f + 40.0f * lit) << 24));
            UiRender::outline(x, y, w, FIELD_H, 7.0f, red | ((uint32_t) Ui::round(140.0f + 70.0f * lit) << 24));
            float textW = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            if (glyph != 0) {
                float contentW = 10.0f + 6.0f + textW;
                float start = x + (w - contentW) * 0.5f;
                UiWidgets::icon(Ui::glyph(glyph), start + 5.0f, y + FIELD_H * 0.5f, UiTheme::danger(), 10.0f);
                UiRender::textY(text, start + 16.0f, y, FIELD_H, UiTheme::danger(), UiFont::MEDIUM,
                                UiWidgets::TEXT_CONTROL);
            } else {
                UiRender::textY(text, x + (w - textW) * 0.5f, y, FIELD_H, UiTheme::danger(), UiFont::MEDIUM,
                                UiWidgets::TEXT_CONTROL);
            }
            if (!blocked && NewUi::click(x, y, w, FIELD_H)) {
                UiSound::request(UiSound::forLabel(text));
                return true;
            }
            return false;
        }

        std::string fitTail(const std::string& text, float available) {
            return UiFont::fitStart(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, available);
        }

        struct ImageFile {
            const char* id;
            const char* label;
            const char* fallback;
            const char* resetTip;
            std::string path;
            bool busy;
            std::optional<std::filesystem::path> (*pick)(const std::filesystem::path&);
            void (*apply)(const std::string&);
        };

        void imageFileRow(const ImageFile& file, float y, bool blocked) {
            const std::string label = file.label;
            const std::string id = file.id;
            Page::label(label, y);
            float pickX = Page::controlRight() - 27.0f;
            float right = pickX - 8.0f;
            if (!file.path.empty()) {
                float resetX = pickX - 30.0f;
                if (Page::iconButton(id + "Reset", 0xf2ea, file.resetTip, resetX, y + 6.0f, blocked)) {
                    file.apply(std::string());
                }
                right = resetX - 8.0f;
            }
            if (Page::iconButton(id + "Pick", 0xf07c, std::string(I18n::tr("launch.patch.pick_image_title")), pickX,
                                 y + 6.0f, blocked)) {
                std::filesystem::path start =
                        file.path.empty() ? Platform::userDirectory() : blb::path_from_utf8(file.path);
                if (std::optional<std::filesystem::path> picked = file.pick(start)) {
                    file.apply(blb::path_to_utf8(*picked));
                }
            }
            float labelRight = mainX() + 16.0f + UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 16.0f;
            float room = std::max(0.0f, right - labelRight - (file.busy ? 24.0f : 0.0f));
            std::string shown = file.path.empty() ? std::string(file.fallback)
                                                  : fitTail(Platform::display(blb::path_from_utf8(file.path)), room);
            float shownW = UiFont::width(shown, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            UiRender::textY(shown, right - shownW, y, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
            if (file.busy) {
                Page::spinner(right - shownW - 16.0f, y + Page::ROW_H * 0.5f, 7.0f, UiTheme::accent());
            }
        }

        void backgroundFileRow(float y, bool blocked) {
            imageFileRow({"settings#background", I18n::tr("ui.settings.launcher.background_file").data(),
                          I18n::tr(Background::themeImage() ? I18n::key("ui.onboarding.background.theme_image")
                                                            : I18n::key("ui.onboarding.background.default_image"))
                                  .data(),
                          I18n::tr("ui.settings.launcher.reset_background").data(), Background::path(),
                          Background::preparing(), Platform::pickImage, Background::setPath},
                         y, blocked);
        }

        void logoFileRow(float y, bool blocked) {
            imageFileRow({"settings#logo", I18n::tr("ui.settings.launcher.logo").data(),
                          I18n::tr("ui.settings.launcher.default_logo").data(),
                          I18n::tr("ui.settings.launcher.reset_logo").data(), Logo::customPath(), Logo::preparing(),
                          Platform::pickLogo, Logo::setCustomPath},
                         y, blocked);
        }

        constexpr float SOUND_TRACK_W = 160.0f;
        constexpr float SOUND_BAR_H = 4.0f;

        bool soundsExpanded = false;
        bool soundVolumeDragging = false;
        int soundVolumeDragStart = 100;

        struct SoundSlot {
            UiSound::Kind kind;
            const char* id;
            I18n::key_id label;
        };

        constexpr SoundSlot SOUND_SLOTS[UiSound::KIND_COUNT] = {
                {UiSound::PRESS, "press", I18n::key("ui.settings.launcher.sound_press")},
                {UiSound::TICK, "tick", I18n::key("ui.settings.launcher.sound_tick")},
                {UiSound::RELEASE, "release", I18n::key("ui.settings.launcher.sound_release")},
                {UiSound::PAGE, "page", I18n::key("ui.settings.launcher.sound_page")},
                {UiSound::PULSE, "pulse", I18n::key("ui.settings.launcher.sound_pulse")},
        };

        void customSoundsHeaderRow(float y, int rowIndex, int totalRows, bool blocked) {
            const std::string label(I18n::tr("ui.settings.launcher.custom_sounds"));
            float arrowX = Page::controlRight() - 6.0f;
            bool hasCustom = Appearance::hasCustomSoundSettings();
            float resetX = arrowX - 38.0f;
            bool resetHovered = hasCustom && !blocked && NewUi::hit(resetX, y + 6.0f, 28.0f, 28.0f);
            bool rowHovered = !blocked && !resetHovered && NewUi::hit(mainX(), y, mainW(), Page::ROW_H);
            float hoverAmount = UiState::motion("settings#customSounds#hover", rowHovered ? 1.0f : 0.0f, 20.0f);
            if (hoverAmount > 0.001f) {
                UiRender::roundRect(mainX(), y, mainW(), Page::ROW_H, Page::CARD_RADIUS,
                                    UiTheme::overlay(Ui::round(14 * hoverAmount)),
                                    Page::rowCorners(rowIndex, totalRows));
            }
            Page::label(label, y);

            float textRight = arrowX - 14.0f;
            if (hasCustom) {
                if (Page::iconButton("settings#customSoundsResetAll", 0xf2ea,
                                     std::string(I18n::tr("ui.settings.launcher.reset_all_sounds")), resetX, y + 6.0f,
                                     blocked)) {
                    Appearance::resetCustomSounds();
                    UiSound::request(UiSound::RELEASE);
                }
                textRight = resetX - 8.0f;
            }

            UiWidgets::icon(Ui::glyph(soundsExpanded ? 0xf078 : 0xf054), arrowX, y + Page::ROW_H * 0.5f,
                            UiRender::mix(UiTheme::textMuted(), UiTheme::textPrimary(), hoverAmount), 9.0f);

            int customCount = Appearance::customSoundCount();
            int volume = Appearance::uiSoundVolume();
            std::string summary;
            if (customCount > 0 && volume != 100) {
                summary = I18n::trf("ui.settings.launcher.custom_sounds_count", customCount) + " · " +
                        std::to_string(volume) + "%";
            } else if (customCount > 0) {
                summary = I18n::trf("ui.settings.launcher.custom_sounds_count", customCount);
            } else if (volume != 100) {
                summary = std::to_string(volume) + "%";
            } else {
                summary = std::string(I18n::tr("ui.settings.launcher.sound_summary_default"));
            }
            float labelRight = mainX() + 16.0f + UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 16.0f;
            float room = std::max(0.0f, textRight - labelRight);
            std::string shown = UiFont::fitEnd(summary, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, room);
            float shownW = UiFont::width(shown, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            UiRender::textY(shown, textRight - shownW, y, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);

            if (!blocked && !resetHovered && NewUi::click(mainX(), y, mainW(), Page::ROW_H)) {
                soundsExpanded = !soundsExpanded;
                UiSound::request(UiSound::TICK);
            }
        }

        void soundVolumeRow(float y, bool blocked) {
            const std::string label(I18n::tr("ui.settings.launcher.sound_volume"));
            UiRender::textY(label, mainX() + 28.0f, y, Page::ROW_H, UiTheme::textPrimary(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
            float trackX = Page::controlRight() - SOUND_TRACK_W;
            const std::string id = "settings#soundVolume";
            bool wasDragging = soundVolumeDragging;
            if (!wasDragging) {
                soundVolumeDragStart = Appearance::uiSoundVolume();
            }
            auto value = std::make_shared<NumberBinding>(
                    id, [] { return (double) Appearance::uiSoundVolume(); },
                    [](double picked) { Appearance::setUiSoundVolume((int) std::lround(picked)); }, 0.0, 200.0, 5.0,
                    "%");
            SliderWidget widget(id, value);
            widget.compactTrack(trackX, y + (Page::ROW_H - SOUND_BAR_H) * 0.5f, SOUND_TRACK_W);
            widget.block(blocked);
            widget.paint();

            bool nowDragging = NewUi::draggingSlider == id;
            if (!nowDragging && wasDragging && Appearance::uiSoundVolume() != soundVolumeDragStart) {
                UiSound::request(UiSound::TICK);
            }
            soundVolumeDragging = nowDragging;

            int volume = Appearance::uiSoundVolume();
            std::string percentText = std::to_string(volume) + "%";
            float percentW = UiFont::width(percentText, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            float percentX = trackX - 12.0f - percentW;
            UiRender::textY(percentText, percentX, y, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
            if (volume != 100) {
                float resetX = percentX - 34.0f;
                if (Page::iconButton("settings#soundVolumeReset", 0xf2ea,
                                     std::string(I18n::tr("ui.settings.launcher.reset_sound_volume")), resetX, y + 6.0f,
                                     blocked)) {
                    Appearance::setUiSoundVolume(100);
                    UiSound::request(UiSound::TICK);
                }
            }
        }

        void soundSlotRow(const SoundSlot& slot, float y, bool blocked) {
            const std::string label(I18n::tr(slot.label));
            const std::string id = std::string("settings#sound#") + slot.id;
            std::string path = Appearance::customSound(slot.kind);
            UiRender::textY(label, mainX() + 28.0f, y, Page::ROW_H, UiTheme::textPrimary(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);

            float pickX = Page::controlRight() - 27.0f;
            float playX = pickX - 30.0f;
            float right = playX - 8.0f;
            if (!path.empty()) {
                float resetX = playX - 30.0f;
                if (Page::iconButton(id + "Reset", 0xf2ea,
                                     std::string(I18n::tr("ui.settings.launcher.reset_sound")), resetX, y + 6.0f,
                                     blocked)) {
                    Appearance::setCustomSound(slot.kind, std::string());
                    UiSound::request(ThemeSounds::themeSilences(slot.kind) ? UiSound::RELEASE : slot.kind);
                    path.clear();
                }
                right = resetX - 8.0f;
            }

            bool silenced = path.empty() && ThemeSounds::themeSilences(slot.kind);
            float savedAlpha = UiRender::alphaMul;
            if (silenced) {
                UiRender::alphaMul = savedAlpha * 0.45f;
            }
            if (Page::iconButton(id + "Play", 0xf04b, std::string(I18n::tr("ui.settings.launcher.preview_sound")),
                                 playX, y + 6.0f, blocked || silenced)) {
                UiSound::request(slot.kind);
            }
            UiRender::alphaMul = savedAlpha;

            if (Page::iconButton(id + "Pick", 0xf07c, std::string(I18n::tr("ui.settings.launcher.pick_sound")), pickX,
                                 y + 6.0f, blocked)) {
                std::filesystem::path start =
                        path.empty() ? Platform::userDirectory() : blb::path_from_utf8(path);
                if (std::optional<std::filesystem::path> picked = Platform::pickSound(start)) {
                    std::string error;
                    if (Appearance::setCustomSound(slot.kind, blb::path_to_utf8(*picked), &error)) {
                        UiSound::request(slot.kind);
                        path = Appearance::customSound(slot.kind);
                    } else if (!error.empty()) {
                        Notices::add(Notices::Kind::Failed, error, 5000);
                    }
                }
            }

            float labelRight = mainX() + 28.0f + UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 16.0f;
            float room = std::max(0.0f, right - labelRight);
            std::string full;
            std::string shown;
            if (path.empty()) {
                I18n::key_id fallbackKey = ThemeSounds::themeSilences(slot.kind)
                        ? I18n::key("ui.settings.launcher.sound_theme_silent")
                        : ThemeSounds::themeOverrides(slot.kind) ? I18n::key("ui.settings.launcher.sound_theme")
                                                                 : I18n::key("ui.settings.launcher.sound_default");
                shown = UiFont::fitEnd(std::string(I18n::tr(fallbackKey)), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL,
                                       room);
            } else {
                full = Platform::display(blb::path_from_utf8(path));
                shown = fitTail(full, room);
            }
            float shownW = UiFont::width(shown, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            UiRender::textY(shown, right - shownW, y, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
            if (!full.empty() && shown != full && !blocked && NewUi::hit(right - shownW, y, shownW, Page::ROW_H)) {
                Page::tooltip(full, right - shownW, y + 6.0f, shownW, 28.0f);
            }
        }

        int lookCount() {
            int rows = Appearance::backgroundImage() ? 8 : 7;
            if (Appearance::uiSounds()) {
                rows += soundsExpanded ? 7 : 1;
            }
            return rows;
        }

        int windowCount() {
            return Appearance::systemFrameRunning() ? 6 : 7;
        }

        float restartControls(const std::string& id, float right, float labelEnd, float y, bool blocked,
                              std::string& unshown) {
            bool busy = Services::busy();
            std::string text(I18n::tr("ui.settings.launcher.restart_now"));
            float w = Page::buttonWidth(text, 0xf2f1);
            float x = right - w;
            if (Page::button(id, text, x, y + Page::FIELD_Y, w, true, blocked || busy, 0xf2f1) &&
                !Platform::restart()) {
                Notices::add(Notices::Kind::Failed, std::string(I18n::tr("ui.settings.launcher.restart_failed")), 5000);
            }
            std::string hint(I18n::tr(busy ? I18n::key("ui.settings.launcher.restart_busy")
                                           : I18n::key("ui.settings.launcher.restart_to_apply")));
            float hintX = x - 12.0f - UiFont::width(hint, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            if (hintX >= labelEnd) {
                UiRender::textY(hint, hintX, y, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                UiWidgets::TEXT_CONTROL);
                return hintX - 8.0f;
            }
            unshown = hint;
            return x - 8.0f;
        }

        void systemFrameRow(float y, bool blocked) {
            const std::string label(I18n::tr("ui.settings.launcher.system_frame"));
            if (Appearance::systemFrame() != Appearance::systemFrameRunning()) {
                float labelEnd =
                        mainX() + 16.0f + UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 12.0f;
                std::string unshown;
                restartControls("settings#frameRestart", Page::controlRight() - 30.0f - 12.0f, labelEnd, y, blocked,
                                unshown);
            }
            Page::label(label, y);
            toggle(
                    "settings#systemFrame", [] { return Appearance::systemFrame(); },
                    [](bool on) { Appearance::setSystemFrame(on); }, y, blocked);
        }

        void lookRows(float y, bool blocked) {
            Page::label(std::string(I18n::tr("settings.look.language")), y);
            static auto language = [] {
                std::vector<std::pair<std::string, std::string>> opts;
                opts.reserve(Language::OPTIONS.size());
                for (const Language::Option& option : Language::OPTIONS) {
                    opts.emplace_back(option.code, option.labelKey);
                }
                return ModeBinding::mappedTranslated<std::string>(
                        "settings#language", Language::setting, Language::set, std::move(opts),
                        std::string(I18n::trKey("language.auto")));
            }();
            select("settings#language", language, y, blocked);
            y += Page::ROW_H;

            Page::label(std::string(I18n::tr("ui.settings.launcher.accent_color")), y);
            auto accent = std::make_shared<ColorBinding>(
                    "settings#accent", [] { return Appearance::accent(); },
                    [](uint32_t argb) { Appearance::setAccent(argb); });
            accent->resetTo(Appearance::defaultAccent());
            std::string picker = ThemeRuntime::accentPicker();
            accent->opaque = true;
            accent->hueOnly = picker == "hue";
            bool locked = picker == "none";
            float swatchX = Page::controlRight() - 15.0f;
            float savedAlpha = UiRender::alphaMul;
            if (locked) {
                UiRender::alphaMul = savedAlpha * 0.45f;
            }
            SwatchWidget swatch(accent);
            swatch.swatchAt(swatchX, y + Page::SWATCH_Y)
                    .picker(swatchX - 214.0f - 12.0f, y + (accent->hueOnly ? 7.0f : -120.0f))
                    .hoverRing()
                    .block(blocked || locked);
            swatch.paint();
            UiRender::alphaMul = savedAlpha;
            y += Page::ROW_H;

            Page::label(std::string(I18n::tr("ui.onboarding.step.zoom")), y);
            select("settings#zoom",
                   std::make_shared<ModeBinding>(
                           "settings#zoom", [] { return std::to_string(Appearance::zoom()) + "%"; },
                           [](const std::string& option) { Appearance::setZoom(std::atoi(option.c_str())); },
                           [] {
                               std::vector<std::string> options;
                               for (int percent : Appearance::zooms()) {
                                   options.push_back(std::to_string(percent) + "%");
                               }
                               return options;
                           }),
                   y, blocked);
            y += Page::ROW_H;

            Page::label(std::string(I18n::tr("ui.settings.launcher.mod_names")), y);
            static auto modNames = ModeBinding::mappedTranslated<bool>(
                    "settings#modNames", ModNames::original, ModNames::setOriginal,
                    {{false, std::string(I18n::trKey("ui.settings.launcher.mod_names_chinese"))},
                     {true, std::string(I18n::trKey("ui.settings.launcher.mod_names_original"))}});
            select("settings#modNames", modNames, y, blocked);
            y += Page::ROW_H;

            Page::label(std::string(I18n::tr("ui.settings.launcher.account_avatar")), y);
            static auto avatars = ModeBinding::mappedTranslated<Avatars::Style>(
                    "settings#avatars", Avatars::style, Avatars::setStyle,
                    optionPairs<Avatars::Style>(Avatars::STYLE_OPTIONS));
            select("settings#avatars", avatars, y, blocked);
            y += Page::ROW_H;

            Page::label(std::string(I18n::tr("ui.settings.launcher.background_image")), y);
            toggle(
                    "settings#background", [] { return Appearance::backgroundImage(); },
                    [](bool on) { Appearance::setBackgroundImage(on); }, y, blocked);
            y += Page::ROW_H;

            if (Appearance::backgroundImage()) {
                backgroundFileRow(y, blocked);
                y += Page::ROW_H;
            }

            Page::label(std::string(I18n::tr("ui.settings.launcher.ui_sounds")), y);
            toggle(
                    "settings#sounds", [] { return Appearance::uiSounds(); },
                    [](bool on) { Appearance::setUiSounds(on); }, y, blocked);
            if (Appearance::uiSounds()) {
                int headerIndex = Appearance::backgroundImage() ? 8 : 7;
                int totalRows = lookCount();
                y += Page::ROW_H;
                customSoundsHeaderRow(y, headerIndex, totalRows, blocked);
                if (soundsExpanded) {
                    y += Page::ROW_H;
                    UiRender::roundRect(mainX() + 16.0f, y + 8.0f, 2.0f, 6 * Page::ROW_H - 16.0f, 1.0f,
                                        UiTheme::outlineSoft());
                    soundVolumeRow(y, blocked);
                    for (const SoundSlot& slot : SOUND_SLOTS) {
                        y += Page::ROW_H;
                        soundSlotRow(slot, y, blocked);
                    }
                }
            }
        }

        void compactRow(float y, bool blocked) {
            const std::string label(I18n::tr("ui.settings.launcher.compact_mode"));
            Page::label(label, y);
            float labelEnd = mainX() + 16.0f + UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 10.0f;
            Page::tag("Ctrl+M", labelEnd, y, UiTheme::surfaceRaised(), UiTheme::textSecondary(), 7.0f);
            std::string text(I18n::tr("ui.settings.launcher.compact_switch"));
            float w = Page::buttonWidth(text, 0xf422);
            if (Page::button("settings#compact", text, Page::controlRight() - w, y + Page::FIELD_Y, w, false, blocked,
                             0xf422)) {
                Compact::request(true);
            }
        }

        void windowSettingRows(float y, bool blocked) {
            compactRow(y, blocked);
            y += Page::ROW_H;

            Page::label(std::string(I18n::tr("ui.settings.launcher.remember_window")), y);
            toggle(
                    "settings#rememberWindow", [] { return Appearance::rememberWindow(); },
                    [](bool on) { Appearance::setRememberWindow(on); }, y, blocked);
            y += Page::ROW_H;

            Page::label(std::string(I18n::tr("ui.settings.launcher.allow_multiple_instances")), y);
            toggle(
                    "settings#allowMultipleInstances",
                    [] { return Config::data().value("allowMultipleInstances", true); },
                    [](bool on) {
                        Config::data()["allowMultipleInstances"] = on;
                        Config::save();
                        Platform::claimLaunches();
                    },
                    y, blocked);
            y += Page::ROW_H;

            systemFrameRow(y, blocked);
            y += Page::ROW_H;

            textRow(
                    "settings#windowTitle", I18n::tr("ui.settings.builder.window_title").data(),
                    [] { return Appearance::customWindowTitle(); },
                    [](const std::string& value) { Appearance::setWindowTitle(value); }, y, blocked,
                    Appearance::defaultWindowTitle());
            y += Page::ROW_H;

            logoFileRow(y, blocked);
            y += Page::ROW_H;

            if (!Appearance::systemFrameRunning()) {
                textRow(
                        "settings#brandTitle", I18n::tr("ui.settings.builder.brand_title").data(),
                        [] { return Appearance::customBrandTitle(); },
                        [](const std::string& value) { Appearance::setBrandTitle(value); }, y, blocked,
                        Appearance::defaultBrandTitle());
            }
        }

        class SavedServers final : public Choice {
        public:
            SavedServers() : Choice("settings#savedServers") {}

            std::vector<std::string> options() override {
                sync();
                return keys;
            }

            bool selected(const std::string& option) override {
                const ServerList::Server* server = find(option);
                return server != nullptr && matches(*server);
            }

            void choose(const std::string& option) override {
                if (const ServerList::Server* server = find(option)) {
                    HomeWidgets::setServerAddress(server->address);
                    HomeWidgets::setServerName(server->name);
                }
            }

            std::string label() override {
                if (const ServerList::Server* server = find(blb::to_lower(Ui::trim(HomeWidgets::serverAddress())))) {
                    return server->name.empty() ? server->address : server->name;
                }
                return std::string(I18n::tr(
                        ServerList::loading() ? I18n::key("common.loading")
                        : keys.empty()        ? I18n::key("ui.settings.launcher.no_saved_servers")
                                              : I18n::key("ui.settings.launcher.select_server")));
            }

            std::string optionLabel(const std::string& option) override {
                const ServerList::Server* server = find(option);
                return server != nullptr ? (server->name.empty() ? server->address : server->name) : option;
            }

            uint32_t optionImage(const std::string& option) override {
                const ServerList::Server* server = find(option);
                return server != nullptr ? Textures::of(server->icon) : 0;
            }

            std::string optionDetail(const std::string& option) override {
                const ServerList::Server* server = find(option);
                return server != nullptr && !server->name.empty() ? server->address : std::string();
            }

        private:
            bool cached = false;
            unsigned seenRevision = 0;
            std::vector<std::string> keys;
            std::unordered_map<std::string, ServerList::Server> entries;

            void sync() {
                const auto& servers = ServerList::servers();
                unsigned revision = ServerList::revision();
                if (cached && seenRevision == revision) {
                    return;
                }
                keys.clear();
                entries.clear();
                keys.reserve(servers.size());
                entries.reserve(servers.size());
                for (const ServerList::Server& server : servers) {
                    std::string key = blb::to_lower(server.address);
                    if (entries.emplace(key, server).second) {
                        keys.push_back(std::move(key));
                    }
                }
                seenRevision = revision;
                cached = true;
            }

            const ServerList::Server* find(const std::string& option) {
                sync();
                auto found = entries.find(option);
                return found != entries.end() ? &found->second : nullptr;
            }

            static bool matches(const ServerList::Server& server) {
                return blb::to_lower(server.address) == blb::to_lower(Ui::trim(HomeWidgets::serverAddress()));
            }
        };

        void savedServerRow(float y, bool blocked) {
            static auto saved = std::make_shared<SavedServers>();
            Page::label(std::string(I18n::tr("ui.settings.launcher.saved_servers")), y);
            select("settings#savedServers", saved, y, blocked || ServerList::servers().empty());
        }

        int homepageCount() {
            int kind = Homepage::source();
            if (kind == Homepage::SOURCE_NONE) {
                return 2 + (HomeWidgets::enabled(HomeWidgets::LAUNCH) ? 1 : 0) +
                        (HomeWidgets::enabled(HomeWidgets::QUICK) ? 1 : 0) +
                        (HomeWidgets::enabled(HomeWidgets::SERVER) ? 3 : 0);
            }
            return kind == Homepage::SOURCE_FILE || kind == Homepage::SOURCE_URL ? 2 : 1;
        }

        void homepageFileRow(float y, bool blocked) {
            const std::string label(I18n::tr("ui.settings.builder.homepage_file"));
            Page::label(label, y);
            std::string path = Homepage::file();
            float pickX = Page::controlRight() - 27.0f;
            if (Page::iconButton("settings#homepagePick", 0xf07c,
                                 std::string(I18n::tr("ui.settings.launcher.pick_xaml_file")), pickX, y + 6.0f,
                                 blocked)) {
                std::filesystem::path start =
                        path.empty() ? Platform::userDirectory() : blb::path_from_utf8(path).parent_path();
                std::wstring dialogTitle = I18n::trw("ui.settings.launcher.pick_homepage_title");
                std::wstring filterName = I18n::trw("ui.settings.launcher.xaml_files_filter");
                std::vector<std::filesystem::path> picked =
                        Platform::pickFiles(start, dialogTitle.c_str(), filterName.c_str(), L"*.xaml;*.xml;*.txt");
                if (!picked.empty()) {
                    Homepage::setFile(blb::path_to_utf8(picked.front()));
                }
            }
            float right = pickX - 8.0f;
            float labelRight = mainX() + 16.0f + UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 16.0f;
            std::string shown = path.empty()
                    ? std::string(I18n::tr("common.not_selected"))
                    : fitTail(Platform::display(blb::path_from_utf8(path)), std::max(0.0f, right - labelRight));
            float shownW = UiFont::width(shown, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            UiRender::textY(shown, right - shownW, y, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
        }

        void homepageRows(float y, bool blocked) {
            bool homeLocked = Customization::homepageLocked();
            bool lockBlocked = blocked || homeLocked;
            Page::label(std::string(I18n::tr("ui.settings.builder.homepage_content")), y);
            float savedAlpha = UiRender::alphaMul;
            if (homeLocked) {
                UiRender::alphaMul = savedAlpha * 0.45f;
            }
            auto homepageBinding = std::make_shared<ModeBinding>(
                    "settings#homepage", [] { return Homepage::currentOptionId(); },
                    [](const std::string& value) { Homepage::chooseOption(value); },
                    [] { return Homepage::optionIds(); });
            homepageBinding->labelWith([](const std::string& id) { return Homepage::optionLabel(id); });
            select("settings#homepage", homepageBinding, y, lockBlocked);
            UiRender::alphaMul = savedAlpha;
            y += Page::ROW_H;
            if (Homepage::source() == Homepage::SOURCE_NONE) {
                Page::label(std::string(I18n::tr("ui.onboarding.step.home")), y);
                select("settings#homeWidgets", HomeWidgets::choice(), y, blocked);
                if (HomeWidgets::enabled(HomeWidgets::LAUNCH)) {
                    y += Page::ROW_H;
                    Page::label(std::string(I18n::tr("ui.settings.launcher.widget_position")), y);
                    static auto homeAlign = ModeBinding::mappedTranslated<bool>(
                            "settings#homeAlign", HomeWidgets::alignBottom, HomeWidgets::setAlignBottom,
                            {{false, std::string(I18n::trKey("ui.settings.launcher.align_center"))},
                             {true, std::string(I18n::trKey("ui.settings.launcher.align_bottom"))}});
                    select("settings#homeAlign", homeAlign, y, blocked);
                }
                if (HomeWidgets::enabled(HomeWidgets::QUICK)) {
                    y += Page::ROW_H;
                    Page::label(std::string(I18n::tr("launch.keys.vanilla.quick_actions")), y);
                    select("settings#quickActions", QuickActions::choice(), y, blocked);
                }
                if (HomeWidgets::enabled(HomeWidgets::SERVER)) {
                    y += Page::ROW_H;
                    savedServerRow(y, blocked);
                    y += Page::ROW_H;
                    textRow(
                            "settings#serverAddress", I18n::tr("ui.multiplayer.server_address").data(),
                            [] { return HomeWidgets::serverAddress(); },
                            [](const std::string& value) { HomeWidgets::setServerAddress(value); }, y, blocked,
                            I18n::tr("ui.settings.launcher.server_address_hint").data());
                    y += Page::ROW_H;
                    textRow(
                            "settings#serverName", I18n::tr("ui.settings.launcher.server_name").data(),
                            [] { return HomeWidgets::serverName(); },
                            [](const std::string& value) { HomeWidgets::setServerName(value); }, y, blocked,
                            I18n::tr("ui.settings.launcher.server_name_hint").data());
                }
            } else if (Homepage::source() == Homepage::SOURCE_FILE) {
                if (homeLocked) {
                    UiRender::alphaMul = savedAlpha * 0.45f;
                }
                homepageFileRow(y, lockBlocked);
                UiRender::alphaMul = savedAlpha;
            } else if (Homepage::source() == Homepage::SOURCE_URL) {
                if (homeLocked) {
                    UiRender::alphaMul = savedAlpha * 0.45f;
                }
                textRow(
                        "settings#homepageUrl", I18n::tr("ui.settings.launcher.homepage_url").data(),
                        [] { return Homepage::url(); },
                        [](const std::string& value) { Homepage::setUrl(value); }, y, lockBlocked,
                        I18n::tr("common.none").data());
                UiRender::alphaMul = savedAlpha;
            }
        }

        void downloadRows(float y, bool blocked) {
            for (const DownloadSources::KindOption& row : DownloadSources::KINDS) {
                DownloadSources::Kind kind = row.kind;
                std::string id = std::string("settings#source") + row.key;
                Page::label(std::string(I18n::tr(row.label)), y);
                select(id,
                       ModeBinding::mappedTranslated<blb::net::source_order>(
                               id, [kind] { return DownloadSources::order(kind); },
                               [kind](blb::net::source_order value) { DownloadSources::setOrder(kind, value); },
                               optionPairs<blb::net::source_order>(DownloadSources::ORDERS)),
                       y, blocked);
                y += Page::ROW_H;
            }
        }

        void networkRows(float y, bool blocked) {
            Page::label(std::string(I18n::tr("ui.settings.launcher.system_proxy")), y);
            toggle(
                    "settings#systemProxy", [] { return Network::systemProxy(); },
                    [](bool on) { Network::setSystemProxy(on); }, y, blocked);
            y += Page::ROW_H;
            Page::label(std::string(I18n::tr("ui.settings.launcher.offline_launch")), y);
            toggle(
                    "settings#offlineLaunch", [] { return Network::offlineLaunch(); },
                    [](bool on) { Network::setOfflineLaunch(on); }, y, blocked);
        }

        void confirmReset() {
            Dialog::open("settings#resetAll", 480.0f, 186.0f, [](float x, float y, float w, float h) {
                UiRender::textY(std::string(I18n::tr("ui.settings.launcher.reset_dialog_title")), x + 20.0f, y + 20.0f,
                                26.0f, UiTheme::textPrimary(), UiFont::MEDIUM, 16.0f);
                float lineY = y + 56.0f;
                for (I18n::key_id lineKey : {I18n::key("ui.settings.launcher.reset_dialog_line1"),
                                             I18n::key("ui.settings.launcher.reset_dialog_line2")}) {
                    for (const std::string& wrapped :
                         UiFont::wrap(std::string(I18n::tr(lineKey)), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL,
                                      w - 40.0f)) {
                        UiRender::textY(wrapped, x + 20.0f, lineY, 20.0f, UiTheme::textMuted(), UiFont::MEDIUM,
                                        UiWidgets::TEXT_CONTROL);
                        lineY += 20.0f;
                    }
                }
                float buttonY = y + h - 20.0f - Page::FIELD_H;
                std::string cancelText(I18n::tr("common.cancel"));
                std::string confirmText(I18n::tr("ui.settings.launcher.reset_and_restart"));
                float confirmW = std::max(104.0f, Page::buttonWidth(confirmText, 0xf2f1));
                float cancelW = std::max(72.0f, Page::buttonWidth(cancelText));
                float confirmX = x + w - 20.0f - confirmW;
                float cancelX = confirmX - 12.0f - cancelW;
                if (Page::button("settings#resetAll#cancel", cancelText, cancelX, buttonY, cancelW, false, false)) {
                    Dialog::close();
                    return;
                }
                if (dangerButton("settings#resetAll#confirm", confirmText, confirmX, buttonY, confirmW, 0xf2f1,
                                 false)) {
                    Dialog::close();
                    if (!Config::reset()) {
                        Notices::add(Notices::Kind::Failed,
                                     std::string(I18n::tr("ui.settings.launcher.reset_save_failed")), 5000);
                        return;
                    }
                    if (!Platform::restart()) {
                        Notices::add(Notices::Kind::Failed,
                                     std::string(I18n::tr("ui.settings.launcher.restart_failed")), 5000);
                    }
                }
            });
        }

        void guideRow(float y, bool blocked) {
            const std::string label(I18n::tr("ui.settings.launcher.onboarding_guide"));
            const std::string text(I18n::tr("ui.settings.launcher.start_guide"));
            Page::label(label, y);
            float w = Page::buttonWidth(text, 0xf0d0);
            float x = Page::controlRight() - w;
            if (Page::button("settings#guide", text, x, y + Page::FIELD_Y, w, false, blocked, 0xf0d0)) {
                Onboarding::start();
            }
        }

        void resetRow(float y, bool blocked) {
            const std::string label(I18n::tr("ui.settings.launcher.reset_launcher_options"));
            const std::string text(I18n::tr("ui.settings.launcher.reset_and_restart"));
            Page::label(label, y);
            float w = Page::buttonWidth(text, 0xf2f1);
            float x = Page::controlRight() - w;
            if (dangerButton("settings#resetAll", text, x, y + Page::FIELD_Y, w, 0xf2f1, blocked || Services::busy())) {
                confirmReset();
            }
        }

        void deleteModeRow(float y, bool blocked) {
            Page::label(std::string(I18n::tr("ui.settings.launcher.delete_mode")), y);
            static auto mode = ModeBinding::mappedTranslated<Deletion::Mode>(
                    "settings#deleteMode", Deletion::mode, Deletion::setMode,
                    {{Deletion::Mode::Recycle, std::string(I18n::trKey("common.move_to_recycle_bin"))},
                     {Deletion::Mode::Permanent, std::string(I18n::trKey("ui.settings.launcher.delete_permanent"))}});
            select("settings#deleteMode", mode, y, blocked);
        }

        void deleteConfirmRow(float y, bool blocked) {
            Page::label(std::string(I18n::tr("ui.settings.launcher.delete_confirm")), y);
            toggle(
                    "settings#deleteConfirm", [] { return Deletion::confirmPermanent(); },
                    [](bool on) { Deletion::setConfirmPermanent(on); }, y, blocked);
        }
    }

    void drawLook(bool covered) {
        int look = lookCount();
        int theme = ThemeManager::settingCount();
        int display = ThemeManager::displayCount();
        float contentH = look * Page::ROW_H + Page::GAP + Page::CAPTION_H + display * Page::ROW_H;
        if (theme > 0) {
            contentH += Page::GAP + Page::CAPTION_H + theme * Page::ROW_H;
        }
        Page::Scroll body("settings#look", Page::top(), MainWindow::height() - 14.0f, contentH);
        bool outside = body.begin();
        bool blocked = outside || covered;
        float y = body.top - body.offset;
        Page::card(y, look);
        lookRows(y, blocked);
        y += look * Page::ROW_H + Page::GAP;
        if (theme > 0) {
            Page::caption(std::string(I18n::tr("ui.settings.launcher.theme_settings")), y);
            y += Page::CAPTION_H;
            Page::card(y, theme);
            ThemeManager::settingRows(mainX(), mainW(), y, blocked);
            y += theme * Page::ROW_H + Page::GAP;
        }
        Page::caption(std::string(I18n::tr("ui.settings.launcher.theme_preferences")), y);
        y += Page::CAPTION_H;
        Page::card(y, display);
        ThemeManager::displayRows(mainX(), mainW(), y, blocked);
        body.end();
    }

    void drawWindow(bool covered) {
        cardPage("settings#window", windowCount(), covered, windowSettingRows);
    }

    void drawHome(bool covered) {
        cardPage("settings#home", homepageCount(), covered, homepageRows);
    }

    void drawNetwork(bool covered) {
        float contentH = 2 * Page::CAPTION_H + 6 * Page::ROW_H + Page::GAP;
        Page::Scroll body("settings#network", Page::top(), MainWindow::height() - 14.0f, contentH);
        bool outside = body.begin();
        bool blocked = outside || covered;
        float y = body.top - body.offset;
        Page::caption(std::string(I18n::tr("ui.settings.launcher.download_sources")), y);
        Page::card(y + Page::CAPTION_H, 4);
        downloadRows(y + Page::CAPTION_H, blocked);
        y += Page::CAPTION_H + 4 * Page::ROW_H + Page::GAP;
        Page::caption(std::string(I18n::tr("ui.settings.launcher.network")), y);
        Page::card(y + Page::CAPTION_H, 2);
        networkRows(y + Page::CAPTION_H, blocked);
        body.end();
    }

    void graphicsBackendRow(float y, bool blocked) {
        Page::label(std::string(I18n::tr("ui.settings.launcher.graphics_backend")), y);
        static auto backendBinding = [] {
            std::vector<std::pair<UiGfx::BackendId, std::string>> opts;
            for (UiGfx::BackendId id : UiGfx::selectableBackends(UiGfx::currentHostPlatform())) {
                opts.emplace_back(id, UiGfx::backendLocaleKey(id));
            }
            return ModeBinding::mappedTranslated<UiGfx::BackendId>(
                    "settings#graphicsBackend", GfxApp::configuredBackend, GfxApp::setConfiguredBackend,
                    std::move(opts), std::string(I18n::trKey("ui.settings.launcher.graphics_auto")));
        }();
        select("settings#graphicsBackend", backendBinding, y, blocked);
    }

    void graphicsStatusRow(float y, bool blocked) {
        const std::string label(I18n::tr("ui.settings.launcher.graphics_active"));
        Page::label(label, y);
        std::string activeName(I18n::tr(UiGfx::backendLocaleKey(UiGfx::runningBackend())));
        if (GfxApp::hasCliOverride()) {
            activeName = I18n::trf("ui.settings.launcher.graphics_cli_override", activeName);
        }
        float labelEnd = mainX() + 16.0f + UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 12.0f;
        float right = Page::controlRight();
        if (GfxApp::restartPending()) {
            std::string unshown;
            right = restartControls("settings#graphicsRestart", right, labelEnd, y, blocked, unshown);
            float nameW = UiFont::width(activeName, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            if (right - nameW >= labelEnd) {
                UiRender::textY(activeName, right - nameW, y, Page::ROW_H, UiTheme::textSecondary(), UiFont::MEDIUM,
                                UiWidgets::TEXT_CONTROL);
            }
            return;
        }
        float nameW = UiFont::width(activeName, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
        UiRender::textY(activeName, right - nameW, y, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                        UiWidgets::TEXT_CONTROL);
    }

    void drawAdvanced(bool covered) {
        constexpr int rows = 2;
        float contentH = 3 * Page::CAPTION_H + 6 * Page::ROW_H + 2 * Page::GAP;
        Page::Scroll body("settings#advanced", Page::top(), MainWindow::height() - 14.0f, contentH);
        bool outside = body.begin();
        bool blocked = outside || covered;
        float y = body.top - body.offset;
        Page::caption(std::string(I18n::tr("ui.settings.launcher.graphics_rendering")), y);
        Page::card(y + Page::CAPTION_H, rows);
        graphicsBackendRow(y + Page::CAPTION_H, blocked);
        graphicsStatusRow(y + Page::CAPTION_H + Page::ROW_H, blocked);
        y += Page::CAPTION_H + rows * Page::ROW_H + Page::GAP;
        Page::caption(std::string(I18n::tr("ui.settings.launcher.deletion_settings")), y);
        Page::card(y + Page::CAPTION_H, rows);
        deleteModeRow(y + Page::CAPTION_H, blocked);
        deleteConfirmRow(y + Page::CAPTION_H + Page::ROW_H, blocked);
        y += Page::CAPTION_H + rows * Page::ROW_H + Page::GAP;
        Page::caption(std::string(I18n::tr("ui.settings.launcher.guide_and_reset")), y);
        Page::card(y + Page::CAPTION_H, rows);
        guideRow(y + Page::CAPTION_H, blocked);
        resetRow(y + Page::CAPTION_H + Page::ROW_H, blocked);
        body.end();
    }

    void drawFeatures(bool covered) {
        static constexpr I18n::key_id captions[3] = {
                I18n::key("ui.settings.launcher.features_pages"),
                I18n::key("ui.settings.builder.section_features"),
                I18n::key("ui.settings.launcher.features_sections"),
        };
        std::vector<const Features::Info*> groups[3];
        for (const Features::Info& info : Features::all()) {
            groups[info.group].push_back(&info);
        }
        float contentH = Page::CAPTION_H + Page::ROW_H;
        for (const auto& group : groups) {
            contentH += Page::CAPTION_H + (float) group.size() * Page::ROW_H + Page::GAP;
        }
        Page::Scroll body("settings#features", Page::top(), MainWindow::height() - 14.0f, contentH);
        bool outside = body.begin();
        bool blocked = outside || covered;
        float y = body.top - body.offset;
        for (int g = 0; g < 3; g++) {
            Page::caption(std::string(I18n::tr(captions[g])), y);
            y += Page::CAPTION_H;
            Page::card(y, (int) groups[g].size());
            for (const Features::Info* info : groups[g]) {
                Page::label(std::string(I18n::tr(info->label)), y);
                Features::Feature id = info->id;
                if (Features::locked(id)) {
                    std::string tag(I18n::tr("ui.settings.launcher.locked"));
                    float w = UiFont::width(tag, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + 12.0f;
                    Page::tag(tag, Page::controlRight() - w, y, UiTheme::surfaceRaised(), UiTheme::textMuted());
                } else {
                    toggle(
                            std::string("settings#feature#") + info->key, [id] { return !Features::hidden(id); },
                            [id](bool on) { Features::setHidden(id, !on); }, y, blocked);
                }
                y += Page::ROW_H;
            }
            y += Page::GAP;
        }
        Page::caption(std::string(I18n::tr("ui.settings.launcher.custom_edition")), y);
        y += Page::CAPTION_H;
        Page::card(y, 1);
        if (Page::navRow("settings#makePack", std::string(I18n::tr("ui.settings.builder.title")), "", y,
                         blocked, Page::rowCorners(0, 1), 0xf552)) {
            showLauncherBuilder();
        }
        body.end();
    }
}
