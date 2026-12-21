#include "Workers.h"
#include "../../src/TimeStasis.h"
#include "Flight.h"
#include "TerrainSupply.h"
#include "../../src/PassiveRules.h"
#include "../../src/ConfigText.h"
#include <BuildingClass.h>
#include <InfantryClass.h>
#include <HouseClass.h>
#include <MapClass.h>
#include <TargetClass.h>
#include <Unsorted.h>

namespace Logistics {
CellClass* adjacentWorkCell(ObjectClass* site,TechnoTypeClass* type,CellStruct from,
    FootClass* carrier,const std::set<int>* zones,const std::set<int>& claimed) {
    auto& map=MapClass::Instance;
    auto origin=site->GetMapCoords();
    CellClass* best=nullptr;
    int nearest=INT_MAX;
    auto inspect=[&](CellStruct tile) {
        for(short y=-1;y<=1;++y) for(short x=-1;x<=1;++x) {
            if(!x && !y) continue;
            CellStruct at{short(tile.X+x),short(tile.Y+y)};
            int dx=from.X-at.X,dy=from.Y-at.Y,d=dx*dx+dy*dy;
            if(d>=nearest || claimed.contains(at.Y*512+at.X) || !map.IsWithinUsableArea(at,false)) continue;
            auto cell=map.TryGetCellAt(at);
            if(!cell || cell->GetTerrain(false) || cell->GetBuilding()) continue;
            if(Flight::usesJumpjet(type)) {
                if(!Flight::canStop(cell,type,carrier)) continue;
            } else if(!carrier || at!=from) {
                if(!carrier && cell->GetContent()) continue;
                if(zones && !zones->contains(map.GetMovementZoneType(at,type->MovementZone,cell->ContainsBridge()))) continue;
                if(!cell->IsClearToMove(type->SpeedType,false,false,-1,type->MovementZone,-1,cell->ContainsBridge())) continue;
            }
            nearest=d;best=cell;
        }
    };
    // Terrain can lack a foundation list. Buildings use the actual occupied
    // offsets (including custom shapes) to choose exterior cells.
    if(site->WhatAmI()==AbstractType::Terrain) inspect(origin);
    constexpr CellStruct end{0x7fff,0x7fff};
    auto offsets=site->WhatAmI()==AbstractType::Terrain?static_cast<TerrainClass*>(site)->Type->FoundationData:site->GetFoundationData(false);
    for(auto p=offsets;p && *p!=end;++p) inspect(origin+*p);
    return best;
}

namespace Workers {
namespace {
struct Rule {InfantryTypeClass* type;int count,delay;};
std::map<BuildingTypeClass*,Rule> rules;
InfantryClass* findWorker(int id) {
    if(!id) return nullptr;
    TargetClass target;
    target.m_ID=id;target.m_RTTI=static_cast<unsigned char>(AbstractType::Abstract);
    auto u=target.As_Infantry();
    return u && u->IsAlive && u->Health>0?u:nullptr;
}
void standDown(InfantryClass* u) {
    if(!u || !u->IsOnMap || u->InLimbo || u->Transporter || u->Absorbed) return;
    if(u->CurrentMission==Mission::Sleep || u->CurrentMission==Mission::Move) {
        u->SetDestination(nullptr,true);
        u->Locomotor->Stop_Moving();
        u->ForceMission(Mission::Guard);
    }
}
}
void resetRules() {rules.clear();}
InfantryTypeClass* configure(BuildingTypeClass* post) {
    auto id=PassiveRules::readLiteral(post->ID,"Logistics.WorkerType");
    if(id.empty()) return nullptr;
    auto type=InfantryTypeClass::Find(id.c_str());
    if(!type || type->JumpJet || type->SpeedType==SpeedType::Winged || Flight::usesJumpjet(type)) {
        ConfigText::configLog(std::string("[")+post->ID+"] Logistics.WorkerType: expected ground infantry: "+id);
        return nullptr;
    }
    int count=quantity(post->ID,"Logistics.WorkerCount",1);
    if(!count || !quantity(type->ID,"Logistics.Capacity",1)) return nullptr;
    rules[post]={type,count,quantity(post->ID,"Logistics.WorkerRespawnDelay",300)};
    return type;
}
void release(Station& station) {
    for(auto slot:station.workers) standDown(findWorker(slot.id));
    station.workers.clear();
    station.workerHouse=-1;
}
void update(BuildingClass* post,Station& station,Fleet& fleet,std::map<int,int>& parents) {
    auto r=rules.find(post->Type);
    if(r==rules.end()) {if(!station.workers.empty()) release(station);return;}
    const auto& rule=r->second;
    auto house=post->Owner->ArrayIndex;
    auto frame=uint32_t(Unsorted::CurrentFrame);
    bool spawning=!TimeStasis::frozen(post->UniqueID) && post->CurrentMission!=Mission::Construction && post->CurrentMission!=Mission::Selling &&
        !post->Deactivated && !post->IsUnderEMP() && !post->IsBeingWarpedOut();
    while(station.workers.size()>static_cast<size_t>(rule.count)) {
        standDown(findWorker(station.workers.back().id));
        station.workers.pop_back();
    }
    if(spawning && station.workers.size()<static_cast<size_t>(rule.count) &&
       (station.workers.empty() || station.workers.back().id)) station.workers.emplace_back();
    for(auto& slot:station.workers) {
        auto u=findWorker(slot.id);
        if(u && station.workerHouse>=0 && house!=station.workerHouse && u->Owner && u->Owner->ArrayIndex==station.workerHouse)
            u->SetOwningHouse(post->Owner,false);
        if(slot.id && (!u || u->Owner!=post->Owner || u->Type!=rule.type)) {
            standDown(u);u=nullptr;slot={0,frame+rule.delay};
        }
        if(!u && spawning && (!slot.ready || static_cast<int32_t>(frame-slot.ready)>=0)) {
            auto exit=adjacentWorkCell(post,rule.type,post->GetMapCoords(),nullptr,nullptr,{});
            if(!exit) continue;
            u=static_cast<InfantryClass*>(rule.type->CreateObject(post->Owner));
            if(!u) continue;
            u->OnBridge=exit->ContainsBridge();
            if(!u->Unlimbo(exit->GetCoordsWithBridge(),DirType::North)) {u->UnInit();continue;}
            u->ForceMission(Mission::Sleep);
            slot={int(u->UniqueID),0};
            post->Owner->RecheckTechTree=true;
        }
        if(u) {fleet.emplace(slot.id,u);parents.emplace(slot.id,post->UniqueID);}
    }
    station.workerHouse=house;
}
}
}
