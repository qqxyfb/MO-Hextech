// Runtime effects are looked up per owner. Never store engine pointers across frames.
struct AlliedSeat {
    std::set<std::string,std::less<>> cards;
    bool station=false;
    int docksAdded=0;
    bool paladinReady=false,futureReady=false,mercuryReady=false;
    int mercuryPeriodTicks=0;
    bool freezeCameo=false;
    hex::Frame freezeFxEnd=0;
    hex::runtime::SpareCharge reserve;
    CellStruct source{};
    int warpKind=0;
    std::map<hex::Key,CellStruct> warpTargets;
    int saved[2]{},progress[2]{},oreFraction=0;
    hex::Frame skyUntil=0, airUntil=0, mercuryUntil=0, painterUntil=0;
    bool has(std::string_view id) const {return cards.find(id)!=cards.end();}
};
std::array<AlliedSeat,8> alliedSeats;
static std::set<hex::Key> erasedUnits;
struct ErasedVisual { CoordStruct center; int frame; std::set<hex::Id> effects; };
static std::vector<ErasedVisual> erasedVisuals;
static void filterExplosions() {
    const int frame=Unsorted::CurrentFrame;
    std::erase_if(erasedVisuals,[&](const auto& e){return frame>e.frame+2;});
    if(erasedVisuals.empty()) return;
    for(auto* anim:AnimClass::Array) {
        if(!anim || !anim->Type || anim->Invisible) continue;
        for(const auto& e:erasedVisuals) {
            if(!e.effects.count(anim->Type->ID)) continue;
            const auto p=anim->GetCenterCoords();
            if(std::abs(p.X-e.center.X)<=128 && std::abs(p.Y-e.center.Y)<=128)
                anim->Invisible=true;
        }
    }
}
static const AlliedSeat& alliedFor(const HouseClass* owner) {
    static const AlliedSeat empty;
    int seat=seatOf(owner);
    return seat<0 || seat>=8 ? empty : alliedSeats[seat];
}
static bool opponents(HouseClass* a,HouseClass* b) {
    return a && b && a!=b && !a->IsAlliedWith(b) && !b->IsAlliedWith(a) && seatOf(b)>=0;
}
static bool usable(TechnoClass* u) {
    return u && u->IsAlive && u->Owner && u->Health>0 && !u->InLimbo && u->IsOnMap &&
        !u->BeingWarpedOut && u->GetTechnoType();
}
static bool isIFV(std::string_view model) { return model=="FV" || model=="AMC" || model=="TENGU"; }
static bool isTower(std::string_view model) {
    return model=="GAPILL" || model=="GAGUN" || model=="NASAM" || model=="ATESLA";
}
static void healBy(TechnoClass* u,int points) {
    if(!usable(u) || points<=0 || gUnitMods[u->UniqueID].noHeal>gDriver->current().frame()) return;
    const auto hp=UnitHealth::read(u);
    if(hp.current>0 && hp.current<hp.maximum) {
        UnitHealth::heal(u,hp.current+std::min(points,hp.maximum-hp.current));
        u->MarkForRedraw();
    }
}
static bool around(CellStruct here,CellStruct there,int cells) {
    int x=here.X-there.X,y=here.Y-there.Y;
    return x*x+y*y<=cells*cells;
}
static int domeTier(const AlliedSeat& a) {
    return a.has("HX_EU_DEF_01") ? 1+int(a.has("HX_EU_DEF_10"))+int(a.has("HX_EU_DEF_20")) : 0;
}
static bool closeTo(TechnoClass* u,const char* id,int radius) {
    for(auto* b:u->Owner->Buildings)
        if(operational(b) && !b->Deactivated && std::string_view(b->Type->ID)==id &&
           around(u->GetMapCoords(),b->GetMapCoords(),radius)) return true;
    return false;
}
struct AlliedHit {
    hex::Key id;
    int amount;
    bool purge;
    bool erase=false;
};
struct SecondaryBatch {
    int seat;
    hex::Key source;
    hex::Id warhead;
    std::vector<AlliedHit> hits;
};
static std::vector<SecondaryBatch> secondaryHits;
static TechnoClass* findLive(hex::Key id) {
    for(auto* t:TechnoClass::Array) if(t && t->UniqueID==id && usable(t)) return t;
    return nullptr;
}
// One pass per original impact. Apply secondary damage directly, never launch a recursive volley.
static void alliedImpact(BulletClass* b,const CoordStruct& pos) {
    auto* u=b->Owner;
    if(!u || !u->Owner || !u->GetTechnoType() || !b->Type || !b->WH || erasedSource(u)) return;
    const auto& a=alliedFor(u->Owner);
    if(a.cards.empty()) return;
    const std::string_view id=u->GetTechnoType()->ID;
    const std::string_view weapon=b->WeaponType ? b->WeaponType->ID : "";
    int radius=0,percent=50,chain=0,chainPercent=50;
    if(id=="SUPR" && std::string_view(b->WH->ID)=="SuppressorPartWH" &&
       (a.has("HX_PA_INF_01") || a.has("HX_PA_INF_10"))) {
        const auto frame=gDriver->current().frame();
        for(auto* t:TechnoClass::Array) {
            if(!usable(t) || !opponents(u->Owner,t->Owner) || t->WhatAmI()==AbstractType::Building ||
               MapClass::GetTotalDamage(10000,b->WH,t->GetTechnoType()->Armor,0)<=0) continue;
            auto p=t->GetCenterCoords();
            int dx=p.X-pos.X,dy=p.Y-pos.Y;
            if(std::abs(dx)>230 || std::abs(dy)>230 || dx*dx+dy*dy>230*230) continue;
            auto& m=gUnitMods[t->UniqueID];
            m.invertedUntil=frame+(a.has("HX_PA_INF_01")?150:120);
            m.invertPercent=a.has("HX_PA_INF_10")?75:50;
            if(m.invertPercent==75) m.weakenedUntil=frame+45;
        }
    }
    const bool purge=id=="RIOT" && a.has("HX_US_INF_10");
    const bool support=b->Health<0 && ((id=="AMEDIC" && a.has("HX_A_INF_02")) ||
        (isIFV(id) && a.has("HX_A_IFV_12")));
    if(purge || support) radius=512;
    if(id=="ABRM" && weapon.find("145mm")==0 && (a.has("HX_US_ARM_20") || a.has("HX_US_ARM_21"))) radius=256;
    // TanyaC4WH plants an Ivan bomb. Only its eventual explosion deals splash.
    if(id=="BASS" && a.has("HX_US_ARM_23")) radius=512;
    if(id=="SUNB" && weapon=="SunburstBomb") {
        if(a.has("HX_PA_ROB_20")) {radius=512;percent=75;}
        else if(a.has("HX_PA_ROB_10")) radius=256;
    }
    if(id=="THOR") {
        if(a.has("HX_EU_ARM_03")) radius=256;
        if(a.has("HX_EU_ARM_23")) {chain=4;chainPercent=60;}
        else if(a.has("HX_EU_ARM_12")) chain=2;
    }
    if(id=="ENFO" || (id=="ATESLA" && weapon.find("Support")==weapon.npos)) {
        if(a.has("HX_A_DEF_20")) {chain=3;chainPercent=80;}
        else if(a.has("HX_A_DEF_10")) {chain=2;chainPercent=70;}
        else if(a.has("HX_A_DEF_01")) chain=1;
    }
    if((id=="AHVYBOT" && a.has("HX_PA_ROB_21")) || (id=="KTNK" && a.has("HX_PA_ART_21"))) radius=256;
    if(u->Transporter && u->Transporter->GetTechnoType() &&
       std::string_view(u->Transporter->GetTechnoType()->ID)=="BFRT" &&
       alliedFor(u->Transporter->Owner).has("HX_PA_ARM_21")) radius=256;
    if(isIFV(id) && u->Passengers.NumPassengers && !support && b->Health>0) {
        const bool second=a.has("HX_A_IFV_11"),ultimate=a.has("HX_A_IFV_20");
        radius=hex::runtime::ifvRadius(a.has("HX_A_IFV_02"),second,ultimate);
        percent=ultimate?70:second?50:30;
    }
    if(!radius && !chain) return;
    std::vector<AlliedHit> hits;
    std::vector<std::pair<int,hex::Key>> candidates;
    for(auto* t:TechnoClass::Array) {
        if(!usable(t) || t==u || (!purge && t==b->Target)) continue;
        const auto point=t->GetCenterCoords();
        int x=point.X-pos.X,y=point.Y-pos.Y;
        int limit=chain?1280:radius;
        if(std::abs(x)>limit || std::abs(y)>limit) continue;
        int d=x*x+y*y;
        if(d>limit*limit) continue;
        if(support) {
            if(t->Owner!=u->Owner && !u->Owner->IsAlliedWith(t->Owner)) continue;
            if(t->WhatAmI()==AbstractType::Infantry || (id!="AMEDIC" && t->WhatAmI()==AbstractType::Unit))
                hits.push_back({t->UniqueID,b->Health/2,false});
            continue;
        }
        if(purge && t->WhatAmI()==AbstractType::Building) {
            auto* house=static_cast<BuildingClass*>(t);
            if(house->Occupants.Count && house->Occupants.Items[0] &&
               opponents(u->Owner,house->Occupants.Items[0]->Owner)) hits.push_back({t->UniqueID,0,true});
            continue;
        }
        if(purge || b->Health<=0 || !opponents(u->Owner,t->Owner) || !t->GetTechnoType()->LegalTarget ||
           (t->IsInAir() ? !b->Type->AA : !b->Type->AG) ||
           MapClass::GetTotalDamage(10000,b->WH,t->GetTechnoType()->Armor,0)<=0) continue;
        if(radius && d<=radius*radius) hits.push_back({t->UniqueID,std::max(1,b->Health*percent/100),false});
        if(chain) candidates.emplace_back(d,t->UniqueID);
    }
    std::sort(candidates.begin(),candidates.end());
    for(auto [dist,key]:candidates) {
        if(!chain--) break;
        if(id=="ENFO" || id=="ATESLA") if(auto* victim=findLive(key))
        {
            auto* w=b->WeaponType;
            if(w && w->IsLaser)
                GameCreate<LaserDrawClass>(pos,victim->GetCenterCoords(),w->LaserInnerColor,
                    w->LaserOuterColor,w->LaserOuterSpread,std::max(1,int(w->LaserDuration)));
            else GameCreate<LaserDrawClass>(pos,victim->GetCenterCoords(),ColorStruct{123,123,163},
                ColorStruct{155,255,255},ColorStruct{155,255,255},25);
        }
        hits.push_back({key,std::max(1,b->Health*chainPercent/100),false});
    }
    if(!hits.empty()) secondaryHits.push_back({seatOf(u->Owner),u->UniqueID,b->WH->ID,std::move(hits)});
}
// The plant warhead has zero verses against infantry and armor. Cache the
// target footprint while attached, and consume it only on a real Super blast.
struct TanyaCharge {hex::Key source; int seat; CellStruct cell; int w,h; CoordStruct center; int seen;};
static std::map<hex::Key,TanyaCharge> tanyaCharges;
static void trackCharges() {
    const int now=Unsorted::CurrentFrame;
    std::erase_if(tanyaCharges,[&](const auto& p){return p.second.seen<now-1;});
    for(auto* b:BuildingClass::Array) {
        if(!b || !b->AttachedBomb || !b->Type) continue;
        auto* bomb=b->AttachedBomb;
        if(!bomb->OwnerHouse || !alliedFor(bomb->OwnerHouse).has("HX_US_INF_01") || !bomb->Owner) continue;
        auto* u=bomb->Owner;
        if(!u->GetTechnoType() || std::string_view(u->GetTechnoType()->ID)!="TANY") continue;
        tanyaCharges[b->UniqueID]={u->UniqueID,seatOf(bomb->OwnerHouse),b->GetMapCoords(),
            b->Type->GetFoundationWidth(),b->Type->GetFoundationHeight(false),b->GetCenterCoords(),now};
    }
}
static void tanyaBlast(const CoordStruct& pos) {
    for(auto it=tanyaCharges.begin();it!=tanyaCharges.end();++it) {
        const auto c=it->second;
        if(std::abs(c.center.X-pos.X)>256 || std::abs(c.center.Y-pos.Y)>256) continue;
        const auto victim=it->first;
        tanyaCharges.erase(it);
        std::vector<AlliedHit> hits;
        for(auto* t:TechnoClass::Array) {
            if(!usable(t) || t->UniqueID==victim || t->IsInAir() || !opponents(gHouses[c.seat],t->Owner)) continue;
            auto p=t->GetMapCoords();
            if(hex::runtime::nearCharge(p.X-c.cell.X,p.Y-c.cell.Y,c.w,c.h))
                hits.push_back({t->UniqueID,1500,false});
        }
        log("Tanya C4 splash targets="+std::to_string(hits.size()));
        if(!hits.empty()) secondaryHits.push_back({c.seat,c.source,"Super",std::move(hits)});
        return;
    }
}
static void resolveSecondaryHits() {
    auto queued=std::move(secondaryHits);
    secondaryHits.clear();
    for(auto& batch:queued) {
        auto* wh=WarheadTypeClass::Find(batch.warhead.c_str());
        if(!wh || batch.seat<0 || batch.seat>=int(gHouses.size())) continue;
        auto* owner=gHouses[batch.seat];
        for(auto hit:batch.hits) if(auto* t=findLive(hit.id)) {
            auto* attacker=findLive(batch.source);
            if(attacker && attacker->Owner!=owner) attacker=nullptr;
            if(hit.erase) {
                if(!attacker || !opponents(owner,t->Owner) || t->TemporalTargetingMe ||
                   t->IsIronCurtained() || !t->GetTechnoType()->Warpable || !attacker->TemporalImUsing ||
                   !attacker->TemporalImUsing->Target || !attacker->IsCloseEnough(t,0)) continue;
                const auto key=t->UniqueID;
                erasedUnits.insert(key);
                int lethal=UnitHealth::read(t).maximum;
                t->ReceiveDamage(&lethal,0,wh,attacker,true,false,owner);
                if(findLive(key)) erasedUnits.erase(key);
            } else if(hit.purge) {
                if(attacker && t->WhatAmI()==AbstractType::Building)
                    static_cast<BuildingClass*>(t)->KillOccupants(attacker);
            } else if(hit.amount<0) {
                if(t->Owner==owner || owner->IsAlliedWith(t->Owner)) healBy(t,-hit.amount);
            } else if(hit.amount>0 && opponents(owner,t->Owner))
                t->ReceiveDamage(&hit.amount,0,wh,attacker,false,false,owner);
        }
    }
}
static void alliedUnit(TechnoClass* u,TechnoTypeClass* type,hex::Stats& stats,UnitMods& state,hex::Frame now) {
    if(!usable(u)) return;
    const auto& a=alliedFor(u->Owner);
    const std::string_view id=type->ID;
    if((id=="SIEG" && a.has("HX_EU_INF_20")) || (id=="CHRTNK" && a.has("HX_EU_ARM_11") && !a.has("HX_EU_ARM_22"))) {
        auto& reload=u->ReloadTimer;
        int left=reload.GetTimeLeft();
        if(left>state.reloadLeft && u->Ammo==0) reload.TimeLeft-=left*(id=="SIEG"?30:50)/100;
        state.reloadLeft=reload.GetTimeLeft();
    }
    if(u->WhatAmI()==AbstractType::Infantry && a.has("HX_A_INF_10")) {
        if(u->BerzerkDurationLeft>state.berserkLeft)
            u->BerzerkDurationLeft=(u->BerzerkDurationLeft+1)/2;
        state.berserkLeft=std::max(0,u->BerzerkDurationLeft);
    }
    if(u->IsInAir() || state.inRadar) {
        bool covered=false;
        if(u->IsInAir()) for(size_t h=0;h<gHouses.size() && !covered;++h) {
            auto* owner=gHouses[h];
            if(!alliedSeats[h].has("HX_A_AIR_10") || !opponents(owner,u->Owner)) continue;
            for(auto* b:owner->Buildings) if(operational(b) && !b->Deactivated &&
               (std::string_view(b->Type->ID)=="GAAIRC" || std::string_view(b->Type->ID)=="GAHPAD") &&
               around(b->GetMapCoords(),u->GetMapCoords(),12)) {covered=true;break;}
        }
        if(covered && !state.inRadar) state.markedUntil=now+75;
        state.inRadar=covered;
    }
    if(state.markedUntil>now) u->Uncloak(false);
    if(now%15==0 && a.has("HX_A_AIR_12") && u->WhatAmI()==AbstractType::Aircraft &&
       hex::runtime::alliedFlier(id) && !u->IsInAir()) {
        for(auto* b:u->Owner->Buildings) if(operational(b) && b->ContainsLink(u) &&
            (std::string_view(b->Type->ID)=="GAAIRC" || std::string_view(b->Type->ID)=="GAHPAD")) {
            healBy(u,std::max(1,UnitHealth::read(u).maximum/100));break;
        }
    }
    if(state.weakenedUntil>now) stats.firepowerBP=stats.firepowerBP*8/10;
    if(state.reinforcement==1 && !u->HasParachute) {
        state.reinforcement=2;
        bool vehicle=u->WhatAmI()==AbstractType::Unit;
        if(a.has(vehicle?"HX_US_ABN_11":"HX_US_ABN_10"))
            addStatus(u,seatOf(u->Owner),"vulnerable",vehicle?8000:8500,120);
        if(!vehicle && a.has("HX_US_ABN_20")) {state.shield=100;state.immune=now+120;}
    }
    if(state.immune>now) stats.speedBP=std::max(10000,stats.speedBP);
    if(state.paintEnd>now) {
        if(state.painted && now-state.paintStart<150) u->Uncloak(false);
        if(state.weakened) stats.firepowerBP=stats.firepowerBP*8/10;
    }
    if(hex::runtime::alliedMiner(id) && a.has("HX_A_CHR_21") && now>=state.nextWarp &&
       u->WhatAmI()==AbstractType::Unit && (u->CurrentMission==Mission::Harvest || u->CurrentMission==Mission::Move)) {
        auto* foot=static_cast<FootClass*>(u);
        if(foot->Destination && foot->Destination->WhatAmI()==AbstractType::Cell) {
            auto* cell=static_cast<CellClass*>(foot->Destination);
            if(cell->GetContainedTiberiumIndex()>=0 && !around(cell->MapCoords,u->GetMapCoords(),1)) {
                state.nextWarp=now+15;
                if(warpNearby(u,cell->MapCoords.X,cell->MapCoords.Y,1)) state.nextWarp=now+75;
            }
        }
    }
    if(id=="PANTHER" && a.has("HX_EU_INF_21") && (!state.shieldInitialized || now>=state.regen)) {
        state.shield=150;state.shieldInitialized=true;
    }
    if(id=="PANTHER" && a.has("HX_EU_INF_22")) {
        u->PrimaryFacing.SetROT(6);
        state.campaign=true;
        if(now%std::max(1,RulesClass::Instance->SelfHealUnitFrames)==0) healBy(u,1);
    } else if(state.campaign) {u->PrimaryFacing.SetROT(4);state.campaign=false;}
    if(id=="CHRTNK" && a.has("HX_EU_ARM_02") && (now+u->UniqueID)%10==0 &&
       (u->CurrentMission==Mission::Guard || u->CurrentMission==Mission::Area_Guard) &&
       !u->TemporalImUsing && !u->IsUnderEMP()) {
        TechnoClass* best=nullptr;
        for(auto* t:TechnoClass::Array) {
            if(!usable(t) || !opponents(u->Owner,t->Owner) || !t->GetTechnoType()->LegalTarget ||
               !u->IsCloseEnough(t,0) || !t->IsClearlyVisibleTo(u->Owner)) continue;
            auto error=u->GetFireError(t,0,false);
            if(error!=FireError::OK && error!=FireError::FACING && error!=FireError::ROTATING && error!=FireError::REARM) continue;
            auto rank=[u](auto* target){return std::tuple{-target->GetTechnoType()->Cost,u->DistanceFrom(target),target->UniqueID};};
            if(!best || rank(t)<rank(best)) best=t;
        }
        if(best && best!=u->Target) u->SetTarget(best);
    }
    if(state.boostEnd>now) {
        stats.speedBP=std::max(10000,stats.speedBP);
        if(now>=state.boostNativeEnd) stats.speedBP=stats.speedBP*3/2;
    }
    if(state.glacialEnd>now) {
        if(state.glacialTier==3) stats.firepowerBP+=2500;
    } else if(state.glacialEnd) {
        state.glacialEnd=0;
        state.immune=now+75;
    }
    if(id=="CLEG" && u->TemporalImUsing && u->TemporalImUsing->Target) {
        auto* beam=u->TemporalImUsing;
        const auto target=beam->Target->UniqueID;
        if(state.erasing!=target || state.warp<beam->WarpRemaining) {
            state.erasing=target;
            state.warp=beam->WarpRemaining;
            state.fraction=0;
        }
        int boost=(a.has("HX_A_CHR_11")?25:0)+(a.has("HX_A_CHR_22")?40:0);
        if(beam->WarpRemaining>0 && boost) {
            state.fraction+=(state.warp-beam->WarpRemaining)*boost;
            beam->WarpRemaining=std::max(1,beam->WarpRemaining-state.fraction/100);
            state.fraction%=100;
        }
        state.warp=beam->WarpRemaining;
    } else state.erasing=0;
    if((id=="ABRM" && a.has("HX_US_ARM_21")) || (id=="ARMR" && a.has("HX_PA_INF_20"))) {
        auto hp=UnitHealth::read(u);
        if(!state.rescued && hp.current>0 && hp.current*4<hp.maximum) {
            state.rescued=true;
            healBy(u,std::max(1,hp.maximum/4));
        }
    }
    if(id=="BFRT" && a.has("HX_PA_ARM_20") && now%15==0)
        healBy(u,std::max(1,UnitHealth::read(u).maximum/100));
    if(id=="BASS") {
        if(now<a.mercuryUntil && a.has("HX_US_ARM_23")) stats.firepowerBP+=4000;
        else if((now<a.painterUntil || now+150<a.mercuryUntil) && a.has("HX_US_ARM_12")) stats.firepowerBP+=2500;
        else if(now+150<a.mercuryUntil && a.has("HX_US_ARM_03")) stats.firepowerBP+=1500;
    }
    if(id=="THOR" && closeTo(u,"GAROD",10)) {
        if(a.has("HX_EU_ARM_03")) stats.firepowerBP=stats.firepowerBP*135/125;
        if(a.has("HX_EU_ARM_23")) stats.firepowerBP+=2500;
    }
    if(a.has("HX_EU_DEF_01") && type->WhatAmI()==AbstractType::BuildingType &&
       (categoryOf(type)==hex::Category::Defense || isTower(id) || id=="ATESLA" || id=="NASAM") && id!="GASTAS") {
        const int tier=domeTier(a);
        const auto pos=CellClass::Coord2Cell(u->GetCenterCoords());
        bool covered=false,inner=false;
        for(auto* b:u->Owner->Buildings) {
            if(!operational(b) || b->Deactivated || std::string_view(b->Type->ID)!="GASTAS") continue;
            const auto p=CellClass::Coord2Cell(b->GetCenterCoords());
            covered|=hex::runtime::domeRange(pos.X-p.X,pos.Y-p.Y,tier);
            inner|=hex::runtime::domeRange(pos.X-p.X,pos.Y-p.Y,0);
        }
        if(covered) stats.firepowerBP=stats.firepowerBP*(150+20*tier)/(inner?150:100);
    }
    if(id=="KTNK" && a.has("HX_PA_ART_02")) stats.speedBP=std::max(10000,stats.speedBP);
    if(id=="JUMPJET" && now<a.airUntil) stats.firepowerBP+=2000;
    if(u->WhatAmI()==AbstractType::Aircraft && now<a.airUntil) stats.firepowerBP+=2000;
    if(isTower(id) && a.has("HX_EU_DEF_21")) {
        // Allow native target acquisition and decloak before the first shot.
        if(hex::runtime::holdTowerVisible(u->Target!=nullptr,state.revealUntil,now)) {
            if(state.cloakGranted) {u->Cloakable=false;state.cloakGranted=false;}
            if(u->CloakState==CloakState::Cloaked || u->CloakState==CloakState::Cloaking) u->Uncloak(false);
            u->CloakDelayTimer.Start(std::max(2,int(state.revealUntil-now)));
        } else if(!u->IsUnderEMP() && !u->Cloakable) {
            u->Cloakable=true; state.cloakGranted=true;
        }
    } else if(state.cloakGranted) {
        u->Cloakable=false; state.cloakGranted=false; u->Uncloak(false);
    }
    if(id=="GACPIL" && a.has("HX_EU_DEF_11") && !u->IsUnderEMP() && u->CloakState==CloakState::Uncloaked)
        u->Cloak(false);
}
static int alliedDamage(TechnoClass* from,TechnoClass* to,int damage,WarheadTypeClass* wh) {
    const auto& d=alliedFor(to->Owner);
    const std::string_view victim=to->GetTechnoType()->ID;
    if(victim=="CLEG" && d.has("HX_A_CHR_02") && to->TemporalImUsing && to->TemporalImUsing->Target)
        damage=damage*80/100;
    if(victim=="THOR" && d.has("HX_EU_ARM_12") && closeTo(to,"GAROD",10)) damage=damage*90/100;
    if(from && from->Owner && from->GetTechnoType() && opponents(from->Owner,to->Owner)) {
        const std::string_view id=from->GetTechnoType()->ID;
        const auto& a=alliedFor(from->Owner);
        int bonus=0;
        if(id=="GAMERC" && wh && std::string_view(wh->ID)=="MercuryStrikeWH" && a.has("HX_US_SAT_10")) bonus+=25;
        if(hex::runtime::alliedFlier(id) && to->IsInAir() && a.has("HX_A_AIR_01")) bonus+=15;
        if(id=="PANTHER" && a.has("HX_EU_INF_22") && wh && std::string_view(wh->ID).find("JAGDWH")==0)
            damage=damage*300/180;
        if(d.has("HX_A_AIR_20") && to->IsInAir() && gCatalog->at("HX_A_AIR_20").target.matches(std::string(victim),{})) {
            for(int i=0;i<2;++i) {
                auto* mount=from->GetWeapon(i);
                if(mount && mount->WeaponType && mount->WeaponType->Projectile && mount->WeaponType->Projectile->AA) {
                    damage=damage*75/100;break;
                }
            }
        }
        if(id=="KTNK" && a.has("HX_PA_ART_11") && effectModsFor(to->UniqueID).speedBP<10000) bonus+=25;
        if(id=="ABRM" && a.has("HX_US_ARM_21") && wh && std::string_view(wh->ID).find("AbramsCannon")==0) bonus+=25;
        if(id=="ABRM" && a.has("HX_US_ARM_20") && wh && std::string_view(wh->ID).find("AbramsLaser")==0) bonus+=20;
        if(to->IsInAir()) {
            if(id=="JUMPJET") bonus+=(a.has("HX_A_AIR_03")?15:0)+(a.has("HX_A_AIR_11")?20:0);
            if(id=="ARMR" && a.has("HX_PA_INF_20")) bonus+=25;
            if(isIFV(id) && a.has("HX_A_IFV_11")) bonus+=20;
            if((id=="AERO" || id=="AERO2") && a.has("HX_US_ARM_22")) bonus+=30;
            if(id=="AERO2" && a.has("HX_US_ARM_24")) damage=int(std::int64_t(damage)*60*135/(70*100));
        }
        if(bonus) damage=int(std::int64_t(damage)*(100+bonus)/100);
    }
    return std::max(1,damage);
}
// Defer until after the aircraft has spent the shot. Multiple kills from one
// missile cannot overfill the single-ammo magazine.
static std::set<hex::Key> eagleReloads;
static void reloadEagles() {
    for(auto key:eagleReloads) if(auto* u=findLive(key)) {
        auto* type=u->GetTechnoType();
        if(std::string_view(type->ID)!="BEAG" || !alliedFor(u->Owner).has("HX_PA_CRYO_12")) continue;
        u->Ammo=std::max(u->Ammo,type->Ammo);
        u->RearmTimer.Start(0);
        u->ReloadTimer.Start(0);
        cardFlash(u->GetMapCoords(),"CRYOD2");
        log("eagle reload id="+std::to_string(key)+" ammo="+std::to_string(u->Ammo));
    }
    eagleReloads.clear();
}
static void alliedKill(TechnoClass* k,TechnoClass* v) {
    if(!k || !k->GetTechnoType() || !opponents(k->Owner,v->Owner)) return;
    auto& a=alliedSeats[seatOf(k->Owner)];
    const auto now=gDriver->current().frame();
    const std::string_view id=k->GetTechnoType()->ID;
    if(v->IsInAir() || v->WhatAmI()==AbstractType::Aircraft) {
        if(a.has("HX_US_ARM_11")) a.skyUntil=now+75;
        if(a.has("HX_A_AIR_20")) a.airUntil=now+75;
        if((id=="AERO" || id=="AERO2") && a.has("HX_US_ARM_22")) k->RearmTimer.Start(0);
    }
    if(id=="BEAG" && a.has("HX_PA_CRYO_12")) eagleReloads.insert(k->UniqueID);
    if(id=="SNIPE" && a.has("HX_EU_INF_10")) {
        auto& m=gUnitMods[k->UniqueID];
        if(m.nextRound<=now && m.rounds<4) {
            ++m.rounds; m.nextRound=now+45;
            if(m.rounds==1) k->RearmTimer.Start(1);
        }
    }
}
