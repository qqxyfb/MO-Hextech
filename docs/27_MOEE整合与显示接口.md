# MO-Hextech 整合版

适用于《心灵终结》3.3.6 的单人遭遇战及私人联机测试。本包包含海克斯玩法和 MagicShiba 的 MO_ExperienceEnhancements 适配版。玩家只安装一次。无需另外下载 MOEE，也不要把旧版改名留在游戏目录中，启动器可能同时加载两份。

## 安装和还原

**先检查启动器**　请解压到游戏目录外，保留整个压缩包目录结构。只复制 `files` 会跳过启动配置和备份。请在解压根目录打开 PowerShell，将示例路径换成实际路径。

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\check_install.ps1 -Game 'D:\Mental Omega'
```

此脚本只在本机打印启动配置、文件哈希和日志位置。游戏根目录须已有 `SyringeEx.exe`，压缩包不含启动器。若缺失，请暂停安装并反馈检查结果。若有该文件，关闭客户端和游戏后运行下方安装命令。曾经手动覆盖的文件只能从覆盖前的备份恢复。

启动弹窗时先记录弹窗原文。保留同一次启动的 `HEXCore.log`、`MOExperience.log`、`syringe.log`、`Client\client.log`，如有 `debug\snapshot-时间\except.txt` 和同目录 `debug.log` 也一并保存，私下发送前遮盖个人路径和网络地址。第 0 帧读访问冲突只说明启动早期崩溃。`unsupported Ares permanent mind-control guard` 在正常进图时也可能出现。

关闭游戏和客户端，解压到游戏目录外。在解压目录打开 PowerShell，将下面的游戏路径替换为自己的路径。

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\install_bundle.ps1 -Game 'D:\Mental Omega'
```

游戏目录需已有 `SyringeEx.exe`。安装器识别本项目测试过的默认客户端参数和已配置的 SyringeEx 参数。遇到自定义参数会停止，避免覆盖个人设置。安装器保留已有的 `HEXCore.ini` 和 `MOExperience.ini`，缺失时写入默认值。新装包括两份 DLL、两份 INI、`HEXCore.mix`、`MOExperienceResources` 下的中英文本。仅在匹配默认配置时切换 `Resources\ClientDefinitions.ini` 中的两行启动参数。

脚本在游戏目录同级的 `MO-Hextech-backups` 下创建带时间戳的备份，输出 `Backup` 路径。还原时关闭游戏和客户端，使用对应备份目录中的脚本。

```powershell
$backup = Read-Host '粘贴 Backup 路径'
& "$backup\install_bundle.ps1" -Game 'D:\Mental Omega' -Restore $backup
```

恢复只处理这次安装改变的文件。遇到后来更新的 DLL 或改过的待还原配置会停止，避免覆盖新内容。无需恢复存档或日志。安装包不包含游戏、启动器或存档。

## 联机验收

**hx3y 联机测试**　所有玩家使用相同的 beta.2 整合包、配置和地图。先建无观察者的私人房，至少两位真人，允许加电脑。游戏原生事件队列回送操作后才结算，等待期间无需重复点击。请勿混装旧版或邀请未安装插件的玩家。尚未完成双机实测。

联机首轮开放 18 张通用卡，单人沿用完整卡池。可用卡为战时津贴、战利品、轻装征召、装甲折扣、步兵体格、载具体格、加固结构、后勤引擎、要塞化、海克斯直觉、闪电战、重型装甲、螳螂协议、血债、海克斯补给、战争债券、海克斯大师和天选之子。候选不足时仍有内置侦察补位。生产工时、掉箱、超武、指定目标等效果暂留单人。

1. 双方选不同阵营进图，各自检查游戏目录的 `HEXCore.log`。`net ready` 的帧和签名应一致。`network-signature` 表示配置、种子或席位不一致，`network-timeout` 表示 450 帧内未收齐握手，本局停用卡片。
2. 同时打开、重抽、选卡，按住 `~` 查看双方记录。建好 T2 后双方购买第一档，确认各扣 7500，排队多次选择，观察电脑后续选牌。
3. 双方核对 `cmd frame` 和相同帧的 `net digest`，对照现金及单位属性。摘要只覆盖卡片会话。发生不同步时，在开下一局前分别保留 `HEXCore.log` 和 `HEXCore-HX3.facts`，注明谁是房主、最后一次操作和游戏时间。

## 在游戏中验证

通过 `MentalOmegaClient.exe` 进入单人遭遇战，点击右上角选卡入口或按 Ctrl+Alt+H。选「步兵体格」后，单选盟军大兵，悬停左下角单位面板。原始上限 135，提升 10% 后取整为 148，满血显示 `148 (+13)`。受伤时左列为当前值、实际上限和额外点数，右列保留老兵与护甲折算。单元格宽度不足时只列当前值，详情仍可悬停查看。若未显示，请检查 `MOExperience.ini` 的 `[UnitPanel] Enable=1` 和 `[Features] ToolTips=1`。

`HEXCore.log` 中 `moee=1 displayV1=1` 表示检测到适配版。`moee=1 displayV1=0` 表示旧版，仅保留原来的工时文本校正。`moee=0` 表示海克斯独立运行。正式工事速成为 −20%，隔离测试的 −90% 不会随安装启用。

选择「命运重铸」后，点击「选择目标」，勾选一至两张普通卡并确认。卡面星号表示升级后数值。点击「返回候选」可以重新选择。目标超过四张时可用滚轮或翻页按钮。「节能改造」影响已有和新建建筑，基础耗电 100 的建筑选牌后显示 75，升星后显示 65。

## 开发约定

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
.\tests\BundleTests.ps1 -Artifacts build\hx3x1\artifacts\integrated
```

## 来源和授权

[MO_ExperienceEnhancements](https://github.com/MagicShiba/MO_ExperienceEnhancements) 由 MagicShiba 开发。本项目按项目负责人确认的作者授权进行整合和适配，固定 `v1.05.796`（`a529eeea932ac778df6b30516fe3b068926833ac`）。保留原作者署名。MO-Hextech 自有代码采用 LGPL-3.0-only。MOEE 的授权范围独立，不能从本项目许可推导其再分发权限。上游玩法运行时为 windswhisper 的 [Starfall](https://github.com/windswhisper/starfall)，版本和构建说明见仓库 `third_party/README.md`。
