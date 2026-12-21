#pragma once
#include <TechnoClass.h>
#include <string>
class BuildingTypeClass;

namespace GuardPoints {
void clearProfiles();
void clearRanges();
void configureRange(BuildingTypeClass* type,const std::string& raw);
bool inRange(BuildingClass* building,CellStruct cell);
void drawRanges();
bool blockedSelection(CellStruct cell);
bool airGuard(TechnoClass* owner);
bool eligible(TechnoClass* owner);
bool set(TechnoClass* owner,CellStruct cell);
CellStruct station(TechnoClass* owner,CellStruct fallback);
TechnoClass* findTarget(TechnoClass* guard,CellClass* point,int radius);
}
