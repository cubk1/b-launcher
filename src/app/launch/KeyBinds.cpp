#include "app/launch/KeyBinds.h"

#include <core/base/i18n.hpp>
#include "app/instances/Instances.h"
#include "app/launch/GameOptions.h"
#include "app/system/AsyncTasks.h"

#include <core/base/fs.hpp>
#include <core/base/strings.hpp>
#include <core/base/zip.hpp>
#include <core/modpack/mods.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>
#include <set>
#include <string_view>
#include <unordered_map>

namespace KeyBinds {

    namespace blb = b_launcher_base;

    namespace {
        using Continuation = AsyncTasks::Continuation;

        struct KeyDef {
            const char* name;
            int legacy;
            const char* label;
        };

        const KeyDef KEYS[] = {
                {"key.keyboard.escape", 1, "Esc"},
                {"key.keyboard.1", 2, "1"},
                {"key.keyboard.2", 3, "2"},
                {"key.keyboard.3", 4, "3"},
                {"key.keyboard.4", 5, "4"},
                {"key.keyboard.5", 6, "5"},
                {"key.keyboard.6", 7, "6"},
                {"key.keyboard.7", 8, "7"},
                {"key.keyboard.8", 9, "8"},
                {"key.keyboard.9", 10, "9"},
                {"key.keyboard.0", 11, "0"},
                {"key.keyboard.minus", 12, "-"},
                {"key.keyboard.equal", 13, "="},
                {"key.keyboard.backspace", 14, "Backspace"},
                {"key.keyboard.tab", 15, "Tab"},
                {"key.keyboard.q", 16, "Q"},
                {"key.keyboard.w", 17, "W"},
                {"key.keyboard.e", 18, "E"},
                {"key.keyboard.r", 19, "R"},
                {"key.keyboard.t", 20, "T"},
                {"key.keyboard.y", 21, "Y"},
                {"key.keyboard.u", 22, "U"},
                {"key.keyboard.i", 23, "I"},
                {"key.keyboard.o", 24, "O"},
                {"key.keyboard.p", 25, "P"},
                {"key.keyboard.left.bracket", 26, "["},
                {"key.keyboard.right.bracket", 27, "]"},
                {"key.keyboard.enter", 28, "Enter"},
                {"key.keyboard.left.control", 29, I18n::trKey("launch.keys.key.left_ctrl").data()},
                {"key.keyboard.a", 30, "A"},
                {"key.keyboard.s", 31, "S"},
                {"key.keyboard.d", 32, "D"},
                {"key.keyboard.f", 33, "F"},
                {"key.keyboard.g", 34, "G"},
                {"key.keyboard.h", 35, "H"},
                {"key.keyboard.j", 36, "J"},
                {"key.keyboard.k", 37, "K"},
                {"key.keyboard.l", 38, "L"},
                {"key.keyboard.semicolon", 39, ";"},
                {"key.keyboard.apostrophe", 40, "'"},
                {"key.keyboard.grave.accent", 41, "`"},
                {"key.keyboard.left.shift", 42, I18n::trKey("launch.keys.key.left_shift").data()},
                {"key.keyboard.backslash", 43, "\\"},
                {"key.keyboard.z", 44, "Z"},
                {"key.keyboard.x", 45, "X"},
                {"key.keyboard.c", 46, "C"},
                {"key.keyboard.v", 47, "V"},
                {"key.keyboard.b", 48, "B"},
                {"key.keyboard.n", 49, "N"},
                {"key.keyboard.m", 50, "M"},
                {"key.keyboard.comma", 51, ","},
                {"key.keyboard.period", 52, "."},
                {"key.keyboard.slash", 53, "/"},
                {"key.keyboard.right.shift", 54, I18n::trKey("launch.keys.key.right_shift").data()},
                {"key.keyboard.keypad.multiply", 55, I18n::trKey("launch.keys.key.keypad_multiply").data()},
                {"key.keyboard.left.alt", 56, I18n::trKey("launch.keys.key.left_alt").data()},
                {"key.keyboard.space", 57, I18n::trKey("launch.keys.key.space").data()},
                {"key.keyboard.caps.lock", 58, "Caps Lock"},
                {"key.keyboard.f1", 59, "F1"},
                {"key.keyboard.f2", 60, "F2"},
                {"key.keyboard.f3", 61, "F3"},
                {"key.keyboard.f4", 62, "F4"},
                {"key.keyboard.f5", 63, "F5"},
                {"key.keyboard.f6", 64, "F6"},
                {"key.keyboard.f7", 65, "F7"},
                {"key.keyboard.f8", 66, "F8"},
                {"key.keyboard.f9", 67, "F9"},
                {"key.keyboard.f10", 68, "F10"},
                {"key.keyboard.num.lock", 69, "Num Lock"},
                {"key.keyboard.scroll.lock", 70, "Scroll Lock"},
                {"key.keyboard.keypad.7", 71, I18n::trKey("launch.keys.key.keypad_7").data()},
                {"key.keyboard.keypad.8", 72, I18n::trKey("launch.keys.key.keypad_8").data()},
                {"key.keyboard.keypad.9", 73, I18n::trKey("launch.keys.key.keypad_9").data()},
                {"key.keyboard.keypad.subtract", 74, I18n::trKey("launch.keys.key.keypad_subtract").data()},
                {"key.keyboard.keypad.4", 75, I18n::trKey("launch.keys.key.keypad_4").data()},
                {"key.keyboard.keypad.5", 76, I18n::trKey("launch.keys.key.keypad_5").data()},
                {"key.keyboard.keypad.6", 77, I18n::trKey("launch.keys.key.keypad_6").data()},
                {"key.keyboard.keypad.add", 78, I18n::trKey("launch.keys.key.keypad_add").data()},
                {"key.keyboard.keypad.1", 79, I18n::trKey("launch.keys.key.keypad_1").data()},
                {"key.keyboard.keypad.2", 80, I18n::trKey("launch.keys.key.keypad_2").data()},
                {"key.keyboard.keypad.3", 81, I18n::trKey("launch.keys.key.keypad_3").data()},
                {"key.keyboard.keypad.0", 82, I18n::trKey("launch.keys.key.keypad_0").data()},
                {"key.keyboard.keypad.decimal", 83, I18n::trKey("launch.keys.key.keypad_decimal").data()},
                {"key.keyboard.f11", 87, "F11"},
                {"key.keyboard.f12", 88, "F12"},
                {"key.keyboard.f13", 100, "F13"},
                {"key.keyboard.f14", 101, "F14"},
                {"key.keyboard.f15", 102, "F15"},
                {"key.keyboard.keypad.equal", 141, I18n::trKey("launch.keys.key.keypad_equal").data()},
                {"key.keyboard.keypad.enter", 156, I18n::trKey("launch.keys.key.keypad_enter").data()},
                {"key.keyboard.right.control", 157, I18n::trKey("launch.keys.key.right_ctrl").data()},
                {"key.keyboard.keypad.divide", 181, I18n::trKey("launch.keys.key.keypad_divide").data()},
                {"key.keyboard.print.screen", 183, "Print Screen"},
                {"key.keyboard.right.alt", 184, I18n::trKey("launch.keys.key.right_alt").data()},
                {"key.keyboard.pause", 197, "Pause"},
                {"key.keyboard.home", 199, "Home"},
                {"key.keyboard.up", 200, "↑"},
                {"key.keyboard.page.up", 201, "Page Up"},
                {"key.keyboard.left", 203, "←"},
                {"key.keyboard.right", 205, "→"},
                {"key.keyboard.end", 207, "End"},
                {"key.keyboard.down", 208, "↓"},
                {"key.keyboard.page.down", 209, "Page Down"},
                {"key.keyboard.insert", 210, "Insert"},
                {"key.keyboard.delete", 211, "Delete"},
                {"key.keyboard.left.win", 219, I18n::trKey("launch.keys.key.left_win").data()},
                {"key.keyboard.right.win", 220, I18n::trKey("launch.keys.key.right_win").data()},
                {"key.keyboard.menu", 221, "Menu"},
                {"key.mouse.left", -100, I18n::trKey("launch.keys.key.mouse_left").data()},
                {"key.mouse.right", -99, I18n::trKey("launch.keys.key.mouse_right").data()},
                {"key.mouse.middle", -98, I18n::trKey("launch.keys.key.mouse_middle").data()},
                {"key.mouse.4", -97, I18n::trKey("launch.keys.key.mouse_4").data()},
                {"key.mouse.5", -96, I18n::trKey("launch.keys.key.mouse_5").data()},
                {"key.mouse.6", -95, I18n::trKey("launch.keys.key.mouse_6").data()},
                {"key.mouse.7", -94, I18n::trKey("launch.keys.key.mouse_7").data()},
                {"key.mouse.8", -93, I18n::trKey("launch.keys.key.mouse_8").data()},
        };

        enum class VanillaCategory { Movement = 0, Gameplay, Inventory, Creative, Multiplayer, Misc, Count };

        const char* categoryLabel(VanillaCategory category) {
            switch (category) {
                case VanillaCategory::Movement: return I18n::trKey("launch.keys.category.movement").data();
                case VanillaCategory::Gameplay: return I18n::trKey("launch.keys.category.gameplay").data();
                case VanillaCategory::Inventory: return I18n::trKey("launch.keys.category.inventory").data();
                case VanillaCategory::Creative: return I18n::trKey("launch.keys.category.creative").data();
                case VanillaCategory::Multiplayer: return I18n::trKey("launch.keys.category.multiplayer").data();
                case VanillaCategory::Misc: return I18n::trKey("launch.keys.category.misc").data();
                case VanillaCategory::Count: break;
            }
            return I18n::trKey("launch.keys.category.misc").data();
        }

        struct Vanilla {
            const char* id;
            const char* name;
            VanillaCategory category;
        };

        const Vanilla VANILLA[] = {
                {"key.forward", I18n::trKey("launch.keys.vanilla.forward").data(), VanillaCategory::Movement},
                {"key.left", I18n::trKey("launch.keys.vanilla.left").data(), VanillaCategory::Movement},
                {"key.back", I18n::trKey("launch.keys.vanilla.back").data(), VanillaCategory::Movement},
                {"key.right", I18n::trKey("launch.keys.vanilla.right").data(), VanillaCategory::Movement},
                {"key.jump", I18n::trKey("launch.keys.vanilla.jump").data(), VanillaCategory::Movement},
                {"key.sneak", I18n::trKey("launch.keys.vanilla.sneak").data(), VanillaCategory::Movement},
                {"key.sprint", I18n::trKey("launch.keys.vanilla.sprint").data(), VanillaCategory::Movement},
                {"key.attack", I18n::trKey("launch.keys.vanilla.attack").data(), VanillaCategory::Gameplay},
                {"key.use", I18n::trKey("launch.keys.vanilla.use").data(), VanillaCategory::Gameplay},
                {"key.pickItem", I18n::trKey("launch.keys.vanilla.pick_item").data(), VanillaCategory::Gameplay},
                {"key.drop", I18n::trKey("launch.keys.vanilla.drop").data(), VanillaCategory::Inventory},
                {"key.inventory", I18n::trKey("launch.keys.vanilla.inventory").data(), VanillaCategory::Inventory},
                {"key.swapOffhand", I18n::trKey("launch.keys.vanilla.swap_offhand").data(),
                 VanillaCategory::Inventory},
                {"key.hotbar.1", I18n::trKey("launch.keys.vanilla.hotbar_1").data(), VanillaCategory::Inventory},
                {"key.hotbar.2", I18n::trKey("launch.keys.vanilla.hotbar_2").data(), VanillaCategory::Inventory},
                {"key.hotbar.3", I18n::trKey("launch.keys.vanilla.hotbar_3").data(), VanillaCategory::Inventory},
                {"key.hotbar.4", I18n::trKey("launch.keys.vanilla.hotbar_4").data(), VanillaCategory::Inventory},
                {"key.hotbar.5", I18n::trKey("launch.keys.vanilla.hotbar_5").data(), VanillaCategory::Inventory},
                {"key.hotbar.6", I18n::trKey("launch.keys.vanilla.hotbar_6").data(), VanillaCategory::Inventory},
                {"key.hotbar.7", I18n::trKey("launch.keys.vanilla.hotbar_7").data(), VanillaCategory::Inventory},
                {"key.hotbar.8", I18n::trKey("launch.keys.vanilla.hotbar_8").data(), VanillaCategory::Inventory},
                {"key.hotbar.9", I18n::trKey("launch.keys.vanilla.hotbar_9").data(), VanillaCategory::Inventory},
                {"key.saveToolbarActivator", I18n::trKey("launch.keys.vanilla.save_toolbar").data(),
                 VanillaCategory::Creative},
                {"key.loadToolbarActivator", I18n::trKey("launch.keys.vanilla.load_toolbar").data(),
                 VanillaCategory::Creative},
                {"key.chat", I18n::trKey("launch.keys.vanilla.chat").data(), VanillaCategory::Multiplayer},
                {"key.playerlist", I18n::trKey("launch.keys.vanilla.playerlist").data(), VanillaCategory::Multiplayer},
                {"key.command", I18n::trKey("launch.keys.vanilla.command").data(), VanillaCategory::Multiplayer},
                {"key.socialInteractions", I18n::trKey("launch.keys.vanilla.social_interactions").data(),
                 VanillaCategory::Multiplayer},
                {"key.screenshot", I18n::trKey("launch.keys.vanilla.screenshot").data(), VanillaCategory::Misc},
                {"key.togglePerspective", I18n::trKey("launch.keys.vanilla.toggle_perspective").data(),
                 VanillaCategory::Misc},
                {"key.smoothCamera", I18n::trKey("launch.keys.vanilla.smooth_camera").data(), VanillaCategory::Misc},
                {"key.fullscreen", I18n::trKey("launch.keys.vanilla.fullscreen").data(), VanillaCategory::Misc},
                {"key.spectatorOutlines", I18n::trKey("launch.keys.vanilla.spectator_outlines").data(),
                 VanillaCategory::Misc},
                {"key.advancements", I18n::trKey("launch.keys.vanilla.advancements").data(), VanillaCategory::Misc},
                {"key.streamStartStop", I18n::trKey("launch.keys.vanilla.stream_start_stop").data(),
                 VanillaCategory::Misc},
                {"key.streamPauseUnpause", I18n::trKey("launch.keys.vanilla.stream_pause_unpause").data(),
                 VanillaCategory::Misc},
                {"key.streamCommercials", I18n::trKey("launch.keys.vanilla.stream_commercials").data(),
                 VanillaCategory::Misc},
                {"key.streamToggleMic", I18n::trKey("launch.keys.vanilla.stream_toggle_mic").data(),
                 VanillaCategory::Misc},
                {"key.quickActions", I18n::trKey("launch.keys.vanilla.quick_actions").data(), VanillaCategory::Misc},
        };

        struct Names {
            bool loading = false;
            unsigned version = 0;
            std::string asked;
            std::unordered_map<std::string, std::string> text;
            std::unordered_map<std::string, std::string> mods;
            std::unordered_map<std::string, std::shared_ptr<const Pixels>> icons;
        };

        struct Cached {
            bool built = false;
            unsigned revision = 0;
            unsigned names = 0;
            uint64_t localeGeneration = ~0ull;
            Table table;
        };

        struct Decoded {
            std::string key;
            std::string modifier;
            bool suffixed = false;
            bool legacy = false;
        };

        AsyncTasks tasks;
        std::map<std::filesystem::path, Cached> tables;
        std::map<std::filesystem::path, Names> folders;
        unsigned nameVersions = 0;
        const Table EMPTY;

        const KeyDef* byName(const std::string& name) {
            static const std::unordered_map<std::string, const KeyDef*> index = [] {
                std::unordered_map<std::string, const KeyDef*> out;
                for (const KeyDef& def : KEYS) {
                    out.emplace(def.name, &def);
                }
                return out;
            }();
            auto found = index.find(name);
            return found != index.end() ? found->second : nullptr;
        }

        const KeyDef* byLegacy(int code) {
            static const std::unordered_map<int, const KeyDef*> index = [] {
                std::unordered_map<int, const KeyDef*> out;
                for (const KeyDef& def : KEYS) {
                    out.emplace(def.legacy, &def);
                }
                return out;
            }();
            auto found = index.find(code);
            return found != index.end() ? found->second : nullptr;
        }

        const Vanilla* vanillaOf(const std::string& id) {
            static const std::unordered_map<std::string, const Vanilla*> index = [] {
                std::unordered_map<std::string, const Vanilla*> out;
                for (const Vanilla& item : VANILLA) {
                    out.emplace(item.id, &item);
                }
                return out;
            }();
            auto found = index.find(id);
            return found != index.end() ? found->second : nullptr;
        }

        std::string namespaceOf(const std::string& id) {
            size_t start = id.rfind("key.", 0) == 0 ? 4 : 0;
            size_t dot = id.find('.', start);
            if (dot == std::string::npos) {
                return {};
            }
            return id.substr(start, dot - start);
        }

        std::string prettify(const std::string& id) {
            size_t dot = id.rfind('.');
            std::string tail = dot == std::string::npos ? id : id.substr(dot + 1);
            std::string out;
            for (size_t i = 0; i < tail.size(); i++) {
                char c = tail[i];
                if (c == '_' || c == '-') {
                    out += ' ';
                } else if (i > 0 && std::isupper((unsigned char) c) && std::islower((unsigned char) tail[i - 1])) {
                    out += ' ';
                    out += c;
                } else {
                    out += c;
                }
            }
            if (!out.empty()) {
                out[0] = (char) std::toupper((unsigned char) out[0]);
            }
            return out.empty() ? id : out;
        }

        Decoded decode(const std::string& value) {
            Decoded out;
            std::string head = value;
            size_t colon = value.find(':');
            if (colon != std::string::npos) {
                head = value.substr(0, colon);
                out.modifier = value.substr(colon + 1);
                out.suffixed = true;
            }
            if (head.rfind("key.", 0) == 0) {
                out.key = head;
                return out;
            }
            char* end = nullptr;
            long code = std::strtol(head.c_str(), &end, 10);
            if (head.empty() || end == nullptr || *end != '\0') {
                out.key = head;
                return out;
            }
            out.legacy = true;
            if (code == 0) {
                out.key = UNBOUND;
                return out;
            }
            const KeyDef* def = byLegacy((int) code);
            out.key = def != nullptr ? std::string(def->name) : "legacy." + std::to_string(code);
            return out;
        }

        bool encode(const std::string& key, const std::string& modifier, bool suffixed, bool legacy, std::string& out) {
            if (bound(key) && !suffixed && !modifier.empty() && modifier != "NONE") {
                return false;
            }
            std::string head;
            bool raw = key.rfind("legacy.", 0) == 0;
            if (legacy) {
                if (key == UNBOUND) {
                    head = "0";
                } else if (raw) {
                    head = key.substr(7);
                } else {
                    const KeyDef* def = byName(key);
                    if (def == nullptr) {
                        return false;
                    }
                    head = std::to_string(def->legacy);
                }
            } else if (raw) {
                const KeyDef* def = byLegacy(std::atoi(key.substr(7).c_str()));
                if (def == nullptr) {
                    return false;
                }
                head = def->name;
            } else {
                head = key;
            }
            if (suffixed) {
                head += ":" + (modifier.empty() ? std::string("NONE") : modifier);
            }
            out = head;
            return true;
        }

        std::string_view modifierKey(std::string_view key) {
            if (key == "key.keyboard.left.shift" || key == "key.keyboard.right.shift") {
                return "SHIFT";
            }
            if (key == "key.keyboard.left.control" || key == "key.keyboard.right.control") {
                return "CONTROL";
            }
            if (key == "key.keyboard.left.alt" || key == "key.keyboard.right.alt") {
                return "ALT";
            }
            return {};
        }

        void absorb(const std::string& content, bool json, const std::set<std::string>& wanted,
                    std::unordered_map<std::string, std::string>& into) {
            if (json) {
                nlohmann::json doc = nlohmann::json::parse(content, nullptr, false);
                if (!doc.is_object()) {
                    return;
                }
                for (auto it = doc.begin(); it != doc.end(); ++it) {
                    if (it.value().is_string() && wanted.count(it.key()) != 0) {
                        into[it.key()] = blb::strip_formatting(it.value().get<std::string>());
                    }
                }
                return;
            }
            size_t from = 0;
            while (from < content.size()) {
                size_t end = content.find('\n', from);
                std::string line = content.substr(from, (end == std::string::npos ? content.size() : end) - from);
                if (!line.empty() && line.back() == '\r') {
                    line.pop_back();
                }
                size_t equal = line.find('=');
                if (equal != std::string::npos && wanted.count(line.substr(0, equal)) != 0) {
                    into[line.substr(0, equal)] = blb::strip_formatting(line.substr(equal + 1));
                }
                if (end == std::string::npos) {
                    break;
                }
                from = end + 1;
            }
        }

        void loadNames(const std::filesystem::path& folderKey, const std::filesystem::path& folder,
                       const std::set<std::string>& wanted, const std::string& signature, std::string locale) {
            Names& names = folders[folderKey];
            names.loading = true;
            names.asked = signature;
            tasks.run(
                    [folderKey, folder, wanted, locale = std::move(locale)](blb::cancellation_token token) -> Continuation {
                        std::unordered_map<std::string, std::string> zhHk;
                        std::unordered_map<std::string, std::string> zhTw;
                        std::unordered_map<std::string, std::string> zhCn;
                        std::unordered_map<std::string, std::string> english;
                        std::unordered_map<std::string, std::string> mods;
                        std::unordered_map<std::string, std::shared_ptr<const Pixels>> icons;
                        const bool wantHk = locale == "zh-HK";
                        const bool wantCn = locale == "zh-CN" || wantHk;
                        std::error_code error;
                        for (const auto& item : std::filesystem::directory_iterator(folder / "mods", error)) {
                            if (token.is_cancelled()) {
                                return nullptr;
                            }
                            std::string name = blb::to_lower(blb::path_to_utf8(item.path().filename()));
                            if (!name.ends_with(".jar") && !name.ends_with(".jar.disabled")) {
                                continue;
                            }
                            auto zip = blb::zip_reader::open(item.path());
                            if (!zip) {
                                continue;
                            }
                            (void) zip->for_each([&](const blb::zip_entry& entry, blb::zip_reader& reader) {
                                if (entry.directory) {
                                    return true;
                                }
                                std::string path = blb::to_lower(entry.name);
                                if (path.rfind("assets/", 0) != 0 || path.find("/lang/") == std::string::npos) {
                                    return true;
                                }
                                std::string file = path.substr(path.rfind('/') + 1);
                                std::unordered_map<std::string, std::string>* dest = nullptr;
                                if (wantHk && (file == "zh_hk.json" || file == "zh_hk.lang")) {
                                    dest = &zhHk;
                                } else if (wantHk && (file == "zh_tw.json" || file == "zh_tw.lang")) {
                                    dest = &zhTw;
                                } else if (wantCn && (file == "zh_cn.json" || file == "zh_cn.lang")) {
                                    dest = &zhCn;
                                } else if (file == "en_us.json" || file == "en_us.lang") {
                                    dest = &english;
                                }
                                if (dest == nullptr) {
                                    return true;
                                }
                                if (auto content = reader.read_current()) {
                                    absorb(*content, file.ends_with(".json"), wanted, *dest);
                                }
                                return true;
                            });
                            if (auto info = blb::modpack::read_mod(item.path()); info && !info->id.empty()) {
                                mods[info->id] = info->name.empty() ? info->id : info->name;
                                if (!info->icon.empty() && icons.count(info->id) == 0) {
                                    if (auto bytes = blb::modpack::read_mod_icon(*info)) {
                                        if (auto pixels = Pixels::decode(bytes->data(), bytes->size())) {
                                            icons[info->id] = pixels;
                                        }
                                    }
                                }
                            }
                        }
                        if (wantCn) {
                            for (auto& item : zhCn) {
                                english[item.first] = std::move(item.second);
                            }
                        }
                        if (wantHk) {
                            for (auto& item : zhTw) {
                                english[item.first] = std::move(item.second);
                            }
                            for (auto& item : zhHk) {
                                english[item.first] = std::move(item.second);
                            }
                        }
                        return [folderKey, text = std::move(english), mods = std::move(mods),
                                icons = std::move(icons)]() mutable {
                            Names& names = folders[folderKey];
                            names.loading = false;
                            names.text = std::move(text);
                            names.mods = std::move(mods);
                            names.icons = std::move(icons);
                            names.version = ++nameVersions;
                        };
                    },
                    [folderKey](const std::string&) -> Continuation {
                        return [folderKey] {
                            Names& names = folders[folderKey];
                            names.loading = false;
                            names.version = ++nameVersions;
                        };
                    });
        }

        int orderOf(const std::string& id) {
            for (int i = 0; i < (int) std::size(VANILLA); i++) {
                if (id == VANILLA[i].id) {
                    return i;
                }
            }
            return (int) std::size(VANILLA);
        }

        void describe(Binding& binding, const Names& names) {
            if (const Vanilla* vanilla = vanillaOf(binding.id)) {
                binding.name = std::string(I18n::tr(vanilla->name));
                binding.category = std::string(I18n::tr(categoryLabel(vanilla->category)));
                binding.categoryRank = (int) vanilla->category;
                binding.group = VANILLA_GROUP;
                return;
            }
            binding.categoryRank = (int) VanillaCategory::Count;
            auto text = names.text.find(binding.id);
            binding.name = text != names.text.end() && !text->second.empty() ? text->second : prettify(binding.id);
            std::string space = namespaceOf(binding.id);
            binding.group = space.empty() ? std::string(OTHER_GROUP) : space;
            for (const std::string& key : {"key.categories." + space, "key.category." + space}) {
                auto found = names.text.find(key);
                if (found != names.text.end() && !found->second.empty()) {
                    binding.category = found->second;
                    return;
                }
            }
            auto mod = names.mods.find(space);
            if (mod != names.mods.end()) {
                binding.category = mod->second;
            } else {
                binding.category = space.empty() ? std::string(I18n::tr("launch.keys.group.other")) : space;
            }
        }
    }

    const Table& table(const std::filesystem::path& file) {
        if (file.empty()) {
            return EMPTY;
        }
        Cached& cached = tables[blb::fs::path_key(file)];
        unsigned revision = GameOptions::revision(file);
        uint64_t localeGen = I18n::generation();
        const std::map<std::string, std::string>& values = GameOptions::all(file);
        std::filesystem::path folder = file.parent_path();
        std::filesystem::path folderKey = blb::fs::path_key(folder);
        Names& names = folders[folderKey];
        if (cached.built && cached.revision == revision && cached.names == names.version &&
            cached.localeGeneration == localeGen) {
            cached.table.naming = names.loading;
            return cached.table;
        }
        cached.built = true;
        cached.revision = revision;
        cached.names = names.version;
        cached.localeGeneration = localeGen;
        Table fresh;
        std::set<std::string> wanted;
        std::string locale(I18n::current_locale());
        std::string signature = locale + "\n";
        bool hasNonVanilla = false;
        for (const auto& [key, value] : values) {
            if (key.rfind("key_", 0) != 0) {
                continue;
            }
            Binding binding;
            binding.id = key.substr(4);
            Decoded decoded = decode(value);
            binding.key = decoded.key;
            binding.modifier = decoded.modifier;
            binding.suffixed = decoded.suffixed;
            fresh.legacy = fresh.legacy || decoded.legacy;
            describe(binding, names);
            if (vanillaOf(binding.id) == nullptr) {
                std::string space = namespaceOf(binding.id);
                wanted.insert(binding.id);
                wanted.insert("key.categories." + space);
                wanted.insert("key.category." + space);
                signature += binding.id + "\n";
                hasNonVanilla = true;
            }
            fresh.bindings.push_back(std::move(binding));
        }
        fresh.exists = !values.empty();
        std::stable_sort(fresh.bindings.begin(), fresh.bindings.end(), [](const Binding& a, const Binding& b) {
            if (a.categoryRank != b.categoryRank) {
                return a.categoryRank < b.categoryRank;
            }
            std::string catA = blb::to_lower(a.category);
            std::string catB = blb::to_lower(b.category);
            if (catA != catB) {
                return catA < catB;
            }
            int orderA = orderOf(a.id);
            int orderB = orderOf(b.id);
            if (orderA != orderB) {
                return orderA < orderB;
            }
            return blb::to_lower(a.name) < blb::to_lower(b.name);
        });
        std::unordered_map<std::string_view, std::vector<size_t>> byKey;
        std::unordered_map<std::string_view, std::vector<size_t>> byModKey;
        for (size_t i = 0; i < fresh.bindings.size(); ++i) {
            const Binding& binding = fresh.bindings[i];
            if (!bound(binding.key)) {
                continue;
            }
            byKey[binding.key].push_back(i);
            std::string_view modKey = modifierKey(binding.key);
            if (!modKey.empty()) {
                byModKey[modKey].push_back(i);
            }
        }
        auto checkPair = [&](size_t i, size_t j) {
            if (i != j && conflicts(fresh.bindings[i], fresh.bindings[j])) {
                fresh.bindings[i].conflict = true;
                fresh.bindings[j].conflict = true;
            }
        };
        for (const auto& [key, indices] : byKey) {
            (void) key;
            for (size_t i = 0; i < indices.size(); ++i) {
                for (size_t j = i + 1; j < indices.size(); ++j) {
                    checkPair(indices[i], indices[j]);
                }
            }
        }
        for (size_t i = 0; i < fresh.bindings.size(); ++i) {
            const Binding& binding = fresh.bindings[i];
            if (!bound(binding.key) || binding.modifier.empty() || binding.modifier == "NONE") {
                continue;
            }
            auto modBucket = byModKey.find(binding.modifier);
            if (modBucket != byModKey.end()) {
                for (size_t j : modBucket->second) {
                    checkPair(i, j);
                }
            }
        }
        std::map<std::string, Group> grouped;
        for (const Binding& binding : fresh.bindings) {
            Group& group = grouped[binding.group];
            if (group.id.empty()) {
                group.id = binding.group;
                if (binding.group == VANILLA_GROUP) {
                    group.label = "Minecraft";
                } else if (binding.group == DEBUG_GROUP) {
                    group.label = std::string(I18n::tr("launch.keys.group.debug"));
                } else if (binding.group == OPTIFINE_GROUP) {
                    group.label = "OptiFine";
                } else {
                    auto mod = names.mods.find(binding.group);
                    group.label = mod != names.mods.end()  ? mod->second
                            : binding.group == OTHER_GROUP ? std::string(I18n::tr("launch.keys.group.other"))
                                                           : binding.category;
                    auto icon = names.icons.find(binding.group);
                    if (icon != names.icons.end()) {
                        group.icon = icon->second;
                    }
                }
            }
            group.count++;
        }
        for (auto& item : grouped) {
            fresh.groups.push_back(std::move(item.second));
        }
        auto place = [](const Group& group) {
            return group.id == VANILLA_GROUP ? 0 : group.id == DEBUG_GROUP ? 1 : group.id == OTHER_GROUP ? 3 : 2;
        };
        std::stable_sort(fresh.groups.begin(), fresh.groups.end(), [&place](const Group& a, const Group& b) {
            if (place(a) != place(b)) {
                return place(a) < place(b);
            }
            return blb::to_lower(a.label) < blb::to_lower(b.label);
        });
        if (!names.loading && hasNonVanilla && signature != names.asked) {
            loadNames(folderKey, folder, wanted, signature, locale);
        }
        fresh.naming = names.loading;
        cached.table = std::move(fresh);
        return cached.table;
    }

    std::string keyLabel(const std::string& key) {
        if (key.empty() || key == UNBOUND) {
            return std::string(I18n::tr("launch.keys.unbound"));
        }
        if (const KeyDef* def = byName(key)) {
            return std::string(I18n::tr(def->label));
        }
        if (key.rfind("legacy.", 0) == 0) {
            return I18n::trf("launch.keys.legacy_keycode", key.substr(7));
        }
        if (key.rfind("key.mouse.", 0) == 0) {
            return I18n::trf("launch.keys.mouse_button", key.substr(10));
        }
        std::string tail = key.rfind("key.keyboard.", 0) == 0 ? key.substr(13) : key;
        for (char& c : tail) {
            c = c == '.' ? ' ' : (char) std::toupper((unsigned char) c);
        }
        return tail;
    }

    std::string modifierLabel(const std::string& modifier) {
        if (modifier == "CONTROL") {
            return "Ctrl";
        }
        if (modifier == "SHIFT") {
            return "Shift";
        }
        if (modifier == "ALT") {
            return "Alt";
        }
        return {};
    }

    std::string bindingLabel(const Binding& binding) {
        std::string modifier = modifierLabel(binding.modifier);
        std::string key = keyLabel(binding.key);
        return modifier.empty() ? key : modifier + " + " + key;
    }

    bool bound(const std::string& key) {
        return !key.empty() && key != UNBOUND;
    }

    bool matches(const Binding& binding, std::string_view query) {
        return query.empty() || blb::icontains(binding.name, query) || blb::icontains(binding.category, query) ||
                blb::icontains(binding.id, query) || blb::icontains(bindingLabel(binding), query);
    }

    bool conflicts(const Binding& first, const Binding& second) {
        if (!bound(first.key) || !bound(second.key) ||
            (first.group == DEBUG_GROUP) != (second.group == DEBUG_GROUP)) {
            return false;
        }
        std::string_view firstModifier = first.modifier == "NONE" ? std::string_view() : first.modifier;
        std::string_view secondModifier = second.modifier == "NONE" ? std::string_view() : second.modifier;
        if ((!firstModifier.empty() && firstModifier == modifierKey(second.key)) ||
            (!secondModifier.empty() && secondModifier == modifierKey(first.key))) {
            return true;
        }
        return first.key == second.key &&
                (firstModifier.empty() || secondModifier.empty() || firstModifier == secondModifier);
    }

    bool legacyVersion(const std::string& minecraft) {
        if (minecraft.rfind("1.", 0) == 0) {
            return blb::compare_versions(minecraft, "1.13") < 0;
        }
        return minecraft.rfind("b1.", 0) == 0 || minecraft.rfind("a1.", 0) == 0;
    }

    std::vector<CopyTarget> copyTargets(const std::filesystem::path& source) {
        std::vector<CopyTarget> out;
        std::vector<std::filesystem::path> seen;
        std::set<std::filesystem::path> seenKeys;
        auto remember = [&](const std::filesystem::path& path) {
            if (path.empty()) {
                return false;
            }
            std::filesystem::path key = blb::fs::path_key(blb::fs::absolute(path));
            if (seenKeys.count(key) != 0 || std::any_of(seen.begin(), seen.end(), [&](const auto& previous) {
                    return blb::fs::same_file(previous, path);
                })) {
                return false;
            }
            seenKeys.insert(std::move(key));
            seen.push_back(path);
            return true;
        };
        remember(source);
        for (const Instances::Entry& entry : Instances::list()) {
            std::filesystem::path target = GameOptions::fileOf(entry);
            if (!remember(target)) {
                continue;
            }
            CopyTarget row;
            row.file = std::move(target);
            row.version = entry.info.minecraft_version;
            row.ownFile = GameOptions::ownFile(entry);
            row.legacy = legacyVersion(entry.info.minecraft_version);
            if (row.ownFile) {
                row.label = entry.info.id;
            } else {
                const Instances::Source* dir = Instances::source(entry.source);
                std::string dirLabel =
                        dir != nullptr ? dir->label : std::string(I18n::tr("launch.keys.copy.default_dir"));
                row.label = I18n::trf("launch.keys.copy.shared_options", dirLabel);
            }
            out.push_back(std::move(row));
        }
        return out;
    }

    std::string assign(const std::filesystem::path& file, const std::string& id, const std::string& key,
                       bool legacyHint) {
        const Table& current = table(file);
        bool legacy = current.bindings.empty() ? legacyHint : current.legacy;
        bool suffixed = false;
        for (const Binding& binding : current.bindings) {
            if (binding.id == id) {
                suffixed = binding.suffixed;
                break;
            }
        }
        std::string value;
        if (!encode(key, "NONE", suffixed, legacy, value)) {
            return I18n::trf("launch.keys.err.unsupported_key", keyLabel(key));
        }
        return GameOptions::set(file, "key_" + id, value);
    }

    std::string unbind(const std::filesystem::path& file, const std::string& id, bool legacyHint) {
        return assign(file, id, UNBOUND, legacyHint);
    }

    std::string copy(const std::filesystem::path& from, const std::vector<Target>& targets) {
        std::vector<Binding> source = table(from).bindings;
        if (source.empty()) {
            return std::string(I18n::tr("launch.keys.err.nothing_to_copy"));
        }
        struct Pending {
            std::filesystem::path file;
            std::vector<std::pair<std::string, std::string>> values;
        };
        std::vector<Pending> pending;
        for (const Target& target : targets) {
            if (GameOptions::inUse(target.file)) {
                return I18n::trf("launch.keys.err.in_use", blb::path_to_utf8(target.file));
            }
            const Table& destination = table(target.file);
            bool legacy = destination.bindings.empty() ? target.legacy : destination.legacy;
            bool modifiers = std::any_of(destination.bindings.begin(), destination.bindings.end(),
                                         [](const Binding& binding) { return binding.suffixed; });
            std::unordered_map<std::string, bool> suffixes;
            for (const Binding& binding : destination.bindings) {
                suffixes.emplace(binding.id, binding.suffixed);
            }
            Pending write{target.file, {}};
            for (const Binding& binding : source) {
                auto suffix = suffixes.find(binding.id);
                bool suffixed = suffix != suffixes.end() ? suffix->second : modifiers;
                if (modifiers && !binding.modifier.empty() && binding.modifier != "NONE") {
                    suffixed = true;
                }
                std::string value;
                if (!encode(binding.key, binding.modifier, suffixed, legacy, value)) {
                    std::string combination = bound(binding.key) ? bindingLabel(binding) : keyLabel(binding.key);
                    if (bound(binding.key) && !binding.modifier.empty() && binding.modifier != "NONE" &&
                        modifierLabel(binding.modifier).empty()) {
                        combination = binding.modifier + " + " + keyLabel(binding.key);
                    }
                    return I18n::trf("launch.keys.err.cannot_copy_binding", blb::path_to_utf8(target.file),
                                     binding.name, combination);
                }
                write.values.push_back({"key_" + binding.id, value});
            }
            pending.push_back(std::move(write));
        }
        size_t copied = 0;
        for (const Pending& write : pending) {
            std::string error = GameOptions::setAll(write.file, write.values);
            if (!error.empty()) {
                std::string file = blb::path_to_utf8(write.file);
                if (copied > 0) {
                    return I18n::trf("launch.keys.err.copy_partial", copied, file, error);
                }
                return I18n::trf("launch.keys.err.copy_failed", file, error);
            }
            ++copied;
        }
        return {};
    }

    void poll() {
        tasks.poll();
    }

    void shutdown() {
        tasks.stop();
    }
}
