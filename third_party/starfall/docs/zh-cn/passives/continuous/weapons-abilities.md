# 武器与特殊能力

[返回目录](../../index.md)

这些持续效果控制武器槽、多重射击、瘫痪、隐形等战斗能力。

以下参数用于 `Trigger=WhileState` 的被动；未填写的默认不产生效果。

```ini
[被动 ID]
Modifier.MultiShot=(非负整数、公式或布尔值)
; 每次射击额外选择的不同目标数量；yes 等同于 $(This.Stack)。
; 按本次开火的武器和弹头筛选。普通攻击只选敌人，治疗和维修只选受损的己方或盟友单位。
; 仅对友军生效的增益可选择满血单位。射击者和主目标不参与额外选取。
; 也可写 MultiShot；两个别名只能选一个。

Modifier.MultiShot.PreferSameLayer=(布尔值)
; 多重射击优先选择与主目标同为空中或地面的目标。
; 默认值：no；也可写 MultiShot.PreferSameLayer。

Modifier.RandomShot.Damage=(0%–1000%)
Modifier.RandomShot.ProjectileScale=(0%–1000%)
Modifier.RandomShot.Rearm=(0%–1000%)
; 原生武器每成功发射一颗弹体，共用同一个随机值。
; 本发伤害、弹体倍率和到下一发的装填间隔，分别增加 0% 至指定上限。
; 多个被动同时生效时，每项取最高上限。默认值为 0%。

Modifier.DisablePrimary=(布尔值)
; 禁用标准主武器槽。

Modifier.DisableSecondary=(布尔值)
; 禁用标准副武器槽。

Modifier.PrimaryWeapon=(武器 ID)
; 替换标准主武器槽；禁用优先于替换。

Modifier.SecondaryWeapon=(武器 ID)
; 替换标准副武器槽；禁用优先于替换。

Modifier.TimeStasis=(布尔值)
; 暂停单位行动，保持当前姿态和飞行高度，显示超时空凝滞的半透明效果。
; 建筑暂停供电、耗电、生产、物流和科研点产出，仍满足科技前提。
; 同一超武没有其他可用建筑提供时暂停充能，解除后继续计时。
; 默认值：no。

Modifier.TimeStasis.Immune=(布尔值)
; 凝滞期间免疫伤害，无法被选中或指定为目标。设为 no 时仍暂停行动。
; 默认值：yes；仅在 Modifier.TimeStasis=yes 时有效。

Modifier.EMP=(布尔值)
; 施加流火管理的瘫痪效果；空中单位可能坠毁。

Modifier.Taunt.Target=Source
; 强制攻击授予此被动的单位。

Modifier.Taunt.Priority=(非负整数)
; 多个有效嘲讽来源的优先级，数值越高优先级越高。
; 默认值：0；相同时保留当前目标。

Modifier.Berserk=(布尔值)
; 为非建筑单位启用狂暴行为，可能攻击友军。

Modifier.Mirage=(布尔值)
; 为载具启用静止伪装行为。

Modifier.Cloakable=(布尔值)
; 状态生效时赋予原版隐形能力，仍遵循原版隐形规则。
; 默认值：no。

Modifier.Immune=(布尔值)
; 赋予原版式普通生命伤害免疫。

Modifier.ImmuneToMindControl=(布尔值)
; 阻止支持的新增心灵控制，不解除已有控制。
```
