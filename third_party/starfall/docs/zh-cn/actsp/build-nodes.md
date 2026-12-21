# 移动建造节点

![心灵控制车在当前位置提供建筑放置范围](media/mobile-build-node.webp)
[查看示例代码](../../../examples/ActSp/example_rules_2.ini#MIND)

[返回目录](../index.md)

移动建造节点让指定步兵、载具或符合条件的旋翼飞机在当前位置提供建造范围，节点随单位移动。

```ini
[步兵、载具或飞机类型 ID]
BuildNode.Enabled=(布尔值)
; 允许该单位为所属玩家提供建筑放置范围。
; 默认值：no。
```

建筑仍使用自身的 `Adjacent` 和原版地基、地形检查。被运输、驻军或处于坠落状态的单位不提供节点；空中 Jumpjet、Hover 单位及旋翼飞机使用其正下方的地图格。
