# 单位直接操控

[返回目录](../index.md) · [挂载子单位](../passives/actions/attachments.md)

单选可操控的步兵或载具后，默认按 F 切换操控，Esc 退出手动操控。按 WASD 向屏幕四个方向移动，按住两个方向键可斜向移动。支持 Drive、Walk、Mech 移动方式。

玩家在游戏目录的 `keyboardmd.ini` 中设置个人键位，保留原有的 `[Hotkey]`。以下为默认值。

```ini
[Starfall]
DirectControl.Toggle=F
DirectControl.Up=W
DirectControl.Down=S
DirectControl.Left=A
DirectControl.Right=D
DirectControl.Fire=MouseLeft
```

支持单个按键 `A–Z`、`0–9`、`F1–F12`、`Tab`、`Up`、`Down`、`Left`、`Right`、`Space`、`Shift`、`Ctrl`、`Alt`、`MouseLeft`、`MouseRight`、`MouseMiddle`，不区分大小写。允许与原版快捷键重复。流火内部冲突或无效的键位恢复默认值。个人键位不写入存档，修改后重新启动游戏生效。

以下参数写在 `rulesmd.ini` 或地图中。

```ini
[General]
DirectControl.CameraFollow=(布尔值)
; 操控时镜头跟随单位。默认值：yes。

[载具或步兵 ID]
SelectionLock=(布尔值)
; 登场时强制单选己方该单位。与 DirectControl 同时开启时自动操控，不能手动退出。
; 多个单位符合条件时保留当前锁定，失效后重新选取。默认值：no。

SelectionLock.CameraFollow=(布尔值)
; 锁定时即使未开启操控或关闭了全局跟随，也让镜头跟随。默认值：no。

DirectControl=(布尔值)
; 允许直接操控。默认值：no。

DirectControl.MouseAim=(布尔值)
; 指向敌人或地面并按开火键。炮塔对准按下时的目标后开火一次，按住时后续射击跟随鼠标。
; 单击最多等待转向 90 帧，不等待装填。
; 范围外不追击。无炮塔单位停下后转身瞄准。默认值：no。

DirectControl.AutoFire=(布尔值)
; 开启鼠标瞄准时，指向可攻击的敌人即可自动开火。默认值：no。
```

单车挑战示例。灰熊坦克登场后自动锁定，按住开火键射击。

```ini
[MTNK]
SelectionLock=yes
DirectControl=yes
DirectControl.MouseAim=yes
```
