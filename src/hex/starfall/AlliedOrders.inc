// Guard an occupied IFV to request the second seat. Only consume a synchronized
// guard order, never poll selection or keyboard state on the local client.
static void boardGunner(InfantryClass* rider,UnitClass* requested=nullptr) {
    auto* destination=rider->CurrentMission==Mission::Area_Guard ? rider->ArchiveTarget : rider->Destination;
    if(!destination && rider->CurrentMission==Mission::Area_Guard) destination=rider->Target;
    if(requested) destination=requested;
    if(!usable(rider) || !destination || destination->WhatAmI()!=AbstractType::Unit ||
       rider->Transporter || rider->IsImmobilized || rider->IsInAir() || rider->IsUnderEMP() ||
       rider->IsDeployed() || rider->MindControlledBy || rider->IsSinking) return;
    auto* host=static_cast<UnitClass*>(destination);
    if(!usable(host) || host->Owner!=rider->Owner || !isIFV(host->Type->ID) ||
       !host->Type->Gunner || host->Passengers.NumPassengers!=1 || host->IsInAir() ||
       host->IsImmobilized || host->IsSinking || host->CurrentMission==Mission::Unload ||
       !around(rider->GetMapCoords(),host->GetMapCoords(),2) ||
       rider->Type->Size()>host->Type->SizeLimit || !host->Passengers.FirstPassenger ||
       !alliedFor(host->Owner).has("HX_A_IFV_21")) return;
    auto* first=host->Passengers.FirstPassenger;
    if(!rider->Limbo()) return;
    rider->SetArchiveTarget(nullptr);
    rider->SetTarget(nullptr);
    rider->SetDestination(nullptr,false);
    rider->QueueUpToEnter=nullptr;
    host->EnterAsPassenger(rider);
    rider->Transporter=host;
    host->ReceiveGunner(first);
    gUnitMods[host->UniqueID].secondRider=rider->UniqueID;
}
// The original IFV gunner owns the primary shot. Sample the other passenger
// from the live native list, so unload, death and capture cannot leave a stale gun.
static int secondWeapon(TechnoClass* host) {
    if(host->Passengers.NumPassengers!=2 || !isIFV(host->GetTechnoType()->ID) ||
       !alliedFor(host->Owner).has("HX_A_IFV_21")) return -1;
    auto it=gUnitMods.find(host->UniqueID);
    if(it==gUnitMods.end() || !it->second.secondRider) return -1;
    auto* rider=host->Passengers.FirstPassenger;
    for(int i=0;i<2 && rider;++i,rider=static_cast<FootClass*>(rider->NextObject)) {
        if(rider->UniqueID!=it->second.secondRider || rider->Transporter!=host ||
           rider->WhatAmI()!=AbstractType::Infantry) continue;
        const int mode=rider->GetTechnoType()->IFVMode;
        // Gunner modes map to weapon indices through the IFV turret settings.
        return mode>=0 && mode<host->GetTechnoType()->WeaponCount?mode:-1;
    }
    return -1;
}
// Each helper has its own native beam. Keep only IDs between frames and
// never replace the primary TemporalImUsing owned by the infantry.
static std::map<hex::Key,hex::Key> helperBeams;
static void secondBeam(TechnoClass* u,TemporalClass* primary) {
    if(helperBeams.count(u->UniqueID) || !primary || !primary->Target ||
       !alliedFor(u->Owner).has("HX_A_CHR_22")) return;
    TechnoClass* best=nullptr;
    for(auto* t:TechnoClass::Array) {
        if(!usable(t) || t==primary->Target || !opponents(u->Owner,t->Owner) ||
           !t->GetTechnoType()->LegalTarget || !t->GetTechnoType()->Warpable || t->TemporalTargetingMe ||
           !t->IsClearlyVisibleTo(u->Owner) || t->IsInAir() || !u->IsCloseEnough(t,0) ||
           !primary->CanWarpTarget(t)) continue;
        if(!best || u->DistanceFrom(t)<u->DistanceFrom(best)) best=t;
    }
    if(!best) return;
    using Construct=TemporalClass*(__thiscall*)(void*,TechnoClass*);
    auto* beam=reinterpret_cast<Construct>(0x71A4E0)(YRMemory::AllocateChecked(sizeof(TemporalClass)),u);
    beam->Fire(best);
    if(!beam->Target) {GameDelete(beam);return;}
    beam->WarpPerStep=std::max(1,primary->WarpPerStep/2);
    helperBeams.emplace(u->UniqueID,beam->UniqueID);
}
static void maintainBeams() {
    for(auto it=helperBeams.begin();it!=helperBeams.end();) {
        TemporalClass* beam=nullptr;
        for(auto* entry:TemporalClass::Array) if(entry && entry->UniqueID==it->second) {beam=entry;break;}
        auto* u=findLive(it->first);
        if(beam && u && beam->Owner==u && u->TemporalImUsing && u->TemporalImUsing!=beam &&
           u->TemporalImUsing->Target && beam->Target && u->IsCloseEnough(beam->Target,0) &&
           opponents(u->Owner,beam->Target->Owner) && alliedFor(u->Owner).has("HX_A_CHR_22")) {
            ++it;continue;
        }
        if(beam && (!beam->Owner || beam->Owner->TemporalImUsing!=beam)) {
            if(beam->Target) beam->LetGo();
            for(auto* live:TemporalClass::Array) if(live==beam && live->UniqueID==it->second) {
                GameDelete(live);break;
            }
        }
        it=helperBeams.erase(it);
    }
}
static void alliedOrders() {
    maintainBeams();
    std::vector<hex::Key> riders,moving;
    for(auto* u:TechnoClass::Array) {
        if(!usable(u)) continue;
        const auto& a=alliedFor(u->Owner);
        if(u->TemporalImUsing && u->TemporalImUsing->Target && std::string_view(u->GetTechnoType()->ID)=="CLEG")
            secondBeam(u,u->TemporalImUsing);
        if(u->WhatAmI()==AbstractType::Infantry) {
            auto* inf=static_cast<InfantryClass*>(u);
            if(inf->Type->Infiltrate) for(auto* dest:{inf->Destination,inf->Target,inf->ArchiveTarget}) {
                if(!dest || dest->WhatAmI()!=AbstractType::Building || !spyInfiltrationBlocked(inf,dest)) continue;
                inf->SetTarget(nullptr);inf->SetArchiveTarget(nullptr);inf->SetDestination(nullptr,false);
                inf->QueueUpToEnter=nullptr;inf->QueueMission(Mission::Guard,true);
                break;
            }
            if(a.has("HX_A_IFV_21") && (u->CurrentMission==Mission::Area_Guard ||
               u->CurrentMission==Mission::Enter || u->CurrentMission==Mission::Move)) riders.push_back(u->UniqueID);
        }
        if(u->CurrentMission==Mission::Move && u->WhatAmI()==AbstractType::Unit &&
           std::string_view(u->GetTechnoType()->ID)=="CHRTNK" && a.has("HX_EU_ARM_11") &&
           !u->IsUnderEMP() && !u->Deactivated && u->Ammo>0 && u->RearmTimer.GetTimeLeft()<=0)
            moving.push_back(u->UniqueID);
    }
    for(auto key:riders) if(auto* t=findLive(key)) boardGunner(static_cast<InfantryClass*>(t));
    for(auto key:moving) if(auto* t=findLive(key)) {
        auto* u=static_cast<UnitClass*>(t);
        if(!u->Locomotor || !u->Locomotor->Is_Moving()) continue;
        TechnoClass* best=nullptr;
        for(auto* target:TechnoClass::Array) {
            if(!usable(target) || !opponents(u->Owner,target->Owner) ||
               !target->IsClearlyVisibleTo(u->Owner) || !target->GetTechnoType()->LegalTarget ||
               !u->IsCloseEnough(target,0) || u->GetFireError(target,0,false)!=FireError::OK) continue;
            if(!best || u->DistanceFrom(target)<u->DistanceFrom(best)) best=target;
        }
        if(best) u->Fire(best,0);
    }
}
