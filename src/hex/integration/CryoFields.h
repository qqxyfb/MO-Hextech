#pragma once
#include "hex/core/CardSession.h"
#include <algorithm>

namespace hex::runtime {
// Capture ownership and the effect at launch. Never retain a native unit pointer.
struct CryoShot {
    House seat;
    CryoCloud cloud;
    bool mine=false;
    Key mineId=0;
};
inline CryoCloud cryoFor(const Catalog& catalog,const HouseState& owner,const Id& model,
                         const std::vector<Id>& traits) {
    CryoCloud result;
    for(const auto& grant:owner.grants) {
        const auto& c=catalog.at(grant.card);
        if(c.cryo.active() && c.source.matches(model,traits) && c.cryo.duration>result.duration) result=c.cryo;
    }
    return result;
}
struct CryoField {
    CryoShot shot;
    int x,y;
    Frame expire;
    CryoField(CryoShot source,int cx,int cy,Frame frame)
        :shot(source),x(cx),y(cy),expire(frame+1+source.cloud.duration) {}
    bool damageDue(Frame now) const {
        const auto start=expire-shot.cloud.duration;
        return shot.mine && now>=start && now<expire && (now-start)%TicksPerSecond==0;
    }
    bool contains(Frame now,int cx,int cy,bool enemy,bool mobile) const {
        if(!enemy || !mobile || now>=expire || now<expire-shot.cloud.duration) return false;
        const int dx=cx-x,dy=cy-y,r=shot.cloud.radius;
        return dx*dx+dy*dy<=r*r;
    }
};
struct CryoMods {
    int speedBP=10000, takenBP=10000;
    void include(const CryoCloud& cloud,bool infantry) {
        speedBP=std::min(speedBP,cloud.speedBP);
        if(infantry) takenBP=std::max(takenBP,cloud.infantryTakenBP);
    }
};
} // namespace hex::runtime
