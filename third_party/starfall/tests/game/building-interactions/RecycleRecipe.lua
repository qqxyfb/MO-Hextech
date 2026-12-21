return {
    onRecycle = function(ctx)
        assert(ctx.event.targetType == "HTNK")
        assert(ctx:typeRule(ctx.event.targetType, "Cost") > 0)
        local id = assert(ctx:registerType(ctx.event.targetType, {Strength=50, Primary="120mm"}))
        assert(ctx:typeRule(id, "Primary") == "120mm")
    end,
}
