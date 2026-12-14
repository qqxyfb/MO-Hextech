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

## 我们改了什么

全部改动以补丁形式存放于 `patches/`，每个补丁只做一件事，便于上游升级时 rebase：

| 补丁 | 目的 |
|---|---|
| `0001-relax-exe-crc-gate` | 放宽 `SYRINGE_HANDSHAKE` 的 `exeCRC` 硬校验（本机为换壳版 `0x1B499086`），改为白名单 + 日志；**不改 `gamemd.exe`** |
| `0002-detach-taction-hook` | 去掉 `0x6DD8B0` 的自挂钩，改为导出 `HEXCore_OnTAction`，把该地址让给独立桥 |
| `0003-trim-modules` | 只编核心运行时（去掉 ActSp / ArtSp / Logistics），hook 由 325 降到 200 |
| `0004-rename-hexcore` | 产物改名 `HEXCore.dll` / `HEXCore.mix`，避免与上游同名覆盖 |

> 补丁尚未落地（P0 阶段工作）。补丁生成后此处会更新为可直接 `git apply` 的文件清单。
