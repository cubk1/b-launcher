#include "app/launch/Placeholders.h"

#include <core/base/fs.hpp>
#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>
#include <core/instance/instance_manager.hpp>
#include <core/launcher/arguments.hpp>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

namespace blb = b_launcher_base;

namespace {

    int failures = 0;

    void check(bool condition, const char* label) {
        if (!condition) {
            std::fprintf(stderr, "FAIL [%s]\n", label);
            ++failures;
        }
    }

    void checkEq(const std::string& got, const std::string& want, const char* label) {
        if (got != want) {
            std::fprintf(stderr, "FAIL [%s]: got='%s', want='%s'\n", label, got.c_str(), want.c_str());
            ++failures;
        }
    }

    Placeholders::Context sampleContext() {
        Placeholders::Context ctx;
        ctx.launcherVersion = "0.7.0";
        ctx.launcherName = "B Launcher";
        ctx.path = "D:\\Games\\Launcher\\";
        ctx.pathWithName = "D:\\Games\\Launcher\\b-launcher.exe";
        ctx.pathTemp = "D:\\Games\\.minecraft\\blb-cache\\";
        ctx.date = "2026/12/13";
        ctx.time = "14:05:09";
        ctx.java = "C:\\Program Files\\Java\\jdk-21\\bin\\";
        ctx.minecraft = "D:\\Games\\.minecraft\\";
        ctx.versionPath = "D:\\Games\\.minecraft\\versions\\MyInst\\";
        ctx.versionIndie = "D:\\Games\\.minecraft\\versions\\MyInst\\";
        ctx.name = "MyInst";
        ctx.version = "1.21.4";
        ctx.forge = "47.2.0";
        ctx.fabric = "0.16.10";
        ctx.neoforge = "21.4.0";
        ctx.quilt = "0.27.0";
        ctx.optifine = "HD_U_I9";
        ctx.cleanroom = "0.3.1";
        ctx.legacyFabric = "0.15.0";
        ctx.liteloader = "true";
        ctx.user = "Steve";
        ctx.uuid = "0123456789abcdef0123456789abcdef";
        ctx.login = "Microsoft";
        ctx.variables["pack"] = "SkyBlock";
        ctx.variables["empty"] = "";
        ctx.variables["nested_val"] = "Hello {user} {variable:pack}";
        ctx.variables["self"] = "{variable:self}";
        return ctx;
    }

    void testBasicAndAliases() {
        Placeholders::Context ctx = sampleContext();
        checkEq(Placeholders::replace("plain text without tags", ctx), "plain text without tags", "plain");
        checkEq(Placeholders::replace("{launcher_name} {launcher_version}", ctx), "B Launcher 0.7.0", "launcher");
        checkEq(Placeholders::replace("{path}|{path_with_name}|{path_temp}", ctx),
                "D:\\Games\\Launcher\\|D:\\Games\\Launcher\\b-launcher.exe|D:\\Games\\.minecraft\\blb-cache\\",
                "paths");
        checkEq(Placeholders::replace("{date} {time}", ctx), "2026/12/13 14:05:09", "datetime");
        checkEq(Placeholders::replace("{java}|{minecraft}|{verpath}|{version_path}|{verindie}|{version_indie}", ctx),
                "C:\\Program Files\\Java\\jdk-21\\bin\\|D:\\Games\\.minecraft\\|"
                "D:\\Games\\.minecraft\\versions\\MyInst\\|D:\\Games\\.minecraft\\versions\\MyInst\\|"
                "D:\\Games\\.minecraft\\versions\\MyInst\\|D:\\Games\\.minecraft\\versions\\MyInst\\",
                "mc_paths");
        checkEq(Placeholders::replace("{name} {version} {forge} {fabric} {neoforge} {quilt} {optifine} {cleanroom} "
                                      "{legacy_fabric} {liteloader}",
                                      ctx),
                "MyInst 1.21.4 47.2.0 0.16.10 21.4.0 0.27.0 HD_U_I9 0.3.1 0.15.0 true", "loaders");
        checkEq(Placeholders::replace("{user}:{uuid}:{login}", ctx), "Steve:0123456789abcdef0123456789abcdef:Microsoft",
                "login");

        Placeholders::Context stamped;
        Placeholders::stampNow(stamped);
        check(!stamped.date.empty() && stamped.date.find('/') != std::string::npos, "stampNow_date");
        check(stamped.time.size() == 8 && stamped.time[2] == ':' && stamped.time[5] == ':', "stampNow_time");
    }

    void testDollarAndUnknownPreserved() {
        Placeholders::Context ctx = sampleContext();
        checkEq(Placeholders::replace("${name}", ctx), "${name}", "dollar_name");
        checkEq(Placeholders::replace("${version_name} ${version_type}", ctx), "${version_name} ${version_type}",
                "dollar_mojang");
        checkEq(Placeholders::replace("${variable:pack} ${variable:missing:def}", ctx),
                "${variable:pack} ${variable:missing:def}", "dollar_variable");
        checkEq(Placeholders::replace("${name}-{user}", ctx), "${name}-Steve", "dollar_adjacent");
        checkEq(Placeholders::replace("$ {user}", ctx), "$ Steve", "dollar_space");
        checkEq(Placeholders::replace("{title} - {user} ({version})", ctx), "{title} - Steve (1.21.4)",
                "unknown_title");
        checkEq(Placeholders::replace("{unknown}{}", ctx), "{unknown}{}", "unknown_and_empty");
    }

    void testVariables() {
        Placeholders::Context ctx = sampleContext();
        checkEq(Placeholders::replace("{variable:pack}", ctx), "SkyBlock", "var_present");
        checkEq(Placeholders::replace("{variable:pack:Fallback}", ctx), "SkyBlock", "var_present_ignores_default");
        checkEq(Placeholders::replace("{variable:empty:Fallback}", ctx), "", "var_empty_value_not_fallback");
        checkEq(Placeholders::replace("{variable:missing}", ctx), "", "var_missing_empty");
        checkEq(Placeholders::replace("{variable:missing:DefaultValue}", ctx), "DefaultValue", "var_missing_default");
        checkEq(Placeholders::replace("{variable:missing:默认值}", ctx), "默认值", "var_missing_utf8_default");
        checkEq(Placeholders::replace("{variable:missing:https://example.com:8080/x}", ctx),
                "https://example.com:8080/x", "var_default_with_colons");
        checkEq(Placeholders::replace("{variable:}", ctx), "{variable:}", "var_empty_name");
        checkEq(Placeholders::replace("{variable::def}", ctx), "{variable::def}", "var_empty_name_with_default");
        checkEq(Placeholders::replace("{variable:missing:{user}}", ctx), "Steve", "var_nested_default_tag");
        checkEq(Placeholders::replace("{variable:pack:{user}}", ctx), "SkyBlock", "var_present_nested_default");
        checkEq(Placeholders::replace("{variable:missing:{variable:pack:fallback}}", ctx), "SkyBlock",
                "var_nested_default_var_hit");
        checkEq(Placeholders::replace("{variable:missing:{variable:also_missing:{version}}}", ctx), "1.21.4",
                "var_nested_default_chain");
        checkEq(Placeholders::replace("{variable:missing:prefix-{user}-{version}}", ctx), "prefix-Steve-1.21.4",
                "var_nested_default_mixed");
        checkEq(Placeholders::replace("{variable:missing:${version_name}}", ctx), "${version_name}",
                "var_nested_default_dollar_preserved");
        checkEq(Placeholders::replace("{variable:missing:{title}}", ctx), "{title}",
                "var_nested_default_unknown_preserved");
        checkEq(Placeholders::replace("{variable:nested_val:fallback}", ctx), "Hello {user} {variable:pack}",
                "var_value_still_not_reexpanded_with_fallback");
        checkEq(Placeholders::replace("{variable:missing:hi {user}", ctx), "{variable:missing:hi Steve",
                "var_unclosed_resyncs_inner_tag");
        std::string deep = "{user}";
        for (int i = 0; i < 24; ++i) {
            deep = "{variable:missing:" + deep + "}";
        }
        check(!Placeholders::replace(deep, ctx).empty(), "var_deep_nesting_bounded");
    }

    void testNestedAndUnclosedBraces() {
        Placeholders::Context ctx = sampleContext();
        checkEq(Placeholders::replace("{{name}}", ctx), "{MyInst}", "nested_double_braces");
        checkEq(Placeholders::replace("{prefix{user}}", ctx), "{prefixSteve}", "nested_prefix");
        checkEq(Placeholders::replace("{a{b{version}}}", ctx), "{a{b1.21.4}}", "nested_deep");
        checkEq(Placeholders::replace("{unclosed", ctx), "{unclosed", "unclosed_simple");
        checkEq(Placeholders::replace("{unclosed {user}", ctx), "{unclosed Steve", "unclosed_before_valid");
        checkEq(Placeholders::replace("{user} {unclosed", ctx), "Steve {unclosed", "valid_before_unclosed");
        checkEq(Placeholders::replace("trailing}", ctx), "trailing}", "stray_close");
        checkEq(Placeholders::replace("{variable:unclosed", ctx), "{variable:unclosed", "unclosed_variable");
    }

    void testNoSecondPassExpansion() {
        Placeholders::Context ctx = sampleContext();
        ctx.path = "C:\\Users\\{name}\\AppData\\";
        ctx.user = "{version}{variable:pack}";
        ctx.name = "Dir{user";

        checkEq(Placeholders::replace("{path}saves", ctx), "C:\\Users\\{name}\\AppData\\saves",
                "value_with_tag_not_reexpanded");
        checkEq(Placeholders::replace("{user}", ctx), "{version}{variable:pack}", "user_with_tags_not_reexpanded");
        checkEq(Placeholders::replace("{name}-{version}", ctx), "Dir{user-1.21.4",
                "value_with_open_brace_does_not_affect_next_tag");
        checkEq(Placeholders::replace("{variable:nested_val}", ctx), "Hello {user} {variable:pack}",
                "variable_value_not_reexpanded");
        checkEq(Placeholders::replace("{variable:self}", ctx), "{variable:self}", "self_referencing_variable_safe");
    }

    void testDisplayHelpers() {
        I18n::set_locale("en-US");
        Placeholders::Item withAlias{Placeholders::Group::Minecraft, "{verindie}", "{version_indie}",
                                     I18n::key("launch.placeholders.desc.verindie"), "D:\\mc\\"};
        checkEq(Placeholders::displayTag(withAlias), "{verindie} / {version_indie}", "display_tag_alias");
        Placeholders::DisplayValue shown = Placeholders::displayValue(withAlias);
        checkEq(shown.text, "D:\\mc\\", "display_value_normal");
        check(!shown.muted, "display_value_not_muted");

        Placeholders::Item noAlias{Placeholders::Group::Login, "{user}", "", I18n::key("launch.placeholders.desc.user"),
                                   ""};
        checkEq(Placeholders::displayTag(noAlias), "{user}", "display_tag_no_alias");
        Placeholders::DisplayValue empty = Placeholders::displayValue(noAlias);
        check(empty.muted && !empty.text.empty(), "display_value_empty_muted");

        Placeholders::Item autoJava{Placeholders::Group::Minecraft,
                                    "{java}",
                                    "",
                                    I18n::key("launch.placeholders.desc.java"),
                                    "",
                                    true,
                                    true,
                                    false};
        Placeholders::DisplayValue autoShown = Placeholders::displayValue(autoJava);
        check(autoShown.muted && autoShown.text == std::string(I18n::tr("ui.instances.placeholders.auto_java")),
              "display_value_auto_java");

        Placeholders::Item varItem{Placeholders::Group::Advanced,
                                   "{variable:name}",
                                   "{variable:name:default}",
                                   I18n::key("launch.placeholders.desc.variable"),
                                   "",
                                   false,
                                   false,
                                   true};
        Placeholders::DisplayValue varShown = Placeholders::displayValue(varItem);
        check(varShown.muted && varShown.text == std::string(I18n::tr("ui.instances.placeholders.variable_hint")),
              "display_value_variable");
    }

    struct TempDir {
        std::filesystem::path path;
        explicit TempDir(const char* name) : path(std::filesystem::temp_directory_path() / name) {
            std::error_code ec;
            std::filesystem::remove_all(path, ec);
        }
        ~TempDir() {
            std::error_code ec;
            std::filesystem::remove_all(path, ec);
        }
    };

    std::vector<std::string> argsAfter(const std::vector<std::string>& args, const std::string& flag) {
        std::vector<std::string> out;
        for (size_t i = 0; i + 1 < args.size(); ++i) {
            if (args[i] == flag) {
                out.push_back(args[i + 1]);
            }
        }
        return out;
    }

    void testInstanceSettingsAndVersionType() {
        TempDir dir("blb_unit_test_placeholders_wt_ci");
        blb::meta::game_layout layout(dir.path);

        // 1. Modern version json (arguments.game array)
        check(bool(blb::fs::create_directories(layout.version_dir("ModernInst"))), "create_modern_dir");
        const char* modernJson = R"({
            "id": "ModernInst",
            "type": "release",
            "mainClass": "net.minecraft.client.main.Main",
            "arguments": {
                "game": ["--username", "${auth_player_name}", "--versionType", "${version_type}", "--gameDir", "${game_directory}"]
            }
        })";
        check(bool(blb::fs::write_file_atomic(layout.version_json("ModernInst"), modernJson)), "write_modern_json");

        // 2. Legacy version json (minecraftArguments single string)
        check(bool(blb::fs::create_directories(layout.version_dir("LegacyInst"))), "create_legacy_dir");
        const char* legacyJson = R"({
            "id": "LegacyInst",
            "type": "release",
            "mainClass": "net.minecraft.client.main.Main",
            "minecraftArguments": "--username ${auth_player_name} --version ${version_name} --versionType ${version_type} --gameDir ${game_directory}"
        })";
        check(bool(blb::fs::write_file_atomic(layout.version_json("LegacyInst"), legacyJson)), "write_legacy_json");

        blb::instance::instance_manager mgr(layout);
        blb::instance::instance_settings saved;
        saved.window_title = "{title} - {user} ({version})";
        saved.custom_info = "B Launcher {version} 自定义 信息";
        check(bool(mgr.save_settings("ModernInst", saved)), "save_modern_settings");

        auto loaded = mgr.load_settings("ModernInst");
        check(bool(loaded), "load_modern_settings");
        if (loaded) {
            checkEq(loaded->window_title, "{title} - {user} ({version})", "roundtrip_window_title");
            checkEq(loaded->custom_info, "B Launcher {version} 自定义 信息", "roundtrip_custom_info");
        }

        auto modernInst = mgr.get("ModernInst");
        check(bool(modernInst), "get_modern_inst");
        auto modernResolved = blb::meta::resolve_version(layout, "ModernInst");
        check(bool(modernResolved), "resolve_modern");

        Placeholders::Context ctx = sampleContext();
        if (modernInst && modernResolved) {
            blb::launch::launch_context lctx;
            lctx.version = &*modernResolved;
            lctx.layout = &layout;
            lctx.account.name = "Steve";
            lctx.account.uuid = "00000000000000000000000000000001";
            lctx.java.executable = dir.path / "java";
            lctx.java.major = 21;
            lctx.game_directory = dir.path;
            lctx.natives_directory = dir.path / "natives";
            lctx.settings = mgr.launch_settings_for(*modernInst);
            lctx.settings.version_type = Placeholders::replace(lctx.settings.version_type, ctx);

            auto cmd = blb::launch::build_launch_command(lctx);
            check(bool(cmd), "build_modern_cmd");
            if (cmd) {
                auto vt = argsAfter(cmd->game_args, "--versionType");
                check(vt.size() == 1, "modern_version_type_single");
                if (vt.size() == 1) {
                    checkEq(vt[0], "B Launcher 1.21.4 自定义 信息", "modern_version_type_value");
                }
                check(cmd->game_args.size() == 6, "modern_game_args_not_split");
            }

            lctx.settings.version_type.clear();
            auto cmdDefault = blb::launch::build_launch_command(lctx);
            check(bool(cmdDefault), "build_modern_default_cmd");
            if (cmdDefault) {
                auto vt = argsAfter(cmdDefault->game_args, "--versionType");
                check(vt.size() == 1 && vt[0] == "release", "modern_version_type_fallback");
            }

            // Verify extra_jvm_args and expand_arg prevent cross-expansion with ${...} and drop empty expanded args.
            blb::launch::launch_context secCtx;
            secCtx.version = &*modernResolved;
            secCtx.layout = &layout;
            secCtx.account.name = "Steve";
            secCtx.account.uuid = "00000000000000000000000000000001";
            secCtx.account.access_token = "SECRET_TOKEN_12345";
            secCtx.java.executable = dir.path / "java";
            secCtx.java.major = 21;
            secCtx.game_directory = dir.path / "{user}";
            secCtx.natives_directory = dir.path / "natives";
            secCtx.settings.version_id = "ModernInst";
            secCtx.settings.default_jvm_tuning = false;
            secCtx.settings.jvm_args = {
                    "{variable:missing}",
                    "-Ddir={path}",
                    "-Dgd=${game_directory}",
                    "-Dmix=${version_name}-{user}",
            };
            secCtx.settings.game_args = {
                    "{variable:missing}",
                    "--keep-empty",
                    "",
                    "--tag",
                    "${version_name}-{user}",
            };
            secCtx.extra_jvm_args = {
                    "-Dlauncheragent.window.title=${auth_access_token} {title}",
            };
            Placeholders::Context tricky = ctx;
            tricky.path = "D:\\${auth_access_token}\\";
            secCtx.expand_arg = [&tricky](std::string_view arg) { return Placeholders::replace(arg, tricky); };

            auto secCmd = blb::launch::build_launch_command(secCtx);
            check(bool(secCmd), "build_security_cmd");
            if (secCmd) {
                auto hasArg = [](const std::vector<std::string>& args, const std::string& target) {
                    for (const auto& a : args) {
                        if (a == target) return true;
                    }
                    return false;
                };
                check(!hasArg(secCmd->jvm_args, ""), "empty_expanded_jvm_arg_dropped");
                check(hasArg(secCmd->jvm_args, "-Dlauncheragent.window.title=${auth_access_token} {title}"),
                      "extra_jvm_args_not_substituted");
                check(hasArg(secCmd->jvm_args, "-Ddir=D:\\${auth_access_token}\\"),
                      "expanded_placeholder_not_resubstituted_with_mojang");
                check(hasArg(secCmd->jvm_args, "-Dgd=" + blb::path_to_native(secCtx.game_directory)),
                      "mojang_var_not_resubstituted_with_placeholder");
                check(hasArg(secCmd->jvm_args, "-Dmix=ModernInst-Steve"), "mixed_mojang_and_placeholder");

                check(hasArg(secCmd->game_args, "--keep-empty"), "game_args_explicit_empty_flag");
                check(hasArg(secCmd->game_args, ""), "game_args_explicit_empty_value_preserved");
                check(hasArg(secCmd->game_args, "ModernInst-Steve"), "game_args_mixed_expanded");
                // 6 version args + 4 kept user args (--keep-empty, "", --tag, ModernInst-Steve) = 10
                check(secCmd->game_args.size() == 10, "empty_expanded_game_arg_dropped");
            }
        }

        // Verify legacy minecraftArguments keeps spaces in custom_info as a single --versionType argument.
        auto legacyResolved = blb::meta::resolve_version(layout, "LegacyInst");
        check(bool(legacyResolved), "resolve_legacy");
        if (legacyResolved) {
            blb::launch::launch_context lctx;
            lctx.version = &*legacyResolved;
            lctx.layout = &layout;
            lctx.account.name = "Steve";
            lctx.account.uuid = "00000000000000000000000000000001";
            lctx.java.executable = dir.path / "java";
            lctx.java.major = 8;
            lctx.game_directory = dir.path;
            lctx.natives_directory = dir.path / "natives";
            lctx.settings.version_id = "LegacyInst";
            lctx.settings.version_type = Placeholders::replace("My Pack {version} with spaces 测试", ctx);

            auto cmd = blb::launch::build_launch_command(lctx);
            check(bool(cmd), "build_legacy_cmd");
            if (cmd) {
                auto vt = argsAfter(cmd->game_args, "--versionType");
                check(vt.size() == 1, "legacy_version_type_single");
                if (vt.size() == 1) {
                    checkEq(vt[0], "My Pack 1.21.4 with spaces 测试", "legacy_version_type_with_spaces");
                }
                // --username Steve --version LegacyInst --versionType <value> --gameDir <dir> => exactly 8 tokens
                check(cmd->game_args.size() == 8, "legacy_game_args_count_not_split");
            }

            lctx.settings.version_type.clear();
            auto cmdDefault = blb::launch::build_launch_command(lctx);
            check(bool(cmdDefault), "build_legacy_default_cmd");
            if (cmdDefault) {
                auto vt = argsAfter(cmdDefault->game_args, "--versionType");
                check(vt.size() == 1 && vt[0] == "release", "legacy_version_type_fallback");
            }
        }
    }
}

int main() {
    testBasicAndAliases();
    testDollarAndUnknownPreserved();
    testVariables();
    testNestedAndUnclosedBraces();
    testNoSecondPassExpansion();
    testDisplayHelpers();
    testInstanceSettingsAndVersionType();

    if (failures > 0) {
        std::fprintf(stderr, "%d test(s) failed\n", failures);
        return 1;
    }
    std::printf("All placeholder tests passed.\n");
    return 0;
}
