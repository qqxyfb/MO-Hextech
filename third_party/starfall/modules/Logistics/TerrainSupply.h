#pragma once
#include <TerrainClass.h>
#include <map>
#include <set>
#include <string>
class UnitClass;
class CellClass;

namespace Logistics {
int quantity(const std::string& section,const std::string& key,int fallback=0);
namespace TerrainSupply {
using Sources=std::map<int,TerrainClass*>;
void readRules(const std::map<std::string,std::string>& items);
void reset();
Sources collect();
int framesPerItem(TerrainClass* source);
bool finishIfEmpty(TerrainClass* source);
}
}
