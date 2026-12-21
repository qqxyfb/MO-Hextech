// Encounter-only definitions. Load leaves before their parents, including
// projectile/warhead extensions, so Ares resolves the entire shrapnel chain.
template<class T>
static T* sovietDefinition(const char* id,std::initializer_list<std::pair<const char*,std::string>> fields) {
    if(auto* existing=T::Find(id)) return existing;
    auto* ini=GameCreate<CCINIClass>();
    for(const auto& [key,value]:fields) ini->WriteString(id,key,value.c_str());
    auto* type=T::FindOrAllocate(id);
    const bool ok=type && type->LoadFromINI(ini);
    GameDelete(ini);
    return ok?type:nullptr;
}
static bool sovietEnabled(const char* card) {
    return gCatalog->all().count(card) && !gCatalog->at(card).deferred;
}
static std::string scaledSoviet(int value,int bp) {
    return std::to_string(std::max(1,(value*std::clamp(bp,1,50000)+5000)/10000));
}
static void prepareSovietWeapons(std::set<hex::Id>& failed) {
    if(sovietEnabled("HX_USR_HERO_02")) {
        const auto& p=gCatalog->at("HX_USR_HERO_02").base;
        auto beam=[&](const char* id,const char* projectile,int damage,int duration) {
            return sovietDefinition<WeaponTypeClass>(id,{
                {"Damage",scaledSoviet(damage,p.v1)},{"ROF",scaledSoviet(30,p.v2)},
                {"Range","8.5"},{"MinimumRange",duration==25?"0.5":"1.5"},{"Ammo","1"},
                {"Speed","100"},{"Report","KrukovAttack"},{"Warhead","KrukovRadBeamWH"},
                {"RadLevel","100"},{"IsLaser","yes"},{"Projectile",projectile},
                {"LaserDuration",std::to_string(duration)},{"LaserInnerColor","255,100,0"},
                {"LaserOuterColor","255,100,0"},{"LaserOuterSpread","255,100,0"}});
        };
        auto bounce=[](const char* id,const char* weapon,const char* count) {
            return sovietDefinition<BulletTypeClass>(id,{
                {"Image","none"},{"Inviso","yes"},{"SubjectToWalls","no"},{"SubjectToCliffs","yes"},
                {"SubjectToElevation","yes"},{"ShrapnelCount",count},{"ShrapnelWeapon",weapon}});
        };
        if(!WeaponTypeClass::Find("KrukovRadBeam") || !beam("HXKFrag2","InvisibleMedium",225,10) ||
           !bounce("HXKBounce2","HXKFrag2","2") || !beam("HXKFrag1","HXKBounce2",300,17) ||
           !bounce("HXKBounce1","HXKFrag1","3") || !beam("HXKBeam","HXKBounce1",450,25))
            failed.insert("HX_USR_HERO_02");
    }
    if(sovietEnabled("HX_USR_HERO_03")) {
        const auto& p=gCatalog->at("HX_USR_HERO_03").base;
        if(!BulletTypeClass::Find("CannonAbrams") || !AnimTypeClass::Find("MININUKE") ||
           !sovietDefinition<WarheadTypeClass>("HXReznovWH",{
                {"Wall","yes"},{"Wood","yes"},{"Sparky","yes"},{"AnimList","MININUKE"},
                {"Verses","150%,135%,125%,150%,125%,110%,0%,0%,0%,100%,100%"},
                {"InfDeath","4"},{"MaxDebris","4"},{"MinDebris","2"},{"CellSpread","2"},
                {"PercentAtMax",".25"},{"Versus.fury","50%"},{"Versus.grid","50%"},{"Versus.madm","50%"},
                {"Versus.misc","50%"},{"Versus.trap","50%"},{"Versus.sodar","50%"},
                {"Versus.venom","50%"},{"Versus.sweeper","50%"}}) ||
           !sovietDefinition<WeaponTypeClass>("HXReznov",{
                {"Damage",scaledSoviet(250,p.v1)},{"ROF",scaledSoviet(15,p.v2)},{"Range","15"},
                {"Burst","1"},{"Speed","100"},{"Report","RashidiAttack"},{"Warhead","HXReznovWH"},
                {"RadLevel","200"},{"Projectile","CannonAbrams"},{"FireInTransport","no"}}))
            failed.insert("HX_USR_HERO_03");
    }
    // No native shrapnel on this mount. S23's branching blue bolts would
    // otherwise fire in addition to the card's six distinct hits.
    if(sovietEnabled("HX_USR_VOLK_03") && (!WarheadTypeClass::Find("ShockCyborgB") ||
       !sovietDefinition<WeaponTypeClass>("HXVolkov",{
            {"Damage","30"},{"ROF","3"},{"Range","9.5"},{"Speed","100"},{"Bright","yes"},
            {"Warhead","ShockCyborgB"},{"Report","SpinbladeAttackAir"},{"Projectile","InvisibleMedium"},
            {"IsElectricBolt","yes"},{"Bolt.Color1","100,115,225"},{"Bolt.Color2","50,90,215"},
            {"Bolt.Color3","150,150,240"},{"OpenToppedAnim","UCELEC"},{"Anim","TTNKMUZ"}})))
        failed.insert("HX_USR_VOLK_03");
    if(sovietEnabled("HX_S_NUK_08") && !sovietDefinition<WarheadTypeClass>("HXRadBuilding",{
        {"Verses","0%,0%,0%,0%,0%,0%,100%,100%,100%,0%,0%"},{"Radiation","yes"},{"InfDeath","7"}}))
        failed.insert("HX_S_NUK_08");
}
static WeaponStruct* sovietMount(TechnoClass* u,std::string_view id,const AlliedSeat& a) {
    auto* type=u->GetTechnoType();
    if(hex::soviet::apc(id) && a.has("HX_S_APC_03")) {
        auto& aa=type->GetWeapon(1,u->Veterancy.IsElite());
        return aa.WeaponType?&aa:&type->GetWeapon(1,false);
    }
    const char* variant=id=="VOLKOV" && a.has("HX_USR_VOLK_03")?"HXVolkov":
        id=="KRUKOV" && a.has("HX_USR_HERO_02")?"HXKBeam":
        id=="REZNOV" && a.has("HX_USR_HERO_03")?"HXReznov":nullptr;
    if(!variant) return nullptr;
    auto* weapon=WeaponTypeClass::Find(variant);
    if(!weapon) return nullptr;
    auto& slot=gUnitMods[u->UniqueID].soviet.mount;
    slot=type->GetWeapon(0,u->Veterancy.IsElite());
    slot.WeaponType=weapon;
    return &slot;
}
