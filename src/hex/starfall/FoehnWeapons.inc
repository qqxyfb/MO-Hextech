// New immutable weapon definitions use the loaded native graphics, projectiles,
// sounds and targeting data. Never write to the original type or its extension.
static void prepareFoehnWeapons() {
    if(!std::any_of(gCatalog->all().begin(),gCatalog->all().end(),[](const auto& it) {
        return !it.second.foehnNeeds.empty() && !it.second.deferred;
    })) return;
    auto variant=[](const char* name,const char* source,auto customize) {
        auto* base=WeaponTypeClass::Find(source);
        if(!base || WeaponTypeClass::Find(name)) return;
        auto* gun=WeaponTypeClass::FindOrAllocate(name);
        if(!gun) return;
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
    variant("HXFTarget","TarchiaTarget",[](auto& w){w.MinimumRange=3*256;});
    variant("HXFCannon","TarchiaCannon",[](auto& w){w.MinimumRange=3*256;});
    variant("HXFCharge","PrometheusCharge",[](auto& w){w.MinimumRange=256;});
    variant("HXFCharge2","PrometheusCharge2",[](auto& w){w.MinimumRange=256;});
    variant("HXFBlast","PrometheusBlast",[](auto& w){w.MinimumRange=256;});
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
            w.Warhead=base->Warhead;w.Damage=base->Damage/15;
        }
    });
    variant("HXFAlize","AlizeGun",[](auto& w) {
        if(auto* base=WeaponTypeClass::Find("FinAutoSniperGun")) {
            w.Warhead=base->Warhead;w.Damage=base->Damage;
        }
    });
}
static WeaponStruct* foehnMount(TechnoClass* u,int slot,std::string_view id,const AlliedSeat& a) {
    const char* variant=nullptr;
    if(id=="PROME" && a.has("HX_FL_V1C_05"))
        variant=slot<2?"HXFCharge":slot<4?"HXFBlast":"HXFCharge2";
    if(id=="TARCHIA" && a.has("HX_FC_V1C_05"))
        variant=slot<4?"HXFTarget":"HXFCannon";
    if(slot==0 && a.has("HX_FH_V1P_06")) {
        if(id=="SIBFIN") variant="HXFFin";
        if(id=="SICALI") variant="HXFAlize";
    }
    if(a.has("HX_F_V1P_09") && ((id=="FASWPR" && slot==1) || (id=="TERA" && slot==0)) &&
       closeTo(u,"FAMSA",9)) variant=id=="FASWPR"?"HXFSky":"HXFLand";
    auto* gun=variant?WeaponTypeClass::Find(variant):nullptr;
    if(!gun || !gun->Warhead || !gun->Projectile) return nullptr;
    auto& mount=gUnitMods[u->UniqueID].foehn.mounts[slot];
    mount=u->GetTechnoType()->GetWeapon(id=="FASWPR"?0:slot,u->Veterancy.IsElite());
    mount.WeaponType=gun;
    return &mount;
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
