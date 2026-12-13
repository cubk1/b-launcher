#include "ui/imgui/screens/instances/InstancePage.h"
#include "app/system/Features.h"
#include "app/accounts/Accounts.h"
#include "app/system/Catalog.h"
#include "app/launch/Game.h"
#include "app/launch/GameOptions.h"
#include "app/launch/KeyBinds.h"
#include "ui/imgui/screens/shell/Icons.h"
#include "ui/imgui/screens/instances/InstanceExport.h"
#include "ui/imgui/screens/instances/InstancePackUpdate.h"
#include "ui/imgui/screens/instances/InstanceMods.h"
#include "ui/imgui/screens/instances/InstancePlaceholders.h"
#include "ui/imgui/screens/instances/InstanceScreenshots.h"
#include "app/instances/Exports.h"
#include "app/instances/PackUpdates.h"
#include "app/instances/Screenshots.h"
#include "ui/imgui/screens/instances/InstanceShortcut.h"
#include "app/instances/InstanceSettings.h"
#include "app/instances/Installer.h"
#include "app/launch/LaunchDefaults.h"
#include "app/system/Deletion.h"
#include "ui/imgui/screens/instances/DeleteDialogs.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "app/instances/Mods.h"
#include "ui/imgui/screens/instances/NewInstanceScreen.h"
#include "ui/imgui/screens/settings/GameOptionRows.h"
#include "ui/imgui/screens/settings/KeyBindEditor.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/Textures.h"
#include "app/system/Pixels.h"
#include "app/launch/Patches.h"
#include "app/system/Platform.h"

#include "ui/imgui/menu/MenuItems.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiPageTransition.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/value/Bind.h"
#include "ui/imgui/widget/SelectWidget.h"
#include <span>
#include "ui/imgui/widget/TextFieldWidget.h"
#include "ui/imgui/widget/ToggleWidget.h"

#include <core/auth/yggdrasil.hpp>
#include <core/base/i18n.hpp>
#include <core/base/fs.hpp>
#include <core/base/strings.hpp>
#include <core/modpack/modpack.hpp>

#include "imgui.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cwctype>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

namespace InstancePage {

    namespace blb = b_launcher_base;
    using Settings = blb::instance::instance_settings;

    namespace {
        using InstanceSettings::automaticMemory;
        using InstanceSettings::isJava;
        using InstanceSettings::isolatedByDefault;
        using InstanceSettings::JavaOption;
        using InstanceSettings::javaOptions;
        using InstanceSettings::joinEnvironment;
        using InstanceSettings::parseMegabytes;
        using InstanceSettings::parseSize;
        using InstanceSettings::splitEnvironment;

        const char* const RENAME_OWNER = "instance#rename";
        using Page::FIELD_H;
        constexpr float WIDE_FIELD = 300.0f;
        constexpr float SELECT_W = 180.0f;
        constexpr int TEXT_LIMIT = 1024;

        constexpr int SECTION_MAIN = 0;
        constexpr int SECTION_ADVANCED = 1;
        constexpr int SECTION_MODS = 2;
        constexpr int SECTION_EXPORT = 3;
        constexpr int SECTION_SHORTCUT = 4;
        constexpr int SECTION_SCREENSHOTS = 5;
        constexpr int SECTION_KEYS = 6;
        constexpr int SECTION_PACK = 7;
        constexpr int SECTION_PLACEHOLDERS = 8;
        PageTransition sections(SECTION_MAIN);
        std::string sectionKey;
        bool screenshotsFromHome = false;
        int placeholdersReturn = SECTION_MAIN;

        void openPlaceholders(int returnTo) {
            placeholdersReturn = returnTo;
            sections.go(SECTION_PLACEHOLDERS);
        }

        std::string renaming;
        std::string renameText;

        const char* const AUTO_JAVA_ID = "\x01auto";
        const char* const BROWSE_JAVA_ID = "\x01browse";
        const char* const FOLLOW_ACCOUNT_ID = "\x01follow";

        constexpr uint32_t MEMORY_STEP = 256;
        constexpr uint32_t MEMORY_MIN = 512;
        float memoryBarX() {
            return Page::left() + 100.0f;
        }

        float choiceWidth(Choice& choice, float minimum, float maximum) {
            float widest = 0.0f;
            for (const std::string& option : choice.options()) {
                widest = std::max(widest,
                                  UiFont::width(choice.optionLabel(option), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL));
            }
            return std::clamp(widest + 30.0f, minimum, maximum);
        }

        std::string fitEnd(const std::string& text, float available, float size) {
            return UiFont::fitEnd(text, UiFont::MEDIUM, size, available);
        }

        uint32_t fade(uint32_t argb, float amount) {
            uint32_t alpha = (uint32_t) std::lround(((argb >> 24) & 0xFFu) * UiRender::saturate(amount));
            return (alpha << 24) | (argb & 0x00FFFFFFu);
        }

        uint32_t warning() {
            return UiTheme::warning();
        }

        std::string followIsolationLabel(const std::string& id) {
            const Instances::Entry* entry = Instances::find(id);
            bool isolated = entry != nullptr && isolatedByDefault(*entry);
            return I18n::trf("ui.instances.page.follow_default",
                             I18n::tr(isolated ? I18n::key("ui.instances.page.isolated")
                                               : I18n::key("ui.instances.page.shared_minecraft")));
        }

        void commitRename(const std::string& text) {
            std::string from = renaming;
            renaming.clear();
            const Instances::Entry* entry = Instances::find(from);
            if (entry == nullptr || text == entry->info.id) {
                return;
            }
            std::string problem = Instances::checkId(entry->source, text);
            if (!problem.empty()) {
                Instances::notify(problem, true);
                return;
            }
            std::string to = Instances::keyOf(entry->source, text);
            Instances::rename(from, text, [from, to](const std::string& error) {
                if (error.empty()) {
                    MainWindow::renamed(from, to);
                }
            });
        }

        std::shared_ptr<TextBinding> renameValue() {
            static std::shared_ptr<TextBinding> value = [] {
                auto binding = std::make_shared<TextBinding>(
                        RENAME_OWNER, [] { return renameText; }, [](const std::string& text) { commitRename(text); },
                        std::string());
                binding->hintKey("ui.instances.page.instance_name");
                binding->limit = 128;
                return binding;
            }();
            return value;
        }

        void copy(const std::string& key) {
            const Instances::Entry* entry = Instances::find(key);
            if (entry == nullptr) {
                return;
            }
            std::string target = Instances::freeId(entry->source, entry->info.id + "-copy");
            std::string targetKey = Instances::keyOf(entry->source, target);
            Instances::duplicate(key, target, [targetKey](const std::string& error) {
                if (error.empty()) {
                    Instances::select(targetKey);
                }
            });
        }

        std::string neighbourOf(const std::string& key) {
            const std::vector<Instances::Entry>& list = Instances::list();
            for (size_t i = 0; i < list.size(); i++) {
                if (list[i].key == key) {
                    return i + 1 < list.size() ? list[i + 1].key : (i > 0 ? list[i - 1].key : std::string());
                }
            }
            return {};
        }

        void remove(const std::string& key) {
            const Instances::Entry* found = Instances::find(key);
            if (found == nullptr) {
                return;
            }
            std::string name = found->info.id;
            std::filesystem::path folder = found->info.directory;
            std::string neighbour = neighbourOf(key);
            bool current = Instances::selected() == key;
            auto settled = [neighbour, current](bool removed) {
                if (removed && current) {
                    Instances::select(neighbour);
                }
            };

            std::vector<std::string> notes;
            std::vector<std::string> children = Instances::dependents(key);
            if (!children.empty()) {
                std::string list;
                std::string sep(I18n::tr("common.list_separator"));
                for (const std::string& child : children) {
                    list += (list.empty() ? std::string() : sep) + child;
                }
                notes.push_back(I18n::trf(children.size() == 1 ? I18n::key("ui.instances.page.dependents_note_one")
                                                               : I18n::key("ui.instances.page.dependents_note"),
                                          children.size(), list));
            }
            if (Deletion::mode() == Deletion::Mode::Permanent) {
                DeleteDialogs::openInstance(name, notes, [key, settled] {
                    Instances::removePermanent(key, [settled](const std::string& error) { settled(error.empty()); });
                });
                return;
            }
            Instances::removeToRecycle(key, [key, name, folder, settled](const Instances::Removal& removal) {
                if (removal.ok) {
                    settled(true);
                    return;
                }
                if (removal.needsPermanent) {
                    DeleteDialogs::openInstanceRecycleFailed(
                            name, removal.reason, removal.tooLarge, folder, [key, settled] {
                                Instances::removePermanent(key, [settled](const std::string& error) {
                                    settled(error.empty());
                                });
                            });
                }
            });
        }

#if !defined(__APPLE__)
        void openShortcut(const std::string& key) {
            if (Instances::find(key) == nullptr) {
                return;
            }
            MainWindow::openVersionSettings(key);
            sectionKey = key;
            if (sections.page != SECTION_SHORTCUT) {
                sections.go(SECTION_SHORTCUT);
            }
        }
#endif

        bool sameFolder(const std::string& id) {
            const Instances::Entry* entry = Instances::find(id);
            if (entry == nullptr) {
                return false;
            }
            std::error_code error;
            if (std::filesystem::equivalent(entry->gameDirectory, entry->info.directory, error)) {
                return true;
            }
            std::filesystem::path game = entry->gameDirectory.lexically_normal();
            std::filesystem::path version = entry->info.directory.lexically_normal();
            return blb::fs::path_key(game / "") == blb::fs::path_key(version / "");
        }

        std::string owner(const std::string& id, const char* field) {
            return "instance#" + id + "#" + field;
        }

        void edit(const std::string& id, const std::function<void(Settings&)>& change) {
            Instances::editSettings(id, change);
        }

        const Settings* settingsOf(const std::string& id) {
            const Instances::Entry* entry = Instances::find(id);
            return entry != nullptr ? &entry->info.settings : nullptr;
        }

        std::shared_ptr<TextBinding> textSetting(const std::string& id, const char* field,
                                                 const std::string& placeholder,
                                                 std::function<std::string(const Settings&)> read,
                                                 std::function<void(Settings&, const std::string&)> write) {
            auto binding = std::make_shared<TextBinding>(
                    owner(id, field),
                    [id, read] {
                        const Settings* settings = settingsOf(id);
                        return settings != nullptr ? read(*settings) : std::string();
                    },
                    [id, write](const std::string& value) {
                        edit(id, [&](Settings& settings) { write(settings, value); });
                    },
                    placeholder);
            binding->limit = TEXT_LIMIT;
            return binding;
        }

        std::shared_ptr<TextBinding> textSettingKey(const std::string& id, const char* field,
                                                    const char* placeholderKey,
                                                    std::function<std::string(const Settings&)> read,
                                                    std::function<void(Settings&, const std::string&)> write) {
            auto binding = textSetting(id, field, std::string(), std::move(read), std::move(write));
            binding->hintKey(placeholderKey);
            return binding;
        }

        void textField(const std::shared_ptr<TextValue>& value, float x, float rowY, float w, bool blocked) {
            float y = rowY + Page::FIELD_Y;
            TextFieldWidget field(value);
            field.box(x, y, w, FIELD_H).bounds(x, y, w, FIELD_H).block(blocked);
            field.paint();
        }

        void placeholderTextRow(const std::string& id, const char* field, const std::string& label,
                                const std::shared_ptr<TextValue>& value, float rowY, bool blocked) {
            Page::label(label, rowY);
            float labelEnd =
                    Page::left() + 16.0f + UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 12.0f;
            float fieldW = std::min(WIDE_FIELD, std::max(120.0f, Page::controlRight() - labelEnd - 34.0f));
            float fieldX = Page::controlRight() - fieldW;
            if (Page::iconButton(owner(id, field) + "#placeholders", 0xf02b,
                                 std::string(I18n::tr("ui.instances.placeholders.title")), fieldX - 34.0f,
                                 rowY + (Page::ROW_H - 28.0f) * 0.5f, blocked)) {
                openPlaceholders(SECTION_MAIN);
            }
            textField(value, fieldX, rowY, fieldW, blocked);
        }

        void select(const std::string& id, const std::shared_ptr<Choice>& choice, float x, float rowY, float w,
                    bool blocked) {
            SelectWidget widget(id, choice);
            widget.bounds(x, rowY + Page::FIELD_Y, w, FIELD_H).block(blocked);
            widget.paint();
        }

        void toggle(const std::string& id, const char* field, std::function<bool(const Settings&)> read,
                    std::function<void(Settings&, bool)> write, float rowY, bool blocked) {
            auto flag = std::make_shared<FlagBinding>(
                    owner(id, field),
                    [id, read] {
                        const Settings* settings = settingsOf(id);
                        return settings != nullptr && read(*settings);
                    },
                    [id, write](bool value) { edit(id, [&](Settings& settings) { write(settings, value); }); });
            ToggleWidget widget(owner(id, field), flag, true);
            widget.bounds(Page::controlRight() - 30.0f, rowY + (Page::ROW_H - 18.0f) * 0.5f, 30.0f, 18.0f)
                    .hitArea(Page::left(), rowY, Page::width(), Page::ROW_H)
                    .block(blocked);
            widget.paint();
        }

        std::shared_ptr<ModeBinding> optionSetting(const std::string& id, const char* field,
                                                   std::span<const InstanceSettings::Choice> options,
                                                   std::string Settings::* member) {
            auto binding = std::make_shared<ModeBinding>(
                    owner(id, field),
                    [id, options, member] {
                        const Settings* settings = settingsOf(id);
                        std::string key = settings != nullptr ? settings->*member : std::string();
                        for (const InstanceSettings::Choice& option : options) {
                            if (key == option.key) {
                                return std::string(option.label);
                            }
                        }
                        for (const InstanceSettings::Choice& option : options) {
                            if (*option.key == 0) {
                                return std::string(option.label);
                            }
                        }
                        return std::string(options.front().label);
                    },
                    [id, options, member](const std::string& label) {
                        for (const InstanceSettings::Choice& option : options) {
                            if (label == option.label) {
                                edit(id, [&](Settings& settings) { settings.*member = option.key; });
                            }
                        }
                    },
                    [options] {
                        std::vector<std::string> labels;
                        for (const InstanceSettings::Choice& option : options) {
                            labels.push_back(option.label);
                        }
                        return labels;
                    });
            binding->labelWith([](const std::string& key) { return std::string(I18n::tr(key)); });
            return binding;
        }

        std::shared_ptr<ModeBinding> optionalSetting(const std::string& id, const char* field,
                                                     std::optional<bool> Settings::* member,
                                                     std::function<std::string()> followLabel, I18n::key_id onKey,
                                                     I18n::key_id offKey) {
            auto binding = std::make_shared<ModeBinding>(
                    owner(id, field),
                    [id, member] {
                        const Settings* current = settingsOf(id);
                        if (current == nullptr || !(current->*member)) return std::string("follow");
                        return std::string(*(current->*member) ? "on" : "off");
                    },
                    [id, member](const std::string& option) {
                        edit(id, [&](Settings& settings) {
                            auto& value = settings.*member;
                            if (option == "follow")
                                value.reset();
                            else
                                value = option == "on";
                        });
                    },
                    [] { return std::vector<std::string>{"follow", "on", "off"}; });
            binding->labelWith([follow = std::move(followLabel), onKey, offKey](const std::string& option) {
                if (option == "on") return std::string(I18n::tr(onKey));
                if (option == "off") return std::string(I18n::tr(offKey));
                return follow();
            });
            return binding;
        }

        std::string javaOptionId(const Settings& settings, const std::vector<JavaOption>& options) {
            if (!settings.java) {
                return AUTO_JAVA_ID;
            }
            const std::vector<blb::java::java_installation>& list = Catalog::java().list;
            for (size_t i = 0; i < list.size() && i < options.size(); i++) {
                if (isJava(*settings.java, list[i])) {
                    return options[i].label;
                }
            }
            return Platform::display(*settings.java);
        }

        void javaRow(const Instances::Entry& entry, float rowY, bool blocked) {
            const std::string& id = entry.key;
            const Settings& settings = entry.info.settings;
            const Catalog::JavaList& javas = Catalog::java();
            static std::set<std::string> checked;
            if (settings.java && javas.status != Catalog::Status::Loading &&
                checked.insert(blb::path_to_utf8(*settings.java)).second &&
                std::none_of(javas.list.begin(), javas.list.end(),
                             [&](const blb::java::java_installation& java) { return isJava(*settings.java, java); })) {
                Catalog::addJava(*settings.java);
            }

            Page::label("Java", rowY);
            auto choice = std::make_shared<ModeBinding>(
                    owner(id, "java"),
                    [id] {
                        const Settings* current = settingsOf(id);
                        return current != nullptr ? javaOptionId(*current, javaOptions()) : std::string(AUTO_JAVA_ID);
                    },
                    [id](const std::string& option) {
                        if (option == AUTO_JAVA_ID) {
                            edit(id, [](Settings& s) { s.java.reset(); });
                            return;
                        }
                        if (option == BROWSE_JAVA_ID) {
                            const Settings* current = settingsOf(id);
                            std::filesystem::path initial =
                                    current != nullptr && current->java ? *current->java : std::filesystem::path();
                            if (std::optional<std::filesystem::path> picked = Platform::pickJava(initial)) {
                                std::filesystem::path chosen = *picked;
                                edit(id, [&](Settings& s) { s.java = chosen; });
                                Catalog::addJava(chosen);
                            }
                            return;
                        }
                        for (const JavaOption& java : javaOptions()) {
                            if (java.label == option) {
                                std::filesystem::path chosen = java.path;
                                edit(id, [&](Settings& s) { s.java = chosen; });
                                return;
                            }
                        }
                    },
                    [id] {
                        std::vector<JavaOption> options = javaOptions();
                        std::vector<std::string> labels{AUTO_JAVA_ID};
                        for (const JavaOption& option : options) {
                            labels.push_back(option.label);
                        }
                        if (const Settings* current = settingsOf(id)) {
                            std::string label = javaOptionId(*current, options);
                            if (std::find(labels.begin(), labels.end(), label) == labels.end()) {
                                labels.push_back(label);
                            }
                        }
                        labels.push_back(BROWSE_JAVA_ID);
                        return labels;
                    });
            choice->labelWith([](const std::string& option) {
                if (option == AUTO_JAVA_ID) return std::string(I18n::tr("ui.instances.page.auto_java"));
                if (option == BROWSE_JAVA_ID) return std::string(I18n::tr("ui.instances.page.browse"));
                return option;
            });
            float selectX = Page::controlRight() - WIDE_FIELD;
            SelectWidget widget("instance#java", choice);
            widget.bounds(selectX, rowY + Page::FIELD_Y, WIDE_FIELD, FIELD_H).block(blocked);
            widget.paint();
            if (javas.status == Catalog::Status::Loading) {
                Page::spinner(selectX - 16.0f, rowY + Page::ROW_H * 0.5f, 7.0f, UiTheme::accent());
            }
            if (!blocked && !widget.showing() && NewUi::hit(selectX, rowY + Page::FIELD_Y, WIDE_FIELD, FIELD_H)) {
                Page::tooltip(settings.java ? Platform::display(*settings.java)
                                            : std::string(I18n::tr("ui.instances.page.auto_java_tooltip")),
                              selectX, rowY + Page::FIELD_Y, WIDE_FIELD, FIELD_H);
            }
        }

        const Platform::Memory& memoryNow() {
            static Platform::Memory memory = Platform::memory();
            static double readAt = ImGui::GetTime();
            double now = ImGui::GetTime();
            if (now - readAt >= 1.0) {
                memory = Platform::memory();
                readAt = now;
            }
            return memory;
        }

        uint32_t allocationOf(const Settings& settings, uint32_t totalMb) {
            return settings.max_memory_mb != 0 ? settings.max_memory_mb : automaticMemory(totalMb);
        }

        std::string gigabytes(uint32_t mb, bool unit = true) {
            char text[32];
            std::snprintf(text, sizeof(text), unit ? "%.1f GB" : "%.1f", mb / 1024.0);
            return text;
        }

        void memoryCaption(const Instances::Entry& entry, float y) {
            Page::caption(std::string(I18n::tr("launch.crash.detail.memory")), y);
            const Platform::Memory& memory = memoryNow();
            uint32_t used = memory.totalMb - std::min(memory.availableMb, memory.totalMb);
            uint32_t allocation = allocationOf(entry.info.settings, memory.totalMb);
            bool running = Game::state(entry.key) != Game::State::Idle;
            std::string text;
            uint32_t color;
            if (!running && allocation > memory.availableMb) {
                text = I18n::trf("ui.instances.page.memory_exceeds_available",
                                 gigabytes(allocation - memory.availableMb));
                color = warning();
            } else {
                text = I18n::trf("ui.instances.page.memory_used", gigabytes(used, false), gigabytes(memory.totalMb));
                color = UiTheme::textMuted();
            }
            float w = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            UiRender::textY(text, Page::right() - 2.0f - w, y + 2.0f, 16.0f, color, UiFont::MEDIUM,
                            UiWidgets::TEXT_SMALL);
        }

        void memoryBar(const std::string& id, float x, float rowY, float w, bool blocked) {
            const Platform::Memory& memory = memoryNow();
            const Settings* settings = settingsOf(id);
            if (settings == nullptr) {
                return;
            }
            uint32_t maximum = settings->max_memory_mb;
            float total = (float) std::max(memory.totalMb, 1024u);
            const float barH = 6.0f;
            const float radius = barH * 0.5f;
            float barY = rowY + (Page::ROW_H - barH) * 0.5f;
            std::string slider = owner(id, "memoryBar");

            bool hovered = !blocked && NewUi::hit(x - 8.0f, rowY + 6.0f, w + 16.0f, Page::ROW_H - 12.0f);
            if (hovered && NewUi::pendingClick && !NewUi::clickConsumed) {
                NewUi::clickConsumed = true;
                NewUi::draggingSlider = slider;
            }
            bool dragging = NewUi::draggingSlider == slider;
            if (dragging) {
                uint32_t top = std::max(MEMORY_MIN, memory.totalMb / MEMORY_STEP * MEMORY_STEP);
                float fraction = UiRender::saturate((NewUi::mouseX - x) / w);
                uint32_t value = (uint32_t) std::lround(fraction * total / MEMORY_STEP) * MEMORY_STEP;
                value = std::clamp(value, MEMORY_MIN, top);
                if (value != maximum) {
                    maximum = value;
                    edit(id, [value](Settings& s) { s.max_memory_mb = value; });
                }
            }
            bool automatic = maximum == 0;
            uint32_t allocation = automatic ? automaticMemory(memory.totalMb) : maximum;
            float target = std::min(1.0f, allocation / total);
            float shown = UiState::motionFrom(slider + "#shown", target, dragging ? 30.0f : 12.0f, target);
            float manual = UiState::motion(slider + "#manual", automatic ? 0.0f : 1.0f, 14.0f);
            float hover = UiState::motion(slider + "#hover", dragging ? 1.0f : hovered ? 0.6f : 0.0f, 18.0f);

            uint32_t used = memory.totalMb - std::min(memory.availableMb, memory.totalMb);
            float usedW = w * std::min(1.0f, used / total);
            float usedX = x + w - usedW;
            float allocationW = w * shown;
            UiRender::roundRect(x, barY, w, barH, radius, UiTheme::outline());
            if (usedW > 0.5f) {
                UiRender::roundRect(usedX, barY, usedW, barH, radius, UiTheme::textFaint());
            }
            if (allocationW > 0.5f) {
                UiRender::roundRect(x, barY, std::max(barH, allocationW), barH, radius,
                                    UiRender::mix(fade(UiTheme::accent(), 0.45f), UiTheme::accent(), manual));
                float end = x + allocationW;
                if (usedW > 0.5f && end > usedX + 0.5f) {
                    float from = std::max(x, usedX);
                    uint32_t amber = UiRender::mix(fade(warning(), 0.55f), warning(), manual);
                    UiRender::roundRect(from, barY, end - from, barH, radius, amber, from <= x ? 0xF : (2 | 8));
                }
            }
            if (manual > 0.01f) {
                float savedAlpha = UiRender::alphaMul;
                UiRender::alphaMul = savedAlpha * manual;
                float cx = x + allocationW;
                float cy = barY + barH * 0.5f;
                float knob = UiRender::lerp(6.0f, 7.0f, hover) * UiRender::lerp(0.6f, 1.0f, manual);
                UiWidgets::knobShadow(cx, cy, knob);
                UiRender::circle(cx, cy, knob, UiTheme::onAccent());
                UiRender::alphaMul = savedAlpha;
            }
            if (hovered && !dragging) {
                Page::tooltip(I18n::trf("ui.instances.page.memory_tooltip", gigabytes(used),
                                        gigabytes(memory.availableMb)),
                              x, rowY + 6.0f, w, Page::ROW_H - 12.0f);
            }
        }

        void memoryRows(const Instances::Entry& entry, float y, bool blocked) {
            const std::string& id = entry.key;
            float rowY = y;
            uint32_t automatic = automaticMemory(memoryNow().totalMb);

            Page::label(std::string(I18n::tr("ui.instances.page.auto_memory")), rowY);
            toggle(
                    id, "autoMemory", [](const Settings& s) { return s.max_memory_mb == 0; },
                    [automatic](Settings& s, bool value) { s.max_memory_mb = value ? 0 : automatic; }, rowY, blocked);
            rowY += Page::ROW_H;

            std::string maxLabel(I18n::tr("ui.instances.page.max_memory"));
            Page::label(maxLabel, rowY);
            const char* unit = "MB";
            float unitX = Page::controlRight() - UiFont::width(unit, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            UiRender::textY(unit, unitX, rowY, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
            float fieldW = 64.0f;
            float fieldX = unitX - 8.0f - fieldW;
            textField(textSetting(
                              id, "maxMemory", std::to_string(automatic),
                              [](const Settings& s) {
                                  return s.max_memory_mb != 0 ? std::to_string(s.max_memory_mb) : std::string();
                              },
                              [](Settings& s, const std::string& value) { s.max_memory_mb = parseMegabytes(value); }),
                      fieldX, rowY, fieldW, blocked);
            float barX = std::max(memoryBarX(),
                                  Page::left() + 16.0f +
                                          UiFont::width(maxLabel, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 18.0f);
            memoryBar(id, barX, rowY, std::max(40.0f, fieldX - 18.0f - barX), blocked);
        }

        void header(const Instances::Entry& entry) {
            const std::string& id = entry.key;
            const std::string& name = entry.info.id;
            float x = Page::left();
            float y = Page::top();
            uint32_t image = icon(entry);
            if (image != 0) {
                UiRender::texture(image, x, y + 4.0f, 32.0f, 32.0f);
            } else {
                UiRender::roundRect(x, y + 4.0f, 32.0f, 32.0f, 8.0f, UiTheme::surfaceRaised());
                UiWidgets::icon(Ui::glyph(0xf071), x + 16.0f, y + 20.0f, UiTheme::danger(), 14.0f);
            }
            float textX = x + 46.0f;

            bool editing = renaming == id;
            if (editing && NewUi::textEditing != RENAME_OWNER) {
                renaming.clear();
                editing = false;
            }
            std::string problem;
            if (editing) {
                TextFieldWidget field(renameValue());
                field.box(textX - 9.0f, y - 1.0f, 280.0f, 26.0f).bounds(textX - 9.0f, y - 1.0f, 280.0f, 26.0f);
                field.paint();
                std::string typed = Ui::trim(UiInput::get(NewUi::INPUT_TEXT));
                problem = typed == name ? std::string() : Instances::checkId(entry.source, typed);
            } else {
                UiRender::textY(fitEnd(name, Page::right() - 80.0f - textX, Page::TITLE_SIZE), textX, y, 24.0f,
                                UiTheme::textPrimary(), UiFont::MEDIUM, Page::TITLE_SIZE);
            }

            float lineY = y + 27.0f;
            float lineH = 16.0f;
            if (!problem.empty()) {
                UiRender::textY(problem, textX, lineY, lineH, UiTheme::danger(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            } else if (!entry.info.valid) {
                UiRender::textY(
                        fitEnd(I18n::trf("ui.instances.page.read_version_failed", entry.info.problem),
                               Page::right() - textX, UiWidgets::TEXT_SMALL),
                        textX, lineY, lineH, UiTheme::danger(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            } else {
                std::string version = "Minecraft " + entry.info.minecraft_version;
                UiRender::textY(version, textX, lineY, lineH, UiTheme::textMuted(), UiFont::MEDIUM,
                                UiWidgets::TEXT_SMALL);
                float pillX = textX + UiFont::width(version, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + 10.0f;
                for (const blb::install::loader_info& loader : entry.info.loaders) {
                    std::string text = Installer::loaderName(loader.type) +
                            (loader.version.empty() ? std::string() : " " + loader.version);
                    float pillW = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + 14.0f;
                    if (pillX + pillW > Page::right()) {
                        break;
                    }
                    UiRender::roundRect(pillX, lineY - 1.0f, pillW, 18.0f, 6.0f, UiTheme::surfaceRaised());
                    UiRender::textY(text, pillX + 7.0f, lineY - 1.0f, 18.0f, UiTheme::textSecondary(), UiFont::MEDIUM,
                                    UiWidgets::TEXT_SMALL);
                    pillX += pillW + 6.0f;
                }
            }

            float buttonY = y + 6.0f;
            if (Page::iconButton("instance#folder", 0xf07c, std::string(I18n::tr("ui.shell.instance.open_game_dir")),
                                 Page::right() - 62.0f, buttonY)) {
                Platform::open(entry.gameDirectory);
            }
            if (Page::iconButton("instance#menu", 0xf141, std::string(I18n::tr("common.more_actions")),
                                 Page::right() - 28.0f, buttonY)) {
                openMenu(id, Page::right() - 170.0f, buttonY + 34.0f);
            }
        }

        void optionsRow(const Instances::Entry& entry, float rowY, bool blocked) {
            const std::string& id = entry.key;
            bool usable = Patches::enabled(entry.info.settings.patch);
            bool off = blocked || !usable;
            float shade = UiState::motion(owner(id, "optionsFile#shade"), usable ? 1.0f : 0.4f, 16.0f);
            float savedAlpha = UiRender::alphaMul;
            UiRender::alphaMul = savedAlpha * shade;
            std::string label(I18n::tr(usable ? I18n::key("ui.instances.page.options_file")
                                              : I18n::key("ui.instances.page.options_file_needs_patch")));
            Page::label(label, rowY);
            std::string named = InstanceSettings::versionOptionsFile(entry.info.minecraft_version);
            std::string preset(I18n::tr("ui.instances.page.name_by_version"));
            float presetW = Page::buttonWidth(preset);
            float labelEnd = Page::left() + 16.0f + UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) +
                    12.0f;
            float fieldW = std::min(SELECT_W, std::max(100.0f, Page::controlRight() - labelEnd - presetW - 8.0f));
            float fieldX = Page::controlRight() - fieldW;
            textField(textSetting(
                              id, "optionsFile", "options.txt", [](const Settings& s) { return s.options_file; },
                              [](Settings& s, const std::string& value) {
                                  s.options_file = InstanceSettings::optionsFile(value);
                              }),
                      fieldX, rowY, fieldW, off);
            float presetX = fieldX - 8.0f - presetW;
            if (Page::button("instance#optionsPreset", preset, presetX, rowY + Page::FIELD_Y, presetW, false,
                             off || named.empty())) {
                if (NewUi::textEditing == owner(id, "optionsFile")) {
                    NewUi::cancelTextEdit();
                }
                edit(id, [named](Settings& s) { s.options_file = named; });
            }
            UiRender::alphaMul = savedAlpha;
        }

        void gameRows(const Instances::Entry& entry, float y, bool blocked) {
            const std::string& id = entry.key;
            float rowY = y;

            auto isolation = optionalSetting(
                    id, "isolation", &Settings::isolated, [id] { return followIsolationLabel(id); },
                    I18n::key("ui.instances.page.isolated"), I18n::key("ui.instances.page.shared_minecraft"));
            auto visibility =
                    optionSetting(id, "visibility", InstanceSettings::VISIBILITY_OPTIONS, &Settings::launcher_visibility);
            auto priority =
                    optionSetting(id, "priority", InstanceSettings::PRIORITY_OPTIONS, &Settings::process_priority);
            auto logs = optionalSetting(
                    id, "showLogs", &Settings::show_logs,
                    [] {
                        return I18n::trf("ui.instances.page.follow_global",
                                         I18n::tr(LaunchDefaults::showLogs() ? I18n::key("ui.instances.page.show")
                                                                             : I18n::key("ui.instances.page.hide")));
                    },
                    I18n::key("ui.instances.page.show"), I18n::key("ui.instances.page.hide"));
            auto patch = optionalSetting(
                    id, "patch", &Settings::patch,
                    [] {
                        return I18n::trf("ui.instances.page.follow_global",
                                         I18n::tr(Patches::all() ? I18n::key("ui.instances.page.enable")
                                                                 : I18n::key("ui.instances.page.disable")));
                    },
                    I18n::key("ui.instances.page.enable"), I18n::key("ui.instances.page.disable"));
            float selectW = std::max({SELECT_W, choiceWidth(*isolation, SELECT_W, WIDE_FIELD),
                                      choiceWidth(*visibility, SELECT_W, WIDE_FIELD),
                                      choiceWidth(*priority, SELECT_W, WIDE_FIELD),
                                      choiceWidth(*logs, SELECT_W, WIDE_FIELD),
                                      choiceWidth(*patch, SELECT_W, WIDE_FIELD)});

            Page::label(std::string(I18n::tr("ui.instances.page.game_dir")), rowY);
            select("instance#isolation", isolation, Page::controlRight() - selectW, rowY, selectW, blocked);
            rowY += Page::ROW_H;

            javaRow(entry, rowY, blocked);
            rowY += Page::ROW_H;

            Page::label(std::string(I18n::tr("ui.instances.page.launcher_visibility")), rowY);
            select("instance#visibility", visibility, Page::controlRight() - selectW, rowY, selectW, blocked);
            rowY += Page::ROW_H;

            Page::label(std::string(I18n::tr("ui.instances.page.process_priority")), rowY);
            select("instance#priority", priority, Page::controlRight() - selectW, rowY, selectW, blocked);
            rowY += Page::ROW_H;

            Page::label(std::string(I18n::tr("ui.instances.page.show_game_log")), rowY);
            select("instance#showLogs", logs, Page::controlRight() - selectW, rowY, selectW, blocked);
            rowY += Page::ROW_H;

            Page::label(std::string(I18n::tr("ui.instances.page.launcher_patch")), rowY);
            select("instance#patch", patch, Page::controlRight() - selectW, rowY, selectW, blocked);
            rowY += Page::ROW_H;

            optionsRow(entry, rowY, blocked);
            rowY += Page::ROW_H;

            placeholderTextRow(id, "customInfo", std::string(I18n::tr("ui.instances.page.custom_info")),
                               textSettingKey(
                                       id, "customInfo", "ui.instances.page.custom_info_hint",
                                       [](const Settings& s) { return s.custom_info; },
                                       [](Settings& s, const std::string& value) { s.custom_info = Ui::trim(value); }),
                               rowY, blocked);
        }

        void windowRows(const Instances::Entry& entry, float y, bool blocked) {
            const std::string& id = entry.key;
            float rowY = y;

            Page::label(std::string(I18n::tr("ui.instances.page.window_size")), rowY);
            float fieldW = std::max(64.0f,
                                    UiFont::width(std::string(I18n::tr("common.default_label")), UiFont::MEDIUM,
                                                  UiWidgets::TEXT_CONTROL) +
                                            20.0f);
            float heightX = Page::controlRight() - fieldW;
            float widthX = heightX - 26.0f - fieldW;
            textField(textSettingKey(
                              id, "width", "common.default_label",
                              [](const Settings& s) { return s.width ? std::to_string(*s.width) : std::string(); },
                              [](Settings& s, const std::string& value) { s.width = parseSize(value); }),
                      widthX, rowY, fieldW, blocked);
            UiWidgets::icon(Ui::glyph(0xf00d), heightX - 13.0f, rowY + Page::ROW_H * 0.5f, UiTheme::textFaint(), 9.0f);
            textField(textSettingKey(
                              id, "height", "common.default_label",
                              [](const Settings& s) { return s.height ? std::to_string(*s.height) : std::string(); },
                              [](Settings& s, const std::string& value) { s.height = parseSize(value); }),
                      heightX, rowY, fieldW, blocked);
            rowY += Page::ROW_H;

            Page::label(std::string(I18n::tr("ui.instances.page.fullscreen")), rowY);
            toggle(
                    id, "fullscreen", [](const Settings& s) { return s.fullscreen; },
                    [](Settings& s, bool value) { s.fullscreen = value; }, rowY, blocked);
            rowY += Page::ROW_H;

            std::string globalTitle =
                    Patches::enabled(entry.info.settings.patch) ? Patches::value("window.title") : std::string();
            auto titleValue = globalTitle.empty()
                    ? textSettingKey(
                              id, "windowTitle", "ui.settings.game.patch.unchanged",
                              [](const Settings& s) { return s.window_title; },
                              [](Settings& s, const std::string& value) { s.window_title = Ui::trim(value); })
                    : textSetting(
                              id, "windowTitle", globalTitle, [](const Settings& s) { return s.window_title; },
                              [](Settings& s, const std::string& value) { s.window_title = Ui::trim(value); });
            placeholderTextRow(id, "windowTitle", std::string(I18n::tr("ui.settings.builder.window_title")), titleValue,
                               rowY, blocked);
        }

        bool needsAuthServer(const Instances::Entry& entry) {
            const std::string& login = entry.info.settings.login;
            return login == "yggdrasil" || login == "nide8";
        }

        int serverCount(const Instances::Entry& entry) {
            return needsAuthServer(entry) ? 4 : 3;
        }

        std::string accountLabel(const blb::auth::account& account) {
            auto base = [](const blb::auth::account& item) {
                return I18n::trf("common.paren_note", item.name, Accounts::kindOf(item));
            };
            std::string label = base(account);
            const auto& accounts = Accounts::list();
            if (std::count_if(accounts.begin(), accounts.end(), [&](const auto& item) { return base(item) == label; }) >
                1) {
                bool sameServer = std::count_if(accounts.begin(), accounts.end(), [&](const auto& item) {
                                      return base(item) == label && item.server == account.server;
                                  }) > 1;
                if (!account.server.empty()) {
                    label += " · " + account.server;
                }
                if (account.server.empty() || sameServer) {
                    label += " · " + blb::auth::format_uuid(account.uuid);
                }
            }
            return label;
        }

        std::shared_ptr<ModeBinding> accountSetting(const std::string& id) {
            auto binding = std::make_shared<ModeBinding>(
                    owner(id, "account"),
                    [id] {
                        const Settings* settings = settingsOf(id);
                        const blb::auth::account* bound = settings != nullptr && !settings->account.empty()
                                ? Accounts::find(settings->account)
                                : nullptr;
                        if (bound == nullptr || !Accounts::matches(*bound, settings->login, settings->auth_server)) {
                            return std::string(FOLLOW_ACCOUNT_ID);
                        }
                        return Accounts::keyOf(*bound);
                    },
                    [id](const std::string& option) {
                        if (option == FOLLOW_ACCOUNT_ID) {
                            Game::setAccount(id, std::string());
                            return;
                        }
                        const Settings* settings = settingsOf(id);
                        for (const blb::auth::account& account : Accounts::list()) {
                            std::string key = Accounts::keyOf(account);
                            if (key == option &&
                                (settings == nullptr ||
                                 Accounts::matches(account, settings->login, settings->auth_server))) {
                                Game::setAccount(id, key);
                                return;
                            }
                        }
                    },
                    [id] {
                        std::vector<std::string> options = {FOLLOW_ACCOUNT_ID};
                        const Settings* settings = settingsOf(id);
                        for (const blb::auth::account& account : Accounts::list()) {
                            if (settings == nullptr ||
                                Accounts::matches(account, settings->login, settings->auth_server)) {
                                options.push_back(Accounts::keyOf(account));
                            }
                        }
                        return options;
                    });
            binding->labelWith([](const std::string& option) {
                if (option == FOLLOW_ACCOUNT_ID) {
                    return std::string(I18n::tr("ui.instances.page.follow_account"));
                }
                if (const blb::auth::account* account = Accounts::find(option)) {
                    return accountLabel(*account);
                }
                return option;
            });
            binding->icon(FOLLOW_ACCOUNT_ID, 0xf0c1);
            for (const blb::auth::account& account : Accounts::list()) {
                if (uint32_t face = Textures::of(Accounts::face(account))) {
                    binding->image(Accounts::keyOf(account), face, 3.5f);
                }
            }
            return binding;
        }

        std::shared_ptr<ModeBinding> loginSetting(const std::string& id) {
            auto binding = std::make_shared<ModeBinding>(
                    owner(id, "login"),
                    [id] {
                        const Settings* settings = settingsOf(id);
                        std::string key = settings != nullptr ? settings->login : std::string();
                        for (const InstanceSettings::Choice& option : InstanceSettings::LOGIN_OPTIONS) {
                            if (key == option.key) {
                                return std::string(option.label);
                            }
                        }
                        return std::string(InstanceSettings::LOGIN_OPTIONS.front().label);
                    },
                    [id](const std::string& label) {
                        for (const InstanceSettings::Choice& option : InstanceSettings::LOGIN_OPTIONS) {
                            if (label != option.label) {
                                continue;
                            }
                            edit(id, [&](Settings& settings) {
                                if (settings.login != option.key) {
                                    settings.login = option.key;
                                    settings.auth_server.clear();
                                }
                            });
                        }
                    },
                    [] {
                        std::vector<std::string> labels;
                        for (const InstanceSettings::Choice& option : InstanceSettings::LOGIN_OPTIONS) {
                            labels.push_back(option.label);
                        }
                        return labels;
                    });
            binding->labelWith([](const std::string& key) { return std::string(I18n::tr(key)); });
            return binding;
        }

        void serverRows(const Instances::Entry& entry, float y, bool blocked) {
            const std::string& id = entry.key;
            float rowY = y;

            Page::label(std::string(I18n::tr("ui.instances.page.login_method")), rowY);
            select("instance#login", loginSetting(id), Page::controlRight() - WIDE_FIELD, rowY, WIDE_FIELD, blocked);
            rowY += Page::ROW_H;

            Page::label(std::string(I18n::tr("ui.instances.page.launch_account")), rowY);
            select("instance#account", accountSetting(id), Page::controlRight() - WIDE_FIELD, rowY, WIDE_FIELD,
                   blocked);
            rowY += Page::ROW_H;

            if (needsAuthServer(entry)) {
                bool nide8 = entry.info.settings.login == "nide8";
                std::string label(I18n::tr(nide8 ? I18n::key("ui.accounts.login.server_id")
                                                 : I18n::key("ui.instances.page.auth_server")));
                Page::label(label, rowY);
                std::string preset(I18n::tr(nide8 ? I18n::key("ui.accounts.login.nide8_admin")
                                                  : I18n::key("ui.instances.page.use_littleskin")));
                float presetW = Page::buttonWidth(preset);
                float labelEnd = Page::left() + 16.0f +
                        UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 12.0f;
                float fieldW = std::min(WIDE_FIELD, std::max(140.0f, Page::controlRight() - labelEnd - presetW - 8.0f));
                float fieldX = Page::controlRight() - fieldW;
                textField(textSettingKey(
                                  id, "authServer",
                                  nide8 ? "ui.instances.page.nide8_id_hint" : "ui.instances.page.yggdrasil_url_hint",
                                  [](const Settings& s) { return s.auth_server; },
                                  [](Settings& s, const std::string& value) { s.auth_server = Ui::trim(value); }),
                          fieldX, rowY, fieldW, blocked);
                if (Page::button("instance#authPreset", preset, fieldX - 8.0f - presetW, rowY + Page::FIELD_Y, presetW,
                                 false, blocked)) {
                    if (nide8) {
                        Platform::openUrl(std::string(blb::auth::nide8_admin_url));
                    } else {
                        if (NewUi::textEditing == owner(id, "authServer")) {
                            NewUi::cancelTextEdit();
                        }
                        edit(id, [](Settings& s) { s.auth_server = std::string(blb::auth::littleskin_api); });
                    }
                }
                rowY += Page::ROW_H;
            }

            Page::label(std::string(I18n::tr("ui.instances.page.auto_join_server")), rowY);
            textField(textSettingKey(
                              id, "server", "ui.multiplayer.server_address",
                              [](const Settings& s) { return s.server; },
                              [](Settings& s, const std::string& value) { s.server = Ui::trim(value); }),
                      Page::controlRight() - WIDE_FIELD, rowY, WIDE_FIELD, blocked);
        }

        void otherRows(const Instances::Entry& entry, float y, bool blocked) {
            const std::string& id = entry.key;
            float rowY = y;

            Page::label(std::string(I18n::tr("ui.instances.page.notes")), rowY);
            textField(textSettingKey(
                              id, "notes", "common.none", [](const Settings& s) { return s.notes; },
                              [](Settings& s, const std::string& value) { s.notes = value; }),
                      Page::controlRight() - WIDE_FIELD, rowY, WIDE_FIELD, blocked);
            rowY += Page::ROW_H;

            if (Page::navRow("instance#placeholders#nav", std::string(I18n::tr("ui.instances.placeholders.title")), "",
                             rowY, blocked, Page::rowCorners(1, 3), 0xf02b)) {
                openPlaceholders(SECTION_MAIN);
            }
            rowY += Page::ROW_H;

            bool hovered = !blocked && NewUi::hit(Page::left(), rowY, Page::width(), Page::ROW_H);
            float hover = UiState::motion("instance#advanced#hover", hovered ? 1.0f : 0.0f, 20.0f);
            if (hover > 0.001f) {
                UiRender::roundRect(Page::left(), rowY, Page::width(), Page::ROW_H, 12.0f,
                                    UiTheme::overlay(Ui::round(14 * hover)), 4 | 8);
            }
            Page::label(std::string(I18n::tr("ui.instances.page.advanced")), rowY);
            UiWidgets::icon(Ui::glyph(0xf054), Page::controlRight() - 6.0f, rowY + Page::ROW_H * 0.5f,
                            UiRender::mix(UiTheme::textMuted(), UiTheme::textPrimary(), hover), 9.0f);
            if (!blocked && NewUi::click(Page::left(), rowY, Page::width(), Page::ROW_H)) {
                UiSound::request(UiSound::PAGE);
                sections.go(SECTION_ADVANCED);
            }
        }

        bool packRow(const std::string& key) {
            return PackUpdates::origin(key) != nullptr || PackUpdates::identifiable(key);
        }

        int manageCount(const Instances::Entry& entry) {
            return (Instances::hasModLoader(entry) ? 1 : 0) + (GameOptions::ownFile(entry) ? 1 : 0) +
                    (packRow(entry.key) ? 1 : 0) + 3;
        }

        void manageRows(const Instances::Entry& entry, float y, bool blocked) {
            int count = manageCount(entry);
            int index = 0;
            if (Instances::hasModLoader(entry)) {
                const Mods::List& mods = Mods::of(entry.key);
                std::string value = mods.loading && mods.mods.empty()
                        ? std::string()
                        : I18n::trf(mods.mods.size() == 1 ? I18n::key("ui.instances.page.count_mods_one")
                                                          : I18n::key("ui.instances.page.count_mods"),
                                    mods.mods.size());
                if (Page::navRow("instance#mods", std::string(I18n::tr("ui.instances.page.mods")), value, y, blocked,
                                 Page::rowCorners(index, count), 0xf12e)) {
                    Mods::scan(entry.key);
                    sections.go(SECTION_MODS);
                }
                y += Page::ROW_H;
                index++;
            }
            const Screenshots::List& shots = Screenshots::of(entry.key);
            std::string shotsValue = shots.loading && shots.entries.empty()
                    ? std::string()
                    : I18n::trf(shots.entries.size() == 1 ? I18n::key("ui.instances.screenshots.count_one")
                                                          : I18n::key("ui.instances.screenshots.count"),
                                shots.entries.size());
            if (Page::navRow("instance#screenshots", std::string(I18n::tr("ui.instances.page.screenshots")), shotsValue,
                             y, blocked, Page::rowCorners(index, count), 0xf030)) {
                Screenshots::scan(entry.key);
                screenshotsFromHome = false;
                sections.go(SECTION_SCREENSHOTS);
            }
            y += Page::ROW_H;
            index++;
            if (GameOptions::ownFile(entry)) {
                int bound = KeyBindEditor::count(GameOptions::fileOf(entry));
                std::string keysValue = bound > 0
                        ? I18n::trf(bound == 1 ? I18n::key("ui.instances.page.count_keys_one")
                                               : I18n::key("ui.instances.page.count_keys"),
                                    bound)
                        : std::string();
                if (Page::navRow("instance#keys", std::string(I18n::tr("system.features.section_keys")), keysValue, y,
                                 blocked, Page::rowCorners(index, count), 0xf11c)) {
                    sections.go(SECTION_KEYS);
                }
                y += Page::ROW_H;
                index++;
            }
            const bool loadersLocked = entry.info.loader_edit_locked;
            std::string loaders;
            if (loadersLocked) {
                loaders = std::string(I18n::tr("ui.instances.page.loaders_locked"));
            } else {
                std::string sep(I18n::tr("common.list_separator"));
                for (const blb::install::loader_info& loader : entry.info.loaders) {
                    loaders += (loaders.empty() ? std::string() : sep) + Installer::loaderName(loader.type);
                }
            }
            if (Page::navRow("instance#loaders", std::string(I18n::tr("ui.instances.page.edit_loaders")),
                             loaders.empty() ? std::string(I18n::tr("ui.instances.page.not_installed")) : loaders, y,
                             blocked || loadersLocked || entry.info.minecraft_version.empty() || Installer::running() ||
                                     !Features::enabled(Features::INSTANCE_EDIT),
                             Page::rowCorners(index, count), 0xf0ad)) {
                NewInstanceScreen::openLoaderEdit(entry.key);
                MainWindow::showLoaderEdit();
            }
            y += Page::ROW_H;
            index++;
            if (packRow(entry.key)) {
                if (Page::navRow("instance#packupdate", std::string(I18n::tr("ui.instances.pack_update.title")),
                                 InstancePackUpdate::rowValue(entry.key), y,
                                 blocked || !Features::enabled(Features::INSTANCE_EDIT), Page::rowCorners(index, count),
                                 0xf2f1)) {
                    InstancePackUpdate::reset(entry.key);
                    sections.go(SECTION_PACK);
                }
                y += Page::ROW_H;
                index++;
            }
            if (Page::navRow("instance#export", std::string(I18n::tr("system.platform.dialog.export_modpack")), "", y,
                             blocked || !entry.info.valid, Page::rowCorners(index, count), 0xf56e)) {
                Exports::tree(entry.key).refresh();
                InstanceExport::reset();
                sections.go(SECTION_EXPORT);
            }
        }

        void mainSection(const Instances::Entry& entry) {
            header(entry);

            const int manage = manageCount(entry);
            const int gameCount = 8;
            const int memoryCount = 2;
            const int windowCount = 3;
            const int serverRowCount = serverCount(entry);
            const int otherCount = 3;
            const int optionCount = GameOptions::ownFile(entry) ? GameOptionRows::COUNT : 0;
            float contentH = 6 * Page::CAPTION_H +
                    (manage + gameCount + memoryCount + windowCount + serverRowCount + otherCount) * Page::ROW_H +
                    5 * Page::GAP;
            if (optionCount > 0) {
                contentH += Page::CAPTION_H + optionCount * Page::ROW_H + Page::GAP;
            }
            Page::Scroll body("instance#body", Page::top() + 54.0f, MainWindow::height() - 14.0f, contentH);
            bool outside = body.begin();
            bool blocked = outside || NewUi::overlayCoversMouse();
            float y = body.top - body.offset;

            if (Page::shown(y, Page::CAPTION_H + manage * Page::ROW_H)) {
                Page::caption(std::string(I18n::tr("ui.instances.page.section_manage")), y);
                Page::card(y + Page::CAPTION_H, manage);
                manageRows(entry, y + Page::CAPTION_H, blocked);
            }
            y += Page::CAPTION_H + manage * Page::ROW_H + Page::GAP;

            if (Page::shown(y, Page::CAPTION_H + gameCount * Page::ROW_H)) {
                Page::caption(std::string(I18n::tr("ui.instances.page.section_game")), y);
                Page::card(y + Page::CAPTION_H, gameCount);
                gameRows(entry, y + Page::CAPTION_H, blocked);
            }
            y += Page::CAPTION_H + gameCount * Page::ROW_H + Page::GAP;

            if (Page::shown(y, Page::CAPTION_H + memoryCount * Page::ROW_H)) {
                memoryCaption(entry, y);
                Page::card(y + Page::CAPTION_H, memoryCount);
                memoryRows(entry, y + Page::CAPTION_H, blocked);
            }
            y += Page::CAPTION_H + memoryCount * Page::ROW_H + Page::GAP;

            if (Page::shown(y, Page::CAPTION_H + windowCount * Page::ROW_H)) {
                Page::caption(std::string(I18n::tr("system.features.section_window")), y);
                Page::card(y + Page::CAPTION_H, windowCount);
                windowRows(entry, y + Page::CAPTION_H, blocked);
            }
            y += Page::CAPTION_H + windowCount * Page::ROW_H + Page::GAP;

            if (optionCount > 0) {
                if (Page::shown(y, Page::CAPTION_H + optionCount * Page::ROW_H)) {
                    std::filesystem::path file = GameOptions::fileOf(entry);
                    GameOptionRows::caption(std::string(I18n::tr("ui.instances.page.section_game_options")), file,
                                            blb::path_to_utf8(file.filename()), y);
                    Page::card(y + Page::CAPTION_H, optionCount);
                    GameOptionRows::draw(owner(entry.key, "options"), file, y + Page::CAPTION_H, blocked);
                }
                y += Page::CAPTION_H + optionCount * Page::ROW_H + Page::GAP;
            }

            if (Page::shown(y, Page::CAPTION_H + serverRowCount * Page::ROW_H)) {
                Page::caption(std::string(I18n::tr("ui.settings.server.tab_server")), y);
                Page::card(y + Page::CAPTION_H, serverRowCount);
                serverRows(entry, y + Page::CAPTION_H, blocked);
            }
            y += Page::CAPTION_H + serverRowCount * Page::ROW_H + Page::GAP;

            if (Page::shown(y, Page::CAPTION_H + otherCount * Page::ROW_H)) {
                Page::caption(std::string(I18n::tr("launch.keys.group.other")), y);
                Page::card(y + Page::CAPTION_H, otherCount);
                otherRows(entry, y + Page::CAPTION_H, blocked);
            }

            body.end();
        }

        void wideTextRow(const std::string& id, const char* field, I18n::key_id labelKey, const char* placeholderKey,
                         std::function<std::string(const Settings&)> read,
                         std::function<void(Settings&, const std::string&)> write, float rowY, bool blocked) {
            Page::label(std::string(I18n::tr(labelKey)), rowY);
            float fieldX = Page::controlRight() - WIDE_FIELD;
            textField(textSettingKey(id, field, placeholderKey, std::move(read), std::move(write)), fieldX, rowY,
                      WIDE_FIELD, blocked);
        }

        void commandRows(const Instances::Entry& entry, float y, bool blocked) {
            const std::string& id = entry.key;
            float rowY = y;

            wideTextRow(
                    id, "gameArgs", I18n::key("ui.instances.page.game_args"), "common.none",
                    [](const Settings& s) { return blb::join_arguments(s.game_args); },
                    [](Settings& s, const std::string& value) { s.game_args = blb::split_arguments(value); }, rowY,
                    blocked);
            rowY += Page::ROW_H;

            wideTextRow(
                    id, "preLaunch", I18n::key("ui.settings.game.launch.pre_launch"), "common.none",
                    [](const Settings& s) { return s.pre_launch; },
                    [](Settings& s, const std::string& value) { s.pre_launch = Ui::trim(value); }, rowY, blocked);
            rowY += Page::ROW_H;

            wideTextRow(
                    id, "wrapper", I18n::key("ui.instances.page.wrapper"), "common.none",
                    [](const Settings& s) { return s.wrapper; },
                    [](Settings& s, const std::string& value) { s.wrapper = Ui::trim(value); }, rowY, blocked);
            rowY += Page::ROW_H;

            wideTextRow(
                    id, "postExit", I18n::key("ui.instances.page.post_exit"), "common.none",
                    [](const Settings& s) { return s.post_exit; },
                    [](Settings& s, const std::string& value) { s.post_exit = Ui::trim(value); }, rowY, blocked);
        }

        void jvmRows(const Instances::Entry& entry, float y, bool blocked) {
            const std::string& id = entry.key;
            float rowY = y;

            wideTextRow(
                    id, "jvmArgs", I18n::key("ui.instances.page.jvm_args"), "common.none",
                    [](const Settings& s) { return blb::join_arguments(s.jvm_args); },
                    [](Settings& s, const std::string& value) { s.jvm_args = blb::split_arguments(value); }, rowY,
                    blocked);
            rowY += Page::ROW_H;

            Page::label(std::string(I18n::tr("ui.instances.page.main_class")), rowY);
            float classX = Page::controlRight() - WIDE_FIELD;
            const std::string& versionClass = entry.info.main_class;
            auto mainClassValue = versionClass.empty()
                    ? textSettingKey(
                              id, "mainClass", "common.none", [](const Settings& s) { return s.main_class; },
                              [](Settings& s, const std::string& value) { s.main_class = Ui::trim(value); })
                    : textSetting(
                              id, "mainClass", versionClass, [](const Settings& s) { return s.main_class; },
                              [](Settings& s, const std::string& value) { s.main_class = Ui::trim(value); });
            textField(mainClassValue, classX, rowY, WIDE_FIELD, blocked);
            rowY += Page::ROW_H;

            Page::label(std::string(I18n::tr("ui.instances.page.min_memory")), rowY);
            const char* unit = "MB";
            float unitX = Page::controlRight() - UiFont::width(unit, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            UiRender::textY(unit, unitX, rowY, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
            float fieldW = std::max(64.0f,
                                    UiFont::width(std::string(I18n::tr("ui.instances.page.unset")), UiFont::MEDIUM,
                                                  UiWidgets::TEXT_CONTROL) +
                                            20.0f);
            float fieldX = unitX - 8.0f - fieldW;
            textField(textSettingKey(
                              id, "minMemory", "ui.instances.page.unset",
                              [](const Settings& s) {
                                  return s.min_memory_mb != 0 ? std::to_string(s.min_memory_mb) : std::string();
                              },
                              [](Settings& s, const std::string& value) { s.min_memory_mb = parseMegabytes(value); }),
                      fieldX, rowY, fieldW, blocked);
            rowY += Page::ROW_H;

            wideTextRow(
                    id, "environment", I18n::key("ui.instances.page.env_vars"), "ui.instances.page.env_vars_hint",
                    [](const Settings& s) { return joinEnvironment(s.environment); },
                    [](Settings& s, const std::string& value) { s.environment = splitEnvironment(value); }, rowY,
                    blocked);
        }

        void compatibilityRows(const Instances::Entry& entry, float y, bool blocked) {
            const std::string& id = entry.key;
            float rowY = y;

            Page::label(std::string(I18n::tr("ui.instances.page.no_default_jvm_args")), rowY);
            toggle(
                    id, "noDefaultJvmArgs", [](const Settings& s) { return !s.default_jvm_args; },
                    [](Settings& s, bool value) { s.default_jvm_args = !value; }, rowY, blocked);
            rowY += Page::ROW_H;

            Page::label(std::string(I18n::tr("ui.instances.page.skip_integrity")), rowY);
            toggle(
                    id, "skipIntegrity", [](const Settings& s) { return !s.check_integrity; },
                    [](Settings& s, bool value) { s.check_integrity = !value; }, rowY, blocked);
        }

        void advancedSection(const Instances::Entry& entry) {
            bool covered = NewUi::overlayCoversMouse();
            if (Page::back("instance#back", std::string(I18n::tr("common.back")), Page::left() - 4.0f,
                           Page::top() - 2.0f, covered)) {
                sections.go(SECTION_MAIN);
            }
            Page::title(std::string(I18n::tr("ui.instances.page.advanced")), Page::left() + 30.0f, Page::top());
            std::string tagsLabel(I18n::tr("ui.instances.placeholders.title"));
            float tagsW = Page::buttonWidth(tagsLabel, 0xf02b);
            if (Page::button("instance#placeholders", tagsLabel, Page::right() - tagsW, Page::top(), tagsW, false,
                             covered, 0xf02b, Page::FIELD_H, UiSound::PAGE)) {
                openPlaceholders(SECTION_ADVANCED);
            }

            const int commandCount = 4;
            const int jvmCount = 4;
            const int compatibilityCount = 2;
            float contentH =
                    3 * Page::CAPTION_H + (commandCount + jvmCount + compatibilityCount) * Page::ROW_H + 2 * Page::GAP;
            Page::Scroll body("instance#advanced", Page::top() + 40.0f, MainWindow::height() - 14.0f, contentH);
            bool outside = body.begin();
            bool blocked = outside || covered;
            float y = body.top - body.offset;

            if (Page::shown(y, Page::CAPTION_H + commandCount * Page::ROW_H)) {
                Page::caption(std::string(I18n::tr("ui.instances.page.section_commands")), y);
                Page::card(y + Page::CAPTION_H, commandCount);
                commandRows(entry, y + Page::CAPTION_H, blocked);
            }
            y += Page::CAPTION_H + commandCount * Page::ROW_H + Page::GAP;

            if (Page::shown(y, Page::CAPTION_H + jvmCount * Page::ROW_H)) {
                Page::caption(std::string(I18n::tr("ui.instances.page.section_jvm")), y);
                Page::card(y + Page::CAPTION_H, jvmCount);
                jvmRows(entry, y + Page::CAPTION_H, blocked);
            }
            y += Page::CAPTION_H + jvmCount * Page::ROW_H + Page::GAP;

            if (Page::shown(y, Page::CAPTION_H + compatibilityCount * Page::ROW_H)) {
                Page::caption(std::string(I18n::tr("ui.downloads.project.compatibility")), y);
                Page::card(y + Page::CAPTION_H, compatibilityCount);
                compatibilityRows(entry, y + Page::CAPTION_H, blocked);
            }

            body.end();
        }
    }

    namespace {
        struct PackIcon {
            int64_t mtime = -1;
            std::chrono::steady_clock::time_point checked;
            std::shared_ptr<const Pixels> pixels;
        };

        std::map<std::string, PackIcon> packIcons;

        uint32_t packIcon(const Instances::Entry& entry) {
            PackIcon& icon = packIcons[entry.key];
            auto now = std::chrono::steady_clock::now();
            if (icon.mtime < 0 || now - icon.checked > std::chrono::seconds(2)) {
                icon.checked = now;
                std::filesystem::path file = entry.info.directory / blb::modpack::icon_file;
                blb::fs::file_stat st = blb::fs::stat(file);
                int64_t mtime = st.exists ? st.mtime : 0;
                if (mtime != icon.mtime) {
                    icon.mtime = mtime;
                    icon.pixels.reset();
                    if (st.exists) {
                        if (auto data = blb::fs::read_file(file)) {
                            icon.pixels = Pixels::decodePng(data->data(), data->size(), 256);
                        }
                    }
                }
            }
            return icon.pixels ? Textures::of(icon.pixels) : 0;
        }
    }

    uint32_t icon(const Instances::Entry& entry) {
        if (uint32_t custom = packIcon(entry)) {
            return custom;
        }
        if (!entry.info.valid) {
            return 0;
        }
        for (const blb::install::loader_info& loader : entry.info.loaders) {
            if (blb::install::is_primary_loader(loader.type)) {
                if (uint32_t image = Icons::loader(loader.type)) {
                    return image;
                }
            }
        }
        for (const blb::install::loader_info& loader : entry.info.loaders) {
            if (uint32_t image = Icons::loader(loader.type)) {
                return image;
            }
        }
        return Icons::vanilla();
    }

    void reset() {
        sections.page = SECTION_MAIN;
        sections.mix = 1.0f;
        screenshotsFromHome = false;
        placeholdersReturn = SECTION_MAIN;
    }

    void draw(const std::string& id) {
        const Instances::Entry* found = Instances::find(id);
        if (found == nullptr) {
            return;
        }
        if (sectionKey != id) {
            sectionKey = id;
            sections.page = SECTION_MAIN;
            sections.mix = 1.0f;
            screenshotsFromHome = false;
            placeholdersReturn = SECTION_MAIN;
        }
        Instances::Entry entry = *found;
        sections.begin();
        if (sections.page == SECTION_ADVANCED) {
            advancedSection(entry);
        } else if (sections.page == SECTION_PLACEHOLDERS) {
            if (InstancePlaceholders::draw(entry)) {
                sections.go(placeholdersReturn);
            }
        } else if (sections.page == SECTION_MODS) {
            if (InstanceMods::draw(entry)) {
                sections.go(SECTION_MAIN);
            }
        } else if (sections.page == SECTION_EXPORT) {
            if (InstanceExport::draw(entry)) {
                sections.go(SECTION_MAIN);
            }
        } else if (sections.page == SECTION_PACK) {
            if (InstancePackUpdate::draw(entry)) {
                sections.go(SECTION_MAIN);
            }
        } else if (sections.page == SECTION_SHORTCUT) {
            if (InstanceShortcut::draw(entry)) {
                sections.go(SECTION_MAIN);
            }
        } else if (sections.page == SECTION_KEYS) {
            std::filesystem::path file = GameOptions::fileOf(entry);
            if (KeyBindEditor::page(owner(entry.key, "keys"), file,
                                    KeyBinds::legacyVersion(entry.info.minecraft_version),
                                    blb::path_to_utf8(file.filename()), NewUi::overlayCoversMouse())) {
                sections.go(SECTION_MAIN);
            }
        } else if (sections.page == SECTION_SCREENSHOTS) {
            if (InstanceScreenshots::draw(entry)) {
                if (screenshotsFromHome) {
                    screenshotsFromHome = false;
                    sections.page = SECTION_MAIN;
                    sections.mix = 1.0f;
                    MainWindow::showHome();
                } else {
                    sections.go(SECTION_MAIN);
                }
            }
        } else {
            mainSection(entry);
        }
        sections.end();
    }

    void openMenu(const std::string& id, float x, float y) {
        NewUi::openMenu(
                "instance#menu#" + id,
                [id] {
                    MenuItems items;
                    items.push_back(ActionMenuItem::make(std::string(I18n::tr("ui.shell.instance.settings")), 0xf1de,
                                                         [id] { MainWindow::openVersionSettings(id); })
                                            ->enabledIf([id] { return MainWindow::shownInstance() != id; }));
                    items.push_back(ActionMenuItem::make(std::string(I18n::tr("ui.instances.page.menu_test_game")),
                                                         0xf188, [id] { Game::launch(id, true); })
                                            ->enabledIf([id] { return Game::state(id) != Game::State::Preparing; }));
#if !defined(__APPLE__)
                    items.push_back(ActionMenuItem::make(std::string(I18n::tr("ui.instances.shortcut.title")), 0xf108,
                                                         [id] { openShortcut(id); }));
#endif
                    items.push_back(ActionMenuItem::make(std::string(I18n::tr("ui.shell.instance.open_game_dir")),
                                                         0xf07c, [id] {
                                                             if (const Instances::Entry* entry = Instances::find(id)) {
                                                                 Platform::open(entry->gameDirectory);
                                                             }
                                                         }));
                    if (!sameFolder(id)) {
                        items.push_back(ActionMenuItem::make(
                                std::string(I18n::tr("ui.instances.page.menu_open_version_dir")), 0xf07b, [id] {
                                    if (const Instances::Entry* entry = Instances::find(id)) {
                                        Platform::open(entry->info.directory);
                                    }
                                }));
                    }
                    if (Features::enabled(Features::INSTANCE_EDIT)) {
                        items.push_back(ActionMenuItem::make(std::string(I18n::tr("ui.instances.page.menu_rename")),
                                                             0xf044, [id] { beginRename(id); }));
                        items.push_back(ActionMenuItem::make(std::string(I18n::tr("ui.instances.page.menu_duplicate")),
                                                             0xf0c5, [id] { copy(id); }));
                    }
                    if (Features::enabled(Features::INSTANCE_DELETE)) {
                        items.push_back(ActionMenuItem::make(std::string(I18n::tr("common.delete")), 0xf2ed,
                                                             [id] { remove(id); })
                                                ->dangerous()
                                                ->confirmFirst());
                    }
                    return items;
                },
                x, y, 170.0f);
    }

    void showScreenshots(const std::string& key) {
        MainWindow::openVersionSettings(key);
        sectionKey = key;
        screenshotsFromHome = true;
        Screenshots::scan(key);
        if (sections.page != SECTION_SCREENSHOTS) {
            sections.go(SECTION_SCREENSHOTS);
        }
    }

    void beginRename(const std::string& key) {
        const Instances::Entry* entry = Instances::find(key);
        if (entry == nullptr) {
            return;
        }
        MainWindow::openVersionSettings(key);
        sectionKey = key;
        if (sections.page != SECTION_MAIN) {
            sections.go(SECTION_MAIN);
        }
        renaming = key;
        renameText = entry->info.id;
        NewUi::beginTextEdit(renameValue());
    }
}
