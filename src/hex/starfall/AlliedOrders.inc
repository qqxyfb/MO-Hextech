// Both the hover query and boarding handshake go through UnitClass::ReceiveCommand.
// Ares also reads Passengers in its pip renderer. Scope the extra seat to the
// receiving instance for each native call, including nested calls on another IFV.
struct SeatCapacity {
    UnitTypeClass* type;
    int saved;
    static inline SeatCapacity* active=nullptr;
    SeatCapacity* outer=active;
    explicit SeatCapacity(UnitClass* host):type(host->Type),saved(type?type->Passengers:0) {
        if(type && type->Gunner && isIFV(type->ID))
        {
            int base=saved;
            for(auto* scope=outer;scope;scope=scope->outer) if(scope->type==type) base=scope->saved;
            type->Passengers=hex::runtime::ifvCapacity(base,gState==State::Active &&
                alliedFor(host->Owner).has("HX_A_IFV_21"));
        }
        if(type && gState==State::Active && !isIFV(type->ID)) {
            int base=saved;
            for(auto* scope=outer;scope;scope=scope->outer) if(scope->type==type) base=scope->saved;
            const auto& cards=alliedFor(host->Owner);
            type->Passengers=hex::soviet::capacity(type->ID,base,cards.has("HX_S_APC_02"),
                cards.has("HX_CN_CENT_04"),cards.has("HX_LC_CATA_04"));
            if(type->ID && std::string_view(type->ID)=="QUICK" && cards.has("HX_A_T4_01") &&
               gCatalog && gCatalog->all().count("HX_A_T4_01")) {
                const int add=std::max(0,gCatalog->at("HX_A_T4_01").passengerSlotsAdd);
                type->Passengers=std::max(type->Passengers,base+add);
            }
            if(type->ID && std::string_view(type->ID)=="RAVA" && gCatalog &&
               gCatalog->all().count("HX_S_RAVA_01")) {
                const int add=gCatalog->at("HX_S_RAVA_01").passengerSlotsAdd;
                type->Passengers=hex::soviet::drakuvCapacity(base,cards.has("HX_S_RAVA_01"),add);
            }
            if(std::string_view(type->ID)=="GHTNK" && (cards.has("HX_FL_V1R_04") || cards.has("HX_FL_V1P_03")))
                type->Passengers=5;
        }
        active=this;
    }
    ~SeatCapacity() { active=outer; if(type && type->Passengers!=saved) type->Passengers=saved; }
};
using ReceiveOrder=RadioCommand(__thiscall*)(UnitClass*,TechnoClass*,RadioCommand,AbstractClass*&);
using DrawSeats=void(__thiscall*)(UnitClass*,Point2D*,Point2D*,RectangleStruct*);
static ReceiveOrder nativeReceive=nullptr;
static DrawSeats nativeDraw=nullptr;
static RadioCommand __fastcall receiveOrder(UnitClass* host,void*,TechnoClass* sender,RadioCommand cmd,AbstractClass*& data) {
    SeatCapacity capacity(host);
    return nativeReceive(host,sender,cmd,data);
}
static void __fastcall drawSeats(UnitClass* host,void*,Point2D* pos,Point2D* original,RectangleStruct* bounds) {
    SeatCapacity capacity(host);
    nativeDraw(host,pos,original,bounds);
}
static void installSeats() {
    // Chain the loaded methods (including Ares), as for Starfall's range getter.
    auto chain=[](unsigned index,auto& previous,auto replacement) {
        if(previous) return;
        auto* slot=reinterpret_cast<std::remove_reference_t<decltype(previous)>*>(UnitClass::AbsVTable+index*4);
        DWORD protection;
        if(!VirtualProtect(slot,sizeof(*slot),PAGE_READWRITE,&protection)) {log("IFV method unavailable");return;}
        previous=*slot;
        *slot=reinterpret_cast<std::remove_reference_t<decltype(previous)>>(replacement);
        VirtualProtect(slot,sizeof(*slot),protection,&protection);
    };
    chain(101,nativeReceive,&receiveOrder);
    chain(276,nativeDraw,&drawSeats);
}
// FootClass::EnterAsPassenger prepends each rider but assigns the gunner
// only on 0 -> 1. The newest rider is therefore the auxiliary weapon.
static int secondWeapon(TechnoClass* host) {
    if(host->Passengers.NumPassengers!=2 || !isIFV(host->GetTechnoType()->ID) ||
       !alliedFor(host->Owner).has("HX_A_IFV_21")) return -1;
    auto* rider=host->Passengers.FirstPassenger;
    if(!rider || (rider->Transporter && rider->Transporter!=host) || rider->WhatAmI()!=AbstractType::Infantry) return -1;
    return hex::runtime::ifvPassengerWeaponSlot(rider->GetTechnoType()->IFVMode,host->GetTechnoType()->WeaponCount);
}
// Instant lasers and detached railguns need the native firing path. A cloned
// projectile alone also cannot present two identical beams at different times.
static TechnoClass* firingRider=nullptr;
static bool nativeRider(TechnoClass* host) {
    const int slot=secondWeapon(host);
    if(slot<0) return false;
    auto* mount=host->GetWeapon(slot);
    auto* w=mount?mount->WeaponType:nullptr;
    if(!w || !w->Warhead || w->Warhead->Temporal) return false;
    auto* rider=host->Passengers.FirstPassenger;
    auto* first=rider->NextObject;
    const int primary=first && first->WhatAmI()==AbstractType::Infantry
        ?static_cast<TechnoClass*>(first)->GetTechnoType()->IFVMode:host->CurrentWeaponNumber;
    return hex::runtime::independentIFVWeapon(slot,primary,
        std::string_view(rider->GetTechnoType()->ID)=="GHOST",w->IsLaser,w->Damage>0);
}
static void fireRider(TechnoClass* host,hex::Frame now) {
    if(!usable(host) || !nativeRider(host) || host->Deactivated || host->IsUnderEMP() ||
       host->Transporter || host->IsInAir() || frozen(host) || host->IsBeingWarpedOut()) return;
    auto* aim=host->Target;
    if(!aim || (aim->AbstractFlags&AbstractFlags::Techno)==AbstractFlags::None) return;
    auto* victim=static_cast<TechnoClass*>(aim);
    if(!usable(victim) || !opponents(host->Owner,victim->Owner)) return;
    const int slot=secondWeapon(host);
    auto* w=host->GetWeapon(slot)->WeaponType;
    if(!w->Projectile || !(aim->IsInAir()?w->Projectile->AA:w->Projectile->AG)) return;
    auto& m=gUnitMods[host->UniqueID];
    if(m.riderSlot!=slot) {
        m.riderSlot=slot;
        m.riderBurst=0;
        m.riderReady=now+1;
    }
    if(m.riderReady>now) return;
    const int primary=host->CurrentWeaponNumber;
    host->CurrentWeaponNumber=slot;
    if(!host->IsCloseEnough(aim,slot)) {host->CurrentWeaponNumber=primary;return;}
    const auto timer=host->RearmTimer;
    const int burst=host->CurrentBurstIndex,charge=host->ChargeTurretDelay,ammo=host->Ammo;
    const auto last=host->LastFireBulletFrame;
    const auto power=host->FirepowerMultiplier;
    host->CurrentBurstIndex=m.riderBurst;
    host->RearmTimer.Start(0);
    host->LastFireBulletFrame=-1;
    host->FirepowerMultiplier=power*0.75;
    firingRider=host;
    host->Fire(aim,slot);
    firingRider=nullptr;
    host->FirepowerMultiplier=power;
    host->CurrentWeaponNumber=primary;
    m.riderBurst=host->CurrentBurstIndex;
    const int delay=host->RearmTimer.GetTimeLeft();
    host->LastFireBulletFrame=last;
    host->RearmTimer=timer;
    host->CurrentBurstIndex=burst;
    host->ChargeTurretDelay=charge;
    host->Ammo=ammo;
    m.riderReady=now+(delay>0?delay:std::max(1,int(w->ROF)));
}
// Temporal is updated by its TARGET. The owner slot is consulted by Fire
// (which would otherwise release the primary) and by pointer invalidation.
struct AuxiliaryErase { TemporalClass* beam; TechnoClass* owner; int credit=0; };
static std::map<hex::Key,AuxiliaryErase> secondErases;
static TemporalClass* auxiliary(const AuxiliaryErase& record) {
    // Stored pointers are identity tokens. Only dereference a live array entry.
    for(auto* beam:TemporalClass::Array)
        if(hex::runtime::isAuxiliary(beam,record.beam,record.owner)) return beam;
    return nullptr;
}
static TechnoClass* livePointer(TechnoClass* ptr) {
    if(!ptr) return nullptr;
    for(auto* t:TechnoClass::Array) if(t==ptr && usable(t)) return t;
    return nullptr;
}
static void retireBeam(TemporalClass* beam) {
    if(!beam) return;
    if(livePointer(beam->Target)) beam->LetGo();
    else {
        beam->Target=nullptr;
        beam->JustLetGo();
    }
    GameDelete(beam);
}
static void secondBeam(TechnoClass* u,TemporalClass* primary) {
    if(!alliedFor(u->Owner).has("HX_A_CHR_22") || secondErases.count(u->UniqueID) ||
       primary->NextTemporal || u->TemporalTargetingMe) return;
    TechnoClass* best=nullptr;
    for(auto* t:TechnoClass::Array) {
        if(!usable(t) || t==primary->Target || !opponents(u->Owner,t->Owner) ||
           !t->GetTechnoType()->LegalTarget || !t->GetTechnoType()->Warpable ||
           t->TemporalTargetingMe || t->IsIronCurtained() || t->IsInAir() || t->Transporter ||
           t->WarpingOut || std::string_view(t->GetTechnoType()->ID)=="CLEG" ||
           !u->IsCloseEnough(t,0) || !t->IsClearlyVisibleTo(u->Owner)) continue;
        if(!best || u->DistanceFrom(t)<u->DistanceFrom(best)) best=t;
    }
    if(!best) {
        auto& state=gUnitMods[u->UniqueID];
        state.secondaryTarget=0;state.secondaryProgress=0;
        return;
    }
    // One engine-owned Temporal per infantry. Track work on the second
    // target by ID and consume it only on a real native target transition.
    auto& state=gUnitMods[u->UniqueID];
    if(state.secondaryTarget!=best->UniqueID) {
        state.secondaryTarget=best->UniqueID;state.secondaryProgress=0;
    }
    state.secondaryProgress=std::min(1000000,state.secondaryProgress+std::max(0,primary->WarpPerStep));
}
static void alliedOrders() {
    for(auto it=secondErases.begin();it!=secondErases.end();) {
        auto* beam=auxiliary(it->second);
        auto* u=findLive(it->first);
        auto* target=beam?livePointer(beam->Target):nullptr;
        auto* primaryTarget=(u && u->TemporalImUsing)?livePointer(u->TemporalImUsing->Target):nullptr;
        if(beam && u && beam->Owner==u && target && target->TemporalTargetingMe==beam &&
           u->TemporalImUsing && primaryTarget && !u->TemporalTargetingMe &&
           opponents(u->Owner,target->Owner) && alliedFor(u->Owner).has("HX_A_CHR_22")) {
            ++it;
        } else {
            it=secondErases.erase(it);
            retireBeam(beam);
        }
    }
    std::vector<hex::Key> moving;
    for(auto* u:TechnoClass::Array) {
        if(!usable(u) || timeStopped(u)) continue;
        const auto& a=alliedFor(u->Owner);
        if(u->TemporalImUsing && u->TemporalImUsing->Target && std::string_view(u->GetTechnoType()->ID)=="CLEG")
            secondBeam(u,u->TemporalImUsing);
        if(u->WhatAmI()==AbstractType::Infantry) {
            auto* inf=static_cast<InfantryClass*>(u);
            if(inf->Type->Engineer) for(auto* dest:{inf->Destination,inf->Target,inf->ArchiveTarget}) {
                if(!dest || dest->WhatAmI()!=AbstractType::Building) continue;
                auto* building=static_cast<BuildingClass*>(dest);
                const bool blockedCapture=engineerCaptureBlocked(inf,building);
                auto it=gUnitMods.find(building->UniqueID);
                const bool blockedRepair=!blockedCapture && it!=gUnitMods.end() && building->Owner &&
                    inf->Owner->IsAlliedWith(building->Owner) &&
                    (it->second.foehn.noRepair || it->second.foehn.blockRepair>gDriver->current().frame());
                if(!blockedCapture && !blockedRepair) continue;
                inf->StopMoving();inf->SetTarget(nullptr);inf->SetArchiveTarget(nullptr);
                inf->SetDestination(nullptr,false);inf->QueueUpToEnter=nullptr;
                inf->QueueMission(Mission::Guard,true);break;
            }
            for(auto* dest:{inf->Destination,inf->Target,inf->ArchiveTarget}) {
                if(!dest || dest->WhatAmI()!=AbstractType::Building || !spyInfiltrationBlocked(inf,dest)) continue;
                inf->StopMoving();inf->SetTarget(nullptr);inf->SetArchiveTarget(nullptr);
                inf->SetDestination(nullptr,false);inf->QueueUpToEnter=nullptr;
                inf->QueueMission(Mission::Guard,true);break;
            }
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
