# patches —— 对上游 Starfall 的最小改动

这里存放 `git apply` 级别的补丁，每个补丁只做一件事，便于上游升级时逐个 rebase。
基线固定为 Starfall `661d1847a101a5b42f8a65a8e11c774df09e6afd`（见 [third_party/README.md](../third_party/README.md)）。

**当前状态：R02 已生成并实测 0001 / 0002 / 0004 / 0005 / 0006。** `tools/build_runtime.cmd` 会在 `build/runtime/src-integrated` 按文件名顺序逐个 `git apply --check` → `git apply`，再编译出 `HEXCore.dll` / `HEXCore.mix`。0003 经评审后保留模块、不裁剪，见下。

## 0001-relax-exe-crc-gate

- 位置：`src/Starfall.cpp` 的 `SYRINGE_HANDSHAKE`
- 现状：`if(info->exeCRC != 0x54CC0A13) return E_FAIL;`
- 改为：白名单 `0x54CC0A13`（原版 YR 1.001）与 `0x1B499086`（本机 MO 3.3.6 的换壳 `gamemd.exe`）；每次握手向日志写入 `handshake version=0.48 exeCRC=0x... accepted|rejected`，未知 CRC 仍拒绝
- 验收：日志中可看到实际 `exeCRC` 与放行记录（本机实测 `exeCRC=0x1B499086 accepted`）

## 0002-detach-taction-hook

- 位置：`src/Starfall.cpp` 的 `DEFINE_HOOK(0x6DD8B0, SF_MapAction, 6)`
- 改为：`extern "C" __declspec(dllexport) DWORD __cdecl HEXCore_OnTAction(REGISTERS* R)`，函数体逻辑不变
- 验收：接入版导出表新增 `HEXCore_OnTAction`、移除 `SF_MapAction`（实测导出数 303 → 303，新增/移除各 1）；C01 的 `HEXBridge.dll` 需按其返回值转发（命中 9600–9602 时返回 `0x6DD910`，其余返回 0）

## 0003-trim-modules（评审后保留模块，未生成补丁）

- 计划：去掉 `modules\ActSp\*`、`modules\ArtSp\*`、`modules\Logistics\*` 与相关 `.cpp`
- 检查结论：`src/runtime/Savegame.inc` 的存档入口仍调用 `saveLogistics / loadLogistics / saveUnitOrders / saveDecoys / ActSp::save / ActSp::load` 并包含 `modules/ActSp/*Save.inc`、`modules/Logistics/Save.inc`；`src/Starfall.cpp`、`CombatHooks.inc`、`PassiveActions.inc` 等有 80+ 处直接引用。裁剪需同步改存档流版本与大量调用点，按 R02 方案“保留所需依赖”，本轮不裁剪，待卡片运行时稳定后另行评估。

## 0004-rename-hexcore

- 位置：`build.cmd`、`src/BuiltinAssets.cpp`、`src/ConfigText.cpp`、`src/PassiveTypes.h`、`src/ResearchAudio.h`、`src/runtime/PassiveActions.inc`、`src/runtime/PassiveStates.inc`、`src/runtime/Savegame.inc`
- 改为：产物 `HEXCore.dll` / `HEXCore.mix`；日志 `HEXCore.log` 与 `HEXCore:` 前缀；内置资源读取 `HEXCore.mix`
- 保持不变：配置字段名 `Starfall.*`、配置路径 `Starfall.ini`、存档流名 `Starfall.Passives`
- 验收：接入版导出与日志无 `Starfall.mix` / `Starfall.log` 引用，部署为 `HEXCore.dll` + `HEXCore.mix` 可正常读取内置资源

## 0005-disable-upstream-research

- 位置：`src/runtime/PassiveRegistration.inc` 的 `readSkills()`、`src/Starfall.cpp` 的 `SF_MapPassiveBindings`
- 改为：读取配置后强制 `Research::enabled=false`、清空 `Research::options` / `grantPresets` / `ActionSequence::mapScripts`、`ResearchLab::setGlobalEnabled(false)`；地图规则剔除 `starfall.testlab`；写入启动日志 `loaded version=0.48 config=<Starfall.ini 路径> assets=HEXCore.mix`
- 保留：被动/状态/存档/战斗事件采集与 `ResearchUI` 绘制代码（后续卡片面板复用）
- 验收：上游示例科研选项、地图脚本奖励与试验场入口关闭；`HEXCore.log` 记录版本、配置路径与资源名

## 0006-log-scenario-lifecycle

- 位置：`src/Starfall.cpp` 的 `SF_ScenarioStart`
- 改为：场景启动时写入 `HEXCore: scenario start`
- 验收：测试副本自动开局日志出现 `scenario start`，退出重开后追加一组新记录，无崩溃

## 已知环境约束（R02 实测）

- MO 3.3.6 自带 `Syringe.exe` 0.7.3.0 mo 不支持同址钩子链（Ares 3.0 与 Starfall 0.48 有 18 处同址钩子）及指令重定位 / ESP / ZF 特性；使用该加载器即使未改动上游 Starfall 0.48 也会在开局阶段崩溃。隔离验证使用 [SyringeEx](https://github.com/Phobos-developers/SyringeEx) v0.1.0.4（支持显式 `-i=`、`--args=`、`--nodetach` 与同址链式钩子）。正式部署是否随包提供 SyringeEx 待定。
- 本机 MO 的 Ares 为 3.0 r20.333.289（非 3.0p1），Starfall 日志记录 `unsupported Ares permanent mind-control guard`，仅跳过该适配，不影响加载与场景启动。
