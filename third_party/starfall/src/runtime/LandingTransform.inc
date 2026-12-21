// Reservations are local to one dispatch pass and can be reconstructed from the saved events.
std::map<DWORD,CellStruct> landingSites;
bool landingUnitReady(FootClass* unit) {
    auto loco=unit->Locomotor?locomotion_cast<JumpjetLocomotionClass*>(unit->Locomotor):nullptr;
    return unit->Owner && loco && !loco->Is_Piggybacking() && unit->IsOnMap && !unit->InLimbo && !unit->Transporter &&
        !unit->IsCrashing && !unit->IsSinking && !unit->IsFallingDown && !unit->IsImmobilized &&
        !unit->IsBeingWarpedOut() && !unit->IsAttackedByLocomotor && !ForceMove::locked(unit) &&
        !unit->Absorbed && !busyForMovementChange(unit) && !UnitMount::mounted(unit);
}
bool landingSiteFree(FootClass* unit,TechnoTypeClass* to,CellStruct site) {
    auto& map=MapClass::Instance;
    auto cell=map.TryGetCellAt(site);
    if(!cell || !map.IsWithinUsableArea(site,false) || cell->ContainsBridge() || cell->GetBuilding() ||
        cell->GetTerrain(false) || (cell->Jumpjet && cell->Jumpjet!=unit) ||
        !cell->IsClearToMove(to->SpeedType,true,true,-1,to->MovementZone,-1,false)) return false;
    for(auto obj=cell->GetContent();obj;obj=obj->NextObject)
        if(obj!=unit && obj->IsAlive && (obj->AbstractFlags&AbstractFlags::Techno)!=AbstractFlags::None && !obj->IsInAir()) return false;
    for(const auto& [id,pos]:landingSites) if(id!=unit->UniqueID && pos==site) return false;
    return true;
}
bool queueLanding(FootClass* unit,TechnoTypeClass* to,const Skill& skill,Event& e,int nextDraw,AnimTypeClass* animation) {
    auto from=unit->GetTechnoType();
    if(!landingUnitReady(unit) || !groundFlightPair(from,to,true) ||
        (!publicPhobosConverter() && !nativeConversionTypesSafe(from,to)) ||
        landingSites.contains(unit->UniqueID)) return false;
    const auto center=unit->GetMapCoords();
    for(int radius=0;radius<=3;++radius) for(int y=-radius;y<=radius;++y) for(int x=-radius;x<=radius;++x) {
        if(std::max(std::abs(x),std::abs(y))!=radius) continue;
        CellStruct site{short(center.X+x),short(center.Y+y)};
        if(!landingSiteFree(unit,to,site)) continue;
        e.landing=LandingOrder{unit->UniqueID,static_cast<DWORD>(unit->Owner->ArrayIndex),
            static_cast<DWORD>(Unsorted::CurrentFrame),site,from->ID,to->ID,skill.id,nextDraw};
        if(animation) {e.landing->animation=animation->ID;e.landing->landFirst=true;}
        landingSites.emplace(unit->UniqueID,site);
        unit->SetTarget(nullptr);
        unit->SetDestination(MapClass::Instance.GetCellAt(site),true);
        unit->ForceMission(Mission::Move);
        pending.push_back(std::move(e));
        return true;
    }
    return false;
}
enum class LandingStatus { Waiting, Converted, Failed };
std::set<DWORD> transformingBodies;

bool queueTransformAnimation(UnitClass* unit,TechnoTypeClass* to,const PassiveAction& action,
        const Skill& skill,Event& event,int nextDraw) {
    if(landingSites.contains(unit->UniqueID) || !unit->Locomotor || unit->Transporter || unit->Absorbed ||
        unit->Deploying || unit->Undeploying || ForceMove::locked(unit) || UnitMount::mounted(unit)) return false;
    LandingOrder order{unit->UniqueID,static_cast<DWORD>(unit->Owner->ArrayIndex),
        static_cast<DWORD>(Unsorted::CurrentFrame),unit->GetMapCoords(),unit->Type->ID,to->ID,skill.id,nextDraw};
    order.phase=LandingOrder::Phase::Stopping;
    order.animation=action.transformAnim->ID;
    order.landFirst=action.landFirst;
    unit->ClearMegaMissionData();
    unit->NavQueue.Count=0;
    unit->SetTarget(nullptr);
    unit->SetDestination(nullptr,true);
    unit->StopMoving();
    unit->ForceMission(Mission::Guard);
    landingSites.emplace(order.unit,order.cell);
    event.landing=std::move(order);
    pending.push_back(std::move(event));
    return true;
}

LandingStatus advanceTransformAnimation(LandingOrder& order,UnitClass* unit,UnitTypeClass* to) {
    using Phase=LandingOrder::Phase;
    AnimClass* anim=nullptr;
    if(order.phase==Phase::Playing) {
        AttachedAnim record{order.animationId,order.animationSlot};
        anim=AnimFrame{}.resolve(record);
        order.animationSlot=record.slot;
    }
    auto fail=[&]() {
        transformingBodies.erase(order.unit);
        if(anim) anim->TimeToDie=true;
        if(unit) unit->MarkForRedraw();
        return LandingStatus::Failed;
    };
    if(!unit || !alive(unit) || !unit->IsOnMap || unit->InLimbo || !to || !unit->Owner ||
        unit->Owner->ArrayIndex!=order.house || unit->Type->ID!=order.from || !unit->Locomotor ||
        unit->Destination || unit->Transporter || unit->Absorbed || unit->Deploying || unit->Undeploying ||
        ForceMove::locked(unit) || UnitMount::mounted(unit)) return fail();
    const bool moving=unit->Locomotor->Is_Moving() || unit->Locomotor->Is_Moving_Now();
    if(order.landFirst && unit->Type->Locomotor==LocomotionClass::CLSIDs::Jumpjet &&
        to->Locomotor==LocomotionClass::CLSIDs::Drive && !landingSiteFree(unit,to,unit->GetMapCoords())) return fail();
    if(order.phase==Phase::Stopping) {
        if(static_cast<DWORD>(Unsorted::CurrentFrame)-order.started>=450) return fail();
        if(moving) return LandingStatus::Waiting;
        if(!canTransformUnit(unit,to,publicPhobosConverter(),order.landFirst)) return fail();
        auto type=AnimTypeClass::Find(order.animation.c_str());
        if(!type || !(anim=playSkillAnim(type,unit,unit->Location,unit->Owner))) return fail();
        order.animationId=anim->UniqueID;
        order.animationSlot=AnimClass::Array.Count-1;
        order.cell=unit->GetMapCoords();
        order.phase=Phase::Playing;
        transformingBodies.insert(order.unit);
        unit->MarkForRedraw();
        return LandingStatus::Waiting;
    }
    if(moving || unit->GetMapCoords()!=order.cell) return fail();
    if(anim && !anim->TimeToDie && order.animation==anim->Type->ID) return LandingStatus::Waiting;
    transformingBodies.erase(order.unit);
    unit->MarkForRedraw();
    return transformUnit(unit,to,publicPhobosConverter(),order.landFirst)?LandingStatus::Converted:LandingStatus::Failed;
}
LandingStatus advanceLanding(LandingOrder& order,const Objects& objects) {
    auto target=findLive(objects,order.unit);
    auto vehicle=target && target->WhatAmI()==AbstractType::Unit?static_cast<UnitClass*>(target):nullptr;
    if(order.phase!=LandingOrder::Phase::Landing) return advanceTransformAnimation(order,vehicle,UnitTypeClass::Find(order.to.c_str()));
    if(!vehicle && (!target || target->WhatAmI()!=AbstractType::Infantry)) return LandingStatus::Failed;
    auto unit=static_cast<FootClass*>(target);
    TechnoTypeClass* to=vehicle?static_cast<TechnoTypeClass*>(UnitTypeClass::Find(order.to.c_str())):InfantryTypeClass::Find(order.to.c_str());
    auto from=unit->GetTechnoType();
    if(!to || !unit->Owner || unit->Owner->ArrayIndex!=order.house || from->ID!=order.from ||
        !landingUnitReady(unit) || !groundFlightPair(from,to,true)) return LandingStatus::Failed;
    auto loco=locomotion_cast<JumpjetLocomotionClass*>(unit->Locomotor);
    auto cell=MapClass::Instance.GetCellAt(order.cell);
    if(static_cast<DWORD>(Unsorted::CurrentFrame)-order.started>=450 || !landingSiteFree(unit,to,order.cell) ||
        (unit->Destination && unit->Destination!=cell)) {
        if(unit->Destination==cell) {
            unit->SetDestination(nullptr,true);
            loco->Stop_Moving();
            unit->ForceMission(Mission::Guard);
        }
        if(loco->State==JumpjetLocomotionClass::Descending && unit->GetHeight()>0)
            loco->State=JumpjetLocomotionClass::Ascending;
        return LandingStatus::Failed;
    }
    if(unit->GetMapCoords()!=order.cell) return LandingStatus::Waiting;
    if(loco->State==JumpjetLocomotionClass::Grounded && unit->GetHeight()==0) {
        if(unit->Destination || loco->Is_Moving() || loco->Is_Moving_Now()) return LandingStatus::Waiting;
        if(!order.animation.empty()) {
            order.phase=LandingOrder::Phase::Stopping;
            return advanceTransformAnimation(order,vehicle,static_cast<UnitTypeClass*>(to));
        }
        return transformUnit(unit,to,publicPhobosConverter(),true)?LandingStatus::Converted:LandingStatus::Failed;
    }
    // BalloonHover normally stays aloft after reaching a destination. Request the
    // native descent once the engine has reached its landing position. Infantry
    // park at a subcell and clear Destination there instead of centring on the cell.
    const auto offset=unit->Location-cell->GetCoords();
    const bool atLandingPosition=vehicle?(std::abs(offset.X)<32 && std::abs(offset.Y)<32):!unit->Destination;
    if(from->BalloonHover && atLandingPosition &&
        loco->State==JumpjetLocomotionClass::Hovering) {
        unit->SetDestination(nullptr,true);
        loco->Stop_Moving();
        loco->State=JumpjetLocomotionClass::Descending;
    }
    return LandingStatus::Waiting;
}
