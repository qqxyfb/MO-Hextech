# 上游依赖与版本固定

本仓库**不收录**第三方源码，只固定版本 + 记录差异，保证"二进制可复现、源码可获得"（LGPL 合规）。

| 依赖 | 用途 | 固定版本 |
|---|---|---|
| [windswhisper/starfall](https://github.com/windswhisper/starfall) | 玩法运行时（fork 基础） | `661d1847a101a5b42f8a65a8e11c774df09e6afd`（Release Starfall Lab 0.48, 2026-12-13） |
| [Phobos-developers/YRpp](https://github.com/Phobos-developers/YRpp) | 引擎接口头文件（starfall 的 git submodule） | 随上游 commit 固定 |
| [MagicShiba/MO_ExperienceEnhancements](https://github.com/MagicShiba/MO_ExperienceEnhancements) | 授权整合版，使用 `patches/moee/` 构建 | `v1.05.796`，`a529eeea932ac778df6b30516fe3b068926833ac` |

## 获取方式

```bash
git clone https://github.com/MagicShiba/MO_ExperienceEnhancements.git repos/MOEE
git clone https://github.com/windswhisper/starfall.git repos/starfall
cd repos/starfall
git checkout 661d1847a101a5b42f8a65a8e11c774df09e6afd
git submodule update --init -- references/Phobos/YRpp
```

`repos/` 已在 `.gitignore` 中排除。

## 补丁与构建

Starfall 补丁保存在 `patches/` 顶层。MOEE 的显示层和 GCC 16 兼容补丁仅由 `tools/build_moee.py` 应用到独立临时目录。两个仓库的工作树均不需要修改。构建脚本依赖 MOEE 固定提交及 MinGW i686。授权说明、构建命令和验收步骤见[整合说明](../docs/27_MOEE整合与显示接口.md)。
