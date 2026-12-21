# 跳跃喷气载具的固定翼飞行

[返回目录](../index.md)

让 Jumpjet 载具到达移动目的地后在附近盘旋。攻击时，载具从目标两侧往返掠过，使用原有武器开火。停止攻击后改在当前位置附近盘旋。

```ini
[载具 ID]
Jumpjet.FixedWing=(yes/no)
; 启用固定翼飞行。默认值：no。仅用于 Jumpjet 载具。
```

```ini
[ZEP]
Jumpjet.FixedWing=yes
Speed=14
JumpjetSpeed=35
JumpjetTurnRate=3
```

飞行高度、速度、转弯速度沿用该载具的 Jumpjet 配置。巡航越快、转向越慢，盘旋半径越大。样例用 Phobos 的 `JumpjetTilt` 显示前倾与侧倾。
