# 卡片核心开发说明

本目录实现 [20 号方案](../../docs/20_卡片系统架构设计方案.md) 中可以独立运行的部分。首批 [HEXCore.ini](../../config/HEXCore.ini) 配置 12 张通用卡，固定 C++ 处理器实现效果。完整 553 张设计表仍由 `tools/card_pool_audit.py` 审核。运行时只读取 INI。

## 构建和复测

在根目录执行 `.\tools\build_core.cmd`。只运行单组测试可用 `.\build\hex\hex_tests.exe timeline config\HEXCore.ini`。可选组为 catalog、timeline、draft、effects、save、replay、integration。CMake 入口见[根目录说明](../../README.md)。

## 从一局开始

```cpp
#include "hex/integration/FrameDriver.h"
#include <fstream>

void firstFrame(hex::WorldPort& world) {
    std::ifstream input("config/HEXCore.ini");
    hex::Match match;
    match.seed = 12345;
    match.houses = 1;
    hex::FrameDriver game(hex::CardSession(hex::Catalog::parse(input), match));
    if (game.advance(0, world) != hex::Advance::Applied) return;
    auto id = game.current().view(0).queue.front().id;
    game.advance(1, world, {{0, 1, hex::Operation::Open, id}});
}
```

正式接入时会话随场景存活。示例只演示前两帧。帧号从零起算，按 15 帧每秒推进。每个席位的输入序号从 1 递增。以下规则由调用方负责。

1. 传入初始玩家数、非零同步种子和模式。适配层将有效席位稳定映射到连续索引，跳过观察者。战役或关闭 HX 的场景不读取世界和提交效果。
2. `WorldPort::read` 按席位返回当前资金、队伍及 N1–N3 是否仍有有效实例。初始基地失守只在满足敌方击毁条件的当帧上报。Loss 仅输入去重且符合卡面条件的建筑损失或载具死亡。每次重试该帧都必须能读取相同事实。
3. 同一模拟帧提交完整命令批次。Buy 的 argument 为 1–3，Gift 使用接收席位，Pick 使用从 0 开始的格号。Open、Gift 引用令牌编号，Pick、Reroll 还须带当前展示版本。UI 只查看己方数据，引用不能跨帧保留。关闭面板不传命令。
4. `WorldPort::tryCommit` 原子应用资金差额、区域维修与侦察请求，拒绝时必须没有任何副作用。FrameDriver 只在外部接受后替换会话。重复帧和跳帧均不推进，拒绝的帧可用原输入重试。每帧暂存一份可变状态以便失败时丢弃，规则定义共享。接入游戏前需测量多玩家帧耗时。
5. `query` 返回价格、最大生命、移速、火力的基点倍率。载具与步兵按类型查询，建筑定价用 Other。原生侧负责保存订单实付、按比例重算当前生命和执行修复。始终在同一原生基值上应用一次。
6. `save` 仅保存会话并附带版本、规则指纹与校验值。原生资金、单位和输入队列由调用方在同一提交边界保存。载入时先在新 CardSession 上调用 restore，成功后再交给 FrameDriver。摘要用于意外损坏检测，不能作为防作弊机制。

## 首版范围

- `Effect` 每个处理器只绑定一张卡，数值在 [Effects.cpp](effects/Effects.cpp)。INI 支持品质、正整数权重、开局优先、推荐、硬前置、任选、进化及互斥。首版按品质、开局偏好和最近路线抽取，其余用基础权重。尚未加入全量阵营映射、时机权重和落后升档。
- 侦察补位按通用卡 §6.2 发出起点与扇区两项请求。仍需引擎侧执行地图揭示，八种主战术尚未接入。
- 回放测试比较两个独立实例的状态。尚无网络传输、AI、游戏面板、原生存档流或 Starfall DLL。后续接入使用相同 FrameDriver，并在双端验证一帧内的事件顺序和资金提交。
