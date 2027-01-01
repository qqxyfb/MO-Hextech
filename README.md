# MO-Hextech

**《心灵终结 3.3.6》（Mental Omega，基于 YR 1.001 + Ares 3.0）的玩法扩展插件**—— 用「海克斯卡片」给遭遇战加一层可配置的构筑玩法。通过独立的 `HEXCore.dll` / `HEXCore.mix` / `HEXCore.ini` 提供运行时与配置，不修改 `gamemd.exe`、MO 的任何 MIX 或 `rulesmo.ini`。整合版同时附带适配的 `MOExperience.dll` 显示界面。

> **English**: A gameplay-extension plugin for Mental Omega 3.3.6. It adds a configurable "Hextech card" layer to skirmish/multiplayer: cards are earned from tech buildings, timed beats and purchases, and change how you build and fight. It runs standalone or with the bundled [MO_ExperienceEnhancements](https://github.com/MagicShiba/MO_ExperienceEnhancements) companion.

当前为**开发测试版**：`tools/make_release.cmd` 产出唯一测试包 `build/release/MO-Hextech.zip`（**29 项零覆盖包**，含 `MO-Hextech/SHA256SUMS`，不覆盖任何官方文件）。`config/HEXCore.ini` 共 600 个卡片章节，含通用 80、盟军 135、苏系 138、厄普西隆 133、焚风 114。厄普西隆已接入开发版；新增/合并卡已全部实现并取消 `Deferred` 进入非暂缓设计池（各卡实机验收状态见 `docs/01_开发进度.md`）。免费重抽用完后，可用金币重抽未锁定的卡片。默认首次花费 3000 金币，每次递增 1000，同一玩家整局累计。联机双方须使用同一测试包（同版配置、同版桥接）及协议 11（模拟修订号 15）。单人战役默认开启大阵营卡池选卡（含通用池，前置与互斥同遭遇战，每 4 分钟一次共 7 次时间选卡、30 次免费重抽后用金币付费重抽，卡效额外选卡可突破，原生读档关闭海克斯）。

## 个人抽卡倾向

在遭遇战或联机中点右上角海克斯按钮，或按 `Ctrl+Alt+H`。每局首次开牌前先选通用卡、阵营通用卡或专属卡。点选后确认即可抽卡。点击面板下方或战场右上角的倾向按钮可免费更改，新方向从下次抽卡或重抽开始影响新卡位。锁定卡、已掷出的品质和已有手牌不会改变。

每位真人独立选择，AI 使用原权重。联机所有玩家须使用相同构建及配置。详见 [选卡规则](docs/10_海克斯卡片玩法设计.md)。

## 安装、启动与卸载（零覆盖）

安装包全部落在**新增文件路径**上（游戏根的 `HEXCore.syx`/`MOExperience.syx` 两个非 `.dll` 扩展名插件文件、`HEXCore.ini`/`HEXCore.mix`、`MOExperience.ini`/双语资源、`SyringeEx.exe`、`MO-Hextech/Audio/` 六个音效、`MO-Hextech/Bridge/` 桥接与卸载文件、`MO-Hextech-Play.exe`、`MO-Hextech-Uninstall.cmd` 等共 29 项），**不包含也不修改** `Resources\ClientDefinitions.ini`、`GameOptions.ini`、`clientdx.exe`、`MentalOmegaClient.exe` 或 `Syringe.exe`，并且**不在游戏根目录放入任何新 `.dll` 文件**。

**可选自动装载插件**　每次开局时，海克斯桥接检查游戏根目录的 `AutoLoad_nolog.dll`。文件存在时自动加载，缺失时跳过。安装包不含该插件，不修改 `AutoLoad.ini`。

> 为什么两个 Syringe 插件用 `.syx` 扩展名放在游戏根？实测与反汇编确认：①原版 `Syringe.exe` 默认只扫 `*.dll`，不会匹配 `.syx`；②`SyringeEx` 一旦带 `-i=` 就会**跳过默认 `*.dll` 扫描**，只处理 `-i=` 显式列出的文件，所以桥接必须同时列出 `-i=Ares.dll -i=cncnet5.dll -i=cncnet5mo.dll`；③`SyringeEx` 的 `FindDLLs` 只用 `cFileName`（纯文件名）在当前目录打开与加载，**不支持 `-i=` 子目录路径**。两个插件内容仍是标准 32 位 PE Syringe DLL（含 `.syhks00` 与 `SyringeHandshake`），以非 `.dll` 的 `.syx` 名放在游戏根后：海克斯模式经 `-i=HEXCore.syx -i=MOExperience.syx` 正常识别和加载，原版启动则完全无视它们。

1. **安装**：关闭游戏和客户端，在干净的官方《心灵终结 3.3.6》目录中，将 `MO-Hextech.zip` 全部内容直接解压到 `MentalOmegaClient.exe` 所在目录（合并新文件夹即可，纯净官方目录不会出现覆盖提示）。**若目录曾用旧覆盖式方式安装过本插件**（根目录留有旧 `HEXCore.dll`/`MOExperience.dll`，或 `Resources\ClientDefinitions.ini` 已被改成 `GameLauncherExecutableName=SyringeEx.exe`），必须先移除根目录那两个旧插件 DLL 并把 `Resources\ClientDefinitions.ini` 恢复为官方原版内容（或换干净官方目录）再解压——零覆盖包不会替你删除或还原这些旧文件，否则原版 `Syringe.exe` 仍会加载根目录旧 DLL，`MO-Hextech\Bridge` 的 `bridge.log` 也会给出迁移警告。
2. 双击游戏根目录的 **MO-Hextech-Play.exe**。图形启动器会核对目录、关键文件与版本，等待客户端桥接就绪后自动退出。若客户端已打开，请确认是否连接，命令行也可使用 `-Attach`。启动失败时可复制诊断、查看日志。如果客户端设置了管理员运行，可在权限提示中打开“启动器属性”，在“兼容性”页为启动器设置相同权限，保存后重新双击。Windows 仍会按系统策略请求授权。请在大厅确认额外时间卡、购买轮次、重选次数及可选的测试模式控件。
   - CnCNet 房主常规海克斯参数广播至少间隔 15 秒。连续修改或多人加入时只同步最新值，空闲时停止重复广播。开局前立即同步最终值。两种入口使用相同的客户端桥接，请遵守所在大厅的插件使用规则。
3. **切换回真正原版（无需备份恢复）**：关闭当前客户端，直接双击官方 **`MentalOmegaClient.exe`**。此时没有桥接（面板 100% 原版），且原版 `Syringe.exe` 只扫游戏根 `*.dll`（扫不到 `.syx` 扩展名的海克斯插件），所以**面板与游戏内都是纯净官方原版**。想回到海克斯，再关客户端运行 `MO-Hextech-Play.exe` 即可。
4. 卸载前请关闭启动器、客户端与对局，运行 **MO-Hextech-Uninstall.cmd**。新版先检查官方启动配置、包文件摘要与链接。若配置仍依赖 SyringeEx、文件有改动或清单无法核实，卸载会停止。请保留个人修改并核实来源。旧包的卸载器不含这项保护。

从旧包迁移时请使用干净安装目录，勿单独替换入口 EXE 或混用新旧桥接。启动器会忽略旧启动 CMD，已通过校验的 SyringeEx.exe 不再触发确认。定制目录的原版切换与卸载仍需先检查官方配置。详见[图形启动器说明](docs/31_独立EXE启动方案.md)。

若出现“Error launching SyringeEx.exe”，核对 `MentalOmegaClient.exe`、`gamemd.exe`、`SyringeEx.exe` 位于同一层，并保留 `Client\client.log` 中的 `Launch executable`、`Launch arguments` 以及 `MO-Hextech\Bridge\` 下的 `bridge.log` / `bootstrap.log`。架构与桥接实现细节见 [项目架构说明](docs/20_项目架构说明.md)。

## 快速构建与试玩

需要 MSVC x86 + Windows 10 SDK、32 位 MinGW i686（`MOE_MINGW` 指向其 `bin` 目录）、x64 编译环境（64 位 MinGW-w64 `g++` 或 MSVC x64，用于原生引导 DLL）、.NET Framework 4.x C# 编译器（系统自动定位 `csc.exe`）与 Python 3.9+：

```powershell
$env:MOE_MINGW = 'C:\Tools\msys64\mingw32\bin'
.\tools\make_release.cmd
```

`make_release.cmd`（共 9 步）依次执行依赖检查、清理 `build/release`、焚风卡表生成、核心测试（22 组）、HEXCore 与 MOEE 编译、启动器桥接与原生引导库编译（`python tools/build_bridge.py`）、零覆盖包打包及 29 项/SHA-256/黑名单/PE 校验并写清单，输出固定到 `build/release`，只出包、不自动覆盖游戏目录。构建 Harmony 2.3.3 首次需联网（或预置校验过的 `build/cache/lib.harmony.2.3.3.nupkg`），下载直连优先、系统代理兜底自动重试并校验固定 SHA-256，坏缓存自动重下；缓存命中后离线可打包。原生引导库在纯 ASCII 临时目录编译并在 MinGW 失败时回退 MSVC x64，仓库路径含不可见 Unicode 字符也不影响。

日常单独执行（不改动游戏目录）：

```powershell
.\tools\build_core.cmd                 # 编译核心并跑 22 组测试（核心库 /O2 + /MP；测试文件默认 /Od，可用 HEX_TEST_OPT=/O1 或 /O2 覆盖）
.\tools\build_runtime.cmd integrated   # 增量编译 HEXCore.dll / HEXCore.mix（无改动约 2s；末尾加 clean 参数强制全量）
python tools/build_bridge.py           # 编译品牌启动器和桥接到 build/release/bridge
python tools/test_launcher.py          # 临时目录模拟启动、重复启动和预检
python tools/test_zero_overwrite.py    # 临时目录验证 29 项打包/卸载、Harmony 下载重试与引导编译回退
python tools/test_bridge_panel.py      # 临时目录模拟 DTAClient 宿主 + 真实 Harmony 跑桥接集成测试
python tools/card_pool_audit.py        # 卡表审计
```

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
| [`docs/14_厄普西隆篇卡片设计.md`](docs/14_厄普西隆篇卡片设计.md) | 厄普西隆 129 张卡的效果、原生依据及实现（本轮变更卡已全部非暂缓接入） |
| [`docs/15_焚风篇卡片设计.md`](docs/15_焚风篇卡片设计.md) | 焚风卡片 96 张设计与实现状态 |
| [`docs/20_项目架构说明.md`](docs/20_项目架构说明.md) | 核心模块、运行时、显示接口、能力层、构建出包与安装还原 |
| [`docs/21_开发规范与约束.md`](docs/21_开发规范与约束.md) | 原生优先、设计/联机/显示/构建约束、测试与提交规范 |
| [`docs/mental-omega-336-codex/`](docs/mental-omega-336-codex/SKILL.md) | 游戏单位/技能/机制参考 skill |
| [`docs/18_卡池前置与实现核查.csv`](docs/18_卡池前置与实现核查.csv) | `card_pool_audit.py` 生成的关系索引（不手改） |

## 仓库结构

```text
src/hex/                自有 C++17 卡片核心与 Starfall 适配接口
src/launcher_bridge/    启动器参数面板桥（C#，注入 clientdx 内存动态创建控件）
src/launcher_bootstrap/ x64 原生 CLR 引导库（C++，ExecuteInDefaultAppDomain 入口）
src/launcher_injector/  x64 客户端启动/注入器（C#）
third_party/starfall/   上游 Starfall 源码 + 固定版本 YRpp（直接修改）
third_party/moee/       上游 MOEE 源码（直接修改，保留作者署名）
config/                 唯一 HEXCore.ini（config/overlay 为旧覆盖式配置，不入零覆盖包）
assets/audio/           随包音效
tools/                  构建、零覆盖出包、卸载、审计与试玩脚本
tests/hex/              核心模拟测试
docs/                   设计与开发文档（见上表）
```

## 许可与致谢

- 自有代码采用 **LGPL-3.0-only**（[LICENSE](LICENSE) / [COPYING](COPYING)）。
- 上游：[Starfall Lab](https://github.com/windswhisper/starfall)（windswhisper）、[YRpp](https://github.com/Phobos-developers/YRpp)（Phobos Developers）、[MO_ExperienceEnhancements](https://github.com/MagicShiba/MO_ExperienceEnhancements)（MagicShiba，按作者授权整合并保留署名）。
- [SyringeEx](https://github.com/Phobos-developers/SyringeEx) 由 Phobos-developers 发布，随包保留上游许可与声明。
- [Harmony](https://github.com/pardeike/Harmony)（Lib.Harmony 2.3.3，Andreas Pardeike）采用 MIT 许可，用于启动器大厅钩子；随包在 `MO-Hextech/Bridge/` 附带官方 `0Harmony.dll` 与 `LICENSE-Harmony.txt`，构建期校验固定 SHA-256。
- 《心灵终结》版权归 Mentalmeisters 所有；本项目与官方无关。需自备正版《命令与征服：尤里的复仇》与《心灵终结 3.3.6》，本仓库不含任何游戏资源。
