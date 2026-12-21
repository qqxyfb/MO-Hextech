# 常用变量

[返回目录](../../index.md)

公式变量用于读取持有者、目标、所属玩家和事件的数值；可用范围取决于触发上下文。

| 变量 | 含义及范围 |
| --- | --- |
| `Self.Health`、`Self.MaxHealth`、`Self.Cost` | 持有者生命、最大生命和类型基础价格。 |
| `Self.Ammo`、`Self.Passengers` | 弹药数（无限弹药为 -1）、直接载员数。反应炉按当前收容的单位个数计数，每个载具也算 1。 |
| `Self.DestinationDistance` | 持有者到当前移动命令目的格的水平直线距离，以格为单位，可含小数。无有效移动目的地时无值。 |
| `Self.Rank` | 等级：0 新兵、1 老兵、2 精英；仅持续状态。 |
| `Self.GattlingStage`、`Self.MaxGattlingStage` | 当前盖特阶段及总阶段数；仅持续状态；未配置盖特阶段时均为 0。 |
| `Nearby.Count` | 当前被动上次扫描到的匹配单位数。用于 `WhileState` 的属性倍率公式，需配置 `Condition.Nearby.Range`。同一个被动的条件和倍率共用该次扫描。 |
| `Owner.PowerOutput`、`Owner.PowerDrain`、`Owner.PowerSurplus` | 所属玩家的总发电、耗电和剩余电力；仅持续状态。 |
| `Target.Health`、`Target.MaxHealth`、`Target.Cost` | 事件对方或当前目标的数值，并非 `Action.Target` 的数值。 |
| `This.Stack` | 当前被动的有效层数。 |
| `This.Count`、`This.TriggerCount` | 当前被动本轮条件累计次数、成功触发次数。 |
| `This.Cooldown`、`This.RemainingCooldown` | 当前被动的冷却总帧数、剩余冷却帧数。 |
| `This.Duration`、`This.RemainingDuration` | 临时授予的总帧数、剩余帧数。永久持有时为 -1。 |
| `Self.Passive.ID.Stack`、`Self.Passive.ID.Count` | 将 ID 替换为被动名，读取持有者指定被动的有效层数、本轮条件累计次数。未持有时为 0。 |
| `Event.Damage` | 实际损血或待结算损血；仅用于对应伤害事件。 |
| `Event.Distance` | 持有者到事件对方或目标点的水平格数，不计算高度。 |
| `Sender.Health`、`Sender.MaxHealth`、`Sender.Cost` | 信号发送者的数值；仅 `OnSignal`。 |
| `Event.SignalValue` | 信号携带的数值；仅 `OnSignal`。 |
| `Player.变量名` | 事件所属玩家的当前值；持续状态取单位所属玩家，科研说明和阶段取对应玩家。缺少所属玩家时无值。 |
| `Global.变量名` | 本局所有玩家共享的整数，取公式执行时的当前值。 |
| `Research.ProjectID.CounterName` | 指定科研项目计数器的当前值。 |
| `Self.Cargo.<物品ID>`、`Target.Cargo.<物品ID>` | 持有者、事件对方或当前瞄准目标的实时货物件数。建筑读取库存，搬运单位读取已装货物。没有该物品为 0，缺少目标时无值。 |

在 `[Starfall.PlayerVariables]` 中声明玩家局部变量，每位玩家从相同初值独立计数。`[Starfall.GlobalVariables]` 声明全局变量。两者均按“变量名=初值”填写，每行一个，可以同名。变量名由英文字母、数字或下划线组成，最长 127 个字符，忽略大小写。地图可覆盖同名变量的初值。每局从初值开始，读档恢复保存值。

```ini
[Starfall.GlobalVariables]
Wave=1

[波次奖励]
Trigger=OnKill
Action=GiveCredits
Action.Amount=$(Global.Wave*10)
```

事件公式通常读取事件快照，持续状态读取当前值。缺少变量、除以零、结果超出目标字段范围或产生非有限数值时，该次计算失败；公式语法错误会使被动失效。

