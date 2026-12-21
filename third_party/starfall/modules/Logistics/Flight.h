#pragma once
#include <FootClass.h>
#include <JumpjetLocomotionClass.h>
#include <CellClass.h>
#include <MapClass.h>

namespace Logistics::Flight {
inline bool usesJumpjet(TechnoTypeClass* type) {
    return type->Locomotor==LocomotionClass::CLSIDs::Jumpjet;
}
inline JumpjetLocomotionClass* motor(FootClass* unit) {
    return unit->Locomotor?locomotion_cast<JumpjetLocomotionClass*>(unit->Locomotor):nullptr;
}
inline bool canStop(CellClass* cell,TechnoTypeClass* type,FootClass* unit) {
    if(!cell || !MapClass::Instance.IsWithinUsableArea(cell->MapCoords,false) || cell->GetBuilding() || cell->GetTerrain(false) ||
       (cell->Jumpjet && cell->Jumpjet!=unit)) return false;
    for(auto other=cell->GetContent();other;other=other->NextObject)
        if(other!=unit && other->IsAlive && !other->InLimbo && (other->AbstractFlags&AbstractFlags::Techno)!=AbstractFlags::None) return false;
    return type->BalloonHover || (!cell->ContainsBridge() &&
        cell->IsClearToMove(SpeedType::Track,true,true,-1,MovementZone::Normal,-1,false));
}
inline bool settled(FootClass* unit) {
    auto jet=motor(unit);
    if(!jet || jet->Is_Piggybacking()) return false;
    return (jet->State==JumpjetLocomotionClass::Grounded && !unit->IsInAir()) ||
        (unit->GetTechnoType()->BalloonHover && jet->State==JumpjetLocomotionClass::Hovering);
}
}
