// Card-specific production clones. Original DNOA/YAROCK/LUNR/GRAV/CAEAST02 types
// are never modified, so non-holders keep native rules and owner isolation.
static constexpr const char* kCloneDnoa="HXDNOA";
static constexpr const char* kCloneYarock="HXYAROCK";
static constexpr const char* kCloneLunr="HXLUNR";
static constexpr const char* kCloneGrav="HXGRAV";
static constexpr const char* kCloneStatue="HXCAE02";
static constexpr const char* kCloneShin="HXSHINBT";
static constexpr const char* kCloneSThor="HXSTHOR";
static constexpr const char* kCloneSmamm="HXSMAMM";
static constexpr const char* kClonePerun="HXPERUN";
static constexpr const char* kCloneCbris="HXCBRIS";
static constexpr const char* kCloneDhandL="HXDHANDL";
static constexpr const char* kCloneDhandR="HXDHANDR";
static constexpr const char* kDnoaBite="HXTRexBite";
static constexpr const char* kDnoaInfBite="HXTRexInfBite";
static constexpr const char* kDnoaAirburst="HXBaneInfBite";
static constexpr const char* kDnoaHealWeapon="HXBaneHeal";
static constexpr const char* kDnoaHealWarhead="HXDnoaHealWH";
static constexpr const char* kMindPaybackWH="HXMindCompensateWH";

static bool isUnlockCloneModel(std::string_view id) {
    return id==kCloneDnoa || id==kCloneYarock || id==kCloneLunr || id==kCloneGrav || id==kCloneStatue ||
           id==kCloneShin || id==kCloneSThor || id==kCloneSmamm || id==kClonePerun || id==kCloneCbris ||
           id==kCloneDhandL || id==kCloneDhandR;
}

// Universal neutral tech building unlocks (HX_U_BLD_01..13). Separate from the 12 unit clones so
// unit masks and license paths stay untouched. Clones keep native Power/weapons/effect keys.
struct TechBuildingCloneSpec {
    const char* id; const char* src; const char* image; const char* card;
    int cost, slot, frames, limit, techReq; const char* buildCat; bool baseDefense;
};
static constexpr TechBuildingCloneSpec kTechBuildingClones[] = {
    {"HXCAHMG","CAHMG","CAHMG","HX_U_BLD_01",600,1,480,0,1,"Combat",true},
    {"HXCASSAM","CASSAM","CASSAM","HX_U_BLD_01",750,2,600,0,1,"Combat",true},
    {"HXCACANN","CACANN","CACANN","HX_U_BLD_01",650,3,480,0,1,"Combat",true},
    {"HXCATUR","CATUR","CATUR","HX_U_BLD_02",1100,1,780,0,2,"Combat",true},
    {"HXCAART","CAART","CAART","HX_U_BLD_02",1600,2,1140,0,2,"Combat",true},
    {"HXCASAM","CASAM","CASAM","HX_U_BLD_02",1200,3,900,0,2,"Combat",true},
    {"HXCADEFB","CADEFB","CADEFB","HX_U_BLD_03",2200,1,1200,1,3,"Tech",false},
    {"HXCASTRF","CASTRF","CASTRF","HX_U_BLD_03",2200,2,1200,1,3,"Tech",false},
    {"HXCAPOWR","CAPOWR","CAPLANT","HX_U_BLD_04",750,1,540,0,2,"Power",false},
    {"HXCAOILD","CAOILD","CAOILD","HX_U_BLD_04",1500,2,600,6,2,"Tech",false},
    {"HXCANRCT","CANRCT","CANRCT","HX_U_BLD_05",800,1,900,2,3,"Power",false},
    {"HXCABANK","CABANK","CABANK","HX_U_BLD_05",3000,2,1200,6,3,"Tech",false},
    {"HXCASLAB","CASLAB","CASLAB","HX_U_BLD_06",1000,1,600,1,1,"Tech",false},
    {"HXCAFHOSP","CAFHOSP","CAFHOSP","HX_U_BLD_07",1200,1,660,2,2,"Tech",false},
    {"HXCAAERO","CAAERO","CAAERO","HX_U_BLD_08",1800,1,900,1,3,"Tech",false},
    {"HXCAACAD","CAACAD","CAACAD","HX_U_BLD_08",1800,2,900,1,3,"Tech",false},
    {"HXCAAIRP","CAAIRP","CAAIRF","HX_U_BLD_08",2000,3,1050,1,3,"Tech",false},
    {"HXCAMACH","CAMACH","CAMACH","HX_U_BLD_09",2200,1,780,2,2,"Tech",false},
    {"HXCADOCK","CADOCK","CADOCK","HX_U_BLD_10",1800,1,900,1,3,"Tech",false},
    {"HXCAHMCH","CAHMCH","CAHMCH","HX_U_BLD_10",2500,2,900,1,3,"Tech",false},
    {"HXCATPAD","CATPAD","CATPAD","HX_U_BLD_10",2500,3,1050,1,3,"Tech",false},
    {"HXCABUNK","CABUNK01","CABUNK01","HX_U_BLD_11",750,1,450,0,0,"Combat",true},
    {"HXCAFORT","CAFORT","CAFORT","HX_U_BLD_12",1800,1,840,0,0,"Combat",true},
    {"HXCASHLD","CASHLD","CASHLD","HX_U_BLD_13",1600,1,750,2,3,"Combat",true},
    {"HXCAMISL","CAMISL","CAMISL","HX_U_BLD_13",2500,2,1200,1,3,"Tech",false},
};
static bool isTechBuildingUnlockModel(std::string_view id) {
    for(const auto& s:kTechBuildingClones) if(id==s.id) return true;
    return false;
}
static int techBuildingLimitForId(std::string_view id) {
    for(const auto& s:kTechBuildingClones) if(id==s.id) return s.limit>0?s.limit:INT_MAX;
    return INT_MAX;
}
static int unlockCardValue(const char* card,int slot,int fallback) {
    if(gCatalog && gCatalog->all().count(card)) {
        const auto& p=gCatalog->at(card).base;
        const int value=slot==1?p.v1:slot==2?p.v2:slot==3?p.v3:slot==4?p.v4:slot==5?p.v5:p.v6;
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
    if(id==kCloneSmamm) return unlockCardValue("HX_S_EPIC_01",2,2700);
    if(id==kClonePerun) return unlockCardValue("HX_S_EPIC_02",2,2700);
    if(id==kCloneCbris) return unlockCardValue("HX_E_SPACE_01",2,1350);
    if(id==kCloneDhandL || id==kCloneDhandR) return unlockCardValue("HX_E_DHAND_01",2,1800);
    for(const auto& s:kTechBuildingClones) if(id==s.id) return unlockCardValue(s.card,s.slot,s.frames);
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
        const std::string shinCost=std::to_string(unlockCardValue("HX_PA_ROB_22",1,3200));
        UnitTypeClass* shin=nullptr;
        if(b0 && b0e && m0 && m0e && g0 && g0e) {
            shin=cloneUnlockIni<UnitTypeClass>(kCloneShin,"SHINBOT",{
                {"Image","SHINBOT"},{"UIName","NAME:SHINBOT"},{"Armor","r_heavy"},{"ImmuneToEMP","yes"},
                {"Strength",std::to_string(unlockCardValue("HX_PA_ROB_22",3,3000))},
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
        {"Strength",std::to_string(unlockCardValue("HX_EU_ARM_24",3,2000))},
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
        {"Cost",std::to_string(unlockCardValue("HX_EU_ARM_24",1,3000))},
        {"BuildTimeMultiplier","1.0"},{"Passengers",std::to_string(unlockCardValue("HX_EU_ARM_24",5,15))},{"SizeLimit","2"},{"TechLevel","11"},
        {"Prerequisite",""},{"BuildLimit","1"},{"Trainable","yes"},{"Factory","UnitType"},
            });
        }
        if(sthor) inheritFactoryOwners(sthor,"GAWEAP");
        if(!sthor) {failed.insert("HX_EU_ARM_24");ok=false;}
    }

    // Soviet general epic unlocks: SMAMM from coop Mad Monster map, PERUN from global PERUN.
    // Both use card-owned UnitType clones with Image pointing to original VXL art so native
    // SMAMM / PERUN and non-holder players keep their original rules and icons.
    const bool smammOn=gCatalog && gCatalog->all().count("HX_S_EPIC_01") && !gCatalog->at("HX_S_EPIC_01").deferred;
    const bool perunOn=gCatalog && gCatalog->all().count("HX_S_EPIC_02") && !gCatalog->at("HX_S_EPIC_02").deferred;
    if(smammOn) {
auto* wh_HXSMApocWH2=freshUnlockIni<WarheadTypeClass>("HXSMApocWH2", {
    {"Wall", "yes"},
    {"Wood", "yes"},
    {"Bright", "yes"},
    {"Verses", "100%,80%,60%,75%,100%,100%,100%,100%,70%,100%,100%"},
    {"AnimList", "APOCEXP"},
    {"InfDeath", "2"},
    {"CellSpread", ".9"},
    {"CLDisableRed", "true"},
    {"Conventional", "yes"},
    {"PercentAtMax", ".5"},
    {"CLDisableGreen", "true"},
    {"CombatLightSize", "120%"},
    {"WallAbsoluteDestroyer", "yes"},
});
auto* wh_HXSMApocWH2E=freshUnlockIni<WarheadTypeClass>("HXSMApocWH2E", {
    {"Wall", "yes"},
    {"Wood", "yes"},
    {"Bright", "yes"},
    {"Verses", "100%,80%,60%,75%,100%,100%,100%,100%,70%,100%,100%"},
    {"AnimList", "KTSTLEXP"},
    {"InfDeath", "2"},
    {"CellSpread", ".9"},
    {"CLDisableRed", "true"},
    {"Conventional", "yes"},
    {"PercentAtMax", ".5"},
    {"CLDisableGreen", "true"},
    {"CombatLightSize", "120%"},
    {"WallAbsoluteDestroyer", "yes"},
});
auto* wh_HXSMApocMissWH2=freshUnlockIni<WarheadTypeClass>("HXSMApocMissWH2", {
    {"Wall", "yes"},
    {"Wood", "yes"},
    {"Rocker", "no"},
    {"Sparky", "no"},
    {"Verses", "40%,40%,60%,75%,65%,50%,75%,80%,70%,70%,100%"},
    {"AnimList", "XGRYSML1,XGRYSML2,EXPLOSML,XGRYMED1,XGRYMED2,EXPLOMED,EXPLOLRG,TWLT070"},
    {"InfDeath", "2"},
    {"Tiberium", "yes"},
    {"CellSpread", ".5"},
    {"ProneDamage", "50%"},
    {"Conventional", "yes"},
    {"PercentAtMax", ".5"},
    {"WallAbsoluteDestroyer", "yes"},
});

auto* wp_HXSMAMMGun=freshUnlockIni<WeaponTypeClass>("HXSMAMMGun", {
    {"\"ROF\"", "\"80\""},
    {"\"Anim\"", "\"APOCMUZZLE_N,APOCMUZZLE_NE,APOCMUZZLE_E,APOCMUZZLE_SE,APOCMUZZLE_S,APOCMUZZLE_SW,APOCMUZZLE_W,APOCMUZZLE_NW\""},
    {"\"Burst\"", "\"2\""},
    {"\"Range\"", "\"8\""},
    {"\"Speed\"", "\"40\""},
    {"\"Bright\"", "\"yes\""},
    {"\"Damage\"", "\"130\""},
    {"\"Warhead\"", "\"HXSMApocWH2\""},
    {"\"Projectile\"", "\"CannonAbrams\""},
});
auto* wp_HXSMAMMGunE=freshUnlockIni<WeaponTypeClass>("HXSMAMMGunE", {
    {"\"ROF\"", "\"80\""},
    {"\"Anim\"", "\"VEMUZAPOC\""},
    {"\"Burst\"", "\"2\""},
    {"\"Range\"", "\"8\""},
    {"\"Speed\"", "\"40\""},
    {"\"Bright\"", "\"yes\""},
    {"\"Damage\"", "\"130\""},
    {"\"Warhead\"", "\"HXSMApocWH2E\""},
    {"\"Projectile\"", "\"CannonAbrams\""},
});
auto* wp_HXSMAMMStrike=freshUnlockIni<WeaponTypeClass>("HXSMAMMStrike", {
    {"\"ROF\"", "\"10\""},
    {"\"Anim\"", "\"APGUNFIRE\""},
    {"\"Burst\"", "\"2\""},
    {"\"Range\"", "\"8\""},
    {"\"Speed\"", "\"80\""},
    {"\"Damage\"", "\"75\""},
    {"\"Warhead\"", "\"HXSMApocMissWH2\""},
    {"\"Projectile\"", "\"MTStrike\""},
});
auto* wp_HXSMAMMStrikeE=freshUnlockIni<WeaponTypeClass>("HXSMAMMStrikeE", {
    {"\"ROF\"", "\"10\""},
    {"\"Anim\"", "\"APGUNFIRE\""},
    {"\"Burst\"", "\"2\""},
    {"\"Range\"", "\"8\""},
    {"\"Speed\"", "\"80\""},
    {"\"Damage\"", "\"75\""},
    {"\"Warhead\"", "\"HXSMApocMissWH2\""},
    {"\"Projectile\"", "\"MTStrikeE\""},
});

        const bool depsOk=wh_HXSMApocWH2 && wh_HXSMApocWH2E && wh_HXSMApocMissWH2 &&
            wp_HXSMAMMGun && wp_HXSMAMMGunE && wp_HXSMAMMStrike && wp_HXSMAMMStrikeE &&
            validUnlockIniType(WeaponTypeClass::Find("ApocMissile")) &&
            validUnlockIniType(WeaponTypeClass::Find("ApocMissileE")) &&
            validUnlockIniType(WeaponTypeClass::Find("UnitDeathWeapon"));
        UnitTypeClass* smamm=nullptr;
        if(depsOk) {
smamm=freshUnlockIni<UnitTypeClass>(kCloneSmamm,{
    {"ROT", "5"},
    {"Cost", std::to_string(unlockCardValue("HX_S_EPIC_01",3,3500))},
    {"Name", "Super Apocalypse Tank"},
    {"Size", "6"},
    {"Armor", "apoc"},
    {"Image", "SMAMM"},
    {"Sight", "10"},
    {"Speed", "6"},
    {"Crewed", "no"},
    {"Points", "75"},
    {"RateUp", "1"},
    {"Stage1", "200"},
    {"Stage2", "300"},
    {"Stage3", "340"},
    {"Turret", "yes"},
    {"UIName", "NAME:SMAMM"},
    {"Weight", "9999"},
    {"Crusher", "yes"},
    {"IFVMode", "9"},
    {"Primary", "HXSMAMMGun"},
    {"Soylent", "1500"},
    {"Weapon1", "HXSMAMMGun"},
    {"Weapon2", "ApocMissile"},
    {"Weapon3", "HXSMAMMStrike"},
    {"Weapon4", "ApocMissile"},
    {"Weapon5", "HXSMAMMStrike"},
    {"Weapon6", "ApocMissile"},
    {"Category", "AFV"},
    {"DieSound", "GenVehicleDie"},
    {"Explodes", "yes"},
    {"RateDown", "10"},
    {"Strength", std::to_string(unlockCardValue("HX_S_EPIC_01",1,3000))},
    {"FireAngle", "0"},
    {"Locomotor", "{4A582741-9839-11d1-B709-00A024DDAFD1}"},
    {"MaxDebris", "6"},
    {"MinDebris", "4"},
    {"MoveSound", "ApocalypseMoveStart"},
    {"Secondary", "ApocMissile"},
    {"SpeedType", "Hover"},
    {"TechLevel", "11"},
    {"VoiceMove", "ApocalypseMove"},
    {"Bunkerable", "no"},
    {"CrushSound", "TankCrush"},
    {"IsGattling", "yes"},
    {"Selectable", "yes"},
    {"Accelerates", "true"},
    {"CrateGoodie", "no"},
    {"DamageSound", "VehicleDamagedHeavy"},
    {"DeathWeapon", "UnitDeathWeapon"},
    {"EliteStage1", "200"},
    {"EliteStage2", "300"},
    {"EliteStage3", "340"},
    {"ImmuneToEMP", "yes"},
    {"SelfHealing", "yes"},
    {"ThreatPosed", "40"},
    {"TurretCount", "1"},
    {"VoiceAttack", "ApocalypseAttackCommand"},
    {"VoiceSelect", "ApocalypseSelect"},
    {"WeaponCount", "6"},
    {"ElitePrimary", "HXSMAMMGunE"},
    {"EliteWeapon1", "HXSMAMMGunE"},
    {"EliteWeapon2", "ApocMissileE"},
    {"EliteWeapon3", "HXSMAMMStrikeE"},
    {"EliteWeapon4", "ApocMissileE"},
    {"EliteWeapon5", "HXSMAMMStrikeE"},
    {"EliteWeapon6", "ApocMissileE"},
    {"MovementZone", "AmphibiousDestroyer"},
    {"Parasiteable", "no"},
    {"WeaponStages", "3"},
    {"ZFudgeColumn", "9"},
    {"ZFudgeTunnel", "15"},
    {"AirRangeBonus", "1"},
    {"CanBeReversed", "no"},
    {"EMP.Threshold", "no"},
    {"VoiceFeedback", ""},
    {"DetectDisguise", "yes"},
    {"EliteAbilities", "SELF_HEAL,FIREPOWER,FASTER"},
    {"Gattling.Cycle", "yes"},
    {"OpportunityFire", "yes"},
    {"ProtectedDriver", "yes"},
    {"CanPassiveAquire", "yes"},
    {"SlowdownDistance", "1"},
    {"VeteranAbilities", "STRONGER"},
    {"AccelerationFactor", "1"},
    {"AttachEffect.Delay", "640"},
    {"OmniCrushResistant", "yes"},
    {"DeaccelerationFactor", "0"},
    {"AttachEffect.Duration", "72"},
    {"Chronoshift.Crushable", "no"},
    {"DamageParticleSystems", "SparkSys,SmallGreySSys"},
    {"IsSelectableCombatant", "yes"},
    {"AttachEffect.Animation", "DRAKRING"},
    {"AllowedToStartInMultiplayer", "no"},
    {"AttachEffect.PenetratesIronCurtain", "yes"},
    {"Prerequisite", ""},
    {"BuildTimeMultiplier", "1.0"},
    {"Factory", "UnitType"},
    {"Trainable", "yes"},
});
        }
        if(smamm) inheritFactoryOwners(smamm,"NAWEAP");
        if(!smamm) {failed.insert("HX_S_EPIC_01");ok=false;}
    }
    if(perunOn) {
        const bool depsOk=validUnlockIniType(WeaponTypeClass::Find("PerunBolt")) &&
            validUnlockIniType(WeaponTypeClass::Find("PerunBoltE"));
        UnitTypeClass* perun=depsOk?cloneUnlockIni<UnitTypeClass>(kClonePerun,"PERUN",{
            {"Armor","f_gotter"},{"Image","PERUN"},{"UIName","NAME:PERUN"},
            {"Strength",std::to_string(unlockCardValue("HX_S_EPIC_02",1,2000))},
            {"Cost",std::to_string(unlockCardValue("HX_S_EPIC_02",3,3000))},
            {"TechLevel","11"},{"Prerequisite",""},{"BuildLimit","1"},{"BuildTimeMultiplier","1.0"},
            {"Factory","UnitType"},{"Trainable","yes"},{"Selectable","yes"},{"IsSelectableCombatant","yes"}
        }):nullptr;
        if(perun) inheritFactoryOwners(perun,"NAWEAP");
        if(!perun) {failed.insert("HX_S_EPIC_02");ok=false;}
    }

    // Epsilon general unlocks: CBRIS infantry in barracks, DHANDL + DHANDR left/right pair in war factory.
    const bool cbrisOn=gCatalog && gCatalog->all().count("HX_E_SPACE_01") && !gCatalog->at("HX_E_SPACE_01").deferred;
    const bool dhandOn=gCatalog && gCatalog->all().count("HX_E_DHAND_01") && !gCatalog->at("HX_E_DHAND_01").deferred;
    if(cbrisOn) {
        const bool depsOk=validUnlockIniType(WeaponTypeClass::Find("SpaceComEMP")) &&
            validUnlockIniType(WeaponTypeClass::Find("SpaceComBeam"));
        auto* cbris=depsOk?cloneUnlockIni<InfantryTypeClass>(kCloneCbris,"CBRIS",{
            {"Image","CBRIS"},{"UIName","NAME:CBRIS"},
            {"Strength",std::to_string(unlockCardValue("HX_E_SPACE_01",1,500))},
            {"TechLevel","11"},{"Prerequisite",""},{"BuildLimit","1"},{"BuildTimeMultiplier","1.0"},
            {"Factory","InfantryType"},{"Trainable","yes"},{"Selectable","yes"},{"IsSelectableCombatant","yes"}
        }):nullptr;
        if(cbris) inheritFactoryOwners(cbris,"YABRCK");
        if(!cbris) {failed.insert("HX_E_SPACE_01");ok=false;}
    }
    if(dhandOn) {
        const bool depsOk=validUnlockIniType(WeaponTypeClass::Find("DeathBolt")) &&
            validUnlockIniType(WeaponTypeClass::Find("DeathBoltAA"));
        UnitTypeClass* dhandL=nullptr;
        UnitTypeClass* dhandR=nullptr;
        if(depsOk) {
            dhandL=cloneUnlockIni<UnitTypeClass>(kCloneDhandL,"DHANDL",{
    {"RateUp", "1"},
    {"Stage1", "1"},
    {"Stage2", "2"},
    {"Stage3", "3"},
    {"Stage4", "4"},
    {"Stage5", "5"},
    {"Weapon1", "DeathBolt"},
    {"Weapon2", "DeathBoltAA"},
    {"Weapon3", "DeathBolt"},
    {"Weapon4", "DeathBoltAA"},
    {"Weapon5", "DeathBolt"},
    {"Weapon6", "DeathBoltAA"},
    {"Weapon7", "DeathBolt"},
    {"Weapon8", "DeathBoltAA"},
    {"Weapon9", "DeathBolt"},
    {"RateDown", "1"},
    {"Weapon10", "DeathBoltAA"},
    {"IsGattling", "yes"},
    {"EliteStage1", "1"},
    {"EliteStage2", "2"},
    {"EliteStage3", "3"},
    {"EliteStage4", "4"},
    {"EliteStage5", "5"},
    {"WeaponCount", "10"},
    {"EliteWeapon1", "DeathBolt"},
    {"EliteWeapon2", "DeathBoltAA"},
    {"EliteWeapon3", "DeathBolt"},
    {"EliteWeapon4", "DeathBoltAA"},
    {"EliteWeapon5", "DeathBolt"},
    {"EliteWeapon6", "DeathBoltAA"},
    {"EliteWeapon7", "DeathBolt"},
    {"EliteWeapon8", "DeathBoltAA"},
    {"EliteWeapon9", "DeathBolt"},
    {"WeaponStages", "5"},
    {"EliteWeapon10", "DeathBoltAA"},
                {"Armor","f_gotter"},{"Image","DHANDL"},{"UIName","NAME:DHANDL"},
                {"Strength",std::to_string(unlockCardValue("HX_E_DHAND_01",1,2000))},
                {"Cost",std::to_string(unlockCardValue("HX_E_DHAND_01",3,2000))},
                {"TechLevel","11"},{"Prerequisite",""},{"BuildLimit","1"},{"BuildTimeMultiplier","1.0"},
                {"Factory","UnitType"},{"Trainable","yes"},{"Selectable","yes"},{"IsSelectableCombatant","yes"}
            });
            dhandR=cloneUnlockIni<UnitTypeClass>(kCloneDhandR,"DHANDR",{
    {"RateUp", "1"},
    {"Stage1", "1"},
    {"Stage2", "2"},
    {"Stage3", "3"},
    {"Stage4", "4"},
    {"Stage5", "5"},
    {"Weapon1", "DeathBolt"},
    {"Weapon2", "DeathBoltAA"},
    {"Weapon3", "DeathBolt"},
    {"Weapon4", "DeathBoltAA"},
    {"Weapon5", "DeathBolt"},
    {"Weapon6", "DeathBoltAA"},
    {"Weapon7", "DeathBolt"},
    {"Weapon8", "DeathBoltAA"},
    {"Weapon9", "DeathBolt"},
    {"RateDown", "1"},
    {"Weapon10", "DeathBoltAA"},
    {"IsGattling", "yes"},
    {"EliteStage1", "1"},
    {"EliteStage2", "2"},
    {"EliteStage3", "3"},
    {"EliteStage4", "4"},
    {"EliteStage5", "5"},
    {"WeaponCount", "10"},
    {"EliteWeapon1", "DeathBolt"},
    {"EliteWeapon2", "DeathBoltAA"},
    {"EliteWeapon3", "DeathBolt"},
    {"EliteWeapon4", "DeathBoltAA"},
    {"EliteWeapon5", "DeathBolt"},
    {"EliteWeapon6", "DeathBoltAA"},
    {"EliteWeapon7", "DeathBolt"},
    {"EliteWeapon8", "DeathBoltAA"},
    {"EliteWeapon9", "DeathBolt"},
    {"WeaponStages", "5"},
    {"EliteWeapon10", "DeathBoltAA"},
                {"Armor","f_gotter"},{"Image","DHANDR"},{"UIName","NAME:DHANDR"},
                {"Strength",std::to_string(unlockCardValue("HX_E_DHAND_01",1,2000))},
                {"Cost",std::to_string(unlockCardValue("HX_E_DHAND_01",3,2000))},
                {"TechLevel","11"},{"Prerequisite",""},{"BuildLimit","1"},{"BuildTimeMultiplier","1.0"},
                {"Factory","UnitType"},{"Trainable","yes"},{"Selectable","yes"},{"IsSelectableCombatant","yes"}
            });
        }
        if(dhandL) inheritFactoryOwners(dhandL,"YAWEAP");
        if(dhandR) inheritFactoryOwners(dhandR,"YAWEAP");
        if(!dhandL || !dhandR) {failed.insert("HX_E_DHAND_01");ok=false;}
    }


    // Universal tech building clones (25 types). Source INI keys (Power, weapons, TurretAnim, Superweapon,
    // Periodic cash, SelfHeal, Academy.*, SecretLab and occupant keys are inherited.
    // Factory-built clones need no engineer and never pay a capture bonus.
    for(const auto& s:kTechBuildingClones) {
        auto* b=cloneUnlockIni<BuildingTypeClass>(s.id,s.src,{
            {"Image",s.image},{"TechLevel","11"},{"Prerequisite",""},
            {"Cost",std::to_string(s.cost)},{"BuildLimit",std::to_string(s.limit)},
            {"BuildTimeMultiplier","1.0"},{"BuildCat",s.buildCat},
            {"IsBaseDefense",s.baseDefense?"yes":"no"},{"BaseNormal","no"},
            {"NeedsEngineer","no"},{"ProduceCashStartup","0"},
            {"Unsellable","no"},{"Insignificant","no"},{"Nominal","no"},
            {"Selectable","yes"},{"IsSelectableCombatant","yes"},
            {"AIBuildThis","no"},{"AllowedToStartInMultiplayer","no"}});
        if(b) {
            inheritFactoryOwners(b,"GACNST");
            inheritFactoryOwners(b,"NACNST");
            inheritFactoryOwners(b,"YACNST");
            inheritFactoryOwners(b,"FACNST");
        } else { failed.insert(s.card); ok=false; }
    }
    return ok;
}

static bool unlockBuildingActive(BuildingClass* b) {
    return b && b->Type && b->IsAlive && b->Health>0 && b->IsOnMap && !b->InLimbo &&
        b->CurrentMission!=Mission::Construction && b->CurrentMission!=Mission::Selling &&
        !b->Deactivated;
}
// Native AI owns payouts and restarts. Never reset a ticking, elapsed or paused timer.
static void startTechBuildingIncome(BuildingClass* b) {
    if(!b->Type || b->Type->ProduceCashAmount<=0 || b->Type->ProduceCashDelay<=0 ||
       b->CashProductionTimer.HasStarted() || !unlockBuildingActive(b)) return;
    const std::string_view id=b->Type->ID;
    if(id=="HXCAOILD" || id=="HXCABANK")
        b->CashProductionTimer.Start(b->Type->ProduceCashDelay);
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
static bool unlockHasEpsilonT3(HouseClass* owner) {
    if(!owner) return false;
    for(auto* b:owner->Buildings)
        if(unlockBuildingActive(b) && b->Type && std::string_view(b->Type->ID)=="YATECH") {
            for(auto* upgrade:b->Upgrades) if(upgrade) {
                const std::string_view uid=upgrade->ID;
                if(uid=="YAPVLT" || uid=="YACVLT" || uid=="YAGVLT") return true;
            }
        }
    return false;
}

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
    if(id==kCloneSmamm || id==kClonePerun)
        return gDriver->current().unlocks(hex::House(seat),t->ID) &&
            unlockHasBuilding(house,{"NAWEAP","NAWEAPB"}) &&
            unlockHasBuilding(house,{"NATECHR","NATEK","NATECHC"});
    if(id==kCloneCbris)
        return gDriver->current().unlocks(hex::House(seat),t->ID) &&
            unlockHasBuilding(house,{"YABRCK"}) && unlockHasEpsilonT3(house);
    if(id==kCloneDhandL || id==kCloneDhandR)
        return gDriver->current().unlocks(hex::House(seat),t->ID) &&
            unlockHasBuilding(house,{"YAWEAP","YAWEAPB"}) && unlockHasEpsilonT3(house);
    return false;
}

static bool unlockHasConyard(HouseClass* owner) {
    if(!owner) return false;
    for(auto* b:owner->Buildings)
        if(unlockBuildingActive(b) && b->Type && b->Type->Factory==AbstractType::BuildingType) return true;
    return false;
}
static bool techBuildingUnlockLicense(int seat,TechnoTypeClass* t) {
    if(!gDriver || !t || seat<0 || seat>=int(gHouses.size())) return false;
    auto* house=gHouses[seat];
    if(!gDriver->current().unlocks(hex::House(seat),t->ID) || !unlockHasConyard(house)) return false;
    for(const auto& s:kTechBuildingClones) {
        if(std::strcmp(t->ID,s.id)!=0) continue;
        if(s.techReq==1) return unlockHasBarracks(house);
        if(s.techReq==2) return seat<8 && gFrameFacts[seat].nodes[0];
        if(s.techReq==3) return seat<8 && gFrameFacts[seat].nodes[1];
        return true;
    }
    return false;
}

static std::array<TechnoTypeClass*,12> unlockCloneTypes(auto find) {
    return {find(kCloneDnoa),find(kCloneYarock),find(kCloneLunr),find(kCloneGrav),
        find(kCloneStatue),find(kCloneShin),find(kCloneSThor),find(kCloneSmamm),find(kClonePerun),
        find(kCloneCbris),find(kCloneDhandL),find(kCloneDhandR)};
}
static std::array<int,8> unlockCameoMask{};
static std::array<std::uint64_t,8> techBuildingCameoMask{};
static std::array<unsigned,8> crossLicenseCameoMask{};
