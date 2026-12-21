#include "TerrainSupply.h"
#include "Logistics.h"
#include "../../src/ConfigText.h"
#include "../../src/PassiveRules.h"
#include "../../src/SpawnSite.h"
#include <UnitClass.h>
#include <TacticalClass.h>
#include <Unsorted.h>

namespace Logistics::TerrainSupply {
namespace {
struct Rule {
    std::map<std::string,int> initial;
    int framesPerItem=0;
    TerrainTypeClass* replacement=nullptr;
};
std::map<TerrainTypeClass*,Rule> rules;
}
void reset() {rules.clear();}
void readRules(const std::map<std::string,std::string>& items) {
    reset();
    if(items.empty()) return;
    for(auto type:TerrainTypeClass::Array) {
        auto supply=ConfigText::split(PassiveRules::read(type->ID,"Logistics.Supply"));
        if(supply.empty()) continue;
        Rule rule;
        for(auto& key:supply) {
            auto found=items.find(key);
            if(found==items.end()) {
                ConfigText::configLog(std::string("[")+type->ID+"] Logistics.Supply: unknown logistics item "+key);
                continue;
            }
            const auto& id=found->second;
            int amount=quantity(type->ID,"Logistics.Initial."+id);
            if(amount) rule.initial[id]=amount;
        }
        if(rule.initial.empty()) continue;
        rule.framesPerItem=quantity(type->ID,"Logistics.FramesPerItem");
        auto target=PassiveRules::readLiteral(type->ID,"Logistics.DepletedTerrain");
        if(!target.empty()) {
            rule.replacement=TerrainTypeClass::Find(target.c_str());
            if(!rule.replacement || rule.replacement==type) {
                ConfigText::configLog(std::string("[")+type->ID+"] Logistics.DepletedTerrain: expected a different registered terrain type: "+target);
                continue;
            }
        }
        rules.emplace(type,std::move(rule));
    }
}
Sources collect() {
    Sources result;
    if(rules.empty()) return result;
    for(auto source:TerrainClass::Array) {
        if(!source->IsAlive || source->InLimbo || !source->IsOnMap || source->IsCrumbling) continue;
        auto rule=rules.find(source->Type);
        if(rule==rules.end()) continue;
        auto id=source->UniqueID;
        auto& bins=stations[id].bins;
        for(auto& [item,initial]:rule->second.initial) bins.try_emplace(item,Bin{initial});
        result.emplace(id,source);
    }
    // Retry a previously exhausted source if a larger replacement was blocked.
    if(Unsorted::CurrentFrame%60==0) for(auto it=result.begin();it!=result.end();) {
        auto current=it++;
        if(finishIfEmpty(current->second)) result.erase(current);
    }
    return result;
}
int framesPerItem(TerrainClass* source) {
    auto rule=rules.find(source->Type);
    return rule==rules.end()?-1:rule->second.framesPerItem;
}
bool finishIfEmpty(TerrainClass* source) {
    auto id=source->UniqueID;
    auto& bins=stations.at(id).bins;
    for(auto& [item,bin]:bins) if(bin.stock>0) return false;
    auto next=rules.at(source->Type).replacement;
    auto at=source->GetCoords();
    RectangleStruct rect{};
    rect=*source->GetRenderDimensions(&rect);
    if(next) {
        if(!source->Limbo()) return false;
        if(!SpawnSite::terrain(next,at,0)) {
            if(source->Unlimbo(at,DirType::North)) return false;
            ConfigText::configLog(std::string("could not restore exhausted terrain ")+source->Type->ID);
        }
    } else source->Disappear(true);
    source->UnInit();
    TacticalClass::Instance->RegisterDirtyArea(rect,false);
    stations.erase(id);
    return true;
}
}
