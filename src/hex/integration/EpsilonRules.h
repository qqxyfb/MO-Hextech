#pragma once
#include "hex/core/CardSession.h"
#include <algorithm>
#include <array>
#include <string_view>
#include <vector>

namespace hex::epsilon {
// Pure frame-based clock for card-provided stillness stealth. Task animations
// (mining, repairing, deploying, healing) do not affect it; only displacement does.
struct StillClock {
    int still=0, moving=0;
    bool active=false;
    void reset() { still=0;moving=0;active=false; }
    // Returns 1 when this source starts, -1 when it ends, 0 otherwise.
    int step(bool moved,int enterTicks,int leaveTicks) {
        enterTicks=std::max(1,enterTicks);leaveTicks=std::max(1,leaveTicks);
        if(moved) {moving=std::min(leaveTicks,moving+1);still=0;}
        else {moving=0;still=std::min(enterTicks,still+1);}
        if(!active && still>=enterTicks) {active=true;still=0;moving=0;return 1;}
        if(active && moving>=leaveTicks) {active=false;still=moving=0;return -1;}
        return 0;
    }
};
inline std::vector<int> mindShares(int pool,std::size_t count) {
    std::vector<int> out(count,0);
    if(pool<=0 || !count) return out;
    const int base=pool/int(count),rem=pool%int(count);
    for(std::size_t i=0;i<count;++i) out[i]=base+(int(i)<rem?1:0);
    return out;
}
inline int mindUnabsorbed(const std::vector<int>& shares,const std::vector<int>& absorbed,const std::vector<bool>& died) {
    int rest=0;
    for(std::size_t i=0;i<shares.size();++i) {
        if(!died[i]) continue;
        const int lost=std::clamp(i<absorbed.size()?absorbed[i]:0,0,shares[i]);
        rest+=shares[i]-lost;
    }
    return rest;
}
} // namespace hex::epsilon

namespace hex::epsilon {
inline bool country(std::string_view name) {
    return name=="PsiCorps" || name=="ScorpionCell" || name=="Headquaters";
}
inline bool card(std::string_view id) {
    return id.rfind("HX_E_",0)==0 || id.rfind("HX_EP_",0)==0 ||
           id.rfind("HX_ES_",0)==0 || id.rfind("HX_EH_",0)==0;
}
inline int omegaSlot(std::string_view id) {
    return id=="HXOmegaBlast"?0:id=="HXOmegaStorm"?1:-1;
}
// One sidebar slot per power. Prefer a ready Libra, then the shortest wait.
// Break ties by synchronized object ID, independent of enumeration order.
struct OmegaChoice {
    Key caster=0;
    Frame due=0;
    void consider(Key id,Frame readyAt,Frame now) {
        const Frame next=readyAt>now?readyAt:0;
        if(!caster || next<due || (next==due && id<caster)) {
            caster=id;
            due=next;
        }
    }
};
inline bool adept(std::string_view id) {return id=="YURI" || id=="YURIPR";}
inline bool controller(std::string_view id) {return id=="YURIPR" || id=="MIND" || id=="YAPSYT";}
inline bool tower(std::string_view id) {return id=="YAHADE" || id=="YARAIL";}
inline bool shadow(std::string_view id) {return id=="SHADOW" || id=="SHADOWF";}
inline bool trike(std::string_view id) {return id=="TRIKE" || id=="TRIKE2";}
inline bool colossus(std::string_view id) {return id=="DEVO" || id=="DEVOD";}
inline bool license(std::string_view id) {return id=="YURIX" || id=="RHAD" || id=="HEPH";}
inline int scale(int n,int bp) {
    return int(std::clamp<std::int64_t>((std::int64_t(n)*bp+5000)/10000,0,2147483647));
}
enum Layer { Beast, Clone, Control, Rage, Drop, Hijack, Mine, Barrier, Fortress, Hunt, Count=Hunt+5 };
struct Shields {
    struct Slot {int hp=0;Frame end=0;};
    std::array<Slot,Count> slots{};
    int total() const {int sum=0;for(const auto& x:slots) sum+=x.hp;return sum;}
    void expire(Frame now) {for(auto& x:slots) if(x.end && x.end<=now) x={};}
    void grant(Layer which,int hp,Frame end=0,int limit=5) {
        auto* dst=&slots[which];
        if(which==Hunt) for(int i=Hunt;i<Hunt+std::clamp(limit,1,5);++i)
            if(!slots[i].hp || slots[i].end<dst->end) dst=&slots[i];
        *dst={hp,end};
    }
    int absorb(int damage) {
        while(damage>0) {
            Slot* next=nullptr;
            for(auto& x:slots) if(x.hp>0 && (!next || (x.end && (!next->end || x.end<next->end)))) next=&x;
            if(!next) break;
            const int used=std::min(next->hp,damage);
            next->hp-=used;
            damage-=used;
        }
        return damage;
    }
};
}
