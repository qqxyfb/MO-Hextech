# 22 帧时间与 GPU 加速立项（本分支版）

> 本文是性能优化分支 `kimi/1226-3430`（基于 `main` `33b7362`）上的立项与验收口径。
> GPT/Codex 的原始 22 文档在 `codex/frame-performance` 分支（`f478f1f`，基于 `bd9a4ab`），未直接合并到本分支；本文记录本分支实际采用的路线、开关、实测结果与边界。
> 当前真实现状、疑难复盘与后续建议见 `23_帧率优化现状疑难与建议.md`。

## 1. 立项目标与两条路线

性能目标分两类，必须分开度量、分开汇报，不能用一类收益掩盖另一类未做：

1. **降低插件对原版游戏的影响**：减少 `HEXCore` 模拟/事实采集/状态场/卡片 UI 绘制以及 `MOExperience` 显示增强在每帧预算中占用的 CPU 时间，不改变任何卡牌数值、规则、联机握手与确定性。
2. **突破原版本来的渲染能力**：原版在大规模 VXL 单位同屏时，帧时间大头不在海克斯插件，而在 `gamemd.exe` 自身的软件行扫描 blit。即使把插件开销压到 0，原版该场景帧率也不会明显提高；必须直接加速引擎原生像素拷贝路径，才能把帧率推过原版上限。

第一阶段结论：优先做**原生主力车体 blit 的精确等价 CPU 加速**，而不是直接把整条渲染管线改造成 GPU/D3D。原因：

- 实测 500 辆近景 `CONF` 时 `mapPass` 约 31 ms，而海克斯逻辑六段合计（`hex6_ms`）约 1.75–1.86 ms；只优化插件逻辑无法解决 23.8 FPS 的瓶颈。
- 车体 VXL 行绘制是 CPU 端索引色 → 16bpp 查表 + Z/ABuffer 深度遮挡写像素，直接替换其内层循环即可保持 100% 像素语义，无需重建 D3D 纹理管线、调色板与引擎表面锁模型。
- GPU/D3D 化或批处理可作为后续方向评估，但不能以改变画面语义、破坏 `PiP` 或跳过消息绘制为代价换取帧率数字。

## 2. 帧时间测量口径与开关

所有计时默认关闭，关闭时 `Perf_Now()` 返回 0、各计时分支立即返回，不向模拟状态回写任何时钟值。

### MOEE 渲染分段（`MOExperience.ini` `[Log] Perf=1`）

| 指标 | 计时边界 | 说明 |
|---|---|---|
| `mapPass` | 主视图 `RenderEntrySwap` 换面后 → `AfterMapC` 入口 | 原版地图三趟与单位/地形绘制的核心区间，不含 MOEE 后续天气/PiP 处理 |
| `aftermap` | `AfterMapC` 内 MOEE 还原/天气/呈现处理 | 沿用 MOEE 原埋点 |
| `mapUI` | `AfterMapC` 末尾 → `MOExperience_MessageDrawHook` | 地图后 UI/小地图等引擎绘制段 |
| `msg` | `MsgDrawBody` 执行段 | 沿用 MOEE 原埋点 |
| `frameGap` | `MessageDrawHook` 末尾 → 下一次主视图 `RenderEntrySwap` | 含 `0x4F4583` `SF_ResearchDraw`（海克斯卡片面板 `drawPanel`、`SonicRipple`、`ActiveHUD` 等，见其探针 `uiDrawUs`）与引擎呈现段 |

- 新增埋点位于 `third_party/moee/src/perf/ViewTiming.h`（`ViewTiming` 状态机配对），槽位 `PF_MAP_PASS / PF_MAP_UI / PF_FRAME_GAP` 追加在 `GdiText.h` 枚举尾部。
- **PiP 边界处理**：与 GPT 原版不同，本分支**没有**采用 `if (PiP_InRender()) return 0;` 跳过消息绘制的行为改动；只在 `!PiP_InRender()` 时对 `mapPass/mapUI/frameGap` 计时配对（`mainView` 判断），PiP 期间正常走原绘制逻辑，`Perf_Frame` 末尾清配对标记或跨段不配对不会污染分位数（见 `ViewTiming` 单元测试）。
- `FrameTimes`（`third_party/moee/src/perf/FrameTimes.h`）：帧间隔按 50 µs 一档存入 5000 桶（0～250 ms）及 1 个溢出桶，1 秒窗口输出：
  `f=`（窗口帧数，保持原语义）、`fmed=`、`p50us=`、`p95us=`、`p99us=`、`maxus=`、`gt33ms=`、`gt50ms=`、`gt100ms=`、`gt250ms=`（最后 250 ms 以上溢出桶计数）。
- 汇总脚本：`python tools/frame_report.py <日志或目录>`（测试 `python tools/test_frame_report.py`）。

### HEXCore 逻辑分段（环境变量 `HEX_PERF=1`）

- 实现在 `src/hex/starfall/FramePerf.h`（常驻 `FILE*`、每 120 个采样帧 `fflush` 一次；`HEXCore.log` 追加写）。
- 每 120 帧输出一行：
  `HEXCore: PERF end=<逻辑帧> frames=120 maxObjects=<采样对象数> avgUs sample=.. track=.. extra=.. advance=.. stats=.. tail=..`
- 六段之和即汇总中的 `hex6_ms`（ms/采样帧），用来区分“插件逻辑耗时”与“引擎渲染耗时”。
- 联机/单机确定性：以上计时只写本地日志，从不把时钟值写进 `CardSession`、`Facts` 或任何同步随机输入。

## 3. 瓶颈定位依据（已实机采样）

实验环境：隔离目录 `F:\hx-perflab`（根目录 `.hex-isolated` 标记），`1920×1080`，`GameSpeed=1`，种子 `386989446`，挑战-终结 4 AI，`Side=11`，云影默认配置。单位由测试脚本在 `(177,170)` 周围紧密放置 500 辆 `CONF`（固定朝北，消除朝向抖动），近景阶段 `near_start->near_end`。

- 干净基线（无行钩构建 `A1`）：近处 `mapPass` **30.909 ms**、FPS **24.044**、`frameGap` **9.658 ms**、HEXCore 逻辑 `hex6_ms` **1.808 ms**、`>50 ms` 长帧每分钟 **117.03**（占比 8.11%）。与 GPT 22 报告的 `mapPass≈31.16 ms`、FPS≈23.76 一致。
- 镜头移开到 `(137,130)` 远离密集车队后：`mapPass` 约 **2.6 ms**、FPS 约 **61–62**（引擎帧率上限附近）。
- 机制探针（`HEX_RENDER_PROBE=1`，仅 `HEX_TEST_INPUT` 构建）确认：
  - `0x4373B0` 是 `Surface` 非虚扫描线 blit 入口（`ret 0x28`，10 个栈参数），单位车体像素经它进入 `ConvertClass` 的 blitter 虚表调用；`tint==0` 走 `Blit_Copy`（vtable `+4`），`tint!=0` 走 `Blit_Copy_Tinted`（vtable `+8`）。
  - `0x4373B0` 的调用者中 `DrawObject`（`0x73B140`）返回地址 `0x73B44B` 占 **约 92%**（其余 `0x73B37C`/`0x73B3EA` 少量）。
  - `ConvertClass` 布局：`BytesPerPixel` 在 `+4`，`Blitters` 指针数组从 `this+8` 起，槽 `i` 位于 `this + 8 + 4*i`。**槽 36 在 `+0x98`**，其对象 vtable 为 `0x7E56F0`，`Blit_Copy`（vtable `+4`）地址为 **`0x494B60`**。（槽 37 才是 `+0x9C` / `0x7E56D8` / `0x494D90`；排查初期曾把槽位地址读错一行，后由探针虚表直方图纠正。）

## 4. 突破原生渲染的方案：槽 36 `Blit_Copy`（`0x494B60`）精确等价加速

### 原生函数精确语义（按 `gamemd.exe` `0x494B60..0x494C37` 反汇编核对）

- 调用约定：`__thiscall`（`ecx=this`），8 个栈参数，`ret 0x20`：
  - `[esp+4]` `dst`（`WORD*` 目标行指针）、`[esp+8]` `src`（`BYTE*` 索引像素）、`[esp+12]` `n`（像素数 `int`）、`[esp+16]` `zval`（`int`）、`[esp+20]` `zbuf`（`WORD*`）、`[esp+24]` `abuf`（`WORD*`）、`[esp+28]` `alvl`（光照级别 `int`）、`[esp+32]` `warp`（未读）。
- 光照行与调色表：
  - `level = min(254, (261 * max(0, alvl)) >> 11)`（32 位算术右移 `sar 0xb`；`bodyBlitCore` 用 `uint32_t` 乘法后转 `int32_t` 右移严格一致，`eligible` 限制 `alvl∈[-65536, 8000000]` 不溢出）。
  - `lightRow = [this+8] + (level << 9)`（字节地址，每个级别 512 字节 = 256 个 `WORD`）。
  - `outTable = [this+4]`（16 位输出查找表）。
- 每像素 `k∈[0,n)`：
  1. 读 `zb = uint16(zbuf[k])`，若 `zval >= (int)zb`（有符号 `jge`）则跳过；
  2. 若 `src[k] == 0` 则跳过（原生先查 z 再查 src，两者均为纯读取无副作用，顺序不影响结果）；
  3. 否则写 `dst[k] = outTable[ uint16(lightRow[abuf[k]*2 字节]) | src[k] ]`。
- 缓冲区推进与回绕：每像素 `zbuf`、`abuf` 指针 `+2`，`dst` 指针 `+2`、`src` 指针 `+1`；随后比较新指针与 `BufferTail`（`cmp` + **无符号 `jb`** 不跳则减 `BufferSize` 回绕）：
  - `ZBuffer::Instance` 全局指针在 `0x887644`，`BufferTail` 在对象 `+0x1C`，`BufferSize` 在 `+0x20`；
  - `ABuffer::Instance` 全局指针在 `0x87E8A4`，`BufferTail` 在 `+0x1C`，`BufferSize` 在 `+0x20`。
- 全函数对 `src`、`zbuf`、`abuf` 只读，只写 `dst`（合成自检显式比对 `zbuf`/`abuf` 前后不变验证这一点）。

### 快速内核 `bodyBlitCore`（`third_party/starfall/src/FastVxlBlit.h`）

- SSE2 每次读 16 字节 `src` 与全零向量比较生成 `movemask`：
  - 全零（`0xFFFF`）直接跳过整块，省去 16 次标量分支；
  - 全非零逐像素处理；
  - 稀疏非零用 `_BitScanForward` 只遍历非零像素位（VXL 边缘透明像素极多，收益主要来自这里）。
- 内层像素语句与原生完全相同的整数索引与查表，不近似、不丢像素、不改光照色阶。
- **回绕等价边界**：原生在第 `k` 个像素读完后检查 `p + 2*(k+1) >= tail`（无符号）并回绕；因此第 `k` 个像素读到未回绕地址的条件由 `noWrapSpan` 严格保证：`p <= tail` 且 `tail - p >= 2*n`（另外要求 `n∈[1,65536]`）。不满足 `noWrapSpan` 或其他 `eligible` 条件的行直接 `return false` 走原生函数，行为 100% 原生。
- 命中快速路径后，Syringe 钩子 `SF_FastVxlBlit36`（`0x494B60`，钩长 5 字节，恰好覆盖 `8B 44 24 1C` + `53` 两条完整指令）返回本文件内的 `__declspec(naked) ret 0x20` 桩，直接按原调用约定返回调用方，不再进入原生函数体。

### 安全门控与回退（所有正式/测试构建一致）

1. **默认关闭**：不设环境变量时 `HEX_FAST_BLIT` 视为关，所有行直接走原生（只多一次 `volatile bool active` 读取）。只有显式设置 `HEX_FAST_BLIT=1` 才会尝试启用。
2. **线程安全一次性初始化**：`ensureInit()` 先用普通读取检查 `initState==2`（热路径无锁），未初始化时以 `InterlockedCompareExchange` 抢初始化权，其他并发线程在初始化期间直接拿到 `active=false` 走原生，不会并发重入自检。
3. **私有跳板调原生自检（绝不重入 Syringe 蹦床）**：`makeNativeTrampoline()` 先校验 `0x494B60` 处 5 字节等于 `8B 44 24 1C 53` 且 `0x494B65` 字节为 `0x33`（`33 DB` `xor ebx,ebx` 首字节），再用 `VirtualAlloc` 写入原 5 字节 + `E9 rel32` 跳 `0x494B65` 并改为 `PAGE_EXECUTE_READ`。直接在钩子回调里调用 `0x494B60` 原地址会重入 Syringe 共享蹦床栈导致崩栈（早期实测崩在 `0x494BBF`）。
4. **合成缓冲自检**：自检前用 `RingTailGuard` 临时把 `ZBuffer`/`ABuffer` 的 `BufferTail` 置为 `0xFFFFFFFF`（原生用无符号 `jb`，因此不触发回绕），析构无条件恢复原值。用 20,000 例（`HEX_PERF_SELFTEST=1` 时 60,000 例）覆盖边缘宽度（1/2/15/16/17/…/1024）、负/零/大 `alvl`、负/极值 `zval`、6 种透明像素密度与成段零模式、非对齐偏移，逐像素比较 `dst` 含前后 guard 带并核对 `zbuf`/`abuf` 未改动。任何不一致打印 `FastBlit selftest FAIL reason=...` 并返回失败。
5. **硬门控**：`tryBlit` 开头检查 `if (!s.active) { ensureInit(); if (!s.active) return false; }`，自检未通过时**绝不执行** `bodyBlitCore`。
6. **可选实机行对拍 `HEX_FAST_BLIT_VERIFY=1`**：自检通过后，额外对最多 **100,000 行**满足 `eligible` 的真实游戏行，在栈上双缓冲分别调原生私有跳板与 `bodyBlitCore` 比对（含 guard 带），**对拍期间真实 `dst` 一律由原生函数绘制**（`tryBlit` 返回 `false`），比对完全一致才打 `FastBlit live-verify PASS rows=100000` 并放行快速绘制；任意一行不一致立即置 `s.active=false` 永久回退原生并打 `FastBlit live-verify FAIL`。
7. **确定性边界**：该优化只改变显示像素写入位置与指令路径，不修改 `TechnoClass`、`ZBuffer`/`ABuffer` 内容（除目标 `dst` 外不写任何引擎内存）、不读取或推进模拟随机数，因此不影响联机同步。

## 5. 已验证结果与验收状态对照

| 项目 | 状态 | 说明 |
|---|---|---|
| `bodyBlitCore` 同算法早期测试驱动版（`fastBlitCore`）近景 500 `CONF` 帧率收益 | **已实机验证** | 同二进制 7 轮交替 `HEX_FAST_BLIT=0/1`：FPS 23.67~23.81 → **31.68~31.81**（+33~34%），`mapPass` ~31.5 → **~20.7 ms**（详见 `23`） |
| 早期测试驱动版 60,000 例原生机器码自检 | **已实机验证 PASS** | `B1/C1/C2/Bp1/Cp1` 日志均为 `BENCH fastblit-selftest PASS cases=60000` |
| 当前收口后的 `FastVxlBlit.h`（钩子 `0x494B60` + 私有跳板自检 + `s.active` 门控）离线编译 | **已通过** | `tools/build_runtime.cmd` 正式构建、`work/syntax_check.cmd`（含 `HEX_TEST_INPUT` 宏）`cl /c` 均通过；正式 DLL 不含测试刺激字符串 |
| 当前收口后的 `FastVxlBlit.h` 实机自检与画面/帧率验收 | **未实机复测（待用户知情的前台运行）** | 收口后未再启动游戏；开启前须前台确认 `HEXCore.log` 出现 `FastBlit init self=PASS ... active=1` 及可选 `live-verify PASS`，并检查画面无错色/残影 |

独立 D3D11 车体合成原型与实测边界见[GPU 渲染迁移评估](24_GPU渲染迁移评估.md)。以下事项仍待游戏内验证。

## 6. 后续可选方向（未实施）

1. 验证并量化当前 `FastVxlBlit` 后，处理剩余 `mapPass`（快速 Blit 后约 20.7 ms）：
   - `0x4373B0` 外层行循环：每次调用在快速 Blit 后仍约 **9.66 µs/次**（原生 30.41 µs/次），外层 `Surface` 行指针维护、循环控制与调用开销成为新大头；可评估整段/整帧批处理或更细粒度减少 `0x4373B0` 调用开销。
   - 多段染色（`tint!=0`）路径：`0x4373B0` 内走 `Blit_Copy_Tinted`（其他 vtable 槽），本阶段未改。
   - `0x4912B0` plain 调色板 blit：旧实现在实机行对拍失败已删除，重做前必须先完整反汇编核实差异（见 `23`）。
2. 降低 `frameGap`（近景约 9.6 ms）：先用探针 `uiDrawUs`（`SF_ResearchDraw` 段）与 `presentUs` 区分插件卡片 UI 绘制与引擎呈现开销，再决定是否做卡片面板脏矩形/帧缓存或文字布局缓存。注意卡片 UI 改动必须保证视觉一致，不跳过必要重绘。
3. 多卡触发重负载逻辑侧（`mixed500`/`mixed1000` 场景 + `BenchGrant` 固定卡组）：量化 `StatusFields` 空间索引、`FrameTypeCache`、矿车/型号缓存的实际收益。
