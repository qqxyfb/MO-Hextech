#pragma once
#include <optional>
#include <string>
#include <Windows.h>
#include <map>

class AbstractClass;
class BuildingClass;
class BuildingTypeClass;
class TechnoClass;
class TechnoTypeClass;

namespace ActSp::TurretArc {
struct Sector {int center,left,right;};
extern std::map<DWORD,int> placementTurns;
Sector placementSector(BuildingTypeClass* type,int quarter,bool useParent);
void placed(BuildingClass* building,int quarter);
void reset();
bool configured(TechnoTypeClass* type);
void configure(TechnoTypeClass* type, const std::optional<std::string>& rest,
    const std::optional<std::string>& limits, const std::optional<std::string>& action);
bool outside(TechnoClass* unit, AbstractClass* target);
}
