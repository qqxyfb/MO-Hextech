#pragma once
#include <array>
#include <string_view>

namespace hex::campaign {
// Only facts which cannot be recomputed from the current owner and map are
// latched. Never keep an engine address or infer a story transition from time.
struct Story {
    static constexpr unsigned reactorsSeen = 1, nextObjective = 2;
    static constexpr unsigned spireVisited = 4;
    static constexpr unsigned stagedTrigger = 8;
    static constexpr unsigned yardRecaptured = 16;
    struct Cell { int x,y; };
    inline static constexpr std::array<Cell,5> reactors{{
        {217,158},{149,203},{222,158},{175,81},{148,263}
    }};
    static bool inTowerArea(int x,int y) {
        // AHYST cell tag 01000133 also covers a remote region. Do not merge them.
        return x>=140 && x<=145 && y>=95 && y<=100;
    }
    static bool ordinary(std::string_view model,bool selectable,bool combatant,bool insignificant,
                         std::string_view deathWeapon) {
        auto prefix=[&](std::string_view p){ return model.substr(0,p.size())==p; };
        return selectable && combatant && !insignificant && !model.empty() &&
            !prefix("SP_") && !prefix("PENT") && !prefix("TALENT") && !prefix("MDUMMY") &&
            !prefix("CDUMMY") && deathWeapon.substr(0,3)!="SP_";
    }
    static bool valid(std::string_view key,unsigned saved,bool hasTrigger) {
        unsigned allowed=hasTrigger?stagedTrigger:0;
        if(key=="EDILEMMA.MAP") allowed|=reactorsSeen | nextObjective;
        if(key=="AHYST.MAP") allowed|=spireVisited;
        if(key=="EBREED.MAP") allowed|=yardRecaptured;
        return !(saved & ~allowed) && (!(saved&nextObjective) || (saved&reactorsSeen));
    }
    static bool observeReactors(unsigned& state,unsigned living,bool transition) {
        if(living==reactors.size()) state|=reactorsSeen;
        if((state&reactorsSeen) && transition && !living) state|=nextObjective;
        return (state&nextObjective)!=0;
    }
};
} // namespace hex::campaign
