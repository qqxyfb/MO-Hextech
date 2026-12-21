#pragma once
#include <GeneralStructures.h>
#include <string>
class BuildingTypeClass;
class HouseClass;

namespace PlacementExclusion {
void clear();
void configure(BuildingTypeClass* type,const std::string& range,const std::string& types,const std::string& houses,const std::string& image);
bool blocked(BuildingTypeClass* type,HouseClass* house,CellStruct anchor);
void draw();
}
