#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string_view>
namespace hex::soviet {
using std::string_view;
inline bool buratinoRocket(string_view model,string_view weapon) {
    return (model=="BURA" || model=="BURA2") &&
        (weapon=="BuratinoStrike" || weapon=="BuratinoStrikeE" ||
         weapon=="BuratinoStrikeSpread" || weapon=="BuratinoStrikeSpreadE");
}
// A previous burst can still be in flight when the next burst starts.
struct SmokeSalvo {
    int seat;
    bool spent=false;
    bool ready(int owner) const { return owner==seat && !spent; }
};
inline void beginRocket(std::shared_ptr<SmokeSalvo>& current,int index,int seat) {
    if(!current || !index || current->seat!=seat)
        current=std::make_shared<SmokeSalvo>(SmokeSalvo{seat});
}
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
// Cumulative-displacement movement gate: travel >=32 leptons from the anchor latches the
// moving state for 15 frames of low motion. Pure turning in place never reaches 32 leptons,
// and brief slowdowns/stops inside 15 frames never flicker the gate off (anti-jitter).
struct MoveGate {
    int x=0, y=0;
    std::int64_t lastMove=-100000;
    bool init=false;
};
inline bool updateMoveGate(MoveGate& g, int x, int y, std::int64_t now) {
    if(!g.init) { g.x=x; g.y=y; g.init=true; return false; }
    const long long dx=static_cast<long long>(x)-g.x, dy=static_cast<long long>(y)-g.y;
    if(dx*dx+dy*dy>=32LL*32LL) { g.x=x; g.y=y; g.lastMove=now; }
    return now-g.lastMove<15;
}
// HX_LC_QUAD_02 bounce percentages of original impact damage for bounces 1..4 (0-based 0..3).
inline int chainBouncePercent(int bounceIndex) {
    static constexpr int pct[4]={80,60,40,20};
    return bounceIndex>=0 && bounceIndex<4 ? pct[bounceIndex] : 0;
}
inline bool mortarHit(string_view weapon,string_view wh,int damage,int dx,int dy,int radius) {
    return damage>0 && wh=="QuadMortarWH" && (weapon=="QuadMortar" || weapon=="QuadMortarE" ||
        weapon=="QuadMortar2" || weapon=="QuadMortar2E") && radius>=0 &&
        std::int64_t(dx)*dx+std::int64_t(dy)*dy<=std::int64_t(radius)*radius;
}
inline bool mortarGround(bool infantry,bool vehicle,bool airborne,bool naval,bool aircraft,bool passenger) {
    return (infantry || vehicle) && !airborne && !naval && !aircraft && !passenger;
}
struct MortarChain {
    std::array<std::uint32_t,5> ids{};
    int size=1;
    bool flying=false;
    explicit MortarChain(std::uint32_t first) { ids[0]=first; }
    bool candidate(std::uint32_t id,int dx,int dy) const {
        return !flying && size<5 && std::abs(dx)<=5 && std::abs(dy)<=5 && dx*dx+dy*dy<=25 &&
            std::find(ids.begin(),ids.begin()+size,id)==ids.begin()+size;
    }
    bool launch(std::uint32_t id) {
        if(!candidate(id,0,0)) return false;
        ids[size++]=id;
        flying=true;
        return true;
    }
    int land(std::uint32_t id,int base) {
        if(!flying) return 0;
        flying=false;
        if(base<=0 || ids[size-1]!=id) return 0;
        const auto percent=chainBouncePercent(size-2);
        return std::max(1,int(std::int64_t(base)*percent/100));
    }
};
inline bool vultureBomb(string_view model,string_view wh) {
    return model=="SCHP" && (wh=="VultureBombsWH" || wh=="VultureBombsWHE");
}
inline bool vultureCloud(bool tracked,bool friendly,string_view particle,string_view wh) {
    return tracked && friendly && particle=="NapalmCloudPart" && wh=="IvanFire";
}
inline bool vultureCanAct(bool active,bool disabled,bool carried) {
    return active && !disabled && !carried;
}
inline const char* jaguarPilot(bool basic,bool prismatic) {
    return prismatic?"IVAN":basic?"TERROR":nullptr;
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
