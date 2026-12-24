# MO-Hextech

**《心灵终结 3.3.6》（Mental Omega，基于 YR 1.001 + Ares 3.0）的玩法扩展插件**—— 用「海克斯卡片」给遭遇战加一层可配置的构筑玩法。通过独立的 `HEXCore.dll` / `HEXCore.mix` / `HEXCore.ini` 提供运行时与配置，不修改 `gamemd.exe`、MO 的任何 MIX 或 `rulesmo.ini`。整合版同时附带适配的 `MOExperience.dll` 显示界面。

> **English**: A gameplay-extension plugin for Mental Omega 3.3.6. It adds a configurable "Hextech card" layer to skirmish/multiplayer: cards are earned from tech buildings, timed beats and purchases, and change how you build and fight. It runs standalone or with the bundled [MO_ExperienceEnhancements](https://github.com/MagicShiba/MO_ExperienceEnhancements) companion.

当前为**开发测试版**：`tools/make_release.cmd` 产出唯一测试包 `build/release/MO-Hextech.zip`（22 项，含 `MO-Hextech/SHA256SUMS`），当前为单一测试包。`config/HEXCore.ini` 共 554 个卡片章节，含通用 64、盟军 129、苏系 128、厄普西隆 127、焚风 106。厄普西隆已接入开发版；本轮新增/合并卡已全部实现并取消 `Deferred` 进入非暂缓设计池，但未实机验收、未出包。联机双方须使用同版配置及协议 8。

## 安装

1. 关闭游戏和客户端。
2. 将 `build/release/MO-Hextech.zip` 全部内容解压到 `MentalOmegaClient.exe` 所在目录，合并同名文件夹并覆盖。包内已包含 `SyringeEx.exe`、启动配置、`HEXCore` 三件套、适配版 `MOExperience.dll` 及中英文资源、六个音效与校验清单；原版 `Syringe.exe` 会保留。
3. 直接覆盖不会自动备份。请先备份 `Resources\ClientDefinitions.ini`、`HEXCore.ini`、`MOExperience.ini`、`HEXCore.dll`、`HEXCore.mix`、`MOExperience.dll` 和 `MOExperienceResources` 下的语言文件。联机双方必须使用同一测试包与配置。

启动配置位于 `Resources\ClientDefinitions.ini`：

```ini
GameLauncherExecutableName=SyringeEx.exe
ExtraCommandLineParams= --args="-SPAWN -CD -SPEEDCONTROL -LOG -AFFINITY:255" --nodetach
```

若出现“Error launching SyringeEx.exe”，核对 `MentalOmegaClient.exe`、`gamemd.exe`、`SyringeEx.exe` 位于同一层，并保留 `Client\client.log` 中的 `Launch executable`、`Launch arguments` 与随后错误。完整的脚本安装/还原、停用步骤见 [项目架构说明](docs/20_项目架构说明.md)。

## 快速构建与试玩

需要 MSVC x86、32 位 MinGW i686（`MOE_MINGW` 指向其 `bin` 目录）与 Python：

```powershell
$env:MOE_MINGW = 'C:\Tools\msys64\mingw32\bin'
.\tools\make_release.cmd
.\tools\playtest.cmd -Mode Both -Pool Focus
```

`make_release.cmd` 依次执行核心测试、焚风卡表生成、HEXCore 与 MOEE 编译、单包打包及 22 项/SHA-256 校验，输出固定到 `build/release`，只出包、不自动覆盖游戏目录。仅编译核心可运行 `.\tools\build_core.cmd`；卡表审计运行 `python tools/card_pool_audit.py`。

## 文档入口

AI 协作请先读 [`docs/00_AI开发总览.md`](docs/00_AI开发总览.md)（文档地图、强制要求、每次修改后的步骤）。

| 文档 | 内容 |
|---|---|
| [`docs/00_AI开发总览.md`](docs/00_AI开发总览.md) | AI 提示词、文档引导、修改流程与验收清单 |
| [`docs/01_开发进度.md`](docs/01_开发进度.md) | 当前状态、已完成能力、待办与未实机项 |
| [`docs/10_海克斯卡片玩法设计.md`](docs/10_海克斯卡片玩法设计.md) | 玩法规则、获取/抽取/令牌/联机/UI、§14 数值结算唯一口径 |
| [`docs/11_通用卡片.md`](docs/11_通用卡片.md) | 通用卡片 62 张设计与说明 |
| [`docs/12_盟军篇卡片设计.md`](docs/12_盟军篇卡片设计.md) | 盟军卡片 129 张设计与实现边界 |
| [`docs/13_苏系篇卡片设计.md`](docs/13_苏系篇卡片设计.md) | 苏系卡片 128 张设计与实现边界 |
| [`docs/14_厄普西隆篇卡片设计.md`](docs/14_厄普西隆篇卡片设计.md) | 厄普西隆 127 张卡的效果、原生依据及实现（本轮变更卡已全部非暂缓接入） |
| [`docs/15_焚风篇卡片设计.md`](docs/15_焚风篇卡片设计.md) | 焚风卡片 96 张设计与实现状态 |
| [`docs/20_项目架构说明.md`](docs/20_项目架构说明.md) | 核心模块、运行时、显示接口、能力层、构建出包与安装还原 |
| [`docs/21_开发规范与约束.md`](docs/21_开发规范与约束.md) | 原生优先、设计/联机/显示/构建约束、测试与提交规范 |
| [`docs/mental-omega-336-codex/`](docs/mental-omega-336-codex/SKILL.md) | 游戏单位/技能/机制参考 skill |
| [`docs/18_卡池前置与实现核查.csv`](docs/18_卡池前置与实现核查.csv) | `card_pool_audit.py` 生成的关系索引（不手改） |

## 仓库结构

```text
src/hex/                自有 C++17 卡片核心与 Starfall 适配接口
third_party/starfall/   上游 Starfall 源码 + 固定版本 YRpp（直接修改）
third_party/moee/       上游 MOEE 源码（直接修改，保留作者署名）
config/                 唯一 HEXCore.ini 与客户端覆盖配置
assets/audio/           随包音效
tools/                  构建、出包、卡表审计、试玩与安装脚本
tests/hex/              核心模拟测试
docs/                   设计与开发文档（见上表）
```

## 许可与致谢

- 自有代码采用 **LGPL-3.0-only**（[LICENSE](LICENSE) / [COPYING](COPYING)）。
- 上游：[Starfall Lab](https://github.com/windswhisper/starfall)（windswhisper）、[YRpp](https://github.com/Phobos-developers/YRpp)（Phobos Developers）、[MO_ExperienceEnhancements](https://github.com/MagicShiba/MO_ExperienceEnhancements)（MagicShiba，按作者授权整合并保留署名）。
- [SyringeEx](https://github.com/Phobos-developers/SyringeEx) 由 Phobos-developers 发布，随包保留上游许可与声明。
- 《心灵终结》版权归 Mentalmeisters 所有；本项目与官方无关。需自备正版《命令与征服：尤里的复仇》与《心灵终结 3.3.6》，本仓库不含任何游戏资源。
