static bool epImpaired(TechnoClass* t) {
    return t->Deactivated || t->IsUnderEMP() || effectModsFor(t->UniqueID).speedBP<10000 ||
        ((t->AbstractFlags&AbstractFlags::Foot)!=AbstractFlags::None && static_cast<FootClass*>(t)->SpeedMultiplier<1.0);
}
static bool epNear(TechnoClass* u,const std::vector<hex::Key>& list,int radius) {
    for(auto key:list) {
        auto it=gUnitMods.find(key);
        if(it!=gUnitMods.end() && around(u->GetMapCoords(),it->second.epsilon.cell,radius)) return true;
    }
    return false;
}
// E24 gives Libra zero verses against both the storm and its damaging trailers.
// Trailers can outlive the main animation, so immunity must not depend on zones.
static bool epStormImmune(TechnoClass* target) {
    const bool isLibra=epModel(target)=="LIBRA";
    const bool hasCard=isLibra && target && target->Owner && alliedFor(target->Owner).has("HX_EP_LIBRA_05");
    if(!hasCard) return false;
    const auto it=gUnitMods.find(target->UniqueID);
    const bool cloneFlag=it!=gUnitMods.end() && it->second.epsilon.clone;
    bool activeCaster=false;
    if(cloneFlag) for(const auto& z:epsilonWorld.zones)
        if(z.kind==EpsilonWorld::Storm && z.excluded==target->UniqueID) {activeCaster=true;break;}
    return hex::epsilon::omegaStormImmuneTarget(isLibra,hasCard,cloneFlag,activeCaster);
}
static int epsilonDamage(TechnoClass* from,TechnoClass* to,int amount,WarheadTypeClass* warhead,HouseClass* damageOwner) {
    using namespace hex::epsilon;
    const auto now=gDriver->current().frame();
    auto& v=gUnitMods[to->UniqueID].epsilon;
    const int h=seatOf(to->Owner);
    const auto& def=alliedFor(to->Owner);
    const auto victim=epModel(to),id=epModel(from);
    const std::string_view wh=warhead?warhead->ID:"";
    const bool inf=to->WhatAmI()==AbstractType::Infantry,vehicle=to->WhatAmI()==AbstractType::Unit;
    const bool building=to->WhatAmI()==AbstractType::Building;
    if(wh=="GeneticGasWH" && epBeast(victim) && def.has("HX_E_GENE_03")) return 0;
    if(wh=="LibraLightWH" && epStormImmune(to)) return 0;
    if(inf && (wh=="VirusGas" || wh=="Gas")) {
        if(def.has("HX_ES_SERUM_01") || (epBeast(victim) && def.has("HX_E_GENE_10"))) {
            healBy(to,amount);return 0;
        }
        if(wh=="VirusGas" && def.has("HX_E_TOX_01") && (from?from->Owner:damageOwner)==to->Owner)
            amount=scale(amount,ep("HX_E_TOX_01").v1);
    }
    auto reduce=[&](int percent){amount=scale(amount,(100-percent)*100);};
    if(victim=="LIBRA" && v.stormEnd>now) {
        const int cut=ep("HX_EP_LIBRA_05").v4;
        reduce(cut>0?cut:80);
    }
    if(def.has("HX_EP_CTRL_01")) {
        const auto& p=ep("HX_EP_CTRL_01");
        if(to->MindControlledBy && controller(epModel(to->MindControlledBy))) reduce(p.v1);
        if(controller(victim) && to->CaptureManager) reduce(std::min(p.v3,p.v2*to->CaptureManager->NumControlNodes()));
    }
    if(victim=="LIBRC" && def.has("HX_EP_LIBRA_03") &&
       epNear(to,epsilonWorld.seats[h].libras,ep("HX_EP_LIBRA_03").v1)) reduce(ep("HX_EP_LIBRA_03").v2);
    if(victim=="UNDER" && v.field>now && def.has("HX_ES_MORA_01")) reduce(ep("HX_ES_MORA_01").v1);
    if(v.guard>now && def.has("HX_ES_TRIKE_03")) reduce(ep("HX_ES_TRIKE_03").v4);
    if((victim=="DISK" || victim=="BASIL" || victim=="RUINER") && def.has("HX_EH_ILK_04") &&
       epNear(to,epsilonWorld.seats[h].fleet,ep("HX_EH_ILK_04").v3)) reduce(ep("HX_EH_ILK_04").v4);
    if(v.vortex) amount=scale(amount,ep("HX_EP_MAG_03").v3);
    if(v.hidden && def.has("HX_E_STL_03")) amount=scale(amount,ep("HX_E_STL_03").v1);
    // HX_E_STL_01's damage reduction is geometric and friendly, not tied to m.hidden.
    for(const auto& q:epsilonWorld.quietEmitters) {
        if(q.h<0 || q.h>=int(gHouses.size()) || !around(to->GetMapCoords(),q.cell,q.radius)) continue;
        auto* fieldOwner=gHouses[q.h];
        if(to->Owner==fieldOwner || (to->Owner->IsAlliedWith(fieldOwner) && fieldOwner->IsAlliedWith(to->Owner))) {
            reduce(ep("HX_E_STL_01").v2);
            break;
        }
    }
    if(amount<=0) return 0;
    const int attacker=seatOf(from?from->Owner:damageOwner);
    if(attacker>=0 && wh.starts_with("GotterBomb") && alliedSeats[attacker].has("HX_EH_ILK_02") &&
       (h==attacker || gHouses[attacker]->IsAlliedWith(to->Owner))) return 0;
    v.lastDamage=now;v.lastWarhead=wh;v.cause=attacker;
    if(attacker<0 || !opponents(gHouses[attacker],to->Owner)) return amount;
    const auto& a=alliedSeats[attacker];
    auto& marks=v.marks[attacker];
    int bonus=0;
    if(wh=="GeneburstWH" && a.has("HX_EH_BLAST_01")) bonus+=ep("HX_EH_BLAST_01").v1;
    if(from && from->GetTechnoType()) {
        auto& source=gUnitMods[from->UniqueID].epsilon;
        const bool air=to->IsInAir();
        if(from->BunkerLinkedItem && from->BunkerLinkedItem->Owner==from->Owner &&
           (epModel(from->BunkerLinkedItem)=="NATBNK" || epModel(from->BunkerLinkedItem)=="NATBNKK") &&
           a.has("HX_E_BLD_01")) bonus+=ep("HX_E_BLD_01").v1;
        if(id=="HARP" && a.has("HX_E_INF_01") && source.garrison!=now+1 && (vehicle || air))
            bonus+=ep("HX_E_INF_01").v1;
        if((id=="YTNK" || id=="YAGGUN") && air && a.has("HX_E_DEF_01")) bonus+=ep("HX_E_DEF_01").v1;
        if(id=="DUNE" && a.has("HX_E_TOX_07")) {
            if(building) bonus+=ep("HX_E_TOX_07").v1;
            if(inf && source.shotBonus==now+1) bonus+=ep("HX_E_TOX_07").v3;
        }
        if(id=="BASIL" && building && a.has("HX_E_STL_10") && source.boost && source.target==to->UniqueID)
            bonus+=ep("HX_E_STL_10").v1;
        if((id=="MARA" || id=="MARAW") && a.has("HX_EP_RAID_02") && epImpaired(to)) bonus+=ep("HX_EP_RAID_02").v1;
        if(id=="SCAV" && vehicle && a.has("HX_ES_TYR_01")) bonus+=ep("HX_ES_TYR_01").v1;
        if(id=="TRIKE2" && vehicle && a.has("HX_ES_TRIKE_02")) bonus+=ep("HX_ES_TRIKE_02").v1;
        if(id=="SCRG" && building && a.has("HX_ES_HAVOC_03") && wh.starts_with("Scourge")) {
            bonus+=ep("HX_ES_HAVOC_03").v1;sovietEMP(to,330);
        }
        if(shadow(id) && building && a.has("HX_EH_MIRAGE_02")) bonus+=ep("HX_EH_MIRAGE_02").v3;
        if(id=="STALKER" && wh.starts_with("StalkerWH") && building && a.has("HX_EH_NIGHT_02"))
            bonus+=ep("HX_EH_NIGHT_02").v1;
        if(id=="LTNK" && a.has("HX_EP_TNK_04") && vehicle && epOrdinary(to)) {
            const auto& p=ep("HX_EP_TNK_04");
            if(epImpaired(to)) bonus+=p.v4;
            else if(now>=v.slowReady) {addStatus(to,attacker,"slow",p.v1,p.v2);v.slowReady=now+p.v3;}
        }
        if(marks.air>now && epGround(from)) bonus+=ep("HX_E_STL_07").v2;
        if(marks.dissolve>now && !shadow(id)) bonus+=ep("HX_EH_MIRAGE_02").v2;
        if(marks.oxidized>now && (id=="YTNK" || id=="YAGGUN")) bonus+=ep("HX_ES_OXI_01").v2;
        if(marks.ruin>now && from->WhatAmI()==AbstractType::Infantry) bonus+=ep("HX_EH_SUPP_01").v1;
        if(id=="KAOS" && source.larva && wh=="SpiderBombWH") amount=scale(amount,ep("HX_E_TOX_06").v3*100);
    }
    return std::max(1,scale(amount,10000+100*std::min(bonus,100)));
}

static void epsilonShot(TechnoClass* u,BulletClass* b,std::string_view id,std::string_view weapon,const AlliedSeat& a) {
    using namespace hex::epsilon;
    const auto now=gDriver->current().frame();
    auto& m=gUnitMods[u->UniqueID].epsilon;
    auto* target=b->Target;
    // The occupying weapon can be fired by the structure on the rider's
    // behalf. A passenger in an ordinary transport does not qualify.
    if(weapon.starts_with("UCLongbow") && target && !target->IsInAir() && a.has("HX_E_INF_01")) {
        m.garrison=now+1;
        b->Health=scale(b->Health,10000+100*ep("HX_E_INF_01").v2);
    }
    if(id=="DUNE" && a.has("HX_E_TOX_07") && now-m.lastFire>=ep("HX_E_TOX_07").v2)
        epsilonWorld.charged.insert(b->UniqueID);
    if(id=="BASIL" && a.has("HX_E_STL_10") && target && u->CurrentBurstIndex==0) {
        m.boost=m.target==target->UniqueID && now-m.lastFire<ep("HX_E_STL_10").v2;
        m.target=target->UniqueID;
    }
    if(id=="LTNK" && weapon.starts_with("ATGUN")) {
        if(m.ammo<0) m.ammo=u->Ammo;
        if(a.has("HX_EP_TNK_03") && m.ammo>=4) m.volley=true;
        int factor=100;
        if(a.has("HX_EP_TNK_02")) {
            const auto& p=ep("HX_EP_TNK_02");
            if(m.ammo==1 && now>=m.nextArmor) {factor+=p.v2;m.nextArmor=now+std::max(1,p.v3);}
            else factor+=p.v1;
        }
        if(m.volley) factor=factor*ep("HX_EP_TNK_03").v1/100;
        b->Health=scale(b->Health,100*factor);
    }
    if(trike(id)) {
        if(!u->CurrentBurstIndex) {
            m.attackAt=now;m.boost=m.rocket>now;m.rocket=0;
            m.extra=id=="TRIKE2" && m.barrage!=0;
            m.barrage=0;
        }
        if(m.boost) b->Health=scale(b->Health,10000+100*ep("HX_ES_TRIKE_01").v1);
        if(m.extra) b->Health=scale(b->Health,100*ep("HX_ES_TRIKE_03").v1);
        if(id=="TRIKE2" && u->CurrentBurstIndex<3 && a.has("HX_ES_TRIKE_02")) epsilonWorld.salvos[b->UniqueID]={seatOf(u->Owner),m.attackAt};
    }
    if(a.has("HX_E_STL_03")) {
        const auto& dome=ep("HX_E_STL_03");
        if(m.ambush.shot(target?target->UniqueID:0,m.cloak || epCloaked(u),now,dome.v3) && b->Health>0)
            b->Health=scale(b->Health,10000+dome.v2);
        m.cloak=false;
    }
    if(id=="BLIGHT" && !m.wing && m.full && target && !target->IsInAir() && a.has("HX_E_STL_08")) {
        m.full=false;
        const int h=seatOf(u->Owner);
        auto& times=epsilonWorld.seats[h].wings;
        const auto& p=ep("HX_E_STL_08");
        std::erase_if(times,[&](auto t){return now-t>=p.v2;});
        if(int(times.size())<p.v3) {
            times.push_back(now);epsilonWorld.flights.emplace_back(h,target->UniqueID);
        }
    }
    if(id=="KAOS" && weapon=="SpiderBomb") m.blast=true;
    if(id=="UNDER" && weapon=="Undermine") {
        m.field=now+180;
        if(a.has("HX_ES_MORA_03")) epsilonWorld.zones.push_back({EpsilonWorld::Suppression,seatOf(u->Owner),u->GetMapCoords(),m.field});
    }
    if(id=="KAOS") m.hide=0;
    m.lastFire=now;
}
static void epsilonFired(TechnoClass* u,std::string_view id,const AlliedSeat& a,EpsilonUnit& m) {
    const auto now=gDriver->current().frame();
    if(m.stillCloak || m.stillClock.active) {m.stillCloak=false;m.stillClock.reset();m.stillPosValid=false;}
    if(id=="KAOS") m.blast=true;
    if(id=="LTNK") {
        if(m.volley && u->Ammo>0) u->RearmTimer.Start(std::max(1,ep("HX_EP_TNK_03").v3/3));
        if(u->Ammo==0) {
            int time=m.volley?ep("HX_EP_TNK_03").v2:u->GetTechnoType()->EmptyReload;
            if(a.has("HX_EP_TNK_01")) time=hex::epsilon::scale(time,ep("HX_EP_TNK_01").v1);
            if(m.volley || a.has("HX_EP_TNK_01")) u->ReloadTimer.Start(std::max(1,time));
            m.volley=false;
        }
    }
    if(hex::epsilon::shadow(id) && a.has("HX_EH_MIRAGE_03")) {
        m.exposed=now+ep("HX_EH_MIRAGE_03").v1;
        u->Uncloak(false);u->CloakDelayTimer.Start(ep("HX_EH_MIRAGE_03").v1);
    }
    if(id=="BLIGHT" && m.wing && u->Ammo<=0) m.expire=now+45;
}

static std::map<hex::Key,hex::Frame> crossfireBullets;
static TechnoClass* crossfireFirer=nullptr;
struct CrossfireShotState {
    TechnoClass* u;
    CDTimerClass rearm,reload;
    int chargeDelay,burst,ammo,lastFire;
    AbstractClass *target,*lastTarget;
    ParticleSystemClass *railgun,*fireP,*sparkP;
    TechnoClass* prevFirer;
    explicit CrossfireShotState(TechnoClass* tower)
        : u(tower),chargeDelay(tower->ChargeTurretDelay),burst(tower->CurrentBurstIndex),
          ammo(tower->Ammo),lastFire(tower->LastFireBulletFrame),
          target(tower->Target),lastTarget(tower->LastTarget),
          railgun(tower->RailgunParticleSystem),fireP(tower->FireParticleSystem),
          sparkP(tower->SparkParticleSystem),prevFirer(crossfireFirer) {
        rearm=tower->RearmTimer;reload=tower->ReloadTimer;
        u->RailgunParticleSystem=nullptr;
        u->FireParticleSystem=nullptr;
        u->SparkParticleSystem=nullptr;
        crossfireFirer=u;
    }
    ~CrossfireShotState() {
        u->RailgunParticleSystem=railgun;
        u->FireParticleSystem=fireP;
        u->SparkParticleSystem=sparkP;
        u->RearmTimer=rearm;
        u->ReloadTimer=reload;
        u->ChargeTurretDelay=chargeDelay;
        u->CurrentBurstIndex=burst;
        u->Ammo=ammo;
        u->LastFireBulletFrame=lastFire;
        u->Target=target;
        u->LastTarget=lastTarget;
        crossfireFirer=prevFirer;
    }
};
static void epsilonImpact(BulletClass* b,const CoordStruct& point) {
    auto* u=b->Owner;
    if(!u || !u->Owner || !b->WH || erasedSource(u)) return;
    int h=seatOf(u->Owner);
    if(h<0 || gDriver->current().view(hex::House(h)).side!=2) return;
    auto* cell=MapClass::Instance.TryGetCellAt(point);
    if(!cell) return;
    const auto center=cell->MapCoords;
    const auto now=gDriver->current().frame();
    const auto& a=alliedSeats[h];
    const auto id=epModel(u);
    const std::string_view wh=b->WH->ID;
    auto& m=gUnitMods[u->UniqueID].epsilon;
    auto* target=b->Target && (b->Target->AbstractFlags&AbstractFlags::Techno)!=AbstractFlags::None?
        static_cast<TechnoClass*>(b->Target):nullptr;
    if(epsilonWorld.charged.erase(b->UniqueID)) m.shotBonus=now+1;
    if(hex::epsilon::adept(id) && wh=="PsiPulse") epWave(u,center,false);
    if(id=="PLAG" && wh=="PlagueWH") {
        if(a.has("HX_ES_BURA_02")) {
            auto& p=ep("HX_ES_BURA_02");
            for(auto* t:TechnoClass::Array) if(usable(t) && opponents(u->Owner,t->Owner) &&
                epGround(t) && around(center,t->GetMapCoords(),1)) addStatus(t,h,"slow",p.v1,p.v2);
        }
        if(a.has("HX_ES_BURA_03")) epsilonWorld.spawns.push_back({h,center,ep("HX_ES_BURA_03").v1,false,true});
    }
    if(id=="DBAT" && a.has("HX_ES_ARSO_02") && m.raid>=0 && epsilonWorld.seats[h].lastRaid!=m.raid) {
        epsilonWorld.seats[h].lastRaid=m.raid;
        const auto& p=ep("HX_ES_ARSO_02");
        for(auto* t:TechnoClass::Array) if(usable(t) && t->Owner==u->Owner && epCombat(t) &&
            around(center,t->GetMapCoords(),p.v1)) addStatus(t,h,"vulnerable",p.v2,p.v3);
    }
    if(!usable(target) || !opponents(u->Owner,target->Owner)) return;
    auto& victim=gUnitMods[target->UniqueID];
    auto& marks=victim.epsilon.marks[h];
    const auto kind=target->WhatAmI();
    const bool building=kind==AbstractType::Building;
    const bool vehicle=kind==AbstractType::Unit;
    if(id=="BLIGHT" && a.has("HX_E_STL_07") && (vehicle ||
        (building && static_cast<BuildingClass*>(target)->Type->IsBaseDefense)))
        marks.air=now+ep("HX_E_STL_07").v1;
    if((id=="COYO" || id=="COYOW") && wh=="OxidizerTargetWH" && target->IsInAir() && a.has("HX_ES_OXI_01"))
        marks.oxidized=now+ep("HX_ES_OXI_01").v1;
    if(hex::epsilon::shadow(id) && vehicle && a.has("HX_EH_MIRAGE_02")) marks.dissolve=now+ep("HX_EH_MIRAGE_02").v1;
    if(id=="RUINER" && wh=="RuinerRayWH" && kind==AbstractType::Infantry && a.has("HX_EH_SUPP_01") &&
       MapClass::GetTotalDamage(10000,b->WH,target->GetTechnoType()->Armor,0)!=0) marks.ruin=now+270;
    if(id=="GOTTER" && a.has("HX_EH_ILK_04")) {
        const auto& p=ep("HX_EH_ILK_04");addStatus(target,h,"vulnerable",p.v2,p.v1);
    }
    if(id=="TELE" && a.has("HX_EP_MAG_03")) {
        auto& zones=epsilonWorld.zones;
        std::erase_if(zones,[&](auto& z){return z.kind==EpsilonWorld::Vortex && z.h==h && z.excluded==target->UniqueID;});
        zones.push_back({EpsilonWorld::Vortex,h,center,now+ep("HX_EP_MAG_03").v4,target->UniqueID});
    }
    std::erase_if(crossfireBullets,[now](const auto& kv){return now-kv.second>600;});
    const bool crossfireBullet=crossfireBullets.erase(b->UniqueID)>0;
    if(hex::epsilon::tower(id) && a.has("HX_E_DEF_03") && !crossfireBullet && !crossfireFirer) {
        for(auto* other:u->Owner->Buildings) {
            if(other==u || !operational(other) || other->Deactivated || !other->IsPowerOnline() ||
               !hex::epsilon::tower(epModel(other)) || !target->IsClearlyVisibleTo(other->Owner)) continue;
            int slot=other->SelectWeapon(target);
            if(slot<0 || slot>=2) slot=0;
            if(!other->IsCloseEnough(target,slot)) continue;
            auto* mount=other->GetWeapon(slot);
            auto* gun=mount?mount->WeaponType:nullptr;
            if(!gun || !gun->Warhead || !gun->Projectile || (target->IsInAir()?!gun->Projectile->AA:!gun->Projectile->AG)) continue;
            const auto fireError=other->GetFireError(target,slot,false);
            if(fireError!=FireError::OK && fireError!=FireError::FACING &&
               fireError!=FireError::ROTATING && fireError!=FireError::REARM) continue;
            // Native Fire renders the tower's own railgun particle system, laser and muzzle
            // Anim and detonates its native bullet; the guard restores the tower's own fire
            // state while onLaunch scales and tags its bullets before they can detonate.
            {
                CrossfireShotState shotState(other);
                other->Fire(target,slot);
            }
            const auto origin=other->GetCenterCoords();
            for(auto snd:gun->Report) if(snd>=0 && snd<VocClass::Array.Count) {VocClass::PlayAt(snd,origin);break;}
            break;
        }
    }
    if(id=="TRIKE2" && vehicle) {
        auto shot=epsilonWorld.salvos.find(b->UniqueID);
        if(shot!=epsilonWorld.salvos.end() && shot->second.first==h && a.has("HX_ES_TRIKE_02")) {
            const auto& p=ep("HX_ES_TRIKE_02");
            auto& hits=epsilonWorld.hits[{u->UniqueID,shot->second.second}];
            if(!hits.second) hits.first=target->UniqueID;
            if(hits.first!=target->UniqueID) hits.second=-10;
            if(++hits.second==3) addStatus(target,h,"slow",p.v2,p.v3);
        }
    }
    if(id=="STALKER" && wh=="StalkerDrainWH") {
        if(a.has("HX_EH_NIGHT_01")) addStatus(target,h,"slow",ep("HX_EH_NIGHT_01").v1,70);
        if(a.has("HX_EH_NIGHT_03")) {
            auto& zones=epsilonWorld.zones;
            std::erase_if(zones,[&](auto& z){return z.kind==EpsilonWorld::Nightmare && z.h==h && z.cell==center;});
            zones.push_back({EpsilonWorld::Nightmare,h,center,now+ep("HX_EH_NIGHT_03").v2});
            cardFlash(center,"DRAINEXP");
        }
    }
    if(id=="STALKER" && building && wh.starts_with("StalkerWH") && a.has("HX_EH_NIGHT_02")) {
        const auto& p=ep("HX_EH_NIGHT_02");
        std::vector<InfantryClass*> candidates;
        for(auto* t:InfantryClass::Array) if(usable(t) && t->Owner==u->Owner && epOrdinary(t) &&
            around(u->GetMapCoords(),t->GetMapCoords(),p.v4) && now>=gUnitMods[t->UniqueID].epsilon.nextHeal)
            candidates.push_back(t);
        std::stable_sort(candidates.begin(),candidates.end(),[](auto* x,auto* y){
            const auto l=UnitHealth::read(x),r=UnitHealth::read(y);
            return std::int64_t(l.current)*r.maximum<std::int64_t(r.current)*l.maximum;
        });
        int n=0;
        for(auto* t:candidates) {
            epHeal(t,p.v2);gUnitMods[t->UniqueID].epsilon.nextHeal=now+p.v3;
            if(++n==3) break;
        }
    }
}

static void epsilonDeath(TechnoClass* v,TechnoClass* killer) {
    const int seat=seatOf(v->Owner);
    const auto& d=alliedFor(v->Owner);
    const auto now=gDriver->current().frame();
    const auto id=epModel(v);
    const auto cell=v->GetMapCoords();
    auto& state=gUnitMods[v->UniqueID].epsilon;
    if(hex::epsilon::adept(id) && d.has("HX_E_MIND_03")) epWave(v,cell,true);
    if(hex::epsilon::controller(id) && d.has("HX_EP_CTRL_04") && v->CaptureManager) {
        for(auto* node:v->CaptureManager->ControlNodes) if(node && usable(node->Unit) && node->OriginalOwner) {
            auto& m=gUnitMods[node->Unit->UniqueID].epsilon;
            m.release=node->OriginalOwner->ArrayIndex;m.recipient=seat;m.returnAt=now+ep("HX_EP_CTRL_04").v1;
            node->OriginalOwner=v->Owner;
        }
    }
    if(v->WhatAmI()==AbstractType::Unit && d.has("HX_EP_FIELD_01"))
        epsilonWorld.zones.push_back({EpsilonWorld::Magnetic,seat,cell,now+ep("HX_EP_FIELD_01").v1});
    if(id=="LIBRC" && d.has("HX_EP_LIBRA_04")) {
        const auto& p=ep("HX_EP_LIBRA_04");
        for(auto* t:InfantryClass::Array) if(usable(t) && t->Owner==v->Owner && epModel(t)=="LIBRA" &&
            !gUnitMods[t->UniqueID].epsilon.clone && around(cell,t->GetMapCoords(),p.v1)) {
            auto& cd=gUnitMods[t->UniqueID].epsilon.relay;
            if(cd<=now) {epRage(t,true);cd=now+p.v2;}
        }
    }
    // Only this Yuri's native nodes carry the pre-capture owner. Never revert
    // permanent captures or another controller's targets from the same house.
    if(seat>=0 && id=="YURIX" && v->CaptureManager && v->CaptureManager->NumControlNodes())
        v->CaptureManager->FreeAll();
    if(id=="KAOS" && !state.larva && d.has("HX_E_TOX_06") &&
       (state.blast || (state.lastWarhead=="SpiderBombWH" && state.lastDamage==now &&
                        (killer==v || (!killer && state.cause==seat)))))
        for(int i=0;i<ep("HX_E_TOX_06").v1;++i) epsilonWorld.spawns.push_back({seat,cell,ep("HX_E_TOX_06").v2,true});
    if(id=="SCAV" && d.has("HX_ES_TYR_03")) epsilonWorld.spawns.push_back({seat,cell,0});
    if((killer || (state.lastDamage==now && state.cause>=0 && opponents(gHouses[state.cause],v->Owner))) && (id=="YACXST" || id=="YATXCH" || id=="YAPPXT") && d.has("HX_ES_FAKE_01"))
        for(int i=0;i<ep("HX_ES_FAKE_01").v1;++i) epsilonWorld.spawns.push_back({seat,cell,0});
    const auto& wh=state.lastWarhead;
    const bool inf=v->WhatAmI()==AbstractType::Infantry;
    const int h=killer?seatOf(killer->Owner):state.lastDamage==now?state.cause:-1;
    if(h<0 || !opponents(gHouses[h],v->Owner)) return;
    const auto& a=alliedSeats[h];
    const auto k=epModel(killer);
    const auto source=killer?killer->UniqueID:0;
    if(inf && (wh=="GenomineWH" || (k=="ASSN" && wh=="AssasinWH")))
        epsilonWorld.mutations.push_back({h,cell,now+150,source,wh=="GenomineWH"});
    if(inf && epOrdinary(v) && a.has("HX_E_TOX_03") && ((k=="VIRUS" && wh=="VirusAttach") ||
       (k=="DUNE" && wh=="RazgarWH") || wh=="VirusWH" || wh=="VirusWHE"))
        epsilonWorld.spawns.push_back({h,cell,ep("HX_E_TOX_03").v1});
    if(!killer) return;
    if(k=="UNDER" && a.has("HX_ES_MORA_04")) epHeal(killer,ep("HX_ES_MORA_04").v2);
    if(k=="ASSN" && inf && a.has("HX_EH_LARIN_03") && wh=="HXAssnWH")
        epBlast(h,cell,source,"GeneburstWH",200);
    // HX_EH_COLOSSUS_04 converts killed infantry through native InfDeath=9 on the mounted weapon.
    if(epBeast(k) && wh!="GeneburstWH" && wh!="SpiderBombWH" && wh!="HXPsiDeath") {
        if(inf && a.has("HX_E_GENE_01")) epHeal(killer,ep("HX_E_GENE_01").v1);
        if(inf && a.has("HX_E_GENE_03")) epBlast(h,cell,source,"GeneburstWH",20);
        if(inf && a.has("HX_E_GENE_10")) epBlast(h,cell,source,"SpiderBombWH",25);
        if((inf || v->WhatAmI()==AbstractType::Unit) && a.has("HX_E_GENE_11")) epBlast(h,cell,source,"HXPsiDeath",30);
    }
}
