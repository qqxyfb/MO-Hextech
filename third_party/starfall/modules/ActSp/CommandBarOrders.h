#pragma once
#include <GeneralStructures.h>
#include <string>
#include <map>
#include <vector>
class TechnoClass;
class HouseClass;
namespace CommandBarOrders {
enum EnterKind : unsigned {Transport=1, Garrison=2, TankBunker=4, Absorb=8};
constexpr unsigned allEntryKinds=Transport|Garrison|TankBunker|Absorb;
inline unsigned parseEntryKinds(const std::vector<std::string>& names) {
    unsigned mask=0;
    for(const auto& name:names) {
        if(name=="transport") mask|=Transport;
        else if(name=="garrison") mask|=Garrison;
        else if(name=="tankbunker") mask|=TankBunker;
        else if(name=="absorb") mask|=Absorb;
        else return 0;
    }
    return mask;
}
struct Entry {
    std::string id,button,image;
    bool explicitImage;
    int radius;
    unsigned enterKinds;
    std::wstring tooltip;
};
inline std::vector<Entry> entries;
// Local UI layout. The synchronized order index always comes from entries.
inline std::map<std::string,int> listedSlots;
inline constexpr unsigned eventTag=0x534F0000u;
bool eligible(TechnoClass* unit,HouseClass* owner,unsigned enterKinds);
bool execute(int sender,unsigned index,int object,CellStruct center);
}
