# 上游源码与版本固定

本仓库已将 Starfall（含 YRpp）与 MOEE 源码正式纳入 `third_party/` 并直接修改维护，不再依赖 `repos/` 检出或 `patches/` 补丁目录。上游来源、原始提交与许可证/署名信息固定如下：

| 目录 | 上游 | 用途 | 固定基线 |
|---|---|---|---|
| `third_party/starfall/` | [windswhisper/starfall](https://github.com/windswhisper/starfall) | 玩法运行时（`HEXCore.dll` / `HEXCore.mix`） | `661d1847a101a5b42f8a65a8e11c774df09e6afd`（Release Starfall Lab 0.48, 2026-12-13） |
| `third_party/starfall/references/Phobos/YRpp/` | [Phobos-developers/YRpp](https://github.com/Phobos-developers/YRpp) | 引擎接口头文件 | `8d7e43ef26add6bdf593a2469b64cf75e4a841f8` |
| `third_party/moee/` | [MagicShiba/MO_ExperienceEnhancements](https://github.com/MagicShiba/MO_ExperienceEnhancements) | 界面插件（`MOExperience.dll` 与双语资源） | `v1.05.796`，`a529eeea932ac778df6b30516fe3b068926833ac` |

## 维护约定

- 接入代码直接修改 `third_party/` 内源码，不再拆成补丁文件；历史对照使用 Git 标签 `pre-vendor` 与合并后提交的 diff。
- 不再跟踪 Starfall / MOEE 上游仓库更新；MOEE 的 bug 在本仓库源码内自行修复。
- 保留 Starfall 的 `LICENSE` / `COPYING` 与署名；保留 MOEE 原作者署名与来源说明（`third_party/moee/README.md`、包内 `MO-Hextech/MOEE-version.txt`）。
- `third_party/moee/src/HexDisplay.h` 通过相对路径直接引用唯一的 C ABI 头文件 `src/hex/integration/DisplayApi.h`，不再复制第二份。
- `third_party/moee/build-common.bat` 与 `build-fast.bat` 已移除向仓库外复制 DLL/语言文件的部署步骤，产物由 `tools/build_moee.py` 收集到 `build/release/artifacts/integrated`。

## 构建

- `tools/build_runtime.cmd` 直接从 `third_party/starfall` 编译 `HEXCore.dll` / `HEXCore.mix`，固定输出 `build/release/artifacts/integrated`。
- `tools/build_moee.py` 直接在 `third_party/moee` 调用 `build-full.bat` 编译 MOEE，并负责零覆盖单包打包与 29 项/SHA-256/黑名单/PE 校验。
- `tools/build_bridge.py` 编译启动器面板桥（`HEX.SkirmishBridge.dll`）、x64 原生引导库（`HEX.Bootstrap.x64.dll`）与 x64 注入器（`HEX.LauncherInjector.exe`），并下载/校验固定的 Harmony 包到 `build/cache/`。
- `tools/make_release.cmd` 一键完成核心测试、卡表生成、编译、桥接构建、零覆盖单包打包与清单校验；只出包，不自动安装到游戏目录。
- 需要 MSVC x86、32 位 MinGW i686（`MOE_MINGW`）、x64 编译环境（64 位 MinGW-w64 `g++`，或 MSVC x64 工具链回退）、.NET Framework 4.x C# 编译器与 Python；授权说明、构建命令和安装步骤见[项目架构说明](../docs/20_项目架构说明.md)。

## 构建期获取的二进制依赖（不纳入 `third_party/` 源码树）

| 依赖 | 版本 | 获取方式与固定 SHA-256 | 随包许可 |
|---|---|---|---|
| Harmony（Lib.Harmony，`0Harmony.dll`） | `2.3.3` | 从 NuGet 下载 `lib.harmony.2.3.3.nupkg` 到 `build/cache/`；nupkg SHA-256 `87b63ddb92f04fcb89c30b7ebae473c948dd65e80569eb94aef08b163bc3bf63`，其中 `lib/net48/0Harmony.dll` SHA-256 `498ede1d20a87afaa6c7b1ed5b3beb505b01dc418b952c1be5c322204404b033` | MIT（Andreas Pardeike）；包内 `MO-Hextech/Bridge/LICENSE-Harmony.txt` 来自官方包 `LICENSE` |
| SyringeEx（`SyringeEx.exe`） | `v0.1.0.4` | `Syringe-v0.1.0.4.zip` SHA-256 `0cbc8723c7f0c6ba0c91bf6f0cd6945f6afe533b7a60c0c09c625c10bb2d9f88`，内部 `Syringe.exe` SHA-256 `cda64be81b86d99ebefa4fe21b54bf71158f639f9f4baa9b3c92d9de5f22b972`（重命名随包为 `SyringeEx.exe`） | 随包保留 `MO-Hextech/SyringeEx/LICENSE` 与 `NOTICE.txt` |

两项下载都缓存于 `build/cache/`，哈希不符直接中止构建，不覆盖本地已有缓存。
