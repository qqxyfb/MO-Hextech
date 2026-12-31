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
    if(std::string_view(mission->trial.row->map)=="EREALITY.MAP") {
        const auto kind=object->WhatAmI();
        auto* type=object->GetTechnoType();
        if(kind!=AbstractType::Infantry && kind!=AbstractType::Unit) return false;
        return hex::campaign::Story::ordinary(id,type->Selectable,type->IsSelectableCombatant,
            type->Insignificant,type->DeathWeapon ? type->DeathWeapon->ID : "");
    }
    return mission->trial.object(id);
}
static bool missionOwned(TechnoClass* unit) {
    return missionModel(unit) && (!unit->Transporter || missionModel(unit->Transporter));
}
static bool missionCardApplies(const std::string& id,TechnoClass* unit) {
    if(!missionOwned(unit)) return false;
    const auto model=unit->GetTechnoType()->ID;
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
    if(!missionCardApplies("HX_A_IFV_02",vehicle) || !missionOwned(rider) || rider->Transporter!=vehicle)
        return false;
    const auto model=rider->GetTechnoType()->ID;
    if(!mission->trial.row) return hex::campaign::contains("E1 GGI",model);
    for(const auto& card:mission->trial.row->cards)
        if(std::string_view(card.id)=="HX_A_IFV_02") return hex::campaign::contains(card.partners,model);
    return false;
}
static bool missionOrderApplies(const std::string& id, TechnoTypeClass* type) {
    return mission && type && (!mission->trial.row || mission->trial.affects(id,type->ID));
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
    if(!missionCardApplies("HX_A_IFV_01",vehicle) || vehicle->WhatAmI()!=AbstractType::Unit ||
       !hex::campaign::contains("FV AMC",vehicle->GetTechnoType()->ID) ||
       vehicle->Passengers.NumPassengers!=1) return false;
    auto* rider=vehicle->Passengers.FirstPassenger;
    return missionControlled(rider) && !missionExcluded(rider) && rider->IsAlive && rider->Health>0 &&
           rider->WhatAmI()==AbstractType::Infantry && rider->Transporter==vehicle &&
           (mission->trial.row || MissionPolicy::unit(rider->GetTechnoType()->ID));
}
