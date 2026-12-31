namespace ActiveSkills {
bool orderArea(unsigned long unit,CellStruct& center,int& radius,MouseCursorType& style) {
    auto it=UnitOrders::orders.find(unit);
    if(it==UnitOrders::orders.end()) return false;
    center=it->second.center;radius=it->second.radius;
    style=UnitOrders::isAutoEnter(it->second.id)?MouseCursorType::Enter:MouseCursorType::Attack;
    return true;
}
std::vector<int> held(TechnoClass* unit) {
    std::vector<int> result;
    if(specs.empty() || !alive(unit)) return result;
    auto ids=boundSkills(unit->GetTechnoType()->ID);extraSkills(unit,&ids);
    for(const auto& id:ids) {
        auto it=std::lower_bound(specs.begin(),specs.end(),id,[](const Spec& s,const string& key){return s.id<key;});
        if(it!=specs.end() && it->id==id && !suppressed(unit->UniqueID,id)) result.push_back(static_cast<int>(it-specs.begin()));
    }
    return result;
}
int deploySkill(TechnoClass* unit) {
    for(int index:held(unit)) if(specs[index].useDeploy) return index;
    return -1;
}
bool readyCaster(TechnoClass* unit,HouseClass* house) {
    return alive(unit) && unit->Owner==house && unit->IsOnMap && !unit->InLimbo && !unit->Transporter &&
           !HexRuntime::timeStopped(unit) && !ForceMove::locked(unit) &&
           !actionLocked(unit) && !Taunt::targetOf(unit) && !unit->Deactivated && !unit->IsUnderEMP() && !unit->IsSinking && !unit->IsBeingWarpedOut();
}
// The same availability check serves the button preview and the synchronized cast.
bool casterAnimation(TechnoClass* unit,const Spec& spec,bool play) {
    if(!alive(unit) || unit->InLimbo || !unit->IsOnMap || unit->Transporter) return false;
    if(auto infantry=abstract_cast<InfantryClass*>(unit)) {
        const auto sequence=spec.infantrySequence;
        return play?InfantryCastArt::play(infantry,sequence,false):InfantryCastArt::frameCount(infantry,sequence)>0;
    }
    if(auto vehicle=abstract_cast<UnitClass*>(unit)) {
        if(!spec.vehicleFire) return false;
        const auto type=vehicle->Type;
        if(!type->Voxel) {
            if(type->Turret || type->FiringFrames<=0) return false;
            // The native SHP firing counter counts down once per tick, two ticks per art frame.
            if(play && vehicle->CurrentFiringFrame<0) vehicle->CurrentFiringFrame=2*type->FiringFrames-1;
            return true;
        }
        if(!type->Turret || !type->TurretRecoil) return false;
        bool available=false;
        for(auto recoil:{&vehicle->TurretRecoil,&vehicle->BarrelRecoil}) {
            if(!recoil->Turret.Travel) continue;
            available=true;
            if(play) {
                recoil->TravelSoFar=0.0f;
                recoil->Fire();
            }
        }
        return available;
    }
    if(auto building=abstract_cast<BuildingClass*>(unit); building && spec.buildingSlot!=BuildingAnimSlot::None) {
        return buildingAnimation(building,spec.buildingSlot,play);
    }
    return false;
}
bool conditionsMet(TechnoClass* unit,const Spec& spec,bool displayOnly) {
    if(spec.casterAnimationOnly && !casterAnimation(unit,spec,false)) return false;
    if(!spec.hasConditions) return true;
    const auto& skill=skills.at(spec.id);
    auto hp=displayOnly?UnitHealth::snapshot(unit):UnitHealth::read(unit);
    if(!matchesHolderState(unit,skill,skill.requiredMask?stateOf(unit):0,hp,displayOnly)) return false;
    // Sampling and duration clocks advance in simulation even when nobody selects the unit.
    if(skill.nearby.range) {
        auto sample=nearbySamples.find({unit->UniqueID,skill.id});
        if(sample==nearbySamples.end() || !sample->second.matches || sample->second.owner!=unit->Owner->ArrayIndex) return false;
    }
    if(!skill.stateDelayFrames) return true;
    auto timer=stateTimers.find({unit->UniqueID,skill.id});
    return timer!=stateTimers.end() && static_cast<unsigned>(Unsorted::CurrentFrame)-timer->second.start>=skill.stateDelayFrames;
}
int remaining(TechnoClass* unit,const Spec& spec) {
    auto owner=counts.find(unit->UniqueID);
    if(owner==counts.end()) return 0;
    auto it=owner->second.find(spec.id);
    if(it==owner->second.end()) return 0;
    unsigned now=Unsorted::CurrentFrame;
    return it->second.next>now?static_cast<int>(it->second.next-now):0;
}
bool playable(CellStruct p) {
    return p.X>=0 && p.Y>=0 && p.X<512 && p.Y<512 && MapClass::Instance.TryGetCellAt(p) && MapClass::Instance.IsWithinUsableArea(p,false);
}
bool aim(const Spec& skill,TechnoClass* caster,TechnoClass* target,CellStruct cursor,CellStruct& end) {
    if(!alive(caster) || !caster->Owner) return false;
    auto start=caster->GetMapCoords();
    if(skill.kind==Kind::None) {end=start;return true;}
    if(skill.kind==Kind::Unit) {
        if(!alive(target) || target->InLimbo || !target->IsOnMap || !target->Owner) return false;
        cursor=target->GetMapCoords();
        auto house=caster->Owner;
        bool allied=house->IsAlliedWith(target->Owner);
        string relation=house==target->Owner?"self":allied?"allies":target->Owner->IsNeutral()?"neutral":"enemies";
        if(!skill.houses.empty() && !includes(skill.houses,"all") && !includes(skill.houses,relation)) return false;
        if(house!=target->Owner && !allied) {
            if(target->Disguised && !target->IsClearlyVisibleTo(house)) return false;
            if(target->CloakState!=CloakState::Uncloaked) {
                auto cell=MapClass::Instance.TryGetCellAt(cursor);
                if(!cell || house->ArrayIndex<0 || house->ArrayIndex>=24 || !cell->Sensors_InclHouse(house->ArrayIndex)) return false;
            }
        }
    }
    if(!playable(cursor)) return false;
    int dx=cursor.X-start.X,dy=cursor.Y-start.Y;
    int squared=dx*dx+dy*dy;
    if(skill.kind!=Kind::Direction) {
        end=cursor;return !skill.range || squared<=skill.range*skill.range;
    }
    if(!squared) return false;
    double length=std::sqrt(static_cast<double>(squared));
    // Keep the endpoint inside the map at the edge, along the same ray.
    for(int d=skill.distance;d>0;--d) {
        end={static_cast<short>(start.X+std::lround(d*dx/length)),static_cast<short>(start.Y+std::lround(d*dy/length))};
        if(playable(end)) return true;
    }
    return false;
}
bool execute(int sender,int index,unsigned long casterId,unsigned long targetId,CellStruct cursor) {
    if(!ready) readSkills();
    if(index<0 || static_cast<size_t>(index)>=specs.size() || sender<0 || sender>=HouseClass::Array.Count) return false;
    auto house=HouseClass::Array.Items[sender];
    if(!house || house->Defeated || house->IsObserver() || !ScenarioClass::Instance) return false;
    Objects live;
    for(auto unit:TechnoClass::Array) if(alive(unit)) live.emplace(unit->UniqueID,unit);
    auto caster=findLive(live,casterId);
    const auto& spec=specs[index];
    if(!readyCaster(caster,house) || !ownsPassive(caster,spec.id) || remaining(caster,spec)>0 || !conditionsMet(caster,spec,false)) return false;
    auto target=spec.kind==Kind::Unit?findLive(live,targetId):nullptr;
    CellStruct end{};
    if(!aim(spec,caster,target,cursor,end)) return false;
    const auto& skill=skills.at(spec.id);
    const auto origin=caster->GetCenterCoords();
    const auto impact=target?target->GetCenterCoords():MapClass::Instance.GetCellAt(end)->GetCoordsWithBridge();
    std::optional<DirStruct> heading;
    if(spec.interruptOrders && spec.kind!=Kind::None) {
        if(target) {
            if(origin.X!=impact.X || origin.Y!=impact.Y) heading=caster->GetTargetDirection(target);
        } else {
            const auto chosen=spec.kind==Kind::Direction?cursor:end;
            if(chosen!=caster->GetMapCoords()) heading=caster->GetTargetDirection(MapClass::Instance.GetCellAt(chosen));
        }
    }
    auto finish=[&]() {
        auto ownerUnit=findLive(live,casterId);
        if(spec.hasCasterAnimation()) {
            if(!casterAnimation(ownerUnit,spec,true) && spec.casterAnimationOnly) return false;
        }
        if(heading && ownerUnit && ownerUnit->IsOnMap && !ownerUnit->InLimbo && !ownerUnit->Transporter &&
           (ownerUnit->WhatAmI()!=AbstractType::Building || ownerUnit->HasTurret())) {
            auto face=[&](FacingClass& facing) {
                facing.SetDesired(*heading);
                facing.SetCurrent(*heading);
            };
            face(ownerUnit->PrimaryFacing);
            face(ownerUnit->SecondaryFacing);
            if(auto foot=abstract_cast<FootClass*>(ownerUnit); foot && foot->Locomotor) {
                if(auto jumpjet=locomotion_cast<JumpjetLocomotionClass*>(foot->Locomotor))
                    face(jumpjet->LocomotionFacing);
            }
            ownerUnit->MarkForRedraw();
        }
        if(skill.triggerAnim) {
            const bool atTarget=skill.animTarget=="target" && spec.kind!=Kind::None;
            auto unit=atTarget?(spec.kind==Kind::Unit?findLive(live,targetId):nullptr):ownerUnit;
            playSkillAnim(skill.triggerAnim,unit,atTarget?impact:origin,house);
        }
        if(skill.hasTriggerAudio()) playTriggerAudio(skill,house,ownerUnit?ownerUnit->GetCenterCoords():origin);
        if(ownerUnit && skill.trackTriggers) recordTrigger(skill,casterId,ownerUnit);
        if(ownerUnit) counts[casterId][spec.id].next=static_cast<unsigned>(Unsorted::CurrentFrame)+skill.cooldown;
        return true;
    };
    if(!skill.actions.empty()) {
        const auto& action=skill.actions.front();
        if(action.action=="startunitorder") return UnitOrders::start(caster,action.order,end,spec.radius) && finish();
        if(action.action=="cancelunitorder") return UnitOrders::cancel(caster,action.order) && finish();
    }
    if(spec.jump || spec.eject) {
        const bool started=spec.jump?ForceMove::jump(caster,end,*spec.jump):ForceMove::eject(caster,end,*spec.eject);
        if(!started) return false;
        UnitOrders::orders.erase(casterId);
        return finish();
    }
    if(spec.interruptOrders) {
        UnitOrders::cancel(caster);
        if(auto foot=abstract_cast<FootClass*>(caster)) {
            foot->ClearMegaMissionData();
            foot->NavQueue.Count=0;
            foot->StopMoving();
            foot->SetDestination(nullptr,true);
        }
        caster->SetTarget(nullptr);
        caster->ForceMission(Mission::Stop);
    }
    if(skill.actions.empty()) return finish();
    auto e=eventSnapshot("oncast",caster,target,caster,target,0);
    e.hasImpact=true;e.impact=MapClass::Instance.GetCellAt(end)->GetCoordsWithBridge();
    e.castAim=cursor;e.castOrigin=caster->GetMapCoords();
    if(spec.kind!=Kind::None && !target) e.distance=distanceCells(e.origin,e.impact);
    e.stackSnapshot[spec.id]=unitStacks(caster,spec.id);
    auto prev=activeObjects;activeObjects=&live;
    bool success=applyResults(skill,e,caster,live);
    activeObjects=prev;
    if(e.scriptedHeading) heading.reset();
    return success && finish();
}
}
