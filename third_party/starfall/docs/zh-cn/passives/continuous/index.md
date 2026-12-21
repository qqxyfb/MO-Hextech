# 持续性结果

[返回目录](../../index.md)

**这些字段用于 `Trigger=WhileState`，可为单位提供持续性的状态效果。** 条件成立时生效，条件不再成立时撤销。未填写的倍率默认为 1，开关默认不产生效果。不同持续被动的倍率相乘；事件结果改变的累计值另行计算。

单位被超时空射线凝滞时暂停更新持续状态，保留凝滞前已生效的效果；解除后恢复检查。

![低血量射速强化：暴龙半血以下变红并加快射击](../media/low-health-fire-rate.webp)
[查看示例代码](../../../../examples/Passive&Active/example_rules_1.ini#DNOA,SFDemo_TeslaTrooperLowHealth)
