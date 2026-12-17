# MO-Hextech 整合版

**关闭游戏和客户端，将 ZIP 全部内容解压到 `MentalOmegaClient.exe` 所在目录，合并同名文件夹并选择覆盖。** 重新打开客户端即可，无需运行脚本。

适用于《心灵终结》3.3.6。覆盖包包含 `SyringeEx.exe`、启动配置和适配版 MOEE。原版 `Syringe.exe` 会保留。联机请所有玩家使用同一版本。

直接覆盖不会自动备份。如已有 `SyringeEx.exe`，请先备份该文件。若需保留自定义设置，请先备份 `Resources\ClientDefinitions.ini`、`HEXCore.ini`、`MOExperience.ini`。完整回退还需备份原有的 `HEXCore.dll`、`HEXCore.mix`、`MOExperience.dll` 和 `MOExperienceResources` 下的 `zh-CN.ini`、`en-US.ini`。卸载时恢复备份，仅删除本次新增的文件。`MO-Hextech` 子目录存放说明、许可和校验清单。

若出现“Error launching SyringeEx.exe”，先关闭客户端。在资源管理器中显示文件扩展名，核对 `MentalOmegaClient.exe`、`gamemd.exe`、`SyringeEx.exe` 位于同一层。包内启动器为 1,127,424 字节，文件版本 0.1.0.4。请勿把旧版 `Syringe.exe` 改名。若仍报错，请保留本次 `Client\client.log` 中的 `Launch executable`、`Launch arguments` 和随后几行错误，分享时遮盖个人路径和地址。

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
- 核心使用 MSVC x86，界面使用 MinGW i686。两个 DLL 独立编译和加载。构建脚本从固定提交解包到临时目录，只应用 `patches/moee` 下的补丁。GCC 16 的兼容补丁仅为上游生产队列函数禁用内联。上游工作树不受影响。

在仓库根目录准备 Starfall、YRpp 和 `repos/MOEE` 后执行以下命令。已有构建目录时选一个新名字。构建名只是输出目录名。

```powershell
$env:MOE_MINGW='C:\Tools\msys64\mingw32\bin'
.\tools\build_core.cmd
.\tools\build_runtime.cmd hx3x1 integrated
python tools/build_moee.py hx3x1
python tools/build_moee.py hx3x1 --package-only v0.1.0-beta.4
```

构建覆盖包会通过 GitHub CLI 下载固定版本的 SyringeEx 并核对 SHA256。离线构建可预先把 `Syringe-v0.1.0.4.zip` 放到对应的构建目录。

## 来源和授权

[SyringeEx 源码](https://github.com/Phobos-developers/SyringeEx/tree/7dbb780dfa7441f8d9b2ae89300540f1cf5f854e) 由 Phobos-developers 发布。随包保留上游许可和第三方声明。

[MO_ExperienceEnhancements](https://github.com/MagicShiba/MO_ExperienceEnhancements) 由 MagicShiba 开发。本项目按项目负责人确认的作者授权进行整合和适配，固定 `v1.05.796`（`a529eeea932ac778df6b30516fe3b068926833ac`）。保留原作者署名。MO-Hextech 自有代码采用 LGPL-3.0-only。MOEE 的授权范围独立，不能从本项目许可推导其再分发权限。上游玩法运行时为 windswhisper 的 [Starfall](https://github.com/windswhisper/starfall)，版本和构建说明见仓库 `third_party/README.md`。
