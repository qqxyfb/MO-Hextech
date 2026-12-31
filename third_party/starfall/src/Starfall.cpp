#include "../modules/ActSp/PlacementRotations.h"
#include "../modules/ActSp/PlacementExclusion.h"
#include "HealthFormula.h"
#include "GlobalVariables.h"
#include "PlayerVariables.h"
#include "UnitHealth.h"
#include "Research.h"
#include "StarfallVersion.h"
#include "hex/starfall/StageProbe.h"
#include "hex/starfall/HexRuntime.h"
#include "ResearchInternal.h"
#include "RegisteredTypes.h"
#include <charconv>
#include <sstream>
#include "ConfigText.h"
#include "ResearchAudio.h"
#include "VisualScale.h"
#include "SonicRipple.h"
#include "LuaTimers.h"
#include "ActiveSkills.h"
#include <CaptureManagerClass.h>
#include "../modules/ActSp/CommandBarOrders.h"
#include "../modules/ActSp/DirectControl.h"
#include "BuildingSpawn.h"
#include "SpawnSite.h"
#include <TerrainTypeClass.h>
#include "BuildingTransform.h"
#include "CarrierConversion.h"
#include "BuildingResearch.h"
#include "ForceMove.h"
#include "FootMovement.h"
#include "PassiveRules.h"
#include "../modules/ActSp/ActSp.h"
#include "ActionSequence.h"
#include "../modules/ArtSp/Tracers.h"
#include "../modules/ArtSp/TipsLabel.h"
#include "../modules/ArtSp/StatusUI.h"
#include "TimeStasis.h"
#include "../modules/Logistics/Logistics.h"
#include "../modules/Logistics/HarvestArt.h"
#include "../modules/ArtSp/VisibleCloak.h"
#include "../modules/ArtSp/ContinuousBeam.h"
#include "../modules/ArtSp/TurretModels.h"
#include "../modules/ActSp/TurretArc.h"
#include "../modules/ActSp/RockerPitch.h"
#include "../modules/ActSp/Decoys.h"
#include "../modules/ActSp/BetterGarrison.h"
#include "../modules/ActSp/GuardPoints.h"
#include "../modules/ActSp/HighPlatforms.h"
#include "../modules/ActSp/EntityWalls.h"
#include "../modules/ActSp/Piercing.h"
#include "../modules/ActSp/ProjectileScript.h"
#include "../modules/ActSp/FireOrigin.h"
#include <filesystem>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <fstream>
#include <deque>
#include <functional>
#include <random>
#include <Unsorted.h>
#include <charconv>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>
#include <TechnoClass.h>
#include <AnimClass.h>
#include <ParticleSystemClass.h>
#include <ParticleTypeClass.h>
#include <VoxelAnimTypeClass.h>
#include <EBolt.h>
#include <LaserDrawClass.h>
#include <VocClass.h>
#include <VoxClass.h>
#include <GScreenClass.h>
#include <unordered_map>
#include <unordered_set>
#include <HouseClass.h>
#include <FactoryClass.h>
#include <SuperClass.h>
#include <EventClass.h>
#include "UnitMount.h"
#include <TeamClass.h>
#include <ScenarioClass.h>
#include <SessionClass.h>
#include <RulesClass.h>
#include <BuildingClass.h>
#include <BulletClass.h>
#include <BombClass.h>
#include <BombListClass.h>
#include <RocketLocomotionClass.h>
#include <AircraftTrackerClass.h>
#include <AircraftClass.h>
#include <SpawnManagerClass.h>
#include <BulletTypeClass.h>
#include <WeaponTypeClass.h>
#include <WarheadTypeClass.h>
#include <MapClass.h>
#include <TacticalClass.h>
#include <ToolTipManager.h>
#include <StringTable.h>
#include <LocomotionClass.h>
#include <Powerups.h>
#include <FileSystem.h>
#include <OverlayTypeClass.h>
#include <InfantryClass.h>
#include <UnitClass.h>
#include <DriveLocomotionClass.h>
#include <HoverLocomotionClass.h>
#include <ShipLocomotionClass.h>
#include <JumpjetLocomotionClass.h>
#include <WalkLocomotionClass.h>
#include <TeleportLocomotionClass.h>
#include <TActionClass.h>
#include "ResearchLab.h"
#include <DropPodLocomotionClass.h>
#include <TargetClass.h>
#include <TagClass.h>
#include <TriggerClass.h>
#include <TeamClass.h>
#include <CCINIClass.h>

using std::string;
using std::vector;

#include "../modules/ActSp/NestedOpenTopped.inc"

namespace {
using ConfigText::trim;
using ConfigText::lower;
using ConfigText::split;
using ConfigText::number;
using ConfigText::includes;
using ConfigText::displayText;
using ConfigText::configLog;
using namespace PassiveRules;
using UnitHealth::alive;
using Research::Detail::Runtime::eligibleHouse;

const char* registry = "Starfall.PassiveTypes";
LuaTimers::Store scriptTimers;
std::map<string,ScriptRuntime::Module> scriptModules;
std::set<string> attemptedScripts;
std::map<string,ScriptFields> scriptDefinitions;
std::map<string,vector<string>> scriptBindings;
using Factors=std::array<double,3>; // speed, firepower, armor
constexpr Factors identity={1.0,1.0,1.0};
constexpr Factors defaultStatPercent={100,100,100};
std::map<DWORD,double> projectileBase;
std::map<DWORD,double> projectileState;
std::map<DWORD,double> rangeBase;
std::map<DWORD,double> rangeState;
std::map<DWORD,double> fireRateBase;
std::map<DWORD,double> fireRateState;
std::map<DWORD,double> experienceState;
std::map<DWORD,ShotBonus> randomShotState;
std::map<DWORD,int> pendingShotRearm;
// A kill can dispatch another kill during experience distribution. Key the original
// score by the engine's call frame so each invocation restores its own points.
std::map<DWORD,int> unscaledKillScores;

double unitFactor(DWORD id,const std::map<DWORD,double>& bases,const std::map<DWORD,double>& states) {
    const auto base=bases.find(id);
    const auto state=states.find(id);
    return (base==bases.end()?1.0:base->second/100.0)*(state==states.end()?1.0:state->second);
}

int adjustedRearmDelay(const TechnoClass* unit,int frames) {
    if(frames<=0) return frames;
    if(!(fireRateBase.empty() && fireRateState.empty())) {
        const double rate=unitFactor(unit->UniqueID,fireRateBase,fireRateState);
        if(rate!=1.0) frames=static_cast<int>(std::lround(std::clamp(frames/rate,1.0,static_cast<double>(INT_MAX))));
    }
    return HexRuntime::adjustWeaponReload(unit,frames);
}

const InfantryClass* nativeSupportedGarrisonShooter(const TechnoClass* unit);

int adjustedWeaponRange(const TechnoClass* unit,int range,const WeaponTypeClass* weapon=nullptr,int air=-1) {
    if(range<=0) return range;
    if(!(rangeBase.empty() && rangeState.empty())) {
        double factor=unitFactor(unit->UniqueID,rangeBase,rangeState);
        if(const auto occupant=nativeSupportedGarrisonShooter(unit))
            factor*=unitFactor(occupant->UniqueID,rangeBase,rangeState);
        if(factor!=1.0)
            range=static_cast<int>(std::lround(std::clamp(range*factor,1.0,static_cast<double>(INT_MAX/2))));
    }
    return HexRuntime::adjustWeaponRange(unit,range,weapon,air);
}

// The virtual getter supplies targeting and pursuit distances. Chain the
// installed getter so replacement weapons and other extensions resolve first.
using RangeGetter=int(__thiscall*)(const TechnoClass*,int);
template<class T> RangeGetter originalRangeGetter=nullptr;
template<class T> int __fastcall queryWeaponRange(const TechnoClass* unit,void*,int slot) {
#if defined(HEX_STAGE_COST) && defined(HEX_GAP_DIAG)
    StageProbe::RangeScope rangeScope;
    if(auto* f=StageProbe::current) ++f->viaGetter;
#endif
    return adjustedWeaponRange(unit,originalRangeGetter<T>(unit,slot));
}
template<class T> void installRangeGetter() {
    if(originalRangeGetter<T>) return;
    auto slot=reinterpret_cast<RangeGetter*>(T::AbsVTable+0x168);
    DWORD protection;
    if(!VirtualProtect(slot,sizeof(*slot),PAGE_READWRITE,&protection)) {
        OutputDebugStringA("Starfall: could not install weapon range query\n");return;
    }
    originalRangeGetter<T> = *slot;
    *slot=reinterpret_cast<RangeGetter>(&queryWeaponRange<T>);
    VirtualProtect(slot,sizeof(*slot),protection,&protection);
}
struct PercentRange {
    int min,max;
    template<class T> T clamp(T value) const {
        return std::clamp<T>(value,min,max);
    }
};
// Same order as percentActions: speed, firepower, armor, scale, projectile scale, range, fire rate.
constexpr std::array defaultPercentLimits={
    PercentRange{1,300}, PercentRange{1,1000}, PercentRange{1,1000}, PercentRange{25,300},
    PercentRange{1,300}, PercentRange{1,300}, PercentRange{1,300}
};
static_assert(defaultPercentLimits.size()==percentActions.size());
auto percentLimits=defaultPercentLimits;
constexpr int unknownState=-1;
struct PickupType {
    Skill reward{};
    string image;
    AnimTypeClass* pickupAnim=nullptr;
    string pickupSound;
    AudioAudience pickupAudience=AudioAudience::Inherit;
    int lifetime=-1;
};
struct GroundPickup {
    string type;
    unsigned born;
    int owner=-1;
    bool allowAllies=true;
};
using PickupCell=std::pair<short,short>;
std::map<string,PickupType> pickupTypes;
std::map<PickupCell,GroundPickup> groundPickups;
std::map<string,std::unique_ptr<SHPReference>> pickupImages;
std::map<string, Skill> skills;
std::map<string, Skill> weaponScripts;
std::map<WeaponTypeClass*,const Skill*> weaponFireScripts;
std::map<string, vector<string>> bindings;
std::map<string,string> mapPassiveBindings;
// Native map overrides are discarded from INI_Rules after loading the scenario.
std::map<string,bool> mapPassengersBySize;
bool ready = false;
bool anyAuras=false;
constexpr unsigned auraInterval=15;
using AuraKey=std::pair<DWORD,string>;
struct AuraSource {
    TechnoClass* unit=nullptr;
    int owner=-1;
    vector<string> grants;
    std::set<DWORD> targets;
    bool stack=false;
};
struct AuraGrant {
    unsigned sources=0;
    std::optional<std::map<DWORD,unsigned>> stackingEmitters;

    bool add(DWORD emitter,bool stack) {
        if(stack) {
            if(!stackingEmitters) stackingEmitters.emplace();
            ++(*stackingEmitters)[emitter];
        }
        return sources++==0;
    }
    bool remove(DWORD emitter,bool stack) {
        if(stack && stackingEmitters) {
            auto& emitters=*stackingEmitters;
            auto it=emitters.find(emitter);
            if(it!=emitters.end() && --it->second==0) emitters.erase(it);
            if(emitters.empty()) stackingEmitters.reset();
        }
        return --sources==0;
    }
    int64_t layers() const { return stackingEmitters?static_cast<int64_t>(stackingEmitters->size()):0; }
};
std::map<AuraKey,AuraSource> auraSources;
// Count sources independently; expose each passive ID to the unit only once.
std::map<DWORD,std::map<string,AuraGrant>> auraGrants;
std::map<DWORD,std::set<string>> auraLosses;
bool discoverAuras=true;
bool anySpawnPassives=false;
bool anyLinkedPassives=false;
std::map<DWORD,std::set<string>> linkedGrants;
bool anyTransportPassives=false;
struct TransportGrant {
    unsigned sources=0, layers=0;
    bool operator==(const TransportGrant&) const = default;
};
std::map<DWORD,std::map<string,TransportGrant>> transportGrants;
std::set<std::pair<DWORD,string>> transportStateKeys;
std::map<DWORD,std::set<string>> occupantGrants;
bool anyOccupantPassives=false;
struct SpawnGrant {
    DWORD parent=0;
    vector<string> ids;
    bool operator==(const SpawnGrant&) const = default;
};
std::map<DWORD,SpawnGrant> spawnGrants;
bool anyGainSkills=false;
std::map<DWORD,vector<string>> gainSeen;
std::set<DWORD> pendingGainUnits;
bool seedGainObservers=true;
void queueGainCheck(DWORD id) {
    if(anyGainSkills) pendingGainUnits.insert(id);
}
bool anyIntervals=false;
struct InteractionEvents {
    unsigned entrant=0,host=0;
    bool capture=false,infiltrate=false,recycle=false;
    bool watchesEntry(unsigned kind) const {return ((entrant|host)&kind)!=0;}
} interactionEvents;
bool anyMoveOrders=false,anyAttackOrders=false,anyBoardEvents=false;
bool anyMultiShot=false;
bool anyBeforeDealDamage=false;
bool anyBeforeTakeDamage=false;
struct IncomingDamage { TechnoClass* unit; int* amount; bool nonpositive; };
std::map<DWORD,IncomingDamage> incomingDamage;
bool anyStateSkills=false, observePromotions=false, observeDeployments=false;
bool needUnitPower=false,needMotion=false;

namespace UnitOrders {void readDefinitions(); bool registered(const string&); bool isAutoEnter(const string&);}
bool anyPassiveVisuals=false;
#include "runtime/InfantryCastArt.inc"
namespace EquipmentRecipes {void rebind();}
namespace Training {void read();}
namespace TypeRecipes {void bindTurretTypes();void bindGlobalRules();}
BuildingAnimSlot buildingAnimationSlot(const string& name) {
    using B=BuildingAnimSlot;
    static const std::map<string,B> slots={
        {"activeanim",B::Active},{"activeanimtwo",B::ActiveTwo},{"activeanimthree",B::ActiveThree},{"activeanimfour",B::ActiveFour},
        {"specialanim",B::Special},{"specialanimtwo",B::SpecialTwo},{"specialanimthree",B::SpecialThree},{"specialanimfour",B::SpecialFour},
        {"superanim",B::Super},{"superanimtwo",B::SuperTwo},{"superanimthree",B::SuperThree},{"superanimfour",B::SuperFour},
        {"idleanim",B::Idle},{"productionanim",B::Production},{"preproductionanim",B::PreProduction},
        {"turretanim",B::Turret},{"lowpower",B::LowPower},{"superlowpower",B::SuperLowPower}};
    auto found=slots.find(name);
    return found==slots.end()?BuildingAnimSlot::None:found->second;
}
bool buildingAnimation(BuildingClass* building,BuildingAnimSlot slot,bool play) {
    if(slot==BuildingAnimSlot::None) return false;
    const auto& art=building->Type->GetBuildingAnim(slot);
    const bool damaged=!building->IsGreenHP(),garrisoned=building->GetOccupantCount()>0;
    const char* name=damaged?art.Damaged:garrisoned?art.Garrisoned:art.Anim;
    if(!*name || !AnimTypeClass::Find(name)) return false;
    if(!play) return true;
    if(building->GetAnim(slot)) building->DestroyNthAnim(slot);
    building->PlayNthAnim(slot,damaged,garrisoned,0);
    return building->GetAnim(slot)!=nullptr;
}
#include "../modules/ArtSp/StatusRules.inc"
#include "runtime/PassiveRegistration.inc"

struct Progress { int count=0; unsigned next=0; };
using Counts = std::map<DWORD,std::map<string,Progress>>;
Counts counts;
// Successful capped activations survive temporary passive removal and ownership changes.
std::map<DWORD,std::map<string,unsigned>> triggerTotals;
// Only nonzero values are stored; layers belong to one unit and one passive ID.
std::map<DWORD,std::map<string,int>> passiveStacks;
int manualStackCount(DWORD unit,const string& skill) {
    auto owner=passiveStacks.find(unit);
    if(owner!=passiveStacks.end()) if(auto value=owner->second.find(skill);value!=owner->second.end()) return value->second;
    return 0;
}
int64_t suppliedStacks(DWORD unit,const string& skill,int research) {
    int64_t layers=research;
    if(auto carrier=transportGrants.find(unit);carrier!=transportGrants.end())
        if(auto grant=carrier->second.find(skill);grant!=carrier->second.end()) layers+=grant->second.layers;
    if(auto aura=auraGrants.find(unit);aura!=auraGrants.end())
        if(auto grant=aura->second.find(skill);grant!=aura->second.end()) layers+=grant->second.layers();
    return layers;
}
// Ownership supplies the first layer. Stackable sources count their first grant once.
// Saves only store manual additions, so existing units need no per-unit migration.
int stackCount(DWORD unit,const string& skill,int research=0) {
    auto supplied=suppliedStacks(unit,skill,research);
    auto def=skills.find(skill);
    int maximum=def==skills.end()?INT_MAX:def->second.stackMax;
    return static_cast<int>(std::min<int64_t>(maximum,manualStackCount(unit,skill)+std::max<int64_t>(1,supplied)));
}
void eraseStacks(DWORD unit,const string& skill) {
    auto found=passiveStacks.find(unit);
    if(found==passiveStacks.end()) return;
    found->second.erase(skill);
    if(found->second.empty()) passiveStacks.erase(found);
}
bool changeStacks(DWORD unit,const string& id,int amount,int maximum,int research=0) {
    int base=manualStackCount(unit,id);
    int before=stackCount(unit,id,research);
    int upper=amount>0?std::max(base,std::max(0,maximum-(before-base))):maximum;
    int after=static_cast<int>(std::clamp<int64_t>(int64_t(base)+amount,0,upper));
    if(after==base) return false;
    if(after) passiveStacks[unit][id]=after;
    else eraseStacks(unit,id);
    return true;
}
using PassengerPassives=std::map<string,int>;
struct SignalChain { DWORD id=0,remaining=1024; };
DWORD nextSignalChain=1;
struct LandingOrder {
    DWORD unit,house,started;
    CellStruct cell;
    string from,to,skill;
    int nextDraw;
    enum class Phase : unsigned { Landing, Stopping, Playing };
    Phase phase=Phase::Landing;
    string animation;
    DWORD animationId=0;
    int animationSlot=-1;
    bool landFirst=false;
};
struct DelayedResults {DWORD due;string skill;int nextDraw;};
struct Event {
    string trigger, kind, relation;
    DWORD holder, attacker, victim;
    int damage, hp, maxHp, state=unknownState;
    CoordStruct impact{};
    bool hasImpact=false, impactInAir=false;
    bool isOrder() const {return trigger=="onmoveorder" || trigger=="onattackorder";}
    std::optional<CoordStruct> blastCenter;
    int ammo=-1, passengers=-1, owner=-1;
    int attackerOwner=-1, victimOwner=-1;
    CoordStruct origin{};
    CellStruct castAim{};
    CellStruct castOrigin{};
    vector<string> snapshot; // skill IDs for a dying or replaced deployer
    double distance=-1; // Horizontal distance in cells, -1 when no target was available.
    std::map<string,int> stackSnapshot;
    int heldStacks(const string& id) const {
        auto it=stackSnapshot.find(id);
        return it==stackSnapshot.end()?1:std::max(1,it->second);
    }
    int targetHp=0,targetMaxHp=0;
    std::optional<int> selfCost;
    std::optional<int> targetCost; // Absent for ground targets and older event snapshots.
    // The action chain and the carrier's queued event draw from the same remaining stacks.
    DWORD consumedTarget=0;
    string consumedKind;
    int consumedOwner=-1;
    CoordStruct consumedPosition{};
    std::shared_ptr<PassengerPassives> passengerPassives;
    DWORD sequenceCast=0; // Only live script callbacks use this, never queued passive events.
    string deathType;
    DWORD deathTeam=0;
    string signal,senderKind,senderRelation;
    int senderHp=0,senderMaxHp=0;
    std::optional<int> senderCost;
    CoordStruct signalSenderPosition{};
    double signalValue=0;
    unsigned signalDepth=0;
    std::shared_ptr<SignalChain> signalChain;
    std::optional<LandingOrder> landing;
    std::optional<DelayedResults> delay;
    vector<DWORD> spawned; // Latest SpawnUnit batch in this action chain, in placement order.
    TechnoTypeClass* holderType=nullptr;
    TechnoTypeClass* targetType=nullptr;
    string registeredType;
    TechnoTypeClass* senderType=nullptr;
    TechnoTypeClass* consumedType=nullptr;
    string formulaPassive;
    bool scriptedHeading=false; // Only the current cast may override its automatic facing.
};
bool matchesEventTarget(const Skill& skill,const Event& event) {
    return (skill.targetTypes.empty() || std::any_of(skill.targetTypes.begin(),skill.targetTypes.end(),[&](auto t){return PlacementRotations::matches(event.targetType,t);})) &&
        (includes(skill.houses,"all") || includes(skill.houses,event.relation)) &&
        (includes(skill.kinds,"all") || includes(skill.kinds,event.kind));
}
vector<Event> pending;
std::multimap<DWORD,Event> delayedResults; // Equal due frames retain insertion order.
vector<std::pair<DWORD,CoordStruct>> impactCenters;
void leaveImpactCenter(DWORD frame) {
    if(!impactCenters.empty() && impactCenters.back().first==frame) impactCenters.pop_back();
}
bool applyingDamage=false;
const int* ownerDamageOverride=nullptr;
std::map<DWORD,std::set<string>> removedPassives;
struct GrantTime {
    unsigned start;
    int duration;
    int remaining(unsigned frame) const {
        if(duration<0) return -1;
        unsigned elapsed=frame-start;
        return elapsed>=static_cast<unsigned>(duration)?0:duration-static_cast<int>(elapsed);
    }
};
struct UnitGrants {
    TechnoClass* unit=nullptr; // Rebound by object ID after loading a game.
    std::map<string,GrantTime> skills;
};
std::map<DWORD,UnitGrants> warheadGrants;
bool rebindGrants=false;
// Native damage and extensions use the registered warhead's identity. Keep the
// radius scoped to this synchronous impact, including re-entrant detonations.
struct SpreadScope {
    DWORD frame;
    WarheadTypeClass* wh;
    float original,effective;
};
vector<SpreadScope> spreadScopes;
struct ExplosionBatch { int first,scale; };
std::map<DWORD,ExplosionBatch> explosionBatches;

// Capture only the impact animation creation stage, after area damage and before
// debris. Phobos can append several AnimList or SplashList objects to the array.
void finishExplosions(DWORD frame) {
    auto batch=explosionBatches.find(frame);
    if(batch==explosionBatches.end()) return;
    for(int i=batch->second.first;i<AnimClass::Array.Count;++i) {
        if(auto anim=AnimClass::Array.Items[i])
            VisualScale::explosions.try_emplace(anim->UniqueID,batch->second.scale);
    }
    explosionBatches.erase(batch);
}
void enterSpread(DWORD frame,WarheadTypeClass* wh,int percent) {
    if(spreadScopes.empty() && (percent==100 || !wh || !(wh->CellSpread>0))) return;
    if(!spreadScopes.empty()) {
        const auto& outer=spreadScopes.back();
        if(outer.wh) outer.wh->CellSpread=outer.original;
    }
    float original=wh?wh->CellSpread:0;
    float effective=original;
    // The native cell-offset table ends at ten cells. Preserve larger mod-defined radii.
    if(percent!=100 && original>0)
        effective=static_cast<float>(std::min(original*(percent/100.0),std::max(10.0,double(original))));
    spreadScopes.push_back({frame,wh,original,effective});
    if(wh) wh->CellSpread=effective;
}
void leaveSpread(DWORD frame) {
    if(spreadScopes.empty() || spreadScopes.back().frame!=frame) return;
    auto top=spreadScopes.back();
    if(top.wh) top.wh->CellSpread=top.original;
    spreadScopes.pop_back();
    if(!spreadScopes.empty()) {
        const auto& outer=spreadScopes.back();
        if(outer.wh) outer.wh->CellSpread=outer.effective;
    }
}
// A bullet, its native area pass and the per-victim damage callbacks can all
// report the same hit. Nested detonations get their own recipient set.
struct ReapplyImpact {
    DWORD frame;
    WarheadTypeClass* wh;
    std::set<DWORD> recipients;
};
vector<ReapplyImpact> reapplyImpacts;
void beginReapplyImpact(DWORD frame,WarheadTypeClass* wh) {
    auto rule=grantRules.find(wh);
    if(!reapplyImpacts.empty() || (rule!=grantRules.end() && rule->second.stackOnReapply))
        reapplyImpacts.push_back({frame,wh,{}});
}
void endReapplyImpact(DWORD frame) {
    if(!reapplyImpacts.empty() && reapplyImpacts.back().frame==frame) reapplyImpacts.pop_back();
}
struct GrantImpact { WarheadTypeClass* wh; CoordStruct at; HouseClass* source; };
std::map<DWORD,GrantImpact> bulletGrantImpacts;
// Ownerless scripted projectiles still need a house for passive-grant filters.
std::map<DWORD,int> passiveBulletOwners;
std::set<DWORD> passiveBullets;
std::set<DWORD> passiveDetonations;
bool holdsResearchGrant(DWORD id,const string& skill);
bool directSuppressed(DWORD id,const string& skill) {
    auto it=removedPassives.find(id);
    if(it==removedPassives.end() || !it->second.contains(skill)) return false;
    if(holdsResearchGrant(id,skill)) return false;
    auto grants=warheadGrants.find(id);
    if(grants==warheadGrants.end()) return true;
    auto entry=grants->second.skills.find(skill);
    return entry==grants->second.skills.end() || !entry->second.remaining(Unsorted::CurrentFrame);
}
bool linkedPassive(DWORD unit,const string& id) {
    auto it=linkedGrants.find(unit);
    return it!=linkedGrants.end() && it->second.contains(id);
}
bool occupantPassive(DWORD unit,const string& id) {
    auto it=occupantGrants.find(unit);
    return it!=occupantGrants.end() && it->second.contains(id);
}
const InfantryClass* nativeSupportedGarrisonShooter(const TechnoClass* unit) {
    if(occupantGrants.empty() || unit->WhatAmI()!=AbstractType::Building || !unit->CanOccupyFire()) return nullptr;
    const auto building=static_cast<const BuildingClass*>(unit);
    const auto infantry=building->Occupants.GetItemOrDefault(building->FiringOccupantIndex);
    return alive(infantry) && occupantGrants.contains(infantry->UniqueID)?infantry:nullptr;
}
bool suppressed(DWORD unit,const string& id) {
    return directSuppressed(unit,id) && !linkedPassive(unit,id) && !occupantPassive(unit,id);
}
bool groundVehicle(TechnoClass* unit) {
    if(!unit || unit->WhatAmI()!=AbstractType::Unit) return false;
    const auto type=unit->GetTechnoType();
    // Type-based: a ground vehicle retains eligibility while temporarily airborne.
    return !type->Naval && !type->JumpJet && !type->BalloonHover && !type->ConsideredAircraft &&
        type->SpeedType!=SpeedType::Winged && type->MovementZone!=MovementZone::Fly;
}
const char* kind(TechnoClass* t) {
    switch(t->WhatAmI()) {
        case AbstractType::Infantry: return "infantry";
        case AbstractType::Unit: return "vehicle";
        case AbstractType::Aircraft: return "aircraft";
        case AbstractType::Building: return "building";
        default: return "other";
    }
}
#include "runtime/UnitMount.inc"

const vector<string>& boundSkills(const char* typeID) {
    if (!ready) readSkills();
    auto [it, fresh] = bindings.try_emplace(typeID);
    if(fresh) {
        it->second=readBoundPassiveIds(typeID);
        const auto type=lower(typeID);
        if(auto map=mapPassiveBindings.find(type);map!=mapPassiveBindings.end() &&
           validatePassiveReferenceCase(typeID,"Starfall.Passives",map->second))
            for(const auto& id:split(map->second)) if(!includes(it->second,id)) it->second.push_back(id);
        if(auto found=scriptBindings.find(type);found!=scriptBindings.end())
            for(const auto& id:found->second) if(skills.contains(id) && !includes(it->second,id)) it->second.push_back(id);
        for(const auto& id:it->second) if(!skills.contains(id))
            configLog("["+string(typeID)+"] Starfall.Passives="+id+" - 引用的被动未注册或已停用");
    }
    return it->second;
}
std::map<string,vector<string>> mountedBindings;
const vector<string>& unitSkills(TechnoClass* unit) {
    const auto type=unit->GetTechnoType()->ID;
    if(!UnitMount::mounted(unit)) return boundSkills(type);
    auto [it,added]=mountedBindings.try_emplace(type);
    if(added) it->second=readBoundPassiveIds(type);
    return it->second;
}
#include "runtime/ResearchPassives.inc"
int researchLayers(TechnoClass* unit,const string& id,GrantRead mode=GrantRead::Sync) {
    const auto& layers=researchLayers(unit,mode);
    auto it=layers.find(id);
    return it==layers.end() || directSuppressed(unit->UniqueID,id)?0:it->second;
}
int heldUnitStacks(TechnoClass* unit,const string& id,GrantRead mode=GrantRead::Sync) {
    return stackCount(unit->UniqueID,id,researchLayers(unit,id,mode));
}
bool ownsPassive(TechnoClass* unit,const string& id,GrantRead mode=GrantRead::Sync);
int unitStacks(TechnoClass* unit,const string& id) {
    return unit && ownsPassive(unit,id)?heldUnitStacks(unit,id):0;
}
bool changeUnitStacks(TechnoClass* unit,const string& id,int amount,int maximum) {
    return changeStacks(unit->UniqueID,id,amount,maximum,researchLayers(unit,id));
}
bool researchSkills(TechnoClass* unit,vector<string>* active=nullptr,GrantRead mode=GrantRead::Sync) {
    const auto& held=researchLayers(unit,mode);
    if(active) for(const auto& [id,layers]:held)
        if(!includes(*active,id)) active->push_back(id);
    return !held.empty();
}
bool directExtraSkills(TechnoClass* unit,vector<string>* active,GrantRead mode=GrantRead::Sync) {
    bool found=researchSkills(unit,active,mode);
    if(auto grants=transportGrants.find(unit->UniqueID);grants!=transportGrants.end()) {
        found=true;
        if(active) for(const auto& [id,grant]:grants->second) if(!includes(*active,id)) active->push_back(id);
    }
    if(auto aura=auraGrants.find(unit->UniqueID);aura!=auraGrants.end()) {
        found=true;
        if(active) for(const auto& grant:aura->second) if(!includes(*active,grant.first)) active->push_back(grant.first);
    }
    if(!spawnGrants.empty() && unit->SpawnOwner) {
        auto grant=spawnGrants.find(unit->UniqueID);
        auto parent=unit->SpawnOwner;
        if(grant!=spawnGrants.end() && TechnoClass::Array.FindItemIndex(parent)>=0 && grant->second.parent==parent->UniqueID &&
           alive(parent) && parent->IsOnMap && !parent->InLimbo && parent->Owner==unit->Owner) {
            found=true;
            if(active) for(const auto& id:grant->second.ids) if(!includes(*active,id)) active->push_back(id);
        }
    }
    auto it=warheadGrants.find(unit->UniqueID);
    if(it!=warheadGrants.end()) for(const auto& [id,time]:it->second.skills) {
        if(!time.remaining(Unsorted::CurrentFrame)) continue;
        found=true;
        if(!active) break;
        if(!includes(*active,id)) active->push_back(id);
    }
    return found;
}
bool extraSkills(TechnoClass* unit,vector<string>* active=nullptr,GrantRead mode=GrantRead::Sync) {
    bool direct=directExtraSkills(unit,active,mode);
    if(auto grants=occupantGrants.find(unit->UniqueID);grants!=occupantGrants.end()) {
        direct=true;
        if(active) for(const auto& id:grants->second) if(!includes(*active,id)) active->push_back(id);
    }
    if(UnitMount::mounted(unit)) return direct;
    auto links=linkedGrants.find(unit->UniqueID);
    if(links==linkedGrants.end()) return direct;
    if(active) for(const auto& id:links->second) if(!includes(*active,id)) active->push_back(id);
    return true;
}
bool ownsDirectPassive(TechnoClass* unit,const string& id) {
    if(!skills.contains(id) || directSuppressed(unit->UniqueID,id)) return false;
    auto ids=unitSkills(unit);
    directExtraSkills(unit,&ids);
    return includes(ids,id);
}
void reconcileUnitStacks(TechnoClass* unit) {
    if(!unit) return;
    auto group=passiveStacks.find(unit->UniqueID);
    if(group==passiveStacks.end()) return;
    auto ids=unitSkills(unit);extraSkills(unit,&ids);
    for(auto it=group->second.begin();it!=group->second.end();) {
        auto skill=skills.find(it->first);
        if(skill==skills.end() || skill->second.stackMax==1 || suppressed(unit->UniqueID,it->first) || !includes(ids,it->first)) it=group->second.erase(it);
        else {it->second=std::min(it->second,skill->second.stackMax-1);++it;}
    }
    if(group->second.empty()) passiveStacks.erase(group);
}
void reconcileAllStacks() {
    if(passiveStacks.empty()) return;
    for(auto unit:TechnoClass::Array) if(unit && passiveStacks.contains(unit->UniqueID)) reconcileUnitStacks(unit);
}

// These checks are presentation-only. Never gate synchronized results or
// consume scenario randomness based on the local listener.
bool hearsAudio(AudioAudience audience,HouseClass* owner,HouseClass* listener) {
    if(audience==AudioAudience::All) return true;
    if(!owner || !listener || listener->IsObserver()) return false;
    return listener==owner || (audience==AudioAudience::Allies && owner->IsAlliedWith(listener));
}
#include "runtime/AudioRules.inc"
void playActionSound(const string& name,const CoordStruct& at,HouseClass* owner,AudioAudience audience=AudioAudience::Inherit);
void playEVA(const string& name,HouseClass* owner,AudioAudience audience=AudioAudience::Inherit) {
    int index=VoxClass::FindIndex(name.c_str());
    if(index>=0) AudioRules::playVoice(index,owner,audience);
    else {
        static string lastMissing;
        if(lastMissing!=name) configLog("PlayEVA: unknown EVA "+name);
        lastMissing=name;
    }
}
void playTriggerAudio(const Skill& skill,HouseClass* owner,const CoordStruct& at) {
    if(!skill.triggerSound.empty()) playActionSound(skill.triggerSound,at,owner,skill.triggerSoundAudience);
    if(!skill.triggerEVA.empty()) playEVA(skill.triggerEVA,owner,skill.triggerEVAAudience);
}
#include "../modules/ArtSp/PassiveStats.inc"
#include "runtime/PassiveStates.inc"
#include "runtime/Stun.inc"
#include "runtime/Taunt.inc"
#include "../modules/ActSp/UnitOrders.inc"
#include "../modules/ActSp/FixedWing.inc"
#include "runtime/PassiveTooltips.inc"

TechnoClass* Mount::acquire(FootClass* child) {
    int range=0;
    for(int i=0;i<2;++i) {
        auto slot=child->GetWeapon(i);
        if(slot && slot->WeaponType) range=std::max(range,child->GetWeaponRange(i));
    }
    if(range<=0) return nullptr;
    auto origin=child->Transporter?child->Transporter:child;
    TechnoClass* best=nullptr;
    int bestScore=INT_MIN,distance=INT_MAX;
    constexpr int kinds=(1<<int(AbstractType::Aircraft))|(1<<int(AbstractType::Unit))|
        (1<<int(AbstractType::Infantry))|(1<<int(AbstractType::Building));
    auto visit=[&](TechnoClass* unit) {
        if(!alive(unit) || !automaticCandidate(child,unit) || !usable(child,unit)) return false;
        int score=0;
        auto scratch=CoordStruct::Empty;
        if(!child->CanAutoTargetObject(ThreatType::Range,kinds,-1,unit,&score,UINT_MAX,&scratch)) return false;
        auto d=origin->DistanceFrom(unit);
        if(!best || score>bestScore || (score==bestScore && (d<distance || (d==distance && unit->UniqueID<best->UniqueID)))) {
            best=unit;bestScore=score;distance=d;
        }
        return false;
    };
    if(range<=32*256) visitNearbyCells(origin->GetMapCoords(),(range+255)/256+2,true,visit);
    else for(auto unit:TechnoClass::Array) visit(unit);
    return best;
}

struct Transition {int rank; bool deployed;};
std::map<DWORD,Transition> previousState;
std::set<DWORD> reportedDeaths;
std::map<DWORD,Event> shots;
double distanceCells(const CoordStruct& a,const CoordStruct& b) {
    return std::hypot(static_cast<double>(a.X)-b.X,static_cast<double>(a.Y)-b.Y)/256.0;
}
Event eventSnapshot(const char* name,TechnoClass* holder,TechnoClass* other,TechnoClass* attacker,TechnoClass* victim,int damage) {
    if(alive(holder)) reconcileUnitStacks(holder);
    const char* rel="none";
    if(other && other->Owner && holder->Owner)
        rel=other->Owner==holder->Owner?"self":holder->Owner->IsAlliedWith(other->Owner)?"allies":other->Owner->IsNeutral()?"neutral":"enemies";
    auto type=holder->GetTechnoType();
    auto hp=UnitHealth::read(holder,type->Strength);
    Event e{name,other?kind(other):"none",rel,holder->UniqueID,attacker?attacker->UniqueID:0,
            victim?victim->UniqueID:0,damage,hp.current,hp.maximum,stateOf(holder)};
    if(e.trigger=="ondeath") {
        e.deathType=type->ID;
        if(holder->WhatAmI()!=AbstractType::Building) {
            auto team=static_cast<FootClass*>(holder)->Team;
            if(team && team->Owner==holder->Owner) {
                if(team->UniqueID==static_cast<DWORD>(-1)) team->Create_ID();
                e.deathTeam=team->Fetch_ID();
            }
        }
    }
    e.selfCost=type->Cost;
    e.holderType=type;
    e.senderKind=kind(holder);
    e.origin=holder->GetCenterCoords();
    if(auto stacks=passiveStacks.find(holder->UniqueID);stacks!=passiveStacks.end())
        for(const auto& [id,extra]:stacks->second) e.stackSnapshot[id]=heldUnitStacks(holder,id);
    if(auto grants=transportGrants.find(holder->UniqueID);grants!=transportGrants.end())
        for(const auto& [id,grant]:grants->second) e.stackSnapshot[id]=heldUnitStacks(holder,id);
    if(auto grants=auraGrants.find(holder->UniqueID);grants!=auraGrants.end())
        for(const auto& [id,grant]:grants->second)
            if(grant.layers()) e.stackSnapshot[id]=heldUnitStacks(holder,id);
    for(const auto& [id,layers]:researchLayers(holder))
        if(!directSuppressed(holder->UniqueID,id)) e.stackSnapshot[id]=stackCount(holder->UniqueID,id,layers);
    if(other) {
        e.distance=distanceCells(e.origin,other->GetCenterCoords());
        auto targetType=other->GetTechnoType();
        e.targetType=targetType;
        e.targetCost=targetType->Cost;
        auto target=UnitHealth::read(other,targetType->Strength);
        if(target.maximum>0) {e.targetMaxHp=target.maximum;e.targetHp=std::clamp(target.current,0,target.maximum);}
    }
    if(!impactCenters.empty()) e.blastCenter=impactCenters.back().second;
    if(victim) {e.hasImpact=true;e.impact=victim->GetCoords();e.impactInAir=victim->IsInAir();}
    e.ammo=type->Ammo<0?-1:holder->Ammo;
    e.passengers=holder->Passengers.NumPassengers;
    e.owner=holder->Owner?holder->Owner->ArrayIndex:-1;
    if(attacker && attacker->Owner) e.attackerOwner=attacker->Owner->ArrayIndex;
    if(victim && victim->Owner) e.victimOwner=victim->Owner->ArrayIndex;
    return e;
}
DWORD eventTarget(const Event& e);
bool meetsEventFormula(const Skill& skill,const Event& event,TechnoClass* holder) {
    if(skill.conditionFormula.expression.empty()) return true;
    auto distance=event.distance>=0?std::optional<double>{event.distance}:std::nullopt;

    HealthFormula::Values target{event.targetHp,event.targetMaxHp,event.targetCost};
    std::optional<HealthFormula::Values> sender;
    if(event.trigger=="onsignal") sender=HealthFormula::Values{event.senderHp,event.senderMaxHp,event.senderCost};
    bool missing=false;
    auto value=skill.conditionFormula.expression.evaluate(event.hp,event.maxHp,event.damage,distance,
        event.heldStacks(skill.id),target,&missing,event.selfCost,event.ammo,
        event.passengers>=0?std::optional<int>{event.passengers}:std::nullopt,sender,
        event.trigger=="onsignal"?std::optional<double>{event.signalValue}:std::nullopt,std::nullopt,event.owner,Research::counter,moveDistance(skill.conditionFormula,holder),event.holder,eventTarget(event),Logistics::cargoCount,nullptr,StatusHUD::context(holder,skill.id));
    if(!value) {if(!missing) skill.conditionFormula.report();return false;}
    return *value!=0;
}
bool interested(TechnoClass* unit,const char* trigger,vector<string>* snapshot=nullptr) {
    if(!unit) return false;
    auto ids=unitSkills(unit);
    extraSkills(unit,&ids);
    bool any=false;
    for(const auto& id:ids) {
        auto it=skills.find(id);
        if(it==skills.end() || it->second.trigger!=trigger || suppressed(unit->UniqueID,id)) continue;
        any=true;
        if(!snapshot) break;
        snapshot->push_back(id);
    }
    return any;
}
void forgetGain(DWORD unit,const string& id) {
    auto it=gainSeen.find(unit);
    if(it==gainSeen.end()) return;
    std::erase(it->second,id);
    if(it->second.empty()) gainSeen.erase(it);
}
void observeGains(TechnoClass* unit) {
    if(!anyGainSkills || !alive(unit)) return;
    vector<string> current;
    auto held=unitSkills(unit);
    extraSkills(unit,&held);
    for(const auto& id:held) {
        auto it=skills.find(id);
        if(it!=skills.end() && !suppressed(unit->UniqueID,id) &&
           (it->second.trigger=="onpassivegained" || it->second.gainAnim)) current.push_back(id);
    }
    auto old=gainSeen.find(unit->UniqueID);
    if(current.empty()) {if(old!=gainSeen.end()) gainSeen.erase(old);return;}
    if(!unit->IsOnMap || unit->InLimbo) {
        // Remember continuing ownership while transported. Defer first acquisition until placement.
        if(old!=gainSeen.end()) {
            std::erase_if(old->second,[&](const string& id){return !includes(current,id);});
            if(old->second.empty()) gainSeen.erase(old);
        }
        return;
    }
    vector<string> added;
    for(const auto& id:current) if(old==gainSeen.end() || !includes(old->second,id)) added.push_back(id);
    if(!added.empty()) {
        vector<string> events;
        for(const auto& id:added) {
            const auto& skill=skills.at(id);
            if(skill.gainAnim) playSkillAnim(skill.gainAnim,unit,unit->Location,unit->Owner);
            if(skill.trigger=="onpassivegained") events.push_back(id);
        }
        if(!events.empty()) {
            auto e=eventSnapshot("onpassivegained",unit,nullptr,unit,unit,0);
            e.snapshot=std::move(events);pending.push_back(std::move(e));
        }
    }
    if(old==gainSeen.end() || old->second!=current) gainSeen[unit->UniqueID]=std::move(current);
}
void tickGains() {
    flushResearchUnits();
    if(!anyGainSkills || (!seedGainObservers && pendingGainUnits.empty())) return;
    std::set<DWORD> changed;
    changed.swap(pendingGainUnits);
    if(seedGainObservers) {
        for(auto unit:TechnoClass::Array) if(unit) {
            observeGains(unit);
        }
        seedGainObservers=false;
        return;
    }
    for(auto id:changed) {
        TargetClass ref;
        ref.m_ID=id;
        ref.m_RTTI=static_cast<unsigned char>(AbstractType::Abstract);
        observeGains(ref.As_Techno());
    }
}
void capture(const char* event,TechnoClass* holder,TechnoClass* other,TechnoClass* attacker,TechnoClass* victim,int damage,unsigned entryKind=0) {
    if(applyingDamage || !passiveDetonations.empty() || !alive(holder)) return;
    vector<string> ids;
    if(!interested(holder,event,&ids)) return;
    if(entryKind) {
        std::erase_if(ids,[&](const string& id){return !(skills.at(id).entryKinds&entryKind);});
        if(ids.empty()) return;
    }
    auto e=eventSnapshot(event,holder,other,attacker,victim,damage);
    e.snapshot=std::move(ids);
    pending.push_back(std::move(e));
}
void captureEntry(unsigned kind,TechnoClass* host,FootClass* entrant) {
    if(interactionEvents.entrant&kind) capture("onenter",entrant,host,entrant,host,0,kind);
    if(interactionEvents.host&kind) capture("onunitentered",host,entrant,host,entrant,0,kind);
}
void captureOrder(TechnoClass* unit,bool attack,AbstractClass* goal) {
    const char* trigger=attack?"onattackorder":"onmoveorder";
    if(!(attack?anyAttackOrders:anyMoveOrders) || !alive(unit) || !unit->IsOnMap || unit->InLimbo) return;
    vector<string> ids;
    if(!interested(unit,trigger,&ids)) return;
    if(!goal) return;
    auto other=abstract_cast<TechnoClass*>(goal);
    if(other && (!alive(other) || !other->IsOnMap || other->InLimbo)) return;
    const auto point=other?other->GetCenterCoords():goal->GetCoords();
    if(!MapClass::Instance.IsWithinUsableArea(CellClass::Coord2Cell(point),false)) return;
    auto e=eventSnapshot(trigger,unit,other,unit,other,0);
    e.impact=point;e.hasImpact=true;e.distance=distanceCells(e.origin,point);
    e.snapshot=std::move(ids);
    pending.push_back(std::move(e));
}
void handleObjectOrder(TechnoClass* unit,EventClass& command) {
    const bool formation=command.Type==EventType::MegaMissionF;
    const auto mission=static_cast<Mission>(formation?command.MegaMissionF.Mission:command.MegaMission.Mission);
    auto& target=formation?command.MegaMissionF.Target:command.MegaMission.Target;
    auto& destination=formation?command.MegaMissionF.Destination:command.MegaMission.Destination;
    bool attack=mission==Mission::Attack;
    if(mission==Mission::AttackMove) attack=target.m_RTTI!=0 && destination.m_RTTI==0;
    const bool moving=mission==Mission::Move || mission==Mission::QMove;
    auto& goalRef=attack && target.m_RTTI?target:destination;
    if(!UnitMount::links.empty()) {
        auto commandKind=attack?Mount::Command::Engage:moving?Mount::Command::Move:Mount::Command::Release;
        Mount::order(unit,attack?goalRef.As_Abstract():nullptr,commandKind);
    }
    if(!attack && !moving && mission!=Mission::AttackMove) return;
    if(attack?anyAttackOrders:anyMoveOrders) captureOrder(unit,attack,goalRef.As_Abstract());
}
// Keep a separate clock for every instance/skill. The first tick is due one
// complete interval after acquisition. Leaving the map or losing the skill resets it.
struct PeriodicClock { unsigned start; bool seen; };
std::map<TimerKey,PeriodicClock> periodic;
bool expiryScheduled=false;
unsigned nextExpiry=0;
#include "runtime/PassiveGrants.inc"

void tickIntervals() {
    if(!anyIntervals && periodic.empty()) return;
    const unsigned frame=Unsorted::CurrentFrame;
    for(auto& [key,timer]:periodic) timer.seen=false;
    vector<string> ids;
    for(auto* unit:TechnoClass::Array) {
        if(!alive(unit) || !unit->IsOnMap || unit->InLimbo) continue;
        ids.clear();
        if(!interested(unit,"oninterval",&ids)) continue;
        for(const auto& id:ids) {
            auto& timer=periodic.try_emplace({unit->UniqueID,id},PeriodicClock{frame,true}).first->second;
            timer.seen=true;
            if(unit->TemporalTargetingMe || Stasis::frozen(unit) || HexRuntime::timeStopped(unit)) {++timer.start;continue;}
            if(frame-timer.start<static_cast<unsigned>(skills.at(id).interval)) continue;
            timer.start=frame;
            auto aim=unit->Target;
            auto other=aim && (aim->AbstractFlags & AbstractFlags::Techno)!=AbstractFlags::None
                ? static_cast<TechnoClass*>(aim) : nullptr;
            auto e=eventSnapshot("oninterval",unit,other,unit,other,0);
            if(aim) {e.impact=aim->GetCoords(); e.hasImpact=true;if(!other) e.distance=distanceCells(e.origin,e.impact);}
            e.snapshot.push_back(id);
            pending.push_back(std::move(e));
        }
    }
    std::erase_if(periodic,[](const auto& item){return !item.second.seen;});
}
void observeTransitions() {
    shots.clear(); // failed firing attempts have no event
    pendingShotRearm.clear();
    if(!observePromotions && !observeDeployments) return;
    vector<string> ids;
    for(auto* u:TechnoClass::Array) {
        if(!alive(u)) continue;
        ids=unitSkills(u);
        extraSkills(u,&ids);
        bool promo=false,deploy=false;
        for(const auto& id:ids) {
            const auto it=skills.find(id);
            if(it==skills.end()) continue;
            const auto& trigger=it->second.trigger;
            if(observePromotions && !promo && (trigger=="onpromote" || trigger=="onpromoteveteran" || trigger=="onpromoteelite"))
                promo=!suppressed(u->UniqueID,id);
            else if(observeDeployments && !deploy && trigger=="ondeploy")
                deploy=!suppressed(u->UniqueID,id);
            if(promo==observePromotions && deploy==observeDeployments) break;
        }
        if(!promo && !deploy) { previousState.erase(u->UniqueID); continue; }
        bool deployed=deploy && deploymentOf(u)==DeployPosture::Deployed;
        int rank=u->Veterancy.IsElite()?2:u->Veterancy.IsVeteran()?1:0;
        Transition now{rank,deployed};
        auto [it,fresh]=previousState.try_emplace(u->UniqueID,now);
        if(!fresh) {
            if(promo && rank>it->second.rank) {
                capture("onpromote",u,nullptr,u,u,0);
                capture(rank==2?"onpromoteelite":"onpromoteveteran",u,nullptr,u,u,0);
            }
            if(deployed && !it->second.deployed) capture("ondeploy",u,nullptr,u,u,0);
            it->second=now;
        }
    }
}
#include "runtime/RewardText.inc"
TechnoTypeClass* resultUnitType(const ActionTypeRef&,const Event&,TechnoClass*);
#include "runtime/TypeRecipes.inc"
#include "runtime/EquipmentRecipes.inc"
#include "runtime/PassiveActions.inc"
bool applyResults(const Skill&,Event&,TechnoClass*&,Objects&,int);
#include "../modules/ActSp/Training.inc"
#include "runtime/ReinforcementPods.inc"
#include "LuaAnim.inc"
std::map<string,Skill> researchActionSteps;
#include "LuaSkillActions.inc"
#include "OrdnanceEffects.inc"
#include "WarheadScripts.inc"

bool playEventAnim(const Skill& s,const Event& e,TechnoClass* holder,const Objects& objects) {
    auto owner=holder?holder->Owner:e.owner>=0 && e.owner<HouseClass::Array.Count?HouseClass::Array.Items[e.owner]:nullptr;
    if(s.animTarget=="self" || e.trigger=="ondeploy" || e.trigger=="onpromote" || e.trigger=="onpromoteveteran" || e.trigger=="onpromoteelite" || e.trigger=="onpassivegained")
        return playSkillAnim(s.triggerAnim,holder,e.origin,owner)!=nullptr;
    bool attacker=e.trigger=="ontakedamage" || e.trigger=="ondeath";
    if(auto unit=findLive(objects,attacker?e.attacker:e.victim))
        return playSkillAnim(s.triggerAnim,unit,unit->Location,owner)!=nullptr;
    return !attacker && e.hasImpact && playSkillAnim(s.triggerAnim,nullptr,e.impact,owner);
}
#include "runtime/LandingTransform.inc"
size_t drawRandomAction(const Skill& skill) {
    int pick=ScenarioClass::Instance->Random.RandomRanged(1,skill.randomActionTotal);
    size_t index=0;
    while(index<skill.randomActionWeights.size() && (pick-=skill.randomActionWeights[index])>0) ++index;
    return index;
}

bool applyResults(const Skill& s,Event& e,TechnoClass*& holder,Objects& objects,int firstDraw=0) {
    bool success=false;
    Event actionEvent=e;
    actionEvent.formulaPassive=s.id;
    int draws=s.randomActionCount?s.randomActionCount:static_cast<int>(s.actions.size());
    for(int draw=firstDraw;draw<draws;++draw) {
        const size_t index=s.randomActionCount?drawRandomAction(s):static_cast<size_t>(draw);
        if(index>=s.actions.size()) continue;
        const auto& action=s.actions[index];
        if(action.target=="spawned" && stopsSequenceOnFailure(action.action) && !hasLiveSpawned(actionEvent,objects)) continue;
        // Keep the last live position if this action destroys the holder.
        if(holder && s.actions.size()>1) actionEvent.origin=holder->GetCenterCoords();

        if(action.action=="delay") {
            const DWORD due=static_cast<DWORD>(Unsorted::CurrentFrame)+action.duration;
            actionEvent.delay=DelayedResults{due,s.id,draw+1};
            delayedResults.emplace(due,std::move(actionEvent));
            return true;
        }
        if(action.landFirst || action.transformAnim) {
            auto to=resultUnitType(action.unitType,actionEvent,holder);
            if(!to) break;
            auto unit=findLive(objects,resultTarget(action,actionEvent));
            if(action.transformAnim && unit && unit->WhatAmI()==AbstractType::Unit &&
                canTransformUnit(unit,to,publicPhobosConverter(),action.landFirst,true)) {
                return queueTransformAnimation(static_cast<UnitClass*>(unit),to,action,s,actionEvent,draw+1) || success;
            }
            if(action.landFirst && unit && unit->GetTechnoType()->Locomotor==LocomotionClass::CLSIDs::Jumpjet &&
                groundFlightPair(unit->GetTechnoType(),to,true) && (!action.transformAnim || unit->WhatAmI()==AbstractType::Unit)) {
                if(landingSites.contains(unit->UniqueID)) break;
                auto converter=publicPhobosConverter();
                if(canTransformUnit(unit,to,converter,true)) {
                    if(!landingSiteFree(static_cast<FootClass*>(unit),to,unit->GetMapCoords())) break;
                    if(!transformUnit(unit,to,converter,true)) break;
                    success=true;
                    continue;
                }
                return queueLanding(static_cast<FootClass*>(unit),to,s,actionEvent,draw+1,action.transformAnim) || success;
            }
            if(action.transformAnim) break;
        }
        bool changed=apply(action,actionEvent,holder,objects,e.heldStacks(s.id));
        if(actionEvent.scriptedHeading) e.scriptedHeading=true;
        if(changed) success=true;
        if(e.trigger!="ondeath") holder=findLive(objects,e.holder);
        if(!holder && e.trigger=="ontraining") break;
        if(!changed && (action.landFirst || (!s.randomActionCount && stopsSequenceOnFailure(action.action)))) break;
    }
    return success;
}
void recordTrigger(const Skill& skill,DWORD uid,TechnoClass* holder) {
    if(skill.maxTriggers<=0 && !skill.trackTriggers) return;
    auto& total=triggerTotals[uid][skill.id];
    if(total<INT_MAX) ++total;
    if(skill.maxTriggers>0 && skill.removeOnMaxTriggers && total>=static_cast<unsigned>(skill.maxTriggers) && holder)
        removeHeldPassive(holder,skill.id);
}

void dispatch() {
    while(!delayedResults.empty() && delayedResults.begin()->first<=static_cast<DWORD>(Unsorted::CurrentFrame)) {
        auto first=delayedResults.begin();
        pending.push_back(std::move(first->second));
        delayedResults.erase(first);
    }
    if(pending.empty()) return;
    Objects objects;
    for(auto* t : TechnoClass::Array) if(alive(t)) objects.emplace(t->UniqueID,t);
    activeObjects=&objects;
    auto events=std::move(pending);
    pending.clear();
    landingSites.clear();
    for(const auto& e:events) if(e.landing) landingSites.emplace(e.landing->unit,e.landing->cell);
    for(auto& e:events) {
        auto holder=findLive(objects,e.holder);
        if(e.trigger!="ondeath" && (Stasis::frozen(holder) || HexRuntime::timeStopped(holder))) {
            if(e.landing || e.delay) pending.push_back(std::move(e));
            continue;
        }
        if(e.landing || e.delay) {
            if(e.landing) {
                auto status=advanceLanding(*e.landing,objects);
                if(status==LandingStatus::Waiting) {pending.push_back(std::move(e));continue;}
                landingSites.erase(e.landing->unit);
                if(status==LandingStatus::Failed) continue;
            } else if(!holder && e.trigger!="ondeath" && e.trigger!="onkill") continue;
            const string id=e.delay?e.delay->skill:e.landing->skill;
            const int next=e.delay?e.delay->nextDraw:e.landing->nextDraw;
            e.delay.reset();
            e.landing.reset();
            if(e.trigger=="ondeath") holder=nullptr;
            const Skill* skill=nullptr;
            if(e.trigger=="ontraining") skill=Training::resultsFor(id);
            else if(e.trigger=="onpickup" && e.snapshot.size()==1) {
                if(auto it=pickupTypes.find(e.snapshot.front());it!=pickupTypes.end()) skill=&it->second.reward;
            } else if(e.trigger=="onweaponfire") {
                if(auto it=weaponScripts.find(id);it!=weaponScripts.end()) skill=&it->second;
            } else if(auto it=skills.find(id);it!=skills.end()) skill=&it->second;
            if(skill && skill->id==id) applyResults(*skill,e,holder,objects,next);
            continue;
        }
        bool death=e.trigger=="ondeath";
        if(death) holder=nullptr;
        // A parasite can kill its victim and be removed while exiting it, before
        // queued events run. Preserve already-earned kill location/owner effects.
        const bool detached=death || (!holder && e.trigger=="onkill");
        if(!holder && !detached) continue;
        if(e.trigger=="onweaponfire") {
            if(e.snapshot.size()==1) {
                auto script=weaponScripts.find(e.snapshot.front());
                if(script!=weaponScripts.end()) applyResults(script->second,e,holder,objects);
            }
            continue;
        }
        if(e.trigger=="onpickup") {
            if(e.snapshot.size()==1) {
                auto type=pickupTypes.find(e.snapshot.front());
                if(type!=pickupTypes.end()) applyResults(type->second.reward,e,holder,objects);
            }
            continue;
        }
        auto active=e.snapshot;
        if(active.empty()) {
            if(!holder) continue;
            active=unitSkills(holder);extraSkills(holder,&active);
        }
        for(const auto& id:active) {
            auto it=skills.find(id);
            if(it==skills.end()) continue;
            const Skill& s=it->second;
            if(e.trigger=="onsignal") {
                vector<string> held;interested(holder,"onsignal",&held);
                if(!includes(held,id) || s.signal!=e.signal ||
                   (!includes(s.senderHouses,"all") && !includes(s.senderHouses,e.senderRelation)) ||
                   (!includes(s.senderKinds,"all") && !includes(s.senderKinds,e.senderKind))) continue;
            }
            if(suppressed(e.holder,id) || s.trigger!=e.trigger || !meetsState(s,e.state,e.hp,e.maxHp,e.ammo,e.passengers) || !meetsEventFormula(s,e,holder) ||
               !matchesEventTarget(s,e)) continue;
            if(s.maxTriggers>0) {
                auto unit=triggerTotals.find(e.holder);
                if(unit!=triggerTotals.end()) {
                    auto total=unit->second.find(id);
                    if(total!=unit->second.end() && total->second>=static_cast<unsigned>(s.maxTriggers)) continue;
                }
            }
            auto& p=counts[e.holder][id];
            unsigned frame=Unsorted::CurrentFrame;
            if(frame<p.next || ++p.count<s.count) continue;
            p.count=0;
            if(s.chance==0 || (s.chance<100 && ScenarioClass::Instance->Random.RandomRanged(1,100)>s.chance)) continue;
            bool played=s.triggerAnim && playEventAnim(s,e,holder,objects);
            if(s.hasTriggerAudio()) {
                playTriggerAudio(s,HouseClass::Array.GetItemOrDefault(e.owner),holder?holder->GetCenterCoords():e.origin);
                played=true;
            }
            bool success=s.actions.empty() && played;
            if(applyResults(s,e,holder,objects)) success=true;
            if(success) recordTrigger(s,e.holder,holder);
            if(detached) continue;
            if(!holder) break;
            if(success && !suppressed(e.holder,id)) counts[e.holder][id].next=frame+s.cooldown;
        }
        if(detached) counts.erase(e.holder);
    }
    activeObjects=nullptr;
}
// Damage interception must finish synchronously, before the engine subtracts HP.
int adjustPendingDamage(const char* trigger,TechnoClass* holder,TechnoClass* other,
                        TechnoClass* attacker,TechnoClass* victim,int damage) {
    vector<string> ids;
    if(Stasis::frozen(holder) || !interested(holder,trigger,&ids)) return damage;
    auto e=eventSnapshot(trigger,holder,other,attacker,victim,damage);
    for(const auto& id:ids) {
        auto it=skills.find(id);
        if(it==skills.end() || suppressed(e.holder,id)) continue;
        const auto& skill=it->second;
        e.damage=damage;
        if(!meetsState(skill,e.state,e.hp,e.maxHp,e.ammo,e.passengers) || !meetsEventFormula(skill,e,holder) ||
           !matchesEventTarget(skill,e)) continue;
        if(skill.maxTriggers>0) {
            auto unit=triggerTotals.find(e.holder);
            if(unit!=triggerTotals.end()) {
                auto total=unit->second.find(id);
                if(total!=unit->second.end() && total->second>=static_cast<unsigned>(skill.maxTriggers)) continue;
            }
        }
        auto& progress=counts[e.holder][id];
        unsigned frame=Unsorted::CurrentFrame;
        if(frame<progress.next || ++progress.count<skill.count) continue;
        progress.count=0;
        if(skill.chance==0 || (skill.chance<100 && ScenarioClass::Instance->Random.RandomRanged(1,100)>skill.chance)) continue;
        bool success=false;

        int stacks=e.heldStacks(id);
        for(const auto& action:skill.actions) {
            if(action.action=="runscript") {
                e.formulaPassive=id;
                e.damage=damage;
                success|=invokeSkillScript(action,e,nullptr,stacks,&damage);
                if(!damage) break;
                continue;
            }
            auto adjusted=pendingDamageAmount(action,e,damage,stacks,holder,skill.id);
            if(!adjusted) continue;
            damage=*adjusted;success=true;
            if(!damage) break;
        }
        if(!success) continue;
        progress.next=frame+skill.cooldown;
        auto animTarget=skill.animTarget=="target"?other:holder;
        if(skill.triggerAnim && animTarget) playSkillAnim(skill.triggerAnim,animTarget,animTarget->GetCenterCoords(),holder->Owner);
        if(skill.hasTriggerAudio()) playTriggerAudio(skill,holder->Owner,holder->GetCenterCoords());
        recordTrigger(skill,e.holder,holder);
        if(!damage) break;
    }
    return damage;
}

bool recheckLoadedStages=false;
void reset() {
    Training::rules.clear();Training::queues.clear();
    randomShotState.clear();pendingShotRearm.clear();
    ArtSp::TurretModels::reset();
    ActSp::TurretArc::reset();
    DirectControl::types.clear();DirectControl::states.clear();DirectControl::facing.clear();DirectControl::hasLocks=false;
    PlacementRotations::clear();
    ActSp::NestedOpenTopped::enabled=false;
    ActSp::AirShrapnel::enabled=false;
    PlacementExclusion::clear();
    ActSp::Decoys::reset();
    RegisteredTypes::types.clear();
    EquipmentRecipes::designs.clear();
    EquipmentRecipes::byRecipe.clear();
    TypeRecipes::byRecipe.clear();
    TypeRecipes::mapOverrides.clear();
    UnitOrders::orders.clear();UnitOrders::definitions.clear();CommandBarOrders::entries.clear();
    FixedWing::types.clear();FixedWing::flights.clear();
    recheckLoadedStages=false;
    bombSnapshots.clear();
    bombKeys.clear();
    rebindBombKeys=false;
    bombImpacts.clear();
    warheadScriptImpacts.clear();
    runningWarheadScripts.clear();
    pickupTypes.clear();
    groundPickups.clear();
    SonicRipple::clear();
    ArtSp::Tracers::clearTrails();
    ArtSp::Tracers::clearRules();
    ArtSp::TipsLabel::clear();
    Logistics::reset();
    ArtSp::VisibleCloak::reset();
    ArtSp::ContinuousBeam::reset();
    ActSp::RockerPitch::reset();
    splitTargets.clear();
    Stun::timers.clear();
    Taunt::controls.clear();Taunt::rebind=false;
    RewardText::labels.clear();
    reinforcementPodImages.clear();
    pickupImages.clear();
    linkedGrants.clear();
    anyLinkedPassives=false;
    passiveBulletOwners.clear();
    LuaAnim::entries.clear();
    hitSequences.clear();
    observedHits.clear();
    soundIndices.clear();
    lastMissingSound.clear();
    LuaNearby::reset();
    ActionSequence::reset();
    ForceMove::settling.clear();
    ForceMove::scriptTilts.clear();
    ForceMove::clearMotions();
    impactCenters.clear();
    anyMultiShot=false;
    UnitMount::links.clear();Mount::rebind=false;mountedBindings.clear();
    passiveTints.clear();
    activeTooltips.clear();
    StatusHUD::rows.clear();
    ArtSp::Status::resetImages();
    bodyPalettes.clear();
    clearRulesSections();
    ++ActiveSkills::generation;
    ActiveSkills::specs.clear();
    mapRules.clear();
    mapPassiveBindings.clear();
    mapPassengersBySize.clear();
    scriptTimers={};
    ScriptRuntime::clearPool();
    scriptModules.clear();attemptedScripts.clear();
    ProjectileScript::reset();
    scriptDefinitions.clear();
    scriptBindings.clear();
    transportGrants.clear();
    transportStateKeys.clear();
    anyTransportPassives=false;
    occupantGrants.clear();
    anyOccupantPassives=false;
    auraSources.clear();
    auraGrants.clear();
    auraLosses.clear();
    anyAuras=false;
    discoverAuras=true;
    buildingPower.clear();
    anyBeforeDealDamage=false;
    anyBeforeTakeDamage=false;
    incomingDamage.clear();
    passiveStacks.clear();
    triggerTotals.clear();
    spawnGrants.clear();
    anySpawnPassives=false;
    anyGainSkills=false;
    pendingGainUnits.clear();
    seedGainObservers=true;
    gainSeen.clear();
    UnitHealth::pools.clear();
    fireRateBase.clear();
    fireRateState.clear();
    experienceState.clear();
    unscaledKillScores.clear();
    rangeBase.clear();
    rangeState.clear();
    projectileBase.clear();
    projectileState.clear();
    VisualScale::projectiles.clear();
    VisualScale::explosions.clear();
    VisualScale::attachedAnims.clear();
    explosionBatches.clear();
    spreadScopes.clear();
    grantPresets.clear();
    grantRules.clear();
    warheadHouses.clear();
    SplitFire::houses.clear();
    warheadGrants.clear();
    bulletGrantImpacts.clear();
    reapplyImpacts.clear();
    rebindGrants=false;
    expiryScheduled=false;
    cloakableUnits.clear();
    mirageUnits.clear();
    immuneUnits.clear();
    mindImmuneUnits.clear();
    empUnits.clear();Stasis::active.clear();Stasis::factories.clear();Stasis::rechargeCandidates.clear();
    VisualScale::base.clear();
    VisualScale::state.clear();
    VisualScale::clearSprites();
    attachedAnims.clear();
    activeAnimStates.clear();
    anyPassiveVisuals=false;
    needMotion=false;
    nearbySamples.clear();
    weaponRules.clear();
    ProjectileShield::clear();
    ProjectileShield::configured=false;
    volleyWeapons.clear();
    mountCopies.clear();
    buildingLookups.clear();
    anyIntervals=false;
    interactionEvents={};
    anyMoveOrders=anyAttackOrders=anyBoardEvents=false;
    periodic.clear();
    shots.clear();
    previousState.clear();
    reportedDeaths.clear();
    removedPassives.clear();
    unitResearchPassives.clear();
    researchGrantHouses.clear();
    pendingResearchUnits.clear();
    migrateResearchGrants=false;
    passiveBullets.clear();
    passiveDetonations.clear();
    stateTimers.clear();
    observedStateActive.clear();
    applied.clear();
    anyStateSkills=false;
    observePromotions=false;
    observeDeployments=false;
    needUnitPower=false;
    BuildingResearch::clearTypeCaches();
    Research::reset();
    counts.clear();
    pending.clear();
    landingSites.clear();
    transformingBodies.clear();
    delayedResults.clear();
    InfantryCastArt::playing.clear();
    bindings.clear();
    weaponFireScripts.clear();
    weaponScripts.clear();
    skills.clear();
    ready=false;
}
} // namespace

bool ArtSp::ContinuousBeam::eligibleExtra(TechnoClass* firer,WeaponTypeClass* weapon,TechnoClass* target) {
    return firer->Owner && weapon->Warhead && SplitFire::Filter(firer->Owner,weapon,weapon->Warhead).accepts(target);
}

bool SpawnSite::terrain(TerrainTypeClass* type,const CoordStruct& destination,int radius) {
    if(!type || !type->GetImage()) return false;
    auto& map=MapClass::Instance;
    constexpr CellStruct end{0x7FFF,0x7FFF};
    auto available=[&](CellStruct position) {
        if(position.X<0 || position.Y<0 || position.X>=512 || position.Y>=512 ||
           !map.IsWithinUsableArea(position,false) || groundPickups.contains({position.X,position.Y})) return false;
        auto cell=map.TryGetCellAt(position);
        return cell && !cell->FirstObject && !cell->AltObject && !cell->Jumpjet &&
            !(cell->OccupationFlags & 0x3F) && !cell->ContainsBridge() && !cell->ContainsBridgeEx() &&
            cell->OverlayTypeIndex==-1 && cell->LandType!=LandType::None && cell->LandType!=LandType::Rock &&
            cell->LandType!=LandType::Wall && (cell->LandType==LandType::Water)==type->WaterBound;
    };
    return SpawnSite::find(destination,radius,[&](CellStruct anchor) {
        if(!available(anchor)) return false;
        for(auto offset=type->FoundationData;offset && *offset!=end;++offset) {
            if(!available(anchor+*offset)) return false;
        }
        return type->SpawnAtMapCoords(&anchor,nullptr);
    });
}
#include "runtime/ResearchLab.inc"

void ForceMove::playJumpEffect(const JumpEffect& effect,const CoordStruct& at,HouseClass* owner) {
    if(!effect.anim.empty())
        if(auto type=AnimTypeClass::Find(effect.anim.c_str())) playSkillAnim(type,nullptr,at,owner);
    if(!effect.sound.empty()) playActionSound(effect.sound,at,owner,effect.audience);
}

// Skip the vehicle body while its replacement animation is visible. Leave the
// unit on the map with the same identity, occupation, selection and health.
DEFINE_HOOK(0x73CF3D,SF_TransformAnimationBody,9) {
    if(!transformingBodies.empty() && transformingBodies.contains(R->ESI<UnitClass*>()->UniqueID))
        return 0x73D43F;
    return 0;
}

// The stock unit name and Phobos's EnemyUIName converge here. A null ESI
// continues through the game's terrain tooltip path.
DEFINE_HOOK(0x4AE678,SF_UnitHoverText,8) {
    auto unit=R->ESI<TechnoClass*>();
    if(!unit) {
        R->EAX(R->ESP()+0x10); // replay the terrain branch's LEA
        return 0x4AE680;
    }
    R->EAX(Logistics::hover(unit,unitHoverText(unit,R->EAX<const wchar_t*>())));
    return 0x4AE69D;
}

// Capture the list chosen by YR itself (solo/skirmish or multiplayer). The native
// parser advances the physical slot even for an unrecognized command and for x.
// A later INI without this section leaves the native layout intact.
DEFINE_HOOK(0x67467B,SF_BeginCommandBarList,5) {
    if(R->EAX()) CommandBarOrders::listedSlots.clear();
    return 0;
}
DEFINE_HOOK(0x6746DC,SF_CommandBarListItem,7) {
    const char* name=R->EAX<const char*>();
    const int native=reinterpret_cast<int(__fastcall*)(const char*)>(0x6CFCC0)(name);
    if(native==*reinterpret_cast<const int*>(0x8427CC) && name && _stricmp(name,"x")!=0)
        CommandBarOrders::listedSlots.try_emplace(ConfigText::lower(name),R->ESI<int>());
    R->EAX(native);
    return 0x6746E3;
}

bool CommandBarOrders::eligible(TechnoClass* unit,HouseClass* owner,unsigned enterKinds) {
    if(!owner || owner->Defeated || owner->IsObserver() || !ActiveSkills::readyCaster(unit,owner) ||
       UnitMount::mounted(unit) || unit->IsImmobilized || unit->IsCrashing) return false;
    if(enterKinds) return UnitOrders::enterSource(unit,enterKinds);
    if(unit->IsArmed()) return true;
    auto secondary=unit->GetWeapon(1);
    return secondary && secondary->WeaponType;
}
bool CommandBarOrders::execute(int sender,unsigned index,int object,CellStruct center) {
    if(!ready) readSkills();
    if(index>=entries.size() || sender<0 || sender>=HouseClass::Array.Count || !ScenarioClass::Instance) return false;
    TargetClass handle;
    handle.m_RTTI=static_cast<unsigned char>(AbstractType::Abstract);
    handle.m_ID=object;
    auto unit=handle.As_Techno();
    const auto& entry=entries[index];
    if(!eligible(unit,HouseClass::Array.Items[sender],entry.enterKinds)) return false;
    return UnitOrders::start(unit,entry.id,center,entry.radius);
}
#include "ActiveCast.inc"
#include "../modules/ActSp/DirectControl.inc"
// Infantry's native SHP frame selector has already resolved the viewer's disguise.
// Supply a display sequence offset and frame; it still applies native facing and shadow selection.
DEFINE_HOOK(0x518E08,SF_InfantryCastArtFrame,7) {
    if(InfantryCastArt::playing.empty() && !Logistics::HarvestArt::any()) return 0;
    auto unit=R->EBP<InfantryClass*>();
    if(!alive(unit) || R->ESI<InfantryTypeClass*>()!=unit->Type) return 0;
    auto it=InfantryCastArt::playing.find(unit->UniqueID);
    Sequence sequence=Sequence::Shovel;
    int frame;
    if(it!=InfantryCastArt::playing.end()) {
        sequence=it->second.sequence;
        frame=static_cast<int>(InfantryCastArt::frame(it->second));
        if(frame>=InfantryCastArt::frameCount(unit,sequence)) return 0;
    } else {
        frame=Logistics::HarvestArt::shovelFrame(unit,InfantryCastArt::frameCount(unit,sequence),
            InfantryCastArt::sequences[static_cast<int>(sequence)].ticks);
        if(frame<0) return 0;
    }
    R->EBX(static_cast<unsigned>(sequence)*sizeof(SubSequenceStruct));
    R->EDX(frame);
    return 0x518E21;
}
#include "../modules/ActSp/ProjectileScript.inc"
#include "../modules/ActSp/Decoys.inc"

const PassiveRules::Skill* PassiveRules::findSkill(const string& id) {
    const auto it=skills.find(id);
    return it==skills.end()?nullptr:&it->second;
}
bool PassiveRules::hasPickupType(const string& id) { return pickupTypes.contains(id); }
const vector<string>* PassiveRules::scriptFunctions(const string& module) {
    auto script=loadScript(module);
    return script?&script->functions:nullptr;
}

#include "runtime/ResearchActions.inc"

bool Research::Detail::Runtime::hasPassive(const string& id) { return skills.contains(id); }
// Use the persisted extension stream shared with Lua random draws. Native RNG
// activity during scenario loading must not reroll a pending research reward.
int Research::Detail::randomIndex(int count) { return scriptTimers.range(0,count-1,Game::Seed); }
bool Research::Detail::Runtime::conversionSupportsTypes(const TechnoTypeClass* from,const TechnoTypeClass* to) {
    if(from->WhatAmI()==AbstractType::BuildingType && to->WhatAmI()==AbstractType::BuildingType) {
        auto source=static_cast<const BuildingTypeClass*>(from);
        auto dest=static_cast<const BuildingTypeClass*>(to);
        return BuildingSpawn::supported(source) && BuildingSpawn::supported(dest) && BuildingTransform::sameFoundation(source,dest);
    }
    if(!IsEqualGUID(from->Locomotor,to->Locomotor))
        return switchableMovementPair(from,to) && (publicPhobosConverter() || nativeConversionTypesSafe(from,to));
    return publicPhobosConverter() || nativeConversionTypesSafe(from,to);
}
bool Research::Detail::Runtime::canTransformUnit(TechnoClass* unit,TechnoTypeClass* to) { return ::canTransformUnit(unit,to); }
bool Research::Detail::Runtime::transformUnit(TechnoClass* unit,TechnoTypeClass* to) { return ::transformUnit(unit,to); }

bool TrainingOrders::entryCell(const FootClass* u,const CellClass* c) {return Training::entryCell(u,c);}
namespace UnitMount {
static const Link* visibleLink(const ObjectClass* child) {
    if(links.empty() || !child) return nullptr;
    auto it=links.find(child->UniqueID);
    if(it==links.end() || !alive(it->second.parent) || child->InLimbo || !child->IsOnMap) return nullptr;
    auto parent=it->second.parent;
    return parent->IsOnMap && !parent->InLimbo && !parent->Transporter?&it->second:nullptr;
}
Point2D drawOffset(TechnoClass* child) {
    const auto link=visibleLink(child);
    if(!link) return {};
    auto parent=link->parent;
    CoordStruct at;
    auto foot=abstract_cast<FootClass*>(parent);
    if(foot && foot->Locomotor && parent->GetTechnoType()->Voxel) {
        // Use the hull matrix of this draw, including native facing quantization and slope.
        auto matrix=foot->Locomotor->Draw_Matrix(nullptr);
        if(Mount::turretAnchor(*link)) {
            matrix.Translate(float(parent->GetTechnoType()->TurretOffset),0,0);
            matrix.RotateZ(float(parent->TurretFacing().GetRadian<32>()-parent->PrimaryFacing.Current().GetRadian<32>()));
        }
        matrix.Translate(float(link->offset.X),float(link->offset.Y),float(link->offset.Z));
        const auto v=matrix.GetTranslation();
        const double scale=VisualScale::percent(link->parentId)/100.;
        at=CoordStruct{int(std::lround(v.X*scale)),-int(std::lround(v.Y*scale)),int(std::lround(v.Z*scale))};
        if(auto m=ForceMove::motions.find(link->parentId);m!=ForceMove::motions.end()) at.Z+=m->second.lift();
        // Round the local displacement once. Projecting two moving world
        // positions independently makes an otherwise rigid mount wobble.
        return TacticalClass::CoordsToScreen(parent->GetRenderCoords())+TacticalClass::CoordsToScreen(at)
            -TacticalClass::CoordsToScreen(child->GetRenderCoords());
    } else {
        at=Mount::position(*link);
        if(foot) at+=parent->GetRenderCoords()-parent->Location;
    }
    return TacticalClass::CoordsToScreen(at)-TacticalClass::CoordsToScreen(child->GetRenderCoords());
}
static const Link* upperLink(const ObjectClass* child) {
    const auto link=visibleLink(child);
    if(!link || link->offset.Z<0) return nullptr;
    // A flush turret mount sits on the turret, even without extra FLH height.
    return (link->offset.Z>0 || Mount::turretAnchor(*link))?link:nullptr;
}
bool drawsAboveParent(const ObjectClass* child) {
    return upperLink(child)!=nullptr;
}
#include "runtime/MountVoxels.inc"
// Native layer sorting can leave a mount ahead of its parent. Voxel blits
// do not resolve this by depth alone. Only change the renderer's view,
// never the simulation's layer vector or the order of unrelated objects.
static ObjectClass** renderLayer(LayerClass& layer) {
    bodyMounts.clear();
    composited.clear();
    if(layer.Count<2 || links.empty()) return layer.Items;
    static std::vector<ObjectClass*> ordered;
    std::unordered_map<ObjectClass*,int> parents;
    for(const auto& [id,link]:links)
        if(link.parent && link.child && link.offset.Z>=0) parents.emplace(link.parent,-1);
    if(parents.empty()) return layer.Items;
    auto items=layer.Items;
    // Walk backwards so that several early siblings keep their relative order.
    for(int i=layer.Count-1;i>=0;--i) {
        auto object=items[i];
        if(auto p=parents.find(object);p!=parents.end()) {
            p->second=i;
        } else if(object && (object->AbstractFlags & AbstractFlags::Techno)!=AbstractFlags::None) {
            auto link=upperLink(object);
            if(!link) continue;
            if(!Mount::turretAnchor(*link) && link->child->WhatAmI()==AbstractType::Unit)
                bodyMounts.emplace(link->parentId,object->UniqueID);
            auto parent=parents.find(link->parent);
            if(parent==parents.end() || parent->second<0) continue;
            if(items==layer.Items) {
                ordered.assign(items,items+layer.Count);
                items=ordered.data();
            }
            std::swap(items[i],items[parent->second]);
            parent->second=i;
        }
    }
    return items;
}
DEFINE_HOOK(0x6D8F39,SF_MountedRenderLayer,6) {
    if(links.empty()) return 0;
    // EBX is the layer's byte offset. The renderer reloads Items on each
    // iteration, with its zero-based index at esp+38h.
    static_assert(sizeof(LayerClass)==0x18);
    auto& layer=MapClass::ObjectsInLayers[R->EBX<unsigned>()/sizeof(LayerClass)];
    static ObjectClass** view=nullptr;
    static ObjectClass** source=nullptr;
    static int count=0;
    if(!R->Stack<int>(0x38)) {
        view=renderLayer(layer);
        source=layer.Items;
        count=layer.Count;
    }
    if(source!=layer.Items || count!=layer.Count || view==source) return 0;
    R->EAX(view);
    return 0x6D8F3F;
}
int drawOrder(const ObjectClass* child,int nativeOrder) {
    const auto link=upperLink(child);
    if(!link) return nativeOrder;
    return std::max(nativeOrder,link->parent->GetYSort()+1);
}
int depthOffset(const TechnoClass* child) {
    const auto link=upperLink(child);
    if(!link) return 0;
    const auto lift=int(std::lround(link->offset.Z*(VisualScale::percent(link->parentId)/100.)));
    return std::max(1,2*TacticalClass::AdjustForZ(lift));
}
}
bool TrainingOrders::any() {return !Training::rules.empty();}
bool TrainingOrders::enabled(BuildingClass* host) {return host && Training::rules.contains(host->Type);}
bool TrainingOrders::allowed(FootClass* unit,BuildingClass* host) {return Training::allowed(unit,host);}

void Research::ensureReady() { if(!ready) readSkills(); }
// HouseClass::UpdatePower no longer needs its earlier comparison temporary
// at ESP+14h during the building loop. Keep this building's starting total
// there so the calculation also works when Phobos adds enhanced power itself.
constexpr int powerOutputBeforeBuilding=0x14;
DEFINE_HOOK(0x508CB0,SF_BuildingPowerOutputBegin,6) {
    if(!buildingPower.empty() || HexRuntime::reactorBonus(R->ESI<HouseClass*>()))
        R->Stack<int>(powerOutputBeforeBuilding,R->ESI<HouseClass*>()->PowerOutput);
    return 0;
}
DEFINE_HOOK(0x508D07,SF_BuildingPowerOutput,7) {
    auto house=R->ESI<HouseClass*>();
    const bool reactor=HexRuntime::reactorBonus(house);
    if(buildingPower.empty() && !reactor) return 0;
    auto building=R->EDI<BuildingClass*>();
    const int before=R->Stack<int>(powerOutputBeforeBuilding);
    // Recover the unscaled contribution even if the native addition wrapped.
    const int output=static_cast<int>(static_cast<unsigned>(house->PowerOutput)-static_cast<unsigned>(before));
    if(output>0) {
        const int scaled=reactor && building && building->Type ?
            HexRuntime::adjustReactorOutput(house,building->Type->ID,output,building) : output;
        house->PowerOutput=before+powerContribution(building,scaled,before);
    }
    return 0;
}
DEFINE_HOOK(0x508D0E,SF_BuildingPowerDrain,6) {
    auto building=R->EDI<BuildingClass*>();
    auto owner=R->ESI<HouseClass*>();
    R->EAX(HexRuntime::adjustDrain(powerContribution(building,R->EAX<int>(),owner->PowerDrain),owner,building));
    return 0;
}
// The blackout check queries output a second time, outside the accumulation.
DEFINE_HOOK(0x508D29,SF_BuildingPowerOutageCheck,5) {
    auto building=R->EDI<BuildingClass*>();
    const bool reactor=building && building->Type && HexRuntime::reactorBonus(building->Owner);
    if(buildingPower.empty() && !reactor) return 0;
    const int output=building->GetPowerOutput();
    const int scaled=reactor?HexRuntime::adjustReactorOutput(building->Owner,building->Type->ID,output,building):output;
    R->EAX(powerContribution(building,scaled,0));
    return 0x508D2E;
}
void ActionSequence::executeSteps(DWORD id,const Cast& cast,const vector<Skill>& steps) {
    auto event=sequenceEvent(id,cast);
    Objects live;
    for(auto u:TechnoClass::Array) if(alive(u)) live.emplace(u->UniqueID,u);
    auto previous=activeObjects;activeObjects=&live;
    for(const auto& step:steps) apply(step.actions.front(),event,nullptr,live,0);
    activeObjects=previous;
}
// Shared synchronized command entry for unit orders and point superweapons.
DEFINE_HOOK(0x4C6CB0,SF_ActionSequenceCommand,6) {
    auto event=R->ECX<EventClass*>();
    if(HexRuntime::blockGameplayOrder(event)) return 0x4C6CEF;
    if(Taunt::blocksOrder(*event) || Training::order(*event)) return 0x4C6CEF;
    if(event->Type==EventType::Deploy) if(auto unit=event->Deploy.Whom.As_Techno();alive(unit)) {
        if(unit->Owner && unit->Owner->ArrayIndex==event->HouseIndex && HexRuntime::sovietDeploy(unit,true))
            return 0x4C6CEF;
        const int skill=ActiveSkills::deploySkill(unit);
        if(skill>=0 && unit->Owner && unit->Owner->ArrayIndex==event->HouseIndex) {
            ActiveSkills::execute(event->HouseIndex,skill,unit->UniqueID,0,unit->GetMapCoords());
            return 0x4C6CEF;
        }
    }
    if(!UnitOrders::orders.empty() && (event->Type==EventType::Deploy || event->Type==EventType::Scatter)) {
        auto unit=event->MegaMission.Whom.As_Techno();
        if(unit && unit->Owner && unit->Owner->ArrayIndex==event->HouseIndex) UnitOrders::cancel(unit);
    }
    if(event->Type==EventType::SpecialPlace &&
       ActionSequence::consumeCommand(event->HouseIndex,event->SpecialPlace.ID,event->SpecialPlace.Location)) return 0x4C6CEF;
    return 0;
}

DEFINE_HOOK(0x730D0F,SF_DeployKeyActiveSkill,6) {
    auto unit=R->ESI<TechnoClass*>();
    if(HexRuntime::sovietDeploy(unit,false)) {
        if(unit->Owner && unit->Owner==HouseClass::CurrentPlayer) {
            EventClass order(unit->Owner->ArrayIndex,EventType::Deploy);
            order.Deploy.Whom=TargetClass(unit);
            EventClass::OutList.Add(order);
        }
        return 0x730D24;
    }
    const int skill=ActiveSkills::deploySkill(unit);
    if(skill<0) return 0;
    auto owner=HouseClass::CurrentPlayer;
    const auto& spec=ActiveSkills::specs[skill];
    if(owner && ActiveSkills::readyCaster(unit,owner) && !ActiveSkills::remaining(unit,spec) &&
        ActiveSkills::conditionsMet(unit,spec,true)) {
        EventClass order(owner->ArrayIndex,EventType::Deploy);
        order.Deploy.Whom=TargetClass(unit);
        EventClass::OutList.Add(order);
    }
    return 0x730D24;
}
// Custom type keys are in the scenario INI while it is being read. The rules INI
// does not retain these entries after the engine applies its own type overrides.
DEFINE_HOOK(0x68AD2F, SF_MapPassiveBindings, 5) {
    auto ini=R->EDI<CCINIClass*>();
    auto rules=collectMapRules(ini,registry);
    // A native rule query can initialize global passives before map definitions arrive.
    if(ready && !rules.empty()) reset();
    TypeRecipes::readMap(ini);
    ActSp::Decoys::pendingMapBind=true;
    if(ready) {TypeRecipes::bindTurretTypes();TypeRecipes::bindGlobalRules();}
    mapRules=std::move(rules);
    mapRules.erase("starfall.testlab"); // HEXCore: disable upstream test lab entry.
    ActionSequence::mapFields.clear();ActionSequence::collect(ini,ActionSequence::mapFields);
    if(ready) {ActionSequence::load();ActSp::Decoys::readRules();EquipmentRecipes::rebind();ArtSp::TipsLabel::readRules();Logistics::readRules();Training::read();}
    mapPassiveBindings.clear();mapPassengersBySize.clear();bindings.clear();
    ProjectileScript::mapSpeeds.clear();ProjectileScript::weaponSpeeds.clear();
    if(ini) for(auto section=ini->Sections.First();section && section->IsValid();section=section->Next()) {
        if(!section->Name || strlen(section->Name)>127) continue;
        char list[2048]{};
        ini->ReadString(section->Name,"Starfall.Passives","",list,sizeof(list));
        if(list[0]) mapPassiveBindings.emplace(lower(section->Name),list);
        int speed=ini->ReadInteger(section->Name,"Speed",INT_MIN);
        if(speed!=INT_MIN) ProjectileScript::mapSpeeds.emplace(lower(section->Name),speed);
        char capacityMode[32]{};
        ini->ReadString(section->Name,"Passengers.BySize","",capacityMode,sizeof(capacityMode));
        if(capacityMode[0]) mapPassengersBySize.emplace(lower(section->Name),ini->ReadBool(section->Name,"Passengers.BySize",true));
    }
    return 0;
}
DEFINE_HOOK(0x683549, SF_ScenarioStart, 9) {
    GetFullPathNameA("Starfall.ini",MAX_PATH,configPath,nullptr);
    configLog("runtime init version=" STARFALL_VERSION " config=" + string(configPath) + " assets=HEXCore.mix");
    ResearchLab::newScenario();
    reset();
    installAresMindGuards();
    ActSp::reset();
    return 0;
}

// HEXCore R03: scenario lifecycle, pause/resume and read-only frame tracking hooks.
// 0x683549 (SF_ScenarioStart) only fires once when ScenarioClass is constructed at process start;
// per-scenario activation happens on StartScenario/LoadGame request plus the first SF_Frame.
DEFINE_HOOK(0x55D360, Hex_MainLoop, 5) {
    HexRuntime::onMainLoop();
    return 0;
}
// Keep the native render/input path and the multiplayer scheduler running.
DEFINE_HOOK(0x55DC99, Hex_PauseSimulation, 5) {
    return HexRuntime::beginPauseTick()?0x55DCA3:0;
}
DEFINE_HOOK(0x55DE40, Hex_PauseNetwork, 5) {
    return HexRuntime::dispatchPauseNetwork()?0x55DE45:0;
}
DEFINE_HOOK_AGAIN(0x55DD9B, Hex_PausePlanFlush, 5)
DEFINE_HOOK(0x55DE45, Hex_PausePlanFlush, 5) {
    return HexRuntime::dispatchPausePlans()?R->Origin()+5:0;
}
DEFINE_HOOK(0x64C911, Hex_PauseDoList, 5) {
    return HexRuntime::dispatchPauseEvent(R->ECX<EventClass*>())?0x64C916:0;
}
DEFINE_HOOK(0x64CC0A, Hex_PauseMegaMission, 5) {
    return HexRuntime::dispatchPauseEvent(R->ECX<EventClass*>())?0x64CC0F:0;
}
DEFINE_HOOK(0x55DE73, Hex_PauseClock, 6) {
    return HexRuntime::endPauseTick()?0x55DE9A:0;
}
DEFINE_HOOK(0x55DEE0, Hex_PauseKey, 5) {
    HexRuntime::filterPauseKey(R->ECX<DWORD*>());
    return 0;
}
DEFINE_HOOK(0x683AB0, Hex_StartScenario, 6) {
    HexRuntime::onStartScenarioRequest(R->ECX<const char*>(), R->EDX<bool>(), R->Stack<int>(4));
    return 0;
}
DEFINE_HOOK(0x67E440, Hex_LoadGame, 7) {
    HexRuntime::onLoadGameRequest(R->ECX<const char*>());
    return 0;
}
DEFINE_HOOK(0x67CEF0, Hex_SaveGame, 7) {
    HexRuntime::onSaveGameRequest(R->ECX<const char*>());
    return 0;
}
DEFINE_HOOK(0x683EB0, Hex_PauseGame, 6) {
    HexRuntime::onPause();
    return 0;
}
DEFINE_HOOK(0x683FB0, Hex_ResumeGame, 7) {
    HexRuntime::onResume();
    return 0;
}
DEFINE_HOOK(0x711F46, Hex_ProductionPrice, 5) {
    R->EAX(HexRuntime::adjustProductionPrice(R->EAX<int>(), R->EDI<HouseClass*>(), R->ESI<TechnoTypeClass*>()));
    return 0;
}
// CCToolTip::DrawText, after the optional MOEE visibility gate and
// before the game chooses a surface or draws text. EDX is the draw data.
DEFINE_HOOK(0x478E40, Hex_ProductionTooltip, 5) {
    HexRuntime::beforeTooltipDraw(R->EDX<void*>());
    return 0;
}
// New units (including aircraft born off-grid), and units lifted from a cell
// between synchronous Lua calls, stay eligible even while no cell lists them.
DEFINE_HOOK(0x6F3259,SF_NearbyUnitCreated,7) {
    auto unit=R->ESI<TechnoClass*>();
    if(!Research::unlocked.empty()) pendingResearchUnits.insert(unit->UniqueID);
    queueGainCheck(unit->UniqueID);
    ArtSp::TipsLabel::refresh(unit);
    LuaNearby::moved(unit);
    Piercing::targetMoved(unit->UniqueID);
    return 0;
}
// Native placement and ownership registration also cover in-place type conversions.
DEFINE_HOOK(0x502A95,SF_TipsLabelRegisterGain,6) {
    auto unit=R->ESI<TechnoClass*>();
    HexRuntime::revokeMissionHealth(unit);
    if(!Research::unlocked.empty()) pendingResearchUnits.insert(unit->UniqueID);
    queueGainCheck(unit->UniqueID);
    ArtSp::TipsLabel::refresh(unit);
    if(DirectControl::hasLocks) DirectControl::selectionDirty=true;
    return 0;
}
// SetOwningHouse skips native registration when the unit is inside a transport.
DEFINE_HOOK(0x70173B,SF_OffMapOwnerGain,5) {
    auto unit=R->ESI<TechnoClass*>();
    if(unit->InLimbo) {
        HexRuntime::revokeMissionHealth(unit);
        if(!Research::unlocked.empty()) pendingResearchUnits.insert(unit->UniqueID);
        queueGainCheck(unit->UniqueID);
    }
    return 0;
}
DEFINE_HOOK(0x47EA90,SF_NearbyCellRemoval,8) {
    if(LuaNearby::initialized || Piercing::trackingTargets()) {
        auto obj=R->Stack<ObjectClass*>(4);
        if(obj && (obj->AbstractFlags & AbstractFlags::Techno)!=AbstractFlags::None) {
            LuaNearby::moved(static_cast<TechnoClass*>(obj));
            Piercing::targetMoved(obj->UniqueID);
        }
    }
    return 0;
}
// UnInit defers object destruction. Release the slot after native Limbo has
// finished removing the child's footprint, including destruction outside Starfall.
DEFINE_HOOK(0x5F6625,SF_MountUninit,7) {
    auto object=R->ESI<ObjectClass*>();
    HexRuntime::observePhaseUninit(object);
    if(!UnitMount::links.empty() && (object->AbstractFlags & AbstractFlags::Techno)!=AbstractFlags::None)
        Mount::forget(object->UniqueID);
    return 0;
}
DEFINE_HOOK(0x6F4500, SF_UnitDestroyed, 5) {
    ArtSp::TipsLabel::forget(R->ECX<TechnoClass*>());
    ArtSp::ContinuousBeam::forget(R->ECX<TechnoClass*>());
    splitTargets.erase(R->ECX<TechnoClass*>()->UniqueID);
    ProjectileShield::forget(R->ECX<TechnoClass*>());
    auto id=R->ECX<TechnoClass*>()->UniqueID;
    StatusHUD::rows.erase(id);
    unitResearchPassives.erase(id);
    pendingResearchUnits.erase(id);
    Stun::timers.erase(id);
    Taunt::forget(id);
    Mount::forget(id);
    LuaNearby::forget(id);
    Piercing::targetRemoved(id);
    auto power=buildingPower.find(id);
    if(power!=buildingPower.end()) {
        if(auto owner=power->second.owner) owner->RecheckPower=true;
        buildingPower.erase(power);
    }
    stopAuraSources(id);
    if(auraGrants.erase(id)) {
        for(auto& entry:auraSources) entry.second.targets.erase(id);
    }
    auraLosses.erase(id);
    linkedGrants.erase(id);
    transportGrants.erase(id);
    occupantGrants.erase(id);
    std::erase_if(transportStateKeys,[&](const auto& key){return key.first==id;});
    spawnGrants.erase(id);
    UnitHealth::pools.erase(id);gainSeen.erase(id);pendingGainUnits.erase(id);
    hitSequences.erase(id);std::erase_if(observedHits,[&](const auto& entry){return entry.first.first==id;});
    warheadGrants.erase(id);passiveStacks.erase(id);cloakableUnits.erase(id);mirageUnits.erase(id);immuneUnits.erase(id);mindImmuneUnits.erase(id);empUnits.erase(id);Stasis::active.erase(id);projectileBase.erase(id);projectileState.erase(id);rangeBase.erase(id);rangeState.erase(id);fireRateBase.erase(id);fireRateState.erase(id);
    experienceState.erase(id);
    activeTooltips.erase(id);passiveTints.erase(id);VisualScale::base.erase(id);VisualScale::state.erase(id);
    std::erase_if(observedStateActive,[&](const auto& entry){return entry.first.first==id;});
    weaponRules.erase(id); volleyWeapons.erase(id); mountCopies.erase({id,0});mountCopies.erase({id,1});
    previousState.erase(id); reportedDeaths.erase(id); removedPassives.erase(id); counts.erase(id); triggerTotals.erase(id); applied.erase(id);
    BuildingResearch::forget(id);
    ForceMove::forget(id);ForceMove::settling.erase(id);ForceMove::scriptTilts.erase(id);
    LuaAnim::forget(id);scriptTimers.forget(id);
    InfantryCastArt::playing.erase(id);
    if(activeObjects) activeObjects->erase(id);
    UnitOrders::forget(id);
    FixedWing::flights.erase(id);
    ActSp::forget(id);
    ActSp::Decoys::forgetUnit(id);
    ArtSp::Tracers::forget(id);
    return 0;
}
// QueueMission and ForceMission ignore new orders while the motion owns the unit.
DEFINE_HOOK(0x5B35E0,SF_ForceMoveQueue,5) {
    if(Taunt::blocksMission(R->ECX<AbstractClass*>(),R->Stack<Mission>(4))) {R->EAX(0);return 0x5B3642;}
    if((ForceMove::locked(R->ECX<AbstractClass*>()) || actionLocked(R->ECX<AbstractClass*>()))) {R->EAX(0);return 0x5B3642;}
    return 0;
}
DEFINE_HOOK(0x5B2FD0,SF_ForceMoveMission,6) {
    if(Taunt::blocksMission(R->ECX<AbstractClass*>(),R->Stack<Mission>(4))) return 0x5B3030;
    if((ForceMove::locked(R->ECX<AbstractClass*>()) || actionLocked(R->ECX<AbstractClass*>())) && R->Stack<Mission>(4)!=Mission::Sleep) return 0x5B3030;
    return 0;
}
// IsCellOccupied also walks the cell's object list independently of its
// occupation bits. Skip just the mounted object, keeping other blockers
// (including the parent) and the native terrain checks in the loop.
DEFINE_HOOK(0x73F530,SF_MountVehiclePath,6) {
    return UnitMount::mounted(R->ESI<ObjectClass*>())?0x73FA87:0;
}
DEFINE_HOOK(0x51C259,SF_MountInfantryPath,6) {
    return UnitMount::mounted(R->ESI<ObjectClass*>())?0x51C70F:0;
}
// Virtual guns share the real passenger's firing port. Only the parent has
// a seat, so the native passenger index search must not look for the child.
DEFINE_HOOK(0x52326D,SF_MountPassengerFiringPort,7) {
    if(UnitMount::links.empty()) return 0;
    auto child=R->ESI<FootClass*>();
    const auto link=UnitMount::links.find(child->UniqueID);
    if(link==UnitMount::links.end()) return 0;
    auto carrier=R->EAX<TechnoClass*>();
    auto seat=carrier->Passengers.FirstPassenger;
    for(int i=0;seat && i<carrier->Passengers.NumPassengers;++i) {
        if(seat==link->second.parent) {R->EAX(i+1);return 0x523279;}
        seat=abstract_cast<FootClass*>(seat->NextObject);
    }
    return 0x5232A9;
}
// After the prologues shared with Phobos sync logging, before the destination is read.
DEFINE_HOOK(0x74197A,SF_ForceMoveVehicleDestination,7) {
    auto vehicle=R->EBP<TechnoClass*>();
    if((Taunt::targetOf(vehicle)?Taunt::fixedPosition(vehicle):UnitOrders::fixedPosition(vehicle))) R->Stack<AbstractClass*>(0x8C,nullptr);
    if(UnitMount::mounted(R->EBP<AbstractClass*>()) || ForceMove::locked(R->EBP<AbstractClass*>()) || actionLocked(R->EBP<AbstractClass*>())) R->Stack<AbstractClass*>(0x8C,nullptr);
    return 0;
}
DEFINE_HOOK(0x51AA45,SF_ForceMoveInfantryDestination,7) {
    auto infantry=R->ECX<TechnoClass*>();
    if((Taunt::targetOf(infantry)?Taunt::fixedPosition(infantry):UnitOrders::fixedPosition(infantry))) R->Stack<AbstractClass*>(0x38,nullptr);
    if(UnitMount::mounted(R->ECX<AbstractClass*>()) || ForceMove::locked(R->ECX<AbstractClass*>()) || actionLocked(R->ECX<AbstractClass*>())) R->Stack<AbstractClass*>(0x38,nullptr);
    return 0;
}
DEFINE_HOOK(0x700C40,SF_ForceMoveControl,9) {
    if(UnitMount::mounted(R->ECX<AbstractClass*>()) || ForceMove::locked(R->ECX<AbstractClass*>()) || actionLocked(R->ECX<AbstractClass*>())) {R->EAX(0);return 0x700C53;}
    return 0;
}

// TechnoClass::AddPassenger has inserted the rider. Boarding completes before queued passives run.
DEFINE_HOOK(0x71068B,SF_PassengerEntered,0xA) {
    if((anyBoardEvents || interactionEvents.watchesEntry(CommandBarOrders::Transport)) && !Mount::restoringSeat) {
        auto carrier=R->ESI<TechnoClass*>();
        auto rider=R->EDI<FootClass*>();
        if(alive(rider)) {
            if(carrier && carrier->WhatAmI()!=AbstractType::Building) captureEntry(CommandBarOrders::Transport,carrier,rider);
            if(anyBoardEvents) capture("onpassengerentered",carrier,rider,carrier,rider,0);
        }
    }
    return 0;
}

// Both paths have finished adding the entrant to the native passenger list.
// Snapshot here so Self.Passengers already includes the new occupant.
DEFINE_HOOK(0x51A38F,SF_InfantryAbsorbed,7) {
    if(interactionEvents.watchesEntry(CommandBarOrders::Absorb)) {
        auto host=R->EDI<BuildingClass*>();
        if(host->Type->InfantryAbsorb) captureEntry(CommandBarOrders::Absorb,host,R->ESI<InfantryClass*>());
    }
    return 0;
}
DEFINE_HOOK(0x73A2E9,SF_VehicleAbsorbed,5) {
    if(interactionEvents.watchesEntry(CommandBarOrders::Absorb)) {
        auto host=R->EBX<BuildingClass*>();
        if(host->Type->UnitAbsorb) captureEntry(CommandBarOrders::Absorb,host,R->EBP<UnitClass*>());
    }
    return 0;
}
DEFINE_HOOK(0x5229E5,SF_GarrisonEntered,6) {
    if(interactionEvents.watchesEntry(CommandBarOrders::Garrison)) {
        auto host=R->EBP<BuildingClass*>();
        auto rider=R->ESI<InfantryClass*>();
        const auto& units=host->Occupants;
        if(units.Count && units.Items[units.Count-1]==rider) captureEntry(CommandBarOrders::Garrison,host,rider);
    }
    return 0;
}
DEFINE_HOOK(0x45933D,SF_TankBunkerEntered,5) {
    if(interactionEvents.watchesEntry(CommandBarOrders::TankBunker))
        captureEntry(CommandBarOrders::TankBunker,R->ESI<BuildingClass*>(),R->EBP<UnitClass*>());
    return 0;
}
// Before the engineer capture prelude (owner flag / ownership change). Jumping
// to the function epilogue after Guard() keeps the engineer alive outside.
DEFINE_HOOK(0x519F2F,HX_BlockEngineerCapture,7) {
    auto actor=R->ESI<InfantryClass*>();
    if(HexRuntime::engineerCaptureBlocked(actor,R->EDI<BuildingClass*>())) {
        HexRuntime::cancelCaptureEntry(actor);
        return 0x51A034;
    }
    return 0;
}
// Before the sole jump (0x519B66) to 0x519FF8, which Ares also hooks directly
// (InfantryClass_UpdatePosition_Saboteur) and diverts to 0x51a002/0x51a010 or its
// delayed path. Guard() then exit cleanly; non-blocked trampolines run native
// code and leave Ares's hook untouched.
DEFINE_HOOK(0x519B58,HX_BlockSpyInfiltration,6) {
    auto actor=R->ESI<InfantryClass*>();
    if(HexRuntime::spyInfiltrationBlocked(actor,R->EDI<BuildingClass*>())) {
        HexRuntime::cancelCaptureEntry(actor);
        return 0x51A034;
    }
    return 0;
}
DEFINE_HOOK(0x5F6CD6,HX_BlockCrush,6) {
    if(HexRuntime::crushBlocked(R->ECX<void*>(),R->EDI<void*>())) return 0x5F6D8C;
    return 0;
}
DEFINE_HOOK(0x519F84,SF_EngineerResearchBuilding,6) {
    auto actor=R->ESI<InfantryClass*>();
    auto building=R->EDI<BuildingClass*>();
    if(interactionEvents.capture && actor->Type->Engineer && building->Owner==actor->Owner)
        capture("onbuildingcaptured",building,actor,building,actor,0);
    BuildingResearch::authorizeBuildingReward(actor,building,Research::BuildingRewardSource::Engineer);
    return 0;
}
DEFINE_HOOK(0x51A002,SF_SpyResearchBuilding,6) {
    auto actor=R->ESI<InfantryClass*>();
    auto building=R->EDI<BuildingClass*>();
    if(interactionEvents.infiltrate) capture("onbuildinginfiltrated",building,actor,building,actor,0);
    BuildingResearch::authorizeBuildingReward(actor,building,Research::BuildingRewardSource::Spy);
    return 0;
}
DEFINE_HOOK(0x5198CE,SF_GrindInfantry,6) {
    if(interactionEvents.recycle) {
        auto building=R->EBX<BuildingClass*>();
        auto unit=R->ESI<InfantryClass*>();
        capture("onunitrecycled",building,unit,building,unit,0);
    }
    return 0;
}
DEFINE_HOOK(0x73A1DE,SF_GrindVehicle,6) {
    if(interactionEvents.recycle) {
        auto building=R->EBX<BuildingClass*>();
        auto unit=R->EBP<UnitClass*>();
        capture("onunitrecycled",building,unit,building,unit,0);
    }
    return 0;
}

// After target and controllability validation in native synchronized orders.
DEFINE_HOOK(0x4C7225,SF_ApplyObjectOrder,5) {
    auto source=R->EDI<TechnoClass*>();
    auto event=R->ESI<EventClass*>();
    if(Stasis::frozen(source) || UnitMount::mounted(source)) return 0x4C8109;
    UnitOrders::cancel(source);
    if(anyMoveOrders || anyAttackOrders || !UnitMount::links.empty()) handleObjectOrder(source,*event);
    BetterGarrison::applyOrder(source,event);
    return 0;
}
// The separate synchronized stop event has passed its native ownership checks.
DEFINE_HOOK(0x4C757D,SF_ApplyStopOrder,6) {
    auto source=R->ESI<TechnoClass*>();
    if(Stasis::frozen(source)) return 0x4C8109;
    if(!FixedWing::flights.empty()) FixedWing::flights.erase(source->UniqueID);
    if(!UnitMount::links.empty()) {
        if(UnitMount::mounted(source)) return 0x4C8109;
        Mount::order(source,nullptr,Mount::Command::Stop);
    }
    UnitOrders::cancel(source);
    ActSp::stopOrder(source,[](TechnoClass* unit) {
        ArtSp::ContinuousBeam::stop(unit);
        splitTargets.erase(unit->UniqueID);
    });
    return 0;
}
#include "runtime/AudioHooks.inc"
#include "runtime/TimeStasis.inc"
#ifdef HEX_GAP_DIAG
namespace HexRuntime { bool allowParityProbe(); }
#include "hex/starfall/ParityProbe.inc"
#endif
#include "runtime/CombatHooks.inc"

// PlacePowerupCrate has chosen a cell but has not allocated a crate slot yet.
DEFINE_HOOK(0x56BF6E,SF_RedirectCrateFromPickup,9) {
    if(!groundPickups.empty() && !redirectCrateFromPickup(*R->EAX<CellStruct*>())) return 0x56C00A;
    return 0;
}
// Both random refreshes and targeted crates pass this final overlay check.
// Its normal failure path lets the native random generator try another cell.
DEFINE_HOOK(0x4A192D,SF_CheckCrateCellForPickup,6) {
    if(!groundPickups.empty()) {
        auto at=R->EAX<CellClass*>()->MapCoords;
        if(groundPickups.contains({at.X,at.Y})) return 0x4A1A8D;
    }
    return 0;
}
// The tactical draw surface has been selected; render before the native object layers.
DEFINE_HOOK(0x6D465F,SF_DrawGroundPickups,5) {
#if defined(HEX_STAGE_COST) && defined(HEX_GAP_DIAG)
    StageProbe::layer(1);
#endif
    drawGroundPickups();
    return 0;
}
// Share the tactical flying-string draw pass used by Ares and Phobos.
DEFINE_HOOK(0x6D4684,SF_DrawRewardText,6) {
#if defined(HEX_STAGE_COST) && defined(HEX_GAP_DIAG)
    StageProbe::layer(2);
#endif
    GuardPoints::drawRanges();
    PlacementExclusion::draw();
    PlacementRotations::drawTurretDirection();
    ArtSp::ContinuousBeam::draw(DSurface::Temp,{0,0,DSurface::ViewBounds.Width,DSurface::ViewBounds.Height},Unsorted::CurrentFrame);
    ArtSp::Tracers::draw(DSurface::Temp,{0,0,DSurface::ViewBounds.Width,DSurface::ViewBounds.Height},Unsorted::CurrentFrame);
    StatusHUD::draw();
    ArtSp::TipsLabel::draw(StatusHUD::rows.empty()?nullptr:StatusHUD::lift);
    Logistics::draw();
    RewardText::draw();
#if defined(HEX_STAGE_COST) && defined(HEX_GAP_DIAG)
    StageProbe::layer(3);
#endif
    return 0;
}

// Native movement is complete and facing timers now use the frame that will be drawn.
// Only refresh transforms here; orders, firing and transport transitions run once in SF_Frame.
DEFINE_HOOK(0x55DE9A,SF_MountFinalPose,5) {
    Mount::finishFrame();
    return 0;
}

#ifdef HEX_TEST_INPUT
namespace {
struct SfFrameSegTimer {
    bool active = false;
    unsigned n = 0;
    unsigned long long us[4]{};
    long long freq = 0;
    long long t0 = 0, last = 0;
    SfFrameSegTimer() {
        LARGE_INTEGER f{};
        if (QueryPerformanceFrequency(&f)) freq = f.QuadPart;
    }
    void begin() {
        active = false;
        if (!freq || GetEnvironmentVariableA("HEX_PERF", nullptr, 0) == 0) return;
        LARGE_INTEGER t{};
        QueryPerformanceCounter(&t);
        t0 = last = t.QuadPart;
        active = true;
    }
    void mark(int idx) {
        if (!active || idx < 0 || idx > 3) return;
        LARGE_INTEGER t{};
        QueryPerformanceCounter(&t);
        const long long now = t.QuadPart;
        us[idx] += static_cast<unsigned long long>((now - last) * 1000000LL / freq);
        last = now;
    }
    void finish() {
        if (!active) return;
        if (++n < 120) return;
        const double k = 1.0 / n;
        std::FILE* f = std::fopen("HEXCore.log", "a");
        if (f) {
            std::fprintf(f, "HEXCore: SFFRAME n=%u avgUs onFrame=%llu sfEarly=%llu sfMid=%llu sfLate=%llu\n",
                         n, (unsigned long long)(us[0] * k), (unsigned long long)(us[1] * k),
                         (unsigned long long)(us[2] * k), (unsigned long long)(us[3] * k));
            std::fclose(f);
        }
        n = 0;
        for (auto& v : us) v = 0;
    }
} s_sfFrameTimer;
}
#endif
DEFINE_HOOK(0x55B4E1, SF_Frame, 5) {
#ifdef HEX_GAP_DIAG
    ParityProbe::mark(ParityProbe::Sf);
#endif
#ifdef HEX_TEST_INPUT
    s_sfFrameTimer.begin();
    HexRuntime::onFrame();
    s_sfFrameTimer.mark(0);
#else
    HexRuntime::onFrame();
#endif
#ifdef HEX_GAP_DIAG
    ParityProbe::mark(ParityProbe::AfterHex);
#endif
    ResearchLab::tick();
    if(ActSp::Decoys::pendingMapBind) {
        TypeRecipes::bindPlacementRules();
        ActSp::Decoys::readRules();
        ActSp::Decoys::pendingMapBind=false;
    }
    Stun::tick();
    InfantryCastArt::tick();
    LuaAnim::tick();
    LuaNearby::expire();
    SonicRipple::expire(Unsorted::CurrentFrame);
    ArtSp::Tracers::expire(Unsorted::CurrentFrame);
    ArtSp::ContinuousBeam::tick();
    ActSp::RockerPitch::expire();
    RewardText::expire(Unsorted::CurrentFrame);
    ForceMove::tick();
    if(!DirectControl::states.empty()) Research::ensureReady(); // load can restore control before rule binding
    if(!DirectControl::types.empty() || !DirectControl::states.empty()) DirectControl::localFrame();
    DirectControl::tick();
    Mount::tick();
    incomingDamage.clear();
    clearCompletedVolleys();
    UnitHealth::syncAll();
    // Rebinding grants must see the complete registry before expiry checks.
    Research::ensureReady();
    if(recheckLoadedStages) {
        recheckLoadedStages=false;
        for(const auto& [house,projects]:Research::unlocked) {
            Research::Detail::checkBonds(house);Research::Detail::checkStages(house);
        }
    }
#ifdef HEX_TEST_INPUT
    s_sfFrameTimer.mark(1);
#endif
    refreshSpawnGrants();
    expireWarheadGrants();
    refreshAuras();
    refreshTransportGrants();
    refreshAllLinkedPassives();
    refreshOccupantGrants();
    reconcileAllStacks();
    tickGains();
    observeTransitions();
    tickStates();
    Stasis::pauseRecharge();
    BuildingResearch::tickBuildings();
    Taunt::tick();
    tickIntervals();
    collectPickups();
#ifdef HEX_TEST_INPUT
    s_sfFrameTimer.mark(2);
#endif
    dispatch();
    tickScriptTimers();
    ActSp::tick();
    UnitOrders::tick();
    Training::tick();
    Logistics::tick();
#ifdef HEX_GAP_DIAG
    ParityProbe::mark(ParityProbe::AfterSf);
#endif
#ifdef HEX_TEST_INPUT
    s_sfFrameTimer.mark(3);
    s_sfFrameTimer.finish();
#endif
    return 0;
}

// HEXCore: 0x6DD8B0 hook detached; HEXBridge.dll forwards to this export.
extern "C" __declspec(dllexport) DWORD __cdecl HEXCore_OnTAction(REGISTERS* R) {
    auto action=R->ECX<TActionClass*>();
    auto kind=static_cast<int>(action->ActionKind);
    if(kind!=9600 && kind!=9601 && kind!=9602) return 0;
    int target=action->Param4;
    auto house=R->Stack<HouseClass*>(4);
    if(kind==9601) {
        Research::ensureReady();
        auto preset=grantPresets.find(action->Param3);
        if(preset!=grantPresets.end()) grantFromTrigger(preset->second,target,house,R->Stack<ObjectClass*>(8),R->Stack<TriggerClass*>(12));
    } else if(kind==9602) {
        if(target!=0) house=HouseClass::Index_IsMP(target)?HouseClass::FindByPlayerAt(target):nullptr;
        Research::ensureReady();
        auto preset=ActionSequence::mapScripts.find(action->Param3);
        if(house && preset!=ActionSequence::mapScripts.end() && ActionSequence::lastCast!=UINT32_MAX) {
            auto object=R->Stack<ObjectClass*>(8);DWORD objectId=0;
            if(object && (object->AbstractFlags&AbstractFlags::Techno)!=AbstractFlags::None)
                objectId=object->UniqueID;
            auto at=R->Stack<CellStruct*>(16);
            CellStruct point{-1,-1};
            if(at && at->X>=0 && at->Y>=0 && at->X<512 && at->Y<512 && MapClass::Instance.IsWithinUsableArea(*at,false)) point=*at;
            auto id=++ActionSequence::lastCast;
            auto name=preset->second+":"+std::to_string(objectId);
            auto& cast=ActionSequence::casts.emplace(id,ActionSequence::Cast{name,house->ArrayIndex,point}).first->second;
            auto event=sequenceEvent(id,cast);
            Objects live;for(auto unit:TechnoClass::Array) if(alive(unit)) live.emplace(unit->UniqueID,unit);
            auto previous=activeObjects;activeObjects=&live;
            if(auto step=ActionSequence::stepFor(cast,preset->second)) apply(step->actions.front(),event,findLive(live,objectId),live,0);
            activeObjects=previous;ActionSequence::retire(id);
        } else configLog("Map action 9602: unknown script preset or invalid house: "+std::to_string(action->Param3));
    } else {
        if(target!=0) house=HouseClass::Index_IsMP(target)?HouseClass::FindByPlayerAt(target):nullptr;
        if(eligibleHouse(house)) Research::award(house->ArrayIndex,action->Param3);
    }
    R->AL(1); return 0x6DD910;
}

// The native reinforcement path has already built this member and attached
// it to the team. Use the native pod locomotor in place of ground placement.
DEFINE_HOOK(0x65E1D5, SF_ReinforcementDropPod, 6) {
    auto unit=R->EBP<FootClass*>();
    if(!unit->InLimbo || !unit->Team ||
       !reinforcementPodTeam(unit->Team->Type)) return 0;
    return launchReinforcementPod(unit,R->Stack<CellStruct>(0x14)) ? 0x65E442 : 0x65E5A4;
}

// At the native world-body dispatch, visibility, projection and clipping
// are already resolved. Infantry has its own native pod drawing path.
DEFINE_HOOK(0x5F4CF5,SF_DrawReinforcementPodBody,5) {
    if(!originalPodProcess) return 0;
    auto object=R->ECX<ObjectClass*>();
    const auto kind=object->WhatAmI();
    if(kind!=AbstractType::Unit && kind!=AbstractType::Aircraft) return 0;
    auto unit=static_cast<FootClass*>(object);
    if(!unit->Locomotor || !locomotion_cast<DropPodLocomotionClass*>(unit->Locomotor) ||
       !unit->Team || !reinforcementPodTeam(unit->Team->Type) || unit->GetHeight()<=0) return 0;
    auto image=reinforcementPodImage(unit->GetTechnoType());
    if(!image || image->Frames<=0 || !DSurface::Temp) return 0;
    auto at=R->Stack<Point2D>(0x18);
    const int frame=std::clamp(int(unit->Locomotor->Drawing_Code()),0,int(image->Frames)-1);
    DSurface::Temp->DrawSHP(FileSystem::UNITx_PAL,image,frame,&at,R->EBX<RectangleStruct*>(),
        BlitterFlags::Centered,0,unit->GetZAdjustment(),ZGradient::Deg90,1000,0,nullptr,0,0,0);
    return 0x5F4D03;
}

// Airborne pod members must land before the team starts issuing orders.
// An empty team can be retired before the next frame dispatches OnDeath.
// Keep its live script and targets until the queued callbacks get their turn.
DEFINE_HOOK(0x6E9149,SF_TeamWaitForPendingMembers,6) {
    auto team=R->ESI<TeamClass*>();
    if(reinforcementPodTeam(team->Type))
        for(auto member=team->FirstUnit;member;member=member->NextTeamMember)
            if(locomotion_cast<DropPodLocomotionClass*>(member->Locomotor)) return 0x6E9F4A;
    if(!team->FirstUnit && team->UniqueID!=static_cast<DWORD>(-1) &&
       std::any_of(pending.begin(),pending.end(),[team](const Event& e){return e.deathTeam==team->UniqueID;}))
        return 0x6E9F4A;
    return 0;
}
// After Phobos' TeamClass_AI hook: EAX is the action and ECX points to the script node.
DEFINE_HOOK(0x6E944B, SF_TeamGrantPassives, 6) {
    if(R->EAX<int>()!=9601) return 0;
    auto team=R->ESI<TeamClass*>();
    auto node=R->ECX<ScriptActionNode*>();
    Research::ensureReady();
    auto preset=grantPresets.find(node->Argument);
    if(preset!=grantPresets.end())
        for(auto unit=team->FirstUnit;unit;unit=unit->NextTeamMember) grantFromPreset(unit,preset->second);
    return 0x6E94BA; // native "step completed" epilogue, including for unknown presets
}

#include "runtime/Savegame.inc"

bool HexRuntime::garrison(void* host,const char* id) {
    auto* building=static_cast<BuildingClass*>(host);
    return spawnInside(InfantryTypeClass::Find(id),building->Owner,building)!=nullptr;
}
bool HexRuntime::warpNearby(void* unit,short x,short y,int radius) {
    return chronoTeleport(static_cast<TechnoClass*>(unit),CellStruct{x,y},radius);
}
SYRINGE_HANDSHAKE(info) {
    if(!info || info->cbSize<sizeof(SyringeHandshakeInfo)) return E_INVALIDARG;
    const bool known=info->exeCRC==0x54CC0A13 || info->exeCRC==0x1B499086;
    char detail[128];
    _snprintf_s(detail,sizeof(detail),_TRUNCATE,"handshake version=" STARFALL_VERSION " exeCRC=0x%08X %s",static_cast<unsigned>(info->exeCRC),known?"accepted":"rejected");
    configLog(detail);
    if(!known) return E_FAIL;
    if(info->Message && info->cchMessage>0)
        _snprintf_s(info->Message,info->cchMessage,_TRUNCATE,"HEXCore " STARFALL_VERSION);
    return S_OK;
}
