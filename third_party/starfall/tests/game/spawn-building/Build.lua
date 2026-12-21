return {
    cast = function(ctx)
        local site = {x=80, y=65}
        assert(ctx:action("SpawnBuilding", {
            BuildingType="GAPOWR", Target=site, Owner="Victim", SearchRadius=0,
        }))
        assert(not ctx:action("SpawnBuilding", {
            BuildingType="GAPOWR", Target=site, SearchRadius=0,
        }))
        assert(ctx:runAction("BuildResult", {Target=site}))
        assert(ctx:action("SpawnUnit", {UnitType="MTNK", Target={x=92,y=78}}))
        assert(ctx:action("Promote", {Target="Spawned", Levels=2}))
        ctx.state.done = 1
    end,
}
