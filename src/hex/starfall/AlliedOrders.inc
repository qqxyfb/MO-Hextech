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
       static_cast<TechnoTypeClass*>(rider->Type)->Size>host->Type->SizeLimit || !host->Passengers.FirstPassenger ||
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
// Only the engine owns TemporalClass. Track the second target by stable ID.
// Accumulate half of the actual primary progress including card acceleration.
struct SecondErase {hex::Key main=0,target=0; int last=0,progress=0;};
static std::map<hex::Key,SecondErase> secondErases;
static void secondBeam(TechnoClass* u,TemporalClass* primary) {
    if(!primary || !primary->Target || !alliedFor(u->Owner).has("HX_A_CHR_22")) return;
    auto& state=secondErases[u->UniqueID];
    const int left=primary->WarpRemaining;
    auto valid=[&](TechnoClass* t) {
        return usable(t) && t!=primary->Target && opponents(u->Owner,t->Owner) &&
            t->GetTechnoType()->LegalTarget && t->GetTechnoType()->Warpable &&
            !t->TemporalTargetingMe && !t->IsIronCurtained() && !t->IsInAir() &&
            !t->Transporter && !t->WarpingOut && std::string_view(t->GetTechnoType()->ID)!="CLEG" &&
            u->IsCloseEnough(t,0) && primary->CanWarpTarget(t);
    };
    auto* best=state.target?findLive(state.target):nullptr;
    if(state.main!=primary->Target->UniqueID || !valid(best)) {
        best=nullptr;
        for(auto* t:TechnoClass::Array) if(valid(t) && t->IsClearlyVisibleTo(u->Owner) &&
            (!best || u->DistanceFrom(t)<u->DistanceFrom(best))) best=t;
        state={primary->Target->UniqueID,best?best->UniqueID:0u,left,0};
    }
    if(!best) return;
    state.progress+=std::max(0,state.last-left);
    state.last=left;
    const auto now=gDriver->current().frame();
    if(now%8==0) GameCreate<LaserDrawClass>(u->GetCenterCoords(),best->GetCenterCoords(),
        ColorStruct{90,160,255},ColorStruct{160,255,255},ColorStruct{100,180,255},9);
    if(state.progress>=2*best->GetTechnoType()->Strength) {
        secondaryHits.push_back({seatOf(u->Owner),u->UniqueID,"Super",{{best->UniqueID,1,false,true}}});
        state={};
    }
}
static void alliedOrders() {
    std::erase_if(secondErases,[](const auto& pair){
        auto* u=findLive(pair.first);
        return !u || !u->TemporalImUsing || !u->TemporalImUsing->Target ||
            !alliedFor(u->Owner).has("HX_A_CHR_22");
    });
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
        if(u->WhatAmI()==AbstractType::Unit && std::string_view(u->GetTechnoType()->ID)=="CHRTNK") {
            auto& state=gUnitMods[u->UniqueID];
            if(a.has("HX_EU_ARM_22")) {
                const auto now=gDriver->current().frame();
                auto& clip=state.clip;
                clip.tick(now);
                // Publish the clip after native DecreaseAmmo, before either firing path.
                u->Ammo=clip.rounds;
                u->ReloadTimer.Stop();
                if(!state.clipActive) u->RearmTimer.Start(0);
                else if(clip.ready && u->RearmTimer.GetTimeLeft()>std::max(0,int(clip.ready-now)))
                    u->RearmTimer.Start(std::max(0,int(clip.ready-now)));
                state.clipActive=true;
            } else if(state.clipActive) {
                state.clipActive=false;
                state.clip={};
                u->Ammo=std::min(u->Ammo,1);
                if(!u->Ammo) u->StartReloading();
            }
        }
        if(u->CurrentMission==Mission::Move && u->WhatAmI()==AbstractType::Unit &&
           std::string_view(u->GetTechnoType()->ID)=="CHRTNK" && a.has("HX_EU_ARM_11") &&
           !u->IsUnderEMP() && !u->Deactivated && u->Ammo>0 && u->RearmTimer.GetTimeLeft()<=0)
            moving.push_back(u->UniqueID);
    }
    for(auto key:riders) if(auto* t=findLive(key)) boardGunner(static_cast<InfantryClass*>(t));
    for(auto key:moving) if(auto* t=findLive(key)) {
        auto* u=static_cast<UnitClass*>(t);
        if(!u->Locomotor || !u->Locomotor->Is_Moving() || frozen(u) ||
           (u->TemporalImUsing && u->TemporalImUsing->Target)) continue;
        auto* mount=u->GetWeapon(0);
        auto* gun=mount?mount->WeaponType:nullptr;
        if(!gun) continue;
        // Limit the moving-fire override to this synchronous validation and shot.
        struct MovingShot {
            WeaponTypeClass* gun;
            bool moving,omni;
            ~MovingShot(){gun->FireWhileMoving=moving;gun->OmniFire=omni;}
        } scope{gun,gun->FireWhileMoving,gun->OmniFire};
        gun->FireWhileMoving=true;
        gun->OmniFire=true;
        TechnoClass* best=nullptr;
        for(auto* target:TechnoClass::Array) {
            if(!usable(target) || !opponents(u->Owner,target->Owner) ||
               !target->IsClearlyVisibleTo(u->Owner) || !target->GetTechnoType()->LegalTarget ||
               !u->IsCloseEnough(target,0) || u->GetFireError(target,0,false)!=FireError::OK) continue;
            auto rank=[u](auto* t){return std::tuple{-t->GetTechnoType()->Cost,u->DistanceFrom(t),t->UniqueID};};
            if(!best || rank(target)<rank(best)) best=target;
        }
        if(best) u->Fire(best,0);
    }
}
