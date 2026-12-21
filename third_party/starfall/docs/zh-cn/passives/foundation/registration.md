# 被动注册、定义与授予

[返回目录](../../index.md)

被动先注册，再授予单位。注册本身不会使单位获得该能力。事件型被动可执行一次性结果；持续型被动使用 `Trigger=WhileState` 和 `Modifier.*`。

示例中的磁能坦克通过 `Starfall.Passives` 获得被动，每次击杀回复 50 点生命。

![磁能坦克击杀后恢复生命](../media/tesla-tank-kill-heal.webp)
[查看示例代码](../../../../examples/Passive&Active/example_rules_1.ini#TTNK,SFDemo_TeslaTankKillHeal)

```ini
[Starfall.PassiveTypes]
0=(被动 ID)
; Starfall.ini 中可连续写 +=被动ID，也可与数字编号混用。

[被动 ID]
Trigger=(触发时机)
; 选择触发事件或持续状态。

Action=(结果名称)
; 执行一个一次性结果，其参数使用 Action. 前缀。

[单位类型 ID]
Starfall.Passives=(被动 ID 列表)
; 将已注册的被动授予该类型单位；多个 ID 用英文逗号分隔。

```

单位还可通过科研、弹头和其他结果获得被动。

合并到已有配置时，保留原有注册项，并把新 ID 追加到单位已有的 `Starfall.Passives` 列表。

地图也可包含 `[Starfall.PassiveTypes]`、对应的被动定义和结果节，或者通过 Ares 的 `[#include]` 引用这些节。地图注册的被动与全局注册的被动可以并用。地图提供的字段优先于 `Starfall.ini` 和全局规则；地图内的定义随存档保存。被动调用的 Lua 文件仍放在游戏根目录。

## 大小写检查

```ini
[Starfall]
StrictCase=(布尔值)
; 检查被动规则的配置节引用、参数名和被动 ID 的大小写。
; 默认值 no。可写在 rules 或独立的 Starfall.ini 中。
```

设为 `yes` 后，参数按词典中的拼写填写，引用的被动 ID 和结果节名与定义保持一致。检查也适用于通过同一注册表定义的主动技能、单位绑定、弹头授予和被动授予预设。拼写不符时，对应配置会被停用，`Starfall.log` 会列出实际拼写和预期写法。

仅大小写不同的两个被动 ID 会报注册冲突。检查在加载配置时执行，存档继续使用现有的内部 ID。
