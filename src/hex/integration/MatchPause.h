#pragma once
#include "hex/integration/NetworkDraft.h"
#include <algorithm>
#include <vector>

namespace hex::net {
// Reserved (invalid for draft). The engine supplies the sender and orders requests.
struct MatchPause {
    static constexpr Key control=tag|0x8000u;
    bool enabled=false, paused=false;
    Key generation=1;
    House actor=0;

    bool eligible(const Sync& sync,House seat,bool active) const {
        return enabled && sync.ready() && seat<8 && (sync.humans & (1u<<seat)) && active;
    }
    Packet request(const Sync& sync) const {
        return {control,generation,Key(!paused),sync.expected};
    }
    bool accept(const Sync& sync,House seat,bool active,Packet p) {
        if(!eligible(sync,seat,active) || p.code!=control || p.sequence!=generation ||
           p.token!=Key(!paused) || p.version!=sync.expected) return false;
        actor=seat;
        paused=!paused;
        ++generation;
        return true;
    }
};

// Keep blocked legs in arrival order while other units resume independently.
// Detach before dispatch because the command hook can enqueue another leg.
template<class Event,class Blocked,class Execute>
void resumePlans(std::vector<Event>& pending,Blocked blocked,Execute execute) {
    if(std::all_of(pending.begin(),pending.end(),blocked)) return;
    std::vector<Event> held;
    held.swap(pending);
    for(auto& event:held) {
        if(blocked(event)) pending.emplace_back(event);
        else execute(event);
    }
}

// Simulation runs BEFORE network dispatch. A pause received this tick must not
// cancel its frame increment, nor may a resume advance a tick we skipped.
struct PauseClock {
    int offset=0;
    bool frozen=false;
    bool beginTick(bool paused) { return frozen=paused; }
    int networkFrame(int world) const { return world+offset; }
    // The private waypoint queue is flushed outside network dispatch.
    enum class PlanFlush { Native, Hold, Wire };
    PlanFlush planFlush() const {
        if(frozen) return PlanFlush::Hold;
        return offset ? PlanFlush::Wire : PlanFlush::Native;
    }
    bool finishTick() {
        if(!frozen) return false;
        ++offset;
        frozen=false;
        return true;
    }
};
} // namespace hex::net
