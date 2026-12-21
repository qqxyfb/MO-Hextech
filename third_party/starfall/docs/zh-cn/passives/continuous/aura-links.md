# 关联被动与光环

[返回目录](../../index.md)

关联被动和光环可在状态生效时，将其他被动提供给持有者、附近单位或关联单位。

```ini
[被动 ID]
Modifier.SpawnPassives=(被动 ID 列表)
; 授予原版 Spawns= 创建的直接子机。

Modifier.LinkedPassives=(被动 ID 列表)
; 状态有效时使持有者拥有指定被动，不额外提供层数。

Modifier.OccupantPassives=(被动 ID 列表)
; 车辆或建筑在状态有效时，为直接乘员、驻军和完全驻入碉堡的坦克提供被动。
; 离开或来源失效时撤销这份被动，同名被动不因此叠层。

Modifier.TransportPassives=(被动 ID 列表)
; 乘客将被动授予其直接搭乘的地面载具。

Modifier.TransportPassives.Stack=(布尔值)
; 每个提供者是否贡献一层；需配置 Modifier.TransportPassives。
; 默认值：no。

Modifier.Aura.Passives=(被动 ID 列表)
; 光环授予的已注册被动。
; 必填；不能直接授予另一个光环被动。

Modifier.Aura.Range=(整数格数)
; 光环半径；-1 表示全地图。
; 必填；局部范围：1–32。

Modifier.Aura.Houses=(所属关系列表)
; 可填 Self、Allies、Enemies、Neutral、All。
; 默认值：Self。

Modifier.Aura.TargetTypes=(类型或科研分类列表)
; 可填具体类型、*、@Infantry、@Vehicle、@Aircraft、@Building。
; 默认值：*。

Modifier.Aura.IncludeSelf=(布尔值)
; 是否包含通过其他筛选条件的持有者自身。
; 默认值：no。

Modifier.Aura.Stack=(布尔值)
; 默认值：no。开启后，每个覆盖目标的光环施加者为同名被动贡献 1 层。

Modifier.Aura.TargetResearch=(科研项目 ID)
; 填写后，目标所属玩家须拥有该科研。默认：空。
```

光环每 15 帧刷新一次，来源消失或状态失效时撤销该来源。乘客对载具的支持以直接搭乘关系为准，不能使用附近空间条件。

同一单位通过多条可叠层光环授予同名被动时，合计贡献 1 层。第一层计入基础层，总层数受被授予被动的 `Stack.Max` 限制，可用 `This.Stack` 读取。单一来源离开后只撤销其贡献的层数，仍有来源时保留被动和触发进度。

内部单位被动在每次游戏逻辑更新时按实际驻入关系计算。单位从其他来源获得的同名被动仍可生效。离场乘员按原有载运规则执行被动，例如驻入开火时仍能使用射速等战斗加成。内部单位可以获得关联到自身的被动；这些被动及其关联链不能继续通过光环、乘客支持、子机或内部单位关系向其他单位转授。
