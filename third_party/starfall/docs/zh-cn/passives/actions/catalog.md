# 一次性结果参数

[返回目录](../../index.md) · [一次性结果概述](index.md)

本节按功能分类列出一次性结果。每个参数表对应一种 `Action`；结果目标的通用选项见[结果目标](../events/targets.md)。
目标可用范围受具体结果和触发方式限制，不能将所有目标名称用于所有结果。

## 生命、伤害与奖励

这些结果用于治疗、伤害、保护以及发放资金和科研奖励。

### 恢复生命

```ini
[被动 ID 或结果节 ID]
Action=Heal
; 恢复目标生命，不能超过当前最大生命。

Action.Amount=(正整数或公式)
; 例如在 OnDealDamage 时填写 $(Event.Damage * 25%)，结果向下取整。
```

### 造成伤害

```ini
[被动 ID 或结果节 ID]
Action=Damage
; 伤害选中的单位。

Action.Amount=(正整数或公式)
; 例如在 OnDealDamage 时填写 $(Event.Damage * 25%)，结果向下取整。

Action.Warhead=(弹头 ID)
; 指定用于计算装甲和死亡效果的弹头。
; 默认值：Super；弹头必须存在。
```

### 设置伤害

```ini
[被动 ID 或结果节 ID]
Action=SetDamage
; 修改当前待扣生命，仅用于伤害拦截。

Action.Amount=(非负整数或公式)
; 设置当前待结算损失。
; 必填。
```

仅限 OnBeforeDealDamage 或 OnBeforeTakeDamage；前者目标为 Target 或 Victim，后者为 Self。

### 阻止伤害

```ini
[被动 ID 或结果节 ID]
Action=BlockDamage
; 将当前待扣生命设为 0，仅用于伤害拦截。
```

仅限 OnBeforeDealDamage 或 OnBeforeTakeDamage；目标限制与 SetDamage 相同。

### 施加铁幕

```ini
[被动 ID 或结果节 ID]
Action=ApplyIronCurtain
; 对目标施加原版铁幕。

Action.Duration=(正整数帧)
; 指定铁幕持续时间。
; 必填；已有更长持续时间时保留较长值。
```

原版铁幕规则仍生效，某些步兵或有机单位可能死亡；已有力场护盾优先。

### 获得资金

```ini
[被动 ID 或结果节 ID]
Action=GiveCredits
; 向目标所属玩家增加资金。

Action.Amount=(正整数或公式)
; 例如在 OnDealDamage 时填写 $(Event.Damage * 25%)，结果向下取整。

Action.ShowText=(布尔值)
; 是否显示资金变化的字样。可以在被动持有者身上飘起资金数字。
; 默认值：yes。
```

### 获得科研点

```ini
[被动 ID 或结果节 ID]
Action=GiveResearchPoints
; 向目标所属玩家增加科研点。

Action.Amount=(正整数或公式)
; 例如在 OnDealDamage 时填写 $(Event.Damage * 25%)，结果向下取整。

Action.ShowText=(布尔值)
; 是否为所属玩家显示增加的数值。
; 默认值：yes。
```

### 获得免费科研机会

```ini
[被动 ID 或结果节 ID]
Action=GrantFreeResearch
; 给予目标所属玩家一次免费科研选择。

Action.ResearchOptions=(科研项目 ID 列表)
; 限制免费选择可使用的指定项目。
; 默认值：不指定列表。

Action.Rarity=(稀有度)
; 可填 All、Common、Rare、Epic、Insane。
; 默认值：All。
```

### 获得指定科研

```ini
[被动 ID 或结果节 ID]
Action=GrantResearch
; 向目标所属玩家立即授予一项科研。

Action.Research=(科研项目 ID)
; 指定要授予的单个项目。
; 必填；仍检查所属、阵营、前置和可用性。
```

### 临时注册单位与建筑

```ini
[被动 ID 或结果节 ID]
Action=RegisterVehicle
; 临时注册载具。

Action=RegisterInfantry
; 临时注册步兵。

Action=RegisterAircraft
; 临时注册飞行器。

Action=RegisterBuilding
; 临时注册建筑。
```

可分别注册载具、建筑、步兵和飞行器的派生类型。参数和用法见[临时注册单位与建筑](register-vehicle.md)。

### 获得生产许可

```ini
[被动 ID 或结果节 ID]
Action=GrantProductionLicense
; 为指定玩家永久授予一种单位或建筑的生产许可。

Action.UnitType=(单位或建筑类型 ID、Self、Target 或 $Registered.TypeID)
; 指定许可类型；Self 为持有者的类型，Target 为事件对方的类型。
; 必填；事件对方被击毁或回收后仍可使用记录的类型。

Action.Owner=(所属方)
; 指定获得许可的玩家，可填 Self、Attacker、Victim、Player1–Player8。
; 默认值：Self；不支持 Neutral。

Action.Target=(Self 或 Target)
; 选择结果目标；Target 可使用事件对方的信息。
; 默认值：Self；不支持其他目标。
```

许可随存档保存。有对应工厂时可满足科研的 [`UnlockWithTech`](../../research/projects.md) 条件，实际生产仍受建造上限约束。

### 获得随机科研

```ini
[被动 ID 或结果节 ID]
Action=GrantRandomResearch
; 向目标所属玩家立即授予一个随机科研。

Action.Rarity=(稀有度)
; 可填 All、Common、Rare、Epic、Insane。
; 默认值：All。
```

### 修改科研计数器

```ini
[被动 ID 或结果节 ID]
Action=ChangeResearchCounter
; 修改所属玩家的指定科研计数器。

Action.Counter=(项目 ID.计数器名)
; 指定已声明的科研计数器。
; 必填；目标必须为 Self。

Action.Amount=(非零有符号整数或公式)
; 指定增加或减少的数值。
; 必填；结果限制在 0–2147483647。
```

### 修改玩家局部变量

```ini
[被动 ID 或结果节 ID]
Action=(ChangePlayerVariable 或 SetPlayerVariable)
; 对事件所属玩家的变量累加或赋值。

Action.Variable=(变量名)
; 必填，填写 [Starfall.PlayerVariables] 中声明的名称。

Action.Amount=(有符号整数或公式)
; 必填，允许 0 和负数。公式结果向零截断，累加超出 32 位有符号整数范围时取边界值。
```

### 修改全局变量

```ini
[被动 ID 或结果节 ID]
Action=(ChangeGlobalVariable 或 SetGlobalVariable)
; ChangeGlobalVariable 在当前值上加减；SetGlobalVariable 直接赋值。

Action.Variable=(变量名)
; 必填，填写 [Starfall.GlobalVariables] 中声明的名称，例如 Wave。

Action.Amount=(有符号整数或公式)
; 必填，可填 0 或负数。公式结果向零截断，累加超出 32 位有符号整数范围时取边界值。
```

## 属性、等级与弹药

这些结果改变单位属性累计值、等级或弹药。

### 调整弹药

```ini
[被动 ID 或结果节 ID]
Action=ChangeAmmo
; 修改目标的有限弹药。

Action.Amount=(非零有符号整数)
; 增加或减少弹药。
; 必填；结果限制在弹仓范围内。
```
### 永久最大生命

```ini
[被动 ID 或结果节 ID]
Action=ChangeMaxHealth
; 永久改变目标最大生命。

Action.Amount=(非零有符号整数)
; 指定最大生命的固定变化量。
; 与 Action.MaxHealthPercent 二选一。

Action.MaxHealthPercent=(非零整数百分比)
; 按当前生命上限计算变化量，可填 -100% 至 10000%。
; 负值降低生命上限，最低保留 1 点。与 Action.Amount 二选一。
```

增加最大生命时，当前生命也增加相同数值；减少时只将当前生命裁至新的上限。


### 永久移速

```ini
[被动 ID 或结果节 ID]
Action=ChangeSpeed
; 永久修改移动速度的累计值。

Action.Percent=(非零有符号整数百分比或公式)
; 以百分比点数增加或减少。
; 必填。
```

### 永久火力

```ini
[被动 ID 或结果节 ID]
Action=ChangeFirepower
; 永久修改火力的累计值。

Action.Percent=(非零有符号整数百分比或公式)
; 以百分比点数增加或减少。
; 必填。
```

### 永久护甲

```ini
[被动 ID 或结果节 ID]
Action=ChangeArmor
; 永久修改装甲强度的累计值。

Action.Percent=(非零有符号整数百分比或公式)
; 以百分比点数增加或减少。
; 必填。
```

### 永久射程

```ini
[被动 ID 或结果节 ID]
Action=ChangeWeaponRange
; 永久修改标准武器射程的累计值。

Action.Percent=(非零有符号整数百分比或公式)
; 以百分比点数增加或减少。
; 必填。
```

### 永久射速

```ini
[被动 ID 或结果节 ID]
Action=ChangeFireRate
; 永久修改标准射速的累计值。

Action.Percent=(非零有符号整数百分比或公式)
; 以百分比点数增加或减少。
; 必填。
```

### 永久体型

```ini
[被动 ID 或结果节 ID]
Action=ChangeScale
; 永久修改移动单位绘制体型的累计值。

Action.Percent=(非零有符号整数百分比或公式)
; 以百分比点数增加或减少。
; 必填。
```

### 永久弹体体型

```ini
[被动 ID 或结果节 ID]
Action=ChangeProjectileScale
; 永久修改后续弹体、爆炸和溅射范围的体型的累计值。

Action.Percent=(非零有符号整数百分比或公式)
; 以百分比点数增加或减少。
; 必填。
```

例如 `Action.Percent=$(This.Stack * 1.5%)` 在触发时每层增加 1.5 个百分点。小数可以累计，负数可缩小体型。属性累计值按百分比点数相加，并受[被动属性上下限](../continuous/limits.md)限制。

### 晋升等级

```ini
[被动 ID 或结果节 ID]
Action=Promote
; 晋升可升级的目标单位。

Action.Levels=(整数)
; 指定晋升等级数。
; 默认值：1；可填 1 或 2；最高精英。
```

### 修改经验值

修改可训练单位的经验值。经验按击杀价值点数计算，每一级所需点数等于目标单位在当前所属方的实际造价乘以 `VeteranRatio`。

```ini
[被动 ID 或结果节 ID]
Action=ChangeExperience
; 增加或扣除目标单位的经验值。

Action.Target=(目标名称)
; 指定接收经验值变化的单位。
; 默认值：Self；目标必须可晋升。

Action.Amount=(非零有符号整数或公式)
; 指定增加或扣除的击杀价值点数，正数增加，负数扣除。
; 必填；公式结果向零取整，结果为 0 时不生效。
```

经验最低为零，增加时受全局 `VeteranCap` 限制。跨过门槛可晋升或降级，晋升沿用现有晋升事件。直接授予的点数独立于击杀经验倍率，不增加击杀数或战绩。

## 单位、乘客与拾取物

这些结果管理单位的生成、变形、所属方与移除。

### 生成单位
可以生成指定型号、沿用事件目标的型号，或从列表中按权重随机抽取。
后续结果填写 `Action.Target=Spawned` 即可依次选中这次成功生成的单位，见[多结果](multiple.md)。
```ini
[被动 ID 或结果节 ID]
Action=SpawnUnit
; 生成步兵、载具或飞机，位置不可用时向外搜索最多三格。

Action.UnitType=(单位类型 ID、Self、Target 或 $Registered.TypeID)
; Self 取事件持有者的型号，OnDeath 时取阵亡单位的型号。
; Target 取事件记录的目标型号，即使原单位已经被消灭。
; 没有可用的目标型号时跳过生成。Action.Target 仍决定生成位置。
; 与 Action.UnitTypes 二选一。

Action.Count=(整数)
; 按同一型号尝试生成的次数，范围 1–256，默认值 1；与 Action.UnitTypes 二选一。

Action.Inside=(布尔值)
; 默认 no。填 yes 时，Action.Target 指定容器，默认 Self。支持运输载具、步兵驻军建筑和吸收相应兵种的建筑；坦克碉堡的驻车位不适用。
; 按剩余容量逐个生成，满员或不适配时跳过。用 Spawned 可访问本次成功进入的单位。

Action.JoinDeathTeam=(布尔值)
; 让成功生成的单位加入阵亡者的原小队。
; 默认值：no；仅用于 OnDeath 触发的 SpawnUnit。

Action.UnitTypes=(类型 ID、Self、Target、$Registered.TypeID 的混合列表)
; 每次按权重抽一个候选，类型不可用时跳过该次。
; 与 Action.UnitType 二选一；不支持建筑。

Action.Weights=(非负整数列表)
; 指定每个随机候选的权重。
; 默认等权；数量与候选一致，不能全为 0；需 Action.UnitTypes。

Action.RandomCount=(整数)
; 指定随机生成次数，可重复抽中同一类型。
; 默认值：1；范围：1–256；需 Action.UnitTypes。

Action.Owner=(所属方)
; 可填 Self、Attacker、Victim、Neutral、Player1–Player8。
; 默认值：Self；Player 编号对应出生点。
```

### 生成建筑

```ini
[被动 ID 或结果节 ID]
Action=SpawnBuilding
; 在目标格或附近放置一座已完成的独立建筑。

Action.BuildingType=(建筑类型 ID、Self、Target 或 $Registered.TypeID)
; 指定独立建筑类型。
; 必填；不支持升级部件、围墙覆盖物或铺地。

Action.SearchRadius=(整数格数)
; 指定寻找完整可用地基的圆形半径。
; 默认值：3；范围：0–32。

Action.Owner=(所属方)
; 可填 Self、Attacker、Victim、Neutral、Player1–Player8。
; 默认值：Self；Player 编号对应出生点。
```

### 揭示迷雾

```ini
[被动 ID 或结果节 ID]
Action=RevealArea
; 为触发方一次性揭开目标位置周围的地图。

Action.Range=(整数格数)
; 揭示半径。默认值：3；范围：1–10。

Action.Target=(目标名称)
; 揭示中心。默认值：Self；VictimLocation 使用事件记录的位置。
```

### 生成树木与地形对象

```ini
[被动 ID 或结果节 ID]
Action=SpawnTerrain
; 在目标格放置一个地形对象。

Action.TerrainType=(地形对象 ID)
; 必填，例如 TREE01。

Action.SearchRadius=(整数格数)
; 目标格不可用时，在圆形范围内选最近的可用格。
; 默认值：0，仅尝试目标格；范围：0–32。
```

### 挂载子单位

```ini
[挂载结果节 ID]
Action=AttachUnit
; 挂载一个新建或现有的子单位。

Action.UnitType=(步兵或载具类型 ID、Self、Target 或 $Registered.TypeID)
; 创建该类型的子单位。与 Action.Child 二选一。

Action.Child=(Self、Target、Attacker、Victim 或 Sender)
; 挂载一个现有的同所属方步兵或载具。Sender 仅用于 OnSignal。

Action.Target=(目标名称)
; 作为母体的单位或建筑；默认值：Self。

```
具体参数和说明详见[挂载子单位](attachments.md)。

### 卸下挂载单位

`Action=DetachUnit` 将指定槽位或类型的子单位放回母体附近地面，参数见[卸下挂载单位](attachments.md#卸下挂载单位)。

### 移除挂载单位

`Action=RemoveAttachedUnit` 用于移除母体上的挂载单位，参数和说明见[挂载子单位](attachments.md#移除挂载单位)。

### 单位或建筑变形

```ini
[被动 ID 或结果节 ID]
Action=Transform
; 将单位或建筑变形为同类别目标。

Action.UnitType=(单位或建筑类型 ID、Self、Target 或 $Registered.TypeID)
; 指定转换后的类型。
; 必填。

Action.LandFirst=(布尔值)
; 使 Jumpjet 飞行兵先降落再转为 Walk 步兵，或让 Jumpjet 载具先降落再转为 Drive 载具。支持 BalloonHover。
; 默认值：no。可用于 INI 被动结果或主动技能。

Action.TransformAnim=(动画 ID)
; 单个载具停稳后，以该动画替代车体播放一次，播完才变形并继续后续结果。
; 默认留空。配合 LandFirst 时先降落再播放。填写 rules 中已注册的动画。
```

步兵支持 Walk 与 Jumpjet 双向转换，例如美国大兵（E1）与火箭飞行兵（JUMPJET）。即时转换要求在桥外可通行的地面停稳；飞行途中转回步兵可填写 `Action.LandFirst=yes`，成功落地变形后再执行后续结果。
步兵也支持 Walk 与 Teleport 双向转换，例如美国大兵（`E1`）与超时空军团兵（`CLEG`）。单位须在桥外可通行地面停稳；传送后须等单位在落点完全显形，才能转回步行。
载具支持 Drive 与 Hover、Hover 与 Ship 双向转换。须停稳在目标型号可通行的格子上；桥面及水下型号不适用。
建筑要求新旧占用地基及附属地基完全一致；正在生产、载有乘客等状态可能阻止变形。
变形后保留流火单位身份、Lua 句柄、定时任务、临时被动及剩余时间。
若启动了Phobos扩展，会先尝试使用Phobos的单位变形功能。

### 改变所属方

```ini
[被动 ID 或结果节 ID]
Action=ChangeOwner
; 改变目标存活单位的所属方。

Action.Owner=(所属方)
; 可填 Self、Attacker、Victim、Neutral、Player1–Player8。
; 默认值：Self；Player 编号对应出生点。
```

### 生成自定义拾取物

```ini
[被动 ID 或结果节 ID]
Action=SpawnPickup
; 在目标位置生成自定义拾取物。

Action.PickupType=(拾取物 ID)
; 指定已注册的拾取物类型。
; 必填。

Action.Owner=(None、Self、Attacker、Victim、Neutral 或 Player1–Player8)
; 默认 None，任何玩家均可拾取。

Action.AllowAllies=(yes 或 no)
; 仅对有归属的拾取物生效。yes 允许所属方和当前盟友拾取，no 仅允许所属方拾取。
; 默认值：yes。没有拾取资格的单位可以直接穿过。
```

### 移除自定义拾取物

```ini
[被动 ID 或结果节 ID]
Action=RemovePickup
; 移除自定义拾取物，不发放奖励。

Action.Range=(整数格数)
; 0 为目标格，正整数为圆形范围，-1 为全地图。
; 默认值：0。

Action.PickupTypes=(拾取物 ID 列表或 *)
; 筛选要移除的自定义拾取物。
; 默认值：*；不能在 ID 列表中混用 *。
```

原版箱子不受影响。

### 生成原版箱子

```ini
[被动 ID 或结果节 ID]
Action=SpawnCrate
; 在目标附近生成原版箱子。

Action.CrateType=(箱子类型)
; 指定原版奖励类型；例如 Armor，Money等。
; 默认值：Random，按原版权重抽取
```

### 自毁

```ini
[被动 ID 或结果节 ID]
Action=SelfDestruct
; 通过支持的正常死亡路径销毁持有者。

Action.Target=(Self)
; 指定持有者为目标。
; 仅支持 Self。
```

### 消耗目标

```ini
[被动 ID 或结果节 ID]
Action=ConsumeTarget
; 直接移除目标，不产生伤害、死亡、击杀或消耗乘客事件。
```

默认目标为 Target；目标须为可移除的存活地图对象。

### 消耗乘客

```ini
[被动 ID 或结果节 ID]
Action=ConsumePassenger
; 消耗首个直接乘客及其嵌套载员，并产生一次直接乘客消耗事件。
```

### 生成或消耗货物

```ini
[结果节 ID]
Action=(GenerateCargo 或 ConsumeCargo)
; 在物流建筑、货车或搬运步兵上生成或消耗货物。
Action.Item=(已注册的物流物品 ID)
Action.Amount=(正整数或公式)
; 默认 1 件，公式向下取整。
Action.Target=(单位目标)
; 默认 Self。
```

建筑按该物品的仓容计算，搬运单位按自身货运容量计算。每次必须能完整生成或扣除指定数量。失败时货物数量保持原值，普通顺序结果停止。

## 被动、信号与脚本

这些结果管理被动能力、信号和 Lua 回调。

### 授予被动

```ini
[被动 ID 或结果节 ID]
Action=GrantPassive
; 授予目标一项已注册被动。

Action.Passive=(被动 ID)
; 指定已注册的被动。
; 必填。

Action.Duration=(整数帧)
; 指定临时授予时长。
; 默认值：-1，永久；临时授予填写正整数。

Action.StackOnReapply=(布尔值)
; 目标已拥有被动时，再次授予是否增加一层手动层数。
; 默认值：no；首次获得时有效层数为 1。
```

层数行为见[被动层数](../foundation/stacks.md)。

### 转移被动层数

```ini
[被动 ID 或结果节 ID]
Action=StealPassive
; 从目标向持有者转移被动层数。

Action.Passive=(被动 ID 列表)
; 指定要转移的被动。
; 必填。

Action.Amount=(正整数)
; 指定每个被动最多转移的层数。
; 默认值：1。
```

默认目标为 Target；乘客支持来源的层数不可作为手动层数转移。

### 移除被动

```ini
[被动 ID 或结果节 ID]
Action=RemovePassive
; 移除目标持有的指定被动。

Action.Passive=(被动 ID 列表)
; 指定要移除的已注册被动。
; 必填。
```

### 调整被动层数

```ini
[被动 ID 或结果节 ID]
Action=ChangePassiveStack
; 改变目标已持有被动的手动层数。

Action.Passive=(被动 ID)
; 指定已注册的被动。
; 必填。

Action.Amount=(非零有符号整数)
; 指定增加或减少的手动层数。
; 普通被动减到 0 层时自动移除，扣减量超过剩余层数也会移除。
; 乘客、科研和关联被动持续提供的层数会保留。
```

### 重置状态计时

可以用于制作一段时间未移动或未受伤的效果，不满足时就打断计时。
```ini
[被动 ID 或结果节 ID]
Action=ResetStateTimer
; 重置目标持有的持续状态等待计时。

Action.Passive=(被动 ID)
; 指定已注册的被动。
; 必填。
```

### 发送自定义信号

```ini
[发送方被动 ID 或结果节 ID]
Action=SendSignal
; 发送信号。

Action.Signal=(信号 ID)
; 非空信号名称，不区分大小写。
; 必填；最多 127 字节。

Action.Target=(目标名称)
; 指定接收者或广播中心单位。
; 默认值：Self。

```

发送参数和接收方式详见[自定义信号](../events/signals.md)。

### 执行 Lua 脚本

```ini
[被动 ID 或结果节 ID]
Action=RunScript
; 调用 Lua 文件中导出的函数。

Action.Script=(Lua 文件名)
; 指定脚本文件。
; 必填；省略 .lua 时自动补全。

Action.Function=(函数名)
; 指定脚本中导出的回调函数。
; 必填。
```

## 武器与视听

这些结果控制武器、弹头和视听效果。

### 开火前替换武器

```ini
[被动 ID 或结果节 ID]
Action=ReplaceWeapon
; 替换本轮射击使用的武器。
; 可直接配置，或作为 OnBeforeFire 的 RandomActions 列表中的一项。

Action.Weapon=(武器 ID)
; 指定已注册的武器。
; 必填。

Action.Target=(Self)
; 指定持有者。
; 仅支持 Self；仅用于 OnBeforeFire。
```

### 发射武器

```ini
[被动 ID 或结果节 ID]
Action=FireWeapon
; 向目标单位或位置发射指定武器，并播放武器的 Report 开火音效（如有配置）。
; 默认从持有者的主武器炮口发射；武器或脚本可指定发射位置。

Action.Weapon=(武器 ID)
; 指定已注册的武器。
; 必填。

Action.Amount=(整数或公式)
; 覆盖本次发射的基础伤害，省略时使用武器的 Damage。允许 0 和负值，命中后按弹头规则结算。

Action.FireWeapon.TriggerDamagePassives=(布尔值)
; 允许本次武器命中触发伤害相关的被动，例如目标的受伤反击。
; 仅用于 OnFire，默认值：yes。填 no 可关闭本次发射对伤害被动的触发。
```

其他触发时机发射的武器会阻止伤害被动连锁，例如 `OnTakeDamage` 的反击。

### 释放超级武器

```ini
[被动 ID 或结果节 ID]
Action=LaunchSuperWeapon
; 在目标所在格额外释放一次指定超武，无需所属方持有或充能。

Action.SuperWeapon=(超武 ID)
; 必填。填写注册在 [SuperWeaponTypes] 中的 ID，例如 IronCurtainSpecial。

Action.Target=(结果目标)
; 指定落点，默认 Self。可用 Target 指向事件对方，或用 VictimLocation 指向事件记录的位置。

Action.Owner=(Self、Attacker、Victim、Neutral、Player1–Player8)
; 指定释放方，默认 Self（持有者所属方）。
```

每次释放提供一个落点。超武本身需要的发射建筑、后续选点或生效条件仍由其类型决定。

### 引爆弹头

```ini
[被动 ID 或结果节 ID]
Action=DetonateWarhead
; 在目标位置引爆指定弹头。

Action.Warhead=(弹头 ID)
; 指定已注册弹头。
; 必填。

Action.Amount=(非负整数)
; 指定基础伤害。
; 默认值：0；此处不支持公式。
```

### 播放动画

```ini
[被动 ID 或结果节 ID]
Action=PlayAnim
; 播放已注册动画。

Action.Anim=(动画 ID)
; 指定要播放的动画。
; 必填。
```

### 播放音效

```ini
[被动 ID 或结果节 ID]
Action=PlaySound
; 播放原版音效或 PCM WAV 文件。

Action.Sound=(音效 ID 或 WAV 路径)
; 使用原版音效 ID，或 wav: 后接 WAV 文件路径。
; 必填。

Action.Sound.Audience=(听众)
; Self 仅自己，Allies 自己和盟友，All 所有玩家。未填写时沿用资源段的 Audience，缺省为 All。
; 按事件发起方判断，保留原有的位置和可见性限制。
```

### 播放 EVA 语音

```ini
[被动 ID 或结果节 ID]
Action=PlayEVA
; 通过原版 EVA 队列播放语音。

Action.EVA=(EVA 语音 ID)
; 指定需要播放的 EVA 语音。
; 必填。

Action.EVA.Audience=(听众)
; 按事件发起方判断：Self 仅自己，Allies 自己和盟友，All 所有玩家。
; 默认值：沿用资源段的 Audience；资源段未设置时为 All；不受播放位置限制。
```

### 显示左上角文本

```ini
[被动 ID 或结果节 ID]
Action=ShowMessage
; 在原版左上角消息栏显示提示，沿用原版时长和发起方颜色。
; 以下至少填写一项，支持直接文本或 csf:标签。未填写的一方不显示。

Action.Text=(文本)
; 仅发起方自己可见。

Action.Text.Allies=(文本)
; 仅发起方的其他盟友可见。

Action.Text.Enemies=(文本)
; 仅发起方的敌人可见。
```

### 屏幕震动

```ini
[被动 ID 或结果节 ID]
Action=ShakeScreen
; 触发屏幕震动。

Action.ShakeX=(整数)
; 指定水平方向震动。
; 默认值：0；范围：0–32。

Action.ShakeY=(整数)
; 指定垂直方向震动。
; 默认值：4；范围：0–32；X、Y 不能同时为 0。

Action.ShakeLocal=(布尔值)
; 控制是否使用本地震动。
; 默认值：yes。
```

### 生成粒子系统

```ini
[被动 ID 或结果节 ID]
Action=SpawnParticleSystem
; 创建指定粒子系统。

Action.ParticleSystem=(粒子系统 ID)
; 指定已存在的粒子系统类型。
; 必填。
```

## 其他结果

以下结果的完整参数在独立小节中。

### 强制位移

```ini
[被动 ID 或结果节 ID]
Action=ForceMove
; 使支持的地面步兵或载具产生强制位移或击飞。

Action.ForceMove.Offset=(横向格数,纵向格数)
; 相对位移，支持小数。
; 各分量范围：-512–512；不能与 Mode、Center、Distance 同时使用。

Action.ForceMove.Mode=(Push、Pull 或 Launch)
; 分别为推开、拉近、击飞。
; 不填 Offset 时必填；不要填写 Offset 作为 Mode。
```
参数详见[强制位移](force-move.md)。

### 超时空传送

```ini
[被动 ID 或结果节 ID]
Action=ChronoTeleport
; 将支持的地面移动单位传送到可用格子。

Action.Destination=(X,Y、Target 或 MoveDestination)
; Target 取事件目标所在格；移动指令或对地攻击指令中取点选格。MoveDestination 取持有者当前移动命令的目的格。执行时无对应目标则本次动作失败。
; 填固定坐标时，每个坐标范围：0–511，且必须在可游玩地图内。
```
参数详见[超时空传送](teleport.md)。

### 载具跳跃

```ini
[被动 ID 或结果节 ID]
Action=JumpTo
; 使支持的地面载具跳向目标格。
```

参数详见[载具跳跃](jump.md)。

### 弹射乘客

```ini
[被动 ID 或结果节 ID]
Action=EjectPassengers
; 依次弹射运输工具中的合格步兵乘客。
```

参数详见[弹射乘客与单位](ejection.md#弹射乘客)。

### 弹射单位

```ini
[被动 ID 或结果节 ID]
Action=EjectUnit
; 将一个已在地图上的合格步兵或地面载具弹射到目的地。
```

参数详见[弹射乘客与单位](ejection.md#弹射单位)。

### 启动持续单位指令

用于执行类似定点区域持续索敌轰炸的指令。
```ini
[主动技能 ID]
Action=StartUnitOrder
; 启动 ActSp 注册的持续单位指令。
; 需要 Trigger=Active。

Action.Order=(指令 ID)
; 指定已注册的单位指令。
; 必填。
```

### 取消持续单位指令

```ini
[被动 ID 或结果节 ID]
Action=CancelUnitOrder
; 取消目标单位当前的持续单位指令。

Action.Order=(指令 ID)
; 只取消指定 ID 的指令。
; 默认值：不限制指令 ID。
```

指令注册、区域打击与自动进驻的配置见[特殊行为 → 持续单位指令](../../actsp/orders.md)。
