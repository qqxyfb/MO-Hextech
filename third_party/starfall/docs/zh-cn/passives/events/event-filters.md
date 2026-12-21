# 事件条件

[返回目录](../../index.md)

事件条件用于筛选事件对方，并控制触发门槛、概率、次数和冷却。

```ini
[被动 ID]
Filter.TargetHouse=(所属关系列表)
; 筛选事件对方：All、Self、Allies、Enemies、Neutral、None。
; 默认值：All；Self 为同一玩家，Allies 为其他盟友。

Filter.TargetKind=(单位类别列表)
; 筛选事件对方：All、Infantry、Vehicle、Aircraft、Building、Other、None。
; 默认值：All

Filter.TargetTypes=(单位类型 ID 列表)
; 英文逗号分隔，例如 MTNK,HTNK。事件对方匹配其中任一 ID 即可。
; 省略时不限类型。填写后，没有单位对方的事件不计数。
; 与 Filter.TargetHouse、Filter.TargetKind 同时生效。

Filter.EntryKind=(进入方式列表)
; 用于 OnEnter、OnUnitEntered。可选 Transport（登车）、Garrison（步兵驻军）、TankBunker（坦克入堡）、Absorb（反应炉收容）。
; 英文逗号分隔，省略时四种方式均可触发。Absorb 包括 InfantryAbsorb 收容步兵和 UnitAbsorb 收容载具。

Condition.Count=(正整数)
; 每个单位分别累计合格事件，达到次数后重置并判定概率。
; 默认值：1

Chance=(0 至 100 的整数百分比)
; 达到计数后的触发概率，可省略 %。
; 默认值：100%

Cooldown=(非负整数帧)
; 结果执行成功后的冷却时间。
; 默认值：0

MaxTriggers=(非负整数)
; 成功触发次数上限；0 表示不限。
; 默认值：0

RemoveOnMaxTriggers=(yes/no)
; 达到 MaxTriggers 后，从持有者身上移除本被动。已排入延时的后续结果继续执行。重新获得时从 0 次开始。
; 默认值：no。MaxTriggers=0 时无效；父被动持续提供的关联被动受移除保护。

Condition.Formula=(公式)
; 公式结果非零时条件成立。例如 $(Event.Damage >= 20) 表示单次伤害至少 20 点。
; 造成或受到伤害前取当前待扣生命值，造成或受到伤害后取实际损血。
; 默认值：无
```

筛选和条件须同时成立，同一列表内的值为“或”。冷却期间不累计次数；概率失败或结果组完全无效不会开始冷却。`None` 可匹配不存在的事件对方或所属方。
