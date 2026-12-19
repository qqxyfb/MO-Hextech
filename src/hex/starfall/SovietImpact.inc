static void sovietImpact(BulletClass* b,const CoordStruct& pos) {
    auto* u=b->Owner;
    if(!u || !u->Owner || !u->GetTechnoType() || !b->WH || !b->WeaponType || erasedSource(u)) return;
    int h=seatOf(u->Owner);
    if(h<0) return;
    const auto& a=alliedSeats[h];
    const std::string_view id=u->GetTechnoType()->ID,w=b->WeaponType->ID;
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
    if(w=="NuclearPathWeapon" && a.has("HX_CN_EMP_01")) {
        for(auto* t:UnitClass::Array) if(usable(t) && t->Owner==u->Owner && !t->IsInAir() &&
            around(center,t->GetMapCoords(),2) && MapClass::GetTotalDamage(10000,b->WH,t->GetTechnoType()->Armor,0)>0) {
            auto& p=gUnitMods[t->UniqueID].soviet;
            p.path=true;p.pathEnd=gDriver->current().frame()+2700;
        }
    }
    if(m.path && a.has("HX_CN_NUKE_03") && b->Health>0)
        BulletClass::ApplyRadiationToCell(center,1,90);
    if(id=="TU16" && w=="Smokebombs" && a.has("HX_LC_SMOKE_01"))
        sovietZone(h,center,SovietZone::Smoke,5,180,0,"SmokebombsWH",u->UniqueID);
    if(w.starts_with("VultureBombs") && a.has("HX_LC_HIJACK_01") && !a.has("HX_LC_PHOS_01"))
        sovietZone(h,center,SovietZone::Fire,3,30,10,"VultureBombsWH",u->UniqueID,60);
    if((id=="MOTOR" && a.has("HX_LC_QUAD_01")) || (id=="BURA" && a.has("HX_LC_BURA_02")) ||
       (flameWeapon(w) && a.has("HX_LC_PHOS_01"))) {
        const int frames=id=="BURA" && a.has("HX_LC_BURA_02")?90:45;
        sovietZone(h,center,SovietZone::Fire,std::max(1,int(b->WH->CellSpread)),
            a.has("HX_LC_PHOS_01") && flameWeapon(w)?frames*3/2:frames,10,"VultureBombsWH",u->UniqueID);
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
    if(id=="YUNRU" && w=="YunruEMP" && target) {
        const bool quake=a.has("HX_CN_YUN_03");
        const int duration=(360+45*a.has("HX_CN_YUN_01"))/(quake?2:1);
        if(quake) {
            auto* wave=WeaponTypeClass::Find(u->Veterancy.IsElite()?"EarthBreakerE":"EarthBreaker");
            if(wave && wave->Warhead) {
                cardFlash(center,"YUNRING",30);
                sovietZone(h,center,SovietZone::Wave,int(wave->Warhead->CellSpread),3,
                    wave->Damage*(a.has("HX_CN_YUN_02")?115:100)/100,wave->Warhead->ID,u->UniqueID);
            }
        }
        if(quake || a.has("HX_CN_YUN_01") || a.has("HX_CN_YUN_02") || a.has("HX_CN_YUN_04")) {
            auto affect=[&](TechnoClass* t,int frames) {
                sovietEMP(t,frames);
                if(a.has("HX_CN_YUN_02")) addStatus(t,h,"vulnerable",11500,frames);
                if(a.has("HX_CN_YUN_04")) gUnitMods[t->UniqueID].soviet.slowAfter=gDriver->current().frame()+frames;
            };
            if(quake && target->EMPLockRemaining<unsigned(duration)) {
                auto& hit=gUnitMods[target->UniqueID].soviet;
                hit.yunCap=duration;hit.yunImpact=gDriver->current().frame()+1;
            }
            affect(target,duration);
            if(a.has("HX_CN_YUN_04")) for(auto* other:TechnoClass::Array)
                if(other!=target && usable(other) && opponents(u->Owner,other->Owner) && !other->IsInAir() &&
                   !around(center,other->GetMapCoords(),2) && u->IsCloseEnough(other,0)) {
                    affect(other,duration/2);cardFlash(other->GetMapCoords(),"MATRIX");break;
                }
        }
    }
    if(id=="CTNK" && target && w.starts_with("120mmTiger") && a.has("HX_CN_QILIN_03"))
        sovietEMP(target,hex::soviet::thirdHit(m.shots));
    if(!target || !b->WeaponType->IsElectricBolt || w.find("Fragment")!=w.npos) return;
    int forks=0,emp=0;
    if(hex::soviet::tesla(id)) {
        forks=int(a.has("HX_S_TES_01"))+a.has("HX_S_TES_02")+a.has("HX_S_TES_03");
        emp=a.has("HX_S_TES_03")?45:a.has("HX_S_TES_02")?15:0;
    }
    if(id=="TESLA" && a.has("HX_S_TES_06")) forks=2;
    if(id=="TTNK") {
        forks=int(a.has("HX_USR_TNK_02"))+a.has("HX_USR_TNK_03");
        if(a.has("HX_USR_TNK_02") && target->WhatAmI()==AbstractType::Unit) emp=15;
    }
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
        if(!forks--) break;
        if(auto* bolt=GameCreate<EBolt>()) bolt->Fire(pos,t->GetCenterCoords(),0);
        batch.hits.push_back({t->UniqueID,id=="TESLA"?b->Health/2:fragment->Damage,false});
        if(emp) sovietEMP(t,emp);
        if(a.has("HX_S_TES_03")) m.forks.insert(t->UniqueID);
    }
    if(!batch.hits.empty()) secondaryHits.push_back(std::move(batch));
}
static void sovietKill(TechnoClass* k,TechnoClass* v) {
    if(!k->GetTechnoType()) return;
    const auto& a=alliedFor(k->Owner);
    const std::string_view id=k->GetTechnoType()->ID;
    auto& m=gUnitMods[k->UniqueID].soviet;
    if(m.overload>gDriver->current().frame() && m.magneticSeat>=0 &&
       alliedSeats[m.magneticSeat].has("HX_USR_MAG_03")) m.overload+=60;
    if(id=="NATEK" && a.has("HX_CN_BUNK_02") && v->WhatAmI()==AbstractType::Building) {
        const auto& hit=gUnitMods[v->UniqueID].soviet;
        if(hit.wallSeat==seatOf(k->Owner) && hit.wallHit==gDriver->current().frame())
            BulletClass::ApplyRadiationToCell(v->GetMapCoords(),1,75);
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
                BulletClass::ApplyRadiationToCell(center,1,90);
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
    if(id=="JTNK" && a.has("HX_LC_JAG_01")) pilotRescues.push_back({h,pos});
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
    if(id=="BGGY" || id=="DTRUCK") {
        const bool jeep=id=="BGGY" && a.has("HX_LC_JEEP_02");
        if(jeep) sovietZone(h,pos,SovietZone::Fire,3,45,10,"VultureBombsWH",u->UniqueID);
        if(jeep || a.has("HX_S_BOMB_03")) {
            auto* bomb=WeaponTypeClass::Find(u->Veterancy.IsElite()?"DemobombE":"Demobomb");
            if(bomb && bomb->Warhead) for(int x:{-1,1})
                sovietZone(h,{short(pos.X+x),pos.Y},SovietZone::Fragments,2,3,bomb->Damage*2/5,bomb->Warhead->ID,u->UniqueID,15);
        }
    }
}
