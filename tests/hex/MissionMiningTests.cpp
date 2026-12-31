// Substitute only the YRpp world. Compile the production sampling adapter
// against the real A01 campaign session, snapshot codec and cash settlement.
#include "hex/core/CardSession.h"
#include "hex/integration/CampaignRoster.h"
#include "hex/integration/AlliedRules.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string_view>

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); std::exit(1); } } while (0)

namespace {
using DWORD = std::uint32_t;
struct BuildingClass;
struct HouseClass {
    int ArrayIndex, HarvestedCredits = 0, PointTotal = 0;
    std::vector<BuildingClass*> Buildings;
};
struct TechnoClass {
    DWORD UniqueID;
    HouseClass* Owner;
    bool active = true, controlled = false, Deactivated = false, emp = false;
    TechnoClass* link = nullptr;
    bool IsAlive = true;
    int Health = 100;
    bool ContainsLink(TechnoClass* u) const { return link == u; }
    bool IsUnderEMP() const { return emp; }
};
struct PlantType {
    const char* ID = "GAREFN";
    bool Refinery = true, DockUnload = true;
    int NumberOfDocks = 1;
};
struct BuildingClass : TechnoClass {
    PlantType* Type;
    bool BeingWarpedOut = false, online = true;
    bool IsPowerOnline() const { return online; }
};
struct CellStruct { short X,Y; };
struct CellSpread {
    static CellStruct GetNeighbourOffset(int index) { CHECK(index == 6); return {-1,0}; }
};
struct Cell {
    BuildingClass* building = nullptr;
    BuildingClass* GetBuilding() const { return building; }
};
struct MapClass {
    static MapClass Instance;
    Cell receiver;
    Cell* TryGetCellAt(CellStruct pos) {
        CHECK(pos.X == 16 && pos.Y == 51);
        return &receiver;
    }
};
MapClass MapClass::Instance;
struct VehicleType {
    const char* ID = "CMIN";
    bool Harvester = true;
    int Storage = 10;
    struct DockList {
        bool compatible = true;
        int FindItemIndex(PlantType*) const { return compatible ? 0 : -1; }
    } Dock;
};
struct UnitTypeClass {
    static VehicleType* Find(const char* id) {
        static VehicleType cmin;
        return std::string_view(id) == "CMIN" ? &cmin : nullptr;
    }
};
enum class Mission { Guard, Harvest, Enter, Unload };
struct UnitClass : TechnoClass {
    inline static std::vector<UnitClass*> Array;
    VehicleType* Type;
    TechnoClass* Transporter = nullptr;
    bool IsHarvesting = false, Unloading = false;
    Mission CurrentMission = Mission::Guard;
    int MissionStatus = 0;
    CellStruct GetMapCoords() const { return {17,51}; }
    struct {
        float Tiberium1 = 0, Tiberium2 = 0, Tiberium3 = 0, Tiberium4 = 0;
        float& item(int i) {
            return i == 0 ? Tiberium1 : i == 1 ? Tiberium2 : i == 2 ? Tiberium3 : Tiberium4;
        }
        float GetTotalAmount() const { return Tiberium1+Tiberium2+Tiberium3+Tiberium4; }
        float GetAmount(int i) { return item(i); }
        void AddAmount(float n,int i) { item(i) += n; }
        void RemoveAmount(float n,int i) { item(i) -= n; }
        int GetTotalValue() const {
            return int((Tiberium1 + Tiberium3 + Tiberium4) * 50 + Tiberium2 * 75);
        }
    } Tiberium;
};
std::vector<HouseClass*> gHouses;
bool operational(BuildingClass* b) { return b && b->active && b->Type; }
bool usable(TechnoClass* u) { return u && u->active; }
bool missionControlled(TechnoClass* u) { return u && !u->controlled && u->Owner == gHouses[0]; }
const hex::campaign::Trial* trial = nullptr;
bool missionOwned(TechnoClass* u) {
    if (!missionControlled(u)) return false;
    if (!trial) return true;
    for (auto* miner : UnitClass::Array)
        if (u == miner) return trial->object(miner->Type->ID);
    return false;
}
bool missionCardApplies(const std::string& card,TechnoClass* u) {
    if (!missionOwned(u)) return false;
    return !trial || trial->affects(card,static_cast<UnitClass*>(u)->Type->ID);
}
struct MissionProduction {
    static bool plant(BuildingClass* b) { return missionControlled(b); }
};
constexpr bool traceEnabled = false;
void log(const std::string&) {}
struct Driver {
    hex::CardSession session;
    const auto& current() const { return session; }
};
std::unique_ptr<Driver> gDriver;
#include "hex/starfall/MissionMining.inc"

void choose(const hex::Catalog& catalog, const std::vector<hex::Id>& cards) {
    hex::Match m;
    m.campaign = true;
    m.sides = {0};
    m.factions = {"Allied"};
    m.subfactions = {trial ? hex::campaign::subfaction(trial->row->country) : "USA"};
    m.campaignId = trial ? trial->row->map : "AREDDAWN.MAP:mining";
    m.campaignFixed = trial != nullptr;
    for (const auto& card : cards) m.campaignRounds.push_back({card});
    if (cards.empty()) m.campaignRounds = {{"HX_A_ECO_01"}};
    hex::CardSession session(catalog, m);
    CHECK(session.enabled());
    hex::Facts facts;
    facts.campaignPlayable = true;
    for (unsigned i=0; i<cards.size(); ++i) {
        facts.campaignReady = 1u << i;
        facts.campaignEligible = {cards[i]};
        session.step({facts});
        const auto& p = session.view(0);
        CHECK(p.offer.choices.size() == 1 && p.offer.choices.front() == cards[i]);
        const auto report = session.step({facts}, {{0, i+1, hex::Operation::Pick,
            p.queue.front().id, p.offer.version, 0}});
        CHECK(report.results.size() == 1 && report.results[0].second == hex::Result::Ok);
    }
    hex::CardSession restored(catalog, m);
    CHECK(restored.restore(session.save()));
    gDriver = std::make_unique<Driver>(Driver{std::move(restored)});
}

struct World {
    HouseClass player{0}, ally{1};
    PlantType refinery;
    VehicleType cmin;
    BuildingClass plant{{5, &player}, &refinery};
    UnitClass miner{{7, &player}, &cmin};
    MissionMining mining;
    World() {
        gHouses = {&player};
        player.Buildings = {&plant};
        MapClass::Instance.receiver.building = &plant;
        UnitClass::Array = {&miner};
        miner.Tiberium.Tiberium1 = 10;
        miner.link = &plant;
        miner.CurrentMission = Mission::Unload;
    }
    bool tick(int bonus = 0, unsigned drops = 0) {
        hex::Facts facts;
        facts.balance = 900000; // scripted payment, unrelated to mining
        facts.income = 40000;
        const bool working = mining.tick(facts);
        CHECK(facts.unloads.size() == drops);
        const auto result = gDriver->session.step({facts});
        CHECK(result.cashDelta[0] == bonus);
        return working;
    }
};
}

int main() {
    std::ifstream file("config/HEXCore.ini");
    const auto catalog = hex::Catalog::parse(file);
    choose(catalog, {});
    World w;
    CHECK(w.mining.load(w.mining.save()));
    w.plant.Owner = &w.ally;
    CHECK(!w.tick());
    w.plant.Owner = &w.player;
    w.miner.Owner = &w.ally;
    CHECK(!w.tick());
    w.miner.Owner = &w.player;
    w.plant.online = false;
    CHECK(!w.tick());
    w.plant.online = true;
    w.cmin.Dock.compatible = false;
    CHECK(!w.tick());
    w.cmin.Dock.compatible = true;
    w.miner.Tiberium.Tiberium1 = 0;
    CHECK(!w.tick());
    w.miner.IsHarvesting = true;
    CHECK(w.tick());
    std::puts("PASS mining qualification: real owner, functional refinery, compatible miner, actual work");

    auto delivery = [&](std::vector<hex::Id> cards, int bonus) {
        choose(catalog, cards);
        World scene;
        CHECK(scene.tick());
        scene.player.PointTotal += 50; // 10 native ore units x 5 points, not 500 credits
        scene.miner.Tiberium.Tiberium1 = 0;
        scene.tick(bonus, cards.empty() ? 0 : 1);
        scene.tick();
    };
    delivery({}, 0);
    delivery({"HX_U_ECO_01"}, 200);
    delivery({"HX_A_ECO_01"}, 60);
    delivery({"HX_U_ECO_01", "HX_A_ECO_01"}, 284);
    std::puts("PASS mining settlement: zero, +40%, +12%, combined +56.8%, no double credit");

    World cold;
    CHECK(cold.tick());
    const auto full = cold.mining.save();
    CHECK(!full.empty());
    cold.cmin.ID = "CMON";
    cold.cmin.Storage = 0;
    cold.miner.Tiberium.Tiberium1 = 7;
    cold.player.PointTotal = 15;
    CHECK(cold.mining.save().empty()); // native state advanced before core commit
    cold.tick(85, 1);
    const auto partial = cold.mining.save();
    CHECK(!partial.empty());
    CHECK(!cold.mining.load(full) && !cold.mining.load(partial.substr(1)));
    CHECK(!cold.mining.load(partial + "!") && !cold.mining.load("MOR0"));
    for (int i=0; i<3; ++i) {
        cold.mining = {};
        CHECK(cold.mining.load(partial));
        cold.tick();
        CHECK(cold.mining.save() == partial);
    }
    cold.cmin.ID = "CMIN";
    cold.cmin.Storage = 10;
    cold.miner.link = nullptr;
    cold.miner.CurrentMission = Mission::Harvest;
    cold.miner.Tiberium.Tiberium1 = 0;
    cold.player.PointTotal += 35;
    cold.tick(198, 1);
    const auto empty = cold.mining.save();
    CHECK(!empty.empty() && cold.mining.load(empty));
    cold.tick();
    std::puts("PASS mining saves: complete, CMON partial, CMIN detached, repeat load, stale snapshot");

    for (int event=0; event<8; ++event) {
        World scene;
        if (event == 0) scene.miner.link = nullptr;
        if (event == 1) scene.miner.CurrentMission = Mission::Guard;
        scene.tick();
        if (event == 2) scene.miner.active = false;
        if (event == 3) scene.plant.Owner = &scene.ally;
        if (event == 4) scene.miner.controlled = true;
        if (event == 5) {
            scene.miner.Owner = &scene.ally;
            scene.mining.revokeIfLost(&scene.miner);
            scene.miner.Owner = &scene.player;
        }
        if (event == 6) scene.miner.Tiberium.Tiberium2 = 1; // unrelated cargo edit
        if (event != 7) scene.player.PointTotal += 50;
        else scene.player.HarvestedCredits += 500; // legacy field is not a transfer receipt
        scene.miner.Tiberium.Tiberium1 = 0;
        scene.tick();
        scene.player.PointTotal += 50;
        scene.tick(); // no delayed grant after missing credit evidence
    }
    World pair;
    auto other = pair.miner;
    other.UniqueID = 8;
    other.Tiberium.Tiberium1 = 0;
    other.Tiberium.Tiberium2 = 4;
    UnitClass::Array.push_back(&other);
    pair.tick();
    std::reverse(UnitClass::Array.begin(), UnitClass::Array.end());
    pair.player.PointTotal += 70;
    pair.miner.Tiberium.Tiberium1 = other.Tiberium.Tiberium2 = 0;
    pair.tick(454, 2);
    std::puts("PASS mining isolation: script money, death, capture, mixed ore, missing evidence, multi-miner");

    // Counter changes from unrelated events and refinery multipliers cannot
    // change the ore price. A confirmed native dump may also round to 0 points.
    World phase;
    phase.miner.MissionStatus = 3;
    phase.miner.link = nullptr;
    CHECK(phase.tick());
    phase.miner.Tiberium.Tiberium1 = 8;
    phase.tick(56,1);
    phase.player.PointTotal += 10000;
    phase.tick();
    phase.miner.MissionStatus = 0;
    phase.miner.link = &phase.plant;
    phase.tick();
    phase.miner.Tiberium.Tiberium1 = 4;
    phase.player.PointTotal += 200;
    phase.tick(113,1);
    const auto oldSlot = phase.mining.save();
    CHECK(oldSlot.starts_with("MOR\1"));
    phase.player.PointTotal += 150;
    phase.mining = {};
    CHECK(phase.mining.load(oldSlot) && phase.mining.save() == oldSlot);
    phase.miner.Tiberium.Tiberium1 = 0;
    phase.tick(); // the old score must not be replayed to validate a later cargo edit
    World crossed;
    BuildingClass foreign{{88,&crossed.ally},&crossed.refinery};
    MapClass::Instance.receiver.building = &foreign;
    crossed.miner.MissionStatus = 3;
    crossed.tick();
    crossed.miner.Tiberium.Tiberium1 = 0;
    crossed.player.PointTotal += 500;
    crossed.tick(); // an old friendly link cannot override an actual foreign receiver
    std::puts("PASS mining receipts: native unloading phase, fractional/extra score, MOR1 resampling");

    unsigned incomeCases = 0, storageCases = 0;
    for (const auto& row : hex::campaign::profiles()) for (const auto& choice : row.cards) {
        const std::string_view kind(choice.kind);
        if (kind != "income" && kind != "miner") continue;
        for (unsigned diff = 0; diff < 3; ++diff) {
            if (!(choice.difficultyMask & (1u << diff))) continue;
            hex::campaign::Trial active;
            hex::campaign::Policy policy;
            CHECK(active.prepare(row,diff,policy) && active.admits(choice));
            trial = &active;
            choose(catalog,{choice.id});
            World scene;
            scene.player.ArrayIndex = row.houseIndex;
            CHECK(scene.tick());
            if (kind == "income") {
                scene.cmin.ID = "CMON";
                scene.cmin.Storage = 0;
                scene.miner.Tiberium.Tiberium1 = 0;
                scene.player.PointTotal += 50;
                scene.tick(60,1);
                CHECK(!scene.mining.save().empty() && scene.mining.load(scene.mining.save()));
                scene.tick();
                ++incomeCases;
            } else {
                scene.miner.CurrentMission = Mission::Harvest;
                scene.miner.link = nullptr;
                scene.tick();
                CHECK(scene.miner.Tiberium.GetTotalAmount() == 5);
                scene.cmin.ID = "CMON";
                scene.cmin.Storage = 0;
                scene.miner.CurrentMission = Mission::Unload;
                scene.miner.link = &scene.plant;
                scene.tick();
                CHECK(scene.miner.Tiberium.GetTotalAmount() == 10);
                ++storageCases;
            }
            trial = nullptr;
        }
    }
    CHECK(incomeCases == 6 && storageCases == 12);
    std::printf("PASS mining profiles: %u income and %u expanded-hold map/difficulty cases\n",
        incomeCases,storageCases);

    choose(catalog,{"HX_A_CHR_01","HX_A_ECO_01"});
    World plus;
    plus.miner.CurrentMission = Mission::Harvest;
    plus.miner.link = nullptr;
    plus.miner.IsHarvesting = true;
    auto& bins = plus.miner.Tiberium;
    bins.Tiberium1 = 4;
    bins.Tiberium2 = 2;
    CHECK(plus.tick() && bins.GetTotalAmount() == 1);
    bins.Tiberium1 += 9;
    CHECK(plus.tick() && bins.GetTotalAmount() == 10); // 10 native + 5 in hold
    auto saved = plus.mining.save();
    CHECK(saved.find("MCX1") == 0);
    for (int n=0; n<3; ++n) {
        plus.mining = {};
        CHECK(plus.mining.load(saved));
        CHECK(bins.Tiberium1 == 9 && bins.Tiberium2 == 1);
        plus.tick();
        CHECK(plus.mining.save() == saved);
    }
    for (auto pos : {4,8,12,16,20}) {
        auto bad = saved;
        std::memset(bad.data()+pos,0xff,4);
        CHECK(!plus.mining.load(bad) && plus.mining.save() == saved);
    }
    CHECK(!plus.mining.load(saved.substr(0,25)));
    plus.miner.Deactivated = true;
    plus.plant.online = false;
    CHECK(!plus.tick());
    const auto stalled = plus.mining.save();
    CHECK(!stalled.empty() && plus.mining.load(stalled) && bins.GetTotalAmount() == 10);
    plus.plant.online = true;
    plus.miner.Deactivated = false;
    plus.miner.CurrentMission = Mission::Enter;
    plus.miner.link = &plus.plant;
    plus.tick();
    plus.cmin.ID = "CMON";
    plus.cmin.Storage = 0;
    bins.Tiberium1 -= 3;
    plus.player.PointTotal += 15;
    plus.tick(18,1);
    CHECK(bins.Tiberium1 == 9 && bins.Tiberium2 == 1);
    const auto mid = plus.mining.save();
    CHECK(mid.find("MCX1") == 0 && plus.mining.load(mid));
    bins.Tiberium1 -= 2;
    plus.player.PointTotal += 10;
    plus.tick(12,1);
    CHECK(bins.Tiberium1 == 8 && bins.Tiberium2 == 2);
    bins = {};
    plus.player.PointTotal += 55;
    CHECK(!plus.tick(66,1)); // empty CMON with stale harvesting flag
    CHECK(plus.mining.load(plus.mining.save()));
    plus.tick();
    std::puts("PASS mining expansion: mixed 15-unit cargo, CMON zero storage, power loss, bounded cold load");

    choose(catalog,{"HX_A_CHR_01"});
    World isolated;
    isolated.miner.link = nullptr;
    isolated.miner.CurrentMission = Mission::Harvest;
    isolated.player.Buildings.clear();
    CHECK(!isolated.tick() && isolated.miner.Tiberium.GetTotalAmount() == 5);
    const auto detached = isolated.mining.save();
    CHECK(detached.find("MCX1") == 0 && isolated.mining.load(detached));
    isolated.miner.Tiberium.Tiberium1 = 10;
    isolated.player.Buildings.push_back(&isolated.plant);
    isolated.miner.CurrentMission = Mission::Enter;
    isolated.miner.link = &isolated.plant;
    CHECK(isolated.tick());
    isolated.miner.Tiberium.Tiberium1 = 5;
    isolated.player.PointTotal += 25;
    CHECK(isolated.tick() && isolated.miner.Tiberium.GetTotalAmount() == 10);
    isolated.miner.Tiberium.Tiberium1 = 0;
    isolated.player.PointTotal += 50;
    CHECK(!isolated.tick()); // only the 750 from the native 15 units
    CHECK(gDriver->current().query(0,hex::Category::Vehicle,"CMIN").healthBP == 12000);
    CHECK(gDriver->current().query(0,hex::Category::Vehicle,"CMON").healthBP == 12000);
    std::puts("PASS mining continuity: standalone expansion, lost refinery, original credits only");

    for (int atCapacity=0; atCapacity<2; ++atCapacity) {
        World captured;
        captured.miner.CurrentMission = Mission::Harvest;
        captured.miner.link = nullptr;
        captured.miner.Tiberium.Tiberium1 = 6;
        captured.tick();
        CHECK(captured.miner.Tiberium.GetTotalAmount() == 1);
        if (atCapacity) captured.miner.Tiberium.Tiberium1 = 10;
        captured.miner.Owner = &captured.ally;
        if (!atCapacity) captured.mining.revokeIfLost(&captured.miner);
        captured.tick();
        CHECK(captured.miner.Tiberium.GetTotalAmount() == (atCapacity ? 10 : 6));
        captured.miner.Owner = &captured.player;
        captured.miner.CurrentMission = Mission::Guard;
        captured.tick();
        CHECK(captured.mining.save().find("MCX1") != 0);
    }
    std::puts("PASS mining ownership: retained base cargo, no transferred expansion or duplicate credit");
}
