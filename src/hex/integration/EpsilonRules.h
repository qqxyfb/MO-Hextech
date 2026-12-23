#pragma once
#include "hex/core/CardSession.h"
#include <algorithm>
#include <array>
#include <string_view>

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
