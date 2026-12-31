# 卡片核心开发说明

本目录实现 [20 号架构说明](../../docs/20_项目架构说明.md) 中可以独立运行的部分。[HEXCore.ini](../../config/HEXCore.ini) 配置通用池全部 62 张卡（普通 22 / 稀有 19 / 炫彩 21，见 [11 号文档](../../docs/11_通用卡片.md) v1.8），固定 C++ 处理器实现效果。完整 539 张设计表仍由 `tools/card_pool_audit.py` 审核。运行时只读取 INI。

## 构建和复测

在根目录执行 `.\tools\build_core.cmd`（共 21 组全部 PASS 才算通过）。只运行单组测试可用 `.\build\hex\hex_tests.exe worldfacts config\HEXCore.ini`。全部可选组为：foehn、soviet、network、catalog、timeline、draft、effects、general、draftops、universal、standalone、capabilities、worldfacts、display、runtime、panel、save、replay、integration、matchparams（或传 `all`）。`worldfacts` 带第四个参数时回放实机录制：`.\build\hex\hex_tests.exe worldfacts config\HEXCore.ini HEXCore-HX3.facts`（校验每段 `D` 摘要与影子会话一致）。CMake 入口见[根目录说明](../../README.md)。

## 开发规则

新增、修复、评审卡片前必须先读[强制开发规则](../../docs/21_开发规范与约束.md#native-first)。先查原版样本，再确定实现与特效。未实机验证的项目须标明待验收。

- 新增或修改通用卡效果必须同时覆盖单机与联机，不得只实现单机：核心效果、运行时按席位执行、联机命令/事件同步、`NetworkDraft` 可用性以及 `network` 联机回归用例一并提交。
- 联机目录必须与本地阵营无关，保证双方卡池指纹一致；阵营限定改由核心 `sideAllows` 按席位判定。
- 超武权柄随机到已持有的超武时不自动跳过，本次不重复授予。
- **前置只影响抽取**：`Prereq`/`PrereqAny`/`EvolveFrom` 仅用于发牌资格与替换关系；前置卡必须持有。自由选择忽略前置/任选/进化来源，但保留互斥组、直接互斥、阵营限制与模式限制。效果处理器不得假定前置卡存在或读取其参数；后置卡必须独立完整、以增量或显式替换方式扩展。新增可被动授予卡须通过 `standalone` 孤立运行测试。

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
3. 同一模拟帧提交完整命令批次。Buy 的 argument 为 1–3，Gift 使用接收席位，Pick 使用从 0 开始的格号，Lock 使用从 0 开始的锁定格号，Reroll 固定为 0（整手重抽但只刷未锁定格：`rerolls>0` 扣 1 次免费次数，`rerolls==0` 按 `[HX.DRAFT]` 的 `PaidRerollBase`/`PaidRerollStep` 扣金币，第 `paidRerolls+1` 次付费价格为 `PaidRerollBase + PaidRerollStep*paidRerolls`，资金不足返回 `NoFunds` 且无副作用，`paidRerolls` 每席位整局累计）；Open、Gift、Return 引用令牌编号，Pick、Reroll、Lock、Return 还须带当前展示版本。`Intent::targets` 供命运重铸（1–2 张）、卡牌精炼（1 张）、命运升格、镜像协议、孤注一掷（各 1 张）指定目标卡；重铸、升格、弃换必须指定合法目标，精炼仅在只能预留时可省略目标。T4 试产的核心命令需指定本家型号。镜像和 T4 尚未放入运行时卡池。`Return` 用于天选之子从新页返回原页。UI 只查看己方数据，引用不能跨帧保留。关闭面板不传命令。
4. `WorldPort::tryCommit` 原子应用资金差额、区域维修、侦察请求与事件队列，拒绝时必须没有任何副作用。`Report::events` 为需引擎执行的请求：`Crate`/`UnitCrate`（补给箱）、`MCV`（缴获基地车）、`CooldownScale`（超武加速）、`Explode`（死亡行军延时自爆）、`RespawnFighter`（制空霸权）、`GrantT4`（T4 试产）、`ReverseEngineer`（逆向工程）。FrameDriver 只在外部接受后替换会话。重复帧和跳帧均不推进，拒绝的帧可用原输入重试。
5. `query(house, category, model, run)` 的后两项可选，连续生产需要型号匹配及对应产线的已交付记录。查询 按类别返回 `Stats` 基点倍率：`priceBP/buildTimeBP/healthBP/firepowerBP/speedBP/powerDrainBP/cooldownBP/superCooldownBP/orePriceBP/incomeBP`、`speedFlat`、`visionBonus`、`buildLimitBonus` 及能力标记（`radarFull/radarImmune/veteranInfantry/infantryRegen/vehicleNanoRepair/t2SupportSW/t2OffensiveSW/heroEpicMultiFactory/productionLimitOne/rapidDeployBP/rapidDeployFrames`）。类别为 Infantry、Vehicle、Aircraft、Building（非防御非建造场）、Defense、Production（兵营/重工/机场/船坞）、Superweapon、Harvester、Amphibious、MCV、Epic、Hero、Other。减免与涨价按 10 §14 连乘并封顶（造价 −60%、工时剩余最低 1 基点且整单至少 1 帧、冷却 −65%、伤害/生命 +100%、移速 +60%）；`ammoBP(vsInfantry, originalBP)` 计算反步兵弹/穿甲弹芯分档倍率。原生侧负责保存订单实付、按比例重算当前生命和执行修复。始终在同一原生基值上应用一次。`heroEpicMultiFactory` 由 `AceProduction` 置位，运行时在王牌产线多厂计算中读取（按原生 `NumWarFactories`/`NumShipyards`/`NumAirpads`/`NumBarracks` 工厂计数与全局 `Rules->MultipleFactory` 做 `factories-1` 次乘算，核心 `buildTimeBP` 与固定工时预算缩放共用）。
6. `save` 仅保存会话（格式 `HX6`（每格品质 `Offer::rarities` 与锁定 `Offer::locked` 随 `Offer` 读写，不兼容 `HX4` 及更早格式），包含大厅四参数 `extraTimeCards/buyRounds/initialRerolls/testMode` 与每席位 `rerolls/paidRerolls/extraTimeIssued/buyCompletedRounds/buyRoundProgress/buyTotalIssued` 计数）并附带规则指纹，外层封装附校验值。不兼容旧快照。原生资金、单位和输入队列由调用方在同一提交边界保存。载入时先在新 CardSession 上调用 restore，成功后再交给 FrameDriver。摘要用于意外损坏检测，不能作为防作弊机制。

## 个人倾向

正式运行时的 `Match::draftPreferences` 在遭遇战和联机中均为真。每位真人需先发送 `SetPreference`（参数 1 至 3，令牌与版本均为 0），确认后再用下一序号 `Open`。独立驱动核心时应显式设置该字段，默认关闭用于旧录制及原始规则测试。离线指令脚本可先写 `0 0 1 preference 3`，再写 `1 0 2 open 0`。偏好进入 HX6 的 P 行，预览和未提交草稿不保存。

[抽样规则](draft/DraftPreference.h) 在当前可用类别中为所选方向分配 `PreferencePercent` 的机会，余下按来源分配。首格概率由 `CardSession::preferenceOdds` 复用抽样筛选并确定性计算。[选择面板](ui/PreferencePreview.h) 只在显示选择页时获取信息，未开手牌展示首格估算，其他状态给出有明确标注的三类齐全示例。运行 `hex_tests preference config/HEXCore.ini` 可单独验证。

## 首版范围

- 苏系 128 张全部开放测试。实现边界和回归步骤见[苏系篇卡片设计](../../docs/13_苏系篇卡片设计.md#原生样本与回归步骤)。

- 80 张通用卡均已录入配置并实现核心/运行时处理（含 13 张中立科技建筑解锁卡），数值在 [HEXCore.ini](../../config/HEXCore.ini)（无升级字段）；选牌卡效果与自由选择规则见 11 号 §6.1、§7。INI 支持品质、权重、开局优先、前置、任选、互斥组/直接互斥、进化、暂缓标记与 `Value*` 参数。已按席位映射大阵营与子阵营，盟军卡进入开发配置。见[盟军篇卡片设计](../../docs/12_盟军篇卡片设计.md) §12，包括原生差异和未验证路径。抽卡先按令牌基础档位（普通档 75/20/5，稀有档首格固定稀有其余 20/70/10，炫彩档首格固定炫彩其余 5/25/70，配置于 `[HX.DRAFT]`）逐格掷品质，再在各格品质池内做分层整数抽签（后置卡3 : 非后置卡2 等按来源权重）；补位战术品质由 ID 尾字母决定；无 `flexUsed` 炫彩配额与入队升档；持卡总数不设限制。跨玩家选牌卡（卡牌剥离 `CardStrip`、构筑崩解 `CardStripRare`、命运馈赠 `FateGift`）通过 `crossChoicesFor` 枚举目标席位与卡，UI 选项用 `#席位:卡ID` 复合键消歧，`Intent.targetHouse` 随 `Pick` 校验结算；`FateGift` 令牌固定稀有档、不置 `p.used` 位、不可手动转赠、可在队列叠加并随 `HX6` 快照保存。八种主战术的原生执行尚未加入。
- 选牌卡（直觉/重铸/精炼/补给/大师/升格/镜像/孤注/天选）在核心内闭环：额外令牌、换页/返回、目标校验与撤销依赖检查。引擎只需按 `Report::events` 与 `Stats` 落地。
- 游戏侧通过 [RuntimeRules.h](integration/RuntimeRules.h) 登记处理器，未绑定效果不发牌。卡面只读取 [CardPanel.h](ui/CardPanel.h) 的视图。确认时携带席位、令牌、展示版本与序号，拒绝后保留原手。默认快捷键为 Ctrl+Alt+H。
- [FactsTracker](world/FactsTracker.cpp) 将对象快照转换为席位事实。N1 使用主阵营统一 T2（[TechNodes.h](integration/TechNodes.h)：盟军空军指挥部 `GAAIRC`，苏军 `NARADR`，厄普西隆 `YAPSIS`，焚风 `FACLDP`），卡片解锁与购买①共用。时间节拍为 8:00 / 14:00 / 20:00 / 25:00 / 30:00（7200 / 12600 / 18000 / 22500 / 27000 帧）；时间③为普通档令牌，时间④与购买②为稀有档令牌（首格固定稀有，其余格按稀有档概率），开牌时才逐格掷品质。[HexRuntime](starfall/HexRuntime.cpp) 通过 FrameDriver 和 WorldPort 提交资金、基地车、区域维修与侦察。其他未接入事件在提交前拒绝。生产时间按原生 54 段计时分摊舍入，保持原生扣费与完成判定。侦察按地图可用格自动定位，到期记录尚未实现视野回收。
- [联机协议](integration/NetworkDraft.h) 第 11 版（`simulationRevision` 为 10；`Reroll` 的 `arg` 固定为 0，免费次数耗尽后的付费重抽由同步状态 `rerolls` 与 `paidRerolls` 在各端同帧推导，价格来自 `[HX.DRAFT]` 并计入目录指纹）使用固定的目录和[试产型号](integration/TrialModels.h)顺序编解码目标，并在握手 `signature` 中绑定四参数（`extraTimeCards`、`buyRounds`、`initialRerolls`、`testMode`），双方须使用相同构建、桥接、配置和大厅参数。购买默认按①→②→③执行，具体可用轮次与顺序由 `buyRounds`（0～4）决定（`buyRounds==0` 拒绝购买）。测试命令 `Operation::Test` 仅在 `testMode=true` 时可执行，联机经同步队列下发。普通发牌和自由选择均检查本席位的阵营、子阵营、互斥和模式限制。「万象摹本」「镜像协议」复制时也执行这些检查。`Pick` 命令的 `code` 位 10–13 可携带可选 `targetHouse`（位 13 有效位 + 位 10–12 席位列号），`Packet` 结构不变。
- [录制头](integration/Recording.h) 使用 `HXF20`（单机）和 `HXF21`（联机），逐席保存 side、faction、subfaction（战损计数见 `F` 行），首行末尾追加四个大厅参数，`C` 行每条命令末尾记录 `targetHouse`；回放器还可读取 `HXF18`/`HXF19`，这两种旧录制使用原抽签规则和 `HX5` 摘要。回放时使用当局的配置与录制四参数。正常模式写入 `HEXCore-HX3.facts`，测试启动器启用 `HEX_TRACE=1`，按进程和场次编号。离线工具 `hex_tests.exe replayfacts HEXCore.ini 文件名.facts` 核对配置和状态摘要。回放核对核心状态，原生生产队列和逐单位维修须另查日志。只有额外编译定义 `HEX_TEST_INPUT` 时才会加载 `HEXCore.testcmds`。
- [大厅参数解析](integration/MatchParams.h) `parseMatchParamsFromSpawn` 从 `spawn.ini` 的 `[Settings]` 段读取 `HexExtraTimeCards`（0～9，默认 0）、`HexBuyRounds`（0～4，默认 1）、`HexRerollCount`（0～10，默认 2，大厅下拉档位 0/2/4/6/8/10）、`HexTestMode`（默认 false），忽略大小写与 `;` 注释，严格整数解析后钳制到合法范围。时间增发与多轮购买计数进入 `HouseState` 并随 `HX6` 快照保存；`ExtraTime` 不置 `p.used` 基础渠道标记，多轮购买额外令牌使用 `Source::BuyRepeat`（抽卡权重同购买）。
- 实机证据与缺口见[开发进度](../../docs/01_开发进度.md)。原生存档流、完整 AI 和双机同步仍待实机验收。
