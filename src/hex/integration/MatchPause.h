#pragma once
#include "hex/integration/NetworkDraft.h"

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

// Simulation runs BEFORE network dispatch. A pause received this tick must not
// cancel its frame increment, nor may a resume advance a tick we skipped.
struct PauseClock {
    int offset=0;
    bool frozen=false;
    bool beginTick(bool paused) { return frozen=paused; }
    int networkFrame(int world) const { return world+offset; }
    bool finishTick() {
        if(!frozen) return false;
        ++offset;
        frozen=false;
        return true;
    }
};
} // namespace hex::net
