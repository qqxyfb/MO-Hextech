# Lua 抛射体路径

![重装大兵的飞弹沿正弦轨迹飞向目标](media/ggi-sine-missile.webp)
[查看武器规则](../../../examples/ActSp/example_rules_2.ini#GGI,SFDemo_SineLauncher,SFDemo_SineLauncherE,SFDemo_SineMissile)
[查看 Lua 脚本](../../../examples/ActSp/SineMissile.lua)

[返回目录](../index.md)

可见实体抛射体可以由 Lua 按帧控制速度、位置和转向，并在飞行路径上执行支持的结果。该功能也可与穿透抛射体一起使用。

在重装大兵示例中，每发飞弹抽取一个摆动周期和初始相位，然后沿瞄准方向慢速前进，在命中前收回横向摆动。

配置字段、回调和 `p` 上下文接口见[Lua 抛射体运动](../lua/projectiles.md)；穿透范围和伤害参数见[穿透抛射体](piercing.md)。
