#pragma once
#include "hex/core/CardSession.h"
#include <algorithm>
#include <array>
#include <string_view>
#include <vector>

namespace hex::epsilon {
inline bool occupationLethal(int damage,int health,bool capturable,bool protectedTarget) {
    return health>0 && damage>=health && capturable && !protectedTarget;
}
// Covers both native area damage and deferred SecondaryBatch hits belonging to one cast.
inline bool occupationWindowMatch(bool fired,Key castBuilding,Key victimId,Frame now,Frame start,Frame windowFrames=30) {
    return fired && castBuilding!=0 && castBuilding==victimId && now>=start && now-start<=windowFrames;
}
// All native warheads that apply the TELEMAG magnetic slow/hold AttachEffect.
// Weapon/shockwave damage warheads (e.g. MagneShakeWH) are deliberately excluded.
inline bool isMagneticControlWarhead(std::string_view id) {
    return id=="MagnetShiftWH" || id=="MagnetShift2WH" || id=="MagneticStop" ||
        id=="MagneticStopE" || id=="MagneticHold";
}
// Native weapons can request Uncloak several frames before Fire creates a
// projectile. Keep that intent separate from the actual 2-second damage buff.
struct DomeAmbush {
    Key pending=0;
    Frame until=0;
    void reveal(Key target,bool cloaked) {
        if(cloaked) pending=target;
    }
    bool firing(Key target,bool rearming) {
        if(target!=pending) pending=0;
        return pending || (target && rearming);
    }
    bool shot(Key target,bool cloaked,Frame now,int duration) {
        if((cloaked || (pending && target==pending)) && now>=until) until=now+duration;
        pending=0;
        return now<until;
    }
};
// Pure frame-based clock for card-provided stillness stealth. Driven by actual XY
// displacement only, so blocked units, miners, repair/deploy/heal never count as
// moving even if a destination lingers. Brief pauses up to graceTicks belong to
// the same continuous movement episode; stillness itself is counted per frame
// without displacement so 450 stationary frames always enter in exactly 450 ticks.
struct StillClock {
    int still=0, moving=0, idle=0;
    bool inEpisode=false, active=false;
    void reset() { still=0;moving=0;idle=0;inEpisode=false;active=false; }
    // Returns 1 when this source starts, -1 when it ends, 0 otherwise.
    int step(bool moved,int enterTicks,int leaveTicks,int graceTicks=6) {
        enterTicks=std::max(1,enterTicks);leaveTicks=std::max(1,leaveTicks);graceTicks=std::max(0,graceTicks);
        if(moved) {
            if(!inEpisode) moving=0;
            inEpisode=true;idle=0;still=0;
        } else {
            still=std::min(enterTicks,still+1);
            idle=std::min(graceTicks+1,idle+1);
            if(idle>graceTicks) {inEpisode=false;moving=0;}
        }
        if(inEpisode) moving=std::min(leaveTicks,moving+1);
        if(!active && still>=enterTicks) {active=true;still=0;moving=0;idle=0;inEpisode=false;return 1;}
        if(active && moving>=leaveTicks) {active=false;still=0;moving=0;idle=0;inEpisode=false;return -1;}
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
// Both real LIBRA and Cloning Vat copies (LIBRA model with epsilon.clone) qualify
// as Omega skill casters. LIBRC is a separate Libra Clone unit type, not included.
inline bool omegaCasterModel(std::string_view model) {
    return model=="LIBRA";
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
// Only clear the card still-stealth source on verified firing-driven Uncloak sites
// (5 gamemd GetFireError/firing-state call sites + Ares InfantryClass_UpdateFiringState_Uncloak
// call RVA 0x5CE01). Never block Uncloak itself: native handles movement/adjacency,
// damage, sonar and state-machine reveals; non-firing uncloaks preserve the source.
inline bool stillUncloakClearsSource(bool sourceActive,unsigned long returnAddress,unsigned long aresBase) {
    if(!sourceActive) return false;
    if(aresBase && returnAddress==aresBase+0x5CE01UL) return true;
    switch(returnAddress) {
    case 0x418358UL: case 0x41862FUL: case 0x44B28FUL: case 0x52071CUL: case 0x737049UL:
        return true;
    default: return false;
    }
}
// Deterministic per-storm trailer attribution: smallest squared lepton distance
// wins; ties keep the earliest storm in fixed zone order. -1 = outside radius.
inline int stormTrailerZone(const std::vector<int>& dist2,int maxDist2) {
    int best=-1,bestD=maxDist2;
    for(int i=0;i<int(dist2.size());++i) {
        const int d=dist2[i];
        if(d<0 || d>maxDist2) continue;
        if(best<0 || d<bestD) {best=i;bestD=d;}
    }
    return best;
}
// Deterministic nearest-first pick, ties by synchronized object ID.
inline std::vector<Key> omegaTargets(std::vector<std::pair<int,Key>> candidates,int count) {
    if(count<=0) return {};
    std::sort(candidates.begin(),candidates.end(),[](const auto& a,const auto& b){
        return a.first!=b.first ? a.first<b.first : a.second<b.second;
    });
    if(int(candidates.size())>count) candidates.resize(count);
    std::vector<Key> out;
    out.reserve(candidates.size());
    for(const auto& c:candidates) out.push_back(c.second);
    return out;
}
// Single source of truth for storm lock, damage reduction and visual lifetime:
// the effect ends on the exact frame the caster can move again.
inline bool omegaStormHolding(bool usableNow,Frame now,Frame stormEnd) {
    return usableNow && stormEnd>now;
}
// Real (non-clone) LIBRA keep storm immunity; a clone Libra is immune only while
// its own cast storm zone is active.
inline bool omegaStormImmuneTarget(bool isLibraModel,bool hasCard,bool cloneFlag,bool activeStormCaster) {
    return isLibraModel && hasCard && (!cloneFlag || activeStormCaster);
}
inline bool adept(std::string_view id) {return id=="YURI" || id=="YURIPR";}
inline bool controller(std::string_view id) {return id=="YURIPR" || id=="MIND" || id=="YAPSYT";}
inline bool tower(std::string_view id) {return id=="YAHADE" || id=="YARAIL";}
inline bool shadow(std::string_view id) {return id=="SHADOW" || id=="SHADOWF";}
inline bool trike(std::string_view id) {return id=="TRIKE" || id=="TRIKE2";}
inline bool colossus(std::string_view id) {return id=="DEVO" || id=="DEVOD";}
inline bool license(std::string_view id) {return id=="YURIX" || id=="RHAD" || id=="HEPH";}
// T3 upgrade plug required on an operational YATECH Pandora Hub for Epsilon licenses.
inline std::string_view licenseTechPlug(std::string_view id) {
    if(id=="YURIX") return "YAPVLT";
    if(id=="RHAD") return "YACVLT";
    if(id=="HEPH") return "YAGVLT";
    return "";
}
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
