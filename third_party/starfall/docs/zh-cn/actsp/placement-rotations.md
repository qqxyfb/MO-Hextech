# 建筑放置方向

[返回目录](../index.md)

建筑生产就绪后，在地图放置预览中滚动鼠标滚轮切换方向。向上滚动选择列表中的下一个方向，向下滚动选择上一个。每个方向使用对应建筑的占地和美术，侧栏只需生产一次。

```ini
[主建筑 ID]
Placement.Rotations=(一个或三个其他建筑 ID)
; 填写已注册、与主建筑同一建造类别的普通建筑。主建筑自身是第一个方向。
; 这些变体自动视为主建筑。变体只用于旋转时，可设 TechLevel=-1。

Placement.RotateTurret=(yes/no)
; 默认 no。在 Turret=yes 的主建筑上启用，放置时用滚轮选择炮塔初始朝向。
; 默认从北开始，Turret.DefaultAngle 可指定起始角度。滚轮每格转 90°。
; 预览箭头指向射界中心。设置 Turret.Angle 后，射程按左右角度绘制为扇形。
; 建筑完工后以所选方向为正前方。变体优先使用自身的炮塔规则，未配置时沿用主建筑。
; 旋转变体省略 ROT 时沿用主建筑炮塔的转速。显式填写 ROT=0 时瞬间转向。
; 可单独使用。与 Placement.Rotations 合用时，每转一格同时切换一个建筑变体。

```

```ini
[GAGATE_A]
Placement.Rotations=GAGATE_B
BuildLimit=1
```

示例中，两种朝向共用一个名额，竖闸门也能满足 `Prerequisite=GAGATE_A`。方向变体自动归属于主建筑；独立变体可用 [类型归属](counts-as.md)配置。

```ini
[GTGCAN]
Placement.RotateTurret=yes
Turret.DefaultAngle=30
Turret.Angle=30,60
```

示例中，巨炮放置时指向北偏东 30°，允许向左转 30°、向右转 60°。滚轮向上一格后，炮口和整个 90° 扇形同步顺时针旋转。配置 `0,0` 时预览为一条射线，全周射界保留圆形。

[原版闸门测试地图](../../../tests/maps/Starfall_GateRotation.map)
