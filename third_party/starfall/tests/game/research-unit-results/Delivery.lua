return {paid=function(ctx)
    assert(ctx.self:type() == "GAPILE")
    ctx:action("GiveCredits", {Amount=ctx.params.payment})
end}
