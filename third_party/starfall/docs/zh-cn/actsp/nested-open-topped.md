# 嵌套载具开火

[返回目录](../index.md)

开启后，若每层载具都设置了 `OpenTopped=yes`，内层乘客也能从最外层载具所在位置自动索敌、开火。

```ini
[CombatDamage]
OpenTopped.Nested=(布尔值)
; 允许多层载具中的乘客开火。
; 默认值：no。
```

设置了 `Action.TransportFire=FollowTransport` 的挂载子单位也会从最外层载具索敌、开火，并响应其指令。卸下一层后，控制权随剩余载具层级切换。

仍需满足原有的载员尺寸、容量和车内开火限制。
