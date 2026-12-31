// Compile the same tactics implementation used by the plugin. Clocks and
// recovery are real. Only native YR objects and the current seat are simulated.
#include "hex/integration/RuntimeRules.h"
#include "hex/integration/CampaignRules.h"
#include <fstream>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <locale>
#include <sstream>
#define CHECK(x) do { if(!(x)) {std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x); std::exit(1);} } while(0)

namespace {
struct RulesClass {
    inline static RulesClass* Instance;
    int SelfHealInfantryFrames=100,SelfHealUnitFrames=100;
    int SelfHealInfantryAmount=20,SelfHealUnitAmount=10;
} mockRules;
enum class AbstractType {Infantry, Unit, Building, Aircraft};
struct HouseClass {
    inline static HouseClass* CurrentPlayer;
    int ArrayIndex;
    bool IsHumanPlayer=false;
    bool observer=false,neutral=false;
    HouseClass* ally=nullptr;
    bool IsObserver() const {return observer;}
    bool IsNeutral() const {return neutral;}
    bool IsAlliedWith(HouseClass* who) const {return who==ally;}
};
HouseClass player{0,true}, enemy{1}, ally{2}, neutral{3,false,false,true};
std::vector<HouseClass*> gHouses{&player};
struct TechnoTypeClass {const char* ID; bool Gunner=false;};
struct TechnoClass {
    inline static std::vector<TechnoClass*> Array;
    hex::Key UniqueID;
    TechnoTypeClass type;
    AbstractType kind;
    HouseClass* Owner=&player;
    bool live=true,controlled=false,excluded=false,inLimbo=false;
    bool TemporalTargetingMe=false,WarpingOut=false;
    TechnoClass* Transporter=nullptr;
    struct {int NumPassengers=0;TechnoClass* FirstPassenger=nullptr;} Passengers{};
    int Health=100,maximum=100,redraws=0;
    TechnoTypeClass* GetTechnoType() {return &type;}
    AbstractType WhatAmI() const {return kind;}
    void MarkForRedraw() {++redraws;}
};
struct WarheadTypeClass {bool Temporal=false,MindControl=false;} gun;
namespace UnitHealth {
struct Values {int current,maximum;};
bool alive(TechnoClass* u) {return u && u->live && u->Health>0;}
Values read(TechnoClass* u) {return {u->Health,u->maximum};}
void heal(TechnoClass* u,int n) {CHECK(alive(u) && n>u->Health && n<=u->maximum);u->Health=n;}
}
bool usable(TechnoClass* u) {return UnitHealth::alive(u) && !u->inLimbo;}
bool missionExcluded(TechnoClass* u) {return !u || u->excluded;}
bool missionControlled(TechnoClass* u) {return u && !u->controlled && u->Owner==&player;}
bool missionTacticalTarget(TechnoClass* u) {
    return missionControlled(u) && std::string_view(u->type.ID)!="NO_INFANTRY_GRANT" &&
        (!u->excluded || std::string_view(u->type.ID)=="LIBRA");
}
bool missionCardApplies(const std::string&,TechnoClass* u) {
    return missionTacticalTarget(u) && !missionExcluded(u);
}
struct Driver {
    hex::Frame now=0;
    hex::HouseState state;
    const Driver& current() const {return *this;}
    const hex::HouseState& view(int) const {return state;}
    hex::Frame frame() const {return now;}
} driver;
Driver* gDriver=&driver;
#include "hex/starfall/MissionTactics.inc"

void step(MissionTactics& tactics,hex::Frame n) {
    driver.now=n;
    tactics.tick(n);
}
void start(std::initializer_list<TechnoClass*> units) {
    driver={};
    TechnoClass::Array=units;
    player.ally=&ally;
    player.observer=false;
    HouseClass::CurrentPlayer=&player;
    RulesClass::Instance=&mockRules;
}
MissionTactics restore(const MissionTactics& old) {
    const auto data=old.save();
    MissionTactics loaded;
    CHECK(!data.empty() && loaded.load(data) && loaded.save()==data);
    return loaded;
}

void damage() {
    TechnoClass infantry{1,{"E1"},AbstractType::Infantry};
    TechnoClass tank{2,{"HTNK"},AbstractType::Unit};
    TechnoClass foe{3,{"E2"},AbstractType::Infantry,&enemy};
    TechnoClass armor{4,{"TTNK"},AbstractType::Unit,&enemy};
    start({&infantry,&tank,&foe,&armor});
    MissionTactics t;
    const auto shot=[&](TechnoClass* a,TechnoClass* b) {return t.damage(100,a,b,&gun,a->Owner);};
    CHECK(shot(&infantry,&foe)==100);
    driver.state.tactics={{"B01",5+15},{"B03",5+10+15+5+10+15}};
    CHECK(shot(&infantry,&foe)==160 && shot(&tank,&armor)==120);
    CHECK(shot(&infantry,&armor)==100 && shot(&tank,&foe)==100);
    CHECK(t.damage(INT_MAX,&tank,&armor,&gun,&player)==INT_MAX);
    CHECK(t.damage(100,&tank,&armor,&gun,&enemy)==100);
    CHECK(shot(&foe,&infantry)==100);
    foe.Owner=&ally; CHECK(shot(&infantry,&foe)==100);
    foe.Owner=&neutral; CHECK(shot(&infantry,&foe)==100);
    foe.Owner=&enemy; foe.excluded=true; CHECK(shot(&infantry,&foe)==100);
    foe.excluded=false; infantry.controlled=true; CHECK(shot(&infantry,&foe)==100);
    infantry.controlled=false; player.observer=true; CHECK(shot(&infantry,&foe)==100);
    player.observer=false; gun.Temporal=true; CHECK(shot(&infantry,&foe)==100);
    gun.Temporal=false; gun.MindControl=true; CHECK(shot(&infantry,&foe)==100);
    gun.MindControl=false; infantry.Transporter=&tank;
    tank.type.Gunner=true; tank.Passengers={1,&infantry};
    CHECK(shot(&infantry,&foe)==100 && shot(&tank,&armor)==120);
    infantry.type.ID="NO_INFANTRY_GRANT";
    CHECK(!missionTacticalTarget(&infantry) && shot(&tank,&armor)==120);
    infantry.controlled=true; CHECK(shot(&tank,&armor)==100);
    infantry.controlled=false; infantry.excluded=true; CHECK(shot(&tank,&armor)==100);
    infantry.excluded=false; infantry.type.ID="E1";
    infantry.Owner=&ally; CHECK(shot(&tank,&armor)==100);
    infantry.Owner=&player; tank.type.Gunner=false;
    CHECK(shot(&infantry,&foe)==160);
    tank.Owner=&enemy; CHECK(shot(&infantry,&foe)==100);
    std::puts("PASS tactics: repeated B01/B03, hostile target, rider, mixed owner, protection and overflow");
}
void restAndAid() {
    TechnoClass infantry{1,{"E1"},AbstractType::Infantry};
    TechnoClass tank{2,{"HTNK"},AbstractType::Unit};
    TechnoClass flyer{3,{"ORCA"},AbstractType::Aircraft};
    TechnoClass b{4,{"GAPILE"},AbstractType::Building};
    start({&infantry,&tank,&flyer,&b});
    MissionTactics t;
    driver.state.tactics={{"B02",4+8+12},{"B04",10+20}};
    infantry.maximum=200; tank.maximum=250;
    tank.Health=flyer.Health=b.Health=10;
    step(t,0); CHECK(infantry.Health==100 && tank.Health==10);
    infantry.Health=99; step(t,1); CHECK(infantry.Health==159);
    infantry.Health=1; step(t,2); CHECK(infantry.Health==1);
    step(t,449); t.hit(&tank,&infantry);
    t=restore(t); step(t,450);
    CHECK(infantry.Health==49 && tank.Health==10 && flyer.Health==34 && b.Health==10);
    t=restore(t); step(t,450); CHECK(infantry.Health==49 && flyer.Health==34);
    step(t,898); CHECK(tank.Health==10);
    step(t,899); CHECK(tank.Health==70);
    tank.Owner=&ally; infantry.controlled=true;
    t.revokeIfLost(&infantry); t.revokeIfLost(&tank);
    step(t,900); CHECK(infantry.Health==49 && tank.Health==70);
    t=restore(t); infantry.controlled=false; tank.Owner=&player;
    step(t,901); CHECK(infantry.Health==49 && tank.Health==70);
    step(t,1350); CHECK(infantry.Health==49 && tank.Health==70);
    step(t,1351); CHECK(infantry.Health==97 && tank.Health==130);
    infantry.Health=1;
    step(t,1800); CHECK(infantry.Health==1);
    t=restore(t); step(t,1801); CHECK(infantry.Health==109);
    infantry.Health=0; step(t,4000); CHECK(!infantry.Health);
    std::puts("PASS tactics: B02/B04 timers, transfer, native maximum, repeated cold read, no resurrection");
}
void recovery() {
    TechnoClass gi{1,{"GGI"},AbstractType::Infantry};
    TechnoClass tank{2,{"HTNK"},AbstractType::Unit};
    TechnoClass foe{3,{"E2"},AbstractType::Infantry,&enemy};
    start({&gi,&tank,&foe});
    driver.state.grants={{1,"HX_U_UNI_10",0},{2,"HX_U_UNI_12",0}};
    gi.Health=tank.Health=foe.Health=25;
    MissionTactics t;
    step(t,0);step(t,99); CHECK(tank.Health==25 && gi.Health==25);
    t=restore(t);step(t,100); CHECK(tank.Health==35 && !gi.redraws);
    step(t,449); t.hit(&foe,&gi);
    step(t,450); CHECK(gi.Health==25 && !foe.redraws);
    t=restore(t); step(t,898); CHECK(gi.Health==25);
    step(t,899); CHECK(gi.Health==45 && gi.redraws==1);
    t=restore(t); step(t,899); CHECK(gi.Health==45);
    step(t,999); CHECK(gi.Health==65);
    t.hit(&gi,&foe); step(t,1100); CHECK(gi.Health==65);
    step(t,1449); CHECK(gi.Health==85);
    gi.excluded=true; tank.Owner=&ally;
    t.revokeIfLost(&gi);t.revokeIfLost(&tank);
    step(t,2000); CHECK(gi.Health==85 && !foe.redraws);
    gi.excluded=false;gi.inLimbo=true;step(t,3000);
    gi.inLimbo=false;step(t,3001);step(t,3450);CHECK(gi.Health==85);
    step(t,3451);CHECK(gi.Health==100);
    std::puts("PASS tactics: 450-frame medical delay, both combat sides, native nano repair, load and loss");
}
void levelOverride() {
    // EHUEHUE.MAP overrides General.SelfHealInfantryFrames=50.
    TechnoClass archer{1,{"HARP"},AbstractType::Infantry};
    start({&archer});
    mockRules.SelfHealInfantryFrames=50;
    driver.state.grants={{1,"HX_U_UNI_10",0}};
    archer.Health=1;
    MissionTactics t;
    step(t,0);
    step(t,449);CHECK(archer.Health==1);
    step(t,450);CHECK(archer.Health==21);
    t=restore(t);
    step(t,499);CHECK(archer.Health==21);
    step(t,500);CHECK(archer.Health==41);
    mockRules.SelfHealInfantryFrames=100;
    std::puts("PASS tactics: EHUEHUE 50-frame medical interval after cold restoration");
}
void specialAndInvalid() {
    TechnoClass hero{1,{"LIBRA"},AbstractType::Infantry};
    TechnoClass dummy{2,{"MDUMMY2"},AbstractType::Infantry};
    start({&hero,&dummy});
    hero.excluded=dummy.excluded=true;
    hero.Health=dummy.Health=10;
    MissionTactics t;
    driver.state.grants={{1,"HX_U_UNI_10",0}};
    driver.state.tactics={{"B02",4},{"B04",10}};
    step(t,0);
    CHECK(hero.Health==20 && dummy.Health==10);
    const auto data=t.save();
    CHECK(data=="MT1 0 1\n1 0 LIBRA 450 1800 -1 -1\n");
    MissionTactics bad;
    CHECK(!bad.load("MT1 0 0\n"));
    CHECK(!bad.load("MT1 0 1\n1 0 LIBRA 451 1800 -1 -1\n"));
    CHECK(!bad.load("MT1 0 1\n1 0 LIBRA 450 1801 -1 -1\n"));
    CHECK(!bad.load("MT1 0 1\n1 0 LIBRA 450 1800 0 -1\n"));
    CHECK(!bad.load("MT1 0 1\n1 1 LIBRA 450 1800 -1 -1\n"));
    CHECK(!bad.load("MT1 0 2\n1 0 LIBRA 450 1800 -1 -1\n1 0 LIBRA 450 1800 -1 -1\n"));
    CHECK(!bad.load(data+"x") && !bad.load(data.substr(0,data.size()-1)));
    driver.state.tactics.clear(); CHECK(!bad.load(data));
    driver.state.tactics={{"B02",4},{"B04",10}};
    hero.Owner=&enemy; CHECK(!bad.load(data)); hero.Owner=&player;
    CHECK(bad.load(data));
    step(bad,450);CHECK(hero.Health==24 && dummy.Health==10);
    hero.TemporalTargetingMe=true;step(bad,900);CHECK(hero.Health==24);
    hero.TemporalTargetingMe=false;player.observer=true;
    step(bad,2000);CHECK(hero.Health==24);
    std::puts("PASS tactics: E23 authorized protagonist only, suspended controller and malformed clocks");
}
// Drive actual draft, grant, aggregate, C2 and HXM4 logic with an
// all-tactic seat. The unrelated native sections are inert here.
void sixPicks() {
    using namespace hex;
    std::ifstream ini("config/HEXCore.ini",std::ios::binary);
    const auto catalog=Catalog::parse(ini);
    Match m;
    m.campaign=m.campaignFixed=true;
    m.campaignRounds.resize(6);
    m.sides={2};m.factions={"Epsilon"};m.subfactions={"PsiCorps"};
    m.campaignId="EREALITY.MAP/tactics";
    CardSession run(catalog,m);
    TechnoClass hero{7,{"LIBRA"},AbstractType::Infantry};
    TechnoClass foe{8,{"E2"},AbstractType::Infantry,&enemy};
    start({&hero,&foe});
    hero.excluded=true;hero.Health=1;
    MissionTactics t;
    Facts facts;facts.campaignReady=63;facts.campaignPlayable=true;
    unsigned round=0;
    for(const Id id:{"B04-C","B02-R","B04-P","B04-C","B02-R","B04-P"}) {
        facts.campaignEligible={id};
        run.step({facts});
        const auto& seat=run.view(0);
        CHECK(seat.offer.choices==std::vector<Id>{id});
        ++round;
        const auto result=run.step({facts},{{0,round,Operation::Pick,round,seat.offer.version,0}});
        CHECK(result.results.size()==1 && result.results.front().second==Result::Ok);
        driver.state=run.view(0);
        step(t,run.frame());
        CHECK(hero.Health==11 && !foe.redraws && driver.state.grants.empty());
        campaign::Snapshot save;
        save.engineFrame=int(run.frame());
        save.core=run.save(); save.tactics=t.save();
        save.health=save.mining=save.production=save.allies=save.epsilon=save.forces=save.universal="test";
        campaign::Snapshot restored;
        CHECK(restored.decode(save.encode()) && restored.tactics==save.tactics);
        CardSession cold(catalog,m);
        CHECK(cold.restore(restored.core));
        run=std::move(cold);
        driver.state=run.view(0);
        t={};
        CHECK(t.load(restored.tactics));
        step(t,run.frame());
        CHECK(hero.Health==11 && driver.state.campaignTactics.size()==round);
    }
    CHECK(!run.campaignRound() && driver.state.tactics.at("B04")==80);
    CHECK(t.damage(100,&hero,&foe,&gun,&player)==100);
    step(t,452);CHECK(hero.Health==11);
    step(t,453);CHECK(hero.Health==27);
    step(t,1800);CHECK(hero.Health==43);
    hero.Health=1;
    step(t,1801);CHECK(hero.Health==81);
    std::puts("PASS tactics: six C/R/P reserve-only picks, native timer records with C2 and HXM4 cold loads");
}
}
int main() {
    damage(); restAndAid(); recovery(); levelOverride(); specialAndInvalid(); sixPicks();
}
