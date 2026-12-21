#include <UnitClass.h>
#include <MapClass.h>
#include <BuildingClass.h>
#include <HouseClass.h>
#include <TacticalClass.h>
#include <Surface.h>
#include <Drawing.h>
#include <TargetClass.h>
#include <Unsorted.h>
#include <charconv>
#include "Logistics.h"
#include "../../src/TimeStasis.h"
#include "TerrainSupply.h"
#include "Workers.h"
#include "HarvestArt.h"
#include "Flight.h"
#include <InfantryClass.h>
#include "../../src/PassiveRules.h"
#include "../../src/ConfigText.h"
#include "../ActSp/GroundDocks.h"
#include "../ActSp/BuildingDocks.h"

namespace Logistics {
std::map<int,Station> stations;
std::map<int,Trip> trips;
int quantity(const std::string& section,const std::string& key,int fallback) {
    auto value=PassiveRules::readLiteral(section,key.c_str());
    if(value.empty()) return fallback;
    int number=0;
    auto [end,error]=std::from_chars(value.data(),value.data()+value.size(),number);
    if(error==std::errc{} && end==value.data()+value.size() && number>=0 && number<=1000000) return number;
    ConfigText::configLog("["+section+"] "+key+" expects 0..1000000");
    return fallback;
}
namespace {
struct Rule { int capacity,initial,below,to; bool supply; size_t color; };
struct Carrier { int capacity; bool pips; };
std::map<std::string,std::string> items;
std::map<TechnoTypeClass*,std::map<std::string,Rule>> depots;
std::map<TechnoTypeClass*,Carrier> carriers;
std::set<int> harvesters;
std::map<TechnoTypeClass*,int64_t> depotPipCapacity;
const ColorStruct itemColors[]={{0,255,0},{255,188,48},{72,195,255},{211,128,255},{80,230,192},{255,127,112}};
using Buildings=std::map<int,BuildingClass*>;
using Reservation=std::pair<int,std::string>;
using Ledger=std::map<Reservation,int>;
bool live(TechnoClass* unit) { return unit && unit->IsAlive && unit->Health>0 && unit->Owner; }
bool available(TechnoClass* u) {
    if(!live(u) || u->InLimbo || !u->IsOnMap || u->Transporter || u->Absorbed) return false;
    if(u->WhatAmI()!=AbstractType::Unit || !Flight::usesJumpjet(u->GetTechnoType())) return true;
    auto jet=Flight::motor(static_cast<FootClass*>(u));
    return jet && !jet->Is_Piggybacking() && jet->State!=JumpjetLocomotionClass::Crashing &&
        !u->IsCrashing && !u->IsFallingDown && !u->IsBeingWarpedOut();
}
int distance(CellStruct a,CellStruct b) {
    int dx=a.X-b.X,dy=a.Y-b.Y;
    return dx*dx+dy*dy;
}
bool compatible(FootClass* u,BuildingClass* b) {
    return b && u->Owner==b->Owner && (u->WhatAmI()==AbstractType::Infantry ||
        (u->GetTechnoType()->Dock.FindItemIndex(b->Type)>=0 && GroundDocks::berthCount(b)>0));
}
std::set<int> movementZones(FootClass* u) {
    if(Flight::usesJumpjet(u->GetTechnoType())) return {};
    auto& map=MapClass::Instance;
    auto zone=[&](CellClass* c) {return map.GetMovementZoneType(c->MapCoords,u->GetTechnoType()->MovementZone,c->ContainsBridge());};
    int origin=zone(u->GetCell());
    // A linked vehicle can start inside an otherwise impassable foundation.
    std::set<int> zones;
    if(origin>=0) zones.insert(origin);
    else if(auto post=u->GetCell()->GetBuilding()) {
        for(auto offset=post->GetFoundationData(false);offset && offset->X!=0x7fff;++offset) {
            auto tile=map.TryGetCellAt(post->GetMapCoords()+*offset);
            if(!tile) continue;
            for(auto dir:{FacingType::North,FacingType::East,FacingType::South,FacingType::West}) {
                auto neighbor=tile->GetNeighbourCell(dir);
                if(neighbor && !neighbor->GetBuilding()) {
                    int value=zone(neighbor);
                    if(value>=0) zones.insert(value);
                }
            }
        }
    }
    return zones;
}
bool reachable(FootClass* u,BuildingClass* b) {
    if(Flight::usesJumpjet(u->GetTechnoType())) {
        for(int i=0;i<GroundDocks::berthCount(b);++i) if(GroundDocks::berthCell(b,i)) return true;
        return false;
    }
    auto zones=movementZones(u);
    auto& map=MapClass::Instance;
    auto zone=[&](CellClass* c) {return map.GetMovementZoneType(c->MapCoords,u->GetTechnoType()->MovementZone,c->ContainsBridge());};
    if(zones.empty()) return false;
    if(u->WhatAmI()==AbstractType::Infantry) return adjacentWorkCell(b,u->GetTechnoType(),u->GetMapCoords(),u,&zones,{})!=nullptr;
    for(int n=0;n<GroundDocks::berthCount(b);++n) {
        auto cell=GroundDocks::berthCell(b,n);
        if(!cell) continue;
        if(zones.contains(zone(cell))) return true;
        if(cell->GetBuilding()!=b) continue;
        for(auto offset=b->GetFoundationData(false);offset && offset->X!=0x7fff;++offset) {
            auto pos=b->GetMapCoords()+*offset;
            for(auto dir:{FacingType::North,FacingType::East,FacingType::South,FacingType::West}) {
                auto tile=map.TryGetCellAt(pos);
                auto neighbor=tile?tile->GetNeighbourCell(dir):nullptr;
                if(neighbor && !neighbor->GetBuilding() && zones.contains(zone(neighbor))) return true;
            }
        }
    }
    return false;
}
BuildingClass* lookup(const Buildings& world,int id) {
    auto it=world.find(id);
    return it==world.end()?nullptr:it->second;
}
void leaveBerth(FootClass* u,Trip& t,BuildingClass* b) {
    t.waitCell=-1;
    if(b) {
        if(u->GetCell()->GetBuilding()==b) t.departing=t.berth;
        BuildingDocks::release(b,u);
    }
    t.berth=0;
    t.bestDistance=INT_MAX;
    t.blocked=0;
}
void leave(FootClass* u,Trip& t,const Buildings& world) {
    leaveBerth(u,t,lookup(world,t.berth));
}
void move(FootClass* u,CellClass* cell) {
    if(u->Destination==cell && (u->CurrentMission==Mission::Move || u->QueuedMission==Mission::Move)) return;
    u->SetDestination(cell,true);
    u->QueueMission(Mission::Move,true);
}
void park(FootClass* u) {
    if(u->Destination) u->SetDestination(nullptr,true);
    if(u->CurrentMission!=Mission::Sleep || u->QueuedMission!=Mission::None) {
        u->Locomotor->Stop_Moving();
        u->ForceMission(Mission::Sleep);
    }
}
void finishPicking(Trip& t) {
    t.artCell=-1;t.waitCell=-1;
    t.source=0;
    t.units=t.collected;t.loaded=t.units>0;
    if(!t.loaded) t.item.clear();
    t.collected=0;t.harvestCell=-1;t.harvestDue=0;
    t.blocked=0;t.bestDistance=INT_MAX;
}
bool atStop(FootClass* u,CellClass* cell) {
    if(u->WhatAmI()==AbstractType::Infantry) return u->GetMapCoords()==cell->MapCoords && !u->IsInAir();
    auto delta=u->GetCoords()-cell->GetCoordsWithBridge();
    if(Flight::usesJumpjet(u->GetTechnoType()))
        return std::abs(delta.X)<32 && std::abs(delta.Y)<32 && Flight::settled(u);
    return !u->IsInAir() && std::abs(delta.X)<=12 && std::abs(delta.Y)<=12;
}
int cargo(const Trip& t) {return t.loaded?t.units:t.collected;}
void harvestFrame() {
    for(auto it=harvesters.begin();it!=harvesters.end();) {
        auto current=it++;
        auto found=trips.find(*current);
        if(found==trips.end() || found->second.harvestCell<0) {harvesters.erase(current);continue;}
        auto& t=found->second;
        if(TimeStasis::frozen(*current) || TimeStasis::frozen(t.home)) {
            ++t.harvestDue;
            ++t.artStart;
            continue;
        }
        TargetClass target;
        target.m_RTTI=static_cast<unsigned char>(AbstractType::Abstract);
        target.m_ID=*current;auto u=target.As_Foot();
        target.m_ID=t.source;auto resource=target.As_Terrain();
        target.m_ID=t.home;auto home=target.As_Building();
        auto station=stations.find(t.source);
        bool harvesting=available(u) && available(home) && u->Owner==home->Owner && resource &&
            resource->IsAlive && resource->IsOnMap && !resource->InLimbo && !resource->IsCrumbling &&
            station!=stations.end() && station->second.bins.contains(t.item);
        if(harvesting) {
            auto cell=u->GetCell();
            harvesting=t.harvestCell==cell->MapCoords.Y*512+cell->MapCoords.X &&
                atStop(u,cell);
        }
        int delay=harvesting?TerrainSupply::framesPerItem(resource):-1;
        if(delay<0) {finishPicking(t);harvesters.erase(current);continue;}
        // The native idle mission may redirect a parked unit between collection ticks.
        // The initial approach already turned the hull; keep that pose while it works.
        auto heading=u->GetTargetDirection(resource);
        if(auto jet=Flight::motor(u)) jet->LocomotionFacing.SetCurrent(heading);
        if(u->PrimaryFacing.Desired()!=heading || u->PrimaryFacing.Current()!=heading) {
            u->PrimaryFacing.SetDesired(heading);u->PrimaryFacing.SetCurrent(heading);u->MarkForRedraw();
        }
        // The regular logistics pass only dispatches every 15 frames. An active
        // picker counts simulation frames independently, including across saves.
        if(static_cast<int32_t>(uint32_t(Unsorted::CurrentFrame)-t.harvestDue)<0) continue;
        auto& bin=station->second.bins.at(t.item);
        if(bin.stock>0) {--bin.stock;++t.collected;u->MarkForRedraw();}
        if(t.collected==t.units || !bin.stock) {
            finishPicking(t);harvesters.erase(current);
            TerrainSupply::finishIfEmpty(resource);
        } else t.harvestDue=uint32_t(Unsorted::CurrentFrame)+std::max(1,delay);
    }
}
void book(const Trip& t,Ledger& in,Ledger& out,int sign) {
    if(t.units && t.home) in[{t.home,t.item}]+=sign*t.units;
    if(t.units && !t.loaded && t.source) out[{t.source,t.item}]+=sign*(t.units-t.collected);
}
bool requests(BuildingClass* b,const Trip& t) {
    for(auto& [item,r]:depots.at(b->Type))
        if(r.below && (!t.loaded || (item==t.item && stations.at(b->UniqueID).bins.at(item).stock<r.capacity))) return true;
    return false;
}
// A pad inside the foundation is usable by ground traffic via canCross.
// Jumpjets keep the same radio reservation but need a clear flight stop.
CellClass* deliveryCell(BuildingClass* post,FootClass* u,const std::set<int>& claimed) {
    auto pad=GroundDocks::acquire(post,u);
    if(!pad || !Flight::usesJumpjet(u->GetTechnoType()) || !pad->GetBuilding()) return pad;
    auto spot=adjacentWorkCell(post,u->GetTechnoType(),u->GetMapCoords(),u,nullptr,claimed);
    if(!spot) BuildingDocks::release(post,u);
    return spot;
}
#include "DockQueue.inc"
BuildingClass* homeFor(FootClass* u,const Trip& t,const Buildings& world,const Ledger& in) {
    BuildingClass* result=nullptr;
    std::pair<int,int> best{2,INT_MAX};
    for(auto [id,b]:world) {
        if(TimeStasis::frozen(id) || !compatible(u,b) || !requests(b,t) || !reachable(u,b) || (id==t.avoid && t.retry>0)) continue;
        bool demand=false;
        for(auto& [item,r]:depots.at(b->Type)) {
            if(t.loaded && item!=t.item) continue;
            auto& bin=stations.at(id).bins.at(item);
            auto it=in.find({id,item});
            auto projected=bin.stock+(it==in.end()?0:it->second);
            if(r.below && (bin.ordering || projected<r.below) && projected<r.to) demand=true;
        }
        auto rank=std::pair{demand?0:1,distance(u->GetMapCoords(),b->GetMapCoords())};
        if(rank<best) {best=rank;result=b;}
    }
    return result;
}
void dispatch(FootClass* u,Trip& t,BuildingClass* home,const Buildings& world,const TerrainSupply::Sources& terrain,Ledger& in,Ledger& out) {
    for(auto& [item,r]:depots.at(home->Type)) {
        auto& bin=stations.at(t.home).bins.at(item);
        int projected=bin.stock+in[{t.home,item}];
        if(projected<r.below) bin.ordering=true;
        if(bin.stock>=r.to) bin.ordering=false;
        if(!r.below || !bin.ordering || projected>=r.to) continue;
        int supplier=0;
        int nearest=INT_MAX,amount=0;
        for(auto [id,b]:world) {
            if(b==home || TimeStasis::frozen(id) || !compatible(u,b) || (id==t.avoid && t.retry>0)) continue;
            const auto& rules=depots.at(b->Type);
            auto it=rules.find(item);
            if(it==rules.end() || !it->second.supply) continue;
            int free=stations.at(id).bins.at(item).stock-out[{id,item}];
            int d=distance(u->GetMapCoords(),b->GetMapCoords());
            if(free<=0 || d>=nearest || !reachable(u,b)) continue;
            nearest=d;supplier=id;amount=std::min({free,r.to-projected,carriers.at(u->GetTechnoType()).capacity});
        }
        if(!terrain.empty()) {
            auto zones=movementZones(u);
            for(auto [id,object]:terrain) {
                auto& bins=stations.at(id).bins;
                auto bin=bins.find(item);
                if(bin==bins.end() || (id==t.avoid && t.retry>0)) continue;
                auto reserved=out.find({id,item});
                int free=bin->second.stock-(reserved==out.end()?0:reserved->second);
                int d=distance(u->GetMapCoords(),object->GetMapCoords());
                if(free<=0 || d>=nearest || !adjacentWorkCell(object,u->GetTechnoType(),u->GetMapCoords(),u,&zones,{})) continue;
                nearest=d;supplier=id;amount=std::min({free,r.to-projected,carriers.at(u->GetTechnoType()).capacity});
            }
        }
        if(!supplier) continue;
        leave(u,t,world);
        t.source=supplier;t.item=item;t.units=amount;
        book(t,in,out,1);
        return;
    }
}
void abandonBlockedStop(FootClass* u,Trip& t,int stop,const Buildings& world,Ledger& in,Ledger& out) {
    book(t,in,out,-1);
    t.avoid=stop;t.retry=300;
    leave(u,t,world);
    if(t.loaded) t.home=0;
    else {finishPicking(t);book(t,in,out,1);}
}
// Move an idle truck off a contested bay. Never give a waiting truck a berth
// while a different truck is still physically on that cell.
void yieldBerth(FootClass* u,Trip& t,BuildingClass* b,const Buildings& world) {
    leave(u,t,world);
    if(Flight::usesJumpjet(u->GetTechnoType())) {
        if(auto spot=stagingCell(u,b,-1,{})) move(u,spot);
        return;
    }
    auto origin=b->GetMapCoords();
    for(short radius=2;radius<=5;++radius) for(short x=-radius;x<=radius;++x) for(short y=-radius;y<=radius;++y) {
        if(std::max(std::abs(x),std::abs(y))!=radius) continue;
        CellStruct at{short(origin.X+x),short(origin.Y+y)};
        auto cell=MapClass::Instance.TryGetCellAt(at);
        if(cell && !cell->GetContent() && cell->IsClearToMove(u->GetTechnoType()->SpeedType,false,false,-1,u->GetTechnoType()->MovementZone,-1,cell->ContainsBridge())) {
            move(u,cell);return;
        }
    }
}
}
void readItems() {
    items.clear();
    std::string registry="Starfall.LogisticsItems";
    for(const auto& id:PassiveRules::registryValues(registry)) {
        if(!id.empty() && id.size()<=100) items.emplace(ConfigText::lower(id),id);
    }
}
bool knownItem(const std::string& key) {return items.contains(key);}
std::optional<int> cargoCount(int objectId,const std::string& key) {
    auto item=items.find(key);
    if(!objectId || item==items.end()) return {};
    TargetClass target;
    target.m_RTTI=static_cast<unsigned char>(AbstractType::Abstract);target.m_ID=objectId;
    auto unit=target.As_Techno();
    if(!live(unit)) return {};
    const auto& id=item->second;
    if(auto depot=depots.find(unit->GetTechnoType());depot!=depots.end()) {
        auto rule=depot->second.find(id);
        if(rule==depot->second.end()) return 0;
        if(auto station=stations.find(objectId);station!=stations.end())
            if(auto bin=station->second.bins.find(id);bin!=station->second.bins.end()) return bin->second.stock;
        return rule->second.initial;
    }
    auto trip=trips.find(objectId);
    return trip!=trips.end() && trip->second.item==id ? cargo(trip->second):0;
}
bool changeCargo(TechnoClass* unit,const std::string& key,int delta) {
    auto item=items.find(key);
    if(!available(unit) || !delta || item==items.end()) return false;
    const auto& id=item->second;
    auto type=unit->GetTechnoType();
    if(auto depot=depots.find(type);depot!=depots.end()) {
        auto rule=depot->second.find(id);
        if(rule==depot->second.end()) return false;
        auto& bin=stations[unit->UniqueID].bins.try_emplace(id,Bin{rule->second.initial}).first->second;
        if(delta < -bin.stock || delta>rule->second.capacity-bin.stock) return false;
        bin.stock+=delta;
    } else {
        auto carrier=carriers.find(type);
        if(carrier==carriers.end()) return false;
        auto it=trips.find(unit->UniqueID);
        if(it==trips.end() && (unit->WhatAmI()!=AbstractType::Unit || delta<0 || delta>carrier->second.capacity)) return false;
        auto& t=trips[unit->UniqueID];
        int held=cargo(t);
        if((t.units && t.item!=id) || delta < -held || delta>carrier->second.capacity-held) return false;
        if(t.harvestCell>=0) {
            t.collected+=delta;
            // Consumption does not reserve another piece from the supply.
            if(delta<0) t.units+=delta;
            else if(t.collected>=t.units) finishPicking(t);
        } else {
            // On the way to pickup, newly created cargo becomes a delivery.
            if(t.source && t.berth && t.berth!=t.home) {
                TargetClass stop;stop.m_RTTI=static_cast<unsigned char>(AbstractType::Abstract);stop.m_ID=t.berth;
                leaveBerth(static_cast<FootClass*>(unit),t,stop.As_Building());
            }
            t.source=0;t.item=id;t.units=held+delta;t.loaded=t.units>0;
            if(!t.loaded) finishPicking(t);
        }
    }
    unit->MarkForRedraw();return true;
}
void readRules() {
    carriers.clear();depots.clear();depotPipCapacity.clear();Workers::resetRules();HarvestArt::resetRules();
    TerrainSupply::readRules(items);
    if(items.empty()) return;
    for(auto type:UnitTypeClass::Array) {
        int capacity=quantity(type->ID,"Logistics.Capacity");
        if(capacity && (Flight::usesJumpjet(type) || (!type->JumpJet && type->SpeedType!=SpeedType::Winged))) {
            carriers[type]={capacity,PassiveRules::read(type->ID,"PipScale")=="cargo"};
            HarvestArt::configure(type);
        }
    }
    for(auto type:BuildingTypeClass::Array) {
        auto supply=ConfigText::split(PassiveRules::read(type->ID,"Logistics.Supply"));
        int64_t total=0;
        size_t itemIndex=0;
        for(auto& [key,id]:items) {
            auto color=itemIndex++%std::size(itemColors);
            auto cap=quantity(type->ID,"Logistics.Storage."+id);
            if(!cap) continue;
            int initial=std::min(cap,quantity(type->ID,"Logistics.Initial."+id));
            int to=std::min(cap,quantity(type->ID,"Logistics.RequestTo."+id,cap));
            int below=std::min(to,quantity(type->ID,"Logistics.RequestBelow."+id));
            depots[type][id]={cap,initial,below,to,ConfigText::includes(supply,key),color};
            total+=cap;
        }
        if(total) {
            if(auto typeOfWorker=Workers::configure(type))
                carriers[typeOfWorker]={quantity(typeOfWorker->ID,"Logistics.Capacity",1),PassiveRules::read(typeOfWorker->ID,"PipScale")=="cargo"};
        }
        if(total && PassiveRules::read(type->ID,"PipScale")=="cargo") depotPipCapacity.emplace(type,total);
    }
}
void restoreHarvesters() {
    HarvestArt::restore();
    dockWaiters.clear();
    for(auto& [id,t]:trips) if(t.waitCell>=0) dockWaiters.insert(id);
    harvesters.clear();
    for(auto& [id,t]:trips) if(t.harvestCell>=0) harvesters.insert(id);
}
void reset() {dockWaiters.clear();HarvestArt::clear();harvesters.clear();trips.clear();stations.clear();depots.clear();carriers.clear();items.clear();depotPipCapacity.clear();TerrainSupply::reset();Workers::resetRules();}
bool canCross(BuildingClass* b,FootClass* u) {
    if(trips.empty()) return false;
    auto it=trips.find(u->UniqueID);
    if(it==trips.end()) return false;
    auto& t=it->second;
    return (t.berth==int(b->UniqueID) && b->Owner==u->Owner && b->ContainsLink(u)) ||
           (t.departing==int(b->UniqueID) && u->GetCell()->GetBuilding()==b);
}
void tick() {
    if(depots.empty()) return;
    if(TimeStasis::any()) for(auto& [id,station]:stations) {
        if(station.workers.empty() || !TimeStasis::frozen(id)) continue;
        for(auto& slot:station.workers) if(!slot.id && slot.ready) ++slot.ready;
    }
    HarvestArt::tick();
    if(!harvesters.empty()) harvestFrame();
    if(!dockWaiters.empty()) retryDockWaiters();
    if(Unsorted::CurrentFrame%15) return;
    Buildings world;
    for(auto b:BuildingClass::Array) if(available(b) && depots.contains(b->Type)) {
        world.emplace(b->UniqueID,b);
        auto& station=stations[b->UniqueID];
        for(auto& [item,r]:depots.at(b->Type)) station.bins.try_emplace(item,Bin{r.initial});
    }
    auto terrain=TerrainSupply::collect();
    for(auto it=stations.begin();it!=stations.end();) {
        if(world.contains(it->first) || terrain.contains(it->first)) {++it;continue;}
        Workers::release(it->second);
        it=stations.erase(it);
    }
    Fleet fleet;
    std::map<int,int> parents;
    for(auto [id,post]:world) Workers::update(post,stations.at(id),fleet,parents);
    for(auto u:UnitClass::Array) if(live(u) && carriers.contains(u->Type)) fleet.emplace(u->UniqueID,u);
    std::erase_if(trips,[&](const auto& p){return !fleet.contains(p.first);});
    Ledger in,out;
    for(auto [id,u]:fleet) {
        auto& t=trips[id];
        auto home=lookup(world,t.home),source=lookup(world,t.source);
        if(!available(u) || !compatible(u,home) || (parents.contains(id)?t.home!=parents.at(id):!requests(home,t))) {
            if(available(u)) leave(u,t,world);
            t.home=0;
            if(!t.loaded) finishPicking(t);
        } else if(!t.loaded && t.source) {
            bool valid=terrain.contains(t.source) ? stations.at(t.source).bins.contains(t.item) :
                compatible(u,source) && depots.at(source->Type).contains(t.item) && depots.at(source->Type).at(t.item).supply;
            if(!valid || !depots.at(home->Type).contains(t.item)) {leave(u,t,world);finishPicking(t);}
        }
        book(t,in,out,1);
    }
    std::set<int> harvestCells;
    std::map<int,int> staging;
    for(int id:dockWaiters) if(auto it=trips.find(id);it!=trips.end() && it->second.waitCell>=0) staging[it->second.waitCell]=id;
    for(auto [id,u]:fleet) {
        auto& t=trips.at(id);
        // Keep booked cargo and berths. A frozen station has not disappeared.
        if(!available(u) || TimeStasis::frozen(id) || TimeStasis::frozen(t.home) ||
            (!t.loaded && TimeStasis::frozen(t.source)) ||
            (parents.contains(id) && TimeStasis::frozen(parents.at(id)))) continue;
        if(t.harvestCell>=0) {harvestCells.insert(t.harvestCell);continue;}
        if(t.retry>0) t.retry-=15;
        if(t.departing && !u->GetCell()->GetBuilding()) t.departing=0;
        if(!t.home) {
            auto b=parents.contains(id)?world.at(parents.at(id)):homeFor(u,t,world,in);
            if(!b) continue;
            t.home=b->UniqueID;
            book(t,in,out,1);
        }
        auto home=world.at(t.home);
        if(!t.units) dispatch(u,t,home,world,terrain,in,out);
        const int destination=t.source && !t.loaded?t.source:t.home;
        auto resource=terrain.find(destination);
        bool harvesting=resource!=terrain.end();
        auto dest=harvesting?nullptr:world.at(destination);
        bool waiting=false;
        const bool onFoot=u->WhatAmI()==AbstractType::Infantry;
        if(!onFoot && !t.units) for(auto& [key,qty]:in) if(key.first==t.home && qty>0) {waiting=true;break;}
        if(waiting) {
            if(t.berth || u->GetCell()->GetBuilding()==dest) yieldBerth(u,t,dest,world);
            continue;
        }
        CellClass* cell=nullptr;
        if(harvesting || onFoot) {
            auto zones=movementZones(u);
            ObjectClass* site=harvesting?static_cast<ObjectClass*>(resource->second):dest;
            cell=adjacentWorkCell(site,u->GetTechnoType(),u->GetMapCoords(),u,&zones,harvestCells);
        } else cell=deliveryCell(dest,u,harvestCells);
        if(!cell) {
            if(!onFoot && t.loaded && dest==home && occupiedBerth(home,u)) {
                if(auto spot=stagingCell(u,home,t.waitCell,staging)) {
                    if(t.waitCell>=0) staging.erase(t.waitCell);
                    t.waitCell=spot->MapCoords.Y*512+spot->MapCoords.X;
                    staging[t.waitCell]=id;dockWaiters.insert(id);t.blocked=0;
                    if(atStop(u,spot)) park(u);else move(u,spot);
                    continue;
                }
            }
            // Waiting for another working truck is normal. If every berth stays
            // unavailable, release this booking and try another compatible stop.
            if(t.units && (t.blocked+=15)>=450) {
                abandonBlockedStop(u,t,destination,world,in,out);
                continue;
            }
            if(auto last=lookup(world,t.departing);last && u->GetCell()->GetBuilding()==last && !u->Destination)
                yieldBerth(u,t,last,world);
            continue;
        }
        if(t.waitCell>=0) {staging.erase(t.waitCell);dockWaiters.erase(id);t.waitCell=-1;}
        if(harvesting || onFoot) harvestCells.insert(cell->MapCoords.Y*512+cell->MapCoords.X);
        else {
            t.berth=destination;
            if(Flight::usesJumpjet(u->GetTechnoType())) harvestCells.insert(cell->MapCoords.Y*512+cell->MapCoords.X);
        }
        if(!atStop(u,cell)) {
            int d=distance(u->GetMapCoords(),cell->MapCoords);
            if(d<t.bestDistance) {t.bestDistance=d;t.blocked=0;}
            else t.blocked+=15;
            if(t.blocked>=300 && t.units) {
                abandonBlockedStop(u,t,destination,world,in,out);
                continue;
            }
            move(u,cell);continue;
        }
        park(u);
        if(!t.units) continue;
        // A bound worker returns to its own building even if a conversion
        // changed that building's storage while the worker was on the road.
        if(t.loaded && !depots.at(dest->Type).contains(t.item)) continue;
        if(harvesting) {
            auto heading=u->GetTargetDirection(resource->second);
            if(u->PrimaryFacing.SetDesired(heading)) u->MarkForRedraw();
            if(auto jet=Flight::motor(u)) {
                jet->LocomotionFacing.SetDesired(heading);
                if(jet->LocomotionFacing.Current()!=heading) continue;
            }
            if(u->PrimaryFacing.Current()!=heading) continue;
            HarvestArt::begin(u,t);
            int delay=TerrainSupply::framesPerItem(resource->second);
            if(delay>0) {
                t.harvestCell=cell->MapCoords.Y*512+cell->MapCoords.X;
                t.harvestDue=uint32_t(Unsorted::CurrentFrame)+delay;
                harvesters.insert(id);
                continue;
            }
        }
        auto& bin=stations.at(destination).bins.at(t.item);
        book(t,in,out,-1);
        if(!t.loaded) {
            t.units=std::min(t.units,bin.stock);
            bin.stock-=t.units;t.loaded=t.units>0;t.source=0;
            if(!t.loaded) finishPicking(t);
            leave(u,t,world);
            if(harvesting && TerrainSupply::finishIfEmpty(resource->second)) terrain.erase(resource);
        } else {
            int given=std::clamp(depots.at(dest->Type).at(t.item).capacity-bin.stock,0,t.units);
            bin.stock+=given;t.units-=given;
            if(bin.stock>=depots.at(dest->Type).at(t.item).to) bin.ordering=false;
            if(!t.units) finishPicking(t);
            else {leave(u,t,world);t.home=0;}
        }
        book(t,in,out,1);
        u->MarkForRedraw();
    }
}
const wchar_t* hover(TechnoClass* u,const wchar_t* name) {
    if(u->Owner!=HouseClass::CurrentPlayer || (trips.empty() && stations.empty())) return name;
    static std::wstring text;
    auto id=u->UniqueID;
    if(auto it=trips.find(id);it!=trips.end()) {
        auto& t=it->second;
        text=name?name:L"";
        text+=t.harvestCell>=0?L"\n采集 ":t.loaded?L"\n交货 ":t.units?L"\n取货 ":L"\n待命 ";
        if(t.units) text+=ConfigText::displayText(t.item)+L" ×"+(t.harvestCell>=0?std::to_wstring(t.collected)+L"/":L"")+std::to_wstring(t.units);
    } else if(auto s=stations.find(id);s!=stations.end()) {
        text=name?name:L"";
        for(auto& [item,bin]:s->second.bins) {
            int incoming=0;
            for(auto& [truck,t]:trips) if(t.home==int(id) && t.item==item) incoming+=t.units;
            text+=L"\n"+ConfigText::displayText(item)+L"  库存 "+std::to_wstring(bin.stock)+L"  在途 "+std::to_wstring(incoming);
        }
    } else return name;
    if(text.size()>255) text.resize(255);
    return text.c_str();
}
void draw() {
    HarvestArt::draw();
    if((trips.empty() && depotPipCapacity.empty()) || !DSurface::Temp || !TacticalClass::Instance) return;
    for(auto object:ObjectClass::CurrentObjects) {
        auto kind=object->WhatAmI();
        if(kind!=AbstractType::Unit && kind!=AbstractType::Building && kind!=AbstractType::Infantry) continue;
        if(kind==AbstractType::Infantry && !trips.contains(object->UniqueID)) continue;
        auto u=static_cast<TechnoClass*>(object);
        if(u->Owner!=HouseClass::CurrentPlayer || !available(u)) continue;
        auto type=u->GetTechnoType();
        int64_t capacity;
        if(kind==AbstractType::Building) {
            auto it=depotPipCapacity.find(type);
            if(it==depotPipCapacity.end()) continue;
            capacity=it->second;
        } else {
            auto it=carriers.find(type);
            if(it==carriers.end() || !it->second.pips) continue;
            capacity=it->second.capacity;
        }
        auto [point,visible]=TacticalClass::Instance->CoordsToClient(u->GetCoords());
        if(!visible) continue;
        std::array<int,16> colors;
        colors.fill(Drawing::RGB_To_Int(64,64,64));
        int count=static_cast<int>(std::min<int64_t>(colors.size(),capacity));
        int filled=0;
        int64_t used=0;
        auto append=[&](int units,size_t color) {
            used=std::min(capacity,used+units);
            int end=static_cast<int>((used*count+capacity-1)/capacity);
            if(end>filled) std::fill(colors.begin()+filled,colors.begin()+end,Drawing::RGB_To_Int(itemColors[color]));
            filled=end;
        };
        if(kind==AbstractType::Building) {
            auto station=stations.find(u->UniqueID);
            for(auto& [id,rule]:depots.at(type)) {
                int stock=rule.initial;
                if(station!=stations.end()) {
                    auto bin=station->second.bins.find(id);
                    if(bin!=station->second.bins.end()) stock=bin->second.stock;
                }
                append(std::clamp(stock,0,rule.capacity),rule.color);
            }
        } else {
            auto it=trips.find(u->UniqueID);
            if(it!=trips.end()) append(cargo(it->second),0);
        }
        RectangleStruct row{point.X-count*2,point.Y+8,count*4,4};
        auto clip=DSurface::ViewBounds;
        DSurface::Temp->FillRectEx(&clip,&row,0);
        for(int i=0;i<count;++i) {
            RectangleStruct pip{row.X+4*i+1,row.Y+1,3,2};
            DSurface::Temp->FillRectEx(&clip,&pip,colors[i]);
        }
        TacticalClass::Instance->RegisterDirtyArea(row,false);
    }
}
}
