# 主动技能结果

[返回目录](../index.md)

主动技能可直接执行治疗、伤害、晋升、授予被动、生成单位、显示左上角文本、引爆弹头等[一次性结果](../passives/actions/catalog.md)。一个结果写 `Action`，多个结果写 `Actions`，按列出的结果节顺序执行。至少一个结果成功才进入冷却。

```ini
[主动技能 ID]
Trigger=Active
TriggerAnim=(动画 ID)
; 成功释放时播放一次。
TriggerAnim.Target=(Self 或 Target)
; 默认 Self，在施法者身上播放。Target 取点选单位、地格、区域中心或方向终点。
; 无目标技能在施法者身上播放。
TriggerSound=(音效 ID 或 wav:文件路径)
; 成功释放时在施法者位置播放一次，默认无。

TriggerSound.Audience=(听众)
; Self 仅自己，Allies 自己和盟友，All 所有玩家。
; 默认值：沿用资源段的 Audience；资源段未设置时为 All。

TriggerEVA=(EVA 语音 ID)
; 与 TriggerSound 同时机播放，可单独使用。
; 默认值：无。

TriggerEVA.Audience=(听众)
; Self 仅自己，Allies 自己和盟友，All 所有玩家。
; 默认值：沿用资源段的 Audience；资源段未设置时为 All。

Active.InfantrySequence=(步兵动作名)
; 在施法步兵身上播放一遍指定的美术序列。需要该兵种有对应帧。
; 默认 FireUp，填 None 可关闭。

Active.VehicleAnim=(Fire 或 None)
; 播放载具自身的攻击动作。无炮塔 SHP 载具使用 FiringFrames 开火帧；
; VXL 载具使用已配置的炮塔或炮管后坐。该参数不会下达攻击指令。
; 默认 Fire，填 None 可关闭。

Active.BuildingAnim=(建筑美术中的动画槽名)
; 例如 SpecialAnim，取施法建筑在 artmd.ini 中为这个槽配置的动画，从头播放。
```

动画、音效和 EVA 语音可以与结果并用。只需播放这些表现时，可以省略 `Action` 和 `Actions`，释放后照常进入冷却。

三个施法者参数均可省略，也可以写在同一个技能里，按施法者类别选用。仅用这三个字段配置纯动作技能时，只对明确填写的类别播放。缺少对应美术的单位在纯动作技能上显示灰色按钮；若技能另有治疗等结果，仍可正常释放。


## 普通结果

在技能节配置释放方式，再为每个结果指定作用对象。施法动作可先播放，后续结果可在有序 `Actions` 中[延时执行](../passives/actions/multiple.md#延时执行)。

```ini
[主动技能 ID]
Active.Target=(None、Unit、Point、Area 或 Direction)
; 依次表示点击技能即释放、点选单位、地格、区域或方向。
; 默认值：None。

Active.Houses=(所属关系列表)
; 限制单位目标的所属方，可填 Self、Allies、Enemies、Neutral 或 All。
; 默认值：All；仅用于 Unit。

Actions=(结果节 ID 列表)
; 按列表顺序执行多个结果节。结果节可供其他技能复用。
; 与技能节中的 Action 互斥。
```

```ini
[主动技能 ID 或结果节 ID]
Action=(一次性结果名称)
; 执行一个结果，在同一节填写该结果的 Action.* 参数。
; 单个结果可直接写在技能节；使用 Actions 时，每个结果节填写一个 Action。

Action.Target=(结果目标)
; Self 作用于施法者；Unit 释放时，Target 作用于点选单位。
; 支持坐标的结果可用 VictimLocation 取选定地格、区域中心或方向终点。
; Spawned 取本次结果链最近生成的一批单位。

Action.Destination=Target
; 超时空传送可用此值将玩家指定的地格、区域中心或方向终点作为目的地。
```

区域半径用于瞄准。要影响区域内的多个单位，可使用范围弹头或 Lua。若技能只执行治疗，实际恢复生命后才开始冷却。各结果的专用参数见[一次性结果参数](../passives/actions/catalog.md)，更多目标取值见[结果目标](../passives/events/targets.md)。

## Lua 脚本结果

```ini
[主动技能 ID]
Action=RunScript
; 在释放时调用 Lua 脚本函数。

Action.Script=(Lua 文件名)
; 指定已发现的 Lua 脚本文件。
; 必填；省略 .lua 时自动补全。

Action.Function=(函数名)
; 指定脚本导出的回调函数。
; 必填。

Script.Param.参数名=(数值或文本)
; 向脚本传递自定义参数，通过 ctx.params 中的小写参数名读取。
; 可按需要配置多个不同参数名。
```

脚本通过 `ctx.self` 访问施法者；单位目标通过 `ctx.target` 访问，点目标通过 `ctx.point` 访问。区域目标提供 `ctx.area`，方向目标提供 `ctx.direction` 和终点 `ctx.point`。延迟任务若需使用原始目标数据，应将需要的数据保存到任务参数中。

## 专用指令

```ini
[主动技能 ID]
Action=JumpTo
; 支持的地面载具跳向选定地点；目标类型必须为 Point。

Action=EjectPassengers
; 从运输工具依次弹射合格步兵乘客；目标类型必须为 Point。

Action=StartUnitOrder
; 启动已注册的 ActSp 持续单位指令；目标类型必须为 Area。

Action=CancelUnitOrder
; 取消持续单位指令；目标类型必须为 None。
```

这些 `Action` 是互斥选项。`StartUnitOrder` 必须指定已注册的 `Action.Order`，`CancelUnitOrder` 可选填 `Action.Order` 限制取消的指令。跳跃和弹射的范围通过 `Active.Range` 配置；其他可用参数见[载具跳跃](../passives/actions/jump.md)和[弹射乘客与单位](../passives/actions/ejection.md)。

这四种指令直接写在技能节中。普通结果可与 `RunScript` 在同一 `Actions` 列表中使用。主动释放不提供开火或伤害拦截上下文，因而不能使用 `ReplaceWeapon`、`SetDamage`、`BlockDamage`。主动变形可用 `Action.LandFirst=yes` 等待降落，变形成功后继续执行后续结果。主动技能不接受 `RandomActions`。
