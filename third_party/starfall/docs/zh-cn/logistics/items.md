# 物流物品

[返回目录](../index.md) · [物流玩法](overview.md)

物流物品使用独立 ID，由建筑库存、搬运单位和地形货源共同引用；每件物品占用一格容量。

```ini
[Starfall.LogisticsItems]
0=(物品 ID)
; Starfall.ini 中可连续写 +=物品ID。
; ID 最长 100 字符，引用时忽略大小写。
```

例如仓库每 90 帧检查一次，至少有 2 件木材时消耗 2 件，再发放资金。

```ini
[TimberSale]
Trigger=OnInterval
Interval=90
Condition.Formula=$(Self.Cargo.Timber >= 2)
Actions=SpendTimber,PayForTimber

[SpendTimber]
Action=ConsumeCargo
Action.Item=Timber
Action.Amount=2

[PayForTimber]
Action=GiveCredits
Action.Amount=100
```

`GenerateCargo` 使用相同的参数。生成要求有足够空位，消耗要求有足够现货。搬运单位每趟只运一种货，采集中只计算已装上的件数。
