#pragma once
#include <string>
class AbstractClass;
class TechnoClass;
class UnitClass;
class WeaponTypeClass;

namespace ActSp::RockerPitch {
void reset();
void readRules();
void bind(WeaponTypeClass* weapon,const std::string& value,const std::string& travel={});
void onShot(TechnoClass* firer,WeaponTypeClass* weapon,AbstractClass* target);
void expire();
struct Recoil {float angle,travel; double x,y;};
Recoil current(UnitClass* vehicle);
}
