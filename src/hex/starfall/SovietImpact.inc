static BulletClass* syntheticSmoke=nullptr;
struct BuraSmokeGuard {
    BulletClass* previous=syntheticSmoke;
    explicit BuraSmokeGuard(BulletClass* b) { syntheticSmoke=b; }
    ~BuraSmokeGuard() { syntheticSmoke=previous; }
};
static void sovietImpact(BulletClass* b,const CoordStruct& pos) {
    if(!sovietBursts.empty() && sovietBursts.back().hammer) {
        if(auto* ring=AnimTypeClass::Find("YUNRING")) GameCreate<AnimClass>(ring,pos);
        return;
    }
    auto* u=b->Owner;
    if(!u || !u->Owner || !u->GetTechnoType() || !b->WH || erasedSource(u)) return;
    int h=seatOf(u->Owner);
    if(h<0) return;
    const auto& a=alliedSeats[h];
    const std::string_view id=u->GetTechnoType()->ID;
    const std::string_view w=b->WeaponType?std::string_view(b->WeaponType->ID):std::string_view{};
    auto* cell=MapClass::Instance.TryGetCellAt(pos);
    if(!cell) return;
    auto center=cell->MapCoords;
    TechnoClass* target=nullptr;
    if(b->Target && (b->Target->AbstractFlags&AbstractFlags::Techno)!=AbstractFlags::None) {
        auto* candidate=static_cast<TechnoClass*>(b->Target);
        if(usable(candidate) && opponents(u->Owner,candidate->Owner)) target=candidate;
    }
    auto& m=gUnitMods[u->UniqueID].soviet;
    if(target && m.overload>gDriver->current().frame() && m.magneticSeat>=0 &&
       alliedSeats[m.magneticSeat].has("HX_USR_MAG_01")) sovietEMP(target,15);
    if(a.cards.empty()) return;
    if(id=="MORALES" && (w=="SuperSniper" || w=="SuperSniperE") && a.has("HX_LC_MORA_04")) {
        const auto& p=gCatalog->at("HX_LC_MORA_04").base;
        // The instant sniper projectile may have an empty SourceCoords.
        const auto start=u->GetMapCoords();
        hex::soviet::fireLine(start.X,start.Y,center.X,center.Y,[&](int x,int y) {
            CellStruct cell{short(x),short(y)};
            // FoxtrotCloudSys -> NapalmCloudPart -> NAPALMF is the flame left by
            // Buratino/Foxtrot fire shells. Draw it once over the full 15s so the
            // native 28-frame animation does not restart every damage tick.
            cardFlash(cell,"NAPALMF",p.v1);
            sovietZone(h,cell,SovietZone::SniperFire,0,p.v1,p.v2,"VultureBombsWH",u->UniqueID);
        });
    }
    if(!target && id=="TTNK") {
        int best=5;
        for(auto* t:TechnoClass::Array) if(usable(t) && opponents(u->Owner,t->Owner) && !t->IsInAir()) {
            const auto p=t->GetMapCoords();
            const int dx=p.X-center.X,dy=p.Y-center.Y,d=dx*dx+dy*dy;
            if(d<=4 && d<best) {best=d;target=t;}
        }
    }
    if((w=="NuclearPathWeapon" || std::string_view(b->WH->ID)=="NuclearPathWH") && a.has("HX_CN_EMP_01")) {
        for(auto* t:UnitClass::Array) if(usable(t) && t->Owner==u->Owner && !t->IsInAir() &&
            std::abs(t->GetMapCoords().X-center.X)<=1 && std::abs(t->GetMapCoords().Y-center.Y)<=1 && MapClass::GetTotalDamage(10000,b->WH,t->GetTechnoType()->Armor,0)>0) {
            auto& p=gUnitMods[t->UniqueID].soviet;
            p.path=true;p.pathEnd=gDriver->current().frame()+2700;
            if(gStatLogCount<40) {++gStatLogCount;log("nuclear path unit="+std::to_string(t->UniqueID)+" until="+std::to_string(p.pathEnd));}
        }
    }
    if(m.path && a.has("HX_CN_NUKE_03") && b->Health>0)
        applyRadiation(center,1,90);
    if(id=="TU16" && w=="Smokebombs" && a.has("HX_LC_SMOKE_01"))
        sovietZone(h,center,SovietZone::Smoke,5,180,0,"SmokebombsWH",u->UniqueID);
    if(w.starts_with("VultureBombs") && a.has("HX_LC_HIJACK_01") && !a.has("HX_LC_PHOS_01"))
        sovietZone(h,center,SovietZone::Fire,3,30,10,"VultureBombsWH",u->UniqueID,60);
    const bool enhancedRocket=hex::soviet::buratinoRocket(id,w) && a.has("HX_LC_BURA_02");
    if((id=="MOTOR" && a.has("HX_LC_QUAD_01")) || enhancedRocket ||
       (flameWeapon(w) && a.has("HX_LC_PHOS_01"))) {
        const int frames=enhancedRocket?90:45;
        sovietZone(h,center,SovietZone::Fire,std::max(1,int(b->WH->CellSpread)),
            a.has("HX_LC_PHOS_01") && flameWeapon(w)?frames*3/2:frames,10,"VultureBombsWH",u->UniqueID);
    }
    if(id=="MOTOR" && a.has("HX_LC_QUAD_02") && mortarTarget(target) &&
       hex::soviet::mortarHit(w,b->WH->ID,b->Health,pos.X-target->GetCenterCoords().X,
           pos.Y-target->GetCenterCoords().Y,int(b->WH->CellSpread*256)) &&
       MapClass::GetTotalDamage(b->Health,b->WH,target->GetTechnoType()->Armor,0)>0) {
        mortarLandings.push_back({h,b->Health,u->UniqueID,b->WeaponType,
            hex::soviet::MortarChain(target->UniqueID),target->GetCenterCoords()});
    }
    if(enhancedRocket) {
        // NAMORT's native warhead attaches a debuff once, not a persistent area.
        auto shot=smokeRockets.find(b->UniqueID);
        if(shot!=smokeRockets.end() && shot->second->ready(h)) {
            const auto salvo=shot->second;
            auto* buraSW=WeaponTypeClass::Find("SmokeCannon");
            if(buraSW && buraSW->Projectile && buraSW->Warhead) {
                if(auto* sb=buraSW->Projectile->CreateBullet(cell,u,buraSW->Damage,buraSW->Warhead,buraSW->Speed,buraSW->Bright)) {
                    salvo->spent=true;
                    BuraSmokeGuard buraGuard(sb);
                    sb->SetWeaponType(buraSW);
                    sb->SetLocation(pos);
                    for(auto snd:buraSW->Report)
                        if(snd>=0 && snd<VocClass::Array.Count) {VocClass::PlayAt(snd,pos);break;}
                    sb->Detonate(pos);
                    sb->UnInit();
                }
            }
        }
    }
    if(id=="ZEP" && a.has("HX_S_KIR_04") && w.starts_with("BlimpBomb"))
        sovietZone(h,center,SovietZone::SmallBomb,1,3,b->Health/2,b->WH->ID,u->UniqueID);
    if(id=="VOLKOV" && w.starts_with("VolkovBomb") && a.has("HX_USR_VOLK_02"))
        sovietZone(h,center,SovietZone::Wave,1,3,b->Health/2,b->WH->ID,u->UniqueID);
    if((id=="DESO" || id=="DESOR") && (w.starts_with("RadEruptionWeapon") || w.starts_with("RadEradicationWeapon")) && a.has("HX_S_RAD_01"))
        sovietZone(h,center,SovietZone::Rad,int(b->WH->CellSpread)+1+a.has("HX_S_RAD_04"),
                   b->WeaponType->RadLevel,0,"RadSite",u->UniqueID);
    if(id=="EMPR" && a.has("HX_CN_NUWA_03"))
        sovietZone(h,center,SovietZone::Nuwa,2,120,0,b->WH->ID,u->UniqueID);
    if(id=="YUNRU" && (w=="YunruEMP" || std::string_view(b->WH->ID)=="EMPYunru")) {
        const bool quake=a.has("HX_CN_YUN_03");
        const int duration=(360+45*int(a.has("HX_CN_YUN_01")))/(quake?2:1);
        if(quake) {
            auto* wave=WeaponTypeClass::Find(u->Veterancy.IsElite()?"EarthBreakerE":"EarthBreaker");
            if(wave && wave->Warhead && wave->Projectile) {
                const int damage=wave->Damage*(a.has("HX_CN_YUN_02")?115:100)/100;
                if(auto* bullet=wave->Projectile->CreateBullet(cell,u,damage,wave->Warhead,wave->Speed,wave->Bright)) {
                    bullet->SetWeaponType(wave);
                    bullet->SetLocation(pos);
                    for(auto snd:wave->Report)
                        if(snd>=0 && snd<VocClass::Array.Count) {VocClass::PlayAt(snd,pos);break;}
                    bullet->Detonate(pos);
                    bullet->UnInit();
                }
            }
        }
        if(quake || a.has("HX_CN_YUN_01") || a.has("HX_CN_YUN_02") || a.has("HX_CN_YUN_04")) {
            // Only targets that are actually paralyzed may receive the defense penalty.
            auto affect=[&](TechnoClass* t,int frames) {
                if(!t || !sovietEMP(t,frames)) return;
                if(a.has("HX_CN_YUN_02")) addStatus(t,h,"vulnerable",11500,frames);
                if(a.has("HX_CN_YUN_04")) gUnitMods[t->UniqueID].soviet.slowAfter=gDriver->current().frame()+frames;
            };
            if(target && a.has("HX_CN_YUN_04")) for(auto* other:TechnoClass::Array)
                if(other!=target && usable(other) && opponents(u->Owner,other->Owner) && !other->IsInAir() &&
                   !around(center,other->GetMapCoords(),2) && u->IsCloseEnough(other,0)) {
                    affect(other,duration/2);cardFlash(other->GetMapCoords(),"MATRIX");break;
                }
            // The native EMP warhead stuns every enemy in its CellSpread. Apply
            // the card's duration and defense penalty to all of them next frame,
            // once the engine has marked the actually paralyzed targets.
            yunBursts.push_back({h,center,std::max(1,int(b->WH->CellSpread+0.5f)),duration});
        }
    }
    if(id=="CTNK" && target && w.starts_with("120mmTiger") && a.has("HX_CN_QILIN_03"))
        sovietEMP(target,hex::soviet::thirdHit(m.shots));
    int forks=0,emp=0;
    if(id=="TTNK" && (w.empty() || w=="TankEMP" || w.starts_with("TankBolt"))) {
        forks=int(a.has("HX_USR_TNK_02"))+int(a.has("HX_USR_TNK_03"));
        if(a.has("HX_USR_TNK_02") && target && target->WhatAmI()==AbstractType::Unit) emp=15;
    } else {
        if(!target || !b->WeaponType || !b->WeaponType->IsElectricBolt || w.find("Fragment")!=w.npos) return;
        if(hex::soviet::tesla(id)) {
            forks=int(a.has("HX_S_TES_01"))+a.has("HX_S_TES_02")+a.has("HX_S_TES_03");
            emp=a.has("HX_S_TES_03")?45:a.has("HX_S_TES_02")?15:0;
        }
        if(id=="TESLA" && a.has("HX_S_TES_06")) forks=2;
    }
    if(!target) return;
    if(emp) sovietEMP(target,emp);
    if(!forks) return;
    auto* fragment=WeaponTypeClass::Find("TeslaLittleFragment");
    if(!fragment || !fragment->Warhead) return;
    std::vector<TechnoClass*> nearby;
    for(auto* t:TechnoClass::Array) if(t!=target && usable(t) && !t->IsInAir() && opponents(u->Owner,t->Owner) &&
        around(center,t->GetMapCoords(),3) && t->GetTechnoType()->LegalTarget &&
        MapClass::GetTotalDamage(10000,fragment->Warhead,t->GetTechnoType()->Armor,0)>0) nearby.push_back(t);
    std::sort(nearby.begin(),nearby.end(),[&](auto* x,auto* y){
        int dx=x->DistanceFrom(target),dy=y->DistanceFrom(target);
        return dx==dy?x->UniqueID<y->UniqueID:dx<dy;
    });
    SecondaryBatch batch{h,u->UniqueID,fragment->Warhead->ID,{}};
    for(auto* t:nearby) {
        if(forks<=0) break;
        --forks;
        if(auto* bolt=GameCreate<EBolt>()) bolt->Fire(pos,t->GetCenterCoords(),0);
        batch.hits.push_back({t->UniqueID,id=="TESLA"?b->Health/2:fragment->Damage,false});
        if(emp) sovietEMP(t,emp);
        if(a.has("HX_S_TES_03")) m.forks.insert(t->UniqueID);
    }
    if(id=="TTNK" && a.has("HX_USR_TNK_03")) {
        static int logs=0;
        if(logs<20) {++logs;log("ttnk fork seat="+std::to_string(h)+" weapon="+std::string(w)+
            " target="+std::to_string(target->UniqueID)+" nearby="+std::to_string(nearby.size())+
            " forks="+std::to_string(forks+int(batch.hits.size())));}
    }
    if(!batch.hits.empty()) secondaryHits.push_back(std::move(batch));
}
struct IvanBlastCheck {
    BombClass* bomb;
    HouseClass* house;
    hex::Key targetId;
    CellStruct cell;
};
struct PendingIvanChain {
    int seat;
    CellStruct cell;
};
static std::vector<IvanBlastCheck> gIvanBlastChecks;
static std::vector<PendingIvanChain> gPendingIvanChains;
// Ares's BombExt vector only receives bombs planted via Ares's own wrapper
// (RVA 0x55AE0); its BombClass_GetCurrentFrame hook dereferences a missed lookup
// unconditionally, so raw Plant creates bombs that crash once BombVisible draws.
static bool aresIvanPlantVerified(const BYTE* module) {
    const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(module);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE) return false;
    const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS32*>(module+dos->e_lfanew);
    if(nt->Signature!=IMAGE_NT_SIGNATURE || nt->FileHeader.TimeDateStamp!=0x5fc37ef6 ||
       nt->OptionalHeader.SizeOfImage!=0xda000) return false;
    static const BYTE findSig[]={0x83,0xEC,0x08,0x53,0x8B,0x5C,0x24,0x10};
    static const BYTE plantSig[]={0x83,0xEC,0x08,0x56,0x57,0x8B,0x7C,0x24,0x18};
    return memcmp(module+0x57C70,findSig,sizeof(findSig))==0 &&
           memcmp(module+0x55AE0,plantSig,sizeof(plantSig))==0;
}
static void processIvanChains(hex::Frame) {
    if(gPendingIvanChains.empty()) return;
    auto pending=std::move(gPendingIvanChains);
    gPendingIvanChains.clear();
    auto* aresModule=reinterpret_cast<BYTE*>(GetModuleHandleW(L"Ares.dll"));
    const bool aresLoaded=aresModule!=nullptr;
    const bool aresVerified=aresLoaded && aresIvanPlantVerified(aresModule);
    using AresWeaponExtFindFn=void* (__thiscall*)(void*,void*);
    using AresPlantBombFn=void (__thiscall*)(void*,TechnoClass*,ObjectClass*);
    const AresWeaponExtFindFn findWeaponExt=aresVerified
        ? reinterpret_cast<AresWeaponExtFindFn>(aresModule+0x57C70) : nullptr;
    const AresPlantBombFn plantAresBomb=aresVerified
        ? reinterpret_cast<AresPlantBombFn>(aresModule+0x55AE0) : nullptr;
    WeaponTypeClass* ivanType=aresVerified ? WeaponTypeClass::Find("IvanBomber") : nullptr;
    void* weaponExt=(ivanType && findWeaponExt) ? findWeaponExt(aresModule+0xC1E04,ivanType) : nullptr;
    if(weaponExt && (!ivanType || *reinterpret_cast<void**>(weaponExt)!=ivanType)) weaponExt=nullptr;
    for(const auto& job:pending) {
        if(job.seat<0 || job.seat>=int(gHouses.size()) || !gDriver) continue;
        auto* house=gHouses[job.seat];
        if(!house || !alliedFor(house).has("HX_S_INF_05") || !inBounds(job.cell.X,job.cell.Y)) continue;
        TechnoClass* best=nullptr;
        int bestDist=0;
        for(auto* t:TechnoClass::Array) {
            if(!usable(t) || !t->GetTechnoType() || t->IsInAir() || t->AttachedBomb) continue;
            const auto kind=t->WhatAmI();
            if(kind!=AbstractType::Unit && kind!=AbstractType::Infantry && kind!=AbstractType::Building) continue;
            if(!opponents(house,t->Owner)) continue;
            const auto pos=t->GetMapCoords();
            const int dx=pos.X-job.cell.X,dy=pos.Y-job.cell.Y,d2=dx*dx+dy*dy;
            if(d2>36) continue;
            if(!best || d2<bestDist || (d2==bestDist && t->UniqueID<best->UniqueID)) {best=t;bestDist=d2;}
        }
        if(!best) continue;
        TechnoClass* source=nullptr;
        for(auto* t:TechnoClass::Array) {
            if(!usable(t) || t->Owner!=house || t->WhatAmI()!=AbstractType::Infantry || !t->GetTechnoType()) continue;
            if(std::string_view(t->GetTechnoType()->ID)!="IVAN") continue;
            if(!source || t->UniqueID<source->UniqueID) source=t;
        }
        if(!source) for(auto* t:TechnoClass::Array) {
            if(!usable(t) || t->Owner!=house || t->WhatAmI()!=AbstractType::Infantry) continue;
            if(!source || t->UniqueID<source->UniqueID) source=t;
        }
        if(!source) continue;
        const auto mode=hex::soviet::ivanChainPlantMode(aresLoaded,aresVerified && weaponExt!=nullptr,best->AttachedBomb!=nullptr);
        if(mode==hex::soviet::IvanChainPlant::Skip) {
            static int skipLogs=0;
            if(skipLogs<10) {++skipLogs;log("ivan chain skipped: no verified Ares bomb wrapper (weaponExt="+std::string(weaponExt?"ok":"null")+")");}
            continue;
        }
        if(mode==hex::soviet::IvanChainPlant::AresRegistered) plantAresBomb(weaponExt,source,best);
        else BombListClass::Instance.Plant(source,best);
        static int chainLogs=0;
        if(chainLogs<20 && best->AttachedBomb) {
            ++chainLogs;
            log("ivan chain seat="+std::to_string(job.seat)+" target="+std::to_string(best->UniqueID)+
                " mode="+(mode==hex::soviet::IvanChainPlant::AresRegistered?"ares":"native"));
        }
    }
}
static void sovietKill(TechnoClass* k,TechnoClass* v) {
    if(!k->GetTechnoType()) return;
    const auto& a=alliedFor(k->Owner);
    const std::string_view id=k->GetTechnoType()->ID;
    auto& m=gUnitMods[k->UniqueID].soviet;
    if(m.overload>gDriver->current().frame() && m.magneticSeat>=0 &&
       alliedSeats[m.magneticSeat].has("HX_USR_MAG_03")) m.overload+=75;
    if(id=="NAHAMM" && v->WhatAmI()==AbstractType::Unit && a.has("HX_S_DEF_10") &&
       (sovietBursts.empty() || !sovietBursts.back().hammer))
        hammerKills.push_back({seatOf(k->Owner),hex::Key(k->UniqueID),v->GetMapCoords()});
    if(id=="VOLKOV" && a.has("HX_USR_VOLK_03") && opponents(k->Owner,v->Owner))
        k->RearmTimer.Start(0);
    if(id=="NATEK" && a.has("HX_CN_BUNK_02") && v->WhatAmI()==AbstractType::Building) {
        const auto& hit=gUnitMods[v->UniqueID].soviet;
        if(hit.wallSeat==seatOf(k->Owner) && hit.wallHit==gDriver->current().frame())
            applyRadiation(v->GetMapCoords(),1,75);
    }
    if(id=="CNTR" && a.has("HX_CN_CENT_04") && v->WhatAmI()==AbstractType::Building)
        addStatus(k,seatOf(k->Owner),"slow",15000,150);
    if(a.has("HX_S_TES_03") && m.forks.count(v->UniqueID)) {
        k->RearmTimer.Start(0);m.forks.clear();
    }
    if((id=="DESO" || id=="DESOR") && a.has("HX_S_RAD_03") && !static_cast<InfantryClass*>(k)->IsDeployed()) {
        auto p=v->GetMapCoords();
        for(int dx=-1;dx<=1;++dx) for(int dy=-1;dy<=1;++dy) if(!dx || !dy) {
            CellStruct center{short(p.X+dx),short(p.Y+dy)};
            if(inBounds(center.X,center.Y) && MapClass::Instance.TryGetCellAt(center))
                applyRadiation(center,1,90);
        }
        sovietZone(seatOf(k->Owner),p,SovietZone::Rad,2,90,0,"RadSite",k->UniqueID);
    }
}
static void sovietLoss(TechnoClass* u,int h) {
    auto& m=gUnitMods[u->UniqueID].soviet;
    if(m.lost) return;
    m.lost=true;
    const auto& a=alliedSeats[h];
    const std::string_view id=u->GetTechnoType()->ID;
    const auto pos=u->GetMapCoords();
    if(!inBounds(pos.X,pos.Y)) return;
    if(id=="JTNK") {
        const auto* pilot=hex::soviet::jaguarPilot(a.has("HX_LC_JAG_01"),a.has("HX_LC_JAG_02"));
        if(pilot && InfantryTypeClass::Find(pilot)) pilotRescues.push_back({h,pos,u,u->UniqueID,pilot});
    }
    if(hex::soviet::magnetic(id) && a.has("HX_S_TES_08")) magneticPulse(h,pos,3,150);
    if(id=="TESLA" && a.has("HX_S_TES_07")) {
        cardFlash(pos,"PULSEFX2");
        for(auto* t:UnitClass::Array) if(usable(t) && opponents(u->Owner,t->Owner) && around(pos,t->GetMapCoords(),3))
            sovietEMP(t,45);
    }
    if(u->WhatAmI()==AbstractType::Unit && a.has("HX_S_IRON_05")) shieldArea(h,pos,true);
    if(id=="ZEP" && a.has("HX_S_KIR_02")) {
        auto* bomb=WeaponTypeClass::Find("BlimpBomb");
        if(bomb && bomb->Warhead) sovietZone(h,pos,SovietZone::Blast,3,3,bomb->Damage,bomb->Warhead->ID,u->UniqueID);
    }
    if(demoTruck(id)) {
        const bool jeep=id=="BGGY" && a.has("HX_LC_JEEP_02");
        if(jeep) sovietZone(h,pos,SovietZone::Fire,3,45,10,"VultureBombsWH",u->UniqueID);
        if(jeep || a.has("HX_S_BOMB_03")) {
            auto* bomb=WeaponTypeClass::Find(u->Veterancy.IsElite()?"DemobombE":"Demobomb");
            if(!bomb || !bomb->Warhead) return;
            if(a.has("HX_S_BOMB_03")) {
                const auto& p=gCatalog->at("HX_S_BOMB_03").base;
                const int main=a.has("HX_S_BOMB_02")?truckDamage(bomb->Damage):bomb->Damage;
                const int damage=int(std::int64_t(main)*p.v1/10000);
                const auto due=gDriver->current().frame()+std::max(1,p.v2);
                int left=2;
                for(auto offset:{CellStruct{-1,0},CellStruct{1,0},CellStruct{0,-1},CellStruct{0,1}}) {
                    const CellStruct xy{short(pos.X+offset.X),short(pos.Y+offset.Y)};
                    if(!inBounds(xy.X,xy.Y)) continue;
                    truckBombs.push_back({h,pos,xy,due,damage,bomb->Warhead->ID});
                    if(!--left) break;
                }
            } else for(int x:{-1,1})
                sovietZone(h,{short(pos.X+x),pos.Y},SovietZone::Fragments,2,3,bomb->Damage*2/5,bomb->Warhead->ID,u->UniqueID,15);
        }
    }
}
