#pragma once
#include <BuildingClass.h>
#include <LocomotionClass.h>
#include <MapClass.h>
#include <TargetClass.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_set>
#include <vector>

namespace Piercing::Targets {
// Only active while a piercing flight uses local queries. Rebuilt after loading.
struct TargetCoverage {
    bool active=false;
    std::unordered_set<DWORD> dirty,offGrid;

    static bool indexed(TechnoClass* unit) {
        if(!unit->IsOnMap || unit->InLimbo) return false;
        if(unit->WhatAmI()==AbstractType::Building) {
            auto building=static_cast<BuildingClass*>(unit);
            const auto anchor=building->GetMapCoords();
            for(auto offset=building->GetFoundationData(false);offset && *offset!=CellStruct{0x7fff,0x7fff};++offset) {
                const int x=anchor.X+offset->X,y=anchor.Y+offset->Y;
                if(x<0 || x>=512 || y<0 || y>=512) return false;
                auto cell=MapClass::Instance.TryGetCellAt(CellStruct{short(x),short(y)});
                if(!cell || cell->GetBuilding()!=building) return false;
            }
            return true;
        }
        // Flight locomotors may update coordinates without replacing ground links.
        if(unit->WhatAmI()==AbstractType::Aircraft || unit->GetTechnoType()->Locomotor==LocomotionClass::CLSIDs::Jumpjet) return false;
        const auto pos=unit->GetCoords();
        if(pos.X<0 || pos.X>=512*256 || pos.Y<0 || pos.Y>=512*256) return false;
        auto cell=MapClass::Instance.TryGetCellAt(pos);
        if(cell) for(auto head:{cell->FirstObject,cell->AltObject})
            for(auto obj=head;obj;obj=obj->NextObject) if(obj==unit) return true;
        return false;
    }

    static TechnoClass* resolve(DWORD id) {
        TargetClass ref;
        ref.m_ID=id;
        ref.m_RTTI=static_cast<unsigned char>(AbstractType::Abstract);
        return ref.As_Techno();
    }
    void refresh() {
        if(!active) {
            active=true;
            for(auto unit:TechnoClass::Array)
                if(unit && !indexed(unit)) offGrid.insert(unit->UniqueID);
        } else {
            for(auto id:dirty) {
                auto unit=resolve(id);
                if(unit && !indexed(unit)) offGrid.insert(id);
                else offGrid.erase(id);
            }
            dirty.clear();
        }
    }
};
inline TargetCoverage coverage;

template<class Visit>
void visitTargets(const std::array<double,3>& start,const std::array<double,3>& delta,double end,double radius,Visit visit) {
    auto bounds=[&](int axis) {
        const double last=start[axis]+delta[axis]*end;
        return std::pair{std::min(start[axis],last)-radius,std::max(start[axis],last)+radius};
    };
    const auto [minX,maxX]=bounds(0);
    const auto [minY,maxY]=bounds(1);
    // Both sides of an exact cell boundary can contain a touching foundation.
    auto firstCell=[](double v){return int(std::clamp(std::ceil(v/256)-1,0.0,512.0));};
    auto lastCell=[](double v){return int(std::clamp(std::floor(v/256),-1.0,511.0));};
    const int left=firstCell(minX),right=lastCell(maxX),top=firstCell(minY),bottom=lastCell(maxY);
    const size_t area=std::max(0,right-left+1)*std::max(0,bottom-top+1);
    auto all=[&] {for(auto unit:TechnoClass::Array) if(unit) visit(unit);};
    const size_t total=TechnoClass::Array.Count;
    if(area>=total) {all();return;}
    coverage.refresh();
    if(area+coverage.offGrid.size()>=total) {all();return;}

    std::vector<TechnoClass*> local;
    for(int y=top;y<=bottom;++y) for(int x=left;x<=right;++x) {
        auto cell=MapClass::Instance.TryGetCellAt(CellStruct{short(x),short(y)});
        if(!cell) continue;
        if(auto building=cell->GetBuilding()) local.push_back(building);
        for(auto head:{cell->FirstObject,cell->AltObject}) for(auto obj=head;obj;obj=obj->NextObject)
            if((obj->AbstractFlags & AbstractFlags::Techno)!=AbstractFlags::None) local.push_back(static_cast<TechnoClass*>(obj));
    }
    for(auto id:coverage.offGrid) {
        auto unit=TargetCoverage::resolve(id);
        if(!unit || unit->InLimbo || !unit->IsOnMap) continue;
        // Outside the map, mobile targets can still touch a round at the edge.
        // Use their actual coordinates, not the clamped cell rectangle.
        if(unit->WhatAmI()!=AbstractType::Building) {
            const auto pos=unit->GetCoords();
            if(pos.X<minX || pos.X>maxX || pos.Y<minY || pos.Y>maxY) continue;
        }
        local.push_back(unit);
    }
    std::sort(local.begin(),local.end(),[](auto a,auto b){return a->UniqueID<b->UniqueID;});
    local.erase(std::unique(local.begin(),local.end()),local.end());
    for(auto unit:local) visit(unit);
}
}
