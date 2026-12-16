# MO-Hextech

**《心灵终结 3.3.6》（Mental Omega，基于 YR 1.001 + Ares 3.0）的玩法扩展插件**—— 用「海克斯卡片」给遭遇战加一层可配置的构筑玩法。

> **English**: A gameplay-extension plugin for Mental Omega 3.3.6. It adds a configurable "Hextech card" layer to skirmish/multiplayer: cards are earned from tech buildings, timed beats and purchases, and change how you build and fight. Designed to run **standalone** and to **coexist with [MO_ExperienceEnhancements](https://github.com/MagicShiba/MO_ExperienceEnhancements)** without touching either the game binary or the other plugin.

| 项 | 状态 |
|---|---|
| 阶段 | **M1 基础架构**（可编译独立 C++ 核心，游戏 DLL 尚未接入） |
| 目标游戏 | Mental Omega 3.3.6 / YR 1.001 / Ares 3.0 系 |
| 运行平台 | Windows（32 位 DLL，Syringe 加载） |
| 许可 | LGPL-3.0-only（自有代码） |

---

**开发入口**　[项目待办与开发进度](docs/01_项目待办与开发进度.md) · [下一步开发方案](docs/21_Starfall接入与首个可运行版本开发方案.md) · [核心构建与接口](src/hex/README.md)

## 一、这个项目做什么

MO 的乐趣是"按阵营打套路"；本项目在**不改任何游戏文件**的前提下，给一局遭遇战加一层"构筑"：

- **拿卡**：开局 1 张；3 个时间点各 1 张（3:00 / 8:00 / 14:00）；建成 3 个科技节点（T2 / T3 / T3.5）后各充能 5 分钟领取；再自费买 3 档。
- **品质**：普通 / 稀有 / 炫彩。十个基础槽在未升档时为 **4 普 / 3 稀 / 3 炫**。
- **炫彩的设计标准**：拿到之后 3 分钟内的**出装 / 出兵 / 进攻方式必须改变**——不是数值加强，是路线分岔。
- **逆风救济**：初始基地被毁但未被淘汰时，额外补一次"固定稀有"的抽取（不占名额）。

设计文档见 [docs/](docs/)（系统设计 + 卡片效果设计，均在评审中）。实现入口见 [卡片系统架构设计方案](docs/20_卡片系统架构设计方案.md)，含模块接口、通用池 57 张与十槽验收用例。

---

## 二、兼容性立场（三条红线）

1. **不修改 `gamemd.exe`**，不改 MO 的任何 MIX / `rulesmo.ini`。所有配置走独立 `HEXCore.ini`。
2. **不修改其它插件**：与 MOEE 共存时，MOEE 的二进制零改动；冲突点由独立桥 DLL 独占转发。
3. **可单独游玩**：不装 MOEE 也能完整运行；反之卸载本插件也不影响 MOEE。

| 环境 | 说明 |
|---|---|
| `gamemd.exe` | YR 1.001。上游存在 CRC 校验，兼容补丁待开发（实测本机为换壳版 `0x1B499086`，而 hook 落点 322/322 全部合法，代码映像一致） |
| `Ares.dll` | MO 自带的 Ares 3.0 系 |
| `Syringe.exe` | 扫游戏根目录 `*.dll`，读 PE 段 `.syhks00` 逐条挂钩 → **新 DLL 丢根目录即生效，无需改启动参数/`.inj`** |
| `MOExperience.dll` | MOEE，仅做只读参考与共测，不改其二进制 |
| `AutoLoad_nolog.dll` | MO_AutoLoad，若安装 |

---

## 三、目标架构

下图是计划中的游戏部署结构。当前只交付独立核心库、配置与测试程序，游戏 DLL 和兼容桥均待实现。

```
gamemd.exe                 原样，不修改
├─ Ares.dll                MO 自带
├─ AutoLoad_nolog.dll      MO_AutoLoad（可选）
├─ MOExperience.dll        MOEE（二进制零改动）
├─ HEXCore.dll             ★ 玩法运行时（Starfall 上游 fork，裁剪版）
├─ HEXCore.mix             ★ UI 资源（不覆盖任何 MO MIX）
├─ HEXCore.ini             ★ 玩法配置（独立文件）
└─ HEXBridge.dll           ★ 独立冲突桥（仅在两扩展同时存在时转发生效）
```

**运行时分三层借用上游 [Starfall Lab](https://github.com/windswhisper/starfall)**（LGPL-3.0）：

| 层 | 内容 | 我们的用法 |
|---|---|---|
| 事件层 | `runtime/CombatHooks.inc` 69 处引擎事件采集 | 复用（最难自写、最易崩） |
| 表达层 | 被动 / 持续状态 / 主动技能 / 科研项目的 INI 描述语言与执行器 | 复用语法，**配置全部为 MO 原创** |
| 状态层 | 自有存档流、每帧子系统顺序、场景重置 | 复用（联机同步与读档的地基） |

**冲突桥**：与 MOEE 的地址级冲突仅 1 处 —— `0x6DD8B0`（`TActionClass::Execute`，6 字节）。
计划由桥独占该地址，按序转发 MOEE 的 `TAction_UISkin`（`ActionKind=900`）与我们的处理（`9600–9602`），
独占、转发与降级条件待 C01 验证。详见 [docs/00_实施方案.md](docs/00_实施方案.md) §4。

---

## 四、仓库结构

```text
docs/                       设计文档（archive/ 存历史版本）
  00_实施方案.md            技术方案 v2：架构 / 阶段 / 风险 / 兼容实测
  01_项目待办与开发进度.md   工程进度、依赖和验收条件
  10_海克斯卡片玩法设计.md   玩法系统 v0.10：结构 / 通道 / 权重 / UI / AI / §14 数值结算规则（减免乘算）
  11_通用卡片.md             通用卡片 v1.5：通用池 57 张 / 路线关系网 / 选牌卡 / 普通卡升级（时间冻结移入盟军篇）
  12_盟军篇卡片设计.md       盟军篇 v0.10：大阵营共用 49 张 + 子阵营 80 张（美国 26 / 欧盟 26 / 太平洋 28）
  13_苏系篇卡片设计.md       苏系篇 v0.7：大阵营共用 52 张 + 子阵营 73 张（俄罗斯 24 / 中国 24 / 拉丁 25）
  14_厄普西隆篇卡片设计.md   厄普西隆篇 v0.4：大阵营共用 48 张 + 子阵营 72 张（心灵军团 24 / 天蝎 24 / 总部守卫 24）
  15_焚风篇卡片设计.md       焚风篇 v1.0：大阵营共用 50 张 + 子阵营 72 张（狂鲨先锋 24 / 科洛尼亚侧翼 24 / 最后堡垒 24）
  20_卡片系统架构设计方案.md  核心架构和回放用例
  21_Starfall接入与首个可运行版本开发方案.md  单机接入步骤和实机验收
src/hex/                    独立 C++17 核心与 FrameDriver 适配接口
config/HEXCore.ini          通用池 57 张卡配置（含升级数值与关系）
tests/hex/                  模拟战局与回放测试
tools/build_core.cmd        MSVC x86 一键构建和测试
tools/hook_audit.py         hook 审计：提取 → 落点校验 → 冲突矩阵（构建门禁）
reports/hooks.csv           实测明细（Starfall 322 + MOEE 70 条）
patches/                    对上游 Starfall 的最小补丁清单（0001–0004）
bridge/                     HEXBridge 共存设计（待实现）
third_party/                上游依赖版本固定与许可说明（源码不入库）
```

---

## 五、开发者快速开始

### 5.1 环境

| 用途 | 要求 |
|---|---|
| 编译 | Visual Studio **生成工具**（2022 或 2026）+ "使用 C++ 的桌面开发" + **MSVC x86** 工具集 + Windows SDK |
| 上游源码 | Git（Starfall 需要 `references/Phobos/YRpp` 子模块） |
| 审计工具 | Python 3.9+ 与 `capstone` |
| 测试 | 自备正版 YR + MO 3.3.6 的一份游戏目录 |

```bash
git clone https://github.com/windswhisper/starfall.git repos/starfall
cd repos/starfall && git checkout 661d1847a101a5b42f8a65a8e11c774df09e6afd
git submodule update --init -- references/Phobos/YRpp
```

> 上游 Starfall 自带的 `build.cmd` 会用 `vswhere` 找 MSVC。若你只有"生成工具"而无完整 IDE，
> 需要确认 `Microsoft.VisualStudio.Component.VC.Tools.x86.x64` 组件已装（`patches/0004` 会记录该适配）。

### 5.2 构建卡片核心

在仓库根目录运行以下命令即可编译和测试核心。此步骤只需 MSVC x86 和 Windows SDK，无需游戏或上游检出。

```powershell
.\tools\build_core.cmd
```

脚本优先使用当前 x86 开发者环境，其次使用 `HEX_VS_ROOT` 或 vswhere。生成 `build/hex/hex_core.lib` 与 `build/hex/hex_tests.exe`。通过全部十组测试后返回 0。也可在 x86 开发者命令行使用 CMake 和 Ninja。

```powershell
cmake -S . -B build/cmake-x86 -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build/cmake-x86
ctest --test-dir build/cmake-x86 --output-on-failure
```

[核心接口说明](src/hex/README.md) 列出了已实现规则和集成约束。当前构建不会部署或启动游戏。下节为未来 DLL 的部署计划。

### 5.3 构建运行时基线（R01）

在 `repos/starfall` 固定到 `661d1847a101a5b42f8a65a8e11c774df09e6afd` 并初始化 YRpp 子模块（`8d7e43ef26add6bdf593a2469b64cf75e4a841f8`）后运行：

```powershell
.\tools\build_runtime.cmd
.\tools\build_runtime.cmd build\runtime2
```

脚本先校验两个检出的提交号与干净状态，再只在输出目录（默认 `build/runtime`）用 `git archive` 准备构建副本、初始化副本内的 YRpp、应用 `patches/*.patch`，以 MSVC x86 分别编译未改动上游基线（`artifacts\baseline\Starfall.dll`）与接入版本（`artifacts\integrated\HEXCore.dll`、`HEXCore.mix`，同时复制 `config\HEXCore.ini`；接入版本会把仓库 `src/hex/` 的核心与适配器一起编入）；缺依赖、版本不符、缺工具链或编译失败时返回非零并标明阶段。日志、依赖提交、工具集版本、补丁清单、导出表与 SHA256 摘要写入 `manifest.txt`。脚本不向游戏目录复制文件，也不改动 `repos/` 原检出。隔离加载需支持同址钩子链与指令重定位的 SyringeEx（MO 自带 Syringe 0.7.3.0 mo 实测无法加载上游 0.48，详见 [patches/README.md](patches/README.md)）。

### 5.4 部署与回滚

1. 备份游戏根目录现有 `*.dll` / `*.ini`。
2. 把 `HEXCore.dll`、`HEXCore.mix`、`HEXCore.ini`（以及可选 `HEXBridge.dll`）放入游戏根目录。
3. 用 MO 客户端正常启动（`Syringe.exe` 会自动扫描并加载）。
4. 日志：`HEXCore.log`（原 `Starfall.log`）—— 首行应含版本与实测 `exeCRC`。
5. 回滚：删除上述文件即可，不影响 MO 与 MOEE。

### 5.5 审计（每次改动 / 换机器 / 升级 MOEE 必跑）

```bash
python -m pip install capstone
python tools/hook_audit.py \
  --gamemd "F:/program Flie/Mental Omega/gamemd.exe" \
  --sf <starfall 仓库路径> --moe <MOEE 仓库路径> --csv reports/hooks.csv
```

输出三件事：① 每条 hook 是否落在**完整指令边界**（换壳/换机器最典型的坑）；② 两扩展的**同址/区间冲突**；③ 明细 CSV。
**冲突数不为 0 不发版。**

当前基线（2026-12-14 实测）：Starfall **322/322**、MOEE **70/70** 落点合法；同址冲突 **1 处**（`0x6DD8B0`）。

---

## 六、文档与规范

### 6.1 文档索引

| 文档 | 版本 | 状态 |
|---|---|---|
| [00_实施方案](docs/00_实施方案.md) | v2 | 已定稿（随实现更新） |
| [01_项目待办与开发进度](docs/01_项目待办与开发进度.md) | 持续更新 | M1 进行中，下一项为 R01 |
| [10_玩法系统](docs/10_海克斯卡片玩法设计.md) | v0.10 | **评审中** |
| [11_通用卡片](docs/11_通用卡片.md) | v1.5 | **评审中** |
| [12_盟军篇卡片设计](docs/12_盟军篇卡片设计.md) | v0.10 | **评审中** |
| [13_苏系篇卡片设计](docs/13_苏系篇卡片设计.md) | v0.7 | **评审中** |
| [14_厄普西隆篇卡片设计](docs/14_厄普西隆篇卡片设计.md) | v0.4 | **评审中** |
| [15_焚风篇卡片设计](docs/15_焚风篇卡片设计.md) | v1.0 | **评审中** |
| [20_卡片系统架构设计方案](docs/20_卡片系统架构设计方案.md) | v0.1 | 独立核心可测试 |
| [21_Starfall 接入方案](docs/21_Starfall接入与首个可运行版本开发方案.md) | v0.1 | R01–R09 待开发 |

选牌验证见 [19 号文档](docs/19_选卡容量验证.md)。正式卡优先，推荐路线可独立入池，缺格时使用同品质战术。

文档版本规则：小版本递增（v0.x），旧版归档到 `docs/archive/`；稳定文件名不变，便于外链。

### 6.2 贡献守则

- **文档先行**：任何机制变更先改文档（系统 → 效果），再谈实现。
- **配置优先**：能写成 INI 的不写代码；写代码的要在文档标 `X` 并说明为什么。
- **补丁最小化**：对上游的每个补丁只做一件事，便于 rebase（见 `patches/README.md`）。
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
| M1 | 首个可运行 `HEXCore.dll`：10 次获取全链路 + 通用池 57 张 | 进行中，独立核心及通用池 57 张可测试，待接入引擎与面板 |
| M2 | 通用池 57 张 + 盟军篇 129 张 + 苏系篇 125 张 + 厄普西隆篇 120 张 + 焚风篇 122 张按机制分批开放 | 待 M1 |
| M3 | 联机确定性 + 团队赠送 + 翻盘馈赠验证 | 待 M2 |
| M4 | 数值校准、AI 三档、模式适配 | 待 M3 |

---

## 八、常见问题

下表为运行时开发的预期排查项，实机结果待验证。

| 现象 | 原因 / 处理 |
|---|---|
| DLL 放进去没反应 | ① 文件名/路径不对；② DLL 未含 `.syhks00` 段（Syringe 靠扫描该段挂钩）；③ 看 `HEXCore.log` |
| 加载即退出，日志 `E_FAIL` | 上游 CRC 门禁（`0x54CC0A13`）。兼容补丁尚未生成，不修改 `gamemd.exe` |
| 侧栏皮肤/MOEE 某项设置突然失效 | 典型的"同址 hook 被覆盖"。删掉 `HEXBridge.dll` 会回到"后挂钩者生效"，或跑一次审计看冲突 |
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

- 自有代码与补丁：**LGPL-3.0-only**（[LICENSE](LICENSE) / [COPYING](COPYING)），与上游保持一致。
- 上游：[Starfall Lab](https://github.com/windswhisper/starfall)（windswhisper）、
  [YRpp](https://github.com/Phobos-developers/YRpp)（Phobos Developers）、
  [MO_ExperienceEnhancements](https://github.com/MagicShiba/MO_ExperienceEnhancements)（MagicShiba，共存对象，未修改）。
- 《心灵终结》版权归 Mentalmeisters 所有；本项目与官方无关。
