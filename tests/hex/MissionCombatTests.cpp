// Run the campaign hit adapter against the real catalog and restored grants.
// The native objects, terrain and armor lookup are the only stand-ins.
#include "hex/integration/EpsilonRules.h"
#include "hex/integration/AlliedRules.h"
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); std::exit(1); } } while (0)

namespace {
using DWORD = std::uint32_t;
namespace Unsorted { int CurrentFrame = 0; }
struct BuildingClass;
struct HouseClass {
    bool neutral = false;
    HouseClass* ally = nullptr;
    std::vector<BuildingClass*> Buildings;
    bool IsNeutral() const { return neutral; }
    bool IsAlliedWith(HouseClass* house) const { return house == ally; }
    int ArrayIndex = 0;
};
enum class AbstractType { Infantry, Unit, Aircraft, Building, Cell };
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
    const char* ID = "TEST";
};
struct Mount { WeaponTypeClass* WeaponType = nullptr; };
struct TemporalClass { void* Target; };
struct TechnoTypeClass {
    const char* ID;
    int Armor = 10000, IFVMode = 0, WeaponCount = 56;
    bool Gunner = false;
    static constexpr int MaxWeapons = 18;
    std::array<Mount,MaxWeapons> weapons{};
    int EmptyReload = 60, RateUp = 1, RateDown = 2;
    Mount& GetWeapon(size_t index, bool) { return weapons.at(index); }
};
struct TechnoClass {
    inline static std::vector<TechnoClass*> Array;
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
    DWORD UniqueID = 1;
    int Health = 50, maximum = 100;
    int LastFireBulletFrame = 0, CurrentBurstIndex = 0, Ammo = 4;
    int GattlingValue = 0, CurrentGattlingStage = 0;
    TechnoClass* Target = nullptr;
    void GattlingRateUp(int value) { GattlingValue += type.RateUp * value; }
    void GattlingRateDown(int value) {
        GattlingValue = value ? std::max(0,GattlingValue - type.RateDown * value) : 0;
        if (CurrentGattlingStage > 0 && GattlingValue < CurrentGattlingStage * 100)
            --CurrentGattlingStage;
    }
    void MarkForRedraw() {}
    struct {
        int TimeLeft = 0;
        int GetTimeLeft() const { return TimeLeft; }
        bool IsTicking() const { return TimeLeft > 0; }
        void Start(int n) { TimeLeft = n; }
    } ReloadTimer, RearmTimer;
    TechnoTypeClass* GetTechnoType() { return &type; }
    AbstractType WhatAmI() const { return kind; }
    CellClass* GetMapCoords() const { return cell; }
    bool IsInAir() const { return airborne; }
};
struct InfantryClass : TechnoClass {};
struct BulletClass {
    inline static std::vector<BulletClass*> Array;
    DWORD UniqueID;
    TechnoClass *Owner, *Target;
    WeaponTypeClass* WeaponType;
    WarheadTypeClass* WH;
};
struct BuildingClass : TechnoClass {
    struct Slots {
        InfantryClass* unit = nullptr;
        InfantryClass* second = nullptr;
        int Count = 2;
        InfantryClass* GetItemOrDefault(int i) const { return i == 0 ? unit : i == 1 ? second : nullptr; }
        int FindItemIndex(InfantryClass* u) const { return unit == u ? 0 : second == u ? 1 : -1; }
    } Occupants;
    int FiringOccupantIndex = 0;
    bool CanOccupyFire() const { return Occupants.unit != nullptr; }
};
namespace UnitHealth {
bool alive(TechnoClass* unit) { return unit && unit->alive; }
struct Values { int current, maximum; };
Values read(TechnoClass* unit) { return {unit->Health, unit->maximum}; }
void heal(TechnoClass* unit, int hp) { unit->Health = hp; }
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
bool usable(TechnoClass* u) { return UnitHealth::alive(u) && u->IsOnMap && !u->InLimbo; }
struct Driver {
    hex::Frame now = 0;
    hex::HouseState state;
    const Driver& current() const { return *this; }
    const hex::HouseState& view(int) const { return state; }
    hex::Frame frame() const { return now; }
} driver;
Driver* gDriver = &driver;
#include "hex/starfall/MissionEpsilon.inc"
struct Mission {
    MissionEpsilon epsilon;
    struct {
        void observeSync(TechnoClass*,TechnoClass*,WarheadTypeClass*,HouseClass*,int) {}
        int defend(int n,TechnoClass*) { return n; }
        int bonus(TechnoClass*,WarheadTypeClass*) { return 0; }
    } forces;
} state;
Mission* mission = &state;
#include "hex/starfall/MissionCombat.inc"

void choose(int side, const char* sub, const std::vector<hex::Id>& ids) {
    const char* factions[] = {"Allied", "Soviet", "Epsilon"};
    hex::Match match;
    match.campaign = true;
    match.campaignFixed = ids.size() == 1;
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
    driver.state = restored.view(0);
    driver.now = 0;
    Unsorted::CurrentFrame = 0;
    mission->epsilon = {};
    TechnoClass::Array.clear();
    BulletClass::Array.clear();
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

void resume();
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
    InfantryClass guard{{&player, {"E2"}, AbstractType::Infantry}};
    guard.UniqueID = 4;
    guard.InLimbo = true;
    host.UniqueID = 3;
    target.UniqueID = 2;
    host.Occupants.second = &guard;
    WarheadTypeClass arrow{"ARROWWH"};
    WeaponTypeClass uc{&arrow,54,true,"UCLongbow"};
    BulletClass bullet{15,&host,&target,&uc,&arrow};
    TechnoClass::Array = {&host,&guard,&bow,&target};
    BulletClass::Array = {&bullet};
    auto& e = mission->epsilon;
    auto fire = [&] {
        ++bullet.UniqueID;
        e.prepareShot(&host,&bullet,0);
        host.FiringOccupantIndex = 1-host.FiringOccupantIndex;
    };
    auto impact = [&] {
        e.beginImpact(&bullet,10);
        const auto result = hit(host,target,"ARROWWH");
        e.endImpact(10);
        return result;
    };
    CHECK(hit(host,target,"ARROWWH") == 100); // no proof of an actual garrison shot
    fire();
    resume();
    CHECK(host.FiringOccupantIndex == 1 && impact() == 130 && hit(bow,target,"ARROWWH") == 130);
    fire();
    CHECK(host.FiringOccupantIndex == 0 && impact() == 100); // next shooter is a bow, last one was not
    target.kind = AbstractType::Unit;
    uc.ID = "UCLongbowE";
    fire();
    CHECK(impact() == 130);
    host.FiringOccupantIndex = 0;
    fire();
    host.Occupants.unit = nullptr;
    CHECK(impact() == 100);
    host.Occupants.unit = &bow;
    host.FiringOccupantIndex = 0;
    fire();
    bow.Owner = &friendAI;
    e.revokeIfLost(&bow);
    bow.Owner = &player;
    CHECK(impact() == 100);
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
    // The native extra projectile leaves CurrentWeaponNumber on the
    // passenger. A live matching gunner is still required at impact.
    rider.Owner = &player;
    rider.type.ID = "GGI";
    vehicle.CurrentWeaponNumber = rider.type.IFVMode = 16;
    target.kind = AbstractType::Aircraft;
    target.airborne = true;
    alliedSeats[0].grants = {"HX_A_IFV_02","HX_A_IFV_11","HX_A_IFV_20"};
    CHECK(fire(ggi)==170 && fire(base)==120); // +10/+20/+20 and +20 AA, chassis gets AA only
    denied.insert("HX_A_IFV_20");
    CHECK(fire(ggi)==150 && fire(base)==100);
    denied.clear();
    alliedSeats[0].grants = {"HX_A_IFV_01","HX_A_IFV_10","HX_A_IFV_20","HX_U_UNI_01"};
    target.kind = AbstractType::Infantry;
    target.airborne = false;
    CHECK(fire(ggi)==160 && fire(base)==140); // armor path has only the ultimate passenger bonus
    primary.Projectile=false; CHECK(fire(base)==100); primary.Projectile=true;
    missile.Warhead=&base; CHECK(fire(base)==100); missile.Warhead=&ggi;
    rider.Owner=&friendAI; CHECK(fire(ggi)==100 && fire(base)==100);
    std::puts("PASS mission combat: FV/AMC gunner, paired chassis, additive AA, isolation and single log");
}

void tick(int frame) {
    driver.now = Unsorted::CurrentFrame = frame;
    mission->epsilon.tick(frame);
}
void resume() {
    auto& e = mission->epsilon;
    const auto bytes = e.save();
    CHECK(!bytes.empty());
    CHECK(!e.load("") && !e.load(bytes.substr(1)) && !e.load(bytes+"x") && e.save() == bytes);
    e = {};
    CHECK(e.load(bytes) && e.save() == bytes);
}
void epsilonTimers() {
    choose(2, "Headquaters", {"HX_EH_MIRAGE_01"});
    auto& e = mission->epsilon;
    TechnoClass tank{&player,{"SHADOW"}}, rival{&enemy,{"HTNK"}};
    TechnoClass::Array = {&tank,&rival};
    rival.UniqueID = 2;
    tick(0);
    tank.type.ID = "SHADOWF";
    tick(5);
    tick(40);
    e.hit(&tank,&rival);
    resume();
    tick(489);
    CHECK(tank.Health == 50);
    tick(490);
    CHECK(tank.Health == 52);
    resume();
    tick(564);
    CHECK(tank.Health == 52);
    tank.Health = 79;
    tick(565);
    CHECK(tank.Health == 80);
    tank.Health = 85;
    tick(640);
    CHECK(tank.Health == 85);
    tank.controlled = true;
    e.revokeIfLost(&tank);
    tank.Health = 50;
    tick(1500);
    CHECK(tank.Health == 50);
    tank.controlled = false;
    tick(1501);
    CHECK(tank.Health == 50);
    std::puts("PASS epsilon repair: ceasefire, damage reset, first and recurring pulse, cap, control");

    choose(2,"PsiCorps",{"HX_EP_TNK_01","HX_E_DEF_01"});
    TechnoClass cannon{&player,{"YTNK"}};
    cannon.UniqueID = 3;
    cannon.Target = &rival;
    BuildingClass turret{{&player,{"YAGGUN"},AbstractType::Building}};
    turret.UniqueID = 4;
    turret.Target = &rival;
    tank.type.ID = "LTNK";
    TechnoClass::Array = {&tank,&cannon,&turret};
    tick(1);
    tank.Ammo = 1;
    e.shotCommitted(&tank);
    CHECK(!tank.ReloadTimer.GetTimeLeft());
    tank.Ammo = 0;
    tank.ReloadTimer.Start(60);
    e.shotCommitted(&tank);
    CHECK(tank.ReloadTimer.GetTimeLeft() == 42);
    cannon.GattlingValue = 2;
    turret.GattlingValue = 1;
    tick(2);
    CHECK(cannon.GattlingValue == 4 && turret.GattlingValue == 2);
    resume();
    tick(3);
    CHECK(cannon.GattlingValue == 4);
    const auto bytes = e.save();
    cannon.CurrentGattlingStage = 1;
    CHECK(!e.load(bytes));
    cannon.CurrentGattlingStage = 0;
    CHECK(e.load(bytes));
    tank.ReloadTimer.TimeLeft = 20;
    e.shotCommitted(&tank);
    CHECK(tank.ReloadTimer.GetTimeLeft() == 20);
    tank.Owner = &friendAI;
    e.revokeIfLost(&tank);
    CHECK(tank.ReloadTimer.GetTimeLeft() == 38);
    rival.airborne = true;
    CHECK(hit(cannon,rival,"GattAAWH") == 125 && hit(turret,rival,"GattAAWHE") == 125);
    rival.airborne = false;
    CHECK(hit(cannon,rival,"GattAAWH") == 100);
    cannon.Owner = &friendAI;
    e.revokeIfLost(&cannon);
    CHECK(cannon.GattlingValue == 2);
    turret.Owner = &friendAI;
    e.revokeIfLost(&turret);
    CHECK(turret.GattlingValue == 1);
    cannon.Owner = &player;
    cannon.GattlingValue = 98;
    tick(4);
    cannon.GattlingValue = 99;
    tick(5);
    CHECK(cannon.GattlingValue == 100);
    cannon.CurrentGattlingStage = 1;
    cannon.Owner = &friendAI;
    e.revokeIfLost(&cannon);
    CHECK(cannon.GattlingValue == 99 && cannon.CurrentGattlingStage == 0);
    std::puts("PASS epsilon magazine and Gattling: empty only, no replay, both forms, reversible contribution");
}

void epsilonProjectiles() {
    choose(2,"ScorpionCell",{"HX_ES_TRIKE_01"});
    auto& e = mission->epsilon;
    TechnoClass bike{&player,{"TRIKE"}}, rival{&enemy,{"HTNK"}};
    rival.UniqueID = 2;
    TechnoClass::Array = {&bike,&rival};
    WarheadTypeClass rocket{"SpeederHE"};
    WeaponTypeClass weapon{&rocket,28,true,"SpeederStrikeB"};
    BulletClass bullet{11,&bike,&rival,&weapon,&rocket};
    BulletClass::Array = {&bullet};
    const auto fire = [&] {
        e.prepareShot(bullet.Owner,&bullet,0);
        ++bullet.Owner->CurrentBurstIndex;
    };
    const auto impact = [&](int amount) {
        e.beginImpact(&bullet,10);
        CHECK(missionDamage(100,bullet.Owner,bullet.Target,bullet.WH,&player) == amount);
        e.endImpact(10);
        e.forgetProjectile(bullet.UniqueID++);
    };
    tick(0);
    bike.type.ID = "TRIKE2";
    tick(1);
    resume();
    fire();
    const auto pending = e.save();
    CHECK(!pending.empty());
    bullet.UniqueID++;
    CHECK(!e.load(pending));
    bullet.UniqueID--;
    resume();
    e.beginImpact(&bullet,10);
    CHECK(e.save().empty());
    BulletClass nested{15,&bike,&rival,&weapon,&rocket};
    e.beginImpact(&nested,20);
    CHECK(hit(bike,rival,"SpeederHE") == 100);
    e.endImpact(20);
    CHECK(hit(bike,rival,"SpeederHE") == 135);
    e.endImpact(10);
    CHECK(hit(bike,rival,"SpeederHE") == 100);
    bullet.UniqueID++;
    fire();
    impact(135);
    bike.CurrentBurstIndex = 0;
    fire();
    impact(100);
    bike.type.ID = "TRIKE";
    tick(50); // locked out until 181
    bike.CurrentBurstIndex = 0;
    fire();
    impact(100);
    bike.type.ID = "TRIKE2";
    tick(181);
    tick(271);
    bike.CurrentBurstIndex = 0;
    fire();
    impact(100); // 90 frame window expired
    std::puts("PASS epsilon trike: switch lockout, burst, nested impact, in-flight save and expiry");

    choose(2,"PsiCorps",{"HX_E_TOX_07","HX_E_TOX_01"});
    InfantryClass dune{{&player,{"DUNE"},AbstractType::Infantry}};
    BuildingClass base{{&enemy,{"GAREFN"},AbstractType::Building}};
    base.UniqueID = 9;
    rival.kind = AbstractType::Infantry;
    TechnoClass::Array = {&dune,&rival,&base};
    WarheadTypeClass grenade{"RazgarWH"};
    weapon = {&grenade,70,true,"HoverGrenade"};
    bullet = {21,&dune,&rival,&weapon,&grenade};
    BulletClass::Array = {&bullet};
    tick(0);
    tick(74);
    fire();
    impact(100);
    tick(149);
    fire();
    resume();
    impact(140);
    fire();
    impact(100);
    CHECK(hit(dune,base,"RazgarWH") == 125);
    CHECK(hit(dune,dune,"VirusGas") == 20 && hit(rival,dune,"VirusGas") == 100);
    WarheadTypeClass gas{"VirusGas"};
    CHECK(missionDamage(100,nullptr,&dune,&gas,&player) == 20);
    CHECK(missionDamage(100,nullptr,&dune,&gas,nullptr) == 100);
    dune.controlled = true;
    CHECK(missionDamage(100,nullptr,&dune,&gas,&player) == 100);
    dune.controlled = false;
    tick(224);
    fire();
    dune.Owner = &friendAI;
    e.revokeIfLost(&dune);
    dune.Owner = &player;
    impact(100);
    std::puts("PASS epsilon poison: one charged grenade, structures, own cloud only, control and transfer");

    choose(2,"PsiCorps",{"HX_E_STL_10"});
    TechnoClass basil{&player,{"BASIL"}};
    basil.Target = &base;
    TechnoClass::Array = {&basil,&base};
    WarheadTypeClass siege{"BasiliskWH"};
    weapon = {&siege,75,true,"BasiliskCannon"};
    bullet = {31,&basil,&base,&weapon,&siege};
    BulletClass::Array = {&bullet};
    tick(1);
    fire();
    impact(100);
    resume();
    tick(90);
    basil.CurrentBurstIndex = 0;
    fire();
    resume();
    impact(135);
    tick(180);
    basil.CurrentBurstIndex = 0;
    fire();
    impact(100);
    basil.Target = &rival;
    tick(181);
    basil.Target = &base;
    basil.CurrentBurstIndex = 0;
    fire();
    impact(100);
    // Real BasiliskCannonE has Burst=6 and ROF=150. Retaining the same
    // building throughout the mandatory reload must not count as 90 idle ticks.
    weapon.ID = "BasiliskCannonE";
    siege.ID = "BasiliskWHE";
    for (int shot = 1; shot < 6; ++shot) {
        tick(181+shot*3);
        fire();
        impact(100);
    }
    basil.CurrentBurstIndex = 0;
    for (int age = 1; age <= 150; ++age) {
        basil.RearmTimer.Start(150-age);
        tick(196+age);
        if (age==105) resume();
    }
    fire();
    resume();
    impact(135);
    TechnoClass scatter{&neutral,{"CELL"},AbstractType::Cell};
    scatter.UniqueID = 44;
    BuildingClass nearby{{&enemy,{"GAWEAP"},AbstractType::Building}};
    nearby.UniqueID = 45;
    bullet.Target = &scatter;
    fire();
    resume();
    e.beginImpact(&bullet,11);
    CHECK(hit(basil,nearby,"BasiliskWHE") == 100);
    CHECK(hit(basil,base,"BasiliskWHE") == 135);
    e.endImpact(11);
    ++bullet.UniqueID;
    bullet.Target = &base;
    basil.CurrentBurstIndex = 0;
    tick(436);
    fire();
    impact(100);
    std::puts("PASS epsilon siege: same target second salvo, native 150-frame reload, timeout and retarget");

    choose(2,"PsiCorps",{"HX_E_GENE_01"});
    InfantryClass brute{{&player,{"BRUTE"},AbstractType::Infantry}};
    TechnoClass::Array = {&brute,&rival};
    WarheadTypeClass fist{"Battering"};
    weapon = {&fist,85,true,"Punch"};
    bullet = {41,&brute,&rival,&weapon,&fist};
    BulletClass::Array = {&bullet};
    tick(2);
    e.destroyed(&rival,&brute);
    CHECK(brute.Health == 50);
    fire();
    resume();
    e.beginImpact(&bullet,1);
    InfantryClass bystander{{&enemy,{"E2"},AbstractType::Infantry}};
    bystander.UniqueID = 7;
    CHECK(hit(brute,bystander,"Battering") == 100);
    e.destroyed(&bystander,&brute);
    CHECK(brute.Health == 50);
    CHECK(hit(brute,rival,"Battering") == 100);
    e.destroyed(&rival,&brute);
    e.destroyed(&rival,&brute);
    CHECK(brute.Health == 65);
    e.endImpact(1);
    brute.type.ID = "SAVG";
    ++bullet.UniqueID;
    fire();
    e.beginImpact(&bullet,2);
    CHECK(hit(brute,rival,"Smashing") == 100);
    e.destroyed(&rival,&brute);
    CHECK(brute.Health == 65);
    e.endImpact(2);
    std::puts("PASS epsilon beast: direct Punch + enemy infantry kill, duplicate and wrong warhead refused");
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
    epsilonTimers();
    epsilonProjectiles();
}
