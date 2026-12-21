return {
    orders = function(ctx)
        if ctx.self:type() == "E1" then
            local bunker = ctx:nearbyUnits({x=72, y=75}, 4, {types={"NATBNK"}})[1]
            assert(#bunker:occupants() == 0)
            local post = ctx:nearbyUnits({x=70, y=69}, 4, {types={"NABNKR"}})[1]
            local residents = post:occupants()
            assert(post:passengers() == 0 and #residents == 2)
            assert(residents[1]:type() == "E1" and residents[2]:type() == "E2")
            assert(residents[1]:position() == nil and residents[1] == post:occupants()[1])
            assert(ctx.self:deploy())
            return
        end
        local tank = ctx.self
        local targets = ctx:nearbyUnits(tank, 12, {houses={"Enemies"}, types={"HTK"}})
        assert(#targets == 1 and not tank:deploy())
        local destination = {x=56, y=69}
        assert(not tank:setDroneGuardCell(destination))
        assert(not targets[1]:moveTo(destination))
        local model = ctx:nearbyUnits({x=60, y=75}, 1, {types={"MTNK"}})[1]
        assert(model:setVoxelRotation(-90, 25.5, 12))
        assert(model:setVoxelRotation(nil, nil, -15))
        local yaw, pitch, roll = model:voxelRotation()
        assert(yaw == 270 and pitch == 25.5 and roll == -15)
        ctx:schedule(12, "resetTilt", {model=model})
        assert(not tank:playInfantrySequence("FireUp"))
        assert(tank:setStun(30) and tank:stunFrames() == 30)
        assert(not tank:moveTo(destination) and tank:setStun(0))
        assert(tank:stunFrames() == 0 and tank:moveTo(destination))
        local gi = ctx:nearbyUnits({x=64, y=69}, 1, {types={"E1"}})[1]
        assert(not gi:setVoxelRotation(90) and gi:voxelRotation() == nil)
        assert(gi:setStun(90) and gi:setStun(20) and gi:stunFrames() == 20)
        assert(not gi:deploy() and not gi:attack(targets[1]) and not gi:moveTo(destination))
        assert(not gi:playInfantrySequence("unknown") and gi:playInfantrySequence("FireUp"))
        ctx:schedule(65, "attackUnit", {destination=destination, enemy=targets[1]})
    end,
    resetTilt = function(ctx, data)
        local model = data.model
        local yaw, pitch, roll = model:voxelRotation()
        assert(pitch == 25.5 and roll == -15)
        assert(model:setVoxelRotation(nil, 0, 0))
        local after, p, r = model:voxelRotation()
        assert(after == yaw and p == 0 and r == 0)
        ctx.state.tiltReset = true
    end,
    attackUnit = function(ctx, data)
        local position = ctx.self:position()
        assert(position.x == data.destination.x and position.y == data.destination.y)
        assert(ctx.self:attack(data.enemy))
        ctx.state.attackIssued = true
        ctx:schedule(65, "attackGround", {})
    end,
    attackGround = function(ctx)
        local bunker = ctx:nearbyUnits({x=72, y=75}, 4, {types={"NATBNK"}})[1]
        local tanks = bunker:occupants()
        assert(#tanks == 1 and tanks[1]:type() == "MTNK" and #tanks[1]:occupants() == 0)
        assert(ctx.self:attack({x=55, y=70}))
        ctx.state.groundIssued = true
    end,
    interceptedOrder = function(ctx)
        ctx.self:attack(ctx.target)
    end,
    eat = function(ctx)
        local enemy = ctx.target
        assert(enemy:alive() and ctx.self:passengers() == 1)
        local cargo = ctx.self:occupants()
        assert(#cargo == 1 and cargo[1]:type() == "BFRT" and cargo[1]:stack("CargoBuff") == 4)
        local rider = cargo[1]:occupants()[1]
        assert(rider:type() == "E1" and rider:health() == 23)
        assert(ctx:action("Heal", {Target=rider, Amount=10}) and rider:health() == 33)
        assert(ctx:actions {
            { Action = "ConsumePassenger", Target = ctx.self },
            { Action = "StealPassive", Target = "Target", Passive = { "CargoBuff" }, Amount = 2 },
        })
        assert(ctx.self:stack("CargoBuff") == 2 and enemy:alive())
        assert(#ctx.self:occupants() == 0 and not cargo[1]:alive() and #cargo[1]:occupants() == 0)
        assert(not rider:alive())
        assert(ctx:action("ApplyIronCurtain", { Target = ctx.self, Duration = 600 }))
        assert(not ctx:action("ApplyIronCurtain", { Target = ctx.self, Duration = 10 }))
        ctx:runAction("Reward", { Target = ctx.self })
    end,
    damageOnly = function(ctx)
        assert(ctx:action("SetDamage", {Amount = ctx.damage - 1}))
    end,
    damageParticipants = function(ctx)
        assert(ctx.self:alive() and ctx.self:health() == ctx.event.selfHealth)
        if ctx.target then
            assert(ctx.target:alive() and ctx.target:owner() ~= ctx.self:owner())
            assert(ctx.target:health() == ctx.event.targetHealth)
        end
        assert(ctx:action("SetDamage", {Target = ctx.self, Amount = ctx.damage - 1}))
    end,
    damageArea = function(ctx)
        local a = ctx:nearbyUnits(ctx.self, 12, {includeSelf = true})
        local b = ctx:nearbyUnits(ctx.self, 12, {includeSelf = true})
        assert(#a > 1 and #a == #b)
        for i, unit in ipairs(a) do
            assert(unit == b[i] and unit:alive())
            assert(i == 1 or a[i-1]:id() < unit:id())
        end
        assert(ctx:action("SetDamage", {Amount = ctx.damage - 1}))
    end,
    damage = function(ctx)
        local own = ctx:house()
        local target = ctx:house(ctx.target:owner())
        assert(own and own.index == ctx.self:owner())
        assert(own.powerOutput == ctx.params.output and own.powerDrain == ctx.params.drain)
        assert(own.powerBalance == ctx.params.output - ctx.params.drain)
        assert(own.credits == ctx.params.credits and own.researchPoints == ctx.params.points)
        assert(target and target.index == ctx.target:owner() and target.index ~= own.index)
        assert(target.credits == ctx.params.enemycredits and target.researchPoints == ctx.params.enemypoints)
        assert(ctx:house(-1) == nil and ctx:house(999999) == nil)
        local matches = ctx:nearbyUnits(ctx.target, 5, { houses = { "Self" } })
        local found = false
        for _, unit in ipairs(matches) do
            assert(unit:owner() == ctx.self:owner())
            found = found or unit == ctx.self
        end
        assert(found)
        local amount = math.floor(ctx.damage / 2)
        ctx:action("SetDamage", { Amount = amount })
        assert(ctx.damage == amount)
    end,
    broken = function(ctx)
        error("deliberate fixture error")
    end,
}
