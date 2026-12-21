#include "ActSp.h"
#include "../../src/hex/starfall/HexRuntime.h"
#include <AircraftTrackerClass.h>
#include <BulletClass.h>
#include <BulletTypeClass.h>
#include <FootClass.h>
#include <TargetClass.h>
#include <TechnoClass.h>
#include <WeaponTypeClass.h>
#include <Helpers/Macro.h>
#include <algorithm>
#include <vector>

bool ActSp::AirShrapnel::enabled = false;

namespace {
struct Candidate {
    double distance;
    TargetClass target;
};
struct AirBurst {
    BulletClass* parent;
    std::vector<Candidate> candidates;
    size_t next = 0;
};
// Scoped to one native shrapnel call, including nested detonations.
AirBurst* current = nullptr;

bool airborne(TechnoClass* unit) {
    return unit && unit->IsAlive && unit->Health > 0 && unit->IsOnMap && !unit->InLimbo && unit->IsInAir();
}

void collect(AirBurst& burst, int range) {
    auto bullet = burst.parent;
    auto& tracker = AircraftTrackerClass::Instance;
    auto center = bullet->GetMapCoords();
    int cells = std::min(range / 256 + 1, 512);
    int first = tracker.GetVectorIndex({short(center.X - cells), short(center.Y - cells)});
    int last = tracker.GetVectorIndex({short(center.X + cells), short(center.Y + cells)});
    for(int y = first / 20; y <= last / 20; ++y) {
        for(int x = first % 20; x <= last % 20; ++x) {
            for(auto unit : tracker.TrackerVectors[y][x]) {
                if(unit == bullet->Target || unit == bullet->Owner || !airborne(unit)) continue;
                auto distance = (unit->GetCoords() - bullet->Location).MagnitudeSquared();
                if(distance <= double(range) * range)
                    burst.candidates.push_back({distance, TargetClass(unit)});
            }
        }
    }
    auto& items = burst.candidates;
    std::sort(items.begin(), items.end(), [](const Candidate& a, const Candidate& b) {
        return a.distance != b.distance ? a.distance < b.distance : a.target.m_ID < b.target.m_ID;
    });
    items.erase(std::unique(items.begin(), items.end(), [](const Candidate& a, const Candidate& b) {
        return a.target.m_ID == b.target.m_ID;
    }), items.end());
}

DWORD nextCandidate(REGISTERS* R) {
    while(current->next < current->candidates.size()) {
        auto unit = current->candidates[current->next++].target.As_Techno();
        if(!airborne(unit)) continue;
        R->EBP(unit);
        return 0x46A4E5; // native owner check, B48 weapon filters and child launch
    }
    return 0x46ADCD;
}
}

DEFINE_HOOK(0x469A51, ActSp_AirShrapnel_Detonate, 5) {
    if(!ActSp::AirShrapnel::enabled) return 0;
    auto bullet = R->ESI<BulletClass*>();
    auto weapon = bullet->Type->ShrapnelWeapon;
    if(!weapon || !weapon->Projectile || !weapon->Projectile->AA ||
       !airborne(abstract_cast<TechnoClass*>(bullet->Target))) return 0;
    if(!bullet->Owner || weapon->Range <= 0 || !bullet->Type->ShrapnelCount) return 0x469A56;
    AirBurst burst{bullet};
    collect(burst, weapon->Range);
    if(!burst.candidates.empty()) {
        auto previous = current;
        current = &burst;
        bullet->Shrapnel();
        current = previous;
    }
    return 0x469A56;
}

// Keep the original distance-dependent count for negative ShrapnelCount.
// Bypass the ground-cell occupancy gate only for a confirmed air burst.
DEFINE_HOOK(0x46A32E, ActSp_AirShrapnel_Count, 8) {
    R->ESI(HexRuntime::cometShards(R->EDI<BulletClass*>(),R->ESI<int>()));
    if(!current || current->parent != R->EDI<BulletClass*>()) return 0;
    int count = R->ESI<int>();
    if(count < 0) return 0;
    R->Stack(0x2C, count);
    return 0x46A40C;
}
DEFINE_HOOK(0x46A3CA, ActSp_AirShrapnel_DistanceCount, 6) {
    if(!current || current->parent != R->EDI<BulletClass*>()) return 0;
    return R->ESI<int>() > 0 ? 0x46A40C : 0x46ADCD;
}
DEFINE_HOOK(0x46A454, ActSp_AirShrapnel_First, 8) {
    if(!current || current->parent != R->EDI<BulletClass*>()) return 0;
    R->Stack(0x74, 0); // number fired by the original loop
    R->Stack(0x48, 0); // spare ground-cell cursor restored after a successful launch
    return nextCandidate(R);
}
DEFINE_HOOK(0x46A8EA, ActSp_AirShrapnel_Next, 7) {
    if(!current || current->parent != R->EDI<BulletClass*>()) return 0;
    return nextCandidate(R);
}
