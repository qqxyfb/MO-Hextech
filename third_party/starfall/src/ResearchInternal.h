#pragma once
#include "Research.h"
#include "ProductionRef.h"
#include <functional>

class TechnoClass;
class TechnoTypeClass;
class HouseClass;

// Internal research interfaces. Runtime bridges are implemented beside the passive
// registry and conversion engine; research never accesses their private containers.
namespace Research::Detail {
extern std::set<int> changedPassiveHouses;
inline std::optional<bool> navalMap;
extern std::array<std::wstring,rarityCount> rarityNameOverrides;
extern std::array<std::optional<std::array<int,3>>,rarityCount> rarityColors;
using ResearchWarning=std::function<void(const std::string&,const char*,const std::string&)>;
using EffectWarning=std::function<void(const char*,const std::string&)>;
inline EffectSpec singleEffect(const Option& o) {
    return {o.effect,o.passives,o.technologies,o.from,o.to,o.types,o.credits,o.cost,o.reward,o.superWeapon,o.limitDelta,o.actions,o.maxTargets,o.excludeSpawned};
}
inline bool hasUnitActions(const Option& o) {
    return o.effectList?std::any_of(o.effects.begin(),o.effects.end(),[](const auto& e){return e.effect==Effect::ExecuteActions;}):
        !o.stagesOnly && o.effect==Effect::ExecuteActions;
}
void executeAcquiredEffects(int house,int option);
bool validateEffect(const EffectSpec& effect,const EffectWarning& warn={});
extern bool hasSidebarConditions;
void techTreeChanged(int house);
bool sidebarTech(int house,const std::string& id,int source);
bool hasProductionLicense(const HouseClass* house,TechnoTypeClass* type);
extern std::map<int,std::set<std::string>> directProductionLicenses;
bool hasDirectProductionLicense(int house,const std::string& type);
bool grantProductionLicense(int house,TechnoTypeClass* type);
void installProductionCheck();
void installBuildLimitChecks();
void clearEffectCaches();
bool applyResearchEffect(HouseClass* h,const EffectSpec& effect,int source);
bool hasReplacement(const HouseClass* owner,const EffectSpec& spec);
TechnoTypeClass* productionType(const HouseClass* house,TechnoTypeClass* root);
using ProductionOrder=std::map<int,std::vector<std::pair<std::string,std::string>>>;
extern ProductionOrder productionOrder;
bool persistentEffect(Effect effect);
bool activateStageEffect(HouseClass* owner,const StageEffect& effect);
void checkBonds(int house,int acquired=-1);
void indexStages();
void checkStages(int house,const std::string* changedCounter=nullptr);
void recordAcquisition(int house,int option);
unsigned matchSeed();
int randomIndex(int count);
const std::vector<int>& buildingOfferRows(unsigned long id,int house,const std::vector<std::string>& configured);
void notifyFreeResearch(int house);
void showResearchSelection(HouseClass* house,int option);
void announceReward(int house,int option);

namespace Runtime {
void clearResearchActions();
bool compileResearchAction(const std::string& section);
bool hasActionTargets(HouseClass* house,const std::vector<std::string>& types);
bool executeResearchActions(int house,const std::vector<std::string>& types,const std::vector<std::string>& actions,int maxTargets);
bool hasPassive(const std::string& id);
bool eligibleHouse(HouseClass* house);
bool conversionSupportsTypes(const TechnoTypeClass* from,const TechnoTypeClass* to);
bool canTransformUnit(TechnoClass* unit,TechnoTypeClass* to);
bool transformUnit(TechnoClass* unit,TechnoTypeClass* to);
}
}
