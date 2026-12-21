# 高级训练所

[返回目录](../index.md)

选中自己的步兵或地面载具，点击训练建筑即可排队。每座建筑一次容纳一个学员。训练结束后，单位从建筑旁出场并前往该建筑的集结点。选中建筑后可在地面设置集结点。

```ini
[建筑类型 ID]
Training.Enabled=(布尔值)
; 控制本建筑是否接受训练。
; 默认值：no。

Training.UnitTypes=(兵种 ID 或类别列表)
; @Infantry 接受全部符合入场条件的步兵，@Vehicle 接受全部符合入场条件的载具。
; 类别和具体兵种 ID 可用英文逗号混填，匹配任一项即可。
; 默认值：空，接受所有符合条件的单位。

Training.Duration=(非负整数帧)
; 指定训练时间，单位跨入建筑后开始计时。
; 默认值：90。

Training.BuildingAnim=(建筑动画槽位)
; 学员入场时播放建筑的原生动画；原版部队回收站的回收动作使用 SpecialAnim。
; 可选 None、ActiveAnim、ActiveAnimTwo、ActiveAnimThree、ActiveAnimFour、SpecialAnim、SpecialAnimTwo、SpecialAnimThree、SpecialAnimFour、SuperAnim、SuperAnimTwo、SuperAnimThree、SuperAnimFour、IdleAnim、ProductionAnim、PreProductionAnim、TurretAnim、LowPower、SuperLowPower。
; 默认值：None。

Training.Condition.Formula=$(表达式)
; Self 为学员，Target 为训练建筑；结果非零时允许训练。
; Self 或 Target 可读取 Ammo、Cargo.<物品 ID>、RemovablePassiveStack.<被动 ID>。
; 默认值：空，不额外限制。

Training.Actions=(结果节 ID 列表)
; 结业时按顺序执行一项或多项通用一次性结果。各结果沿用自身的目标和参数。
; 必填；多个 ID 用英文逗号分隔。费用由条件公式判断，实际扣除写在结果列表中。
```

以下配置要求训练建筑至少有 2 件 Parts，且学员尚未达到精英。结业时从建筑扣除货物，学员晋升一级并恢复 50 点生命。Parts 需已注册，建筑需配置相应库存。

```ini
[GAPOWR]
Training.Enabled=yes
Training.UnitTypes=@Infantry,MTNK
Training.Duration=90
Training.Condition.Formula=$(min(Target.Cargo.Parts >= 2, Self.Rank < 2))
Training.Actions=TrainPay,TrainVeteran,TrainHeal

[TrainPay]
Action=ConsumeCargo
Action.Target=Target
Action.Item=Parts
Action.Amount=2

[TrainVeteran]
Action=Promote
Action.Levels=1

[TrainHeal]
Action=Heal
Action.Amount=50
```

轮到学员、抵达入口及出场结算时均检查公式。出场检查失败时跳过整组结果。列表开始执行后沿用被动多结果的失败和延时规则，已执行的结果不回滚。修改待结算伤害、开火前换武器等专用结果仍需对应的触发时机。

等待或接近入口期间，给单位下达新指令可以取消排队。出口堵塞时，已入场的学员会等待空位。排队顺序和训练进度随存档保存。
