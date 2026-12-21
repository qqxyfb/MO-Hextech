# 集结点范围

[返回目录](../index.md)

限制生产建筑和守卫建筑的集结点距离。选中己方建筑时显示范围圈，越界时显示禁止指针，点击后保留原集结点。

```ini
[建筑 ID]
RallyPoint.Range=(整数格数)
; 从建筑中心到目标格中心计算水平直线距离，包含边界。
; 默认值：-1，不限制；范围：-1–724。
```

```ini
[GAPILE]
RallyPoint.Range=10
```

守卫建筑手动设置集结点成功时播放原版 EVA 语音，选中时显示通往警戒格的原版虚线。兼具生产功能的建筑显示生产集结点。

工厂修正后的实际落点也须在范围内。建筑的 `Drone.GuardCell` 和 Lua 的 `unit:setDroneGuardCell(point)` 同样受限，Lua 越界时返回 `false`。守卫的索敌半径由 `Drone.GuardRange` 单独设置。
