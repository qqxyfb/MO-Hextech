#pragma once
#include "Logistics.h"
#include <FootClass.h>
#include <set>
class InfantryTypeClass;
class BuildingTypeClass;

namespace Logistics {
using Fleet=std::map<int,FootClass*>;
CellClass* adjacentWorkCell(ObjectClass* site,TechnoTypeClass* type,CellStruct from,
    FootClass* carrier,const std::set<int>* zones,const std::set<int>& claimed);
namespace Workers {
void resetRules();
InfantryTypeClass* configure(BuildingTypeClass* post);
void release(Station& station);
void update(BuildingClass* post,Station& station,Fleet& fleet,std::map<int,int>& parents);
}
}
