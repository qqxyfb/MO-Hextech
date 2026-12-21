#pragma once
#include <GeneralStructures.h>
class BuildingTypeClass;
class HouseClass;
namespace BuildNodes {
bool orderProximity(BuildingTypeClass* type,HouseClass* house,CellStruct origin);
void reset();
}
