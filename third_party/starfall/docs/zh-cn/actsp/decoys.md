# 热诱弹

[返回目录](../index.md)

把带有 `Decoy=yes` 的武器装在副武器槽。敌方制导弹进入警戒范围且正在追踪本单位时，单位自动从副武器发射点投放热诱弹。精英单位可以通过 `EliteSecondary` 装备，持续效果替换副武器后也按当前武器生效。

```ini
[武器 ID]
Decoy=yes
; 将武器用于自动投放热诱弹。默认值：no。

Decoy.Duration=30
; 每枚诱饵最多存在的游戏帧数，落地后提前熄灭。范围：1–1000000。

Decoy.Chance=75%
; 单枚诱饵的诱骗概率，整数百分比，范围：0%–100%。

Decoy.Range=4
; 投放点周围保护自身及友军的半径，单位为格，支持正小数。默认值：武器 Range。

Range=6
; 警戒半径，单位为格。使用该武器的原版 Range，须大于 0。

Burst=2
; 一次警戒响应在同一帧投放的枚数，默认 1。每批共用一次冷却和投放音效。

ROF=45
; 两次投放的最短帧数，独立于主武器装填。最少间隔 1 帧。
```

以下例子给入侵者战机装上热诱弹。诱饵使用弹体的 `Image` 和 `Trailer`，左右交替向侧后方抛出，随后减速下沉。填写武器的 `Report` 可以设置投放音效。

```ini
[ORCA]
Secondary=SFDecoy
EliteSecondary=SFDecoy

[SFDecoy]
Damage=0
Burst=2
ROF=45
Range=6
Projectile=SFFlare
Warhead=SA
Decoy=yes
Decoy.Duration=30
Decoy.Range=4
Decoy.Chance=75%

[SFFlare]
Image=DRAGON
Trailer=SMOKEY2
ROT=0
```

投放时，以携带者当时的位置为中心，检查所有正在追踪范围内自身或友军的敌方原生制导弹（`ROT>0`）。只要这批还有诱饵存活，新导弹发射时也按目标当时的位置判定。保护区固定在投放点。友军带着已在飞行的导弹进入旧保护区时，这批诱饵不会补判。

每批对同一发导弹最多判定一次。场上同批仍有两枚诱饵、单枚概率为 75% 时，诱骗概率为 93.75%。成功后，导弹追踪一枚存活的诱饵；诱饵熄灭后，导弹飞向它的最后位置，用自己的伤害和弹头引爆。
