local M = {}
function M.assemble(ctx)
    local model = assert(ctx:productionType("E1"))
    assert(model == "SHK" and ctx:typeIni(model,"RecipePart") == "CurrentModelPart")
    assert(ctx:typeRule(model,"Strength") == ctx:typeRule("SHK","Strength"))
    assert(not ctx:productionType("MissingInfantry"))
    local base = ctx:weaponRule("120mm", "Warhead")
    assert(base and ctx:warheadIni(base, "Verses"))
    local wh = assert(ctx:registerWarhead(base, {
        CellSpread=1.5, Verses="100%,100%,100%,100%,100%,100%,100%,100%,100%,100%,100%",
        ["Starfall.DetonateScript"]="Equip.lua",
    }))
    assert(ctx:warheadRule(wh, "CellSpread") == 1.5)
    assert(not ctx:registerWeapon("120mm", {Projectile="MissingRecipeProjectile"}))
    assert(not ctx:registerWeapon("120mm", {Warhead="MissingRecipeWarhead"}))
    assert(not ctx:registerWarhead(base, {AnimList="MissingRecipeAnim"}))
    assert(not ctx:registerWeapon("120mm", {["Starfall.FireScript"]="MissingRecipeScript.lua"}))
    local gun = assert(ctx:registerWeapon("120mm", {Damage=80, Warhead=wh,
        IsLaser=true, ContinuousBeam=true, Tracer="HTNK", ["Starfall.FireScript"]="Equip.lua"}))
    assert(ctx:weaponRule(gun,"Damage")==80 and ctx:weaponIni(gun,"Warhead")==wh)
    local chassis = assert(ctx:registerType(ctx.event.targetType, {
        Primary=gun,Strength=99,TurretModel="GTNKTUR",BarrelModel="none",
    }))
    assert(ctx:action("SpawnUnit", {UnitType=chassis}))
end
function M.onFire(ctx)
    ctx:action("FireWeapon", {Weapon=ctx:typeRule(ctx.self,"Primary"),Target=ctx.target})
end
function M.onDetonate(ctx)
    ctx:action("GiveCredits",{Target="Owner",Amount=7})
end
return M
