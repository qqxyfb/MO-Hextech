# 建筑排斥范围

[返回目录](../index.md)

在待建建筑上设置最小间距。玩家放置时，附近的禁建地格会显示半透明红灰斜纹。排斥区内禁止放置，AI 选址也受限制。

```ini
[建筑 ID]
Placement.ExclusionRange=(非负整数)
; 按双方最近的占地格中心计算直线距离，小于或等于该值时禁止建造。
; 默认值：0，关闭排斥；范围：0–64 格。

Placement.ExclusionTypes=(建筑 ID 列表)
; 指定哪些已有建筑会阻止本建筑放置，多个 ID 用英文逗号分隔。
; 默认值：本建筑类型。

Placement.ExclusionHouses=(所属关系列表)
; 可选 All、Self、Allies、Enemies、Neutral、None，按建造方判断。
; 默认值：All。Self 为自己，Allies 为其他盟友。

Placement.ExclusionSHP=(SHP 文件名)
; 使用贴图第 0 帧逐格显示禁建区。建议 60×30 像素的菱形，使用 unittem.pal 等当前战区单位色盘。
; 默认值：sfexcl.shp，半透明绘制。在游戏根目录或已加载的模组 MIX 中放置同名 SHP 即可全局替换。
; 单独指定其他文件时优先使用该建筑的贴图；找不到时使用默认地格。
```
