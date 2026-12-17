#pragma once
#include "hex/core/CardSession.h"
#include <algorithm>
#include <string_view>

namespace hex::runtime {
inline constexpr int sniperBlock=15*TicksPerSecond;
inline bool holdTowerVisible(bool targeting,Frame until,Frame now) {
    return targeting || until>now;
}
inline int ifvRadius(bool first,bool second,bool ultimate) {
    return ultimate?640:second?512:first?384:0;
}
inline bool phaseEligible(std::string_view id,bool warpable,bool vulnerable,bool inTransit) {
    return id!="CLEG" && warpable && vulnerable && !inTransit;
}
inline bool domeRange(int dx,int dy,int tier) {
    const int r=92+20*tier;
    return 100*(dx*dx+dy*dy)<=r*r;
}
inline bool nearCharge(int x,int y,int width,int height) {
    return x>=-1 && y>=-1 && x<=width && y<=height;
}
inline bool alliedAirfield(std::string_view id) { return id=="GAAIRC" || id=="GAHPAD"; }
inline int runwayCapacity(int native,int current,bool granted,bool overflowBusy) {
    if(native!=4 || (current!=4 && current!=8)) return current;
    return granted || overflowBusy ? 8 : 4;
}
inline bool paladinFactory(bool license,std::string_view factory,bool operational) {
    return license && (factory=="GAWEAP" || factory=="GAWEAPB") && operational;
}
inline bool alliedMiner(std::string_view id) {
    return id=="CMIN" || id=="CMON" || id=="UMIN" || id=="UMINW" || id=="UMON";
}
inline bool runwayLicense(std::string_view model,std::string_view faction,bool t3,bool lab) {
    return (model=="STORM" && faction=="USA") || (model=="ORCA" && faction=="EU") ||
           (model=="BEAG" && faction=="Pacific") || (model=="FORTRESS" && t3) ||
           (model=="HBIRD" && lab);
}
// Additional cargo is kept by ore type. Never manufacture ore on unload.
struct ExtraCargo {
    float held[4]{};
    float amount() const {return held[0]+held[1]+held[2]+held[3];}
    template<class Storage> void balance(Storage& bin,int capacity,int stages,bool unloading) {
        if(capacity<=0) return;
        if(unloading || !stages) {
            for(int i=0;i<4;++i) {
                float give=std::min(held[i],float(capacity)-bin.GetTotalAmount());
                if(give>0) {bin.AddAmount(give,i);held[i]-=give;}
            }
        } else {
            // Leave one load unit in native storage to preserve docking.
            for(int i=0;i<4;++i) {
                float take=std::min({bin.GetAmount(i),bin.GetTotalAmount()-1,capacity*stages/2.f-amount()});
                if(take>0) {bin.RemoveAmount(take,i);held[i]+=take;}
            }
        }
    }
};
inline int cargoStages(bool first,bool second,bool third,bool vein) {
    return int(first)+int(second)+int(third)+int(vein);
}
inline int cloudVulnerability(bool first,bool second,bool third) {
    return third?13000:second?11500:first?11000:10000;
}
inline bool passengerRescue(int native,int added,int roll) {
    return added>0 && (added>=100-native || roll<=added);
}
inline int shieldLoss(int& shield,int damage) {
    int used=std::min(shield,std::max(0,damage));
    shield-=used;
    return damage-used;
}
// A stored charge only advances while the primary charge is ready and powered.
struct SpareCharge {
    int ticks=0;
    void advance(bool present,bool charging,int period) {
        if(!present) ticks=0;
        else if(charging && ticks<period) ++ticks;
    }
    int spend(int period) {
        const int remaining=std::max(0,period-ticks);
        ticks=0;
        return remaining;
    }
};
inline int prismPercent(bool grid,bool focus,bool matrix) {
    return matrix?40:(grid || focus)?35:25;
}
inline int prismDamage(int base,int links,int percent) {
    if(links<=0 || percent<=25) return base;
    links=std::min(links,12);
    return int(std::int64_t(base)*(100+links*percent)/(100+links*25));
}
inline bool chronoFootprint(int dx,int dy,int size) {
    return dx>=-(size-1)/2 && dx<=size/2 && dy>=-(size-1)/2 && dy<=size/2;
}
inline bool alliedFlier(std::string_view id) {
    return id=="ORCA" || id=="STORM" || id=="BEAG" || id=="SHAD" || id=="THOR" ||
           id=="VENTREX" || id=="HORNET" || id=="FORTRESS" || id=="HBIRD";
}
inline bool needsAirSlot(bool primaryAA,bool secondaryAA) {
    return !primaryAA && !secondaryAA;
}
inline int cometCount(int base,bool granted,std::string_view fragment) {
    return granted && base>0 && (fragment=="CometFragment" || fragment=="SuperCometFragment") ? base+2 : base;
}
inline int legionDamage(int fired,int original,int paradox) {
    return fired>0 && original>0 && paradox>0 ?
        std::max(1,int(std::int64_t(fired)*paradox/(2*original))) : fired;
}
// LTNK reloads one round every 45 frames, with a longer empty cycle.
struct CharonClip {
    int rounds=4;
    Frame due=0,ready=0;
    void tick(Frame now) {
        while(rounds<4 && now>=due) { ++rounds; due+=45; }
    }
    void fire(Frame now) {
        tick(now);
        if(rounds<=0) return;
        --rounds;
        due=now+(rounds?45:60);
        ready=now+(rounds?3:60);
    }
};
inline int rankInterval(int normal,int& remaining) {
    if(!remaining) remaining=4;
    return --remaining?std::min(3,normal):normal;
}
}
