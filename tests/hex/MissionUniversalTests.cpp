// The offer/choice loop, catalogue, query math, and campaign sidecar are
// production code. Only native game objects and the engine callbacks are fake.
#include "hex/integration/RuntimeRules.h"
#include "hex/integration/CampaignSix.h"
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x); std::exit(1); } } while (0)

namespace {
struct HouseClass {
    inline static HouseClass* CurrentPlayer=nullptr;
    bool IsHumanPlayer=false, observer=false, RecheckTechTree=false;
    bool IsObserver() const {return observer;}
};
HouseClass player{true},ai;
std::vector<HouseClass*> gHouses{&player};
std::array<bool,8> gSteel{};
int installations=0;
namespace Research::Detail {void installBuildLimitChecks() {++installations;}}
enum class AbstractType { Infantry, Unit, Aircraft, Building };
struct UnitTypeClass {const char* ID; int Speed=10; bool Harvester=false;};
struct TechnoClass {
    inline static std::vector<TechnoClass*> Array;
    hex::Key UniqueID;
    HouseClass* Owner;
    UnitTypeClass type;
    AbstractType kind=AbstractType::Unit;
    bool alive=true, onMap=true, controlled=false, excluded=false;
    TechnoClass* Transporter=nullptr;
    UnitTypeClass* GetTechnoType() {return &type;}
    AbstractType WhatAmI() const {return kind;}
};
struct FootClass : TechnoClass {
    double SpeedMultiplier=1.0;
    FootClass(hex::Key id,const char* model,HouseClass* owner=&player)
        : TechnoClass{id,owner,{model}} {Array.push_back(this);}
};
namespace UnitHealth {bool alive(TechnoClass* u) {return u && u->alive;}}
bool usable(TechnoClass* u) {return UnitHealth::alive(u) && u->onMap;}
bool missionOwned(TechnoClass* u) {
    return u && u->Owner==&player && HouseClass::CurrentPlayer==&player && player.IsHumanPlayer &&
        !player.IsObserver() && !u->controlled && !u->excluded &&
        (!u->Transporter || u->Transporter->Owner==&player);
}
bool missionCardApplies(const std::string&,TechnoClass* u) {return missionOwned(u);}
struct Driver {
    hex::CardSession session;
    const hex::CardSession& current() const {return session;}
};
std::shared_ptr<hex::Catalog> gCatalog;
std::unique_ptr<Driver> gDriver;
#include "hex/starfall/MissionUniversal.inc"

constexpr auto discount="HX_U_ECO_04", heavy="HX_U_ARM_11", steel="HX_U_STR_03",
               logistics="HX_U_UNI_05", kappa="HX_PA_ART_02", prome="HX_FL_V1C_05";
void enter(bool foehn=false) {
    player={true}; HouseClass::CurrentPlayer=&player;
    TechnoClass::Array.clear();
    gSteel={}; installations=0;
    hex::Match m;
    m.campaign=m.campaignFixed=true;
    m.sides={foehn ? 3 : 0};
    m.factions={foehn ? "Foehn" : "Allied"};
    m.subfactions={foehn ? "Guild3" : "Pacific"};
    if (foehn) {
        // Deliberately exercise a combination beyond the present F05/F06
        // order lists. It must stay safe if an authorised factory is added.
        m.campaignId="synthetic-prome";
        m.campaignRounds={{discount},{heavy},{steel},{prome},{},{}};
    } else {
        const auto* row=hex::campaign::lookup("ASTORM.MAP");
        hex::campaign::Trial trial;
        hex::campaign::Policy policy;
        CHECK(row && trial.prepare(*row,1,policy) && trial.combatOrders.count("KTNK") &&
              trial.combatOrders.count("CMIN"));
        m.campaignId=row->map;
        m.campaignRounds=hex::campaign::sixRounds(trial,policy);
    }
    gDriver=std::make_unique<Driver>(Driver{hex::CardSession(*gCatalog,m)});
    CHECK(gDriver->current().enabled());
}
void pick(MissionUniversal& effect,const char* id) {
    auto& s=gDriver->session;
    hex::Facts facts;
    facts.campaignPlayable=true;
    facts.campaignReady=63;
    facts.campaignEligible={id};
    s.step({facts});
    const auto& p=s.view(0);
    CHECK(p.offer.choices.size()==1 && p.offer.choices.front()==id);
    auto report=s.step({facts},{{0,p.lastSequence+1,hex::Operation::Pick,p.queue.front().id,p.offer.version,0}});
    CHECK(report.results.size()==1 && report.results[0].second==hex::Result::Ok);
    effect.refresh();
    effect.tick(s.frame());
}
void restore(MissionUniversal& effect) {
    const auto data=effect.save();
    CHECK(!data.empty());
    const auto& live=gDriver->current();
    hex::CardSession next(*gCatalog,live.matchConfig());
    CHECK(next.restore(live.save()));
    gDriver=std::make_unique<Driver>(Driver{std::move(next)});
    MissionUniversal copy;
    CHECK(copy.load(data));
    CHECK(!copy.load(data+"junk") && !copy.load(data.substr(1)) && !copy.load("MUV1 8193\n"));
    CHECK(copy.save()==data);
    effect=std::move(copy);
    effect.refresh();
    effect.tick(gDriver->current().frame());
    CHECK(effect.save()==data);
}
bool near(double a,double b) {return std::abs(a-b)<1e-9;}

void armour() {
    enter();
    MissionUniversal effect;
    FootClass tank{1,"KTNK"}, soldier{2,"E1"}, plane{3,"HBIRD"}, ownedByAI{4,"KTNK",&ai};
    soldier.kind=AbstractType::Infantry; plane.kind=AbstractType::Aircraft;
    FootClass borrowed{5,"KTNK"}, protectedModel{6,"KTNK"}, queued{7,"KTNK"};
    borrowed.controlled=protectedModel.excluded=true;
    queued.onMap=false;
    pick(effect,discount);
    CHECK(tank.SpeedMultiplier==1 && !gSteel[0]);
    pick(effect,heavy);
    CHECK(near(tank.SpeedMultiplier,.9));
    CHECK(soldier.SpeedMultiplier==1 && plane.SpeedMultiplier==1 && ownedByAI.SpeedMultiplier==1);
    CHECK(borrowed.SpeedMultiplier==1 && protectedModel.SpeedMultiplier==1 && queued.SpeedMultiplier==1);
    const auto heavyStats=gDriver->current().query(0,hex::Category::Vehicle,"KTNK");
    CHECK(heavyStats.healthBP==13000 && heavyStats.speedBP==9000 && heavyStats.priceBP==8500);
    CHECK(!MissionUniversal{}.load("MUV1 0\n"));
    restore(effect);
    pick(effect,steel);
    CHECK(installations==1 && gSteel[0] && !gSteel[1] && player.RecheckTechTree);
    const auto built=gDriver->current().query(0,hex::Category::Vehicle,"KTNK");
    CHECK(built.priceBP==4250 && built.buildTimeBP==5000 && built.productionLimitOne);
    for(int i=0;i<3;++i) restore(effect);
    CHECK(installations==1 && near(tank.SpeedMultiplier,.9));
    player.observer=true; effect.suspend();
    CHECK(!gSteel[0] && tank.SpeedMultiplier==1);
    effect.refresh(); CHECK(!gSteel[0]);
    player.observer=false; effect.refresh(); effect.tick(10);
    CHECK(gSteel[0] && near(tank.SpeedMultiplier,.9));
    tank.Owner=&ai; effect.revokeIfLost(&tank);
    CHECK(tank.SpeedMultiplier==1);
    tank.Owner=&player; effect.tick(11);
    CHECK(near(tank.SpeedMultiplier,.9));
    tank.SpeedMultiplier=.5; // a mission script applies a fresh slow
    CHECK(effect.save().empty());
    effect.tick(12); CHECK(near(tank.SpeedMultiplier,.45));
    const auto data=effect.save();
    tank.SpeedMultiplier=.6;
    CHECK(!MissionUniversal{}.load(data));
    tank.controlled=true; effect.revokeIfLost(&tank);
    CHECK(near(tank.SpeedMultiplier,.6)); // never overwrite newer native state
    tank.controlled=false; effect.tick(13);
    CHECK(near(tank.SpeedMultiplier,.54));
    tank.Owner=&ai; effect.revokeIfLost(&tank); CHECK(near(tank.SpeedMultiplier,.6));
    queued.onMap=true; effect.tick(14); CHECK(near(queued.SpeedMultiplier,.9));
    queued.alive=false; effect.tick(15); restore(effect);
    std::puts("PASS universal: armour chain, 4250/5000 production, build limit, restore and transfer");
}

void cargo() {
    enter();
    MissionUniversal effect;
    FootClass miner{1,"CMIN"}, craft{2,"LCRF"}, tank{3,"KTNK"}, foreign{4,"HARV",&ai};
    // rulesmo.ini: CMIN, CMON and HARV use Speed=4 and Harvester=yes.
    miner.type.Harvester=foreign.type.Harvester=true;
    pick(effect,discount); pick(effect,heavy); pick(effect,steel); pick(effect,logistics);
    CHECK(near(miner.SpeedMultiplier,1.15) && near(craft.SpeedMultiplier,1.15));
    CHECK(near(tank.SpeedMultiplier,.9) && foreign.SpeedMultiplier==1);
    miner.type.ID="CMON"; effect.tick(10);
    CHECK(near(miner.SpeedMultiplier,1.15));
    restore(effect);
    craft.excluded=true; effect.tick(11);
    CHECK(craft.SpeedMultiplier==1);
    miner.onMap=false; miner.Transporter=&foreign; effect.revokeIfLost(&miner);
    CHECK(miner.SpeedMultiplier==1);
    std::puts("PASS universal: harvester flat speed, hover transport, unloading form, foreign carrier");
}

void coexistence() {
    enter();
    MissionUniversal effect;
    FootClass tank{1,"KTNK"};
    pick(effect,discount); pick(effect,heavy); pick(effect,steel);
    CHECK(near(tank.SpeedMultiplier,.9));
    pick(effect,kappa);
    CHECK(tank.SpeedMultiplier==1);
    tank.SpeedMultiplier=.65; effect.tick(10);
    CHECK(near(tank.SpeedMultiplier,.65)); // MissionAllies owns the native slow floor
    tank.SpeedMultiplier=1.3; effect.tick(11); CHECK(near(tank.SpeedMultiplier,1.17));
    restore(effect);
    tank.controlled=true; effect.revokeIfLost(&tank); CHECK(near(tank.SpeedMultiplier,1.3));
    enter(true); effect={};
    FootClass mammoth{2,"PROME"};
    pick(effect,discount); pick(effect,heavy); pick(effect,steel);
    CHECK(near(mammoth.SpeedMultiplier,.9));
    pick(effect,prome);
    CHECK(mammoth.SpeedMultiplier==1); // MissionForces now owns the combined projection
    mammoth.SpeedMultiplier=1.15;
    effect.tick(12); restore(effect); CHECK(near(mammoth.SpeedMultiplier,1.15));
    std::puts("PASS universal: KTNK speed floor and PROME single-writer handoff");
}
}

int main() {
    std::ifstream in("config/HEXCore.ini",std::ios::binary);
    gCatalog=std::make_shared<hex::Catalog>(hex::Catalog::parse(in));
    armour(); cargo(); coexistence();
}
