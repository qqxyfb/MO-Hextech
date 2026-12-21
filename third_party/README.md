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
- `tools/build_moee.py` 直接在 `third_party/moee` 调用 `build-full.bat` 编译 MOEE，并负责双包打包与 22 项/SHA-256 校验。
- `tools/make_release.cmd` 一键完成核心测试、正式/QA 卡表、编译、双包打包与清单校验；只出包，不自动安装到游戏目录。
- 需要 MSVC x86、32 位 MinGW i686（`MOE_MINGW`）与 Python；授权说明、构建命令和验收步骤见[整合说明](../docs/27_MOEE整合与显示接口.md)。
