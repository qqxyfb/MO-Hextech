# 技能槽位与快捷键

[返回目录](../index.md) · [目标选择与释放方式](targeting.md)

技能栏每页最多显示 6 个技能。左上角显示当前页的快捷键，多个选中单位持有同一技能时，右上角显示持有者数量。

```ini
[主动技能 ID]
Active.Slot=(整数)
; 0 自动排列，1–6 优先占用对应槽位。
; 默认值：0。
```

先安排指定槽位的技能，再用自动排列的技能填空。同一槽位由先注册的技能占用，其余技能向后找空位，页尾无空位时从前补空，满页后翻页。冷却中或条件不满足的技能保留位置。

```ini
[EmergencyRepair]
Trigger=Active
Active.Name=紧急维修
Active.Slot=1
Active.Target=None
Action=Heal
Action.Amount=50
```

玩家在游戏目录的 `keyboardmd.ini` 中修改以下默认值。与[直接操控](../actsp/direct-control.md)共用同一个 `[Starfall]` 段。

```ini
[Starfall]
ActiveSkill.Slot1=Q
ActiveSkill.Slot2=E
ActiveSkill.Slot3=R
ActiveSkill.Slot4=T
ActiveSkill.Slot5=G
ActiveSkill.Slot6=V
ActiveSkill.NextPage=Tab

ActiveSkill.QuickCast=no
; yes 按键时直接使用鼠标所指的单位、位置、区域或方向。
; no 按键后左键确认，右键、Esc 或再按同一键取消。无目标技能立即释放。

ActiveSkill.Priority=yes
; yes 当前页有对应技能时优先响应，空槽位保留原版快捷键。
; no 仅在直接操控期间启用技能快捷键。
```

可用单键 `A–Z`、`0–9`、`F1–F12`、`Tab`、`Up`、`Down`、`Left`、`Right`、`Space`、`Shift`、`Ctrl`、`Alt`。填 `None` 可取消该键。直接操控期间，冲突的操控键优先。仅多页时占用翻页键。

快捷键沿用 `Active.CastMode` 和技能的目标限制。快速施法时，鼠标位于界面上或目标无效时不释放。点击技能按钮仍按普通方式施法。聊天和科研面板打开时暂停技能快捷键。
