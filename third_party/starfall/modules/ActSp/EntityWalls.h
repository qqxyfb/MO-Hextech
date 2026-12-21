#pragma once
#include <GeneralStructures.h>
#include <string>

class AbstractClass;
class BulletClass;
class BuildingClass;
class BuildingTypeClass;
class HouseClass;
class TechnoClass;
class WeaponTypeClass;

namespace EntityWalls {
struct WallRules {
    BuildingTypeClass* segment;
    std::string group;
    int maxGap;
    bool blocksProjectiles;
    bool highWall;
    bool connectionFrames;
};
void reset();
const WallRules* rules(BuildingTypeClass* type);
bool hasBarriers();
struct BlockerRules {
    int height; // terrain levels above the building's base
    bool blockAllied;
    bool blockInviso;
};
const BlockerRules* blockerRules(BuildingTypeClass* type);
bool hasProjectileBlockers();
bool hasInvisoBlockers();
struct BuildingImpact {
    BuildingClass* building=nullptr;
    CoordStruct point{};
    bool physical=false;
    double fraction=1;
};
BuildingImpact instantBeamImpact(TechnoClass* firer,HouseClass* house,const CoordStruct& from,const CoordStruct& to);
HouseClass* firingHouse(BulletClass* bullet);
bool blocksAttack(TechnoClass* shooter,AbstractClass* target,WeaponTypeClass* weapon);
struct ScriptImpact {DWORD id=0; CoordStruct point{}; double multiplier=1; bool shield=false; double fraction=2;};
bool piercingStep(BulletClass* bullet,const CoordStruct& next,const ScriptImpact& hit);
ScriptImpact scriptedImpact(BulletClass* bullet,const CoordStruct& next);
bool applyScriptedImpact(BulletClass* bullet,const ScriptImpact& hit);
void drawPreview(bool complete);
void built(BuildingClass* endpoint);
void redrawNeighbors(BuildingClass* wall);
}
