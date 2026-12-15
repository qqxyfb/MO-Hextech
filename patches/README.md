# patches —— 对上游 Starfall 的最小改动

这里存放 `git apply` 级别的补丁，每个补丁只做一件事，便于上游升级时逐个 rebase。

**当前状态：P0 阶段，补丁尚未生成。** 按[开发方案 R01–R02](../docs/21_Starfall接入与首个可运行版本开发方案.md) 逐项验证，下列目标尚未实测。

## 0001-relax-exe-crc-gate

- 位置：`src/Starfall.cpp` 的 `SYRINGE_HANDSHAKE`
- 现状：`if(info->exeCRC != 0x54CC0A13) return E_FAIL;`
- 改为：白名单（`0x54CC0A13` + 本机实测 `0x1B499086`）或"告警放行"，并把实际 `exeCRC` 写进日志
- **不改 `gamemd.exe`**：本机这份是换壳版（尾部 4064B 附加段 `tsun.dbg`/`SUN.exe`），
  但 322 条 hook 落点全部合法（见 `reports/hooks.csv`），代码映像与 YR 1.001 一致
- 验收：`HEXCore.log` 里能看到实际 `exeCRC` 与"已放行"记录

## 0002-detach-taction-hook

- 位置：`src/Starfall.cpp:2181` `DEFINE_HOOK(0x6DD8B0, SF_MapAction, 6)`
- 改为：`extern "C" __declspec(dllexport) DWORD __cdecl HEXCore_OnTAction(void* regs)`，
  函数体逻辑不变（从 `regs` 取 ECX / 栈参），由 `HEXBridge.dll` 统一调用
- 验收：有桥时科研授予与 MOEE 侧栏皮肤同时生效；无桥时各自不影响启动

## 0003-trim-modules

- 位置：`tools/module-sources.cmd`
- 改为：去掉 `modules\ActSp\*`、`modules\ArtSp\*`、`modules\Logistics\*` 与相关 `.cpp`
- 先核对存档与其他模块的调用依赖，裁剪后的实际数量随构建记录
- 验收：`tools/hook_audit.py` 复核 hook 数，编译无未定义符号

## 0004-rename-hexcore

- 位置：`build.cmd`、`BuiltinAssets.cpp`、日志文件名
- 改为：产物 `HEXCore.dll` / `HEXCore.mix` / `HEXCore.log`；**配置字段名 `Starfall.*` 保持不变**
- 验收：检查产物和日志无同名覆盖。并行加载未经验证
