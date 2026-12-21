# 被动能力简介

![磁暴线圈受伤后发射电流反击](media/tesla-counterattack.webp)
[查看示例代码](../../../examples/Passive&Active/example_rules_1.ini#TESLA,SFDemo_CoilCounterattack,ElectricBolt)

[返回目录](../index.md)

被动能力用于给单位或建筑添加自动生效的规则。单位可以自带被动，也可以通过科研、弹头或其他效果获得被动。

**事件型被动在指定时机检查条件，然后执行结果；持续型被动在条件满足期间保持效果，条件失效后撤销。** 被动还可以使用层数、公式和信号组织更复杂的行为。

**这项功能允许创作者只使用ini就可实现便捷地配置特殊能力，而无需繁杂的跳板逻辑。**

查阅参数时，可以先从[注册、定义与授予](foundation/registration.md)了解如何让单位获得被动，再查看[触发时机](events/triggers.md)、[一次性结果](actions/index.md)或[持续性结果](continuous/index.md)。
