#pragma once
#include <MapClass.h>
#include <algorithm>
#include <vector>

class TerrainTypeClass;

namespace SpawnSite {
bool terrain(TerrainTypeClass* type,const CoordStruct& destination,int radius);
template<class Place>
bool find(const CoordStruct& location,int radius,Place place) {
    auto& map=MapClass::Instance;
    const auto center=CellClass::Coord2Cell(location);
    if(center.X<0 || center.Y<0 || center.X>=512 || center.Y>=512 || !map.IsWithinUsableArea(center,false)) return false;
    if(place(center)) return true;
    if(radius==0) return false;
    std::vector<CellStruct> offsets;
    for(int y=-radius;y<=radius;++y) for(int x=-radius;x<=radius;++x)
        if((x || y) && x*x+y*y<=radius*radius) offsets.push_back({static_cast<short>(x),static_cast<short>(y)});
    // Nearest anchor first; ties use Y, then X. No local UI state or RNG is used
    // to choose a site, so peers resolve simultaneous results identically.
    std::sort(offsets.begin(),offsets.end(),[](CellStruct a,CellStruct b) {
        const int da=a.X*a.X+a.Y*a.Y,db=b.X*b.X+b.Y*b.Y;
        return da!=db?da<db:a.Y!=b.Y?a.Y<b.Y:a.X<b.X;
    });
    for(auto offset:offsets) {
        CellStruct anchor{static_cast<short>(center.X+offset.X),static_cast<short>(center.Y+offset.Y)};
        if(place(anchor)) return true;
    }
    return false;
}
}
