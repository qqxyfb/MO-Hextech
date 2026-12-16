# 上游依赖与版本固定

本仓库**不收录**第三方源码，只固定版本 + 记录差异，保证"二进制可复现、源码可获得"（LGPL 合规）。

| 依赖 | 用途 | 固定版本 |
|---|---|---|
| [windswhisper/starfall](https://github.com/windswhisper/starfall) | 玩法运行时（fork 基础） | `661d1847a101a5b42f8a65a8e11c774df09e6afd`（Release Starfall Lab 0.48, 2026-12-13） |
| [Phobos-developers/YRpp](https://github.com/Phobos-developers/YRpp) | 引擎接口头文件（starfall 的 git submodule） | 随上游 commit 固定 |
| [MagicShiba/MO_ExperienceEnhancements](https://github.com/MagicShiba/MO_ExperienceEnhancements) | 共存对象（**只读参考，不改其二进制**） | 1.05.812（本机游戏内实际 1.0.796） |

## 获取方式

```bash
git clone https://github.com/windswhisper/starfall.git repos/starfall
cd repos/starfall
git checkout 661d1847a101a5b42f8a65a8e11c774df09e6afd
git submodule update --init -- references/Phobos/YRpp
```

`repos/` 已在 `.gitignore` 中排除。

## 补丁状态（R02–R07 已落地，详见 patches/README.md）

实际补丁位于 `patches/`，由 `tools/build_runtime.cmd` 在构建副本上按文件名顺序 `git apply`：

| 补丁 | 状态 | 目的 |
|---|---|---|
| `0001-relax-exe-crc-gate` | 已应用 | 放宽 `SYRINGE_HANDSHAKE` 的 `exeCRC` 校验为白名单 + 日志；不改 `gamemd.exe` |
| `0002-detach-taction-hook` | 已应用 | 去掉 `0x6DD8B0` 自挂钩，改为导出 `HEXCore_OnTAction` |
| `0003-trim-modules` | 未应用（评审后保留模块） | 裁剪需同步改存档流与 80+ 处引用，暂保留 |
| `0004-rename-hexcore` | 已应用 | 产物/日志/资源改名 `HEXCore.*` |
| `0005-disable-upstream-research` | 已应用 | 关闭上游科研入口与示例奖励 |
| `0006-log-scenario-lifecycle` | 已应用 | 进程启动记录 `runtime init` |
| `0007-hex-runtime-adapter` | 已应用 | 场景/暂停/读档/存档/帧钩子与 `HexRuntime` 接入 |
| `0008-hex-production-price` | 已应用 | `0x711F46` 按 `priceBP` 调整生产价格 |
| `0009-hex-buildtime-hook` | 已应用 | `0x4C9FB0` 按 `buildTimeBP` 调整建造时间 |
| `0010-hex-panel-hooks` | 已应用 | `ResearchUI` 绘制/鼠标入口调用 `drawPanel/panelMouse` |

隔离加载必需 **SyringeEx v0.1.0.4**（<https://github.com/Phobos-developers/SyringeEx>）：MO 自带 Syringe 0.7.3.0 mo 与 Starfall 0.48 不兼容，加载即崩。
