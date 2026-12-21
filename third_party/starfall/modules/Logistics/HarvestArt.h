#pragma once
class FootClass;
class UnitTypeClass;
class InfantryClass;
namespace Logistics {struct Trip;}
namespace Logistics::HarvestArt {
void configure(UnitTypeClass* type);
void resetRules();
void clear();
void restore();
void begin(FootClass* worker,Trip& trip);
void tick();
int shovelFrame(InfantryClass* worker,int frameCount,unsigned ticksPerFrame);
bool any();
void draw();
}
