// A garrison may present its building as the attacker. ARROWWH is also used
// by open-field archers and IFVs. Require the actual same-owner occupant.
static TechnoClass* missionArcher(TechnoClass* source, bool& garrison) {
    if (!missionControlled(source) || missionExcluded(source)) return nullptr;
    if (source->WhatAmI() == AbstractType::Building) {
        source = mission->epsilon.garrisonShooter(source);
        if (!source) return nullptr;
        garrison = true;
    }
    if (!UnitHealth::alive(source) || source->WhatAmI() != AbstractType::Infantry ||
        source->Transporter || !missionOwned(source) || std::string_view(source->GetTechnoType()->ID) != "HARP")
        return nullptr;
    if (!garrison && source->InLimbo) {
        for (auto* host : source->Owner->Buildings) {
            if (!operational(host) || !host->CanOccupyFire() || !missionControlled(host) ||
                missionExcluded(host)) continue;
            if (host->Occupants.FindItemIndex(static_cast<InfantryClass*>(source)) >= 0) {
                garrison = true;
                break;
            }
        }
        if (!garrison) return nullptr;
    }
    return source;
}

// Zero is an empty vehicle firing its native weapon. A negative result means
// the hit cannot be assigned to the current crew, even for generic ammo.
static int missionIFVSlot(TechnoClass* vehicle, WarheadTypeClass* wh, bool dual) {
    auto* type = vehicle->GetTechnoType();
    if (vehicle->WhatAmI() != AbstractType::Unit || !type || !type->Gunner ||
        vehicle->Transporter || !vehicle->IsOnMap || vehicle->InLimbo) return -1;
    const int slot = vehicle->CurrentWeaponNumber;
    auto* rider = vehicle->Passengers.FirstPassenger;
    if (slot < 0 || slot >= type->WeaponCount || slot >= TechnoTypeClass::MaxWeapons) return -1;
    if (slot == 0) {
        if (rider || vehicle->Passengers.NumPassengers) return -1;
    } else {
        if (vehicle->Passengers.NumPassengers != 1 || !UnitHealth::alive(rider) ||
            rider->WhatAmI() != AbstractType::Infantry || rider->Owner != vehicle->Owner ||
            !missionCrew(vehicle, rider) || rider->GetTechnoType()->IFVMode != slot) return -1;
    }
    // Never infer an old passenger shot from a timer or from warhead text.
    // Check both the active mount and the impact, including elite weapons.
    auto* mount = vehicle->GetWeapon(slot);
    auto* weapon = mount ? mount->WeaponType : nullptr;
    if (!weapon || weapon->Damage <= 0 || !weapon->Projectile || !weapon->Warhead ||
        weapon->Warhead->Temporal || wh->Temporal) return -1;
    if (slot > 0) {
        auto* base = type->GetWeapon(size_t(0), vehicle->Veterancy.IsElite()).WeaponType;
        if (!base || !base->Warhead || base->Warhead == weapon->Warhead) return -1;
        // A paired chassis missile is fired without changing the current
        // passenger slot. It can use AA/ammo, never the passenger multiplier.
        if (base->Warhead == wh)
            return dual && base->Damage > 0 && base->Projectile ? 0 : -1;
    }
    if (weapon->Warhead != wh) return -1;
    return slot;
}

// Called at the same post-armor hit as the regular passive pipeline. Nothing
// here writes a shared weapon/type, tags an enemy, or keeps a projectile timer.
static int missionDamage(int amount, TechnoClass* from, TechnoClass* to,
                         WarheadTypeClass* wh, HouseClass* owner) {
    if (amount <= 0 || !wh || !to || !to->Owner || missionExcluded(to) ||
        gHouses.size() != 1 || !gHouses[0] || !gCatalog) return amount;
    if (from && (!from->Owner || (owner && owner != from->Owner))) return amount;
    mission->forces.observeSync(to,from,wh,owner,amount);
    auto* sourceHouse = from ? from->Owner : owner;
    if (sourceHouse == to->Owner) return mission->epsilon.cloud(amount,to,from,wh,sourceHouse);
    if (!sourceHouse || sourceHouse->IsNeutral() || to->Owner->IsNeutral() ||
        sourceHouse->IsAlliedWith(to->Owner) || to->Owner->IsAlliedWith(sourceHouse)) return amount;
    const auto& cards = alliedSeats[0];
    const auto applies = [&](const char* id, TechnoClass* unit) {
        return cards.has(id) && missionCardApplies(id, unit);
    };
    if (to->Owner == gHouses[0]) {
        // An attacker outside the draft still hits the player's protected
        // legionnaire. Mirror alliedDamage's integer rounding for this card.
        if (std::string_view(to->GetTechnoType()->ID) == "CLEG" && to->TemporalImUsing &&
            to->TemporalImUsing->Target && missionOwned(to) && applies("HX_A_CHR_02", to))
            return int(std::int64_t(amount) * 80 / 100);
        return mission->forces.defend(amount,to);
    }
    if (sourceHouse != gHouses[0] || !from || !UnitHealth::alive(from) || missionExcluded(from))
        return amount;

    const std::string_view warhead(wh->ID);
    bool garrison = false;
    if (warhead == "ARROWWH" && (from->WhatAmI() == AbstractType::Building ||
        std::string_view(from->GetTechnoType()->ID) == "HARP")) {
        from = missionArcher(from, garrison);
        if (!from) return amount;
    }
    if (!missionOwned(from)) return amount;
    // A transported soldier cannot independently claim a gunner vehicle's
    // shot. The vehicle must be the actual damage source.
    if (from->Transporter && from->Transporter->GetTechnoType()->Gunner) return amount;
    const std::string_view id(from->GetTechnoType()->ID);
    const bool infantry = to->WhatAmI() == AbstractType::Infantry;
    const bool vehicle = to->WhatAmI() == AbstractType::Unit;
    std::int64_t add = mission->epsilon.bonus(from,to,wh);
    add += mission->forces.bonus(from,wh);
    int crewBonus = 0;
    if (id == "FV" || id == "AMC") {
        const bool dual = applies("HX_A_IFV_20",from);
        const int slot = missionIFVSlot(from, wh, dual);
        if (slot < 0) return amount;
        if (to->IsInAir() && applies("HX_A_IFV_11",from)) add += 2000;
        if (slot > 0) {
            crewBonus = hex::runtime::ifvPassengerDamageBonus(applies("HX_A_IFV_02",from),
                applies("HX_A_IFV_11",from),dual);
            add += 100LL * crewBonus;
        }
    } else if (id == "DEVOD" && warhead == "ColossusAAWH" && to->IsInAir() && applies("HX_EH_COLOSSUS_01", from)) {
        add += gCatalog->at("HX_EH_COLOSSUS_01").base.v1;
    } else if (id == "HARP" && warhead == "ARROWWH" && applies("HX_E_INF_01", from)) {
        const auto& p = gCatalog->at("HX_E_INF_01").base;
        add += 100LL * std::max(vehicle || to->IsInAir() ? p.v1 : 0, garrison && !to->IsInAir() ? p.v2 : 0);
    } else if ((id == "MARA" || id == "MARAW") && warhead == "MarauderRailgunWH" &&
               !from->OnBridge && applies("HX_EP_RAID_01", from)) {
        // MARAW is the WaterImage of MARA, not proof of the shooter's terrain.
        auto* cell = MapClass::Instance.TryGetCellAt(from->GetMapCoords());
        if (cell && cell->LandType == LandType::Water) add += gCatalog->at("HX_EP_RAID_01").base.v1;
    } else if (id == "SCAV" && warhead == "TyrantWH" && vehicle && applies("HX_ES_TYR_01", from)) {
        add += 100LL * gCatalog->at("HX_ES_TYR_01").base.v1;
    } else if (id == "PLAG" && warhead == "PlagueWH" && applies("HX_ES_BURA_01", from)) {
        add += gCatalog->at("HX_ES_BURA_01").firepowerBP - 10000;
    } else if (id == "HARV" && (warhead == "HARVWH" || warhead == "HARVWHE") &&
               applies("HX_S_MINER_01", from)) {
        add += gCatalog->at("HX_S_MINER_01").firepowerBP - 10000;
    }

    // Combine the armor-dependent ammo tier with the model bonus once (§14).
    // Use the original native hit for every victim, including area damage.
    const auto& ammo = gAmmo[0];
    const bool hasAmmo = (infantry && ammo.antiInfantry && applies("HX_U_UNI_01", from)) ||
                         (vehicle && ammo.antiArmor && applies("HX_U_UNI_02", from));
    int ratio = 0, pct = 100;
    if (hasAmmo) {
        ratio = MapClass::GetTotalDamage(10000, wh, to->GetTechnoType()->Armor, 0);
        pct = ammo.ammoPercent(infantry, ratio);
        add += 100LL * (pct - 100);
    }
    const int scaled = add > 0 ? hex::epsilon::scale(amount, 10000 + int(std::min<std::int64_t>(10000, add))) : amount;
    if (traceEnabled && gAmmoSamples < 30 && (hasAmmo || crewBonus)) {
        ++gAmmoSamples;
        log("ammo house=0 target=" + std::string(to->GetTechnoType()->ID) +
            " ratio=" + std::to_string(ratio) + " pct=" + std::to_string(pct) +
            " damage=" + std::to_string(amount) + "->" + std::to_string(scaled) +
            " source=" + std::string(id) + " crew=" + std::to_string(crewBonus));
    }
    return scaled;
}
