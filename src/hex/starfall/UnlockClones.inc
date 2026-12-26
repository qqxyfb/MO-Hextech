// Card-specific production clones. Original DNOA/YAROCK/LUNR/GRAV/CAEAST02 types
// are never modified, so non-holders keep native rules and owner isolation.
static constexpr const char* kCloneDnoa="HXDNOA";
static constexpr const char* kCloneYarock="HXYAROCK";
static constexpr const char* kCloneLunr="HXLUNR";
static constexpr const char* kCloneGrav="HXGRAV";
static constexpr const char* kCloneStatue="HXCAE02";
static constexpr const char* kCloneShin="HXSHINBT";
static constexpr const char* kCloneSThor="HXSTHOR";
static constexpr const char* kDnoaBite="HXTRexBite";
static constexpr const char* kDnoaInfBite="HXTRexInfBite";
static constexpr const char* kDnoaAirburst="HXBaneInfBite";
static constexpr const char* kDnoaHealWeapon="HXBaneHeal";
static constexpr const char* kDnoaHealWarhead="HXDnoaHealWH";
static constexpr const char* kMindPaybackWH="HXMindCompensateWH";

static bool isUnlockCloneModel(std::string_view id) {
    return id==kCloneDnoa || id==kCloneYarock || id==kCloneLunr || id==kCloneGrav || id==kCloneStatue ||
           id==kCloneShin || id==kCloneSThor;
}
static int unlockCardValue(const char* card,int slot,int fallback) {
    if(gCatalog && gCatalog->all().count(card)) {
        const auto& p=gCatalog->at(card).base;
        const int value=slot==1?p.v1:slot==2?p.v2:slot==3?p.v3:p.v4;
        if(value>0) return value;
    }
    return fallback;
}
static int unlockFixedFrames(TechnoTypeClass* type) {
    if(!type) return 0;
    const std::string_view id=type->ID;
    if(id==kCloneDnoa) return unlockCardValue("HX_E_GENE_12",2,600);
    if(id==kCloneYarock) return unlockCardValue("HX_E_BLD_04",2,900);
    if(id==kCloneGrav) return unlockCardValue("HX_E_BLD_04",3,450);
    if(id==kCloneStatue) return unlockCardValue("HX_E_BLD_05",2,900);
    if(id==kCloneShin) return unlockCardValue("HX_PA_ROB_22",2,2700);
    if(id==kCloneSThor) return unlockCardValue("HX_EU_ARM_24",2,2700);
    return 0;
}

template<class T>
static bool validUnlockIniType(T* type) { return type!=nullptr; }
static bool validUnlockIniType(WeaponTypeClass* type) {
    return type && type->Projectile && type->Warhead;
}

template<class T>
static T* cloneUnlockIni(const char* dst,const char* src,
    std::initializer_list<std::pair<const char*,std::string>> overrides) {
    if(auto* existing=T::Find(dst)) return validUnlockIniType(existing)?existing:nullptr;
    auto* srcType=T::Find(src);
    auto* srcIni=*reinterpret_cast<CCINIClass**>(0x887048u);
    if(!srcType || !srcIni) return nullptr;
    const int keys=srcIni->GetKeyCount(src);
    if(keys<=0) return nullptr;
    auto* ini=GameCreate<CCINIClass>();
    char value[1024];
    for(int i=0;i<keys;++i) {
        const char* key=srcIni->GetKeyName(src,i);
        if(!key || !*key) continue;
        srcIni->ReadString(src,key,"",value,sizeof(value));
        ini->WriteString(dst,key,value);
    }
    for(const auto& [key,val]:overrides) ini->WriteString(dst,key,val.c_str());
    auto* type=T::FindOrAllocate(dst);
    const bool ok=type && type->LoadFromINI(ini) && validUnlockIniType(type);
    GameDelete(ini);
    return ok?type:nullptr;
}

template<class T>
static T* freshUnlockIni(const char* dst,std::initializer_list<std::pair<const char*,std::string>> fields) {
    if(auto* existing=T::Find(dst)) return validUnlockIniType(existing)?existing:nullptr;
    auto* ini=GameCreate<CCINIClass>();
    for(const auto& [key,val]:fields) ini->WriteString(dst,key,val.c_str());
    auto* type=T::FindOrAllocate(dst);
    const bool ok=type && type->LoadFromINI(ini) && validUnlockIniType(type);
    GameDelete(ini);
    return ok?type:nullptr;
}

static void inheritFactoryOwners(TechnoTypeClass* type,const char* factoryId) {
    auto* factory=BuildingTypeClass::Find(factoryId);
    if(type && factory) type->OwnerFlags|=factory->OwnerFlags;
}

static bool prepareUnlockClones(std::set<hex::Id>& failed) {
    bool ok=true;
    // Native energy-barrier-style chain from AGRID is map-only. Rebuild dedicated
    // definitions without touching shared TRex weapons, BaneHeal or map warheads.
    const std::string zeroVerses="0%,0%,0%,0%,0%,0%,0%,0%,0%,0%,0%";
    auto* healWH=freshUnlockIni<WarheadTypeClass>(kDnoaHealWarhead,{
        {"Verses",zeroVerses},{"CellSpread","5"},{"PercentAtMax","1"},
        {"AffectsAllies","yes"},{"PreventScatter","yes"},{"Fire","no"},{"Rocker","no"},
        {"Wall","no"},{"Wood","no"}});
    auto* healGun=healWH?freshUnlockIni<WeaponTypeClass>(kDnoaHealWeapon,{
        {"Damage","100"},{"ROF","100"},{"Range","0.5"},{"Speed","1"},
        {"AreaFire","yes"},{"Projectile","InvisibleWork"},{"Warhead",kDnoaHealWarhead}}):nullptr;
    auto* airburst=healGun?cloneUnlockIni<BulletTypeClass>(kDnoaAirburst,"InvisibleLowBrute",{
        {"Airburst","yes"},{"AirburstSpread","0.5"},{"AirburstWeapon",kDnoaHealWeapon},
        {"Cluster","1"},{"Inviso","yes"},{"Image","none"}}):nullptr;
    if(airburst && !airburst->AirburstWeapon) airburst=nullptr;
    const std::string dnoaDamage=std::to_string(unlockCardValue("HX_E_GENE_12",4,100));
    auto* bite=cloneUnlockIni<WeaponTypeClass>(kDnoaBite,"TRexBite",{
        {"Damage",dnoaDamage},{"ROF","30"}});
    auto* infBite=airburst?cloneUnlockIni<WeaponTypeClass>(kDnoaInfBite,"TRexInfBite",{
        {"Damage",dnoaDamage},{"ROF","30"},{"Projectile",kDnoaAirburst}}):nullptr;
    auto* dnoa=(bite && infBite)?cloneUnlockIni<InfantryTypeClass>(kCloneDnoa,"DNOA",{
        {"Image","DNOA"},{"TechLevel","11"},{"Prerequisite",""},
        {"Cost",std::to_string(unlockCardValue("HX_E_GENE_12",3,1500))},
        {"Strength",std::to_string(unlockCardValue("HX_E_GENE_12",1,800))},{"Speed","8"},{"Primary",kDnoaInfBite},{"Secondary",kDnoaBite},
        {"ElitePrimary",kDnoaInfBite},{"EliteSecondary",kDnoaBite},
        {"Trainable","yes"},{"Civilian","no"},{"IsCow","no"},{"Fraidycat","no"},
        {"IsSelectableCombatant","yes"},{"SelfHealing","yes"},{"CanRetaliate","yes"}}):nullptr;
    if(dnoa) inheritFactoryOwners(dnoa,"YABRCK");
    if(!dnoa) {failed.insert("HX_E_GENE_12");ok=false;}

    auto* yard=cloneUnlockIni<BuildingTypeClass>(kCloneYarock,"YAROCK",{
        {"Image","YAROCK"},{"TechLevel","11"},{"Prerequisite",""},{"Cost",std::to_string(unlockCardValue("HX_E_BLD_04",1,1000))},
        {"BuildCat","Tech"},{"IsBaseDefense","no"}});
    if(yard) inheritFactoryOwners(yard,"YACNST");
    auto* lunr=cloneUnlockIni<InfantryTypeClass>(kCloneLunr,"LUNR",{
        {"Image","LUNR"},{"TechLevel","11"},{"Prerequisite",""}});
    if(lunr) inheritFactoryOwners(lunr,"YABRCK");
    auto* grav=cloneUnlockIni<UnitTypeClass>(kCloneGrav,"GRAV",{
        {"Image","GRAV"},{"TechLevel","11"},{"Prerequisite",""},{"BuildTimeMultiplier","1.0"},
        {"Cost",std::to_string(unlockCardValue("HX_E_BLD_04",4,800))}});
    if(grav) inheritFactoryOwners(grav,"YAWEAP");
    if(!yard || !lunr || !grav) {failed.insert("HX_E_BLD_04");ok=false;}

    auto* statue=cloneUnlockIni<BuildingTypeClass>(kCloneStatue,"CAEAST02",{
        {"Image","CAEAST02"},{"TechLevel","11"},{"Prerequisite",""},{"Cost",std::to_string(unlockCardValue("HX_E_BLD_05",1,2000))},
        {"BuildCat","Combat"},{"IsBaseDefense","yes"},{"BaseNormal","no"},{"BuildLimit","4"}});
    if(statue) inheritFactoryOwners(statue,"YACNST");
    if(!statue) {failed.insert("HX_E_BLD_05");ok=false;}

    const std::string fullVerses="100%,100%,100%,100%,100%,100%,100%,100%,100%,100%,100%";
    auto* paybackWH=freshUnlockIni<WarheadTypeClass>(kMindPaybackWH,{
        {"Verses",fullVerses},{"CellSpread","0"},{"PercentAtMax","1"},{"AffectsAllies","yes"},
        {"Fire","no"},{"Rocker","no"},{"Wall","no"},{"Wood","no"},{"MindControl","no"},
        {"Poison","no"},{"Radiation","no"},{"Parasite","no"},{"Temporal","no"},
        {"PsychicDamage","no"},{"CausesDelayKill","no"}});
    if(!paybackWH) {failed.insert("HX_E_MIND_12");ok=false;}

    // Allied epic unlocks (HX_PA_ROB_22 and HX_EU_ARM_24): dedicated clones and
    // campaign-range weapons so native SHINBOT and its shared guns stay untouched.
    const bool shinOn=gCatalog && gCatalog->all().count("HX_PA_ROB_22") && !gCatalog->at("HX_PA_ROB_22").deferred;
    const bool thorOn=gCatalog && gCatalog->all().count("HX_EU_ARM_24") && !gCatalog->at("HX_EU_ARM_24").deferred;
    if(shinOn) {
        auto* b0=cloneUnlockIni<WeaponTypeClass>("HXShinBeam","ShinBeams",{{"Range","7"}});
        auto* b0e=cloneUnlockIni<WeaponTypeClass>("HXShinBeamE","ShinBeamsE",{{"Range","7"}});
        auto* m0=cloneUnlockIni<WeaponTypeClass>("HXShinMiss","ShinMissiles",{{"Range","7"}});
        auto* m0e=cloneUnlockIni<WeaponTypeClass>("HXShinMissE","ShinMissilesE",{{"Range","7"}});
        auto* g0=cloneUnlockIni<WeaponTypeClass>("HXShinGun","ShinCannons",{{"Range","7.5"}});
        auto* g0e=cloneUnlockIni<WeaponTypeClass>("HXShinGunE","ShinCannonsE",{{"Range","7.5"}});
        const std::string shinCost=std::to_string(unlockCardValue("HX_PA_ROB_22",1,3500));
        UnitTypeClass* shin=nullptr;
        if(b0 && b0e && m0 && m0e && g0 && g0e) {
            shin=cloneUnlockIni<UnitTypeClass>(kCloneShin,"SHINBOT",{
                {"Image","SHINBOT"},{"UIName","NAME:SHINBOT"},{"Armor","r_heavy"},{"ImmuneToEMP","yes"},
                {"TechLevel","11"},{"Prerequisite",""},{"BuildLimit","1"},{"Trainable","yes"},{"Factory","UnitType"},
                {"Cost",shinCost},{"BuildTimeMultiplier","1.0"},
                {"Passengers","2"},{"SizeLimit","2"},{"OpenTopped","yes"},
                {"Primary","HXShinBeam"},{"ElitePrimary","HXShinBeamE"},
                {"Weapon1","HXShinBeam"},{"EliteWeapon1","HXShinBeamE"},
                {"Weapon2","HXShinMiss"},{"EliteWeapon2","HXShinMissE"},
                {"Weapon3","HXShinMiss"},{"EliteWeapon3","HXShinMissE"},
                {"Weapon4","HXShinMiss"},{"EliteWeapon4","HXShinMissE"},
                {"Weapon5","HXShinGun"},{"EliteWeapon5","HXShinGunE"},
                {"Weapon6","HXShinMiss"},{"EliteWeapon6","HXShinMissE"}});
        }
        if(shin) inheritFactoryOwners(shin,"GAWEAP");
        if(!shin) {failed.insert("HX_PA_ROB_22");ok=false;}
    }
    if(thorOn) {
        auto* gun=WeaponTypeClass::Find("ThorHeavyGun");
        auto* deathW=WeaponTypeClass::Find("IrkallaDeath");
        const bool depsOk=gun && gun->Projectile && gun->Warhead && deathW && deathW->Projectile && deathW->Warhead;
        UnitTypeClass* sthor=nullptr;
        if(depsOk) {
            sthor=freshUnlockIni<UnitTypeClass>(kCloneSThor,{
        {"ROT","10"},
        {"Name","Super Thor"},
        {"Size","15"},
        {"Armor","f_sthor"},
        {"Image","STHOR"},
        {"Sight","8"},
        {"Speed","15"},
        {"Crewed","no"},
        {"Points","300"},
        {"UIName","NAME:THORX"},
        {"Primary","ThorHeavyGun"},
        {"Soylent","950"},
        {"Category","AirPower"},
        {"DieSound",""},
        {"PipScale","Passengers"},
        {"Strength","1200"},
        {"AuxSound1","Dummy"},
        {"AuxSound2","Dummy"},
        {"Crashable","yes"},
        {"Explosion","UNITEXPL1,UNITEXPL2,UNITEXPL3"},
        {"Locomotor","{92612C46-F71F-11d1-AC9F-006008055BB5}"},
        {"MaxDebris","12"},
        {"MinDebris","8"},
        {"MoveSound","ThorMoveLoop"},
        {"SpeedType","Hover"},
        {"VoiceMove","ThorMove"},
        {"Bunkerable","no"},
        {"DamageSelf","no"},
        {"OpenTopped","yes"},
        {"PitchAngle","0"},
        {"PitchSpeed","1.1"},
        {"DeathWeapon","IrkallaDeath"},
        {"HoverAttack","yes"},
        {"SelfHealing","yes"},
        {"ThreatPosed","60"},
        {"VoiceAttack","ThorAttackCommand"},
        {"VoiceSelect","ThorSelect"},
        {"BalloonHover","no"},
        {"ElitePrimary","ThorHeavyGun"},
        {"JumpJetAccel","10"},
        {"JumpjetClimb","16"},
        {"JumpjetCrash","26"},
        {"JumpjetSpeed","15"},
        {"MoveToShroud","yes"},
        {"MovementZone","Fly"},
        {"Parasiteable","no"},
        {"CrashingSound","ThorDie"},
        {"JumpjetHeight","750"},
        {"JumpJet","yes"},{"Landable","yes"},
        {"VoiceCrashing",""},
        {"VoiceFeedback",""},
        {"EliteAbilities","SELF_HEAL,STRONGER,FIREPOWER,ROF"},
        {"RadarInvisible","no"},
        {"ImpactLandSound","KirovCrash"},
        {"JumpjetTurnRate","4"},
        {"OpportunityFire","yes"},
        {"ProtectedDriver","yes"},
        {"ImmuneToPsionics","yes"},
        {"JumpjetNoWobbles","no"},
        {"VeteranAbilities","STRONGER,FIREPOWER,SIGHT,FASTER"},
        {"PreventAttackMove","no"},
        {"ConsideredAircraft","no"},
        {"VehicleThief.Allowed","no"},
        {"AttachEffect.Duration","60"},
        {"DamageParticleSystems","SparkSys,SmallGreySSys"},
        {"IsSelectableCombatant","yes"},
        {"AttachEffect.Animation","TARGETMARK"},
        {"DeathWeaponDamageModifier",".1"},
        {"AllowedToStartInMultiplayer","no"},
        {"Survivor.ElitePassengerChance","0%"},
        {"Survivor.RookiePassengerChance","0%"},
        {"Survivor.VeteranPassengerChance","0%"},
        {"Cost",std::to_string(unlockCardValue("HX_EU_ARM_24",1,3500))},
        {"BuildTimeMultiplier","1.0"},{"Passengers","10"},{"SizeLimit","2"},{"TechLevel","11"},
        {"Prerequisite",""},{"BuildLimit","1"},{"Trainable","yes"},{"Factory","UnitType"},
            });
        }
        if(sthor) inheritFactoryOwners(sthor,"GAWEAP");
        if(!sthor) {failed.insert("HX_EU_ARM_24");ok=false;}
    }
    return ok;
}

static bool unlockBuildingActive(BuildingClass* b) {
    return b && b->Type && b->IsAlive && b->Health>0 && b->IsOnMap && !b->InLimbo &&
        b->CurrentMission!=Mission::Construction && b->CurrentMission!=Mission::Selling &&
        !b->Deactivated;
}
static bool unlockHasBuilding(HouseClass* owner,std::initializer_list<const char*> ids) {
    if(!owner) return false;
    for(auto* b:owner->Buildings) if(unlockBuildingActive(b)) {
        const std::string_view model=b->Type->ID;
        for(const char* id:ids) if(model==id) return true;
    }
    return false;
}
static bool unlockHasPlatform(HouseClass* owner) {
    return unlockHasBuilding(owner,{"YAROCK",kCloneYarock});
}
static bool unlockHasBarracks(HouseClass* owner) {
    if(!owner) return false;
    for(auto* b:owner->Buildings)
        if(unlockBuildingActive(b) && !b->Type->Naval && b->Type->Factory==AbstractType::InfantryType) return true;
    return false;
}
static bool unlockHasHeavyFactory(HouseClass* owner) {
    if(!owner) return false;
    for(auto* b:owner->Buildings)
        if(unlockBuildingActive(b) && !b->Type->Naval && b->Type->Factory==AbstractType::UnitType) return true;
    return false;
}
// Heavy industry is any non-naval war factory (not a naval shipyard).

static bool unlockCloneLicense(int seat,TechnoTypeClass* t) {
    if(!gDriver || !t || seat<0 || seat>=int(gHouses.size())) return false;
    auto* house=gHouses[seat];
    const std::string_view id=t->ID;
    if(id==kCloneDnoa)
        return gDriver->current().unlocks(hex::House(seat),t->ID) && unlockHasBuilding(house,{"YAVULT"});
    if(id==kCloneYarock)
        return gDriver->current().unlocks(hex::House(seat),t->ID);
    if(id==kCloneLunr)
        return gDriver->current().unlocks(hex::House(seat),t->ID) &&
            unlockHasPlatform(house) && unlockHasBarracks(house);
    if(id==kCloneGrav)
        return gDriver->current().unlocks(hex::House(seat),t->ID) &&
            unlockHasPlatform(house) && unlockHasHeavyFactory(house);
    if(id==kCloneStatue)
        return gDriver->current().unlocks(hex::House(seat),t->ID) &&
            (seat<8 && gFrameFacts[seat].nodes[1]);
    if(id==kCloneShin || id==kCloneSThor)
        return gDriver->current().unlocks(hex::House(seat),t->ID) &&
            unlockHasBuilding(house,{"GAWEAP","GAWEAPB"}) && unlockHasBuilding(house,{"GATECH"});
    return false;
}

static std::array<TechnoTypeClass*,7> unlockCloneTypes() {
    return {TechnoTypeClass::Find(kCloneDnoa),TechnoTypeClass::Find(kCloneYarock),
        TechnoTypeClass::Find(kCloneLunr),TechnoTypeClass::Find(kCloneGrav),
        TechnoTypeClass::Find(kCloneStatue),TechnoTypeClass::Find(kCloneShin),
        TechnoTypeClass::Find(kCloneSThor)};
}
static std::array<int,8> unlockCameoMask{};
static std::array<unsigned,8> crossLicenseCameoMask{};
