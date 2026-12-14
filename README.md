# MO-Hextech

《心灵终结》（Mental Omega 3.3.6，基于 YR 1.001 + Ares 3.0 系）的**玩法扩展插件**。

本项目为遭遇战（含联机 / PvE）设计，目标是在**不修改任何游戏文件、不修改其它插件**的前提下，
给 MO 增加一套可配置的玩法层（战场资源 → 选择 → 单位能力改造），并保证：

- **可单独游玩**：只装本插件就是完整玩法，不依赖任何其它插件；
- **互不影响**：与 [`MO_ExperienceEnhancements`](https://github.com/MagicShiba/MO_ExperienceEnhancements)（MOEE）共存时，
  双方功能都完整；卸载任一方都不影响另一方启动与运行。

> **当前状态：方案与基础设施阶段。** 尚未产出可运行 DLL。
> 已完成：两份上游源码研读、目标环境二进制实测（hook 落点校验 / 冲突矩阵）、实施方案 v2、
> hook 审计工具。首次可运行版本见 [docs/00_实施方案.md](docs/00_实施方案.md) §5 的 P0–P1。

---

## 一、它做什么（玩法层待设计，运行时已定）

玩法内容会**为 MO 重新设计**（MO 的单位/阵营/科技树与原版 YR 完全不同，上游示例规则无法沿用），
设计文档出稿后经审阅再实现。承载玩法的运行时能力来自 [Starfall Lab](https://github.com/windswhisper/starfall)：

| 能力 | 说明 |
|---|---|
| 被动（Passives） | 事件触发（开火/命中/死亡/建造/进驻…）、持续状态、属性修饰、光环、乘员与子机联动 |
| 科研 / 选择体系 | 资源点数、项目前置链、三选一、免费奖励、单位转换 |
| 主动技能 | 目标选择、冷却、指示器、Lua 脚本技能 |
| 脚本 | Lua 5.4.8（同步随机、计时器、状态持久化），以及 ActionSequence 超武/地图脚本 |
| 状态 | 自有存档流、场景重置、联机确定性 |

## 二、架构

```
gamemd.exe            原样，不修改
├─ Ares.dll           MO 自带
├─ AutoLoad_nolog.dll MO_AutoLoad（若安装）
├─ MOExperience.dll   MOEE，二进制零改动
├─ HEXCore.dll        玩法运行时（Starfall fork，裁剪版）
├─ HEXCore.mix        UI 资源
├─ HEXCore.ini        玩法配置（独立文件）
└─ HEXBridge.dll      独立冲突桥（可选，仅在两扩展同时存在时转发生效）
```

- 加载方式：`Syringe.exe` 扫描游戏根目录 `*.dll`，读取 PE 段 `.syhks00` 逐条挂钩，无需改启动参数、无需 `.inj`。
- 配置方式：全部走独立 `HEXCore.ini`，**不碰 MO 的 `expandmo*.mix` / `rulesmo.ini`**。
- 冲突处理：与 MOEE 的地址级冲突仅 1 处（`0x6DD8B0` = `TActionClass::Execute`），由 `HEXBridge.dll` 独占转发。
  详见 [docs/00_实施方案.md](docs/00_实施方案.md) §4。

## 三、目录

| 目录 | 内容 |
|---|---|
| `docs/` | 实施方案、设计文档（`archive/` 存历史版本） |
| `docs/00_实施方案.md` | 技术实施方案 v2（架构 / 阶段 / 风险） |
| `docs/10_海克斯卡片玩法设计.md` | 玩法**系统**设计 v0.5（10 张结构 / 科技节点 / 购买 3 档 / 4:3:3 分布） |
| `docs/11_海克斯卡片效果设计.md` | 卡片**效果**设计 v0.1（58 张：双刃剑8 / 通用14 / 大阵营12 / 子阵营12 / 机制型8 / 跨阵营4） |
| `tools/hook_audit.py` | hook 审计：提取 hook、校验落点、计算两扩展冲突矩阵 |
| `reports/` | 实测数据（`hooks.csv`：Starfall 322 + MOEE 70 条明细） |
| `patches/` | 对上游 Starfall 的最小补丁（CRC 门禁、脱钩、模块裁剪） |
| `bridge/` | `HEXBridge` 独立桥源码 |
| `third_party/` | 上游依赖的版本固定说明（源码不入库） |

## 四、审计（每次改动/升级必跑）

```bash
python -m pip install capstone
python tools/hook_audit.py \
  --gamemd "F:/program Flie/Mental Omega/gamemd.exe" \
  --sf <starfall 仓库路径> --moe <MOEE 仓库路径> --csv reports/hooks.csv
```

输出三件事：hook 落点是否全部落在完整指令边界（换壳/换机器必查）、两扩展的同址与区间冲突、
hook 明细 CSV。**冲突数不为 0 不发版。**

## 五、免责

- 需要自备正版《命令与征服：尤里的复仇》与《心灵终结 3.3.6》本体；本仓库不含任何游戏资源。
- 不修改 `gamemd.exe` 与 MO 的任何 MIX 文件。
- 联机需双方使用完全相同的 DLL / 配置 / 资源；不建议用于 PvP。

## 六、许可

本仓库自有代码与补丁遵循 **LGPL-3.0-only**（见 [LICENSE](LICENSE)、[COPYING](COPYING)），
与上游 Starfall Lab 保持一致。上游版权归其作者所有，见 [third_party/README.md](third_party/README.md)。
