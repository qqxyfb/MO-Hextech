# 触发时机

[返回目录](../../index.md)

每项被动选择一种 `Trigger`。以在指定的时机做出响应行为。
以下各项是可选值，不可同时填写。

```ini
[被动 ID]
Trigger=OnPassiveGained
; 单位首次获得被动时，已拥有后重复获得不触发。
; 通常用于即刻生效的效果。在地图上的单位立刻生效，载具和建筑内部的单位会在放出后才生效。

Trigger=OnKill
; 持有者击杀目标时；事件对方是被击杀者，记录伤害为 0。

Trigger=OnDeath
; 持有者死亡时触发一次；事件对方是击杀者，可能不存在。

Trigger=OnMoveOrder
; 持有者收到移动指令时触发一次。Event.Distance 为下令时到指令目的格的水平距离。

Trigger=OnAttackOrder
; 持有者收到攻击指令时触发一次。攻击单位时 Target 为该单位；强制攻击地面时只记录点选格。

Trigger=OnFire
; 标准武器实际发射时；连发的每一发分别判定。

Trigger=OnDeploy
; 支持的部署姿态完成、车辆展开为建筑或部署开火完成时。

Trigger=OnPromote
; 观察到持有者等级上升时。

Trigger=OnPromoteVeteran
; 晋升至老兵时。

Trigger=OnPromoteElite
; 晋升至精英时。

Trigger=OnEnter
; 单位完成登车、驻军、进入坦克碉堡或被反应炉收容时。Self 为进入者，Target 为接收它的载具或建筑。

Trigger=OnUnitEntered
; 载具或建筑接收一个单位时。Self 为载具或建筑，Target 为刚进入的单位。每个单位单独判定，先结算进入者的 OnEnter。

Trigger=OnBuildingCaptured
; 工程师成功占领建筑时。Self 为占领后的建筑，Target 为工程师；所属关系按占领后判定。

Trigger=OnBuildingInfiltrated
; 间谍成功渗透建筑时。Self 为被渗透的建筑，Target 为渗透者。

Trigger=OnUnitRecycled
; 回收站成功回收一个步兵或载具时。Self 为回收站，Target 为被回收单位。
; 单位消失后仍可读取 Target.Cost 和记录的单位类型；需要存活目标的结果无法再作用于它。

Trigger=OnPassengerEntered
; 乘客进入持有者的乘客列表时，Self 为运输单位，Target 为刚进入的乘客。

Trigger=OnPassengerConsumed
; 持有者的直接乘客被流火结果消耗时。

Trigger=OnBuildingUpgrade
; 原版建筑升级成功安装时；被动需绑定在升级类型上，持有者为宿主建筑。

Trigger=OnBuilt
; 工厂生产的独立建筑成功放置时，在建造动画结束之前。
```

`OnBuilt` 不由预放置、占领、变形、`SpawnBuilding` 或读档触发。已是老兵或精英的单位出生及读档不算晋升；被动来源重叠、续期或读档不算重新获得。

## 开火前替换武器

```ini
[被动 ID]
Trigger=OnBeforeFire
; 在标准射击的第一发之前选择本轮使用的武器，仅支持 ReplaceWeapon。
```

可直接填写一个 `ReplaceWeapon`，也可用 [随机结果](../actions/random.md) 按权重选择。随机列表中的每一项都须为 `ReplaceWeapon`，并指定 `Action.Weapon`。每轮只抽一次，后续连发沿用同一把武器。抽中的武器无法攻击当前目标时，本轮使用原武器。

`RandomActions.Count` 只接受 `1`。触发计数、概率、冷却、触发上限和最小伤害需使用默认值。`Actions`、`TriggerAnim`、`TriggerSound` 和 `TriggerEVA` 不适用于此触发时机。

![百变武器：多功能步兵车在开火前随机替换武器](../media/ifv-random-weapon.webp)
[查看示例代码](../../../../examples/Passive&Active/example_rules_1.ini#FV,SFDemo_IFVRandomWeapon,sfdemo_ifvmachinegun,sfdemo_ifvmissile,sfdemo_ifvlaser,sfdemo_ifvbolt)

## 伤害触发

伤害触发区分造成伤害和受到伤害，也区分扣血前的同步拦截与实际损血后的事件。

```ini
[被动 ID]
Trigger=OnBeforeDealDamage
; 持有者造成正生命损失前同步判定；事件对方是受害者。

Trigger=OnDealDamage
; 持有者造成实际生命损失时；事件对方是受害者。

Trigger=OnBeforeTakeDamage
; 持有者受到正生命损失前同步判定；事件对方是攻击者，可能不存在。

Trigger=OnTakeDamage
; 持有者实际损失生命时；事件对方是攻击者，可能不存在。
```

伤害拦截按攻击方 `OnBeforeDealDamage`、受害方 `OnBeforeTakeDamage`、扣血、实际损血事件的顺序执行。拦截阶段只允许 `SetDamage`、`BlockDamage` 和使用拦截接口的 `RunScript`；不能通过延迟事件修改已经发生的伤害。

![临时护盾：超时空采矿车抵挡一次伤害](../media/temporary-shield.webp)
[查看示例代码](../../../../examples/Passive&Active/example_rules_1.ini#Animations,CMIN,SFDemo_MirageShield)

护盾动画使用示例目录下的 `hxshield.shp` 和 `hxshblk.shp`，并需要加载[美术配置](../../../../examples/Passive&Active/example_art_1.ini)。

## 自定义信号

```ini
[被动 ID]
Trigger=OnSignal
; 收到匹配的自定义信号时触发。
```

接收其他单位发送的信号，详见[自定义信号](signals.md)。

## 定时触发

```ini
[被动 ID]
Trigger=OnInterval
; 持有者满足条件且在地图上，每经过指定帧数时。

Interval=(正整数帧)
; OnInterval 的触发间隔。
; 仅用于 OnInterval，必填。
```

持有者符合条件且在地图上时，按 `Interval` 指定的帧数定时触发。

单位被超时空射线凝滞时暂停计时和触发；解除后从剩余时间继续，不会补发凝滞期间的触发。

![定时产钱：奴隶定时为所有者增加资金](../media/interval-credits.webp)
[查看示例代码](../../../../examples/Passive&Active/example_rules_1.ini#SLAV,SFDemo_ProductTimer)

## 持续状态

```ini
[被动 ID]
Trigger=WhileState
; 持续检查状态并应用 Modifier.*，不执行一次性结果列表。
```

条件成立期间持续生效，详见[持续性结果](../continuous/index.md)。

## 主动技能

```ini
[被动 ID]
Trigger=Active
; 玩家操作激活主动技能时触发。
```

由玩家操作释放，详见[主动技能注册与授予](../../active/registration.md)。

