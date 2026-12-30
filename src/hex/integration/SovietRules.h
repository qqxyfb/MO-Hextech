#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <string_view>
namespace hex::soviet {
using std::string_view;
inline int radiationDuration(int level,int multiple,int levelDelay,int lightDelay) {
    if(level<=0 || multiple<=0 || levelDelay<=0 || lightDelay<=0 || level>2147483647/multiple) return 0;
    // On the exact first decay frame the engine removes the site before
    // subtracting its contribution from the cell. Allow that tick to finish.
    const int first=std::max(levelDelay,lightDelay);
    if(first==2147483647) return 0;
    return std::max(level*multiple,first+1);
}
inline int formation(int base,int factor,int extra) {
    if(base<=0) return base;
    return int(std::clamp<std::int64_t>(std::int64_t(base)*factor+extra,1,64));
}
inline bool tierTwoDriver(int tech,string_view id) {
    if(tech==5 || tech==6) return true;
    for(auto variant:{"BOREKW","ARMAW","AIHOWI","TRIKE2","SHADOWF","MARAW","MSAW","ROADR2","CONFD"})
        if(id==variant) return true;
    return false;
}
inline unsigned empTime(unsigned left,unsigned previous,int bp) {
    if(left<=previous) return left;
    return previous+unsigned((std::int64_t(left-previous)*std::clamp(bp,0,10000)+9999)/10000);
}
struct Magazine {
    int rounds=0;
    bool active=false;
    void sync(int ammo,int capacity) {
        if(!active || (!rounds && ammo>0)) rounds=ammo>0?capacity:0;
        active=true;
    }
    bool fire() {
        if(rounds>0) --rounds;
        return rounds>0;
    }
};
// When the first silo is lost the surviving silo keeps its remaining time.
struct Silos {
    std::array<unsigned,2> ids{};
    bool update(unsigned first,unsigned second) {
        const bool promote=ids[1] && ids[1]==first && ids[0]!=first;
        ids={first,second};
        return promote;
    }
};
template<class Visit> void fireLine(int x,int y,int tx,int ty,Visit visit) {
    const int dx=std::abs(tx-x),sx=x<tx?1:-1,dy=-std::abs(ty-y),sy=y<ty?1:-1;
    int err=dx+dy;
    for(;;) {
        visit(x,y);
        if(x==tx && y==ty) break;
        const int e=2*err;
        if(e>=dy) {err+=dy;x+=sx;}
        if(e<=dx) {err+=dx;y+=sy;}
    }
}
inline bool apc(string_view id) {return id=="HTK" || id=="SCAR";}
inline bool tesla(string_view id) {return id=="SHK" || id=="SHOCK";}
inline bool magnetic(string_view id) {
    return tesla(id) || id=="TESLA" || id=="TTNK" || id=="VOLKOV" || id=="WORMQ";
}
inline int capacity(string_view id,int base,bool transport,bool fortress,bool heavy) {
    if(apc(id) && transport) return base+1;
    if(id=="CNTR" && fortress) return base+3;
    if(id=="APOC" && heavy) return 0;
    return base;
}
inline bool drakuvPrison(string_view id) {return id=="RAVA";}
inline int drakuvCapacity(int base,bool holderHasCard,int add) {
    return base+(holderHasCard && add>0?add:0);
}
inline bool drakuvPassengerActive(bool active,bool holderHasCard,string_view carrierId,
    bool inOpenToppedTransport,bool ownerMatchesCarrier) {
    return active && holderHasCard && carrierId=="RAVA" && inOpenToppedTransport && ownerMatchesCarrier;
}
inline int drakuvPassengerRangeAdd(bool active,bool holderHasCard,string_view carrierId,
    bool inOpenToppedTransport,bool ownerMatchesCarrier,int bonusCells) {
    if(!drakuvPassengerActive(active,holderHasCard,carrierId,inOpenToppedTransport,ownerMatchesCarrier)) return 0;
    return bonusCells>0?bonusCells:0;
}
inline bool conscript(int& trained,bool mass,bool flood) {
    if(flood) return true;
    if(!mass) return false;
    trained=(trained+1)%2;
    return !trained;
}
inline const char* country(int side,string_view id) {
    if(side==1) {
        if(id=="USSR") return "USSR";
        if(id=="Chinese") return "Chinese";
        if(id=="Latin") return "Latin";
    }
    return "";
}
struct Overdrive {
    unsigned end=0,ready=0;
    bool active(unsigned now) const {return now<end;}
    bool trigger(unsigned now,bool tank) {
        if(now<ready) return false;
        end=now+(tank?225:300);
        ready=now+750;
        return true;
    }
};
inline bool ironArea(int x,int y,bool wide) {
    const int limit=wide?2:1;
    return x>=-1 && x<=limit && y>=-1 && y<=limit;
}
// Iron Curtain base duration is 600 frames; scale directly by aggregated PowerDurationBP.
inline int ironFrames(int durationBP=10000) {
    return int((std::int64_t(600)*std::clamp(durationBP,1,100000)+5000)/10000);
}
inline int supportPrice(string_view id) {
    if(id=="TankDropSpecial") return 2400;
    if(id=="MotorAmbushSpecial") return 2000;
    if(id=="EliteReservesSpecial" || id=="PackAttackSpecial") return 1500;
    if(id=="RepairDronesSpecial" || id=="WallbusterSpecial" || id=="RadAttackSpecial") return 1200;
    if(id=="TerrorDropSpecial") return 1100;
    if(id=="SmokebombsSpecial" || id=="IrradiateBetaSpecial") return 1000;
    if(id=="RepairDroneSpecial") return 900;
    if(id=="InstantShelterSpecial" || id=="NuclearPathSpecial" || id=="DisruptorSpecial" || id=="IrradiateSpecial") return 800;
    return id=="FlameTowerSpecial"?500:0;
}
inline int sharedFunds(long long total,int alive,int ordinal) {
    return alive>0 ? int(total/alive)+(ordinal<total%alive) : 0;
}
inline int thirdHit(int& count) {count=(count+1)%3;return count==0?30:0;}
struct Manifest {
    int hydra,killer,tesla;
    bool elite;
};
inline Manifest tanks(bool reinforcement,bool heavy,bool rain) {
    if(rain) return {4,4,0,true};
    int n=2+int(reinforcement);
    return {n,n+2*int(heavy),2*int(heavy),heavy};
}
enum class IvanChainPlant : unsigned char { Skip=0,AresRegistered=1,NativeOnly=2 };
inline IvanChainPlant ivanChainPlantMode(bool aresLoaded,bool aresVerified,bool targetHasBomb) {
    if(targetHasBomb) return IvanChainPlant::Skip;
    if(aresLoaded) return aresVerified ? IvanChainPlant::AresRegistered : IvanChainPlant::Skip;
    return IvanChainPlant::NativeOnly;
}
} // namespace hex::soviet
