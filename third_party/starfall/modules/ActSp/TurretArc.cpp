#include "TurretArc.h"
#include "DirectControl.h"
#include "PlacementRotations.h"
#include "../../src/ConfigText.h"
#include <BuildingClass.h>
#include <UnitClass.h>
#include <algorithm>
#include <charconv>
#include <unordered_map>

namespace ActSp::TurretArc {
std::map<DWORD,int> placementTurns;
namespace {
constexpr int circle = 65536;
constexpr int half = circle / 2;
enum class Action { Clear, Block, Turn };
struct Arc {
    int rest = 0, left = half, right = half;
    Action action = Action::Clear;
    bool full() const { return left + right == circle; }
};
std::unordered_map<TechnoTypeClass*, Arc> arcs;

bool degrees(std::string value, int max, int& raw) {
    value = ConfigText::trim(value);
    int n = 0;
    auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), n);
    if(error != std::errc{} || end != value.data() + value.size() || n < 0 || n > max) return false;
    raw = ((n * circle + 180) / 360) % circle;
    return true;
}
const Arc* findType(TechnoTypeClass* type) {
    auto it = arcs.find(type);
    return it == arcs.end() ? nullptr : &it->second;
}
const Arc* find(TechnoClass* unit) {
    if(arcs.empty() || !unit) return nullptr;
    if(auto arc=findType(unit->GetTechnoType())) return arc;
    if(unit->WhatAmI()==AbstractType::Building && placementTurns.contains(unit->UniqueID))
        return findType(PlacementRotations::rotationParent(static_cast<BuildingClass*>(unit)->Type));
    return nullptr;
}
int center(TechnoClass* unit, const Arc& arc) {
    if(unit->WhatAmI()==AbstractType::Unit) return arc.rest+unit->PrimaryFacing.Current().Raw;
    auto turn=placementTurns.find(unit->UniqueID);
    return arc.rest+(turn==placementTurns.end()?0:turn->second*0x4000);
}
int aimDirection(TechnoClass* unit, AbstractClass* target) {
    // Building missions use the actual turret mount offset. The native method
    // also accepts a cell for force-fire and reads its AbstractClass coordinates.
    if(unit->WhatAmI() == AbstractType::Building)
        return static_cast<BuildingClass*>(unit)->FireAngleTo(reinterpret_cast<ObjectClass*>(target)).Raw;
    return unit->GetTargetDirection(target).Raw;
}
// Represent directions on the allowed interval before walking along it. This
// keeps a wide arc from taking a shorter route through its excluded sector.
int relative(int direction, int origin, const Arc& arc) {
    int d = static_cast<short>(direction - origin);
    return d == -half && arc.left != half ? half : d;
}
int nearest(int d, const Arc& arc) {
    if(d >= -arc.left && d <= arc.right) return d;
    int toLeft = std::abs(static_cast<short>(d + arc.left));
    int toRight = std::abs(static_cast<short>(d - arc.right));
    return toLeft <= toRight ? -arc.left : arc.right;
}
bool blocked(TechnoClass* unit, AbstractClass* target, const Arc& arc) {
    if(!target || arc.full()) return false;
    int d = relative(aimDirection(unit, target), center(unit, arc), arc);
    // Native atan truncates cardinal directions by up to one binary angle unit.
    return std::abs(static_cast<short>(d - nearest(d, arc))) > 1;
}
void direct(FacingClass& facing, int value) {
    facing.DesiredFacing = facing.StartFacing = DirStruct(value);
    facing.RotationTimer.Stop();
}
void rotate(TechnoClass* unit, FacingClass& facing, const Arc& arc, const DirStruct* cursor=nullptr) {
    if(unit->IsUnderEMP() || unit->Deactivated || unit->InLimbo) return;
    const int origin = center(unit, arc);
    int desired = 0;
    if(cursor) desired=nearest(relative(cursor->Raw,origin,arc),arc);
    else if(auto target = unit->Target) {
        const int aim = aimDirection(unit, target);
        const int d = relative(aim, origin, arc);
        desired = nearest(d, arc);
        if(std::abs(static_cast<short>(d - desired)) <= 1) {
            // Some native voxel turrets require an exact raw facing to fire.
            desired = d;
        } else {
            if(arc.action == Action::Clear) {
                unit->SetTarget(nullptr);
                desired = 0;
            } else if(arc.action == Action::Turn && unit->WhatAmI() == AbstractType::Unit) {
                auto vehicle = static_cast<UnitClass*>(unit);
                if(!vehicle->Destination && !vehicle->IsImmobilized && !vehicle->Deployed &&
                   !vehicle->Deploying && !vehicle->Undeploying && vehicle->Type->Speed > 0 &&
                   vehicle->CurrentMission != Mission::Move && vehicle->CurrentMission != Mission::QMove &&
                   vehicle->Locomotor && !vehicle->Locomotor->Is_Moving())
                    vehicle->Locomotor->Do_Turn(DirStruct(aim - arc.rest - desired));
            }
        }
    }
    const int current = relative(facing.Current().Raw, origin, arc);
    const int start = nearest(current, arc);
    if(start != current) direct(facing, origin + start);
    int travel = desired - start;
    // Native facing interpolation always takes the shorter route. A waypoint
    // inside the arc keeps that interpolation on the legal side of a wide arc.
    if(!arc.full()) travel = std::clamp(travel, -half + 1, half - 1);
    facing.SetDesired(DirStruct(origin + start + travel));
}
}

void reset() { arcs.clear(); }
Sector placementSector(BuildingTypeClass* type,int quarter,bool useParent) {
    auto arc=findType(type);
    if(!arc && useParent) arc=findType(PlacementRotations::rotationParent(type));
    return {quarter*0x4000+(arc?arc->rest:0),arc?arc->left:half,arc?arc->right:half};
}
void placed(BuildingClass* building,int quarter) {
    placementTurns[building->UniqueID]=quarter;
    direct(building->PrimaryFacing,placementSector(building->Type,quarter,true).center);
}
// Mission_Construction applies StartFacing again after the buildup. Override
// the final facing operand here, after both the native and Phobos lookups.
DEFINE_HOOK(0x449B04,ActSp_CompleteRotatedTurret,6) {
    auto building=R->ESI<BuildingClass*>();
    auto it=placementTurns.find(building->UniqueID);
    if(it!=placementTurns.end()) R->CX(static_cast<WORD>(placementSector(building->Type,it->second,true).center));
    return 0;
}
bool configured(TechnoTypeClass* type) { return arcs.contains(type); }
void configure(TechnoTypeClass* type, const std::optional<std::string>& rest,
               const std::optional<std::string>& limits, const std::optional<std::string>& action) {
    arcs.erase(type);
    if(!type->Turret || (!rest && !limits && !action)) return;
    Arc arc;
    auto invalid = [&](const char* key) {
        ConfigText::configLog(std::string("[") + type->ID + "] invalid " + key + ", turret arc disabled");
    };
    if(rest && !degrees(*rest, 360, arc.rest)) return invalid("Turret.DefaultAngle");
    if(limits) {
        auto comma = limits->find(',');
        if(comma == std::string::npos || !degrees(limits->substr(0, comma), 180, arc.left) ||
           !degrees(limits->substr(comma + 1), 180, arc.right)) return invalid("Turret.Angle");
    }
    if(action) {
        auto name = ConfigText::lower(ConfigText::trim(*action));
        if(name == "turn") arc.action = Action::Turn;
        else if(name == "block") arc.action = Action::Block;
        else if(name != "clear") return invalid("Turret.Action");
    }
    if(rest || limits) arcs.emplace(type, arc);
}
bool outside(TechnoClass* unit, AbstractClass* target) {
    auto arc = find(unit);
    return arc && blocked(unit, target, *arc);
}
DEFINE_HOOK(0x736997, ActSp_UnitTurretArc, 6) {
    auto unit = R->ESI<UnitClass*>();
    auto arc = find(unit);
    if(!DirectControl::facing.empty() && DirectControl::facing.contains(unit->UniqueID)) {
        const auto& cursor=DirectControl::facing.at(unit->UniqueID);
        if(arc) rotate(unit,unit->SecondaryFacing,*arc,&cursor);
        else unit->SecondaryFacing.SetDesired(cursor);
    } else if(arc) rotate(unit,unit->SecondaryFacing,*arc);
    else return 0;
    unit->TurretIsRotating = unit->SecondaryFacing.IsRotating();
    return 0x736C09;
}
DEFINE_HOOK(0x43FE8E, ActSp_BuildingTurretArc, 6) {
    auto building = R->ESI<BuildingClass*>();
    if(auto arc = find(building); arc && building->CurrentMission != Mission::Construction &&
       building->CurrentMission != Mission::Selling) rotate(building, building->PrimaryFacing, *arc);
    return 0;
}
// An idle defensive building can pick a random facing between AI updates.
DEFINE_HOOK(0x442A41, ActSp_BuildingArcIdle, 6) {
    auto building=R->ESI<BuildingClass*>();
    return find(building) || placementTurns.contains(building->UniqueID) ? 0x442A95 : 0;
}
DEFINE_HOOK(0x6F7E11, ActSp_ClearArcAcquire, 10) {
    auto unit = R->EDI<TechnoClass*>();
    auto arc = find(unit);
    return arc && arc->action == Action::Clear && blocked(unit, R->ESI<AbstractClass*>(), *arc) ? 0x6F894F : 0;
}
// Mission_Attack also writes (and sometimes snaps) the building turret.
// Let its mission bookkeeping run while the arc owns the horizontal facing.
DEFINE_HOOK(0x44AF3C, ActSp_BuildingAim, 8) {
    return find(R->ESI<BuildingClass*>()) ? 0x44AF44 : 0;
}
DEFINE_HOOK(0x44B0AC, ActSp_BuildingSnap, 6) {
    return find(R->ESI<BuildingClass*>()) ? 0x44B0B8 : 0;
}
DEFINE_HOOK_AGAIN(0x44B1F8, ActSp_BuildingTrack, 7)
DEFINE_HOOK_AGAIN(0x44B1A1, ActSp_BuildingTrack, 7)
DEFINE_HOOK(0x44B168, ActSp_BuildingTrack, 7) {
    return find(R->ESI<BuildingClass*>()) ? R->Origin() + 12 : 0;
}
}
