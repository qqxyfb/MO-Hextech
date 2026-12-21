# 持续光束

![磁暴线圈锁定目标后维持持续电弧](media/tesla-continuous-beam.webp)
[查看武器规则](../../../examples/ActSp/example_rules_2.ini#TESLA,SFDemo_RapidCoil)
[查看美术配置](../../../examples/ActSp/example_art_2.ini#NATSLA)

[返回目录](../index.md)

持续光束让支持的武器在两次射击之间继续显示连接到目标的视觉效果；伤害和弹药仍按原有武器节奏结算。

磁暴线圈示例把普通攻击换成装填时间为 12 帧的低伤电流武器，关闭原有的开火前蓄能延迟，并在锁定期间持续显示蓝白电束。

```ini
[武器 ID]
ContinuousBeam=(布尔值)
; 在有效锁定目标的装填间隔内维持光束显示。
; 默认值：no；武器须启用 IsLaser、IsElectricBolt 或 IsRadBeam。
```

同时启用多个原版光束标记时，按激光、电弧、辐射光束的顺序选择。失去目标、脱离射程、切换目标或停止后连接结束；再次开火建立新的连接。点地开火使用原有单次视觉效果。
