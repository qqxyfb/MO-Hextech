return {
    graduate = function(ctx)
        assert(ctx:action("GrantPassive", {Target=ctx.target, Passive="TrainGraduate"}))
    end
}
