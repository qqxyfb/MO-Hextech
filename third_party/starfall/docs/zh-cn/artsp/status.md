# 单位状态显示

[返回目录](../index.md) · [公式变量](../passives/formulas/variables.md)

选中步兵、载具或飞行器时，进度条在血条下方，数字角标在左侧。建筑的默认进度条沿屋顶斜排，数字角标位于血条左下端外侧，状态图标从血条左下端上方开始，沿血条向右上方斜排。取消选中后，进度条和数字角标隐藏。状态图标由 `BuffIcons.Display` 单独控制。可以只写显示字段，不必指定触发时机。显示只读取数值，不会产生或消耗资源。

```ini
[被动 ID]
StatusBar.Value=(数值或公式)
; 显示进度条的当前值。
; 使用 StatusBar.* 参数时必填。

StatusBar.Max=(数值或公式)
; 进度条的最大值；不大于 0 时隐藏，显示比例限制在 0%–100%。
; 默认值：100。

StatusBar.Frame=(PNG 或 PCX 文件名)
; 指定进度条底框；按图片原尺寸绘制。
; 默认值：使用内置样式。

StatusBar.Texture=(PNG 或 PCX 文件名)
; 指定进度条填充图片；从左向右裁切，不拉伸。
; 默认值：使用内置样式。

StatusBar.Color=(红,绿,蓝)
; 未指定填充图时使用的颜色。
; 默认值：沿用全局设置。

StatusBar.Offset=(X,Y)
; 相对默认位置的像素偏移，向右、向下为正。
; 默认值：0,0；每个分量范围：-512–512。

StatusBar.Priority=(整数)
; 多个进度条中选择优先级最高的一项。
; 默认值：0。

StatusBar.Audience=(Self、Allies 或 All)
; 指定进度条可见的玩家；仍受视野和隐形限制。
; 默认值：沿用全局设置。

StatusNumber.Value=(数值或公式)
; 显示向下取整的数字。
; 使用 StatusNumber.* 参数时必填。

StatusNumber.Frame=(PNG 或 PCX 文件名)
; 指定数字角标底框。
; 默认值：使用内置样式。

StatusNumber.Color=(红,绿,蓝)
; 指定数字颜色。
; 默认值：沿用全局设置。

StatusNumber.FontSize=(整数)
; 指定数字字号。
; 默认值：12；范围：8–32。

StatusNumber.Offset=(X,Y)
; 角标整体相对默认位置的像素偏移。
; 默认值：0,0；每个分量范围：-512–512。

StatusNumber.TextOffset=(X,Y)
; 数字相对框中心的像素偏移。
; 默认值：0,0；每个分量范围：-512–512。

StatusNumber.Priority=(整数)
; 多个数字角标中选择优先级最高的一项。
; 默认值：0。

StatusNumber.Audience=(Self、Allies 或 All)
; 指定数字可见的玩家；仍受视野和隐形限制。
; 默认值：沿用全局设置。
```

默认进度条使用原版血条分格：步兵 8 格（18×4），载具和飞行器 17 格（36×4）；建筑长度跟随占地深度。

显示公式不能使用事件伤害、信号值、目标数值或距离；可用变量见[公式变量](../passives/formulas/variables.md)。

## 状态图标

```ini
[被动 ID]
Buff.Icon=(PNG 或 PCX 文件名)
; 指定状态图标，保留透明区域；同一被动只显示一个图标。
; 使用 Buff.* 参数时必填。

Buff.Name=(名称)
; 鼠标悬停时显示的名称。
; 默认值：空。

Buff.Description=(描述)
; 鼠标悬停时显示的描述。
; 默认值：空。

Buff.ShowStacks=(布尔值)
; 层数超过 1 时显示层数。
; 默认值：yes。

Buff.ShowDuration=(布尔值)
; 临时被动用遮罩表示经过的时间。
; 默认值：yes。

Buff.Display=(Active 或 Owned)
; Active 生效时显示，Owned 持有时显示；仅 WhileState 区分两者。
; 默认值：Active。

Buff.Priority=(整数)
; 指定图标排列优先级，较高者靠左。
; 默认值：0。

Buff.Audience=(Self、Allies 或 All)
; 指定图标可见的玩家。
; 默认值：沿用全局设置。
```

## 全局显示设置

```ini
[AudioVisual]
StatusBar.Audience=(Self、Allies 或 All)
; 设置进度条默认听众。
; 默认值：Self。

StatusBar.Color=(红,绿,蓝)
; 设置进度条默认颜色。
; 默认值：蓝色。

StatusNumber.Audience=(Self、Allies 或 All)
; 设置数字角标默认听众。
; 默认值：Self。

StatusNumber.Color=(红,绿,蓝)
; 设置数字角标默认颜色。

BuffIcons.Display=(Always、Selected、Hover 或 SelectedOrHover)
; 分别表示始终、选中、悬停、选中或悬停时显示。
; 默认值：Selected。

BuffIcons.Audience=(Self、Allies 或 All)
; 设置图标默认听众。
; 默认值：Self。

BuffIcons.Size=(整数像素)
; 指定图标边长。
; 默认值：16；范围：8–64。

BuffIcons.Spacing=(整数像素)
; 指定图标间距。
; 默认值：2；范围：0–32。

BuffIcons.MaxCount=(整数)
; 指定每个单位最多显示的图标数，超出时在末尾显示 +数量。
; 默认值：6；范围：1–24。
```

被动中的显示设置优先。图片支持 PNG 和 PCX，可从游戏目录或 MIX 读取。全局换图直接用同名文件覆盖 `Starfall.mix` 中的资源。框和填充按原尺寸居中绘制，图标内容按 `BuffIcons.Size` 绘制。

| 默认文件 | 尺寸 | 用途 |
| --- | --- | --- |
| `sfbar.png` | 36×4 | 进度条底框 |
| `sfbarfill.png` | 36×4 | 进度条填充 |
| `sflevel.png` | 18×18 | 数字角标框 |

## 示例

每消灭三个敌人恢复一次生命。条形显示本轮已累计的击杀数，数字显示成功触发次数。

```ini
[Starfall.PassiveTypes]
+=KillRepair

[MTNK]
Starfall.Passives=KillRepair

[KillRepair]
Trigger=OnKill
Filter.TargetHouse=Enemies
Condition.Count=3
Action=Heal
Action.Amount=50
StatusBar.Value=$(This.Count)
StatusBar.Max=3
StatusNumber.Value=$(This.TriggerCount)
Buff.Icon=sfrdefault.png
Buff.Name=战地维修
Buff.Description=每消灭三个敌人恢复50点生命。
```
