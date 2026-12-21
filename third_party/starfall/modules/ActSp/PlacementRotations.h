#pragma once
#include <Windows.h>
#include <vector>
class TechnoTypeClass;
class BuildingTypeClass;
class HouseClass;
class EventClass;
class CounterClass;

namespace PlacementRotations {
void clear();
void addParent(TechnoTypeClass* type,TechnoTypeClass* parent);
BuildingTypeClass* rotationParent(BuildingTypeClass* type);
void enableTurretRotation(BuildingTypeClass* type);
void drawTurretDirection();
void addRotations(BuildingTypeClass* type,const std::vector<BuildingTypeClass*>& variants);
void finalize(bool (*hasExplicitROT)(BuildingTypeClass*));
void restoreTurretRates();
bool matches(const TechnoTypeClass* actual,const TechnoTypeClass* required);
const std::vector<const TechnoTypeClass*>& parentsOf(const TechnoTypeClass* actual);
bool wheel(int delta);
bool command(EventClass* event);

// CanBuild and ShouldDisableCameo use native counters. Augment them only for
// the duration of each synchronous query, leaving actual ownership untouched.
class CountScope {
    struct Entry {CounterClass* counter; int index,delta;};
    std::vector<Entry> entries;
    const HouseClass* previous=nullptr;
    bool entered=false;
public:
    static bool needed(const HouseClass* owner);
    explicit CountScope(const HouseClass* owner);
    ~CountScope();
};
}
