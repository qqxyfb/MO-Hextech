# 对空碎片武器

[返回目录](../index.md)

开启对空碎片搜索后，带有 `ShrapnelWeapon` 的抛射体命中空中单位时，如果碎片武器的抛射体设置了 `AA=yes`，碎片会按距离从近到远选择其他空中单位。搜索以爆点为中心，按碎片武器的 `Range` 计算三维距离。每个目标最多分到一发，数量受原有 `ShrapnelCount` 限制。附近没有合格空中目标时不发射剩余碎片。

```ini
[CombatDamage]
Shrapnel.TargetAir=(布尔值)
; 全局启用对空碎片搜索。
; 默认值：no，沿用原有选敌。
```

碎片武器及主抛射体仍需按原版配置。例如：

```ini
[主抛射体]
AA=yes
ShrapnelWeapon=AAFragment
ShrapnelCount=2

[AAFragment]
Projectile=AAHeatSeeker2
Range=4
; AAHeatSeeker2 是游戏已有的防空弹道，其余武器参数照常配置
```

默认排除友军。若主抛射体启用 Phobos 的 `Shrapnel.UseWeaponTargeting=yes`，沿用其碎片武器目标筛选；只打敌人时在碎片武器上设置 `CanTargetHouses=enemies`。命中地面目标时沿用原有碎片行为。
