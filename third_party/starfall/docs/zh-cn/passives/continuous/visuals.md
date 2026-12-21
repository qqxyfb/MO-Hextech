# 被动动画与染色

[返回目录](../../index.md)

被动可在获得、触发或持续生效时显示动画，在触发时播放音效，也可以为持有者染色。

```ini
[被动 ID]
Anim=(动画 ID)
; 在持有者身上播放跟随体型的循环动画。
; 默认值：无。

Anim.Always=(布尔值)
; yes 时附着动画忽略被动状态条件；仍受可见性和生命周期影响。
; 默认值：no；需要 Anim。

Anim.WhileReady=(布尔值)
; yes 时在事件被动冷却期间隐藏附着动画。
; 默认值：no；需要 Anim 和正数 Cooldown。

GainAnim=(动画 ID)
; 单位在地图上新获得被动时播放一次。
; 默认值：无。

TriggerAnim=(动画 ID)
; 通过触发检查后、执行结果前播放；持续状态在等待结束并进入状态时播放。
; 主动技能在成功释放时播放一次。
; 默认值：无。

TriggerAnim.Target=(Self 或 Target)
; 动画播放在持有者或事件对方处。
; 默认值：Self。

TriggerSound=(音效 ID 或 wav:文件路径)
; 在持有者位置播放一次，可与 Action、Actions 或 TriggerAnim 并用。
; 事件通过触发检查时播放；伤害拦截在调整成功后播放。
; 主动技能在成功释放时播放。
; WhileState 在等待结束、进入状态时播放，退出后再次进入会再播一次。
; 默认值：无。

TriggerSound.Audience=(听众)
; Self 仅自己，Allies 自己和盟友，All 所有玩家。
; 默认值：沿用资源段的 Audience；资源段未设置时为 All。

TriggerEVA=(EVA 语音 ID)
; 与 TriggerSound 同时机播放，可单独使用。
; 默认值：无。

TriggerEVA.Audience=(听众)
; Self 仅自己，Allies 自己和盟友，All 所有玩家。
; 默认值：沿用资源段的 Audience；资源段未设置时为 All。

Tint.Color=(红,绿,蓝)
; 染色目标颜色，各分量为 0–255 的整数。
; 建筑的工作动画、炮塔动画和升级组件动画继承本体的颜色与强度。
; 默认值：无。

Tint.Strength=(整数百分比)
; 原图向目标颜色混合的程度，范围 0%–100%。
; 默认值：50%；需要 Tint.Color。
```

动画 ID 必须已在游戏中注册。纯视觉被动在满足字段限制时可不写 `Trigger`；被动消失或单位离场时附着动画会移除或隐藏。多个染色效果以强度最大的为准，铁幕或力场护盾优先显示。
