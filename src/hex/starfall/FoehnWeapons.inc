// Mission CNTR with Image=BCNTR uses CenturionCannon2, not CruiserCannon.
// Use isolated definitions so only the drafting house gets the new mount.
static void prepareCenturion() {
    if(!gCatalog->all().count("HX_CN_CENT_03") || gCatalog->at("HX_CN_CENT_03").deferred) return;
    for(bool elite:{false,true}) {
        const char* id=elite?"HXCentRayE":"HXCentRay";
        if(WeaponTypeClass::Find(id)) continue;
        auto* ini=GameCreate<CCINIClass>();
        auto put=[&](const char* key,const char* value){ini->WriteString(id,key,value);};
        put("ROF","180");put("Range","18");put("MinimumRange","3");put("Speed","120");
        put("Damage","150");put("Anim",elite?"GCMUZZLE":"VEMUZZLE");put("Burst","1");
        put("Warhead","UraniumWH2");put("RadLevel",elite?"200":"150");
        put("Projectile","InvisibleHigh");put("Report","PrometheusBetaAttack");
        put("IsLaser","yes");put("LaserDuration","15");put("Bright","yes");put("TurboBoost","yes");
        put("LaserInnerColor",elite?"235,235,235":"250,80,0");
        put("LaserOuterColor",elite?"250,60,0":"250,80,0");put("LaserOuterSpread","250,80,0");
        // The campaign-only spark system can hold the firing state open.
        // Follow PrometheusBetaBlast for the laser, without consuming ammunition.
        put("UseSparkParticles","no");put("Ammo","0");put("FireOnce","no");
        if(auto* gun=WeaponTypeClass::FindOrAllocate(id)) gun->LoadFromINI(ini);
        GameDelete(ini);
    }
}
// New immutable weapon definitions use the loaded native graphics, projectiles,
// sounds and targeting data. Never write to the original type or its extension.
static void prepareFoehnWeapons() {
    if(!std::any_of(gCatalog->all().begin(),gCatalog->all().end(),[](const auto& it) {
        const auto& pool=it.second.pool;
        return !it.second.deferred &&
            (pool=="Faction:Foehn" || pool.rfind("SubFaction:Guild",0)==0);
    })) return;
    auto variant=[](const char* name,const char* source,auto customize,const char* ammo=nullptr) {
        auto* base=WeaponTypeClass::Find(source);
        if(!base || !base->Projectile || !base->Warhead || WeaponTypeClass::Find(name)) return;
        auto* gun=WeaponTypeClass::FindOrAllocate(name);
        if(!gun) return;
        // Ares reads Ammo from INI. A fresh weapon otherwise spends live
        // ammunition for every targeting pulse and never reaches stage 3.
        if(ammo) {
            auto* ini=GameCreate<CCINIClass>();
            ini->WriteString(name,"Ammo",ammo);
            ini->WriteString(name,"Projectile",base->Projectile->ID);
            ini->WriteString(name,"Warhead",base->Warhead->ID);
            gun->LoadFromINI(ini);
            GameDelete(ini);
        }
        gun->AmbientDamage=base->AmbientDamage;gun->Burst=base->Burst;
        gun->Damage=base->Damage;gun->Warhead=base->Warhead;gun->Projectile=base->Projectile;
        gun->Speed=base->Speed;gun->ROF=base->ROF;gun->Range=base->Range;gun->MinimumRange=base->MinimumRange;
        for(auto item:base->Report) gun->Report.AddItem(item);
        for(auto item:base->Anim) gun->Anim.AddItem(item);
        gun->AttachedParticleSystem=base->AttachedParticleSystem;
        gun->LaserInnerColor=base->LaserInnerColor;gun->LaserOuterColor=base->LaserOuterColor;
        gun->LaserOuterSpread=base->LaserOuterSpread;gun->LaserDuration=base->LaserDuration;
        gun->IsLaser=base->IsLaser;gun->IsBigLaser=base->IsBigLaser;
        gun->UseFireParticles=base->UseFireParticles;gun->UseSparkParticles=base->UseSparkParticles;
        gun->OmniFire=base->OmniFire;gun->IsRailgun=base->IsRailgun;gun->Bright=base->Bright;
        gun->DecloakToFire=base->DecloakToFire;gun->RevealOnFire=base->RevealOnFire;
        gun->FireWhileMoving=base->FireWhileMoving;gun->TurboBoost=base->TurboBoost;
        gun->FireInTransport=base->FireInTransport;
        customize(*gun);
    };
    auto* beacon=WeaponTypeClass::Find("HowitzerBeacon");
    if(beacon && beacon->Warhead) {
        auto guide=[&](auto& w) {w.Range=beacon->Range;w.Warhead=beacon->Warhead;};
        variant("HXGuideLock","TarchiaTarget",guide,"0");
        variant("HXGuideShot","TarchiaCannon",guide,"1");
    }
    variant("HXFSky","TeratornRocket",[](auto& w){
        if(auto* base=WeaponTypeClass::Find("SweeperMissile")) w.ROF=base->ROF;
        w.Damage=w.Damage*3/4;w.Range=2048;
    });
    variant("HXFLand","SweeperMissile",[](auto& w){
        if(auto* base=WeaponTypeClass::Find("TeratornRocket")) w.ROF=base->ROF;
        w.Damage=w.Damage*3/4;w.Range=2048;w.Burst=1;
    });
    variant("HXFFin","FinAutoSniperGun",[](auto& w) {
        if(auto* base=WeaponTypeClass::Find("AlizeGun")) {
            w.Warhead=base->Warhead;w.Damage=std::max(250,base->Damage/2);
        }
    });
    variant("HXFAlize","AlizeGun",[](auto& w) {
        if(auto* base=WeaponTypeClass::Find("FinAutoSniperGun")) {
            w.Warhead=base->Warhead;w.Damage=base->Damage*6;
        }
    });
}
// Zephyrobots are neutral. Ownership comes from the synchronized delivery,
// never from their house or the local selection.
static BuildingClass* guideTarget(const TechnoClass* u,AbstractClass* target) {
    if(!target) return nullptr;
    auto* b=target->WhatAmI()==AbstractType::Building?static_cast<BuildingClass*>(target):
        target->WhatAmI()==AbstractType::Cell?static_cast<CellClass*>(target)->GetBuilding():nullptr;
    if(!usable(b) || std::string_view(b->Type->ID)!="ZTARGET") return nullptr;
    const int h=seatOf(u->Owner);
    return h>=0 && h<8 && foehnHouses[h].beacons.count(b->UniqueID)?b:nullptr;
}
static WeaponStruct* foehnMount(TechnoClass* u,int slot,std::string_view id,const AlliedSeat& a) {
    const char* variant=nullptr;
    if(id=="CNTR" && slot==0 && a.has("HX_CN_CENT_03")) variant=u->Veterancy.IsElite()?"HXCentRayE":"HXCentRay";

    if(id=="TARCHIA" && a.has("HX_FC_V1P_11") && guideTarget(u,u->Target))
        variant=slot<4?"HXGuideLock":"HXGuideShot";
    if(slot==0 && a.has("HX_FH_V1P_06")) {
        if(id=="SIBFIN") variant="HXFFin";
        if(id=="SICALI") variant="HXFAlize";
    }
    if(a.has("HX_F_V1P_09") && ((id=="FASWPR" && slot==1) || (id=="TERA" && slot%2==0)) &&
       closeTo(u,"FAMSA",9)) variant=id=="FASWPR"?"HXFSky":"HXFLand";
    auto* gun=variant?WeaponTypeClass::Find(variant):nullptr;
    if(!gun || !gun->Warhead || !gun->Projectile) return nullptr;
    auto& mount=gUnitMods[u->UniqueID].foehn.mounts[slot];
    mount=u->GetTechnoType()->GetWeapon(id=="FASWPR"?0:slot,u->Veterancy.IsElite());
    mount.WeaponType=gun;
    return &mount;
}
// TERA has LandTargeting=1. Its native scanner never requests a ground
// weapon, even when the alternate gattling slots are available.
static void foehnGroundFire(HouseClass* owner,hex::Frame now) {
    if(now%3) return;
    std::vector<hex::Key> ready;
    for(auto* u:UnitClass::Array) if(usable(u) && u->Owner==owner && std::string_view(u->Type->ID)=="TERA" &&
        !u->Deactivated && !u->IsUnderEMP() && !u->Transporter && !frozen(u) &&
        !u->RearmTimer.GetTimeLeft() && gUnitMods[u->UniqueID].foehn.landReady<=now &&
        closeTo(u,"FAMSA",9)) ready.push_back(u->UniqueID);
    for(auto key:ready) if(auto* u=findLive(key)) {
        if(u->Target && u->Target->IsInAir()) continue;
        if(!u->Target && u->CurrentMission!=Mission::Guard && u->CurrentMission!=Mission::Area_Guard) continue;
        auto* mount=foehnMount(u,0,"TERA",alliedFor(owner));
        if(!mount) continue;
        auto* gun=mount->WeaponType;
        TechnoClass* best=nullptr;
        for(auto* t:TechnoClass::Array) {
            if(!usable(t) || !opponents(owner,t->Owner) || t->IsInAir() || t->Transporter ||
               !t->GetTechnoType()->LegalTarget || !t->IsClearlyVisibleTo(owner) || t->IsIronCurtained() ||
               u->DistanceFrom(t)>gun->Range || MapClass::GetTotalDamage(10000,gun->Warhead,t->GetTechnoType()->Armor,0)<=0) continue;
            if(t==u->Target) {best=t;break;}
            if(!best || u->DistanceFrom(t)<u->DistanceFrom(best)) best=t;
        }
        if(!best) continue;
        gUnitMods[key].foehn.landReady=now+std::max(1,gun->ROF);
        u->Fire(best,0);
    }
}
static bool goldWeapon(std::string_view id,std::string_view name) {
    return (id=="TERA" && name=="TeratornRocket") || (id=="MANTA" && name=="MantaRocket") ||
        (id=="FASWPR" && name=="SweeperMissile") || (id=="PHNT" && name=="PhantasmMissiles") ||
        (id=="SHRIKE" && name=="FlyingDroneRocket") || (id=="BANE" && name=="GiantsbaneMissile");
}
static bool goldRange(const TechnoClass* u,std::string_view id,int range) {
    const int slot=id=="TERA"?3:id=="MANTA"?1:0;
    if(id!="TERA" && id!="MANTA" && id!="BANE" && id!="FASWPR" && id!="SHRIKE" && id!="PHNT") return false;
    auto* gun=u->GetTechnoType()->GetWeapon(slot,u->Veterancy.IsElite()).WeaponType;
    return gun && (!range || gun->Range==range) && goldWeapon(id,gun->ID);
}
