# 科研三选一简介

![科研三选一实机示例：末日军团、光棱大兵与复制中心](media/research-three-choices.png)
[查看示例代码](../../../examples/Research/example_rules_1.ini)

[返回目录](../index.md)

科研三选一是一套面向玩家的升级规则：玩家积累科研点后，可以从当前提供的候选项目中选择一项。项目的稀有度、获取条件和具体效果均可配置。

科研默认关闭。要启用，请在 `[Starfall.Research]` 中填写 `Enabled=yes`。

科研可以授予被动、修改价格、解锁建造或提供其他奖励。除普通购买外，地图和特殊效果也可以提供免费选择或随机科研；具体获取方式遵循各自的筛选规则。

查阅参数时，可以先看[科研项目](projects.md)与[科研结果](effects.md)，再按需要查看[抽取与全局设置](selection.md)和[建筑免费科研](building-free.md)。
