// Exercise the real card catalog, session, campaign grant and adapter.
// Only the YRpp world, callbacks and map-specific authorizations are substituted.
#include "hex/integration/AlliedRules.h"
#include "hex/integration/RuntimeRules.h"
#include "hex/integration/FoehnRules.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x); std::exit(1); } } while (0)

namespace {
struct SuperClass;
struct HouseClass {
    inline static HouseClass* CurrentPlayer = nullptr;
    int ArrayIndex;
    bool IsHumanPlayer = false;
    HouseClass* ally = nullptr;
    std::vector<SuperClass*> Supers;
    bool IsNeutral() const { return ArrayIndex < 0; }
    bool IsAlliedWith(HouseClass* other) const { return ally == other; }
};
HouseClass player{0,true}, enemyHouse{1}, friendHouse{2}, neutral{-1};
std::vector<HouseClass*> gHouses{&player};
struct Timer {
    int TimeLeft = 0;
    void Start(int t) { TimeLeft = t; }
    int GetTimeLeft() const { return TimeLeft; }
};
struct SuperWeaponTypeClass { const char* ID; bool ManualControl = false; int RechargeTime = 100; };
struct SuperClass {
    SuperWeaponTypeClass* Type;
    HouseClass* Owner = &player;
    Timer RechargeTimer{100};
    bool IsPresent = true, IsOneTime = false, IsReady = false;
};
enum class CloakState { Cloaked, Uncloaked };
enum class AbstractType { Infantry, Unit, Aircraft, Building };
struct Cell { int X = 5, Y = 5; };
struct TechnoTypeClass { const char* ID; int Speed = 8; };
struct TechnoClass {
    inline static std::vector<TechnoClass*> Array;
    hex::Key UniqueID;
    TechnoTypeClass type;
    HouseClass* Owner = &player;
    AbstractType kind = AbstractType::Infantry;
    bool controlled = false, excluded = false, InLimbo = false, armed = true;
    int hp = 100, maximum = 100;
    TechnoClass* SpawnOwner = nullptr;
    TechnoClass* Transporter = nullptr;
    struct { int NumPassengers = 0; TechnoClass* FirstPassenger = nullptr; } Passengers;
    bool Cloakable = false, emp = false;
    ::CloakState CloakState = ::CloakState::Uncloaked;
    Timer CloakDelayTimer;
    Cell cell;
    TechnoTypeClass* GetTechnoType() { return &type; }
    AbstractType WhatAmI() const { return kind; }
    Cell GetMapCoords() const { return cell; }
    bool IsUnderEMP() const { return emp; }
    void Cloak(bool) { CloakState = ::CloakState::Cloaked; }
    void Uncloak(bool) { CloakState = ::CloakState::Uncloaked; }
};
struct FootClass : TechnoClass { double SpeedMultiplier = 1; };
struct WarheadTypeClass { const char* ID; };
struct ScenarioClass { static ScenarioClass* Instance; int UniqueID = 100; } scenario;
ScenarioClass* ScenarioClass::Instance = &scenario;
struct Mods { struct { hex::foehn::Shields shields; } foehn; };
std::map<unsigned,Mods> gUnitMods;
struct Driver {
    hex::CardSession session;
    const hex::CardSession& current() const { return session; }
};
std::unique_ptr<Driver> gDriver;
std::shared_ptr<hex::Catalog> gCatalog;
namespace UnitHealth {
bool alive(TechnoClass* u) { return u && u->hp > 0; }
struct Health { int current,maximum; };
Health snapshot(TechnoClass* u) { return {u->hp,u->maximum}; }
Health read(TechnoClass* u) { return snapshot(u); }
}
bool usable(TechnoClass* u) { return UnitHealth::alive(u) && !u->InLimbo; }
bool missionControlled(TechnoClass* u) { return u && u->Owner==&player && !u->controlled; }
bool missionExcluded(TechnoClass* u) { return !u || u->excluded; }
bool missionOwned(TechnoClass* u) {
    return missionControlled(u) && !missionExcluded(u) && (!u->Transporter || missionControlled(u->Transporter));
}
bool missionCardApplies(const std::string&,TechnoClass* u) { return missionOwned(u); }
bool foehnCombat(TechnoClass* u) { return u->armed && u->kind!=AbstractType::Building; }
bool around(Cell a,Cell b,int r) { return std::abs(a.X-b.X)<=r && std::abs(a.Y-b.Y)<=r; }
TechnoClass* findLive(unsigned id) {
    for (auto* u : TechnoClass::Array) if (usable(u) && u->UniqueID==id) return u;
    return nullptr;
}
void healBy(TechnoClass* u,int hp) { u->hp = std::min(u->maximum,u->hp+hp); }
const char* foehnForm(std::string_view name,bool) {
    return name=="KNIGHT" ? "KINGS" : name=="COVE" ? "RAIL" : "DEVI";
}
#include "hex/starfall/MissionForces.inc"

MissionForces choose(const char* card,int side=3,const char* country="Guild3") {
    TechnoClass::Array.clear();
    gUnitMods.clear();
    player.Supers.clear();
    player.ally = &friendHouse;
    HouseClass::CurrentPlayer = &player;
    hex::Match m;
    m.campaign = m.campaignFixed = true;
    m.sides = {side};
    m.factions = {side==1 ? "Soviet" : "Foehn"};
    m.subfactions = {country};
    m.campaignId = "MissionForces";
    m.campaignRounds = {{card}};
    hex::CardSession s(*gCatalog,m);
    CHECK(s.enabled());
    hex::Facts facts;
    facts.campaignReady = 1;
    facts.campaignPlayable = true;
    facts.campaignEligible = {card};
    s.step({facts});
    const auto& p = s.view(0);
    CHECK(p.offer.choices.size()==1 && p.offer.choices.front()==card);
    auto r = s.step({facts},{{0,1,hex::Operation::Pick,p.queue.front().id,p.offer.version,0}});
    CHECK(r.results.size()==1 && r.results.front().second==hex::Result::Ok);
    hex::CardSession restored(*gCatalog,m);
    CHECK(restored.restore(s.save()));
    gDriver = std::make_unique<Driver>(Driver{std::move(restored)});
    return {};
}
void advance(MissionForces& f,int frames=1) {
    for (int i=0; i<frames; ++i) {
        gDriver->session.step({hex::Facts{}});
        f.tick(gDriver->current().frame());
    }
}
void restore(MissionForces& f) {
    const auto data = f.save();
    CHECK(!data.empty());
    MissionForces fresh;
    CHECK(!fresh.load(data+"x") && !fresh.load(data.substr(1)));
    CHECK(fresh.load(data) && fresh.save()==data);
    CHECK(!fresh.load("MFS1 1 999999 0 0\n") && fresh.save()==data);
    f = std::move(fresh);
}
void prome() {
    auto f = choose("HX_FL_V1C_05");
    FootClass tank{{1,{"PROME"},&player,AbstractType::Unit},1.2};
    FootClass ai{{2,{"PROME"},&enemyHouse,AbstractType::Unit}};
    TechnoClass::Array = {&tank,&ai};
    advance(f,4);
    const double speed = 1.2*1.3333;
    CHECK(std::abs(tank.SpeedMultiplier-speed)<1e-8 && ai.SpeedMultiplier==1);
    restore(f);
    advance(f);
    CHECK(std::abs(tank.SpeedMultiplier-speed)<1e-8);
    const auto saved = f.save();
    tank.SpeedMultiplier = .5;
    CHECK(!f.load(saved));
    advance(f);
    tank.controlled = true;
    f.revokeIfLost(&tank);
    CHECK(tank.SpeedMultiplier==.5);
    std::puts("PASS PROME map speed, cold restore, changed native base and transfer");
}
void jackal() {
    auto f = choose("HX_F_V1C_07",3,"Guild1");
    TechnoClass car{1,{"JACKAL"},&player,AbstractType::Unit}, rider{2,{"E1"}};
    WarheadTypeClass hit{"AP"};
    rider.InLimbo = true;
    rider.Transporter = &car;
    car.Passengers = {1,&rider};
    TechnoClass::Array = {&car,&rider};
    advance(f);
    restore(f);
    CHECK(f.bonus(&rider,&hit)==2500 && f.defend(100,&rider)==100);
    rider.InLimbo=false;
    rider.Transporter=nullptr;
    car.Passengers={};
    advance(f);
    restore(f);
    advance(f,179);
    CHECK(f.bonus(&rider,&hit)==2500 && f.defend(100,&rider)==75);
    advance(f);
    CHECK(!f.bonus(&rider,&hit) && f.defend(100,&rider)==100);
    car.Owner=&friendHouse;
    rider.Transporter=&car;
    car.Passengers={1,&rider};
    advance(f);
    CHECK(!f.bonus(&rider,&hit));
    std::puts("PASS JACKAL rider, mixed owners, 180-frame exit and cold restore");
}
void hunter() {
    auto f = choose("HX_F_V1R_15",3,"Guild1");
    TechnoClass h{3,{"HUNTR"}}, victim{4,{"E2"},&enemyHouse};
    h.hp=h.maximum=240;
    TechnoClass::Array={&h,&victim};
    SuperWeaponTypeClass devour{"DevourerSpecial"};
    SuperClass power{&devour};
    player.Supers={&power};
    CHECK(f.powerAmount(&devour,&player,-1000)==0 && f.powerAmount(&devour,&enemyHouse,-1000)==-1000);
    power.IsPresent=false;
    CHECK(f.powerAmount(&devour,&player,-1000)==-1000);
    victim.Owner=&friendHouse;
    f.destroyed(&victim,&h);
    CHECK(f.defend(100,&h)==100);
    victim.Owner=&enemyHouse;
    victim.armed=false;
    f.destroyed(&victim,&h);
    CHECK(f.defend(100,&h)==100);
    victim.armed=true;
    for (unsigned i=0; i<3;++i) {
        victim.UniqueID=10+i;
        f.destroyed(&victim,&h);
    }
    CHECK(gUnitMods[3].foehn.shields.total()==240);
    CHECK(f.defend(88,&h)==0);
    restore(f);
    CHECK(gUnitMods[3].foehn.shields.total()==152);
    WarheadTypeClass sync{"Nanofiber6WH"};
    f.observeSync(&h,nullptr,&sync,&player,1000);
    f.destroyed(&h,nullptr);
    h.hp=0;
    restore(f);
    TechnoClass stale{10,{"DEVI"}}, fresh{101,{"DEVI"}};
    fresh.maximum=480;
    TechnoClass::Array={&stale,&fresh};
    advance(f);
    restore(f);
    CHECK(f.defend(153,&stale)==153 && f.defend(153,&fresh)==1);
    f.destroyed(&victim,&fresh);
    CHECK(gUnitMods[101].foehn.shields.total()==240);
    fresh.Owner=&enemyHouse;
    f.revokeIfLost(&fresh);
    CHECK(!gUnitMods[101].foehn.shields.total());
    std::puts("PASS HUNTR cap, transfer, confirmed sync to DEVI, shield projection and Devourer");
}
void lines() {
    auto f = choose("HX_F_V1C_28");
    TechnoClass k{3,{"KNIGHT"}}, c{4,{"COVE"}};
    TechnoClass kings{101,{"KINGS"}}, rail{102,{"RAIL"}};
    WarheadTypeClass kh{"Nanofiber1WH"}, ch{"Nanofiber5WH"}, gun{"KingsGunWH"}, ray{"RailguneerWH"};
    CHECK(!f.bonus(&kings,&gun) && !f.bonus(&rail,&ray));
    f.observeSync(&k,nullptr,&kh,&player,1000);
    f.observeSync(&c,nullptr,&ch,&player,1000);
    f.destroyed(&k,nullptr);
    f.destroyed(&c,nullptr);
    restore(f);
    TechnoClass::Array = {&kings,&rail};
    advance(f);
    restore(f);
    CHECK(f.bonus(&kings,&gun)==500 && f.bonus(&rail,&ray)==500);
    CHECK(!f.bonus(&kings,&ray));
    rail.controlled=true;
    f.revokeIfLost(&rail);
    CHECK(!f.bonus(&rail,&ray));
    std::puts("PASS KINGS/RAIL source, model, warhead, transfer");
}
void soviet() {
    auto f = choose("HX_USR_VOLK_01",1,"USSR");
    TechnoClass v{6,{"VOLKOV"}}, dog{7,{"CHITZ"},&friendHouse};
    v.hp=20;
    TechnoClass::Array={&v,&dog};
    advance(f,18);
    CHECK(v.hp==20);
    dog.Owner=&player;
    advance(f,31);
    CHECK(v.hp==30);
    restore(f);
    dog.hp=0;
    advance(f,15);
    dog.hp=100;
    advance(f,30);
    CHECK(v.hp==40);
    v.hp=1;
    restore(f);
    advance(f,80);
    CHECK(v.hp==1);
    TechnoClass hidden{12,{"VOLKOV"}};
    hidden.hp=5;
    TechnoClass::Array.push_back(&hidden);
    advance(f);
    hidden.InLimbo=true;
    advance(f,32);
    restore(f);
    hidden.InLimbo=false;
    advance(f,43);
    CHECK(hidden.hp==20);
    f = choose("HX_USR_AKU_01",1,"USSR");
    TechnoClass submarine{3,{"AKULA"},&player,AbstractType::Unit};
    TechnoClass missile{4,{"CMISL"},&player,AbstractType::Aircraft}, enemy{5,{"E2"},&enemyHouse};
    missile.SpawnOwner=&submarine;
    TechnoClass::Array={&submarine,&enemy};
    f.destroyed(&missile,nullptr);
    CHECK(!submarine.Cloakable);
    f.destroyed(&missile,&enemy);
    CHECK(submarine.Cloakable && submarine.CloakState==CloakState::Cloaked);
    restore(f);
    advance(f,74);
    CHECK(submarine.Cloakable);
    advance(f);
    CHECK(!submarine.Cloakable);
    submarine.Cloakable=true;
    submarine.CloakDelayTimer.Start(120);
    f.destroyed(&missile,&enemy);
    advance(f,10);
    restore(f);
    submarine.Owner=&friendHouse;
    f.revokeIfLost(&submarine);
    CHECK(submarine.Cloakable && submarine.CloakState==CloakState::Uncloaked &&
          submarine.CloakDelayTimer.GetTimeLeft()==110);
    submarine.Owner=&player;
    submarine.CloakState=CloakState::Cloaked;
    f.destroyed(&missile,&enemy);
    submarine.Owner=&friendHouse;
    f.revokeIfLost(&submarine);
    CHECK(submarine.Cloakable && submarine.CloakState==CloakState::Cloaked);
    std::puts("PASS VOLKOV partner, pulse restore and once-only repair; AKULA intercept, cloak and revocation");
}
void drones() {
    auto f = choose("HX_S_MAINT_01",1,"USSR");
    SuperWeaponTypeClass t{"RepairDroneSpecial"}, t2{"RepairDronesSpecial"};
    SuperClass first{&t}, second{&t2};
    player.Supers={&first,&second};
    CHECK(f.powerAmount(&t,&player,-900)==-720 && f.powerAmount(&t2,&player,-1200)==-960);
    CHECK(f.powerAmount(&t,&friendHouse,-900)==-900 && f.powerAmount(&t,&player,900)==900);
    advance(f);
    CHECK(first.RechargeTimer.TimeLeft==85 && second.RechargeTimer.TimeLeft==85);
    restore(f);
    advance(f,2);
    CHECK(first.RechargeTimer.TimeLeft==85 && second.RechargeTimer.TimeLeft==85);
    first.IsReady=true;
    advance(f);
    first.IsReady=false;
    first.RechargeTimer.TimeLeft=100;
    advance(f);
    CHECK(first.RechargeTimer.TimeLeft==85);
    first.IsPresent=false;
    CHECK(f.powerAmount(&t,&player,-900)==-900);
    std::puts("PASS real repair powers only, no duplicate timer scaling across restores");
}
void suspendController() {
    auto f = choose("HX_S_MAINT_01",1,"USSR");
    SuperWeaponTypeClass t{"RepairDroneSpecial"}, t2{"RepairDronesSpecial"}, unrelated{"Other"};
    SuperClass first{&t}, second{&t2}, foreign{&t,&friendHouse}, other{&unrelated};
    player.Supers={&foreign,&first,&second,&other};
    friendHouse.Supers={&foreign};
    advance(f);
    first.RechargeTimer.TimeLeft=51; // 60 native frames after undoing the 15% discount
    second.RechargeTimer.TimeLeft=34;
    advance(f);
    restore(f);
    HouseClass::CurrentPlayer=&friendHouse;
    player.IsHumanPlayer=false;
    f.suspend();
    f.suspend();
    CHECK(first.RechargeTimer.TimeLeft==60 && second.RechargeTimer.TimeLeft==40);
    CHECK(foreign.RechargeTimer.TimeLeft==100 && other.RechargeTimer.TimeLeft==100);
    CHECK(f.powerAmount(&t,&friendHouse,-900)==-900 && f.powerAmount(&t,&player,-900)==-900);
    HouseClass::CurrentPlayer=&player;
    player.IsHumanPlayer=true;
    advance(f);
    CHECK(first.RechargeTimer.TimeLeft==51 && second.RechargeTimer.TimeLeft==34);
    first.IsReady=true;
    second.RechargeTimer.TimeLeft=100; // script replaced the previous countdown
    HouseClass::CurrentPlayer=&friendHouse;
    f.suspend();
    CHECK(first.RechargeTimer.TimeLeft==51 && second.RechargeTimer.TimeLeft==100);
    friendHouse.Supers.clear();

    f=choose("HX_F_V1C_28");
    TechnoClass knight{3,{"KNIGHT"}}, kings{101,{"KINGS"}};
    WarheadTypeClass hit{"Nanofiber1WH"}, gun{"KingsGunWH"};
    f.observeSync(&knight,nullptr,&hit,&player,1000);
    f.destroyed(&knight,nullptr);
    HouseClass::CurrentPlayer=&friendHouse;
    f.suspend();
    HouseClass::CurrentPlayer=&player;
    TechnoClass::Array={&kings};
    advance(f);
    CHECK(!f.bonus(&kings,&gun));
    std::puts("PASS controller switch: old cooldown restored once, AI untouched, pending sync cleared");
}
}

int main() {
    std::ifstream in("config/HEXCore.ini");
    gCatalog = std::make_shared<hex::Catalog>(hex::Catalog::parse(in));
    prome(); jackal(); hunter(); lines(); soviet(); drones(); suspendController();
}
