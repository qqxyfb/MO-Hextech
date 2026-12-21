# 科研结果

[返回目录](../index.md)

科研结果可以直接写在科研项目节中，也可以写在 `Effects` 指向的独立结果节中。以下每张参数表对应一种 `Effect`；结果节必须明确填写 `Effect`。

## 授予被动

```ini
[科研项目 ID 或结果节 ID]
Effect=GrantPassive
; 向符合条件的现有及后续己方单位授予被动。
; 单位实际持有的科研被动随存档恢复。被动消耗后，再次获得同一科研可重新授予。

Passive=(一个或多个已注册的被动 ID)
; 必填，用英文逗号分隔，例如 Passive=FieldRepair,ArmorBoost。
; 所列被动共用 TargetTypes；同一 ID 在列表中只授予一次。

TargetTypes=(类型 ID 或分类列表)
; 可填具体类型、*、@Infantry、@Vehicle、@GroundVehicle、@Aircraft、@Building。
; 必填；允许混合填写。

ExcludeSpawned=(布尔值)
; 排除 Spawned=yes 的子机类型，即使 TargetTypes 明确指定其 ID。
; 默认值：yes。
```

`@GroundVehicle` 包含符合地面载具条件的矿车、运输车和基地车；不包含舰船及按配置归类为空中单位的载具。

这里的具体类型 ID 不会因为规则中不存在而自动使项目失效；不存在的类型不会匹配到受益单位。被动 ID 无效、目标列表为空或使用未知分类则会使结果无效。

## 获得资金

```ini
[科研项目 ID 或结果节 ID]
Effect=GiveCredits
; 一次性向获得科研的玩家发放资金。

Credits=(正整数)
; 指定资金数量。
; 默认值：0；有效奖励需要正数。
```

## 获得一次性超级武器

```ini
[科研项目 ID 或结果节 ID]
Effect=GrantSuperWeapon
; 向获得科研的玩家发放一次已就绪的超级武器，发射后收回。

SuperWeapon=NukeSpecial
; 必填，填写 [SuperWeaponTypes] 注册的超武 ID。此例为核弹。
```

玩家已有同名超武时，单效果项目暂不可选；组合奖励跳过该项，继续发放其他可用结果。未使用的奖励随游戏存档保留。

## 解锁建造

```ini
[科研项目 ID 或结果节 ID]
Effect=UnlockTech
; 授予已有单位或建筑类型的生产许可。

Technology=(类型 ID 列表)
; 指定要解锁的单位或建筑；多个 ID 用英文逗号分隔，重复 ID 只解锁一次。
; 必填；任一 ID 未注册时，该结果无效。
; 已有部分许可时仍可研究，一次解锁其余类型。
```

## 免费科研选择

```ini
[科研项目 ID 或结果节 ID]
Effect=GrantFreeResearch
; 向玩家提供一次免费选择科研的机会。

Reward.ResearchOptions=(科研项目 ID 列表)
; 限制候选项目范围。
; 默认值：省略时从已注册项目中筛选。

Reward.Rarity=(Any、Common、Rare、Epic 或 Insane)
; 限制候选项目的稀有度。
; 默认值：Any，不限制。

Reward.Count=(整数)
; 指定发放的免费科研选择次数。
; 默认值：1；此结果仅接受 1。
```

## 获得随机科研

```ini
[科研项目 ID 或结果节 ID]
Effect=GrantRandomResearch
; 立即随机获得科研项目。

Reward.Rarity=(Any、Common、Rare、Epic 或 Insane)
; 限制随机奖励的稀有度。
; 默认值：Any，不限制。

Reward.Count=(整数)
; 直接抽取的次数。
; 默认值：1；范围：1–256。
```

随机奖励链会排除本链中已经获得的项目，避免循环反复触发。指定稀有度没有合格项目时不会回退到其他稀有度。

## 替换生产

```ini
[科研项目 ID 或结果节 ID]
Effect=ReplaceProduction
; 将获得者生产列表中的一种类型替换为另一种类型。

FromType=(类型 ID 或 $Production(原始类型 ID))
; 填类型 ID 可作固定替换；填 $Production(NALASR) 可替换该玩家当前的哨戒炮型号。
; 必填。

ToType=(类型 ID)
; 新类型。
; 必填；必须与原类型同类别；建筑还要求 BuildCat 相同。
```

连续升级时，各级使用同一个原始 ID，分别指定自己的 `ToType`。最后生效的升级决定当前生产型号；移除该级后恢复仍然生效的上一级。读档保留升级顺序。场上已有单位保持原型号，建筑生产替换允许不同占地。

## 步兵转换

```ini
[科研项目 ID 或结果节 ID]
Effect=ConvertInfantry
; 转换获得者当前符合条件的步兵。

FromType=(步兵类型 ID)
; 原步兵类型。
; 必填。

ToType=(步兵类型 ID)
; 目标步兵类型。
; 必填。
```

Walk 步兵可与 Jumpjet 飞行兵或 Teleport 超时空步兵双向转换。科研只转换已在桥外可通行地面停稳的步兵，飞行中或传送显形中的单位会跳过。

## 载具转换

```ini
[科研项目 ID 或结果节 ID]
Effect=ConvertVehicle
; 转换获得者当前符合条件的载具。

FromType=(载具类型 ID)
; 原载具类型。
; 必填。

ToType=(载具类型 ID)
; 目标载具类型。
; 必填。
```

Drive 和可降落的 Jumpjet 非海军载具可以相互转换，支持 Phobos B48。载具须静止在可通行的地面上，桥上无法转换。Drive 与 Hover、Hover 与 Ship 也可双向转换，要求目标型号可通行当前格，且两端均非水下型号。

## 建筑转换

获得科研时，将该玩家场上符合条件的原型号建筑原地转换为目标型号。单效果项目要求场上至少有一座可转换的己方建筑。

```ini
[科研项目 ID 或结果节 ID]
Effect=ConvertBuilding
; 原地转换获得者的指定建筑。

FromType=(原建筑 ID)
; 指定需要转换的建筑类型。
; 必填。

ToType=(目标建筑 ID)
; 指定转换后的建筑类型。
; 必填；两种建筑的实际占地和地基前沿须一致。
```

转换保留建筑位置、生命比例和被动。建造或变卖中、有驻军、装有升级组件或正在生产等情况会跳过。侧栏型号可另配 `ReplaceProduction`。

## 修改指定类型价格

```ini
[科研项目 ID 或结果节 ID]
Effect=ModifyTypeCost
; 修改获得者生产指定类型时的价格。

TargetTypes=(类型 ID 列表)
; 指定受影响的具体单位或建筑类型。
; 必填；不支持分类选择器。

CostModifier=(非零有符号整数或百分比)
; 增加或减少固定金额，或调整价格百分比。
; 必填。
```

这里列出的具体类型 ID 必须都已在游戏规则中注册；存在未注册类型时，此结果无效。

## 修改分类价格

```ini
[科研项目 ID 或结果节 ID]
Effect=ModifyCategoryCost
; 修改获得者生产某个侧栏分类的价格。

Category=(Building、Defense、Infantry 或 Vehicle)
; 分别代表普通建筑、防御建筑、步兵和载具分类。
; 必填；Vehicle 包含舰船与飞机。

CostModifier=(非零有符号百分比)
; 增加或减少该分类的价格百分比。
; 必填。
```

生产订单开始时锁定价格，取消时退还实际支付金额。多个科研百分比调整相加，固定金额调整随后计算。

## 修改建造上限

```ini
[科研项目 ID 或结果节 ID]
Effect=ModifyBuildLimit
TargetTypes=GATECH
; 必填，填写一个或多个生产类型 ID。
BuildLimitModifier=+1
; 必填，非零整数。正数增加名额，负数减少名额。
```

仅影响获得科研的玩家。各项修正相加，可重复获得的基础科研每次都叠加。原生正上限按当前拥有量计算，负上限按累计生产量计算；例如原上限为 -1，增加 1 个名额后为 -2。名额最低为 0，原本无限的类型继续无限。降低上限时保留现有单位。

## 对现有单位执行动作

获得科研时，对当前地图上符合条件的己方单位执行指定动作。可限制每次选取的单位数量。

```ini
[科研项目 ID 或科研结果节 ID]
Effect=ExecuteActions
; 对符合条件的现有己方单位执行动作列表。

TargetTypes=(单位或建筑类型 ID、科研分类列表)
; 指定接收动作的类型；支持 *、@Infantry、@Vehicle、@GroundVehicle、@Aircraft、@Building。
; 必填；多个类型或分类用英文逗号分隔。

MaxTargets=(非负整数)
; 每次获得科研时，最多对多少个匹配单位执行动作列表。默认 0，表示全部。
; 按单位实例 ID 从小到大选取，每个单位占用一个名额。

Actions=(动作节 ID 列表)
; 每个选中的单位分别按顺序执行动作列表。
; 必填；多个动作节用英文逗号分隔。
```

例如，最多让两座匹配的兵营各生成一辆车并晋升新车：

```ini
[后勤补给]
Effect=ExecuteActions
TargetTypes=GAPILE,GAPILE6
MaxTargets=2
Actions=发放油井车,晋升新车

[发放油井车]
Action=SpawnUnit
Action.UnitType=DBC_CAOILDX

[晋升新车]
Action=Promote
Action.Target=Spawned
Action.Levels=1
```

获得科研时自动选取当前在地图上的己方目标；本轮新生成的单位不会再加入目标名单。`Self` 和 `Target` 均指当前匹配单位，`Spawned` 指这一个单位的动作列表刚生成的单位。允许用 `Action=RunScript` 调用 Lua，`ctx.self` 指当前匹配单位。

普通科研在购买结算后执行动作；只有这一项结果且没有匹配单位时无法购买。以后新建单位或读档不会补发，再次获得该科研会重新选取。同步伤害拦截、开火前替换武器、`Delay` 和等待降落的变形不适用于此入口。

## 变体继承科研目标

```ini
[变体类型 ID]
Starfall.ResearchAs=(基础类型 ID)
; 使以基础类型为目标的 GrantPassive、ModifyTypeCost、ModifyBuildLimit 和 ExecuteActions 也作用于此变体。
; 只接受一个直接基础类型 ID。
```

只针对变体的效果仍只影响变体。同一结果同时列出基础类型和变体时只应用一次，价格按各类型自身的基础价格计算。

## 结果执行规则

普通购买时，暂时无法生效的结果会跳过；至少有一个结果成功才会扣除点数并记录科研。已经执行的结果不会因后续结果失败而回滚，跳过的一次性结果也不会在之后补发。
