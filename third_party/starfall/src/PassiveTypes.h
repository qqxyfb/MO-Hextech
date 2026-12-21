#pragma once
#include "ForceMoveSpec.h"
#include "../modules/ActSp/CommandBarOrders.h"
#include "ProjectileShield.h"
#include "HealthFormula.h"
#include "../modules/Logistics/Logistics.h"
#include "Research.h"
#include <GeneralStructures.h>
#include <GeneralDefinitions.h>
#include <fstream>
#include <memory>

namespace ArtSp::Status {struct Config;}
class HouseClass;

class AnimTypeClass;
class BuildingTypeClass;
class TerrainTypeClass;
class ParticleSystemTypeClass;
class TechnoTypeClass;
class SuperWeaponTypeClass;
class WarheadTypeClass;
class WeaponTypeClass;

namespace PassiveRules {
using std::string;
using std::vector;
using ScriptFields=std::map<string,string>;
constexpr std::array<std::string_view,7> percentActions={"changespeed","changefirepower","changearmor","changescale","changeprojectilescale","changeweaponrange","changefirerate"};
constexpr size_t scaleIndex=3, projectileScaleIndex=4, weaponRangeIndex=5, fireRateIndex=6;
struct PlayerMessage {
    std::wstring self,allies,enemies;
    static bool decode(const string& raw,std::wstring& value);
    void show(HouseClass* owner) const;
};
struct SlotRule {
    bool disabled=false;
    WeaponTypeClass* replacement=nullptr;
};
using WeaponRules=std::array<SlotRule,2>;
// CollectCrate rolls the game's weighted reward table for overlay data 19.
constexpr Powerup randomCrate=static_cast<Powerup>(19);
struct NearbyRule {
    int range=0,least=0,most=INT_MAX,interval=10;
    bool readCount=false;
    vector<string> houses,kinds,types;
};
struct AuraRule {
    int range=0;
    bool includeSelf=false,stack=false;
    vector<string> passives,houses,types;
    string targetResearch;
};
struct ConfigFormula {
    HealthFormula expression;
    string label;
    mutable bool reported=false;

    bool compile(const string& section,const string& field,const string& value,bool allowNearbyCount=false,bool training=false) {
        label="["+section+"] "+field+"="+value;
        return expression.compile(value,training) && (allowNearbyCount || !expression.usesNearbyCount()) &&
            std::all_of(expression.cargoNames().begin(),expression.cargoNames().end(),Logistics::knownItem) &&
            std::all_of(expression.counterNames().begin(),expression.counterNames().end(),
            [](const string& key){return Research::knownResearchVariable(key);});
    }
    void report() const {
        if(reported) return;
        reported=true;
        std::ofstream("Starfall.log",std::ios::app)<<"Starfall: skipped invalid formula result: "<<label<<"\n";
    }
};
struct TooltipSegment {
    std::wstring literal;
    ConfigFormula number;
};
struct ActionTypeRef {
    enum class Source { Fixed, Self, Target, Registered, Production };
    Source source=Source::Fixed;
    TechnoTypeClass* fixed=nullptr;
    bool dynamic() const { return source!=Source::Fixed; }
};
struct PassiveAction {
    string counter,variable,cargoItem;
    ConfigFormula formula;
    ConfigFormula amountFormula;
    ConfigFormula signalFormula;
    string signal,signalTarget;
    vector<string> signalHouses;
    int signalRange=0;
    double signalValue=0;
    bool signalIncludeSelf=false;
    int percentDelta=0;
    size_t percentIndex=percentActions.size();
    string pickupType;
    bool pickupAllowAllies=true;
    vector<string> removePickupTypes;
    int pickupRange=0;
    int revealRange=3;
    std::optional<Research::Rarity> researchRarity;
    vector<string> researchOptions;
    Powerup crateType=randomCrate;
    string mountNode,mountSlot,mountAnchor,mountChild;
    int removeMountCount=1;
    CoordStruct mountOffset{};
    bool transportFire=true,shareExperience=false,followMouseAim=false;
    vector<string> excludeParentPassives;
    ActionTypeRef unitType;
    vector<std::pair<string,string>> typeOverrides;
    vector<ActionTypeRef> randomUnitTypes;
    vector<int> randomWeights;
    int randomCount=1,randomWeightTotal=0;
    int spawnCount=1;
    bool joinDeathTeam=false;
    bool spawnInside=false;

    TerrainTypeClass* terrainType=nullptr;
    string owner;
    string action, target, passive, weapon, order;
    SuperWeaponTypeClass* superWeapon=nullptr;
    WarheadTypeClass* warhead=nullptr;
    AnimTypeClass* playAnim=nullptr;
    ParticleSystemTypeClass* particleSystem=nullptr;
    string sound,eva;
    std::shared_ptr<const PlayerMessage> message;
    AudioAudience audience=AudioAudience::Inherit;
    int shakeX=0,shakeY=4;
    bool shakeLocal=true;
    bool showText=true;
    string script,function,skillId;
    vector<string> passiveList;
    ForceMove::Spec forceMove;
    ForceMove::JumpSpec jump;
    ForceMove::EjectSpec eject;
    CellStruct teleportCell{-1,-1};
    enum class Destination { Cell, EventTarget, MoveDestination };
    Destination destination=Destination::Cell;
    bool teleportInstant=false;
    bool landFirst=false;
    AnimTypeClass* transformAnim=nullptr;
    int searchRadius=3;
    bool targetIsEventTarget=false,stackOnReapply=false;
    bool triggerDamagePassives=false;
    bool overrideWeaponDamage=false;
    int amount=0, maxHealthPercent=0, duration=-1;
};
enum class DeployPosture { None, Undeployed, Deployed };

constexpr std::array<std::string_view,9> stateMultiplierKeys={"modifier.speedmultiplier","modifier.firepowermultiplier",
    "modifier.armormultiplier","modifier.weaponrangemultiplier","modifier.fireratemultiplier",
    "modifier.powermultiplier","modifier.experiencemultiplier","modifier.visualscale","modifier.projectilescale"};
constexpr size_t powerMultiplierIndex=5;
constexpr size_t experienceMultiplierIndex=6;
constexpr size_t visualScaleMultiplierIndex=7, projectileScaleMultiplierIndex=8;
constexpr std::array<std::string_view,3> shotBonusKeys={"modifier.randomshot.damage","modifier.randomshot.projectilescale","modifier.randomshot.rearm"};
struct ShotBonus {
    int damage=0,projectileScale=0,rearm=0;
    bool active() const {return damage || projectileScale || rearm;}
};
struct Skill {
    std::shared_ptr<ArtSp::Status::Config> status;
    bool trackTriggers=false;
    unsigned entryKinds=CommandBarOrders::allEntryKinds;
    DeployPosture deployPosture=DeployPosture::None;
    std::array<double,stateMultiplierKeys.size()> multipliers={1,1,1,1,1,1,1,1,1};
    ConfigFormula conditionFormula;
    bool passengerCombat=false;
    ShotBonus randomShot;
    int extraShotCount=0;
    bool multiShotPreferSameLayer=false;
    bool taunt=false;
    int tauntPriority=0;
    ConfigFormula multiShotFormula;
    bool hasMultiShot() const { return extraShotCount>0 || !multiShotFormula.expression.empty(); }
    vector<std::pair<size_t,ConfigFormula>> stateFormulas;
    vector<TooltipSegment> tooltipText;
    int tooltipDecimals=-1;
    NearbyRule nearby;
    AuraRule aura;
    ProjectileShield::Rules shield;
    AnimTypeClass* anim=nullptr;
    AnimTypeClass* triggerAnim=nullptr;
    string triggerSound,triggerEVA;
    AudioAudience triggerSoundAudience=AudioAudience::Inherit,triggerEVAAudience=AudioAudience::Inherit;
    bool hasTriggerAudio() const {return !triggerSound.empty() || !triggerEVA.empty();}
    AnimTypeClass* gainAnim=nullptr;
    bool animAlways=false;
    bool animWhileReady=false;
    std::optional<ColorStruct> tint;
    int tintStrength=50;
    string animTarget;
    vector<string> linkedPassives;
    vector<string> spawnPassives;
    vector<string> transportPassives;
    vector<string> occupantPassives;
    bool transportStack=false;
    bool timeStasis=false,stasisImmune=true;
    bool berserk=false, mirage=false, immune=false, mindImmune=false, emp=false, cloakable=false;
    string id, trigger;
    ScriptFields scriptParams;
    string signal;
    vector<string> senderHouses,senderKinds;
    vector<PassiveAction> actions;
    vector<int> randomActionWeights;
    int randomActionCount=0,randomActionTotal=0;
    vector<string> houses, kinds;
    vector<TechnoTypeClass*> targetTypes;
    int count, chance, cooldown, maxTriggers=0, stackMax=INT_MAX;
    bool removeOnMaxTriggers=false;
    int requiredMask=0,requiredBits=0;
    unsigned stateDelayFrames=0;
    int interval=0;
    WeaponRules slots{};
};

// Owned by the scenario's passive registry. Used while formatting a research card.
const Skill* findSkill(const string& id);
}
