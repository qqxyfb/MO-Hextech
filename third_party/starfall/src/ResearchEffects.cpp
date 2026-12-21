#include "hex/starfall/HexRuntime.h"
#include "ResearchInternal.h"
#include "../modules/ActSp/PlacementRotations.h"
#include "RegisteredTypes.h"
#include "ConfigText.h"
#include <Unsorted.h>
#include <HouseClass.h>
#include <MapClass.h>
#include <RulesClass.h>
#include <BuildingTypeClass.h>
#include <InfantryTypeClass.h>
#include <AircraftTypeClass.h>
#include <UnitTypeClass.h>
#include <FactoryClass.h>
#include <TechnoClass.h>
#include <SuperClass.h>
#include <SidebarClass.h>
#include <cmath>

using std::string;
using std::vector;
using namespace ConfigText;
using namespace Research::Detail;

namespace Research::Detail {
// Purchased project IDs are already synchronized and saved per house. Resolve
// their grants once per house, including technologies inside combined projects.
std::map<int,std::set<TechnoTypeClass*>> productionLicenses;
struct ProductionReplacements {
    std::map<TechnoTypeClass*,TechnoTypeClass*> from,to;
};
std::map<int,ProductionReplacements> productionReplacements;
std::set<TechnoTypeClass*> replacementTargets;
bool replacementTargetsReady=false;
bool requiresReplacement(TechnoTypeClass* type) {
    if(!replacementTargetsReady) {
        replacementTargetsReady=true;
        auto collect=[](const auto& effect) {
            if(effect.effect==Research::Effect::ReplaceProduction)
                if(auto to=TechnoTypeClass::Find(effect.to.c_str())) replacementTargets.insert(to);
        };
        for(const auto& bond:Research::bonds) for(const auto& tier:bond.tiers) for(const auto& e:tier.effects)
            if(e.effect==Research::Effect::ReplaceProduction) {
                auto to=TechnoTypeClass::Find(e.to.c_str());
                if(to && to->TechLevel<0) replacementTargets.insert(to);
            }
        for(const auto& option:Research::options) {
            if(option.effectList) {for(const auto& effect:option.effects) collect(effect);}
            else collect(option);
            for(const auto& stage:option.stages) for(const auto& effect:stage.effects)
                if(effect.effect==Research::Effect::ReplaceProduction) {
                    auto to=TechnoTypeClass::Find(effect.to.c_str());
                    if(to && to->TechLevel<0) replacementTargets.insert(to);
                }
        }
    }
    return replacementTargets.contains(type);
}
const ProductionReplacements& replacements(const HouseClass* house) {
    static const ProductionReplacements empty;
    if(!house) return empty;
    auto owned=Research::unlocked.find(house->ArrayIndex);
    if(owned==Research::unlocked.end() || owned->second.empty()) return empty;
    auto [entry,fresh]=productionReplacements.try_emplace(house->ArrayIndex);
    if(fresh) {
        std::set<std::pair<string,string>> activeUpgrades;
        std::map<TechnoTypeClass*,vector<TechnoTypeClass*>> variants;
        auto collect=[&](const auto& effect) {
            if(effect.effect!=Research::Effect::ReplaceProduction) return;
            if(ProductionRef::current(effect.from)) {
                activeUpgrades.emplace(ProductionRef::root(effect.from),effect.to);return;
            }
            auto from=TechnoTypeClass::Find(effect.from.c_str()),to=TechnoTypeClass::Find(effect.to.c_str());
            if(from && to) variants[from]={to};
        };
        for(const auto& option:Research::options) if(owned->second.contains(option.id)) {
            Research::forActiveEffects(house->ArrayIndex,option,collect);
        }
        Research::forBondEffects(house->ArrayIndex,collect);
        auto order=productionOrder.find(house->ArrayIndex);
        if(order!=productionOrder.end()) for(const auto& step:order->second) if(activeUpgrades.contains(step)) {
            auto root=TechnoTypeClass::Find(step.first.c_str()),to=TechnoTypeClass::Find(step.second.c_str());
            if(root && to) variants[root].push_back(to);
        }
        for(const auto& [root,models]:variants) {
            auto last=models.back();
            entry->second.from[root]=last;
            for(auto model:models) if(model!=last) entry->second.from[model]=last;
            entry->second.to[last]=root;
        }
    }
    return entry->second;
}
TechnoTypeClass* productionType(const HouseClass* house,TechnoTypeClass* root) {
    if(!house || !root) return nullptr;
    const auto& active=replacements(house).from;
    auto it=active.find(root);
    return it==active.end()?root:it->second;
}
bool hasReplacement(const HouseClass* owner,const EffectSpec& spec) {
    const auto& mappings=replacements(owner).from;
    auto it=mappings.find(TechnoTypeClass::Find(ProductionRef::root(spec.from).c_str()));
    return it!=mappings.end() && it->second==TechnoTypeClass::Find(spec.to.c_str());
}
// A project can offer a follow-up before its own unlock/replacement is committed.
struct SidebarQuery {
    inline static const SidebarQuery* active=nullptr;
    const SidebarQuery* previous=active;
    const HouseClass* owner;
    int source;
    SidebarQuery(const HouseClass* house,int index):owner(house),source(index) {active=this;}
    ~SidebarQuery() {active=previous;}
};
bool projectedLicense(int player,TechnoTypeClass* type,int source) {
    const auto& grant=options[source];
    const auto id=lower(type->ID);
    bool granted=false;
    auto collect=[&](const auto& e) {
        if(e.effect==Effect::Technology && includes(e.technologies,id)) granted=true;
    };
    forBaseEffects(grant,collect);
    for(const auto& active:options)
        if(owns(player,active.id) && !includes(grant.replaces,active.id)) forActiveEffects(player,active,collect);
    forBondEffects(player,collect,source);
    auto affected=memberBonds.find(grant.id);
    if(affected!=memberBonds.end()) for(int index:affected->second) {
        const auto& bond=bonds[index];
        const int count=bondCount(player,bond,source);
        for(const auto& tier:bond.tiers) if(count>=tier.required)
            for(const auto& e:tier.effects) collect(e);
    }
    return granted;
}
bool hasProductionLicense(const HouseClass* house,TechnoTypeClass* type) {
    if(!house || !type) return false;
    const int player=house->ArrayIndex;
    if(directProductionLicenses.contains(player) && hasDirectProductionLicense(player,lower(type->ID))) return true;
    if(auto query=SidebarQuery::active;query && query->owner==house && query->source>=0)
        return projectedLicense(player,type,query->source);
    auto owned=Research::unlocked.find(player);
    if(owned==Research::unlocked.end() || owned->second.empty()) return false;
    auto [entry,fresh]=productionLicenses.try_emplace(player);
    if(fresh) {
        auto collect=[&](const auto& effect) {
            if(effect.effect==Research::Effect::Technology)
                for(const auto& id:effect.technologies)
                    if(auto* item=TechnoTypeClass::Find(id.c_str())) entry->second.insert(item);
        };
        for(const auto& option:Research::options) if(owned->second.contains(option.id)) {
            Research::forActiveEffects(house->ArrayIndex,option,collect);
        }
        Research::forBondEffects(house->ArrayIndex,collect);
    }
    return entry->second.contains(type);
}
bool grantProductionLicense(int house,TechnoTypeClass* type) {
    auto owner=HouseClass::Array.GetItemOrDefault(house);
    if(!Runtime::eligibleHouse(owner) || !type ||
       !directProductionLicenses[house].insert(lower(type->ID)).second) return false;
    installProductionCheck();
    Research::clearOfferCache();
    owner->RecheckTechTree=true;
    return true;
}
bool useLicensedProduction(const HouseClass* house,TechnoTypeClass* type) {
    const bool card=HexRuntime::licensed(house,type);
    if(card && (!strcmp(type->ID,"PANTHER") || !strcmp(type->ID,"AHVYBOT"))) return true; // cardLicense already requires a live GAWEAP
    return (card || hasProductionLicense(house,type)) && type->FindFactory(true,false,false,house);
}
bool sidebarTech(int player,const std::string& id,int source) {
    auto house=HouseClass::Array.GetItemOrDefault(player);
    if(!house || !house->Type || house->Defeated) return false;
    auto type=productionType(house,TechnoTypeClass::Find(id.c_str()));
    if(!type || !type->FindFactory(true,false,false,house)) return false;
    // Ask the synchronized production checker, never the local player's UI.
    SidebarQuery query(house,source);
    return house->CanBuild(type,false,false)!=CanBuildResult::Unbuildable;
}
// Ares replaces the entire CanBuild routine. Forward to the installed checker
// with its build-limit-only argument so its factory and limit checks still run.
using ProductionCheck=CanBuildResult(__thiscall*)(const HouseClass*,TechnoTypeClass*,bool,bool);
ProductionCheck previousProductionCheck=nullptr;
int adjustedBuildLimit(const HouseClass* house,TechnoTypeClass* type,int base);
// CanBuild is synchronous. Preserve the original rule even when another house's
// eligibility is queried recursively for the same product.
struct ScopedLimit {
    inline static ScopedLimit* active=nullptr;
    TechnoTypeClass* type;
    int saved,base;
    ScopedLimit* previous;
    static int original(TechnoTypeClass* type) {
        for(auto p=active;p;p=p->previous) if(p->type==type) return p->base;
        return type->BuildLimit;
    }
    ScopedLimit(TechnoTypeClass* type,int adjusted):type(type),saved(type->BuildLimit),base(original(type)),previous(active) {
        active=this;type->BuildLimit=adjusted;
    }
    ~ScopedLimit() {type->BuildLimit=saved;active=previous;}
};
// When a variant also has a purchase cameo, it must respect its ancestors' quotas.
bool parentLimitReached(const HouseClass* house,TechnoTypeClass* type,bool allowQueued) {
    for(auto ancestor:PlacementRotations::parentsOf(type)) {
        auto limit=adjustedBuildLimit(house,const_cast<TechnoTypeClass*>(ancestor),ScopedLimit::original(const_cast<TechnoTypeClass*>(ancestor)));
        if(limit==INT_MAX) continue;
        auto reached=[&](auto t) {
            return limit<0?house->CountOwnedEver(t)>=-static_cast<long long>(limit):house->CountOwnedNow(t)>=limit;
        };
        bool blocked=false;
        switch(ancestor->WhatAmI()) {
        case AbstractType::BuildingType:blocked=reached(static_cast<const BuildingTypeClass*>(ancestor));break;
        case AbstractType::UnitType:blocked=reached(static_cast<const UnitTypeClass*>(ancestor));break;
        case AbstractType::InfantryType:blocked=reached(static_cast<const InfantryTypeClass*>(ancestor));break;
        case AbstractType::AircraftType:blocked=reached(static_cast<const AircraftTypeClass*>(ancestor));break;
        }
        if(blocked && !(allowQueued && house->GetFactoryProducing(type))) return true;
    }
    return false;
}
CanBuildResult applyParentLimit(CanBuildResult eligibility,const HouseClass* house,TechnoTypeClass* type,bool queued) {
    // The sidebar lists temporarily blocked types. A shared quota can only
    // grey a product that already passed its own production requirements.
    if(eligibility==CanBuildResult::Buildable && parentLimitReached(house,type,queued))
        return CanBuildResult::TemporarilyUnbuildable;
    return eligibility;
}
CanBuildResult checkWithLimit(const HouseClass* house,TechnoTypeClass* type,bool only,bool queued) {
    int adjusted=adjustedBuildLimit(house,type,ScopedLimit::original(type));
    CanBuildResult result;
    if(adjusted==type->BuildLimit) result=previousProductionCheck(house,type,only,queued);
    else {
        ScopedLimit scope(type,adjusted);
        result=previousProductionCheck(house,type,only,queued);
    }
    return applyParentLimit(result,house,type,queued);
}
CanBuildResult __fastcall checkLicensedProduction(const HouseClass* house,void*,TechnoTypeClass* type,bool limitsOnly,bool queued) {
    if(const int reverse=HexRuntime::reverseLicense(house,type,queued))
        return reverse>0?CanBuildResult::Buildable:CanBuildResult::TemporarilyUnbuildable;
    if(type && (!strcmp(type->ID,"PANTHER") || !strcmp(type->ID,"AHVYBOT")) && HexRuntime::licensed(house,type))
        return CanBuildResult::Buildable;
    PlacementRotations::CountScope counts(house);
    const auto& replace=replacements(house);
    if(replace.from.contains(type)) return CanBuildResult::Unbuildable;
    if(auto it=replace.to.find(type);it!=replace.to.end()) {
        // Check the original's country, prerequisites and factory eligibility,
        // then the replacement's own limits. Never mutate shared type rules.
        auto result=checkWithLimit(house,it->second,useLicensedProduction(house,it->second),queued);
        if(result!=CanBuildResult::Buildable) return result;
        return checkWithLimit(house,type,true,queued);
    }
    // Native AI eligibility can bypass TechLevel=-1. Keep replacement-only
    // types hidden for every unlicensed house, including AI production.
    if((RegisteredTypes::contains(type) || requiresReplacement(type)) && !hasProductionLicense(house,type)) return CanBuildResult::Unbuildable;
    return checkWithLimit(house,type,limitsOnly || useLicensedProduction(house,type),queued);
}
// Factory queue admission and sidebar greying also call ShouldDisableCameo
// directly. Let the installed checker see the same per-house quota as CanBuild.
bool __fastcall checkResearchCameo(const HouseClass* house,void*,TechnoTypeClass* type) {
    using Check=bool(__thiscall*)(const HouseClass*,TechnoTypeClass*);
    auto check=reinterpret_cast<Check>(0x50B370);
    if(!type) return check(house,type);
    if(const int reverse=HexRuntime::reverseLicense(house,type,false)) return reverse<0;
    if((!strcmp(type->ID,"PANTHER") || !strcmp(type->ID,"AHVYBOT")) && HexRuntime::licensed(house,type)) return false;
    PlacementRotations::CountScope counts(house);
    if(parentLimitReached(house,type,false)) return true;
    int adjusted=adjustedBuildLimit(house,type,ScopedLimit::original(type));
    if(adjusted==type->BuildLimit) return check(house,type);
    ScopedLimit scope(type,adjusted);
    return check(house,type);
}
void installBuildLimitChecks() {
    installProductionCheck();
    for(uintptr_t site:{0x4C9CEA,0x6A5FE8,0x6A97EA,0x6AB656}) {
        auto call=reinterpret_cast<BYTE*>(site);
        int offset;
        memcpy(&offset,call+1,sizeof(offset));
        if(call[0]!=0xE8 || site+5+offset!=0x50B370) continue;
        DWORD old;
        if(!VirtualProtect(call,5,PAGE_EXECUTE_READWRITE,&old)) continue;
        offset=static_cast<int>(reinterpret_cast<uintptr_t>(&checkResearchCameo)-(site+5));
        memcpy(call+1,&offset,sizeof(offset));
        FlushInstructionCache(GetCurrentProcess(),call,5);
        VirtualProtect(call,5,old,&old);
    }
}
bool nativeProductionPrerequisite=false;
void installProductionCheck() {
    if(previousProductionCheck) return;
    auto entry=reinterpret_cast<BYTE*>(0x4F7870);
    if(entry[0]!=0xE9) return; // The original game takes the native hook below.
    DWORD old;
    if(!VirtualProtect(entry,5,PAGE_EXECUTE_READWRITE,&old)) {
        OutputDebugStringA("Starfall: cannot chain production availability check\n");return;
    }
    int displacement;
    memcpy(&displacement,entry+1,sizeof(displacement));
    auto next=reinterpret_cast<uintptr_t>(entry+5);
    previousProductionCheck=reinterpret_cast<ProductionCheck>(next+displacement);
    displacement=static_cast<int>(reinterpret_cast<uintptr_t>(&checkLicensedProduction)-next);
    memcpy(entry+1,&displacement,sizeof(displacement));
    FlushInstructionCache(GetCurrentProcess(),entry,5);
    VirtualProtect(entry,5,old,&old);
}
} // namespace
// HouseClass::UpdateTechTree, before the native sidebar scans the factories.
DEFINE_HOOK(0x50AF10,SF_ResearchTechTreeChanged,5) {
    if(hasSidebarConditions) techTreeChanged(R->ECX<HouseClass*>()->ArrayIndex);
    return 0;
}
// Vanilla has loaded buildLimitOnly into AL before pushing EDI.
DEFINE_HOOK(0x4F787C,SF_NativeProductionLicense,7) {
    auto house=R->EBP<HouseClass*>();auto type=R->Stack<TechnoTypeClass*>(0x4C);
    if(const int reverse=HexRuntime::reverseLicense(house,type,R->Stack<bool>(0x54)))
        return reverse>0?0x4F7BE3:0x4F833C;
    if((!strcmp(type->ID,"PANTHER") || !strcmp(type->ID,"AHVYBOT")) && HexRuntime::licensed(house,type)) return 0x4F7BE3;
    int adjusted=adjustedBuildLimit(house,type,ScopedLimit::original(type));
    const bool checkVariant=(!ScopedLimit::active || ScopedLimit::active->type!=type) &&
        !PlacementRotations::parentsOf(type).empty();
    if(adjusted!=type->BuildLimit || PlacementRotations::CountScope::needed(house) || checkVariant) {
        PlacementRotations::CountScope counts(house);
        ScopedLimit scope(type,adjusted);
        bool queued=R->Stack<bool>(0x54);
        auto result=applyParentLimit(house->CanBuild(type,R->AL()!=0,queued),house,type,queued);
        if(result==CanBuildResult::Buildable) return 0x4F7BE3;
        return result==CanBuildResult::TemporarilyUnbuildable?0x4F833C:0x4F80BE;
    }
    if(!nativeProductionPrerequisite) {
        const auto& replace=replacements(house);
        // EDI has not been pushed yet: enter each epilogue after its pop edi.
        if(replace.from.contains(type)) return 0x4F80BE;
        if(auto it=replace.to.find(type);it!=replace.to.end()) {
            nativeProductionPrerequisite=true;
            auto result=house->CanBuild(it->second,useLicensedProduction(house,it->second),R->Stack<bool>(0x54));
            nativeProductionPrerequisite=false;
            if(result==CanBuildResult::Unbuildable) return 0x4F80BE;
            if(result==CanBuildResult::TemporarilyUnbuildable) return 0x4F833C;
            R->AL(1);
        } else if((RegisteredTypes::contains(type) || requiresReplacement(type)) && !hasProductionLicense(house,type)) return 0x4F80BE;
    }
    if(!R->AL() && useLicensedProduction(house,type)) R->AL(1);
    return 0;
}
namespace Research::Detail {
bool matchesConversion(TechnoClass* unit,HouseClass* h,TechnoTypeClass* from,TechnoTypeClass* to) {
    return unit && unit->Owner==h && (unit->IsAlive && unit->Health>0) && unit->GetTechnoType()==from && Runtime::canTransformUnit(unit,to);
}
bool validateEffect(const Research::EffectSpec& o,const EffectWarning& warn) {
    using Research::Effect;
    auto fail=[&](const char* key,const char* reason) {if(warn) warn(key,reason);return false;};
    switch(o.effect) {
        case Effect::Passive: {
            bool valid=true;
            if(o.passives.empty()) valid=fail("Passive","至少填写一个已注册的被动 ID");
            for(const auto& id:o.passives) if(!Runtime::hasPassive(id)) {
                valid=false;
                if(warn) warn("Passive","被动 ["+id+"] 未注册或已停用");
            }
            if(o.types.empty()) return fail("TargetTypes","至少填写一个受益类型或类别");
            for(const auto& type:o.types) if(type.starts_with('@') && !Research::isTargetCategory(type))
                return fail("TargetTypes","未知的受益类别");
            return valid;
        }
        case Effect::ExecuteActions:
            if(o.maxTargets<0) return fail("MaxTargets","须填写非负整数，0 表示不限");
            if(o.actions.empty()) return fail("Actions","须填写有效的一次性动作节列表");
            if(o.types.empty()) return fail("TargetTypes","须填写己方目标类型或类别");
            for(const auto& id:o.types) if(id!="*" && !Research::isTargetCategory(id) && !TechnoTypeClass::Find(id.c_str()))
                return fail("TargetTypes","未注册的科研动作目标类型");
            return true;
        case Effect::BuildLimit:
            if(!o.limitDelta) return fail("BuildLimitModifier","须填写非零有符号整数");
            if(o.types.empty()) return fail("TargetTypes","须填写生产类型 ID");
            for(const auto& id:o.types) if(!TechnoTypeClass::Find(id.c_str()))
                return fail("TargetTypes","未注册的生产类型");
            return true;
        case Effect::TypeCost: {
            bool valid=true;
            if(!o.cost.delta) valid=fail("CostModifier","价格修正须为非零整数或百分比");
            if(o.types.empty()) return fail("TargetTypes","须填写有效的生产类型 ID");
            for(const auto& id:o.types) if(!TechnoTypeClass::Find(id.c_str())) {
                if(warn) warn("TargetTypes","未注册的生产类型 ["+id+"]");
                return false;
            }
            return valid;
        }
        case Effect::CategoryCost: {
            bool valid=true;
            if(!o.cost.delta || !o.cost.percent) valid=fail("CostModifier","类别价格修正须为非零百分比");
            if(o.cost.category==Research::CostCategory::Invalid) valid=fail("Category","未知的生产类别");
            return valid;
        }
        case Effect::Credits: return o.credits>0 || fail("Credits","须填写正整数资金");
        case Effect::SuperWeapon: return (!o.superWeapon.empty() && SuperWeaponTypeClass::Find(o.superWeapon.c_str())) ||
            fail("SuperWeapon","须填写已注册的超级武器 ID");
        case Effect::FreeResearch:
            if(o.reward.count!=1) return fail("Reward.Count","一次发放一份免费科研");
            [[fallthrough]];
        case Effect::RandomResearch:
            if(o.reward.count<1 || o.reward.count>256) return fail("Reward.Count","须填写 1 到 256 的整数");
            return !o.reward.rarity || (*o.reward.rarity>=Rarity::Common && *o.reward.rarity<Rarity::Invalid) ||
                fail("Reward.Rarity","应为 Any、Common、Rare、Epic 或 Insane");
        case Effect::Technology: {
            if(o.technologies.empty()) return fail("Technology","至少填写一个单位或建筑类型 ID");
            bool valid=true;
            for(const auto& id:o.technologies) if(!TechnoTypeClass::Find(id.c_str())) {
                valid=false;
                if(warn) warn("Technology","未注册的单位或建筑类型 ["+id+"]");
            }
            return valid;
        }
        case Effect::ReplaceProduction: {
            auto from=TechnoTypeClass::Find(ProductionRef::root(o.from).c_str()),to=TechnoTypeClass::Find(o.to.c_str());
            if(!from) return fail("FromType","须填写已注册的生产类型 ID");
            if(!to || to==from || to->WhatAmI()!=from->WhatAmI())
                return fail("ToType","须填写不同且同类别的生产类型 ID");
            if(from->WhatAmI()==AbstractType::BuildingType &&
               static_cast<BuildingTypeClass*>(from)->BuildCat!=static_cast<BuildingTypeClass*>(to)->BuildCat)
                return fail("ToType","替换建筑须使用相同的建造类别");
            return true;
        }
        case Effect::ConvertInfantry:
        case Effect::ConvertBuilding:
        case Effect::ConvertVehicle: {
            auto from=TechnoTypeClass::Find(o.from.c_str()),to=TechnoTypeClass::Find(o.to.c_str());
            auto kind=o.effect==Effect::ConvertInfantry?AbstractType::InfantryType:
                o.effect==Effect::ConvertBuilding?AbstractType::BuildingType:AbstractType::UnitType;
            bool valid=true;
            if(!from || from->WhatAmI()!=kind) valid=fail("FromType","原类型不存在或类别不符");
            if(!to || to->WhatAmI()!=kind) valid=fail("ToType","目标类型不存在或类别不符");
            if(!valid) return false;
            if(from==to) return fail("ToType","两个类型相同");
            if(!Runtime::conversionSupportsTypes(from,to))
                return fail("ToType","当前转换接口不支持这组类型");
            return true;
        }
        default: return fail("Effect","未知或缺少科研效果");
    }
}
SuperClass* availableSuperWeapon(HouseClass* house,const string& id) {
    auto type=SuperWeaponTypeClass::Find(id.c_str());
    auto super=type?house->Supers.GetItemOrDefault(type->ArrayIndex):nullptr;
    return super && !super->IsPresent?super:nullptr;
}
bool researchEffectCanApply(HouseClass* h,const Research::EffectSpec& o,int source) {
    using Research::Effect;
    if(o.effect==Effect::BuildLimit) return true;
    if(o.effect==Effect::ExecuteActions) return Runtime::hasActionTargets(h,o.types);
    if(o.effect==Effect::SuperWeapon) return availableSuperWeapon(h,o.superWeapon)!=nullptr;
    if(o.effect==Effect::FreeResearch) return Research::canOfferFree(h->ArrayIndex,h->Type->ID,o.reward.projects,o.reward.rarity,source);
    if(o.effect==Effect::RandomResearch) return Research::canGrantRandom(h->ArrayIndex,source,h->Type->ID,o.reward.rarity);
    if(o.effect==Effect::Passive || o.effect==Effect::TypeCost || o.effect==Effect::CategoryCost) return true;
    if(source>=0 && Research::options[source].repeatable && Research::owns(h->ArrayIndex,Research::options[source].id) &&
        (o.effect==Effect::Technology || o.effect==Effect::ReplaceProduction)) return true;
    if(o.effect==Effect::Technology) {
        if(source<0 || options[source].replaces.empty())
            return std::any_of(o.technologies.begin(),o.technologies.end(),[&](const auto& id) {
                auto type=TechnoTypeClass::Find(id.c_str());
                return type && !hasProductionLicense(h,type);
            });
        // Only licenses that survive replacement can make the whole list redundant.
        std::set<string> remaining(o.technologies.begin(),o.technologies.end());
        auto removeOwned=[&](const auto& active) {
            if(active.effect==Effect::Technology)
                for(const auto& id:active.technologies) remaining.erase(id);
        };
        for(const auto& project:options)
            if(owns(h->ArrayIndex,project.id) && !includes(options[source].replaces,project.id))
                forActiveEffects(h->ArrayIndex,project,removeOwned);
        forBondEffects(h->ArrayIndex,removeOwned,source);
        return !remaining.empty();
    }
    if(o.effect==Effect::ReplaceProduction) {
        auto root=ProductionRef::root(o.from);
        bool follow=ProductionRef::current(o.from);
        auto conflicts=[&](const auto& active) {
            if(active.effect!=o.effect) return false;
            auto activeRoot=ProductionRef::root(active.from);
            return (!follow && activeRoot==root) || activeRoot==o.to || active.to==root || active.to==o.to;
        };
        for(const auto& project:Research::options) {
            if(!Research::owns(h->ArrayIndex,project.id) || (source>=0 && includes(Research::options[source].replaces,project.id))) continue;
            bool conflict=false;
            Research::forActiveEffects(h->ArrayIndex,project,[&](const auto& effect){if(conflicts(effect)) conflict=true;});
            if(conflict) return false;
        }
        bool bondConflict=false;
        Research::forBondEffects(h->ArrayIndex,[&](const auto& effect){if(conflicts(effect)) bondConflict=true;},source);
        return !bondConflict;
    }
    if(o.effect==Effect::ConvertInfantry || o.effect==Effect::ConvertVehicle || o.effect==Effect::ConvertBuilding) {
        auto from=TechnoTypeClass::Find(o.from.c_str()),to=TechnoTypeClass::Find(o.to.c_str());
        for(auto unit:TechnoClass::Array) if(matchesConversion(unit,h,from,to)) return true;
        return false;
    }
    return o.effect==Effect::Credits;
}
static bool applyEffect(HouseClass* h,const Research::EffectSpec& o,int source,bool committed) {
    using Research::Effect;
    const bool license=o.effect==Effect::Technology || o.effect==Effect::ReplaceProduction;
    if(committed && license) {
        // Ownership now exposes the new license. Its original conflicts were
        // checked before committing the purchase.
        if(o.effect==Effect::ReplaceProduction || Research::acquisitionCount(h->ArrayIndex,Research::options[source].id)>1) return true;
    } else {
        if(!researchEffectCanApply(h,o,source)) return false;
        if(source>=0 && license && Research::owns(h->ArrayIndex,Research::options[source].id)) return true;
    }
    if(o.effect==Effect::RandomResearch || o.effect==Effect::FreeResearch) return true; // Dispatched after ownership commits.
    if(o.effect==Effect::Passive || o.effect==Effect::TypeCost || o.effect==Effect::CategoryCost) return true;
    if(o.effect==Effect::BuildLimit) {h->RecheckTechTree=true;return true;}
    if(o.effect==Effect::ExecuteActions) return Runtime::executeResearchActions(h->ArrayIndex,o.types,o.actions,o.maxTargets);
    if(o.effect==Effect::Credits) {h->GiveMoney(o.credits);return true;}
    if(o.effect==Effect::SuperWeapon) {
        auto super=availableSuperWeapon(h,o.superWeapon);
        if(!super || !super->Grant(true,false,false)) return false;
        super->RechargeTimer.TimeLeft=0;
        super->SetReadiness(true);
        if(h->IsCurrentPlayer() && SidebarClass::Instance.AddCameo(AbstractType::Special,super->Type->ArrayIndex))
            SidebarClass::Instance.RepaintSidebar(1);
        return true;
    }
    if(o.effect==Effect::Technology) {
        h->RecheckTechTree=true;return true;
    }
    if(o.effect==Effect::ReplaceProduction) {
        auto root=ProductionRef::root(o.from);
        auto from=productionType(h,TechnoTypeClass::Find(root.c_str()));
        if(ProductionRef::current(o.from)) {
            auto& order=productionOrder[h->ArrayIndex];
            auto step=std::make_pair(root,o.to);
            std::erase(order,step);
            order.push_back(std::move(step));
        }
        for(auto factory:FactoryClass::Array) if(factory->Owner==h) {
            while(factory->RemoveOneFromQueue(from)) {}
            if(factory->Object && factory->Object->GetTechnoType()==from) factory->AbandonProduction();
        }
        h->RecheckTechTree=true;return true;
    }
    auto from=TechnoTypeClass::Find(o.from.c_str()),to=TechnoTypeClass::Find(o.to.c_str());
    vector<TechnoClass*> targets;
    for(auto unit:TechnoClass::Array) if(matchesConversion(unit,h,from,to)) targets.push_back(unit);
    int changed=0;
    for(auto unit:targets) if(matchesConversion(unit,h,from,to) && Runtime::transformUnit(unit,to)) ++changed;
    return changed>0;
}
bool applyResearchEffect(HouseClass* house,const EffectSpec& effect,int source) {
    return applyEffect(house,effect,source,false);
}
void executeAcquiredEffects(int house,int index) {
    auto owner=HouseClass::Array.GetItemOrDefault(house);
    const auto& project=options[index];
    if(!project.effectList) applyEffect(owner,singleEffect(project),index,true);
    else for(const auto& effect:project.effects) applyEffect(owner,effect,index,true);
}
}
namespace {
// Use map-wide yard rules and terrain. Ignore current ownership, occupants and fog.
bool hasNavalTerrain() {
    auto& map=MapClass::Instance;
    auto rules=RulesClass::Instance;
    if(!map.Cells.Items || !rules || map.ValidMapCellCount<=0) return false;
    if(navalMap.has_value()) return *navalMap;
    std::vector<CellStruct*> foundations;
    for(auto yard:rules->BuildNavalYard) if(yard && yard->TechLevel>=0 && yard->TechLevel<=rules->TechLevel) {
        auto shape=yard->GetFoundationData(false);
        if(shape && shape->X!=0x7fff) foundations.push_back(shape);
    }
    if(rules->BuildNavalYard.Count && foundations.empty()) return navalMap.emplace(false);
    auto fits=[&](CellStruct anchor,const CellStruct* offset) {
        for(;offset->X!=0x7fff;++offset) {
            auto pos=anchor+*offset;
            if(pos.X<0 || pos.Y<0 || pos.X>=512 || pos.Y>=512 || !map.IsWithinUsableArea(pos,false)) return false;
            auto cell=map.TryGetCellAt(pos);
            if(!cell || cell->LandType!=LandType::Water) return false;
        }
        return true;
    };
    for(int i=0;i<map.Cells.Capacity;++i) {
        auto cell=map.Cells[i];
        if(!cell || cell->LandType!=LandType::Water || !map.IsWithinUsableArea(cell->MapCoords,false)) continue;
        for(auto shape:foundations) if(fits(cell->MapCoords,shape)) return navalMap.emplace(true);
        if(foundations.empty()) return navalMap.emplace(true);
    }
    return navalMap.emplace(false);
}
}
bool Research::available(int option) {
    if(!isEnabled() || option<0 || option>=static_cast<int>(options.size())) return false;
    const auto& o=options[option];
    if(o.rarity==Rarity::Invalid || (o.naval && !hasNavalTerrain())) return false;
    if(o.stagesOnly) return !o.stages.empty();
    if(!o.effectList) return validateEffect(singleEffect(o));
    std::set<string> replacementTypes;
    for(const auto& effect:o.effects) if(effect.effect==Effect::ReplaceProduction) {
        if(!replacementTypes.insert(ProductionRef::root(effect.from)).second || !replacementTypes.insert(effect.to).second) return false;
    }
    return !o.effects.empty() && std::all_of(o.effects.begin(),o.effects.end(),[](const auto& effect){ return validateEffect(effect); });
}
bool Research::canApply(int house,int option) {
    if(!isEnabled() || option<0 || option>=static_cast<int>(options.size()) || house<0 || house>=HouseClass::Array.Count) return false;
    auto h=HouseClass::Array.Items[house];if(!Runtime::eligibleHouse(h)) return false;
    const auto& o=options[option];
    if(o.naval && !hasNavalTerrain()) return false;
    if(o.stagesOnly) return !o.stages.empty();
    if(!o.effectList) return researchEffectCanApply(h,singleEffect(o),option);
    // Ownership enables every permanent replacement in the project. Reject the
    // whole bundle if one would conflict instead of recording a skipped mapping.
    for(const auto& effect:o.effects) if(effect.effect==Effect::ReplaceProduction && !researchEffectCanApply(h,effect,option)) return false;
    return std::any_of(o.effects.begin(),o.effects.end(),[h,option](const auto& effect){return researchEffectCanApply(h,effect,option);});
}
bool Research::executeEffect(int house,int option) {
    if(!canApply(house,option)) return false;
    auto h=HouseClass::Array.Items[house];const auto& o=options[option];
    if(!o.replaces.empty()) h->RecheckTechTree=true;
    if(o.stagesOnly) return true;
    if(hasUnitActions(o)) {
        // Capture the old production model before ownership changes. Unit actions
        // run after commit and can immediately query the newly unlocked model.
        for(const auto& e:o.effects) if(e.effect==Effect::ReplaceProduction) applyResearchEffect(h,e,option);
        return true;
    }
    if(!o.effectList) return applyResearchEffect(h,singleEffect(o),option);
    bool applied=false;
    for(const auto& effect:o.effects) if(applyResearchEffect(h,effect,option)) applied=true;
    return applied;
}
namespace Research::Detail {
void announceReward(int house,int option) {
    if(house>=0 && house<HouseClass::Array.Count) showResearchSelection(HouseClass::Array.Items[house],option);
}
struct CostAdjustment {
    double percent=0, credits=0,limit=0;
    bool active=false;
};
using PriceKey=std::pair<int,TechnoTypeClass*>;
std::map<PriceKey,CostAdjustment> priceCache;
Research::CostCategory sidebarCategory(TechnoTypeClass* type) {
    using C=Research::CostCategory;
    switch(type->WhatAmI()) {
        case AbstractType::BuildingType:
            return static_cast<BuildingTypeClass*>(type)->BuildCat==BuildCat::Combat?C::Defense:C::Building;
        case AbstractType::InfantryType: return C::Infantry;
        case AbstractType::UnitType:
        case AbstractType::AircraftType: return C::Vehicle;
        default: return C::Invalid;
    }
}
CostAdjustment costAdjustment(const HouseClass* house,TechnoTypeClass* type) {
    const auto owned=Research::unlocked.find(house->ArrayIndex);
    if(owned==Research::unlocked.end() || owned->second.empty()) return {};
    Research::ensureReady();
    auto [it,added]=priceCache.try_emplace({house->ArrayIndex,type});
    auto& sum=it->second;
    if(!added) return sum;
    const auto id=lower(type->ID);
    auto targetsType=[&](const auto& types) {return std::any_of(types.begin(),types.end(),[&](const auto& target){return TechnoIdentity::matches(id,target);});};
    const auto category=sidebarCategory(type);
    auto collect=[&](const auto& e,int copies) {
        using Research::Effect;
        if(e.effect==Effect::BuildLimit && targetsType(e.types)) {
            sum.limit+=static_cast<double>(e.limitDelta)*copies;
            return;
        }
        const bool byType=e.effect==Effect::TypeCost && targetsType(e.types);
        const bool byCategory=e.effect==Effect::CategoryCost && e.cost.category==category && e.cost.percent;
        if(!byType && !byCategory) return;
        if(!e.cost.delta) return;
        (e.cost.percent?sum.percent:sum.credits)+=static_cast<double>(e.cost.delta)*copies;
        sum.active=true;
    };
    for(const auto& project:Research::options) if(owned->second.contains(project.id)) {
        int copies=Research::acquisitionCount(house->ArrayIndex,project.id);
        Research::forBaseEffects(project,[&](const auto& e){collect(e,copies);});
        Research::forStageEffects(house->ArrayIndex,project,[&](const auto& e){collect(e,1);});
    }
    Research::forBondEffects(house->ArrayIndex,[&](const auto& e){collect(e,1);});
    return sum;
}
int adjustedBuildLimit(const HouseClass* house,TechnoTypeClass* type,int base) {
    if(SidebarQuery::active && SidebarQuery::active->owner==house) return INT_MAX;
    base=HexRuntime::buildLimit(house,type,base);
    if(base==INT_MAX || !house || Research::unlocked.empty()) return base;
    const double delta=costAdjustment(house,type).limit;
    if(!delta) return base;
    int limit=static_cast<int>(std::clamp(std::abs(static_cast<double>(base))+delta,0.0,static_cast<double>(INT_MAX)));
    return base<0?-limit:limit;
}
}
// GetActualCost has already applied country, difficulty and factory plant modifiers.
DEFINE_HOOK(0x711F46,SF_ResearchProductionPrice,5) {
    const int price=R->EAX<int>();
    if(price<0 || Research::unlocked.empty()) return 0;
    const auto mod=costAdjustment(R->EDI<HouseClass*>(),R->ESI<TechnoTypeClass*>());
    if(mod.active) {
        double adjusted=price*(100.0+mod.percent)/100.0+mod.credits;
        R->EAX(static_cast<int>(std::round(std::clamp(adjusted,0.0,static_cast<double>(INT_MAX)))));
    }
    return 0;
}
// The vanilla cancellation code re-quotes the product. Its Value holds the
// original order price, including for orders started before buying a project.
DEFINE_HOOK(0x4CA03D,SF_ResearchProductionCancel,6) {
    auto factory=R->ESI<FactoryClass*>();
    if(!Research::unlocked.empty() && factory->Owner && factory->Object &&
       costAdjustment(factory->Owner,factory->Object->GetTechnoType()).active)
        R->EAX(factory->Object->Value);
    return 0;
}

void Research::Detail::clearEffectCaches() {
    priceCache.clear();
    productionLicenses.clear();
    productionReplacements.clear();
    replacementTargets.clear();replacementTargetsReady=false;
}
unsigned Research::Detail::matchSeed() { return static_cast<unsigned>(Game::Seed); }
