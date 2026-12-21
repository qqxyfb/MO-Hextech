#pragma once
#include "GroundGuards.h"

namespace GroundDocks {
int berthCount(BuildingClass* post);
CellClass* berthCell(BuildingClass* post,int index);
CellClass* acquire(BuildingClass* post,FootClass* unit);
FootClass* spawn(BuildingClass* post,TechnoTypeClass* type);
bool update(BuildingClass* post,FootClass* unit,GroundGuards::Slot& slot,CellClass* station,DWORD frame);
}
