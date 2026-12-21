# 素材引用

[返回目录](../index.md)

本节汇总图标、界面文字、音效和动画的引用规则。各功能的具体参数见对应小节。

## 从 MIX 读取文件

安装流火时，将同一运行包中的 `Starfall.dll` 和 `Starfall.mix` 放到 `gamemd.exe` 所在目录。流火按文件名直接读取 `Starfall.mix` 中的默认界面贴图和科研音效。

科研与主动技能的 PNG、PCX 界面贴图、外部 PCM WAV 音效，以及 Lua 脚本，可以放在游戏已加载的 MIX 中。配置时填写 MIX 内的文件名，不带目录或 MIX 文件名；例如图标填写 `sficon.png`，WAV 音效填写 `wav:sfcast.wav`，脚本填写 `sfcast.lua`。

游戏目录中存在同名独立文件时，优先使用独立文件。MIX 必须由游戏加载；不同功能仍须遵守各自的格式和大小限制。联机时所有玩家使用相同的脚本文件。载具炮塔 VXL 和 HVA 模型也可放在已加载的 MIX 中，见[载具炮塔模型](../artsp/turret-models.md)。

## 图标与贴图

科研和主动技能支持 PNG 或游戏可加载的 PCX 图标，目标指示器使用透明 PNG。PNG 的透明区域由 alpha 通道决定，不透明的黑色像素不会自动透明。主动技能图标会裁切到按钮开口，重要内容应放在中央。

配置字段见[科研项目](../research/projects.md)、[主动技能图标](../active/icons.md)、[目标指示器](../active/indicators.md)和[武器曳光](../artsp/tracers.md)。

## 界面控件贴图

在 `[Starfall.UI]` 设置通用贴图，在 `[Starfall.UI.阵营ID]` 覆盖本方界面。阵营 ID 取自原版 `[Sides]`，盟军为 `GDI`，苏军为 `Nod`，尤里为 `ThirdSide`。每个字段独立生效，省略或加载失败时依次使用通用贴图、内置贴图。

| 参数 | 对应控件 |
| --- | --- |
| `Active.ButtonFrame` | 主动技能按钮框。按钮为 64×64，建议保留中央 44×44 的透明开口。 |
| `Active.DefaultIcon` | 主动技能的默认图标。 |
| `Research.Button` | 主界面科研按钮图案，进度边框由游戏叠加。 |
| `Research.Card` | 三选一卡片底图，按卡片大小缩放，图标和文字绘制在上方。 |
| `Research.DefaultIcon` | 科研项目的默认图标，同时用于卡片、已研究列表、外交页和羁绊浮窗。 |
| `Active.Indicator.Ring` | 主动技能范围圆环。 |
| `Active.Indicator.Target` | 主动技能目标准星。 |
| `Active.Indicator.Arrow` | 方向型主动技能的瞄准箭头。 |

```ini
[Starfall.UI]
Active.ButtonFrame=skill_frame.png
Research.Card=research_card.png

[Starfall.UI.GDI]
Active.ButtonFrame=allied_frame.png
Research.Card=allied_card.png

[Starfall.UI.Nod]
Research.Card=soviet_card.png

[Starfall.UI.ThirdSide]
Research.Card=yuri_card.png
```

以上字段支持外置 PNG 和游戏可加载的 PCX。PNG 使用透明通道，PCX 使用洋红色透明。技能或科研项目单独指定的图标、技能单独指定的指示器优先。外交页查看其他玩家的科研时沿用本方界面风格。

## 文本与名称

科研、主动技能和单位头顶注释可配置文本或文本 ID。科研项目的 `Name`、`Summary`、`Detail` 和 `TargetLabel` 分别用于名称、简述、详情和作用对象显示。

部分单被动科研详情支持 `{amount}`、`{count}`、`{chance}`、`{cooldown}` 等占位符，资金奖励支持 `{credits}`。多结果被动的金额占位符取首个结果；持续状态和组合科研的自定义详情不按每个子结果展开。

配置字段见[科研项目](../research/projects.md)、[主动技能名称](../active/icons.md)和[单位头顶注释](../artsp/labels.md)。

## 音效

科研界面可使用内置提示音或外部 WAV；`PlaySound` 结果使用原版音效 ID，或以 `wav:` 开头的文件路径。外部 WAV 支持未压缩 PCM、8 或 16 位、单声道或立体声，采样率为 8000–48000 Hz，文件最大 16 MiB。

配置字段见[科研提示音](../research/interface.md)和[一次性结果参数](../passives/actions/catalog.md)。

## 动画与染色

流火可引用游戏或模组已注册的动画类型，也可通过 Lua 创建和移动动画。动画类型 ID 与图像文件名是不同概念。

配置字段见[被动动画与染色](../passives/continuous/visuals.md)、[一次性结果参数](../passives/actions/catalog.md)和 [Lua 可移动动画](../lua/animations.md)。
