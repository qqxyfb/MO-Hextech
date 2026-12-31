// Feed the game adapter real card policies and a changing set of engine objects.
// The simulation, order checks, trigger sampling, offers and snapshots run as in
// the plugin. Only the native object graph and unrelated sidecars are replaced.
#include "hex/integration/CampaignRoster.h"
#include "hex/integration/CampaignSix.h"
#include "hex/integration/CampaignSignals.h"
#include "hex/integration/FrameDriver.h"
#include "hex/integration/MissionProduction.h"
#include "hex/integration/RuntimeRules.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x); std::exit(1); } } while(0)

namespace {
using Ids=std::vector<hex::Id>;
enum class AbstractType {Infantry, Unit, Building, InfantryType, UnitType, BuildingType};
enum class CanBuildResult {TemporarilyUnbuildable=-1, Unbuildable=0, Buildable=1};
struct Name {const char* ID; int SideIndex=0;};
struct TriggerClass {
    inline static std::vector<TriggerClass*> Array;
    Name* Type;
    bool Enabled=false, Destroyed=false;
};
struct ScenarioClass {
    inline static ScenarioClass* Instance=nullptr;
    char FileName[260]{};
    unsigned Difficulty1=0;
    bool UserInputLocked=false;
    struct Variable {int Value=0;};
    Variable LocalVariables[100]{};
} scene;
namespace Unsorted {
bool UserInputLocked=false, TacticalActive=true;
int CurrentFrame=0;
}
struct BuildingClass;
struct HouseClass;
struct WarheadTypeClass {bool MindControl=false, Temporal=false; int infantry=10000, vehicle=10000;};
struct ProjectileType {bool AG=true;};
struct Weapon {int Damage; WarheadTypeClass* Warhead; ProjectileType* Projectile;};
struct Slot {Weapon* WeaponType=nullptr;};
struct TechnoTypeClass : Name {
    inline static std::map<std::string,TechnoTypeClass> types;
    static TechnoTypeClass* Find(const char* name) {
        auto it=types.find(name);
        return it==types.end()?nullptr:&it->second;
    }
    AbstractType kind=AbstractType::UnitType;
    int Cost=100, TechLevel=11, PowerDrain=0, Armor=0;
    bool Selectable=true, IsSelectableCombatant=true, Insignificant=false;
    Name* DeathWeapon=nullptr;
    BuildingClass* factory=nullptr;
    CanBuildResult permit=CanBuildResult::Unbuildable;
    static constexpr int MaxWeapons=18;
    int Passengers=1, IFVMode=2, WeaponCount=56;
    double Size=1,SizeLimit=1;
    bool Gunner=true,OpenTopped=true,Harvester=false,Crushable=false;
    Slot slots[MaxWeapons]{};
    AbstractType WhatAmI() const {return kind;}
    Slot& GetWeapon(size_t i,bool) {CHECK(i<MaxWeapons);return slots[i];}
    BuildingClass* FindFactory(bool allowOccupied,bool requirePower,bool check,HouseClass* owner) {
        CHECK(allowOccupied && requirePower && !check && owner);
        return factory;
    }
};
using InfantryTypeClass=TechnoTypeClass;
using UnitTypeClass=TechnoTypeClass;
using BuildingTypeClass=TechnoTypeClass;
WarheadTypeClass nativeWH,gunnerWH;
ProjectileType nativeProjectile;
Weapon missile{25,&nativeWH,&nativeProjectile}, mountedGun{30,&gunnerWH,&nativeProjectile};
TechnoTypeClass& model(const char* id,AbstractType kind=AbstractType::UnitType) {
    auto [it,added]=TechnoTypeClass::types.try_emplace(id);
    if (added) {
        it->second.ID=it->first.c_str(); // Stable even if a generated gate name was temporary.
        it->second.kind=kind;
        if(!strcmp(id,"GGI")) it->second.IFVMode=16;
        if(!strcmp(id,"ENFO")) it->second.IFVMode=12;
        if(!strcmp(id,"FV") || !strcmp(id,"AMC")) {
            it->second.slots[0].WeaponType=&missile;
            for(int slot:{2,12,16}) it->second.slots[slot].WeaponType=&mountedGun;
        }
        it->second.Armor=kind==AbstractType::InfantryType?1:2;
    }
    return it->second;
}
struct HouseClass {
    inline static HouseClass* CurrentPlayer=nullptr;
    struct Houses {
        int Count;
        HouseClass* list[32];
        HouseClass* GetItem(int i) const {return i>=0 && i<Count?list[i]:nullptr;}
        HouseClass** begin() {return list;}
        HouseClass** end() {return list+Count;}
    };
    inline static Houses Array{};
    Name* Type=nullptr;
    bool IsHumanPlayer=false, IsWinner=false, IsLoser=false, Defeated=false, RecheckPower=false;
    int ArrayIndex=0, money=5000;
    char PlainName[21]{};
    std::vector<BuildingClass*> Buildings;
    bool observing=false;
    bool IsObserver() const {return observing;}
    int Available_Money() const {return money;}
    CanBuildResult CanBuild(TechnoTypeClass* type,bool limitOnly,bool queued) const {
        CHECK(this==CurrentPlayer && !limitOnly && !queued);
        return type->permit;
    }
};
HouseClass human, friendAI, enemy;
Name europe{"Europeans"}, playerType{};
struct CellStruct {short X=0,Y=0;};
struct TechnoClass {
    inline static std::vector<TechnoClass*> Array;
    explicit TechnoClass(TechnoTypeClass& type,HouseClass& h=human):Owner(&h),Type(&type) {
        UniqueID=hex::Key(Array.size()+1);
        Array.push_back(this);
    }
    HouseClass* Owner;
    HouseClass* InitialOwner=Owner;
    struct {int NumPassengers=0; TechnoClass* FirstPassenger=nullptr;} Passengers;
    TechnoTypeClass* Type;
    TechnoClass* Transporter=nullptr;
    hex::Key UniqueID;
    int Value=100,Health=100;
    bool IsAlive=true, IsOnMap=true, InLimbo=false, MindControlledBy=false, MindControlledByAUnit=false;
    bool Deactivated=false,emp=false;
    bool IsUnderEMP() const {return emp;}
    HouseClass* MindControlledByHouse=nullptr;
    TechnoTypeClass* GetTechnoType() const {return Type;}
    AbstractType WhatAmI() const {
        if(Type->kind==AbstractType::InfantryType) return AbstractType::Infantry;
        return Type->kind==AbstractType::BuildingType ? AbstractType::Building : AbstractType::Unit;
    }
    CellStruct coords{};
    CellStruct GetMapCoords() const {return coords;}
};
struct BuildingClass:TechnoClass {
    explicit BuildingClass(const char* name,HouseClass& h=human)
        :TechnoClass(model(name,AbstractType::BuildingType),h) {h.Buildings.push_back(this);}
    struct Tag {Name* Type;};
    Tag* AttachedTag=nullptr;
    HouseClass* OriginallyOwnedByHouse=nullptr;
    bool BeingWarpedOut=false, complete=true;
};
struct MapClass {
    struct Cell {BuildingClass* building=nullptr; BuildingClass* GetBuilding() const {return building;}};
    static MapClass Instance;
    std::map<std::pair<int,int>,Cell> cells;
    Cell* TryGetCellAt(CellStruct where) {
        auto found=cells.find({where.X,where.Y});
        return found==cells.end()?nullptr:&found->second;
    }
    void place(int x,int y,BuildingClass& building) {cells[{x,y}].building=&building;}
    static int GetTotalDamage(int n,WarheadTypeClass* wh,int armor,int) {
        return (n*(armor==1?wh->infantry:wh->vehicle))/10000;
    }
};
MapClass MapClass::Instance;
struct FactoryClass {
    inline static std::vector<FactoryClass*> Array;
    hex::Key UniqueID=0;
    HouseClass* Owner=nullptr;
    TechnoClass* Object=nullptr;
    int Balance=0;
    bool IsSuspended=false,OnHold=false;
    struct {
        int Value=0, Rate=0;
        struct {
            int TimeLeft=0, elapsed=0;
            bool IsTicking() const {return TimeLeft>0;}
            int GetTimeLeft() const {return TimeLeft-elapsed;}
        } Timer;
    } Production;
    struct Queue:std::vector<TechnoTypeClass*> {int Count=0;} QueuedObjects;
};
bool usable(TechnoClass* u) {return u && u->IsAlive && u->Health>0 && !u->InLimbo && u->IsOnMap;}
bool operational(BuildingClass* b) {return usable(b) && b->complete;}
using MissionPolicy=hex::campaign::Policy;
static bool missionControlled(TechnoClass*);
std::shared_ptr<hex::Catalog> gCatalog;
std::unique_ptr<hex::FrameDriver> gDriver;
std::vector<HouseClass*> gHouses{&human};
std::array<std::array<hex::ProductionRun,4>,8> gRuns{};
std::array<int,8> gDrainBP{10000},gSuperDrain{10000};
const int gLocal=0;
static bool missionOrderAllowed(TechnoTypeClass*);
static bool missionOrderApplies(const std::string&,TechnoTypeClass*);
int lineOf(TechnoTypeClass* t) {
    return t->kind==AbstractType::InfantryType ? 0 : t->kind==AbstractType::UnitType ? 1 : -1;
}
hex::Category categoryOf(TechnoTypeClass* t) {
    return lineOf(t)==0 ? hex::Category::Infantry : lineOf(t)==1 ? hex::Category::Vehicle : hex::Category::Building;
}
hex::ProductTags productTags(int,TechnoTypeClass*) {return {};}
#include "hex/starfall/MissionProduction.inc"

struct MissionState {
    hex::campaign::Policy policy;
    hex::campaign::Trial trial;
    MissionProduction production;
    struct {void collect(hex::Facts&) {}} allies;
    // The cargo/credit correlation has its own test. Here its return value is
    // an independent live signal; ownership alone cannot open the mining gate.
    struct {bool working=false; bool tick(hex::Facts&) const {return working;}} mining;
    unsigned observations=0;
    bool sawLock=false;
    std::string lastSample;
};
std::unique_ptr<MissionState> mission;
int seatOf(const HouseClass* owner) {return owner && owner==gHouses.front()?0:-1;}
#include "hex/starfall/MissionAccess.inc"
#include "hex/starfall/MissionEntry.inc"
struct Seat {
    bool has(const char* id) const {
        for(const auto& g:gDriver->current().view(0).grants) if(g.card==id) return true;
        return false;
    }
} alliedSeats[1];
bool gLogEnabled=true;
void log(const std::string&) {}
#include "hex/starfall/MissionWorld.inc"

struct Port : hex::WorldPort {
    hex::Facts facts;
    hex::Report result;
    std::vector<hex::Facts> read(hex::Frame) const override {return {facts};}
    bool tryCommit(hex::Frame,const hex::Report& report) override {
        result=report;
        CHECK(report.cashDelta.size()==1 && report.cashDelta[0]==0);
        return true;
    }
} port;

std::string pilotSettings;
bool plan(MissionState& target,hex::Match& match,const std::string& request,
          bool load=false,const char* selection="All",const char* wrongFile="") {
    std::istringstream settings(std::string(scene.FileName)==MissionPolicy::map?pilotSettings:
        std::string("[HX.Campaign]\nTrialMap=")+selection+"\n");
    const auto matches=[&](const char* name,int bytes,unsigned crc) {
        if(!strcmp(name,wrongFile)) return false;
        if(!strcmp(name,"rulesmo.ini")) return bytes==2290353 && crc==0x70B6AECFu;
        if(!strcmp(name,MissionPolicy::map)) return bytes==427052 && crc==0x71EC8835u;
        const auto* row=hex::campaign::lookup(name);
        return row && bytes==row->bytes && crc==row->crc;
    };
    return missionPlan(&scene,&human,load,request,settings,9783,matches,target,match);
}
void enter(const char* key="AREDDAWN.MAP",unsigned difficulty=0,bool six=false) {
    TechnoClass::Array.clear();
    TechnoTypeClass::types.clear();
    TriggerClass::Array.clear();
    MapClass::Instance.cells.clear();
    human={}; friendAI={}; enemy={}; human.IsHumanPlayer=true;
    friendAI.ArrayIndex=1; friendAI.Type=&europe;
    HouseClass::Array={};
    HouseClass::Array.Count=32;
    HouseClass::CurrentPlayer=&human;
    ScenarioClass::Instance=&scene;
    scene={}; Unsorted::TacticalActive=true; Unsorted::UserInputLocked=false; Unsorted::CurrentFrame=0;
    mission=std::make_unique<MissionState>();
    hex::Match match;
    const auto* row=hex::campaign::lookup(key);
    playerType={row ? row->country : "UnitedStates",row ? row->side : 0};
    human.Type=&playerType;
    human.ArrayIndex=row ? row->houseIndex : 0;
    CHECK(human.ArrayIndex>=0 && human.ArrayIndex<HouseClass::Array.Count);
    friendAI.ArrayIndex=human.ArrayIndex==1?0:1;
    HouseClass::Array.list[friendAI.ArrayIndex]=&friendAI;
    HouseClass::Array.list[human.ArrayIndex]=&human;
    CHECK(!strcpy_s(human.PlainName,row ? row->house : MissionPolicy::house));
    CHECK(!strcpy_s(scene.FileName,key));
    scene.Difficulty1=difficulty;
    CHECK(plan(*mission,match,key));
    match.campaignRounds=six ? hex::campaign::sixRounds(mission->trial,mission->policy) : mission->policy.rounds;
    gDriver=std::make_unique<hex::FrameDriver>(hex::CardSession(*gCatalog,match));
    CHECK(gDriver->current().enabled());
}
const hex::HouseState& state() {return gDriver->current().view(0);}
bool eligible(const char* id) {return port.facts.campaignEligible.count(id)!=0;}
void step(std::vector<hex::Intent> commands={}) {
    mission->production.observe();
    port.facts=missionFacts();
    const auto frame=gDriver->current().frame()+1;
    CHECK(gDriver->advance(frame,port,std::move(commands))==hex::Advance::Applied);
    ++Unsorted::CurrentFrame;
}
void pick(hex::Result expected=hex::Result::Ok,unsigned slot=0) {
    const auto& p=state();
    CHECK(!p.queue.empty());
    step({{0,p.lastSequence+1,hex::Operation::Pick,p.queue.front().id,p.offer.version,slot}});
    CHECK(port.result.results.size()==1 && port.result.results.front().second==expected);
}
void release() {
    scene.UserInputLocked=true; step();
    CHECK(!port.facts.campaignPlayable && state().queue.empty());
    scene.UserInputLocked=false; step();
    CHECK(port.facts.campaignPlayable);
}
void coldSession() {
    const auto& session=gDriver->current();
    // Restore the story witness and the core from the same snapshot. The
    // effect sections are stand-ins here, each has a dedicated round trip.
    hex::campaign::Snapshot saved;
    saved.engineFrame=Unsorted::CurrentFrame;
    saved.core=session.save();
    saved.sawLock=mission->sawLock;
    saved.observations=mission->observations;
    saved.health=saved.production=saved.mining=saved.allies=saved.epsilon=saved.forces="fixture";
    if(session.matchConfig().campaignSix()) saved.tactics=saved.universal="fixture";
    mission->sawLock=false; mission->observations=0;
    hex::campaign::Snapshot read;
    CHECK(read.decode(saved.encode()));
    MissionState restored;
    hex::Match match;
    CHECK(plan(restored,match,"",true));
    match.campaignRounds=session.matchConfig().campaignSix() ?
        hex::campaign::sixRounds(restored.trial,restored.policy) : restored.policy.rounds;
    hex::CardSession next(*gCatalog,match);
    CHECK(next.restore(read.core) && next.save()==session.save());
    CHECK(missionHistory(restored.trial,read,next));
    if(next.view(0).offerSerial) {
        auto lost=read;
        lost.sawLock=false;
        if(!restored.trial.row || (restored.trial.difficulty & restored.trial.row->lockMask))
            CHECK(!missionHistory(restored.trial,lost,next));
        if(read.observations) {
            lost=read;
            lost.observations=0;
            CHECK(!missionHistory(restored.trial,lost,next));
        }
    }
    mission->observations=read.observations; mission->sawLock=read.sawLock;
    gDriver=std::make_unique<hex::FrameDriver>(std::move(next));
}
void handover() {
    model("GAPOWR",AbstractType::BuildingType).TechLevel=1;
    model("GAPILE",AbstractType::BuildingType).TechLevel=1;
    model("GAREFN",AbstractType::BuildingType).TechLevel=2;
    model("GADEPO",AbstractType::BuildingType).TechLevel=3;
}

void pilot(unsigned level) {
    enter("AREDDAWN.MAP",level);
    auto& gi=model("E1",AbstractType::InfantryType);
    auto& fv=model("FV");
    TechnoClass soldier(gi),car(fv),reinforcement(model("ABRM"),friendAI);
    BuildingClass barracks("GAPILE",friendAI),factory("GAWEAP",friendAI);
    gi.factory=&barracks;
    fv.factory=&factory;
    gi.permit=fv.permit=CanBuildResult::Buildable;
    step();
    CHECK(!port.facts.campaignPlayable && state().queue.empty());
    Unsorted::UserInputLocked=true; step();
    CHECK(mission->sawLock && !eligible("HX_U_ECO_03") && !eligible("HX_A_IFV_03"));
    CHECK(eligible("HX_A_IFV_01") && eligible("HX_A_IFV_02") && !eligible("HX_US_ARM_01"));
    barracks.Owner=&human;
    human.money=0;
    gi.permit=CanBuildResult::TemporarilyUnbuildable;
    step();
    CHECK(eligible("HX_U_ECO_03") && !port.facts.campaignReady && state().queue.empty());
    Unsorted::UserInputLocked=false; scene.UserInputLocked=true; step();
    CHECK(!port.facts.campaignPlayable);
    scene.UserInputLocked=false; Unsorted::TacticalActive=false; step();
    CHECK(!port.facts.campaignPlayable);
    Unsorted::TacticalActive=true; step();
    CHECK(port.facts.campaignReady==1 && state().queue.size()==1 && state().queue.front().id==1 && state().rerolls==1);
    for(const auto& id:state().offer.choices)
        CHECK(id!="HX_U_ECO_03" && id!="HX_A_IFV_03" && id!="HX_US_ARM_01");
    pick();
    reinforcement.Owner=&human;
    step();
    CHECK(port.facts.campaignReady==5 && eligible("HX_US_ARM_01") && !eligible("HX_US_ARM_02"));
    CHECK(state().queue.empty() && gDriver->current().campaignRound()==2);
    coldSession();
    reinforcement.Health=0; barracks.emp=true;
    handover();
    step();
    CHECK(port.facts.campaignReady==1 && !eligible("HX_US_ARM_01") && state().queue.empty());
    factory.Owner=&human; factory.MindControlledByHouse=&human; factory.OriginallyOwnedByHouse=&enemy;
    step();
    CHECK(!eligible("HX_A_IFV_03") && state().queue.empty());
    factory.OriginallyOwnedByHouse=&friendAI;
    step();
    CHECK(port.facts.campaignReady==3 && eligible("HX_A_IFV_03") && state().queue.size()==1 && state().queue.front().id==2);
    CHECK(!eligible("HX_U_ECO_03") && state().rerolls==1);
    pick();
    step();
    CHECK(state().queue.size()==1 && state().queue.front().id==3 && state().rerolls==1 && !(port.facts.campaignReady&4));
    for(const auto& id:state().offer.choices) CHECK(id!="HX_US_ARM_01" && id!="HX_US_ARM_02");
    pick(); step();
    CHECK(state().grants.size()==3 && !gDriver->current().campaignRound() && state().queue.empty());
    coldSession();
    std::printf("PASS simulated pilot level=%u: input locks, orders, early rescue and loss, three rounds\n",level);
}

void weaponsAndEnd() {
    enter();
    auto& gi=model("E1",AbstractType::InfantryType);
    model("E2",AbstractType::InfantryType); model("HTNK");
    TechnoClass soldier(gi);
    ProjectileType projectile;
    WarheadTypeClass wh;
    Weapon weapon{100,&wh,&projectile};
    gi.slots[0].WeaponType=&weapon;
    wh.vehicle=0;
    release();
    CHECK(eligible("HX_U_UNI_01") && !eligible("HX_U_UNI_02"));
    wh.vehicle=10000; wh.MindControl=true;
    step();
    CHECK(!eligible("HX_U_UNI_01") && !eligible("HX_U_UNI_02"));
    wh.MindControl=false; wh.Temporal=true; step();
    CHECK(!eligible("HX_U_UNI_01") && !eligible("HX_U_UNI_02"));
    wh.Temporal=false; weapon.Damage=1; step();
    CHECK(!eligible("HX_U_UNI_01") && !eligible("HX_U_UNI_02"));
    weapon.Damage=100; step();
    CHECK(eligible("HX_U_UNI_01") && eligible("HX_U_UNI_02"));
    Name counter{"01000243"}, end{"01000242"};
    TriggerClass attack{&counter,true,true}, loss{&end,false};
    TriggerClass::Array={&attack,&loss};
    step(); CHECK(!(port.facts.campaignReady&4));
    attack.Destroyed=false; step(); CHECK(port.facts.campaignReady&4);
    loss.Enabled=true; step();
    CHECK(port.facts.campaignEnded && state().queue.empty() && !gDriver->current().campaignRound());
    std::puts("PASS pilot: live weapons, non-damaging warheads, counterattack and failure cancellation");
}

void deployedAndPair() {
    enter("AEAGLESFLY.MAP");
    TechnoClass tanya(model("TANY",AbstractType::InfantryType),friendAI);
    TechnoClass soldier(model("E1",AbstractType::InfantryType));
    release(); CHECK(state().queue.empty());
    tanya.Owner=&human;
    tanya.InLimbo=true; tanya.Transporter=&soldier;
    step(); CHECK(state().queue.empty());
    tanya.InLimbo=false; tanya.Transporter=nullptr;
    step();
    CHECK(state().offer.choices==Ids({"HX_US_INF_01","HX_A_INF_01","HX_U_UNI_06"}));
    coldSession();
    const auto version=state().offer.version;
    tanya.MindControlledByAUnit=true;
    pick(hex::Result::Stale);
    CHECK(state().offer.version>version && state().offer.choices==Ids({"HX_A_INF_01","HX_U_UNI_06"}));
    CHECK(!state().lastSequence && state().grants.empty());
    HouseClass::CurrentPlayer=&friendAI; step();
    CHECK(!port.facts.active && !port.facts.campaignPlayable && state().grants.empty());
    HouseClass::CurrentPlayer=&human;
    pick(); CHECK(state().grants.size()==1);

    enter("SRECH.MAP",2);
    TechnoClass volk(model("VOLKOV",AbstractType::InfantryType));
    TechnoClass dog(model("CHITZ",AbstractType::InfantryType),enemy);
    release(); CHECK(state().queue.empty());
    dog.Owner=&human; step();
    CHECK(state().offer.choices==Ids({"HX_USR_VOLK_01","HX_U_UNI_06"}));
    dog.Owner=&enemy;
    pick(hex::Result::Stale);
    CHECK(state().offer.choices==Ids({"HX_U_UNI_06"}) && !state().rerolls);
    std::puts("PASS mainline: deployment, paired units, owner changes, stale clicks and cold restore");
}

void ordersMiningAndSignals() {
    enter("AGHOST.MAP",1);
    TechnoClass seal(model("GHOST",AbstractType::InfantryType));
    auto& gi=model("E1",AbstractType::InfantryType);
    BuildingClass barracks("GAPILE",friendAI);
    gi.factory=&barracks; gi.permit=CanBuildResult::Buildable;
    release(); CHECK(state().queue.empty());
    barracks.Owner=&human; barracks.complete=false; step();
    CHECK(!eligible("HX_U_ECO_03") && state().queue.empty());
    barracks.complete=true; gi.Cost=0; step();
    CHECK(state().queue.empty());
    gi.Cost=120; gi.permit=CanBuildResult::Unbuildable; step();
    CHECK(state().queue.empty());
    gi.permit=CanBuildResult::TemporarilyUnbuildable; step();
    CHECK(eligible("HX_U_ECO_03") && state().offer.choices.size()==3);
    barracks.Health=0; pick(hex::Result::Stale);
    CHECK(!eligible("HX_U_ECO_03") && state().offer.choices==Ids({"HX_US_INF_01"}));

    enter("AROADTRIP.MAP");
    TechnoClass truck(model("CMIN"));
    BuildingClass refinery("GAREFN");
    release(); CHECK(state().queue.empty());
    mission->mining.working=true;
    refinery.complete=false; step(); CHECK(state().queue.empty());
    refinery.complete=true; step();
    CHECK(state().offer.choices==Ids({"HX_A_ECO_01","HX_A_CHR_01"}));
    mission->mining.working=false; pick(hex::Result::Stale);
    CHECK(state().offer.choices==Ids({"HX_A_CHR_01"}));

    enter("FEMPIRE.MAP");
    TechnoClass vehicle(model("JACKAL")), rider(model("GGI",AbstractType::InfantryType),enemy);
    Name name{"01000333"};
    TriggerClass arrival{&name,true};
    TriggerClass::Array={&arrival};
    release();
    CHECK((mission->observations&hex::campaign::Story::stagedTrigger) && state().queue.empty());
    arrival.Enabled=false;
    TechnoClass tank(model("KTNK"));
    step();
    CHECK(!eligible("HX_F_V1C_07") && state().offer.choices==Ids({"HX_U_UNI_08"}));
    std::puts("PASS mainline: busy vs destroyed factory, working refinery, historical trigger plus live entry");
}

void reactorsAndTransition() {
    using Story=hex::campaign::Story;
    enter("EDILEMMA.MAP");
    Name ussr{"USSR"}, original{"01000088"}, unrelated{"01000222"}, signal{"01000158"};
    BuildingClass::Tag tag{&original}, otherTag{&unrelated};
    enemy.Type=&ussr;
    TriggerClass next{&signal,true};
    TriggerClass::Array={&next};
    release();
    CHECK(!mission->observations && state().queue.empty()); // signal alone is insufficient
    next.Enabled=false;
    std::deque<BuildingClass> reactors;
    const CellStruct sites[]={{217,158},{149,203},{222,158},{175,81},{148,263}};
    for (auto site:sites) {
        auto& b=reactors.emplace_back("NANRCT",enemy);
        b.AttachedTag=&tag;
        MapClass::Instance.place(site.X,site.Y,b);
    }
    reactors.back().AttachedTag=&otherTag;
    step(); CHECK(!mission->observations);
    reactors.back().AttachedTag=&tag; reactors.front().Owner=&friendAI;
    step(); CHECK(!mission->observations);
    reactors.front().Owner=&enemy;
    step(); CHECK(mission->observations==Story::reactorsSeen);
    for (size_t i=0;i+1<reactors.size();++i) reactors[i].Health=0;
    next.Enabled=true; step();
    CHECK(mission->observations==Story::reactorsSeen && state().queue.empty());
    coldSession();
    next.Enabled=false;
    reactors.back().Health=0;
    step(); CHECK(mission->observations==Story::reactorsSeen && state().queue.empty());
    // The camera has already released player input. The stage marker is
    // transient and must survive both its disappearance and a cold restore.
    next.Enabled=true; step();
    CHECK(mission->observations==(Story::reactorsSeen|Story::nextObjective) && state().queue.empty());
    next.Enabled=false; coldSession();
    TechnoClass expert(model("YURI",AbstractType::InfantryType),friendAI);
    step(); CHECK(state().queue.empty());
    expert.Owner=&human; step();
    CHECK(state().offer.choices==Ids({"HX_E_MIND_01"}));
    pick(); next.Enabled=true; step();
    CHECK(state().grants.size()==1 && state().queue.empty());
    std::puts("PASS EDILEMMA: five tagged reactors, unlock before transition, two cold restores, live team");
}

void spireAndYard() {
    using Story=hex::campaign::Story;
    enter("AHYST.MAP",1);
    BuildingClass tower("CARADI",friendAI);
    MapClass::Instance.place(142,97,tower);
    TechnoClass scout(model("CLEG",AbstractType::InfantryType));
    scout.coords={139,97};
    release(); CHECK(!mission->observations && state().queue.empty());
    scout.coords={140,97}; scout.Owner=&friendAI;
    step(); CHECK(!mission->observations);
    scout.Owner=&human; tower.Health=0;
    step(); CHECK(!mission->observations);
    tower.Health=100; scene.UserInputLocked=true;
    step(); CHECK(mission->observations==Story::spireVisited && state().queue.empty());
    coldSession(); scout.coords={95,81}; tower.Health=0; scene.UserInputLocked=false;
    step(); CHECK(state().offer.choices==Ids({"HX_A_CHR_02"}));
    pick(); step(); CHECK(state().queue.empty());

    enter("EBREED.MAP",2);
    BuildingClass yard("YACNST",enemy);
    MapClass::Instance.place(65,66,yard);
    scene.LocalVariables[7].Value=1;
    release(); CHECK(!mission->observations && state().queue.empty());
    scene.LocalVariables[7].Value=0; yard.Owner=&human;
    step(); CHECK(!mission->observations);
    scene.LocalVariables[7].Value=1; yard.MindControlledByAUnit=true;
    step(); CHECK(!mission->observations);
    yard.MindControlledByAUnit=false; step();
    CHECK(mission->observations==Story::yardRecaptured && state().queue.empty());
    coldSession(); scene.LocalVariables[7].Value=0;
    TechnoClass brute(model("BRUTE",AbstractType::InfantryType));
    step(); CHECK(state().offer.choices==Ids({"HX_E_GENE_01"}));
    std::puts("PASS AHYST/EBREED: actual spire visit, recaptured yard plus local variable and later arrivals");
}

// Synthetic mission worlds exercise the adapter for every compiled profile.
// They prove that the configured gates can be reached with matching engine
// inputs. They do not prove that a native mission script produces those inputs.
struct SimulatedMap {
    const hex::campaign::CampaignProfile& row;
    const unsigned level;
    std::deque<TechnoClass> units;
    std::deque<BuildingClass> buildings;
    std::deque<Name> names;
    std::deque<TriggerClass> triggers;
    Name soviet{"USSR"}, original{"01000088"}, scripted{"SP_EFFECT"};
    BuildingClass::Tag tag{&original};
    WarheadTypeClass warhead;
    ProjectileType projectile;
    Weapon weapon{100,&warhead,&projectile};
    BuildingClass* factory=nullptr;
    bool reality() const {return std::string_view(row.map)=="EREALITY.MAP";}
    SimulatedMap(const hex::campaign::CampaignProfile& profile,unsigned difficulty)
        :row(profile),level(difficulty) {}
    void expect(bool ok,const char* why,const char* card="") const {
        if(ok) return;
        std::fprintf(stderr,"%s level %u: %s %s\n",row.map,level,why,card);
        std::exit(1);
    }
    static AbstractType kind(std::string_view id) {
        using hex::campaign::contains;
        if(contains("ADOG AMEDIC ARMR ARSO ASSN BRUTE CHITZ CLEG COVE DESO DOG DUNE E1 E2 ENFO ENGINEER "
                    "FENGINEER FLAKT FLAMER GGI GHOST HARP HUNTR INTRUDER IVAN JUMPJET KNIGHT RIOT SBTR "
                    "SENGINEER SHK SHOCK SIEG SNIPE TANY UNDER VIRUS VOLKOV YENGINEER YURI YURIPR",id))
            return AbstractType::InfantryType;
        if(contains("ATESLA GACNST GACPIL GADEPO GAGATE_C GAGATE_D GAGUN GAPILL GAPOST GAREFN GAWALL GTGCAN "
                    "NABNKR NACNST NAFLAK NAGATE_A NAGATE_B NAHAND NALASR NASAM NASCOM NAWALL TESLA YAGGUN",id))
            return AbstractType::BuildingType;
        return AbstractType::UnitType;
    }
    TechnoClass& deploy(const std::string& id,HouseClass& h) {
        if(kind(id)==AbstractType::BuildingType) return buildings.emplace_back(id.c_str(),h);
        return units.emplace_back(model(id.c_str(),kind(id)),h);
    }
    void enable(const char* id) {
        auto& type=names.emplace_back(Name{id});
        auto& trigger=triggers.emplace_back(TriggerClass{&type,true});
        TriggerClass::Array.push_back(&trigger);
    }
    void noEntry() {
        // Neither a missing scenario nor a substitute controller can operate
        // the queue. A scene with no local units cannot draw from AI rosters.
        ScenarioClass::Instance=nullptr; step();
        expect(!port.facts.active && state().queue.empty(),"missing scenario");
        ScenarioClass::Instance=&scene;
        HouseClass::CurrentPlayer=&friendAI; step();
        expect(!port.facts.active && state().queue.empty(),"foreign controller");
        HouseClass::CurrentPlayer=&human;
        human.IsHumanPlayer=false; step();
        expect(!port.facts.active && state().queue.empty(),"AI controller");
        human.IsHumanPlayer=true;
        model("E2",AbstractType::InfantryType); model("HTNK");
        for(const auto& id:mission->trial.excluded) {
            // The E23 hero is delivered only after the briefing. Never
            // register a vehicle placeholder with the same type ID.
            if(reality() && id.rfind("LIBRA",0)==0 && id!="LIBRA5") continue;
            auto& u=deploy(id,human);
            u.Type->slots[0].WeaponType=&weapon;
            expect(!missionOwned(&u),"protected model",id.c_str());
        }
        for(const auto& id:mission->trial.focus) deploy(id,friendAI);
        factory=&buildings.emplace_back("TEST_FACTORY",friendAI);
        for(const auto& id:mission->trial.production) {
            auto& t=model(id.c_str(),kind(id));
            t.factory=factory;
            t.permit=CanBuildResult::Buildable;
        }
        if(reality()) {
            // An old marker, a prop or a unit with scripted death behavior
            // must not substitute for an ordinary combatant.
            for(auto id:{"SP_PLACEHOLDER","MDUMMY_MARKER","CDUMMY_MARKER","PENT_PROP","TALENT_FAKE",
                         "NOT_SELECTABLE","CIVILIAN","INSIGNIFICANT","STORY_DEATH"}) {
                auto& type=model(id,AbstractType::InfantryType);
                type.slots[0].WeaponType=&weapon;
                if(!strcmp(id,"NOT_SELECTABLE")) type.Selectable=false;
                if(!strcmp(id,"CIVILIAN")) type.IsSelectableCombatant=false;
                if(!strcmp(id,"INSIGNIFICANT")) type.Insignificant=true;
                if(!strcmp(id,"STORY_DEATH")) type.DeathWeapon=&scripted;
                auto& dummy=units.emplace_back(type);
                expect(!missionOwned(&dummy),"story dummy",id);
            }
            enable("01000469"); // mission trigger precedes the real combatants
        }
        release();
        expect(port.facts.campaignEligible.empty() && !port.facts.campaignReady &&
               state().queue.empty() && gDriver->current().campaignRound()==1,"premature deal");
    }
    void placePlayer() {
        if(reality()) {
            // No specific JUMPJET or other named placeholder is required.
            // A weaponless real infantryman and an unrelated vehicle witness
            // the two eligibility tests independently.
            auto& infantry=deploy("E2",human);
            infantry.Type->slots[0].WeaponType=nullptr;
            auto& shooter=deploy("HTNK",human);
            shooter.Type->slots[0].WeaponType=&weapon;
            triggers.front().Enabled=false;
        } else {
            for(const auto& id:mission->trial.focus) {
                auto& u=deploy(id,human);
                if(u.WhatAmI()!=AbstractType::Building) u.Type->slots[0].WeaponType=&weapon;
                u.coords={142,97};
            }
        }
        factory->Owner=&human;
        mission->mining.working=mission->trial.focus.count("CMIN") && mission->trial.focus.count("GAREFN");
    }
    void signal() {
        for(const auto& group:mission->trial.groups) for(const auto& gate:group) {
            if(gate.rfind("__TRIGGER_",0)==0 && !reality()) enable(gate.c_str()+10);
            if(gate=="__SPIRE__") MapClass::Instance.place(142,97,buildings.emplace_back("CARADI",friendAI));
            if(gate=="__LOCAL_7__") {
                MapClass::Instance.place(65,66,buildings.emplace_back("YACNST"));
                scene.LocalVariables[7].Value=1;
            }
            if(gate=="__REACTORS__") {
                enemy.Type=&soviet;
                std::vector<BuildingClass*> sites;
                for(const auto& loc:hex::campaign::Story::reactors) {
                    auto& b=buildings.emplace_back("NANRCT",enemy);
                    b.AttachedTag=&tag;
                    MapClass::Instance.place(loc.x,loc.y,b);
                    sites.push_back(&b);
                }
                step();
                expect(mission->observations==hex::campaign::Story::reactorsSeen,"reactor witness");
                for(auto* b:sites) b->Health=0;
                enable("01000158");
            }
        }
    }
    void missingGate(const hex::campaign::Models& group) {
        // Withdraw just one conjunct. A fully empty map would not catch an
        // accidental change from requiring A and B to accepting either one.
        using Story=hex::campaign::Story;
        const auto saved=mission->observations;
        const auto mining=mission->mining.working;
        const auto yard=scene.LocalVariables[7].Value;
        BuildingClass* tower=nullptr;
        std::vector<TechnoClass*> hidden;
        std::vector<TriggerClass*> disabled;
        for(auto* u:TechnoClass::Array) {
            if(u->Owner==&human && group.count(u->Type->ID)) {
                hidden.push_back(u);
                u->Owner=&friendAI;
            }
        }
        if(group.count("__ORDER__")) factory->Owner=&friendAI;
        if(group.count("__MINING__")) mission->mining.working=false;
        if(group.count("__LOCAL_7__")) {
            mission->observations&=~Story::yardRecaptured;
            scene.LocalVariables[7].Value=0;
        }
        if(group.count("__REACTORS__")) mission->observations&=~(Story::reactorsSeen|Story::nextObjective);
        if(group.count("__SPIRE__")) {
            mission->observations&=~Story::spireVisited;
            tower=missionBuildingAt(142,97,"CARADI");
            expect(tower!=nullptr,"missing spire fixture");
            tower->IsOnMap=false;
        }
        if(group.begin()->rfind("__TRIGGER_",0)==0) {
            mission->observations&=~Story::stagedTrigger;
            for(auto& trigger:triggers) if(trigger.Enabled && group.count(std::string("__TRIGGER_")+trigger.Type->ID)) {
                trigger.Enabled=false;
                disabled.push_back(&trigger);
            }
        }
        const auto missing=missionFacts();
        expect(missing.campaignPlayable && !missing.campaignReady,"entry gate ignored",group.begin()->c_str());
        for(auto* u:hidden) u->Owner=&human;
        if(tower) tower->IsOnMap=true;
        for(auto* trigger:disabled) trigger->Enabled=true;
        mission->observations=saved;
        scene.LocalVariables[7].Value=yard;
        mission->mining.working=mining;
        factory->Owner=&human;
    }
    void withhold(const hex::campaign::Rule& rule) {
        const auto contains=[](const auto& ids,const auto& id) {
            return std::find(ids.begin(),ids.end(),id)!=ids.end();
        };
        const bool mining=mission->mining.working;
        std::vector<TechnoClass*> withheld;
        if(rule.condition=="Order") factory->Owner=&friendAI;
        else if(rule.condition=="Mining") mission->mining.working=false;
        else if(rule.condition=="AmmoInfantry" || rule.condition=="AnyShooter") warhead.infantry=0;
        else if(rule.condition=="AmmoArmor") warhead.vehicle=0;
        else {
            const auto& ids=rule.partners.empty()?rule.models:rule.partners;
            for(auto* u:TechnoClass::Array) {
                if(u->Owner!=&human) continue;
                if(rule.condition=="AnyInfantry" ? u->WhatAmI()==AbstractType::Infantry : contains(ids,u->Type->ID)) {
                    withheld.push_back(u);
                    u->Owner=&friendAI;
                }
            }
            // A combat model that can still be ordered is otherwise legal.
            factory->Owner=&friendAI;
        }
        const auto missing=missionFacts();
        expect(!missing.campaignEligible.count(rule.id),"condition ignored",rule.id.c_str());
        if(reality()) {
            const auto* other=rule.condition=="AnyInfantry"?"HX_U_UNI_01":"HX_U_UNI_06";
            expect(missing.campaignEligible.count(other)!=0,"unrelated E23 eligibility lost",other);
        }
        for(auto* u:withheld) u->Owner=&human;
        factory->Owner=&human;
        warhead.infantry=warhead.vehicle=10000;
        mission->mining.working=mining;
    }
    unsigned run() {
        enter(row.map,level);
        noEntry();
        scene.UserInputLocked=true;
        placePlayer();
        signal();
        step();
        expect(!port.facts.campaignPlayable && state().queue.empty(),"deal during input lock");
        Ids expected;
        for(const auto& item:row.cards)
            if(item.difficultyMask & (1u<<level)) expected.emplace_back(item.id);
        expect(port.facts.campaignEligible==hex::campaign::Models(expected.begin(),expected.end()),
               "eligible cards differ from reviewed ceiling");
        for(const auto& rule:mission->policy.cards) withhold(rule);
        scene.UserInputLocked=false;
        expect(missionFacts().campaignReady==1,"all entry conditions present");
        for(const auto& group:mission->trial.groups) missingGate(group);
        step();
        expect(state().offer.choices==expected && state().queue.size()==1 && !state().rerolls,"first hand");
        coldSession();
        expect(state().offer.choices==expected,"pending hand changed after restore");
        const auto beforePick=gDriver->current().save();
        const auto match=gDriver->current().matchConfig();
        for(unsigned index=0;index<expected.size();++index) {
            hex::CardSession choice(*gCatalog,match);
            expect(choice.restore(beforePick),"cannot restore pending offer");
            gDriver=std::make_unique<hex::FrameDriver>(std::move(choice));
            pick(hex::Result::Ok,index);
            coldSession();
            step(); step();
            expect(state().grants.size()==1 && state().grants[0].card==expected[index] &&
                   state().queue.empty() && !gDriver->current().campaignRound(),"grant after restore",expected[index].c_str());
            bool target=false;
            for(auto* u:TechnoClass::Array) {
                if(!missionCardApplies(expected[index],u)) continue;
                expect(u->Owner==&human,"AI target",u->Type->ID);
                target=true;
            }
            expect(target,"no permitted recipient",expected[index].c_str());
        }
        return unsigned(expected.size());
    }
};

void identities() {
    unsigned cases=0;
    const auto check=[](const char* key,unsigned level) {
        enter(key,level);
        MissionState probe;
        hex::Match fresh;
        CHECK(plan(probe,fresh,key) && fresh.campaignId==gDriver->current().matchConfig().campaignId);
        CHECK(!plan(probe,fresh,"UNRELATED.MAP"));
        CHECK(!plan(probe,fresh,"",true,"All",key));
        CHECK(!plan(probe,fresh,key,false,"All","rulesmo.ini"));
        CHECK(plan(probe,fresh,key,false,"Off")==!mission->trial.row);
        CHECK(plan(probe,fresh,"",true) && fresh.campaignId==gDriver->current().matchConfig().campaignId);
        CHECK(fresh.sides.size()==1 && fresh.campaign && fresh.campaignFixed==bool(mission->trial.row));
        friendAI.IsHumanPlayer=true;
        CHECK(!plan(probe,fresh,key));
        friendAI.IsHumanPlayer=false; human.IsHumanPlayer=false;
        CHECK(!plan(probe,fresh,key));
        human.IsHumanPlayer=true; human.observing=true;
        CHECK(!plan(probe,fresh,key) && !missionFacts().active);
        human.observing=false;
        auto& slot=HouseClass::Array.list[human.ArrayIndex];
        slot=&friendAI; CHECK(!plan(probe,fresh,key)); slot=&human;
        ++human.ArrayIndex; CHECK(!plan(probe,fresh,key)); --human.ArrayIndex;
        ++playerType.SideIndex; CHECK(!plan(probe,fresh,key)); --playerType.SideIndex;
        const auto name=playerType.ID; playerType.ID="Foreign";
        CHECK(!plan(probe,fresh,key)); playerType.ID=name;
        human.PlainName[0]='?'; CHECK(!plan(probe,fresh,key,true));
        human.PlainName[0]=(mission->trial.row?mission->trial.row->house:MissionPolicy::house)[0];
        scene.Difficulty1=3; CHECK(!plan(probe,fresh,key));
        scene.Difficulty1=(level+1)%3;
        CHECK(plan(probe,fresh,key) && fresh.campaignId!=gDriver->current().matchConfig().campaignId);
    };
    for(unsigned level=0;level<3;++level) {
        check(MissionPolicy::map,level); ++cases;
        for(const auto& row:hex::campaign::profiles()) { check(row.map,level); ++cases; }
    }
    CHECK(cases==78*3);
    std::printf("PASS native entry policy: %u scenario/difficulty pairs, selection, files, controller and cold identity\n",cases);
}
void passengers() {
    enter();
    TechnoClass engineer(model("ENGINEER",AbstractType::InfantryType));
    CHECK(missionCardApplies("HX_U_UNI_06",&engineer));
    CHECK(!missionCardApplies("HX_U_UNI_01",&engineer) && !missionCardApplies("HX_A_IFV_02",&engineer));
    CHECK(missionCardApplies("HX_U_STR_24",&engineer)==mission->policy.prismatic);
    enter("AROADTRIP.MAP");
    TechnoClass vehicle(model("FV")), soldier(model("E1",AbstractType::InfantryType));
    vehicle.Passengers={1,&soldier}; soldier.Transporter=&vehicle;
    CHECK(!missionOwned(&soldier) && missionRescue(&vehicle) && !missionCrew(&vehicle,&soldier));
    soldier.Owner=&friendAI; CHECK(!missionRescue(&vehicle));
    soldier.Owner=&human; soldier.MindControlledBy=true; CHECK(!missionRescue(&vehicle));
    soldier.MindControlledBy=false; vehicle.Passengers.NumPassengers=2; CHECK(!missionRescue(&vehicle));
    vehicle.Passengers.NumPassengers=1; soldier.Transporter=nullptr; CHECK(!missionRescue(&vehicle));
    enter("AZEROSIGNAL.MAP");
    TechnoClass amc(model("AMC")), enforcer(model("ENFO",AbstractType::InfantryType));
    amc.Passengers={1,&enforcer}; enforcer.Transporter=&amc;
    CHECK(missionRescue(&amc) && missionCrew(&amc,&enforcer));
    CHECK(missionFacts().campaignEligible.count("HX_A_IFV_02"));
    enforcer.Type->Size=2;
    CHECK(!missionFacts().campaignEligible.count("HX_A_IFV_02"));
    enforcer.Type->Size=1; amc.Type->slots[12].WeaponType=&missile;
    CHECK(!missionFacts().campaignEligible.count("HX_A_IFV_02"));
    amc.Type->slots[12].WeaponType=&mountedGun;
    amc.Owner=&enemy;
    CHECK(!missionRescue(&amc) && !missionCrew(&amc,&enforcer));
    enter("FEMPIRE.MAP");
    TechnoClass jackal(model("JACKAL")), gi(model("GGI",AbstractType::InfantryType));
    CHECK(!missionFacts().campaignEligible.count("HX_F_V1C_07"));
    gi.Type->slots[0].WeaponType=&missile;
    CHECK(missionFacts().campaignEligible.count("HX_F_V1C_07"));
    jackal.Deactivated=true; CHECK(!missionFacts().campaignEligible.count("HX_F_V1C_07"));
    jackal.Deactivated=false; jackal.emp=true; CHECK(!missionFacts().campaignEligible.count("HX_F_V1C_07"));
    jackal.emp=false; jackal.Type->OpenTopped=false;
    CHECK(!missionFacts().campaignEligible.count("HX_F_V1C_07"));
    std::puts("PASS IFV crew and rescue, JACKAL real weapons, powered carrier and shared owner");
}
void combatOrders() {
    unsigned samples=0;
    for(const auto& row:hex::campaign::profiles()) for(unsigned level=0;level<3;++level) {
        for(const auto& id:hex::campaign::words(row.combatOrders)) {
            enter(row.map,level);
            SimulatedMap sample{row,level};
            model("E2",AbstractType::InfantryType); model("HTNK");
            auto& t=model(id.c_str(),SimulatedMap::kind(id));
            if(id!="AMC") t.slots[0].WeaponType=&sample.weapon;
            BuildingClass plant("TEST_FACTORY");
            t.factory=&plant;
            // Supply just the other half of the IFV pair. No unit of the
            // newly authorized type has been delivered or manufactured.
            if(mission->trial.focus.count("AMC") && mission->trial.affects("HX_A_IFV_02","AMC")) {
                if(id=="AMC") sample.deploy("E1",human);
                else if(hex::campaign::contains("E1 GGI ENFO",id)) sample.deploy("AMC",human);
            }
            scene.UserInputLocked=true; step();
            scene.UserInputLocked=false;
            const auto without=missionFacts();
            t.permit=CanBuildResult::TemporarilyUnbuildable;
            const auto with=missionFacts();
            sample.expect(with.campaignReady==without.campaignReady,"combat order advanced story",id.c_str());
            sample.expect(with.campaignEligible.size()>without.campaignEligible.size(),"legal factory ignored",id.c_str());
            for(const auto& card:with.campaignEligible) if(!without.campaignEligible.count(card)) {
                const auto kind=hex::campaign::checkedKind(card);
                sample.expect(kind!="order" && kind!="income" && kind!="pair","wrong authority",card.c_str());
            }
            auto unchanged=[&] {return missionFacts().campaignEligible==without.campaignEligible;};
            plant.Owner=&friendAI; sample.expect(unchanged(),"AI factory",id.c_str());
            plant.Owner=&human; plant.emp=true; sample.expect(unchanged(),"EMP factory",id.c_str());
            plant.emp=false; t.Cost=0; sample.expect(unchanged(),"free order",id.c_str());
            t.Cost=120; plant.complete=false; sample.expect(unchanged(),"unfinished factory",id.c_str());
            ++samples;
        }
    }
    CHECK(samples>0);
    std::printf("PASS live production for combat cards: %u map/model/difficulty pairs and negative controls\n",samples);
}
unsigned livePicks=0;
void confirmSix(unsigned round,const std::string& wanted="") {
    const auto match=gDriver->current().matchConfig();
    const auto& offer=state().offer;
    if(!offer.version || offer.choices.empty() || offer.choices.size()>3) {
        std::fprintf(stderr,"Missing live offer %s R%u\n",scene.FileName,round);
        std::exit(1);
    }
    CHECK(match.campaignSix() && gDriver->current().campaignRound()==round);
    CHECK(state().grants.size()+state().campaignTactics.size()==round-1);
    unsigned slot=0;
    for(unsigned i=0;i<offer.choices.size();++i) {
        const auto& id=offer.choices[i];
        CHECK(offer.rarities[i]==hex::campaignTier(round) && eligible(id.c_str()));
        if(id==wanted) slot=i;
    }
    if(!wanted.empty() && offer.choices[slot]!=wanted) {
        std::fprintf(stderr,"Missing %s in %s R%u\n",wanted.c_str(),scene.FileName,round);
        std::exit(1);
    }
    const auto selected=offer.choices[slot];
    coldSession();
    CHECK(state().offer.choices.at(slot)==selected);
    pick(hex::Result::Ok,slot);
    coldSession();
    CHECK(state().grants.size()+state().campaignTactics.size()==round);
    if(hex::campaignReserve(selected,round)) CHECK(state().campaignTactics.back().card==selected);
    else CHECK(state().grants.back().card==selected);
    ++livePicks;
}
void generalRecipients() {
    enter("FEMPIRE.MAP",0,true);
    TechnoClass infantry(model("E2",AbstractType::InfantryType));
    // A newly transferred ordinary unit outside the named reinforcement
    // roster can receive the general pool, never another model's card.
    CHECK(!mission->trial.focus.count("E2"));
    infantry.Type->Crushable=true;
    CHECK(missionCardApplies("HX_U_UNI_06",&infantry) && missionCardApplies("HX_U_STR_24",&infantry));
    CHECK(!missionCardApplies("HX_F_V1C_07",&infantry));
    CHECK(missionFacts().campaignEligible.count("HX_U_STR_24"));
    infantry.Type->Crushable=false;
    CHECK(!missionFacts().campaignEligible.count("HX_U_STR_24"));
    infantry.emp=true; CHECK(missionFacts().campaignEligible.empty());
    infantry.emp=false; infantry.Type->Selectable=false;
    CHECK(missionFacts().campaignEligible.empty());
    infantry.Type->Selectable=true; infantry.Owner=&friendAI;
    CHECK(missionFacts().campaignEligible.empty());
    enter("SOPEN.MAP",1,true);
    TechnoClass hero(model("VOLKOV",AbstractType::InfantryType));
    TechnoClass dog(model("CHITZ",AbstractType::InfantryType),friendAI);
    release();
    CHECK(!eligible("HX_USR_VOLK_01") && eligible("B02-C") && eligible("B04-C"));
    CHECK(!eligible("B01-C") && !eligible("HX_U_UNI_08"));
    dog.Owner=&human; step();
    CHECK(eligible("HX_USR_VOLK_01"));
    std::puts("PASS live general categories, Foehn crushability, solo reserves and AI handoff");
}
void liveSix() {
    for(unsigned level=0;level<3;++level) {
        enter("AREDDAWN.MAP",level,true);
        auto& gi=model("E1",AbstractType::InfantryType);
        TechnoClass rifle(gi),carrier(model("FV")),armor(model("ABRM"),friendAI);
        BuildingClass barracks("GAPILE");
        gi.factory=&barracks; gi.permit=CanBuildResult::Buildable;
        release(); CHECK(port.facts.campaignReady==3);
        confirmSix(1,"HX_A_IFV_01"); step(); confirmSix(2,"HX_A_IFV_10");
        step(); CHECK(state().queue.empty());
        handover(); step(); CHECK(port.facts.campaignReady==7);
        confirmSix(3,"HX_A_IFV_20"); step(); CHECK(state().queue.empty());
        armor.Owner=&human; step(); CHECK(port.facts.campaignReady==63);
        confirmSix(4,"HX_US_ARM_01"); step(); confirmSix(5,"HX_US_ARM_10"); step();
        confirmSix(6,"HX_US_ARM_21"); step(); CHECK(!gDriver->current().campaignRound());

        for(const auto& row:hex::campaign::profiles()) {
            enter(row.map,level,true);
            SimulatedMap sample{row,level};
            sample.noEntry();
            scene.UserInputLocked=true;
            if(sample.reality()) {
                // The player gets LIBRA (team 01000459), not an imaginary JUMPJET.
                auto& hero=model("LIBRA",AbstractType::InfantryType);
                auto& unit=sample.units.emplace_back(hero,friendAI);
                sample.triggers.front().Enabled=false;
                step();
                CHECK(!missionTacticalTarget(&unit) && port.facts.campaignEligible.empty());
                unit.Owner=&human;
                CHECK(!missionOwned(&unit) && missionTacticalTarget(&unit));
                unit.MindControlledBy=true; step();
                CHECK(!eligible("B02-C") && !port.facts.campaignReady);
                unit.MindControlledBy=false;
            } else {
                sample.placePlayer();
                sample.signal();
            }
            step(); CHECK(!port.facts.campaignPlayable && state().queue.empty());
            scene.UserInputLocked=false;
            for(unsigned n=1;n<=6;++n) {
                step();
                if(sample.reality()) {
                    CHECK(port.facts.campaignEligible.size()==6);
                    confirmSix(n,std::string("B02-")+"CRP"[(n-1)%3]);
                } else confirmSix(n);
            }
            step(); CHECK(!gDriver->current().campaignRound() && state().queue.empty());
            if(sample.reality()) CHECK(state().tactics.at("B02")==48 && state().grants.empty());
        }
    }
    CHECK(livePicks==78*3*6);
    std::printf("PASS six-round world adapter: %u commits with pre/post cold restores, A01 IFV and ABRM, E23 solo\n",livePicks);
}
void allWorlds() {
    unsigned cases=0, pairs=0, gates=0;
    for(const auto& row:hex::campaign::profiles()) for(unsigned level=0;level<3;++level) {
        SimulatedMap sample{row,level};
        pairs+=sample.run();
        gates+=unsigned(mission->trial.groups.size());
        ++cases;
    }
    CHECK(cases==77*3);
    std::printf("PASS simulated worlds: %u profiles x 3 levels, %u first hands, %u gates, %u eligibility pairs and cold picks\n",
                cases/3,cases,gates,pairs);
}
}

static void sixOrderMatrix();
int main() {
    std::ifstream ini("config/HEXCore.ini",std::ios::binary);
    gCatalog=std::make_shared<hex::Catalog>(hex::Catalog::parse(ini));
    ini.clear(); ini.seekg(0);
    pilotSettings.assign(std::istreambuf_iterator<char>(ini),{});
    for(unsigned level=0;level<3;++level) pilot(level);
    identities(); passengers();
    weaponsAndEnd(); deployedAndPair(); ordersMiningAndSignals();
    reactorsAndTransition(); spireAndYard();
    combatOrders(); allWorlds(); generalRecipients(); liveSix(); sixOrderMatrix();
}

// One real table entry at a time, without a preplaced player army. The
// fixture supplies an ordinary armed model. MissionProductionTests checks
// the additional hero, noncombat and logistics tags independently.
static void sixOrderMatrix() {
    unsigned infantry=0, vehicles=0;
    for(const auto& row:hex::campaign::profiles()) for(unsigned level=0;level<3;++level) {
        auto products=hex::campaign::words(row.orders);
        for(const auto& id:hex::campaign::words(row.combatOrders)) products.insert(id);
        for(const auto& id:products) {
            const auto kind=SimulatedMap::kind(id);
            if(kind==AbstractType::BuildingType) continue;
            enter(row.map,level,true);
            SimulatedMap sample{row,level};
            const auto& match=gDriver->current().matchConfig();
            auto& t=model(id.c_str(),kind);
            BuildingClass plant("TEST_FACTORY",friendAI);
            t.factory=&plant;
            t.permit=CanBuildResult::Buildable;
            t.slots[0].WeaponType=&missile;
            auto blocked=[&] {return missionFacts().campaignEligible.empty();};
            sample.expect(blocked(),"allied factory granted cards",id.c_str());
            plant.Owner=&human;
            const auto facts=missionFacts();
            const auto& pool=facts.campaignEligible;
            const bool troop=kind==AbstractType::InfantryType;
            const auto root=troop?"HX_U_ECO_03":"HX_U_ECO_04";
            const auto upgrade=troop?"HX_U_INF_10":"HX_U_ARM_11";
            const auto capstone=troop?"HX_U_STR_02":"HX_U_STR_03";
            sample.expect(pool.count(root) && pool.count(upgrade) && pool.count(capstone),
                          "missing order chain",id.c_str());
            CHECK(pool.count("HX_U_PRO_01") && pool.count("HX_U_ECO_12"));
            CHECK(bool(pool.count("HX_U_STR_08"))==!troop);
            CHECK(missionOrderApplies(root,&t) && missionOrderApplies(capstone,&t));
            for(const char tier:std::string_view("CRP")) {
                CHECK(pool.count(std::string("B02-")+tier));
                CHECK(bool(pool.count(std::string("B04-")+tier))==troop);
            }
            // Isolate the six-pick budget from the map's separate arrival
            // gate. No candidates are injected or removed from the live pool.
            auto playable=facts;
            playable.campaignPlayable=true;
            playable.campaignReady=63;
            hex::CardSession session(*gCatalog,match);
            for(unsigned round=1;round<=6;++round) {
                session.step({playable});
                const auto& player=session.view(0);
                sample.expect(session.campaignRound()==round && !player.offer.choices.empty(),
                              "empty factory-only hand",id.c_str());
                for(const auto& card:player.offer.choices) CHECK(pool.count(card));
                const auto result=session.step({playable},{{0,round,hex::Operation::Pick,
                    player.queue.front().id,player.offer.version,0}});
                CHECK(result.results.size()==1 && result.results.front().second==hex::Result::Ok);
            }
            CHECK(!session.campaignRound() &&
                  session.view(0).grants.size()+session.view(0).campaignTactics.size()==6);
            hex::CardSession restored(*gCatalog,match);
            CHECK(restored.restore(session.save()) && restored.save()==session.save());
            plant.emp=true; sample.expect(blocked(),"EMP factory",id.c_str());
            plant.emp=false; t.Cost=0; sample.expect(blocked(),"free order",id.c_str());
            t.Cost=100; t.permit=CanBuildResult::Unbuildable;
            sample.expect(blocked(),"forbidden order",id.c_str());
            if(troop) ++infantry; else ++vehicles;
        }
    }
    CHECK(infantry && vehicles);
    std::printf("PASS factory-only six picks and cold restore: %u infantry, %u vehicles, synthetic combat tags\n",
                infantry,vehicles);
}
