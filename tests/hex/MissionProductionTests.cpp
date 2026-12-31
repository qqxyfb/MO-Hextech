// Exercise the runtime adapter and real core, with just the engine objects
// substituted. Nothing here launches the game or writes a native save.
#include "hex/integration/FrameDriver.h"
#include "hex/integration/CampaignRoster.h"
#include "hex/integration/MissionProduction.h"
#include "hex/integration/RuntimeRules.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#expr); std::exit(1); } } while (0)

namespace {
struct BuildingClass;
struct Country { const char* ID; };
struct HouseClass {
    inline static HouseClass* CurrentPlayer = nullptr;
    struct Houses { int Count; HouseClass* eu; HouseClass* GetItem(int i) {return i==1?eu:nullptr;} };
    inline static Houses Array{};
    bool IsHumanPlayer = false;
    bool observer = false;
    bool IsObserver() const { return observer; }
    int ArrayIndex = 0;
    Country* Type = nullptr;
    bool RecheckPower = false;
    std::vector<BuildingClass*> Buildings;
};
struct TechnoTypeClass {
    inline static std::vector<TechnoTypeClass*> Array;
    static TechnoTypeClass* Find(const char* id) {
        for (auto* type : Array) if (std::string_view(type->ID) == id) return type;
        return nullptr;
    }
    const char* ID;
    int line, Cost = 1000, PowerDrain = 0;
};
struct TechnoClass {
    inline static std::vector<TechnoClass*> Array;
    hex::Key UniqueID;
    HouseClass* Owner;
    TechnoTypeClass* Type;
    int Value = 1000, Health = 100;
    bool IsOnMap = false, InLimbo = true, IsAlive = true, controlled = false;
    TechnoTypeClass* GetTechnoType() { return Type; }
};
struct BuildingClass : TechnoClass {
    bool MindControlledBy=false, MindControlledByAUnit=false, BeingWarpedOut=false, Deactivated=false;
    HouseClass* OriginallyOwnedByHouse=nullptr;
    HouseClass* MindControlledByHouse=nullptr;
    bool IsUnderEMP() const {return false;}
};
bool operational(BuildingClass* b) {return b && b->IsOnMap && !b->InLimbo;}
std::array<int,8> gDrainBP{10000}, gSuperDrain{10000};
struct FactoryClass {
    inline static std::vector<FactoryClass*> Array;
    hex::Key UniqueID;
    HouseClass* Owner;
    TechnoClass* Object = nullptr;
    int Balance = 1000;
    bool IsSuspended = false, OnHold = false;
    struct {
        int Value = 0, Rate = 0;
        struct {
            int TimeLeft = 0, elapsed = 0;
            bool IsTicking() const { return TimeLeft > 0; }
            int GetTimeLeft() const { return TimeLeft - elapsed; }
        } Timer;
    } Production;
    struct Queue : std::vector<TechnoTypeClass*> { int Count = 0; } QueuedObjects;
    void start(TechnoClass& product) {
        Object = &product;
        Production.Value = 0;
        Balance = product.Value;
        IsSuspended = OnHold = false;
    }
    void pay(int amount) {
        CHECK(Balance >= amount);
        Balance -= amount;
        Production.Value += 1;
    }
    void lastStep() {
        Production.Value = 53;
        Balance = (Object->Value+53)/54;
    }
    void place() {
        Balance = 0;
        Production.Value = 54;
        Object->InLimbo = false;
        Object->IsOnMap = true;
        Object = nullptr;
    }
};
HouseClass human{true}, ai;
const int gLocal = 0;
std::vector<HouseClass*> gHouses{&human};
std::array<std::array<hex::ProductionRun,4>,8> gRuns{};
std::unique_ptr<hex::FrameDriver> gDriver;
bool missionControlled(TechnoClass* u) { return u && u->Owner == &human && !u->controlled; }
std::set<hex::Id> allowed;
const hex::campaign::Trial* trial = nullptr;
bool missionOrderApplies(const std::string& card, TechnoTypeClass* type) {
    if (trial) return trial->affects(card,type->ID);
    return !(card == "HX_U_ECO_04" && std::string_view(type->ID) == "SMCV");
}
bool missionOrderAllowed(TechnoTypeClass* t) {
    if (trial) return trial->object(t->ID);
    if (gDriver->current().matchConfig().campaignFixed) return allowed.count(t->ID) > 0;
    return hex::campaign::productionLine(t->ID) >= 0 || std::string_view(t->ID) == "GAPILE" ||
           std::string_view(t->ID) == "GAPOWR";
}
int lineOf(TechnoTypeClass* type) { return type->line < 4 ? type->line : -1; }
hex::Category categoryOf(TechnoTypeClass* type) {
    if (type->line == 0) return hex::Category::Infantry;
    if (type->line == 1 || type->line == 2) return hex::Category::Vehicle;
    if (type->line == 3) return hex::Category::Aircraft;
    if (type->line == 4) return hex::Category::Production;
    if (type->line == 5) return hex::Category::Defense;
    return hex::Category::Building;
}
hex::ProductTags productTags(int,TechnoTypeClass*) { return {}; }
#include "hex/starfall/MissionProduction.inc"

void choose(const hex::Catalog& catalog, const std::vector<hex::Id>& cards, int profile = -1) {
    hex::Match m;
    m.campaign = true;
    m.campaignFixed = profile >= 0;
    m.campaignId = m.campaignFixed ? "mainline:production" : "AREDDAWN.MAP/production";
    const int side = std::max(profile,0);
    const char* factions[] = {"Allied","Soviet","Epsilon","Foehn"};
    const char* countries[] = {"USA","USSR","PsiCorps","Guild3"};
    m.sides = {side};
    m.factions = {factions[side]};
    m.subfactions = {countries[side]};
    for (const auto& id : cards) m.campaignRounds.push_back({id});
    if (cards.empty()) m.campaignRounds = {{"HX_U_PRO_01"}};
    hex::CardSession session(catalog,m);
    CHECK(session.enabled());
    hex::Facts facts;
    facts.campaignPlayable = true;
    for (unsigned i = 0; i < cards.size(); ++i) {
        facts.campaignReady = 1u << i;
        facts.campaignEligible = {cards[i]};
        session.step({facts});
        const auto& player = session.view(0);
        CHECK(player.offer.choices.size() == 1 && player.offer.choices[0] == cards[i]);
        const auto report = session.step({facts},{{0,i+1,hex::Operation::Pick,
            player.queue.front().id,player.offer.version,0}});
        CHECK(report.results[0].second == hex::Result::Ok);
    }
    hex::CardSession restored(catalog,m);
    CHECK(restored.restore(session.save()));
    gDriver = std::make_unique<hex::FrameDriver>(std::move(restored));
}
}

void mainlineOrders(const hex::Catalog& catalog) {
    struct Case { const char* model; int side, line; const char* card; int price, time; };
    const Case cases[] = {
        {"GHOST",0,0,"HX_U_ECO_03",8000,10000},
        {"GAGATE_D",0,5,"HX_U_PRO_02",10000,8000},
        {"TANY",0,0,"HX_US_INF_01",7500,7500},
        {"E2",1,0,"HX_S_INF_01",8000,8000},
        {"SHOCK",1,0,"HX_U_ECO_03",8000,10000},
        {"HTK",1,1,"HX_S_APC_01",8500,10000},
        {"HARV",1,1,"HX_U_ECO_04",8500,10000},
        {"NALASR",1,5,"HX_U_PRO_02",10000,8000},
        {"TELE",2,1,"HX_EP_MAG_01",10000,7500},
        {"YURI",2,0,"HX_E_MIND_01",9000,10000},
        {"KNIGHT",3,0,"HX_F_V1C_28",8000,10000}
    };
    for (auto c : cases) {
        TechnoTypeClass type{c.model,c.line};
        TechnoTypeClass::Array = {&type};
        TechnoClass old{40,&human,&type}, fresh{41,&human,&type}, enemy{42,&ai,&type};
        TechnoClass::Array = {&old,&fresh,&enemy};
        FactoryClass local{20,&human}, hostile{21,&ai};
        FactoryClass::Array = {&local,&hostile};
        MissionProduction prod;
        allowed = {c.model};
        choose(catalog,{},c.side);
        local.start(old);
        local.pay(150);
        hostile.start(enemy);
        prod.observe();
        choose(catalog,{c.card},c.side);
        const auto stats = prod.preview(&type);
        CHECK(stats.priceBP == c.price && stats.buildTimeBP == c.time);
        CHECK(prod.buildBP(&local,c.time) == 10000 && prod.buildBP(&hostile,10000) == 10000);
        if (c.price < 10000) CHECK(prod.lockedPrice(&type) - local.Balance == 150);
        const auto saved = prod.save();
        CHECK(!saved.empty() && prod.load(saved) && prod.buildBP(&local,c.time) == 10000);
        if (c.line >= 2) CHECK(saved.find("MPR2\n") == 0);
        allowed.clear();
        CHECK(!prod.load(saved) && prod.preview(&type).priceBP == 10000 &&
              prod.lockedPrice(&type) == 0 && prod.buildBP(&local,c.time) == 10000);
        allowed.insert(c.model);
        fresh.Value = int(stats.price(type.Cost));
        local.start(fresh);
        CHECK(prod.lockedPrice(&type) == 0);
        prod.observe();
        CHECK(prod.buildBP(&local,10000) == c.time);
        if (c.price < 10000) CHECK(prod.lockedPrice(&type) == fresh.Value);
        local.pay(100);
        local.IsSuspended = true;
        const auto mid = prod.save();
        CHECK(!mid.empty());
        MissionProduction resumed;
        CHECK(resumed.load(mid) && resumed.save() == mid && resumed.buildBP(&local,10000) == c.time);
        if (c.time < 10000) {
            auto bad = mid;
            const auto token = " " + std::to_string(c.time) + " ";
            const auto offset = bad.find(token);
            CHECK(offset != std::string::npos);
            bad.replace(offset,token.size()," 9900 ");
            CHECK(!resumed.load(bad) && resumed.save() == mid);
        }
        if (c.price < 10000) CHECK(resumed.lockedPrice(&type) - local.Balance == 100);
        if (std::string_view(c.model) == "TANY") {
            CHECK(resumed.paidHero(&fresh) == 0);
            local.lastStep();
            resumed.observe();
            local.place();
            CHECK(resumed.paidHero(&fresh) == fresh.Value && resumed.paidHero(&enemy) == 0);
            resumed.observe();
            CHECK(resumed.paidHero(&fresh) == 0);
            continue;
        }
        local.Object = nullptr;
        resumed.observe();
        CHECK(resumed.lockedPrice(&type) == 0);
        for (const auto& run : gRuns[0]) CHECK(!run.completed);
    }
    std::puts("PASS production: four sides, exact per-mission authorization, price and time, old and new orders");

    // Distinct native queues may be open at the same time. The two-line A01
    // format cannot silently omit an active defense, ship or aircraft order.
    choose(catalog,{"HX_U_PRO_02"},1);
    TechnoTypeClass gate{"NAGATE_B",5}, wall{"NAWALL",5}, ship{"AKULA",2}, plane{"ORCA",3};
    TechnoTypeClass::Array = {&gate,&wall,&ship,&plane};
    TechnoClass a{45,&human,&gate}, b{46,&human,&wall}, c{47,&human,&ship}, d{48,&human,&plane};
    TechnoClass::Array = {&a,&b,&c,&d};
    FactoryClass fort{24,&human}, naval{25,&human}, air{26,&human};
    FactoryClass::Array = {&fort,&naval,&air};
    allowed = {"NAGATE_B","AKULA","ORCA"};
    MissionProduction prod;
    prod.observe();
    const auto empty = prod.save();
    CHECK(empty.find("MPR1\n") == 0);
    fort.start(a);
    naval.start(c);
    air.start(d);
    prod.observe();
    const auto all = prod.save();
    CHECK(all.find("MPR2\n") == 0 && prod.load(all) && !prod.load(empty));
    CHECK(prod.buildBP(&fort,10000) == 8000 && prod.buildBP(&naval,10000) == 10000);
    fort.start(b);
    prod.observe();
    CHECK(prod.buildBP(&fort,8000) == 10000 && prod.preview(&wall).buildTimeBP == 10000);
    CHECK(!prod.load(all));
    naval.lastStep();
    prod.observe();
    naval.place();
    prod.observe();
    CHECK(gRuns[0][2].completed == 1 && !gRuns[0][3].completed);
    const auto completed = prod.save();
    CHECK(prod.load(completed));
    allowed.erase("AKULA");
    CHECK(!prod.load(completed)); // No pending ship. Recheck its run against this map too.
    std::puts("PASS production: independent native lines and bounded restore across scenario permissions");

    // SHBD includes an owned SMCV as a scenario witness. Only the separate
    // paid-order list can authorize vehicle pricing, even for the same owner.
    choose(catalog,{"HX_U_ECO_04"},1);
    TechnoTypeClass mcv{"SMCV",1}, htk{"HTK",1};
    TechnoTypeClass::Array = {&mcv,&htk};
    TechnoClass base{55,&human,&mcv};
    TechnoClass::Array = {&base};
    FactoryClass war{27,&human};
    FactoryClass::Array = {&war};
    allowed = {"SMCV","HTK"};
    MissionProduction scoped;
    war.start(base);
    scoped.observe();
    CHECK(scoped.preview(&mcv).priceBP == 10000 && scoped.preview(&htk).priceBP == 8500);
    CHECK(scoped.lockedPrice(&mcv) == 0 && scoped.load(scoped.save()));
    std::puts("PASS production: focus-only models do not inherit a paid-order discount");
}

// Use the generated map gates as well as the synthetic adapter cases above.
// A blocked entry must never be treated as playable by this check.
void profileOrderGates(const hex::Catalog& catalog) {
    unsigned positions = 0, ready = 0;
    for (const auto& row : hex::campaign::profiles()) {
        for (const auto& choice : row.cards) {
            if (std::string_view(choice.kind) != "order") continue;
            ++positions;
            for (unsigned difficulty = 0; difficulty < 3; ++difficulty) {
                hex::campaign::Trial active;
                hex::campaign::Policy policy;
                const auto bit = 1u << difficulty;
                const bool entry = active.prepare(row,difficulty,policy);
                if (!(row.difficultyMask & bit)) {
                    CHECK(!entry);
                    continue;
                }
                if (!(choice.difficultyMask & bit)) {
                    CHECK(!entry || !active.admits(choice));
                    continue;
                }
                CHECK(entry && active.admits(choice));
                trial = &active;
                choose(catalog,{choice.id},row.side);
                const auto effect = catalog.at(choice.id).effect;
                const int line = effect == hex::Effect::DefenseTime ? 5 :
                                 effect == hex::Effect::InfantryDiscount ? 0 : 1;
                for (const auto& model : hex::campaign::words(choice.models)) {
                    TechnoTypeClass type{model.c_str(),line};
                    TechnoTypeClass::Array = {&type};
                    TechnoClass item{100,&human,&type};
                    TechnoClass::Array = {&item};
                    FactoryClass factory{101,&human};
                    FactoryClass::Array = {&factory};
                    MissionProduction production;
                    CHECK(missionOrderAllowed(&type) && missionOrderApplies(choice.id,&type));
                    const auto quote = production.preview(&type);
                    CHECK(quote.priceBP == (line == 0 ? 8000 : line == 1 ? 8500 : 10000));
                    CHECK(quote.buildTimeBP == (line == 5 ? 8000 : 10000));
                    item.Value = int(quote.price(type.Cost));
                    factory.start(item);
                    production.observe();
                    CHECK(production.buildBP(&factory,10000) == quote.buildTimeBP);
                    CHECK(production.load(production.save()));
                    ++ready;
                }
                trial = nullptr;
            }
        }
    }
    CHECK(positions == 7 && ready > 0);
    std::printf("PASS production: %u authored order cards, %u admitted model/difficulty cases\n",positions,ready);
}

void commandTransfer(const hex::Catalog& catalog) {
    Country european{"Europeans"};
    ai.Type = &european;
    ai.ArrayIndex = 1;
    HouseClass::Array = {2,&ai};
    TechnoTypeClass war{"GAWEAP",4,1000,100}, goal{"CAWA2D",-1,1000,200};
    TechnoTypeClass power{"GAPOWR",-1};
    TechnoTypeClass::Array = {&power,&war,&goal};
    BuildingClass plant{{65,&ai,&war}};
    plant.IsOnMap=true;
    plant.InLimbo=false;
    human.Buildings={&plant};
    MissionProduction prod;
    choose(catalog,{});
    CHECK(!prod.hasConsumers() && !MissionProduction::plant(&plant));
    plant.Owner=&human;
    plant.MindControlledByHouse=&human;
    CHECK(!prod.hasConsumers()); // controller only, missing the original owner
    plant.OriginallyOwnedByHouse=&ai;
    CHECK(prod.hasConsumers() && prod.drain(100,&plant)==100);
    choose(catalog,{"HX_U_UNI_09"});
    prod.refreshPower();
    CHECK(human.RecheckPower && gDrainBP[0]==7500 && gSuperDrain[0]==7500);
    CHECK(prod.drain(100,&plant)==75 && war.PowerDrain==100);
    human.RecheckPower=false;
    prod.refreshPower();
    CHECK(!human.RecheckPower && prod.drain(100,&plant)==75 && prod.drain(-200,&plant)==-200);
    plant.MindControlledByAUnit=true;
    CHECK(!prod.hasConsumers() && prod.drain(100,&plant)==100);
    plant.MindControlledByAUnit=false;
    plant.Type=&goal;
    CHECK(!prod.hasConsumers() && prod.drain(200,&plant)==200);
    plant.Type=&war;
    plant.Owner=&ai;
    CHECK(!prod.hasConsumers() && prod.drain(100,&plant)==100);
    plant.Owner=&human;
    choose(catalog,{"HX_U_UNI_09"},0);
    CHECK(!prod.hasConsumers() && prod.drain(100,&plant)==100); // same flags, wrong map
    choose(catalog,{});
    prod.refreshPower();
    CHECK(gDrainBP[0]==10000);
    BuildingClass building{{111,&human,&power}};
    FactoryClass factory{79,&human};
    FactoryClass::Array={&factory};
    TechnoClass::Array={&building};
    choose(catalog,{"HX_A_INF_01","HX_A_BLD_01","HX_U_ECO_12"});
    CHECK(prod.preview(&power).priceBP == 9000 && prod.preview(&power).buildTimeBP == 7800);
    building.Value = 900;
    factory.start(building);
    factory.lastStep();
    prod.observe();
    CHECK(!prod.paidBuilding(&building));
    CHECK(prod.lockedPrice(&power) == 900 && prod.buildBP(&factory,10000) == 7800);
    CHECK(prod.load(prod.save()));
    factory.place();
    CHECK(prod.paidBuilding(&building));
    prod.observe();
    CHECK(!prod.paidBuilding(&building));
    human.Buildings.clear();
    ai.Type=nullptr;
    std::puts("PASS production: A01 scripted base handover, native power scaling and paid placement");
}

void controllerTransfer(const hex::Catalog& catalog) {
    TechnoTypeClass e1{"E1",0}, ggi{"GGI",0}, power{"GAPOWR",-1};
    TechnoTypeClass::Array = {&e1,&ggi,&power};
    TechnoClass first{200,&human,&e1}, second{201,&human,&e1}, third{202,&human,&e1,750};
    TechnoClass next{203,&human,&e1}, another{204,&human,&e1};
    TechnoClass::Array = {&first,&second,&third,&next,&another};
    FactoryClass barracks{50,&human};
    FactoryClass::Array = {&barracks};
    choose(catalog,{"HX_A_INF_01","HX_U_PRO_01","HX_U_ECO_12"});
    MissionProduction prod;
    for (auto* item : {&first,&second}) {
        barracks.start(*item);
        barracks.lastStep();
        prod.observe();
        barracks.place();
        prod.observe();
    }
    CHECK(prod.preview(&e1).priceBP == 7500);
    barracks.start(third);
    prod.observe();
    CHECK(prod.lockedPrice(&e1) == 750 && prod.buildBP(&barracks,10000) == 8000);
    CHECK(prod.suspendedPrice(&e1) == 0);
    barracks.Production.Rate = 10;
    barracks.Production.Timer.TimeLeft = 8;
    barracks.Production.Timer.elapsed = 2;
    human.observer = true;
    CHECK(prod.suspendedPrice(&e1) == 750 && prod.save().empty());
    human.observer = false;
    HouseClass::CurrentPlayer = &ai;
    CHECK(prod.suspendedPrice(&e1) == 750); // before the controller-change frame
    prod.suspend();
    prod.suspend();
    CHECK(barracks.Production.Timer.GetTimeLeft() == 8 && barracks.Balance == 750);
    CHECK(prod.save().empty() && !prod.load("MPR1\n"));
    CHECK(prod.buildBP(&barracks,8000) == 10000 && prod.preview(&e1).priceBP == 10000);
    CHECK(prod.suspendedPrice(&e1)-barracks.Balance == 0 && prod.suspendedPrice(&ggi) == 0);
    barracks.pay(115);
    CHECK(prod.suspendedPrice(&e1)-barracks.Balance == 115);
    third.Owner = &ai;
    CHECK(prod.suspendedPrice(&e1) == 0);
    third.Owner = &human;
    barracks.Owner = &ai;
    CHECK(prod.suspendedPrice(&e1) == 0);
    barracks.Owner = &human;
    third.Value = 800;
    CHECK(prod.suspendedPrice(&e1) == 0);
    third.Value = 750;
    HouseClass::CurrentPlayer = &human;
    prod.resume();
    prod.resume();
    prod.observe();
    CHECK(prod.lockedPrice(&e1)-barracks.Balance == 115 && gRuns[0][0].completed == 0);
    CHECK(prod.buildBP(&barracks,8000) == 10000 && prod.preview(&e1).priceBP == 10000);
    const auto bytes = prod.save();
    CHECK(bytes.find("MPS1 1 0\n") == 0);
    MissionProduction cold;
    CHECK(cold.load(bytes) && cold.save() == bytes);
    CHECK(!cold.load("MPS1 1 2\n"+bytes.substr(9)) && cold.save() == bytes);
    CHECK(!cold.load("MPS1 3 0\n"+bytes.substr(9)) && !cold.load("MPS1 64 0\n"+bytes.substr(9)));
    CHECK(!cold.load("MPS1 1 0") && cold.lockedPrice(&e1) == 750);
    barracks.lastStep();
    cold.observe();
    barracks.place();
    barracks.start(next);
    CHECK(cold.preview(&e1).priceBP == 10000 && !cold.lockedPrice(&e1));
    cold.observe();
    CHECK(!gRuns[0][0].completed && cold.save().find("MPR1\n") == 0);

    // A unit started while the controller was away is never an inherited
    // discount. The first *new* order after return can use the regular cards.
    choose(catalog,{"HX_U_ECO_03"});
    human.IsHumanPlayer = false;
    cold.suspend();
    barracks.start(another);
    CHECK(!cold.suspendedPrice(&e1));
    barracks.pay(200);
    human.IsHumanPlayer = true;
    cold.resume();
    cold.observe();
    CHECK(cold.lockedPrice(&e1)-barracks.Balance == 200 && cold.preview(&e1).priceBP == 8000);
    const auto replacement = cold.save();
    CHECK(replacement.find("MPS1 1 1\n") == 0 && cold.load(replacement));
    cold.suspend();
    CHECK(!cold.suspendedPrice(&e1));
    cold.resume();
    CHECK(cold.save() == replacement);
    barracks.Object = nullptr;
    cold.observe();
    CHECK(!cold.lockedPrice(&e1) && cold.preview(&e1).priceBP == 8000);
    std::puts("PASS production: suspended refund, AI replacement, repeated handoff, cold reload and streak reset");

    // A script or AI cannot generate a free turbine while the owner is away.
    choose(catalog,{"HX_A_INF_01","HX_A_BLD_01","HX_U_ECO_12"});
    BuildingClass borrowed{{210,&human,&power}};
    TechnoClass::Array = {&borrowed};
    cold.suspend();
    barracks.start(borrowed);
    barracks.lastStep();
    cold.resume();
    cold.observe();
    const auto interim = cold.save();
    CHECK(cold.load(interim) && cold.buildBP(&barracks,7800)==10000);
    barracks.place();
    CHECK(!cold.paidBuilding(&borrowed));
    std::puts("PASS production: construction started while suspended cannot receive an upgrade");
}

int main() {
    std::ifstream file("config/HEXCore.ini");
    const auto catalog = hex::Catalog::parse(file);
    HouseClass::CurrentPlayer = &human;
    TechnoTypeClass e1{"E1",0}, ggi{"GGI",0}, fv{"FV",1}, hq{"GAPILE",-1}, abrm{"ABRM",1};
    TechnoTypeClass::Array = {&e1,&ggi,&fv,&hq,&abrm};
    FactoryClass barracks{11,&human}, war{12,&human}, enemy{13,&ai};
    FactoryClass::Array = {&barracks,&war,&enemy};
    TechnoClass one{1,&human,&e1}, two{2,&human,&e1}, three{3,&human,&e1}, other{4,&human,&ggi};
    TechnoClass vehicle{5,&human,&fv}, aiUnit{6,&ai,&e1}, reinforcement{7,&human,&abrm};
    TechnoClass::Array = {&one,&two,&three,&other,&vehicle,&aiUnit,&reinforcement};
    MissionProduction prod;
    choose(catalog,{});
    prod.observe();
    const auto empty = prod.save();
    CHECK(empty.find("MPR1\n") == 0 && prod.load(empty));
    CHECK(hex::campaign::productionLine("ABRM") == -1 && hex::campaign::productionLine("ETNK2") == -1);
    enemy.start(aiUnit);
    enemy.pay(100);
    prod.observe();
    CHECK(prod.save() == empty && prod.buildBP(&enemy,10000) == 10000);
    enemy.place();
    reinforcement.IsOnMap = true;
    reinforcement.InLimbo = false;
    prod.observe();
    CHECK(prod.save() == empty && gRuns[0][1].completed == 0);

    // A new card does not reprice the open unit. Native cancellation computes
    // the current quote less Balance, so an unpaid order must return zero.
    barracks.start(one);
    war.start(vehicle);
    prod.observe();
    CHECK(prod.lockedPrice(&e1) == 0 && prod.lockedPrice(&fv) == 0);
    choose(catalog,{"HX_U_ECO_03","HX_U_ECO_04","HX_A_IFV_03"});
    CHECK(prod.lockedPrice(&e1) == 1000 && prod.lockedPrice(&e1)-barracks.Balance == 0);
    CHECK(prod.lockedPrice(&fv) == 1000 && prod.buildBP(&war,7500) == 10000);
    barracks.pay(200);
    war.pay(100);
    barracks.IsSuspended = true;
    war.OnHold = true;
    prod.observe();
    CHECK(prod.lockedPrice(&e1)-barracks.Balance == 200 && prod.lockedPrice(&fv)-war.Balance == 100);
    CHECK(prod.preview(&e1).priceBP == 8000 && prod.preview(&fv).priceBP == 6375);
    barracks.Object = war.Object = nullptr;
    prod.observe();
    CHECK(prod.save() == empty && prod.lockedPrice(&e1) == 0);
    choose(catalog,{"HX_A_INF_01","HX_A_CHR_01","HX_U_ECO_04"});
    TechnoTypeClass cmin{"CMIN",1,1400};
    CHECK(prod.preview(&cmin).priceBP == 7650 && prod.preview(&cmin).price(1400)==1071);
    std::puts("PASS production: price at start, unpaid/partial cancellation basis, AI and free spawns");

    // Exercise the shared streak calculation separately from the order
    // eligibility checks. Third-unit prices and budgets lock at start.
    choose(catalog,{"HX_U_PRO_01","HX_U_ECO_12","HX_U_ECO_03"});
    CHECK(prod.preview(&abrm).priceBP == 10000);
    one.Value = two.Value = 800;
    barracks.start(one);
    barracks.lastStep();
    prod.observe();
    CHECK(prod.buildBP(&barracks,10000) == 10000);
    barracks.place();
    barracks.start(two);
    CHECK(!prod.lockedPrice(&e1) && prod.preview(&e1).priceBP == 8000);
    prod.observe();
    CHECK(gRuns[0][0].completed == 1 && prod.buildBP(&barracks,10000) == 10000);
    barracks.lastStep();
    prod.observe();
    barracks.place();
    three.Value = 600;
    barracks.start(three);
    for (int i = 0; i < 3; ++i) {
        const auto quote = prod.preview(&e1);
        CHECK(quote.priceBP == 6000 && quote.buildTimeBP == 8000);
        CHECK(gRuns[0][0].completed == 1 && prod.preview(&fv).buildTimeBP == 10000);
    }
    prod.observe();
    CHECK(gRuns[0][0].completed == 2 && prod.buildBP(&barracks,8000) == 8000);
    CHECK(gRuns[0][1].completed == 0 && prod.preview(&hq).buildTimeBP == 10000);
    barracks.QueuedObjects.push_back(&e1);
    barracks.QueuedObjects.Count = 1;
    barracks.OnHold = true;
    barracks.pay(300);
    const auto mid = prod.save();
    CHECK(!mid.empty());
    MissionProduction loaded;
    gRuns = {};
    for (int i = 0; i < 3; ++i) {
        CHECK(loaded.load(mid) && loaded.save() == mid);
        CHECK(gRuns[0][0].completed == 2 && loaded.lockedPrice(&e1)-barracks.Balance == 300);
        CHECK(barracks.Balance == 300 && loaded.buildBP(&barracks,8000) == 8000);
    }
    CHECK(!loaded.load(mid.substr(1)) && !loaded.load(mid+"x"));
    auto corrupt = mid;
    const auto pos = corrupt.find("E1 2 8000");
    CHECK(pos != std::string::npos);
    corrupt.replace(pos,9,"E1 2 1000");
    CHECK(!loaded.load(corrupt));
    barracks.QueuedObjects[0] = &ggi;
    CHECK(!loaded.load(mid));
    barracks.QueuedObjects[0] = &e1;
    barracks.Balance--;
    CHECK(!loaded.load(mid));
    barracks.Balance++;
    three.UniqueID++;
    CHECK(!loaded.load(mid));
    three.UniqueID--;
    three.Owner = &ai;
    CHECK(!loaded.load(mid));
    three.Owner = &human;
    CHECK(loaded.save() == mid);
    std::puts("PASS production: two paid placements, third-order preview, budget, queue and cold restore");

    // Cancel the third, then start another of the same type before the next
    // sample. The old object was never placed, so neither quote inherits it.
    TechnoClass replacement{8,&human,&e1,800};
    TechnoClass::Array.push_back(&replacement);
    barracks.start(replacement);
    CHECK(!loaded.lockedPrice(&e1) && loaded.preview(&e1).priceBP == 8000);
    loaded.observe();
    CHECK(gRuns[0][0].completed == 0 && loaded.buildBP(&barracks,8000) == 10000);
    barracks.place(); // no payment ever observed
    loaded.observe();
    CHECK(gRuns[0][0].completed == 0);
    replacement.IsOnMap = false;
    replacement.InLimbo = true;
    barracks.start(replacement);
    barracks.pay(1);
    loaded.observe();
    barracks.place(); // early scripted placement with no near-complete order
    loaded.observe();
    CHECK(gRuns[0][0].completed == 0);
    replacement.IsOnMap = false;
    replacement.InLimbo = true;
    barracks.start(replacement);
    barracks.lastStep();
    loaded.observe();
    barracks.place();
    loaded.observe();
    CHECK(gRuns[0][0].completed == 1);
    barracks.start(other);
    loaded.observe();
    CHECK(gRuns[0][0].completed == 0 && loaded.preview(&ggi).buildTimeBP == 10000);
    other.controlled = true;
    loaded.observe();
    CHECK(!loaded.lockedPrice(&ggi) && loaded.buildBP(&barracks,8000) == 10000);
    std::puts("PASS production: same-frame cancel/restart, model switch and ownership isolation");
    mainlineOrders(catalog);
    profileOrderGates(catalog);
    commandTransfer(catalog);
    controllerTransfer(catalog);
}
