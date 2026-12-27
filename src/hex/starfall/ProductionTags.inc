// Additional flags never replace the native production category.
static bool airVehicle(const TechnoTypeClass* type) {
    return type->ConsideredAircraft || type->BalloonHover || type->JumpJet;
}

static hex::ProductTags productTags(int seat, TechnoTypeClass* type) {
    hex::ProductTags t;
    const auto kind=type->WhatAmI();
    const std::string_view id=type->ID;
    if(kind==AbstractType::UnitType) {
        t.epic=hex::runtime::epic(id);
        t.flying=airVehicle(type);
        t.logistics=hex::runtime::logistics(id,static_cast<UnitTypeClass*>(type)->Harvester);
        if(static_cast<UnitTypeClass*>(type)->Harvester) t.traits.push_back("harvester");
        if(type->Naval) t.traits.push_back("naval");
        if(hex::runtime::transport(type->ID)) t.traits.push_back("transport");
    } else if(kind==AbstractType::InfantryType) {
        t.ace=hex::runtime::hero(id);
        auto* inf=static_cast<InfantryTypeClass*>(type);
        // HasPrimary is not populated from the rules. Inspect the actual loadout.
        const bool armed=type->Weapon[0].WeaponType || type->Weapon[1].WeaponType;
        t.nonCombat=!hex::runtime::combatInfantry(id,armed,inf->Engineer || inf->Infiltrate);
    }
    if(t.epic || t.ace) {
        int n=0;
        if(seat>=0 && seat<int(gHouses.size()) && gHouses[seat])
        for(auto* b:gHouses[seat]->Buildings) {
            if(!b || !b->Type || !b->IsAlive || b->Health<=0 || b->InLimbo || !b->IsOnMap ||
               b->Deactivated || b->BeingWarpedOut || b->Type->Factory!=kind ||
               b->Type->Naval!=type->Naval || b->CurrentMission==Mission::Construction ||
               b->CurrentMission==Mission::Selling) continue;
            ++n;
        }
        t.factories=std::max(1,n);
        t.multipleBP=int(RulesClass::Instance->MultipleFactory*10000+0.5);
    }
    return t;
}

static void updateFieldUnit(TechnoClass* unit,TechnoTypeClass* type,const hex::Stats& stats,
                            UnitMods& mods,hex::Frame now) {
    if(unit->InLimbo || !unit->IsOnMap || unit->Health<=0 || unit->BeingWarpedOut ||
       unit->TemporalTargetingMe || unit->WarpingOut) return;
    if(stats.infantryRegen || stats.vehicleNanoRepair) {
        auto rules=RulesClass::Instance;
        const auto hp=UnitHealth::read(unit);
        const bool inf=stats.infantryRegen;
        const int delta=mods.recovery.tick(now,inf,
            inf?rules->SelfHealInfantryFrames:rules->SelfHealUnitFrames,
            inf?rules->SelfHealInfantryAmount:rules->SelfHealUnitAmount,hp.current,hp.maximum);
        if(delta) {
            if(mods.noHeal<=gDriver->current().frame()) UnitHealth::heal(unit,hp.current+delta);
            unit->MarkForRedraw();
            if(traceEnabled) log("recover type="+std::string(type->ID)+" id="+std::to_string(unit->UniqueID)+
                " hp="+std::to_string(hp.current)+" delta="+std::to_string(delta)+" frame="+std::to_string(now));
        }
    } else mods.recovery.next=-1;
    // 视野加成只作用于本地玩家的观察结果，不影响共享模拟状态。
    if(unit->Owner!=gHouses[gLocal]) {mods.sight=0; return;}
    if(!stats.visionBonus || type->Sight<=0 || unit->Deactivated) {mods.sight=0; return;}
    auto xy=unit->GetMapCoords();
    const int radius=std::min(255,type->Sight+stats.visionBonus);
    if(mods.sight==radius && xy.X==mods.x && xy.Y==mods.y &&
       (now+unit->UniqueID)%hex::TicksPerSecond!=0) return;
    auto* cell=MapClass::Instance.TryGetCellAt(xy);
    if(!cell) return;
    auto center=cell->GetCoordsWithBridge();
    for(BYTE pass:{0,1}) MapClass::Instance.RevealArea2(&center,radius,unit->Owner,0,0,0,1,pass);
    mods.sight=radius; mods.x=xy.X; mods.y=xy.Y;
}
