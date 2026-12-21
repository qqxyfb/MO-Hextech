# 炮塔朝向与射界

[返回目录](../index.md)

在带有 `Turret=yes` 的载具或建筑类型节中设置。载具以当前车头为正前方，建筑默认以地图北方为正前方。启用 `Placement.RotateTurret=yes` 后，建筑以放置时选择的方向为正前方，射界和空闲朝向随之旋转。

```ini
[载具或建筑 ID]
Turret.DefaultAngle=(整数角度)
; 空闲时的朝向，也是射界中心。从正前方顺时针计算。
; 默认值：0；范围：0–360，360 与 0 相同。

Turret.Angle=(左界,右界)
; 从射界中心向左、向右各能转动的角度，含边界。每项范围：0–180。
; 省略时可以自由旋转。0,0 锁定默认朝向；180,180 为全周。

Turret.Action=(CLEAR、BLOCK 或 TURN)
; CLEAR：清除死区目标，炮塔回正，自动索敌跳过死区。默认值。
; BLOCK：保留目标，炮塔在边界等待目标重新进入射界。
; TURN：保留目标，停车时尝试转动车身，让目标进入射界。建筑按 BLOCK 处理。
```

右侧固定炮示例。停车时向正前方下达攻击指令，车身会向左转，用右侧炮对准目标。

```ini
[MTNK]
Turret=yes
Turret.DefaultAngle=90
Turret.Angle=0,0
Turret.Action=TURN
```
