# Lua 单位指令

[返回目录](../index.md)

单位指令通过单位句柄下达，使用正常游戏命令路径。指令被接受不代表移动、开火或部署已经完成。

| 方法 | 含义 |
| --- | --- |
| `unit:setVoxelRotation(yaw, pitch, roll)` | 设置 VXL 载具的车身朝向、俯仰和侧倾，单位为度。省略或填 `nil` 的轴保持原值。水平角为绝对方向，北 0、东 90、南 180、西 270。俯仰正值抬头，侧倾正值向右倾。 |
| `unit:playInfantrySequence(name)` | 播放一次步兵动作，名称同 `Active.InfantrySequence`，例如 `FireUp`、`Cheer`。只改变画面。非步兵或缺少对应帧时返回 `false`。 |
| `unit:setStun(frames)` | 设置硬直帧数，打断当前指令，期间不能移动、攻击、部署或使用主动技能。非负整数，重复设置覆盖剩余时间，填 `0` 提前解除。 |
| `unit:moveTo(point)` | 命令可移动单位前往有效地图格，使用正常寻路。 |
| `unit:attack(target)` | 命令单位攻击存活地图单位，或攻击可使用武器瞄准的地图格。 |
| `unit:deploy()` | 下达原版部署命令，具体行为由单位类型决定。 |
| `unit:startOrder(id, area)` | 开始已注册的 ActSp 持续单位指令；区域包含中心格和半径。 |
| `unit:currentOrder()` | 返回当前持续单位指令 ID；没有时返回 `nil`。 |
| `unit:cancelOrder(id)` | 取消当前持续单位指令；ID 可省略，填写时须与当前指令相同。 |
| `unit:setDroneGuardCell(point)` | 为符合条件的 ActSp 母体或哨站设置子机警戒格。超出建筑的 `RallyPoint.Range` 时返回 `false`。 |

除 `currentOrder()` 外，上述方法返回布尔值，表示指令是否被接受或成功取消。地图点使用可游玩范围内的整数格坐标；单位失效、在载具内、受到 EMP 或处于强制位移等不兼容状态时，指令可能失败。

在 `OnBeforeDealDamage` 或 `OnBeforeTakeDamage` 的同步伤害拦截回调中，应将单位指令安排到后续帧执行。

```lua
if ctx.self:playInfantrySequence("Cheer") then
    ctx.self:setStun(30)
end
```

动作与硬直独立计时。硬直剩余时间随存档保存，到期恢复待命。

```lua
local u = ctx.self
u:setVoxelRotation(90, 15, -10)  -- 朝东，抬头 15 度，向左倾 10 度
u:setVoxelRotation(180)          -- 只将车身转向南方
u:setVoxelRotation(nil, 0, 0)    -- 保留朝向，清除脚本倾斜
```

水平旋转立即生效，后续移动仍可改变朝向。俯仰和侧倾是随存档保存的绘制偏移，与原有倾斜叠加。
