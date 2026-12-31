// Substitute only the YRpp world. Compile the production sampling adapter
// against the real A01 campaign session, snapshot codec and cash settlement.
#include "hex/core/CardSession.h"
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
    int ArrayIndex, HarvestedCredits = 0;
    std::vector<BuildingClass*> Buildings;
};
struct TechnoClass {
    DWORD UniqueID;
    HouseClass* Owner;
    bool active = true, controlled = false, Deactivated = false, emp = false;
    TechnoClass* link = nullptr;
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
struct VehicleType {
    const char* ID = "CMIN";
    bool Harvester = true;
    int Storage = 10;
    struct DockList {
        bool compatible = true;
        int FindItemIndex(PlantType*) const { return compatible ? 0 : -1; }
    } Dock;
};
enum class Mission { Guard, Harvest, Enter, Unload };
struct UnitClass : TechnoClass {
    inline static std::vector<UnitClass*> Array;
    VehicleType* Type;
    TechnoClass* Transporter = nullptr;
    bool IsHarvesting = false, Unloading = false;
    Mission CurrentMission = Mission::Guard;
    struct {
        float Tiberium1 = 0, Tiberium2 = 0, Tiberium3 = 0, Tiberium4 = 0;
        int GetTotalValue() const {
            return int((Tiberium1 + Tiberium3 + Tiberium4) * 50 + Tiberium2 * 75);
        }
    } Tiberium;
};
std::vector<HouseClass*> gHouses;
bool operational(BuildingClass* b) { return b && b->active && b->Type; }
bool usable(TechnoClass* u) { return u && u->active; }
bool missionControlled(TechnoClass* u) { return u && !u->controlled && u->Owner == gHouses[0]; }
bool missionOwned(TechnoClass* u) { return missionControlled(u); }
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
    m.subfactions = {"USA"};
    m.campaignId = "AREDDAWN.MAP:mining";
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
        scene.player.HarvestedCredits += 500;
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
    cold.player.HarvestedCredits = 150;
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
    cold.player.HarvestedCredits += 350;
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
        if (event != 7) scene.player.HarvestedCredits += 500;
        scene.miner.Tiberium.Tiberium1 = 0;
        scene.tick();
        scene.player.HarvestedCredits += 500;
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
    pair.player.HarvestedCredits += 800;
    pair.miner.Tiberium.Tiberium1 = other.Tiberium.Tiberium2 = 0;
    pair.tick(454, 2);
    std::puts("PASS mining isolation: script money, death, capture, mixed ore, missing evidence, multi-miner");
}
