// The live sampler and per-hit callbacks must use the same seat and per-card
// permission checks. A unit that witnesses a story event is not necessarily
// an allowed recipient of the selected card.
static bool missionController(HouseClass* owner) {
    return owner && owner==HouseClass::CurrentPlayer && owner->IsHumanPlayer && !owner->IsObserver();
}
static bool missionControlled(TechnoClass* unit) {
    return unit && missionController(unit->Owner) && seatOf(unit->Owner)==0 &&
           !unit->MindControlledBy &&
           !unit->MindControlledByAUnit && !unit->MindControlledByHouse;
}
static bool missionExcluded(TechnoClass* unit) {
    if(!unit || !unit->GetTechnoType()) return true;
    const auto id=unit->GetTechnoType()->ID;
    if(mission && mission->trial.row) return mission->trial.excluded.count(id)!=0;
    return hex::campaign::contains("CAWA2A CAWA2B CAWA2C CAWA2D",id);
}
static bool missionModel(TechnoClass* object) {
    if(!missionControlled(object) || missionExcluded(object)) return false;
    const auto id=object->GetTechnoType()->ID;
    if(!mission || !mission->trial.row) return MissionPolicy::unit(id);
    const bool reality=std::string_view(mission->trial.row->map)=="EREALITY.MAP";
    // General cards are category-wide. A real selectable reinforcement
    // outside a named starting roster may qualify, never a scripted prop.
    if(reality || (!mission->trial.object(id) && gDriver && gDriver->current().matchConfig().campaignSix())) {
        const auto kind=object->WhatAmI();
        auto* type=object->GetTechnoType();
        if(kind!=AbstractType::Infantry && kind!=AbstractType::Unit &&
           (reality || categoryOf(type)!=hex::Category::Aircraft)) return false;
        return hex::campaign::Story::ordinary(id,type->Selectable,type->IsSelectableCombatant,
            type->Insignificant,type->DeathWeapon ? type->DeathWeapon->ID : "");
    }
    return mission->trial.object(id);
}
static bool missionOwned(TechnoClass* unit) {
    return missionModel(unit) && (!unit->Transporter || missionModel(unit->Transporter));
}
static bool missionSix() {
    return mission && gDriver && gDriver->current().matchConfig().campaignSix();
}
// Keep E23 scripted actors outside all regular card effects. The playable
// Libra forms can receive only repeatable personal tactics after handover.
// The map's marker objects and cinematic stand-ins are never beneficiaries.
static bool missionTacticalTarget(TechnoClass* unit) {
    if(!mission || !missionControlled(unit) || !unit->GetTechnoType() ||
       unit->WhatAmI()==AbstractType::Building) return false;
    if(missionOwned(unit)) return true;
    if(!mission->trial.row || std::string_view(mission->trial.row->map)!="EREALITY.MAP" ||
       unit->Transporter || unit->WhatAmI()!=AbstractType::Infantry) return false;
    auto* type=unit->GetTechnoType();
    return type->Selectable && type->IsSelectableCombatant && !type->Insignificant &&
        hex::campaign::contains("LIBRA LIBRA1 LIBRA2 LIBRA3 LIBRA4 LIBRA6 LIBRA7 LIBRA8",type->ID);
}
static bool missionLogistics(TechnoTypeClass* type) {
    return type && type->WhatAmI()==AbstractType::UnitType &&
        (static_cast<UnitTypeClass*>(type)->Harvester || hex::runtime::transport(type->ID));
}
static bool missionCrushable(TechnoTypeClass* t) {
    if(!t || !t->Crushable || !t->Selectable || !t->IsSelectableCombatant || t->Insignificant) return false;
    const auto kind=categoryOf(t);
    if(kind!=hex::Category::Infantry && kind!=hex::Category::Vehicle) return false;
    const auto tags=productTags(0,t);
    return !tags.ace && !tags.epic && !tags.nonCombat && !tags.logistics;
}
static bool missionOrderApplies(const std::string&,TechnoTypeClass*);
static bool missionCardApplies(const std::string& id,TechnoClass* unit) {
    if(!missionOwned(unit)) return false;
    const auto model=unit->GetTechnoType()->ID;
    if(missionSix()) {
        auto* type=unit->GetTechnoType();
        using hex::Category;
        const auto category=categoryOf(type);
        if(id=="HX_U_INF_10") return missionOrderApplies(id,type);
        if(id=="HX_U_STR_24" && mission->trial.row)
            return mission->trial.row->side==3 && missionCrushable(type);
        if(id=="HX_U_UNI_06" || id=="HX_U_UNI_10") return category==Category::Infantry;
        if(id=="HX_U_UNI_08" || id=="HX_U_UNI_12" || id=="HX_U_ARM_11") return category==Category::Vehicle;
        if(id=="HX_U_UNI_07") return category==Category::Aircraft;
        if(id=="HX_U_UNI_05") return missionLogistics(type);
        if(id=="HX_U_UNI_01" || id=="HX_U_UNI_02")
            return category==Category::Infantry || category==Category::Vehicle || category==Category::Aircraft;
        if(const auto* root=hex::campaign::lineage(id))
            return missionCardApplies(root,unit) || (id=="HX_A_IFV_20" && missionCardApplies("HX_A_IFV_02",unit));
    }
    if(mission && mission->trial.row) {
        if(id=="HX_E_GENE_01" && std::string_view(model)=="SAVG" && unit->InitialOwner!=unit->Owner)
            return false;
        if(std::string_view(mission->trial.row->map)=="EREALITY.MAP")
            return id=="HX_U_UNI_01" || (id=="HX_U_UNI_06" && unit->WhatAmI()==AbstractType::Infantry);
        return mission->trial.affects(id,model);
    }
    if(!mission) return false;
    // A01 units can witness one card without qualifying for another. For
    // example, an engineer can gain infantry health but is not an ammo gun.
    for(const auto& rule:mission->policy.cards) if(rule.id==id) {
        if(rule.condition=="Crew") return !rule.models.empty() && rule.models.front()==model;
        return std::find(rule.models.begin(),rule.models.end(),model)!=rule.models.end();
    }
    return false;
}
static bool missionCrew(TechnoClass* vehicle,TechnoClass* rider) {
    if(!vehicle || !missionControlled(rider) || rider->Transporter!=vehicle || missionExcluded(rider))
        return false;
    if(missionSix() && missionCardApplies("HX_A_IFV_20",vehicle)) {
        const auto& grants=gDriver->current().view(0).grants;
        if(std::any_of(grants.begin(),grants.end(),[](const auto& g){return g.card=="HX_A_IFV_20";}))
            return rider->WhatAmI()==AbstractType::Infantry;
    }
    if(!missionCardApplies("HX_A_IFV_02",vehicle) || !missionOwned(rider)) return false;
    const auto model=rider->GetTechnoType()->ID;
    if(!mission->trial.row) return hex::campaign::contains("E1 GGI",model);
    for(const auto& card:mission->trial.row->cards)
        if(std::string_view(card.id)=="HX_A_IFV_02") return hex::campaign::contains(card.partners,model);
    return false;
}
static bool missionOrderApplies(const std::string& id, TechnoTypeClass* type) {
    if(!mission || !type) return false;
    if(missionSix() && hex::campaign::generalOrder(id)) {
        const auto& trial=mission->trial;
        if(trial.row ? !(trial.production.count(type->ID) || trial.combatOrders.count(type->ID)) :
                       hex::campaign::productionLine(type->ID)<0) return false;
        const auto cat=categoryOf(type);
        const bool infantry=cat==hex::Category::Infantry,vehicle=cat==hex::Category::Vehicle;
        if(id=="HX_U_ECO_03" || id=="HX_U_INF_10") return infantry;
        if(id=="HX_U_ECO_04" || id=="HX_U_STR_03") return vehicle;
        if(id=="HX_U_STR_02") {
            auto tags=productTags(0,type);
            return (infantry && !tags.nonCombat && !tags.ace) || (vehicle && !tags.logistics);
        }
        if(id=="HX_U_STR_08") {
            if(!vehicle || productTags(0,type).logistics) return false;
            for(size_t slot=0;slot<2;++slot) {
                auto* w=type->GetWeapon(slot,false).WeaponType;
                if(w && w->Damage>0 && w->Warhead && !w->Warhead->MindControl && !w->Warhead->Temporal) return true;
            }
            return false;
        }
        return infantry || vehicle || cat==hex::Category::Aircraft;
    }
    if(missionSix() && hex::campaign::lineage(id)) return missionOrderApplies(hex::campaign::lineage(id),type);
    return !mission->trial.row || mission->trial.affects(id,type->ID);
}
static bool missionOrderAllowed(TechnoTypeClass* type) {
    if(!type || !mission || gHouses.empty() || !missionController(gHouses.front())) return false;
    const auto id=type->ID;
    if(!mission->trial.row) return hex::campaign::productionLine(id)>=0 ||
        hex::campaign::contains("GAPOWR GAAIRC GAPILE GAWEAP GAPILL NASAM GAWALL GAGUN GAGATE_C GAGATE_D",id);
    return mission->trial.object(id);
}

// HX_A_IFV_01 protects the vehicle's passenger. The map need not also offer
// a combat card for that passenger (e.g. A03 only lists the FV itself).
// Only a single same-controller infantryman may enter the regular rescue loop.
static bool missionRescue(TechnoClass* vehicle) {
    if((!missionCardApplies("HX_A_IFV_01",vehicle) && !missionCardApplies("HX_A_IFV_20",vehicle)) ||
       vehicle->WhatAmI()!=AbstractType::Unit ||
       !hex::campaign::contains("FV AMC",vehicle->GetTechnoType()->ID) ||
       vehicle->Passengers.NumPassengers!=1) return false;
    auto* rider=vehicle->Passengers.FirstPassenger;
    return missionControlled(rider) && !missionExcluded(rider) && rider->IsAlive && rider->Health>0 &&
           rider->WhatAmI()==AbstractType::Infantry && rider->Transporter==vehicle &&
           (mission->trial.row || MissionPolicy::unit(rider->GetTechnoType()->ID));
}
