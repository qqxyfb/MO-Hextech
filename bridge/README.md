# HEXBridge —— 独立冲突桥

一个**只做冲突转发、不含任何玩法逻辑**的小 DLL。存在的唯一理由：让 `HEXCore` 与
`MO_ExperienceEnhancements`（MOEE）能不修改对方二进制地共存。

## 问题

两个扩展都挂钩同一地址 `0x6DD8B0`（`TActionClass::Execute`，6 字节）：

| 扩展 | 触发条件 | 行为 |
|---|---|---|
| MOEE `src/sidebar/SidebarSkin.cpp:429` | `ActionKind == 900` | 切换侧栏皮肤 |
| Starfall `src/Starfall.cpp:2181` | `ActionKind ∈ {9600, 9601, 9602}` | 科研授予 / 地图脚本 |

`Syringe` 对同一地址只保留**最后一条** hook（目录扫描顺序，后挂钩者覆盖先挂钩者），
被覆盖的一方**静默失效**、不报错、不崩溃 —— 表现为"某个设置突然不生效"。

## 方案

```
HEXCore.dll    : 去掉自己 0x6DD8B0 的声明 → 导出 HEXCore_OnTAction(void* regs) -> DWORD
HEXBridge.dll  : 独占 0x6DD8B0，按序转发：
                 1) MOExperience.dll 的 TAction_UISkin（MOEE 原样，未改动）
                 2) HEXCore.dll 的 HEXCore_OnTAction
                 3) return 0  → 引擎原流程继续
```

两个被调方都遵守"不修改原函数流程、返回 0"的约定，且触发键值集合互斥（900 vs 9600–9602），
顺序转发仍需在目标版本验证。

## 自检与失败保护

- 启动时探测两个导出；**都探测不到就不挂钩**（例如用户换回了官方 Starfall 发行版，它自己会挂钩），
  并在日志写明原因 —— 避免"桥 + 上游自挂钩"造成双向覆盖。
- 不读写任何玩法状态。出问题删掉本 DLL 即可，两边回到"谁后挂钩谁生效"的原始行为，仍能运行。
- 缺失任一被调方 → 只转发存在的一方，不报错。

## 待办

进度统一登记在[项目待办 C01、C02](../docs/01_项目待办与开发进度.md)。上文为目标设计，目前尚无桥接 DLL。

- [ ] 先核实目标版本的导出、加载顺序和入口归属。记录缺失任一组件时的实际行为，验证失败时不声明兼容。

- [ ] `bridge.c`：`.syhks00` 段声明（16 字节/条：`{addr, size, 导出名指针, 0}`）+ 转发实现
- [ ] 构建脚本（MinGW，与 MOEE 同工具链；或直接复用 MSVC，见实施方案 P0）
- [ ] 四种组合验证：只有 HEXCore / 只有 MOEE / 两者 + 桥 / 两者无桥
