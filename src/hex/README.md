# 卡片核心开发说明

本目录实现 [20 号方案](../../docs/20_卡片系统架构设计方案.md) 中可以独立运行的部分。[HEXCore.ini](../../config/HEXCore.ini) 配置通用池全部 57 张卡（普通 22 / 稀有 18 / 炫彩 17，见 [11 号文档](../../docs/11_通用卡片.md) v1.5），固定 C++ 处理器实现效果。完整 553 张设计表仍由 `tools/card_pool_audit.py` 审核。运行时只读取 INI。

## 构建和复测

在根目录执行 `.\tools\build_core.cmd`。只运行单组测试可用 `.\build\hex\hex_tests.exe worldfacts config\HEXCore.ini`。可选组为 catalog、timeline、draft、effects、general、draftops、worldfacts、save、replay、integration。`worldfacts` 带第四个参数时回放实机录制：`.\build\hex\hex_tests.exe worldfacts config\HEXCore.ini HEXCore.facts`（校验每段 `D` 摘要与影子会话一致）。CMake 入口见[根目录说明](../../README.md)。

## 从一局开始

```cpp
#include "hex/integration/FrameDriver.h"
#include <fstream>

void firstFrame(hex::WorldPort& world) {
    std::ifstream input("config/HEXCore.ini");
    hex::Match match;
    match.seed = 12345;
    match.houses = 1;
    hex::FrameDriver game(hex::CardSession(hex::Catalog::parse(input), match));
    if (game.advance(0, world) != hex::Advance::Applied) return;
    auto id = game.current().view(0).queue.front().id;
    game.advance(1, world, {{0, 1, hex::Operation::Open, id}});
}
```

正式接入时会话随场景存活。示例只演示前两帧。帧号从零起算，按 15 帧每秒推进。每个席位的输入序号从 1 递增。以下规则由调用方负责。

1. 传入初始玩家数、非零同步种子和模式。适配层将有效席位稳定映射到连续索引，跳过观察者。战役或关闭 HX 的场景不读取世界和提交效果。
2. `WorldPort::read` 按席位返回当前资金、队伍及 N1–N3 是否仍有有效实例。初始基地失守只在满足敌方击毁条件的当帧上报。`Loss` 仅输入去重且符合卡面条件的建筑损失或载具死亡（含 `aircraft/fighter/epic/t3/type` 供制空霸权、逆向工程判定）；`kills` 为敌方被摧毁对象（战利品、逆向工程）；`unloads` 为矿车卸载事件（双倍矿脉）；`streak/batchReady` 为连续生产与批次生产上下文；`mirrorable/t4Options` 为镜像协议与 T4 试产可选目标。每次重试该帧都必须能读取相同事实。
3. 同一模拟帧提交完整命令批次。Buy 的 argument 为 1–3，Gift 使用接收席位，Pick 使用从 0 开始的格号；Open、Gift、Return 引用令牌编号，Pick、Reroll、Return 还须带当前展示版本。`Intent::targets` 供命运重铸（1–2 张）、卡牌精炼（1 张）、命运升格、镜像协议、孤注一掷（各 1 张）指定目标卡；留空时按确定顺序自动选取。`Return` 用于天选之子从新页返回原页。UI 只查看己方数据，引用不能跨帧保留。关闭面板不传命令。
4. `WorldPort::tryCommit` 原子应用资金差额、区域维修、侦察请求与事件队列，拒绝时必须没有任何副作用。`Report::events` 为需引擎执行的请求：`Crate`/`UnitCrate`（补给箱）、`MCV`（缴获基地车）、`CooldownScale`（超武加速）、`Explode`（死亡行军延时自爆）、`RespawnFighter`（制空霸权）、`GrantT4`（T4 试产）、`ReverseEngineer`（逆向工程）。FrameDriver 只在外部接受后替换会话。重复帧和跳帧均不推进，拒绝的帧可用原输入重试。
5. `query(house, category)` 按类别返回 `Stats` 基点倍率：`priceBP/buildTimeBP/healthBP/firepowerBP/speedBP/powerDrainBP/cooldownBP/superCooldownBP/orePriceBP/incomeBP`、`speedFlat`、`visionBonus`、`buildLimitBonus` 及能力标记（`radarFull/radarImmune/veteranInfantry/infantryRegen/vehicleNanoRepair/t2SupportSW/t2OffensiveSW/heroEpicMultiFactory/productionLimitOne/rapidDeployBP/rapidDeployFrames`）。类别为 Infantry、Vehicle、Aircraft、Building（非防御非建造场）、Defense、Production（兵营/重工/机场/船坞）、Superweapon、Harvester、Amphibious、MCV、Epic、Hero、Other。减免与涨价按 10 §14 连乘并封顶（造价 −60%、工时 −70%、冷却 −65%、伤害/生命 +100%、移速 +60%）；`ammoBP(vsInfantry, originalBP)` 计算反步兵弹/穿甲弹芯分档倍率。原生侧负责保存订单实付、按比例重算当前生命和执行修复。始终在同一原生基值上应用一次。
6. `save` 仅保存会话（格式 HX2）并附带版本、规则指纹与校验值。原生资金、单位和输入队列由调用方在同一提交边界保存。载入时先在新 CardSession 上调用 restore，成功后再交给 FrameDriver。摘要用于意外损坏检测，不能作为防作弊机制。

## 首版范围

- 57 张通用卡全部有固定处理器，数值与升级在 [HEXCore.ini](../../config/HEXCore.ini)，升级结算遵循 11 号 §6.1（海克斯大师 > 海克斯补给自带升级 > 卡牌精炼预留；海克斯直觉只补差额）。INI 支持品质、权重、开局优先、推荐、硬前置、任选、互斥组/直接互斥、进化、暂缓标记与 `Value*/Upgrade*` 参数。尚未加入阵营池映射、时机权重、落后升档和八种主战术的原生执行。
- 选牌卡（直觉/重铸/精炼/补给/大师/升格/镜像/孤注/天选）在核心内闭环：额外令牌、升级标记、换页/返回、目标校验与撤销依赖检查。引擎只需按 `Report::events` 与 `Stats` 落地。
- 侦察补位按通用卡 §6.2 发出起点与扇区两项请求，八种主战术仍走侦察替代规则。仍需引擎侧执行地图揭示。
- R06 扩展：`Intent` 增加可选目标地格 `targetX/targetY`（普通卡携带返回 `Invalid`；战术 `Pick` 校验成对并提供给 `Recon.x/y`），`Recon` 携带 `x/y` 与方向/半径/时长；`HexRuntime` 在提交边界执行 `Report.repairs`（经 Starfall `UnitHealth` 池按半径治疗，上限随 `healthBP` 缩放）与 `Report.recon`（越界拒绝并记日志；中心格由 `Cell2Coord`/`TryGetCellAt` 取坐标并调用 `MapClass::RevealArea2` 两次 pass，记录到期 `recon expired`）；每帧把 `query` 应用到原生字段：生命经 `UnitHealth` 池按比例换算，移速/火力写 `FootClass::SpeedMultiplier`/`TechnoClass::FirepowerMultiplier`（与 Starfall 被动属性修饰同入口），补丁 `0008`/`0009` 分别在 `0x711F46` 生产价格与 `0x4C9FB0` 建造时间入口按 `priceBP`/`buildTimeBP` 调整。
- R07 面板：`HexRuntime::drawPanel` 在 `SF_ResearchDraw` 末尾绘制面板（仅复制己方 `view` 的展示字段：资金/令牌/重抽/候选格/购买档位与冷却/上次结果），`panelMouse` 在 `windowMouse` 首行处理鼠标点击（命中面板返回 true 消费，不穿透地图），`pollPanelKeys` 轮询 `H/O/R/1-4/F1-F3`；输入写入 `gPendingInput` 并在下一模拟帧作为该席位命令提交（提交期间忽略重复确认，失败刷新视图）。关闭/页签只切换显示不发送命令。
- `world/FactsTracker` 把适配层每帧采样的 `WorldSnapshot`（席位 `active/team/balance/nodeTypes`、对象 `uniqueId/kind/type/owner/maxHealth/paid/x/y`、`soldBuildings`、`loadReset`）转换为 `Facts`，负责对象生命周期代次、死亡去重、易主、初始基地失守、科技节点有效实例；`starfall/HexRuntime` 每帧采样引擎，用 `FrameDriver::advance` + `WorldPort` 提交整帧命令（每席位每帧一条；`tryCommit` 按 `Report::cashDelta` 一次扣款/发奖，拒绝帧不推进；日志 `cmd frame=.. house=.. seq=.. op=.. arg=.. result=..` 与 `commit frame=.. house=.. cash=.. balance=..->..`）。测试输入读取游戏目录 `HEXCore.testcmds`（每行 `frame house seq op arg [token version] [targets...]`，省略 token/version 时按当前队列/展示版本自动补全）。事实序列、命令与摘要写入 `HEXCore.facts`（`HXF1` 头、`C` 命令行、`F` 帧行、`D` 摘要行），离线回放校验每段 `D` 摘要。出售建筑的引擎事件钩子与击杀/卸载等事实留待后续批次。
- 回放测试比较两个独立实例的状态。尚无网络传输、AI、游戏面板、原生存档流或 Starfall DLL 之外的集成。后续接入使用相同 FrameDriver，并在双端验证一帧内的事件顺序和资金提交。
