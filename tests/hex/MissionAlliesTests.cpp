// Test the actual campaign adapter. Only the YR objects and native event
// sources are substitutes. All card and refund values come from HEXCore.ini.
#include "hex/integration/AlliedRules.h"
#include "hex/core/CardSession.h"
#include <algorithm>
#include <bit>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <locale>
#include <sstream>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x); std::exit(1); } } while(0)

namespace {
enum class AbstractType { Unit, Building, Infantry, Aircraft };
enum class Mission { Guard, Sleep };
struct HouseClass {
    inline static HouseClass* CurrentPlayer=nullptr;
    int ArrayIndex;
    bool IsHumanPlayer=false, neutral=false, RecheckPower=false;
    HouseClass* ally=nullptr;
    bool observer=false;
    bool IsObserver() const {return observer;}
    bool IsNeutral() const {return neutral;}
    bool IsAlliedWith(HouseClass* h) const {return h==ally;}
};
HouseClass player{0,true}, enemy{1}, ally{2}, neutral{3,false,true};
std::vector<HouseClass*> gHouses{&player};
struct TypeDef {
    const char* ID;
    bool LegalTarget=true, Trainable=true;
    int PowerBonus=0;
    int Ammo=0, EmptyReload=0;
};
struct Veteran {
    float Veterancy=0;
    bool IsRookie() const {return Veterancy>=0 && Veterancy<1;}
    void SetVeteran() {Veterancy=1;}
};
struct TechnoClass {
    inline static std::vector<TechnoClass*> Array;
    hex::Key UniqueID;
    TypeDef model;
    AbstractType kind;
    HouseClass* Owner=&player;
    TechnoClass* Transporter=nullptr;
    Veteran Veterancy;
    Mission CurrentMission=Mission::Guard;
    int Value=0;
    bool Deactivated=false, IsAlive=true, InLimbo=false, MindControlledByAUnit=false;
    bool MindControlledByHouse=false, MindControlledBy=false, protectedObject=false;
    bool emp=false, airborne=false, visible=true;
    int Ammo=0;
    struct Timer {
        int TimeLeft=0, elapsed=0;
        bool running=true;
        bool IsTicking() const {return running;}
        int GetTimeLeft() const {return std::max(0,TimeLeft-elapsed);}
    } ReloadTimer;
    AbstractType WhatAmI() const {return kind;}
    TypeDef* GetTechnoType() {return &model;}
    bool IsUnderEMP() const {return emp;}
    bool IsInAir() const {return airborne;}
    bool IsClearlyVisibleTo(HouseClass*) const {return visible;}
    struct Cell {int X,Y;};
    Cell GetMapCoords() const {return {12,30};}
    void MarkForRedraw() {}
};
struct FootClass : TechnoClass {double SpeedMultiplier=1;};
struct BuildingTypeClass : TypeDef {
    static BuildingTypeClass* Find(const char* id) {
        static BuildingTypeClass turbine{{"GAPOWRUP",true,false,150}};
        return std::string_view(id)==turbine.ID ? &turbine : nullptr;
    }
};
struct BuildingClass : TechnoClass {
    TypeDef* Type=&model;
    BuildingTypeClass* Upgrades[3]{};
    bool paid=true;
};
struct WarheadTypeClass {const char* ID;};
struct BulletTypeClass {bool AA=true;};
struct BulletClass {
    TechnoClass* Target;
    BulletTypeClass* Type;
    WarheadTypeClass* WH;
    int Health=60;
    void* WeaponType=this;
};
struct SuperClass {HouseClass* Owner; TypeDef* Type; bool IsPresent=true, IsReady=true, IsSuspended=false;};
namespace UnitHealth {
bool alive(TechnoClass* u) {return u && u->IsAlive;}
}
bool usable(TechnoClass* u) {return UnitHealth::alive(u) && !u->InLimbo;}
bool operational(BuildingClass* b) {return usable(b) && !b->Deactivated;}
bool missionPaidBuilding(BuildingClass* b) {return b->paid;}
bool missionControlled(TechnoClass* u) {
    return u && u->Owner==HouseClass::CurrentPlayer && u->Owner==&player && !u->MindControlledBy &&
        !u->MindControlledByAUnit && !u->MindControlledByHouse;
}
bool missionExcluded(TechnoClass* u) {return !u || u->protectedObject;}
bool missionOwned(TechnoClass* u) {
    return missionControlled(u) && !missionExcluded(u) && (!u->Transporter || missionControlled(u->Transporter));
}
bool missionCardApplies(const std::string&, TechnoClass* u) {return missionOwned(u);}
struct MissionProduction {
    TechnoClass* paid=nullptr;
    int paidHero(TechnoClass* u) const {return u==paid ? u->Value : 0;}
};
struct Driver {
    hex::Match match;
    hex::HouseState state;
    hex::Frame now=400;
    const Driver& current() const {return *this;}
    bool enabled() const {return true;}
    const hex::Match& matchConfig() const {return match;}
    const hex::HouseState& view(int) const {return state;}
    hex::Frame frame() const {return now;}
    void choose(const char* card) {
        state.grants={{1,card,now}};
        match.campaignRounds={{card}};
    }
};
std::unique_ptr<Driver> gDriver=std::make_unique<Driver>();
std::shared_ptr<hex::Catalog> gCatalog;
#include "hex/starfall/MissionAllies.inc"

MissionAllies cold(const MissionAllies& source) {
    const auto data=source.save();
    CHECK(!data.empty());
    MissionAllies loaded;
    CHECK(loaded.load(data) && loaded.save()==data);
    CHECK(!loaded.load(data.substr(0,data.size()-1)) && loaded.save()==data);
    return loaded;
}

void veterans() {
    TechnoClass rookie{1,{"GGI"},AbstractType::Infantry};
    TechnoClass elite{2,{"E1"},AbstractType::Infantry};
    TechnoClass ai{3,{"E1"},AbstractType::Infantry,&ally};
    TechnoClass queued{4,{"E1"},AbstractType::Infantry};
    TechnoClass carrier{5,{"FV"},AbstractType::Unit,&enemy};
    TechnoClass passenger{6,{"E1"},AbstractType::Infantry,&player,&carrier};
    rookie.Veterancy.Veterancy=.25f; elite.Veterancy.Veterancy=2; queued.InLimbo=true;
    TechnoClass::Array={&rookie,&elite,&ai,&queued,&passenger};
    MissionAllies effects;
    gDriver->choose("HX_A_INF_03");
    effects.tick(400);
    CHECK(rookie.Veterancy.Veterancy==1 && elite.Veterancy.Veterancy==2);
    CHECK(ai.Veterancy.Veterancy==0 && queued.Veterancy.Veterancy==0 && passenger.Veterancy.Veterancy==0);
    auto loaded=cold(effects);
    rookie.Veterancy.Veterancy+=.125f;
    CHECK(!loaded.load(effects.save()+"junk"));
    rookie.Owner=&enemy;
    loaded.revokeIfLost(&rookie);
    CHECK(rookie.Veterancy.Veterancy==.375f);
    rookie.Owner=&player;
    queued.InLimbo=false;
    loaded.tick(401); loaded.tick(402);
    CHECK(rookie.Veterancy.Veterancy==1 && queued.Veterancy.Veterancy==1);
    rookie.MindControlledByHouse=true;
    loaded.revokeIfLost(&rookie); loaded.revokeIfLost(&rookie);
    CHECK(rookie.Veterancy.Veterancy==.375f);
    gDriver->choose("HX_U_STR_24");
    CHECK(!loaded.crush(&rookie) && !loaded.crush(&passenger) && !loaded.crush(&ai));
    CHECK(loaded.crush(&elite));
    elite.protectedObject=true;
    CHECK(!loaded.crush(&elite));
    std::puts("PASS allies: reversible promotions, AI and carrier isolation, crush exclusions");
}

void turbines() {
    BuildingClass plant{{12,{"GAPOWR",true,false,200},AbstractType::Building}};
    BuildingClass old{{13,{"GAPOWR",true,false,200},AbstractType::Building}};
    TechnoClass::Array={&plant,&old};
    MissionAllies effects;
    gDriver->choose("HX_A_BLD_01");
    old.paid=false;
    effects.built(&old);
    effects.built(&plant); effects.built(&plant);
    CHECK(effects.power(&old,200)==200 && effects.power(&plant,200)==350);
    CHECK(effects.power(&plant,100)==175 && effects.power(&plant,0)==0 && !plant.Upgrades[0]);
    auto loaded=cold(effects);
    plant.Owner=&enemy;
    loaded.revokeIfLost(&plant);
    CHECK(loaded.power(&plant,200)==200);
    loaded=cold(loaded);
    plant.Owner=&player;
    CHECK(loaded.power(&plant,200)==350);
    plant.Upgrades[0]=BuildingTypeClass::Find("GAPOWRUP");
    CHECK(loaded.power(&plant,350)==350);
    loaded.destroyed(&plant,nullptr);
    plant.Upgrades[0]=nullptr;
    CHECK(loaded.power(&plant,200)==200);
    std::puts("PASS allies: new paid plants only, no physical upgrades or duplicate power");
}

void aviation() {
    TechnoClass gun{23,{"AERO"},AbstractType::Unit};
    TechnoClass plane{24,{"HBIRD"},AbstractType::Aircraft};
    TechnoClass target{25,{"ZEP"},AbstractType::Unit,&enemy};
    TechnoClass second{26,{"ORCA"},AbstractType::Aircraft,&enemy};
    target.airborne=second.airborne=true;
    TechnoClass::Array={&gun,&plane,&target,&second};
    MissionAllies effects;
    WarheadTypeClass aa{"AeroblazeWH"};
    BulletTypeClass missile;
    BulletClass shot{&target,&missile,&aa};
    gDriver->choose("HX_US_ARM_02");
    effects.prepareShot(&gun,&shot,0);
    CHECK(effects.extraShots(&gun,0)==0);
    effects.prepareShot(&gun,&shot,1);
    CHECK(effects.extraShots(&gun,1)==1 && effects.extraTarget(&gun,&second));
    CHECK(!effects.extraTarget(&gun,&target)); // no double shot on the primary target
    second.Owner=&ally; CHECK(!effects.extraTarget(&gun,&second));
    second.Owner=&neutral; CHECK(!effects.extraTarget(&gun,&second));
    second.Owner=&enemy; second.protectedObject=true; CHECK(!effects.extraTarget(&gun,&second));
    second.protectedObject=false; second.visible=false; CHECK(!effects.extraTarget(&gun,&second));
    second.visible=true;
    gun.MindControlledByAUnit=true; CHECK(!effects.extraTarget(&gun,&second));
    gun.MindControlledByAUnit=false; gun.model.ID="AERO2"; aa.ID="AeroblazeSniperWH";
    effects.prepareShot(&gun,&shot,1); CHECK(effects.extraShots(&gun,1)==1);
    CHECK(cold(effects).extraShots(&gun,1)==0);
    gDriver->choose("HX_A_AIR_01");
    CHECK(!effects.extraShots(&gun,1));
    CHECK(effects.aircraft(&plane) && effects.damage(100,&plane,&target,&aa,&player)==115);
    target.airborne=false; CHECK(effects.damage(100,&plane,&target,&aa,&player)==100);
    plane.Owner=&ally; target.airborne=true;
    CHECK(!effects.aircraft(&plane) && effects.damage(100,&plane,&target,&aa,&ally)==100);
    std::puts("PASS allies: AERO forms, real second target guard, anti-air damage");
}

void magazines() {
    TechnoClass tank{61,{"ABRM",true,true,0,1,75},AbstractType::Unit};
    TechnoClass artillery{62,{"BASS",true,true,0,1,300},AbstractType::Unit};
    TechnoClass target{63,{"HTNK"},AbstractType::Unit,&enemy};
    TechnoClass ai{64,tank.model,AbstractType::Unit,&ally};
    TechnoClass::Array={&tank,&artillery,&target,&ai};
    WarheadTypeClass cannon{"AbramsCannonWH"}, laser{"AbramsLaserWH"}, strike{"AthenaStrikeWH"};
    BulletTypeClass shell{false};
    BulletClass shot{&target,&shell,&cannon};
    MissionAllies effects;
    gDriver->choose("HX_US_ARM_01");
    gDriver->now=400;
    tank.ReloadTimer.TimeLeft=ai.ReloadTimer.TimeLeft=75;
    // No retroactive speedup on a pre-existing order, a teammate, or a fake shot.
    effects.tick(400);
    CHECK(tank.ReloadTimer.GetTimeLeft()==75);
    effects.prepareShot(&ai,&shot,0); effects.shotCommitted(&ai);
    effects.prepareShot(&tank,&shot,1); effects.shotCommitted(&tank);
    shot.WH=&laser;
    effects.prepareShot(&tank,&shot,0); effects.shotCommitted(&tank);
    CHECK(ai.ReloadTimer.GetTimeLeft()==75 && tank.ReloadTimer.GetTimeLeft()==75);
    shot.WH=&cannon;
    effects.prepareShot(&tank,&shot,0);
    CHECK(effects.save().empty()); // incomplete native launch
    effects.shotCommitted(&tank);
    CHECK(tank.ReloadTimer.GetTimeLeft()==68);
    effects.shotCommitted(&tank); effects.tick(401);
    CHECK(tank.ReloadTimer.GetTimeLeft()==68);
    shot.WH=&laser;
    effects.prepareShot(&tank,&shot,1); effects.shotCommitted(&tank);
    CHECK(tank.ReloadTimer.GetTimeLeft()==68);
    tank.ReloadTimer.elapsed=10;
    const auto data=effects.save();
    auto loaded=cold(effects);
    CHECK(tank.ReloadTimer.GetTimeLeft()==58);
    tank.ReloadTimer.elapsed=11;
    CHECK(!loaded.load(data)); // different native timer, no mutation
    tank.Owner=&enemy;
    loaded.revokeIfLost(&tank); loaded.revokeIfLost(&tank);
    CHECK(tank.ReloadTimer.GetTimeLeft()==64);
    tank.Owner=&player;
    loaded.tick(402);
    CHECK(tank.ReloadTimer.GetTimeLeft()==64); // no second application on return
    tank.ReloadTimer.elapsed=0;
    tank.ReloadTimer.TimeLeft=75;
    shot.WH=&cannon;
    loaded.prepareShot(&tank,&shot,0); loaded.shotCommitted(&tank);
    CHECK(tank.ReloadTimer.TimeLeft==68);
    tank.ReloadTimer.TimeLeft=33; // a script installed its own reload after our shot
    tank.Owner=&enemy;
    loaded.revokeIfLost(&tank);
    CHECK(tank.ReloadTimer.GetTimeLeft()==33);
    tank.Owner=&player;
    shot.WH=&cannon;
    loaded.prepareShot(&tank,&shot,0); loaded.shotCommitted(&tank); loaded.tick(403);
    CHECK(tank.ReloadTimer.GetTimeLeft()==33); // preserve script timers
    // A delayed engine reload still gets exactly one reduction on the next frame.
    gDriver->choose("HX_US_ARM_03");
    artillery.Ammo=1; shot.WH=&strike;
    loaded.prepareShot(&artillery,&shot,0); loaded.shotCommitted(&artillery);
    artillery.Ammo=0; artillery.ReloadTimer.TimeLeft=300; artillery.ReloadTimer.elapsed=1;
    loaded.tick(404);
    CHECK(artillery.ReloadTimer.GetTimeLeft()==149);
    loaded=cold(loaded); loaded.tick(405);
    CHECK(artillery.ReloadTimer.GetTimeLeft()==149);
    artillery.MindControlledByAUnit=true;
    loaded.revokeIfLost(&artillery);
    CHECK(artillery.ReloadTimer.GetTimeLeft()==299);
    artillery.MindControlledByAUnit=false;
    artillery.ReloadTimer.elapsed=0;
    loaded.prepareShot(&artillery,&shot,0); loaded.shotCommitted(&artillery);
    CHECK(artillery.ReloadTimer.GetTimeLeft()==150);
    artillery.Ammo=1; artillery.ReloadTimer.TimeLeft=0;
    loaded.tick(406);
    CHECK(loaded.save()=="MAL1 0 0\n" && loaded.load("MAL1 0 0\n"));
    std::puts("PASS allies: primary ammo timers, secondary isolation, late publication, cold loads and transfer");
}

void tracking() {
    TechnoClass bass{31,{"BASS"},AbstractType::Unit};
    TechnoClass target{32,{"HTNK"},AbstractType::Unit,&enemy};
    FootClass slow{{33,{"KTNK"},AbstractType::Unit},.45};
    TechnoClass::Array={&bass,&target,&slow};
    MissionAllies effects;
    gDriver->choose("HX_US_ARM_03");
    TypeDef swType{"MercurySpecial"};
    SuperClass sw{&ally,&swType};
    WarheadTypeClass wh{"AthenaStrikeWH"};
    effects.powerCast(&sw); CHECK(effects.damage(100,&bass,&target,&wh,&player)==100);
    sw.Owner=&player; sw.IsReady=false; effects.powerCast(&sw);
    CHECK(effects.damage(100,&bass,&target,&wh,&player)==100);
    sw.IsReady=true; sw.IsSuspended=true; effects.powerCast(&sw);
    CHECK(effects.damage(100,&bass,&target,&wh,&player)==100);
    sw.IsSuspended=false; sw.IsPresent=false; effects.powerCast(&sw);
    CHECK(effects.damage(100,&bass,&target,&wh,&player)==100);
    sw.IsPresent=true; player.observer=true; effects.powerCast(&sw);
    player.observer=false;
    CHECK(effects.damage(100,&bass,&target,&wh,&player)==100);
    effects.powerCast(&sw);
    auto loaded=cold(effects);
    gDriver->now=699;
    CHECK(loaded.damage(100,&bass,&target,&wh,&player)==115);
    WarheadTypeClass unrelated{"MercuryStrikeWH"};
    CHECK(loaded.damage(100,&bass,&target,&unrelated,&player)==100);
    bass.model.ID="BASS2";
    CHECK(loaded.damage(100,&bass,&target,&wh,&player)==100);
    bass.model.ID="BASS";
    gDriver->now=700;
    loaded.tick(700);
    CHECK(loaded.damage(100,&bass,&target,&wh,&player)==100);
    gDriver->choose("HX_PA_ART_02");
    loaded.tick(702);
    CHECK(slow.SpeedMultiplier==1 && loaded.iceImmune(&slow));
    WarheadTypeClass beam{"Cryobeam6WH"}, freeze{"TimeFreezeWH"};
    WarheadTypeClass emp{"EMPulseWH"}, shield{"TemporalShieldWH"}, friendly{"ChronoFreezeWH"};
    CHECK(loaded.freezeWarhead(&slow,&beam) && loaded.freezeWarhead(&slow,&freeze));
    CHECK(!loaded.freezeWarhead(&slow,&emp) && !loaded.freezeWarhead(&slow,&shield) &&
          !loaded.freezeWarhead(&slow,&friendly) && !loaded.freezeWarhead(&target,&beam));
    slow.protectedObject=true;
    CHECK(!loaded.freezeWarhead(&slow,&beam));
    slow.protectedObject=false;
    loaded=cold(loaded);
    slow.Owner=&ally;
    loaded.revokeIfLost(&slow);
    CHECK(slow.SpeedMultiplier==.45 && !loaded.iceImmune(&slow) && !loaded.freezeWarhead(&slow,&beam));
    slow.Owner=&player; slow.emp=true;
    loaded.tick(703); CHECK(slow.SpeedMultiplier==.45);
    slow.emp=false; loaded.tick(704); CHECK(slow.SpeedMultiplier==1);
    slow.emp=true; loaded.tick(705); CHECK(slow.SpeedMultiplier==.45);
    std::puts("PASS allies: Mercury timing and cold resume, speed restoration and EMP");
}

void heroes() {
    TechnoClass tanya{41,{"TANY"},AbstractType::Infantry};
    TechnoClass freeHero{42,{"ARMR"},AbstractType::Infantry};
    TechnoClass killer{43,{"HTNK"},AbstractType::Unit,&enemy};
    tanya.Value=freeHero.Value=1125;
    TechnoClass::Array={&tanya,&freeHero,&killer};
    MissionAllies effects;
    gDriver->choose("HX_A_INF_11");
    WarheadTypeClass wh{"AP"};
    CHECK(effects.damage(100,&killer,&tanya,&wh,&enemy)==90);
    CHECK(effects.damage(100,&killer,&tanya,&wh,&player)==100);
    effects.beforeOrders(MissionProduction{&tanya});
    auto loaded=cold(effects);
    tanya.Owner=&ally;
    loaded.revokeIfLost(&tanya);
    loaded.tick(gDriver->now);
    auto captured=cold(loaded);
    captured.destroyed(&tanya,&killer);
    hex::Facts unpaid;
    captured.collect(unpaid);
    CHECK(unpaid.losses.empty());
    tanya.Owner=&player;
    loaded.destroyed(&tanya,&killer); loaded.destroyed(&tanya,&killer); loaded.destroyed(&freeHero,&killer);
    CHECK(loaded.save().empty()); // a death must be committed before saving
    hex::Facts facts;
    loaded.collect(facts);
    CHECK(facts.losses.size()==1 && facts.losses[0].paid==1125);
    hex::Match setup;
    setup.campaign=true;
    setup.campaignFixed=true;
    setup.campaignId="APUPPET.MAP/test";
    setup.sides={0}; setup.factions={"Allied"}; setup.subfactions={"EU"};
    setup.campaignRounds={{"HX_A_INF_11"}};
    hex::CardSession game(*gCatalog,setup);
    hex::Facts input;
    input.campaignReady=1; input.campaignPlayable=true; input.campaignEligible={"HX_A_INF_11"};
    game.step({input},{});
    const auto& p=game.view(0);
    const auto result=game.step({input},{{0,1,hex::Operation::Pick,p.queue.front().id,p.offer.version,0}});
    CHECK(result.results.front().second==hex::Result::Ok);
    CHECK(game.step({facts},{}).cashDelta[0]==562);
    facts.losses.clear(); loaded=cold(loaded); loaded.collect(facts);
    CHECK(facts.losses.empty() && game.step({facts},{}).cashDelta[0]==0);
    std::puts("PASS allies: paid hero refund via real CardSession, no duplicate or scripted credit");
}
}

int main() {
    std::ifstream ini("config/HEXCore.ini",std::ios::binary);
    gCatalog=std::make_shared<hex::Catalog>(hex::Catalog::parse(ini));
    HouseClass::CurrentPlayer=&player;
    player.ally=&ally;
    veterans(); turbines(); aviation(); magazines(); tracking(); heroes();
}
