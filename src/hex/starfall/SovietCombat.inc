// State is keyed by simulation IDs. The engine may free the source before a delayed blast.
struct SovietZone {
    int seat;
    CellStruct cell;
    hex::Frame next,end;
    enum Kind {Fire,SniperFire,Smoke,Rad,Nuwa,Fragments,Blast,Wave,SmallBomb,NavalEMP} kind;
    int radius,damage;
    hex::Id wh;
    hex::Key source;
    hex::Frame start;
};
static std::vector<SovietZone> sovietZones;
struct HammerKill {
    int seat;
    hex::Key source;
    CellStruct center;
};
static std::vector<HammerKill> hammerKills;
struct TruckBomb {
    int seat;
    CellStruct origin,target;
    hex::Frame due;
    int damage;
    hex::Id wh;
    bool launched=false;
};
static std::vector<TruckBomb> truckBombs;
struct MortarBounce {
    int seat,base;
    hex::Key source;
    WeaponTypeClass* gun;
    hex::soviet::MortarChain chain;
    CoordStruct point;
    int damage=0; // first impact already dealt native damage
};
static std::map<hex::Key,MortarBounce> mortarFlights;
static std::vector<MortarBounce> mortarLandings;
struct TruckBlast {
    unsigned frame;
    SecondaryBatch fringe;
};
static std::vector<TruckBlast> truckBlasts;
static bool demoTruck(std::string_view id) {return id=="DTRUCK" || id=="BGGY";}
static bool demoWarhead(std::string_view id) {return id=="DemobombWH" || id=="DemobombEWH";}
static int truckDamage(int damage) {
    return int(std::int64_t(damage)*gCatalog->at("HX_S_BOMB_02").base.v1/10000);
}
struct SovietDrop {
    int seat;
    hex::Id power;
    CellStruct cell;
    hex::Frame end;
    std::set<hex::Key> existing;
    int left;
};
static std::vector<SovietDrop> sovietDrops;
struct PilotRescue {int seat;CellStruct pos;const void* vehicle;hex::Key id;const char* pilot;};
struct VultureImpact {unsigned frame;int seat,first;};
static std::vector<VultureImpact> vultureImpacts;
static std::map<hex::Key,int> vultureClouds;
// The FoxBurnAPE warhead also emits VultureCloudSys. Track only systems added
// during the original SCHP detonation, excluding nested bullet explosions.
static void recordVultureSystems(const VultureImpact& impact) {
    if(impact.seat<0) return;
    for(int i=impact.first;i<ParticleSystemClass::Array.Count;++i) {
        auto* sys=ParticleSystemClass::Array.Items[i];
        if(sys && sys->Type && sys->OwnerHouse==gHouses[impact.seat] &&
           std::string_view(sys->Type->ID)=="VultureCloudSys") vultureClouds[sys->UniqueID]=impact.seat;
    }
}
static void startVultureImpact(BulletClass* b,unsigned frame) {
    int seat=-1;
    if(b->WH && b->Owner && b->Owner->Owner && b->Owner->GetTechnoType() &&
       hex::soviet::vultureBomb(b->Owner->GetTechnoType()->ID,b->WH->ID) &&
       alliedFor(b->Owner->Owner).has("HX_LC_HIJACK_02")) seat=seatOf(b->Owner->Owner);
    if(!vultureImpacts.empty()) recordVultureSystems(vultureImpacts.back());
    if(seat>=0 || !vultureImpacts.empty()) vultureImpacts.push_back({frame,seat,ParticleSystemClass::Array.Count});
}
static void finishVultureImpact(unsigned frame) {
    if(vultureImpacts.empty() || vultureImpacts.back().frame!=frame) return;
    recordVultureSystems(vultureImpacts.back());
    vultureImpacts.pop_back();
    if(!vultureImpacts.empty()) vultureImpacts.back().first=ParticleSystemClass::Array.Count;
}
static std::vector<PilotRescue> pilotRescues;
static void sovietZone(int,CellStruct,SovietZone::Kind,int,int,int,const char*,hex::Key,int delay=0);
struct YunBurst {int seat; CellStruct center; int radius,duration;};
static std::vector<YunBurst> yunBursts;
static void scudImpact(TechnoClass* rocket,CellStruct cell,bool intercepted,bool elite) {
    const auto& a=alliedFor(rocket->Owner);
    if(!a.has("HX_USR_SCUD_01") && !a.has("HX_USR_SCUD_02")) return;
    if(std::string_view(rocket->GetTechnoType()->ID)=="V3ROCKET") {
        auto& m=gUnitMods[rocket->UniqueID].soviet;
        if(m.detonated) return;
        m.detonated=true;
    }
    const auto& r=RulesClass::Instance->V3Rocket;
    auto* wh=elite?RulesClass::Instance->V3EliteWarhead:RulesClass::Instance->V3Warhead;
    if(!wh) return;
    const int damage=(elite?r.EliteDamage:r.Damage)/2;
    const int h=seatOf(rocket->Owner);
    if(intercepted && a.has("HX_USR_SCUD_01"))
        sovietZone(h,cell,SovietZone::Fragments,2,1,damage,wh->ID,rocket->UniqueID);
    if(a.has("HX_USR_SCUD_02")) for(int x:{-1,0,1})
        sovietZone(h,{short(cell.X+x),cell.Y},SovietZone::Fragments,1,1,damage,wh->ID,rocket->UniqueID);
}
// Only retire ERAD instances created by this card. The original irradiation
// support and DESOR own their animations independently.
static std::map<hex::Key,hex::Key> nuwaRings;
static void syncNuwaRings() {
    std::map<hex::Key,TechnoClass*> wanted;
    for(auto* u:UnitClass::Array)
        if(usable(u) && std::string_view(u->Type->ID)=="EMPR" && !u->Transporter &&
           alliedFor(u->Owner).has("HX_CN_NUWA_04")) wanted.emplace(u->UniqueID,u);
    if(wanted.empty() && nuwaRings.empty()) return;
    auto* type=AnimTypeClass::Find("ERAD");
    if(!type) return;
    std::map<hex::Key,hex::Key> live;
    std::vector<AnimClass*> expired;
    for(auto* anim:AnimClass::Array) {
        if(!anim || anim->Type!=type) continue;
        auto own=nuwaRings.find(anim->UniqueID);
        if(own==nuwaRings.end()) continue;
        auto it=wanted.find(own->second);
        if(it==wanted.end() || anim->OwnerObject!=it->second || anim->Owner!=it->second->Owner)
            expired.push_back(anim);
        else {
            live.emplace(*own);
            wanted.erase(it);
        }
    }
    for(auto* anim:expired) anim->UnInit();
    for(const auto& [id,u]:wanted) {
        auto* ring=GameCreate<AnimClass>(type,u->GetCenterCoords(),0,255);
        if(!ring) continue;
        ring->Owner=u->Owner;
        ring->SetOwnerObject(u);
        live.emplace(ring->UniqueID,id);
        if(traceEnabled) log("ERAD attached unit="+std::to_string(id)+" anim="+std::to_string(ring->UniqueID));
    }
    nuwaRings.swap(live);
}
static void clearSoviet() {
    mortarFlights.clear();
    mortarLandings.clear();
    sovietRounds.clear();
    sovietBursts.clear();
    fallout.clear();
    nuwaRings.clear();
    sovietZones.clear();
    hammerKills.clear();
    truckBlasts.clear();
    truckBombs.clear();
    hammerFragments.clear();
    sovietDrops.clear();
    pilotRescues.clear();
    vultureImpacts.clear(); vultureClouds.clear();
    yunBursts.clear();
}
static void sovietZone(int h,CellStruct pos,SovietZone::Kind kind,int radius,int frames,int damage,
                       const char* wh,hex::Key source,int delay) {
    if(h<0 || !inBounds(pos.X,pos.Y)) return;
    auto begin=gDriver->current().frame()+delay;
    sovietZones.push_back({h,pos,begin,begin+frames,kind,radius,damage,wh,source,begin});
}
static bool sovietEMP(TechnoClass* t,int duration) {
    if(!usable(t) || t->IsIronCurtained() || t->IsInAir() || duration<=0) return false;
    const auto& a=alliedFor(t->Owner);
    if(std::string_view(t->GetTechnoType()->ID)=="VOLKOV" && a.has("HX_USR_VOLK_03"))
        duration=hex::soviet::empTime(duration,0,gCatalog->at("HX_USR_VOLK_03").base.v3);
    if(std::string_view(t->GetTechnoType()->ID)=="CTNK" && a.has("HX_CN_QILIN_01")) return false;
    auto& m=gUnitMods[t->UniqueID].soviet;
    if(!t->Deactivated) t->Deactivate();
    if(!m.disabled) {m.disabled=true;m.forcedEMP=0;}
    if(!m.forcedEMP) cardFlash(t->GetMapCoords(),"EMP_FX01",duration);
    m.forcedEMP=std::max(m.forcedEMP,gDriver->current().frame()+duration);
    return true;
}
static bool sameTarget(TechnoClass* u,const char* partner,TechnoClass* target) {
    for(auto* t:InfantryClass::Array) if(usable(t) && t->Owner==u->Owner &&
        std::string_view(t->GetTechnoType()->ID)==partner && (!target || t->Target==target)) return true;
    return false;
}
static void magneticPulse(int seat,CellStruct pos,int radius,int duration) {
    if(auto* cell=MapClass::Instance.TryGetCellAt(pos))
        if(auto* fx=AnimTypeClass::Find("OVERCHRG")) GameCreate<AnimClass>(fx,cell->GetCoordsWithBridge());
    for(auto* t:TechnoClass::Array) if(usable(t) &&
        (t->Owner==gHouses[seat] || gHouses[seat]->IsAlliedWith(t->Owner)) &&
        hex::soviet::magnetic(t->GetTechnoType()->ID) && around(pos,t->GetMapCoords(),radius)) {
        addStatus(t,seat,"firepower",15000,duration);
        cardFlash(t->GetMapCoords(),"AE-F-X",20);
    }
}
static void shieldArea(int seat,CellStruct pos,bool death) {
    const auto& a=alliedSeats[seat];
    auto* owner=gHouses[seat];
    const bool wide=!death && a.has("HX_S_IRON_02");
    const bool infantry=!death && a.has("HX_S_IRON_03"), fast=!death && a.has("HX_S_IRON_04");
    const bool coordinated=a.has("HX_S_IRON_01");
    const int duration=death?45:hex::soviet::ironFrames(
        gDriver->current().queryPower(hex::House(seat),"IronCurtainSpecial").durationBP);
    if(death) cardFlash(pos,"IRONBLST",30);
    for(auto* t:TechnoClass::Array) {
        if(!usable(t) || t->IsInAir() || (t->Owner!=owner && !owner->IsAlliedWith(t->Owner))) continue;
        if(t->WhatAmI()==AbstractType::Infantry && (!infantry || t->Owner!=owner)) continue;
        if(t->WhatAmI()==AbstractType::Aircraft) continue;
        auto p=t->GetMapCoords();
        if(!hex::soviet::ironArea(p.X-pos.X,p.Y-pos.Y,wide)) continue;
        if(t->IronCurtainTimer.GetTimeLeft()<duration) t->IronCurtainTimer.Start(duration);
        if(!death && coordinated) {
            auto& until=gUnitMods[t->UniqueID].soviet.gravityShield;
            until=std::max(until,gDriver->current().frame()+duration);
        }
        if(fast) gUnitMods[t->UniqueID].soviet.ironSpeed=gDriver->current().frame()+duration;
    }
}
static void sovietPower(int h,std::string_view id,CellStruct pos,const std::set<hex::Key>& existing,
                        hex::Frame now,int price) {
    auto* owner=gHouses[h];
    const auto& a=alliedSeats[h];
    const int refund=hex::soviet::supportPrice(id)*(10000-price)/10000;
    // Disruptor price already went through the native affordability/commit hook.
    if(refund>0 && !(id=="DisruptorSpecial" && a.has("HX_USR_ANTI_01"))) owner->GiveMoney(refund);
    if(id=="IronCurtainSpecial" && (a.has("HX_S_IRON_01") || a.has("HX_S_IRON_02") ||
        a.has("HX_S_IRON_03") || a.has("HX_S_IRON_04"))) shieldArea(h,pos,false);
    if(id=="EMPulsSpecial" && a.has("HX_CN_EMP_02"))
        sovietZone(h,pos,SovietZone::NavalEMP,5,1,0,"",0,330);
    if(id=="EliteReservesSpecial" && (a.has("HX_S_ELITE_01") || a.has("HX_S_ELITE_02") || a.has("HX_S_ELITE_03"))) sovietHouses[h].reserves=now+1350+
        (a.has("HX_S_ELITE_01")?270:0)+(a.has("HX_S_ELITE_03")?675:0);
    if(id=="GearChangeSpecial" && a.has("HX_S_IND_10")) {
        owner->GiveMoney(3000);
        sovietHouses[h].maintenance=now+90;
    }
    if(id=="OverchargeSpecial" && (a.has("HX_USR_MAG_01") || a.has("HX_USR_MAG_03"))) {
        for(auto* t:TechnoClass::Array) if(usable(t) && (owner==t->Owner || owner->IsAlliedWith(t->Owner)) &&
            hex::soviet::magnetic(t->GetTechnoType()->ID) && around(pos,t->GetMapCoords(),5)) {
            auto& m=gUnitMods[t->UniqueID].soviet;
            m.nativeEnd=now+300;
            m.overload=now+300+(a.has("HX_USR_MAG_01")?75:0)+(a.has("HX_USR_MAG_03")?300:0);
            m.magneticSeat=h;
        }
    }
    int count=0;
    if(id=="TankDropSpecial" && (a.has("HX_USR_ABN_01") || a.has("HX_USR_ABN_02") ||
        a.has("HX_USR_ABN_03") || a.has("HX_USR_ABN_04"))) count=2;
    if(id=="TerrorDropSpecial" && a.has("HX_USR_SPIDER_01")) count=1;
    if(id=="MotorAmbushSpecial" && a.has("HX_LC_ARTY_01")) count=3;
    if((id=="RepairDroneSpecial" || id=="RepairDronesSpecial") && a.has("HX_S_MAINT_02"))
        count=id=="RepairDronesSpecial"?2:1;
    if(id=="InstantShelterSpecial" && a.has("HX_S_DEF_01")) count=1;
    if(id=="FlameTowerSpecial" && (a.has("HX_LC_FIRE_01") || a.has("HX_LC_FIRE_02"))) count=1;
    if(count) sovietDrops.push_back({h,hex::Id(id),pos,now+150,existing,count});
}
// Ares builds two identical 1+1 loads. Enlarge each manifest only once, before release.
static void sovietDeliver(SovietDrop& drop) {
    auto* owner=gHouses[drop.seat];
    const auto& a=alliedSeats[drop.seat];
    if(drop.power=="InstantShelterSpecial") {
        for(auto* b:owner->Buildings) {
            if(!operational(b) || drop.existing.count(b->UniqueID) || std::string_view(b->Type->ID)!="NABNKRR" ||
               !around(drop.cell,b->GetMapCoords(),2) || b->Occupants.Count<2) continue;
            // InitialPayload already supplies two E2. Use the original garrison command for both additions.
            int soldiers=0,flak=0;
            for(auto* rider:b->Occupants) if(rider && rider->Type) {
                soldiers+=std::string_view(rider->Type->ID)=="E2";
                flak+=std::string_view(rider->Type->ID)=="FLAKT";
            }
            if(soldiers==2 && !garrison(b,"E2")) return;
            if(!flak && !garrison(b,"FLAKT")) return;
            drop.left=0;
            return;
        }
        return;
    }
    if(drop.power=="MotorAmbushSpecial" || drop.power=="FlameTowerSpecial") {
        const bool tower=drop.power=="FlameTowerSpecial";
        for(auto* t:TechnoClass::Array) {
            if(!usable(t) || t->Owner!=owner || drop.existing.count(t->UniqueID) ||
                std::string_view(t->GetTechnoType()->ID)!=(tower?"NAFTUR":"MOTOR") ||
                !around(t->GetMapCoords(),drop.cell,5)) continue;
            drop.existing.insert(t->UniqueID);
            if(!tower) {
                if(a.has("HX_LC_ARTY_01")) {
                    if(t->Veterancy.IsRookie()) t->Veterancy.SetVeteran();
                    gUnitMods[t->UniqueID].soviet.cloakEnd=gDriver->current().frame()+300;
                }
            } else {
                if(a.has("HX_LC_FIRE_01")) sovietZone(drop.seat,t->GetMapCoords(),SovietZone::Fire,4,45,10,"VultureBombsWH",t->UniqueID);
                if(a.has("HX_LC_FIRE_02")) {
                    auto* type=BuildingTypeClass::Find("NAFTUR");
                    if(type) for(int dx:{1,-1,2,-2}) {
                        CellStruct dest{short(drop.cell.X+dx),drop.cell.Y};
                        auto* cell=MapClass::Instance.TryGetCellAt(dest);
                        if(!cell || cell->GetContent() || cell->GetBuilding() ||
                           !cell->IsClearToMove(SpeedType::Wheel,false,false,-1,MovementZone::Normal,-1,false)) continue;
                        auto* b=static_cast<BuildingClass*>(type->CreateObject(owner));
                        if(!b) break;
                        if(!b->Unlimbo(cell->GetCoordsWithBridge(),DirType::North)) {b->UnInit();continue;}
                        cardFlash(dest,"FIREBLST");
                        if(a.has("HX_LC_FIRE_01")) sovietZone(drop.seat,dest,SovietZone::Fire,4,45,10,"VultureBombsWH",b->UniqueID);
                        break;
                    }
                }
            }
            if(!--drop.left) return;
        }
        return;
    }
    for(auto* plane:AircraftClass::Array) {
        if(!plane || plane->Owner!=owner || !plane->IsAlive || !plane->Type ||
           drop.existing.count(plane->UniqueID) || !plane->Passengers.FirstPassenger) continue;
        const bool tanks=drop.power=="TankDropSpecial",spiders=drop.power=="TerrorDropSpecial";
        auto* first=plane->Passengers.FirstPassenger;
        const int base=plane->Passengers.NumPassengers;
        int hydra=0,killer=0,drones=0,left=base;
        for(auto* p=first;p && left-->0;p=static_cast<FootClass*>(p->NextObject)) {
            const std::string_view id=p->GetTechnoType()->ID;
            hydra+=id=="HCAN";killer+=id=="TNKKIL";drones+=id==(spiders?"DRON":"SDRN");
        }
        if(tanks ? (base!=2 || hydra!=1 || killer!=1) : (base!=(spiders?2:1) || drones!=base)) continue;
        auto& m=gUnitMods[plane->UniqueID].soviet;
        if(m.manifest) continue;
        m.manifest=true;
        auto add=[&](const char* id) {
            auto* type=UnitTypeClass::Find(id);
            if(!type) return;
            auto* rider=static_cast<FootClass*>(type->CreateObject(owner));
            if(!rider) return;
            rider->SetLocation(plane->GetCenterCoords());
            if(first->Transporter==plane) rider->Transporter=plane;
            plane->Passengers.AddPassenger(rider);
        };
        const bool rain=a.has("HX_USR_ABN_04"),reinforce=a.has("HX_USR_ABN_02");
        auto manifest=hex::soviet::tanks(reinforce,a.has("HX_USR_ABN_03"),rain);
        if(tanks) {
            const int n=drop.left;
            for(int i=2;i<manifest.hydra;++i) if(i%2==n-1) add("HCAN");
            for(int i=2;i<manifest.killer;++i) if(i%2==n-1) add("TNKKIL");
            if(manifest.tesla) add("TTNK");
        } else if(!spiders) add("SDRN");
        left=plane->Passengers.NumPassengers;
        if(plane->NumParadropsLeft==base) plane->NumParadropsLeft=char(left);
        if(tanks || spiders) for(auto* p=plane->Passengers.FirstPassenger;p && left-->0;p=static_cast<FootClass*>(p->NextObject)) {
            if(tanks && manifest.elite) p->Veterancy.SetElite();
            else if(p->Veterancy.IsRookie() && (spiders || a.has("HX_USR_ABN_01"))) p->Veterancy.SetVeteran();
            gUnitMods[p->UniqueID].soviet.drop=spiders?1:(reinforce?2:0)|(rain?4:0);
        }
        if(!--drop.left) return;
    }
}
static BulletVelocity fragmentArc(const CoordStruct& origin,const CoordStruct& point,double flight) {
    const double gravity=std::max(1,RulesClass::Instance->Gravity);
    return {(double(point.X)-origin.X)/flight,(double(point.Y)-origin.Y)/flight,
            (double(point.Z)-origin.Z)/flight+0.5*gravity*flight};
}
// Only a real detonation advances the chain. Destruction without impact just
// removes the flight in forgetProjectile. Never depend on a still-live firer.
static bool landMortar(BulletClass* b,const CoordStruct& pos) {
    if(mortarFlights.empty()) return false;
    auto node=mortarFlights.extract(b->UniqueID);
    if(node.empty()) return false;
    auto& hop=node.mapped();
    auto* t=findLive(hop.chain.ids[hop.chain.size-1]);
    auto* wh=hop.gun->Warhead;
    if(!wh || !mortarTarget(t) || !opponents(gHouses[hop.seat],t->Owner)) return true;
    const auto point=t->GetCenterCoords();
    if(!hex::soviet::mortarHit(hop.gun->ID,wh->ID,hop.base,pos.X-point.X,pos.Y-point.Y,int(wh->CellSpread*256))) return true;
    hop.damage=hop.chain.land(t->UniqueID,hop.base);
    if(hop.damage>0) {
        hop.point=point;
        mortarLandings.push_back(hop);
    }
    return true;
}
static void resolveMortarLandings() {
    if(mortarLandings.empty()) return;
    auto pending=std::move(mortarLandings);
    mortarLandings.clear();
    std::vector<TechnoClass*> pool;
    for(auto& hop:pending) {
        auto* owner=gHouses[hop.seat];
        auto* gun=hop.gun;
        auto* wh=gun->Warhead;
        if(!owner || !wh) continue;
        if(hop.damage>0) {
            auto* t=findLive(hop.chain.ids[hop.chain.size-1]);
            if(!mortarTarget(t) || !opponents(owner,t->Owner) ||
               MapClass::GetTotalDamage(10000,wh,t->GetTechnoType()->Armor,0)<=0) continue;
            auto* attacker=findLive(hop.source);
            if(attacker && attacker->Owner!=owner) attacker=nullptr;
            if(auto* fx=AnimTypeClass::Find("MORTEXP")) GameCreate<AnimClass>(fx,hop.point);
            t->ReceiveDamage(&hop.damage,0,wh,attacker,false,false,owner);
        }
        if(hop.chain.size>=5 || !gun->Projectile) continue;
        auto* dummy=WarheadTypeClass::Find("DummyWH");
        if(!dummy) continue;
        const auto center=CellClass::Coord2Cell(hop.point);
        pool.clear();
        for(auto* t:TechnoClass::Array) {
            if(!t || !t->IsOnMap || t->InLimbo) continue;
            const auto at=t->GetMapCoords();
            if(hop.chain.candidate(t->UniqueID,at.X-center.X,at.Y-center.Y) && mortarTarget(t) &&
               opponents(owner,t->Owner) && MapClass::GetTotalDamage(10000,wh,t->GetTechnoType()->Armor,0)>0)
                pool.push_back(t);
        }
        if(pool.empty()) continue;
        auto* pick=pool[ScenarioClass::Instance->Random.RandomRanged(0,int(pool.size())-1)];
        if(!hop.chain.launch(pick->UniqueID)) continue;
        // Native MortarProj/E supplies flight only. The real WH is applied once
        // above, so the projectile cannot splash buildings or restart burning.
        auto* shell=gun->Projectile->CreateBullet(pick,nullptr,0,dummy,gun->Speed,gun->Bright);
        if(!shell) continue;
        shell->SetWeaponType(gun);
        shell->Range=gun->Range;
        const auto dest=pick->GetCenterCoords();
        auto origin=hop.point;
        origin.Z+=64;
        const double distance=std::hypot(double(dest.X)-origin.X,double(dest.Y)-origin.Y);
        const double flight=std::max(6.0,2.0*std::sqrt(distance/std::max(1,RulesClass::Instance->Gravity)));
        const auto id=shell->UniqueID;
        mortarFlights.emplace(id,hop);
        if(!shell->MoveTo(origin,fragmentArc(origin,dest,flight))) {
            mortarFlights.erase(id);
            shell->UnInit();
        }
    }
}
// Only the animation flies. The synchronized timer owns the hit even if the projectile is intercepted.
static void resolveTruckBombs(hex::Frame now) {
    if(truckBombs.empty()) return;
    auto pending=std::move(truckBombs);
    truckBombs.clear();
    for(auto& bomb:pending) {
        auto* cell=MapClass::Instance.TryGetCellAt(bomb.target);
        if(!cell) continue;
        if(now<bomb.due) {
            if(!bomb.launched) {
                bomb.launched=true;
                auto* wreck=MapClass::Instance.TryGetCellAt(bomb.origin);
                auto* mortar=WeaponTypeClass::Find("QuadMortar");
                auto* dummy=WarheadTypeClass::Find("DummyWH");
                if(wreck && mortar && mortar->Projectile && dummy && RulesClass::Instance) {
                    auto origin=wreck->GetCoordsWithBridge();
                    origin.Z+=64;
                    if(auto* b=mortar->Projectile->CreateBullet(cell,nullptr,0,dummy,mortar->Speed,false)) {
                        b->SetWeaponType(mortar);
                        if(!b->MoveTo(origin,fragmentArc(origin,cell->GetCoordsWithBridge(),bomb.due-now)))
                            b->UnInit();
                    }
                }
            }
            truckBombs.push_back(std::move(bomb));
            continue;
        }
        if(auto* fx=AnimTypeClass::Find("MISSANIM")) GameCreate<AnimClass>(fx,cell->GetCoordsWithBridge());
        SecondaryBatch batch{bomb.seat,0,bomb.wh,{}};
        for(auto* t:TechnoClass::Array)
            if(usable(t) && !t->IsInAir() && opponents(gHouses[bomb.seat],t->Owner) &&
               around(bomb.target,t->GetMapCoords(),2))
                batch.hits.push_back({hex::Key(t->UniqueID),bomb.damage,false});
        if(!batch.hits.empty()) secondaryHits.push_back(std::move(batch));
    }
}
// Resolve outside the death callback, after the original hit has credited all its kills.
static void resolveHammerWaves() {
    if(hammerKills.empty()) return;
    std::vector<HammerKill> kills;
    kills.swap(hammerKills);
    auto* weapon=WeaponTypeClass::Find("HammerWeapon");
    auto* fragment=BulletTypeClass::Find("MortarProj");
    if(!weapon || !weapon->Warhead || !fragment || !ScenarioClass::Instance || !RulesClass::Instance) return;
    const auto& p=gCatalog->at("HX_S_DEF_10").base;
    const int radius=std::clamp(p.v1,0,511);
    const int damage=int(1LL*weapon->Damage*p.v3/10000);
    if(!radius || p.v2<=0 || damage<=0) return;
    std::vector<CellStruct> cells;
    for(const auto& kill:kills) {
        if(kill.seat<0 || kill.seat>=int(gHouses.size())) continue;
        auto* owner=gHouses[kill.seat];
        auto* wreck=MapClass::Instance.TryGetCellAt(kill.center);
        if(!wreck) continue;
        auto origin=wreck->GetCoordsWithBridge();
        origin.Z+=64;
        cells.clear();
        for(int y=-radius;y<=radius;++y) for(int x=-radius;x<=radius;++x) {
            if(x*x+y*y>radius*radius || (!x && !y)) continue;
            const int cx=kill.center.X+x,cy=kill.center.Y+y;
            if(inBounds(cx,cy)) cells.push_back({short(cx),short(cy)});
        }
        for(int i=0;i<p.v2 && !cells.empty();++i) {
            const int index=ScenarioClass::Instance->Random.RandomRanged(0,int(cells.size())-1);
            const auto xy=cells[index];
            cells[index]=cells.back();
            cells.pop_back();
            auto* cell=MapClass::Instance.TryGetCellAt(xy);
            if(!cell) continue;
            const auto point=cell->GetCoordsWithBridge();
            auto* source=findLive(kill.source);
            if(source && source->Owner!=owner) source=nullptr;
            // A visible high arc carries the actual HammerWH hit. Never damage the cell at launch.
            const double dx=double(point.X)-origin.X,dy=double(point.Y)-origin.Y;
            const double fraction=std::min(1.0,std::hypot(dx,dy)/(256.0*radius));
            const double flight=9.0+std::ceil(6.0*fraction);
            const auto velocity=fragmentArc(origin,point,flight);
            auto* b=fragment->CreateBullet(cell,source,damage,weapon->Warhead,weapon->Speed,weapon->Bright);
            if(!b) continue;
            b->SetWeaponType(weapon);
            const auto id=b->UniqueID;
            hammerFragments.insert(id);
            if(!b->MoveTo(origin,velocity)) {
                hammerFragments.erase(id);
                b->UnInit();
            }
        }
    }
}
static void sovietTick(hex::Frame now) {
    resolveMortarLandings();
    resolveHammerWaves();
    advanceSovietRounds();
    falloutTick(now);
    syncNuwaRings();
    if(!yunBursts.empty()) {
        auto bursts=std::move(yunBursts);yunBursts.clear();
        for(auto& b:bursts) {
            if(b.seat<0 || b.seat>=int(gHouses.size())) continue;
            auto* owner=gHouses[b.seat];if(!owner) continue;
            const auto& a=alliedSeats[b.seat];
            for(auto* t:TechnoClass::Array) {
                if(!usable(t) || !opponents(owner,t->Owner) || t->IsInAir() ||
                   !around(b.center,t->GetMapCoords(),b.radius) || !t->IsUnderEMP() || t->EMPLockRemaining<358 || t->EMPLockRemaining>360) continue;
                // Every enemy actually paralyzed by Yunru's ray shares the same
                // duration and the YUN_02 defense penalty, not only the primary target.
                if(b.duration>0 && t->EMPLockRemaining>unsigned(b.duration) && t->EMPLockRemaining<=360)
                    t->EMPLockRemaining=unsigned(b.duration);
                if(b.duration>360) sovietEMP(t,b.duration-1);
                if(a.has("HX_CN_YUN_02")) addStatus(t,b.seat,"vulnerable",11500,b.duration);
                if(a.has("HX_CN_YUN_04")) {
                    auto& sm=gUnitMods[t->UniqueID].soviet;
                    if(!sm.slowAfter) sm.slowAfter=now+b.duration;
                }
            }
        }
    }
    if(!pilotRescues.empty()) {
        auto pending=std::move(pilotRescues);
        pilotRescues.clear();
        for(const auto& p:pending)
            giftUnit(gHouses[p.seat],InfantryTypeClass::Find(p.pilot),p.pos,nullptr);
    }
    if(!vultureClouds.empty() && now%60==0) {
        std::map<hex::Key,int> live;
        for(auto* sys:ParticleSystemClass::Array) if(sys) {
            auto it=vultureClouds.find(sys->UniqueID);
            if(it!=vultureClouds.end()) live.insert(*it);
        }
        vultureClouds.swap(live);
    }
    for(auto& d:sovietDrops) if(d.end>now) sovietDeliver(d);
    std::erase_if(sovietDrops,[&](const auto& d){return d.end<=now || !d.left;});
    auto current=std::move(sovietZones);
    sovietZones.clear();
    for(auto& z:current) {
        if(now>=z.end) continue;
        if(now<z.next) {sovietZones.push_back(std::move(z));continue;}
        auto* owner=gHouses[z.seat];
        auto* cell=MapClass::Instance.TryGetCellAt(z.cell);
        if(!cell) continue;
        if(z.kind==SovietZone::NavalEMP) {
            // SW.Deferment=330. Extend only vessels actually hit by the original EMP.
            for(auto* t:UnitClass::Array) if(usable(t) && t->Type->Naval && opponents(owner,t->Owner) &&
                around(z.cell,t->GetMapCoords(),z.radius) && t->EMPLockRemaining>0 && t->EMPLockRemaining<=180)
                t->EMPLockRemaining+=90;
            continue;
        }
        auto* wh=WarheadTypeClass::Find(z.wh.c_str());
        if(!wh) continue;
        // SovietZone::Fire flames are drawn every render frame across the full radius
        // in PanelAdapter.inc, so center-only pulses are not emitted here.
        // SniperFire draws its full-length NAPALMF once at creation. Re-flashing
        // here would restart the native flame animation every damage tick.
        if(z.kind==SovietZone::Fragments || z.kind==SovietZone::SmallBomb || z.kind==SovietZone::Blast)
            cardFlash(z.cell,z.kind==SovietZone::Fragments?(z.wh=="V3WH"?"TWLT070B":z.wh=="V3EWH"?"TWLT100B":"MISSANIM"):"BLIMPEXP",22);
        const bool dotZone=z.kind==SovietZone::Fire || z.kind==SovietZone::SniperFire ||
            z.kind==SovietZone::Rad || z.kind==SovietZone::Nuwa;
        SecondaryBatch batch{z.seat,z.source,z.wh,{},dotZone};
        for(auto* t:TechnoClass::Array) {
            if(!usable(t) || t->IsInAir() || !opponents(owner,t->Owner) || !around(z.cell,t->GetMapCoords(),z.radius)) continue;
            if(z.kind==SovietZone::Smoke) {
                addStatus(t,z.seat,"firepower",8000,15);
                gUnitMods[t->UniqueID].noHeal=now+15;
            } else if(z.kind==SovietZone::Rad || z.kind==SovietZone::Nuwa) {
                auto* ground=MapClass::Instance.TryGetCellAt(t->GetMapCoords());
                if(!ground || ground->GetRadLevel()<=0 || t->WhatAmI()==AbstractType::Building) continue;
                if(z.kind==SovietZone::Nuwa) addStatus(t,z.seat,"slow",7500,16);
                else {
                    if(alliedSeats[z.seat].has("HX_S_RAD_02")) {
                        addStatus(t,z.seat,"vulnerable",11500,16);
                        gUnitMods[t->UniqueID].noHeal=now+16;
                    }
                    if(alliedSeats[z.seat].has("HX_S_RAD_01"))
                        batch.hits.push_back({t->UniqueID,std::max(1,ground->GetRadLevel()/5),false});
                }
            } else {
                if((z.kind==SovietZone::Fire || z.kind==SovietZone::SniperFire) &&
                   alliedSeats[z.seat].has("HX_LC_PHOS_01"))
                    gUnitMods[t->UniqueID].noHeal=now+15;
                batch.hits.push_back({t->UniqueID,z.damage,false});
            }
        }
        if(!batch.hits.empty()) secondaryHits.push_back(std::move(batch));
        z.next=now+(z.kind==SovietZone::Rad?16:15);
        // Keep the final fire interval visible without scheduling another hit.
        if(hex::runtime::keepZone(z.kind==SovietZone::Fire,now,z.next,z.end))
            sovietZones.push_back(std::move(z));
    }
}
static bool vultureOperational(TechnoClass* u) {
    return hex::soviet::vultureCanAct(usable(u),u->Deactivated || u->IsUnderEMP() || u->IsParalyzed() ||
        u->IsCrashing || u->IsSinking || u->WarpingOut || u->IsBeingWarpedOut() || frozen(u),u->Transporter!=nullptr);
}
static void releaseVultureBomb(hex::Key id,int seat) {
    auto* u=findLive(id);
    if(!u || u->Owner!=gHouses[seat] || std::string_view(u->GetTechnoType()->ID)!="SCHP" ||
       !alliedSeats[seat].has("HX_LC_HIJACK_02") ||
       !vultureOperational(u) || u->Ammo<=0) return;
    auto* mount=u->GetWeapon(1);
    auto* bw=mount?mount->WeaponType:nullptr;
    if(!bw || !bw->Projectile || !bw->Warhead || !hex::soviet::vultureBomb("SCHP",bw->Warhead->ID)) return;
    auto* cell=MapClass::Instance.TryGetCellAt(u->GetCoords());
    if(!cell) return;
    const auto pos=cell->GetCoordsWithBridge();
    auto* sb=bw->Projectile->CreateBullet(cell,u,bw->Damage,bw->Warhead,bw->Speed,bw->Bright);
    if(!sb) return;
    sb->SetWeaponType(bw);
    sb->SetLocation(pos);
    const int reload=u->GetTechnoType()->Reload;
    u->Ammo=0;
    u->ReloadTimer.Start(std::max(1,alliedSeats[seat].has("HX_LC_HIJACK_01")?reload*7/10:reload));
    for(auto snd:bw->Report)
        if(snd>=0 && snd<VocClass::Array.Count) {VocClass::PlayAt(snd,pos);break;}
    // Damage may destroy the firer. Never touch it after Detonate.
    sb->Detonate(pos);
    sb->UnInit();
}
static void sovietUnit(TechnoClass* u,int h,std::string_view id,hex::Stats& stats,UnitMods& state,hex::Frame now,
                       std::vector<std::pair<hex::Key,int>>& bombs) {
    auto& m=state.soviet;
    const auto& a=alliedSeats[h];
    if(id=="SCHP") {
        if(!a.has("HX_LC_HIJACK_02") || !vultureOperational(u)) m.moveGate={};
        else {
            const auto pos=u->GetCoords();
            const bool moving=hex::soviet::updateMoveGate(m.moveGate,pos.X,pos.Y,now);
            if(moving && u->Ammo>0) bombs.emplace_back(u->UniqueID,h);
        }
    }
    if(m.gravityShield && !u->IsIronCurtained()) m.gravityShield=0;
    if(id=="VOLKOV") {
        if(a.has("HX_USR_VOLK_03"))
            u->EMPLockRemaining=hex::soviet::empTime(u->EMPLockRemaining,m.previousEMP,gCatalog->at("HX_USR_VOLK_03").base.v3);
        m.previousEMP=u->EMPLockRemaining;
    }
    if(id=="MORALES") {
        if(a.has("HX_LC_MORA_03")) {
            const auto& p=gCatalog->at("HX_LC_MORA_03").base;
            m.magazine.sync(u->Ammo,std::clamp(p.v1,1,8));
            u->Ammo=m.magazine.rounds;
            if(u->Ammo>0) u->ReloadTimer.Stop();
            if(auto* strike=u->Airstrike) {
                if(!m.migNormal) {
                    m.migNormal=strike->AirstrikeRechargeTime;
                    m.migElite=strike->EliteAirstrikeRechargeTime;
                }
                const int rate=std::clamp(p.v2,1,8);
                strike->AirstrikeRechargeTime=(m.migNormal+rate-1)/rate;
                strike->EliteAirstrikeRechargeTime=(m.migElite+rate-1)/rate;
            }
        } else if(m.magazine.active) {
            if(u->Airstrike && m.migNormal) {
                u->Airstrike->AirstrikeRechargeTime=m.migNormal;
                u->Airstrike->EliteAirstrikeRechargeTime=m.migElite;
            }
            u->Ammo=std::min(1,u->Ammo);
            m.magazine={};m.migNormal=0;m.rifleShot=false;
        }
    }
    if(hex::soviet::apc(id)) {
        const bool open=a.has("HX_S_APC_03");
        if(open || m.open) {
            int left=u->Passengers.NumPassengers;
            for(auto* p=u->Passengers.FirstPassenger;p && left-->0;p=static_cast<FootClass*>(p->NextObject)) {
                if(p->Transporter!=u) continue;
                if(open) {
                    if(!p->InOpenToppedTransport) u->EnteredOpenTopped(p);
                    p->SetLocation(u->GetCenterCoords());
                } else if(p->InOpenToppedTransport && !u->GetTechnoType()->OpenTopped) {
                    u->ExitedOpenTopped(p);
                    LogicClass::Instance.RemoveObject(p);
                }
            }
        }
        m.open=open;
    }
    if(m.yunCap && now>=m.yunImpact) {
        if(u->EMPLockRemaining>unsigned(m.yunCap) && u->EMPLockRemaining<=360)
            u->EMPLockRemaining=m.yunCap;
        m.yunCap=0;
    }
    if(m.slowAfter && now>=m.slowAfter && !u->IsUnderEMP()) {
        addStatus(u,h,"slow",5000,150);m.slowAfter=0;
    }
    m.forks.clear();
    if(m.disabled && now>=m.forcedEMP) {
        if(u->Deactivated && !u->IsUnderEMP()) u->Reactivate();
        m.disabled=false;m.forcedEMP=0;
    }
    if(!usable(u)) return;
    if(m.raid && id=="WASTE") raidApproach(static_cast<AircraftClass*>(u),m);
    // The attacker is in limbo while attached. Sample the live victim instead.
    if(u->WhatAmI()==AbstractType::Unit) {
        auto* dog=static_cast<FootClass*>(u)->ParasiteEatingMe;
        if(dog && dog->IsAlive && dog->Owner && dog->GetTechnoType() &&
           std::string_view(dog->GetTechnoType()->ID)=="CHITZ" && opponents(dog->Owner,u->Owner)) {
            const auto& cards=alliedFor(dog->Owner);
            auto* parasite=dog->ParasiteImUsing;
            const int tick=parasite && parasite->Victim==u ? parasite->DamageDeliveryTimer.StartTime : -1;
            if(tick>=0 && (cards.has("HX_USR_DOG_01") || cards.has("HX_USR_DOG_02")) &&
               (tick!=m.parasiteTick || m.parasiteAttacker!=dog->UniqueID)) sovietEMP(u,15);
            m.parasiteAttacker=dog->UniqueID;m.parasiteTick=tick;
        } else {m.parasiteAttacker=0;m.parasiteTick=-1;}
    }
    if(m.drop && !u->HasParachute && !u->Transporter) {
        if(m.drop&1) m.cloakEnd=now+75;
        if(m.drop&2) addStatus(u,h,"vulnerable",8000,120);
        if(m.drop&4) m.hasteEnd=now+150;
        m.drop=0;
    }
    if(id=="ZEP" && a.has("HX_S_KIR_03") && u->Ammo>1) u->Ammo=1;
    if(id=="DRON" && a.has("HX_S_TER_03")) {
        auto pos=u->GetCenterCoords();
        if(!m.idle || pos.X!=m.previous.X || pos.Y!=m.previous.Y) {
            m.previous=pos;m.stationary=now;m.idle=true;
        }
        if(now-m.stationary>=30) m.cloakEnd=now+1;
    }
    if(u->WhatAmI()==AbstractType::Unit) {
        auto* drone=static_cast<FootClass*>(u)->ParasiteEatingMe;
        if(drone && drone->GetTechnoType() && std::string_view(drone->GetTechnoType()->ID)=="DRON" &&
           alliedFor(drone->Owner).has("HX_S_TER_03")) {
            if(!m.parasite) sovietEMP(u,30);
            m.parasite=true;
        } else m.parasite=false;
    }
    if(m.cloakEnd>now && !u->IsUnderEMP()) {
        if(!u->Cloakable) {u->Cloakable=true;m.cloak=true;}
        if(u->CloakState==CloakState::Uncloaked) {u->CloakDelayTimer.Start(0);u->Cloak(false);}
    }
    if(m.cloak && m.cloakEnd<=now) {u->Cloakable=false;m.cloak=false;u->Uncloak(false);}
    if(m.path && now>=m.pathEnd) {
        // NuclearPathWH: SpeedMultiplier=1.25, FirepowerMultiplier=1.25,
        // ArmorMultiplier=0.75. Preserve the drawback after the native 2700
        // frames expire instead of turning the permanent card into pure buff.
        stats.speedBP+=2500;stats.firepowerBP+=2500;
        state.arrows.fireUp=state.arrows.speedUp=state.arrows.armorDown=true;
    }
    if(m.hasteEnd>now) {state.haste+=30;state.arrows.fireUp=true;}
    if(m.ironSpeed>now && u->IsIronCurtained()) {stats.speedBP+=2500;state.arrows.speedUp=true;}
    if(m.overload>now && now>=m.nativeEnd) stats.firepowerBP+=5000;
    if(a.cards.empty()) return;
    if(m.overdrive.active(now)) {
        if(id=="TTNK") {state.haste+=50;stats.healthBP=stats.healthBP*3/4;}
        else if(hex::soviet::tesla(id)) {state.haste+=60;stats.firepowerBP+=2500;}
        state.arrows.fireUp=true;
    }
    if(id=="V3" && u->SpawnManager) {
        auto& rate=u->SpawnManager->RegenRate;
        if(!m.regenBase) m.regenBase=rate;
        rate=a.has("HX_USR_SCUD_01")?m.regenBase*4/5:m.regenBase;
    }
    if(id=="NAFURY" && a.has("HX_LC_MINE_01") && !m.mine && u->CloakDelayTimer.GetTimeLeft()>1) {
        u->CloakDelayTimer.Start(u->CloakDelayTimer.GetTimeLeft()/2);
        m.mine=true;
    }
    if(id=="EDRN" && a.has("HX_CN_DRAGON_01") && u->Target && u->CurrentMission==Mission::Guard &&
       (u->Target->AbstractFlags&AbstractFlags::Techno)!=AbstractFlags::None && static_cast<TechnoClass*>(u->Target)->IsUnderEMP()) {
        for(auto* t:TechnoClass::Array) {
            if(!usable(t) || !opponents(u->Owner,t->Owner) || t->IsUnderEMP() || !u->IsCloseEnough(t,0)) continue;
            auto e=u->GetFireError(t,0,false);
            if(e==FireError::OK || e==FireError::FACING || e==FireError::ROTATING) {u->SetTarget(t);break;}
        }
    }
    if(id=="TESLA" && a.has("HX_S_TES_05")) {
        auto* b=static_cast<BuildingClass*>(u);
        if(!b->IsUnderEMP() && (u->Owner->HasFullPower() || b->Overpowerers.Count>=1)) {
            b->HasPower=true;b->IsOverpowered=true;m.coilBoost=true;
        } else if(m.coilBoost) {
            b->HasPower=u->Owner->HasFullPower();b->IsOverpowered=false;m.coilBoost=false;
        }
    }
    if(id=="CTNK" && a.has("HX_CN_QILIN_01") && u->EMPLockRemaining) {
        u->EMPLockRemaining=0;
        if(u->Deactivated) u->Reactivate();
    }
    if(id=="VOLKOV") {
        if(a.has("HX_USR_VOLK_01")) {
            auto hp=UnitHealth::read(u);
            if(!m.repaired && hp.current*4<hp.maximum && sameTarget(u,"CHITZ",nullptr)) {
                m.repaired=true;m.pulses=5;m.repair=now+15;
            }
            if(m.pulses && now>=m.repair) {
                --m.pulses;m.repair+=15;
                if(sameTarget(u,"CHITZ",nullptr)) healBy(u,std::max(1,hp.maximum/20));
            }
        }
        if(a.has("HX_USR_VOLK_04") && now>=m.pulse) {
            if(m.pulse) magneticPulse(h,u->GetMapCoords(),5,600);
            m.pulse=now+300;
        }
    }
    if(id=="SDRN" && a.has("HX_S_MAINT_03") && !u->IsUnderEMP() && !u->Deactivated && now>=m.healPulse) {
        // MAMM's original AttachEffect: DRAKRING applies OrganicAnim itself.
        if(auto* type=AnimTypeClass::Find("DRAKRING")) {
            auto* ring=GameCreate<AnimClass>(type,u->GetCenterCoords());
            ring->Owner=u->Owner;
            ring->SetOwnerObject(u);
        }
        m.healPulse=now+72+600;
    }
    if(id=="SDRN" && a.has("HX_S_MAINT_02") && !u->IsUnderEMP() && !u->Deactivated && now>=m.pulse &&
       (!u->Target || (u->Target->AbstractFlags&AbstractFlags::Techno)==AbstractFlags::None ||
        !opponents(u->Owner,static_cast<TechnoClass*>(u->Target)->Owner))) {
        for(auto* b:BuildingClass::Array) if(operational(b) && (b->Owner==u->Owner || b->Owner->IsAlliedWith(u->Owner)) &&
            around(u->GetMapCoords(),b->GetMapCoords(),5) && b->Health<b->Type->Strength) {
            healBy(b,25);
            if(auto* type=AnimTypeClass::Find("REPBUL")) {
                if(auto* anim=GameCreate<AnimClass>(type,b->GetCenterCoords())) anim->Owner=u->Owner;
            }
            m.pulse=now+80;break;
        }
    }
    if(u->WhatAmI()==AbstractType::Building && sovietHouses[h].maintenance>now &&
        (id=="NAINDP" || id=="NAWEAP" || id=="NAWEAPB") && u->EMPLockRemaining>=90 && u->EMPLockRemaining<=95)
        u->EMPLockRemaining=24;
    if(a.has("HX_S_INF_20")) {
        auto commander=[](TechnoClass* t) {
            return t->WhatAmI()!=AbstractType::Building && (t->Veterancy.IsElite() || hex::runtime::hero(t->GetTechnoType()->ID));
        };
        if(commander(u)) stats.healthBP+=1500;
        if(u->WhatAmI()==AbstractType::Infantry) for(auto* t:TechnoClass::Array)
            if(usable(t) && t->Owner==u->Owner && commander(t) && around(u->GetMapCoords(),t->GetMapCoords(),6)) {
                state.haste+=20;stats.speedBP+=1500;state.arrows.speedUp=state.arrows.fireUp=true;break;
            }
    }
}
static bool flameWeapon(std::string_view w) {
    return w.find("Flamethrower")!=w.npos || w.starts_with("VultureBombs") || w.starts_with("BuratinoStrike");
}
static int sovietDamage(TechnoClass* from,TechnoClass* to,int amount,WarheadTypeClass* wh) {
    const auto& d=alliedFor(to->Owner);
    const std::string_view victim=to->GetTechnoType()->ID;
    if((victim=="DESO" || victim=="DESOR") && d.has("HX_S_RAD_04") &&
       static_cast<InfantryClass*>(to)->IsDeployed()) amount=std::max(1,amount/2);
    if(victim=="EMPR" && d.has("HX_CN_NUWA_03")) {
        auto* cell=MapClass::Instance.TryGetCellAt(to->GetMapCoords());
        if(cell && cell->GetRadLevel()>0) amount=std::max(1,amount*85/100);
    }
    if(auto it=gUnitMods.find(to->UniqueID);it!=gUnitMods.end() && it->second.soviet.path &&
       it->second.soviet.pathEnd<=gDriver->current().frame()) amount=std::max(1,amount*4/3);
    if(hex::soviet::tesla(victim) && d.has("HX_S_TES_04") &&
       gUnitMods[to->UniqueID].soviet.overdrive.active(gDriver->current().frame()))
        amount=int(std::min<std::int64_t>(INT_MAX,std::int64_t(amount)*3/2));
    if(!from || !from->Owner || !from->GetTechnoType()) return amount;
    const auto& a=alliedFor(from->Owner);
    const std::string_view id=from->GetTechnoType()->ID,warhead=wh?wh->ID:"";
    if(from->Owner==to->Owner || from->Owner->IsAlliedWith(to->Owner)) {
        if((id=="NAFURY" && a.has("HX_LC_MINE_01") && from!=to) ||
           (id=="EMPR" && a.has("HX_CN_NUWA_02")) ||
           (id=="MORALES" && a.has("HX_LC_MORA_01") && !warhead.starts_with("Flare")) ||
           (id=="IVAN" && from->Health<=0 && a.has("HX_S_INF_04")) ||
           ((id=="BGGY" || id=="DTRUCK") && from!=to && a.has("HX_S_BOMB_02"))) return 0;
        return amount;
    }
    int pct=100;
    if(warhead=="WallbusterWH" && a.has("HX_CN_BUNK_01")) pct+=10;
    if(warhead=="WallbusterWH" && a.has("HX_CN_BUNK_02") && categoryOf(to->GetTechnoType())==hex::Category::Defense) {
        pct+=50;
        auto& hit=gUnitMods[to->UniqueID].soviet;
        hit.wallSeat=seatOf(from->Owner);
        hit.wallHit=gDriver->current().frame();
    }
    if(id=="SCHP" && to->WhatAmI()==AbstractType::Infantry && a.has("HX_LC_HIJACK_01")) pct+=20;
    if(id=="WOLF" && to->IsInAir() && a.has("HX_USR_HYD_02")) pct+=20;
    if(id=="SENT" && to->IsInAir() && a.has("HX_CN_SENT_01")) pct+=20;
    if(id=="ZEP" && to->WhatAmI()==AbstractType::Building && a.has("HX_S_KIR_04")) pct+=35;
    if(id=="APOC" && !to->IsInAir() && a.has("HX_LC_CATA_04")) pct+=to->WhatAmI()==AbstractType::Infantry?50:25;
    if(id=="CHITZ" && a.has("HX_USR_DOG_02") && sameTarget(from,"VOLKOV",to)) pct+=50;
    if(id=="VOLKOV" && a.has("HX_USR_VOLK_04") && sameTarget(from,"CHITZ",to)) pct+=50;
    if(id=="DRON" && to->WhatAmI()==AbstractType::Unit && static_cast<FootClass*>(to)->ParasiteEatingMe==from &&
       a.has("HX_S_TER_02")) pct+=25;
    if(a.has("HX_LC_PHOS_01") && (warhead.starts_with("PyroWH") || warhead.starts_with("BorilloWH") || warhead.starts_with("TurretFireWH") || warhead=="VultureBombsWH" ||
       warhead=="BuratinoWH" || id=="NAFTUR" || id=="ARMA" || id=="ARMAW"))
        pct+=to->WhatAmI()==AbstractType::Infantry?30:to->WhatAmI()==AbstractType::Building?20:0;
    return int(std::clamp<std::int64_t>(std::int64_t(amount)*pct/100,1,INT_MAX));
}
