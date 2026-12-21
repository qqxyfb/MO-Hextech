// Relations are keyed by game object ID. Pointers are never persisted.
namespace Mount {
using UnitMount::links;
using UnitMount::Link;
bool rebind=false;
bool restoringSeat=false;
TechnoClass* attackTarget(TechnoClass* source,AbstractClass* candidate);
bool permits(TechnoClass* recipient,TechnoClass* source) {
    if(!UnitMount::mounted(recipient)) return true;
    return source && links.at(recipient->UniqueID).parentId==source->UniqueID;
}
void bindLoaded() {
    if(!rebind) return;
    std::map<DWORD,TechnoClass*> lookup;
    for(auto u:TechnoClass::Array) if(u) lookup.emplace(u->UniqueID,u);
    for(auto& [id,l]:links) {
        l.parent=lookup[l.parentId];
        l.child=abstract_cast<FootClass*>(lookup[id]);
        l.ordered=l.orderId?lookup[l.orderId]:nullptr;
        if(l.child) l.trackerIndex=ForceMove::locateTracker(l.child);
    }
    rebind=false;
    if(links.empty()) return;
    // Older saves may still aim at a now untargetable mount.
    for(auto unit:TechnoClass::Array) if(alive(unit) && UnitMount::mounted(unit->Target))
        unit->SetTarget(attackTarget(unit,unit->Target));
}
bool occupied(DWORD parent,const string& slot) {
    return !slot.empty() && std::any_of(links.begin(),links.end(),[&](const auto& entry){
        return entry.second.parentId==parent && entry.second.slot==slot;
    });
}
bool placement(TechnoClass* parent,const PassiveAction& a,Link& l) {
    const string section=parent->GetTechnoType()->ID;
    const auto slots=split(read(section,"AttachSlots"));
    auto node=a.mountNode;
    if(a.mountSlot=="auto") {
        for(const auto& slot:slots) if(!occupied(parent->UniqueID,slot)) {node=slot;break;}
        if(node.empty()) return false;
    }
    l.slot=node.empty()?a.mountSlot:node;
    if(occupied(parent->UniqueID,l.slot)) return false;
    l.offset=a.mountOffset;
    l.turret=a.mountAnchor=="turret";
    if(node.empty()) return true;
    const auto prefix="AttachNode."+node;
    const auto offset=read(section,(prefix+".FLH").c_str());
    const auto anchor=read(section,(prefix+".Anchor").c_str());
    if(anchor.empty() && offset.empty() && !includes(slots,node)) return false;
    if(!anchor.empty() && anchor!="body" && anchor!="turret") return false;
    CoordStruct base{};
    if(!offset.empty() && !mountOffset(offset,base)) return false;
    l.turret=anchor=="turret";l.offset+=base;
    return true;
}
DirStruct bodyFacing(TechnoClass* parent) {
    return parent->WhatAmI()==AbstractType::Building?DirStruct(DirType::North):parent->PrimaryFacing.Current();
}
bool turretAnchor(const Link& l) {
    return l.turret && l.parent->GetTechnoType()->Turret;
}
DirStruct anchorFacing(const Link& l) {
    return turretAnchor(l)?l.parent->TurretFacing():bodyFacing(l.parent);
}
CoordStruct position(const Link& l) {
    auto p=l.parent;
    const bool building=p->WhatAmI()==AbstractType::Building;
    CoordStruct at=building?p->GetCenterCoords():p->Location;
    if(auto m=ForceMove::motions.find(l.parentId);m!=ForceMove::motions.end()) at.Z+=m->second.lift();
    const double scale=VisualScale::percent(l.parentId)/100.0;
    // Buildings use their primary facing for aiming. Their foundation never turns.
    const auto body=bodyFacing(p).GetRadian<256>();
    const auto facing=anchorFacing(l).GetRadian<256>();
    const int pivot=turretAnchor(l)?p->GetTechnoType()->TurretOffset:0;
    at.X+=int(std::lround(scale*(pivot*std::cos(body)+l.offset.X*std::cos(facing)-l.offset.Y*std::sin(facing))));
    at.Y-=int(std::lround(scale*(pivot*std::sin(body)+l.offset.X*std::sin(facing)+l.offset.Y*std::cos(facing))));
    at.Z+=int(std::lround(scale*l.offset.Z));return at;
}
bool emerge(const Link& l,CoordStruct at) {
    auto child=l.child;
    if(!MapClass::Instance.TryGetCellAt(CellClass::Coord2Cell(at))) return false;
    child->OnBridge=l.parent->OnBridge;
    ++Unsorted::ScenarioInit;
    bool placed=child->Unlimbo(at,anchorFacing(l).GetDir());
    --Unsorted::ScenarioInit;
    if(placed) child->ForceMission(Mission::Guard);
    return placed;
}
void syncExperience(const Link& link) {
    if(!link.shareExperience || !link.child->GetTechnoType()->Trainable) return;
    if(link.child->Veterancy.Veterancy==link.parent->Veterancy.Veterancy) return;
    link.child->Veterancy=link.parent->Veterancy;
    link.child->MarkForRedraw();
}
bool create(TechnoClass* parent,const PassiveAction& a,FootClass* existing=nullptr,TechnoTypeClass* type=nullptr) {
    if(!alive(parent) || !parent->Owner || !parent->IsOnMap || parent->InLimbo ||
       UnitMount::mounted(parent)) return false;
    if(!type) type=a.unitType.fixed;
    if(!existing && (!type || (type->WhatAmI()!=AbstractType::UnitType &&
        type->WhatAmI()!=AbstractType::InfantryType))) return false;
    bindLoaded();
    Link l;
    if(!placement(parent,a,l)) return false;
    l.parent=parent;l.parentId=parent->UniqueID;l.excluded=a.excludeParentPassives;l.transportFire=a.transportFire;
    l.shareExperience=a.shareExperience;l.followMouseAim=a.followMouseAim;
    const auto at=position(l);
    if(!MapClass::Instance.TryGetCellAt(CellClass::Coord2Cell(at))) return false;
    FootClass* carrier=nullptr;
    CoordStruct oldPosition{};
    bool oldBridge=false;
    if(existing) {
        if(!alive(existing) || existing==parent || existing->Owner!=parent->Owner || UnitMount::mounted(existing) ||
           (existing->WhatAmI()!=AbstractType::Unit && existing->WhatAmI()!=AbstractType::Infantry) ||
           existing->Passengers.NumPassengers || existing->Absorbed || existing->BunkerLinkedItem || existing->ParasiteEatingMe ||
           existing->ParasiteImUsing || existing->IsSinking || existing->IsBeingWarpedOut() || ForceMove::locked(existing) ||
           std::any_of(links.begin(),links.end(),[&](const auto& p){return p.second.parentId==existing->UniqueID;})) return false;
        carrier=abstract_cast<FootClass*>(parent);
        if(existing->InLimbo || existing->Transporter) {
            if(!carrier || !existing->InLimbo || existing->Transporter!=carrier || !carrier->Passengers.IndexOf(existing)) return false;
        } else {
            carrier=nullptr;
            if(!existing->IsOnMap || existing->IsInAir()) return false;
        }
        oldPosition=existing->Location;oldBridge=existing->OnBridge;
        if(carrier) {
            carrier->RemovePassenger(existing);
            existing->NextObject=nullptr;
            if(carrier->GetTechnoType()->OpenTopped) {
                carrier->ExitedOpenTopped(existing);
                LogicClass::Instance.RemoveObject(existing);
            }
            existing->Transporter=nullptr;
        } else if(!existing->Limbo()) return false;
    }
    l.child=existing?existing:static_cast<FootClass*>(type->CreateObject(parent->Owner));
    for(const auto& [id,link]:links) if(link.parentId==l.parentId) l.installation=std::max(l.installation,link.installation);
    ++l.installation;
    if(!l.child) return false;
    auto child=l.child;
    auto id=child->UniqueID;
    links.emplace(id,l); // Occupation hooks must already know the child during Unlimbo.
    if(emerge(l,at)) {
        syncExperience(l);
        if(existing) {
            child->QueueUpToEnter=nullptr;child->FrozenStill=false;
            child->SetDestination(nullptr,true);child->SetTarget(nullptr);
            if(child->Team) child->Team->LiberateMember(child);
            if(!carrier) for(auto unit:TechnoClass::Array)
                if(alive(unit) && unit->Target==child) unit->SetTarget(attackTarget(unit,child));
            if(carrier) {carrier->MarkForRedraw();carrier->Owner->RecheckPower=true;}
        }
        return true;
    }
    links.erase(id);
    if(!existing) child->UnInit();
    else if(carrier) {
        restoringSeat=true;
        carrier->EnterAsPassenger(child);
        restoringSeat=false;
        child->Transporter=carrier;
        if(carrier->GetTechnoType()->OpenTopped) carrier->EnteredOpenTopped(child);
    } else {
        child->OnBridge=oldBridge;
        ++Unsorted::ScenarioInit;
        child->Unlimbo(oldPosition,DirType::North);
        --Unsorted::ScenarioInit;
    }
    return false;
}
void trackAir(Link& l,bool flying) {
    if(!flying && l.trackerIndex<0) return;
    ForceMove::Motion tracking;
    tracking.foot=l.child;tracking.duration=1;
    tracking.nativeTracked=flying;tracking.trackerIndex=l.trackerIndex;
    ForceMove::syncAirTracker(tracking);
    l.trackerIndex=tracking.trackerIndex;
}
void forget(DWORD id) {
    if(links.empty()) return;
    if(auto it=links.find(id);it!=links.end()) {trackAir(it->second,false);links.erase(it);}
    for(auto& [child,l]:links) {
        if(l.parentId==id) l.parent=nullptr;
        if(l.orderId==id) {l.ordered=nullptr;l.orderId=0;}
    }
}
vector<DWORD> installationOrder() {
    vector<DWORD> ids;
    for(const auto& [id,link]:links) ids.push_back(id);
    std::stable_sort(ids.begin(),ids.end(),[](DWORD a,DWORD b){return links.at(a).installation<links.at(b).installation;});
    return ids;
}
bool detach(Link& link) {
    auto parent=link.parent;
    if(parent->InLimbo || !parent->IsOnMap) return false;
    auto child=link.child;
    auto type=child->GetTechnoType();
    const bool wasOnMap=!child->InLimbo;
    const bool released=SpawnSite::find(parent->GetCoords(),3,[&](CellStruct at) {
        auto& map=MapClass::Instance;
        if(!map.IsWithinUsableArea(at,false)) return false;
        auto cell=map.TryGetCellAt(at);
        if(!cell || at==parent->GetMapCoords() || cell->GetContent() || cell->GetBuilding() ||
           !cell->IsClearToMove(type->SpeedType,false,false,-1,type->MovementZone,-1,cell->ContainsBridge())) return false;
        if(!child->InLimbo && !child->Limbo()) return false;
        trackAir(link,false);
        const auto id=child->UniqueID;
        auto binding=links.extract(id);
        child->OnBridge=cell->ContainsBridge();
        if(!child->Unlimbo(cell->GetCoordsWithBridge(),DirType::North)) {
            links.insert(std::move(binding));
            return false;
        }
        ArtSp::ContinuousBeam::stop(child);
        child->SetTarget(nullptr);child->LastTarget=nullptr;
        child->SetDestination(nullptr,true);child->CurrentBurstIndex=0;
        child->QueuedMission=Mission::None;child->ForceMission(Mission::Guard);
        return true;
    });
    if(!released && wasOnMap && child->InLimbo) emerge(link,position(link));
    return released;
}
bool removeAttached(TechnoClass* parent,const PassiveAction& action,TechnoTypeClass* filter) {
    if(action.unitType.dynamic() && !filter) return false;
    if(!alive(parent) || links.empty()) return false;
    bindLoaded();
    int removed=0;
    const auto ids=installationOrder();
    for(auto i=ids.rbegin();i!=ids.rend();++i) {
        auto it=links.find(*i);
        if(it==links.end()) continue;
        auto& link=it->second;
        auto child=link.child;
        if(link.parent!=parent || !alive(child)) continue;
        if(!action.mountSlot.empty() && link.slot!=action.mountSlot) continue;
        if(filter && child->GetTechnoType()!=filter) continue;
        if(action.action=="detachunit") {
            if(detach(link) && ++removed==action.removeMountCount) break;
        } else if(child->InLimbo || child->Limbo()) {
            child->UnInit(); // The native cleanup hook releases the slot immediately.
            if(++removed==action.removeMountCount) break;
        }
    }
    return removed>0;
}
void interruptAttack(FootClass* child) {
    ArtSp::ContinuousBeam::stop(child);
    child->SetTarget(nullptr);
    child->LastTarget=nullptr;
    child->CurrentBurstIndex=0;
    child->QueuedMission=Mission::None;
    child->ForceMission(Mission::Sleep);
}
// Orders and virtual passenger fire must use the same carrier. A blocked
// chain leaves the child hidden and has no controller until it opens again.
TechnoClass* transportFor(TechnoClass* parent) {
    auto carrier=parent->Transporter;
    if(!carrier || !carrier->Transporter) return carrier;
    return ActSp::NestedOpenTopped::enabled ? ActSp::NestedOpenTopped::outer(carrier,true) : nullptr;
}
enum class Command { Engage, Move, Stop, Release };
void order(TechnoClass* source,AbstractClass* target,Command command=Command::Engage) {
    if(!source) return;
    bindLoaded();
    for(auto& [id,l]:links) {
        if(!l.parent) continue;
        auto controller=l.parent->Transporter?transportFor(l.parent):l.parent;
        if(source!=controller) continue;
        l.ordered=abstract_cast<TechnoClass*>(target);l.orderId=l.ordered?l.ordered->UniqueID:0;
        l.groundOrder=target && target->WhatAmI()==AbstractType::Cell?static_cast<CellClass*>(target)->MapCoords:CellStruct{-1,-1};
        l.interruptedFrame=!target && command!=Command::Release?static_cast<int>(Unsorted::CurrentFrame):-1;
        if(command!=Command::Release && alive(l.child) && (!target || l.child->Target!=target)) interruptAttack(l.child);
        l.carrierId=l.parent->Transporter?controller->UniqueID:0;
    }
}
bool usable(FootClass* child,AbstractClass* target) {
    if(!target) return false;
    auto unit=abstract_cast<TechnoClass*>(target);
    if(!unit && target->WhatAmI()!=AbstractType::Cell) return false;
    if(unit && (!alive(unit) || !unit->Owner || unit->InLimbo || !unit->IsOnMap || child==unit)) return false;
    if(unit && unit->Disguised && !unit->IsClearlyVisibleTo(child->Owner)) return false;
    if(unit && unit->CloakState!=CloakState::Uncloaked && !child->Owner->IsAlliedWith(unit->Owner)) {
        auto cell=unit->GetCell();
        auto house=child->Owner->ArrayIndex;
        if(!cell || house<0 || house>=24 || !cell->Sensors_InclHouse(house)) return false;
    }
    auto slot=child->SelectWeapon(target);
    if(slot<0 || !child->IsCloseEnough(target,slot)) return false;
    auto error=child->GetFireError(target,slot,false);
    return error==FireError::OK || error==FireError::REARM || error==FireError::ROTATING || error==FireError::FACING;
}
bool automaticCandidate(FootClass* child,TechnoClass* unit) {
    return unit && unit->Owner && child->GetTechnoType()->CanPassiveAquire && !child->Owner->IsAlliedWith(unit->Owner) &&
        !unit->Owner->IsNeutral() && !unit->Owner->IsObserver() && unit->GetTechnoType()->LegalTarget &&
        !unit->GetTechnoType()->Insignificant && (unit->WhatAmI()!=AbstractType::Building || unit->GetTechnoType()->ThreatPosed>0);
}
TechnoClass* acquire(FootClass* child);
AbstractClass* aimFor(Link& l) {
    auto child=l.child;
    if(l.groundOrder.X>=0) {
        auto cell=MapClass::Instance.TryGetCellAt(l.groundOrder);
        return usable(child,cell)?cell:nullptr;
    }
    if(usable(child,l.ordered)) return l.ordered;
    auto current=abstract_cast<TechnoClass*>(child->Target);
    if(automaticCandidate(child,current) && usable(child,current)) return current;
    return (Unsorted::CurrentFrame+child->UniqueID)%8==0?acquire(child):nullptr;
}
void syncPose(Link& l,CoordStruct at) {
    auto parent=l.parent;auto child=l.child;
    if(!MapClass::Instance.TryGetCellAt(CellClass::Coord2Cell(at))) at=parent->Location;
    if(child->Location!=at || child->OnBridge!=parent->OnBridge) {
        child->Mark(MarkType::Up);child->OnBridge=parent->OnBridge;child->SetLocation(at);
        child->Mark(MarkType::Down);ForceMove::syncCellRegistration(child);
    }
    if(child->WhatAmI()==AbstractType::Unit || !child->Target) {
        const auto facing=anchorFacing(l);
        auto& primary=child->PrimaryFacing;
        if(primary.Current()!=facing || primary.Desired()!=facing) {
            primary.SetDesired(facing);primary.SetCurrent(facing);child->MarkForRedraw();
        }
    }
    trackAir(l,parent->IsInAir());
}
void finishFrame() {
    for(auto& [id,l]:links) {
        if(!alive(l.parent) || !alive(l.child) || l.parent->InLimbo || !l.parent->IsOnMap ||
           l.parent->Transporter || l.child->InLimbo || !l.child->IsOnMap) continue;
        syncPose(l,position(l));
    }
}
void update(Link& l) {
    syncExperience(l);
    auto child=l.child;auto parent=l.parent;
    if(child->Owner!=parent->Owner) {
        child->SetOwningHouse(parent->Owner,false);
        child->SetTarget(nullptr);
        l.clearOrder();
    }
    if(child->IsSelected) child->Deselect();
    auto carrier=transportFor(parent);
    const DWORD carrierId=carrier?carrier->UniqueID:0;
    if(l.carrierId!=carrierId) {
        l.carrierId=carrierId;l.clearOrder();child->SetTarget(nullptr);
    }
    const bool justInterrupted=l.interruptedFrame==Unsorted::CurrentFrame;
    if(!justInterrupted) l.interruptedFrame=-1;
    const bool hold=justInterrupted;
    if(hold && child->Target) interruptAttack(child);
    bool hidden=parent->Transporter || !parent->IsOnMap || parent->InLimbo || parent->CloakState!=CloakState::Uncloaked || parent->Disguised;
    if(hidden) {
        trackAir(l,false);
        if(!child->InLimbo) child->Limbo();
        if(hold || !carrier || parent->CloakState!=CloakState::Uncloaked || parent->Disguised || !l.transportFire || !carrier->GetTechnoType()->OpenTopped || carrier->InLimbo ||
           carrier->CloakState!=CloakState::Uncloaked || carrier->Disguised || child->Deactivated || child->IsUnderEMP()) return;
        // A virtual passenger occupies no seat. Reuse the transport's firing
        // origin for target checks and the native Fire call only.
        child->Location=carrier->Location;
        child->Transporter=carrier;child->InOpenToppedTransport=true;
        if(auto aim=aimFor(l)) {
            if(child->Target!=aim) child->SetTarget(aim);
            auto slot=child->SelectWeapon(aim);
            auto facing=child->GetTargetDirection(aim);
            child->PrimaryFacing.SetCurrent(facing);child->SecondaryFacing.SetCurrent(facing);
            if(child->GetFireError(aim,slot,false)==FireError::OK) {
                auto id=child->UniqueID;
                child->Fire(aim,slot);
                if(!links.contains(id)) return;
            }
        }
        child->Transporter=nullptr;child->InOpenToppedTransport=false;
        return;
    }
    auto at=position(l);
    if(child->InLimbo && !emerge(l,at)) return;
    syncPose(l,at);
    if(hold) return;
    if(l.followMouseAim && DirectControl::mountedAim(child,parent)) return;
    auto aim=aimFor(l);
    if(aim && child->Target!=aim) {
        child->SetTarget(aim);child->QueueMission(Mission::Attack,false);
    } else if(!aim && child->Target) {
        if(l.groundOrder.X>=0) interruptAttack(child);
        else {child->SetTarget(nullptr);child->QueueMission(Mission::Guard,false);}
    }
}
void tick() {
    bindLoaded();
    vector<DWORD> ids;
    for(const auto& [id,l]:links) ids.push_back(id);
    for(auto id:ids) {
        auto it=links.find(id);if(it==links.end()) continue;
        auto& l=it->second;
        if(!l.child) {links.erase(it);continue;}
        if(!alive(l.child)) {
            // Keep the occupation guard until the native death animation finishes.
            l.slot.clear();trackAir(l,false);continue;
        }
        if(!alive(l.parent)) {
            auto child=l.child;
            trackAir(l,false);child->Limbo();child->UnInit();links.erase(id);continue;
        }
        update(l);
    }
}
}
