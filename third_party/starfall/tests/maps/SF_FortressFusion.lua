local function fuse(ctx)
    local fort = ctx.self
    local cargo = fort:occupants()
    if #cargo ~= 2 then return end

    -- The engine inserts the latest arrival at the head of the cargo list.
    local chassis, donor = cargo[2], cargo[1]
    for _, tank in ipairs(cargo) do
        if tank:kind() ~= "vehicle" or tank:owner() ~= fort:owner() or
           tank:passengers() ~= 0 then
            return
        end
    end

    local chassisTurret = ctx:typeRule(chassis, "TurretModel")
    local donorTurret = ctx:typeRule(donor, "TurretModel")
    if not chassisTurret or not donorTurret then return end

    local fields = {}
    if chassisTurret ~= "none" and donorTurret ~= "none" then
        fields.TurretModel = donorTurret
        fields.BarrelModel = ctx:typeRule(donor, "BarrelModel")
        if not fields.BarrelModel then return end
    end
    for _, slot in ipairs({"Primary", "Secondary", "ElitePrimary", "EliteSecondary"}) do
        fields[slot] = ctx:typeRule(donor, slot)
    end
    local product = ctx:registerType(chassis:type(), fields)
    -- Secure a free exit before spending either tank.
    if product and ctx:action("SpawnUnit", {UnitType=product, Target=fort, Owner="Self"}) then
        ctx:action("ConsumePassenger", {Target=fort})
        ctx:action("ConsumePassenger", {Target=fort})
    end
end

return {fuse = fuse}
