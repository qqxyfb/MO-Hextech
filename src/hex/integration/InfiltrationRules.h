#pragma once
// Pure, deterministic rules for the 16 infiltration prismatic cards and the
// global iron-curtain particle non-stacking rule. No engine headers here so the
// core SessionTests suite exercises the exact state machines used at runtime.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <vector>

namespace hex::inf {
using FrameT = long long;
constexpr int kMaxLayers = 5;
constexpr FrameT kNoFrame = -1000000000;

// Order matches runtime::infiltration in TrialModels.h (protocol order).
inline constexpr const char* kCardIds[16] = {
    "HX_A_T4_01", "HX_A_T4_02", "HX_A_T4_03", "HX_A_T4_04",
    "HX_S_T4_01", "HX_S_T4_02", "HX_S_T4_03", "HX_S_T4_04",
    "HX_E_T4_01", "HX_E_T4_02", "HX_E_T4_03", "HX_E_T4_04",
    "HX_F_V1P_14", "HX_F_V1P_15", "HX_F_V1P_16", "HX_F_V1P_17"
};

inline int clampLayers(int maxLayers) { return std::clamp(maxLayers, 1, kMaxLayers); }

// Per-hit immunity pool (SEIZER): one layer absorbs the whole damage event once.
struct BlockShieldPool {
    struct Slot { FrameT end = 0; };
    std::array<Slot, kMaxLayers> slots{};

    void expire(FrameT now) {
        for (auto& s : slots) if (s.end != 0 && s.end <= now) s = {};
    }
    int layers(FrameT now) const {
        int n = 0;
        for (const auto& s : slots) if (s.end > now) ++n;
        return n;
    }
    // Returns remaining layers after adding one. Empty slots are used first;
    // when full, the earliest-expiring layer is replaced (project Shields rule).
    int grant(FrameT now, FrameT duration, int maxLayers = kMaxLayers) {
        duration = std::max<FrameT>(1, duration);
        const int limit = clampLayers(maxLayers);
        int pick = -1;
        for (int i = 0; i < limit; ++i) {
            if (slots[i].end <= now) { pick = i; break; }
            if (pick < 0 || slots[i].end < slots[pick].end) pick = i;
        }
        if (pick >= 0) slots[pick] = {now + duration};
        return layers(now);
    }
    // Consumes one layer to fully negate one positive damage event.
    bool tryBlock(FrameT now) {
        expire(now);
        int pick = -1;
        for (int i = 0; i < kMaxLayers; ++i)
            if (slots[i].end > now && (pick < 0 || slots[i].end < slots[pick].end)) pick = i;
        if (pick < 0) return false;
        slots[pick] = {};
        return true;
    }
};

// Timed HP shield pool (CHRP): each layer is maxHP * pct, independent expiry.
struct TimedShieldPool {
    struct Slot { int hp = 0; FrameT end = 0; };
    std::array<Slot, kMaxLayers> slots{};

    void expire(FrameT now) {
        for (auto& s : slots) if (s.end != 0 && s.end <= now) s = {};
    }
    void grant(int hp, FrameT now, FrameT duration, int maxLayers = kMaxLayers) {
        if (hp <= 0) return;
        duration = std::max<FrameT>(1, duration);
        const int limit = clampLayers(maxLayers);
        int pick = -1;
        for (int i = 0; i < limit; ++i) {
            if (slots[i].end <= now || slots[i].hp <= 0) { pick = i; break; }
            if (pick < 0 || slots[i].end < slots[pick].end) pick = i;
        }
        if (pick >= 0) slots[pick] = {hp, now + duration};
    }
    int total(FrameT now) const {
        int sum = 0;
        for (const auto& s : slots) if (s.end > now) sum += std::max(0, s.hp);
        return sum;
    }
    int maxLayers() const {
        int count = 0;
        for (const auto& s : slots) if (s.hp > 0) ++count;
        return std::max(1, count);
    }
    int absorb(int damage, FrameT now) {
        if (damage <= 0) return damage;
        expire(now);
        while (damage > 0) {
            int pick = -1;
            for (int i = 0; i < kMaxLayers; ++i) {
                if (slots[i].hp <= 0 || slots[i].end <= now) continue;
                if (pick < 0 || slots[i].end < slots[pick].end) pick = i;
            }
            if (pick < 0) break;
            const int used = std::min(slots[pick].hp, damage);
            slots[pick].hp -= used;
            damage -= used;
        }
        return damage;
    }
};

// WORMQ: trigger only for the last landed bolt of a full-magazine volley, and
// re-arm only when the magazine has been refilled to full again.
struct WormqueenSalvo {
    bool ready=false, active=false, lastLanded=false;
    int fired=0, expected=0, left=0;
    FrameT lastShot=kNoFrame;
    unsigned generation=0;
    void onAmmo(int ammo,int capacity) {
        ready=capacity>0 && ammo>=capacity;
    }
    bool onFire(FrameT now,int burst,FrameT gap) {
        if(now-lastShot>gap) {
            ++generation;
            active=ready;
            ready=lastLanded=false;
            expected=std::max(1,burst);
            left=fired=0;
        }
        lastShot=now;
        if(!active || fired>=expected) return false;
        ++fired; ++left;
        return true;
    }
    void onBulletLeftFlight(bool finalHit=true) {
        if(!active || !left) return;
        --left;
        lastLanded |= finalHit && fired==expected;
    }
    bool done(FrameT,FrameT) const {
        return active && lastLanded && fired==expected && !left;
    }
    bool consumeIfDone(FrameT now,FrameT gap) {
        bool ok=done(now,gap);
        if(ok || (active && now-lastShot>=gap)) active=false;
        return ok;
    }
};

struct Deployment {
    bool unloading=false, spent=false;
    FrameT fired=kNoFrame;
    void tick(bool mission) {
        unloading=mission;
        if(!mission) spent=false;
    }
    void discharge(FrameT now) { fired=now; spent=true; }
    bool protectedAt(FrameT now) const { return fired==now || (unloading && !spent); }
};
inline bool newCapture(bool initialized,const std::vector<unsigned>& prior,unsigned id) {
    return initialized && !std::binary_search(prior.begin(),prior.end(),id);
}
inline bool parallelAA(bool operational,bool hasTarget,bool targetAir) {
    return operational && hasTarget && !targetAir;
}
inline bool bounceTarget(bool building,bool original) { return !building && !original; }

// ARCH:// ARCH: one empowered first shot after each entry into full cloak.
struct CloakAmbush {
    bool wasCloaked = false, ready = false;
    void onCloak(bool fullyCloaked) {
        if (fullyCloaked && !wasCloaked) ready = true;
        wasCloaked = fullyCloaked;
    }
    bool consume() {
        if (!ready) return false;
        ready = false;
        return true;
    }
};

// SYCKLE: fixed 60s cycle, 10s iron curtain; never shortens an existing one.
struct SyckleCycle {
    FrameT nextAt = 0;
    FrameT poll(FrameT now, FrameT period, FrameT duration, FrameT currentLeft) {
        period = std::max<FrameT>(1, period);
        if (nextAt == 0) nextAt = now + period;
        if (now < nextAt) return 0;
        const FrameT steps = (now - nextAt) / period + 1;
        nextAt += steps * period;
        return currentLeft < duration ? duration : 0;
    }
};

// TRACTOR: a new native slot outside the unlocked bitmask is treated as native
// weapon absorption. Returns the extra randomly unlocked slot (or -1).
struct TractorAbsorb {
    bool newAbsorb = false;
    int bonusSlot = -1;
};
inline std::vector<int> tractorCandidates(std::uint32_t mask, int maxSlots) {
    std::vector<int> out;
    for (int s = 1; s < maxSlots && s < 30; ++s)
        if (!(mask & (1u << s))) out.push_back(s);
    return out;
}
inline TractorAbsorb tractorOnSlot(std::uint32_t& mask, int nativeSlot, int maxSlots, int randomIndex, std::uint32_t excluded=0) {
    if (nativeSlot < 0 || nativeSlot >= maxSlots || nativeSlot >= 30) return {};
    const auto bit = 1u << nativeSlot;
    if (mask & bit) return {};
    mask |= bit;
    if (nativeSlot == 0) return {}; // slot 0 is RuptureBeam, never a stolen weapon
    const auto cands = tractorCandidates(mask | excluded, maxSlots);
    TractorAbsorb r;
    r.newAbsorb = true;
    if (!cands.empty()) {
        const int idx = int(static_cast<unsigned>(randomIndex) % static_cast<unsigned>(cands.size()));
        const int bonus = cands[idx];
        mask |= (1u << bonus);
        r.bonusSlot = bonus;
    }
    return r;
}
// Which partner slot to fire via the card driver so native-selected slot and
// partner slot shoot together without firing the same slot twice.
inline int tractorPartnerSlot(int currentNativeSlot, int pairA, int pairB) {
    if (pairB < 0) return -1;
    return currentNativeSlot == pairB ? pairA : currentNativeSlot == pairA ? pairB : -1;
}

// AHVYBOT2: add extra GattlingValue progress so warmup time scales by (100-pct).
// Returns new GattlingValue and advances prevValue to it.
inline int gattWarmupStep(int curValue, int& prevValue, int reducePct, int cap) {
    if (prevValue < 0) { prevValue = curValue; return curValue; }
    const int d = curValue - prevValue;
    prevValue = curValue;
    reducePct = std::clamp(reducePct, 0, 90);
    if (d <= 0 || reducePct <= 0) return curValue;
    const int extra = int((static_cast<std::int64_t>(d) * reducePct) / (100 - reducePct));
    const int out = std::min(cap, curValue + extra);
    prevValue = out;
    return out;
}

// IRONEXP per-instance extension: rewind Value from end-1 to end-2 once per extra
// frame advance; each rewind is followed by exactly one native frame advance.
inline int ironCloudRewindValue(int value, int end, int& extraLeft) {
    if (end > 2 && value >= end - 1 && extraLeft > 0) {
        --extraLeft;
        return end - 2;
    }
    return value;
}

inline bool damageEnabled(bool active,bool modifiers,const void* warhead,const void* residue) {
    return active && (modifiers || (residue && warhead==residue));
}
inline bool lionKill(bool combat,bool erased,unsigned killer,unsigned shooter,FrameT now,FrameT hit) {
    return combat && !erased && killer==shooter && now>=hit && now-hit<=30;
}

// Global iron-curtain particle non-stacking: at most one cloud damage per target
// per simulation frame. Same frame & same target only allows the first hit.
struct IronResidueDedup {
    FrameT frame = kNoFrame;
    std::set<unsigned> targets;
    void reset() { frame = kNoFrame; targets.clear(); }
    bool allow(FrameT now, unsigned targetId) {
        if (frame != now) { frame = now; targets.clear(); }
        return targets.insert(targetId).second;
    }
};

inline int scalePercent(int damage, int pct) {
    if (damage <= 0 || pct <= 0) return 0;
    return int(std::min<std::int64_t>(2147483647, (static_cast<std::int64_t>(damage) * pct + 50) / 100));
}
inline int bouncePercent(bool crossDomain, int samePct, int crossPct) {
    return crossDomain ? crossPct : samePct;
}
inline int ammoRefund(int current, int maxAmmo, int amount) {
    if (maxAmmo <= 0 || amount <= 0) return current;
    return std::min(maxAmmo, std::max(0, current) + amount);
}

// Aggregated per-unit state stored inside UnitMods (auto-pruned by visited flag).
struct UnitState {
    BlockShieldPool psiShield;
    TimedShieldPool capShield;
    WormqueenSalvo worm;
    CloakAmbush archCloak;
    SyckleCycle syckle;
    std::uint32_t tractorUnlocked = 1u;
    std::array<int,21> partners{};
    FrameT nextAirAt=0, nextPairAt=0, nextNanoAt=0;
    int seat=-1;
    bool passengersKnown=false, controlsKnown=false, tractorKnown=false;
    Deployment deployment;
    int lastGattValue = -1;
    unsigned previousEMP = 0;
    unsigned magnetFx = 0;
    std::vector<unsigned> prevPassengerIds, prevControlIds;
};
} // namespace hex::inf
