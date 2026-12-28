# 预留生产图标（未接入运行时）

本目录存放为后续卡片/功能**预留**的 60×48 RGB PNG 图标，当前**未登记**到 `third_party/starfall/src/BuiltinAssets.h`，**未打入** `HEXCore.mix`（当前 MIX 仍为 40 条目，内置图标 ID 616～623），也**未加入** `src/hex/starfall/UnlockCameoSkin.inc` 绘制名单，不参与任何运行时绘制，不影响 29 项零覆盖包白名单。

| 文件 | 游戏型号 ID | 单位中文名（CSF） | 图标标签 | 素材来源与制作说明 |
|---|---|---|---|---|
| `hx_cameo_reserve_smamm.png` | `SMAMM` | 超级天启坦克 | `超级天启` | 合作任务 `MapsMO/Cooperative/coop_amonster.map`（`Description=盟军：疯狂巨兽`）`[SMAMM]`，图像 `SMAMM`：`smamm.vxl` 本体 + `smammtur.vxl` 炮塔组合渲染（炮塔 Z 抬升 11），苏联红阵营色重映射，朝左 3/4 视角 |
| `hx_cameo_reserve_cbris.png` | `CBRIS` | 太空特种兵 | `太空特种兵` | 苏联 22《地出》（`searth.map`，`map:titearth=苏联22：地出`）太空特种兵：`cbris.shp` 第 70 帧（`SpaceComSequence` 瞄准射击姿态，带喷气尾迹），红军团色重映射 |
| `hx_cameo_reserve_perun.png` | `PERUN` | 佩龙旗舰 | `佩龙旗舰` | 苏联 24《死神之手》（`shand.map`，`map:tithand=苏联24：死神之手`）佩龙旗舰：`perun.vxl` 4 节（`Hull`/`RotorT`/`RotorB`/`RotorCntr`）按 `perun.hva` 第 0 帧矩阵逐节组装渲染，厄普西隆紫阵营色，yaw=325°，仰角 30° |
| `hx_cameo_reserve_dhandl.png` | `DHANDL` | 埃列什基伽勒之手（任务称死神之手左半） | `死神左手` | 苏联 24《死神之手》`DHANDL`：`dhandl.vxl` 渲染（与 `DHANDR` 为左右镜像模型），地图专属 `DHandLeft House` 为紫色（`Color=Purple`），yaw=315° |
| `hx_cameo_reserve_dhandr.png` | `DHANDR` | 埃列什基伽勒之手（任务称死神之手右半） | `死神右手` | 苏联 24《死神之手》`DHANDR`：`dhandr.vxl` 渲染，地图专属 `DHandRight House` 为紫色（`Color=Purple`），yaw=45° |

## 后续接入注意

1. **原生 `CameoPCX` 边界**：`artmo.ini` 中 `[SMAMM]` 原生配置了 `CameoPCX=apocicon.pcx`（直接借用普通天启坦克图标，图标上标的是 `APOCALYPSE`）；按 `21_开发规范与约束.md` 规定，“原生已有 `CameoPCX` 的型号不得进入插件绘制名单”。后续若要使用本 `SMAMM` 图标，需先确认接入方案（例如通过无原生 `CameoPCX` 的卡专属克隆美术段或经用户确认的绘制方案），不要直接把 `SMAMM` 加进 `UnlockCameoSkin.inc`。
2. **原生缺图标型号**：`CBRIS`、`PERUN`、`DHANDL`、`DHANDR` 在 `artmo.ini` 均无 `CameoPCX`（但 `CBRIS` 为步兵 SHP，侧栏由原生步兵 SHP/PCX 链处理，接入时需核对其原生侧栏表现）。
3. **接入步骤**：确认标签文字（左右手可改为其他短标签）→ 分配新资源 ID（建议 624 起）并在 `BuiltinAssets.h` 登记 → 在 `UnlockCameoSkin.inc` 的 `kHexUnlockCameoEntries` 按**实际运行时型号 `ID`**（若走卡专属克隆，填克隆 ID 如 `HX…`，而非本目录列出的原型号 ID）登记 → 运行 `tools/build_runtime.cmd integrated` 并核对 `HEXCore.mix` 条目数与字节。
