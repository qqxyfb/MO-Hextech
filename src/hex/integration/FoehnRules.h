#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace hex::foehn {
using Tick=std::int64_t;
struct CutterLock {
    int seat=-1;
    std::uint32_t target=0;
    Tick next=0;
    void fire(int owner,std::uint32_t victim,Tick now,int period) {
        if(seat==owner && target==victim) return; // Both barrels share one clock.
        seat=owner;
        target=victim;
        next=now+period;
    }
    bool due(Tick now,int period) {
        if(seat<0 || now<next) return false;
        next=now+period;
        return true;
    }
};
inline int cutterDamage(int maximum,int bp) {
    return maximum>0 && bp>0 ? std::max(1,int(std::int64_t(maximum)*bp/10000)) : 0;
}
// Money.Amount is signed. Preserve positive rewards and all unrelated skills.
template<class Cards>
inline int powerAmount(std::string_view id,int amount,const Cards& cards,bool gift) {
    if(amount>=0) return amount;
    if(id=="SpinbladeSpecial" && (cards.has("HX_F_V1C_12") ||
       (gift && cards.has("HX_F_V1P_04")))) return 0;
    if(id=="DevourerSpecial" && cards.has("HX_F_V1R_15")) return 0;
    if(id=="MegaarenaSpecial" && cards.has("HX_FH_V1P_01")) return 0;
    return amount;
}
inline double corridorSpeed(double multiplier,bool inside) {
    return inside && multiplier>2.0 ? 2.0 : multiplier;
}
inline bool gatePass(bool holder,bool sameOwner,bool building) {
    return holder && sameOwner && !building;
}
inline bool foundersHero(std::string_view model) {
    return model=="YUNRU" || model=="RHAD" || model=="TANY";
}
inline int payout(int amount,bool upgraded) {
    return upgraded && amount>0 ? int(std::min<std::int64_t>(INT32_MAX,2LL*amount)) : amount;
}
inline int jammerRange(int original,bool wide) {return original+(wide?2:0);}
inline bool madWarhead(std::string_view id) {return id=="MadWH" || id=="Mad2WH";}
inline bool madChild(std::string_view parent,std::string_view child) {
    return (parent=="MadAIWH" && child=="MadEMPWH") || (parent=="MadEMPWH" && child=="MadWH") || (parent=="MadWH" && child=="Mad2WH");
}
inline bool aircraft(std::string_view id) {
    return id=="BUZZ" || id=="COND" || id=="VIPER" || id=="HURR" || id=="DIVER" || id=="DRACOD";
}
inline bool turret(std::string_view id) {return id=="FASONI" || id=="FAGUAR" || id=="FARAIL";}
enum Source { Knight,Tower,Cyclops,Gharial,Jackal,Jammer,Gate,Landing,Mega,Hunter,Arena,Count };
struct Shields {
    struct Layer {int hp=0; Tick end=0;};
    std::array<Layer,Count> layers{};
    int total() const {int n=0; for(auto x:layers) n+=x.hp; return n;}
    void expire(Tick now) {for(auto& x:layers) if(x.end && x.end<=now) x={};}
    void grant(Source s,int maxHP,int percent,Tick end=0) {
        auto& x=layers[s];
        int cap=maxHP*(s>=Mega?100:50)/100;
        int amount=maxHP*percent/100;
        if(s==Knight || s==Mega || s==Jammer || s==Hunter) amount+=x.hp;
        if(s==Knight) amount=std::min(amount,maxHP*30/100);
        int space=std::max(0,cap-total());
        x={std::max(x.hp,std::min(x.hp+space,amount)),end};
    }
    int absorb(int damage) {
        while(damage>0) {
            Layer* first=nullptr;
            for(auto& x:layers) if(x.hp && (!first || (x.end && (!first->end || x.end<first->end)))) first=&x;
            if(!first) break;
            int used=std::min(first->hp,damage);
            first->hp-=used;
            damage-=used;
        }
        return damage;
    }
};
// FASPIN already supplies the endpoint effects. Space intermediate gas
// clouds about two cells apart, including on diagonal routes.
template<class Emit>
inline void routeGas(int ax,int ay,int bx,int by,Emit emit) {
    const int dx=bx-ax,dy=by-ay;
    const int steps=(std::max(std::abs(dx),std::abs(dy))+1)/2;
    for(int i=1;i<steps;++i)
        emit(ax+int(std::lround(double(dx*i)/steps)),ay+int(std::lround(double(dy*i)/steps)));
}
// The corridor ends at the perpendiculars through its two endpoints.
inline bool corridor(int x,int y,int ax,int ay,int bx,int by) {
    std::int64_t dx=bx-ax,dy=by-ay,l2=dx*dx+dy*dy;
    std::int64_t u=(x-ax)*dx+(y-ay)*dy,v=(x-ax)*dy-(y-ay)*dx;
    return l2>0 && u>=0 && u<=l2 && v*v<=9*l2;
}
struct Flight {
    int dx=0,dy=0,frames=0;
    bool sample(int x,int y) {
        const double dot=double(dx)*x+double(dy)*y;
        const double cross=double(dx)*y-double(dy)*x;
        if(!x && !y) { dx=dy=frames=0; return false; }
        if(!frames || dot<=0 || dot<2*std::abs(cross)) {
            dx=x;dy=y;frames=0;
        }
        frames=std::min(120,frames+1);
        return frames>=120;
    }
};
inline bool syncRadius(int dx,int dy) {
    return 4*(dx*dx+dy*dy)<=25;
}
struct Slash {
    Tick last=-1;
    int next=0,bonus=0;
    bool hit(Tick now) {
        if(last==now) return false;
        last=now;bonus=next;next=std::min(90,next+33);
        return true;
    }
};
}
