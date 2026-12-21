#include "PlacementRotations.h"
#include "BuildNodes.h"
#include "TurretArc.h"
#include "../../src/ConfigText.h"
#include "../../src/ResearchInternal.h"
#include <BuildingClass.h>
#include <InfantryTypeClass.h>
#include <AircraftTypeClass.h>
#include <UnitTypeClass.h>
#include <DisplayClass.h>
#include <FactoryClass.h>
#include <HouseClass.h>
#include <EventClass.h>
#include <Surface.h>
#include <TacticalClass.h>
#include <CellSpread.h>
#include <set>
#include <cmath>

namespace PlacementRotations {
namespace {
using Types=std::vector<BuildingTypeClass*>;
std::map<BuildingTypeClass*,Types> rotations;
std::map<BuildingTypeClass*,BuildingTypeClass*> bases;
std::map<const TechnoTypeClass*,const TechnoTypeClass*> parents;
std::map<const TechnoTypeClass*,std::vector<const TechnoTypeClass*>> ancestry;
const HouseClass* counting=nullptr;
DWORD wheelObject=0;
int remainder=0;
int quarter=0;
std::set<BuildingTypeClass*> rotatingTurrets;
std::map<BuildingTypeClass*,int> inheritedTurretRates;
void applyTurretRate(BuildingClass* building) {
    if(building->PrimaryFacing.ROT.Raw) return;
    auto rate=inheritedTurretRates.find(building->Type);
    if(rate!=inheritedTurretRates.end()) building->PrimaryFacing.SetROT(rate->second);
}
// Encoded in the native Place event, including recordings and network play.
constexpr unsigned turretPlaceTag=0x53545200;
void resetPreview() {wheelObject=0;remainder=0;quarter=0;}
int previewQuarter(const BuildingClass* product) {return product->UniqueID==wheelObject?quarter:0;}
BuildingTypeClass* orientation(BuildingTypeClass* base,int step) {
    auto group=rotations.find(base);
    return group==rotations.end()?base:group->second[step%group->second.size()];
}
struct Alias {AbstractType kind;int from,to;};
std::vector<Alias> aliases;
int index(const TechnoTypeClass* t) {
    switch(t->WhatAmI()) {
    case AbstractType::BuildingType:return static_cast<const BuildingTypeClass*>(t)->ArrayIndex;
    case AbstractType::AircraftType:return static_cast<const AircraftTypeClass*>(t)->ArrayIndex;
    case AbstractType::InfantryType:return static_cast<const InfantryTypeClass*>(t)->ArrayIndex;
    case AbstractType::UnitType:return static_cast<const UnitTypeClass*>(t)->ArrayIndex;
    default:return -1;
    }
}
}
void clear() {
    inheritedTurretRates.clear();
    rotations.clear();bases.clear();parents.clear();ancestry.clear();
    TechnoIdentity::ancestors.clear();aliases.clear();rotatingTurrets.clear();resetPreview();
}
void enableTurretRotation(BuildingTypeClass* type) {rotatingTurrets.insert(type);}
BuildingTypeClass* rotationParent(BuildingTypeClass* type) {
    auto found=bases.find(type);
    return found==bases.end()?nullptr:found->second;
}
DEFINE_HOOK(0x4A8BF0,ActSp_ClearPlacementDirection,6) {
    if(!R->Stack<const CellStruct*>(4)) resetPreview();
    return 0;
}
void addParent(TechnoTypeClass* t,TechnoTypeClass* parent) {parents.emplace(t,parent);}
void addRotations(BuildingTypeClass* base,const Types& variants) {
    auto conflict=[&](auto t){return bases.contains(t) || rotations.contains(t);};
    if(conflict(base) || std::any_of(variants.begin(),variants.end(),[&](auto t){
        return conflict(t) || (parents.contains(t) && parents[t]!=base);
    })) {
        ConfigText::configLog(std::string("[")+base->ID+"] conflicting Placement.Rotations");return;
    }
    auto& list=rotations[base];
    list.push_back(base);
    for(auto t:variants) {list.push_back(t);bases.emplace(t,base);addParent(t,base);}
}
void restoreTurretRates() {
    if(inheritedTurretRates.empty() || ActSp::TurretArc::placementTurns.empty()) return;
    for(auto building:BuildingClass::Array)
        if(ActSp::TurretArc::placementTurns.contains(building->UniqueID)) applyTurretRate(building);
}
void finalize(bool (*hasExplicitROT)(BuildingTypeClass*)) {
    for(auto [variant,base]:bases) {
        if(rotatingTurrets.contains(base) && base->ROT>0 && variant->Turret && !variant->ROT && !hasExplicitROT(variant))
            inheritedTurretRates.emplace(variant,base->ROT);
    }
    restoreTurretRates();
    for(auto [type,parent]:parents) {
        std::set<const TechnoTypeClass*> seen{type};
        std::vector<const TechnoTypeClass*> chain;
        while(parent && seen.insert(parent).second) {
            chain.push_back(parent);
            auto it=parents.find(parent);parent=it==parents.end()?nullptr:it->second;
        }
        if(parent) {ConfigText::configLog(std::string("[")+type->ID+"] cyclic TechnoType.CountsAs");continue;}
        ancestry.emplace(type,chain);
        auto& names=TechnoIdentity::ancestors[ConfigText::lower(type->ID)];
        for(auto t:chain) {
            names.push_back(ConfigText::lower(t->ID));
            aliases.push_back({type->WhatAmI(),index(type),index(t)});
        }
    }
    if(!aliases.empty()) Research::Detail::installBuildLimitChecks();
}
bool matches(const TechnoTypeClass* actual,const TechnoTypeClass* required) {
    if(actual==required) return true;
    auto it=ancestry.find(actual);
    return it!=ancestry.end() && std::find(it->second.begin(),it->second.end(),required)!=it->second.end();
}
const std::vector<const TechnoTypeClass*>& parentsOf(const TechnoTypeClass* actual) {
    static const std::vector<const TechnoTypeClass*> empty;
    auto i=ancestry.find(actual);
    return i==ancestry.end()?empty:i->second;
}
bool wheel(int delta) {
    auto& d=DisplayClass::Instance;
    if((rotations.empty() && rotatingTurrets.empty()) || !d.CurrentBuilding || !d.CurrentBuildingType || !delta) return false;
    auto product=abstract_cast<BuildingClass*>(d.CurrentBuilding);
    if(!product || product->Owner!=HouseClass::CurrentPlayer) return false;
    auto group=rotations.find(product->Type);
    if(group==rotations.end() && !rotatingTurrets.contains(product->Type)) return false;
    if(product->UniqueID!=wheelObject) {resetPreview();wheelObject=product->UniqueID;}
    if(d.CurrentBuildingType!=orientation(product->Type,quarter)) return false;
    remainder+=delta;
    int steps=remainder/WHEEL_DELTA;remainder%=WHEEL_DELTA;
    if(steps) {
        quarter=(quarter+steps%4+4)%4;
        auto type=orientation(product->Type,quarter);
        if(type!=d.CurrentBuildingType) {
            d.CurrentBuildingType=type;
            d.SetActiveFoundation(type->GetFoundationData(false));
        }
    }
    return true;
}
namespace {
using ActSp::TurretArc::Sector;
struct Preview {
    Sector arc;
    int range;
    bool rotating;
    bool limited() const {return range>0 && arc.left+arc.right<65536;}
};
BuildingTypeClass* drawingBase=nullptr;
std::optional<Preview> turretPreview() {
    auto& display=DisplayClass::Instance;
    if(!display.CurrentBuilding || !display.CurrentFoundation_Data) return {};
    auto product=abstract_cast<BuildingClass*>(display.CurrentBuilding);
    auto type=abstract_cast<BuildingTypeClass*>(display.CurrentBuildingType);
    if(!product || !type || !type->Turret) return {};
    auto base=drawingBase?drawingBase:product->Type;
    bool rotating=rotatingTurrets.contains(base);
    int step=rotating?previewQuarter(product):0;
    auto arc=ActSp::TurretArc::placementSector(type,step,rotating);
    if(!rotating && arc.left+arc.right==65536) return {};
    auto weapon=type->Weapon[0].WeaponType;
    return Preview{arc,weapon?weapon->Range:0,rotating};
}
}
// Replace only the pending building's circle. Native indicators for existing
// defenses and support buildings are drawn later in this same routine.
DEFINE_HOOK(0x6DBF74,ActSp_SkipPlacementRangeCircle,7) {
    auto preview=turretPreview();
    return preview && preview->limited()?0x6DBFB3:0;
}
void drawTurretDirection() {
    if(!DSurface::Temp) return;
    auto preview=turretPreview();
    if(!preview) return;
    auto& display=DisplayClass::Instance;
    auto type=static_cast<BuildingTypeClass*>(display.CurrentBuildingType);
    auto anchor=display.CurrentFoundation_CenterCell+display.CurrentFoundation_TopLeftOffset;
    auto cell=MapClass::Instance.TryGetCellAt(anchor);
    if(!cell) return;
    auto origin=cell->GetCoords();
    origin.X+=(type->GetFoundationWidth()-1)*128;
    origin.Y+=(type->GetFoundationHeight(false)-1)*128;
    auto tactical=TacticalClass::Instance;
    auto start=tactical->CoordsToClient(origin).first;
    auto point=[&](int angle,int distance) {
        const double radians=angle*(6.283185307179586/65536.);
        auto pos=origin;
        pos.X+=int(std::lround(std::sin(radians)*distance));
        pos.Y-=int(std::lround(std::cos(radians)*distance));
        return tactical->CoordsToClient(pos).first;
    };
    int xMin=start.X,xMax=start.X,yMin=start.Y,yMax=start.Y;
    auto line=[&](Point2D a,Point2D b) {
        xMin=std::min({xMin,a.X,b.X});xMax=std::max({xMax,a.X,b.X});
        yMin=std::min({yMin,a.Y,b.Y});yMax=std::max({yMax,a.Y,b.Y});
        auto shadowA=a,shadowB=b;
        ++shadowA.Y;++shadowB.Y;
        DSurface::Temp->DrawLineEx(&DSurface::ViewBounds,&shadowA,&shadowB,0);
        DSurface::Temp->DrawLineEx(&DSurface::ViewBounds,&a,&b,RGBClass(255,225,128).ToInt());
    };
    const auto arc=preview->arc;
    if(preview->limited()) {
        const int span=arc.left+arc.right;
        const int begin=arc.center-arc.left;
        auto previous=point(begin,preview->range);
        line(start,previous);
        const int segments=(span+1023)/1024;
        for(int i=1;i<=segments;++i) {
            auto next=point(begin+span*i/segments,preview->range);
            line(previous,next);previous=next;
        }
        if(span) line(previous,start);
    }
    if(preview->rotating) {
        auto end=point(arc.center,256);
        int dx=end.X-start.X,dy=end.Y-start.Y;
        line(start,end);
        line({end.X-dx/3-dy/5,end.Y-dy/3+dx/5},end);
        line({end.X-dx/3+dy/5,end.Y-dy/3-dx/5},end);
    }
    const auto& view=DSurface::ViewBounds;
    xMin=std::max(xMin-1,view.X);xMax=std::min(xMax+1,view.X+view.Width-1);
    yMin=std::max(yMin-1,view.Y);yMax=std::min(yMax+2,view.Y+view.Height-1);
    if(xMin<=xMax && yMin<=yMax) tactical->RegisterDirtyArea({xMin,yMin,xMax-xMin+1,yMax-yMin+1},false);
}
// Modify the RTTI argument before the native constructor queues a map click.
// Phobos can independently extend the outgoing queue at the following capacity check.
DEFINE_HOOK(0x4ABB44,ActSp_EncodeTurretPlacement,6) {
    auto& d=DisplayClass::Instance;
    if(rotatingTurrets.empty() || R->EAX<AbstractType>()!=AbstractType::Building) return 0;
    auto paid=abstract_cast<BuildingClass*>(d.CurrentBuilding);
    if(paid && paid->Owner==HouseClass::CurrentPlayer && rotatingTurrets.contains(paid->Type)) {
        int step=previewQuarter(paid);
        if(d.CurrentBuildingType==orientation(paid->Type,step)) R->EAX(turretPlaceTag+step);
    }
    return 0;
}
// Phobos also draws the paid object's Type. Supply the selected artwork only
// inside the rendering call; the factory keeps the real paid type during simulation.
void draw(void* tactical,bool complete) {
    using Draw=void(__thiscall*)(void*,bool);
    auto native=reinterpret_cast<Draw>(0x6D5030);
    auto& d=DisplayClass::Instance;
    auto variant=abstract_cast<BuildingTypeClass*>(d.CurrentBuildingType);
    auto expected=bases.find(variant);
    auto product=expected!=bases.end()?abstract_cast<BuildingClass*>(d.CurrentBuilding):nullptr;
    if(!product || product->Type!=expected->second) {native(tactical,complete);return;}
    auto saved=product->Type;
    drawingBase=saved;product->Type=variant;native(tactical,complete);product->Type=saved;drawingBase=nullptr;
}
DEFINE_HOOK(0x6D464D,ActSp_DrawRotatedPlacement,9) {draw(R->EBP<void*>(),false);return 0x6D4656;}
DEFINE_HOOK(0x6D46D4,ActSp_RedrawRotatedPlacement,9) {draw(R->EBP<void*>(),true);return 0x6D46DD;}
bool command(EventClass* event) {
    if(event->Type!=EventType::Place) return false;
    const unsigned encoded=static_cast<unsigned>(event->Place.RTTIType);
    const bool turret=(encoded & ~3u)==turretPlaceTag;
    if(!turret && (bases.empty() || (event->Place.RTTIType!=AbstractType::Building &&
                                     event->Place.RTTIType!=AbstractType::BuildingType))) return false;
    auto type=BuildingTypeClass::Array.GetItemOrDefault(event->Place.HeapID);
    auto it=bases.find(type);
    if(!type || (!turret && it==bases.end())) return turret;
    auto owner=HouseClass::Array.GetItemOrDefault(event->HouseIndex);
    if(!owner) return true;
    auto factory=owner->GetPrimaryFactory(AbstractType::BuildingType,false,type->BuildCat);
    if(!factory || !factory->Object || !factory->IsDone()) return true;
    auto original=abstract_cast<BuildingClass*>(factory->Object);
    if(!original || original->Owner!=owner) return true;
    const int step=encoded & 3u;
    if(turret) {
        if(!rotatingTurrets.contains(original->Type) || orientation(original->Type,step)!=type) return true;
    } else {
        if(original->Type==type) return false;
        if(original->Type!=it->second) return true;
    }
    auto anchor=event->Place.Location;
    if(!MapClass::Instance.TryGetCellAt(anchor) || !type->CanPlaceHere(&anchor,owner) ||
       (!type->PlaceAnywhere && !BuildNodes::orderProximity(type,owner,anchor))) return true;
    // Swap only on the synchronized command. Local preview never allocates a game object.
    const bool replace=type!=original->Type;
    auto variant=replace?static_cast<BuildingClass*>(type->CreateObject(owner)):original;
    if(!variant) return true;
    variant->Value=original->Value;
    factory->Object=variant;
    using Place=bool(__thiscall*)(HouseClass*,AbstractType,int,bool,const CellStruct*);
    // The heap index identifies the purchased cameo for native queue cleanup.
    // The object above supplies the actual placed building and its foundation.
    reinterpret_cast<Place>(0x4FB0E0)(owner,turret?AbstractType::Building:event->Place.RTTIType,original->Type->ArrayIndex,false,&anchor);
    // A successful native handoff can destroy the factory queue itself.
    if(variant->IsOnMap && !variant->InLimbo) {
        if(turret && type->Turret) {
            applyTurretRate(variant);
            ActSp::TurretArc::placed(variant,step);
        }
        if(owner==HouseClass::CurrentPlayer) {
            auto& display=DisplayClass::Instance;
            // Q/W can still hold the originally paid object after the factory
            // handed off its variant. Retire only this completed placement.
            original->ClearSidebarTabObject();
            if(replace) variant->ClearSidebarTabObject();
            if(display.CurrentBuildingCopy==original || display.CurrentBuildingCopy==variant) {
                display.CurrentBuildingCopy=nullptr;
                display.CurrentBuildingTypeCopy=nullptr;
                display.CurrentFoundationCopy_Data=nullptr;
            }
            if(display.CurrentBuilding==original || display.CurrentBuilding==variant) {
                display.SetActiveFoundation(nullptr);
                display.CurrentBuilding=nullptr;
                display.CurrentBuildingType=nullptr;
            }
        }
        if(replace) original->UnInit();
    }
    else if(replace) {factory->Object=original;variant->UnInit();}
    return true;
}
bool CountScope::needed(const HouseClass* owner) {return owner && !aliases.empty() && counting!=owner;}
CountScope::CountScope(const HouseClass* owner) {
    if(!needed(owner)) return;
    entered=true;previous=counting;counting=owner;
    auto h=const_cast<HouseClass*>(owner);
    // Snapshot contributions before updating any parent, including for chains.
    for(auto a:aliases) {
        if(a.from<0 || a.to<0) continue;
        auto add=[&](CounterClass& c) {
            int delta=c.GetItemCount(a.from);
            if(delta && c.EnsureItem(a.to)) entries.push_back({&c,a.to,delta});
        };
        switch(a.kind) {
        case AbstractType::BuildingType:add(h->ActiveBuildingTypes);add(h->OwnedBuildingTypes);add(h->FactoryProducedBuildingTypes);break;
        case AbstractType::UnitType:add(h->ActiveUnitTypes);add(h->OwnedUnitTypes);add(h->FactoryProducedUnitTypes);break;
        case AbstractType::InfantryType:add(h->ActiveInfantryTypes);add(h->OwnedInfantryTypes);add(h->FactoryProducedInfantryTypes);break;
        case AbstractType::AircraftType:add(h->ActiveAircraftTypes);add(h->OwnedAircraftTypes);add(h->FactoryProducedAircraftTypes);break;
        }
    }
    for(auto e:entries) e.counter->Items[e.index]+=e.delta;
}
CountScope::~CountScope() {
    if(!entered) return;
    for(auto e:entries) e.counter->Items[e.index]-=e.delta;
    counting=previous;
}
// The native tech-tree prediction also tests explicit lists of building types.
DEFINE_HOOK(0x5053B2,ActSp_BuildingPrerequisiteIdentity,8) {
    return matches(*R->EAX<BuildingTypeClass**>(),R->EDX<BuildingTypeClass*>())?0x505459:0x5053BA;
}
DEFINE_HOOK(0x505443,ActSp_GenericPrerequisiteIdentity,8) {
    auto list=R->EDX<BuildingTypeClass**>();
    if(matches(*list,R->EAX<BuildingTypeClass*>())) return 0x505459;
    R->ECX(R->ECX<int>()+1);R->EDX(list+1);
    return 0x50544B;
}
}
