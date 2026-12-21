#pragma once
#include <climits>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>
class TechnoClass;
class BuildingClass;
class FootClass;

namespace Logistics {
struct Bin {
    int stock=0;
    bool ordering=false;
};
struct WorkerSlot { int id=0; uint32_t ready=0; };
struct Station {
    std::vector<WorkerSlot> workers;
    int workerHouse=-1;
    std::map<std::string,Bin> bins;
};
struct Trip {
    int home=0, source=0, berth=0, departing=0;
    std::string item;
    int units=0;
    bool loaded=false;
    int collected=0, harvestCell=-1;
    uint32_t harvestDue=0;
    int artCell=-1,waitCell=-1;
    uint32_t artStart=0;
    int blocked=0, bestDistance=INT_MAX, avoid=0, retry=0;
};
extern std::map<int,Station> stations;
extern std::map<int,Trip> trips;
void readRules();
void readItems();
bool knownItem(const std::string& key);
std::optional<int> cargoCount(int objectId,const std::string& key);
bool changeCargo(TechnoClass* unit,const std::string& key,int delta);
void reset();
void tick();
void restoreHarvesters();
void draw();
bool canCross(BuildingClass* building,FootClass* unit);
const wchar_t* hover(TechnoClass* unit,const wchar_t* name);
}
