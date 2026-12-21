# 挂载子单位

[返回目录](../../index.md) · [一次性结果](index.md)

`AttachUnit` 在地图上的步兵、载具、飞机或建筑上挂载一个子单位。可以按类型新建，也可以指定现有单位。子单位不能继续挂载子单位。

```ini
[挂载结果节 ID]
Action=AttachUnit
; 挂载一个新建或现有的子单位。

Action.UnitType=(步兵或载具类型 ID、Self、Target 或 $Registered.TypeID)
; Target 取事件记录的目标型号，再新建一个该型号的子单位。
; 缺少目标型号或目标型号不是步兵或载具时跳过挂载。与 Action.Child 二选一。

Action.Child=(Self、Target、Attacker、Victim 或 Sender)
; 挂载一个现有的同所属方步兵或载具。Sender 仅用于 OnSignal。

Action.Target=(目标名称)
; 作为母体的单位或建筑；默认值：Self。

Action.Slot=(槽位名或 Auto)
; Auto 占用母体 AttachSlots 中第一个空槽；指定名称则保留该槽位。
; 默认值：不占用命名槽位；与 Action.Node 互斥。

Action.Node=(节点名)
; 占用母体的指定节点；与 Action.Slot 互斥。

Action.Anchor=(Body 或 Turret)
; 自由位置相对母体本体或炮塔；默认值：Body。

Action.FLH=(前,左,高整数偏移)
; 相对锚点的偏移，命名节点时叠加到节点偏移上。
; 默认值：0,0,0；分量范围：-8192–8192；横向一格为 256 leptons。

Action.TransportFire=(FollowTransport 或 Disabled)
; 母体在开放式运输工具中时是否允许挂载单位开火。
; 启用 OpenTopped.Nested 后，FollowTransport 跟随最外层敞篷载具索敌、开火及接收指令。
; 默认值：FollowTransport。

Action.FollowMouseAim=(布尔值)
; 母体开启鼠标瞄准并处于操控时，子单位跟随同一瞄准点和开火输入。
; 各自计算射界、射程和装填时间。默认值：no，保持独立索敌。

Action.ShareExperience=(布尔值)
; yes 时子单位的击杀经验只计入母体，可升级的子单位同步母体的经验和等级。
; Trainable=no 的子单位仍可贡献经验，自身不晋升。解除挂载后各自独立。
; 默认值：no。

Action.ExcludeParentPassives=(被动 ID 列表)
; 指定不从母体继承的普通状态被动；默认值：空。

[母体类型 ID]
AttachSlots=(槽位名列表)
; 定义 Auto 安装时依次使用的命名槽位。

AttachNode.节点名.FLH=(前,左,高整数偏移)
; 设置命名节点相对母体的偏移。

AttachNode.节点名.Anchor=(Body 或 Turret)
; 设置命名节点相对本体或炮塔。
```

子单位的位置随母体上的挂载点移动，所属方与母体一致，并保留自己的原生类型被动。载具子单位的车身与锚点同向，自身炮塔仍可独立瞄准。`Action.Anchor` 和 `AttachNode.节点名.Anchor` 同时控制挂载坐标与车身朝向：Body 跟随母体本体，Turret 跟随母体炮塔；母体无炮塔时使用 Body。

挂载中的子单位不阻挡载具和步兵通行，也不能单独成为攻击目标。敌人受到子单位攻击时，按原版条件反击母体。母体在开放式运输载具内时，反击目标为外层载具。解除挂载后，子单位恢复原有的目标判定。

母体强制攻击地面时，子单位按自身武器射程攻击指定格。母体下达停止指令会打断当前攻击；普通移动指令会打断旧攻击，行进中可以按原生威胁判断重新索敌。子单位不会主动选择零威胁建筑，但可以执行对该建筑的明确攻击指令。母体在开放式运输载具内时，子单位跟随运输载具的指令。母体销毁时子单位移除；子单位销毁后槽位释放。同占地建筑变形保留挂载单位及偏移。

狂风坦克首次获得被动时，会在车体后部上方挂载一名尤里新兵。新兵的挂载位置随车体移动和转向。

![车体挂载尤里新兵：狂风坦克携带挂载子单位](../media/lasher-mount-initiate.webp)
[查看示例代码](../../../../examples/Passive&Active/example_rules_1.ini#LTNK,SFDemo_LasherMountInitiate)

## 乘客登车后挂载

战斗要塞需要先能搭载灰熊坦克。第一个登车的灰熊占用 TankBay，保留血量、经验和被动，同时腾出原来的乘客空间。槽位已满时，新登车的灰熊留在车内。

```ini
[Starfall.PassiveTypes]
0=BoardTank

[BFRT]
Starfall.Passives=BoardTank
AttachSlots=TankBay
AttachNode.TankBay.FLH=0,0,160

[BoardTank]
Trigger=OnPassengerEntered
Filter.TargetTypes=MTNK
Action=AttachUnit
Action.Child=Target
Action.Slot=Auto
```

`Action.Child` 也可以指定地图上的地面单位。带有乘客或挂载子单位的目标无法安装。

## 卸下挂载单位

```ini
[卸下结果节 ID]
Action=DetachUnit
Action.Target=Self
; 指定母体，默认 Self。

Action.Slot=TankBay
; 可选，指定实际槽位名。
Action.UnitType=MTNK
; 可选，只卸下指定类型。
Action.Count=1
; 正整数或 All，默认 1，按安装时间从新到旧选择。
```

原单位在母体周围三格内寻找可通行的空格落地并待命。母体在运输中或找不到落点时，子单位保留在槽位上。一个都未卸下时，停止当前有序结果列表。

## 移除挂载单位

```ini
[移除结果节 ID]
Action=RemoveAttachedUnit
; 静默移除目标母体上的挂载单位，不触发死亡或击杀事件，并立即释放槽位。

Action.Target=(目标名称)
; 作为母体的单位或建筑；默认值：Self。

Action.Slot=(实际槽位名)
; 只移除指定槽位中的单位；省略时不限制，Auto 不用于移除。

Action.UnitType=(步兵或载具类型 ID、Self、Target 或 $Registered.TypeID)
; 只移除指定类型的单位；省略时不限制。

Action.Count=(正整数或 All)
; 最多移除的数量；All 移除所有匹配单位。
; 默认值：1；按安装时间从新到旧移除。
```

没有匹配项时结果失败，并停止当前有序 `Actions` 或 Lua `ctx:actions` 列表；此前已执行的结果不会回滚。
