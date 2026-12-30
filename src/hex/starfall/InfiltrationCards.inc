// 16 infiltration prismatic cards (per docs/11..15 & 16) and global iron-curtain
// particle non-stacking. Included after Epsilon.inc inside HexRuntime's anon ns.

static WarheadTypeClass* gInfIronResidueWH=nullptr;
static WarheadTypeClass* gInfSeitaadWH=nullptr;
static WarheadTypeClass* gInfArchFirstWH=nullptr;
static WarheadTypeClass* gInfHXPsiDeathWH=nullptr;
static WeaponTypeClass* gInfGrumbleRocket=nullptr;
static WeaponTypeClass* gInfPhantWeapon=nullptr;
static WeaponTypeClass* gInfWormWeapon=nullptr;
static WeaponTypeClass* gInfSeitaadWeapon=nullptr;
static WeaponTypeClass* gInfArchelonWeapon=nullptr;
static AnimTypeClass* gInfHuntHealB=nullptr;
static AnimTypeClass* gInfIronExpType=nullptr;

namespace {
struct InfPhantShot {
    hex::Key shooter=0, target=0;
    HouseClass* owner=nullptr;
    bool targetWasAir=false;
    int damage=50;
};
struct InfDropJob { int seat=-1; CellStruct cell{}; };
struct InfShock { int seat=-1; CellStruct cell{}; hex::Key source=0; int damage=80; };
struct InfMagZone { int seat=-1; CellStruct cell{}; hex::Frame end=0, nextVisual=0; std::vector<hex::Key> anims; };
struct WormShot { unsigned id, generation; bool finalBolt; };

std::map<unsigned,InfPhantShot> gInfPhantShots;
std::map<unsigned,WormShot> gInfWormBullets;
std::map<hex::Key,CoordStruct> gInfWormLandPos;
std::map<hex::Key,std::pair<hex::Key,hex::Frame>> gInfLionLastHit;
std::vector<InfDropJob> gInfPendingDrops;
std::vector<InfShock> gInfShocks;
std::vector<InfMagZone> gInfMagZones;
std::map<unsigned,int> gInfIronImpacts;
std::map<hex::Key,int> gInfIronExtraLeft;
hex::inf::IronResidueDedup gInfIronDedup;
std::vector<CoordStruct> gInfNanoPoints;
std::set<unsigned> gInfMagVisuals;
}

static hex::Frame infNow() { return gDriver?gDriver->current().frame():0; }
static int infParam(const char* id,int slot,int fallback) {
    if(!gCatalog || !gCatalog->all().count(id)) return fallback;
    const auto& p=gCatalog->at(id).base;
    const int v=slot==1?p.v1:slot==2?p.v2:slot==3?p.v3:slot==4?p.v4:slot==5?p.v5:p.v6;
    return v>0?v:fallback;
}
static bool infCardActive(const char* id) {
    return gCatalog && gCatalog->all().count(id) && !gCatalog->at(id).deferred;
}
static bool infHas(const TechnoClass* u,const char* card) {
    return u && u->Owner && infCardActive(card) && alliedFor(u->Owner).has(card);
}
static TechnoClass* infTargetTechno(AbstractClass* p) {
    return p && (p->AbstractFlags&AbstractFlags::Techno)!=AbstractFlags::None?static_cast<TechnoClass*>(p):nullptr;
}

// Velocity math identical to Starfall launchVelocity (without wall override).
static BulletVelocity infBulletVelocity(WeaponTypeClass* weapon,int speedValue,const CoordStruct& origin,CoordStruct destination) {
    const double dx=double(destination.X)-origin.X,dy=double(destination.Y)-origin.Y,dz=double(destination.Z)-origin.Z;
    const double speed=std::max(1,speedValue);
    BulletVelocity velocity{};
    const double length=std::sqrt(dx*dx+dy*dy+dz*dz);
    if(length>0) velocity={dx*speed/length,dy*speed/length,dz*speed/length};
    if(weapon->Projectile->Arcing) {
        const double horizontal=std::hypot(dx,dy);
        if(horizontal>0) {
            const double gravity=std::max(1,RulesClass::Instance->Gravity);
            const double flight=std::sqrt(horizontal/gravity)*(weapon->Lobber?2.0:1.0);
            velocity={dx/flight,dy/flight,dz/flight+0.5*gravity*flight};
        }
    }
    return velocity;
}

// Native projectile/warhead launch for derived card shots (same CreateBullet +
// MoveTo contract as SF_MultiShotLaunch). Never re-enters prepareShot.
static BulletClass* infFireBullet(TechnoClass* shooter,AbstractClass* target,WeaponTypeClass* gun,
                                  WarheadTypeClass* wh,int damage,const CoordStruct& origin,bool playFx,BulletClass* original=nullptr,int reach=0) {
    if(!shooter || !target || !gun || !gun->Projectile || !wh) return nullptr;
    auto* b=gun->Projectile->CreateBullet(target,shooter,std::max(0,damage),wh,gun->Speed,gun->Bright);
    if(!b) return nullptr;
    b->SetWeaponType(gun);
    b->WH=wh;
    b->DamageMultiplier=original?original->DamageMultiplier:256;
    b->Range=original?original->Range:(reach>0?reach:gun->Range);
    if(!b->MoveTo(origin,infBulletVelocity(gun,b->Speed,origin,target->GetCenterCoords()))) {
        b->UnInit();
        return nullptr;
    }
    if(playFx) {
        if(gun->Report.Count>0) {
            const int sound=gun->Report[0];
            if(sound>=0 && sound<VocClass::Array.Count) VocClass::PlayAt(sound,origin);
        }
        if(gun->Anim.Count>0 && gun->Anim[0]) {
            if(auto* fx=GameCreate<AnimClass>(gun->Anim[0],origin)) fx->Owner=shooter->Owner;
        }
    }
    return b;
}

static bool infValidEnemy(TechnoClass* shooter,TechnoClass* t) {
    return usable(t) && t->GetTechnoType() && t->GetTechnoType()->LegalTarget &&
        shooter && shooter->Owner && t->Owner && opponents(shooter->Owner,t->Owner);
}
static bool infWeaponCanHit(WeaponTypeClass* w,TechnoClass* t) {
    if(!w || !w->Projectile || !t || w->Damage<=0 || (w->Warhead && w->Warhead->Temporal)) return false;
    return t->IsInAir()?w->Projectile->AA:w->Projectile->AG;
}
static bool infInWeaponRange(TechnoClass* u,AbstractClass* t,WeaponTypeClass* w) {
    if(!u || !t || !w) return false;
    const int dist=u->DistanceFrom(t);
    return dist<=w->Range && dist>=w->MinimumRange;
}
static WeaponTypeClass* infSlotWeapon(TechnoClass* u,int slot) {
    if(!u || !u->GetTechnoType()) return nullptr;
    if(slot<0 || slot>=21 || slot>=u->GetTechnoType()->WeaponCount) return nullptr;
    // Resolve extended slots by their merged rules ID, never index YRpp's 18-element arrays.
    auto* ini=*reinterpret_cast<CCINIClass**>(0x887048u);
    if(!ini) return nullptr;
    const std::string key="Weapon"+std::to_string(slot+1);
    char name[128]{};
    ini->ReadString("TRACTOR",key.c_str(),"",name,sizeof(name));
    if(u->Veterancy.IsElite()) {
        char elite[128]{};
        ini->ReadString("TRACTOR",("Elite"+key).c_str(),"",elite,sizeof(elite));
        if(*elite) return WeaponTypeClass::Find(elite);
    }
    return *name?WeaponTypeClass::Find(name):nullptr;
}

static void infPrepareCards(std::set<hex::Id>& failed) {
    gInfIronResidueWH=WarheadTypeClass::Find("IronDragonResidue");
    gInfGrumbleRocket=WeaponTypeClass::Find("GrumbleRocket");
    gInfPhantWeapon=WeaponTypeClass::Find("PhantasmMissiles");
    gInfWormWeapon=WeaponTypeClass::Find("WormqueenBolt");
    gInfSeitaadWeapon=WeaponTypeClass::Find("SeitaadEMPCannon");
    gInfArchelonWeapon=WeaponTypeClass::Find("ArchelonAttack");
    gInfHuntHealB=AnimTypeClass::Find("HUNTHEALB");
    gInfIronExpType=AnimTypeClass::Find("IRONEXP");

    if(infCardActive("HX_F_V1P_15")) {
        const int extra=infParam("HX_F_V1P_15",1,30);
        int baseDur=300,baseCap=300;
        if(auto* srcIni=*reinterpret_cast<CCINIClass**>(0x887048u)) {
            char buf[64]{};
            srcIni->ReadString("SeitaadEMPWH","EMP.Duration","300",buf,sizeof(buf));
            baseDur=std::max(0,std::atoi(buf));
            srcIni->ReadString("SeitaadEMPWH","EMP.Cap","300",buf,sizeof(buf));
            baseCap=std::max(0,std::atoi(buf));
        }
        gInfSeitaadWH=cloneUnlockIni<WarheadTypeClass>("HXSeitaadEMPWH","SeitaadEMPWH",{
            {"EMP.Duration",std::to_string(baseDur+extra)},
            {"EMP.Cap",std::to_string(baseCap+extra)}});
        if(!gInfSeitaadWH || !gInfSeitaadWeapon) failed.insert("HX_F_V1P_15");
    }
    if(infCardActive("HX_F_V1P_16")) {
        const std::string radius=std::to_string(infParam("HX_F_V1P_16",2,5));
        gInfArchFirstWH=cloneUnlockIni<WarheadTypeClass>("HXArchFirstWH","ArchelonWH",{{"CellSpread",radius}});
        if(!gInfArchFirstWH || !gInfArchelonWeapon || !gInfHuntHealB) failed.insert("HX_F_V1P_16");
    }
    if(infCardActive("HX_E_T4_02")) {
        gInfHXPsiDeathWH=WarheadTypeClass::Find("HXPsiDeath");
        if(!gInfHXPsiDeathWH) {
            gInfHXPsiDeathWH=sovietDefinition<WarheadTypeClass>("HXPsiDeath",{
                {"Verses","105%,105%,95%,100%,100%,100%,50%,50%,50%,50%,50%"},{"CellSpread","2.5"},
                {"Rocker","yes"},{"AffectsAllies","no"},{"Ripple.Radius","90"},{"AnimList","RESRING2"},
                {"Wood","yes"},{"InfDeath","6"}});
        }
        if(!gInfHXPsiDeathWH || !AnimTypeClass::Find("RESRING2") || !AnimTypeClass::Find("MSHIFT") ||
           !AnimTypeClass::Find("TELEMAG") || !WarheadTypeClass::Find("MagnetShiftWH") || !gInfWormWeapon)
            failed.insert("HX_E_T4_02");
    }
    if(infCardActive("HX_E_T4_03") && !InfantryTypeClass::Find("YURI")) failed.insert("HX_E_T4_03");
    if(infCardActive("HX_S_T4_02") && !WeaponTypeClass::Find("ApocMissile")) failed.insert("HX_S_T4_02");
    if(infCardActive("HX_S_T4_01") && !gInfGrumbleRocket) failed.insert("HX_S_T4_01");
    if(infCardActive("HX_F_V1P_14") && !gInfPhantWeapon) failed.insert("HX_F_V1P_14");
}

static void infRemoveAnimation(hex::Key key) {
    AnimClass* victim=nullptr;
    for(auto* fx:AnimClass::Array) if(fx && fx->UniqueID==key) { victim=fx; break; }
    if(victim) victim->UnInit();
}
static void infResetTransient() {
    gInfPhantShots.clear();
    gInfWormBullets.clear();
    gInfWormLandPos.clear();
    gInfLionLastHit.clear();
    gInfPendingDrops.clear();
    gInfShocks.clear();
    for(const auto& z:gInfMagZones)
        for(auto key:z.anims) infRemoveAnimation(key);
    gInfMagZones.clear();
    gInfIronImpacts.clear();
    gInfIronExtraLeft.clear();
    gInfIronDedup.reset();
    gInfNanoPoints.clear();
}

static bool infIronResidueAllowed(TechnoClass* to) {
    if(!to || to->IsIronCurtained() || !gDriver) return false;
    return gInfIronDedup.allow(gDriver->current().frame(),to->UniqueID);
}

static void infRecordLionHit(TechnoClass* from,TechnoClass* to,WarheadTypeClass* wh) {
    if(!from || !to || !wh || !from->GetTechnoType() || !to->GetTechnoType()) return;
    if(std::string_view(from->GetTechnoType()->ID)!="LIONH" || !infHas(from,"HX_A_T4_02")) return;
    const std::string_view wid=wh->ID?wh->ID:"";
    if(wid!="LionheartWH" && wid!="LionheartEMPWH") return;
    if(to->WhatAmI()!=AbstractType::Unit || !opponents(from->Owner,to->Owner)) return;
    gInfLionLastHit[to->UniqueID]={from->UniqueID,infNow()};
}

static void infWormFireEffect(int seat,hex::Key source,const CellStruct& cell) {
    if(seat<0 || seat>=int(gHouses.size())) return;
    const auto duration=static_cast<long long>(std::max(1,infParam("HX_E_T4_02",1,10)))*hex::TicksPerSecond;
    InfMagZone z;
    z.seat=seat; z.cell=cell; z.end=infNow()+duration; z.nextVisual=infNow();
    gInfMagZones.push_back(std::move(z));
    gInfShocks.push_back({seat,cell,source,infParam("HX_E_T4_02",2,80)});
}

static void infWormBulletDone(unsigned bulletId,bool landed,const CoordStruct* coords) {
    auto it=gInfWormBullets.find(bulletId);
    if(it==gInfWormBullets.end()) return;
    const auto shot=it->second;
    gInfWormBullets.erase(it);
    auto* w=findLive(shot.id);
    if(!w || !infHas(w,"HX_E_T4_02")) return;
    auto& state=gUnitMods[shot.id].infil;
    auto& salvo=state.worm;
    if(state.seat!=seatOf(w->Owner) || shot.generation!=salvo.generation || !salvo.active) return;
    const bool finalHit=shot.finalBolt && landed && coords;
    if(finalHit) gInfWormLandPos[shot.id]=*coords;
    salvo.onBulletLeftFlight(finalHit);
    if(salvo.consumeIfDone(infNow(),45)) {
        auto pos=gInfWormLandPos.find(shot.id);
        if(pos!=gInfWormLandPos.end()) {
            infWormFireEffect(state.seat,shot.id,CellClass::Coord2Cell(pos->second));
            gInfWormLandPos.erase(pos);
        }
    }
}

static bool widRam(BulletClass* b) {
    return b && b->WeaponType && b->WeaponType->ID && std::string_view(b->WeaponType->ID)=="RamHackArena";
}

static void infOnSalamanderBeam(TechnoClass* from,TechnoClass* to,WarheadTypeClass* wh) {
    if(!from || !to || !wh || !wh->ID || std::string_view(wh->ID)!="SalamanderBeamWH") return;
    TechnoClass* carrier=nullptr;
    const std::string_view fid=from->GetTechnoType()?from->GetTechnoType()->ID:"";
    if(fid=="SALA_1" && from->Transporter && from->Transporter->GetTechnoType() &&
       std::string_view(from->Transporter->GetTechnoType()->ID)=="SALA") carrier=from->Transporter;
    else if(fid=="SALA") carrier=from;
    if(!carrier || !infHas(carrier,"HX_E_T4_04") || !carrier->Owner || !to->Owner ||
       !opponents(carrier->Owner,to->Owner)) return;
    const int seat=seatOf(carrier->Owner);
    if(seat<0) return;
    const int valueBP=10000+infParam("HX_E_T4_04",1,40)*100;
    const int frames=int(std::max(1,infParam("HX_E_T4_04",2,6)))*int(hex::TicksPerSecond);
    addStatus(to,seat,"vulnerable",valueBP,frames);
}

static int infRamDamageTaken(TechnoClass* to,int damage) {
    if(!to || damage<=0) return damage;
    auto it=gUnitMods.find(to->UniqueID);
    if(it==gUnitMods.end()) return damage;
    const auto& s=it->second.infil;
    const auto now=infNow();
    if(!s.deployment.protectedAt(now) || s.seat!=seatOf(to->Owner) ||
       !infHas(to,"HX_F_V1P_17")) return damage;
    const int cut=std::clamp(infParam("HX_F_V1P_17",1,50),0,90);
    return std::max(1,hex::inf::scalePercent(damage,100-cut));
}

static void infiltrationPrepareShot(TechnoClass* u,BulletClass* b,int slot) {
    (void)slot;
    if(!u || !b || !u->GetTechnoType() || !b->WeaponType || gState!=State::Active || !gDriver) return;
    auto* type=u->GetTechnoType();
    const std::string_view id=type->ID;
    const auto now=gDriver->current().frame();

    if(id=="AHVYBOT2" && infHas(u,"HX_A_T4_04")) {
        const int stages=type->WeaponStages>0?type->WeaponStages:4;
        if(u->CurrentGattlingStage>=stages-1)
            b->Health=hex::inf::scalePercent(b->Health,100+infParam("HX_A_T4_04",2,25));
    }
    if(id=="NAGRUM" && infHas(u,"HX_S_T4_01") && b->WeaponType==gInfGrumbleRocket && b->Health>0) {
        const int scaled=std::max(1,hex::inf::scalePercent(b->Health,infParam("HX_S_T4_01",1,25)));
        const int extra=std::clamp(infParam("HX_S_T4_01",2,5),1,12)-1;
        b->Health=scaled;
        AbstractClass* target=b->Target?b->Target:u->Target;
        if(target) {
            const CoordStruct origin=b->GetCoords();
            for(int i=0;i<extra;++i)
                infFireBullet(u,target,gInfGrumbleRocket,gInfGrumbleRocket->Warhead,scaled,origin,false,b);
        }
    }
    if(id=="WORMQ" && b->WeaponType==gInfWormWeapon && infHas(u,"HX_E_T4_02")) {
        auto& s=gUnitMods[u->UniqueID].infil.worm;
        if(s.onFire(now,gInfWormWeapon->Burst,45)) {
            if(s.fired==1) gInfWormLandPos.erase(u->UniqueID);
            gInfWormBullets[b->UniqueID]={unsigned(u->UniqueID),s.generation,s.fired==s.expected};
        }
    }
    if(id=="SEITAAD" && b->WeaponType==gInfSeitaadWeapon && gInfSeitaadWH && infHas(u,"HX_F_V1P_15"))
        b->WH=gInfSeitaadWH;
    if((id=="ARCH" || id=="ARCH2") && b->WeaponType==gInfArchelonWeapon && infHas(u,"HX_F_V1P_16")) {
        auto& cl=gUnitMods[u->UniqueID].infil.archCloak;
        if(cl.consume()) {
            b->Health=hex::inf::scalePercent(b->Health,100+infParam("HX_F_V1P_16",1,20));
            if(gInfArchFirstWH) b->WH=gInfArchFirstWH;
        }
    }
    if(id=="RAMW" && infHas(u,"HX_F_V1P_17") && widRam(b)) {
        gUnitMods[u->UniqueID].infil.deployment.discharge(now);
    }
    if(id=="PHNT" && b->WeaponType==gInfPhantWeapon && infHas(u,"HX_F_V1P_14")) {
        InfPhantShot ps;
        ps.shooter=u->UniqueID; ps.owner=u->Owner;
        if(b->Target) { ps.target=b->Target->UniqueID; ps.targetWasAir=b->Target->IsInAir(); }
        ps.damage=b->Health;
        gInfPhantShots[b->UniqueID]=ps;
    }
}

static void infiltrationOnImpact(BulletClass* b,const CoordStruct& point) {
    if(!b || gState!=State::Active || !gDriver) return;
    auto ph=gInfPhantShots.find(b->UniqueID);
    if(ph!=gInfPhantShots.end()) {
        const InfPhantShot info=ph->second;
        gInfPhantShots.erase(ph);
        auto* shooter=findLive(info.shooter);
        if(!shooter) shooter=b->Owner;
        if(infCardActive("HX_F_V1P_14") && shooter && info.owner && gInfPhantWeapon) {
            const int radiusCells=std::clamp(infParam("HX_F_V1P_14",3,5),1,15);
            const double maxD2=double(radiusCells*256)*(radiusCells*256);
            TechnoClass* best=nullptr;
            double bestD2=maxD2;
            for(auto* t:TechnoClass::Array) {
                if(!usable(t) || !t->Owner || !t->GetTechnoType() || !t->GetTechnoType()->LegalTarget) continue;
                if(!hex::inf::bounceTarget(t->WhatAmI()==AbstractType::Building,t->UniqueID==info.target) || !opponents(info.owner,t->Owner)) continue;
                if(gInfPhantWeapon->Projectile &&
                   !(t->IsInAir()?gInfPhantWeapon->Projectile->AA:gInfPhantWeapon->Projectile->AG)) continue;
                const CoordStruct tc=t->GetCenterCoords();
                const double dx=double(tc.X)-point.X,dy=double(tc.Y)-point.Y,d2=dx*dx+dy*dy;
                if(d2>maxD2+0.5) continue;
                if(!best || d2<bestD2-0.01 || (std::abs(d2-bestD2)<=0.01 && t->UniqueID<best->UniqueID)) {
                    best=t; bestD2=d2;
                }
            }
            if(best) {
                auto* primary=findLive(info.target);
                const bool cross=best->IsInAir()!=(primary?primary->IsInAir():info.targetWasAir);
                const int pct=hex::inf::bouncePercent(cross,infParam("HX_F_V1P_14",1,80),infParam("HX_F_V1P_14",2,150));
                infFireBullet(shooter,best,gInfPhantWeapon,gInfPhantWeapon->Warhead,
                    hex::inf::scalePercent(info.damage,pct),point,true);
            }
        }
    }
    if(gInfWormBullets.count(b->UniqueID)) {
        const CoordStruct p=point;
        infWormBulletDone(b->UniqueID,true,&p);
    }

}

static void infiltrationForgetProjectile(unsigned id) {
    gInfPhantShots.erase(id);
    if(gInfWormBullets.count(id)) infWormBulletDone(id,false,nullptr);
}

static bool infUnitInMagField(TechnoClass* unit,TechnoTypeClass* type) {
    if(gInfMagZones.empty() || !unit || !type || !usable(unit) || unit->WhatAmI()==AbstractType::Building || unit->IsInAir()) return false;
    if(!unit->Owner || alliedFor(unit->Owner).has("HX_EP_FIELD_01")) return false;
    for(const auto& z:gInfMagZones) {
        if(z.seat<0 || z.seat>=int(gHouses.size()) || !gHouses[z.seat]) continue;
        const bool kind=unit->WhatAmI()==AbstractType::Unit || unit->WhatAmI()==AbstractType::Infantry;
        if(!kind || !around(unit->GetMapCoords(),z.cell,4)) continue;
        if(!opponents(gHouses[z.seat],unit->Owner)) continue;
        return true;
    }
    return false;
}

static void infiltrationModifyStats(TechnoClass* unit,TechnoTypeClass* type,hex::Stats& stats) {
    if(infUnitInMagField(unit,type)) stats.speedBP=hex::epsilon::scale(stats.speedBP,3000);
}

static void infSpawnParachuteJobs() {
    if(gInfPendingDrops.empty()) return;
    auto jobs=std::move(gInfPendingDrops);
    gInfPendingDrops.clear();
    auto* type=InfantryTypeClass::Find("YURI");
    if(!type) return;
    for(const auto& job:jobs) {
        if(job.seat<0 || job.seat>=int(gHouses.size()) || !gHouses[job.seat]) continue;
        auto* ground=MapClass::Instance.TryGetCellAt(job.cell);
        if(!ground) continue;
        auto* u=static_cast<TechnoClass*>(type->CreateObject(gHouses[job.seat]));
        if(!u) continue;
        CoordStruct point=ground->GetCoordsWithBridge();
        point.Z+=512;
        if(u->SpawnParachuted(point)) continue;
        u->UnInit();
        bool placed=false;
        for(int radius=1;radius<=6 && !placed;++radius) {
            for(int dy=-radius;dy<=radius && !placed;++dy)
                for(int dx=-radius;dx<=radius && !placed;++dx) {
                    if(std::abs(dx)!=radius && std::abs(dy)!=radius) continue;
                    const CellStruct xy{static_cast<short>(job.cell.X+dx),static_cast<short>(job.cell.Y+dy)};
                    if(!freeCell(xy,type->SpeedType,type->MovementZone)) continue;
                    auto* c=static_cast<TechnoClass*>(type->CreateObject(gHouses[job.seat]));
                    if(!c) continue;
                    auto* cellObj=MapClass::Instance.TryGetCellAt(xy);
                    if(cellObj && c->Unlimbo(cellObj->GetCoordsWithBridge(),DirType::North)) {
                        c->QueueMission(Mission::Guard,false);
                        placed=true;
                    } else c->UnInit();
                }
        }
    }
}

static void infiltrationGlobalTick(hex::Frame now) {
    if(!gInfShocks.empty()) {
        auto shocks=std::move(gInfShocks);
        gInfShocks.clear();
        if(gInfHXPsiDeathWH)
            for(const auto& s:shocks) {
                if(s.seat<0 || s.seat>=int(gHouses.size()) || !gHouses[s.seat]) continue;
                auto* ground=MapClass::Instance.TryGetCellAt(s.cell);
                if(!ground) continue;
                const auto at=ground->GetCoordsWithBridge();
                auto* source=findLive(s.source);
                MapClass::DamageArea(at,s.damage,source,gInfHXPsiDeathWH,false,gHouses[s.seat]);
                if(auto* animType=MapClass::SelectDamageAnimation(s.damage,gInfHXPsiDeathWH,ground->LandType,at))
                    GameCreate<AnimClass>(animType,at);
            }
    }
    std::vector<hex::Key> killAnims;
    for(auto it=gInfMagZones.begin();it!=gInfMagZones.end();) {
        if(now>=it->end) {
            for(auto key:it->anims) killAnims.push_back(key);
            it=gInfMagZones.erase(it);
            continue;
        }
        if(now>=it->nextVisual) {
            if(auto* ground=MapClass::Instance.TryGetCellAt(it->cell))
                if(auto* fxType=AnimTypeClass::Find("MSHIFT"))
                    if(auto* fx=GameCreate<AnimClass>(fxType,ground->GetCoordsWithBridge())) {
                        fx->Owner=gHouses[it->seat];
                        it->anims.push_back(fx->UniqueID);
                    }
            it->nextVisual=now+30;
        }
        ++it;
    }
    for(auto key:killAnims) infRemoveAnimation(key);

    gInfNanoPoints.clear();
    std::vector<hex::Key> doneIronKeys;
    const auto* ironType=gInfIronExpType?gInfIronExpType:AnimTypeClass::Find("IRONEXP");
    std::set<hex::Key> liveTrackedIron;
    const bool nano=gInfHuntHealB && std::any_of(gHouses.begin(),gHouses.end(),
        [](HouseClass* owner){return alliedFor(owner).has("HX_F_V1P_16");});
    gInfMagVisuals.clear();
    if(nano || !gInfIronExtraLeft.empty() || !gInfMagZones.empty()) for(auto* fx:AnimClass::Array) {
        if(!fx || !fx->Type) continue;
        if(!gInfMagZones.empty() && std::string_view(fx->Type->ID)=="TELEMAG")
            gInfMagVisuals.insert(fx->UniqueID);
        if(nano && fx->Type==gInfHuntHealB) gInfNanoPoints.push_back(fx->GetCoords());
        if(ironType && fx->Type==ironType) {
            auto it=gInfIronExtraLeft.find(fx->UniqueID);
            if(it!=gInfIronExtraLeft.end()) {
                liveTrackedIron.insert(fx->UniqueID);
                const int end=fx->Type->End>0?fx->Type->End:120;
                fx->Animation.Value=hex::inf::ironCloudRewindValue(fx->Animation.Value,end,it->second);
                if(it->second<=0) doneIronKeys.push_back(fx->UniqueID);
            }
        }
    }
    for(auto key:doneIronKeys) gInfIronExtraLeft.erase(key);
    for(auto it=gInfIronExtraLeft.begin();it!=gInfIronExtraLeft.end();)
        it=liveTrackedIron.count(it->first)?std::next(it):gInfIronExtraLeft.erase(it);
    for(auto it=gInfLionLastHit.begin();it!=gInfLionLastHit.end();)
        it=now-it->second.second>30?gInfLionLastHit.erase(it):std::next(it);
    infSpawnParachuteJobs();
}

static bool infNearNano(const CoordStruct& pos) {
    const double r=2.2*256.0, r2=r*r;
    for(const auto& p:gInfNanoPoints) {
        const double dx=double(pos.X)-p.X,dy=double(pos.Y)-p.Y;
        if(dx*dx+dy*dy<=r2) return true;
    }
    return false;
}

// Per-unit state machine & derived shots (runs once per unit per frame).
static void infiltrationUnitTick(TechnoClass* unit,int seat,TechnoTypeClass* type,UnitMods& mods,hex::Frame now) {
    const std::string_view id=type?type->ID:"";
    if(id.empty() || !unit || !unit->Owner) return;
    auto& s=mods.infil;
    if(s.seat!=seat) {
        if(s.seat!=-1) {
            s={};
            gInfWormLandPos.erase(unit->UniqueID);
        }
        s.seat=seat;
    }

    // Magnetic field TELEMAG tracking visual (cleaned when out of field).
    const bool magnetic=infUnitInMagField(unit,type);
    auto& fxId=s.magnetFx;
    if(magnetic) {
        if(!fxId || !gInfMagVisuals.count(fxId)) {
            fxId=0;
            if(auto* t=AnimTypeClass::Find("TELEMAG"))
                if(auto* fx=GameCreate<AnimClass>(t,unit->GetCenterCoords(),0,255)) {
                    fx->Owner=unit->Owner; fx->SetOwnerObject(unit); fxId=fx->UniqueID;
                }
        }
    } else if(fxId) {
        infRemoveAnimation(fxId);
        fxId=0;
    }

    // 1. CHRP timed HP shield per vehicle capture.
    if(id=="CHRP" && infHas(unit,"HX_A_T4_03")) {
        const int maxLayers=infParam("HX_A_T4_03",3,5);
        const auto dur=static_cast<long long>(infParam("HX_A_T4_03",2,60))*hex::TicksPerSecond;
        s.capShield.expire(now);
        std::vector<unsigned> curIds;
        auto* foot=unit->Passengers.FirstPassenger;
        for(int i=0;foot && i<32;++i,foot=static_cast<FootClass*>(foot->NextObject)) {
            curIds.push_back(foot->UniqueID);
            if(hex::inf::newCapture(s.passengersKnown,s.prevPassengerIds,foot->UniqueID) &&
               foot->WhatAmI()==AbstractType::Unit) {
                const int maxHp=UnitHealth::read(unit).maximum;
                const int hp=std::max(1,maxHp*infParam("HX_A_T4_03",1,10)/100);
                s.capShield.grant(hp,now,dur,maxLayers);
            }
        }
        std::sort(curIds.begin(),curIds.end());
        s.prevPassengerIds=std::move(curIds); s.passengersKnown=true;
    } else if(s.passengersKnown) { s.capShield={}; s.passengersKnown=false; }

    // 2. WORMQ full-mag state tracking & fallback completion.
    if(id=="WORMQ" && infHas(unit,"HX_E_T4_02")) {
        s.worm.onAmmo(unit->Ammo,type->Ammo);
        s.worm.consumeIfDone(now,45); // timeout cancels an incomplete burst
        if(!s.worm.active) gInfWormLandPos.erase(unit->UniqueID);
    }

    // 3. SEIZER mind-control gained -> block-layer shields.
    if(id=="SEIZER" && infHas(unit,"HX_E_T4_03")) {
        std::vector<unsigned> curIds;
        if(unit->CaptureManager)
            for(auto* node:unit->CaptureManager->ControlNodes)
                if(node && node->Unit) curIds.push_back(node->Unit->UniqueID);
        std::sort(curIds.begin(),curIds.end());
        int added=0;
        for(auto idv:curIds)
            if(hex::inf::newCapture(s.controlsKnown,s.prevControlIds,idv)) ++added;
        const auto dur=static_cast<long long>(infParam("HX_E_T4_03",1,60))*hex::TicksPerSecond;
        const int maxLayers=infParam("HX_E_T4_03",2,5);
        for(int i=0;i<added;++i) s.psiShield.grant(now,dur,maxLayers);
        s.prevControlIds=std::move(curIds); s.controlsKnown=true;
        s.psiShield.expire(now);
    } else if(s.controlsKnown) { s.psiShield={}; s.controlsKnown=false; }

    // 4. MAMM EMP duration x0.5 on final duration and independent air volleys.
    if(id=="MAMM" && infHas(unit,"HX_S_T4_02")) {
        unit->EMPLockRemaining=hex::soviet::empTime(unit->EMPLockRemaining,s.previousEMP,infParam("HX_S_T4_02",3,5000));
        s.previousEMP=unit->EMPLockRemaining;
        const bool operational=usable(unit) && !unit->Transporter && !unit->IsUnderEMP() &&
            !unit->Deactivated && !frozen(unit) && !unit->IsBeingWarpedOut();
        if(now>=s.nextAirAt && hex::inf::parallelAA(operational,unit->Target!=nullptr,
            unit->Target && unit->Target->IsInAir())) {
            auto* gun=WeaponTypeClass::Find(unit->Veterancy.IsElite()?"ApocMissileE":"ApocMissile");
            if(!gun) gun=WeaponTypeClass::Find("ApocMissile");
            TechnoClass* best=nullptr;
            int bestDist=INT_MAX;
            if(gun && gun->Projectile && gun->Warhead)
                for(auto* t:TechnoClass::Array) {
                    if(!t || !t->IsInAir() || !infValidEnemy(unit,t) || !infWeaponCanHit(gun,t)) continue;
                    const int dist=unit->DistanceFrom(t);
                    if(dist>gun->Range+type->AirRangeBonus || dist<gun->MinimumRange ||
                       MapClass::GetTotalDamage(gun->Damage,gun->Warhead,t->GetTechnoType()->Armor,0)<=0) continue;
                    if(!best || dist<bestDist || (dist==bestDist && t->UniqueID<best->UniqueID)) {
                        best=t; bestDist=dist;
                    }
                }
            if(best && gun) {
                const int burst=std::clamp(gun->Burst,1,6);
                for(int i=0;i<burst;++i)
                    infFireBullet(unit,best,gun,gun->Warhead,gun->Damage,unit->GetCenterCoords(),i==0, nullptr,gun->Range+type->AirRangeBonus);
                s.nextAirAt=now+std::max(1,gun->ROF);
            } else s.nextAirAt=now+5;
        }
    }

    // 5. SYCKLE automatic iron curtain every 60s for 10s.
    if(id=="SYCKLE" && infHas(unit,"HX_S_T4_03")) {
        const auto period=static_cast<long long>(std::max(1,infParam("HX_S_T4_03",1,60)))*hex::TicksPerSecond;
        const auto duration=static_cast<long long>(std::max(1,infParam("HX_S_T4_03",2,10)))*hex::TicksPerSecond;
        const auto grant=s.syckle.poll(now,period,duration,unit->IronCurtainTimer.GetTimeLeft());
        if(grant>0) {
            unit->IronCurtainTimer.Start(int(grant));
            cardFlash(unit->GetMapCoords(),"IRONBLST",30);
            if(auto* a=AnimTypeClass::Find("IRONBLST"))
                if(a->Report>=0 && a->Report<VocClass::Array.Count)
                    VocClass::PlayAt(a->Report,unit->GetCenterCoords());
        }
    }

    // 6. AHVYBOT2 warmup progress boost (-50% time to max stage).
    if(id=="AHVYBOT2" && type->IsGattling && infHas(unit,"HX_A_T4_04")) {
        const int lastIdx=std::clamp(type->WeaponStages-1,0,5);
        const int cap=std::max(480,type->WeaponStage[lastIdx]);
        unit->GattlingValue=hex::inf::gattWarmupStep(unit->GattlingValue,s.lastGattValue,
            infParam("HX_A_T4_04",1,50),cap);
    }

    // QUICK and RAVA share the native passenger fire path.
    if(id=="TRACTOR" && infHas(unit,"HX_E_T4_01")) {
        const int n=std::clamp(int(type->WeaponCount),1,21);
        const int slot=unit->CurrentWeaponNumber;
        if(slot<0 || slot>=n) return;
        const unsigned bit=1u<<slot;
        if(!s.tractorKnown) { s.tractorUnlocked|=bit; s.tractorKnown=true; }
        if(!(s.tractorUnlocked&bit)) {
            unsigned excluded=0;
            for(int i:hex::inf::tractorCandidates(s.tractorUnlocked|bit,n)) {
                auto* gun=infSlotWeapon(unit,i);
                if(!gun || !gun->Projectile || !gun->Warhead || gun->Warhead->Temporal ||
                   gun->Warhead->MindControl || gun->Damage<=0) excluded|=1u<<i;
            }
            auto choices=hex::inf::tractorCandidates(s.tractorUnlocked|bit|excluded,n);
            const int roll=choices.empty()?0:ScenarioClass::Instance->Random.RandomRanged(0,int(choices.size())-1);
            auto pair=hex::inf::tractorOnSlot(s.tractorUnlocked,slot,n,roll,excluded);
            if(pair.bonusSlot>0) {
                s.partners[slot]=pair.bonusSlot;
                s.partners[pair.bonusSlot]=slot;
            }
        }
        const int partner=s.partners[slot];
        if(partner>0 && now>=s.nextPairAt && usable(unit) && !unit->Transporter &&
           !unit->IsUnderEMP() && !unit->Deactivated && !frozen(unit)) {
            auto* w=infSlotWeapon(unit,partner);
            auto* target=infTargetTechno(unit->Target);
            if(w && w->Warhead && target && infValidEnemy(unit,target) && infWeaponCanHit(w,target) &&
               infInWeaponRange(unit,target,w)) {
                for(int i=0;i<std::clamp(w->Burst,1,4);++i)
                    infFireBullet(unit,target,w,w->Warhead,w->Damage,unit->GetCenterCoords(),i==0);
                s.nextPairAt=now+std::max(1,w->ROF);
            } else s.nextPairAt=now+5;
        }
    }
    if(id=="RAMW") {
        if(infHas(unit,"HX_F_V1P_17")) s.deployment.tick(unit->CurrentMission==Mission::Unload);
        else s.deployment={};
    }

    // 9. ARCH full-cloak transition ambush qualification & nanocloud regen.
    if((id=="ARCH" || id=="ARCH2") && infHas(unit,"HX_F_V1P_16")) {
        s.archCloak.onCloak(unit->CloakState==CloakState::Cloaked);
        if(usable(unit) && infNearNano(unit->GetCenterCoords())) {
            if(s.nextNanoAt==0) s.nextNanoAt=now+hex::TicksPerSecond;
            if(now>=s.nextNanoAt) {
                healBy(unit,std::max(1,infParam("HX_F_V1P_16",3,5)));
                s.nextNanoAt=now+hex::TicksPerSecond;
            }
        } else s.nextNanoAt=0;
    }
}

// Death-hook companion reading recorded maps before LIONH maps cleanup.
static void infiltrationDeathChecks(TechnoClass* v,TechnoClass* killer,bool combat,bool erased) {
    if(!v || !v->GetTechnoType() || gState!=State::Active || !gDriver) return;
    const auto now=gDriver->current().frame();
    auto it=gInfLionLastHit.find(v->UniqueID);
    if(it!=gInfLionLastHit.end()) {
        const hex::Key shooterId=it->second.first;
        const hex::Frame hitFrame=it->second.second;
        gInfLionLastHit.erase(it);
        if(killer && v->WhatAmI()==AbstractType::Unit &&
           hex::inf::lionKill(combat,erased,killer->UniqueID,shooterId,now,hitFrame)) {
            auto* shooter=findLive(shooterId);
            if(shooter==killer && shooter->IsAlive && shooter->GetTechnoType() &&
               std::string_view(shooter->GetTechnoType()->ID)=="LIONH" && infHas(shooter,"HX_A_T4_02") &&
               shooter->Owner && v->Owner && opponents(shooter->Owner,v->Owner)) {
                shooter->Ammo=hex::inf::ammoRefund(shooter->Ammo,shooter->GetTechnoType()->Ammo,1);
            }
        }
    }
    if(!erased && combat && std::string_view(v->GetTechnoType()->ID)=="SEIZER" && v->Owner && infHas(v,"HX_E_T4_03")) {
        const int seat=seatOf(v->Owner);
        if(seat>=0 && seat<int(gHouses.size()) && gHouses[seat])
            gInfPendingDrops.push_back({seat,v->GetMapCoords()});
    }
}
