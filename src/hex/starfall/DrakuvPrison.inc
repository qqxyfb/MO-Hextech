// Drakuv Prison Vehicle card (HX_S_RAVA_01). Abducted infantry keep native
// passenger links (Transporter, passenger list, Limbo), so manual unload,
// Field Bureau absorption, native survivor rolls and saves stay untouched.
// Decisions read synchronized seat ownership and world state only.

static constexpr const char* kDrakuvCardId = "HX_S_RAVA_01";

static bool drakuvCardKnown() {
    return gCatalog && gCatalog->all().count(kDrakuvCardId) && !gCatalog->at(kDrakuvCardId).deferred;
}

static int drakuvRangeParam() {
    if(!drakuvCardKnown()) return 1;
    const int v=gCatalog->at(kDrakuvCardId).base.v4;
    return v>0?v:1;
}

static int drakuvSlotsParam() {
    if(!drakuvCardKnown()) return 5;
    const int v=gCatalog->at(kDrakuvCardId).passengerSlotsAdd;
    return v>0?v:5;
}

static bool drakuvCarrierEligible(const TechnoClass* carrier) {
    if(gState!=State::Active || !carrier || carrier->WhatAmI()!=AbstractType::Unit ||
       !carrier->GetTechnoType() || !hex::soviet::drakuvPrison(carrier->GetTechnoType()->ID) ||
       !carrier->Owner || !drakuvCardKnown()) return false;
    return alliedFor(carrier->Owner).has(kDrakuvCardId);
}

static bool drakuvPassengerOpenFire(const TechnoClass* unit) {
    if(!unit || !unit->InOpenToppedTransport || !unit->Transporter || !unit->Owner) return false;
    const auto* carrier=unit->Transporter;
    const auto* cType=carrier->GetTechnoType();
    return hex::soviet::drakuvPassengerActive(gState==State::Active,drakuvCarrierEligible(carrier),
        cType?cType->ID:"",unit->InOpenToppedTransport,unit->Owner==carrier->Owner);
}

static int drakuvPassengerRange(const TechnoClass* unit) {
    if(!unit || !unit->Transporter) return 0;
    const auto* carrier=unit->Transporter;
    const auto* cType=carrier->GetTechnoType();
    return hex::soviet::drakuvPassengerRangeAdd(gState==State::Active,drakuvCarrierEligible(carrier),
        cType?cType->ID:"",unit->InOpenToppedTransport,unit->Owner==carrier->Owner,drakuvRangeParam());
}

using AresAbductCapCheckFn=bool(__stdcall*)(TechnoClass*,TechnoClass*);

// Scoped override only while Ares' pure capacity predicate runs (it reads
// Type->Passengers, GetTotalSize/NumPassengers and SizeLimit, nothing else).
static bool __stdcall drakuvAbductCapCheck(TechnoClass* host,TechnoClass* target) {
    if(!aresBase) return false;
    const auto nativeFn=reinterpret_cast<AresAbductCapCheckFn>(aresBase+0x448E0);
    if(!drakuvCarrierEligible(host)) return nativeFn(host,target);
    auto* type=host->GetTechnoType();
    struct CapacityScope {
        TechnoTypeClass* type;
        int saved;
        CapacityScope(TechnoTypeClass* t,int value):type(t),saved(t->Passengers) {type->Passengers=value;}
        ~CapacityScope() {type->Passengers=saved;}
    } scope(type,hex::soviet::drakuvCapacity(type->Passengers,true,drakuvSlotsParam()));
    return nativeFn(host,target);
}

static bool installDrakuvAbductNative() {
    static bool installed=false;
    if(installed) return true;
    if(!aresBase) return false;
    const Site sites[]={
        {aresBase+0x54B5B,reinterpret_cast<void(*)()>(&drakuvAbductCapCheck),{0xe8,0x80,0xfd,0xfe,0xff},5}
    };
    return installed=installNativeSites(sites);
}

struct DrakuvShotScope {
    TechnoClass* unit;
    CoordStruct location;
    bool openTopped;
    AbstractClass* target;
    FacingClass primary,secondary;
    CDTimerClass rearm;
    int ammo,lastBullet,charge;
    DrakuvShotScope(TechnoClass* p,const CoordStruct& origin)
        :unit(p),location(p->Location),openTopped(p->InOpenToppedTransport),target(p->Target),
         primary(p->PrimaryFacing),secondary(p->SecondaryFacing),rearm(p->RearmTimer),
         ammo(p->Ammo),lastBullet(p->LastFireBulletFrame),charge(p->ChargeTurretDelay) {
        unit->Location=origin;
        unit->InOpenToppedTransport=true;
        unit->RearmTimer.Start(0);
        unit->LastFireBulletFrame=-1;
    }
    ~DrakuvShotScope() {
        unit->Location=location;
        unit->InOpenToppedTransport=openTopped;
        unit->Target=target;
        unit->PrimaryFacing=primary;
        unit->SecondaryFacing=secondary;
        unit->RearmTimer=rearm;
        unit->Ammo=ammo;
        unit->LastFireBulletFrame=lastBullet;
        unit->ChargeTurretDelay=charge;
    }
    void aimAt(AbstractClass* aim) {
        unit->Target=aim;
        const auto dir=unit->GetTargetDirection(aim);
        unit->PrimaryFacing.SetCurrent(dir);
        unit->SecondaryFacing.SetCurrent(dir);
    }
};

static WeaponTypeClass* drakuvPassengerWeapon(TechnoClass* passenger,int slot) {
    if(!passenger || slot<0 || slot>1) return nullptr;
    auto* mount=passenger->GetWeapon(slot);
    auto* w=mount?mount->WeaponType:nullptr;
    if(!w || !w->Projectile || !w->Warhead || w->Damage<=0 || w->Warhead->Temporal || w->Warhead->MindControl)
        return nullptr;
    return w;
}

static bool drakuvPassengerTargetOk(const TechnoClass* owner,TechnoClass* t) {
    return usable(t) && t->GetTechnoType() && t->GetTechnoType()->LegalTarget &&
        owner && owner->Owner && t->Owner && t!=owner && opponents(owner->Owner,t->Owner);
}

static bool quickCarrier(TechnoClass* u) {
    return u && u->Owner && u->GetTechnoType() && std::string_view(u->GetTechnoType()->ID)=="QUICK"
        && alliedFor(u->Owner).has("HX_A_T4_01");
}
static WeaponTypeClass* passengerGun(TechnoClass* foot,int slot,bool quick) {
    const int specified=foot->GetTechnoType()->OpenTransportWeapon;
    if(quick && (specified==0 || specified==1) && specified!=slot) return nullptr;
    auto* w=drakuvPassengerWeapon(foot,slot);
    return quick && w && !w->FireInTransport?nullptr:w;
}
static void processArmedPassengers(hex::Frame now) {
    if(gState!=State::Active) return;
    bool any=false;
    for(auto* house:gHouses) {
        const auto& cards=alliedFor(house);
        if(cards.has(kDrakuvCardId) || cards.has("HX_A_T4_01")) {any=true;break;}
    }
    if(!any) return;
    // TechnoClass::Array index order is synchronized across multiplayer peers.
    for(auto* u:TechnoClass::Array) {
        if(!usable(u) || !u->Passengers.NumPassengers) continue;
        const bool quick=quickCarrier(u);
        if(!quick && !drakuvCarrierEligible(u)) continue;
        const int rangeCells=quick?0:drakuvRangeParam();
        if(u->Deactivated || u->IsUnderEMP() || u->Transporter || u->IsInAir() || frozen(u) || u->IsBeingWarpedOut())
            continue;
        auto& cooldowns=gUnitMods[u->UniqueID].drakuvReady;
        std::vector<unsigned> aboardIds;
        int left=std::clamp(u->Passengers.NumPassengers,0,64);
        for(auto* foot=u->Passengers.FirstPassenger;foot && left-->0;foot=static_cast<FootClass*>(foot->NextObject)) {
            if(foot->Transporter!=u || foot->WhatAmI()!=AbstractType::Infantry) continue;
            aboardIds.push_back(foot->UniqueID);
            if(!foot->GetTechnoType() || !foot->IsAlive || foot->Health<=0 || foot->Owner!=u->Owner || foot->Deactivated ||
               foot->IsUnderEMP() || frozen(foot) || foot->IsBeingWarpedOut()) continue;
            auto& ready=cooldowns[foot->UniqueID];
            if(now<ready) continue;
            int maxReach=0;
            for(int ws=0;ws<2;++ws) if(auto* w=passengerGun(foot,ws,quick))
                maxReach=std::max(maxReach,int(w->Range)+rangeCells*256);
            if(maxReach<=0) {ready=now+15;continue;}
            int delay=0,shotRof=1;
            bool fired=false;
            {
                DrakuvShotScope scope(foot,u->Location);
                TechnoClass* best=nullptr;
                int bestSlot=-1,bestDist=INT_MAX;
                unsigned bestId=UINT_MAX;
                for(int pass=0;pass<2 && !best;++pass) {
                    if(pass==0) {
                        auto* raw=u->Target;
                        if(raw && (raw->AbstractFlags&AbstractFlags::Techno)!=AbstractFlags::None) {
                            auto* t=static_cast<TechnoClass*>(raw);
                            if(drakuvPassengerTargetOk(u,t)) {
                                for(int ws=0;ws<2;++ws) {
                                    if(!passengerGun(foot,ws,quick)) continue;
                                    if(foot->GetFireError(t,ws,false)==FireError::OK) {best=t;bestSlot=ws;break;}
                                }
                            }
                        }
                        continue;
                    }
                    for(auto* t:TechnoClass::Array) {
                        if(!drakuvPassengerTargetOk(u,t)) continue;
                        const int dist=u->DistanceFrom(t);
                        if(dist>maxReach+8*256) continue;
                        for(int ws=0;ws<2;++ws) {
                            if(!passengerGun(foot,ws,quick)) continue;
                            if(foot->GetFireError(t,ws,false)!=FireError::OK) continue;
                            if(!best || dist<bestDist || (dist==bestDist && t->UniqueID<bestId) ||
                               (dist==bestDist && t->UniqueID==bestId && ws<bestSlot)) {
                                best=t;bestSlot=ws;bestDist=dist;bestId=t->UniqueID;
                            }
                            break;
                        }
                    }
                }
                if(best && bestSlot>=0) {
                    auto* w=passengerGun(foot,bestSlot,quick);
                    shotRof=w?std::max(1,int(w->ROF)):1;
                    scope.aimAt(best);
                    foot->Fire(best,bestSlot);
                    delay=foot->RearmTimer.GetTimeLeft();
                    fired=true;
                }
            }
            ready=now+(fired?(delay>0?delay:shotRof):15);
        }
        for(auto it=cooldowns.begin();it!=cooldowns.end();) {
            if(std::find(aboardIds.begin(),aboardIds.end(),it->first)==aboardIds.end())
                it=cooldowns.erase(it);
            else ++it;
        }
    }
}
