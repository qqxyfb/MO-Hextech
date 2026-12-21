# Logistics · 物流

物流模块支持地面货车、Jumpjet 载具和搬运步兵。`Flight.h` 处理飞行载具的停靠位置和起降状态。`Logistics.cpp` 读取物品与站点配置，分配货车、预订货物，并在实际到达泊位时装卸。`Save.inc` 保存库存和每辆货车的在途任务。泊位与其他使用者共享原生无线电连接。

`Workers.cpp` 管理建筑所属搬运步兵、补员与外侧装卸位置。`TerrainSupply.cpp` 负责地形货源与采空替换。地形与建筑共用库存、预订及存档格式。

[中文参数说明](../../docs/zh-cn/logistics/overview.md) · [English reference](../../docs/manual/logistics.md) · [建筑运输测试](../../tests/game/logistics/Probe.cpp) · [地形采集测试](../../tests/game/logistics-terrain/Probe.cpp) · [搬运步兵测试](../../tests/game/logistics-infantry/Probe.cpp) · [飞行货运测试](../../tests/game/logistics-jumpjet/Probe.cpp)
