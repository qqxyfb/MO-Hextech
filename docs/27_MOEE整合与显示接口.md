# MO-Hextech 整合版

**焚风 v1.2 开发测试**　foehn-03-qa-full 开放 90 张测试候选，其余 7 张关闭。foehn-03-full 默认关闭焚风测试卡。两包都可以独立覆盖原游戏目录，选择其中一包即可。请先在本地新开遭遇战。下文旧版的联机测试结论不覆盖焚风卡，焚风尚未完成原生读档、双人同步和逐卡验收。

**关闭游戏和客户端，将 ZIP 全部内容解压到 `MentalOmegaClient.exe` 所在目录，合并同名文件夹并选择覆盖。** 重新打开客户端即可，无需运行脚本。

适用于《心灵终结》3.3.6。覆盖包包含 `SyringeEx.exe`、启动配置和适配版 MOEE。原版 `Syringe.exe` 会保留。联机请所有玩家使用同一版本。

直接覆盖不会自动备份。如已有 `SyringeEx.exe`，请先备份该文件。若需保留自定义设置，请先备份 `Resources\ClientDefinitions.ini`、`HEXCore.ini`、`MOExperience.ini`。完整回退还需备份原有的 `HEXCore.dll`、`HEXCore.mix`、`MOExperience.dll` 和 `MOExperienceResources` 下的 `zh-CN.ini`、`en-US.ini`。卸载时恢复备份，仅删除本次新增的文件。`MO-Hextech` 子目录存放说明、许可和校验清单。

若出现“Error launching SyringeEx.exe”，先关闭客户端。在资源管理器中显示文件扩展名，核对 `MentalOmegaClient.exe`、`gamemd.exe`、`SyringeEx.exe` 位于同一层。包内启动器为 1,127,424 字节，文件版本 0.1.0.4。请勿把旧版 `Syringe.exe` 改名。若仍报错，请保留本次 `Client\client.log` 中的 `Launch executable`、`Launch arguments` 和随后几行错误，分享时遮盖个人路径和地址。

## 音效和升级

本版把六个选卡和提示音统一放在 `MO-Hextech/Audio/`。删除这个子目录可停用这些声音。升级旧版后，游戏根目录下的 `appear_all.wav`、`appear_notify.wav`、`select_common.wav`、`select_rare.wav`、`select_epic.wav`、`select_prismatic.wav` 不再使用，确认属于旧版插件后可移走。完整卸载还需按上文还原启动配置及插件文件。

护盾条跟随原生血条，选中单位或把鼠标移到单位上时显示，移开并取消选择后隐藏。单选单位时，左下角属性栏以青色「+数值」显示剩余护盾，铁幕保护以紫色秒数显示。两者同时存在时优先显示护盾，悬浮属性栏可分别查看护盾和铁幕。无护盾时沿用原有生命和经验显示。

焚风「顺风航线」需要开启两座己方旋塔。分别选中旋塔，按部署键（默认 D）开关，也可按 Ctrl+Alt+R。开启两座后航道生效。关闭任意一端即可换塔。单选铁骑兵或巨人克星并按住 Ctrl 可查看射程，蓝圈为对地、青圈为对空。请同时覆盖 HEXCore.dll 和 MOExperience.dll。

候选卡悬停显示完整说明，内容超过屏幕时用滚轮翻页。超时空矿车·极限 III 仅对手动采矿指令尝试传送，自动寻矿和普通移动沿用原版。

## 盟军测试版第二次修订

选卡使用原创立体声冲击与和弦。欧盟获得圣骑士·量产并拥有运作中的盟军战争工厂后，检查侧栏能否直接训练圣骑士。空军指挥强化请测试满载机场继续生产第 5 至第 8 架、返航与重新装弹。日志中可查找 `paladin house=` 和 `runway`。

## 盟军测试版检查项

本版尚待游戏内和双机验收。请分别选择普通、稀有和炫彩卡，确认只有本人选卡成功时听到对应音效。右上角显示下次定时发卡时间和科技条件。盟军空军指挥部连续运作五分钟发放第一档科技卡，购买①也使用该建筑。
检查亡语动画、陆地资金箱拾取和战争巨兽的英雄上限。英雄上限增加一个，史诗单位另享造价减免。

## 联机验收

**hx3y 联机测试**　所有玩家使用相同的 beta.4 整合包、配置和地图。先建无观察者的私人房，至少两位真人，允许加电脑。游戏原生事件队列回送操作后才结算，等待期间无需重复点击。请勿混装旧版或邀请未安装插件的玩家。已完成双机实测。

联机已开放全部 62 张通用卡，与单机共用完整通用池（含新增卡：固若金汤、超武权柄、赛博格计划、不动如山、万象摹本）。阵营限定（战机相关卡排除焚风）由核心按席位判定；目标卡、事件卡与许可卡均通过联机命令/事件同步执行。

1. 双方选不同阵营进图，各自检查游戏目录的 `HEXCore.log`。`net ready` 的帧和签名应一致。`network-signature` 表示配置、种子或席位不一致，`network-timeout` 表示 450 帧内未收齐握手，本局停用卡片。
2. 同时打开、重抽、选卡，按住 `~` 查看双方记录。建好 T2 后双方购买第一档，确认各扣 7500，排队多次选择，观察电脑后续选牌。
3. 双方核对 `cmd frame` 和相同帧的 `net digest`，对照现金及单位属性。摘要只覆盖卡片会话。发生不同步时，在开下一局前分别保留 `HEXCore.log` 和 `HEXCore-HX3.facts`，注明谁是房主、最后一次操作和游戏时间。

## 在游戏中验证

通过 `MentalOmegaClient.exe` 进入单人遭遇战，点击右上角选卡入口或按 Ctrl+Alt+H。选「步兵体格」后，单选盟军大兵，悬停左下角单位面板。原始上限 135，提升 10% 后取整为 148，满血显示 `148 (+13)`。受伤时左列为当前值、实际上限和额外点数，右列保留老兵与护甲折算。单元格宽度不足时只列当前值，详情仍可悬停查看。若未显示，请检查 `MOExperience.ini` 的 `[UnitPanel] Enable=1` 和 `[Features] ToolTips=1`。

`HEXCore.log` 中 `moee=1 displayV1=1` 表示检测到适配版。`moee=1 displayV1=0` 表示旧版，仅保留原来的工时文本校正。`moee=0` 表示海克斯独立运行。正式工事速成为 −20%，隔离测试的 −90% 不会随安装启用。

选择「命运重铸」后，点击「选择目标」，勾选一至两张普通卡并确认。卡面星号表示升级后数值。点击「返回候选」可以重新选择。目标超过四张时可用滚轮或翻页按钮。「节能改造」影响已有和新建建筑，基础耗电 100 的建筑选牌后显示 75，升星后显示 65。

## 开发约定

- **新增或修改卡片效果必须同时实现单机与联机**：核心结算、运行时按席位执行、`NetworkDraft` 白名单与联机命令编码、以及联机回归用例须一并完成；禁止只实现单机后留待后续补联机。
- **卡片关系与效果解耦**：不再支持升级字段（`Upgrade*`、升星、升级预留）；`Prereq`/`PrereqAny`/`EvolveFrom`/`BranchOf` 仅用于抽牌与推荐权重。自由选择（命运重铸、卡牌精炼、命运升格、镜像协议、孤注一掷、万象摹本）忽略前置/任选/进化来源，但保留互斥组、直接互斥、阵营限制与模式限制。后置卡必须独立完整，无前置卡时也须正常生效；每张可被动授予卡须通过 `standalone` 孤立运行测试。
- HEXCore 管理结算。火力和移速已写入引擎字段，沿用 MOEE 原计算。引擎生命字段采用原始上限的比例投影，MOEE 通过只读接口取得生命池的当前值、上限和基础上限。界面不调用会同步生命池的读取函数，敌方与中立的基础信息规则维持原样。
- `src/hex/integration/DisplayApi.h` 定义主线程同步调用的 C ABI。`HX_GetDisplayApiV1` 返回版本、结构大小、生命与工时函数指针。hx3p 在末尾追加可选耗电查询，先检查结构大小，旧核心仍能提供生命和工时。悬停只缩减建筑耗电，发电量不受影响。对象只在调用期间借用，接口不返回引擎对象。模块缺失、版本错误、无活动局或无生命池时沿用原生读数。双方不链接对方的导入库。
- 工时由实际类型和 MOEE 原始预估帧数按同一套分类倍率换算。整合版导出 `MOEE_HexDisplayV1`，核心跳过旧版文本校正。提示仍为估算，生产暂停、资金不足和后续供电变化会影响完工时间。
- 同一属性的新卡只需接入结算。新增展示维度需要增加通用查询并更新相应界面，不在 MOEE 中判断卡号。破坏布局的变更使用新版本入口。不得在已发布的 V1 中移动或删除字段。
- 核心使用 MSVC x86，界面使用 MinGW i686。两个 DLL 独立编译和加载。Starfall（含 YRpp）与 MOEE 源码已纳入 `third_party/` 并直接修改；`tools/build_runtime.cmd` 与 `tools/build_moee.py` 直接编译源码，不再解包临时目录或应用补丁。GCC 16 兼容改动保留在 `third_party/moee/src/sidebar/BuildQueue.cpp`（为上游生产队列函数禁用内联）。`third_party/moee/src/HexDisplay.h` 通过相对路径引用 `src/hex/integration/DisplayApi.h`。

在仓库根目录执行以下命令。固定输出目录为 `build/release`，每次清理重建；一键脚本只出包，不覆盖游戏目录。

```powershell
$env:MOE_MINGW='C:\Tools\msys64\mingw32\bin'
.\tools\make_release.cmd
```

分步构建与显式 INI 打包：

```powershell
.\tools\build_core.cmd
.\tools\build_runtime.cmd integrated
python tools/build_moee.py
python tools/build_moee.py --package-only release --ini config\HEXCore.ini
python tools/build_moee.py --package-only release-qa --ini build\release\HEXCore-qa.ini
python tools/build_moee.py --verify-release
```

`make_release.cmd` 产出正式包 `build/release/MO-Hextech-release.zip` 与 QA 包 `build/release/MO-Hextech-release-qa.zip`，两包各 22 项，并校验包内 `MO-Hextech/SHA256SUMS` 与 `HEXCore.ini` 哈希。构建覆盖包会通过 GitHub CLI 下载固定版本的 SyringeEx 并核对 SHA256；离线时可将 `Syringe-v0.1.0.4.zip` 预置到 `build/cache/`，或用环境变量 `HEX_SYRINGE_ZIP` 指向已下载的压缩包。

## 联机测试版 v0.1.0-allied-test.3

房间内所有玩家都要覆盖同一测试包并重新启动游戏。同步协议为 5。此版本关闭 MOEE 的定时对局公告，保留正常聊天。测试功能默认开放，仅用于约定好的测试房。

- 收起面板，等到卡高亮结束，点击海克斯左侧的「测试 +30」。每人每局限领一次，免费追加普通、稀有、炫彩各 10 次，按三种品质轮换。测试机会不能赠送，保留卡片前置及阵营限制。
- 开局候选包含符合前提的阵营专属卡，随机抽取。移动基地后重新展开应不发落后补正。
- 全功能战车首名乘员正常登车。第二名步兵在两格内向已载一人的己方 IFV 发出区域警戒，检查选车后的 2/2 提示和第二武器。测试时只在旁边放一辆车。
- 火控网络选中穹顶可见青色范围边界。超时空扩容按点击格的两个坐标偏移各 −1 至 +2 测试，目的地留空，落地后测试 75 帧免疫。原生瞄准框可能仍显示 3×3。
- 回归时保留双方 HEXCore.log，核对 power committed、drop failed、cryo house、Tanya C4 splash。记录出现弹窗或不同步的帧号，分别测试全图、空降猎犬、冷冻地雷、西风、抹除、光棱折射、间谍渗透和生产工时。

## 支援栏与反向同步（foehn-13）

请配套更新 HEXCore.dll 和 MOExperience.dll。MOEE 显示层通过显示接口 V1 追加的可选 support 回调读取当前费用、反向同步冷却。缓存保留原始价格，悬停提示、资金判断和图标明暗使用当次返回值。免费时隐藏费用行。旋塔迁址、猎手护甲、角斗邀请和顺风航线的一次免费布塔沿用实际扣款判定。按原价扣款后返还部分费用的其他技能仍按原价检查资金。

持有织机直连时，在支援栏点击反向同步，再左键选区，右键取消。支援栏复用纳米同步图标，上方小字入口已移除。反向同步只还原半径 2.5 格内己方的同步兵，冷却 60 秒，无有效目标不扣冷却。MOEE 仅选择本机技能槽，实际换型由 HEXCore 的同步命令执行。

## 来源和授权

[SyringeEx 源码](https://github.com/Phobos-developers/SyringeEx/tree/7dbb780dfa7441f8d9b2ae89300540f1cf5f854e) 由 Phobos-developers 发布。随包保留上游许可和第三方声明。

[MO_ExperienceEnhancements](https://github.com/MagicShiba/MO_ExperienceEnhancements) 由 MagicShiba 开发。本项目按项目负责人确认的作者授权进行整合和适配，源码已纳入 `third_party/moee/` 直接维护，原始基线为 `v1.05.796`（`a529eeea932ac778df6b30516fe3b068926833ac`）。保留原作者署名。MO-Hextech 自有代码采用 LGPL-3.0-only。MOEE 的授权范围独立，不能从本项目许可推导其再分发权限。上游玩法运行时为 windswhisper 的 [Starfall](https://github.com/windswhisper/starfall)，源码位于 `third_party/starfall/`，版本和构建说明见仓库 `third_party/README.md`。
