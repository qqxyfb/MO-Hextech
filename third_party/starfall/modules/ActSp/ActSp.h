#pragma once

#include <Windows.h>

struct IStorage;
class TechnoClass;

class BuildingClass;
class FootClass;
class CellClass;
namespace TrainingOrders {
bool entryCell(const FootClass*,const CellClass*);
bool any();
bool enabled(BuildingClass* host);
bool allowed(FootClass* unit,BuildingClass* host);
}

namespace ActSp {
namespace AirShrapnel { extern bool enabled; }
void reset();
void tick();
void forget(DWORD id);
void stopOrder(TechnoClass* unit,void (*clearWeaponLocks)(TechnoClass*));
bool save(IStorage* storage);
bool load(IStorage* storage);
}
