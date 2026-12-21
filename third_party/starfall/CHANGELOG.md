# 流火更新日志

## 未发布

## 0.48（2026-12-13）

- 优化大量单位同时显示状态时的绘制性能。合并相邻刷新区域，缓存图标、数字描边和图标顺序，跳过不可见内容的计算。

## 0.48（2026-12-13）

- 优化大量单位同时显示状态时的绘制性能。合并相邻刷新区域，缓存图标、数字描边和图标顺序，跳过不可见内容的计算。

- ArtSp 新增被动进度条、数字角标和无边框 Buff 图标列表，支持公式、逐项换图和同名资源覆盖。进度条和数字仅在选中时显示，图标可独立配置显示时机。默认进度条采用原版血条的尺寸和分格，建筑按占地深度斜排，数字角标位于血条左下端外侧，Buff 图标从血条左下端上方向右上方斜排。新增被动条件计数、触发次数、冷却、持续时间及跨被动层数和计数变量。更新时请一并替换 Starfall.mix。

- 主动技能支持 `Active.Slot` 指定槽位。玩家可在 `keyboardmd.ini` 的 `[Starfall]` 段配置六个技能键、翻页键、快速施法和快捷键优先级。技能按钮显示键位与多选持有者数量。

- 直接操控的切换、移动和开火键改由玩家在 `keyboardmd.ini` 的 `[Starfall]` 段设置。移除 `[General] DirectControl.Key`，原有自定义切换键请改填 `DirectControl.Toggle`。

- 修复直接操控时鼠标移动或经过界面导致首发丢失的问题。炮塔转向期间保留按下时的目标，后续连发跟随鼠标。

- 修复挂载副炮挡住母车寻路、导致母车在拐角反复转向的问题。载具和步兵通行时忽略挂载中的子单位，仍会避让母体和同格的其他障碍。

- 修复敌人锁定挂载副炮并持续反击的问题。挂载中的子单位不能单独成为攻击目标，反击按母体或外层开放式载具判定。

- 修复直接操控时单击左键在炮塔转向途中丢失的问题，主炮和跟随鼠标的副炮分别等待转向完成。

- 新增地面步兵与载具的 WASD 直接操控、单单位选中锁定、镜头跟随和鼠标瞄准。挂载子单位可分别设置是否跟随瞄准与开火。

- 修正挂载子单位随母车移动和转向时的位置抖动。普通单帧 VXL 车身挂件按车身、挂件、主炮塔的顺序合成，空闲副炮随车身转向，有目标时仍可独立瞄准。炮塔挂点继续绘制在炮塔上方。高位挂件和高度为 0 的炮塔挂件共用母体阴影。

- VXL 抛射体可设置 `Voxel.FastScale=yes`，让显示倍率按 10% 分档，复用原版朝向对应的缩放图。

- 穿透弹的 `Piercing.Radius` 随每发弹体的体型倍率等比放大或缩小，适用于直线和 Lua 控制的穿透弹。

- 建筑排斥范围的默认禁建地格使用 `Starfall.mix` 中的 `sfexcl.shp`，可用同名 SHP 全局替换。

- 训练建筑的 `Training.UnitTypes` 可用 `@Infantry`、`@Vehicle` 按类别接收学员，也可与具体兵种 ID 混填。

- 排队训练的步兵和载具会走入建筑占地后开始训练。可用 `Training.BuildingAnim` 播放入场动画，精英训练示例使用部队回收站的原生回收动画。

- 排队训练的 `Training.Actions` 支持通用一次性结果、多个奖励及延时。旧训练配方请把费用门槛写入 `Training.Condition.Formula`，并按所需顺序列出扣费和奖励。

- 普通建筑可按类型开启排队训练，限制可进入的步兵与载具，设置入场条件、训练费用、升级奖励与出场集结点。

## 0.47（2026-12-10）

- `[CombatDamage] Shrapnel.TargetAir=yes` 启用对空碎片搜索，默认关闭。命中空中单位时，对空型 `ShrapnelWeapon` 可按碎片武器射程弹射至附近其他空中目标，支持 Phobos B48 的武器目标筛选。
- `ShrapnelWeapon` 子武器配置的 `Tracer` 现在会从分裂点向各自目标绘制。

- 小队设置 `Starfall.DropPod=yes` 即可将步兵、载具和战机分舱投送。载具和战机在下降期间显示空降舱贴图。

- 自定义拾取物支持用 `Action.Owner` 指定所属方。默认所属方和当前盟友可以拾取，设置 `Action.AllowAllies=no` 可仅限所属方拾取。其他玩家的单位可直接穿过。

- 修复旋转建筑放置成功后按 Q 或 W 会再次拿起无效建造虚影的问题。

- 新增科研结果 `ConvertBuilding`，可原地转换己方同占地建筑。
- 地面守卫载具停靠时支持原版 `DockingOffsetN` 的半格及更小偏移，寻路和占位仍按格处理。
- 守卫建筑出售时，飞行子机和地面守卫自毁。建筑易主时，现有守卫同步转属。
- 新增建筑 `RallyPoint.Range`，限制工厂集结点和守卫警戒格的距离，选中时显示范围圈。守卫建筑支持原版集结虚线和 EVA 提示。

- 多重射击按实际开火的武器和弹头筛选额外目标，支持友军治疗、维修和增益。持续光束同步保留符合条件的友军分支。

- 科研结果 `Effect=UnlockTech` 的 `Technology` 支持逗号分隔的多个类型 ID，一次解锁多项生产许可。

- 新增一次性结果 `Action=ShowMessage`，可分别向自己、其他盟友和敌人显示左上角文本。

- 原版及 ActionSequence 超武可用 `Starfall.Message`、`Starfall.Message.Allies`、`Starfall.Message.Enemies` 分别设置发射方、其他盟友和敌方看到的发射提示。

- soundmd.ini 和 evamd.ini 的资源段支持 `Audience=Self/Allies/All`。流火播放时可单独覆盖，部分原版播放入口按来源所属方筛选听众。

- `Starfall.ini` 的被动与主动技能、科研项目、羁绊、拾取物、物流物品、单位指令和 Lua 脚本列表支持连续使用 `+=`，可与编号混用，无需开启 `StrictCase`。

- 特殊行为新增 `[CombatDamage] OpenTopped.Nested=yes`，允许多层敞篷载具中的乘客自动索敌并开火，默认关闭。挂载子单位使用 `FollowTransport` 时也会跟随最外层载具开火并响应指令。

- 新增 `PlayEVA` 和 `TriggerEVA`。音效与 EVA 支持 `.Audience=Self/Allies/All`，默认 All。拾取和跳跃起落音效也可分别设置听众。

- ActSp 新增建筑排斥范围 `Placement.ExclusionRange`，支持指定建筑类型和所属方，玩家放置时用红灰斜纹标出禁建区，可用 `Placement.ExclusionSHP` 自定义贴图，AI 选址同样受限。

- 凝滞建筑暂停供电、耗电、物流和科研点产出，仍满足科技前提。同一超武没有其他可用提供建筑时暂停充能。

- 持续性被动新增 `Modifier.TimeStasis=yes`。凝滞期间单位暂停行动并呈半透明，默认免伤、不可选中和指定。可用 `Modifier.TimeStasis.Immune=no` 关闭这三项保护。

- 科研项目可设 `Naval=yes`，排除纯陆地、水域不足和全部船厂被科技等级禁用的地图。默认关闭。

- 挂载结果 `AttachUnit` 新增 `Action.ShareExperience=yes`。子单位的击杀经验归母体，可升级的子单位同步母体经验和等级。默认关闭。

## 0.46（2026-12-07）

### 升级须知

- 请同时安装 `Starfall.dll` 和 `Starfall.mix`。默认界面贴图、科研音效、区域打击和自动进入按钮图标已移入 MIX。
- 科研三选一默认关闭。需要科研时在 `[Starfall.Research]` 下设置 `Enabled=yes`。
- 科研结果 `GrantPassive` 默认排除 `Spawned=yes` 的子机类型。要包含子机，请在对应结果节填写 `ExcludeSpawned=no`。
- 推荐使用 Ares 3.0p1 和 Phobos Build 48。源码编译仍使用仓库固定的 YRpp 子模块。

### 物流

- 建筑可按库存需求请求货物。地面货车、搬运步兵和 Jumpjet 载具可从己方建筑或地形货源取货，返站交货。货舱独立于乘客空间，建筑和运输单位可显示货物格。
- 货车在泊位满时回站等候，步兵在母建筑旁交货。Jumpjet 载具按 `BalloonHover` 选择落地或悬停装卸。物流进度随对局保存。
- 地形货源可用 `Logistics.FramesPerItem` 设置采集间隔，用 `Logistics.DepletedTerrain` 指定采空后的替换物。采集前单位转向货源，步兵播放 `Shovel` 动作。货车可用 `Logistics.HarvestAnim` 和 `Logistics.HarvestAnim.FLH` 设置车头动画和位置。
- 被动条件与公式可读取自身、目标的货物件数。新增 `GenerateCargo` 和 `ConsumeCargo`。

### 单位与指令

- 区域锁定打击优先攻击射程内目标，圈内目标都在射程外时可移动单位会自动靠近。目标出圈后停止追击。自动进入会尽量均匀分配进驻单位。
- 内置转换支持载具 Drive 与 Hover、Hover 与 Ship 双向转换，步兵 Walk 与 Jumpjet、Walk 与 Teleport 双向转换。单个载具可用 `Action.TransformAnim` 在停稳后播放变形动画。
- Jumpjet 载具可用 `Jumpjet.FixedWing` 模拟固定翼盘旋。地图可用 `Starfall.DropPod` 投送步兵小队。
- 科研 `UnlockWithTech` 按建造栏解锁条件判断，支持生产替换，需要对应工厂，忽略建造上限。

### 画面与 Lua

- 新增隐形淡影，支持全局和单位开关，显示强度由 `Cloak.Opacity` 统一控制。实体围墙连接预览改用原生建造方块。
- `RockerPitch` 和 `RockerPitch.TurretTravel` 分别控制 VXL 载具开火时的车身抬起和炮塔模型后移。
- Lua 单位句柄新增 `playInfantrySequence(name)`、`setStun(frames)`、`stunFrames()`、`setVoxelRotation(yaw, pitch, roll)` 和 `voxelRotation()`。

## 0.45（2026-12-03）

- 科研项目可用 `Counter.Initial.<计数器名>` 设置每个计数器的初始值，默认 0。首次获得项目时赋值，可立即满足阶段条件；重复获得和读档保留当前进度。

- 科研结果 `ReplaceProduction` 支持 `FromType=$Production(NALASR)`。多项升级可沿同一原始 ID 依次替换该玩家的侧栏生产型号。存档保留生效顺序，撤销最新升级会恢复仍然生效的上一级。
- 临时注册步兵、载具、飞行器和建筑时，`Action.BaseType=$Production(ID)` 可继承当前生产型号。`Action.Set.<键>` 可用 `$Production(ID).Rule.<键>` 读取实际属性，或用 `$Production(ID).INI.<键>` 读取配置原文。Lua 新增 `ctx:productionType(ID)` 查询该玩家当前的型号。
- 科研结果 `GrantPassive` 的 `Passive` 支持用英文逗号列出多个被动，一次授予同一批目标。
- 手册新增 Logistics 物流模块设计，介绍建筑请求物品、沿指定道路取货和返站交货。该模块目前处于设计阶段。

## 0.44（2026-12-03）

- 支持在对局中继承步兵、载具、飞行器和建筑类型并覆盖 INI 字段。可用 `GrantProductionLicense` 单独授予生产许可。Lua 可查询类型参数，并注册派生单位、武器和弹头。
- ArtSp 新增单炮塔 VXL 载具的 `TurretModel` 与 `BarrelModel`。随包提供战斗要塞融合示例，可组合第一辆坦克的车身与第二辆的炮塔、武器。
- ActSp 新增热诱弹副武器，支持 `Burst` 连发。投放时可保护范围内的友军，残留诱饵可在友军再次被瞄准射击时参与诱骗。
- 建筑放置时可用滚轮切换建筑变体和炮塔初始朝向。支持设置左右射界、死区行为和扇形预览。旋转变体可继承主建筑的炮塔转速，`TechnoType.CountsAs` 可指定变体视作的原型。
- 流火支持从游戏已挂载的 MIX 读取 Lua 脚本、PNG、PCX 等资源。
- 可用 `Modifier.OccupantPassives` 向内部乘员和驻军授予被动，`Modifier.Aura.Stack` 可让不同光环来源分别贡献层数。持续倍率公式可用 `Nearby.Count` 读取附近匹配单位数量。首次获得被动的有效层数为 1。
- 新增一次性结果 `RevealArea`，按目标位置为触发方揭开地图，默认半径 3 格，可设为 1–10 格。
- 自定义拾取物新增 `PickupAnim` 和 `PickupSound`。两项默认均为空，拾取时在该格播放一次，过期或主动清除时跳过。

## 0.43（2026-12-01）

- 新增科研结果 `ExecuteActions`。按 `TargetTypes` 选取当前地图上全部匹配的己方单位，每个单位按顺序执行一遍 `Actions`。支持通过 `Spawned` 操作刚生成的单位，也可用 `RunScript` 调用 Lua。再次获得科研会重新选取目标。

- 新增科研结果 `ModifyBuildLimit`。用 `BuildLimitModifier` 增减指定生产类型的名额，只影响研究方。重复科研可叠加，沿用原生的当前拥有量或累计生产量计数方式。

- 新增科研结果 `GrantSuperWeapon`，授予一次已就绪的指定超级武器。已经拥有同名超武时跳过该奖励，单效果项目在此期间无法购买。

- 科研授予的被动按单位保存实际持有状态和层数。读取新存档时直接恢复，被动消耗后再次获得同一科研可重新授予。旧存档按原科研归属及移除记录迁移。

- 优化科研被动授予与 `OnPassiveGained` 检查。获得科研时更新现有单位，新单位入场、转属或变形时更新相关单位，避免逐帧全场扫描。

## 0.42（2026-12-01）

- 新增进入单位与接收方的双向被动时机 `OnEnter`、`OnUnitEntered`，可用 `Filter.EntryKind` 筛选登车、驻军、坦克入堡和反应炉收容（`Absorb`）。反应炉可按 `Self.Passengers` 设置供电倍率。建筑新增工程师占领、间谍渗透、回收站回收单位三个被动时机。

- 自定义点选超武支持 Ares 的 `SW.RequiresHouse`、`SW.RequiresTarget`、`SW.AffectsHouse`、`SW.AffectsTarget`。可分别限制释放落点与单位效果，无需加载 Ares。

- 新增乘客登车时机 `OnPassengerEntered`。`AttachUnit` 可用 `Action.Child` 挂载现有单位，`DetachUnit` 可将原单位卸到母体附近。

- 事件被动新增 `RemoveOnMaxTriggers`，可在最后一次成功触发后自动移除，默认关闭。

- 建筑易主时，已派出的地面守卫随建筑转属；补员中的建筑保留剩余等待时间。

- 对高级驻军建筑下达「停止」时，内部所有驻军同步停止当前攻击，包括对地强制开火。

- 新增通用和分阵营的界面贴图配置，支持主动技能按钮框、默认图标、瞄准指示器、科研按钮和卡片。

- 建筑拦截新增 `ProjectileBlocker.BlockInviso`（默认 `no`），可拦截瞬时弹体并截短对应光束，按路径与球形护盾比较先后。

- 新增玩家局部变量 `[Starfall.PlayerVariables]`，公式用 `Player.变量名` 读取，可按事件所属玩家累加或赋值，进度随存档保存。

- 新增对局共享的自定义整数变量，可在 `[Starfall.GlobalVariables]` 中声明，用 `Global.变量名` 参与公式，通过结果累加或赋值，支持存读档。

- 新增一次性结果 `SpawnTerrain`，可在目标格生成树木等地形对象，并可设置附近选址半径。

- 弹道 Lua 脚本新增同步随机整数方法 `p:randomInt(min, max)`。补充 ActSp 示例地图、Lua 示例及中文手册演示图。

## 0.41（2026-11-30）

- 打断指令的主动技能成功释放时转向点选方向。步兵默认播放 `FireUp`，载具默认播放自身的 `Fire` 表现，两者均可用 `None` 关闭。

- 主动技能的 `Active.InfantrySequence` 支持全部 42 个原生步兵动作名，包括 `FireUp`。播放只改变步兵画面，等待期间可正常移动、作战和存读档。

- 有序 `Actions` 可用 `Action=Delay` 和 `Action.Frames` 延时执行后续结果。每次触发独立计时，等待进度、原目标和已生成单位随存档保留。

- 主动技能可按施法者播放原生动作。步兵用 `Active.InfantrySequence` 指定动作序列，载具用 `Active.VehicleAnim=Fire` 播放开火帧或炮塔后坐，建筑用 `Active.BuildingAnim=SpecialAnim` 等槽名播放自身配置的动画。

- 修复从游戏规则及其 `#include` 读取中文主动技能名称、描述时显示为空的问题。

- 主动技能可用持有者状态、公式、附近单位和状态持续时间限制释放。不满足时按钮变灰，保留技能及其冷却；多选只派发给就绪且满足条件的单位。

- 主动技能用 `Active.Description` 配置悬浮描述，留空时隐藏浮窗。`Active.Name` 和 `Active.Description` 均可直接填写中文，冷却倒计时显示在按钮上。

- 被动新增 `TriggerSound=`，可直接在持有者位置播放原版音效或 WAV 文件。`WhileState` 在每次进入有效状态时播放一次。
- 主动技能支持 `TriggerAnim`、`TriggerAnim.Target` 和 `TriggerSound`，成功释放时播放。仅配置动画或音效亦可作为独立技能释放。

- 主动技能支持直接用 `Action` 或有序的 `Actions` 执行普通一次性结果。可以治疗点选单位、在选点生成单位，并用 `Spawned` 对刚生成的单位继续施加结果。

- 球形护盾的球心高度偏移 `Modifier.ProjectileShield.HeightOffset` 范围从 −512～512 格收紧为 −8～8 格。超出范围的被动将停用，并在日志中标出配置项。

- 挂载子单位跟随母体强制攻击地面、停止和移动指令；开放式运输载具中的挂载单位也遵循这些指令。

- 新增 `OnMoveOrder` 和 `OnAttackOrder`。下达移动或攻击指令时可以按目标距离发动被动；对地指令可通过 `Action.Destination=Target` 使用下令时的目标格。

- 被动公式可用 `Self.DestinationDistance` 读取到移动目的地的水平格数。超时空传送、载具跳跃、乘客弹射和单位弹射支持 `Action.Destination=MoveDestination`，执行时取持有者当前移动命令的目的格。

- 事件被动新增 `Filter.TargetTypes`，支持按一个或多个单位类型 ID 筛选事件对方，可与所属方、类别和累计次数配合使用。

- 载员结果目标从 `Action.Target=Self.Occupants` 改为 `Action.Target=Occupants`。已有 INI 和 Lua 结果参数请同步改名，作用对象仍是持有者的直接载员。

- 新增结果目标 `Action.Target=Spawned`，可对同一次结果链中最近一次 `SpawnUnit` 成功生成的每个单位执行后续结果。

- 修复建筑染色遗漏组件动画的问题。工作动画、炮塔动画和升级组件动画随所属建筑一起变色。

- 移除伤害门槛参数 `Condition.MinDamage`。将原来的 `Condition.MinDamage=20` 改为 `Condition.Formula=$(Event.Damage >= 20)`。原值为 0 时直接删除该行。保留旧写法会停用该被动并记录迁移提示。

- 单位与弹体的持续体型倍率、永久体型增减均支持公式。永久增减保留小数百分点，随存档恢复。

- 新增一次性结果 `ChangeExperience`。可用固定点数或公式增减目标的经验，按受益单位实际造价和 `VeteranRatio` 换算军衔进度。

- 科研三选一按卡位缓存完整卡面，供静止显示和进出场动画复用。刷新单张卡片时只重绘该卡面，三个刷新按钮共用一次候选池检查。

- 优化单位头顶标签（`TipsLabel`）。绘制时只检查有标签的单位，新建、变形和销毁时更新名单。

- 球形抛射体护盾按地图分区筛选附近的盾，再计算弹道与球面的交点。移动护盾跨区后在同一帧内生效。

- 球形抛射体护盾的半径上限从 512 格降至 8 格。旧配置中半径超过 8 格的被动会被停用，日志会提示允许的范围。

- 穿透弹按当前弹道经过的地图格筛选命中对象。多枚穿透弹共用格外对象记录，超大范围仍可直接检查全场。普通弹道和 Lua 弹道都使用此优化。

- 高级驻军改用原生范围索敌。每名驻军按自己的运输武器和建筑射程加成搜索地面或空中目标，减少空闲索敌时的全场遍历。

- 同步伤害 Lua 回调读取伤害、攻击者、受害者时按需查找对象；仅在查询周围单位时建立候选表，同次回调可重复使用。

- 未配置地面守卫时跳过周期性建筑遍历。晋升与部署监听共用一次单位被动列表检查。

- 移除 1×1 建筑生成固定 4×4 台面的旧规则。新建高台的台面尺寸由自定义外圈地基决定；旧存档中已建成的高台保留原台面。

## 0.40（2026-11-28）

- 科研新增项目计数器、条件阶段奖励和多档羁绊；支持重复研究、混池抽取和自定义稀有度颜色。
- Lua 脚本运行环境支持缓存复用。
- 新增区域锁定打击和自动进入指令，支持在高级指令栏配置。自动进入可分别分配载员、驻军和坦克碉堡的位置。
- ActSp 增加实体围墙及投射物阻挡、乘客与单位弹射、载具跳跃等功能。实体围墙的默认最大间隔为 4 格。
- ArtSp 新增曳光弹、持续光束和单位头顶注释。资金与科研点结果支持飘字提示。

- 一次性结果累计的火力和装甲默认上限从 300% 提高到 1000%，可在 `[Starfall.PassiveLimits]` 中分别设置 `Firepower` 和 `Armor`。

- 超时空传送、载具跳跃、乘客弹射和单位弹射支持在 INI 中填写 `Action.Destination=Target`，以执行时事件目标所在格为目的地。例如受伤后可传送到攻击者附近。

- **不兼容变更**：移除 `Action.PercentOfDamage`。治疗、伤害、获得资金和获得科研点统一使用 `Action.Amount`。旧配置中的 `Action.PercentOfDamage=25%` 应改为 `Action.Amount=$(Event.Damage * 25%)`，并删除原字段。`Event.Damage` 仅适用于伤害触发时机。含旧字段的结果会被判为无效，即使同时填写了 `Action.Amount`。科研详情中的 `{percent}` 占位符也已移除，可直接写明比例。

- `Action=Damage` 的默认弹头由 `C4Warhead` 改为 `Super`，INI 和 Lua 的伤害结果均生效。可用 `Action.Warhead` 或 Lua 的 `Warhead` 指定其他弹头。

- 被动首次获得时，`This.Stack` 从原来的 0 层改为 1 层。获得事件和持续效果均按 1 层起算，`Stack.Max` 包含初始层。`ChangePassiveStack` 将普通层数扣至 0（含超额扣减）时自动移除被动。乘客、科研提供的层数及仍由父被动授予的子被动保留。
- 旧 INI 如果用 `This.Stack + 1` 补上初始层，请改为 `This.Stack`，避免多算一层。
