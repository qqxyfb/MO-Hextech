# 临时注册单位与建筑

[返回目录](../../index.md) · [一次性结果参数](catalog.md)

四种注册结果都在本局创建独立类型。注册后，同一结果链可以生成该类型、将对象变形为该类型，或单独向玩家授予生产许可。

| 注册结果 | 基类 | 生成结果 |
| --- | --- | --- |
| `RegisterVehicle` | 载具，例如 `HTNK` | `SpawnUnit` |
| `RegisterInfantry` | 步兵，例如 `E1` | `SpawnUnit` |
| `RegisterAircraft` | 飞行器，例如 `ORCA` | `SpawnUnit` |
| `RegisterBuilding` | 建筑，例如 `GAPOWR` | `SpawnBuilding` |

## 注册参数

```ini
[被动 ID 或结果节 ID]
Action=(RegisterVehicle、RegisterInfantry、RegisterAircraft 或 RegisterBuilding)
; 注册相应类别的派生类型，供本次结果链后续使用。

Action.BaseType=(对应类别的类型 ID、Self、Target、$Registered.TypeID 或 $Production(原始类型 ID))
; 指定与注册结果同类的基础类型；Self 为持有者类型，Target 为事件对方类型。
; 必填；Self、Target 也可分别写作 $Self.TypeID、$Target.TypeID。
; $Production(NALASR) 使用事件所属玩家当前的哨戒炮型号；未经替换时使用 NALASR。

Action.Set.<规则键>=(字段值或来源引用)
; 至少填写一项。键名与 rulesmd.ini 中该类型段的写法相同，可包含点号。
; 省略字段沿用基类；填写列表会替换整个列表。
```

基础类型须与注册类别一致。值可以是数字、yes/no、ID、逗号列表或文本。给 `Primary` 赋值时，精英主武器默认同步；单独填写 `ElitePrimary` 可覆盖该默认值。`Strength` 要求正整数；主武器和副武器引用的武器 ID 须存在，也可填写 `none`。美术 ID 应引用模组已有资源。

| 值的写法 | 读取内容 |
| --- | --- |
| `$Production(ID).INI.键`、`$Production(ID).Rule.键` | 从事件所属玩家当前的生产型号取值。例如 `Action.Set.Primary=$Production(NALASR).Rule.Primary` 复制当前哨戒炮的主武器。两种读取方式分别遵循下列 INI、Rule 规则。 |
| `$Self.INI.键`、`$Target.INI.键` | 持有者或事件对方类型段的原文，包括地图覆盖、自定义键和派生覆盖。来源缺少该键时跳过这一项；显式空值保留。 |
| `$Self.Rule.键`、`$Target.Rule.键` | 引擎实际采用的类型值。支持 `Strength`、`Cost`、`Speed`、`Sight`、`Passengers`、`TechLevel`、`Image`、`UIName`、`Primary`、`ElitePrimary`、`Secondary`、`EliteSecondary`，以及普通 VXL 载具的 `TurretModel`、`BarrelModel`。速度按 INI 单位返回；模型限制见[载具炮塔模型](../../artsp/turret-models.md)。 |

`Target` 指事件对方，不等同于结果的 `Action.Target`。回收后仍可从事件保存的类型读取数据。若引用的来源类型不存在，或 `Rule` 字段不受支持，本次注册失败并写入日志。缺失的 `INI` 键不会覆盖基类中对应的字段。

## 使用注册结果

注册成功后，`$Registered.TypeID` 表示当前结果链最近一次成功注册的类型，可填入支持该引用的类型参数，包括生成单位或建筑、变形、授予生产许可、挂载或移除挂载单位，以及以该类型再次注册。再次注册时，新结果类别必须与引用的类型一致。需要按顺序执行时，使用[多结果](multiple.md)。

每次尝试注册都会更新当前结果链的注册引用：失败时引用被清空，后续结果不能继续使用之前的类型。使用 [`GrantProductionLicense`](catalog.md) 可另行授予玩家建造权限；建造仍需要适用的工厂，并受建造上限约束。Lua 脚本也可查询或注册类型，见 [Lua 规则查询与注册](../../lua/type-recipes.md)。

## 类型与限制

- 新类型继承基类规则及地图覆盖。可用 `Image` 指定已有美术段，用 `UIName` 指定显示名称标签；省略时沿用基类。
- 基础类型和覆盖值相同的配方会复用同一类型。以已注册的类型再次注册时，未指定的覆盖值沿用原配方。
- 生产许可按玩家单独授予，即使配方填写正数 `TechLevel` 也需获得许可。仿造载具默认 `CrateGoodie=no`，可通过覆盖字段更改。已注册类型、完整配方和生产许可随存档保存。
- 注册上限按类别分别计算；同类已有 512 个类型时不能继续新增。注册失败等问题可查看 `Starfall.log`。
