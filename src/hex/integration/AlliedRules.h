#pragma once
#include "hex/core/CardSession.h"
#include <algorithm>
#include <array>
#include <climits>
#include <string_view>
#include <utility>
#include <vector>

namespace hex::runtime {
struct ThorChain { int targets,percent; };
inline ThorChain thorChain(bool storm,bool judgment) {
    return judgment?ThorChain{4,60}:ThorChain{storm?2:0,50};
}
inline constexpr int sniperBlock=15*TicksPerSecond;
struct NorioCharge {
    Frame readyAt=0;
    int shots=0,seat=-1;
    bool fire(int owner,std::string_view weapon,Frame now,const Params& p) {
        if(owner<0 || p.v1<=0 || p.v3<=0 || p.v6<=0) return false;
        if(weapon!="IceBeam" && weapon!="IceBeamE" && weapon!="ArmorMissileStrike" && weapon!="ArmorMissileStrikeE") return false;
        if(seat!=owner) { seat=owner; shots=0; readyAt=0; }
        if(shots<p.v1) { ++shots; return false; }
        if(now<readyAt) return false;
        shots=0;
        readyAt=now+std::max(0,p.v2);
        return true;
    }
};
inline int norioDamage(const Params& p,bool building) {
    return building ? int(std::int64_t(p.v3)*std::clamp(p.v4,0,10000)/10000) : p.v3;
}
inline bool norioInRange(int dx,int dy,int tenths) {
    const auto radius=std::int64_t(std::clamp(tenths,0,640))*256;
    return std::int64_t(dx)*dx+std::int64_t(dy)*dy<=radius*radius/100;
}
inline bool holdTowerVisible(bool targeting,Frame until,Frame now) {
    return targeting || until>now;
}
inline int ifvPassengerDamageBonus(bool first,bool second,bool ultimate) {
    return (first?10:0)+(second?20:0)+(ultimate?20:0);
}
inline int paladinCampaignRange(int range) {
    return range<=2176?1792:1920;
}
inline constexpr const char* kEpicCloneShin="HXSHINBT";
inline constexpr const char* kEpicCloneSThor="HXSTHOR";
inline constexpr const char* kSiegfriedModel="SIEG";
// Mirrors JumpjetLocomotionClass::State. Never queue Unload during a transition.
enum class ThorDeploy { Ignore, Land, Unload };
inline ThorDeploy thorDeploy(int state,bool airborne,int passengers,bool busy) {
    if(busy) return ThorDeploy::Ignore;
    if(state==0 && !airborne && passengers>0) return ThorDeploy::Unload;
    if(state==2 || state==3) return ThorDeploy::Land;
    return ThorDeploy::Ignore;
}
// Super Thor (HX_EU_ARM_24): native Passengers is a size budget, checked with
// current passengers' Size sum and the passenger's own Size against SizeLimit.
inline bool superThorCapacityAllows(int usedSize,int passengerSize,int passCapacity,int sizeLimit) {
    return passCapacity>0 && usedSize>=0 && passengerSize>=0 &&
        passengerSize<=sizeLimit && usedSize+passengerSize<=passCapacity;
}
// Super Thor (HX_EU_ARM_24) lets Siegfried fire his FireInTransport=no cannon from
// its open-topped bay for card holders only; other passengers/carriers stay native.
inline bool superThorSiegfriedOpenFire(bool active,bool holderHasCard,bool inOpenTopped,
    std::string_view passengerModel,std::string_view carrierModel) {
    return active && holderHasCard && inOpenTopped &&
        passengerModel==kSiegfriedModel && carrierModel==kEpicCloneSThor;
}
inline const char* crossFactionUnlockCard(std::string_view model) {
    if(model=="KTNK" || model=="HOWI" || model=="HTK" || model=="ARMA") return "HX_F_V1C_29";
    if(model=="DESOR" || model=="EMPR") return "HX_F_V1R_20";
    return nullptr;
}
inline bool isFoehnUnlockCrossModel(std::string_view model) {
    return crossFactionUnlockCard(model)!=nullptr;
}
inline bool crossFactionFactoryBuilding(std::string_view model,std::string_view building) {
    if(model=="DESOR") return building=="FABARR";
    if(model=="KTNK" || model=="HOWI" || model=="HTK" || model=="ARMA" || model=="EMPR")
        return building=="FAWEAP";
    return false;
}
inline const char* crossFactionPrimaryFactory(std::string_view model) {
    return model=="DESOR" ? "FABARR" : "FAWEAP";
}
inline bool isFoehnExtensionModule(std::string_view id) {
    return id=="FACYBR_B" || id=="FACLDP_B" || id=="FANANO_B";
}
inline bool isAlliedEpicFactoryBuilding(std::string_view id) {
    return id=="GAWEAP" || id=="GAWEAPB";
}
// HX_A_CHR_13 Plan A: strict CLEG and Temporal conflict guards.
// isTargetingOthers covers TemporalImUsing (victim itself currently firing a chrono beam);
// beingTargeted covers TemporalTargetingMe (another beam already attached to victim).
inline bool phaseTargetEligible(bool warpable,bool chronoBeamEffective,bool beingTargeted,bool isTargetingOthers,bool warping,bool inTransport,bool isCleg,bool alive) {
    return alive && warpable && chronoBeamEffective && !beingTargeted && !isTargetingOthers && !warping && !inTransport && !isCleg;
}
inline bool phaseKillerEligible(bool isClegKiller,bool chronoWeaponWarhead,bool hasCard,bool enemyTarget) {
    return hasCard && enemyTarget && !isClegKiller && !chronoWeaponWarhead;
}
// Registration is not usability: a valid temporal target is already BeingWarpedOut.
template<class Registry,class T>
T* registeredPointer(const Registry& objects,T* candidate) {
    if(candidate) for(auto* obj:objects) if(obj==candidate) return obj;
    return nullptr;
}
template<class Unit>
struct PhaseIdentity {
    Unit* ptr;
    Key id;
    template<class Registry> Unit* resolve(const Registry& objects) const {
        auto* unit=registeredPointer(objects,ptr);
        return unit && unit->UniqueID==id ? unit : nullptr;
    }
};
template<class Unit>
bool phaseFlightSafe(const Unit* u) {
    return u && u->IsAlive && u->Health>0 && u->IsOnMap && !u->InLimbo && !u->IsCrashing &&
        !u->Transporter && !u->TemporalTargetingMe && !u->TemporalImUsing && !u->BeingWarpedOut && !u->WarpingOut;
}
// Only the in-flight branch of KillNodes transfers control to Kamikaze. Native code
// already calls UnInit for Idle, TakeOff and Reloading, even before Fire returns.
template<class Nodes,class Registry,class Carrier,class Unit>
void collectPhaseFlights(const Nodes& nodes,const Registry& aircraft,Carrier* carrier,std::vector<PhaseIdentity<Unit>>& out) {
    for(auto* node:nodes) {
        if(!node || node->IsSpawnMissile) continue;
        const auto status=static_cast<unsigned>(node->Status);
        if(status<2 || status>5) continue;
        auto* u=registeredPointer(aircraft,node->Unit);
        if(!phaseFlightSafe(u) || u==carrier || u->SpawnOwner!=carrier || u->Owner!=carrier->Owner ||
           !u->Type || u->Type->MissileSpawn) continue;
        if(std::none_of(out.begin(),out.end(),[u](const auto& entry){return entry.ptr==u;}))
            out.push_back({u,u->UniqueID});
    }
}
template<class Unit,class Aircraft,class Carrier,class Technos,class House>
Unit* resolvePhaseFlight(const PhaseIdentity<Unit>& snapshot,const Aircraft& aircraft,
                         const PhaseIdentity<Carrier>& carrier,const Technos& technos,House* house) {
    auto* u=snapshot.resolve(aircraft);
    if(!phaseFlightSafe(u) || u->Owner!=house || !u->Type || u->Type->MissileSpawn) return nullptr;
    // KillNodes can clear SpawnOwner. Never take a child adopted by another carrier.
    if(u->SpawnOwner && u->SpawnOwner!=carrier.ptr) return nullptr;
    if(auto* owner=registeredPointer(technos,u->SpawnOwner);owner && owner->UniqueID!=carrier.id) return nullptr;
    return u;
}
// UnInit, not Fire or temporary Limbo, commits a removal. A nested notification for
// another object must not consume the current job or run its cleanup twice.
struct PhaseRemoval {
    const void* ptr;
    Key id;
    bool observed=false;
    bool observe(const void* object,Key objectId) {
        if(observed || ptr!=object || id!=objectId) return false;
        observed=true;
        return true;
    }
    bool confirmed(bool stillAlive) const { return observed && !stillAlive; }
};
// Detach slots pointing at targetUnit (pointer identity only) into native Dead/respawn state.
// Unit=nullptr and Status=Dead keep native KillNodes/Update from dereferencing the slot.
template<class Nodes,class Unit,class StatusType>
int detachSpawnSlotsForUnit(Nodes& nodes,Unit* targetUnit,int regenRate,StatusType deadStatus) {
    int detached=0;
    if(!targetUnit) return 0;
    for(auto* node:nodes) {
        if(!node || node->Unit!=targetUnit) continue;
        node->Unit=nullptr;
        node->Status=deadStatus;
        node->SpawnTimer.Start(regenRate);
        ++detached;
    }
    return detached;
}
// Remove (0x54E590) erases one matching Item and compacts Nodes. Reacquire iterators
// after each call, and never pass a pointer which is only a target, not an Item.
template<class Manager,class Unit>
bool removePhaseKamikaze(Manager& manager,Unit* child) {
    if(!child) return false;
    while(std::any_of(manager.Nodes.begin(),manager.Nodes.end(),[child](auto* n){return n && n->Item==child;})) {
        const auto count=manager.Nodes.Count;
        manager.Remove(child);
        if(manager.Nodes.Count>=count) return false;
    }
    return true;
}
// TemporalClass instances share sentinel UniqueID -1 in MO; match pointer identity only.
template<class Beams,class Beam>
Beam* findBeamByPointer(Beams& beams,Beam* expected) {
    return registeredPointer(beams,expected);
}
inline bool temporalFireShouldSkip(bool hasOwner,bool hasBeam) {
    return !hasOwner || !hasBeam;
}
// HX_A_CHR_14 A1: a unit benefits when damaged or affected by any controllable status.
inline bool recallBeneficiary(bool fullHealth,bool mindControlled,bool emp,bool customLocked) {
    return mindControlled || emp || customLocked || !fullHealth;
}
inline bool domeRange(int dx,int dy,int tier) {
    const int r=92+20*tier;
    return 100*(dx*dx+dy*dy)<=r*r;
}
inline bool alliedAirfield(std::string_view id) { return id=="GAAIRC" || id=="GAHPAD"; }
inline int runwayCapacity(int native,int current,bool granted,bool overflowBusy) {
    if(native!=4 || (current!=4 && current!=8)) return current;
    return granted || overflowBusy ? 8 : 4;
}
// Keep occupied overflow slots usable after a change of owner until the links shrink.
inline bool expandedRunwaySlot(std::string_view id,int native,int links,int offsets,int slot) {
    return native==4 && links==8 && slot>=4 && slot<links && offsets>=links && alliedAirfield(id);
}
// Overflow slots 4..7 relative to the foundation center for 3x5 GAAIRC and 2x5 GAHPAD.
// Uniform (+128,-128) pushed GAHPAD slots 6..7 past its 2-cell X width into exterior cells
// (256+268=524 > 512 leptons). These keep all 8 slots in 8 distinct apron cells inside
// the foundation, with min screen spacing >=29 px (native min 26.5 px).
inline std::pair<int,int> runwayOverflowOffset(int slot) {
    static constexpr std::pair<int,int> xy[4]={{200,-560},{-96,448},{-112,-168},{248,120}};
    return slot>=4 && slot<8 ? xy[slot-4] : std::pair<int,int>{0,0};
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
// Per-caster windows use simulation frames. An overlapping cast from a
// different team must neither extend the first team's effect nor cancel it.
struct TimeStop {
    std::array<Frame,8> until{};
    Frame end=0;
    void cast(House seat,Frame now,int duration) {
        if(seat>=until.size() || duration<=0) return;
        until[seat]=std::max(until[seat],now+duration);
        end=std::max(end,until[seat]);
    }
    template<class EnemyOf>
    bool affects(Frame now,EnemyOf enemyOf) const {
        if(now>=end) return false;
        for(House h=0;h<until.size();++h)
            if(now<until[h] && enemyOf(h)) return true;
        return false;
    }
};

// MO uses short-range self triggers on power/tech buildings, zero-damage
// placeholder weapons and a sensor spotlight with nominal damage.
inline bool offensiveWeapon(std::string_view id,int range,int damage,bool disabled,bool special) {
    return !disabled && range>256 && id!="SensorSpotLight" && (damage>0 || special);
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
inline bool independentIFVWeapon(int slot,int first,bool seal,bool laser,bool offensive) {
    return slot>=0 && offensive && (seal || laser || slot==first);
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
inline constexpr const char* houndExtras[]={"ETNK","ETNK","FV"};
inline constexpr const char* cavalryExtras[]={"ABRM","AERO","BASS"};
inline constexpr const char* legionExtra="CLEG";
inline int airbornePairsFor(bool rare,bool prismatic) {
    return prismatic?4:rare?2:0;
}
// A negative quota means unlimited card-granted purchases. A positive quota
// tracks remaining purchases. An order already admitted into the factory must
// still be allowed to finish.
// Native CanBuild BuildLimit semantics: when allowIfInProduction is true and this
// type is already active in one of the owner's factories, a cap-reached re-check
// (FindFactory / factory placement) still returns Buildable instead of cancelling.
inline int licenseLimitAdmission(int owned,int queued,int limit,bool allowIfInProduction,bool activeInFactory) {
    if(limit<=0 || limit>=INT_MAX) return 1;
    if(std::int64_t(owned)+queued<limit) return 1;
    if(allowIfInProduction && activeInFactory) return 1;
    return -1;
}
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
inline bool airTrainingFlier(std::string_view id) {
    return id=="COMA" || alliedFlier(id);
}
inline bool needsAirSlot(bool primaryAA,bool secondaryAA) {
    return !primaryAA && !secondaryAA;
}
inline int cometCount(int base,bool granted,std::string_view fragment) {
    return granted && base>0 && (fragment=="CometFragment" || fragment=="SuperCometFragment") ? base+2 : base;
}
inline int laserTargetDamage(int damage,bool vehicle,int vehicleBP) {
    if(!vehicle || damage<=0) return damage;
    return std::max(1,int(std::int64_t(damage)*vehicleBP/10000));
}
inline int legionDamage(int fired,int original,int paradox) {
    return fired>0 && original>0 && paradox>0 ?
        std::max(1,int(std::int64_t(fired)*paradox/(2*original))) : fired;
}
// Preserve fractional damage even when a native timer tick deals just one HP.
struct ZephyrDecay {
    int durationBP=10000;
    std::int64_t carry=0;
    int apply(int amount,std::string_view warhead) {
        if(amount<=0 || durationBP<=10000 || (warhead!="Fire2" && warhead!="ZTargetKill")) return amount;
        carry+=std::int64_t(amount)*10000;
        const int dealt=int(carry/durationBP);
        carry%=durationBP;
        return dealt;
    }
};
// Burst spacing and replenishment are independent. Emptying the clip
// gates the next shot on the very same deadline as the next refill.
struct CharonClip {
    int rounds=4;
    Frame due=0,ready=0;
    int interval=1;
    void tick(Frame now) {
        while(rounds<4 && now>=due) { ++rounds; due+=interval; }
    }
    void fire(Frame now,int reload) {
        tick(now);
        if(rounds<=0) return;
        --rounds;
        interval=std::max(1,reload);
        due=now+interval;
        ready=rounds?now+3:due;
    }
};
inline int rankInterval(int normal,int& remaining) {
    if(!remaining) remaining=4;
    return --remaining?std::min(3,normal):normal;
}
// HX_EU_INF_10: dedicated 4-round magazine, independent from kill or reload counters.
// Burst interval 3 frames (0.2s), passive refill 45 frames (3s), empty-first 60 frames (4s),
// kill instant +1 round with 45 frames (3s) cooldown. While emptyPhase is active (from
// depletion until the magazine is full again) the 4s penalty is never re-applied to later
// rounds, so continuous fire settles at the 45-frame passive refill cadence instead of
// looping on one bullet per 4s. While rounds==0 the RearmTimer is held strictly above zero
// with a safety margin so native firing never shoots an unchambered round in either frame-hook order.
struct SniperMagazine {
    int rounds=4;
    Frame refillAt=0, killReadyAt=0;
    bool emptyPhase=false;
    static constexpr int capacity=4, burstFrames=3, refillFrames=45, emptyFirstFrames=60, killCooldownFrames=45;
    void reset() { rounds=capacity;refillAt=killReadyAt=0;emptyPhase=false; }
    int holdForNextRefill(Frame now) const {
        return int(std::max<Frame>(2,refillAt-now+1));
    }
    // Called after a committed shot; returns RearmTimer frames to start.
    int afterShot(Frame now) {
        if(rounds>0) --rounds;
        if(rounds==0) {
            if(!emptyPhase) { emptyPhase=true; refillAt=now+emptyFirstFrames; }
            else if(refillAt<=now) refillAt=now+refillFrames;
            return holdForNextRefill(now);
        }
        if(refillAt<=0 || refillAt<=now) refillAt=now+refillFrames;
        return burstFrames;
    }
    // Per-frame tick; returns optional RearmTimer override (-1 leaves current timer alone).
    int tick(Frame now) {
        if(rounds>=capacity) { refillAt=0;emptyPhase=false;return -1; }
        if(refillAt<=0) refillAt=now+(emptyPhase?emptyFirstFrames:refillFrames);
        while(rounds<capacity && refillAt>0 && now>=refillAt) {
            ++rounds;
            refillAt=(rounds<capacity)?(refillAt+refillFrames):0;
        }
        if(rounds==0) return holdForNextRefill(now);
        if(rounds>=capacity) { refillAt=0;emptyPhase=false;return -1; }
        return -1;
    }
    // Kill instant reload; does not consume cooldown when magazine is full or on cooldown.
    bool onKill(Frame now) {
        if(now<killReadyAt || rounds>=capacity) return false;
        killReadyAt=now+killCooldownFrames;
        ++rounds;
        if(rounds==capacity) { refillAt=0;emptyPhase=false; }
        return true;
    }
};
// HX_US_SAT_02 / 11 / 21 resolved from card flags so launch, area warhead and unit logic agree.
struct PainterSpec {
    int radius=4, armorPercent=80, durationFrames=600, decloakFrames=0;
    bool weakenAttack=false,fullSpectrum=false;
};
inline PainterSpec painterSpec(bool s2,bool s11,bool s21,int rangeAdd=1) {
    PainterSpec p;
    const bool area=s11 || s21, stronger=s2 || s21;
    p.fullSpectrum=s21;
    p.radius=area?3+(s21?rangeAdd:0):4;
    p.armorPercent=stronger?70:80;
    p.durationFrames=s2?750:600;
    p.decloakFrames=(s2 || s21)?150:0;
    p.weakenAttack=area;
    return p;
}
inline const char* painterCloneId(const PainterSpec& p) {
    if(p.fullSpectrum) return p.durationFrames==750?"HXPainterFull50WH":"HXPainterFull40WH";
    if(!p.weakenAttack) return "HXPainterT2WH";
    if(p.armorPercent==80) return "HXPainterBaseAreaWH";
    return "HXPainterArea50WH";
}
// YR Mission enum values (GeneralDefinitions.h): Move=2, AttackMove=29, Guard=5, Area_Guard=11.
// Manual Attack (1) and non-combat missions are left to player orders.
inline bool mingweiAutoAcquireMission(int mission) {
    return mission==5 || mission==11 || mission==2 || mission==29;
}
}
