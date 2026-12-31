// Run the campaign hit adapter against the real catalog and restored grants.
// The native objects, terrain and armor lookup are the only stand-ins.
#include "hex/integration/EpsilonRules.h"
#include "hex/integration/AlliedRules.h"
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <fstream>

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); std::exit(1); } } while (0)

namespace {
struct BuildingClass;
struct HouseClass {
    bool neutral = false;
    HouseClass* ally = nullptr;
    std::vector<BuildingClass*> Buildings;
    bool IsNeutral() const { return neutral; }
    bool IsAlliedWith(HouseClass* house) const { return house == ally; }
};
enum class AbstractType { Infantry, Unit, Aircraft, Building };
enum class LandType { Water, Beach, Clear };
struct CellClass { ::LandType LandType = ::LandType::Clear; };
struct MapClass {
    static MapClass Instance;
    CellClass* TryGetCellAt(CellClass* cell) const { return cell; }
    static int GetTotalDamage(int, void*, int armor, int) { return armor; }
};
MapClass MapClass::Instance;
struct WarheadTypeClass { const char* ID; bool Temporal = false; };
struct WeaponTypeClass {
    WarheadTypeClass* Warhead;
    int Damage = 30;
    bool Projectile = true;
};
struct Mount { WeaponTypeClass* WeaponType = nullptr; };
struct TemporalClass { void* Target; };
struct TechnoTypeClass {
    const char* ID;
    int Armor = 10000, IFVMode = 0, WeaponCount = 56;
    bool Gunner = false;
    static constexpr int MaxWeapons = 18;
    std::array<Mount,MaxWeapons> weapons{};
    Mount& GetWeapon(size_t index, bool) { return weapons.at(index); }
};
struct TechnoClass {
    HouseClass* Owner;
    TechnoTypeClass type;
    AbstractType kind = AbstractType::Unit;
    bool excluded = false, controlled = false, alive = true, airborne = false;
    bool InLimbo = false, OnBridge = false;
    TechnoClass* Transporter = nullptr;
    TemporalClass* TemporalImUsing = nullptr;
    CellClass* cell = nullptr;
    int CurrentWeaponNumber = 0;
    bool IsOnMap = true;
    struct { int NumPassengers = 0; TechnoClass* FirstPassenger = nullptr; } Passengers;
    struct { bool IsElite() const { return false; } } Veterancy;
    Mount* GetWeapon(int slot) { return &type.GetWeapon(size_t(slot), false); }
    TechnoTypeClass* GetTechnoType() { return &type; }
    AbstractType WhatAmI() const { return kind; }
    CellClass* GetMapCoords() const { return cell; }
    bool IsInAir() const { return airborne; }
};
struct InfantryClass : TechnoClass {};
struct BuildingClass : TechnoClass {
    struct Slots {
        InfantryClass* unit = nullptr;
        InfantryClass* GetItemOrDefault(int i) const { return i == 0 ? unit : nullptr; }
        int FindItemIndex(InfantryClass* u) const { return unit == u ? 0 : -1; }
    } Occupants;
    int FiringOccupantIndex = 0;
    bool CanOccupyFire() const { return Occupants.unit != nullptr; }
};
namespace UnitHealth {
bool alive(TechnoClass* unit) { return unit && unit->alive; }
}
HouseClass player, enemy, friendAI, neutral;
std::vector<HouseClass*> gHouses{&player};
std::shared_ptr<hex::Catalog> gCatalog;
std::array<hex::Stats,1> gAmmo;
struct Seat {
    std::set<hex::Id> grants;
    bool has(const char* id) const { return grants.count(id) != 0; }
};
std::array<Seat,1> alliedSeats;
std::set<hex::Id> denied;
bool missionControlled(TechnoClass* u) { return u && u->Owner == &player && !u->controlled; }
bool missionExcluded(TechnoClass* u) { return !u || u->excluded; }
bool missionOwned(TechnoClass* u) {
    return missionControlled(u) && !missionExcluded(u) && (!u->Transporter || missionControlled(u->Transporter));
}
bool missionCardApplies(const std::string& id, TechnoClass* unit) {
    return missionOwned(unit) && !denied.count(id);
}
bool missionCrew(TechnoClass* vehicle, TechnoClass* rider) {
    if (!missionCardApplies("HX_A_IFV_02", vehicle) || !missionOwned(rider) ||
        rider->Transporter != vehicle) return false;
    std::string_view id(rider->type.ID);
    return id == "E1" || id == "GGI" || (id == "ENFO" && std::string_view(vehicle->type.ID) == "AMC");
}
bool traceEnabled = false;
int gAmmoSamples = 0;
std::vector<std::string> messages;
void log(const std::string& msg) { messages.push_back(msg); }
bool operational(BuildingClass* b) { return UnitHealth::alive(b) && !b->InLimbo; }
#include "hex/starfall/MissionCombat.inc"

void choose(int side, const char* sub, const std::vector<hex::Id>& ids) {
    const char* factions[] = {"Allied", "Soviet", "Epsilon"};
    hex::Match match;
    match.campaign = true;
    match.campaignId = "MissionCombat";
    match.sides = {side};
    match.factions = {factions[side]};
    match.subfactions = {sub};
    for (const auto& id : ids) match.campaignRounds.push_back({id});
    hex::CardSession session(*gCatalog, match);
    CHECK(session.enabled());
    hex::Facts facts;
    facts.campaignPlayable = true;
    for (unsigned i = 0; i < ids.size(); ++i) {
        facts.campaignEligible = {ids[i]};
        facts.campaignReady = 1u << i;
        session.step({facts});
        const auto& playerState = session.view(0);
        CHECK(playerState.offer.choices.size() == 1 && playerState.offer.choices.front() == ids[i]);
        const auto result = session.step({facts}, {{0, i+1, hex::Operation::Pick,
            playerState.queue.front().id, playerState.offer.version, 0}});
        CHECK(result.results.size() == 1 && result.results[0].second == hex::Result::Ok);
    }
    hex::CardSession restored(*gCatalog, match);
    CHECK(restored.restore(session.save()));
    alliedSeats[0].grants.clear();
    for (const auto& grant : restored.view(0).grants) alliedSeats[0].grants.insert(grant.card);
    gAmmo[0] = restored.query(0, hex::Category::Other);
}

int hit(TechnoClass& from, TechnoClass& to, const char* id, int amount = 100) {
    WarheadTypeClass wh{id};
    return missionDamage(amount, &from, &to, &wh, from.Owner);
}

void defense() {
    choose(0, "USA", {"HX_A_CHR_02"});
    InfantryClass legion{{&player, {"CLEG"}, AbstractType::Infantry}};
    TechnoClass rival{&enemy, {"HTNK"}};
    CHECK(hit(rival, legion, "AP") == 100);
    TemporalClass beam{&rival};
    legion.TemporalImUsing = &beam;
    CHECK(hit(rival, legion, "AP", 99) == 79);
    CHECK(hit(rival, legion, "AP", INT_MAX) == int(std::int64_t(INT_MAX)*80/100));
    WarheadTypeClass wh{"AP"};
    CHECK(missionDamage(100, nullptr, &legion, &wh, &enemy) == 80);
    CHECK(missionDamage(100, nullptr, &legion, &wh, nullptr) == 100);
    CHECK(missionDamage(100, &rival, &legion, &wh, &friendAI) == 100);
    legion.controlled = true;
    CHECK(hit(rival, legion, "AP") == 100);
    legion.controlled = false;
    legion.Owner = &friendAI;
    CHECK(hit(rival, legion, "AP") == 100);
    std::puts("PASS mission combat: temporal defense, no enemy seat, mismatched and scripted sources");
}

void garrison() {
    choose(2, "PsiCorps", {"HX_E_INF_01"});
    InfantryClass bow{{&player, {"HARP"}, AbstractType::Infantry}};
    BuildingClass host{{&player, {"CIV"}, AbstractType::Building}};
    player.Buildings = {&host};
    TechnoClass target{&enemy, {"HTNK"}};
    CHECK(hit(bow, target, "ARROWWH") == 120);
    target.kind = AbstractType::Infantry;
    CHECK(hit(bow, target, "ARROWWH") == 100);
    bow.InLimbo = true;
    host.Occupants.unit = &bow;
    CHECK(hit(host, target, "ARROWWH") == 130 && hit(bow, target, "ARROWWH") == 130);
    target.kind = AbstractType::Unit;
    CHECK(hit(host, target, "ARROWWH") == 130);
    target.airborne = true;
    CHECK(hit(bow, target, "ARROWWH") == 120);
    host.excluded = true;
    CHECK(hit(host, target, "ARROWWH") == 100 && hit(bow, target, "ARROWWH") == 100);
    host.excluded = false;
    host.FiringOccupantIndex = 2;
    CHECK(hit(host, target, "ARROWWH") == 100);
    host.FiringOccupantIndex = 0;
    bow.Owner = &friendAI;
    CHECK(hit(host, target, "ARROWWH") == 100);
    bow.Owner = &player;
    bow.Transporter = &host;
    CHECK(hit(bow, target, "ARROWWH") == 100);
    player.Buildings.clear();
    std::puts("PASS mission combat: field and garrison archers, highest bonus, real same-owner occupant");
}

void weapons() {
    TechnoClass gun{&player, {"DEVOD"}}, target{&enemy, {"HTNK"}};
    choose(2, "Headquaters", {"HX_EH_COLOSSUS_01"});
    CHECK(hit(gun, target, "ColossusAAWH") == 100);
    target.airborne = true;
    CHECK(hit(gun, target, "ColossusAAWH") == 110);
    gun.type.ID = "DEVO";
    CHECK(hit(gun, target, "ColossusAAWH") == 100);
    target.airborne = false;
    choose(2, "PsiCorps", {"HX_EP_RAID_01"});
    gun.type.ID = "MARA";
    CellClass cell{LandType::Water};
    gun.cell = &cell;
    CHECK(hit(gun, target, "MarauderRailgunWH") == 150);
    gun.type.ID = "MARAW";
    gun.OnBridge = true;
    CHECK(hit(gun, target, "MarauderRailgunWH") == 100);
    gun.OnBridge = false;
    cell.LandType = LandType::Beach;
    CHECK(hit(gun, target, "MarauderRailgunWH") == 100);
    choose(2, "ScorpionCell", {"HX_ES_TYR_01", "HX_ES_BURA_01"});
    gun.type.ID = "SCAV";
    CHECK(hit(gun, target, "TyrantWH") == 120);
    target.kind = AbstractType::Infantry;
    CHECK(hit(gun, target, "TyrantWH") == 100);
    gun.type.ID = "PLAG";
    CHECK(hit(gun, target, "PlagueWH") == 120 && hit(gun, target, "CorossionBWH") == 100);
    for (auto* house : {&neutral, &player, &friendAI}) {
        target.Owner = house;
        CHECK(hit(gun, target, "PlagueWH") == 100);
    }
    target.Owner = &enemy;
    target.excluded = true;
    CHECK(hit(gun, target, "PlagueWH") == 100);
    target.excluded = false;
    gun.Owner = &friendAI;
    CHECK(hit(gun, target, "PlagueWH") == 100);
    std::puts("PASS mission combat: AA and water variants, tank-only target, area damage isolation");
}

void ammunition() {
    choose(1, "USSR", {"HX_S_MINER_01", "HX_U_UNI_01", "HX_U_UNI_02"});
    TechnoClass gun{&player, {"HARV"}}, victim{&enemy, {"ETNK"}};
    CHECK(hit(gun, victim, "HARVWH") == 125);
    victim.type.Armor = 2600;
    CHECK(hit(gun, victim, "HARVWHE") == 140);
    victim.kind = AbstractType::Infantry;
    victim.type.Armor = 1000;
    CHECK(hit(gun, victim, "HARVWH") == 160);
    CHECK(hit(gun, victim, "HARVWH", INT_MAX) == INT_MAX);
    denied.insert("HX_U_UNI_01");
    CHECK(hit(gun, victim, "HARVWH") == 120);
    CHECK(hit(gun, victim, "DeathWH") == 100);
    denied.clear();
    gun.controlled = true;
    CHECK(hit(gun, victim, "HARVWH") == 100);
    gun.controlled = false;
    WarheadTypeClass wh{"HARVWH"};
    CHECK(missionDamage(100, &gun, &victim, &wh, &friendAI) == 100);
    CHECK(missionDamage(100, nullptr, &victim, &wh, &player) == 100);
    CHECK(missionDamage(100, &gun, &victim, nullptr, &player) == 100);
    std::puts("PASS mission combat: ore miner, armor tiers, additive bonuses and card authorization");
}

void crew() {
    choose(0, "USA", {"HX_A_IFV_02", "HX_U_UNI_01", "HX_U_UNI_02"});
    WarheadTypeClass base{"IFVWH"}, e1{"SSA"}, elite{"SSAE"}, ggi{"GUARDWH"}, enfo{"EnforcerWH"};
    WeaponTypeClass primary{&base}, rifle{&e1}, missile{&ggi}, enforcer{&enfo};
    TechnoClass vehicle{&player, {"FV"}}, target{&enemy, {"ETNK", 1000}};
    InfantryClass rider{{&player, {"E1"}, AbstractType::Infantry}};
    auto& type = vehicle.type;
    type.Gunner = true;
    type.weapons[0].WeaponType = &primary;
    type.weapons[2].WeaponType = &rifle;
    type.weapons[16].WeaponType = &missile;
    type.weapons[12].WeaponType = &enforcer;
    auto fire = [&](WarheadTypeClass& wh) { return missionDamage(100, &vehicle, &target, &wh, &player); };
    CHECK(fire(base) == 140 && fire(e1) == 100);
    vehicle.Passengers = {1, &rider};
    rider.Transporter = &vehicle;
    rider.type.IFVMode = 2;
    CHECK(fire(base) == 100); // no current gunner slot
    vehicle.CurrentWeaponNumber = 2;
    traceEnabled = true;
    CHECK(fire(e1) == 150); // 100 + 40 + 10, never 140 * 1.1
    CHECK(messages.size() == 1 && gAmmoSamples == 1 &&
          messages[0].find("ammo house=0 target=ETNK ratio=1000 pct=140 damage=100->150") == 0);
    traceEnabled = false;
    CHECK(fire(base) == 100 && fire(ggi) == 100);
    WarheadTypeClass sameText{"SSA"};
    CHECK(fire(sameText) == 100);
    CHECK(missionDamage(100, &rider, &target, &e1, &player) == 100);
    rifle.Warhead = &elite;
    CHECK(fire(elite) == 150 && fire(e1) == 100);
    rifle.Warhead = &base;
    CHECK(fire(base) == 100);
    rifle.Warhead = &e1;
    rifle.Damage = -50;
    CHECK(fire(e1) == 100);
    rifle.Damage = 30;
    rider.Owner = &friendAI;
    CHECK(fire(e1) == 100);
    rider.Owner = &player;
    rider.controlled = true;
    CHECK(fire(e1) == 100);
    rider.controlled = false;
    rider.excluded = true;
    CHECK(fire(e1) == 100);
    rider.excluded = false;
    rider.alive = false;
    CHECK(fire(e1) == 100);
    rider.alive = true;
    rider.Transporter = nullptr;
    CHECK(fire(e1) == 100);
    rider.Transporter = &vehicle;
    vehicle.Passengers.NumPassengers = 2;
    CHECK(fire(e1) == 100);
    vehicle.Passengers.NumPassengers = 1;
    rider.type.ID = "GGI";
    rider.type.IFVMode = 16;
    CHECK(fire(e1) == 100);
    vehicle.CurrentWeaponNumber = 16;
    target.kind = AbstractType::Infantry;
    CHECK(fire(ggi) == 150);
    target.excluded = true;
    CHECK(fire(ggi) == 100);
    target.excluded = false;
    for (auto* owner : {&neutral, &friendAI, &player}) {
        target.Owner = owner;
        CHECK(fire(ggi) == 100);
    }
    target.Owner = &enemy;
    vehicle.CurrentWeaponNumber = 56;
    CHECK(fire(ggi) == 100);
    rider.type.ID = "ENFO";
    vehicle.CurrentWeaponNumber = rider.type.IFVMode = 12;
    CHECK(fire(enfo) == 100);
    type.ID = "AMC";
    CHECK(fire(enfo) == 150);
    choose(0, "EU", {"HX_A_IFV_02"});
    CHECK(fire(enfo) == 110);
    choose(0, "EU", {"HX_U_UNI_01"});
    CHECK(fire(enfo) == 140);
    rider.Owner = &friendAI;
    CHECK(fire(enfo) == 100);
    std::puts("PASS mission combat: FV/AMC gunner, live mount, impact identity, isolation and single log");
}
}

int main() {
    std::ifstream file("config/HEXCore.ini");
    gCatalog = std::make_shared<hex::Catalog>(hex::Catalog::parse(file));
    neutral.neutral = true;
    friendAI.ally = &player; // one-sided diplomatic relationship
    defense();
    garrison();
    weapons();
    ammunition();
    crew();
}
