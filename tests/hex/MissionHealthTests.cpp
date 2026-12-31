#include <climits>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string_view>
#include <unordered_map>
#include "hex/integration/CampaignRules.h"
#include "hex/integration/FrameDriver.h"
#include "UnitHealth.h"

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); std::exit(1); } } while (0)

namespace {
HouseClass player{3}, ally{4};
std::unique_ptr<hex::FrameDriver> gDriver;
const hex::Catalog* gCatalog = nullptr;
std::vector<HouseClass*> gHouses{&player};
constexpr hex::House gLocal = 0;
std::map<DWORD,std::set<hex::Id>> denied;

// Only the engine and the ownership predicate are substituted. Test the
// production adapter against the real campaign draft, card rules and pools.
bool missionOwned(TechnoClass* unit) {
    return unit->Owner == &player && !unit->controlled &&
        (!unit->Transporter || unit->Transporter->Owner == &player);
}
bool missionCardApplies(const std::string& id, TechnoClass* unit) {
    const auto it = denied.find(unit->UniqueID);
    return it == denied.end() || !it->second.count(id);
}
hex::Category categoryOf(TechnoTypeClass* type) { return type->category; }
hex::ProductTags productTags(int, TechnoTypeClass*) { return {}; }
#include "hex/starfall/MissionHealth.inc"

void choose(const hex::Catalog& catalog, const std::vector<hex::Id>& cards,
            int side = 0, const char* faction = "Allied", const char* sub = "USA") {
    gCatalog = &catalog;
    hex::Match match;
    match.campaign = true;
    match.campaignId = "AREDDAWN.MAP:health";
    match.sides = {side};
    match.factions = {faction};
    match.subfactions = {sub};
    for (const auto& card : cards) match.campaignRounds.push_back({card});
    if (cards.empty()) match.campaignRounds = {{"HX_U_UNI_06"}};
    hex::CardSession session(catalog, match);
    CHECK(session.enabled());
    hex::Facts facts;
    facts.campaignPlayable = true;
    for (unsigned i = 0; i < cards.size(); ++i) {
        facts.campaignReady = 1u << i;
        facts.campaignEligible = {cards[i]};
        session.step({facts});
        const auto& p = session.view(0);
        CHECK(p.offer.choices.size() == 1 && p.offer.choices.front() == cards[i]);
        const auto result = session.step({facts}, {{0, i+1, hex::Operation::Pick,
            p.queue.front().id, p.offer.version, 0}});
        CHECK(result.results.size() == 1 && result.results[0].second == hex::Result::Ok);
    }
    hex::CardSession restored(catalog, match);
    CHECK(restored.restore(session.save()));
    gDriver = std::make_unique<hex::FrameDriver>(std::move(restored));
}

void missionOverrides(const hex::Catalog& catalog) {
    UnitHealth::pools.clear();
    MissionHealth health;
    TechnoTypeClass tany{"TANY", 300, hex::Category::Infantry}; // AEAGLESFLY.MAP [TANY]
    TechnoTypeClass ghost{"GHOST", 200, hex::Category::Infantry};
    TechnoTypeClass other{"E1", 135, hex::Category::Infantry};
    TechnoClass hero{101, &player, &tany, 300}, ai{102, &ally, &tany, 300};
    TechnoClass escort{103, &player, &tany, 300}, marine{104, &player, &ghost, 200};
    TechnoClass soldier{105, &player, &other, 135};
    TechnoClass::Array = {&hero, &ai, &escort, &marine, &soldier};
    denied[103] = {"HX_US_INF_01", "HX_U_UNI_06"};
    choose(catalog, {"HX_US_INF_01"});
    health.apply();
    CHECK(UnitHealth::read(&hero).maximum == 375 && UnitHealth::read(&marine).maximum == 250);
    CHECK(!ai.redraws && !escort.redraws && !soldier.redraws && tany.Strength == 300);
    UnitHealth::heal(&hero, 225);
    const auto saved = health.save();
    CHECK(!saved.empty());
    for (int i=0; i<3; ++i) {
        health = {};
        CHECK(health.load(saved));
        health.apply();
        CHECK(UnitHealth::read(&hero).maximum == 375 && UnitHealth::read(&hero).current == 225);
    }
    hero.Owner = &ally;
    health.revokeIfLost(&hero);
    CHECK(!UnitHealth::find(101) && hero.Health == 180);
    hero.Owner = &player;
    health.apply();
    CHECK(health.save() == saved);
    choose(catalog, {"HX_US_INF_01","HX_U_UNI_06"});
    denied[101] = {"HX_U_UNI_06"};
    denied[104] = {"HX_US_INF_01"};
    health.apply();
    CHECK(UnitHealth::read(&hero).maximum == 375 && UnitHealth::read(&marine).maximum == 220);
    CHECK(UnitHealth::read(&soldier).maximum == 148 && !escort.redraws);
    denied.erase(101);
    health.apply();
    CHECK(UnitHealth::read(&hero).maximum == 405);
    denied.clear();
    choose(catalog, {"HX_S_INF_01"}, 1, "Soviet", "USSR");
    health.apply();
    CHECK(UnitHealth::pools.empty());
    std::puts("PASS mission health: Tanya 300->375, object exclusions, overlapping grants, side and transfer");
}

void factionModels(const hex::Catalog& catalog) {
    struct Row {
        const char *card, *model, *sub;
        int side, maximum;
    };
    const Row rows[] = {
        {"HX_US_INF_10","RIOT","USA",0,125},
        {"HX_EH_LARIN_01","ASSN","Headquaters",2,120},
        {"HX_EP_MAG_01","TELE","PsiCorps",2,125},
        {"HX_E_MIND_01","YURI","PsiCorps",2,125},
        {"HX_E_MIND_01","YURIPR","PsiCorps",2,125},
        {"HX_LC_CATA_01","APOC","Latin",1,120},
        {"HX_S_APC_01","HTK","USSR",1,120},
        {"HX_S_APC_01","SCAR","USSR",1,120},
        {"HX_S_INF_01","E2","USSR",1,115},
        {"HX_S_KIR_01","ZEP","USSR",1,120},
        {"HX_USR_TNK_01","TTNK","USSR",1,120},
        {"HX_A_CHR_02","CLEG","USA",0,115},
        {"HX_EP_RAID_01","MARAW","PsiCorps",2,125},
        {"HX_S_MINER_01","HARV","USSR",1,120}
    };
    const char* factions[] = {"Allied", "Soviet", "Epsilon"};
    for (const auto& row : rows) {
        const std::string_view id(row.model);
        const bool infantry = id == "RIOT" || id == "ASSN" || id == "YURI" ||
            id == "YURIPR" || id == "E2" || id == "CLEG";
        TechnoTypeClass model{row.model, 100, infantry ? hex::Category::Infantry : hex::Category::Vehicle};
        TechnoClass unit{41, &player, &model, 100}, allyUnit{42, &ally, &model, 100};
        TechnoClass::Array = {&allyUnit, &unit};
        MissionHealth health;
        choose(catalog, {row.card}, row.side, factions[row.side], row.sub);
        health.apply();
        CHECK(UnitHealth::read(&unit).maximum == row.maximum && !allyUnit.redraws);
        CHECK(health.load(health.save()));
        unit.controlled = true;
        health.revokeIfLost(&unit);
        CHECK(UnitHealth::pools.empty());
    }
    std::puts("PASS mission health: additional Allied, Soviet and Epsilon models");
}
}

int main() {
    std::ifstream file("config/HEXCore.ini");
    const auto catalog = hex::Catalog::parse(file);
    TechnoTypeClass e1{"E1", 135, hex::Category::Infantry};
    TechnoTypeClass fv{"FV", 275, hex::Category::Vehicle};
    TechnoTypeClass aero{"AERO", 355, hex::Category::Vehicle};
    TechnoTypeClass hq{"CAWA2A", 2000, hex::Category::Building};
    TechnoClass infantry{7, &player, &e1, 73}, vehicle{4, &player, &fv, 275};
    TechnoClass ai{8, &ally, &fv, 275}, building{9, &player, &hq, 1800};
    TechnoClass offMap{10, &player, &fv, 275}, reinforcement{11, &player, &aero, 355};
    offMap.IsOnMap = false;
    offMap.InLimbo = true;
    TechnoClass::Array = {&vehicle, &building, &ai, &infantry, &offMap, nullptr};
    MissionHealth health;
    choose(catalog, {});
    health.apply();
    CHECK(UnitHealth::pools.empty() && !health.save().empty());
    choose(catalog, {"HX_A_IFV_01"});
    health.apply();
    CHECK(UnitHealth::pools.size() == 1 && UnitHealth::read(&vehicle).maximum == 335);
    CHECK(!ai.redraws && !building.redraws && !offMap.redraws && !infantry.redraws);
    choose(catalog, {"HX_A_IFV_01", "HX_U_UNI_08", "HX_U_UNI_06"});
    health.apply();
    CHECK(UnitHealth::read(&vehicle).maximum == 363 && vehicle.Health == 275);
    CHECK(UnitHealth::read(&infantry).maximum == 148 && infantry.Health == 73);
    TechnoClass::Array.push_back(&reinforcement);
    health.apply();
    CHECK(UnitHealth::read(&reinforcement).maximum == 390 && UnitHealth::pools.size() == 3);
    CHECK(!ai.redraws && !building.redraws && !offMap.redraws);
    std::puts("PASS mission health: real card grants, categories, reinforcement, AI and off-map isolation");

    UnitHealth::heal(&vehicle, 181);
    infantry.InLimbo = true;
    infantry.IsOnMap = false;
    infantry.Transporter = &vehicle;
    health.apply();
    const auto match = gDriver->current().matchConfig();
    const hex::campaign::Snapshot saved{1440, true, gDriver->current().save(), health.save(), "MOR0", "queue", "allies", "epsilon", "forces"};
    CHECK(!saved.health.empty());
    const auto bytes = saved.encode();
    gDriver.reset();
    hex::campaign::Snapshot decoded;
    CHECK(decoded.decode(bytes));
    hex::CardSession restored(catalog, match);
    CHECK(restored.restore(decoded.core));
    gDriver = std::make_unique<hex::FrameDriver>(std::move(restored));
    const auto& data = decoded.health;
    const auto redraws = vehicle.redraws;
    std::reverse(TechnoClass::Array.begin(), TechnoClass::Array.end());
    MissionHealth loaded;
    // Native addresses and iteration order may change, object IDs must not.
    TechnoClass recreated = vehicle;
    TechnoClass::Array.back() = &recreated;
    infantry.Transporter = &recreated;
    CHECK(loaded.load(data));
    recreated.UniqueID = 33;
    CHECK(!loaded.load(data));
    TechnoClass::Array.back() = &vehicle;
    infantry.Transporter = &vehicle;
    auto missingPool = UnitHealth::pools.extract(4);
    CHECK(!loaded.load(data));
    UnitHealth::pools.insert(std::move(missingPool));
    for (int i = 0; i < 3; ++i) {
        CHECK(loaded.load(data));
        loaded.apply();
        CHECK(loaded.save() == data && UnitHealth::read(&vehicle).current == 181);
    }
    CHECK(vehicle.redraws == redraws);
    CHECK(!loaded.load("") && !loaded.load(data.substr(1)) && !loaded.load(data + "x"));
    vehicle.Health--;
    CHECK(!loaded.load(data) && loaded.save().empty());
    vehicle.Health++;
    infantry.Transporter = &ai;
    CHECK(!loaded.load(data));
    infantry.Transporter = &vehicle;
    aero.ID = "AERO2";
    CHECK(!loaded.load(data));
    aero.ID = "AERO";
    CHECK(loaded.save() == data);
    std::puts("PASS mission health: ordered identity, wounded projection, passengers, repeat/rejected loads");

    vehicle.Owner = &ally;
    loaded.revokeIfLost(&vehicle);
    CHECK(!UnitHealth::find(4) && vehicle.Health == 137);
    loaded.apply();
    CHECK(!UnitHealth::find(7) && infantry.Health == 73);
    vehicle.Owner = &player;
    loaded.apply();
    CHECK(loaded.save() == data);
    for (int i = 0; i < 10; ++i) {
        infantry.controlled = true;
        loaded.revokeIfLost(&infantry);
        CHECK(!UnitHealth::find(7) && infantry.Health == 73);
        infantry.controlled = false;
        loaded.apply();
        CHECK(loaded.save() == data);
    }
    CHECK(UnitHealth::change(&reinforcement, 20));
    reinforcement.Owner = &ally;
    loaded.apply();
    CHECK(UnitHealth::read(&reinforcement).maximum == 375);
    reinforcement.Owner = &player;
    loaded.apply();
    CHECK(UnitHealth::read(&reinforcement).maximum == 410);
    reinforcement.IsAlive = false;
    reinforcement.Health = 0;
    UnitHealth::pools.erase(11);
    loaded.apply();
    CHECK(!UnitHealth::find(11) && !loaded.save().empty());
    std::puts("PASS mission health: transfer, control, reversible bonuses, independent effects, death");
    missionOverrides(catalog);
    factionModels(catalog);
}
