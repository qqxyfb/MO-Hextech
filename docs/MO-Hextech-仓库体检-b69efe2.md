# MO-Hextech 仓库体检与补丁审查

**审查分支**　`codex/card-runtime-recovery` · [固定提交 `b69efe2`](https://github.com/qqxyfb/MO-Hextech/commit/b69efe2e8d55d010cfc5fdfe1a82fa69253df511)  
**对照基线**　`main` 的 `8e63cd5` · [两版完整差异](https://github.com/qqxyfb/MO-Hextech/compare/8e63cd57524033aaabddfc50342cbf2079b24df7...b69efe2e8d55d010cfc5fdfe1a82fa69253df511)  
**审查日期**　2026 年 12 月 21 日（北京时间）

> **建议保留现有分支，先整理游戏接入层。不要清空 `patches/`，也不建议退回 `main`。**
>
> 37 份补丁是当前构建所使用的源码改动。它们的数量不能证明 AI 把修复任务误解成了 37 个玩家增量包。作者担心的维护问题确实存在，主要表现为补丁相互依赖、同一条规则散落在多处、测试结果覆盖不到实际游戏接入。

Git 可以查明每次提交改变了什么，无法单凭提交记录判断哪些设计由 AI 自主决定，也无法确认作者电脑上有没有未提交的试验文件。以下判断限于指定提交。

## 一、这条分支把项目改成了什么样

相对 `main`，这条分支多了 **58 次提交**，涉及 **156 个文件**，文本增加 29,855 行、删除 1,976 行。统计包含源码、配置、测试、文档及生成数据。

原来的独立卡片核心仍然存在，负责抽卡、效果、购买和状态快照。新分支把卡片系统接进游戏，增加了阵营、战斗、联机和界面功能。项目从一开始就计划用小补丁接入上游，游戏规则尽量由独立核心处理。[原架构分工](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/docs/20_%E5%8D%A1%E7%89%87%E7%B3%BB%E7%BB%9F%E6%9E%B6%E6%9E%84%E8%AE%BE%E8%AE%A1%E6%96%B9%E6%A1%88.md#L64-L75) · [共享效果设计](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/docs/20_%E5%8D%A1%E7%89%87%E7%B3%BB%E7%BB%9F%E6%9E%B6%E6%9E%84%E8%AE%BE%E8%AE%A1%E6%96%B9%E6%A1%88.md#L256-L265)

| 观察项 | 实际规模 | 维护上的含义 |
|---|---:|---|
| `HexRuntime.cpp` 本体 | 3,354 行 | 同一文件处理场景、每帧推进、命令和多类游戏事件 |
| 直接或间接引入的 `.inc` | 23 份 | 这些文件在编译时拼进同一份 C++ 源码，能访问同一批全局状态 |
| 主文件与这些片段合计 | **9,642 行** | 不含头文件和图标数据。按文件拆开后，职责仍然交叉 |
| 配置中的卡片编号 | 416 个 | 不等于现在全部开放或已实测 |
| 上述运行时代码直接引用的卡号 | 300 个 | 修改卡片时往往还要查 C++ 中的特殊判断 |
| 在 `src/hex` 至少两个文件中出现的卡号 | 118 个 | 同一张卡的相关逻辑可能跨越多个模块 |

卡号按配置中的完整编号与源码中的字符串字面量匹配。这个数字反映查找成本，不能推断 300 张卡的全部效果都写死了。[运行时文件](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/src/hex/starfall/HexRuntime.cpp#L783-L793) · [卡片配置](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/config/HEXCore.ini)

### 一个具体例子，改「反向同步」的冷却要查几处

| 环节 | 当前做法 | 可定位的源码 |
|---|---|---|
| 焚风配置生成 | 写入 `ActiveCooldown=900` | [foehn_catalog.py 第 116 行](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/tools/foehn_catalog.py#L116) |
| 卡片结算 | 根据当前帧和 `card.activeCooldown` 计算可用时间 | [CardSession.cpp 第 209–216 行](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/src/hex/core/CardSession.cpp#L209-L216) |
| 游戏支援栏 | 授予技能时直接设置 900 帧 | [FoehnInfantry.inc 第 187–201 行](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/src/hex/starfall/FoehnInfantry.inc#L187-L201) |
| MOEE 显示 | 进度条总时长固定为 900 | [0093-support.patch 第 14–28 行](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/moee/0093-support.patch#L14-L28) |

几处现在都是 900，尚无证据说明当前显示已经出错。将来只把配置改成 600 帧，结算时间和进度条就可能不同步。建议让核心统一提供总时长和剩余帧，游戏支援栏和 MOEE 读取同一份结果。

另一个例子是 [AlliedPowers.inc](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/src/hex/starfall/AlliedPowers.inc#L631-L649)。文件名写的是盟军，里面却同时处理美国、中国和焚风的支援技能库存。[PanelAdapter.inc](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/src/hex/starfall/PanelAdapter.inc#L376-L382) 又判断了一遍相关卡号。共用库存算法值得保留，可以把适用技能放进统一定义，让界面直接读取计算结果。

## 二、为什么有这么多补丁

[12 月 14 日的早期设计](https://github.com/qqxyfb/MO-Hextech/blob/45e9f53a6970caf5d2edecc2245526a450415c9a/patches/README.md#L1-L5)已经规划了用补丁保存对上游源码的修改。当时还没有首批功能补丁。[项目贡献规则](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/README.md#L205-L211)也要求按职责拆分，以方便以后升级上游。随着阵营不断接入，几处相同的代码位置被反复修改，补丁之间逐渐产生顺序依赖。

| 阶段 | 代表提交 | Starfall | MOEE | 合计 |
|---|---|---:|---:|---:|
| main | [`8e63cd5`](https://github.com/qqxyfb/MO-Hextech/commit/8e63cd57524033aaabddfc50342cbf2079b24df7) | 0 | 0 | 0 |
| beta.4 | [`c4c8778`](https://github.com/qqxyfb/MO-Hextech/commit/c4c877894e0c3889bbc3aaa7c71b6c5a22d34f3d) | 13 | 3 | 16 |
| 盟军测试 | [`7aecc05`](https://github.com/qqxyfb/MO-Hextech/commit/7aecc057cd1a4d7821974e04505a4e6c603741d3) | 19 | 4 | 23 |
| 苏系快照 | [`eb60f6a`](https://github.com/qqxyfb/MO-Hextech/commit/eb60f6a5a10806b9293d3421742c619ef00907b3) | 21 | 4 | 25 |
| 最近一次修复前 | [`5d0f6b7`](https://github.com/qqxyfb/MO-Hextech/commit/5d0f6b7c8c921c3f8f8c66fd1fa7f4b58c2881b5) | 25 | 4 | 29 |
| 本次审查版本 | [`b69efe2`](https://github.com/qqxyfb/MO-Hextech/commit/b69efe2e8d55d010cfc5fdfe1a82fa69253df511) | 29 | 8 | 37 |

37 份补丁分 18 次提交加入，其中 7 份后来又被直接修改。仅最后一次提交就新增了 8 份，同时也改了自有源码。两套补丁应用完成后，与原始上游逐行比较，涉及 **21 个文件，增加 468 行、删除 66 行**。这组数字只统计上游改动，不含项目自己的 `src/hex`。

- **顶层 29 份**由 [build_runtime.cmd](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/tools/build_runtime.cmd#L70-L129) 应用到 Starfall 的干净源码副本，随后与 `src/hex` 一起编译为 `HEXCore.dll`。
- **MOEE 的 8 份**由 [build_moee.py](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/tools/build_moee.py#L16-L55) 应用到显示插件的临时源码副本，另复制接口头文件，再生成 `MOExperience.dll`。
- **完整直装包**沿用 [现有交付流程](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/docs/44_%E5%BC%80%E5%8F%91%E5%B7%A5%E4%BD%9C%E4%BA%A4%E6%8E%A5.md#L62-L88)，先构建 `integrated`，再由 `build_moee.py` [装配完整 ZIP](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/tools/build_moee.py#L88-L127)。玩家无需逐个安装源码补丁。只执行 `--package-only` 不会重编 DLL，也不会自动开启测试卡。

### 维护问题出在相邻代码被反复修改

16 份补丁改动 `CombatHooks.inc`，14 份改动 `Starfall.cpp`，两组有交叉。下面是逐份省略时实际观察到的结果。

| 单独省略 | 后续首次失败 | 两项功能为什么会互相牵连 |
|---|---|---|
| 0028 空地射程 | 0029 最小射程 | 后一份依赖前一份修改后的射程判断 |
| 0029 最小射程 | 0030 兵营出兵 | 兵营补丁用相邻的射程代码定位插入位置 |
| 0030 兵营出兵 | 0031 攻击光标 | 光标补丁用兵营回调附近的文本定位 |

这些依赖来自补丁定位代码的方式。兵营出兵和攻击光标在玩法上完全可以分开设计。

## 三、删掉会怎样

**完整应用 37 份全部成功。** 随后每次只省略一份，保留同组其他补丁的顺序，合计做了 37 次对照。

| 省略结果 | 次数 | 结论 |
|---|---:|---|
| 后续补丁无法应用 | 14 | 不处理依赖就删，会在编译前中断 |
| 其余补丁能应用，但缺少构建标记 | 1 | 顶层 0002 缺失后找不到 `HEXCore_OnTAction`，脚本将返回 49 |
| 其余补丁能应用，但最终源码不同 | 22 | 功能入口、显示或编译兼容性可能变化，不能据此认定可删 |

最值得警惕的是 [0015](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0015-hex-network.patch)。它只增加一行调用，把游戏命令交给 [receiveDraft](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/src/hex/starfall/HexRuntime.cpp#L1855-L1939)。省略它后，后续补丁和现有两项源码标记检查仍能通过，但联机选卡和部分支援命令失去了这条接收路径。

- **已经编好的 DLL** 不会因为开发目录被清空而改变。
- **清空顶层补丁** 后，[构建脚本](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/tools/build_runtime.cmd#L75-L103)会跳过整合步骤，最后仍可能返回成功。新构建目录没有本轮完整的核心产物。
- **移走整个目录** 还会丢掉 [HexDisplay.h](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/moee/HexDisplay.h#L1-L19)，即使拿已有核心继续编译 MOEE，也会遇到缺少头文件的问题。
- **希望减少文件数量** 可以保留代码再重组。隔离实验把每组补丁合成一份，在干净上游副本重放。两组共 15 + 6 个目标文件与原方案逐字节相同。该实验只验证源码等价，未在仓库中实施合并。

### 哪种情况才会把临时文件混入构建

两套脚本都会按文件名匹配 `.patch`，没有用 Git 跟踪状态筛选。如果作者本地有未提交的试验补丁，放在这些目录中也可能被应用。**这是存在于脚本中的风险，尚不能证明作者电脑上已经发生过。** 可以在仓库根目录先做以下只读核查。

~~~powershell
git status --short --untracked-files=all -- patches
git diff HEAD --stat -- patches
git ls-files --others --ignored --exclude-standard -- patches
Get-ChildItem -LiteralPath patches,patches/moee -Filter '*.patch' -File -Force |
    Sort-Object FullName | Select-Object FullName
~~~

第一条查看工作区与未跟踪文件，第二条看已跟踪文件相对当前提交的变化，第三条找被忽略的文件，最后一条查看磁盘上的实际补丁。对照本文末尾的清单时，先确认当前提交仍为 `b69efe2`。

## 四、哪些测试结论值得相信

| 入口 | 实际覆盖 | 缺口 |
|---|---|---|
| [build_core.cmd](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/tools/build_core.cmd#L15-L24) | 以 `all` 调用 [19 组核心测试](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/tests/hex/SessionTests.cpp#L3005-L3014) | 未将 `HexRuntime.cpp` 编入测试程序 |
| [CMake / CTest](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/CMakeLists.txt#L4-L32) | 单独登记 13 组 | 少了 `network`、`foehn`、`soviet`、`universal`、`standalone` 和 `capabilities` |
| [整合构建](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/tools/build_runtime.cmd#L70-L129) 与 [MOEE 打包](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/tools/build_moee.py#L16-L55) | 检查部分标记、导出和文件 | 不会自动运行上述整套核心测试 |

这是对测试入口的静态核对。即使 19 组全部通过，也不能证明游戏事件触发、支援栏显示或真实双机同步正常。

### 接入点报告已经落后于源码

游戏接入点是插件接收游戏事件的位置。仓库内的 [hooks.csv](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/reports/hooks.csv) 记录了原始上游的 322 + 70 个声明。用项目的 [源码扫描逻辑](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/tools/hook_audit.py#L68-L100) 重新扫描应用补丁后的副本，得到 **346 + 70** 个声明。两组都有一处共用位置，但已从地图动作换成主循环。[项目曾记录主循环共址](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/docs/40_%E8%8B%8F%E7%B3%BB%E5%8D%A1%E7%89%87%E6%8E%A5%E5%85%A5%E4%B8%8E%E9%AA%8C%E6%94%B6.md#L52)，单凭共址不能判定故障。

扫描器只识别两种声明形式，另有 [焚风原生接入](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/src/hex/starfall/FoehnNative.inc#L146-L199) 和 [载员方法替换](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/src/hex/starfall/AlliedOrders.inc#L42-L55) 需要单独登记。[现有工具发现冲突时会输出结果](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/tools/hook_audit.py#L175-L212)，没有自动以失败状态退出。本次只比较了源码声明。

### 测试版中有三项容易误判

1. **测试选卡默认保留。** [面板按钮](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/src/hex/starfall/PanelAdapter.inc#L21-L29) 和 [核心命令](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/src/hex/core/CardSession.cpp#L151-L164) 允许每位真人玩家每局额外获得 30 次选卡和 60 次重抽。这是 [原本就计划开放的测试功能](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/docs/27_MOEE%E6%95%B4%E5%90%88%E4%B8%8E%E6%98%BE%E7%A4%BA%E6%8E%A5%E5%8F%A3.md#L72-L76)。它还涉及联机和存档校验，正式发布前需同时限制界面与命令执行。
2. **游戏原生读档会关闭卡片功能。** 核心有快照编解码，但 [游戏读档路径](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/src/hex/starfall/HexRuntime.cpp#L1604-L1611) 明确执行 `disable("save-unsupported")`。即使关闭详细跟踪，有效对局仍会 [写入回放记录](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/src/hex/starfall/HexRuntime.cpp#L1749-L1760)。回放不能代替读档。
3. **版本说明不一致。** [包内说明开头](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/docs/27_MOEE%E6%95%B4%E5%90%88%E4%B8%8E%E6%98%BE%E7%A4%BA%E6%8E%A5%E5%8F%A3.md#L1-L9) 仍写旧版 90 张，[日志标识](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/src/hex/starfall/HexRuntime.cpp#L1695-L1699) 仍写 `hx3y`。本次实际运行 [配置生成器](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/tools/foehn_catalog.py#L146-L187)，默认配置暂缓全部 97 张焚风卡，测试配置开放 96 张候选，仅「两套军装」停发。能进入候选不等于已逐卡验收。

## 五、下一轮开发建议

| 优先级 | 具体动作 | 做到什么算完成 |
|---|---|---|
| 先做 | 固定当前提交和两套上游，建立有序补丁清单，登记接口头文件 | 缺少 0015、额外多出试验补丁、顶层目录为空或未生成新 DLL 时，构建都能失败并指出原因 |
| 先做 | 统一测试入口，更新接入点记录 | CTest 与核心测试程序覆盖同一组用例，另列需要真实游戏验证的部分 |
| 随后 | 用「反向同步」完成一次小范围整理 | 只改一处冷却值，核心、支援栏和 MOEE 同步变化，验证后恢复设计值 |
| 随后 | 把战斗、支援、显示从共享全局状态中逐步拆出 | 新增同类卡时能复用已有处理逻辑，界面无需再写一遍卡号判断 |
| 发布前 | 区分测试能力和默认玩法，自动写入构建版本 | 测试入口可统一关闭，日志、说明和实际 DLL 可以相互核对 |

不建议现在把 37 份压成两个长期维护的大补丁。合并实验只说明可以保持代码不变地减少文件数量。优先整理反复改写相邻位置的几组补丁，同时保留功能变更的可追溯性。

### 可直接交给后续 AI 的项目约束

> 修复前先定位现有实现与调用路径。游戏规则优先改在 `src/hex`，可配置的数值只维护一份。只有确需改变第三方源码时才修改 `patches/`。新增补丁必须说明现有补丁为什么不能承担、影响哪些文件、依赖哪些补丁、如何验证。临时试验文件不得放进正式构建扫描目录。每次交付完整插件 ZIP，分别报告实际编译、核心测试、包内校验和游戏内验证的结果，未执行的项目明确标注。

## 附录：37 份补丁逐项审查

两个目录分别编号。文件名链接到固定版本源码，提交号链接到首次加入该补丁的提交。第三列描述补丁作用，第四列记录单独省略时的源码结果，最后一列是静态判断的风险，未在游戏中逐项验证。

[顶层补丁说明](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/README.md#L1-L26) 只列到 0021。顶层 0003 裁剪方案未采用，旧 0009 工时补丁已移除。MOEE 的 0009 是仍在使用的耗电提示补丁。

### Starfall（29 份）

| 补丁 | 首次加入 | 作用 | 单独省略结果 | 可能影响 |
|---|---|---|---|---|
| [0001-relax-exe-crc-gate.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0001-relax-exe-crc-gate.patch) | [`584c456`](https://github.com/qqxyfb/MO-Hextech/commit/584c4563f6192f129be004e0eeaa1b4f4d77573f) | 识别两种已知游戏版本，记录加载结果 | 其余可应用，源码有差异 | 第二种已知版本会被上游拒绝，缺少诊断日志 |
| [0002-detach-taction-hook.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0002-detach-taction-hook.patch) | [`584c456`](https://github.com/qqxyfb/MO-Hextech/commit/584c4563f6192f129be004e0eeaa1b4f4d77573f) | 移开重叠的地图动作入口，改为导出函数 | 缺少必查标记 | 构建检查找不到 HEXCore_OnTAction，按脚本返回 49 |
| [0004-rename-hexcore.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0004-rename-hexcore.patch) | [`584c456`](https://github.com/qqxyfb/MO-Hextech/commit/584c4563f6192f129be004e0eeaa1b4f4d77573f) | 把资源读取、日志名等改成 HEXCore | 其余可应用，源码有差异 | 运行时仍找 Starfall.mix，和包中的资源名不匹配 |
| [0005-disable-upstream-research.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0005-disable-upstream-research.patch) | [`584c456`](https://github.com/qqxyfb/MO-Hextech/commit/584c4563f6192f129be004e0eeaa1b4f4d77573f) | 禁用上游示例科研入口与默认奖励 | 其余可应用，源码有差异 | 上游测试入口和奖励失去显式关闭措施 |
| [0006-log-scenario-lifecycle.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0006-log-scenario-lifecycle.patch) | [`584c456`](https://github.com/qqxyfb/MO-Hextech/commit/584c4563f6192f129be004e0eeaa1b4f4d77573f) | 初始化场景时记录版本与配置路径 | 其余可应用，源码有差异 | 主要损失启动诊断，并改变配置路径的初始化时点 |
| [0007-hex-runtime-adapter.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0007-hex-runtime-adapter.patch) | [`584c456`](https://github.com/qqxyfb/MO-Hextech/commit/584c4563f6192f129be004e0eeaa1b4f4d77573f) | 连接主循环、帧推进、存读档和暂停事件 | 后续 0008 无法应用 | 每帧驱动等入口缺失，后面的报价补丁也找不到位置 |
| [0008-hex-production-price.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0008-hex-production-price.patch) | [`584c456`](https://github.com/qqxyfb/MO-Hextech/commit/584c4563f6192f129be004e0eeaa1b4f4d77573f) | 调用按玩家和单位调整生产报价的逻辑 | 后续 0011 无法应用 | 生产报价失去卡片调整入口 |
| [0010-hex-panel-hooks.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0010-hex-panel-hooks.patch) | [`584c456`](https://github.com/qqxyfb/MO-Hextech/commit/584c4563f6192f129be004e0eeaa1b4f4d77573f) | 绘制卡片面板，接管鼠标输入并引入头文件 | 其余可应用，源码有差异 | 面板绘制和输入处理消失，后续引用也可能无法编译 |
| [0011-hex-production-tooltip.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0011-hex-production-tooltip.patch) | [`9167c39`](https://github.com/qqxyfb/MO-Hextech/commit/9167c39ce4b2c16bd5264a632ab51268e063770b) | 刷新生产提示框中的建造时间 | 其余可应用，源码有差异 | 排队、批量等情形下的工时提示可能失准 |
| [0012-hex-economy.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0012-hex-economy.patch) | [`26abfbf`](https://github.com/qqxyfb/MO-Hextech/commit/26abfbfacf3f07595cdfda15b5e173cb199ad6c7) | 传递建筑耗电修正与单位被击毁事件 | 后续 0020 无法应用 | 耗电计算和被击毁通知丢失 |
| [0013-hex-production-recovery.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0013-hex-production-recovery.patch) | [`ba3d3cf`](https://github.com/qqxyfb/MO-Hextech/commit/ba3d3cf7e3ce3a090fe4e6cc023a970d1e0ab777) | 接入生产限额、伤害修正和交战记录 | 后续 0021 无法应用 | 限额与伤害处理失去入口，还会影响后续补丁 |
| [0014-hex-licenses.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0014-hex-licenses.patch) | [`048442f`](https://github.com/qqxyfb/MO-Hextech/commit/048442f76382b148d45713620f1f41a8e437807f) | 检查卡片生产许可、逆向工程和特殊单位 | 其余可应用，源码有差异 | 部分已获许可的单位可能无法建造 |
| [0015-hex-network.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0015-hex-network.patch) | [`3a88aba`](https://github.com/qqxyfb/MO-Hextech/commit/3a88aba342ce01bb22835bc18f926d59936838d0) | 把原生游戏命令交给选卡和技能接收函数 | 其余可应用，源码有差异 | receiveDraft 调用消失，影响选卡同步和部分支援命令 |
| [0016-hex-protection.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0016-hex-protection.patch) | [`1a5297f`](https://github.com/qqxyfb/MO-Hextech/commit/1a5297fc246661727366a20e97de53148c2bc5f1) | 拦截工程师占领和间谍渗透 | 后续 0017 无法应用 | 「固若金汤」对应的拦截入口消失 |
| [0017-hex-crush.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0017-hex-crush.patch) | [`76ae457`](https://github.com/qqxyfb/MO-Hextech/commit/76ae457bf26376f919a8344f3d9145dc8fd495a0) | 按单位归属拦截碾压 | 其余可应用，源码有差异 | 「不动如山」的碾压保护入口消失 |
| [0018-hex-production-complete.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0018-hex-production-complete.patch) | [`5f807d9`](https://github.com/qqxyfb/MO-Hextech/commit/5f807d949b801372de473b625e6e089f41709be6) | 建筑完工时通知卡片系统 | 其余可应用，源码有差异 | 关联的建筑完工效果失去这条触发路径 |
| [0019-hex-weapon-reload-range.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0019-hex-weapon-reload-range.patch) | [`6f2dc23`](https://github.com/qqxyfb/MO-Hextech/commit/6f2dc231c4419bb012306d78c338b0d766cbfea5) | 将装填时间和武器射程接入卡片修正 | 后续 0028 无法应用 | 失去武器参数入口，后续焚风射程改动无处应用 |
| [0020-hex-cryo-blast.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0020-hex-cryo-blast.patch) | [`01c5fab`](https://github.com/qqxyfb/MO-Hextech/commit/01c5fabd2bb698542e831ae9f19ce88ca7ad9759) | 跟踪弹体发射、爆心、直接爆炸与销毁 | 后续 0021 无法应用 | 冷冻云等依赖爆心和来源的效果失去通知 |
| [0021-hex-allied.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0021-hex-allied.patch) | [`14b61a1`](https://github.com/qqxyfb/MO-Hextech/commit/14b61a18dea9364236934ee147486ec2ed6a10d4) | 连接盟军武器、支援、爆炸和传送逻辑 | 后续 0022 无法应用 | 多种盟军效果和其他阵营复用的武器逻辑受影响 |
| [0022-hex-native-combat.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0022-hex-native-combat.patch) | [`eb60f6a`](https://github.com/qqxyfb/MO-Hextech/commit/eb60f6a5a10806b9293d3421742c619ef00907b3) | 处理隐蔽开火、抹除、辅助武器和死亡效果 | 其余可应用，源码有差异 | 对应原生战斗分支缺失，部分死亡效果可能恢复触发 |
| [0023-hex-soviet.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0023-hex-soviet.patch) | [`eb60f6a`](https://github.com/qqxyfb/MO-Hextech/commit/eb60f6a5a10806b9293d3421742c619ef00907b3) | 接入苏系供电、部署、驻军和额外攻击 | 后续 0024 无法应用 | 反应堆加成、部署指令和部分攻击效果失去入口 |
| [0024-hex-soviet06.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0024-hex-soviet06.patch) | [`5f6a688`](https://github.com/qqxyfb/MO-Hextech/commit/5f6a6880a03455ff84bacaab340e1e0ba8caee39) | 在射击流程中加入额外齐射判定 | 后续 0025 无法应用 | 重复齐射路径消失，后续焚风副弹补丁失去上下文 |
| [0025-hex-foehn.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0025-hex-foehn.patch) | [`5f6a688`](https://github.com/qqxyfb/MO-Hextech/commit/5f6a6880a03455ff84bacaab340e1e0ba8caee39) | 接入焚风副弹目标选择与伤害计算 | 其余可应用，源码有差异 | 副弹发射与单独伤害计算入口消失 |
| [0026-hex-foehn-projectiles.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0026-hex-foehn-projectiles.patch) | [`5f6a688`](https://github.com/qqxyfb/MO-Hextech/commit/5f6a6880a03455ff84bacaab340e1e0ba8caee39) | 发射时通知焚风弹体处理逻辑 | 其余可应用，源码有差异 | 弹体发射时不再调用 foehnProjectile |
| [0027-hex-foehn-impact.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0027-hex-foehn-impact.patch) | [`fa7629c`](https://github.com/qqxyfb/MO-Hextech/commit/fa7629c8eae78d336f96cbb3e5b39f608649dd3b) | 记录并清理焚风爆炸来源 | 其余可应用，源码有差异 | 部分爆炸效果无法通过这条路径跟踪归属 |
| [0028-hex-foehn-range.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0028-hex-foehn-range.patch) | [`b69efe2`](https://github.com/qqxyfb/MO-Hextech/commit/b69efe2e8d55d010cfc5fdfe1a82fa69253df511) | 按实际武器与空地目标修正射程 | 后续 0029 无法应用 | 空地射程判断丢失，同时破坏后续定位 |
| [0029-foehn-minimum.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0029-foehn-minimum.patch) | [`b69efe2`](https://github.com/qqxyfb/MO-Hextech/commit/b69efe2e8d55d010cfc5fdfe1a82fa69253df511) | 接入卡片对最小射程的修正 | 后续 0030 无法应用 | 「远岸测距」的最小射程调整失去入口 |
| [0030-foehn-barracks.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0030-foehn-barracks.patch) | [`b69efe2`](https://github.com/qqxyfb/MO-Hextech/commit/b69efe2e8d55d010cfc5fdfe1a82fa69253df511) | 在步兵离开兵营时触发处理 | 后续 0031 无法应用 | 部分出厂和集结逻辑失去入口 |
| [0031-foehn-beacon.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/0031-foehn-beacon.patch) | [`b69efe2`](https://github.com/qqxyfb/MO-Hextech/commit/b69efe2e8d55d010cfc5fdfe1a82fa69253df511) | 为西风引导的目标提供攻击光标 | 其余可应用，源码有差异 | 追踪中的引导目标可能无法用预期光标点选 |

### MOEE（8 份）

| 补丁 | 首次加入 | 作用 | 单独省略结果 | 可能影响 |
|---|---|---|---|---|
| [0001-display.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/moee/0001-display.patch) | [`5fc20dd`](https://github.com/qqxyfb/MO-Hextech/commit/5fc20dd23e3901bd72443531f9e2cd9a47d0718b) | 读取生命与工时，导出显示接口标记 | 后续 0092 无法应用 | 后续护盾补丁失败，单独去掉接口也无法通过导出检查 |
| [0002-gcc16.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/moee/0002-gcc16.patch) | [`5fc20dd`](https://github.com/qqxyfb/MO-Hextech/commit/5fc20dd23e3901bd72443531f9e2cd9a47d0718b) | 隔离生产队列函数，适配 GCC 16 编译 | 其余可应用，源码有差异 | 相关编译器可能再现编译兼容问题 |
| [0009-power.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/moee/0009-power.patch) | [`26abfbf`](https://github.com/qqxyfb/MO-Hextech/commit/26abfbfacf3f07595cdfda15b5e173cb199ad6c7) | 在提示框中显示修正后的建筑耗电 | 其余可应用，源码有差异 | 耗电提示回到上游计算方式 |
| [0090-quiet-chat.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/moee/0090-quiet-chat.patch) | [`36e62ac`](https://github.com/qqxyfb/MO-Hextech/commit/36e62acfa5c2687f7def043bf3df27b2f64df624) | 关闭 MOEE 定时对局公告 | 其余可应用，源码有差异 | 定时公告的轮询恢复，普通聊天不在此改动内 |
| [0091-foehn-range.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/moee/0091-foehn-range.patch) | [`b69efe2`](https://github.com/qqxyfb/MO-Hextech/commit/b69efe2e8d55d010cfc5fdfe1a82fa69253df511) | 读取调整后的对地与对空射程 | 其余可应用，源码有差异 | 射程圈可能与实际判定不一致 |
| [0092-shield.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/moee/0092-shield.patch) | [`b69efe2`](https://github.com/qqxyfb/MO-Hextech/commit/b69efe2e8d55d010cfc5fdfe1a82fa69253df511) | 在单位面板显示护盾与铁幕剩余时间 | 其余可应用，源码有差异 | 面板丢失数值展示，护盾结算仍由核心处理 |
| [0093-support.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/moee/0093-support.patch) | [`b69efe2`](https://github.com/qqxyfb/MO-Hextech/commit/b69efe2e8d55d010cfc5fdfe1a82fa69253df511) | 更新支援栏实时费用与反向同步冷却 | 其余可应用，源码有差异 | 费用、可用状态和倒计时可能与实际结算不符 |
| [0094-reverse-cameo.patch](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/patches/moee/0094-reverse-cameo.patch) | [`b69efe2`](https://github.com/qqxyfb/MO-Hextech/commit/b69efe2e8d55d010cfc5fdfe1a82fa69253df511) | 给反向同步复用纳米同步图标 | 其余可应用，源码有差异 | 反向同步可能显示占位图，换型逻辑仍在核心 |

## 核查范围与复现基准

- 项目提交为 `b69efe2e8d55d010cfc5fdfe1a82fa69253df511`。固定上游为 Starfall `661d184`、YRpp `8d7e43e`、MOEE `a529eee`。[版本记录](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/third_party/README.md#L1-L25) · [构建脚本中的固定提交](https://github.com/qqxyfb/MO-Hextech/blob/b69efe2e8d55d010cfc5fdfe1a82fa69253df511/tools/build_runtime.cmd#L12-L14)
- 已在独立副本完成完整补丁应用、37 次单独省略、合并前后逐字节比较、卡池配置生成及源码声明扫描。当前打包函数使用临时占位产物验证了 22 个文件路径和 21 项内部校验，未取得交接记录中的原始 `foehn-13` 测试包。
- 未编译两份插件 DLL，未运行 C++ 测试、游戏或双机联机。没有修改原仓库。所有建议均为供作者评估的后续工作。
