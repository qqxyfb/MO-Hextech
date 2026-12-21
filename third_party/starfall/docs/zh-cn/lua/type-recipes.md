# Lua 规则查询与注册

[返回目录](../index.md) · [Lua 结果调用](actions.md)

这些接口读取已有规则字段或引擎中的实际值，也可以基于已有单位、建筑、武器和弹头注册派生类型。注册会创建或复用类型，不会自动创建单位或授予生产许可。

## 单位与建筑

类型参数 `source`、`base` 接受类型 ID 字符串或有效单位句柄；支持步兵、载具、飞行器和建筑。事件记录的类型 ID 可从 `ctx.event.selfType` 和 `ctx.event.targetType` 取得。

| 方法 | 返回值与含义 |
| --- | --- |
| `ctx:productionType("NALASR")` | 返回事件所属玩家当前替代该原始类型的生产型号 ID；未经替换时返回原 ID。类型不存在或事件无所属玩家时返回 `nil`。可将返回值传给 `typeIni`、`typeRule` 或 `registerType`。此查询不检查建造权限。 |
| `ctx:typeIni(source, key)` | 读取配置字段原文，返回字符串；包含地图覆盖及派生字段。类型或字段不存在返回 `nil`，显式空值返回空字符串。 |
| `ctx:typeRule(source, key)` | 查询引擎实际采用的类型值；类型不存在或字段不受支持时返回 `nil`。 |
| `ctx:registerType(base, fields)` | 使用基础类型和覆盖字段注册或复用派生类型；成功返回类型 ID，基础类型不可用或注册失败返回 `nil`。 |

`typeRule` 支持以下字段：

| 字段 | 返回值 |
| --- | --- |
| `Strength`、`Cost`、`Speed`、`Sight`、`Passengers`、`TechLevel` | 整数；`Speed` 使用 INI 单位。 |
| `Image`、`UIName` | 字符串。 |
| `Primary`、`ElitePrimary`、`Secondary`、`EliteSecondary` | 武器 ID 字符串；没有对应武器时返回 `none`。 |
| `TurretModel`、`BarrelModel` | 普通单炮塔 VXL 载具实际使用的炮塔或炮管模型名；无对应独立模型时返回 `none`，不支持的类型或炮塔布局返回 `nil`。详见[载具炮塔模型](../artsp/turret-models.md)。 |

`fields` 是键为普通 INI 字段名的表，无需填写 `Action.Set.` 前缀，至少需要一项。返回的类型 ID 可传给支持类型 ID 的结果，也可存入 `ctx.state`，或供当前结果链后续步骤通过 `$Registered.TypeID` 引用。注册失败会清空该引用。派生规则和生产许可见[临时注册单位与建筑](../passives/actions/register-vehicle.md)。

## 武器与弹头

以下接口的 `id` 和 `baseID` 使用武器或弹头的类型 ID 字符串。可通过 `ctx:typeRule(source, "Primary")` 查询单位的主武器 ID，再查询或派生对应武器。

| 方法 | 返回值与含义 |
| --- | --- |
| `ctx:weaponIni(id, key)`、`ctx:warheadIni(id, key)` | 返回配置字段原文字符串，包含地图覆盖和派生字段；类型或字段不存在时返回 `nil`。 |
| `ctx:weaponRule(id, key)` | 返回武器实际采用的受支持字段；类型不存在或字段不受支持时返回 `nil`。 |
| `ctx:warheadRule(id, key)` | 返回弹头实际采用的受支持字段；类型不存在或字段不受支持时返回 `nil`。 |
| `ctx:registerWeapon(baseID, fields)` | 根据基础武器和覆盖字段注册或复用武器，成功返回新武器 ID，注册失败返回 `nil`。 |
| `ctx:registerWarhead(baseID, fields)` | 根据基础弹头和覆盖字段注册或复用弹头，成功返回新弹头 ID，注册失败返回 `nil`。 |

`weaponRule` 支持：

| 字段 | 返回值 |
| --- | --- |
| `Damage`、`ROF`、`Burst`、`Speed` | 整数。 |
| `Range`、`MinimumRange` | 数值，单位为格。 |
| `Projectile`、`Warhead` | 类型 ID 字符串；没有对应对象时返回 `nil`。 |

`warheadRule` 支持：

| 字段 | 返回值 |
| --- | --- |
| `CellSpread`、`PercentAtMax` | 数值。 |
| `InfDeath` | 整数。 |
| `AffectsAllies`、`Wall`、`Wood` | 布尔值。 |
| `Verses` | 包含 11 个原版装甲倍率的数组；若需读取配置中的百分比列表，使用 `warheadIni`。 |

## 注册约束

- 武器和弹头的 `fields` 使用普通 INI 字段名，至少包含一项；值使用字符串、数字或布尔值。`Verses`、`AnimList` 等列表应填写逗号分隔的字符串。
- 派生类型继承基类规则并应用覆盖字段；相同配方在本局复用同一类型 ID。类型和配方随存档保存。武器与弹头共用 1024 个派生配方上限。
- 武器或弹头的基础 ID 不存在、所引用的相关资源无效或注册失败时返回 `nil`；参数格式无效会产生 Lua 错误。可查看 `Starfall.log`。
- 同步伤害拦截中不能执行类型、武器或弹头注册。查询和注册消耗回调的原生动作与查询预算，详见 [Lua 运行环境与限制](limits.md)。
