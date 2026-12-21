# MO-Hextech

**《心灵终结 3.3.6》（Mental Omega，基于 YR 1.001 + Ares 3.0）的玩法扩展插件**—— 用「海克斯卡片」给遭遇战加一层可配置的构筑玩法。

> **English**: A gameplay-extension plugin for Mental Omega 3.3.6. It adds a configurable "Hextech card" layer to skirmish/multiplayer: cards are earned from tech buildings, timed beats and purchases, and change how you build and fight. It runs standalone or with the bundled [MO_ExperienceEnhancements](https://github.com/MagicShiba/MO_ExperienceEnhancements) companion.

**单人及私人联机测试版**　[下载 v0.1.0-beta.4](https://github.com/qqxyfb/MO-Hextech/releases/tag/v0.1.0-beta.4) · [通用卡实测清单](docs/28_通用卡集中测试.md)

关闭游戏及客户端，将 ZIP 内所有文件解压到 `MentalOmegaClient.exe` 所在目录并覆盖。已附带 `SyringeEx.exe`，如有同名文件请先备份。联机限同版私人房，已完成双机实测；联机卡池已覆盖全部 62 张通用卡。

**整合版入口**　[单包安装、还原和显示接口](docs/27_MOEE整合与显示接口.md)。hx3n 集成 MOEE 的选中面板、悬停生命值和建造工时。单人遭遇战已实测。

| 项 | 状态 |
|---|---|
| 阶段 | **M1 单机实测中** · [运行时与实机验收](docs/25_运行时重构与实机验收.md) |
| 目标游戏 | Mental Omega 3.3.6 / YR 1.001 / Ares 3.0 系 |
| 运行平台 | Windows（32 位 DLL，Syringe 加载） |
| 许可 | LGPL-3.0-only（自有代码） |

---

**开发入口**　[强制开发规则](docs/20_卡片系统架构设计方案.md#native-first) ·　[项目待办与开发进度](docs/01_项目待办与开发进度.md) · [下一步开发方案](docs/21_Starfall接入与首个可运行版本开发方案.md) · [核心构建与接口](src/hex/README.md)

## 一、这个项目做什么

MO 的乐趣是"按阵营打套路"；本项目在**不改游戏主程序和原版资源**的前提下，给一局遭遇战加一层"构筑"：

- **拿卡**：开局 1 张；3 个时间点各 1 张（9:00 / 20:00 / 30:00）；建成 3 个科技节点（T2 / T3 / T3.5）后各充能 5 分钟领取；再自费买 3 档。
- **品质**：普通 / 稀有 / 炫彩。十个基础槽在未升档时为 **4 普 / 3 稀 / 3 炫**。
- **炫彩的设计标准**：拿到之后 3 分钟内的**出装 / 出兵 / 进攻方式必须改变**——不是数值加强，是路线分岔。
- **逆风救济**：初始基地被毁但未被淘汰时，额外补一次"固定稀有"的抽取（不占名额）。

设计文档见 [docs/](docs/)（系统设计 + 卡片效果设计，均在评审中）。实现入口见 [卡片系统架构设计方案](docs/20_卡片系统架构设计方案.md)，含模块接口、首批 12 张卡与十槽验收用例。

---

## 二、兼容性与安装方式

1. **不修改 `gamemd.exe`**，不改 MO 的任何 MIX / `rulesmo.ini`。所有配置走独立 `HEXCore.ini`。
2. **同包安装**。Starfall（含 YRpp）与 MOEE 源码已纳入本仓库 `third_party/` 直接维护，玩法逻辑独立在 `src/hex/`。直接覆盖会替换 `Resources/ClientDefinitions.ini` 和两份插件 INI，保留个人设置请先备份。
3. **可单独游玩**：不装 MOEE 也能完整运行；反之卸载本插件也不影响 MOEE。

| 环境 | 说明 |
|---|---|
| `gamemd.exe` | YR 1.001。上游存在 CRC 校验，已加入本地版本白名单（实测本机为换壳版 `0x1B499086`，而 hook 落点 322/322 全部合法，代码映像一致） |
| `Ares.dll` | MO 自带的 Ares 3.0 系 |
| `SyringeEx.exe` | 整合包附带 v0.1.0.4，保留原版 `Syringe.exe` |
| `MOExperience.dll` | MagicShiba 的 MOEE 适配版，动态读取海克斯生命和工时 |
| `AutoLoad_nolog.dll` | MO_AutoLoad，若安装 |

---

## 三、目标架构

当前单机整合版不需要独立桥。客户端启动配置见[安装说明](docs/26_安装与还原.md)。

```
gamemd.exe                 原样，不修改
├─ Ares.dll                MO 自带
├─ AutoLoad_nolog.dll      MO_AutoLoad（可选）
├─ MOExperience.dll        MOEE 适配版，随包提供
├─ HEXCore.dll             ★ 玩法运行时（Starfall 上游 fork，裁剪版）
├─ HEXCore.mix             ★ UI 资源（不覆盖任何 MO MIX）
├─ HEXCore.ini             ★ 玩法配置（独立文件）
└─ MOExperienceResources/  MOEE 语言文件，设置保存在 MOExperience.ini
```

**运行时分三层借用上游 [Starfall Lab](https://github.com/windswhisper/starfall)**（LGPL-3.0）：

| 层 | 内容 | 我们的用法 |
|---|---|---|
| 事件层 | `runtime/CombatHooks.inc` 69 处引擎事件采集 | 复用（最难自写、最易崩） |
| 表达层 | 被动 / 持续状态 / 主动技能 / 科研项目的 INI 描述语言与执行器 | 复用语法，**配置全部为 MO 原创** |
| 状态层 | 自有存档流、每帧子系统顺序、场景重置 | 复用（联机同步与读档的地基） |

当前 HEXCore 已让出双方上游重叠的地图动作入口。显示接口独立于地图动作转发，旧版桥设计见 [docs/00_实施方案.md](docs/00_实施方案.md)。

---

## 四、仓库结构

```text
docs/                       设计文档（archive/ 存历史版本）
  00_实施方案.md            技术方案 v2：架构 / 阶段 / 风险 / 兼容实测
  01_项目待办与开发进度.md   工程进度、依赖和验收条件
  10_海克斯卡片玩法设计.md   玩法系统 v0.10：结构 / 通道 / 权重 / UI / AI / §14 数值结算规则（减免乘算）
  11_通用卡片.md             通用卡片 v1.8：通用池 62 张 / 路线关系网 / 选牌卡 / 自由选择与孤立运行规范（无升级系统）
  12_盟军篇卡片设计.md       盟军篇 v0.10：大阵营共用 49 张 + 子阵营 80 张（美国 26 / 欧盟 26 / 太平洋 28）
  13_苏系篇卡片设计.md       苏系篇 v0.14：大阵营共用 57 张 + 子阵营 71 张（俄罗斯 26 / 中国 24 / 拉丁 21）
  14_厄普西隆篇卡片设计.md   厄普西隆篇 v0.4：大阵营共用 48 张 + 子阵营 72 张（心灵军团 24 / 天蝎 24 / 总部守卫 24）
  15_焚风篇卡片设计.md       焚风篇 v1.2：大阵营共用 30 张 + 子阵营 67 张（狂鲨先锋 23 / 科洛尼亚侧翼 21 / 最后堡垒 23）
  20_卡片系统架构设计方案.md  核心架构和回放用例
  21_Starfall接入与首个可运行版本开发方案.md  单机接入步骤和实机验收
  29_盟军篇卡片实现复杂度分析.md  盟军 129 张卡片实现复杂度、架构缺口与分阶段建议
  30_P0能力层实现说明.md        EffectSpec / TargetSelector / 支援技能覆盖 / 伤害与死亡管线实现说明
  31_P1能力层实现说明.md        Replaces / 生产许可与建造上限 / 武器载员查询层实现说明
  32_通用状态场光环系统说明.md  通用状态 / 区域场 / 光环的字段与运行时实现说明
  33_完工事件与生产流程钩子说明.md  完工事件字段、单位/建筑完工回调与补丁 0018 说明
  34_武器装填射程与预装载员说明.md  补丁 0019 武器装填/射程接入与 CompletePassengers 预装载员说明
  35_主动技能命令入口与载员武器效率说明.md  主动技能 Activate 命令/存档/协议与 PassengerWeaponBP 说明
  36_建筑升级注入与目标型主动技能说明.md  CompleteUpgrade 建筑自动升级与目标型主动技能坐标编码说明
  37_通用数值字段与阵营卡池说明.md  Effect=Data 共享效果、通用数值字段与阵营/子阵营卡池过滤
  38_盟军卡片接入与进度.md      盟军 129 张卡片配置骨架、卡池映射与接入进度
src/hex/                    独立 C++17 核心与 FrameDriver 适配接口
config/HEXCore.ini          62 张通用卡 + 129 张盟军卡定义（盟军暂以 Deferred 占位）
tests/hex/                  模拟战局与回放测试
tools/build_core.cmd        MSVC x86 一键构建和测试
tools/build_runtime.cmd     从 third_party/starfall 直接构建 HEXCore，固定输出 build/release
tools/build_moee.py         从 third_party/moee 直接构建 MOEE，并负责双包打包与校验
tools/make_release.cmd      一键出包：核心测试 → 编译 HEXCore/MOEE → 正式/QA 双包 → 校验清单
tools/hook_audit.py         hook 落点诊断（可选参考，不再是发版门禁）
reports/hooks.csv           实测明细（Starfall 322 + MOEE 70 条）
third_party/starfall/       上游 Starfall 源码与固定版本 YRpp，直接在本仓库修改
third_party/moee/           上游 MOEE 源码，直接在本仓库修改，保留作者署名
bridge/                     HEXBridge 共存设计（待实现）
config/                     正式 HEXCore.ini 与启动配置
build/release/              固定出包目录（构建产物，不入库，每次清理重建）
```

---

## 五、开发者快速开始

### 5.1 环境

| 用途 | 要求 |
|---|---|
| 编译 | Visual Studio **生成工具**（2022 或 2026）+ "使用 C++ 的桌面开发" + **MSVC x86** 工具集 + Windows SDK |
| MOEE 界面 | 32 位 MinGW i686（`MOE_MINGW` 指向其 `bin` 目录） |
| 打包工具 | Python 3.9+ |
| 测试 | 自备正版 YR + MO 3.3.6 的一份游戏目录 |

> 上游 Starfall（含 YRpp）与 MOEE 源码已随仓库放在 `third_party/`，干净 clone 后无需再克隆或检出上游仓库。
> Starfall 自带的 `build.cmd` 会用 `vswhere` 找 MSVC；正式构建统一使用 `tools/make_release.cmd`。

### 5.2 构建卡片核心

在仓库根目录运行以下命令即可编译和测试核心。此步骤只需 MSVC x86 和 Windows SDK，无需游戏或上游检出。

```powershell
.\tools\build_core.cmd
```

脚本优先使用当前 x86 开发者环境，其次使用 `HEX_VS_ROOT` 或 vswhere。生成 `build/hex/hex_core.lib` 与 `build/hex/hex_tests.exe`。通过全部核心测试后返回 0。也可在 x86 开发者命令行使用 CMake 和 Ninja。

```powershell
cmake -S . -B build/cmake-x86 -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build/cmake-x86
ctest --test-dir build/cmake-x86 --output-on-failure
```

[核心接口说明](src/hex/README.md) 列出了已实现规则和集成约束。核心构建不会部署或启动游戏。

### 5.3 一键出包与单机隔离测试

先按[实机验收说明](docs/25_运行时重构与实机验收.md)准备独立测试副本。以下命令使用 PowerShell 7。仓库已内置 `third_party/starfall` 与 `third_party/moee`，无需额外克隆上游；重编 MOEE 需要 32 位 MinGW，环境变量 `MOE_MINGW` 指向其 `bin` 目录。

```powershell
$env:MOE_MINGW='C:\Tools\msys64\mingw32\bin'
.\tools\make_release.cmd
.\tools\playtest.cmd -Mode Both -Pool Focus
```

`make_release.cmd` 一次完成核心测试、正式/QA 卡表生成、HEXCore 与 MOEE 编译、双包打包和 22 项/SHA-256 校验，输出固定到 `build/release`：

- 正式包 `build/release/MO-Hextech-release.zip`（内嵌 `config/HEXCore.ini`）
- QA 包 `build/release/MO-Hextech-release-qa.zip`（内嵌 `build/release/HEXCore-qa.ini`）

脚本每次清理重建 `build/release`，只出包、不自动覆盖游戏目录；`playtest.cmd` 默认读取 `build/release/artifacts/integrated`。如需分步构建可执行 `.\tools\build_runtime.cmd integrated`、`python tools/build_moee.py`，再按 `docs/27` 的显式 INI 打包命令生成指定包。

按 **Ctrl+Alt+H** 或点击右上角入口，打开卡片，预选后确认。点击「已选卡」或按住 **Esc 下方的 ~ 键** 查看全员已选卡，悬停徽章查看详情。Tab 保留给原版积分面板。`-Pool Health` 验证步兵体格、载具体格和工事速成。默认只测三张问题卡和侦察补位。`-Pool Training` 集中测试生产设施、步兵和战机。`-Defense90` 仅在隔离副本放大工事速成，详见[实机记录](docs/25_运行时重构与实机验收.md)。`-Pool Full` 使用完整 INI，仍会过滤未接入效果。退出后查看 `build/evidence/` 下对应场次的 `summary.txt`。隔离测试仅用于单人遭遇战。已有安装的升级、回退和停用步骤见[安装说明](docs/26_安装与还原.md)。

### 5.4 兼容性参考（可选，不再是发版门禁）

```bash
python -m pip install capstone
python tools/hook_audit.py \
  --gamemd "F:/program Flie/Mental Omega/gamemd.exe" \
  --sf third_party/starfall --moe third_party/moee --csv reports/hooks.csv
```

输出每条 hook 是否落在完整指令边界、两扩展的同址/区间冲突与明细 CSV，仅用于排查兼容问题；上游源码已直接纳入本仓库，发版以核心测试、22 项打包校验和实机回归为准。历史基线（2026-12-14 实测）：Starfall 322/322、MOEE 70/70 落点合法，同址冲突 1 处（`0x6DD8B0`）。

---

## 六、文档与规范

### 6.1 文档索引

| 文档 | 版本 | 状态 |
|---|---|---|
| [00_实施方案](docs/00_实施方案.md) | v2 | 已定稿（随实现更新） |
| [01_项目待办与开发进度](docs/01_项目待办与开发进度.md) | 持续更新 | M1 单机接入与实机回归 |
| [10_玩法系统](docs/10_海克斯卡片玩法设计.md) | v0.10 | **评审中** |
| [11_通用卡片](docs/11_通用卡片.md) | v1.8 | **评审中** |
| [12_盟军篇卡片设计](docs/12_盟军篇卡片设计.md) | v0.10 | **评审中** |
| [13_苏系篇卡片设计](docs/13_苏系篇卡片设计.md) | v0.14 | **评审中** |
| [14_厄普西隆篇卡片设计](docs/14_厄普西隆篇卡片设计.md) | v0.4 | **评审中** |
| [15_焚风篇卡片设计](docs/15_焚风篇卡片设计.md) | v1.2 | [97 张开放开发测试，验收进度](docs/42_焚风接入与验收.md) |
| [20_卡片系统架构设计方案](docs/20_卡片系统架构设计方案.md) | v0.1 | 独立核心可测试 |
| [21_Starfall 接入方案](docs/21_Starfall接入与首个可运行版本开发方案.md) | v0.1 | R01–R09 验收标准 |

选牌验证见 [19 号文档](docs/19_选卡容量验证.md)。正式卡优先，推荐路线可独立入池，缺格时使用同品质战术。

文档版本规则：小版本递增（v0.x），旧版归档到 `docs/archive/`；稳定文件名不变，便于外链。

### 6.2 贡献守则

- **文档先行**：任何机制变更先改文档（系统 → 效果），再谈实现。
- **配置优先**：能写成 INI 的不写代码；写代码的要在文档标 `X` 并说明为什么。
- **上游源码直接维护**：Starfall（含 YRpp）与 MOEE 源码已纳入 `third_party/`，接入改动直接修改源码；不再维护 `patches/`，保留上游许可证与作者署名。
- **不改游戏文件**：不修改 `gamemd.exe` 与任何 MIX；不放宽到"改规则才能实现"的方案。
- **数值口径唯一**：造价 / 建造时间 / 冷却 / 现金四类互不影响，一律引用 [10 号文档 §14](docs/10_海克斯卡片玩法设计.md)。
- **联机安全**：任何效果不得读客户端时间、帧率、屏幕坐标或未同步随机。
- **编码**：源码 UTF-8；`.bat`/`.cmd`/`.ini` 用 CRLF + ASCII 路径（cmd.exe 按 OEM 码页读取，中文会乱码）。

### 6.3 提交信息

```
<域>: <一句话结论>

- 关键改动 1
- 关键改动 2（附实测数字/结论）
```

域示例：`设计`、`工具`、`构建`、`修复`、`文档`。

---

## 七、路线图

| 里程碑 | 内容 | 状态 |
|---|---|---|
| M0 | 方案 + 兼容实测 + 文档 | ✅ |
| M1 | 首个可运行 `HEXCore.dll`：10 次获取全链路 + 12 张通用卡 | 已接入面板和部分执行器，十槽及读档待验 |
| M2 | 通用池 62 张 + 盟军篇 129 张 + 苏系篇 128 张 + 厄普西隆篇 120 张 + 焚风篇 97 张按机制分批开放 | 待 M1 |
| M3 | 联机确定性 + 团队赠送 + 翻盘馈赠验证 | 待 M2 |
| M4 | 数值校准、AI 三档、模式适配 | 待 M3 |

---

## 八、常见问题

下表为运行时开发的预期排查项，实机结果待验证。

| 现象 | 原因 / 处理 |
|---|---|
| DLL 放进去没反应 | ① 文件名/路径不对；② DLL 未含 `.syhks00` 段（Syringe 靠扫描该段挂钩）；③ 看 `HEXCore.log` |
| 加载即退出，日志 `E_FAIL` | 检查内置白名单支持的两个已知游戏版本以及加载日志，保留原始游戏文件 |
| 侧栏皮肤/MOEE 某项设置突然失效 | 检查是否重复加载了不同版本，核对 MOExperience.ini 和 HEXCore.log 中的 displayV1 标志 |
| 中文乱码（脚本输出） | `.bat` 需 CRLF + 纯 ASCII；源码 UTF-8 无 BOM |
| 联机不同步 | 双方 DLL / 配置 / 资源必须完全一致；本插件不支持"单边安装" |
| 战役里没反应 | 有意为之：战役内全部玩法入口静默，避免污染 MO 战役脚本 |

---

## 九、免责声明

- 需自备正版《命令与征服：尤里的复仇》与《心灵终结 3.3.6》；本仓库**不含任何游戏资源**。
- 不修改 `gamemd.exe` 与 MO 的任何 MIX 文件。
- 联机需双方使用完全相同的 DLL / 配置 / 资源；**不建议用于 PvP**。
- 设计参考了 MO 3.3.6 官方中文站（mentalomega.com/ch）与规则文件校验，未分发任何游戏数据。

## 十、许可与致谢

- 自有代码：**LGPL-3.0-only**（[LICENSE](LICENSE) / [COPYING](COPYING)），与上游保持一致。
- 上游：[Starfall Lab](https://github.com/windswhisper/starfall)（windswhisper，源码位于 `third_party/starfall/`，保留 LICENSE/COPYING）、
  [YRpp](https://github.com/Phobos-developers/YRpp)（Phobos Developers，位于 `third_party/starfall/references/Phobos/YRpp/`）、
  [MO_ExperienceEnhancements](https://github.com/MagicShiba/MO_ExperienceEnhancements)（MagicShiba，按作者授权整合，源码位于 `third_party/moee/` 并保留原作者署名）。
- 《心灵终结》版权归 Mentalmeisters 所有；本项目与官方无关。

### 测试包交付约定

每次发布统一运行 `tools/make_release.cmd`，固定输出到 `build/release`，包含正式包 `MO-Hextech-release.zip` 与 QA 包 `MO-Hextech-release-qa.zip`。每包 22 项：HEXCore 三件套、六个 WAV、配套 MOExperience 及中英文资源、SyringeEx.exe、`Resources/ClientDefinitions.ini`、许可说明与 `MO-Hextech/SHA256SUMS`。脚本只出包，不自动覆盖游戏目录；安装时由用户关闭游戏后解压到 `MentalOmegaClient.exe` 所在目录，并按包内 `MO-Hextech/SHA256SUMS` 核对。禁止用仅含 HEXCore 的增量包替代完整测试包。
