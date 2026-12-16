# patches —— 对上游 Starfall 的最小改动

这里存放 `git apply` 级别的补丁，每个补丁只做一件事，便于上游升级时逐个 rebase。
基线固定为 Starfall `661d1847a101a5b42f8a65a8e11c774df09e6afd`（见 [third_party/README.md](../third_party/README.md)）。

**当前状态：R02 已生成并实测 0001 / 0002 / 0004 / 0005 / 0006；R03 新增 0007 运行时适配钩子。** `tools/build_runtime.cmd` 会在 `build/runtime/src-integrated` 按文件名顺序逐个 `git apply --check` → `git apply`，再把仓库 `src/hex/` 复制进副本并一起编译出 `HEXCore.dll` / `HEXCore.mix`（产物目录同时复制 `HEXCore.ini`）。0003 经评审后保留模块、不裁剪，见下。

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

- 位置：`src/Starfall.cpp` 的 `SF_ScenarioStart`（0x683549）
- 改为：该钩子触发时写入 `HEXCore: runtime init version=0.48 config=<Starfall.ini 路径> assets=HEXCore.mix`
- 说明：R03 实测确认 0x683549 只在进程启动、`ScenarioClass` 构造时触发一次（并非每局场景启动），因此改作运行时初始化日志；每局生命周期由 0007 的适配钩子记录
- 验收：测试副本日志出现 `runtime init version=... config=... assets=...`

## 0007-hex-runtime-adapter（R03）

- 位置：`src/Starfall.cpp` 新增 6 个钩子并包含 `hex/starfall/HexRuntime.h`；`SF_Frame`（0x55B4E1）首行调用 `HexRuntime::onFrame()`
- 钩子：`0x55D360` MainLoop → 退出检测；`0x683AB0` StartScenario（ECX=FileName、EDX=Briefing、栈 +4=CampaignIndex）→ 新局请求；`0x67E440` LoadGame → 读档请求；`0x67CEF0` SaveGame → 存档记录；`0x683EB0` PauseGame / `0x683FB0` ResumeGame → 暂停与恢复；`SF_Frame` → 每帧只读记录
- 适配器源码在仓库 `src/hex/starfall/HexRuntime.{h,cpp}`，由 `tools/build_runtime.cmd` 复制到构建副本并与核心库一起编进 `HEXCore.dll`（引擎头文件只进入适配器目录）
- 只读阶段行为：首次 `SF_Frame` 时按 `SessionClass::GameMode` / `HexCore.ini`（可选 `[HX.Match] Enabled=0/1` 开关）/ `Game::Seed` / 非中立非观察者席位映射激活或记录禁用原因；以 `Unsorted::CurrentFrame` 记录零点、重复与缺口，每 900 帧写一次摘要；暂停期间不推进计时；不改资金、单位或存档
- R04 扩展：适配器每帧采样 `BuildingClass/UnitClass/AircraftClass` 与席位状态，经 `src/hex/world/FactsTracker` 转换为 `Facts`（`active/team/balance/nodes/initialBaseKilled/losses`，对象唯一编号+代次、死亡去重、易主、初始基地、科技节点有效实例、出售/读档重建/基地车展开区分）；影子 `CardSession` 只读推进并输出状态摘要；事实序列与摘要写入游戏目录 `HEXCore.facts` 供离线回放校验
- R05 扩展：改用 `FrameDriver::advance` + `WorldPort` 提交整帧命令（每席位每帧一条；`tryCommit` 按 `Report::cashDelta` 一次扣款/发奖并写 `cmd`/`commit` 回执日志；拒绝帧不推进）；测试输入来自游戏目录 `HEXCore.testcmds`；录制格式新增 `C` 命令行
- 验收：见 [01 号待办 R03/R04/R05](../docs/01_项目待办与开发进度.md)；日志字段与实测结果记录在该条目

## 0008-hex-production-price（R06）

- 位置：`src/Starfall.cpp` 新增 `DEFINE_HOOK(0x711F46, Hex_ProductionPrice, 5)`（与 Starfall 既有 `SF_ResearchProductionPrice` 同址，由 SyringeEx 链式执行）
- 改为：`R->EAX(HexRuntime::adjustProductionPrice(R->EAX<int>(), R->EDI<HouseClass*>(), R->ESI<TechnoTypeClass*>()))`，按 `query(house, category).priceBP` 调整生产报价（步兵/载具/其他三类映射）
- 说明：`Research` 已关闭时上游同址钩子直接返回；取消订单沿用引擎 `Value` 实付。R06 实机日志已记录 `query` 变更，生产报价钩子尚待下阶段用订单实付核对

## 0009-hex-buildtime-hook（R06）

- 位置：`src/Starfall.cpp` 新增 `DEFINE_HOOK(0x4C9FB0, Hex_BuildTimeFrames, 5)`
- 改为：`R->EAX(HexRuntime::buildTimeFrames(R->ECX<FactoryClass*>()))` 并跳到 `0x4C9FEA`（`ret`），复现 `TimeToBuild()/54` 并夹在 1..255 后按 `query(house, category).buildTimeBP` 缩放
- 说明：与 `0x711F46` 价格钩子同为 R06 生产侧入口；无自动生产订单的实机脚本未触发该函数，逻辑已编译并通过 `query` 数值与核心用例核对

## 0010-hex-panel-hooks（R07）

- 位置：`src/ResearchUI.cpp`（复用既有 `SF_ResearchDraw` 0x4F4583 与 `windowMouse` 0x777627 入口）
- 改为：`ResearchDraw` 末尾调用 `HexRuntime::drawPanel()`；`windowMouse` 首行调用 `HexRuntime::panelMouse(...)` 命中面板时直接返回 true 消费输入
- 说明：上游科研入口已关闭，面板仅绘制/操作己方 `view` 的展示副本（令牌、候选格、重抽、购买档位与冷却、上次结果）；面板区域吞掉点击不穿透地图；关闭按钮/`H` 只切换显示不发送命令
- 验收：实机截图已确认面板绘制（`panel rect=812,10,288,300`）；自动鼠标点击因测试窗口 DPI/坐标映射未触发命令，待用真实窗口尺寸复核

## 已知环境约束（R02 实测）

- MO 3.3.6 自带 `Syringe.exe` 0.7.3.0 mo 不支持同址钩子链（Ares 3.0 与 Starfall 0.48 有 18 处同址钩子）及指令重定位 / ESP / ZF 特性；使用该加载器即使未改动上游 Starfall 0.48 也会在开局阶段崩溃。隔离验证使用 [SyringeEx](https://github.com/Phobos-developers/SyringeEx) v0.1.0.4（支持显式 `-i=`、`--args=`、`--nodetach` 与同址链式钩子）。正式部署是否随包提供 SyringeEx 待定。
- 本机 MO 的 Ares 为 3.0 r20.333.289（非 3.0p1），Starfall 日志记录 `unsupported Ares permanent mind-control guard`，仅跳过该适配，不影响加载与场景启动。
