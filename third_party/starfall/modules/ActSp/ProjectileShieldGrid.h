#pragma once
#include "../../src/ProjectileShield.h"
#include <HouseClass.h>
#include <TechnoClass.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace ProjectileShield {
// Store each provider once, by center. Expand the XY query by the largest
// allowed radius; exact height, entry time and tie breaking stay in the caller.
class ShieldGrid {
    static constexpr int sectorSize=8*256;
    static constexpr int sectors=512/8;
    static constexpr int minimumProviders=24;
    struct Link {int bucket; size_t slot; bool dirty=false;};
    std::array<std::vector<size_t>,sectors*sectors> buckets;
    std::vector<int> used;
    std::vector<Link> links;
    std::vector<std::pair<DWORD,size_t>> holders;
    std::vector<size_t> dirty;
    bool ready=false;
    bool queried=false;
    int reach=0;

    static int sector(int64_t coordinate) {
        return static_cast<int>(std::clamp<int64_t>(coordinate/sectorSize,0,sectors-1));
    }
    static int key(TechnoClass* unit) {
        const auto pos=unit->GetCoords();
        return sector(pos.Y)*sectors+sector(pos.X);
    }
    void attach(size_t index,int key) {
        auto& bucket=buckets[key];
        if(bucket.empty()) used.push_back(key);
        links[index]={key,bucket.size()};
        bucket.push_back(index);
    }
    void rebuild() {
        for(int key:used) buckets[key].clear();
        used.clear();
        dirty.clear();
        links.resize(active.size());
        holders.clear();
        double largest=0;
        for(size_t i=0;i<active.size();++i) {
            auto unit=active[i].unit;
            largest=std::max(largest,active[i].rules.radius);
            holders.emplace_back(unit->UniqueID,i);
            attach(i,key(unit));
        }
        std::sort(holders.begin(),holders.end());
        reach=static_cast<int>(std::ceil(largest*256));
        ready=true;
    }
    void updateMoved() {
        for(size_t index:dirty) {
            auto& link=links[index];
            link.dirty=false;
            const int next=key(active[index].unit);
            if(next==link.bucket) continue;
            auto& old=buckets[link.bucket];
            old[link.slot]=old.back();
            links[old.back()].slot=link.slot;
            old.pop_back();
            attach(index,next);
        }
        dirty.clear();
    }
public:
    void invalidate() {ready=false;queried=false;}
    bool indexed() const {return ready;}
    void moved(DWORD id) {
        auto it=std::lower_bound(holders.begin(),holders.end(),std::pair<DWORD,size_t>{id,0});
        for(;it!=holders.end() && it->first==id;++it) {
            auto index=it->second;
            if(!links[index].dirty) {
                links[index].dirty=true;
                dirty.push_back(index);
            }
        }
    }
    template<class Visit>
    void visit(const CoordStruct& from,const CoordStruct& to,Visit&& visit) {
        if(active.size()>=minimumProviders && queried) {
            const bool current=ready && links.size()==active.size();
            const int padding=current?reach:maxRadiusCells*256;
            const int x0=sector(int64_t(std::min(from.X,to.X))-padding),x1=sector(int64_t(std::max(from.X,to.X))+padding);
            const int y0=sector(int64_t(std::min(from.Y,to.Y))-padding),y1=sector(int64_t(std::max(from.Y,to.Y))+padding);
            if(size_t((x1-x0+1)*(y1-y0+1))<active.size()) {
                if(!current) rebuild();
                else updateMoved();
                for(int y=y0;y<=y1;++y) for(int x=x0;x<=x1;++x)
                    for(auto index:buckets[y*sectors+x]) visit(active[index]);
                return;
            }
        }
        queried=true;
        for(const auto& provider:active) visit(provider);
    }
};

template<class Candidates>
Hit intersectShields(TechnoClass* firer,HouseClass* house,bool instant,const CoordStruct& from,const CoordStruct& to,Candidates&& candidates) {
    Hit best;
    if(!house || from==to) return best;
    const double dx=double(to.X)-from.X,dy=double(to.Y)-from.Y,dz=double(to.Z)-from.Z;
    const double length2=dx*dx+dy*dy+dz*dz;
    candidates([&](const Provider& provider) {
        const auto& [unit,rules]=provider;
        if((instant && !rules.blockInviso) || unit==firer ||
           !unit->IsAlive || unit->Health<=0 || unit->InLimbo || !unit->IsOnMap ||
           !unit->Owner || unit->Owner->IsAlliedWith(house)) return;
        const auto center=unit->GetCoords();
        const double x=double(from.X)-center.X,y=double(from.Y)-center.Y;
        const double z=double(from.Z)-center.Z-rules.heightOffset*Unsorted::LeptonsPerCell;
        const double radius=rules.radius*Unsorted::LeptonsPerCell;
        const double outside=x*x+y*y+z*z-radius*radius;
        const double approach=-(x*dx+y*dy+z*dz);
        if(outside<0 || approach<=0) return;
        const double discriminant=approach*approach-length2*outside;
        if(discriminant<0) return;
        // Equivalent to the smaller quadratic root, stable near the sphere surface.
        const double t=outside/(approach+std::sqrt(discriminant));
        if(t>best.fraction) return;
        if(t==best.fraction && best.guard &&
           (unit->UniqueID>best.guard->UniqueID ||
            (unit==best.guard && rules.damageMultiplier>=best.multiplier))) return;
        best={unit,{int(std::lround(from.X+t*dx)),int(std::lround(from.Y+t*dy)),
                    int(std::lround(from.Z+t*dz))},t,rules.damageMultiplier};
    });
    return best;
}
}
