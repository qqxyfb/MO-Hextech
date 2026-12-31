#include "hex/catalog/Catalog.h"
#include "hex/catalog/EffectSpec.h"
#include "hex/integration/TrialModels.h"
#include <algorithm>
#include <functional>
#include <set>
#include <stdexcept>

namespace hex {
namespace {
std::string trim(const std::string& s) {
    auto first = s.find_first_not_of(" \t\r");
    return first == s.npos ? "" : s.substr(first, s.find_last_not_of(" \t\r") - first + 1);
}
std::vector<Id> refs(const std::string& s) {
    std::vector<Id> ids;
    if (s.empty()) return ids;
    for (size_t start = 0; start < s.size();) {
        auto sep = s.find(',', start);
        auto item = trim(s.substr(start, sep - start));
        if (item.empty()) throw std::invalid_argument("Empty reference in list");
        ids.push_back(item);
        if (sep == s.npos) break;
        start = sep + 1;
    }
    return ids;
}
int number(const std::string& key, const std::string& text) {
    if (text.empty() || text.size() > 9) throw std::invalid_argument("Invalid number for " + key);
    size_t i = text[0] == '-' ? 1 : 0;
    if (i == text.size() || text.find_first_not_of("0123456789", i) != text.npos)
        throw std::invalid_argument("Invalid number for " + key);
    return std::stoi(text);
}
const std::map<std::string, Effect> handlers{
    {"OrePrice",Effect::OrePrice}, {"Allowance",Effect::Allowance}, {"Loot",Effect::Loot},
    {"StreakTime",Effect::StreakTime}, {"ProductionTime",Effect::ProductionTime},
    {"AceProduction",Effect::AceProduction}, {"StreakCost",Effect::StreakCost},
    {"InfantryDiscount",Effect::InfantryDiscount}, {"AntiInfantryAmmo",Effect::AntiInfantryAmmo},
    {"Discount",Effect::Discount}, {"AntiArmorAmmo",Effect::AntiArmorAmmo},
    {"InfantryHealth",Effect::InfantryHealth}, {"VehicleHealth",Effect::VehicleHealth},
    {"AircraftHealth",Effect::AircraftHealth}, {"StructureHealth",Effect::StructureHealth},
    {"LogisticsEngine",Effect::LogisticsEngine}, {"DefenseTime",Effect::DefenseTime},
    {"Fortify",Effect::Fortify}, {"PowerSaving",Effect::PowerSaving},
    {"SuperweaponResearch",Effect::SuperweaponResearch}, {"RadarNetwork",Effect::RadarNetwork},
    {"Intuition",Effect::Intuition},
    {"GlobalPrice",Effect::GlobalPrice}, {"SupplyCrates",Effect::SupplyCrates},
    {"FrontlineSupply",Effect::FrontlineSupply}, {"EliteConscription",Effect::EliteConscription},
    {"MedicalProtocol",Effect::MedicalProtocol}, {"NanoRepair",Effect::NanoRepair},
    {"Blitz",Effect::Blitz}, {"Heavy",Effect::Heavy}, {"Mantis",Effect::Mantis},
    {"AirSuperiority",Effect::AirSuperiority}, {"CommandAccel",Effect::CommandAccel},
    {"SuperweaponPrep",Effect::SuperweaponPrep}, {"CaptureMCV",Effect::CaptureMCV},
    {"RapidDeploy",Effect::RapidDeploy}, {"Debt",Effect::Debt},
    {"FateReforge",Effect::FateReforge}, {"CardRefine",Effect::CardRefine},
    {"HexSupply",Effect::HexSupply}, {"CaptureImmunity",Effect::CaptureImmunity},
    {"Bonds",Effect::Bonds}, {"DoubleVein",Effect::DoubleVein},
    {"TotalMobilization",Effect::TotalMobilization}, {"SteelTorrent",Effect::SteelTorrent},
    {"DeathMarch",Effect::DeathMarch}, {"Immortal",Effect::Immortal},
    {"AirSupremacy",Effect::AirSupremacy}, {"BatchProduction",Effect::BatchProduction},
    {"WarBehemoth",Effect::WarBehemoth}, {"SuperweaponAccel",Effect::SuperweaponAccel},
    {"T4Trial",Effect::T4Trial}, {"ReverseEngineering",Effect::ReverseEngineering},
    {"Master",Effect::Master}, {"FateAscension",Effect::FateAscension},
    {"MirrorProtocol",Effect::MirrorProtocol}, {"AllIn",Effect::AllIn},
    {"ChosenOne",Effect::ChosenOne}, {"SuperweaponGrant",Effect::SuperweaponGrant},
    {"CyborgUnlock",Effect::CyborgUnlock}, {"CrushImmunity",Effect::CrushImmunity},
    {"CardCopy",Effect::CardCopy},
    {"CardStrip",Effect::CardStrip}, {"CardStripRare",Effect::CardStripRare},
    {"FateGift",Effect::FateGift}, {"Data",Effect::Data}
};
Params defaultsFor(Effect e) {
    switch (e) {
    case Effect::Allowance: return {100,0,0,0};
    case Effect::Discount: return {1500,0,0,0};
    case Effect::InfantryHealth: return {1000,0,0,0};
    case Effect::VehicleHealth: return {1000,0,0,0};
    case Effect::Intuition: return {2,0,0,0};
    case Effect::Blitz: return {2500,1000,-1000,0};
    case Effect::Heavy: return {3000,-1000,0,0};
    case Effect::Mantis: return {2000,3,0,0};
    case Effect::Debt: return {500,900,5,0};
    case Effect::Bonds: return {45000,9000,10000,0};
    case Effect::Immortal: return {5000,2500,3,0};
    default: return {0,0,0,0};
    }
}
void applyParam(Params& p, const std::string& key, int value) {
    if (key == "Value") p.v1 = value;
    else if (key == "Value2") p.v2 = value;
    else if (key == "Value3") p.v3 = value;
    else if (key == "Value4") p.v4 = value;
    else if (key == "Value5") p.v5 = value;
    else if (key == "Value6") p.v6 = value;
}
} // namespace

Catalog Catalog::parse(std::istream& ini) {
    Catalog out;
    using Fields = std::map<std::string,std::string>;
    std::map<Id,Fields> sections;
    std::string line, id;
    int lineNo = 0;
    while (std::getline(ini, line)) {
        if (++lineNo == 1 && line.compare(0,3,"\xef\xbb\xbf") == 0) line.erase(0,3);
        line = trim(line.substr(0,line.find(';')));
        if (line.empty()) continue;
        if (line.front() == '[' && line.back() == ']') {
            id = line.substr(1,line.size()-2);
            const bool globalDraft = (id == "HX.DRAFT");
            if ((!globalDraft && (id.rfind("HX_",0) != 0 ||
                 id.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != id.npos)) ||
                id.size() > 64 || !sections.emplace(id, Fields{}).second)
                throw std::invalid_argument("Invalid or duplicate section " + id);
            continue;
        }
        auto pos = line.find('=');
        if (id.empty() || pos == line.npos || trim(line.substr(pos+1)).empty() ||
            !sections.at(id).emplace(trim(line.substr(0,pos)), trim(line.substr(pos+1))).second)
            throw std::invalid_argument("Invalid field at line " + std::to_string(lineNo));
    }
    if (ini.bad() || sections.empty()) throw std::invalid_argument("Cannot read card catalog");
    std::set<Id> infiltrationModels;
    out.fingerprint_ = 2166136261u;
    auto hash = [&](const std::string& text) {
        for (unsigned char ch : text) out.fingerprint_ = (out.fingerprint_ ^ ch) * 16777619u;
        out.fingerprint_ *= 16777619u;
    };
    std::set<std::string> names;
    std::set<Effect> used;
    for (auto& entry : sections) {
        auto& f = entry.second;
        if (entry.first == "HX.DRAFT") {
            static const std::array<const char*,6> keys{"CommonWeights","RareWeights","PrismaticWeights",
                "PaidRerollBase","PaidRerollStep","PreferencePercent"};
            for (const auto& kv : f) {
                bool knownKey = false;
                for (const char* k : keys) if (kv.first == k) knownKey = true;
                if (!knownKey) throw std::invalid_argument("Unknown field " + kv.first + " in HX.DRAFT");
            }
            for (size_t i = 0; i < 3; ++i) {
                if (!f.count(keys[i])) continue;
                const auto parts = refs(f.at(keys[i]));
                if (parts.size() != 3) throw std::invalid_argument("HX.DRAFT weight must have 3 values");
                unsigned sum = 0;
                for (size_t j = 0; j < 3; ++j) {
                    const int v = number(keys[i], parts[j]);
                    if (v < 0 || v > 100) throw std::invalid_argument("HX.DRAFT weight out of range");
                    out.rarityWeights_[i][j] = unsigned(v);
                    sum += unsigned(v);
                }
                if (!sum) throw std::invalid_argument("HX.DRAFT weight sum must be positive");
            }
            // Accept archived HXF20/HXF21 catalogs, including non-default strengths.
            if (f.count("PreferencePercent")) {
                const int v = number("PreferencePercent", f.at("PreferencePercent"));
                if (v < 0 || v > 100) throw std::invalid_argument("HX.DRAFT PreferencePercent out of range");
                out.legacyPreferencePercent_ = unsigned(v);
            }
            if (f.count("PaidRerollBase")) {
                const int v = number("PaidRerollBase", f.at("PaidRerollBase"));
                if (v < 1 || v > 1000000) throw std::invalid_argument("HX.DRAFT PaidRerollBase out of range");
                out.paidRerollBase_ = v;
            }
            if (f.count("PaidRerollStep")) {
                const int v = number("PaidRerollStep", f.at("PaidRerollStep"));
                if (v < 0 || v > 1000000) throw std::invalid_argument("HX.DRAFT PaidRerollStep out of range");
                out.paidRerollStep_ = v;
            }
            continue;
        }
        Card c;
        c.id = entry.first;
        hash(c.id);
        static const std::set<std::string> known{"Name","Rarity","Pool","Effect","Weight","Early",
            "MaxStack","Deferred","RequiresBuildable","BranchOf","ExcludeGroup","Exclude","Prereq","PrereqAny","EvolveFrom","Summary",
            "Value","Value2","Value3","Value4","Value5","Value6",
            "TargetModels","ExcludeModels","TargetTags","ExcludeTags",
            "SourceModels","ExcludeSourceModels","SourceTags","ExcludeSourceTags",
            "PowerIds","PowerPriceBP","PowerCooldownBP","PowerDurationBP",
            "PowerRangeAdd","PowerCountAdd","PowerChargesAdd",
            "DamageDealtBP","DamageTakenBP","DeathRefundBP","SuppressDeathEffects","NoCorpse",
            "Replaces","UnlockModels","UnlockCards","BuildLimitAdd","ReloadBP","RangeAdd","SplashAdd",
            "MultiTargetAdd","PassengerSlotsAdd","PassengerWeaponBP","MoveFire","SimultaneousFire",
            "AuraRadius","AuraSpeedBP","AuraFirepowerBP","AuraDamageTakenBP","AuraDamageDealtBP",
            "AuraModels","ExcludeAuraModels","AuraTags","ExcludeAuraTags",
            "AuraSourceModels","ExcludeAuraSourceModels","AuraSourceTags","ExcludeAuraSourceTags","AuraEnemy",
            "CryoRadius","CryoDuration","CryoSpeedBP","CryoInfantryTakenBP",
            "OnHitStatus","OnHitStatusValueBP","OnHitStatusDuration",
            "OnHitFieldKind","OnHitFieldRadius","OnHitFieldDuration","OnHitFieldValueBP","OnHitFieldFriendly",
            "CompleteVeteran","CompleteFieldKind","CompleteFieldRadius","CompleteFieldDuration",
            "CompleteFieldValueBP","CompleteFieldFriendly","CompletePassengers",
            "ActiveSkill","ActiveCooldown","CompleteUpgrade",
            "PriceBP","BuildTimeBP","HealthBP","FirepowerBP","SpeedBP","PowerDrainBP",
            "CooldownBP","SuperCooldownBP","IncomeBP","OrePriceBP","SpeedFlat","VisionBonus",
            "VeteranUnits","RadarFull","RadarImmune"};
        for (const auto& pair : f) {
            if (!known.count(pair.first)) throw std::invalid_argument("Unknown field " + pair.first);
            hash(pair.first);
            hash(pair.second);
        }
        c.name = f["Name"];
        c.summary = f["Summary"];
        if (c.name.empty() || !names.insert(c.name).second || !handlers.count(f["Effect"]))
            throw std::invalid_argument("Missing name, duplicate name or unknown effect in " + c.id);
        c.effect = handlers.at(f["Effect"]);
        if (!used.insert(c.effect).second && !effectSpec(c.effect).multiCard)
            throw std::invalid_argument("Duplicate handler " + c.id);
        if (f["Rarity"] == "Common") c.rarity = Rarity::Common;
        else if (f["Rarity"] == "Rare") c.rarity = Rarity::Rare;
        else if (f["Rarity"] == "Prismatic") c.rarity = Rarity::Prismatic;
        else throw std::invalid_argument("Invalid rarity " + c.id);
        if (f.count("Pool")) c.pool = f.at("Pool");
        if (c.pool != "Universal" &&
            (c.pool.rfind("Faction:",0) != 0 || c.pool.size() <= 8) &&
            (c.pool.rfind("SubFaction:",0) != 0 || c.pool.size() <= 11))
            throw std::invalid_argument("Unknown pool " + c.id);
        if (f.count("Weight")) {
            auto w = f.at("Weight");
            if (w.size() > 5 || w.find_first_not_of("0123456789") != w.npos || std::stoi(w) == 0)
                throw std::invalid_argument("Invalid weight " + c.id);
            c.weight = std::stoi(w);
        }
        if (f.count("Early") && f.at("Early") != "1" && f.at("Early") != "0")
            throw std::invalid_argument("Invalid Early " + c.id);
        c.early = f["Early"] == "1";
        if (f.count("Deferred") && f.at("Deferred") != "1" && f.at("Deferred") != "0")
            throw std::invalid_argument("Invalid Deferred " + c.id);
        c.deferred = f["Deferred"] == "1";
        if (f.count("MaxStack")) {
            c.maxStack = number("MaxStack", f.at("MaxStack"));
            if (c.maxStack < 1 || c.maxStack > 9) throw std::invalid_argument("Invalid MaxStack " + c.id);
        }
        c.groups = refs(f["ExcludeGroup"]);
        if (!c.groups.empty()) c.group = c.groups.front();
        c.branch = f["BranchOf"];
        c.all = refs(f["Prereq"]);
        c.any = refs(f["PrereqAny"]);
        c.exclude = refs(f["Exclude"]);
        c.evolves = f["EvolveFrom"];
        c.base = defaultsFor(c.effect);
        for (int i = 1; i <= 6; ++i) {
            const std::string key = i == 1 ? "Value" : "Value" + std::to_string(i);
            if (f.count(key)) applyParam(c.base, key, number(key, f.at(key)));
        }
        c.target.models = refs(f["TargetModels"]);
        c.target.excludeModels = refs(f["ExcludeModels"]);
        c.target.tags = refs(f["TargetTags"]);
        c.target.excludeTags = refs(f["ExcludeTags"]);
        c.source.models = refs(f["SourceModels"]);
        c.source.excludeModels = refs(f["ExcludeSourceModels"]);
        c.source.tags = refs(f["SourceTags"]);
        c.source.excludeTags = refs(f["ExcludeSourceTags"]);
        c.powerIds = refs(f["PowerIds"]);
        if (f.count("PowerPriceBP")) c.power.priceBP = number("PowerPriceBP", f.at("PowerPriceBP"));
        if (f.count("PowerCooldownBP")) c.power.cooldownBP = number("PowerCooldownBP", f.at("PowerCooldownBP"));
        if (f.count("PowerDurationBP")) c.power.durationBP = number("PowerDurationBP", f.at("PowerDurationBP"));
        if (f.count("PowerRangeAdd")) c.power.rangeAdd = number("PowerRangeAdd", f.at("PowerRangeAdd"));
        if (f.count("PowerCountAdd")) c.power.countAdd = number("PowerCountAdd", f.at("PowerCountAdd"));
        if (f.count("PowerChargesAdd")) c.power.chargesAdd = number("PowerChargesAdd", f.at("PowerChargesAdd"));
        if (c.power.priceBP < 1 || c.power.cooldownBP < 1 || c.power.durationBP < 1)
            throw std::invalid_argument("Invalid power BP " + c.id);
        if (f.count("DamageDealtBP")) c.damageDealtBP = number("DamageDealtBP", f.at("DamageDealtBP"));
        if (f.count("DamageTakenBP")) c.damageTakenBP = number("DamageTakenBP", f.at("DamageTakenBP"));
        if (c.damageDealtBP < 1 || c.damageTakenBP < 1)
            throw std::invalid_argument("Invalid damage BP " + c.id);
        if (f.count("DeathRefundBP")) c.deathRefundBP = number("DeathRefundBP", f.at("DeathRefundBP"));
        if (c.deathRefundBP < 0 || c.deathRefundBP > 10000)
            throw std::invalid_argument("Invalid DeathRefundBP " + c.id);
        for (const auto* key : {"SuppressDeathEffects", "NoCorpse"}) {
            if (f.count(key) && f.at(key) != "0" && f.at(key) != "1")
                throw std::invalid_argument(std::string("Invalid ") + key + " " + c.id);
        }
        c.suppressDeathEffects = f["SuppressDeathEffects"] == "1";
        c.noCorpse = f["NoCorpse"] == "1";
        c.replaces = refs(f["Replaces"]);
        if (c.replaces.empty() && !c.evolves.empty()) c.replaces.push_back(c.evolves);
        c.unlockModels = refs(f["UnlockModels"]);
        c.unlockCards = refs(f["UnlockCards"]);
        if (f.count("BuildLimitAdd")) c.buildLimitAdd = number("BuildLimitAdd", f.at("BuildLimitAdd"));
        if (c.buildLimitAdd < -9 || c.buildLimitAdd > 9)
            throw std::invalid_argument("Invalid BuildLimitAdd " + c.id);
        if (f.count("ReloadBP")) c.reloadBP = number("ReloadBP", f.at("ReloadBP"));
        if (f.count("RangeAdd")) c.weaponRangeAdd = number("RangeAdd", f.at("RangeAdd"));
        if (f.count("SplashAdd")) c.splashAdd = number("SplashAdd", f.at("SplashAdd"));
        if (f.count("MultiTargetAdd")) c.multiTargetAdd = number("MultiTargetAdd", f.at("MultiTargetAdd"));
        if (f.count("PassengerSlotsAdd")) c.passengerSlotsAdd = number("PassengerSlotsAdd", f.at("PassengerSlotsAdd"));
        if (f.count("PassengerWeaponBP")) c.passengerWeaponBP = number("PassengerWeaponBP", f.at("PassengerWeaponBP"));
        if (c.reloadBP < 1 || c.passengerWeaponBP < 1)
            throw std::invalid_argument("Invalid weapon BP " + c.id);
        for (const auto* key : {"MoveFire", "SimultaneousFire"}) {
            if (f.count(key) && f.at(key) != "0" && f.at(key) != "1")
                throw std::invalid_argument(std::string("Invalid ") + key + " " + c.id);
        }
        c.moveFire = f["MoveFire"] == "1";
        c.simultaneousFire = f["SimultaneousFire"] == "1";
        c.auraTarget.models = refs(f["AuraModels"]);
        c.auraTarget.excludeModels = refs(f["ExcludeAuraModels"]);
        c.auraTarget.tags = refs(f["AuraTags"]);
        c.auraTarget.excludeTags = refs(f["ExcludeAuraTags"]);
        c.auraSource.models = refs(f["AuraSourceModels"]);
        c.auraSource.excludeModels = refs(f["ExcludeAuraSourceModels"]);
        c.auraSource.tags = refs(f["AuraSourceTags"]);
        c.auraSource.excludeTags = refs(f["ExcludeAuraSourceTags"]);
        if (f.count("AuraRadius")) c.auraRadius = number("AuraRadius", f.at("AuraRadius"));
        if (f.count("AuraSpeedBP")) c.auraSpeedBP = number("AuraSpeedBP", f.at("AuraSpeedBP"));
        if (f.count("AuraFirepowerBP")) c.auraFirepowerBP = number("AuraFirepowerBP", f.at("AuraFirepowerBP"));
        if (f.count("AuraDamageTakenBP")) c.auraDamageTakenBP = number("AuraDamageTakenBP", f.at("AuraDamageTakenBP"));
        if (f.count("AuraDamageDealtBP")) c.auraDamageDealtBP = number("AuraDamageDealtBP", f.at("AuraDamageDealtBP"));
        if (f.count("AuraEnemy") && f.at("AuraEnemy") != "0" && f.at("AuraEnemy") != "1")
            throw std::invalid_argument("Invalid AuraEnemy " + c.id);
        c.auraEnemy = f["AuraEnemy"] == "1";
        if (c.auraRadius < 0 || c.auraSpeedBP < 1 || c.auraFirepowerBP < 1 ||
            c.auraDamageTakenBP < 1 || c.auraDamageDealtBP < 1)
            throw std::invalid_argument("Invalid aura " + c.id);
        if (f.count("CryoRadius") || f.count("CryoDuration") || f.count("CryoSpeedBP") || f.count("CryoInfantryTakenBP")) {
            auto& cloud=c.cryo;
            if (c.source.models.empty() || !f.count("CryoRadius") || !f.count("CryoDuration") || !f.count("CryoSpeedBP"))
                throw std::invalid_argument("Incomplete cryo source or field " + c.id);
            cloud.radius=number("CryoRadius",f.at("CryoRadius"));
            cloud.duration=number("CryoDuration",f.at("CryoDuration"));
            cloud.speedBP=number("CryoSpeedBP",f.at("CryoSpeedBP"));
            if (f.count("CryoInfantryTakenBP")) cloud.infantryTakenBP=number("CryoInfantryTakenBP",f.at("CryoInfantryTakenBP"));
            if (cloud.radius<1 || cloud.radius>512 || cloud.duration<1 || cloud.speedBP<1 ||
                cloud.speedBP>10000 || cloud.infantryTakenBP<10000)
                throw std::invalid_argument("Invalid cryo field " + c.id);
        }
        c.onHitStatus = f["OnHitStatus"];
        if (f.count("OnHitStatusValueBP")) c.onHitStatusValueBP = number("OnHitStatusValueBP", f.at("OnHitStatusValueBP"));
        if (f.count("OnHitStatusDuration")) c.onHitStatusDuration = number("OnHitStatusDuration", f.at("OnHitStatusDuration"));
        c.onHitFieldKind = f["OnHitFieldKind"];
        if (f.count("OnHitFieldRadius")) c.onHitFieldRadius = number("OnHitFieldRadius", f.at("OnHitFieldRadius"));
        if (f.count("OnHitFieldDuration")) c.onHitFieldDuration = number("OnHitFieldDuration", f.at("OnHitFieldDuration"));
        if (f.count("OnHitFieldValueBP")) c.onHitFieldValueBP = number("OnHitFieldValueBP", f.at("OnHitFieldValueBP"));
        if (f.count("OnHitFieldFriendly") && f.at("OnHitFieldFriendly") != "0" && f.at("OnHitFieldFriendly") != "1")
            throw std::invalid_argument("Invalid OnHitFieldFriendly " + c.id);
        c.onHitFieldFriendly = f["OnHitFieldFriendly"] == "1";
        if (!c.onHitStatus.empty() &&
            (c.onHitStatusValueBP < 1 || c.onHitStatusDuration <= 0))
            throw std::invalid_argument("Invalid OnHitStatus " + c.id);
        if (!c.onHitFieldKind.empty() &&
            (c.onHitFieldValueBP < 1 || c.onHitFieldRadius <= 0 || c.onHitFieldDuration <= 0))
            throw std::invalid_argument("Invalid OnHitField " + c.id);
        if (f.count("CompleteVeteran") && f.at("CompleteVeteran") != "0" && f.at("CompleteVeteran") != "1")
            throw std::invalid_argument("Invalid CompleteVeteran " + c.id);
        c.completeVeteran = f["CompleteVeteran"] == "1";
        c.completeFieldKind = f["CompleteFieldKind"];
        if (f.count("CompleteFieldRadius")) c.completeFieldRadius = number("CompleteFieldRadius", f.at("CompleteFieldRadius"));
        if (f.count("CompleteFieldDuration")) c.completeFieldDuration = number("CompleteFieldDuration", f.at("CompleteFieldDuration"));
        if (f.count("CompleteFieldValueBP")) c.completeFieldValueBP = number("CompleteFieldValueBP", f.at("CompleteFieldValueBP"));
        if (f.count("CompleteFieldFriendly") && f.at("CompleteFieldFriendly") != "0" && f.at("CompleteFieldFriendly") != "1")
            throw std::invalid_argument("Invalid CompleteFieldFriendly " + c.id);
        c.completeFieldFriendly = f["CompleteFieldFriendly"] == "1";
        if (!c.completeFieldKind.empty() &&
            (c.completeFieldValueBP < 1 || c.completeFieldRadius <= 0 || c.completeFieldDuration <= 0))
            throw std::invalid_argument("Invalid CompleteField " + c.id);
        c.completePassengers = refs(f["CompletePassengers"]);
        c.activeSkill = f["ActiveSkill"];
        if (f.count("ActiveCooldown")) c.activeCooldown = number("ActiveCooldown", f.at("ActiveCooldown"));
        if (!c.activeSkill.empty() && c.activeCooldown <= 0)
            throw std::invalid_argument("Invalid ActiveCooldown " + c.id);
        if (c.activeSkill.empty() && c.activeCooldown != 0)
            throw std::invalid_argument("ActiveCooldown requires ActiveSkill " + c.id);
        c.completeUpgrade = f["CompleteUpgrade"];
        auto bp = [&](const char* key, int& target) {
            if (f.count(key)) target = number(key, f.at(key));
            if (target < 1) throw std::invalid_argument(std::string("Invalid ") + key + " " + c.id);
        };
        bp("PriceBP", c.priceBP); bp("BuildTimeBP", c.buildTimeBP); bp("HealthBP", c.healthBP);
        bp("FirepowerBP", c.firepowerBP); bp("SpeedBP", c.speedBP);
        if (f.count("PowerDrainBP")) {
            c.powerDrainBP = number("PowerDrainBP", f.at("PowerDrainBP"));
            if (c.powerDrainBP < 0) throw std::invalid_argument("Invalid PowerDrainBP " + c.id);
        }
        bp("CooldownBP", c.cooldownBP); bp("SuperCooldownBP", c.superCooldownBP);
        bp("IncomeBP", c.incomeBP); bp("OrePriceBP", c.orePriceBP);
        if (f.count("SpeedFlat")) c.speedFlat = number("SpeedFlat", f.at("SpeedFlat"));
        if (f.count("VisionBonus")) c.visionBonus = number("VisionBonus", f.at("VisionBonus"));
        for (const auto* key : {"VeteranUnits", "RadarFull", "RadarImmune"}) {
            if (f.count(key) && f.at(key) != "0" && f.at(key) != "1")
                throw std::invalid_argument(std::string("Invalid ") + key + " " + c.id);
        }
        c.veteranUnits = f["VeteranUnits"] == "1";
        c.radarFull = f["RadarFull"] == "1";
        c.radarImmune = f["RadarImmune"] == "1";
        if (f.count("RequiresBuildable")) {
            c.requiresBuildable = f.at("RequiresBuildable");
            static const char* pools[] = {"Faction:Allied","Faction:Soviet","Faction:Epsilon","Faction:Foehn"};
            bool valid = false;
            for (const auto& model : runtime::infiltration)
                if (model.id == c.requiresBuildable && c.pool == pools[model.side]) valid = true;
            if (!valid || !infiltrationModels.insert(c.requiresBuildable).second ||
                c.rarity != Rarity::Prismatic || c.effect != Effect::Data || c.summary.empty())
                throw std::invalid_argument("Invalid infiltration card " + c.id);
            if (c.deferred) out.previews_.push_back(c.id);
        }
        out.cards_.emplace(c.id, c);
    }
    std::set<Id> visiting, checked;
    std::function<void(const Id&)> visit = [&](const Id& key) {
        if (checked.count(key)) return;
        if (!visiting.insert(key).second) throw std::invalid_argument("Prerequisite cycle " + key);
        const auto& c = out.at(key);
        if (!c.branch.empty() && (key == c.branch || !out.all().count(c.branch)))
            throw std::invalid_argument("Bad recommendation " + key);
        if (!c.evolves.empty() && std::find(c.all.begin(), c.all.end(), c.evolves) == c.all.end())
            throw std::invalid_argument("Missing evolution prerequisite " + key);
        for (const auto& ref : c.replaces)
            if (ref == key || !out.all().count(ref)) throw std::invalid_argument("Unknown replace target " + key);
        for (const auto& ref : c.exclude)
            if (ref == key || !out.all().count(ref)) throw std::invalid_argument("Unknown exclusion " + key);
        std::set<Id> groups(c.groups.begin(), c.groups.end());
        auto conflicts = [&](const Card& other) {
            for (const auto& g : other.groups)
                if (groups.count(g)) return true;
            return std::find(c.exclude.begin(), c.exclude.end(), other.id) != c.exclude.end() ||
                   std::find(other.exclude.begin(), other.exclude.end(), c.id) != other.exclude.end();
        };
        for (const auto& ref : c.all) {
            if (!out.all().count(ref)) throw std::invalid_argument("Unknown prerequisite " + ref);
            if (conflicts(out.at(ref))) throw std::invalid_argument("Exclusive chain " + key);
            visit(ref);
        }
        for (const auto& ref : c.any) {
            if (!out.all().count(ref)) throw std::invalid_argument("Unknown alternative " + ref);
            visit(ref);
        }
        visiting.erase(key);
        checked.insert(key);
    };
    for (const auto& pair : out.all()) visit(pair.first);
    for (const auto& tierWeights : out.rarityWeights_)
        for (unsigned w : tierWeights) hash(std::to_string(w));
    hash(std::to_string(out.paidRerollBase_));
    hash(std::to_string(out.paidRerollStep_));
    // Omission and the old default must match the original catalog fingerprint.
    if (out.legacyPreferencePercent_ != DefaultLegacyPreferencePercent)
        hash("PreferencePercent=" + std::to_string(out.legacyPreferencePercent_));
    return out;
}
} // namespace hex
