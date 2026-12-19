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
inline int eraseBoost(bool trained,bool dual) {
    return (trained?25:0)+(dual?40:0);
}
// TemporalClass objects share the sentinel UniqueID -1 in MO. Compare only
// live instances, never select a beam by that ID or by its position in Array.
template<class Beam,class Unit>
inline bool isAuxiliary(const Beam* live,const Beam* expected,const Unit* owner) {
    return live && live==expected && owner && live->Owner==owner && owner->TemporalImUsing!=live;
}
inline bool auxiliaryStep(int& credit,bool trained) {
    credit+=100+eraseBoost(trained,true);
    if(credit<200) return false;
    credit-=200;
    return true;
}
inline bool sphereActive(Frame now,Frame domeUntil,Frame freezeUntil,bool frozen) {
    return now<domeUntil || (now<freezeUntil && frozen);
}
inline int freezeAmbient(int tick) {
    constexpr int levels[]={95,92,89,87,85,83,81,79,77,75};
    return levels[std::clamp(tick/5,0,9)];
}
inline int ifvCapacity(int native,bool granted) {
    return native==1 && granted ? 2 : native;
}
inline int legionRange(int effective,int mounted) {
    return mounted>0 ? std::min(effective,mounted) : effective;
}
inline int ifvPassengerWeaponSlot(int mode,int weaponCount) {
    return mode>=0 && mode<weaponCount ? mode : -1;
}
inline bool alliedLicenseTank(std::string_view id) {
    return id=="PANTHER" || id=="AHVYBOT";
}
inline bool alliedFactoryLicense(std::string_view model,std::string_view factory,bool operational) {
    const bool alliedWarFactory=factory=="GAWEAP" || factory=="GAWEAPB";
    return alliedLicenseTank(model) && alliedWarFactory && operational;
}
// AmericanParaDropSpecial in rulesmo.ini carries six GIs and four GGIs.
// Only append to that intact manifest. Never hijack another support flight.
inline bool houndManifest(int passengers,int strykers,int humvees) {
    return passengers==5 && strykers==2 && humvees==3;
}
inline bool americanManifest(int passengers,int gi,int guardian) {
    return passengers==10 && gi==6 && guardian==4;
}
inline constexpr const char* airbornePairs[]={"GHOST","ENFO","RIOT","AMEDIC"};
inline int airbornePairsFor(bool rare,bool prismatic) {
    return prismatic?4:rare?2:0;
}
// A negative quota means unlimited card-granted purchases. A positive quota
// tracks remaining purchases. An order already admitted into the factory must
// still be allowed to finish.
inline int reverseAdmission(int quota,int queued,bool processing,int limit,int owned) {
    if(quota==0) return 0;
    if(processing && queued>0) return 1;
    if(quota>0 && queued>=quota) return -1;
    const auto ceiling=limit<0?-std::int64_t(limit):std::int64_t(limit);
    return std::int64_t(owned)+queued<ceiling?1:-1;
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
inline int shieldWidth(int value,int maximum,int width) {
    if(value<=0 || maximum<=0 || width<=0) return 0;
    return int((std::int64_t(std::min(value,maximum))*width+maximum-1)/maximum);
}
struct StatusArrows {
    bool fireUp=false,armorUp=false,speedUp=false,fireDown=false,armorDown=false,speedDown=false;
    void include(int speed,int fire,int taken,int dealt) {
        speedUp|=speed>10000; speedDown|=speed<10000;
        fireUp|=fire>10000 || dealt>10000; fireDown|=fire<10000 || dealt<10000;
        armorUp|=taken<10000; armorDown|=taken>10000;
    }
    const char* positive() const {
        return fireUp && armorUp?"AE-FD-X":fireUp?"AE-F-X":armorUp?"AE-D-X":speedUp?"AE-S-X":nullptr;
    }
    const char* negative() const {
        if(fireDown && armorDown) return speedDown?"AE-X-FDS":"AE-X-FD";
        return fireDown?(speedDown?"AE-X-FS":"AE-X-F"):armorDown?"AE-X-D":speedDown?"AE-X-S":nullptr;
    }
};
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
        ticks=std::max(0,ticks-period);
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
