<img src="assets/images/logo.svg" width="100" alt="logo" />

## B Launcher™

轻量 Minecraft 启动器，使用纯C++开发

QQ交流群：858714745

## Discord 游戏动态

Discord 游戏动态默认关闭。要分享动态，请在「设置 → 全局启动项」中开启「在 Discord 显示启动器和实例动态」，并在 Discord 桌面客户端中允许分享游戏动态。

没有实例运行时，Discord 显示「正在浏览启动器」。游戏启动后，动态会显示实例名、Minecraft 版本和游玩时长。多开时优先显示最近启动且仍在运行的实例，退出最后一个实例后恢复启动器动态。

启动器最小化或隐藏时仍会更新动态。退出启动器或关闭开关后，动态会清除。

## 构建与安装

```bash
pip install fonttools
scoop install upx

cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
cmake --build build --config MinSizeRel

# For Linux distribution packages, use the shared libraries of the system and turn off the update check:
cmake -S . -B build -G Ninja -DBLB_SYSTEM_LIBS=ON -DBLB_UPDATE_CHECK=OFF

# For NixOS:
nix run github:cubk1/b-launcher
# or add the github:cubk1/b-launcher flake and put b-launcher.packages.${system}.default in your package list.
# The launcher finds Java in JAVA_HOME and PATH, for example environment.systemPackages = [ pkgs.jdk21 ].
# To give more JDKs to the launcher, use .override { jdks = [ pkgs.jdk8 pkgs.jdk21 ]; } on the package.
# The wrapper puts them in PATH of the launcher, before the PATH of the system.
# additionalLibs and additionalPrograms in .override add libraries and programs for the game.
# The launcher uses the Java version that the game needs.
# With programs.nix-ld.enable = true, the launcher can also download Java.
# Feature switches in .override:
#   textToSpeechSupport (default true on Linux): flite for the narrator of the game.
#   gamemodeSupport (default false): gamemoderun for the wrapper setting of an instance. It also
#     needs programs.gamemode.enable = true. For example .override { gamemodeSupport = true; }.

# For macOS (aarch64-darwin): the same flake builds bin/b-launcher and "Applications/B Launcher.app".
# The jdks and additionalPrograms of .override work as on NixOS. textToSpeechSupport and
# gamemodeSupport are for Linux only, and additionalLibs has no effect.
nix run github:cubk1/b-launcher
```

## Unix数据目录

Linux和macOS将配置、账户写入`$XDG_DATA_HOME/b-launcher/`，默认路径为`~/.local/share/b-launcher/`。`XDG_DATA_HOME`必须是绝对路径。首次读取时会迁移旧目录中的配置和账户。

## AI用量

由 [agent-usage](https://github.com/1zun4/agent-usage) 统计：

<picture>
  <source media="(prefers-color-scheme: dark)" srcset=".github/ai-usage-dark.svg">
  <img alt="B Launcher 用到的 AI 模型和花费" src=".github/ai-usage-light.svg">
</picture>
