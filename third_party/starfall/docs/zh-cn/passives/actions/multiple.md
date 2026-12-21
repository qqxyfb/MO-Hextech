# 多结果

[返回目录](../../index.md)

多结果让一次触发按指定顺序执行多个结果，适合组合多种效果。

同一被动中，`Actions` 不能与 `Action` 或 `RandomActions` 同时使用。

```ini
[被动 ID]
Actions=(结果节 ID 列表)
; 按顺序执行多个结果节；相同 ID 多次出现时会重复执行。
; 与 Action、RandomActions 互斥。
```

每个结果节只填写一个 `Action` 及其对应的 `Action.*` 参数，不支持嵌套结果列表。多个结果共用一次计数、概率和冷却判定，至少一个结果成功即可触发冷却。已执行的结果不会回滚；部分结果失败会停止后续步骤，具体限制以该结果的说明为准。

普通事件的公式通常使用事件触发时的快照，前一个结果不会改写原始快照。

### 延时执行

在有序 `Actions` 中插入 `Delay`，可让后面的结果等待指定游戏帧数。每次触发独立计时，同一列表可多次等待。

```ini
[结果节 ID]
Action=Delay
; 执行到此步骤时开始计时，等待结束后继续执行后续结果。
; 仅用于有序 Actions，且后面至少有一个结果。

Action.Frames=(正整数帧)
; 等待的游戏帧数。
; 必填；此结果节只填写 Action 和 Action.Frames。
```

等待期间存档，读档后继续等待剩余帧数。

恢复时沿用原事件的目标、位置和最近一次生成的 `Spawned` 单位。普通技能的持有者被移除后取消后续步骤；死亡和击杀事件保留原位置及所属方。开火前替换武器和伤害拦截须在当帧完成。

![部署触发多结果链：重装大兵部署后召唤并加速犀牛坦克](../media/deploy-rhino-action-chain.webp)
[查看示例代码](../../../../examples/Passive&Active/example_rules_1.ini#GGI,SFDemo_GGIDeployRhino,SFDemo_GGISelfDamage,SFDemo_GGISpawnRhino,SFDemo_GGIBoostRhino)
