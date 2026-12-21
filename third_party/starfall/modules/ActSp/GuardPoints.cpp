#include <HouseClass.h>
#include <EventClass.h>
#include <MapClass.h>
#include <map>
#include <charconv>
#include <Unsorted.h>
#include <Surface.h>
#include <VoxClass.h>
#include "../../src/ConfigText.h"
#include <set>
#include "ActSp.h"
#include "GuardPoints.h"
#include "GroundGuards.h"
#include "BetterGarrison.h"
#include "HighPlatforms.h"
#include "Piercing.h"
#include "FireOrigin.h"
#include "BuildNodes.h"
#include "EntityWalls.h"
#include "TurretArc.h"
#include "PlacementRotations.h"

namespace {
std::map<DWORD,CellStruct> overrides;
std::map<BuildingTypeClass*,int> ranges;
int rangeOf(BuildingClass* building) {
    if(ranges.empty() || !building) return -1;
    const auto it=ranges.find(building->Type);
    return it==ranges.end()?-1:it->second;
}
bool rallyBuilding(BuildingClass* b) {
    return b && b->Owner && b->Owner->IsControlledByCurrentPlayer() && b->IsOnMap && !b->InLimbo &&
        b->IsAlive && b->CurrentMission!=Mission::Selling && (b->IsUnitFactory() || GuardPoints::eligible(b) || TrainingOrders::enabled(b));
}
constexpr wchar_t streamName[]=L"ActSp.GuardPoints";
constexpr DWORD formatVersion=6;

bool playable(CellStruct cell) {
    return cell.X>=0 && cell.X<512 && cell.Y>=0 && cell.Y<512 &&
           MapClass::Instance.IsWithinUsableArea(cell,false) && MapClass::Instance.TryGetCellAt(cell);
}
bool needsRallyCommand(BuildingClass* building) {
    return building->Owner && building->Owner->IsControlledByCurrentPlayer() &&
           !building->IsUnitFactory() && (GuardPoints::eligible(building) || TrainingOrders::enabled(building));
}

struct SavedPoint { DWORD owner; CellStruct cell; };
static_assert(sizeof(SavedPoint)==8);
struct SavedGround { DWORD post; int child; DWORD readyFrame; int house; };
static_assert(sizeof(SavedGround)==16);
struct SavedObjectOrder { DWORD post; int house; int target; };
static_assert(sizeof(SavedObjectOrder)==12);
bool writePoints(IStream* stream) {
    auto write=[stream](const auto& value) {
        ULONG size=0;
        return SUCCEEDED(stream->Write(&value,sizeof(value),&size)) && size==sizeof(value);
    };
    const DWORD count=static_cast<DWORD>(overrides.size());
    if(!write(formatVersion) || !write(count)) return false;
    for(const auto& [owner,cell]:overrides)
        if(!write(SavedPoint{owner,cell})) return false;
    const DWORD guards=static_cast<DWORD>(GroundGuards::slots.size());
    if(!write(guards)) return false;
    for(const auto& [post,slot]:GroundGuards::slots)
        if(!write(SavedGround{post,slot.child,slot.readyFrame,slot.house}) || !write(slot.dock)) return false;
    const DWORD orders=static_cast<DWORD>(BetterGarrison::orders.size());
    if(!write(orders)) return false;
    for(const auto& [post,order]:BetterGarrison::orders)
        if(!write(SavedObjectOrder{post,order.house,order.target}) || !write(static_cast<DWORD>(order.kind))) return false;
    const auto& turns=ActSp::TurretArc::placementTurns;
    if(!write(static_cast<DWORD>(turns.size()))) return false;
    for(auto [id,quarter]:turns) if(!write(id) || !write(quarter)) return false;
    return SUCCEEDED(stream->Commit(STGC_DEFAULT));
}
bool readPoints(IStream* stream) {
    auto read=[stream](auto& value) {
        ULONG size=0;
        return stream->Read(&value,sizeof(value),&size)==S_OK && size==sizeof(value);
    };
    DWORD version=0,count=0;
    STATSTG info{};
    if(!read(version) || version<1 || version>formatVersion || !read(count) ||
       FAILED(stream->Stat(&info,STATFLAG_NONAME))) return false;
    auto prefix=2*sizeof(DWORD)+static_cast<ULONGLONG>(count)*sizeof(SavedPoint);
    if(info.cbSize.QuadPart<prefix || (version==1 && info.cbSize.QuadPart!=prefix)) return false;
    std::map<DWORD,CellStruct> restored;
    for(DWORD i=0;i<count;++i) {
        SavedPoint entry{};
        if(!read(entry) || !entry.owner || !playable(entry.cell) ||
           !restored.emplace(entry.owner,entry.cell).second) return false;
    }
    std::map<DWORD,GroundGuards::Slot> slots;
    if(version>=2) {
        DWORD guards=0;
        if(!read(guards)) return false;
        const auto entrySize=sizeof(SavedGround)+(version>=5?sizeof(GroundGuards::DockState):0);
        prefix+=sizeof(DWORD)+static_cast<ULONGLONG>(guards)*entrySize;
        if(info.cbSize.QuadPart<prefix || (version==2 && info.cbSize.QuadPart!=prefix)) return false;
        std::set<int> children;
        for(DWORD i=0;i<guards;++i) {
            SavedGround entry{};
            auto dock=GroundGuards::DockState::None;
            if(!read(entry) || (version>=5 && !read(dock)) || dock>GroundGuards::DockState::Parked ||
               !entry.post || entry.house<0 || entry.house>=HouseClass::Array.Count ||
               (entry.child && !children.insert(entry.child).second) ||
               !slots.emplace(entry.post,GroundGuards::Slot{entry.child,entry.readyFrame,entry.house,dock}).second) return false;
        }
    }
    std::map<DWORD,BetterGarrison::Order> orders;
    if(version>=3) {
        DWORD count=0;
        const auto orderSize=sizeof(SavedObjectOrder)+(version>=4?sizeof(DWORD):0);
        if(!read(count)) return false;
        prefix+=sizeof(DWORD)+static_cast<ULONGLONG>(count)*orderSize;
        if(info.cbSize.QuadPart<prefix || (version<6 && info.cbSize.QuadPart!=prefix)) return false;
        for(DWORD i=0;i<count;++i) {
            SavedObjectOrder entry{};
            DWORD kind=static_cast<DWORD>(AbstractType::Abstract);
            if(!read(entry) || (version>=4 && !read(kind)) || !entry.post ||
               entry.house<0 || entry.house>=HouseClass::Array.Count) return false;
            if(kind==static_cast<DWORD>(AbstractType::Cell)) {
                if(entry.target<0 || entry.target>=512000 || entry.target%1000>=512 ||
                   !playable({static_cast<short>(entry.target%1000),static_cast<short>(entry.target/1000)})) return false;
            } else if(kind!=static_cast<DWORD>(AbstractType::Abstract) || !entry.target) return false;
            if(!orders.emplace(entry.post,BetterGarrison::Order{entry.house,entry.target,static_cast<AbstractType>(kind)}).second) return false;
        }
    }
    decltype(ActSp::TurretArc::placementTurns) turns;
    if(version>=6) {
        DWORD n=0;
        if(!read(n) || info.cbSize.QuadPart!=prefix+sizeof(DWORD)+ULONGLONG(n)*8) return false;
        for(DWORD i=0;i<n;++i) {
            DWORD id;int quarter;
            if(!read(id) || !read(quarter) || !id || quarter<0 || quarter>3 || !turns.emplace(id,quarter).second) return false;
        }
    }
    ActSp::TurretArc::placementTurns.swap(turns);
    PlacementRotations::restoreTurretRates();
    overrides.swap(restored);
    GroundGuards::slots.swap(slots);
    BetterGarrison::orders.swap(orders);
    return true;
}
}

void GuardPoints::clearRanges() {ranges.clear();}
void GuardPoints::configureRange(BuildingTypeClass* type,const std::string& raw) {
    ranges.erase(type);
    const auto value=ConfigText::trim(raw);
    int radius=0;
    const auto end=value.data()+value.size();
    auto parsed=std::from_chars(value.data(),end,radius);
    if(parsed.ec!=std::errc{} || parsed.ptr!=end || radius< -1 || radius>724) {
        ConfigText::configLog(std::string("[")+type->ID+"] invalid RallyPoint.Range="+raw);
        return;
    }
    if(radius>=0) ranges[type]=radius;
}
bool GuardPoints::inRange(BuildingClass* b,CellStruct cell) {
    const int radius=rangeOf(b);
    if(radius<0) return true;
    const auto center=b->GetCenterCoords(),point=CellClass::Cell2Coord(cell);
    const long long dx=point.X-center.X,dy=point.Y-center.Y,r=radius*256LL;
    return dx*dx+dy*dy<=r*r;
}
bool GuardPoints::blockedSelection(CellStruct cell) {
    if(ranges.empty() || !ObjectClass::CurrentObjects.Count) return false;
    for(auto object:ObjectClass::CurrentObjects) {
        auto b=abstract_cast<BuildingClass*>(object);
        if(!rallyBuilding(b) || inRange(b,cell)) return false;
    }
    return true;
}
void GuardPoints::drawRanges() {
    if(ranges.empty() || !DSurface::Temp || !HouseClass::CurrentPlayer) return;
    for(auto object:ObjectClass::CurrentObjects) {
        auto b=abstract_cast<BuildingClass*>(object);
        const int radius=rangeOf(b);
        if(radius>0 && rallyBuilding(b))
            Game::DrawRadialIndicator(false,true,b->GetCenterCoords(),b->Owner->Color,static_cast<float>(radius),false,true);
    }
}
CellStruct GuardPoints::station(TechnoClass* owner,CellStruct fallback) {
    auto found=overrides.find(owner->UniqueID);
    auto point=found==overrides.end()?fallback:found->second;
    if(!ranges.empty() && !inRange(abstract_cast<BuildingClass*>(owner),point)) return {-1,-1};
    return point;
}
bool GuardPoints::set(TechnoClass* owner,CellStruct cell) {
    if(!(eligible(owner) || TrainingOrders::enabled(abstract_cast<BuildingClass*>(owner))) || !playable(cell) || !inRange(abstract_cast<BuildingClass*>(owner),cell)) return false;
    overrides[owner->UniqueID]=cell;
    return true;
}

// BuildingClass::MouseOverCell has already decided on attack/force-fire and other special actions.
DEFINE_HOOK(0x44776D,ActSp_GuardRallyAction,5) {
    auto action=R->EBX<Action>();
    if(action!=Action::None && action!=Action::Move && action!=Action::NoMove) return 0;
    auto building=R->ESI<BuildingClass*>();
    auto cell=R->Stack<const CellStruct*>(0x1C);
    if(cell && needsRallyCommand(building) && playable(*cell))
        R->EBX(GuardPoints::inRange(building,*cell)?Action::Move:Action::NoMove);
    else if(cell && action==Action::Move && !GuardPoints::inRange(building,*cell) &&
            building->IsUnitFactory() && !building->Type->UndeploysInto) R->EBX(Action::NoMove);
    return 0;
}
// Non-factory outposts use the same synchronized Archive event as native factory rally points.
DEFINE_HOOK(0x44373D,ActSp_ClickGuardRally,6) {
    auto building=R->ESI<BuildingClass*>();
    auto cell=R->Stack<const CellStruct*>(0x8C);
    if(R->EAX<Action>()!=Action::Move || !needsRallyCommand(building)) return 0;
    if(cell && playable(*cell) && GuardPoints::inRange(building,*cell)) {
        EventClass order(building->Owner->ArrayIndex,EventType::Archive,TargetClass(building),TargetClass(*cell));
        if(EventClass::OutList.Add(order)) VoxClass::Play("EVA_NewRallyPointEstablished");
    }
    return 0x44384E;
}
// Use the factory line renderer for selected guard posts. A Lua order can
// override the guard destination without changing the factory archive target.
namespace {
CellClass* guardLineTarget(BuildingClass* b) {
    if(b->CurrentMission==Mission::Selling || overrides.empty()) return nullptr;
    auto point=overrides.find(b->UniqueID);
    if(point==overrides.end() || !(GuardPoints::eligible(b) || TrainingOrders::enabled(b)) || !GuardPoints::inRange(b,point->second)) return nullptr;
    return MapClass::Instance.TryGetCellAt(point->second);
}
}
DEFINE_HOOK(0x6DAAAA,ActSp_GuardRallyLine,8) {
    if(R->AL()) return 0x6DAAB2; // Continue through the native factory and Phobos checks.
    return guardLineTarget(R->EDI<BuildingClass*>())?0x6DAAC0:0x6DAD45;
}
DEFINE_HOOK(0x6DAB20,ActSp_GuardRallyLineTarget,6) {
    auto b=R->EDI<BuildingClass*>();
    if(b->IsUnitFactory()) return 0;
    auto cell=guardLineTarget(b);
    if(!cell) return 0x6DAD45;
    R->ECX(cell);
    return 0x6DAB26;
}

// Check both the requested cell and the passable cell chosen by SetRallypoint.
// The original procedure also serves undeployment, which must stay unrestricted.
DEFINE_HOOK(0x44386D,ActSp_FactoryRallyRequest,5) {
    auto b=R->ECX<BuildingClass*>();
    auto cell=R->EAX<const CellStruct*>();
    if(cell && !GuardPoints::inRange(b,*cell) && !b->Type->UndeploysInto) return 0x443A72;
    return 0;
}
DEFINE_HOOK(0x44397D,ActSp_FactoryRallyResolved,9) {
    auto b=R->EBP<BuildingClass*>();
    if(!GuardPoints::inRange(b,R->Stack<CellStruct>(0x24)) && !b->Type->UndeploysInto) return 0x443A6E;
    return 0;
}
// Only the execution of the network event changes the guard point, never local mouse input.
DEFINE_HOOK(0x4C6DD3,ActSp_ApplyGuardRally,8) {
    auto owner=R->EDI<TechnoClass*>();
    auto& target=R->ESI<EventClass*>()->Archive.Whom2;
    if(owner->WhatAmI()==AbstractType::Building && owner->CurrentMission!=Mission::Selling &&
       target.m_RTTI==static_cast<unsigned char>(AbstractType::Cell)) {
        if(auto cell=target.As_Cell()) {
            auto b=static_cast<BuildingClass*>(owner);
            if(!GuardPoints::inRange(b,cell->MapCoords) && !b->Type->UndeploysInto &&
               (b->IsUnitFactory() || GuardPoints::eligible(b) || TrainingOrders::enabled(b))) return 0x4C6DE3;
            GuardPoints::set(owner,cell->MapCoords);
        }
    }
    return 0;
}

void ActSp::reset() {
    GuardPoints::clearRanges();
    TurretArc::placementTurns.clear();
    Piercing::reset();
    FireOrigin::reset();
    BuildNodes::reset();
    EntityWalls::reset();
    GuardPoints::clearProfiles();
    overrides.clear();
    GroundGuards::slots.clear();
    BetterGarrison::reset();
    HighPlatforms::reset();
}

void ActSp::forget(DWORD id) {
    TurretArc::placementTurns.erase(id);
    overrides.erase(id);
    GroundGuards::forget(id);
    BetterGarrison::orders.erase(id);
    HighPlatforms::forget(id);
}

bool ActSp::save(IStorage* storage) {
    IStream* stream=nullptr;
    if(FAILED(storage->CreateStream(streamName,STGM_CREATE|STGM_WRITE|STGM_SHARE_EXCLUSIVE,0,0,&stream)))
        return false;
    const bool ok=writePoints(stream);
    stream->Release();
    return ok && HighPlatforms::save(storage) && Piercing::save(storage);
}

bool ActSp::load(IStorage* storage) {
    BuildNodes::reset();
    EntityWalls::reset();
    GuardPoints::clearProfiles();
    BetterGarrison::reset();
    if(!storage || !HighPlatforms::load(storage) || !Piercing::load(storage)) return false;
    IStream* stream=nullptr;
    HRESULT status=storage->OpenStream(streamName,nullptr,STGM_READ|STGM_SHARE_EXCLUSIVE,0,&stream);
    if(status==STG_E_FILENOTFOUND) {
        TurretArc::placementTurns.clear();
        overrides.clear();
        GroundGuards::slots.clear();
        return true;
    }
    const bool ok=SUCCEEDED(status) && readPoints(stream);
    if(stream) stream->Release();
    return ok;
}
