// Orders run only on the synchronized simulation thread. Local selection and
// keyboard state live in DirectControlUI.inc and never enter these decisions.
namespace DirectControl {
const Options* eligible(TechnoClass* u,HouseClass* h) {
    if(!h || h->Defeated || h->IsObserver() || !alive(u) || u->Owner!=h || !u->IsOnMap ||
       u->InLimbo || u->Transporter || u->Absorbed || u->IsSinking || u->IsCrashing ||
       UnitMount::mounted(u)) return nullptr;
    auto it=types.find(u->GetTechnoType());
    return it==types.end()?nullptr:&it->second;
}
bool ready(FootClass* u) {
    if(!ActiveSkills::readyCaster(u,u->Owner) || !u->Locomotor || u->IsImmobilized ||
       transformingBodies.contains(u->UniqueID)) return false;
    if(auto vehicle=abstract_cast<UnitClass*>(u))
        return !vehicle->Deploying && !vehicle->Undeploying;
    return true;
}
void halt(FootClass* u,bool sleep) {
    u->ClearMegaMissionData();
    u->NavQueue.Count=0;
    u->SetDestination(nullptr,true);
    u->StopMoving();
    u->QueuedMission=Mission::None;
    u->ForceMission(sleep?Mission::Sleep:Mission::Guard);
}
void release(Control& c,HouseClass* owner) {
    auto unit=resolve(c.input.unit);
    if(!alive(unit) || !unit->IsOnMap || unit->InLimbo || unit->Transporter ||
       UnitMount::mounted(unit) || !c.started) return;
    auto foot=abstract_cast<FootClass*>(unit);
    if(!foot || !ready(foot)) return;
    // A captured unit may already have a new order. Only wake the sleep mission we installed.
    if(foot->CurrentMission==Mission::Sleep || (c.moving && unit->Owner==owner)) halt(foot,false);
    ArtSp::ContinuousBeam::stop(foot);
}
void receive(int sender,const Input& input) {
    if(sender<0 || sender>=HouseClass::Array.Count || !input.unit || (input.flags&~127u)) return;
    auto owner=HouseClass::Array.Items[sender];
    auto it=states.find(sender);
    if(!(input.flags&Active)) {
        if(it!=states.end() && it->second.input.unit==input.unit) {
            release(it->second,owner);
            states.erase(it);
        }
        return;
    }
    auto unit=resolve(input.unit);
    auto opt=eligible(unit,owner);
    if(!opt || !opt->drive) return;
    if(it!=states.end() && it->second.input.unit!=input.unit) {
        release(it->second,owner);
        states.erase(it);
    }
    auto& c=states[sender];
    const bool pressed=(input.flags&Fire) && !(c.input.flags&Fire);
    c.input=input;
    if(!opt->aim || !(input.flags&Aim) || !MapClass::Instance.IsWithinUsableArea(input.cell,false)) {
        c.input.flags&=Directions|Active;
        c.input.target=0;
        // Losing cursor hover (e.g. the sidebar) ends held fire, but a valid
        // tap is already aimed. Keep it until facing resolves or it expires.
        if(!opt->aim) {c.click={};c.turning.clear();}
    } else if(pressed) {
        c.click=c.input;
        c.pressedAt=Unsorted::CurrentFrame;
        c.turning={input.unit};
        for(const auto& [id,link]:UnitMount::links)
            if(link.parentId==input.unit && link.followMouseAim) c.turning.insert(id);
    }
}
void travel(FootClass* unit,Control& c,const Options& opt) {
    const auto keys=c.input.flags;
    int x=!!(keys&Right)-!!(keys&Left),y=!!(keys&Down)-!!(keys&Up);
    auto infantry=abstract_cast<InfantryClass*>(unit);
    auto vehicle=abstract_cast<UnitClass*>(unit);
    const auto direction=(!x&&!y) || (infantry && infantry->IsDeployed()) ||
        (vehicle && vehicle->Deployed) ? 0u : keys&Directions;
    const bool changed=c.moving!=direction;
    if(!direction) {
        if(c.moving) halt(unit,opt.aim);
        c.moving=0;return;
    }
    if(!changed && unit->Destination && unit->CurrentMission==Mission::Move &&
       (Unsorted::CurrentFrame%3 || unit->DistanceFrom(unit->Destination)>384)) return;
    auto from=unit->GetMapCoords();
    // Project screen axes onto the two isometric map axes.
    int dx=std::clamp(y+x,-1,1),dy=std::clamp(y-x,-1,1);
    auto step=[&](int a,int b)->CellClass* {
        CellStruct pos{short(from.X+a),short(from.Y+b)};
        if(!MapClass::Instance.IsWithinUsableArea(pos,false)) return nullptr;
        auto cell=MapClass::Instance.TryGetCellAt(pos);
        if(!cell) return nullptr;
        if(unit->Destination==cell) return cell;
        auto status=unit->Locomotor->Can_Enter_Cell(pos);
        return status==Move::OK || status==Move::ClosedGate ? cell : nullptr;
    };
    auto end=step(dx,dy);
    if(end) {
        if(auto further=step(dx*2,dy*2)) end=further;
    } else if(changed || !unit->Destination) {
        // Slide along a free edge, never choose a long detour through the map.
        end=step(std::clamp(dx-dy,-1,1),std::clamp(dy+dx,-1,1));
        if(!end) end=step(std::clamp(dx+dy,-1,1),std::clamp(dy-dx,-1,1));
    }
    if(changed) {
        if(end) captureOrder(unit,false,end);
        else if(c.moving) halt(unit,opt.aim);
    }
    c.moving=direction;
    if(!end) return;
    if(unit->Destination!=end) unit->SetDestination(end,true);
    if(unit->CurrentMission!=Mission::Move) unit->ForceMission(Mission::Move);
}
AbstractClass* aimAt(FootClass* u,const Input& in) {
    if(!(in.flags&Aim)) return nullptr;
    if(in.target) {
        auto t=resolve(in.target);
        if(UnitMount::mounted(t)) t=Mount::attackTarget(u,t);
        if(!alive(t) || !t->IsOnMap || t->InLimbo || !t->Owner || t==u ||
           u->Owner->IsAlliedWith(t->Owner) || !t->GetTechnoType()->LegalTarget ||
           (t->Disguised && !t->IsClearlyVisibleTo(u->Owner))) return nullptr;
        if(t->CloakState!=CloakState::Uncloaked) {
            auto cell=t->GetCell();int index=u->Owner->ArrayIndex;
            if(!cell || index<0 || index>=24 || !cell->Sensors_InclHouse(index)) return nullptr;
        }
        return t;
    }
    return MapClass::Instance.TryGetCellAt(in.cell);
}
void aim(FootClass* unit,Control& control,const Options& opt,bool parent) {
    // A tap waits only for facing. Recheck the original unit or terrain point
    // every frame, without queuing a later shot through reload or range failure.
    const auto id=unit->UniqueID;
    const bool click=control.turning.contains(id);
    const Input& input=click?control.click:control.input;
    auto target=aimAt(unit,input);
    auto type=unit->GetTechnoType();
    if(unit->Target) unit->SetTarget(nullptr);
    bool fire=target && ((input.flags&Fire) || (opt.automatic && input.target));
    if(target && type->Turret && unit->WhatAmI()==AbstractType::Unit) {
        facing[unit->UniqueID]=unit->GetTargetDirection(target);
    } else if(target && !unit->Destination && !unit->Locomotor->Is_Moving() && !UnitMount::mounted(unit)) {
        auto direction=unit->GetTargetDirection(target);
        if(unit->PrimaryFacing.Desired()!=direction) unit->Locomotor->Do_Turn(direction);
    }
    if(parent) {
        auto next=fire?input.target:0;
        auto ground=fire && !input.target?input.cell:CellStruct{-1,-1};
        if(fire && (control.attacking!=next || control.ground!=ground)) captureOrder(unit,true,target);
        if(!fire && (control.attacking || control.ground.X>=0)) ArtSp::ContinuousBeam::stop(unit);
        control.attacking=next;control.ground=ground;
    }
    if(fire && (type->Turret || !unit->Destination) && unit->RearmTimer.GetTimeLeft()<=0) {
        auto slot=unit->SelectWeapon(target);
        if(slot>=0 && unit->IsCloseEnough(target,slot)) {
            auto error=unit->GetFireError(target,slot,false);
            if(click && (error==FireError::FACING || error==FireError::ROTATING)) return;
            if(error==FireError::OK) {
                if(click) control.turning.erase(id);
                unit->Fire(target,slot);
                return;
            }
        }
    }
    if(click) control.turning.erase(id);
}
bool mountedAim(FootClass* child,TechnoClass* parent) {
    if(!parent->Owner) return false;
    auto it=states.find(parent->Owner->ArrayIndex);
    if(it==states.end() || it->second.input.unit!=parent->UniqueID) return false;
    auto opt=eligible(parent,parent->Owner);
    if(!opt || !opt->aim) return false;
    if(ready(child) && ready(static_cast<FootClass*>(parent))) {
        if(child->CurrentMission!=Mission::Sleep) Mount::interruptAttack(child);
        aim(child,it->second,*opt,false);
    } else it->second.turning.erase(child->UniqueID);
    return true;
}
void tick() {
    if(!facing.empty()) facing.clear();
    for(auto it=states.begin();it!=states.end();) {
        auto owner=HouseClass::Array.GetItemOrDefault(it->first);
        auto& c=it->second;
        auto unit=resolve(c.input.unit);
        auto opt=eligible(unit,owner);
        if(!opt || !opt->drive) {release(c,owner);it=states.erase(it);continue;}
        ++it;
        auto u=static_cast<FootClass*>(unit);
        if(!ready(u)) {c.started=false;c.moving=0;c.click={};c.turning.clear();continue;}
        if(c.click.unit) {
            const unsigned age=Unsorted::CurrentFrame-c.pressedAt;
            // Keep the press target for each gun's first shot. Once it has
            // fired, aim() follows live held input for that gun independently.
            if(age>=90 || c.turning.empty()) {
                c.click={};c.turning.clear();
            }
        }
        if(!c.started) {
            UnitOrders::cancel(u);
            if(opt->aim) u->SetTarget(nullptr);
            halt(u,opt->aim);
            c.started=true;
        }
        travel(u,c,*opt);
        if(opt->aim) {
            if(!c.moving && (u->CurrentMission==Mission::Attack || u->CurrentMission==Mission::Guard))
                halt(u,true);
            aim(u,c,*opt,true);
        }
    }
}
}
