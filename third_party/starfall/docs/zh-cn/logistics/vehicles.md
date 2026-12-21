# 物流货车

[返回目录](../index.md) · [物流玩法](overview.md)

货车前往可达货源装货，再返回需求建筑交货，也可从地形相邻格采集。一次运输只携带一种物品。收货泊位被占用时，满载或部分装货的车辆会先到收货站附近分开等待，泊位腾出后进站交货。

```ini
[载具类型 ID]
Logistics.Capacity=(非负整数)
; 物流货舱格数。
; 默认值：0，不参与物流。支持地面载具和使用 Jumpjet 移动器的载具。

Dock=(建筑类型 ID 列表)
; 原版可停靠建筑列表，需包含供货站和需求站。

PipScale=Cargo
; 选中己方货车时显示物流货舱。

Logistics.HarvestAnim=(动画 ID 或 None)
; 采集地形货物时车头播放的特效；None 关闭。
; 默认值：OREGATH，使用原版八方向采矿图像。

Logistics.HarvestAnim.FLH=(前,左,高)
; 相对车身的采集特效偏移，单位为 leptons。
; 默认值：128,0,0。
```

Jumpjet 载具可跨越地面障碍取货。`BalloonHover=no` 时落地装卸，`BalloonHover=yes` 时悬停装卸。泊位位于建筑占地内时，载具预订该泊位，在建筑旁的空格作业。

```ini
[SHAD]
Dock=NALASR,GAPILL
Logistics.Capacity=2
PipScale=Cargo
```
