// R03/R04/R05：场景判定、席位映射、只读帧序、战局事实转换与整帧命令提交。
#include "hex/starfall/StageProbe.h"
#include "FramePerf.h"
#include "GpuBlit.h"
#include "hex/starfall/HexRuntime.h"
#include "hex/starfall/CampaignStorage.h"
#include <bit>
#include <cmath>
#include <iomanip>
#include <locale>
#include "hex/integration/CampaignRules.h"
#include "hex/integration/CampaignRoster.h"
#include "hex/integration/CampaignSix.h"
#include "hex/integration/CampaignSignals.h"
#include "hex/integration/MissionProduction.h"
#include <CCFileClass.h>
#include <TriggerTypeClass.h>
#include <TriggerClass.h>
#include <TagClass.h>
#include <TagTypeClass.h>
#ifdef HEX_TEST_INPUT
#include "hex/starfall/BenchSupport.h"
#endif
#include "hex/ui/CardPanel.h"
#include "hex/integration/NetworkDraft.h"
#include "hex/integration/RuntimeRules.h"
#include "hex/integration/InfiltrationRules.h"
#include "hex/integration/MatchPause.h"
#include "hex/integration/CryoFields.h"
#include "hex/integration/SpatialIndex.h"
#include "hex/integration/FrameTypeCache.h"
#include "hex/integration/AlliedRules.h"
#include "hex/integration/SovietRules.h"
#include "hex/integration/FoehnRules.h"
#include "hex/integration/EpsilonRules.h"
#include "hex/integration/CrateRules.h"
#include <EBolt.h>
#include <AirstrikeClass.h>
#include <DisplayClass.h>
#include <CCINIClass.h>
#include <SpawnManagerClass.h>
#include <Kamikaze.h>
#include "hex/integration/Recording.h"
#include "hex/integration/MatchParams.h"
#include "hex/integration/TechNodes.h"
#include <EventClass.h>
#include <RadSiteClass.h>
#include <CommandClass.h>
#include <MessageListClass.h>
#include <BuildingTypeClass.h>
#include <UnitTypeClass.h>
#include "hex/world/FactsTracker.h"
#include "hex/integration/FrameDriver.h"
#include "UnitHealth.h"
#include "BuildingSpawn.h"
#include "hex/integration/DisplayApi.h"
#include "hex/integration/DisplayModules.h"
#include "ResearchText.h"
#include "modules/ArtSp/TipsLabel.h"
#include "ConfigText.h"

#include <Windows.h>
#include <WWMouseClass.h>
#include <Unsorted.h>
#include <ScenarioClass.h>
#include <SessionClass.h>
#include <HouseClass.h>
#include <HouseTypeClass.h>
#include <BuildingClass.h>
#include <BulletClass.h>
#include <LaserDrawClass.h>
#include <BombClass.h>
#include <BombListClass.h>
#include <BulletTypeClass.h>
#include <WeaponTypeClass.h>
#include <WarheadTypeClass.h>
#include <InfantryClass.h>
#include <DropPodLocomotionClass.h>
#include <ParticleSystemClass.h>
#include <ParticleClass.h>
#include <UnitClass.h>
#include <AircraftClass.h>
#include <MapClass.h>
#include <TechnoClass.h>
#include <TechnoTypeClass.h>
#include <CellClass.h>
#include <CellSpread.h>
#include <FootClass.h>
#include <FactoryClass.h>
#include <Surface.h>
#include <Drawing.h>
#include <GameOptionsClass.h>
#include <InfantryTypeClass.h>
#include <CCToolTip.h>
#include <SidebarClass.h>
#include <RulesClass.h>
#include <OverlayTypeClass.h>
#include <Powerups.h>
#include <FileSystem.h>
#include <AnimClass.h>
#include <ParticleTypeClass.h>
#include <AnimTypeClass.h>
#include <FileFormats/SHP.h>
#include <VocClass.h>
#include <SuperClass.h>
#include <SuperWeaponTypeClass.h>
#include <TacticalClass.h>
#include <AircraftTypeClass.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace Research::Detail { void installBuildLimitChecks(); }
namespace Research::Detail::Runtime { bool transformUnit(TechnoClass*,TechnoTypeClass*); }
namespace HexRuntime {
#if defined(HEX_GAP_DIAG) || defined(HEX_MOUNT_SUMMARY)
bool checkMountCards=true; // Fail open during startup and every card rebuild.
#endif
void processPhaseErasureJobs(hex::Frame now);
bool installPainterGenericWarheadHook();
namespace {

static void infResetTransient();

enum class State { Idle, Active, Handshaking, Disabled };

struct FrameStats {
    bool started = false;
    int zero = 0;
    int last = 0;
    unsigned long long ticks = 0;
    unsigned long long duplicates = 0;
    unsigned long long gaps = 0;
    unsigned pauses = 0;
    unsigned long long lastSummaryTick = 0;
};

State gState = State::Idle;
bool gPaused = false;
bool gOnline=false;
hex::net::Sync gSync;
hex::net::MatchPause gMatchPause;
hex::net::PauseClock gPauseClock;
std::vector<EventClass> gHeldPlans;
hex::runtime::TimeStop gTimeStop;
bool gF5Down=false;
int gHelloStart=-1, gSentAt=-1, gLastHelloSent=-1;
bool gNetMismatchLogged=false;
std::vector<std::pair<int,hex::net::Packet>> gEarlyHellos;
std::array<std::vector<hex::Kill>,8> gPeerKills;
bool gPending = false;
bool gPendingLoad = false;
bool gLoadReset = false;
FrameStats gFrames;

std::shared_ptr<hex::Catalog> gCatalog;
std::unique_ptr<hex::FactsTracker> gTracker;
std::unique_ptr<hex::FrameDriver> gDriver;
std::ofstream gRecord;
std::vector<HouseClass*> gHouses;
std::vector<hex::Facts> gFrameFacts;
std::array<std::uint32_t, 8> gQueryState{};
int gPriceLogCount = 0;
int gStatLogCount = 0;
std::array<hex::Stats,8> gAmmo{};
int gAmmoSamples=0;
std::array<bool,8> gSteel{};
std::array<int,8> gBehemothBonus{};
static void clearSoviet();
struct SovietUnit {
    WeaponStruct mount{};
    hex::soviet::Magazine magazine;
    unsigned previousEMP=0;
    bool rifleShot=false,raid=false,open=false;
    int approach=1,approachPending=0,exposure=10000,launchOwner=-1;
    int migNormal=0,migElite=0;
    CellStruct nukeTarget{};
    hex::Frame gravityShield=0;
    hex::soviet::Overdrive overdrive;
    int regenBase=0;
    bool detonated=false;
    hex::Frame repair=0,hasteEnd=0,cloakEnd=0,forcedEMP=0,overload=0,ironSpeed=0;
    hex::Frame nativeEnd=0,slowAfter=0,pulse=0,healPulse=0;
    hex::Frame yunImpact=0,wallHit=0;
    std::shared_ptr<hex::soviet::SmokeSalvo> smokeSalvo;
    hex::soviet::MoveGate moveGate;
    int yunCap=0,wallSeat=-1;
    bool coilBoost=false;
    int pulses=0,shots=0,drop=0,magneticSeat=-1;
    bool lost=false,path=false,mine=false,idle=false,parasite=false;
    CoordStruct previous{};
    hex::Frame stationary=0,pathEnd=0,grenade=0;
    std::set<hex::Key> forks;
    bool repaired=false,cloak=false,disabled=false,manifest=false,conscriptGift=false;
    hex::Key parasiteAttacker=0;
    int parasiteTick=-1;
};
struct SovietHouse {
    hex::soviet::Silos silos;
    hex::PowerStats raidPower;
    hex::Frame reserves=0,maintenance=0;
    int trained=0,licenses=0,pendingConscripts=0;
    bool divided=false,flood=false,converter=false,guard=false;
};
std::array<SovietHouse,8> sovietHouses;
struct FoehnUnit {
    std::array<WeaponStruct,6> mounts{};
    hex::foehn::Shields shields;
    hex::foehn::Flight flight;
    hex::foehn::Slash slash;
    hex::Frame towerReady=0,meleeReady=0,slowReady=0,hasteUntil=0,speedUntil=0,twinReady=0;
    hex::Frame silenced=0,lastAttack=-1;
    hex::Frame retreat=0,pulse=0,pulseImmune=0,spin=0,pack=0,repairStep=0;
    int confusedBy=-1;
    bool pod=false;
    std::array<hex::Frame,8> recon{};
    hex::Frame blockRepair=0;
    bool madFired=false,inCorridor=false;
    hex::Key earlyRepair=0;
    bool maintenance=false,wall=false,noRepair=false;
    hex::Frame airRepair=0,craneGlow=0;
    hex::Key barracks=0;
    int repairCap=0;
    hex::Frame landReady=0,airRepairLock=0,gateCastDone=0;
    CellStruct slashCell{};
    hex::Frame slashStart=-1;
    hex::Key slashTarget=0;
    std::set<hex::Key> arenas;
    hex::Key arena=0;
    hex::Key rocketTarget=0;
    int charge=0;
    bool firstShot=true;
    hex::Frame repairReady=0,repairUntil=0,exitUntil=0,ambushUntil=0,lastMove=0,pulseReady=0;
    hex::Key vehicle=0,target=0,shot=0;
    int seat=-1,distance=0,px=0,py=0;
    int knightAura=0,coveAura=0;
    bool paid=false,inside=false,melee=false,gharial=false,exited=false,together=false,stable=false,guarded=false;
    std::array<hex::Frame,8> marks{};
};
struct FoehnHouse {
    struct Tempest {
        CellStruct center{};
        hex::Frame expires=0;
        int count=0;
    } tempest;
    bool rallied=false;
    hex::Frame nextTower=0,spinCast=-1;
    std::set<hex::Key> towers;
    struct Gift {CellStruct cell; hex::Frame end; std::string id;};
    std::vector<Gift> gifts;
    struct Recruit {hex::Key factory;std::string model;hex::Frame due;VeterancyStruct rank;};
    std::vector<Recruit> recruits;
    struct Ejection {
        hex::Key drone;
        CellStruct cell;
        hex::Frame start;
        VeterancyStruct rank;
        int count;
        bool inherit;
    };
    std::map<hex::Key,Ejection> ejections;
    std::vector<CellStruct> moving,stationary;
    struct Check {hex::Key target,source;hex::Frame end;int kind;};
    std::vector<Check> checks;
    struct Stock {int left=-1,extra=0;hex::Frame cooldown=0;bool ready=false;};
    Stock stock[2]{};
    hex::Key boid=0;
    CellStruct boidCell{};
    hex::Frame seen=0;
    struct Sweeper {
        bool first=false,building=false,range=false,volley=false,bonus=false,landing=false;
        int attacks=0;
        hex::Frame last=0,ready=0,boost=0,shot=0;
        CellStruct cell{};
    };
    std::map<hex::Key,Sweeper> sweep;
    hex::Frame sweepUntil=0,decoyAt=0,beaconUntil=0;
    int beaconDurationBP=10000;
    std::set<hex::Key> planes,airdrop,oldBeacons,beacons;
    CellStruct decoy{},beaconCell{};
    std::vector<std::pair<CoordStruct,hex::Frame>> reveal;
    std::vector<CoordStruct> detonations;
    bool diverDue=false;
    hex::Key diverReserved=0;
    bool reverseGranted=false,beaconGranted=false,freeSpin=false,spinSpent=false,spinGiven=false,route=false;
    int spinLeft=0,licenses=0;
    std::set<hex::Key> endpoints;
    std::vector<CellStruct> openGates;
    std::set<hex::Key> routeAnims;
    CellStruct start{},finish{};
    bool deployed=false;
    struct StasisZone {CellStruct center; hex::Frame end;};
    std::vector<StasisZone> stasisZones;
    hex::Frame gateCast=0;
    bool gateWasActive=false;
};
std::array<FoehnHouse,8> foehnHouses;
std::map<hex::Key,hex::foehn::CutterLock> cutterLocks;
// Children of an airburst are created during the parent's native detonation.
// Save only seat and projectile ID. Never dereference the destroyed vehicle.
struct MadImpact {unsigned frame;int seat;WarheadTypeClass* wh;};
std::map<unsigned,int> madShots;
std::vector<MadImpact> madImpacts;
struct KingsImpact {unsigned frame;int seat;};
std::vector<KingsImpact> kingsImpacts;
std::map<unsigned,int> kingsShots;
#include "EpsilonState.inc"
#include "UnlockClones.inc"
struct UnitMods {
    bool visited=false;
    hex::Frame mindPayMarkUntil=0;
    EpsilonUnit epsilon;
    FoehnUnit foehn;
    SovietUnit soviet;
    hex::runtime::Recovery recovery;
    hex::runtime::NorioCharge norioCharge;
    bool rescued=false,cloakGranted=false,landingBoost=false;
    hex::Frame revealUntil=0,nextRound=0;
    hex::Key erasing=0,secondaryTarget=0;
    int secondaryProgress=0;
    int reloadLeft=0;
    bool campaign=false,factoryBorn=false;
    hex::Frame boostEnd=0,boostNativeEnd=0,glacialEnd=0,glacialNativeEnd=0;
    int glacialTier=0;
    WeaponStruct prism{};
    hex::Frame markedUntil=0, domeUntil=0, invertedUntil=0, weakenedUntil=0, nextWarp=0;
    hex::Frame riderReady=0;
    std::map<unsigned, hex::Frame> drakuvReady;
    int riderSlot=-1,riderBurst=0;
    bool inRadar=false;
    int berserkLeft=0, invertPercent=0;
    hex::Frame frozenUntil=0;
    int reinforcement=0,shield=0,shieldMax=0,haste=0;
    hex::runtime::StatusArrows arrows;
    bool painted=false,weakened=false,shieldInitialized=false;
    hex::Frame paintStart=0,paintEnd=0,rootedUntil=0,noHeal=0,regen=0,immune=0;
    hex::Frame tacticHealReady=0,tacticHealNext=0;
    int warp=0,fraction=0,rounds=4;
    hex::runtime::CharonClip clip;
    hex::runtime::SniperMagazine sniperMag;
    bool clipActive=false;
    int sight=0, x=-1, y=-1;
    double fireBase = 0, fireLast = 0; double speedBase = 0, speedLast = 0; bool fireInit = false, speedInit = false;
    hex::inf::UnitState infil{}; };
std::map<hex::Key, UnitMods> gUnitMods;
std::map<hex::Key,std::shared_ptr<hex::soviet::SmokeSalvo>> smokeRockets;
struct TypeTraitsCacheEntry {
    hex::Category category;
    std::vector<hex::Id> traits;
};
std::unordered_map<const TechnoTypeClass*, TypeTraitsCacheEntry> gTypeTraitsCache;
static const TypeTraitsCacheEntry& typeTraitsFor(int seat, TechnoTypeClass* type);
std::map<hex::Key,hex::runtime::Order> gOrders;
std::map<std::pair<hex::Key,WarheadTypeClass*>,hex::Frame> passengerShotUntil;
struct CapturedBase {
    hex::Key id;
    int seat;
    const hex::runtime::CapturedOrigin* origin;
    CellStruct last;
    bool yard=false;
    int missing=0;
};
std::vector<CapturedBase> capturedBases;
std::set<hex::Key> gDeaths;
std::vector<hex::Kill> gKills;
std::array<std::vector<hex::Loss>,8> gLosses;
std::array<int,8> gDrainBP{};
std::array<int,8> gSuperDrain{};
bool gCombatMods=false;
std::array<std::array<hex::ProductionRun,4>,8> gRuns{};
std::array<bool,8> gT2{}, gSupportSW{}, gOffenseSW{}, gCyborg{};

int seatOf(const HouseClass* house) {
    if (!house) return -1;
    for (size_t i = 0; i < gHouses.size(); ++i)
        if (gHouses[i] == house) return int(i);
    return -1;
}

static int tacticBonus(int seat,std::string_view code) {
    if(seat<0 || seat>=8 || !gDriver) return 0;
    const auto& tactics=gDriver->current().view(hex::House(seat)).tactics;
    for(const auto& kv:tactics)
        if(std::string_view(kv.first)==code) return kv.second;
    return 0;
}

bool ownsEffect(const HouseClass* owner, hex::Effect effect) {
    if (!gDriver || !gCatalog || !owner) return false;
    const int seat = seatOf(owner);
    if (seat < 0) return false;
    return gDriver->current().hasEffect(hex::House(seat), effect);
}

hex::House gLocal{};
hex::ui::Controller gPanel;
hex::ui::View gView;
std::string gPanelStatus;
hex::runtime::RadarWatch gRadar;
std::array<std::vector<hex::ui::Picked>,8> gTactics;
std::array<std::vector<hex::ui::Picked>,8> gPicked;
std::array<bool,8> gHiddenPicks{};
std::array<size_t,8> gPickedGrantSizes{};
bool gInFrame = false;
bool gCaptured = false;
bool gDefenseTest = false;
bool gMoee = false;
bool gDisplayV1 = false;
// Performance: diagnostic logging and frame recording are opt-in via
// environment variables. Both are pure local I/O and never feed simulation
// state, so enabling them cannot affect network determinism.
using hex::diagnostics::FramePerf;
FramePerf gPerf;
struct HexHookPerfScope {
    long long t0 = 0;
    bool damage;
    explicit HexHookPerfScope(bool isDamage) : damage(isDamage) {
        if (gPerf.enabled()) t0 = FramePerf::now();
    }
    ~HexHookPerfScope() {
        if (!t0) return;
        const long long dt = FramePerf::now() - t0;
        if (damage) gPerf.addDamage(dt); else gPerf.addWeapon(dt);
    }
};
bool gLogEnabled = false;
bool gRecordEnabled = false;
int gDisplaySamples = 0, gTimeSamples = 0;
hxdisplay::Health gLastDisplay{};
struct TooltipState {
    std::wstring shown;
    int original=-1, bp=0;
    unsigned gadget=0;
    std::uint64_t version=0;
};
TooltipState gTooltip;
hex::ui::Notice gNotice;
hex::Frame gAudioDue=-1;

struct ActiveRecon {
    int house = 0, sector = 0, x = 0, y = 0, radius = 0;
    std::int64_t expireFrame = 0, nextCheck = 0;
};
std::vector<ActiveRecon> gActiveRecon;

struct TestCommand {
    std::int64_t frame = 0;
    hex::Intent intent;
    bool autoRef = false;
};
std::vector<TestCommand> gTestCommands;
size_t gTestCursor = 0;

static void logImpl(const std::string& message) {
    std::ofstream out("HEXCore.log", std::ios::app);
    out << "HEXCore: " << message << "\n";
}
// Short-circuit before argument evaluation so disabled logging also skips
// every std::to_string / string concatenation on the simulation thread.
#define log(...) do { if (gLogEnabled) logImpl(__VA_ARGS__); } while (0)
static void logError(const std::string& message) {
    std::ofstream out("HEXCore.log", std::ios::app);
    out << "HEXCore: ERROR " << message << "\n";
}
static void logNet(const std::string& message) {
    std::ofstream out("HEXCore.log", std::ios::app);
    out << "HEXCore: NET " << message << "\n";
}

std::string safeText(const char* text) {
    if (!text || reinterpret_cast<std::uintptr_t>(text) < 0x10000) return "?";
    std::string value(text);
    if (value.size() > 120) value.resize(120);
    for (char& c : value)
        if (static_cast<unsigned char>(c) < 0x20) c = '?';
    return value.empty() ? "?" : value;
}

std::string trim(const std::string& s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    return s.substr(first, s.find_last_not_of(" \t\r\n") - first + 1);
}

std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

const char* opName(hex::Operation op) {
    switch (op) {
    case hex::Operation::Open: return "Open";
    case hex::Operation::Decline: return "Decline";
    case hex::Operation::Reroll: return "Reroll";
    case hex::Operation::Pick: return "Pick";
    case hex::Operation::Buy: return "Buy";
    case hex::Operation::Test: return "Test";
    case hex::Operation::Lock: return "Lock";
    case hex::Operation::Gift: return "Gift";
    case hex::Operation::Return: return "Return";
    case hex::Operation::Activate: return "Activate";
    }
    return "?";
}

const char* resultName(hex::Result r) {
    switch (r) {
    case hex::Result::Ok: return "Ok";
    case hex::Result::Duplicate: return "Duplicate";
    case hex::Result::NotActive: return "NotActive";
    case hex::Result::Invalid: return "Invalid";
    case hex::Result::Stale: return "Stale";
    case hex::Result::NoFunds: return "NoFunds";
    case hex::Result::Cooldown: return "Cooldown";
    case hex::Result::MissingTech: return "MissingTech";
    case hex::Result::Used: return "Used";
    case hex::Result::Sequence: return "Sequence";
    }
    return "?";
}

const char* advanceName(hex::Advance a) {
    switch (a) {
    case hex::Advance::Applied: return "Applied";
    case hex::Advance::Disabled: return "Disabled";
    case hex::Advance::Duplicate: return "Duplicate";
    case hex::Advance::Gap: return "Gap";
    case hex::Advance::Rejected: return "Rejected";
    case hex::Advance::Busy: return "Busy";
    }
    return "?";
}

std::uint32_t stateDigest(const std::string& bytes) {
    std::uint32_t h = 2166136261u;
    for (unsigned char c : bytes) h = (h ^ c) * 16777619u;
    return h;
}

struct ConfigResult {
    bool enabled = true;
    bool ok = false;
    std::string reason;
    std::shared_ptr<hex::Catalog> catalog;
};

// Reads HEXCore.ini from the game directory. An optional [HX.Match] section carries
// runtime switches (Enabled=0/1) and is removed before the card catalog is parsed.
ConfigResult loadConfig() {
    ConfigResult result;
    std::ifstream in("HEXCore.ini", std::ios::binary);
    if (!in) {
        result.reason = "missing HEXCore.ini";
        return result;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    std::string text = buffer.str();
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF)
        text.erase(0, 3);
    std::istringstream lines(text);
    std::string line, catalog;
    bool inMatch = false;
    while (std::getline(lines, line)) {
        std::string trimmed = trim(line.substr(0, line.find(';')));
        if (!trimmed.empty() && trimmed.front() == '[' && trimmed.back() == ']') {
            inMatch = lower(trim(trimmed.substr(1, trimmed.size() - 2))) == "hx.match";
            if (inMatch) continue;
        }
        if (inMatch) {
            const auto eq = trimmed.find('=');
            if (eq != std::string::npos) {
                const auto key = lower(trim(trimmed.substr(0, eq)));
                const auto value = lower(trim(trimmed.substr(eq + 1)));
                if (key == "enabled")
                    result.enabled = !(value == "0" || value == "no" || value == "false");
            }
            continue;
        }
        catalog += line;
        catalog += '\n';
    }
    if (!result.enabled) {
        result.ok = true;
        result.reason = "switch";
        return result;
    }
    try {
        std::istringstream ini(catalog);
        result.catalog = std::make_shared<hex::Catalog>(hex::Catalog::parse(ini));
        result.ok = true;
    } catch (const std::exception& e) {
        result.reason = std::string("invalid HEXCore.ini: ") + e.what();
    }
    return result;
}

bool isConstructionYard(const std::string& type) {
    return type == "GACNST" || type == "NACNST" || type == "YACNST" || type == "FACNST";
}

bool inBounds(int x, int y) {
    if (x < 0 || y < 0 || x > 511 || y > 511) return false;
    const CellStruct cell{short(x),short(y)};
    return MapClass::Instance.IsWithinUsableArea(cell,false) && MapClass::Instance.TryGetCellAt(cell);
}

std::string sessionDigestHex() {
    if (!gDriver) return "0";
    std::ostringstream s;
    s << std::hex << stateDigest(gDriver->current().save());
    return s.str();
}

void logFrameSummary(const char* tag) {
    const std::int64_t driverFrame = static_cast<std::int64_t>(gFrames.last) - gFrames.zero;
    std::ostringstream s;
    s << tag << " zero=" << gFrames.zero << " last=" << gFrames.last
      << " ticks=" << gFrames.ticks << " duplicates=" << gFrames.duplicates
      << " gaps=" << gFrames.gaps << " pauses=" << gFrames.pauses
      << " digest=" << sessionDigestHex();
    log(s.str());
    if (gRecord.is_open()) {
        gRecord << "D " << sessionDigestHex() << " " << driverFrame << "\n";
        gRecord.flush();
    }
}

#include "hex/starfall/Diagnostics.inc"

#include "CampaignEconomy.inc"
static void clearMission();
void closeSession() {
    clearMission();
    VisualScale::endGpuBlit();
#if defined(HEX_GAP_DIAG) || defined(HEX_MOUNT_SUMMARY)
    checkMountCards=true;
#endif
    gOnline=false; gSync={}; gHelloStart=gSentAt=gLastHelloSent=-1; gPeerKills={};
    gMatchPause={}; gF5Down=false;
    gHeldPlans.clear();
    gTimeStop={};
    gNetMismatchLogged=false; gEarlyHellos.clear();
    gameCards=Campaign{};
    gameCards.needOptions.fill(true);
    gSuperDrain.fill(10000);
    products.clear();
    gTooltip={};
    gMoee=false;
    gDisplayV1=false;
    gDisplaySamples=gTimeSamples=0;
    gLastDisplay={};
    lastPower=lastDrain=-1;
    traceEnabled=false;
    gTracker.reset();
    gDriver.reset();
    gCatalog.reset();
    gHouses.clear();
    gFrameFacts.clear();
    gTestCommands.clear();
    gTestCursor = 0;
    gActiveRecon.clear();
    gUnitMods.clear();
    smokeRockets.clear();
    infResetTransient();
    gTypeTraitsCache.clear();
    epsilonWorld={};
    resetEpsilonExtraState();
    unlockCameoMask.fill(0); crossLicenseCameoMask.fill(0); techBuildingCameoMask.fill(0);
    sovietHouses={};
    cutterLocks.clear();
    foehnHouses={};madShots.clear();madImpacts.clear();kingsShots.clear();kingsImpacts.clear();
    clearSoviet();
    capturedBases.clear(); gOrders.clear(); gDeaths.clear(); gKills.clear(); for(auto& losses:gLosses) losses.clear();
    gDrainBP.fill(10000); gSuperDrain.fill(10000);
    gCombatMods=false;
    gRuns={}; gAmmo={}; gAmmoSamples=0; gSteel.fill(false); gBehemothBonus.fill(0);
    gT2={}; gSupportSW.fill(false); gOffenseSW.fill(false); gCyborg.fill(false);
    gLocal = 0;
    gPanel = {};
    gView = {};
    gPanelStatus.clear();
    gRadar = {};
    gNotice = {};
    gAudioDue=-1;
    gDefenseTest = false;
    gTactics = {};
    gPicked = {};
    gPickedGrantSizes = {};
    gHiddenPicks = {};
    gCaptured = false;
    gQueryState.fill(0);
    gPriceLogCount = 0;
    gStatLogCount = 0;
    if (gRecord.is_open()) gRecord.close();
}

void teardown(const char* reason) {
    gPauseClock={};
    if (gState == State::Active) logFrameSummary(reason);
    gState = State::Idle;
    gPaused = false;
    gFrames = FrameStats{};
    closeSession();
}

void disable(const std::string& reason) {
    gState = State::Disabled;
    gPaused = false;
    gFrames = FrameStats{};
    closeSession();
    logError("match disabled reason=" + reason);
}

void loadTestCommands() {
    gTestCommands.clear();
    gTestCursor = 0;
    if (gOnline || GetFileAttributesW(L".hex-isolated") == INVALID_FILE_ATTRIBUTES) return;
    std::ifstream in("HEXCore.testcmds");
    if (!in) return;
    std::string line;
    while (std::getline(in, line)) {
        const auto hash = line.find('#');
        if (hash != std::string::npos) line.resize(hash);
        std::istringstream ss(line);
        std::vector<std::string> tokens;
        for (std::string token; ss >> token;) tokens.push_back(token);
        if (tokens.size() < 5) continue;
        try {
            TestCommand tc;
            tc.frame = std::stoll(tokens[0]);
            tc.intent.house = static_cast<hex::House>(std::stoul(tokens[1]));
            tc.intent.sequence = static_cast<hex::Key>(std::stoul(tokens[2]));
            const std::string op = lower(tokens[3]);
            if (op == "open") tc.intent.op = hex::Operation::Open;
            else if (op == "reroll") tc.intent.op = hex::Operation::Reroll;
            else if (op == "lock") tc.intent.op = hex::Operation::Lock;
            else if (op == "pick") tc.intent.op = hex::Operation::Pick;
            else if (op == "buy") tc.intent.op = hex::Operation::Buy;
            else if (op == "gift") tc.intent.op = hex::Operation::Gift;
            else if (op == "return") tc.intent.op = hex::Operation::Return;
            else if (op == "test" && !gOnline) tc.intent.op = hex::Operation::Test;
            else continue;
            tc.intent.argument = static_cast<unsigned>(std::stoul(tokens[4]));
            std::vector<std::string> rest;
            for (size_t i = 5; i < tokens.size(); ++i) {
                const std::string& tok = tokens[i];
                if (!tok.empty() && tok[0] == '@') {
                    const auto comma = tok.find(',');
                    if (comma != std::string::npos) {
                        tc.intent.targetX = std::stoi(tok.substr(1, comma - 1));
                        tc.intent.targetY = std::stoi(tok.substr(comma + 1));
                    }
                    continue;
                }
                rest.push_back(tok);
            }
            if (rest.size() >= 2) {
                tc.intent.token = static_cast<hex::Key>(std::stoul(rest[0]));
                tc.intent.version = static_cast<hex::Key>(std::stoul(rest[1]));
                tc.autoRef = false;
                for (size_t i = 2; i < rest.size(); ++i) tc.intent.targets.push_back(rest[i]);
            } else {
                tc.autoRef = true;
                for (const auto& item : rest) tc.intent.targets.push_back(item);
            }
            gTestCommands.push_back(std::move(tc));
        } catch (...) {
            log("testcmd parse error: " + line);
        }
    }
    std::stable_sort(gTestCommands.begin(), gTestCommands.end(), [](const TestCommand& a, const TestCommand& b) {
        return std::tie(a.frame, a.intent.house, a.intent.sequence) < std::tie(b.frame, b.intent.house, b.intent.sequence);
    });
}

std::vector<hex::Intent> collectCommands(std::int64_t driverFrame) {
    std::vector<hex::Intent> commands;
    std::set<hex::House> seen;
    while (gTestCursor < gTestCommands.size()) {
        const TestCommand& tc = gTestCommands[gTestCursor];
        if (tc.frame < driverFrame) {
            ++gTestCursor; // 暂停或未激活帧的命令不补发
            continue;
        }
        if (tc.frame > driverFrame) break;
        ++gTestCursor;
        if (seen.count(tc.intent.house)) {
            log("cmd rejected frame=" + std::to_string(driverFrame) + " house=" + std::to_string(tc.intent.house) +
                " seq=" + std::to_string(tc.intent.sequence) + " reason=multiple-per-frame");
            continue;
        }
        seen.insert(tc.intent.house);
        hex::Intent it = tc.intent;
        if (it.targetX != -1 || it.targetY != -1) {
            if (it.targetX < 0 || it.targetY < 0 || it.targetX > 32767 || it.targetY > 32767) {
                log("cmd rejected frame=" + std::to_string(driverFrame) + " house=" + std::to_string(it.house) +
                    " seq=" + std::to_string(it.sequence) + " reason=invalid-target x=" + std::to_string(it.targetX) +
                    " y=" + std::to_string(it.targetY));
                continue;
            }
            const CellStruct cell{static_cast<short>(it.targetX), static_cast<short>(it.targetY)};
            if (!inBounds(it.targetX, it.targetY)) {
                log("cmd rejected frame=" + std::to_string(driverFrame) + " house=" + std::to_string(it.house) +
                    " seq=" + std::to_string(it.sequence) + " reason=target-out-of-bounds x=" + std::to_string(it.targetX) +
                    " y=" + std::to_string(it.targetY));
                continue;
            }
        }
        if (tc.autoRef && gDriver && it.house < gHouses.size()) {
            const auto& state = gDriver->current().view(it.house);
            if (!state.queue.empty()) it.token = state.queue.front().id;
            it.version = state.offer.version;
        }
        commands.push_back(std::move(it));
    }
    return commands;
}

void recordFrame(std::int64_t frame, const std::vector<hex::Intent>& commands, const std::vector<hex::Facts>& facts) {
    if (!gRecord.is_open()) return;
    if (!commands.empty()) {
        gRecord << "C " << frame << " " << commands.size();
        for (const auto& c : commands) {
            gRecord << " " << c.house << " " << c.sequence << " " << static_cast<int>(c.op) << " "
                    << c.argument << " " << c.token << " " << c.version << " " << c.targetX << " " << c.targetY << " " << c.targets.size();
            for (const auto& t : c.targets) gRecord << " " << t;
            gRecord << " " << c.targetHouse;
        }
        gRecord << "\n";
    }
    gRecord << "F " << frame << " " << facts.size();
    for (const auto& f : facts) {
        const int mask = (f.nodes[0] ? 1 : 0) | (f.nodes[1] ? 2 : 0) | (f.nodes[2] ? 4 : 0);
        gRecord << " " << (f.active ? 1 : 0) << " " << f.team << " " << f.balance << " " << mask << " " << f.initialBaseKilled << " " << f.losses.size();
        for (const auto& l : f.losses) {
            gRecord << " " << (l.building ? 1 : 0) << " " << l.maximumHealth << " " << l.paid << " "
                    << l.x << " " << l.y << " " << (l.aircraft ? 1 : 0) << " " << (l.fighter ? 1 : 0)
                    << " " << (l.epic ? 1 : 0) << " " << (l.t3 ? 1 : 0) << " "
                    << (l.type.empty() ? std::string("-") : l.type) << " " << l.marchOnly << " " << l.infantry;
        }
        gRecord << " " << f.kills.size();
        for(const auto& k:f.kills)
            gRecord << " " << k.building << " " << k.cost << " " << k.t3 << " " << k.epic
                    << " " << (k.type.empty()?"-":k.type);
        gRecord<<" "<<f.income<<" "<<f.unloads.size();
        for(const auto& u:f.unloads) gRecord<<" "<<u.baseValue<<" "<<u.full<<" "<<u.miner<<" "<<u.loadValue<<" "<<u.mite;
        for(auto* list:{&f.t4Options,&f.mirrorable,&f.copyable}) {
            gRecord<<" "<<list->size();
            for(const auto& id:*list) gRecord<<" "<<id;
        }
        for(auto* set:{&f.fielded,&f.buildable}) {
            gRecord<<" "<<set->size();
            for(const auto& id:*set) gRecord<<" "<<id;
        }
    }
    gRecord << "\n";
    if (gFrames.ticks % 15 == 0) gRecord.flush();
}



hex::Category categoryOf(TechnoTypeClass* type) {
    if (!type) return hex::Category::Other;
    const AbstractType what = type->WhatAmI();
    if (what == AbstractType::InfantryType) return hex::Category::Infantry;
    if (what == AbstractType::UnitType) return hex::Category::Vehicle;
    if (what == AbstractType::BuildingType) {
        auto* b=static_cast<BuildingTypeClass*>(type);
        if(hex::runtime::superIndex(type->ID)>=0) return hex::Category::Superweapon;
        if (isConstructionYard(type->ID)) return hex::Category::Other;
        if(b->Factory==AbstractType::InfantryType || b->Factory==AbstractType::UnitType ||
           b->Factory==AbstractType::AircraftType || b->Helipad) return hex::Category::Production;
        return hex::runtime::fortification(b->IsBaseDefense,b->Wall,b->Gate)
            ? hex::Category::Defense : hex::Category::Building;
    }
    if (what == AbstractType::AircraftType) return hex::Category::Aircraft;
    return hex::Category::Other;
}

// Infantry, land, naval and aircraft lines are independent. Only a paid
// factory object successfully placed on the map advances a line.
static int lineOf(TechnoTypeClass* type) {
    switch(type->WhatAmI()) {
    case AbstractType::InfantryType: return 0;
    case AbstractType::UnitType: return type->Naval?2:1;
    case AbstractType::AircraftType: return 3;
    default: return -1;
    }
}
#include "ProductionTags.inc"

static const TypeTraitsCacheEntry& typeTraitsFor(int seat, TechnoTypeClass* type) {
    auto it = gTypeTraitsCache.find(type);
    if (it != gTypeTraitsCache.end()) return it->second;
    TypeTraitsCacheEntry e;
    e.category = categoryOf(type);
    // productTraits() reads only type-static flags/traits; productTags() touches
    // gHouses solely for epic/ace factory counts (unused by productTraits).
    int safeSeat = seat;
    if (!gHouses.empty()) {
        if (safeSeat < 0 || safeSeat >= static_cast<int>(gHouses.size())) safeSeat = 0;
        if (!gHouses[safeSeat]) safeSeat = 0;
    }
    e.traits = hex::productTraits(e.category, productTags(safeSeat, type));
    const auto ins = gTypeTraitsCache.emplace(type, std::move(e));
    return ins.first->second;
}

#include "StatusFields.inc"
static void cardFlashAt(const CoordStruct& pos,const char* animation,int duration,hex::Key id=0) {
    const auto now=gDriver->current().frame();
    gameCards.combat.add({id,pos.X,pos.Y,pos.Z,now,now+std::max(1,duration),animation});
}
static void cardFlash(CellStruct pos,const char* animation,int duration=22) {
    if(auto* cell=MapClass::Instance.TryGetCellAt(pos)) cardFlashAt(cell->GetCoordsWithBridge(),animation,duration);
}
static int mindEffectivePoints(TechnoClass* u);
static void impactSound(hex::runtime::ImpactSounds& gate,hex::Key id,const CoordStruct& pos,
                        const char* name,const char* fallback) {
    const auto xy=CellClass::Coord2Cell(pos);
    auto* cell=MapClass::Instance.TryGetCellAt(xy);
    if(!cell || cell->IsShrouded() || cell->IsFogged() || !TacticalClass::Instance ||
       !TacticalClass::Instance->CoordsToClient(pos).second ||
       !gate.allow(gDriver->current().frame(),id,xy.X,xy.Y)) return;
    int snd=VocClass::FindIndex(name);
    if(snd<0) snd=VocClass::FindIndex(fallback);
    if(snd>=0 && snd<VocClass::Array.Count) VocClass::PlayAt(snd,pos);
}
// YRpp declares BulletClass::ApplyRadiationToCell as cdecl, but the engine
// function at 0x46ADE0 ends in `ret 0xc` (stdcall). Calling the YRpp wrapper
// from cdecl code emits an extra `add esp,0xc`, drifting the stack on every
// call and corrupting the caller's frame (the RAD_03 crash). Call the engine
// entry directly through a stdcall pointer so the callee cleans the stack.
static void applyRadiation(CellStruct cell,int radius,int amount) {
    using Fn=void(__stdcall*)(CellStruct,int,int);
    static const Fn fn=reinterpret_cast<Fn>(0x46ADE0);
    auto rules=RulesClass::Instance;
    auto* ground=MapClass::Instance.TryGetCellAt(cell);
    if(!rules || !ground || radius<=0) return;
    const int duration=hex::soviet::radiationDuration(amount,rules->RadDurationMultiple,
        rules->RadLevelDelay,rules->RadLightDelay);
    if(!duration) return;
    if(duration==amount*rules->RadDurationMultiple) {fn(cell,radius,amount);return;}
    // A short source must never reactivate a decaying site with zero light steps.
    // Follow ApplyRadiationToCell's creation order without increasing damage.
    if(ground->GetRadSite()) return;
    if(auto* site=GameCreate<RadSiteClass>()) {
        site->SetBaseCell(&cell);
        site->SetSpread(radius);
        site->SetRadLevel(amount);
        site->RadDuration=site->RadTimeLeft=duration;
        site->Activate();
        ground->SetRadSite(site);
    }
}
#include "AlliedCombat.inc"
CellStruct ownerStartCell(HouseClass* owner);
static bool giftUnit(HouseClass*,TechnoTypeClass*,CellStruct,CellStruct*,Mission=Mission::Guard);
#include "SovietWeapons.inc"
#include "SovietSupport.inc"
#include "SovietSilos.inc"
#include "SovietEconomy.inc"
#include "SovietCombat.inc"
#include "SovietImpact.inc"
static void epsilonPower(int,std::string_view,CellStruct,hex::Frame);
#include "AlliedPowers.inc"
#include "AlliedOrders.inc"
static bool drakuvPassengerOpenFire(const TechnoClass* unit);
#include "SuperThor.inc"
#include "Foehn.inc"
#include "FoehnNative.inc"
#include "DrakuvPrison.inc"
#include "Epsilon.inc"
#include "InfiltrationCards.inc"
static void handleProduced(TechnoClass* unit) {
    if(!unit || !unit->Owner || !unit->GetTechnoType() || !gDriver || !gCatalog || gState!=State::Active) return;
    const int seat=seatOf(unit->Owner);
    if(seat<0) return;
    auto* type=unit->GetTechnoType();
    gUnitMods[unit->UniqueID].factoryBorn=true;
    const auto category=categoryOf(type);
    if(unit->Owner->Type && unit->Owner->Type->SideIndex==3 && gUnitMods[unit->UniqueID].foehn.paid)
        foehnProduced(unit,seat,type->ID);
    if(std::string_view(type->ID)=="E2" && alliedSeats[seat].has("HX_S_INF_03"))
        unit->Veterancy.SetElite();
    if(sovietHouses[seat].reserves>gDriver->current().frame() && type->Trainable &&
       (type->WhatAmI()==AbstractType::UnitType || type->WhatAmI()==AbstractType::InfantryType)) {
        const auto& cards=alliedSeats[seat];
        const std::string_view id=type->ID;
        constexpr std::string_view base[]={"E2","FLAKT","HTNK","SCAR","HARV","HTK","JTNK","CTNK","DTRUCK","BGGY","DOG","SUB","DBOAT"};
        if(std::find(std::begin(base),std::end(base),id)!=std::end(base) ||
           (cards.has("HX_S_ELITE_02") && type->TechLevel>=3 && type->TechLevel<=7) ||
           (cards.has("HX_S_ELITE_03") && type->TechLevel>=8 && type->TechLevel<=10))
            unit->Veterancy.SetElite();
    }
    if(std::string_view(type->ID)=="E2") {
        auto& soviet=gUnitMods[unit->UniqueID].soviet;
        if(soviet.conscriptGift) soviet.conscriptGift=false;
        else if(hex::soviet::conscript(sovietHouses[seat].trained,
            alliedSeats[seat].has("HX_S_INF_02"),alliedSeats[seat].has("HX_S_INF_03")))
        {
            if(alliedSeats[seat].has("HX_S_INF_03")) ++sovietHouses[seat].pendingConscripts;
            else giftUnit(unit->Owner,type,unit->GetMapCoords(),nullptr);
        }
    }
    if(std::string_view(type->ID)=="AHVYBOT" || std::string_view(type->ID)=="ABRM")
        log("tank delivered house="+std::to_string(seat)+" model="+type->ID);
    if(unit->WhatAmI()==AbstractType::Infantry && hex::runtime::hero(type->ID) &&
       alliedSeats[seat].has("HX_E_GENE_08") && gUnitMods[unit->UniqueID].foehn.paid &&
       !gUnitMods[unit->UniqueID].epsilon.clone)
        for(auto* vat:unit->Owner->Buildings) if(operational(vat) && epModel(vat)=="NACLON" && vat->IsPowerOnline())
            epsilonWorld.copies.emplace_back(vat->UniqueID,unit->UniqueID);
    const auto traits=hex::productTraits(category,productTags(seat,type));
    for(const auto& g:gDriver->current().view(hex::House(seat)).grants) {
        if(!gCatalog->all().count(g.card)) continue;
        const auto& card=gCatalog->at(g.card);
        if(!hex::runtime::hasCompletionEffect(card)) continue;
        if(!card.target.matches(type->ID,traits)) continue;
        if(card.completeVeteran && type->Trainable && unit->Veterancy.IsRookie()) {
            unit->Veterancy.SetVeteran();
            cardFlash(unit->GetMapCoords(),"VETERAN");
        }
        if(card.id=="HX_EH_TNK_01" && alliedSeats[seat].has("HX_EH_TNK_02")) continue;
        if(card.id=="HX_E_ECO_03" && unit->WhatAmI()==AbstractType::Building) {
            auto* reactor=static_cast<BuildingClass*>(unit);
            for(const auto& model:card.completePassengers) {
                if(unit->Passengers.NumPassengers>=type->Passengers) break;
                auto* passenger=InfantryTypeClass::Find(model.c_str());
                if(auto* rider=passenger?static_cast<FootClass*>(passenger->CreateObject(unit->Owner)):nullptr) {
                    rider->SetLocation(unit->GetCenterCoords());
                    // Mirror native InfantryAbsorb (InfantryClass::Mission_Enter):
                    // mark the rider absorbed and leave Transporter null. A
                    // building reference here would dangle after the reactor is
                    // sold or destroyed and crash the ejected unit's update.
                    rider->Absorbed=true;
                    reactor->Passengers.AddPassenger(rider);
                }
            }
            reactor->Owner->RecheckPower=true;
        }
        if(!card.completePassengers.empty() && (unit->AbstractFlags & AbstractFlags::Foot) != AbstractFlags::None) {
            auto* foot=static_cast<FootClass*>(unit);
            auto* cargo=unit->GetTechnoType();
            int loaded=0;
            for(const auto& model:card.completePassengers) {
                auto* infType=InfantryTypeClass::Find(model.c_str());
                if(!infType || !cargo || cargo->Passengers<=0 || static_cast<TechnoTypeClass*>(infType)->Size>cargo->SizeLimit ||
                   unit->Passengers.NumPassengers>=cargo->Passengers) continue;
                auto* inf=static_cast<FootClass*>(infType->CreateObject(unit->Owner));
                if(!inf) continue;
                inf->SetLocation(unit->GetCenterCoords());
                // Newly created infantry are in limbo and cannot request boarding by radio.
                foot->EnterAsPassenger(inf);
                inf->Transporter=foot;
                if(cargo->OpenTopped) foot->EnteredOpenTopped(inf);
                ++loaded;
            }
            log("preload house="+std::to_string(seat)+" type="+std::string(type->ID)+" loaded="+std::to_string(loaded));
        }
        if(!card.completeFieldKind.empty()) {
            const auto cell=unit->GetMapCoords();
            if(cell.X>=0 && cell.Y>=0 && cell.X<=511 && cell.Y<=511)
                addField(seat,card.completeFieldKind,cell,card.completeFieldRadius,
                         card.completeFieldValueBP,card.completeFieldDuration,card.completeFieldFriendly);
        }
        if(!card.completeUpgrade.empty() && unit->WhatAmI()==AbstractType::Building) {
            auto* host=static_cast<BuildingClass*>(unit);
            auto* upgradeType=BuildingTypeClass::Find(card.completeUpgrade.c_str());
            if(upgradeType && (card.completeUpgrade!="GAPOWRUP" || std::string_view(type->ID)=="GAPOWR")) {
                bool present=false; int slot=-1;
                for(int i=0;i<3;++i) {
                    if(host->Upgrades[i]==upgradeType) present=true;
                    else if(!host->Upgrades[i] && slot<0) slot=i;
                }
                if(!present && slot>=0) {
                    host->Upgrades[slot]=upgradeType;
                    if(host->UpgradeLevel<3) ++host->UpgradeLevel;
                    if(card.completeUpgrade=="GAPOWRUP") {
                        const auto anim=static_cast<BuildingAnimSlot>(slot);
                        host->UpdateAnimations();
                        if(!host->GetAnim(anim))
                            host->PlayAnim("GAPOWR_B",anim,!host->IsGreenHP(),false);
                    }
                    unit->Owner->RecheckPower=true;
                    unit->Owner->RecheckTechTree=true;
                    unit->MarkForRedraw();
                    if(traceEnabled) log("complete upgrade house="+std::to_string(seat)+" host="+std::string(type->ID)+
                        " upgrade="+card.completeUpgrade+" slot="+std::to_string(slot));
                }
            }
        }
        if(traceEnabled) log("complete house="+std::to_string(seat)+" type="+std::string(type->ID)+
            " veteran="+std::to_string(card.completeVeteran)+" field="+card.completeFieldKind);
    }
}

static hex::Stats orderStats(int seat,TechnoTypeClass* type) {
    const int line=lineOf(type);
    return gDriver->current().query(hex::House(seat),categoryOf(type),type->ID,line>=0 ? &gRuns[seat][line] : nullptr,productTags(seat,type));
}
// Same read-only TimeToBuild probe as MOEE ToolTip.cpp, with the actual
// order owner on every peer. No engine objects created or shared types edited.
static int heroBaseFrames(int seat,TechnoTypeClass* type) {
    if(!type || type->WhatAmI()!=AbstractType::InfantryType || seat<0 || seat>=int(gHouses.size())) return 0;
    const std::string_view id=type->ID;
    const auto& cards=alliedSeats[seat];
    if(id=="RHAD") {
        if(cards.has("HX_F_V1P_12")) return unlockCardValue("HX_F_V1P_12",1,1050);
        if(cards.has("HX_ES_RASH_01")) return unlockCardValue("HX_ES_RASH_01",1,1050);
        return 0;
    }
    const char* ref=hex::runtime::heroTimeReference(id);
    if(!ref || !gDriver->current().unlocks(hex::House(seat),type->ID)) return 0;
    auto* model=InfantryTypeClass::Find(ref);
    if(!model) return 0;
    alignas(InfantryClass) unsigned char storage[sizeof(InfantryClass)]{};
    auto* probe=reinterpret_cast<InfantryClass*>(storage);
    const auto vtable=InfantryClass::AbsVTable;
    std::memcpy(storage,&vtable,sizeof(vtable));
    probe->Owner=gHouses[seat];
    probe->Type=model;
    return std::max(54,probe->TimeToBuild());
}
static int aceMultiFactoryBP(int seat,TechnoTypeClass* type) {
    if(!gDriver || !type || seat<0 || seat>=int(gHouses.size())) return 10000;
    const auto tags=productTags(seat,type);
    if(!tags.epic && !tags.ace) return 10000;
    const bool enabled=gDriver->current().query(hex::House(seat),hex::Category::Other).heroEpicMultiFactory;
    return hex::runtime::multiFactorySpeedBP(tags.factories,tags.multipleBP,enabled);
}
static int cardFixedFrames(int seat,TechnoTypeClass* type) {
    const int base=unlockFixedFrames(type);
    return base>0 ? hex::runtime::scaledFixedBudget(base,aceMultiFactoryBP(seat,type)) : 0;
}
static int missionQuoteBP(int,TechnoTypeClass*);
static int timeFactor(int seat,TechnoTypeClass* type,int,int) {
    if(const int quote=missionQuoteBP(seat,type)) return quote;
    if(unlockFixedFrames(type)>0) return 10000;
    if(lineOf(type)>=0) return orderStats(seat,type).buildTimeBP;
    if(type->WhatAmI()!=AbstractType::BuildingType) return 10000;
    const int bp=orderStats(seat,type).buildTimeBP;
    const auto* b=static_cast<BuildingTypeClass*>(type);
    if(hex::runtime::fortification(b->IsBaseDefense,b->Wall,b->Gate))
        return hex::runtime::orderBP(bp,true,gDefenseTest && seat==int(gLocal));
    return bp;
}
static int timeFactor(TechnoTypeClass* type,int defense,int facility) {
    return timeFactor(int(gLocal),type,defense,facility);
}
// Accelerate a fresh step only. The native factory retains completion,
// queue advancement, suspension, cancellation and the final payment.
// 联机时每个客户端对全部席位执行同一套规则，保持锁步一致。
static int missionBuildBP(FactoryClass*,int);
static void applyBuildTime() {
    const auto& session=gDriver->current();
    for(auto* factory:FactoryClass::Array) {
        if(!factory || !factory->Object || factory->IsSuspended || factory->OnHold) continue;
        const int seat=seatOf(factory->Owner);
        if(seat<0) continue;
        auto& stage=factory->Production;
        auto* object=factory->Object;
        auto* type=object->GetTechnoType();
        if(!type || object->Owner!=factory->Owner) continue;
        const auto order = orderStats(seat,type);
        if(!session.matchConfig().campaign && type->WhatAmI()==AbstractType::InfantryType) {
            if(std::string_view(type->ID)=="E2" && alliedSeats[seat].has("HX_S_INF_03"))
                object->Veterancy.SetElite();
            if(hex::runtime::trainVeteran(order.veteranInfantry,type->Trainable,
                object->Veterancy.IsRookie(),stage.Value)) {
                object->Veterancy.SetVeteran();
                if(traceEnabled) log("veteran house="+std::to_string(seat)+" type="+std::string(type->ID)+" id="+std::to_string(object->UniqueID));
            }
        }
        int bp=lineOf(type)>=0 ? order.buildTimeBP : timeFactor(seat,type,0,0);
        bp=missionBuildBP(factory,bp);
        const int heroBase=heroBaseFrames(seat,type);
        const int heroFrames=heroBase>0?std::max(1,int((std::int64_t(heroBase)*bp+5000)/10000)):0;
        const int fixed=heroFrames?heroFrames:cardFixedFrames(seat,type);
        if(fixed>=108) {
            // Distribute the frame budget once across the 54 native payments.
            if(stage.Value>=0 && stage.Value<54 && stage.Timer.IsTicking()) {
                auto it=fixedStepKeys.find(factory->UniqueID);
                if(it==fixedStepKeys.end() || it->second.first!=object->UniqueID || it->second.second!=stage.Value) {
                    stage.Timer.TimeLeft=hex::runtime::fixedStepTimer(fixed,stage.Value);
                    fixedStepKeys[factory->UniqueID]={object->UniqueID,stage.Value};
                }
            }
            continue;
        }
        if(heroFrames && stage.Rate>0)
            bp=std::max(1,int(std::int64_t(heroFrames)*10000/(stage.Rate*54)));
        if(std::string_view(type->ID)=="DIVER" && alliedSeats[seat].has("HX_FH_V1C_06")) {
            auto& f=foehnHouses[seat];
            if(f.diverDue && !f.diverReserved && stage.Value==0 && factory->OriginalBalance>0)
                f.diverReserved=object->UniqueID;
            if(f.diverReserved==object->UniqueID) bp=std::max(1,bp/2);
        }
        if(std::string_view(type->ID)=="HEPH" && alliedSeats[seat].has("HX_EH_HADES_01") && stage.Rate>0) {
            const int budget=hex::runtime::scaledFixedBudget(ep("HX_EH_HADES_01").v2,aceMultiFactoryBP(seat,type));
            bp=std::max(1,int(std::int64_t(budget)*10000/(stage.Rate*54)));
        }
        if(bp==10000 || stage.Rate<=0 || stage.Value<0 || stage.Value>=54 || !stage.Timer.IsTicking() ||
           stage.Timer.TimeLeft!=stage.Rate || stage.Timer.GetTimeLeft()<stage.Rate-1) continue;
        const int start=stage.Value;
        const int end=hex::runtime::prepaidEnd(stage.Rate,start,bp);
        if(end>start) {
            const int old=factory->Balance;
            const int before=traceEnabled?factory->Owner->Available_Money():0;
            const int paid=hex::runtime::prepay(start,end,factory->Balance,
                [&](int progress,int) {
                    stage.Value=progress;
                    return factory->GetCostPerStep();
                },[&](int due) {
                    if(factory->Owner->Available_Money()<due) return false;
                    factory->Owner->TakeMoney(due);
                    return true;
                });
            stage.Value=paid;
            if(paid!=start) {
                factory->IsDifferent=true;
                stage.HasChanged=true;
            }
            if(traceEnabled) log("fast-step house="+std::to_string(seat)+" type="+std::string(type->ID)+" id="+std::to_string(object->UniqueID)+
                " start="+std::to_string(start)+" end="+std::to_string(paid)+
                " walletDelta="+std::to_string(before-factory->Owner->Available_Money())+
                " paid="+std::to_string(old-factory->Balance)+" balance="+std::to_string(factory->Balance));
        }
        const int duration=hex::runtime::stageDuration(stage.Rate,stage.Value,bp);
        const bool fresh=bp>10000
            ? hex::runtime::freshSlowStage(stage.Rate,stage.Timer.TimeLeft,stage.Timer.GetTimeLeft(),duration)
            : hex::runtime::freshStage(stage.Rate,stage.Timer.TimeLeft,stage.Timer.GetTimeLeft(),duration);
        if(!fresh) continue;
        stage.Timer.TimeLeft=duration;
        if(auto it=gOrders.find(object->UniqueID);it!=gOrders.end()) ++it->second.adjustedSteps;
        if(traceEnabled && stage.Value%9==0)
            log("buildtime house="+std::to_string(seat)+" type="+std::string(type->ID)+" base="+std::to_string(stage.Rate)+
                " adjusted="+std::to_string(duration)+" bp="+std::to_string(bp)+
                " stage="+std::to_string(stage.Value)+" frame="+std::to_string(gDriver->current().frame()));
    }
}

CellStruct ownerStartCell(HouseClass* owner) {
    if (ScenarioClass::Instance && owner) {
        const int pos = owner->GetSpawnPosition();
        if (pos >= 0 && pos < 8) {
            const CellStruct c = ScenarioClass::Instance->HouseHomeCells[pos];
            if ((c.X != 0 || c.Y != 0) && inBounds(c.X, c.Y)) return c;
        }
    }
    if (owner) {
        for (BuildingClass* b : BuildingClass::Array) {
            if (!b || !b->IsAlive || b->Owner != owner) continue;
            CellStruct c{0, 0};
            if (CellClass* at = MapClass::Instance.TryGetCellAt(b->GetCoords())) c = at->MapCoords;
            if (inBounds(c.X, c.Y)) return c;
        }
        for (UnitClass* u : UnitClass::Array) {
            if (!u || !u->IsAlive || u->Owner != owner) continue;
            CellStruct c{0, 0};
            if (CellClass* at = MapClass::Instance.TryGetCellAt(u->GetCoords())) c = at->MapCoords;
            if (inBounds(c.X, c.Y)) return c;
        }
    }
    const RectangleStruct& rect = MapClass::Instance.MapRect;
    return CellStruct{static_cast<short>(rect.X + (rect.Width > 0 ? rect.Width / 2 : 0)),
                      static_cast<short>(rect.Y + (rect.Height > 0 ? rect.Height / 2 : 0))};
}

// Observe the factory object, never the queue's preview price. A cancelled
// object never reaches the map. Free spawns have no paid order.
void observeFactories() {
    for(auto* f:FactoryClass::Array) {
        if(!f || !f->Object || seatOf(f->Owner)<0 || f->Object->Owner!=f->Owner) continue;
        const auto kind=f->Object->WhatAmI();
        if(kind==AbstractType::Building || kind==AbstractType::Unit || kind==AbstractType::Infantry || kind==AbstractType::Aircraft)
            gOrders[f->Object->UniqueID].observe(f->OriginalBalance>0?f->OriginalBalance:f->Balance,
                gDriver->current().frame());
    }
}
// Deployment and packing replace the object. Follow the same owner's
// replacement at the last footprint, preserving the native prerequisite chain.
static void trackCapturedBases() {
    for(auto& base:capturedBases) {
        auto* house=gHouses[base.seat];
        if(auto* t=findLive(base.id)) {
            if(t->Owner!=house) {base.missing=10;continue;}
            base.last=CellClass::Coord2Cell(t->GetCenterCoords());
            base.missing=0;
            continue;
        }
        ++base.missing;
        auto* cell=MapClass::Instance.TryGetCellAt(base.last);
        if(!cell) continue;
        if(base.yard) {
            for(auto* u:UnitClass::Array) if(usable(u) && u->Owner==house &&
               std::string_view(u->Type->ID)==base.origin->vehicle && around(base.last,u->GetMapCoords(),1)) {
                base.id=u->UniqueID; base.yard=false; base.missing=0; break;
            }
            continue;
        }
        auto* b=cell->GetBuilding();
        if(!b || !b->Type || b->Owner!=house || std::string_view(b->Type->ID)!=base.origin->yard) continue;
        const int country=HouseTypeClass::FindIndexOfName(base.origin->country);
        if(country<0 || country>=32) continue;
        b->OwnerCountryIndex=country;
        house->RecheckTechTree=true;
        base.id=b->UniqueID; base.yard=true; base.missing=0;
        log("captured yard="+std::string(b->Type->ID)+" origin="+base.origin->country);
    }
    std::erase_if(capturedBases,[](const auto& b){return b.missing>8;});
}
// Temporary SW.Warhead override scoped strictly to the synchronous GenericWarhead call.
// GenericWarhead applies Ares AttachEffects before DamageArea, so we wrap the GenericWarhead
// vtable slot itself in RAII instead of relying on SuperClass::Launch epilogues (Ares custom
// Type>=12 returns 0x6CDE40 directly and skips any hook at 0x6CDE3A).
struct PainterWarheadSwap { void* extData; WarheadTypeClass* original; };
static std::vector<PainterWarheadSwap> painterWarheadSwaps;
static void* painterSuperExtData(SuperWeaponTypeClass* type) {
    if(!type) return nullptr;
    const unsigned long ares=reinterpret_cast<unsigned long>(GetModuleHandleW(L"Ares.dll"));
    if(!ares) return nullptr;
    using LookupFn=void* (__thiscall*)(void*,const void*);
    auto lookup=reinterpret_cast<LookupFn>(ares+0x57C70);
    return lookup(reinterpret_cast<void*>(ares+0xC1C54),type);
}
static void restorePainterWarheadSwaps() {
    for(auto it=painterWarheadSwaps.rbegin();it!=painterWarheadSwaps.rend();++it) {
        if(it->extData) {
            auto* slot=reinterpret_cast<WarheadTypeClass**>(static_cast<char*>(it->extData)+0x244);
            *slot=it->original;
        }
    }
    painterWarheadSwaps.clear();
}
struct PhaseJob {
    hex::Key ownerId=0;         // shooter TechnoClass UniqueID (may die before safe point)
    int seat=-1;                // shooter house seat for card ownership & fallback source house
    int finalDamage=0;          // post-armor and post-modifier damage for a single replay
    WarheadTypeClass* warhead=nullptr;
};
static std::map<hex::Key,PhaseJob> phaseJobs;                 // victim ID -> pending held-lethal job
// Only one synthetic beam can be running inside the synchronous native update.
static TemporalClass* activePhaseBeam=nullptr;
static hex::runtime::PhaseRemoval* activePhaseRemoval=nullptr;
static std::set<TemporalClass*> phaseOwnedBeams;
void applyStatsToEngine() {
    if (!gDriver) return;
    const auto& session = gDriver->current();
    std::array<int,8> flatMiner{}, hoverExtra{};
    bool limitsChanged=false;
    for(size_t h=0;h<gHouses.size() && h<8;++h) {
        const auto seat=hex::House(h);
        const int drain=session.query(seat,hex::Category::Building).powerDrainBP;
        const int superDrain=session.query(seat,hex::Category::Superweapon).powerDrainBP;
        if(drain!=gDrainBP[h] || superDrain!=gSuperDrain[h]) {
            gDrainBP[h]=drain;
            gSuperDrain[h]=superDrain;
            gHouses[h]->RecheckPower=true;
            log("power house="+std::to_string(h)+" drainBP="+std::to_string(drain)+" superBP="+std::to_string(superDrain));
        }
        gAmmo[h]=session.query(seat,hex::Category::Other);
        const auto limits=session.query(seat,hex::Category::Epic);
        if(gSteel[h]!=limits.productionLimitOne || gBehemothBonus[h]!=limits.buildLimitBonus) {
            gSteel[h]=limits.productionLimitOne;
            gBehemothBonus[h]=limits.buildLimitBonus;
            limitsChanged=true;
            gHouses[h]->RecheckTechTree=true;
            log("production limits house="+std::to_string(h)+" steel="+std::to_string(gSteel[h])+" epic="+std::to_string(gBehemothBonus[h]));
        }
        flatMiner[h]=session.query(seat,hex::Category::Harvester).speedFlat;
        hoverExtra[h]=session.query(seat,hex::Category::Amphibious).speedBP-10000;
    }
    if(limitsChanged) Research::Detail::installBuildLimitChecks();
    gCombatMods=false;
    gCryoSeats=0;
#if defined(HEX_GAP_DIAG) || defined(HEX_MOUNT_SUMMARY)
    checkMountCards=true;
#endif
    bool hasAuras=false;
    for(size_t h=0;h<gHouses.size();++h) {
        auto& active=alliedSeats[h].cards;
        const bool hadBioPower=active.count("HX_E_ECO_03")!=0;
        gAlliedCardHash[h].ready=false;
        active.clear();
        if(!session.view(hex::House(h)).tactics.empty()) gCombatMods=true;
        for(const auto& g:session.view(hex::House(h)).grants) {
            if(g.card.compare(0,5,"HX_U_")!=0) active.insert(g.card);
            const auto& card=gCatalog->at(g.card);
            gCombatMods |= hex::runtime::changesDamage(card) || !active.empty();
            hasAuras |= card.auraRadius>0;
            if(card.cryo.active()) gCryoSeats|=1u<<h;
        }
        if(hadBioPower!=(active.count("HX_E_ECO_03")!=0)) gHouses[h]->RecheckPower=true;
        alliedSeats[h].hasMountRules = hasMountRules(active);
        rebuildAlliedCardHash(h, active);
    }
#if defined(HEX_GAP_DIAG) || defined(HEX_MOUNT_SUMMARY)
    // Same condition as alliedMount, over every seat. Never cache a weapon or owner.
    checkMountCards=gOnline || std::any_of(std::begin(alliedSeats),std::end(alliedSeats),
        [](const AlliedSeat& seat) { return seat.hasMountRules && !seat.cards.empty(); });
#endif
    for(auto& entry:gUnitMods) {
        entry.second.haste=0;
        entry.second.visited=false;
    }
    updateSovietHouses();
    trackCapturedBases();
    updateFreeze(session.frame());
    reloadEagles();
    restorePainterWarheadSwaps();
    processPhaseErasureJobs(session.frame());
    resolveNorioClouds(session.frame());
        resolveTruckBombs(session.frame());
        processPowers(session.frame());
        resolveMindPaybackJobs();
        sovietTick(session.frame());
        processArmedPassengers(session.frame());
        processIvanChains(session.frame());
    foehnTick(session.frame());
    epsilonTick(session.frame());
    infiltrationGlobalTick(session.frame());
    alliedOrders();
    observeFactories();
    applyStatusFields(session.frame(),hasAuras);
    std::vector<hex::Key> produced,riderHosts;
    std::vector<std::pair<hex::Key,int>> vultureBombs;
    auto seen=[](hex::Key id) {
        auto it=gUnitMods.find(id);
        return it!=gUnitMods.end() && it->second.visited;
    };
    // O(1) HouseClass* -> seat lookup, rebuilt each frame (array count is tiny).
    std::unordered_map<const HouseClass*, int> seatByHouse;
    seatByHouse.reserve(gHouses.size());
    for (size_t i = 0; i < gHouses.size(); ++i) seatByHouse[gHouses[i]] = int(i);
    hex::runtime::FrameTypeCache queryCache(gHouses.size());
    std::array<int,8> tacticB05{},tacticB04{},tacticB02{};
    for(size_t h=0;h<gHouses.size() && h<8;++h) {
        tacticB05[h]=tacticBonus(int(h),"B05");
        tacticB04[h]=tacticBonus(int(h),"B04");
        tacticB02[h]=tacticBonus(int(h),"B02");
    }
    for (TechnoClass* unit : TechnoClass::Array) {
        if (!unit || !unit->IsAlive || !unit->Owner) continue;
        auto seatIt = seatByHouse.find(unit->Owner);
        if (seatIt == seatByHouse.end()) continue;
        const int mapped = seatIt->second;
        TechnoTypeClass* type = unit->GetTechnoType();
        if (!type) continue;
        const int strength = type->Strength;
        if (strength <= 0) continue;
        const auto& base=queryCache.get(mapped,type,[&] {
            const auto category=categoryOf(type);
            return hex::runtime::FrameTypeCache::Entry{category,
                session.query(hex::House(mapped),category,type->ID,nullptr,productTags(mapped,type))};
        });
        const auto category=base.category;
        hex::Stats stats=base.stats;
        if(std::string_view(type->ID)=="PROME" && alliedSeats[mapped].has("HX_FL_V1P_09")) {
            if(auto it=gEffectMods.find(unit->UniqueID);it!=gEffectMods.end()) {
                auto& mod=it->second;
                mod.speedBP=std::max(10000,mod.speedBP);mod.firepowerBP=std::max(10000,mod.firepowerBP);
                mod.damageDealtBP=std::max(10000,mod.damageDealtBP);mod.damageTakenBP=std::min(10000,mod.damageTakenBP);
            }
        }
        const auto& effectMods=effectModsFor(unit->UniqueID);
        if(effectMods.speedBP!=10000) stats.speedBP=int(std::int64_t(stats.speedBP)*effectMods.speedBP/10000);
        if(effectMods.firepowerBP!=10000) stats.firepowerBP=int(std::int64_t(stats.firepowerBP)*effectMods.firepowerBP/10000);
        if(type->WhatAmI()==AbstractType::BuildingType) {
            auto order=gOrders.find(unit->UniqueID);
            if(order!=gOrders.end() && operational(static_cast<BuildingClass*>(unit)))
                order->second.deploy(session.frame(),true,0);
        }
        auto& mods = gUnitMods[unit->UniqueID];
        if(mods.foehn.seat>=0 && mods.foehn.seat!=mapped) mods.foehn={};
        if(!unit->Berzerk) mods.foehn.confusedBy=-1;
        if(unit->WhatAmI()==AbstractType::Building &&
           (mods.foehn.noRepair || mods.foehn.blockRepair>session.frame()))
        {
            static_cast<BuildingClass*>(unit)->IsBeingRepaired=false;
            const auto hp=UnitHealth::read(unit);
            auto& cap=mods.foehn.repairCap;
            if(cap && hp.current>cap) UnitHealth::heal(unit,cap);
            else cap=hp.current;
        } else mods.foehn.repairCap=0;
        if(mods.landingBoost && !unit->HasParachute && usable(unit)) {
            mods.landingBoost=false;
            addStatus(unit,mapped,"firepower",13000,225);
        }
        mods.arrows={};
        mods.arrows.include(effectMods.speedBP,effectMods.firepowerBP,effectMods.damageTakenBP,effectMods.damageDealtBP);
        const int beforeFire=stats.firepowerBP;
        const bool stopped=timeStopped(unit);
        if(!stopped) {
            alliedUnit(unit,type,stats,mods,session.frame());
            sovietUnit(unit,mapped,type->ID,stats,mods,session.frame(),vultureBombs);
            if(unit->Owner->Type && unit->Owner->Type->SideIndex==3)
                foehnUnit(unit,mapped,type->ID,stats,mods,session.frame());
            if(epsilonWorld.active) epsilonUnit(unit,mapped,type->ID,stats,mods,session.frame());
            else {
                epStillStealth(unit,mapped,mods.epsilon,session.frame());
                epFields(unit,mapped,type->ID,mods.epsilon,stats,session.frame());
            }
        }
        infiltrationModifyStats(unit,type,stats);
        mods.arrows.fireUp|=stats.firepowerBP>beforeFire;
        mods.arrows.fireDown|=stats.firepowerBP<beforeFire;
        int flat=stats.speedFlat,extra=0;
        if(category==hex::Category::Vehicle) {
            if(static_cast<UnitTypeClass*>(type)->Harvester) flat+=flatMiner[mapped];
            if(hex::runtime::transport(type->ID)) extra=hoverExtra[mapped];
        }
        if(lineOf(type)>=0) {
            const auto id=unit->UniqueID;
            if(auto it=gOrders.find(id);it!=gOrders.end()) {
                auto& order=it->second;
                const bool ground=category!=hex::Category::Aircraft && !type->Naval && !type->BalloonHover && !type->ConsideredAircraft && !type->JumpJet;
                if(order.deploy(session.frame(),unit->IsOnMap && !unit->InLimbo && unit->Health>0,
                    ground?stats.rapidDeployFrames:0)) {
                    if(order.price>0) mods.foehn.paid=true;
                    produced.push_back(id);
                    auto& run=gRuns[mapped][lineOf(type)];
                    const bool combat=category==hex::Category::Vehicle && unit->IsArmed() &&
                        !static_cast<UnitTypeClass*>(type)->Harvester;
                    if(order.price>0) {
                        run.finish(type->ID,combat);
                        if(mapped==int(gLocal) && category==hex::Category::Vehicle && gameCards.batchActive) {
                            const auto bp=orderStats(mapped,type).buildTimeBP;
                            if(gameCards.batchLogs<120) {
                                ++gameCards.batchLogs;
                                log("batch delivered type="+std::string(type->ID)+" id="+std::to_string(id)+
                                    " paid="+std::to_string(order.price)+" combat="+std::to_string(combat)+
                                    " frame="+std::to_string(session.frame())+" elapsed="+std::to_string(session.frame()-order.started)+
                                    " adjustedSteps="+std::to_string(order.adjustedSteps)+" batch="+std::to_string(run.batch)+
                                    " nextBP="+std::to_string(bp));
                            }
                            if(run.batch==3) {
                                gameCards.noteLine=lineOf(type);
                                const auto pct=gCatalog->at("HX_U_STR_08").base.v1/100;
                                gameCards.batchNote=std::string(type->ID)+"  批次生产就绪  ·  下一辆工时 −"+std::to_string(pct)+"%";
                                gameCards.noteUntil=session.frame()+60;
                            } else if(gameCards.noteLine==lineOf(type))
                                gameCards.noteUntil=0;
                        }
                        if(mapped==int(gLocal)) {
                            auto* tip=CCToolTip::Instance;
                            if(tip && tip->IsActive && tip->CurrentToolTip && SidebarClass::Instance.ActiveTabIndex>=2) {
                                tip->FullRedraw=true;
                                tip->MarkToRedraw(tip->CurrentToolTipData);
                            }
                        }
                        if(gameCards.quota[mapped]>0 && (gameCards.reverseId[mapped]==type->ID || gameCards.reverseId2[mapped]==type->ID)) {
                            --gameCards.quota[mapped];
                            unit->Owner->RecheckTechTree=true;
                            log("reverse house="+std::to_string(mapped)+" remaining="+std::to_string(gameCards.quota[mapped]));
                        }
                    }
                    if(mapped==int(gLocal) && category==hex::Category::Infantry && gameCards.infantryOrders<20 &&
                       order.price>0 && order.adjustedSteps>0) {
                        ++gameCards.infantryOrders;
                        log("infantry delivered type="+std::string(type->ID)+" paid="+std::to_string(order.price)+
                            " elapsed="+std::to_string(session.frame()-order.started)+
                            " adjustedSteps="+std::to_string(order.adjustedSteps));
                    }
                    if(traceEnabled) log("factory delivered house="+std::to_string(mapped)+" type="+std::string(type->ID)+" id="+std::to_string(id)+
                        " paid="+std::to_string(order.price)+" until="+std::to_string(order.until)+
                        " streak="+std::to_string(run.completed)+" batch="+std::to_string(run.batch));
                }
                if(order.delivered && session.frame()<order.until) {
                    extra+=stats.rapidDeployBP;
                    mods.arrows.speedUp|=stats.rapidDeployBP>0;
                }
            }
            stats.speedBP=hex::runtime::speedBP(stats.speedBP,flat,extra,type->Speed);
            if(std::string_view(type->ID)=="URAGAN" && alliedSeats[mapped].has("HX_FL_V1P_12")) stats.speedBP*=3;
            if(mapped==int(gLocal) && flat && gameCards.minerSamples.insert(std::string(type->ID)+":"+std::to_string(flat)).second)
                log("logistics type="+std::string(type->ID)+" native="+std::to_string(type->Speed)+
                    " base="+std::to_string(hex::runtime::rulesSpeed(type->Speed))+" flat="+std::to_string(flat)+
                    " totalBP="+std::to_string(stats.speedBP));
        }
        // 最大生命：经 Starfall UnitHealth 池换算，按原生命比例限制在存活范围
        if(category==hex::Category::Defense) {
            const int bonus=mapped<8?tacticB05[mapped]:tacticBonus(mapped,"B05");
            if(bonus>0) stats.healthBP += bonus*100;
        }
        const int baseStrength=std::string_view(type->ID)=="HEPH" && alliedSeats[mapped].has("HX_EH_HADES_01")?
            ep("HX_EH_HADES_01").v1:mods.campaign?1500:strength;
        const int targetMax = std::string_view(type->ID)=="NADIST" && alliedSeats[mapped].has("HX_USR_ANTI_01")
            ? std::max(1,gCatalog->at("HX_USR_ANTI_01").base.v1)
            : std::max(1, int(std::int64_t(baseStrength) * stats.healthBP / 10000));
        auto poolIt = UnitHealth::pools.find(unit->UniqueID);
        const int oldMax = poolIt != UnitHealth::pools.end() ? poolIt->second.maximum : strength;
        if (targetMax != oldMax || (poolIt == UnitHealth::pools.end() && targetMax != strength)) {
            int current = unit->Health;
            if (poolIt != UnitHealth::pools.end()) {
                poolIt->second.sync(unit, strength);
                current = poolIt->second.current;
            }
            const int scaled = current <= 0 ? 0 :
                static_cast<int>(std::clamp<std::int64_t>(std::int64_t(current) * targetMax / oldMax, 1, targetMax));
            if (targetMax == strength) {
                if (poolIt != UnitHealth::pools.end()) UnitHealth::pools.erase(poolIt);
                unit->Health = unit->EstimatedHealth = scaled;
            } else {
                auto& p = UnitHealth::pools[unit->UniqueID];
                p.base = strength;
                p.maximum = targetMax;
                p.set(unit, scaled);
            }
            if (gStatLogCount < 20) {
                ++gStatLogCount;
                log("health type=" + std::string(type->ID ? type->ID : "?") + " unit=" + std::to_string(unit->UniqueID) +
                    " max=" + std::to_string(oldMax) + "->" + std::to_string(targetMax) +
                    " current=" + std::to_string(scaled));
            }
        }
        // 补位战术 B04：己方步兵低于半血立即回复 X% 最大生命，每单位 120 秒一次。
        if(category==hex::Category::Infantry) {
            const int heal=mapped<8?tacticB04[mapped]:tacticBonus(mapped,"B04");
            if(heal>0) {
                const auto hp=UnitHealth::read(unit);
                if(hp.current*2<hp.maximum && session.frame()>=mods.tacticHealReady) {
                    healBy(unit,std::max(1,hp.maximum*heal/100));
                    mods.tacticHealReady=session.frame()+120*hex::TicksPerSecond;
                }
            }
        }
        // 补位战术 B02：非建筑单位脱战 30 秒后每 30 秒回复 X% 最大生命，受击重置。
        if(unit->WhatAmI()!=AbstractType::Building) {
            const int heal=mapped<8?tacticB02[mapped]:tacticBonus(mapped,"B02");
            if(heal>0) {
                const auto now=session.frame();
                if(!mods.tacticHealNext) mods.tacticHealNext=now+30*hex::TicksPerSecond;
                if(now>=mods.tacticHealNext) {
                    const auto hp=UnitHealth::read(unit);
                    if(hp.current<hp.maximum) healBy(unit,std::max(1,hp.maximum*heal/100));
                    mods.tacticHealNext=now+30*hex::TicksPerSecond;
                }
            }
        }
        // 火力与移速：原生单位倍率字段（与 Starfall 被动属性修饰同一入口）
        if(!stopped) updateFieldUnit(unit,type,stats,mods,session.frame());
        if(std::string_view(type->ID)=="PROME" && alliedSeats[mapped].has("HX_FL_V1P_09")) {
            stats.speedBP=std::max(stats.speedBP,10000);
            stats.firepowerBP=std::max(stats.firepowerBP,10000);
            mods.invertedUntil=mods.weakenedUntil=mods.markedUntil=mods.paintEnd=mods.noHeal=0;
            mods.rootedUntil=mods.frozenUntil=mods.glacialEnd=mods.domeUntil=0;
            mods.foehn.silenced=0;mods.foehn.marks.fill(0);
            mods.weakened=mods.painted=false;
            if(unit->ArmorMultiplier<1.0) unit->ArmorMultiplier=1.0;
        }
        const double fireFactor = stats.firepowerBP / 10000.0;
        if (!mods.fireInit) {
            mods.fireBase = mods.fireLast = unit->FirepowerMultiplier;
            mods.fireInit = true;
        } else if (unit->FirepowerMultiplier != mods.fireLast) {
            mods.fireBase = unit->FirepowerMultiplier;
        }
        double inversion=1.0;
        if(mods.invertedUntil>session.frame())
            inversion=mods.fireBase<0 ? mods.invertPercent/50.0 : -mods.invertPercent/100.0;
        const bool resistant=std::string_view(type->ID)=="PROME" && alliedSeats[mapped].has("HX_FL_V1P_09");
        unit->FirepowerMultiplier = (resistant?std::max(1.0,mods.fireBase):mods.fireBase) * fireFactor * inversion;
        mods.fireLast = unit->FirepowerMultiplier;
        if ((stats.firepowerBP != 10000 || stats.speedBP != 10000) && gStatLogCount < 20) {
            ++gStatLogCount;
            log("stat type=" + std::string(type->ID ? type->ID : "?") + " unit=" + std::to_string(unit->UniqueID) +
                " fire=" + std::to_string(mods.fireBase) + "->" + std::to_string(unit->FirepowerMultiplier) +
                " fireBP=" + std::to_string(stats.firepowerBP) + " speedBP=" + std::to_string(stats.speedBP));
        }
        if ((unit->AbstractFlags & AbstractFlags::Foot) != AbstractFlags::None) {
            auto* foot = static_cast<FootClass*>(unit);
            const double speedFactor = stats.speedBP / 10000.0;
            if (!mods.speedInit) {
                mods.speedBase = mods.speedLast = foot->SpeedMultiplier;
                mods.speedInit = true;
            } else if (foot->SpeedMultiplier != mods.speedLast) {
                mods.speedBase = foot->SpeedMultiplier;
            }
            foot->SpeedMultiplier = session.frame()<std::max(mods.rootedUntil,mods.frozenUntil)?0.0:(resistant?std::max(1.0,mods.speedBase):mods.speedBase) * speedFactor;
            if(mods.glacialEnd>session.frame()) foot->SpeedMultiplier=mods.glacialTier==3?0.25:0.0;
            else if(mods.immune>session.frame() || mods.boostEnd>session.frame() ||
                    (std::string_view(type->ID)=="DRON" && alliedSeats[mapped].has("HX_S_TER_02")) ||
                    (std::string_view(type->ID)=="KTNK" && alliedSeats[mapped].has("HX_PA_ART_02")))
                foot->SpeedMultiplier=std::max(1.0,foot->SpeedMultiplier);
            if(mods.domeUntil>session.frame()) foot->SpeedMultiplier=0;
            if(mods.immune>session.frame()) {
                mods.glacialEnd=mods.frozenUntil=mods.rootedUntil=mods.domeUntil=0;
                foot->SpeedMultiplier=std::max(1.0,foot->SpeedMultiplier);
            }
            // Storm is a self-imposed cast lock, independent of removable roots.
            // Clear existing paths and moves issued mid-cast, after all speed bonuses.
            if(!stopped && hex::epsilon::omegaStormHolding(usable(unit),session.frame(),mods.epsilon.stormEnd) &&
               epModel(unit)=="LIBRA") {
                if(foot->Destination || (foot->Locomotor && foot->Locomotor->Is_Moving())) {
                    foot->SetDestination(nullptr,true);
                    foot->StopMoving();
                }
                foot->SpeedMultiplier=0;
            }
            if(mods.foehn.maintenance) foot->SpeedMultiplier=0;
            if(mods.foehn.seat==mapped)
                foot->SpeedMultiplier=hex::foehn::corridorSpeed(foot->SpeedMultiplier,mods.foehn.inCorridor);
            mods.speedLast = foot->SpeedMultiplier;
        }
        if(!stopped) infiltrationUnitTick(unit,mapped,type,mods,session.frame());
        if(unit->Passengers.NumPassengers==2 && isIFV(type->ID) && nativeRider(unit))
            riderHosts.push_back(unit->UniqueID);
        mods.visited=true;
    }
    for(auto id:produced) if(auto* unit=findLive(id)) {
        handleProduced(unit);
        if(unit->WhatAmI()==AbstractType::Infantry && gUnitMods[id].foehn.paid &&
           alliedFor(unit->Owner).has("HX_F_V1P_02")) {
            if(auto* form=foehnForm(unit->GetTechnoType()->ID,false)) {
                auto* type=InfantryTypeClass::Find(form);
                // Resolve the paid product before its first walking update.
                // Preserve the native exit vector, mission, rally and order ID.
                if(type && !Research::Detail::Runtime::transformUnit(unit,type))
                    log(std::string("barracks: cannot equip ")+form);
            }
        }
    }
    for(auto id:riderHosts) if(auto* host=findLive(id)) fireRider(host,session.frame());
    for(auto [id,seat]:vultureBombs) releaseVultureBomb(id,seat);
    for(auto it=gOrders.begin();it!=gOrders.end();) {
        if(!seen(it->first) && (!it->second.queued || session.frame()-it->second.observed>90))
            it=gOrders.erase(it);
        else ++it;
    }
    for(auto it=passengerShotUntil.begin();it!=passengerShotUntil.end();) {
        if(it->second<session.frame() || !seen(it->first.first)) it=passengerShotUntil.erase(it);
        else ++it;
    }
    for (auto it = gUnitMods.begin(); it != gUnitMods.end(); ) {
        if (!it->second.visited) it = gUnitMods.erase(it);
        else ++it;
    }
}

CellStruct reconCenter(const hex::Recon& rc, HouseClass* owner, bool& usedDefault) {
    usedDefault = false;
    if (rc.sector >= 0 && rc.x >= 0 && rc.y >= 0)
        return CellStruct{static_cast<short>(rc.x), static_cast<short>(rc.y)};
    const CellStruct start = ownerStartCell(owner);
    if (rc.sector < 0) return start;
    usedDefault = true;
    static constexpr int dxs[8] = {0, 1, 1, 1, 0, -1, -1, -1};
    static constexpr int dys[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
    const int dir = std::clamp(rc.sector, 0, 7);
    CellStruct best = start;
    for (int step = 1; step <= 256; ++step) {
        const CellStruct c{static_cast<short>(start.X + dxs[dir] * step), static_cast<short>(start.Y + dys[dir] * step)};
        if (!inBounds(c.X, c.Y)) break;
        best = c;
    }
    return best;
}

#include "hex/starfall/Vision.inc"

void applyRecon(std::int64_t frame, const hex::Report& report) {
    for (const auto& rc : report.recon) {
        if (rc.house >= gHouses.size() || !gHouses[rc.house]) {
            log("recon rejected frame=" + std::to_string(frame) + " house=" + std::to_string(rc.house) + " reason=invalid-house");
            continue;
        }
        HouseClass* owner = gHouses[rc.house];
        bool usedDefault = false;
        const bool explicitTarget = rc.sector >= 0 && rc.x >= 0 && rc.y >= 0;
        const CellStruct centerCell = reconCenter(rc, owner, usedDefault);
        if (!inBounds(centerCell.X, centerCell.Y)) {
            std::ostringstream s;
            s << "recon rejected frame=" << frame << " house=" << rc.house << " sector=" << rc.sector
              << " target=" << rc.x << "," << rc.y << " reason=target-out-of-bounds";
            log(s.str());
            continue;
        }
        ActiveRecon spot{int(rc.house),rc.sector,centerCell.X,centerCell.Y,rc.radius,frame+rc.frames,frame+15};
        refreshRecon(spot,frame,true);
        gActiveRecon.push_back(spot);
        std::ostringstream s;
        s << "recon frame=" << frame << " house=" << rc.house << " sector=" << rc.sector
          << " radius=" << rc.radius << " frames=" << rc.frames << " center=" << centerCell.X << "," << centerCell.Y
          << " target=" << (explicitTarget ? (std::to_string(rc.x) + "," + std::to_string(rc.y)) : std::string("-"))
          << " default=" << (usedDefault ? 1 : 0) << " result=scheduled";
        log(s.str());
    }
}

void logQueryCache(std::int64_t frame) {
    if (!gLogEnabled || !gDriver) return;
    const auto& session = gDriver->current();
    for (size_t h = 0; h < gHouses.size() && h < 8; ++h) {
        const auto& st = session.view(hex::House(h));
        const std::uint32_t sig = static_cast<std::uint32_t>(st.grants.size()) ^
            (static_cast<std::uint32_t>(st.queue.size()) << 8) ^
            (static_cast<std::uint32_t>(st.offer.version) << 16) ^ (st.used << 24);
        if (sig == gQueryState[h]) continue;
        gQueryState[h] = sig;
        const auto inf = session.query(hex::House(h), hex::Category::Infantry);
        const auto veh = session.query(hex::House(h), hex::Category::Vehicle);
        const auto oth = session.query(hex::House(h), hex::Category::Other);
        const auto def = session.query(hex::House(h), hex::Category::Defense);
        std::ostringstream s;
        s << "query frame=" << frame << " house=" << h
          << " inf.price=" << inf.priceBP << " inf.health=" << inf.healthBP
          << " veh.price=" << veh.priceBP << " veh.health=" << veh.healthBP
          << " veh.speed=" << veh.speedBP << " veh.fire=" << veh.firepowerBP << " veh.time=" << veh.buildTimeBP
          << " def.time=" << def.buildTimeBP << " def.health=" << def.healthBP
          << " def.fire=" << def.firepowerBP << " oth.price=" << oth.priceBP;
        log(s.str());
    }
}

bool placeVehicle(const hex::Event& event) {
    auto* owner=gHouses[event.house];
    const char* id=hex::runtime::foreignVehicle(owner->Type->SideIndex,event.value);
    auto* type=id?UnitTypeClass::Find(id):nullptr;
    if(!type) return false;
    const auto home=ownerStartCell(owner);
    auto& map=MapClass::Instance;
    for(int r=1;r<=16;++r) for(int dy=-r;dy<=r;++dy) for(int dx=-r;dx<=r;++dx) {
        if(std::max(std::abs(dx),std::abs(dy))!=r) continue;
        CellStruct pos{short(home.X+dx),short(home.Y+dy)};
        if(!map.IsWithinUsableArea(pos,false)) continue;
        auto* cell=map.TryGetCellAt(pos);
        if(!cell || cell->GetBuilding() || cell->GetContent() || cell->ContainsBridge() ||
           !cell->IsClearToMove(type->SpeedType,false,false,-1,MovementZone::Normal,-1,false)) continue;
        auto* unit=static_cast<UnitClass*>(type->CreateObject(owner));
        if(!unit) return false;
        if(!unit->Unlimbo(cell->GetCoordsWithBridge(),DirType::North)) {
            unit->UnInit();
            return false;
        }
        unit->QueueMission(Mission::Guard,false);
        owner->RecheckTechTree=true;
        for(const auto& origin:hex::runtime::capturedOrigins)
            if(std::string_view(id)==origin.vehicle)
                capturedBases.push_back({unit->UniqueID,int(event.house),&origin,pos});
        log("applied vehicle="+std::string(id)+" object="+std::to_string(unit->UniqueID));
        return true;
    }
    return false;
}

#include "FieldEvents.inc"
#include "AlliedLoss.inc"
struct EngineWorldPort final : hex::WorldPort {
    std::vector<hex::Facts> read(hex::Frame) const override {
        return gFrameFacts;
    }
    bool tryCommit(hex::Frame frame, const hex::Report& report) override {
        auto reject=[&](hex::House seat,const char* reason) {
            rejectedSeat=seat;
            logError("reject seat="+std::to_string(seat)+" reason="+reason);
            return false;
        };
        hex::House bad=static_cast<hex::House>(gHouses.size());
        if(!hex::runtime::supportedBatch(report,gHouses.size(),&bad)) return reject(bad,"unsupported-batch");
        for(const auto& r:report.recon) {
            bool fallback=false;
            const auto cell=reconCenter(r,gHouses[r.house],fallback);
            if(!inBounds(cell.X,cell.Y)) {
                return reject(r.house,"recon-cell");
            }
        }
        for (size_t h = 0; h < report.cashDelta.size(); ++h) {
            if(!gHouses[h]) return false;
            const auto amount=report.cashDelta[h];
            const auto available=gHouses[h]->Available_Money();
            if(amount && (amount < -std::int64_t(available) || amount > std::int64_t(INT_MAX)-available))
                return reject(static_cast<hex::House>(h),"cash");
        }
        for(const auto& e:report.events) {
            // CooldownScale 仅作通知，实际冷却缩放由 syncResearch 按席位结算。
            if(e.kind=="CooldownScale") continue;
            if(e.house>=gHouses.size()) return false;
            if((e.kind=="GrantT4" || e.kind=="ReverseEngineer" || e.kind=="RespawnFighter") &&
               !gameCards.models.count(e.subject)) return reject(e.house,"missing-model");
        }
        for(const auto& e:report.events) if(e.kind=="MCV" && !placeVehicle(e)) {
            return reject(e.house,"vehicle-placement");
        }
        for(const auto& e:report.events) if(e.kind!="MCV" && e.kind!="CooldownScale") gameCards.pending.push_back(e);
        for(const auto& r:report.repairs) {
            auto* owner=gHouses[r.house];
            for(auto* u:UnitClass::Array) {
                if(!UnitHealth::alive(u) || !u->IsOnMap || u->InLimbo || !u->Owner ||
                   (u->Owner!=owner && !owner->IsAlliedWith(u->Owner))) continue;
                const auto cell=u->GetMapCoords();
                if(!hex::runtime::inRadius(r,cell.X,cell.Y)) continue;
                const auto hp=UnitHealth::read(u);
                if(hp.current>=hp.maximum || hp.current<=0) continue;
                const int gain=std::min(r.amount,hp.maximum-hp.current);
                if(gUnitMods[u->UniqueID].noHeal>frame) continue;
                UnitHealth::heal(u,hp.current+gain);
                if(r.house==gLocal || u->Owner==gHouses[gLocal])
                    pulse(cell,hex::Effect::Mantis,frame);
                u->MarkForRedraw();
                if(traceEnabled) log("repair id="+std::to_string(u->UniqueID)+" hp="+std::to_string(gain));
            }
        }
        for (const auto& [intent, result] : report.results) {
            std::ostringstream s;
            s << "cmd frame=" << frame << " house=" << intent.house << " seq=" << intent.sequence
              << " op=" << opName(intent.op) << " arg=" << intent.argument
              << " result=" << resultName(result);
            log(s.str());
            if (intent.op==hex::Operation::Pick && result==hex::Result::Ok && intent.house<gHouses.size()) {
                const auto& before=gDriver->current().view(intent.house);
                if(intent.argument<before.offer.choices.size() && !before.queue.empty()) {
                    const auto& id=before.offer.choices[intent.argument];
                    if(intent.house==gLocal) playPick(int(gCatalog->all().count(id) ? gCatalog->at(id).rarity : hex::tacticRarity(id)));
                    else log(std::string(gHouses[intent.house]->IsHumanPlayer?"peer":"AI")+" pick house="+std::to_string(intent.house)+" id="+id+
                        " source="+std::to_string(int(before.queue.front().source))+" frame="+std::to_string(frame));
                    if(!gCatalog->all().count(id))
                        gTactics[intent.house].push_back({hex::ui::tacticFace(id,hex::tacticRarity(id)),frame});
                }
            }
            if (intent.house == gLocal) {
                gPanelStatus = result==hex::Result::Ok ? "操作成功" : "操作失败，请重新选择";
                if(intent.op==hex::Operation::Reroll) {
                    if(result==hex::Result::NoFunds) gPanelStatus="资金不足，无法付费重抽";
                    else if(result==hex::Result::Ok) {
                        const auto& pre=gDriver->current().view(intent.house);
                        if(!pre.rerolls)
                            gPanelStatus="已付费刷新  -$"+std::to_string(gCatalog->paidRerollCost(pre.paidRerolls));
                    }
                }
                if(intent.op==hex::Operation::Pick) {
                    const auto& hand=gDriver->current().view(gLocal).offer.choices;
                    if(intent.argument<hand.size()) {
                        const auto& id=hand[intent.argument];
                        log("pick id="+id+" result="+resultName(result)+" frame="+std::to_string(frame));
                        if(result==hex::Result::Ok && gCatalog->all().count(id))
                            gPanelStatus="已确认  "+gCatalog->at(id).name;
                    }
                }
            }
        }
        for (size_t h = 0; h < report.cashDelta.size(); ++h) {
            const std::int64_t delta = report.cashDelta[h];
            if (!delta) continue;
            HouseClass* house = gHouses[h];
            const long before = house->Available_Money();
            if (delta > 0) house->GiveMoney(static_cast<int>(delta));
            else house->TakeMoney(static_cast<int>(-delta));
            const long after = house->Available_Money();
            if (gLogEnabled) {
                std::ostringstream s;
                s << "commit frame=" << frame << " house=" << h << " cash=" << delta
                  << " balance=" << before << "->" << after;
                log(s.str());
            }
        }

        for(const auto& cue:report.cues) showTrigger(cue,frame);
        applyRecon(frame, report);
        return true;
    }
};

hex::WorldSnapshot sampleWorld(std::array<std::vector<UnitClass*>,8>& miners) {
    hex::WorldSnapshot snap;
    std::map<int, int> ownerMap;
    for (size_t i = 0; i < gHouses.size(); ++i) ownerMap[gHouses[i]->ArrayIndex] = int(i);
    for (size_t i = 0; i < gHouses.size(); ++i) {
        HouseClass* h = gHouses[i];
        hex::WorldHouse wh;
        wh.active = !h->Defeated && !h->LostConnection;
        int team = -1;
        for (size_t j = 0; j < gHouses.size(); ++j) {
            if (j == i || !h->IsAlliedWith(gHouses[j])) continue;
            const int low = int(i < j ? i : j);
            team = team < 0 ? low : (team < low ? team : low);
        }
        wh.team = team;
        wh.balance = static_cast<std::int64_t>(h->Available_Money());
        wh.nodeTypes = hex::runtime::nodeTypesFor(h->Type ? h->Type->ID : nullptr);
        snap.houses.push_back(wh);
    }
    auto add = [&](TechnoClass* t, hex::ObjectKind kind, bool aircraft, bool fighter) {
        if (!t || !t->IsAlive || !t->Owner || !t->GetTechnoType()) return;
        const auto it = ownerMap.find(t->Owner->ArrayIndex);
        if (it == ownerMap.end()) return;
        TechnoTypeClass* type = t->GetTechnoType();
        if (!type->ID || !type->ID[0]) return;
        hex::WorldObject o;
        o.uniqueId = t->UniqueID;
        o.kind = kind;
        o.type = type->ID;
        o.owner = it->second;
        o.maxHealth = type->Strength;
        // Real paid losses come from onDestroyed. Repricing the entire map
        // here would feed discounted previews back into the observation loop.
        o.paid = 0;
        CellStruct cell{0, 0};
        if (CellClass* at = MapClass::Instance.TryGetCellAt(t->GetCoords())) cell = at->MapCoords;
        o.x = cell.X;
        o.y = cell.Y;
        o.aircraft = aircraft;
        o.fighter = fighter;
        o.constructionYard = kind == hex::ObjectKind::Building && isConstructionYard(o.type);
        if(kind==hex::ObjectKind::Building) {
            auto* b=static_cast<BuildingClass*>(t);
            o.operational=operational(b);
            if(o.operational) startTechBuildingIncome(b);
            for(unsigned i=0;i<3;++i)
                if(b->Upgrades[i]) o.upgrades[i]=b->Upgrades[i]->ID;
        }
        snap.objects.push_back(o);
    };
    for (BuildingClass* b : BuildingClass::Array) add(b, hex::ObjectKind::Building, false, false);
    for (UnitClass* u : UnitClass::Array) {
        add(u, hex::ObjectKind::Vehicle, false, false);
        if (!u || !u->Type || !u->Type->Harvester || u->Type->Storage<=0 ||
            !u->IsAlive || u->Health<=0 || !u->Owner) continue;
        const auto it=ownerMap.find(u->Owner->ArrayIndex);
        if (it!=ownerMap.end() && size_t(it->second)<miners.size() && gHouses[it->second]==u->Owner)
            miners[it->second].push_back(u);
    }
    for (AircraftClass* a : AircraftClass::Array) {
        if (!a) continue;
        const bool fighter = a->Type && a->Type->Fighter;
        add(a, hex::ObjectKind::Aircraft, true, fighter);
    }
    return snap;
}

#include "MissionRuntime.inc"

void activateScenario() {
    gFrames = FrameStats{};
    gPaused = false;
    const bool load = gPendingLoad;
    gPendingLoad = false;
    const GameMode mode = SessionClass::Instance.GameMode;
    if(load && !missionLoad) {disable("save-unsupported"); return;}
    if(mode==GameMode::Campaign || missionLoad) {
        try {
            if(mode==GameMode::Campaign && startMission(load)) return;
        } catch(const std::exception& ex) {
            logError(std::string("campaign activation: ")+ex.what());
        }
        if(load) missionFailure("identity, stage or world");
        disable("campaign-unverified");
        return;
    }
    gOnline=mode==GameMode::LAN || mode==GameMode::Internet;
    if (!gOnline && mode != GameMode::Skirmish) {
        disable("mode=" + std::to_string(static_cast<unsigned>(mode)));
        return;
    }
    ConfigResult config = loadConfig();
    if (!config.enabled) {
        disable("switch");
        return;
    }
    if (!config.ok) {
        disable("config:" + config.reason);
        return;
    }
    const int seed = Game::Seed;
    if (seed == 0) {
        disable("seed=0");
        return;
    }
    if (!HouseClass::CurrentPlayer || HouseClass::CurrentPlayer->IsObserver()) {
        disable("observer");
        return;
    }

    gHouses.clear();
    std::vector<std::string> mapping;
    unsigned humans = 0;
    for (int i = 0; i < HouseClass::Array.Count; ++i) {
        HouseClass* house = HouseClass::Array.GetItem(i);
        if(gOnline && house && house->IsObserver()) { disable("network-observer"); return; }
        if (!house || !house->Type || house->IsObserver() || house->IsNeutral()) continue;
        if (gHouses.size() >= 8) {
            disable("houses>8");
            return;
        }
        std::ostringstream entry;
        entry << gHouses.size() << ":" << house->ArrayIndex << ":" << (house->Type->ID ? house->Type->ID : "?")
              << ":" << (house->IsHumanPlayer ? "human" : "ai");
        mapping.push_back(entry.str());
        if (house->IsHumanPlayer) ++humans;
        gHouses.push_back(house);
    }
    if (gHouses.empty()) {
        disable("houses=0");
        return;
    }
    if(humans>1) gOnline=true; // Some launchers label private games Skirmish.
    if (humans == 0 || (gOnline && humans<2)) {
        disable(humans == 0 ? "no-human" : "network-needs-two");
        return;
    }

    const auto local=std::find(gHouses.begin(),gHouses.end(),HouseClass::CurrentPlayer);
    if(local==gHouses.end() || !(*local)->IsHumanPlayer) {disable("local-seat"); return;}
    gLocal=hex::House(local-gHouses.begin());
    gCatalog = config.catalog;
    bool mcvReady = true;
    const int side=(*local)->Type->SideIndex;
    for(int i=0;i<3;++i) {
        const auto* id=hex::runtime::foreignVehicle(side,i);
        if(!id || !UnitTypeClass::Find(id)) mcvReady=false;
    }
    std::set<hex::Id> failed;
    prepareUnlockClones(failed);
    prepareSovietWeapons(failed);
    prepareEpsilon(failed);
    prepareAlliedP0(failed);
    infPrepareCards(failed);
    if(gCatalog->all().count("HX_F_V1R_22") &&
       (!SuperWeaponTypeClass::Find("GreatTempestSpecial") || !AnimTypeClass::Find("FVORTEX") ||
        !AnimTypeClass::Find("HURRANIM") || !WarheadTypeClass::Find("HurricaneWH")))
        failed.insert("HX_F_V1R_22");
    const bool ares=prepareAres();
    if(sovietEnabled("HX_S_NUK_07") && (!ares || !installSiloNative() || !prepareSecondNuke()))
        failed.insert("HX_S_NUK_07");
    if(sovietEnabled("HX_LC_MORA_02") && (!ares || !installDriverNative()))
        failed.insert("HX_LC_MORA_02");
    if(sovietEnabled("HX_S_RAVA_01") && (!ares || !installDrakuvAbductNative()))
        failed.insert("HX_S_RAVA_01");
    const bool nativeFoehn=std::none_of(gCatalog->all().begin(),gCatalog->all().end(),[](const auto& e){
        return !e.second.deferred && (requiresFoehnNative(e.first) || (hex::epsilon::card(e.first) && e.second.power.priceBP!=10000) || e.first=="HX_USR_ANTI_01");
    }) || (ares && installFoehnNative());
    if(!nativeFoehn) {
        logError("Unsupported native price, skill or bounty interface");
        failed.insert("HX_USR_ANTI_01");
    }
    for(const auto& id:failed) logError("Missing native capability: "+id);
    gCatalog->restrictTo([&](const hex::Card& card){
        if(failed.count(card.id) || (!nativeFoehn && (requiresFoehnNative(card.id) || (hex::epsilon::card(card.id) && card.power.priceBP!=10000)))) return false;
        // 联机目录必须与本地阵营无关，否则不同阵营玩家的规则指纹会不一致。
        return gOnline ? hex::net::enabled(card.effect) : hex::runtime::available(card.effect,mcvReady,side);
    });
    prepareCenturion();
    prepareFoehnWeapons();
    prepareReverseSync();
    {
        static double ironExpBaseDamage=-1;
        if(auto* ironExp=AnimTypeClass::Find("IRONEXP")) {
            if(ironExpBaseDamage<0) ironExpBaseDamage=ironExp->Damage;
            ironExp->Damage=ironExpBaseDamage/2;
        }
    }
    char trace[2]{};
    traceEnabled=GetEnvironmentVariableA("HEX_TRACE",trace,sizeof(trace))==1 && trace[0]=='1';
    // Diagnostics are opt-in: default off so the 15 FPS simulation thread never
    // pays for file I/O or string building unless explicitly requested.
    gPerf.reset(GetEnvironmentVariableA("HEX_PERF",trace,sizeof(trace))==1 && trace[0]=='1');
    gLogEnabled=GetEnvironmentVariableA("HEX_LOG",trace,sizeof(trace))==1 && trace[0]=='1';
    gRecordEnabled=GetEnvironmentVariableA("HEX_RECORD",trace,sizeof(trace))==1 && trace[0]=='1';
    gDefenseTest=!gOnline && traceEnabled && GetFileAttributesW(L".hex-isolated")!=INVALID_FILE_ATTRIBUTES &&
        GetEnvironmentVariableA("HEX_QA_DEFENSE90",trace,sizeof(trace))==1 && trace[0]=='1';
    if(gDefenseTest) log("qa defense override=1000 minimum=1");
    const auto moee=hxdisplay::displayModule();
    gMoee=moee!=nullptr;
    gDisplayV1=moee && GetProcAddress(moee,"MOEE_HexDisplayV1");
    log("runtime profile=HX3 build=hx3y local="+std::to_string(gLocal)+" mcv="+std::to_string(mcvReady)+
        " trace="+std::to_string(traceEnabled)+" moee="+std::to_string(gMoee)+" displayV1="+std::to_string(gDisplayV1));
    hex::Match match;
    // Localized launchers use different display names. Also check whether
    // all four standard war factories were disabled by the scenario.
    std::ifstream spawn("spawn.ini",std::ios::binary);
    for(std::string line;std::getline(spawn,line);) {
        const auto value=trim(line);
        if(value=="UIGameMode=Infantry Only" || value=="UIGameMode=步兵战" ||
           value=="UIGameMode=纯步兵" || value=="UIGameMode=步兵模式" ||
           value=="UIGameMode=步兵作战") match.infantryOnly=true;
    }
    std::ifstream spawnParams("spawn.ini",std::ios::binary);
    const auto mp = hex::parseMatchParamsFromSpawn(spawnParams);
    match.extraTimeCards = mp.extraTimeCards;
    match.buyRounds = mp.buyRounds;
    match.initialRerolls = mp.initialRerolls;
    match.testMode = mp.testMode;
    int disabled=0;
    for(auto id:{"GAWEAP","NAWEAP","YAWEAP","FAWEAP"}) {
        auto* factory=BuildingTypeClass::Find(id);
        if(factory && factory->TechLevel<0) ++disabled;
    }
    match.infantryOnly=(!gOnline && match.infantryOnly) || disabled==4;
    initModels(*local,seed,match.infantryOnly);
    match.seed = seed;
    match.houses = static_cast<unsigned>(gHouses.size());
    match.sides.clear(); match.factions.clear(); match.subfactions.clear();
    for(unsigned h=0;h<match.houses;++h) {
        const int side=gHouses[h]->Type ? gHouses[h]->Type->SideIndex : -1;
        match.sides.push_back(side);
        match.factions.push_back(side==0?"Allied":side==1?"Soviet":side==2?"Epsilon":side==3?"Foehn":"");
        const std::string country=gHouses[h]->Type && gHouses[h]->Type->ID?gHouses[h]->Type->ID:"";
        match.subfactions.push_back(country=="UnitedStates"?"USA":country=="Europeans"?"EU":
            country=="Pacific"?"Pacific":side==2 && hex::epsilon::country(country)?country:side==3 && (country=="Guild1" || country=="Guild2" || country=="Guild3")?
            country:hex::soviet::country(side,country));
    }
    for(unsigned h=0;h<match.houses;++h)
        if(!gHouses[h]->IsHumanPlayer) match.aiMask|=1u<<h;
    if(gOnline) {
        std::string seats;
        for(const auto& row:mapping) seats+=row+"|";
        gSync.humans=((1u<<match.houses)-1)&~match.aiMask;
        gMatchPause.enabled=mp.allowPause && (mode==GameMode::LAN || mode==GameMode::Internet);
        gSync.expected=hex::net::signature(match,gCatalog->fingerprint(),seats,gMatchPause.enabled);
        log("net waiting signature="+std::to_string(gSync.expected)+" humans="+std::to_string(gSync.humans));
    }
    gTracker = std::make_unique<hex::FactsTracker>();
    gDriver = std::make_unique<hex::FrameDriver>(hex::CardSession(*gCatalog, match));
    gFrameFacts.clear();
    eagleReloads.clear(); arrivals.clear(); freezeLight={}; passengerShotUntil.clear();
    erasedUnits.clear(); phaseJobs.clear(); activePhaseBeam=nullptr; activePhaseRemoval=nullptr; phaseOwnedBeams.clear();
    secondErases.clear(); freezeSpheres.clear(); burns.clear(); beacons.clear(); beaconDecay.clear();
    secondaryHits.clear();
    gIvanBlastChecks.clear();gPendingIvanChains.clear();
    resetEpsilonExtraState();
    unlockCameoMask.fill(0); crossLicenseCameoMask.fill(0); techBuildingCameoMask.fill(0);
    mindControlResetCapacity();
    reflected.clear(); alliedPowers.clear(); drops.clear(); shieldZones.clear();
#if defined(HEX_GAP_DIAG) || defined(HEX_MOUNT_SUMMARY)
    checkMountCards=true;
#endif
    pendingAllied.clear(); clearRecallFields(); alliedSeats={}; for(auto& t:gAlliedCardHash) t.ready=false;
    gCryoSeats=0; gCryoShots.clear(); gCryoFields.clear();
    gStatuses.clear(); gFields.clear(); gEffectMods.clear(); gStatusLogs=0;
    gLoadReset = true;
    VisualScale::beginGpuBlit(gOnline);
#ifdef HEX_TEST_INPUT
    loadTestCommands();
    bench::onScenarioStart();
#endif
    if (gRecord.is_open()) gRecord.close();
    static unsigned scenarioNumber=0;
    const auto path=traceEnabled ? "HEXCore-HX3-"+std::to_string(GetCurrentProcessId())+"-"+
        std::to_string(++scenarioNumber)+".facts" : std::string("HEXCore-HX3.facts");
    if (gRecordEnabled) gRecord.open(path, std::ios::binary | std::ios::trunc);
    if (gRecordEnabled) logError(std::string(gRecord.is_open()?"recording ":"recording failed ")+path);
    if (gRecord.is_open()) {
        hex::recording::header(gRecord,gOnline,mcvReady,side,match,*gCatalog);
        gRecord.flush();
    }

    installSeats();
    installSuperThorHooks();
    infResetTransient();
    if(gOnline) {
        // Stay out of State::Active until the synchronized greeting exchange completes,
        // so all gState==State::Active gameplay hooks stay inert and identical on every peer.
        gState = State::Handshaking;
        gHelloStart=Unsorted::CurrentFrame; gLastHelloSent=-1; gNetMismatchLogged=false;
        gSync.received=0; gSync.mismatch=false; gSync.inbox.clear();
        auto early=std::move(gEarlyHellos); gEarlyHellos.clear();
        for(const auto& item:early) {
            for(hex::House h=0;h<gHouses.size();++h) {
                if(gHouses[h]->ArrayIndex!=item.first) continue;
                gSync.accept(h,item.second,gDriver->current().view(h),gCatalog.get());
                break;
            }
        }
    } else {
        gEarlyHellos.clear();
        gState = State::Active;
    }
    std::ostringstream s;
    s << "match active kind=" << (load ? "load" : "new") << (gOnline?" mode=network seed=":" mode=Skirmish seed=") << seed
      << " houses=" << match.houses << " config_cards=" << gCatalog->all().size()
      << " fingerprint=" << gCatalog->fingerprint() << " map=[";
    for (size_t i = 0; i < mapping.size(); ++i) {
        if (i) s << ",";
        s << mapping[i];
    }
    s << "]";
    log(s.str());
    log("match params extraCards=" + std::to_string(match.extraTimeCards) + " buyRounds=" + std::to_string(match.buyRounds) +
        " rerolls=" + std::to_string(match.initialRerolls) + " testMode=" + std::to_string(match.testMode ? 1 : 0));
    if(gOnline) {
        std::string seats;
        for(const auto& row:mapping) { if(!seats.empty()) seats+='|'; seats+=row; }
        logNet("handshake begin protocol="+std::to_string(hex::net::protocol)+
            " expected="+std::to_string(gSync.expected)+" humans="+std::to_string(gSync.humans)+
            " houses="+std::to_string(match.houses)+" aiMask="+std::to_string(match.aiMask)+
            " seed="+std::to_string(match.seed)+" params="+std::to_string(match.extraTimeCards)+","+
            std::to_string(match.buyRounds)+","+std::to_string(match.initialRerolls)+","+(match.testMode?"1":"0")+
            " catalog="+std::to_string(gCatalog->fingerprint())+" cards="+std::to_string(gCatalog->all().size())+
            " map=["+seats+"] frame="+std::to_string(gHelloStart));
    }
}

} // namespace

void revokeMissionHealth(void* unit) {
    if(!mission || !unit) return;
    auto* object=static_cast<TechnoClass*>(unit);
    mission->health.revokeIfLost(object);
    mission->tactics.revokeIfLost(object);
    mission->universal.revokeIfLost(object);
    mission->mining.revokeIfLost(object);
    mission->allies.revokeIfLost(object);
    mission->epsilon.revokeIfLost(object);
    mission->forces.revokeIfLost(object);
}

bool captureCampaign(std::string& data) {
    data.clear();
    // A01 creates its native restart slot before the first SF_Frame. Store the
    // pristine session (frame -1), never reclassify a pre-existing ordinary save.
    if(!mission && gPending && !gPendingLoad && SessionClass::Instance.GameMode==GameMode::Campaign &&
       ScenarioClass::Instance && HouseClass::CurrentPlayer && HouseClass::CurrentPlayer->Type &&
       (!_stricmp(missionRequest.c_str(),MissionPolicy::map) ||
        hex::campaign::lookup(hex::campaign::normalized(missionRequest)))) {
        activateScenario();
        gPending=false;
    }
    if(!mission) return !missionLoad;
    if(gInFrame || gState!=State::Active || !gDriver || mission->suspended ||
       gDriver->current().frame()!=(gFrames.started?std::int64_t(gFrames.last)-gFrames.zero:-1) ||
       gHouses.size()!=1 || !missionController(gHouses.front())) return false;
    hex::campaign::Snapshot saved;
    saved.engineFrame=gFrames.started?gFrames.last:int(Unsorted::CurrentFrame);
    int zero=0;
    if(!CampaignStorage::alignFrame(int(Unsorted::CurrentFrame),saved.engineFrame,
                                   gDriver->current().frame(),zero) ||
       (gFrames.started && zero!=gFrames.zero)) return false;
    saved.sawLock=mission->sawLock;
    saved.core=gDriver->current().save();
    saved.health=mission->health.save();
    saved.mining=mission->mining.save();
    saved.production=mission->production.save();
    saved.allies=mission->allies.save();
    saved.epsilon=mission->epsilon.save();
    saved.forces=mission->forces.save();
    saved.tactics=mission->tactics.save();
    saved.universal=mission->universal.save();
    if(saved.tactics.empty() || saved.universal.empty()) return false;
    saved.observations=mission->observations;
    log("campaign save engine="+std::to_string(Unsorted::CurrentFrame)+" last="+std::to_string(saved.engineFrame)+
        " core="+std::to_string(gDriver->current().frame())+" health="+std::to_string(saved.health.size()));
    data=saved.encode();
    return !data.empty();
}

bool stageCampaign(const std::string& data) {
    // The native loader may have issued a nested StartScenario. Storage
    // is authoritative even when both campaign streams were absent.
    hex::campaign::Snapshot saved;
    if(!data.empty() && (!saved.decode(data) || saved.tactics.empty() || saved.universal.empty())) return false;
    missionLoad.reset();
    if(!data.empty()) missionLoad=std::move(saved);
    gPending=gPendingLoad=true;
    return true;
}

int onCollectCrate(void* cellPtr,void* collectorPtr) {
    if(mission) return 0;
    if(gState!=State::Active || !gDriver || !cellPtr) return 0;
    auto* cell=static_cast<CellClass*>(cellPtr);
    auto* collector=static_cast<FootClass*>(collectorPtr);
    auto* claimant=collector?collector->Owner:nullptr;
    if(!claimant || std::find(gHouses.begin(),gHouses.end(),claimant)==gHouses.end()) return 0;
    auto& boxes=gameCards.boxes;
    for(size_t i=0;i<boxes.size();++i) {
        if(boxes[i].cell.X!=cell->MapCoords.X || boxes[i].cell.Y!=cell->MapCoords.Y) continue;
        const Box snapshot=boxes[i];
        if(awardTrackedBox(snapshot,claimant)) boxes.erase(boxes.begin()+i);
        break;
    }
    return 0;
}

void onStartScenarioRequest(const char* fileName, bool briefing, int campaignIndex) {
    gPauseClock={};
    if (gState == State::Active || gState == State::Handshaking) teardown("scenario restart");
    clearMission();
    missionRequest=safeText(fileName);
    gPending = true;
    gPendingLoad = false;
    log("request startScenario file=" + safeText(fileName) +
        " briefing=" + (briefing ? "1" : "0") + " campaign=" + std::to_string(campaignIndex));
}

void onLoadGameRequest(const char* fileName) {
    gPauseClock={};
    if (gState == State::Active || gState == State::Handshaking) teardown("scenario restart");
    clearMission();
    gPending = true;
    gPendingLoad = true;
    log("request loadGame file=" + safeText(fileName));
}

void onSaveGameRequest(const char* fileName) {
    log("request saveGame file=" + safeText(fileName));
}

void onPause() {
    if (gState != State::Active) return;
    if (!gPaused) {
        gPaused = true;
        ++gFrames.pauses;
    }
    log("paused frame=" + std::to_string(Unsorted::CurrentFrame));
}

void onResume() {
    if (gState != State::Active) return;
    gPaused = false;
    log("resumed frame=" + std::to_string(Unsorted::CurrentFrame));
}

static bool sendDraft(hex::net::Packet packet) {
    const CellStruct payload{short(packet.version),short(packet.version>>16)};
    EventClass event(gHouses[gLocal]->ArrayIndex,EventType::Place,
        static_cast<AbstractType>(packet.code),int(packet.sequence),int(packet.token),payload);
    return EventClass::OutList.Add(event);
}

#include "OnlinePause.inc"

// The original factory is still responsible for payment and the queue.
// At the successful infantry exit, the foot is registered on the map, but
// the building has not yet issued its native move/rally orders.
void barracksExit(void* door,void* product) {
    if(gState!=State::Active || !gDriver || !door || !product) return;
    auto* unit=static_cast<TechnoClass*>(product);
    epsilonCloneExit(static_cast<BuildingClass*>(door),unit);
    auto it=gOrders.find(unit->UniqueID);
    if(it==gOrders.end() || !it->second.queued || it->second.price<=0 ||
       unit->WhatAmI()!=AbstractType::Infantry || !usable(unit)) return;
    auto* building=static_cast<BuildingClass*>(door);
    if(building->Owner!=unit->Owner || !building->Type ||
       building->Type->Factory!=AbstractType::InfantryType) return;
    const auto& cards=alliedFor(unit->Owner);
    auto* model=foehnForm(unit->GetTechnoType()->ID,false);
    if(!model || (!cards.has("HX_F_V1P_02") && !cards.has("HX_F_V1P_03"))) return;
    gUnitMods[unit->UniqueID].foehn.barracks=building->UniqueID;
    if(cards.has("HX_F_V1P_02")) if(auto* type=InfantryTypeClass::Find(model))
        Research::Detail::Runtime::transformUnit(unit,type);
}

static void watchZephyr(int seat,CellStruct cell) {
    auto& state=foehnHouses[seat];
    const auto now=gDriver->current().frame();
    if(state.beaconUntil>now && state.beaconCell==cell) return;
    state.beaconCell=cell;
    state.beaconUntil=now+150;
    state.oldBeacons.clear();
    for(auto* b:BuildingClass::Array) if(usable(b) && std::string_view(b->Type->ID)=="ZTARGET")
        state.oldBeacons.insert(b->UniqueID);
}
bool guidedBeacon(void* unit,void* target) {
    auto* u=static_cast<UnitClass*>(unit);
    return gState==State::Active && gDriver && usable(u) && std::string_view(u->Type->ID)=="TARCHIA" &&
        alliedFor(u->Owner).has("HX_FC_V1P_11") && guideTarget(u,static_cast<ObjectClass*>(target));
}
bool receiveDraft(void* ptr) {
    if(mission) return false;
    const auto* event=static_cast<EventClass*>(ptr);
    if(event && gState==State::Active && gDriver &&
        (event->Type==EventType::MegaMission || event->Type==EventType::MegaMissionF)) {
        auto& command=*static_cast<EventClass*>(ptr);
        const bool formation=event->Type==EventType::MegaMissionF;
        auto& who=formation?command.MegaMissionF.Whom:command.MegaMission.Whom;
        auto& target=formation?command.MegaMissionF.Target:command.MegaMission.Target;
        auto& dest=formation?command.MegaMissionF.Destination:command.MegaMission.Destination;
        const auto mission=Mission(formation?command.MegaMissionF.Mission:command.MegaMission.Mission);
        auto* actor=who.As_Techno();
        if(usable(actor) && actor->Owner->ArrayIndex==event->HouseIndex && epModel(actor)=="LIBRA" &&
           (mission==Mission::Move || mission==Mission::QMove || mission==Mission::AttackMove ||
            mission==Mission::Patrol || mission==Mission::Enter)) {
            auto it=gUnitMods.find(actor->UniqueID);
            if(it!=gUnitMods.end() && hex::epsilon::omegaStormHolding(usable(actor),gDriver->current().frame(),it->second.epsilon.stormEnd)) return true;
        }
        if(usable(actor) && actor->Owner->ArrayIndex==event->HouseIndex && mission!=Mission::Attack &&
           (epsilonGrindBlocked(actor,target.As_Techno()) || epsilonGrindBlocked(actor,dest.As_Techno()))) return true;
        if(mission==Mission::Attack && usable(actor) && actor->Owner->ArrayIndex==event->HouseIndex &&
           std::string_view(actor->GetTechnoType()->ID)=="TARCHIA" && alliedFor(actor->Owner).has("HX_FC_V1P_11")) {
            AbstractClass* aim=target.As_Techno();
            if(!aim) aim=target.As_Cell();
            if(auto* beacon=guideTarget(actor,aim)) {
                // Bind the object before native weapon validation. Keep the
                // normal attack order, including loss of the target on expiry.
                target=TargetClass(beacon);
                actor->SetTarget(beacon);
            }
        }
        if(usable(actor) && actor->Owner->ArrayIndex==event->HouseIndex &&
           actor->WhatAmI()==AbstractType::Unit && mission==Mission::Harvest &&
           hex::runtime::alliedMiner(actor->GetTechnoType()->ID) && alliedFor(actor->Owner).has("HX_A_CHR_21")) {
            auto* ore=target.As_Cell();
            if(!ore) ore=dest.As_Cell();
            auto& next=gUnitMods[actor->UniqueID].nextWarp;
            const auto now=gDriver->current().frame();
            if(ore && ore->GetContainedTiberiumIndex()>=0 && now>=next && !actor->IsUnderEMP() &&
               !actor->Deactivated && !frozen(actor) && !around(ore->MapCoords,actor->GetMapCoords(),1) &&
               warpNearby(actor,ore->MapCoords.X,ore->MapCoords.Y,1)) next=now+75;
            // Let the original harvest order set the mission even if the warp fails.
        }
        if(actor && actor->Owner && actor->Owner->ArrayIndex==event->HouseIndex &&
           actor->WhatAmI()==AbstractType::Infantry) {
            if(mission==Mission::Attack) return false;
            for(auto* object:{target.As_Techno(),dest.As_Techno()})
                if(object && object->WhatAmI()==AbstractType::Building &&
                   (spyInfiltrationBlocked(actor,object) || engineerCaptureBlocked(actor,object)))
                    return true;
        }
    }
    // Ares can handle SpecialPlace before the ordinary SuperClass::Launch callback.
    // Observe the synchronized event on every peer and leave execution to the engine.
    if(event && event->Type==EventType::SpecialPlace && gDriver && gState==State::Active) {
        for(auto* house:gHouses) if(house->ArrayIndex==event->HouseIndex) {
            auto& place=static_cast<EventClass*>(ptr)->SpecialPlace;
            if(place.ID>=0 && place.ID<house->Supers.Count) {
                auto* power=house->Supers.Items[place.ID];
                const auto seat=hex::House(seatOf(house));
                // Action=None sends an empty cell. Resolve it on every peer before
                // GenericWarhead checks the map, without entering targeting mode.
                if(power && power->Type) {
                    const int slot=hex::epsilon::omegaSlot(power->Type->ID);
                    if(slot>=0) {
                        auto* caster=epOmegaCaster(seat,slot,gDriver->current().frame());
                        if(!caster || !power->IsPresent || !power->IsReady || power->IsSuspended) return true;
                        place.Location=caster->GetMapCoords();
                    }
                }
                if(power && power->Type && std::string_view(power->Type->ID)=="HXReverseSync") {
                    if(seat==gLocal) requestReverse(place.Location);
                    return true;
                }
                if(power && power->Type && alliedSeats[seat].freezeCameo &&
                   std::string_view(power->Type->ID)=="TimeFreezeSpecial") {
                    // Only the issuer submits an intent. Every peer consumes the
                    // native event and executes the resulting synchronized intent.
                    if(seat==gLocal && !gPanel.pending && freezeRemaining(seat)==0)
                        gPanel.pending=hex::Intent{seat,gDriver->current().view(seat).lastSequence+1,
                            hex::Operation::Activate,0,0,1};
                    return true;
                }
                if(power && power->Type && std::string_view(power->Type->ID)=="ZephyrBeaconSpecial" &&
                   alliedSeats[seat].has("HX_FC_V1P_11")) watchZephyr(seat,place.Location);
                alliedPower(power,&place.Location);
            }
            break;
        }
        return false;
    }
    if(!event || event->Type!=EventType::Place || !hex::net::owns(unsigned(event->Place.RTTIType))) return false;
    if(!gOnline) return true;
    const auto& p=event->Place;
    const hex::net::Packet packet{unsigned(p.RTTIType),unsigned(p.HeapID),unsigned(p.IsNaval),
        unsigned(std::uint16_t(p.Location.X)) | (unsigned(std::uint16_t(p.Location.Y))<<16)};
    if((gState!=State::Handshaking && gState!=State::Active) || !gDriver) {
        // Never permanently drop a greeting arriving before local activation; replay in DoList order later.
        if(packet.code==hex::net::hello) {
            bool replaced=false;
            for(auto& item:gEarlyHellos) if(item.first==event->HouseIndex){item.second=packet;replaced=true;break;}
            if(!replaced && gEarlyHellos.size()<64) gEarlyHellos.emplace_back(int(event->HouseIndex),packet);
        }
        return true;
    }
    int acceptedHouse=-1;
    for(hex::House h=0;h<gHouses.size();++h) {
        if(gHouses[h]->ArrayIndex!=event->HouseIndex) continue;
        acceptedHouse=int(h);
        if(packet.code==hex::net::MatchPause::control) {
            receivePause(h,packet);
            return true;
        }
        const bool accepted=gSync.accept(h,packet,gDriver->current().view(h),gCatalog.get());
        if(traceEnabled) log("net receive seat="+std::to_string(h)+" code="+std::to_string(packet.code)+
            " seq="+std::to_string(packet.sequence)+" token="+std::to_string(packet.token)+
            " version="+std::to_string(packet.version)+" accepted="+std::to_string(accepted));
        break;
    }
    if(packet.code==hex::net::hello && gSync.mismatch && !gNetMismatchLogged) {
        gNetMismatchLogged=true;
        logError("net signature mismatch seat="+std::to_string(acceptedHouse)+
            " remoteProtocol="+std::to_string(packet.sequence)+" localProtocol="+std::to_string(hex::net::protocol)+
            " remoteExpected="+std::to_string(packet.token)+" localExpected="+std::to_string(gSync.expected)+
            " remoteHumans="+std::to_string(packet.version)+" localHumans="+std::to_string(gSync.humans));
    }
    return true;
}

void onFrame() {
    if (gInFrame) return;
    struct Guard { Guard(){gInFrame=true;} ~Guard(){gInFrame=false;} } guard;
    if (gPending) {
        gPending = false;
        activateScenario();
    }
    if (gState == State::Handshaking) {
        const int netFrame = Unsorted::CurrentFrame;
        if (gSync.mismatch) { disable("network-signature"); return; }
        if (gSync.ready()) {
            // ready() only becomes true during DoList on the same synchronized frame on every peer.
            gState = State::Active;
            logNet("net ready frame="+std::to_string(netFrame)+" signature="+std::to_string(gSync.expected));
        } else {
            if (gHelloStart<0) gHelloStart=netFrame;
            if (gLastHelloSent<0 || netFrame-gLastHelloSent>=hex::net::helloIntervalFrames) {
                if (sendDraft(gSync.greeting())) gLastHelloSent=netFrame;
            }
            if (netFrame-gHelloStart>=hex::net::handshakeTimeoutFrames) { disable("network-timeout"); return; }
            return;
        }
    }
    if (gState != State::Active) return;
    if (gPaused && !gOnline) return;
    const int current = Unsorted::CurrentFrame;
    if(gOnline && !gSync.ready()) return;
    if (!gFrames.started) {
        if(gOnline) {
            gSentAt=-1;
            log("net ready frame="+std::to_string(current)+" signature="+std::to_string(gSync.expected));
        }
        gFrames.started = true;
        gFrames.zero = current;
        gFrames.last = current;
        gFrames.ticks = 1;
        gFrames.lastSummaryTick = 1;
        log("frames zero=" + std::to_string(current));
    } else {
        ++gFrames.ticks;
        if (current == gFrames.last) {
            ++gFrames.duplicates;
        } else if (std::int64_t(current) > std::int64_t(gFrames.last) + 1) {
            gFrames.gaps += static_cast<unsigned long long>(current - gFrames.last - 1);
        } else if (current < gFrames.last) {
            log("frames reset last=" + std::to_string(gFrames.last) + " current=" + std::to_string(current));
        }
        gFrames.last = current;
    }
    const std::int64_t driverFrame = static_cast<std::int64_t>(current) - gFrames.zero;
    try {
        if(mission) {
            if(driverFrame<=gDriver->current().frame()) return;
            if(driverFrame!=gDriver->current().frame()+1) missionFailure("frame gap");
            missionTick(driverFrame);
            return;
        }
        if (!gDriver || !gTracker || driverFrame<=gDriver->current().frame()) return;
        if(driverFrame!=gDriver->current().frame()+1) {disable("frame-gap"); return;}
        VisualScale::tickGpuBlit(gOnline);
#ifdef HEX_TEST_INPUT
        bench::onLogicFrame(driverFrame);
#endif
        gPerf.begin();
        unsigned sampledObjects=0;
        {
            std::array<std::vector<UnitClass*>,8> miners;
            hex::WorldSnapshot snap = sampleWorld(miners);
            sampledObjects=unsigned(snap.objects.size());
            snap.loadReset = gLoadReset;
            snap.confirmDeaths=true;
            snap.deaths=gDeaths;

            gPerf.mark(FramePerf::Sample);
            hex::WorldResult result = gTracker->step(snap);
            gPerf.mark(FramePerf::Track);
            if(traceEnabled) for (const auto& note : result.notes) log("fact house=" + std::to_string(note.house) + " " + note.text);
            gFrameFacts = std::move(result.facts);
            // Disappearance is ambiguous (sale, conversion, embarkation).
            for(size_t i=0;i<gFrameFacts.size();++i) gFrameFacts[i].losses=gLosses[i];
            for(size_t i=0;i<gFrameFacts.size();++i) {
                if(gOnline) gFrameFacts[i].kills=gPeerKills[i];
                else if(i==gLocal) gFrameFacts[i].kills=gKills;
            }
            for(size_t i=0;i<gFrameFacts.size() && i<miners.size();++i)
                collectExtra(int(i),driverFrame,gFrameFacts[i],miners[i]);
            gPerf.mark(FramePerf::Extra);
        }
        if (gDriver) {
            std::vector<hex::Intent> commands;
            bool submit=false;
            if(gOnline) {
                commands.swap(gSync.inbox);
                for(const auto& c:commands)
                    if(c.house==gLocal && gPanel.pending && gPanel.pending->sequence==c.sequence) submit=true;
                if(gPanel.pending && !submit) {
                    const auto packet=hex::net::encode(*gPanel.pending,gCatalog.get());
                    if(!packet || (gSentAt>=0 && current-gSentAt>=450)) {
                        log("net input timeout or invalid packet");
                        gPanel.pending.reset(); gSentAt=-1;
                        gPanelStatus="同步未确认，请核对日志";
                    } else if(gSentAt<0 && sendDraft(*packet)) gSentAt=current;
                }
            } else {
                commands=collectCommands(driverFrame);
#ifdef HEX_TEST_INPUT
                bench::appendBenchIntents(driverFrame, commands);
#endif
                submit=gPanel.pending && commands.empty();
                if(submit) commands.push_back(*gPanel.pending);
            }
#ifdef HEX_TEST_INPUT
            static const bool noAiAutoPick = GetEnvironmentVariableA("HEX_NO_AI_AUTOPICK", nullptr, 0) > 0;
            if (!noAiAutoPick) gDriver->current().appendAiCommands(gFrameFacts,commands);
#else
            gDriver->current().appendAiCommands(gFrameFacts,commands);
#endif
            for(const auto& c:commands) if(c.op==hex::Operation::Activate && c.house<gHouses.size() &&
               c.targetX>=0 && alliedSeats[c.house].has("HX_F_V1P_02")) {
                auto targets=reverseTargets(c.house,c.targetX,c.targetY);
                log("ReverseSync seat="+std::to_string(c.house)+" cell="+std::to_string(c.targetX)+","+
                    std::to_string(c.targetY)+" targets="+std::to_string(targets.size()));
                if(targets.empty()) continue;
                gFrameFacts[c.house].fielded.insert("!reverse."+std::to_string(c.targetX)+"."+std::to_string(c.targetY));
            }
            EngineWorldPort port;
            std::vector<hex::Intent> rejected;
            const auto adv=gDriver->advanceIsolated(driverFrame,port,commands,rejected);
            for (const auto& c:rejected) {
                logError("rejected input frame="+std::to_string(driverFrame)+" seat="+std::to_string(c.house)+
                         " seq="+std::to_string(c.sequence)+" op="+opName(c.op));
                if (c.house==gLocal) gPanelStatus="无法执行，保留原手，请重试";
            }
            if (adv == hex::Advance::Applied) {
                gKills.clear(); for(auto& losses:gLosses) losses.clear();
                gDeaths.clear();
                gLoadReset=false;
                if(submit) { gPanel.pending.reset(); gSentAt=-1; }
                if(gOnline) for(auto& kills:gPeerKills) kills.clear();
                dispatchEvents(driverFrame);
                resumePlans();
                if(!gameCards.batchActive && !commands.empty()) {
                    for(const auto& grant:gDriver->current().view(gLocal).grants)
                        if(gCatalog->at(grant.card).effect==hex::Effect::BatchProduction) gameCards.batchActive=true;
                }
                // A generic production grant can change without changing the steel/epic counters.
                for(const auto& command:commands) {
                    if(command.op!=hex::Operation::Pick || command.house>=gHouses.size()) continue;
                    const auto& grants=gDriver->current().view(command.house).grants;
                    for(const auto& grant:grants) {
                        if(grant.start==driverFrame && hex::runtime::changesProduction(gCatalog->at(grant.card))) {
                            Research::Detail::installBuildLimitChecks();
                            break;
                        }
                    }
                    gHouses[command.house]->RecheckTechTree=true;
                    gHouses[command.house]->RecheckPower=true;
                }
                gPerf.mark(FramePerf::Advance);
                applyStatsToEngine();
                gPerf.mark(FramePerf::Stats);
                processAllied(gDriver->current().frame());
                processSuperThorBoarding();
                syncResearch();
                syncUnlockCameos();
                for(size_t h=0;h<gHouses.size() && h<8;++h) {
                    gameCards.cash[h]=gHouses[h]->Available_Money();
                    gameCards.spent[h]=gHouses[h]->CreditsSpent;
                    gameCards.sampled[h]=true;
                }
                applyRadar(driverFrame);
                // Universal grants never enter the faction combat cache. Recheck
                // visibility even for passive grants, exchanges and card removal.
                for(hex::House seat=0;seat<gHouses.size();++seat) {
                    const auto& state=gDriver->current().view(seat);
                    const bool hidden=hex::ui::hidePicks(gLocal,seat,state);
                    if(hidden) { gPicked[seat].clear(); gPickedGrantSizes[seat]=state.grants.size(); }
                    else if(gHiddenPicks[seat] || gPickedGrantSizes[seat]!=state.grants.size() || std::any_of(commands.begin(),commands.end(),[&](const auto& c){
                        return c.house==seat && c.op==hex::Operation::Pick;
                    })) { gPicked[seat]=hex::ui::picked(state,*gCatalog,gTactics[seat]); gPickedGrantSizes[seat]=state.grants.size(); }
                    gHiddenPicks[seat]=hidden;
                }
                traceProduction(static_cast<int>(driverFrame));
                applyBuildTime();
                const auto previousQueue=gView.queued;
                gView=hex::ui::present(gDriver->current(),*gCatalog,gLocal,gHouses[gLocal]->Available_Money(),&gFrameFacts[gLocal],&gFrameFacts);
                for(auto& list:gView.targets) if(list.trial)
                    for(auto& opt:list.options) if(gameCards.models.count(opt.id))
                        opt.title=std::string(gameCards.models.at(opt.id)->name)+"  "+opt.id;
                gPanel.refresh(gView);
                // A rejected local Open must not grant itself a new step budget every frame.
                if(gOnline || !submit || std::none_of(rejected.begin(),rejected.end(),[](const auto& c){
                    return c.house==gLocal && c.op==hex::Operation::Open;
                })) gPanel.openNext(gView);
                const bool firstNotice=gNotice.last==0;
                if(gNotice.observe(gView.queued,GetTickCount64())) {
                    // Delay the initial cue until the loading screen has closed.
                    gAudioDue=driverFrame+((driverFrame==0)?18:1);
                }
                if(gAudioDue>=0 && driverFrame>=gAudioDue && Unsorted::TacticalActive && Game::IsActive) {
                    gAudioDue=-1;
                    const bool played=playArrival(firstNotice);
                    log("notice frame="+std::to_string(driverFrame)+" pcm="+std::to_string(played)+
                        " volume="+std::to_string(GameOptionsClass::Instance.SoundVolume)+
                        " queued="+std::to_string(gView.queued));
                }
                if (previousQueue!=gView.queued || !commands.empty() || submit) tracePanel("settled");
                recordFrame(driverFrame, commands, gFrameFacts);
                if(gOnline && (driverFrame%150==0 || !commands.empty()))
                    log("net digest frame="+std::to_string(driverFrame)+" state="+sessionDigestHex());
                if (gRecord.is_open() && (driverFrame % 150 == 0 || !commands.empty())) {
                    gRecord << "D " << sessionDigestHex() << " " << driverFrame << "\n";
                    gRecord.flush();
                }
                logQueryCache(driverFrame);
                for (auto it = gActiveRecon.begin(); it != gActiveRecon.end(); ) {
                    if (driverFrame >= it->expireFrame) {
                        std::ostringstream s;
                        s << "recon expired frame=" << driverFrame << " house=" << it->house
                          << " sector=" << it->sector << " x=" << it->x << " y=" << it->y;
                        log(s.str());
                        it = gActiveRecon.erase(it);
                    } else {
                        if(driverFrame>=it->nextCheck) {
                            refreshRecon(*it,driverFrame,false);
                            it->nextCheck=driverFrame+15;
                        }
                        ++it;
                    }
                }
                gPerf.finish(driverFrame,sampledObjects);
            } else {
                std::ostringstream s;
                s << "advance rejected frame=" << driverFrame << " result=" << advanceName(adv);
                logError(s.str());
                disable("frame-rejected"); return;
            }
        }
    } catch (const std::exception& e) {
        if(mission) missionFailure(e.what());
        logError(std::string("adapter error: ") + e.what());
        teardown("scenario error");
        return;
    }
    if (gFrames.ticks - gFrames.lastSummaryTick >= 900) {
        gFrames.lastSummaryTick = gFrames.ticks;
        logFrameSummary("frames");
    }

}

void onMainLoop() {
    if(gF5Down && !(GetAsyncKeyState(VK_F5)&0x8000)) gF5Down=false;
    if ((gState == State::Active || gState == State::Handshaking) && !Unsorted::ScenarioStarted && (gFrames.ticks > 0 || gHelloStart>=0)) {
        teardown("scenario exit");
    }
}


bool hideHealth(const void* ptr) {
    if(gState!=State::Active || !gDriver || !ptr) return false;
    auto* unit=static_cast<const TechnoClass*>(ptr);
    if(!unit || !unit->Owner || !unit->GetTechnoType()) return false;
    HouseClass* viewer=nullptr;
    const int local=int(gLocal);
    if(local>=0 && local<int(gHouses.size())) viewer=gHouses[local];
    if(!viewer) viewer=HouseClass::CurrentPlayer;
    if(!viewer || unit->Owner==viewer || unit->Owner->IsAlliedWith(viewer) || viewer->IsAlliedWith(unit->Owner))
        return false;
    const int seat=seatOf(unit->Owner);
    if(seat<0 || seat>=int(gHouses.size())) return false;
    const auto& grants=gDriver->current().view(hex::House(seat)).grants;
    return std::any_of(grants.begin(),grants.end(),[](const auto& grant){return grant.card=="HX_U_INT_10";});
}

#include "hex/starfall/DisplayApi.inc"
#include "hex/starfall/ProductionTooltip.inc"
#include "hex/starfall/PanelAdapter.inc"

static bool factoryActivelyProducing(const HouseClass* house,const TechnoTypeClass* type) {
    if(!house || !type) return false;
    for(auto* f:FactoryClass::Array)
        if(f && f->Owner==house && f->Object && f->Object->GetTechnoType()==type) return true;
    return false;
}
static int licenseAdmissionAtLimit(HouseClass* house,TechnoTypeClass* type,int owned,int queuedCount,int limit,bool allowIfInProduction) {
    const bool reached=limit>0 && limit<INT_MAX && std::int64_t(owned)+queuedCount>=limit;
    return hex::runtime::licenseLimitAdmission(owned,queuedCount,limit,allowIfInProduction,
        reached && allowIfInProduction && factoryActivelyProducing(house,type));
}
// Keep reverse engineering scoped to the recipient. Do not mutate global
// OwnerFlags or convert a finite purchase allowance to a lifetime BuildLimit.
// allowIfInProduction is native CanBuild arg3: FindFactory passes true when
// re-checking factory production (e.g. on war factory placement). Never treat
// the unit already being built as a reason to cancel that in-progress order.
int reverseLicense(const void* owner,void* ptr,bool allowIfInProduction) {
    if(!ptr || !owner || gState!=State::Active || !gDriver) return 0;
    const int seat=seatOf(static_cast<const HouseClass*>(owner));
    auto* t=static_cast<TechnoTypeClass*>(ptr);
    if(seat<0 || seat>=8) return 0;
    const std::string_view model=t->ID;
    if(isTechBuildingUnlockModel(model)) {
        auto* house=gHouses[seat];
        if(!cardLicense(seat,t)) return 0;
        const int limit=techBuildingLimitForId(model);
        int owned=0,queued=0;
        // Only live on-map instances of this card clone occupy slots; native captured
        // tech buildings have the source Type pointer and never match. Selling/destroyed free slots.
        for(auto* u:TechnoClass::Array)
            if(u && u->Owner==house && u->IsAlive && u->GetTechnoType()==t && !u->InLimbo &&
               u->CurrentMission!=Mission::Selling) ++owned;
        for(auto* f:FactoryClass::Array) if(f && f->Owner==house) queued+=f->CountTotal(t);
        return licenseAdmissionAtLimit(house,t,owned,queued,limit,allowIfInProduction);
    }
    if(isUnlockCloneModel(model)) {
        auto* house=gHouses[seat];
        if(!cardLicense(seat,t) || !t->FindFactory(true,false,false,house)) return 0;
        if(model==kCloneStatue || model==kCloneShin || model==kCloneSThor || model==kCloneSmamm ||
            model==kClonePerun || model==kCloneCbris || model==kCloneDhandL || model==kCloneDhandR) {
            const int cap=model==kCloneStatue?4:1;
            int owned=0,queued=0;
            for(auto* u:TechnoClass::Array)
                if(u && u->Owner==house && u->IsAlive && u->GetTechnoType()==t && !u->InLimbo) ++owned;
            for(auto* f:FactoryClass::Array) if(f && f->Owner==house) queued+=f->CountTotal(t);
            return licenseAdmissionAtLimit(house,t,owned,queued,cap,allowIfInProduction);
        }
        return 1;
    }
    if(sovietHouses[seat].flood && t->WhatAmI()==AbstractType::InfantryType && model!="E2") return -1;
    if(hex::runtime::isFoehnUnlockCrossModel(model)) {
        const char* cardId=hex::runtime::crossFactionUnlockCard(model);
        if(!cardId || !alliedSeats[seat].has(cardId)) return 0;
        // cardLicense already checks card, native owner bypass, module and factory.
        return cardLicense(seat,t)?1:-1;
    }
    if((hex::epsilon::license(model) || hex::foehn::foundersHero(model) || model=="CYBO" || model=="REZNOV" || model=="KRUKOV" || model=="NANRCT" || model=="GOTTER") &&
       cardLicense(seat,t)) {
        auto* house=gHouses[seat];
        int owned=0,queued=0;
        const int limit=buildLimit(house,t,t->BuildLimit);
        if(limit>0 && limit<INT_MAX) {
            // Loaded heroes still occupy a slot. Unplaced factory objects are
            // counted only in CountTotal below.
            const bool hero=hex::runtime::hero(model);
            for(auto* u:TechnoClass::Array) {
                if(!u || u->Owner!=house || !u->IsAlive || u->GetTechnoType()!=t) continue;
                if(!u->InLimbo || (hero && (u->Transporter || u->Absorbed))) ++owned;
            }
            for(auto* f:FactoryClass::Array) if(f && f->Owner==house) queued+=f->CountTotal(t);
            // Count factory queue as well so rapid clicks cannot queue several
            // limit-1 heroes before the first one leaves the production factory.
            return licenseAdmissionAtLimit(house,t,owned,queued,limit,allowIfInProduction);
        }
        return 1;
    }
    if(gameCards.quota[seat]==0 || (gameCards.reverseId[seat]!=t->ID && gameCards.reverseId2[seat]!=t->ID)) return 0;
    auto* house=gHouses[seat];
    if(!reverseFactory(house,t)) return 0;
    int queued=0;
    for(auto* f:FactoryClass::Array)
        if(f && f->Owner==house) queued+=f->CountTotal(t);
    const int limit=buildLimit(house,t,t->BuildLimit);
    auto count=[&](auto* type){return limit<0?house->CountOwnedEver(type):house->CountOwnedNow(type);};
    const int owned=limit==INT_MAX?0:t->WhatAmI()==AbstractType::InfantryType ?
        count(static_cast<InfantryTypeClass*>(t)):count(static_cast<UnitTypeClass*>(t));
    return hex::runtime::reverseAdmission(gameCards.quota[seat],queued,allowIfInProduction,limit,owned);
}
bool licensed(const void* owner,void* type) {
    if(!type || gState!=State::Active || !gDriver) return false;
    const int seat=seatOf(static_cast<const HouseClass*>(owner));
    return seat>=0 && cardLicense(seat,static_cast<TechnoTypeClass*>(type));
}
bool engineerCaptureBlocked(const void* actorPtr,const void* buildingPtr) {
    if(gState!=State::Active || !gDriver || !gCatalog) return false;
    auto* actor=static_cast<const InfantryClass*>(actorPtr);
    auto* building=static_cast<const BuildingClass*>(buildingPtr);
    if(!actor || !building || !actor->Owner || !building->Owner || !actor->Type) return false;
    if(!actor->Type->Engineer) return false;
    if(actor->Owner==building->Owner || actor->Owner->IsAlliedWith(building->Owner)) return false;
    return ownsEffect(building->Owner,hex::Effect::CaptureImmunity);
}
bool spyInfiltrationBlocked(const void* actorPtr,const void* buildingPtr) {
    if(gState!=State::Active || !gDriver || !gCatalog) return false;
    auto* actor=static_cast<const InfantryClass*>(actorPtr);
    auto* building=static_cast<const BuildingClass*>(buildingPtr);
    if(!actor || !building || !actor->Owner || !building->Owner || !actor->Type) return false;
    if(!actor->Type->Infiltrate && std::string_view(actor->Type->ID)!="SPY") return false;
    if(actor->Owner==building->Owner || actor->Owner->IsAlliedWith(building->Owner)) return false;
    if(building->Type && std::string_view(building->Type->ID)=="GAOREP" &&
       alliedFor(building->Owner).has("HX_A_ECO_10")) return true;
    return ownsEffect(building->Owner,hex::Effect::CaptureImmunity);
}
void cancelCaptureEntry(void* actorPtr) {
    if(gState!=State::Active || !gDriver || !gCatalog) return;
    auto* actor=static_cast<InfantryClass*>(actorPtr);
    if(!actor || !actor->Owner || !actor->Type) return;
    // Clear target/destination and switch to Guard; never consume the unit.
    actor->Guard();
}
int adjustWeaponReload(const void* unitPtr,int frames) {
    HexHookPerfScope hookPerf(false);
    if(!unitPtr || frames<=0 || !gDriver || !gCatalog || gState!=State::Active) return frames;
    auto* unit=static_cast<const TechnoClass*>(unitPtr);
    if(!unit->Owner || (mission && !missionOwned(const_cast<TechnoClass*>(unit)))) return frames;
    const int seat=seatOf(unit->Owner);
    auto* type=unit->GetTechnoType();
    if(seat<0 || !type) return frames;
    // ABRM reloads a one-round magazine. Alter the actual main gun timer
    // in MissionAllies, never the interval of the empty-magazine laser.
    if(mission && std::string_view(type->ID)=="ABRM") return frames;
    const auto w=gDriver->current().weapon(hex::House(seat),type->ID,
        typeTraitsFor(seat,type).traits);
    const auto& a=alliedSeats[seat];
    const std::string_view id=type->ID;
    if((id=="AERO" || id=="AERO2") && (mission ? mission->allies.skyActive(const_cast<TechnoClass*>(unit)) :
       gDriver->current().frame()<a.skyUntil)) frames=std::max(1,frames*5/6);
    if(id=="VIRUS" && a.has("HX_E_TOX_02")) frames=std::max(1,hex::epsilon::scale(frames,ep("HX_E_TOX_02").v3));
    if(id=="DEVO" && a.has("HX_EH_COLOSSUS_01")) frames=std::max(1,frames*100/ep("HX_EH_COLOSSUS_01").v2);
    if(hex::epsilon::tower(id) && a.has("HX_E_DEF_02") && static_cast<const BuildingClass*>(unit)->IsOverpowered)
        frames=std::max(1,hex::epsilon::scale(frames,ep("HX_E_DEF_02").v1));
    const bool airborne=unit->Target && unit->Target->IsInAir();
    if(!airborne && ((id=="APOC" && a.has("HX_LC_CATA_03")) ||
       (id=="CNTR" && a.has("HX_CN_CENT_02")))) frames=std::max(1,frames*5/6);
    if(id=="YUNRU" && a.has("HX_CN_YUN_02") && !static_cast<const InfantryClass*>(unit)->IsDeployed())
        frames=std::max(1,frames*100/115);
    if(id=="VOLKOV" && a.has("HX_USR_VOLK_02") && unit->Target && unit->SelectWeapon(unit->Target)==1)
        frames=std::max(1,frames*3/4);
    if(isIFV(id) && a.has("HX_A_IFV_12") && (unit->CurrentWeaponNumber==1 || unit->CurrentWeaponNumber==20))
        frames=std::max(1,frames*2/3);
    if(unit->Transporter && unit->Transporter->GetTechnoType() &&
       std::string_view(unit->Transporter->GetTechnoType()->ID)=="BFRT" &&
       alliedFor(unit->Transporter->Owner).has("HX_PA_ARM_21")) frames=std::max(1,frames*4/5);
    if(auto it=gUnitMods.find(unit->UniqueID);it!=gUnitMods.end() && it->second.haste)
        frames=std::max(1,frames*100/(100+it->second.haste));
    if(id=="EUREKA") if(int delay=eurekaInterval(type,a)) frames=std::min(frames,delay);
    if(id=="ZEP" && a.has("HX_S_KIR_03")) {
        const int bp=std::clamp(gCatalog->at("HX_S_KIR_03").base.v1,10000,100000);
        frames=int(std::clamp<std::int64_t>((std::int64_t(frames)*bp+5000)/10000,1,INT_MAX));
    }
    if(id=="GHTNK" && a.has("HX_FL_V1R_04") && unit->Passengers.NumPassengers>=2)
        frames=std::max(1,frames*7/10);
    if(id=="SHRAY" && a.has("HX_FH_V1C_07") && unit->Target &&
       gUnitMods[unit->UniqueID].foehn.shot==unit->Target->UniqueID) frames=std::max(1,frames*4/5);
    if((id=="BANE" || id=="BANE_N") && a.has("HX_FL_V1R_03") && !airborne &&
       gUnitMods[unit->UniqueID].foehn.together) frames=std::max(1,frames*4/5);
    if(w.reloadBP==10000) return frames;
    const int out=int(std::clamp<std::int64_t>((std::int64_t(frames)*w.reloadBP+5000)/10000,1,INT_MAX));
    if(traceEnabled) log("weapon reload type="+std::string(type->ID)+" frames="+std::to_string(frames)+
        "->"+std::to_string(out)+" bp="+std::to_string(w.reloadBP));
    return out;
}
int minimumRange(const void* ptr,int range) {
    auto* u=static_cast<const TechnoClass*>(ptr);
    if(range>3*256 && gState==State::Active && u && u->GetTechnoType() &&
       std::string_view(u->GetTechnoType()->ID)=="TARCHIA" && alliedFor(u->Owner).has("HX_FC_V1C_05")) return 3*256;
    if(range>256 && gState==State::Active && u && u->GetTechnoType() &&
       std::string_view(u->GetTechnoType()->ID)=="PROME" && alliedFor(u->Owner).has("HX_FL_V1C_05") &&
       (!mission || missionCardApplies("HX_FL_V1C_05",const_cast<TechnoClass*>(u)))) return 256;
    if(gState==State::Active && u && u->GetTechnoType() && std::string_view(u->GetTechnoType()->ID)=="IDRAG" && infHas(u,"HX_S_T4_04")) return 0;
    return range;
}
static int thorPassengerRange(const TechnoClass* unit) {
    if(!unit->InOpenToppedTransport || !unit->Transporter) return 0;
    const auto* carrier=unit->Transporter->GetTechnoType();
    if(!carrier || std::string_view(carrier->ID)!=kCloneSThor) return 0;
    return unlockCardValue("HX_EU_ARM_24",4,2);
}
int adjustWeaponRange(const void* unitPtr,int range,const void* weapon,int air) {
    HexHookPerfScope hookPerf(false);
    if(!unitPtr || range<=0 || !gDriver || !gCatalog || gState!=State::Active) return range;
    auto* unit=static_cast<const TechnoClass*>(unitPtr);
    if(!unit->Owner) return range;
    const int seat=seatOf(unit->Owner);
    auto* type=unit->GetTechnoType();
    if(seat<0 || !type) return range;
    const auto w=gDriver->current().weapon(hex::House(seat),type->ID,
        typeTraitsFor(seat,type).traits);
#if defined(HEX_STAGE_COST) && defined(HEX_GAP_DIAG)
    if(auto* f=StageProbe::current) {
        ++f->ranges;
        if(std::string_view(type->ID)=="PANTHER" && alliedSeats[seat].has("HX_EU_INF_22")) ++f->needMods;
    }
#endif
    const auto mit=gUnitMods.find(unit->UniqueID);
    const bool paladinAce=std::string_view(type->ID)=="PANTHER" && alliedSeats[seat].has("HX_EU_INF_22") &&
        mit!=gUnitMods.end() && mit->second.factoryBorn;
    if(paladinAce) range=hex::runtime::paladinCampaignRange(range);
    if(std::string_view(type->ID)=="SREF" && alliedSeats[seat].has("HX_EU_ARM_20")) {
        // Use the loaded tank mount, including map overrides and elite variants.
        auto* gun=type->GetWeapon(size_t(0),unit->Veterancy.IsElite()).WeaponType;
        if(gun) return hex::runtime::legionRange(range,gun->Range);
    }
    if(std::string_view(type->ID)=="HEPH" && alliedSeats[seat].has("HX_EH_HADES_01")) return ep("HX_EH_HADES_01").v3*256;
    range+=foehnRange(unit,type->ID,range,alliedSeats[seat],static_cast<const WeaponTypeClass*>(weapon),air);
    if(std::string_view(type->ID)=="RAMW" && weapon &&
       std::string_view(static_cast<const WeaponTypeClass*>(weapon)->ID)=="RamHackArena") return range;
    const auto extra=std::int64_t(w.rangeAdd)+thorPassengerRange(unit)+drakuvPassengerRange(unit);
    if(!extra) return range;
    const int out=int(std::clamp<std::int64_t>(std::int64_t(range)+extra*256,1,INT_MAX/2));
    if(traceEnabled) log("weapon range type="+std::string(type->ID)+" range="+std::to_string(range)+
        "->"+std::to_string(out)+" add="+std::to_string(extra));
    return out;
}
bool hasWeaponRangeModifier(const void* unitPtr) {
    HexHookPerfScope hookPerf(false);
    if(!unitPtr || !gDriver || !gCatalog || gState!=State::Active) return false;
    auto* unit=static_cast<const TechnoClass*>(unitPtr);
    if(!unit->Owner) return false;
    const int seat=seatOf(unit->Owner);
    auto* type=unit->GetTechnoType();
    if(seat<0 || !type) return false;
    if(thorPassengerRange(unit) || drakuvPassengerRange(unit)) return true;
    if(std::string_view(type->ID)=="SREF" && alliedSeats[seat].has("HX_EU_ARM_20")) return true;
    if(std::string_view(type->ID)=="PANTHER" && alliedSeats[seat].has("HX_EU_INF_22")) {
        const auto mit=gUnitMods.find(unit->UniqueID);
        if(mit!=gUnitMods.end() && mit->second.factoryBorn) return true;
    }
    if(std::string_view(type->ID)=="HEPH" && alliedSeats[seat].has("HX_EH_HADES_01")) return true;
    if(foehnRange(unit,type->ID,0,alliedSeats[seat])) return true;
    return gDriver->current().weapon(hex::House(seat),type->ID,
        typeTraitsFor(seat,type).traits).rangeAdd!=0;
}
bool canSellTechBuildingWithoutBuildup(const void* buildingPtr) {
    const auto* b=static_cast<const BuildingClass*>(buildingPtr);
    return gState==State::Active && b && b->Type && !b->Type->Unsellable &&
        b->Owner && b->Owner==b->InitialOwner && isTechBuildingUnlockModel(b->Type->ID);
}
void onBuildingProduced(void* buildingPtr) {
    if(mission) {
        mission->allies.built(static_cast<TechnoClass*>(buildingPtr));
        return;
    }
    handleProduced(static_cast<TechnoClass*>(buildingPtr));
}
bool crushBlocked(const void* victimPtr,const void* crusherPtr) {
    if(gState!=State::Active || !gDriver || !gCatalog) return false;
    auto* victim=static_cast<const TechnoClass*>(victimPtr);
    if(!victim) return false;
    (void)crusherPtr;
    // ObjectClass::IsCrushable also receives TerrainClass; check WhatAmI before TechnoClass fields.
    const auto kind=victim->WhatAmI();
    if(kind!=AbstractType::Infantry && kind!=AbstractType::Unit) return false;
    if(!victim->Owner) return false;
    if(mission) return mission->allies.crush(victim);
    return ownsEffect(victim->Owner,hex::Effect::CrushImmunity);
}
bool occupyLethalBuilding(void* ptr,void* warhead,void* owner,int damage,int health) {
    if(gState!=State::Active || !gDriver || !ptr || !warhead || epsilonWorld.dominations.empty() ||
       (gOnline && !gSync.ready())) return false;
    auto* t=static_cast<TechnoClass*>(ptr);
    if(t->WhatAmI()!=AbstractType::Building || !usable(t)) return false;
    auto* b=static_cast<BuildingClass*>(t);
    if(!hex::epsilon::occupationLethal(damage,health,b->Type->Capturable,b->IsIronCurtained())) return false;
    const std::string_view wh=static_cast<WarheadTypeClass*>(warhead)->ID;
    if(wh!="DominatorWH" && wh!="HXShockWH") return false;
    const auto now=gDriver->current().frame();
    for(auto& cast:epsilonWorld.dominations) {
        if(!hex::epsilon::occupationWindowMatch(cast.fired,cast.building,b->UniqueID,now,cast.start)) continue;
        if(cast.h<0 || cast.h>=int(gHouses.size()) || !gHouses[cast.h]) continue;
        auto* house=gHouses[cast.h];
        const auto& cards=alliedSeats[cast.h];
        if((owner && owner!=house) || !cards.has("HX_E_MIND_09") ||
           house==b->Owner || house->IsAlliedWith(b->Owner) || b->Owner->IsAlliedWith(house)) continue;
        b->SetOwningHouse(house);
        if(b->Owner!=house) return false;
        cast.building=0;
        return true;
    }
    return false;
}
// Only change the warhead argument to GetTotalDamage. The actual impact keeps
// ParadoxPrismWH and its animation. Both SREF ranks use CometWH for armor.
void* legionArmorWarhead(void* source,void* warhead) {
    if(gState!=State::Active || !source || !warhead ||
       std::string_view(static_cast<WarheadTypeClass*>(warhead)->ID)!="ParadoxPrismWH") return nullptr;
    auto* obj=static_cast<ObjectClass*>(source);
    if(obj->WhatAmI()!=AbstractType::Unit) return nullptr;
    auto* tank=static_cast<TechnoClass*>(obj);
    auto* type=tank->GetTechnoType();
    if(!type || std::string_view(type->ID)!="SREF" || !alliedFor(tank->Owner).has("HX_EU_ARM_20")) return nullptr;
    auto* gun=type->GetWeapon(0,tank->Veterancy.IsElite()).WeaponType;
    if(!gun) gun=type->GetWeapon(0,false).WeaponType;
    return gun?gun->Warhead:nullptr;
}
bool tideGateOpen(void* ownerPtr) {
    auto* owner=static_cast<HouseClass*>(ownerPtr);
    return gState==State::Active && owner && alliedFor(owner).has("HX_F_V1R_17");
}
bool tideGatePass(void* moverPtr,void* wallOwnerPtr) {
    auto* mover=static_cast<TechnoClass*>(moverPtr);
    auto* wall=static_cast<HouseClass*>(wallOwnerPtr);
    if(gState!=State::Active || !mover || !mover->Owner || !wall) return false;
    return hex::foehn::gatePass(tideGateOpen(wall),mover->Owner==wall,mover->WhatAmI()==AbstractType::Building);
}
bool tideGateImmune(void* victim,void* warhead,void* sourceHouse) {
    auto* wh=static_cast<WarheadTypeClass*>(warhead);
    return wh && std::string_view(wh->ID)=="FirestormWH" && tideGatePass(victim,sourceHouse);
}
void eagleKill(void* killer,void* victim) {
    queueEagleReload(killer,victim);
}
bool platformOnline(void* ptr) {
    auto* b=static_cast<BuildingClass*>(ptr);
    return gState==State::Active && gDriver && b && b->Type && b->Owner &&
        std::string_view(b->Type->ID)=="GACLAB" && b->Owner->HasLowPower() &&
        alliedFor(b->Owner).has("HX_A_CHR_04") && operational(b) && !b->IsUnderEMP();
}
bool powerBypass(void* superPtr) {
    auto* sw=static_cast<SuperClass*>(superPtr);
    if(gState!=State::Active || !gDriver || !gCatalog || !sw || !sw->Type || !sw->Owner || !sw->Owner->HasLowPower())
        return false;
    const int h=seatOf(sw->Owner);
    if(h<0) return false;
    const auto& a=alliedSeats[h];
    const std::string_view id=sw->Type->ID;
    if(a.has("HX_A_CHR_04") && sw->IsPresent && sw->IsReady &&
       (id=="ChronoliftSpecial" || id=="PostliftSpecial" || id=="WarpMinersSpecial" || id=="KingsnakesSpecial" || id=="PaladinAidSpecial")) {
        for(auto* b:sw->Owner->Buildings)
            if(platformOnline(b) && b->IsPowerOnline()) return true;
    }
    if(a.has("HX_S_NUK_02") && gCatalog->all().count("HX_S_NUK_02")) {
        const auto& ids=gCatalog->at("HX_S_NUK_02").powerIds;
        if(std::find(ids.begin(),ids.end(),sw->Type->ID)!=ids.end()) return true;
    }
    return false;
}
bool reactorBonus(const void* ptr) {
    if(gState!=State::Active) return false;
    if(mission) return mission->allies.hasTurbines(static_cast<const HouseClass*>(ptr));
    const auto& cards=alliedFor(static_cast<const HouseClass*>(ptr));
    return cards.has("HX_S_NUK_01") || cards.has("HX_E_ECO_03");
}
int adjustReactorOutput(const void* ptr,const char* model,int output,void* building) {
    if(gState!=State::Active || !model || output<=0) return output;
    if(mission) return mission->allies.power(static_cast<BuildingClass*>(building),output);
    const auto& cards=alliedFor(static_cast<const HouseClass*>(ptr));
    if(!strcmp(model,"NANRCT") && cards.has("HX_S_NUK_01")) return output+output/2;
    if(!strcmp(model,"YAPOWR") && cards.has("HX_E_ECO_03")) {
        const int bp=ep("HX_E_ECO_03").v1;
        if(bp>0) return hex::epsilon::scale(output,bp);
    }
    return output;
}
int adjustDrain(int drain,void* owner,void* building) {
    if(gState!=State::Active || !gDriver) return drain;
    const int seat=seatOf(static_cast<const HouseClass*>(owner));
    if(seat<0) return drain;
    auto* b=static_cast<BuildingClass*>(building);
    if(mission) return mission->production.drain(drain,b);
    if(b && b->Type && gCatalog) {
        const auto stats=gDriver->current().query(hex::House(seat),categoryOf(b->Type),b->Type->ID,nullptr,productTags(seat,b->Type));
        return hex::runtime::powerDrain(drain,stats.powerDrainBP);
    }
    const int bp=b && b->Type && hex::runtime::superIndex(b->Type->ID)>=0 ? gSuperDrain[seat] : gDrainBP[seat];
    return hex::runtime::powerDrain(drain,bp);
}

int buildLimit(const void* owner,void* ptr,int base) {
    if(gState!=State::Active || !gDriver || !ptr) return base;
    const int seat=seatOf(static_cast<const HouseClass*>(owner));
    if(seat<0 || (mission && (mission->suspended || !missionController(gHouses.front())))) return base;
    auto* type=static_cast<TechnoTypeClass*>(ptr);
    const auto& cards=alliedSeats[seat];
    const std::string_view model=type->ID;
    base=hex::runtime::heroBaseLimit(model,base,cards.has("HX_ES_RASH_01") || cards.has("HX_F_V1P_12"));
    if(model==kCloneStatue) return 4;
    if(model==kCloneShin || model==kCloneSThor || model==kCloneSmamm || model==kClonePerun ||
       model==kCloneCbris || model==kCloneDhandL || model==kCloneDhandR) return 1;
    if(isUnlockCloneModel(model)) return INT_MAX;
    if(isTechBuildingUnlockModel(model)) return techBuildingLimitForId(model);
    if((model=="GOTTER" && cards.has("HX_EH_ILK_03")) ||
       ((model=="YAMREF" || model=="SMIN") && cards.has("HX_E_BLD_03"))) return INT_MAX;
    if(gDriver && gCatalog) {
        const int bonus=gDriver->current().buildLimitBonus(hex::House(seat),type->ID,
            typeTraitsFor(seat,type).traits);
        if(bonus>0) {
            if(base>0 && base<INT_MAX-bonus) base+=bonus;
            // Native unlimited units load BuildLimit as INT_MAX; a positive
            // License baselines convert INT_MAX first; generic bonuses such as
            // WarBehemoth (gBehemothBonus below) still stack on top afterwards.
            else if(base==INT_MAX && hex::epsilon::license(model)) base=bonus;
        }
    }
    if(gBehemothBonus[seat] && (hex::runtime::epic(type->ID) || hex::runtime::hero(type->ID))
       && base>0 && base<INT_MAX-gBehemothBonus[seat])
        return base+gBehemothBonus[seat];
    if(gSteel[seat] && base>1 && type->WhatAmI()==AbstractType::BuildingType) {
        auto* b=static_cast<BuildingTypeClass*>(type);
        if(b->Factory==AbstractType::InfantryType || b->Factory==AbstractType::UnitType ||
           b->Factory==AbstractType::AircraftType || b->Helipad) return 1;
    }
    return base;
}

// Ares owns CanCapture from 0x471C96 onward and returns directly to 0x471D2E/0x471D35,
// so inner hooks at 0x471D19 never run. Boost MaxControlNodes only for the duration
// of that call and restore it from both exits, preserving every native/Ares check.
namespace {
struct CaptureCapacity {
    CaptureManagerClass* manager;
    int original;
    unsigned entryStack;
};
std::vector<CaptureCapacity> gMindControlCapSaved;
}

int mindControlCanCapture(void* mgrPtr,void* targetPtr,unsigned entryStack) {
    auto* mgr=static_cast<CaptureManagerClass*>(mgrPtr);
    auto* target=static_cast<TechnoClass*>(targetPtr);
    if(gState!=State::Active || !gDriver || !gCatalog || !mgr || !target || !mgr->Owner) return 0;
    if((target->AbstractFlags&AbstractFlags::Techno)==AbstractFlags::None) return 0;
    auto* owner=mgr->Owner->Owner;
    if(!owner) return 0;
    if(gMindControlCapSaved.size()>=64) return 0;
    if(epModel(mgr->Owner)=="YURIX" && alliedFor(owner).has("HX_EP_YURI_01")) {
        auto* type=target->GetTechnoType();
        if(!type || type->ImmuneToPsionics) return -1;
        const bool building=target->WhatAmI()==AbstractType::Building;
        const bool machine=epsilonWorld.yuriGroundArmor.contains(type->Armor);
        if(building || machine) {
            if(building && static_cast<BuildingTypeClass*>(type)->Wall) return -1;
            if(!building && (!epGround(target) || type->Naval || type->ConsideredAircraft || type->BalloonHover))
                return -1;
            if(!usable(target) || target==mgr->Owner || target->Owner==owner ||
               owner->IsAlliedWith(target->Owner) || target->IsMindControlled() || target->MindControlledByHouse)
                return -1;
            return 1;
        }
    }
    if(!mgr->InfiniteMindControl && mgr->MaxControlNodes>1 &&
       mgr->ControlNodes.Count>=mgr->MaxControlNodes && owner->Type && owner->Type->SideIndex==2) {
        gMindControlCapSaved.push_back({mgr,mgr->MaxControlNodes,entryStack});
        mgr->MaxControlNodes=mgr->ControlNodes.Count+1;
    }
    return 0;
}

void mindControlRestoreCapacity(unsigned entryStack) {
    // A nested eligibility query that did not change capacity must not pop
    // a surrounding query's saved limit.
    if(gMindControlCapSaved.empty() || gMindControlCapSaved.back().entryStack!=entryStack) return;
    const auto saved=gMindControlCapSaved.back();
    gMindControlCapSaved.pop_back();
    saved.manager->MaxControlNodes=saved.original;
}

void mindControlResetCapacity() {
    gMindControlCapSaved.clear();
}
bool ammoActive() {
    if(gState!=State::Active) return false;
    for(size_t h=0;h<gHouses.size() && h<8;++h)
        if(gAmmo[h].antiInfantry || gAmmo[h].antiArmor) return true;
    return false;
}
bool damagePipelineActive(const void* warhead) {
    const bool active=gState==State::Active && gDriver;
    const bool modifiers=active && (gCombatMods || !beaconDecay.empty() || !gEffectMods.empty() || ammoActive());
    return hex::inf::damageEnabled(active,modifiers,warhead,gInfIronResidueWH);
}
bool replaceJaguarCrew(const void* unit) {
    if(gState!=State::Active || !unit) return false;
    for(const auto& p:pilotRescues) if(p.vehicle==unit && static_cast<const TechnoClass*>(unit)->UniqueID==p.id)
        return true;
    return false;
}
bool ignoreVultureCloud(const void* particle,void* victim) {
    if(gState!=State::Active || vultureClouds.empty() || !particle || !victim) return false;
    auto* part=static_cast<const ParticleClass*>(particle);
    auto* sys=part->ParticleSystem;
    auto* obj=static_cast<ObjectClass*>(victim);
    if(!sys || !part->Type || !part->Type->Warhead || (obj->AbstractFlags&AbstractFlags::Techno)==AbstractFlags::None) return false;
    const auto it=vultureClouds.find(sys->UniqueID);
    if(it==vultureClouds.end()) return false;
    auto* from=gHouses[it->second];
    auto* to=static_cast<TechnoClass*>(obj)->Owner;
    return hex::soviet::vultureCloud(from && from==sys->OwnerHouse,to && (from==to || (from && from->IsAlliedWith(to))),
        part->Type->ID,part->Type->Warhead->ID);
}
int adjustDamage(int amount,void* source,void* target,void* warhead,void* owner) {
    HexHookPerfScope hookPerf(true);
    if(amount<=0 || !target || !damagePipelineActive(warhead)) return amount;
    auto* to=static_cast<TechnoClass*>(target);
    if(!to || !to->Owner || !to->GetTechnoType()) return amount;
    if(mission) {
        auto* from=static_cast<TechnoClass*>(source);
        auto* wh=static_cast<WarheadTypeClass*>(warhead);
        auto* sourceHouse=static_cast<HouseClass*>(owner);
        const int value=missionDamage(amount,from,to,wh,sourceHouse);
        const int projected=mission->allies.damage(value,from,to,wh,sourceHouse);
        const int tactical=mission->tactics.damage(amount,from,to,wh,sourceHouse);
        if(tactical<=amount) return int(std::min<std::int64_t>(projected,std::int64_t(amount)*2));
        return int(std::min<std::int64_t>({INT_MAX,std::int64_t(amount)*2,
            std::int64_t(projected)+tactical-amount}));
    }
    auto* bomber=static_cast<TechnoClass*>(source);
    if(bomber && bomber->Owner && warhead && bomber->GetTechnoType() &&
       hex::soviet::vultureBomb(bomber->GetTechnoType()->ID,static_cast<WarheadTypeClass*>(warhead)->ID) &&
       (bomber->Owner==to->Owner || bomber->Owner->IsAlliedWith(to->Owner)) &&
       alliedFor(bomber->Owner).has("HX_LC_HIJACK_02")) return 0;
    auto* from=source?static_cast<TechnoClass*>(source):nullptr;
    const int defender=seatOf(to->Owner);
    if(warhead && warhead==gInfIronResidueWH && !infIronResidueAllowed(to)) return 0;
    if(defender>=0) infRecordLionHit(from,to,static_cast<WarheadTypeClass*>(warhead));
    if(defender>=0) infOnSalamanderBeam(from,to,static_cast<WarheadTypeClass*>(warhead));
    if(!truckBlasts.empty() && warhead && truckBlasts.back().fringe.warhead==static_cast<WarheadTypeClass*>(warhead)->ID) {
        auto& fringe=truckBlasts.back().fringe;
        auto* firingHouse=gHouses[fringe.seat];
        if(from!=to && (firingHouse==to->Owner || firingHouse->IsAlliedWith(to->Owner))) return 0;
        hex::runtime::removeNativeHit(fringe.hits,to->UniqueID);
    }
    if(!madImpacts.empty()) {
        const auto& hit=madImpacts.back();
        if(hit.seat>=0 && hit.wh && hit.wh==warhead && hex::foehn::madWarhead(hit.wh->ID)) {
            auto* house=gHouses[hit.seat];
            if(house==to->Owner || house->IsAlliedWith(to->Owner)) return 0;
        }
    }
    // Delivered robots are neutral, so apply their cast-specific clock before
    // the defender-seat early return. Direct artillery hits stay unscaled.
    if(!beaconDecay.empty() && warhead && to->WhatAmI()==AbstractType::Building) {
        auto it=beaconDecay.find(to->UniqueID);
        if(it!=beaconDecay.end())
            return it->second.apply(amount,static_cast<WarheadTypeClass*>(warhead)->ID);
    }
    if(erasedUnits.count(to->UniqueID)) return amount;
    // Buildings may be neutral and have no draft seat. Attribute the 0.8-cell
    // splash to the firing house even if the gunner has since died.
    if(to->WhatAmI()==AbstractType::Building) {
        int h=kingsImpacts.empty()?-1:kingsImpacts.back().seat;
        if(h<0 && from && from->GetTechnoType()) {
            const std::string_view id=from->GetTechnoType()->ID;
            if(id=="KINGS" || (id=="KNIGHT" && from->Transporter &&
                alliedFor(from->Owner).has("HX_F_V1R_03") && from->Transporter->GetTechnoType() &&
                std::string_view(from->Transporter->GetTechnoType()->ID)=="JACKAL")) h=seatOf(from->Owner);
        }
        if(h>=0 && h<int(gHouses.size()) && alliedSeats[h].has("HX_F_V1C_02") &&
           gHouses[h]!=to->Owner && !gHouses[h]->IsAlliedWith(to->Owner))
            amount=int(std::min<std::int64_t>(INT_MAX,(std::int64_t(amount)*13+5)/10));
    }
    if(gDriver && warhead) {
        const std::string_view wh=static_cast<WarheadTypeClass*>(warhead)->ID;
        if(wh=="Cuttering" || wh=="CutteringB" || wh=="MegaslashWH")
            amount=slashDamage(from,to,amount);
        // After native armor and immunity, before defensive cards and shields.
        if(wh=="AlizeGunWH" && from && from->GetTechnoType() &&
           std::string_view(from->GetTechnoType()->ID)=="SIBFIN" &&
           alliedFor(from->Owner).has("HX_FH_V1P_06")) amount=std::max(200,amount);
    }
    if(defender<0) return amount;
    // 补位战术 B02：受击中断脱战计时，30 秒后重新开始每 30 秒回复。
    if(gDriver && to->WhatAmI()!=AbstractType::Building && tacticBonus(defender,"B02")>0)
        gUnitMods[to->UniqueID].tacticHealNext=gDriver->current().frame()+30*hex::TicksPerSecond;
    if(!to->IsIronCurtained() && gDriver) {
        auto psiIt=gUnitMods.find(to->UniqueID);
        if(psiIt!=gUnitMods.end() && psiIt->second.infil.psiShield.tryBlock(gDriver->current().frame())) return 0;
    }
    amount=infRamDamageTaken(to,amount);
    if(!amount) return 0;
    if(tideGateImmune(to,warhead,owner)) return 0;
    if(epsilonWorld.active) amount=epsilonDamage(from,to,amount,static_cast<WarheadTypeClass*>(warhead),static_cast<HouseClass*>(owner));
    if(!amount) return 0;
    amount=sovietDamage(from,to,amount,static_cast<WarheadTypeClass*>(warhead));
    if(!amount) return 0;
    int damage=alliedDamage(from,to,amount,static_cast<WarheadTypeClass*>(warhead));
    if(damage>0 && gDriver && gCombatMods)
        damage=foehnDamage(from,to,damage,static_cast<WarheadTypeClass*>(warhead));
    if(damage<=0) return damage;
    if(gCombatMods && gDriver) {
        const int attacker=from && from->Owner?seatOf(from->Owner):-1;
        auto* fromType=from?from->GetTechnoType():nullptr;
        auto* toType=to->GetTechnoType();
        const std::string atkModel=fromType?fromType->ID:"";
        const std::string defModel=toType?toType->ID:"";
        static const std::vector<hex::Id> kOtherTraits=hex::productTraits(hex::Category::Other,hex::ProductTags{});
        std::vector<hex::Id> atkFallback;
        const std::vector<hex::Id>* atkT=&kOtherTraits;
        if(fromType && attacker>=0) atkT=&typeTraitsFor(attacker,fromType).traits;
        else if(fromType) {
            atkFallback=hex::productTraits(categoryOf(fromType),hex::ProductTags{});
            atkT=&atkFallback;
        }
        const auto& defT=typeTraitsFor(defender,toType).traits;
        const auto mods=gDriver->current().combatTraits(hex::House(attacker),hex::House(defender),atkModel,defModel,*atkT,defT);
        if(mods.totalBP()!=10000) {
            damage=int(std::clamp<std::int64_t>((std::int64_t(damage)*mods.totalBP()+5000)/10000,1,INT_MAX));
            if(traceEnabled && gAmmoSamples<30) {
                ++gAmmoSamples;
                log("combat defender="+std::to_string(defender)+" attacker="+std::to_string(attacker)+
                    " model="+(defModel.empty()?std::string("-"):defModel)+
                    " bp="+std::to_string(mods.totalBP())+" damage="+std::to_string(amount)+"->"+std::to_string(damage));
            }
        }
    }
    if(gDriver && gState==State::Active) {
        const auto& am=effectModsFor(from?from->UniqueID:0);
        const auto& dm=effectModsFor(to->UniqueID);
        const int bp=int(std::int64_t(am.damageDealtBP)*dm.damageTakenBP/10000);
        if(bp!=10000)
            damage=int(std::clamp<std::int64_t>((std::int64_t(damage)*bp+5000)/10000,1,INT_MAX));
        if(from && from->Transporter && from->Transporter->Owner) {
            const int carrierSeat=seatOf(from->Transporter->Owner);
            auto* carrierType=from->Transporter->GetTechnoType();
            if(carrierSeat>=0 && carrierType) {
                const auto cw=gDriver->current().weapon(hex::House(carrierSeat),carrierType->ID,
                    typeTraitsFor(carrierSeat,carrierType).traits);
                if(cw.passengerWeaponBP!=10000)
                    damage=int(std::clamp<std::int64_t>((std::int64_t(damage)*cw.passengerWeaponBP+5000)/10000,1,INT_MAX));
            }
        }
    }
    // 补位战术 B01/B03：己方载具对载具、步兵对步兵伤害增加 X%。
    if(damage>0 && from && from->Owner && from->GetTechnoType() && to->Owner && to->GetTechnoType() &&
       opponents(from->Owner,to->Owner)) {
        const int attacker=seatOf(from->Owner);
        if(attacker>=0) {
            const auto ac=categoryOf(from->GetTechnoType()),dc=categoryOf(to->GetTechnoType());
            const int bonus=ac==hex::Category::Vehicle && dc==hex::Category::Vehicle?tacticBonus(attacker,"B01"):
                ac==hex::Category::Infantry && dc==hex::Category::Infantry?tacticBonus(attacker,"B03"):0;
            if(bonus>0)
                damage=int(std::clamp<std::int64_t>((std::int64_t)damage*(100+bonus)/100,1,INT_MAX));
        }
    }
    if(auto it=gUnitMods.find(to->UniqueID);it!=gUnitMods.end()) {
        auto& state=it->second;
        if(state.markedUntil>gDriver->current().frame()) damage=damage*115/100;
        if(state.domeUntil>gDriver->current().frame()) damage=std::max(1,damage/99);
        state.foehn.shields.expire(gDriver->current().frame());
        damage=state.foehn.shields.absorb(damage);
        state.epsilon.shields.expire(gDriver->current().frame());
        damage=state.epsilon.shields.absorb(damage);
        damage=state.infil.capShield.absorb(damage,gDriver->current().frame());
        if(state.shield>0) {
            damage=hex::runtime::shieldLoss(state.shield,damage);
        }
        if(state.glacialEnd>gDriver->current().frame() && state.glacialTier>=2) {
            damage=std::max(1,damage*(state.glacialNativeEnd>gDriver->current().frame()?4:1)/5);
            if(from && opponents(from->Owner,to->Owner) && damage>=5)
                reflected.push_back({to->UniqueID,from->UniqueID,damage/5});
        }
        state.regen=gDriver->current().frame()+120;
    }
    if(damage<=0 && from && from->Owner && opponents(from->Owner,to->Owner) && gAmmoSamples<60) {
        ++gAmmoSamples;
        log("absorbed target="+std::string(to->GetTechnoType()->ID)+" source="+from->GetTechnoType()->ID+
            " raw="+std::to_string(amount)+" shieldRemaining="+std::to_string(gUnitMods[to->UniqueID].shield));
    }
    if(damage<=0) return 0;
    if(!ammoActive() || !source || !warhead || !from || !from->Owner || to->Owner==from->Owner ||
       from->Owner->IsAlliedWith(to->Owner)) return damage;
    const int seat=seatOf(from->Owner);
    if(seat<0) return damage;
    const bool inf=to->WhatAmI()==AbstractType::Infantry;
    if(!inf && to->WhatAmI()!=AbstractType::Unit) return damage;
    const auto& ammo=gAmmo[seat];
    if(!(inf?ammo.antiInfantry:ammo.antiArmor)) return damage;
    auto* type=to->GetTechnoType();
    if(!type) return damage;
    // Use the game's armor table, including Ares custom armor indices.
    const int bp=MapClass::GetTotalDamage(10000,static_cast<WarheadTypeClass*>(warhead),type->Armor,0);
    const int pct=ammo.ammoPercent(inf,bp);
    const int scaled=int(std::clamp<std::int64_t>((std::int64_t(damage)*pct+50)/100,1,INT_MAX));
    if(traceEnabled && gAmmoSamples<30) {
        ++gAmmoSamples;
        log("ammo house="+std::to_string(seat)+" target="+std::string(type->ID)+" ratio="+std::to_string(bp)+" pct="+std::to_string(pct)+
            " damage="+std::to_string(damage)+"->"+std::to_string(scaled));
    }
    return scaled;
}

bool erasedSource(void* ptr) {
    auto* u=static_cast<TechnoClass*>(ptr);
    return gState==State::Active && u && u->Health<=0 && (erasedUnits.count(u->UniqueID) ||
        (u->GetTechnoType() && std::string_view(u->GetTechnoType()->ID)=="NANRCT" &&
         alliedFor(u->Owner).has("HX_S_NUK_02")));
}
bool suppressNuclearReactorDeath(void* ptr) {
    auto* unit=static_cast<TechnoClass*>(ptr);
    return gState==State::Active && gDriver && unit && unit->Owner && unit->GetTechnoType() &&
        std::string_view(unit->GetTechnoType()->ID)=="NANRCT" && alliedFor(unit->Owner).has("HX_S_NUK_02");
}
// Phase erasure (HX_A_CHR_13, Plan A): nullify lethal non-chrono hit, then hand the victim to a
// genuine engine TemporalClass at a safe point. Run its native Update synchronously there.

static bool isPhaseVictimSafe(TechnoClass* v) {
    if(!usable(v) || v->IsCrashing || !v->GetTechnoType() || !v->Owner) return false;
    auto* type=v->GetTechnoType();
    auto* beam=WarheadTypeClass::Find("ChronoBeam");
    const bool effective=beam && type->Warpable && MapClass::GetTotalDamage(10000,beam,type->Armor,0)>0;
    return hex::runtime::phaseTargetEligible(type->Warpable,effective,
        v->TemporalTargetingMe!=nullptr,v->TemporalImUsing!=nullptr,
        v->BeingWarpedOut || v->WarpingOut,v->Transporter!=nullptr,
        std::string_view(type->ID)=="CLEG",usable(v)) && !v->IsIronCurtained();
}
static TechnoClass* phaseLiveTechno(hex::Key id) {
    if(!id) return nullptr;
    for(auto* t:TechnoClass::Array)
        if(t && t->UniqueID==id && usable(t)) return t;
    return nullptr;
}
static TemporalClass* phaseLiveBeam(TemporalClass* candidate) {
    return hex::runtime::findBeamByPointer(TemporalClass::Array,candidate);
}
// Safe-point only (never inside ReceiveDamage or Temporal::Update): native JustLetGo + native
// scalar deleting destructor (0x71B1B0 removes this from TemporalClass::Array and frees via 0x7C8B3D).
// Note: YRpp ~TemporalClass is RX={} (empty), so GameDelete alone must never be used here.
static void clearOwnerSlotForPointer(TemporalClass* beam) {
    if(!beam || !beam->Owner) return;
    // Compare pointer values only; never dereference a possibly stale Owner pointer.
    for(auto* t:TechnoClass::Array)
        if(t && t==beam->Owner) { if(t->TemporalImUsing==beam) t->TemporalImUsing=nullptr; break; }
}
static void retireNativePhaseBeam(TemporalClass* beam,hex::Key victimId) {
    // Only beams allocated by this card's jobs may be retired; native Legionnaire beams are never owned here.
    if(!beam || phaseOwnedBeams.erase(beam)==0 || !phaseLiveBeam(beam)) return;
    clearOwnerSlotForPointer(beam);
    // Never clear a TemporalTargetingMe slot now owned by a different beam.
    auto* target=hex::runtime::registeredPointer(TechnoClass::Array,beam->Target);
    if(!target || target->UniqueID!=victimId || target->TemporalTargetingMe!=beam) beam->Target=nullptr;
    using JustLetGoFn=void (__thiscall*)(void*);
    reinterpret_cast<JustLetGoFn>(0x71AD40)(beam);
    if(!phaseLiveBeam(beam)) return;
    using ScalarDtorFn=void* (__thiscall*)(void*,unsigned int);
    reinterpret_cast<ScalarDtorFn>(0x71B1B0)(beam,1u);
}
bool phaseEraseIntercept(void* victimPtr,void* attackerPtr,void* whPtr,int damage,int currentHealth) {
    auto* v=static_cast<TechnoClass*>(victimPtr);
    auto* k=static_cast<TechnoClass*>(attackerPtr);
    if(gState!=State::Active || !gDriver || !v || !k || !v->Owner || !k->Owner || damage<=0 || currentHealth<=0 || damage<currentHealth) return false;
    if(gOnline && !gSync.ready()) return false;
    if(!opponents(k->Owner,v->Owner)) return false;
    auto* wh=static_cast<WarheadTypeClass*>(whPtr);
    if(!wh) return false;
    const std::string_view whId=wh->ID;
    const std::string_view kid=k->GetTechnoType()&&k->GetTechnoType()->ID?k->GetTechnoType()->ID:"";
    const int killerSeat=seatOf(k->Owner);
    const bool hasCard=killerSeat>=0 && killerSeat<8 ? alliedSeats[killerSeat].has("HX_A_CHR_13") : alliedFor(k->Owner).has("HX_A_CHR_13");
    if(!hex::runtime::phaseKillerEligible(kid=="CLEG",whId=="ChronoBeam",hasCard,true)) return false;
    if(!isPhaseVictimSafe(v)) return false;
    // Never queue twice for the same already-scheduled victim in the same frame window.
    if(phaseJobs.count(v->UniqueID)) return true;
    PhaseJob job; job.ownerId=k->UniqueID; job.seat=killerSeat; job.finalDamage=damage; job.warhead=wh;
    phaseJobs[v->UniqueID]=job;
    // erasedUnits marker is added only after a native beam actually attaches, so a victim
    // killed by other damage while still queued runs the normal death/loss chain.
    log("phase erase scheduled victim="+std::to_string(v->UniqueID)+" killer="+std::to_string(k->UniqueID));
    return true;
}
bool phaseErase(void* victim,void* killer) {
    (void)killer;
    auto* v=static_cast<TechnoClass*>(victim);
    return v && erasedUnits.count(v->UniqueID)!=0;
}
bool phaseBeamActive(void* ptr) {
    return ptr && ptr==activePhaseBeam;
}
// Health can still be positive: UnlinkPointer (0x6B7CD8) then leaves ordinary aircraft
// in their slots. Use registered managers, not the potentially stale SpawnOwner backlink.
static bool unlinkPhaseAircraft(AircraftClass* child,bool committed) {
    // KillNodes can transfer a flight to Kamikaze (0x6B71B7).
    const bool released=hex::runtime::removePhaseKamikaze(Kamikaze::Instance,child);
    if(!released) {
        log("phase kamikaze removal failed id="+std::to_string(child->UniqueID));
        if(!committed) return false;
    }
    for(auto* mgr:SpawnManagerClass::Array) if(mgr)
        hex::runtime::detachSpawnSlotsForUnit(mgr->SpawnedNodes,child,mgr->RegenRate,SpawnNodeStatus::Dead);
    child->SpawnOwner=nullptr;
    return released;
}
// Existing SF_MountUninit: after Limbo, immediately before IsAlive=false and deferred deletion.
// Do not start a respawn merely because Fire attached; Update can still be cancelled.
void observePhaseUninit(void* object) {
    if(!activePhaseRemoval || activePhaseRemoval->ptr!=object) return;
    auto* unit=static_cast<TechnoClass*>(object);
    if(activePhaseRemoval->observe(object,unit->UniqueID) && unit->WhatAmI()==AbstractType::Aircraft)
        unlinkPhaseAircraft(static_cast<AircraftClass*>(unit),true);
}
using PhaseFlight=hex::runtime::PhaseIdentity<AircraftClass>;
static void finishPhaseFlights(const std::vector<PhaseFlight>& flights,
                               hex::runtime::PhaseIdentity<TechnoClass> carrier,HouseClass* house) {
    for(const auto& flight:flights) {
        auto* child=hex::runtime::resolvePhaseFlight(flight,AircraftClass::Array,carrier,TechnoClass::Array,house);
        if(!child) continue;
        // A new slot owner can precede the reverse link during a transfer.
        bool adopted=false;
        for(auto* mgr:SpawnManagerClass::Array) if(mgr && mgr->Owner!=carrier.ptr)
            for(auto* slot:mgr->SpawnedNodes) if(slot && slot->Unit==child) adopted=true;
        if(adopted) continue;
        const auto pos=child->GetCenterCoords();
        if(!unlinkPhaseAircraft(child,false)) continue;
        erasedUnits.insert(flight.id);
        child->UnInit();
        erasedUnits.erase(flight.id);
        if(auto* remaining=flight.resolve(AircraftClass::Array);remaining && remaining->IsAlive) {
            log("phase child still live id="+std::to_string(flight.id));
            continue;
        }
        if(RulesClass::Instance->WarpAway) GameCreate<AnimClass>(RulesClass::Instance->WarpAway,pos);
    }
}
void processPhaseErasureJobs(hex::Frame) {
    std::map<hex::Key,PhaseJob> jobs;
    jobs.swap(phaseJobs);
    for(const auto& [vid,job]:jobs) {
        auto* victim=phaseLiveTechno(vid);
        if(!victim || !isPhaseVictimSafe(victim) || job.seat<0 || job.seat>=int(gHouses.size())) continue;
        auto* killer=phaseLiveTechno(job.ownerId);
        if(killer && killer->Owner==gHouses[job.seat] && opponents(killer->Owner,victim->Owner) &&
           !killer->TemporalImUsing && !killer->TemporalTargetingMe && alliedSeats[job.seat].has("HX_A_CHR_13")) {
            using AllocFn=void* (__cdecl*)(unsigned int);
            if(auto* mem=reinterpret_cast<AllocFn>(0x7C8E17)(0x50)) {
                reinterpret_cast<void (__thiscall*)(void*,TechnoClass*)>(0x71A4E0)(mem,killer);
                auto* beam=static_cast<TemporalClass*>(mem);
                phaseOwnedBeams.insert(beam);
                const hex::runtime::PhaseIdentity<TechnoClass> identity{victim,vid};
                auto* house=victim->Owner;
                std::vector<PhaseFlight> flights;
                // Fire invokes KillNodes at 0x71AF39 BEFORE its own CanWarpTarget at 0x71AF69.
                auto* mgr=hex::runtime::registeredPointer(SpawnManagerClass::Array,victim->SpawnManager);
                if((!victim->SpawnManager || (mgr && mgr->Owner==victim)) && beam->CanWarpTarget(victim)) {
                    if(mgr) hex::runtime::collectPhaseFlights(mgr->SpawnedNodes,AircraftClass::Array,victim,flights);
                    reinterpret_cast<void (__thiscall*)(void*,TechnoClass*)>(0x71AF20)(beam,victim);
                }
                victim=identity.resolve(TechnoClass::Array);
                killer=phaseLiveTechno(job.ownerId);
                hex::runtime::PhaseRemoval removal{victim,vid};
                if(victim && victim->IsAlive && killer && (!killer->TemporalImUsing || killer->TemporalImUsing==beam) && phaseLiveBeam(beam) &&
                   beam->Owner==killer && beam->Target==victim && victim->TemporalTargetingMe==beam) {
                    killer->TemporalImUsing=beam;
                    beam->WarpRemaining=0;
                    erasedUnits.insert(vid);
                    activePhaseBeam=beam;
                    activePhaseRemoval=&removal;
                    reinterpret_cast<void (__thiscall*)(TemporalClass*)>(0x71A760)(beam);
                    activePhaseRemoval=nullptr;
                    activePhaseBeam=nullptr;
                    erasedUnits.erase(vid);
                }
                // TemporalClass UniqueID is always -1: retire strictly by local pointer identity.
                retireNativePhaseBeam(beam,vid);
                // Update may have freed beam; compare pointer values only and never dereference it here.
                if(auto* owner=hex::runtime::registeredPointer(TechnoClass::Array,killer);
                   owner && owner->UniqueID==job.ownerId && owner->TemporalImUsing==beam)
                    owner->TemporalImUsing=nullptr;
                auto* remaining=identity.resolve(TechnoClass::Array);
                if(removal.confirmed(remaining && remaining->IsAlive)) {
                    finishPhaseFlights(flights,identity,house);
                    continue;
                }
                if(!remaining || !remaining->IsAlive) {
                    // A replacement UnInit can bypass SF_MountUninit. Only repair a still
                    // registered, positively identified dead aircraft; never follow an old pointer.
                    if(remaining && remaining->WhatAmI()==AbstractType::Aircraft)
                        unlinkPhaseAircraft(static_cast<AircraftClass*>(remaining),true);
                    log("phase removal not observed id="+std::to_string(vid));
                    continue;
                }
            }
        }
        victim=phaseLiveTechno(vid);
        if(!victim || !isPhaseVictimSafe(victim)) continue;
        // A refused/cancelled beam must not turn the intercepted hit into a free survival.
        // IgnoreDefenses skips the armor and card modifiers already applied at 0x5F5498.
        int damage=job.finalDamage;
        killer=phaseLiveTechno(job.ownerId);
        victim->ReceiveDamage(&damage,0,job.warhead,killer,true,false,gHouses[job.seat]);
        log("phase erase replay victim="+std::to_string(vid));
    }
}
static bool needsAirMissile(TechnoClass* u) {
    auto* type=u->GetTechnoType();
    const bool elite=u->Veterancy.IsElite();
    auto aa=[&](size_t i) {
        auto* w=type->GetWeapon(i,elite).WeaponType;
        if(!w && elite) w=type->GetWeapon(i,false).WeaponType;
        return w && w->Projectile && w->Projectile->AA;
    };
    return hex::runtime::needsAirSlot(aa(0),aa(1));
}
bool airSlot(void* unit,void* target) {
    if(gState!=State::Active || !unit || !target || !gDriver) return false;
    auto* u=static_cast<TechnoClass*>(unit);
    if(!u->Owner) return false;
    const auto& seat=alliedFor(u->Owner);
    if(!seat.hasMountRules || seat.cards.empty()) return false;
    if(mission && !mission->allies.aircraft(u)) return false;
    auto* type=u->GetTechnoType();
    if(!type) return false;
    const std::string_view model=type->ID;
    if(model=="FASWPR" && seat.has("HX_F_V1P_09") && closeTo(u,"FAMSA",9))
        return static_cast<AbstractClass*>(target)->IsInAir();
    if((model=="VIPER" && seat.has("HX_FC_V1R_06")) ||
       (model=="CTNK" && seat.has("HX_CN_QILIN_02")))
        return static_cast<AbstractClass*>(target)->IsInAir() && WeaponTypeClass::Find("MammothTusk");
    if(!seat.has("HX_A_AIR_01") || !hex::runtime::airTrainingFlier(model)) return false;
    auto* t=static_cast<AbstractClass*>(target);
    return t->IsInAir() && needsAirMissile(u) && WeaponTypeClass::Find("MammothTusk");
}
void notePassengerShot(void* unit,void* warhead) {
    if(gState!=State::Active || !gDriver || !unit || !warhead) return;
    auto* u=static_cast<TechnoClass*>(unit);
    if(!mission) passengerShotUntil[{u->UniqueID,static_cast<WarheadTypeClass*>(warhead)}]=gDriver->current().frame()+600;
}
void inheritSmokeSalvo(unsigned original,unsigned extra) {
    if(auto it=smokeRockets.find(original);it!=smokeRockets.end()) smokeRockets[extra]=it->second;
}
void prepareShot(void* unit,void* projectile,int slot) {
    if(gState!=State::Active || !gDriver || !unit || !projectile) return;
    auto* u=static_cast<TechnoClass*>(unit);
    auto* b=static_cast<BulletClass*>(projectile);
    if(!u->GetTechnoType() || !b->WeaponType) return;
    if(mission) {
        mission->allies.prepareShot(u,b,slot);
        mission->epsilon.prepareShot(u,b,slot);
        return;
    }
    onLaunch(b->UniqueID,u);
    infiltrationPrepareShot(u,b,slot);
    const auto& a=alliedFor(u->Owner);
    if(a.cards.empty()) return;
    const std::string_view id=u->GetTechnoType()->ID,weapon=b->WeaponType->ID;
    if(hex::soviet::buratinoRocket(id,weapon) && a.has("HX_LC_BURA_02")) {
        auto& current=gUnitMods[u->UniqueID].soviet.smokeSalvo;
        hex::soviet::beginRocket(current,u->CurrentBurstIndex,seatOf(u->Owner));
        smokeRockets[b->UniqueID]=current;
    }
    if(id=="ARMR" && a.has("HX_PA_INF_20")) norioShot(u,b,weapon);
    // The second Xifeng salvo is launched at the target center, while the
    // native first projectile keeps the engine's elevation solution. Give the
    // first projectile the same center-aimed velocity when the card is held.
    if(id=="HOWI" && a.has("HX_PA_ART_22") && b->Target && b->Type && b->WeaponType) {
        const auto origin=b->GetCoords();
        const auto destination=b->Target->GetCenterCoords();
        const double dx=double(destination.X)-origin.X,dy=double(destination.Y)-origin.Y,dz=double(destination.Z)-origin.Z;
        BulletVelocity velocity{};
        if(b->Type->Arcing) {
            const double horizontal=std::hypot(dx,dy);
            if(horizontal>0) {
                const double gravity=std::max(1,RulesClass::Instance->Gravity);
                const double flight=std::sqrt(horizontal/gravity)*(b->WeaponType->Lobber?2.0:1.0);
                if(flight>0) velocity={dx/flight,dy/flight,dz/flight+0.5*gravity*flight};
            }
        } else {
            const double length=std::sqrt(dx*dx+dy*dy+dz*dz);
            const double speed=std::max(1,b->Speed);
            if(length>0) velocity={dx*speed/length,dy*speed/length,dz*speed/length};
        }
        if(velocity.X!=0 || velocity.Y!=0 || velocity.Z!=0) b->Velocity=velocity;
    }
    if(epsilonWorld.active) epsilonShot(u,b,id,weapon,a);
    if(id=="MORALES" && a.has("HX_LC_MORA_03"))
        gUnitMods[u->UniqueID].soviet.rifleShot=weapon=="SuperSniper" || weapon=="SuperSniperE";
    // The beacon warhead permits acquisition only. Preserve the native
    // targeting pulse and Tarchia area damage on the actual projectile.
    if(id=="TARCHIA" && (weapon=="HXGuideLock" || weapon=="HXGuideShot")) {
        auto* gun=WeaponTypeClass::Find(weapon=="HXGuideLock"?"TarchiaTarget":"TarchiaCannon");
        if(gun && gun->Warhead) b->WH=gun->Warhead;
    }
    if(weapon=="KingsGun" && a.has("HX_F_V1C_02")) kingsShots[b->UniqueID]=seatOf(u->Owner);
    if(id=="MEGA" && (weapon=="Megaslash" || weapon=="MegaslashE")) {
        startSlash(u,b->Target);
    }
    if(id=="FASWPR" && weapon=="SweeperMissile" &&
       (a.has("HX_F_V1C_18") || a.has("HX_FL_V1C_06") || a.has("HX_FL_V1R_06"))) foehnSweepShot(u,b,a);
    if(id=="EUREKA" && a.has("HX_FC_V1R_09") && weapon.starts_with("EurekaBlast"))
        b->Speed=std::max(1,b->Speed*2);
    if((id=="MAD" || id=="MADAI") && a.has("HX_FH_V1P_08") && weapon.starts_with("MadBlastStart")) {
        gUnitMods[u->UniqueID].foehn.madFired=true;
        madShots[b->UniqueID]=seatOf(u->Owner);
    }
    if(goldWeapon(id,weapon) && a.has("HX_F_V1C_15") && closeTo(u,"FAMSA",7)) b->Health=b->Health*6/5;
    if(weapon=="HXFFin" && u->Ammo%3==0) b->Health+=2;
    if((id=="PROME" && (weapon=="PrometheusBlast" || weapon=="HXFBlast")) || (id=="FAAVAL" && weapon=="AvalonBlast")) {
        auto& m=gUnitMods[u->UniqueID].foehn;
        m.firstShot=false;m.lastAttack=gDriver->current().frame();
    }
    if(id=="TERA" && a.has("HX_F_V1C_14") && weapon.starts_with("TeratornRocket") && b->Target) {
        auto& previous=gUnitMods[u->UniqueID].foehn.rocketTarget;
        if(previous==b->Target->UniqueID) b->Health=b->Health*6/5;
        previous=b->Target->UniqueID;
    }
    if(id=="SHRAY" && a.has("HX_FH_V1C_07"))
        gUnitMods[u->UniqueID].foehn.shot=b->Target?b->Target->UniqueID:0;
    if((id=="COVE" || id=="RAIL") && a.has("HX_FH_V1C_02") && b->Health>0) {
        auto& until=gUnitMods[u->UniqueID].foehn.ambushUntil;
        if(until>gDriver->current().frame()) {b->Health*=2;until=0;}
    }
    if(id=="V3" && a.has("HX_USR_SCUD_01")) b->Speed=std::max(1,b->Speed*3/2);
    if(id=="TTNK" && a.has("HX_USR_TNK_04") && weapon.starts_with("TankBolt") &&
       gUnitMods[u->UniqueID].soviet.overdrive.active(gDriver->current().frame())) b->Health+=25;
    if(id=="ZEP" && a.has("HX_S_KIR_03") && weapon.starts_with("BlimpBomb")) {
        auto* nuke=WeaponTypeClass::Find("BlimpBombNuke");
        if(nuke && nuke->Warhead) b->WH=nuke->Warhead;
    }
    if(id=="VOLKOV" && a.has("HX_USR_VOLK_02") && weapon.starts_with("VolkovBomb"))
        b->Health=b->Health*120/100;
    if(id=="YUNRU" && a.has("HX_CN_YUN_02") && weapon.starts_with("EarthBreaker"))
        b->Health=b->Health*115/100;
    if(id=="SDRN" && a.has("HX_S_MAINT_03") && b->Target && b->Target->WhatAmI()==AbstractType::Unit && b->Health<0)
        b->Health=b->Health*5/4;
    // Keep Comet's range, single shot and shrapnel. Only the main payload changes.
    if(id=="SREF" && a.has("HX_EU_ARM_20") && (weapon=="Comet" || weapon=="SuperComet")) {
        auto* gun=WeaponTypeClass::Find("ParadoxPrism");
        if(gun && gun->Warhead) {
            b->Health=hex::runtime::legionDamage(b->Health,b->WeaponType->Damage,gun->Damage);
            b->WH=gun->Warhead;
        }
    }
    if(id=="ATESLA" && weapon.find("PrismShot")==0 && weapon.find("Support")==weapon.npos) {
        auto* tower=static_cast<BuildingClass*>(u);
        int links=std::min(8,int(tower->SupportingPrisms));
        const int pct=hex::runtime::prismPercent(a.has("HX_A_BLD_10"),a.has("HX_A_DEF_10"),a.has("HX_A_DEF_20"));
        if(links>0 && b->Health>0) {
            b->Health=hex::runtime::prismDamage(b->Health,links,pct);
            if(links==8 && a.has("HX_A_DEF_20")) {
                int nearby=0;
                for(auto* p:u->Owner->Buildings) if(p!=tower && operational(p) && !p->Deactivated &&
                    std::string_view(p->Type->ID)=="ATESLA" && p->IsCloseEnough(u,1)) ++nearby;
                const int extra=std::clamp(nearby-links,0,4);
                b->Health=b->Health*(100+(links+extra)*pct)/(100+links*pct);
            }
        }
    }
    if(isIFV(id) && b->Health<0 && a.has("HX_A_IFV_21")) b->Health=b->Health*5/4;
    if(isIFV(id) && slot>0 && u->Passengers.NumPassengers) notePassengerShot(u,b->WH);
    if(id=="SIEG" && weapon.find("ChronoFreeze")==0 && a.has("HX_EU_INF_20")) {
        auto* wh=WarheadTypeClass::Find("ChronoFreezeWH");
        auto* harmless=WarheadTypeClass::Find("DummyWH");
        if(!wh || !harmless) return;
        b->WH=harmless;
        auto* sphere=AnimTypeClass::Find("SPHERE");
        const auto attached=attachedSpheres();
        for(auto* t:TechnoClass::Array) if(usable(t) && !t->IsInAir() &&
            t->WhatAmI()!=AbstractType::Building && (t->Owner==u->Owner || u->Owner->IsAlliedWith(t->Owner)) &&
            t->DistanceFrom(u)<=896 && MapClass::GetTotalDamage(10000,wh,t->GetTechnoType()->Armor,0)>0) {
            gUnitMods[t->UniqueID].domeUntil=gDriver->current().frame()+240;
            attachSphere(sphere,t,attached);
        }
    }
}
void* alliedMount(void* ptr,int slot) {
    auto* u=static_cast<TechnoClass*>(ptr);
    if(!u || gState!=State::Active || slot<0 || slot>=12 || !gDriver) return nullptr;
    if(mission && !missionCardApplies("HX_A_INF_01",u) && !mission->allies.aircraft(u)) return nullptr;
    const auto& a=alliedFor(u->Owner);
    if(a.cards.empty() || !a.hasMountRules) return nullptr;
    auto* type=u->GetTechnoType();
    if(!type) return nullptr;
    const std::string_view id=type->ID;
    if(id=="HEPH" && a.has("HX_EH_HADES_01")) {
        const bool elite=u->Veterancy.IsElite();
        auto* gun=WeaponTypeClass::Find(slot%2?(elite?"MegalaserAAE":"MegalaserAA"):(elite?"MegalaserE":"Megalaser"));
        if(!gun || !gun->Projectile) return nullptr;
        auto& mount=gUnitMods[u->UniqueID].epsilon.mounts[slot%2];
        mount=type->GetWeapon(slot,elite);
        mount.WeaponType=gun;
        return &mount;
    }
    if(id=="YURIX" && slot==0 && a.has("HX_EP_YURI_01")) {
        auto* gun=WeaponTypeClass::Find("HXSuperMindControlYurix");
        if(!gun || !gun->Projectile || !gun->Warhead || !gun->Warhead->MindControl) return nullptr;
        auto& mount=gUnitMods[u->UniqueID].epsilon.mounts[0];
        mount=type->GetWeapon(0,u->Veterancy.IsElite());
        mount.WeaponType=gun;
        return &mount;
    }
    if(id=="DEVO" && slot==0 && a.has("HX_EH_COLOSSUS_04")) {
        const bool elite=u->Veterancy.IsElite();
        auto* gun=WeaponTypeClass::Find(elite?"HXColossusCannonE":"HXColossusCannon");
        if(!gun || !gun->Projectile) return nullptr;
        auto& mount=gUnitMods[u->UniqueID].epsilon.mounts[0];
        mount=type->GetWeapon(0,elite);
        mount.WeaponType=gun;
        return &mount;
    }
    if(slot>=6) return nullptr;
    if(id=="ASSN" && a.has("HX_EH_LARIN_03") && !slot) {
        auto& mount=gUnitMods[u->UniqueID].soviet.mount;
        mount=type->GetWeapon(0,u->Veterancy.IsElite());
        mount.WeaponType=WeaponTypeClass::Find(u->Veterancy.IsElite()?"HXAssnE":"HXAssn");
        if(mount.WeaponType) return &mount;
    }
    if(!slot) if(auto* gun=sovietMount(u,id,a)) return gun;
    if(auto* alternate=foehnMount(u,slot,id,a)) return alternate;
    if(slot>=2) return nullptr;
    if(!slot && id=="HTNK" && a.has("HX_USR_RHINO_01")) {
        auto& gun=type->GetWeapon(1,u->Veterancy.IsElite());
        if(gun.WeaponType) return &gun;
    }
    if(u->Transporter && u->Transporter->Owner==u->Owner && u->Transporter->GetTechnoType() &&
       std::string_view(u->Transporter->GetTechnoType()->ID)=="JACKAL" && a.has("HX_F_V1R_03")) {
        const char* model=id=="KNIGHT"?"KINGS":id=="COVE"?"RAIL":id=="HUNTR"?"DEVI":
                          id=="SYNC"?"SYNC_N":id=="ZORB"?"ZORB_N":nullptr;
        auto* form=model?InfantryTypeClass::Find(model):nullptr;
        if(form) {
            const size_t index=id=="COVE"?1:0;
            auto& gun=form->GetWeapon(index,u->Veterancy.IsElite());
            if(gun.WeaponType) return &gun;
            auto& base=form->GetWeapon(index,false);
            if(base.WeaponType) return &base;
        }
    }
    if(!slot && id=="EUREKA" && a.has("HX_FC_V1P_10")) {
        // AHVYBOT2 switches to AHVYBOT2B on deploy. Its gattling stages
        // (including FTankPiles) are all part of the first mode.
        if(auto* gun=eurekaCannon()) {
            auto& mount=gUnitMods[u->UniqueID].prism;
            mount=type->GetWeapon(0,u->Veterancy.IsElite());
            mount.WeaponType=gun;
            return &mount;
        }
    }
    if(slot==1 && ((id=="CTNK" && a.has("HX_CN_QILIN_02")) ||
       (id=="VIPER" && a.has("HX_FC_V1R_06")))) {
        auto* gun=WeaponTypeClass::Find(u->Veterancy.IsElite()?"MammothTuskE":"MammothTusk");
        if(gun) {
            auto& mount=gUnitMods[u->UniqueID].prism;
            mount=type->GetWeapon(0,u->Veterancy.IsElite());
            mount.WeaponType=gun;
            return &mount;
        }
    }
    if(slot==1) {
        if(!hex::runtime::airTrainingFlier(id) || !a.has("HX_A_AIR_01")) return nullptr;
        if(!needsAirMissile(u)) return nullptr;
        auto* weapon=WeaponTypeClass::Find(u->Veterancy.IsElite()?"MammothTuskE":"MammothTusk");
        if(!weapon || !weapon->Projectile || !weapon->Warhead) return nullptr;
        auto& mount=gUnitMods[u->UniqueID].prism;
        mount=type->GetWeapon(size_t(0),u->Veterancy.IsElite());
        mount.WeaponType=weapon;
        return &mount;
    }
    if((id=="E1" || id=="GGI") && a.has("HX_A_INF_01") &&
       u->WhatAmI()==AbstractType::Infantry && !static_cast<InfantryClass*>(u)->IsDeployed()) {
        auto& mount=type->GetWeapon(size_t(1),u->Veterancy.IsElite());
        if(mount.WeaponType) return &mount;
    }
    if(id=="CHRTNK" && a.has("HX_EU_ARM_21") && u->Target && u->Target->WhatAmI()==AbstractType::Infantry) {
        auto* weapon=WeaponTypeClass::Find("EnforcerGun");
        if(weapon) {
            auto& mount=gUnitMods[u->UniqueID].prism;
            mount=type->GetWeapon(size_t(0),u->Veterancy.IsElite());
            mount.WeaponType=weapon;
            return &mount;
        }
    }
    return nullptr;
}
// Target AI invokes Temporal::Update once per simulation step. Let the engine
// do every actual warp step, including Ares health scaling and final removal.
static AuxiliaryErase* auxiliaryRecord(TemporalClass* beam) {
    if(!beam || !beam->Owner || secondErases.empty()) return nullptr;
    auto it=secondErases.find(beam->Owner->UniqueID);
    if(it==secondErases.end() || !hex::runtime::isAuxiliary(beam,it->second.beam,it->second.owner))
        return nullptr;
    return &it->second;
}
bool skipAuxiliaryStep(void* ptr) {
    auto* beam=static_cast<TemporalClass*>(ptr);
    if(phaseBeamActive(beam)) {
        // BeingWarpedOut is set by our own Fire. The ordinary usable() guard rejects it.
        auto* target=hex::runtime::registeredPointer(TechnoClass::Array,beam->Target);
        return !target || !activePhaseRemoval || target!=activePhaseRemoval->ptr || target->UniqueID!=activePhaseRemoval->id ||
            !target->IsAlive || !target->IsOnMap || target->InLimbo || target->TemporalTargetingMe!=beam ||
            !usable(hex::runtime::registeredPointer(TechnoClass::Array,beam->Owner));
    }
    auto* record=auxiliaryRecord(beam);
    if(!record) return false;
    const auto& cards=alliedFor(beam->Owner->Owner);
    return !hex::runtime::auxiliaryStep(record->credit,cards.has("HX_A_CHR_11"));
}
bool finishAuxiliary(void* ptr) {
    auto* beam=static_cast<TemporalClass*>(ptr);
    if(!phaseBeamActive(beam) && !auxiliaryRecord(beam)) return false;
    // Mirror native completion without idling the primary gunner. The target
    // may already be gone at this hook, so never dereference it here.
    beam->Target=nullptr;
    beam->NextTemporal=beam->PrevTemporal=nullptr;
    beam->SourceSW=nullptr;
    beam->unknown_pointer_38=nullptr;
    return true;
}
void expireAuxiliary(void* owner,void* expired) {
    if(secondErases.empty()) return;
    auto* unit=static_cast<TechnoClass*>(owner);
    const auto it=secondErases.find(unit->UniqueID);
    if(it==secondErases.end() || it->second.owner!=unit) return;
    auto* beam=auxiliary(it->second);
    if(!expired) {
        secondErases.erase(it);
        retireBeam(beam);
    } else if(beam && expired==beam->Target) {
        finishAuxiliary(beam);
    } else if(beam && expired==unit && beam->Target) {
        beam->LetGo();
    }
}
bool concealedFire(void* ptr) {
    auto* u=static_cast<TechnoClass*>(ptr);
    return gState==State::Active && u && u->WhatAmI()==AbstractType::Building &&
        alliedFor(u->Owner).has("HX_EU_DEF_11") && std::string_view(u->GetTechnoType()->ID)=="GACPIL";
}
bool sovietDeploy(void* ptr,bool execute) {
    if(!ptr || !gDriver || gState!=State::Active) return false;
    auto* u=static_cast<TechnoClass*>(ptr);
    if(!usable(u) || !u->Owner || !u->GetTechnoType()) return false;
    const std::string_view id=u->GetTechnoType()->ID;
    if(hex::epsilon::colossus(id) && (alliedFor(u->Owner).has("HX_EH_COLOSSUS_03") ||
       alliedFor(u->Owner).has("HX_EH_COLOSSUS_04"))) return true;
    if(id=="FASPIN" && alliedFor(u->Owner).has("HX_F_V1P_04")) {
        if(execute) {
            auto& enabled=foehnHouses[seatOf(u->Owner)].endpoints;
            const bool off=enabled.erase(u->UniqueID)!=0;
            const bool full=!off && enabled.size()>=2;
            if(!off && !full) enabled.insert(u->UniqueID);
            if(u->Owner->IsCurrentPlayer()) {
                const auto* message=full?L"顺风航线：请先关闭一座旋塔":
                    off?L"顺风航线：旋塔已关闭":
                    enabled.size()==2?L"顺风航线：已选定两座旋塔":L"顺风航线：请再开启一座旋塔";
                MessageListClass::Instance.PrintMessage(message,60,-1,true);
            }
        }
        return true;
    }
    if(id=="NMIN" && alliedFor(u->Owner).has("HX_F_V1R_16")) {
        if(execute && !u->Transporter && !u->Deactivated && !u->IsUnderEMP()) {
            auto& state=gUnitMods[u->UniqueID].foehn;
            const auto now=gDriver->current().frame();
            if(!state.maintenance && u->CurrentMission!=Mission::Unload && !u->IsInAir()) {
                auto* foot=static_cast<FootClass*>(u);
                foot->StopMoving();
                foot->SetDestination(nullptr,true);
                foot->SetTarget(nullptr);
                foot->QueueMission(Mission::Sleep,false);
                state.maintenance=true;state.repairStep=now+15;
                if(u->Owner->IsCurrentPlayer()) MessageListClass::Instance.PrintMessage(L"野战修理厂已展开",60,-1,true);
            } else if(state.maintenance && !state.pack) {
                state.pack=now+300;
                if(u->Owner->IsCurrentPlayer()) MessageListClass::Instance.PrintMessage(L"野战修理厂正在收起（20 秒）",60,-1,true);
            }
        }
        return true;
    }
    const bool tank=id=="TTNK";
    if(!tank && !hex::soviet::tesla(id)) return false;
    if(!alliedFor(u->Owner).has(tank?"HX_USR_TNK_04":"HX_S_TES_04")) return false;
    // Key handling only enqueues. Mutate simulation on synchronized delivery.
    if(execute && !u->Transporter && !u->IsUnderEMP() && !u->Deactivated && !frozen(u) &&
       gUnitMods[u->UniqueID].soviet.overdrive.trigger(gDriver->current().frame(),tank)) {
        cardFlash(u->GetMapCoords(),"OVERCHRG",30);
        log("overdrive seat="+std::to_string(seatOf(u->Owner))+" unit="+std::to_string(u->UniqueID)+
            " model="+std::string(id)+" until="+std::to_string(gUnitMods[u->UniqueID].soviet.overdrive.end));
    }
    return true;
}
bool timeStopActive() {
    return gTimeStop.end && gState==State::Active && gDriver && gDriver->current().frame()<gTimeStop.end;
}

bool timeStopped(void* ptr) {
    if(!ptr || !timeStopActive()) return false;
    auto* u=static_cast<TechnoClass*>(ptr);
    // Open-topped passengers can fire from limbo via their carrier.
    if(u->Transporter && u->InLimbo) u=u->Transporter;
    if(!usable(u) || u->IsSinking || u->IsCrashing || u->TemporalTargetingMe) return false;
    if(!gTimeStop.affects(gDriver->current().frame(),[&](hex::House h) {
        return h<gHouses.size() && opponents(gHouses[h],u->Owner);
    })) return false;
    if(u->WhatAmI()!=AbstractType::Building) return true;
    auto* b=static_cast<BuildingClass*>(u);
    auto* type=b->Type;
    if(type->CanOccupyFire && b->Occupants.Count>0) return true;
    // AA defenses often have a fake primary. Gattling towers can use
    // later stages, and upgraded defenses may only have an elite weapon.
    const int count=std::clamp(type->WeaponCount,2,TechnoTypeClass::MaxWeapons);
    for(int j=0;j<count;++j) {
        for(auto* w:{type->Weapon[j].WeaponType,type->EliteWeapon[j].WeaponType}) {
            if(w && hex::runtime::offensiveWeapon(w->ID,w->Range,w->Damage,w->NeverUse,
                w->Spawner || (w->Warhead && (w->Warhead->MindControl || w->Warhead->Temporal)))) return true;
        }
    }
    return false;
}

bool frozen(void* ptr) {
    if(timeStopped(ptr)) return true;
    auto* t=static_cast<TechnoClass*>(ptr);
    if(!t || gState!=State::Active || !gDriver) return false;
    if(mission && mission->allies.iceImmune(t)) return false;
    if(t->GetTechnoType() && std::string_view(t->GetTechnoType()->ID)=="PROME" &&
       alliedFor(t->Owner).has("HX_FL_V1P_09")) return false;
    if(t->Transporter && t->GetTechnoType() && std::string_view(t->GetTechnoType()->ID)=="YUNRU" &&
       alliedFor(t->Owner).has("HX_CN_YUN_03")) return true;
    auto it=gUnitMods.find(t->UniqueID);
    if(it==gUnitMods.end()) return false;
    const auto now=gDriver->current().frame();
    if(it->second.foehn.silenced>now || it->second.foehn.maintenance) return true;
    return it->second.frozenUntil>now && it->second.immune<=now && it->second.boostEnd<=now;
}
void alliedPower(void* ptr,const void* target) {
    if(gState!=State::Active || !gDriver || !ptr || !target) return;
    auto* sw=static_cast<SuperClass*>(ptr);
    int seat=seatOf(sw->Owner);
    if(seat<0 || !sw->Type) return;
    if(mission) { mission->allies.powerCast(sw); return; }
    const std::string_view id=sw->Type->ID;
    auto& a=alliedSeats[seat];
    if((id=="ChronoWarpSpecial" || id=="PostliftSpecial") && a.warpKind) {
        if((id=="ChronoWarpSpecial")!=(a.warpKind==1)) return;
        for(auto* start:sw->Owner->Supers) if(start && start->Type &&
           std::string_view(start->Type->ID)==(a.warpKind==1?"ChronoSphereSpecial":"ChronoliftSpecial")) {
            const auto dest=*static_cast<const CellStruct*>(target);
            if(a.warpKind==1 && (a.has("HX_A_CHR_12") || a.has("HX_A_CHR_20"))) {
                for(auto* t:UnitClass::Array) {
                    if(!usable(t) || t->IsInAir() || (t->Owner!=sw->Owner && !sw->Owner->IsAlliedWith(t->Owner))) continue;
                    auto p=t->GetMapCoords();
                    const int x=p.X-a.source.X,y=p.Y-a.source.Y;
                    if(hex::runtime::chronoFootprint(x,y,3))
                        a.warpTargets[t->UniqueID]={short(dest.X+x),short(dest.Y+y)};
                }
            }
            alliedPowers.push_back({seat,start->Type->ArrayIndex,dest,a.source,a.warpKind});
            break;
        }
        a.warpKind=0;
        return;
    }
    if(sw->IsSuspended && powerBypass(sw)) {
        sw->SetOnHold(false);
        if(sw->IsSuspended) sw->IsSuspended=false;
    }
    if(!sw->IsPresent || !sw->IsReady || sw->IsSuspended ||
       (sw->IsOneTime && hex::epsilon::omegaSlot(id)<0 && !(id=="ZephyrBeaconSpecial" && foehnHouses[seat].beaconGranted))) return;
    if(id=="ChronoSphereSpecial" || id=="ChronoliftSpecial") {
        a.source=*static_cast<const CellStruct*>(target);
        a.warpKind=id=="ChronoSphereSpecial"?1:2;
        a.warpTargets.clear();
        return;
    }
    if(alliedSeats[seat].cards.empty()) return;
    for(auto& cast:alliedPowers) if(cast.seat==seat && cast.index==sw->Type->ArrayIndex) return;
    alliedPowers.push_back({seat,sw->Type->ArrayIndex,*static_cast<const CellStruct*>(target)});
    if(id=="ZephyrBeaconSpecial") {
        if(a.has("HX_FC_V1P_11")) watchZephyr(seat,*static_cast<const CellStruct*>(target));
        else for(auto* b:BuildingClass::Array)
            if(usable(b) && std::string_view(b->Type->ID)=="ZTARGET")
                alliedPowers.back().existing.insert(b->UniqueID);
    }
    if(id=="BlackoutMissileSpecial" && a.has("HX_FH_V1P_07")) {
        const auto cell=*static_cast<const CellStruct*>(target);
        for(auto* t:BuildingClass::Array) if(usable(t) && opponents(sw->Owner,t->Owner) &&
            !t->IsUnderEMP() && !t->IsIronCurtained() && around(cell,t->GetMapCoords(),4))
            foehnHouses[seat].checks.push_back({t->UniqueID,0,gDriver->current().frame()+180,1});
    }
    if(id=="MotorAmbushSpecial" || id=="FlameTowerSpecial" || id=="InstantShelterSpecial") for(auto* t:TechnoClass::Array)
        if(t && t->Owner==sw->Owner && gUnitMods.count(t->UniqueID)) alliedPowers.back().existing.insert(t->UniqueID);
    if(id=="SweeperDropSpecial" || id=="AmericanParaDropSpecial" || id=="BloodhoundsSpecial" || id=="TankDropSpecial" || id=="TerrorDropSpecial" ||
       id=="RepairDroneSpecial" || id=="RepairDronesSpecial") for(auto* plane:AircraftClass::Array)
        if(plane && plane->Owner==sw->Owner && gUnitMods.count(plane->UniqueID))
            alliedPowers.back().existing.insert(plane->UniqueID);
}
void onHealed(void* ptr,int amount) {
    if(!ptr || gState!=State::Active || !gDriver) return;
    auto* u=static_cast<TechnoClass*>(ptr);
    auto it=gUnitMods.find(u->UniqueID);
    if(it!=gUnitMods.end() && (it->second.foehn.noRepair || it->second.foehn.blockRepair>gDriver->current().frame() || it->second.noHeal>gDriver->current().frame())) {
        auto hp=UnitHealth::read(u);
        UnitHealth::heal(u,std::max(1,hp.current-amount));
    }
}
void shotCommitted(void* ptr) {
    if(ptr==firingRider) return;
    if(gState!=State::Active || !gDriver || !ptr) return;
    auto* u=static_cast<TechnoClass*>(ptr);
    if(!u->GetTechnoType()) return;
    if(mission) {
        mission->allies.shotCommitted(u);
        mission->epsilon.shotCommitted(u);
        return;
    }
    const auto& a=alliedFor(u->Owner);
    if(a.cards.empty()) return;
    const std::string_view id=u->GetTechnoType()->ID;
    if((id=="FAFILD" || id=="FACONF") && a.has("HX_F_V1C_23")) foehnGridWarning(u,nullptr);
    if((id=="FACOMP" || id=="FACOMPAI") && a.has("HX_F_V1R_21")) recordCutterShot(u);
    auto& m=gUnitMods[u->UniqueID];
    if(epsilonWorld.active) epsilonFired(u,id,a,m.epsilon);
    if(id=="MORALES" && m.soviet.rifleShot && a.has("HX_LC_MORA_03")) {
        m.soviet.rifleShot=false;
        if(m.soviet.magazine.fire()) {
            u->ReloadTimer.Stop();
            u->RearmTimer.Start(std::max(1,gCatalog->at("HX_LC_MORA_03").base.v3));
        } else u->ReloadTimer.Start(std::max(1,u->GetTechnoType()->Reload));
        u->Ammo=m.soviet.magazine.rounds;
    }
    if(id=="MEGA") startSlash(u,u->Target);
    if(id=="EUREKA") eurekaTimers(u,a);
    if(id=="ZEP" && a.has("HX_S_KIR_03")) {
        u->Ammo=0;
        u->ReloadTimer.Start(std::max(1,u->GetTechnoType()->EmptyReload*2));
    }
    if(id=="SCHP" && a.has("HX_LC_HIJACK_01") && u->Ammo==0 && u->ReloadTimer.GetTimeLeft()>0)
        u->ReloadTimer.Start(std::max(1,u->ReloadTimer.GetTimeLeft()*7/10));
    if(id=="GACRYO" && !erasedSource(u)) {
        const auto pos=u->GetCenterCoords();
        if(auto shot=cryoSource(u)) addCryo(*shot,&pos);
    }
    if(isTower(id) && a.has("HX_EU_DEF_21")) {
        m.revealUntil=gDriver->current().frame()+30;
        u->Uncloak(false);
    }
    if(id=="THOR" && a.has("HX_EU_ARM_23") && closeTo(u,"GAROD",10)) healBy(u,UnitHealth::read(u).maximum/20);
    if(id=="CHRTNK" && a.has("HX_EU_ARM_22")) {
        const auto now=gDriver->current().frame();
        m.clip.fire(now,charonInterval(u));
        m.clipActive=true;
        u->RearmTimer.Start(int(m.clip.ready-now));
    }
    if(id=="SNIPE" && a.has("HX_EU_INF_10")) {
        const int delay=m.sniperMag.afterShot(gDriver->current().frame());
        u->RearmTimer.Start(std::max(1,delay));
    }
}
int cometShards(void* projectile,int count) {
    auto* b=static_cast<BulletClass*>(projectile);
    if(gState!=State::Active || !b || !b->Type || !b->Type->ShrapnelWeapon ||
       !b->Owner || !b->Owner->GetTechnoType() || std::string_view(b->Owner->GetTechnoType()->ID)!="SREF") return count;
    const auto& a=alliedFor(b->Owner->Owner);
    return hex::runtime::cometCount(count,a.has("HX_EU_ARM_10") || a.has("HX_EU_ARM_20"),
                                    b->Type->ShrapnelWeapon->ID);
}
int alliedSpread(void* projectile,int percent) {
    if(!projectile || gState!=State::Active || !gDriver) return percent;
    auto* b=static_cast<BulletClass*>(projectile);
    if(b->Owner && b->Owner->GetTechnoType() && b->WH && b->WH->CellSpread>0) {
        const auto& a=alliedFor(b->Owner->Owner);
        const std::string_view model=b->Owner->GetTechnoType()->ID,wh=b->WH->ID;
        int extra=0;
        if(model=="GOTTER" && wh.starts_with("GotterBomb") && a.has("HX_EH_ILK_02")) extra+=gCatalog->at("HX_EH_ILK_02").splashAdd;
        if((model=="ROADR" || model=="ROADR2") && a.has("HX_FC_V1P_12")) extra+=gCatalog->at("HX_FC_V1P_12").splashAdd;
        if(a.has("HX_FL_V1R_08") && (wh=="MadMineWH" || wh=="MadMine2WH" || wh=="BoidBlitzWH")) ++extra;
        if(model=="HTNK" && wh.starts_with("TeslaAP") && a.has("HX_USR_RHINO_01"))
            return int(50.0/b->WH->CellSpread+0.5);
        if(model=="NAIRDM" && a.has("HX_S_DEF_02")) extra+=2;
        if(model=="NAFTUR" && a.has("HX_LC_FIRE_02")) ++extra;
        if((model=="DESO" || model=="DESOR") && wh.starts_with("RadE")) {
            extra+=a.has("HX_S_RAD_01");extra+=a.has("HX_S_RAD_04");
        }
        if(extra) return percent+int(100.0*extra/b->WH->CellSpread+0.5);
    }
    const auto it=gCryoShots.find(b->UniqueID);
    if(it==gCryoShots.end() || !b->WH || b->WH->CellSpread<=0 ||
       !alliedSeats[it->second.seat].has("HX_PA_ART_20") ||
       std::string_view(b->WH->ID).find("Howitzer")!=0) return percent;
    return percent+int(100.0/b->WH->CellSpread+0.5);
}
void alliedBlast(void* ptr,const void* coords) {
    if(gState==State::Active && gDriver && ptr && coords) {
        auto* bullet=static_cast<BulletClass*>(ptr);
        if(bullet==syntheticSmoke) return;
        if(landMortar(bullet,*static_cast<const CoordStruct*>(coords))) return;
        if(gCryoSeats && !gCryoShots.count(bullet->UniqueID)) onLaunch(bullet->UniqueID,bullet->Owner);
        if(epsilonWorld.active) epsilonImpact(bullet,*static_cast<const CoordStruct*>(coords));
        foehnImpact(bullet,*static_cast<const CoordStruct*>(coords));
        sovietImpact(bullet,*static_cast<const CoordStruct*>(coords));
        alliedImpact(bullet,*static_cast<const CoordStruct*>(coords));
        infiltrationOnImpact(bullet,*static_cast<const CoordStruct*>(coords));
    }
}
int gunnerSlot(void* ptr) {
    auto* u=static_cast<TechnoClass*>(ptr);
    if(!u || gState!=State::Active || !gDriver || !u->GetTechnoType()) return -1;
    return u==firingRider || nativeRider(u)?-1:secondWeapon(u);
}
int beginFoehnImpact(void* projectile,unsigned frame) {
    if(gState!=State::Active || !projectile) return -1;
    auto* b=static_cast<BulletClass*>(projectile);
    if(mission) { mission->epsilon.beginImpact(b,frame); return -1; }
    sovietBegin(b,frame);
    startVultureImpact(b,frame);
    if(!kingsShots.empty() || !kingsImpacts.empty()) {
        auto shot=kingsShots.find(b->UniqueID);
        if(shot!=kingsShots.end() || !kingsImpacts.empty())
            kingsImpacts.push_back({frame,shot==kingsShots.end()?-1:shot->second});
    }
    if(madShots.empty() && madImpacts.empty()) return -1;
    auto it=madShots.find(b->UniqueID);
    if(it==madShots.end() && madImpacts.empty()) return -1;
    const int seat=it==madShots.end()?-1:it->second;
    madImpacts.push_back({frame,seat,b->WH});
    return seat<0?-1:gHouses[seat]->ArrayIndex;
}
void beginIronExplosion(void* projectile,unsigned frame) {
    auto* b=static_cast<BulletClass*>(projectile);
    if(gState==State::Active && b && b->WH && b->Owner && b->Owner->GetTechnoType() &&
       std::string_view(b->Owner->GetTechnoType()->ID)=="IDRAG" &&
       std::string_view(b->WH->ID)=="IronDragonWarhead" && infHas(b->Owner,"HX_S_T4_04"))
        gInfIronImpacts[frame]=AnimClass::Array.Count;
}
void endIronExplosion(unsigned frame) {
    auto it=gInfIronImpacts.find(frame);
    if(it==gInfIronImpacts.end()) return;
    const int first=it->second;
    gInfIronImpacts.erase(it);
    for(int i=first;i<AnimClass::Array.Count;++i) {
        auto* fx=AnimClass::Array.Items[i];
        if(fx && fx->Type==gInfIronExpType) {
            const int end=fx->Type->End>0?fx->Type->End:120;
            gInfIronExtraLeft[fx->UniqueID]=(end*infParam("HX_S_T4_04",1,50)+50)/100;
            break;
        }
    }
}
void endFoehnImpact(unsigned frame) {
    if(mission) { mission->epsilon.endImpact(frame); return; }
    finishVultureImpact(frame);
    endIronExplosion(frame);
    if(!sovietBursts.empty() && sovietBursts.back().frame==frame) sovietBursts.pop_back();
    if(!kingsImpacts.empty() && kingsImpacts.back().frame==frame) kingsImpacts.pop_back();
    if(!madImpacts.empty() && madImpacts.back().frame==frame) madImpacts.pop_back();
}
void foehnProjectile(void* projectile) {
    if(!projectile || gState!=State::Active || !gDriver) return;
    auto* b=static_cast<BulletClass*>(projectile);
    sovietProjectile(b);
    if(!madImpacts.empty() && b->WH) {
        const auto& parent=madImpacts.back();
        if(parent.seat>=0 && parent.wh && hex::foehn::madChild(parent.wh->ID,b->WH->ID))
            madShots[b->UniqueID]=parent.seat;
    }
    if(!b->Owner || !b->Owner->GetTechnoType() || !b->WH || std::string_view(b->WH->ID)!="Eureka2WH" ||
       std::string_view(b->Owner->GetTechnoType()->ID)!="EUREKA") return;
    const auto& cards=alliedFor(b->Owner->Owner);
    if(cards.has("HX_FC_V1P_09") && b->Range>0 && b->Range<=256*32) b->Range+=512;
    if(cards.has("HX_FC_V1R_09")) {
        b->Speed*=2;
        b->Velocity.X*=2;b->Velocity.Y*=2;b->Velocity.Z*=2;
    }
}
int secondaryDamage(void* unit,void* projectile) {
    auto* u=static_cast<TechnoClass*>(unit);
    auto* b=static_cast<BulletClass*>(projectile);
    return goldWeapon(u->GetTechnoType()->ID,b->WeaponType->ID)?b->Health*7/10:b->WeaponType->Damage;
}
void* secondaryOrb(void* ptr,void* projectile) {
    auto* u=static_cast<TechnoClass*>(ptr);
    auto* b=static_cast<BulletClass*>(projectile);
    if(!gDriver || gState!=State::Active || !u || !b || !b->WeaponType || !b->Target ||
       !u->GetTechnoType()) return nullptr;
    const auto& cards=alliedFor(u->Owner);
    if(!cards.has("HX_FC_V1R_04") && !cards.has("HX_F_V1R_10")) return nullptr;
    const std::string_view id=u->GetTechnoType()->ID,gun=b->WeaponType->ID;
    bool gold=cards.has("HX_F_V1R_10") && goldWeapon(id,gun);
    if(!gold && (!cards.has("HX_FC_V1R_04") || (id!="ZORB" && id!="ZORB_N") ||
       (!gun.starts_with("ZorbAttack") && !gun.starts_with("ZorbLongAttack")))) return nullptr;
    int slot=id=="TERA"?3:id=="MANTA"?1:0;
    TechnoClass* best=nullptr;
    auto rank=[&](auto* t){return std::tuple{u->DistanceFrom(t),t->UniqueID};};
    for(auto* t:TechnoClass::Array) {
        if(!usable(t) || t==b->Target || !opponents(u->Owner,t->Owner) ||
           !t->GetTechnoType()->LegalTarget || !t->IsClearlyVisibleTo(u->Owner) || !u->IsCloseEnough(t,slot)) continue;
        auto e=u->GetFireError(t,slot,false);
        if(e!=FireError::OK && e!=FireError::FACING && e!=FireError::ROTATING && e!=FireError::REARM) continue;
        if(!best || rank(t)<rank(best)) best=t;
    }
    if(!best) b->Health=b->Health*5/4;
    return best;
}
bool missionExtraTarget(void* unit,void* target) {
    return !mission || mission->allies.extraTarget(static_cast<TechnoClass*>(unit),static_cast<TechnoClass*>(target));
}
int extraShots(void* ptr,int slot) {
    if(ptr==firingRider) return 0;
    auto* u=static_cast<TechnoClass*>(ptr);
    if(!u || gState!=State::Active || !gDriver || !u->GetTechnoType()) return 0;
    if(mission) return mission->allies.extraShots(u,slot);
    const auto& a=alliedFor(u->Owner);
    const std::string_view id=u->GetTechnoType()->ID;
    if(id=="UNDER" && slot==0 && a.has("HX_ES_MORA_04")) return -5;
    if(id=="TESLA" && a.has("HX_S_TES_07")) return -4;
    if(id=="APOC" && slot==1 && a.has("HX_LC_CATA_04")) return -4;
    if(id=="SENT" && a.has("HX_CN_SENT_01")) return 2;
    if(id=="HOWI" && a.has("HX_PA_ART_22")) return -1;
    if(id=="ABRM" && a.has("HX_US_ARM_20") && (slot==0 || slot==1)) return slot==0?-2:-3;
    if(isIFV(id) && u->Passengers.NumPassengers && slot>0 && a.has("HX_A_IFV_20")) return -3;
    if(id!="AERO" && id!="AERO2") return 0;
    if(id=="AERO2" && a.has("HX_US_ARM_24")) return 0;
    return a.has("HX_US_ARM_22")?3:a.has("HX_US_ARM_11")?2:a.has("HX_US_ARM_02")?1:0;
}
void onLaunch(unsigned id,void* firer,void* bullet) {
    if(auto shot=cryoSource(firer)) gCryoShots.insert_or_assign(id,*shot);
    if(crossfireFirer && firer==crossfireFirer && bullet) {
        auto* b=static_cast<BulletClass*>(bullet);
        crossfireBullets[b->UniqueID]=gDriver?gDriver->current().frame():0;
        const int pct=std::max(1,ep("HX_E_DEF_03").v1);
        if(pct!=100 && b->Health>0) b->Health=std::max(1,hex::epsilon::scale(b->Health,pct*100));
    }
}
void onDetonation(unsigned id,const void* coords) {
    if(gCryoShots.empty()) return;
    const auto it=gCryoShots.find(id);
    if(it==gCryoShots.end()) return;
    addCryo(it->second,coords);
    gCryoShots.erase(it);
}
// Swap SW.Warhead only inside the synchronous GenericWarhead RAII scope below.
static void beginPainterLaunchSwap(SuperClass* sw) {
    restorePainterWarheadSwaps(); // Never let an un-restored swap leak into another launch.
    if(gState!=State::Active || !gDriver || !sw || !sw->Owner || !sw->Type || !sw->Type->ID) return;
    if(std::string_view(sw->Type->ID)!="TargetPainterSpecial") return;
    const int h=seatOf(sw->Owner);
    if(h<0 || h>=8) return;
    const auto& a=alliedSeats[h];
    const bool s2=a.has("HX_US_SAT_02"),s11=a.has("HX_US_SAT_11"),s21=a.has("HX_US_SAT_21");
    if(!s2 && !s11 && !s21) return;
    const auto spec=hex::runtime::painterSpec(s2,s11,s21,s21?gCatalog->at("HX_US_SAT_21").power.rangeAdd:0);
    auto* clone=WarheadTypeClass::Find(hex::runtime::painterCloneId(spec));
    if(!clone) return;
    void* ext=painterSuperExtData(sw->Type);
    if(!ext) return;
    auto* slot=reinterpret_cast<WarheadTypeClass**>(static_cast<char*>(ext)+0x244);
    if(!*slot || std::string_view((*slot)->ID)!="TargetPainterWH") return;
    painterWarheadSwaps.push_back({ext,*slot});
    *slot=clone;
}
int epsilonArea(void* owner,const void* point,void* warhead,void* bomb,int& damage,void*& replacement) {
    if(gState==State::Active && gDriver && warhead && point &&
       std::string_view(static_cast<WarheadTypeClass*>(warhead)->ID)==kDnoaHealWarhead) {
        auto* wh=static_cast<WarheadTypeClass*>(warhead);
        auto* house=bomb?static_cast<BombClass*>(bomb)->OwnerHouse:static_cast<HouseClass*>(owner);
        const auto center=CellClass::Coord2Cell(*static_cast<const CoordStruct*>(point));
        const int radius=std::max(1,int(wh->CellSpread+0.5f));
        if(house) for(auto* t:TechnoClass::Array)
            if(usable(t) && t->GetTechnoType() && std::string_view(t->GetTechnoType()->ID)==kCloneDnoa) {
                if((t->Owner==house || (t->Owner->IsAlliedWith(house) && house->IsAlliedWith(t->Owner))) &&
                   around(t->GetMapCoords(),center,radius)) healBy(t,100);
            }
        replacement=WarheadTypeClass::Find("DummyWH");
        damage=0;
        return 100;
    }
    if(gState!=State::Active || !gDriver || !epsilonWorld.active || !warhead || !point) return 100;
    auto* wh=static_cast<WarheadTypeClass*>(warhead);
    const std::string_view id=wh->ID;
    auto* house=bomb?static_cast<BombClass*>(bomb)->OwnerHouse:static_cast<HouseClass*>(owner);
    const auto center=CellClass::Coord2Cell(*static_cast<const CoordStruct*>(point));
    if(id=="DominatorWH") {
        int h=epDominate(center,house,wh,damage);
        if(h<0) return 100;
        const auto& a=alliedSeats[h];
        if(a.has("HX_E_MIND_11")) {
            replacement=WarheadTypeClass::Find("DummyWH");
            damage=0;
        }
    }
    if(!bomb || !house || wh->CellSpread<=0) return 100;
    const auto& a=alliedFor(house);
    if((id=="VirusWH" || id=="VirusWHE") && a.has("HX_E_TOX_02")) {
        damage=hex::epsilon::scale(damage,ep("HX_E_TOX_02").v2);
        return 100+int(50.0/wh->CellSpread+0.5);
    }
    if(id=="RepulsorWH" && a.has("HX_EP_GRAV_02")) {
        auto& p=ep("HX_EP_GRAV_02");
        for(auto* t:UnitClass::Array) if(usable(t) && !t->IsInAir() && !t->IsIronCurtained() &&
           opponents(house,t->Owner) && around(center,t->GetMapCoords(),p.v1) &&
           MapClass::GetTotalDamage(10000,wh,t->Type->Armor,0)>0)
            addStatus(t,seatOf(house),"slow",p.v2,p.v3);
        return int(100.0*p.v1/wh->CellSpread+0.5);
    }
    return 100;
}
using PainterGenericWarheadFn=bool (__thiscall*)(void*,SuperClass*,void*,void*);
static PainterGenericWarheadFn g_painterOriginalFn=nullptr;
static bool __fastcall painterGenericWarheadDetour(void* self,void* edxUnused,SuperClass* sw,void* a2,void* a3) {
    (void)edxUnused;
    if(!g_painterOriginalFn) return false;
    // RAII restores SW.Warhead on every C++ return path from GenericWarhead; zero window outside it.
    struct Scope {
        explicit Scope(SuperClass* s){beginPainterLaunchSwap(s);}
        ~Scope(){restorePainterWarheadSwaps();}
    } scope(sw);
    return g_painterOriginalFn(self,sw,a2,a3);
}
bool installPainterGenericWarheadHook() {
    if(g_painterOriginalFn) return true;
    const unsigned long ares=reinterpret_cast<unsigned long>(GetModuleHandleW(L"Ares.dll"));
    if(!ares) return false;
    // Verified against MO Ares.dll: GenericWarhead vtable RVA 0xA8ECC has slot 3 at RVA 0xA8ED8
    // pointing to RVA 0x71650 (bool __thiscall, ret 0xC), slot 12 at RVA 0xA8EFC returns string "GenericWarhead" (RVA 0xA8F18).
    auto* slot=reinterpret_cast<uintptr_t*>(ares+0xA8ED8);
    auto* nameSlot=reinterpret_cast<uintptr_t*>(ares+0xA8EFC);
    if(*slot!=ares+0x71650 || *nameSlot!=ares+0x6D7F0) {
        logError("GenericWarhead vtable signature mismatch; Target Painter upgrades disabled");
        return false;
    }
    const char* nameStr=reinterpret_cast<const char*>(ares+0xA8F18);
    if(!nameStr || memcmp(nameStr,"GenericWarhead",14)!=0) {
        logError("GenericWarhead type-name string mismatch; Target Painter upgrades disabled");
        return false;
    }
    DWORD protection=0;
    if(!VirtualProtect(slot,sizeof(uintptr_t),PAGE_READWRITE,&protection)) return false;
    g_painterOriginalFn=reinterpret_cast<PainterGenericWarheadFn>(*slot);
    *slot=reinterpret_cast<uintptr_t>(&painterGenericWarheadDetour);
    VirtualProtect(slot,sizeof(uintptr_t),protection,&protection);
    FlushInstructionCache(GetCurrentProcess(),slot,sizeof(uintptr_t));
    log("Target Painter GenericWarhead vtable RAII hook installed");
    return true;
}
bool cardCloakable(const void* unit) {
    const auto* u=static_cast<const TechnoClass*>(unit);
    return u && cardCloakableIds.find(u->UniqueID)!=cardCloakableIds.end();
}
void cardStillAttack(void* unit) {
    auto* u=static_cast<TechnoClass*>(unit);
    if(!u || gState!=State::Active || !gDriver) return;
    const auto it=gUnitMods.find(u->UniqueID);
    if(it==gUnitMods.end() || (!it->second.epsilon.stillCloak && !it->second.epsilon.stillClock.active)) return;
    clearCardStillSource(u);
    // DecloakToFire=no weapons otherwise remain Cloaked after firing.
    if(u->CloakState==CloakState::Cloaked || u->CloakState==CloakState::Cloaking)
        u->Uncloak(false);
}
void cardStillUncloak(void* unit,unsigned long returnAddress) {
    if(!unit || gState!=State::Active || !gDriver) return;
    auto* u=static_cast<TechnoClass*>(unit);
    const auto it=gUnitMods.find(u->UniqueID);
    if(it==gUnitMods.end()) return;
    auto& m=it->second.epsilon;
    const bool sourceActive=m.stillCloak || m.stillClock.active;
    const bool dome=alliedFor(u->Owner).has("HX_E_STL_03") && epCloaked(u);
    if(!sourceActive && !dome) return;
    unsigned long aresBase=0;
    if(auto* module=GetModuleHandleA("Ares.dll"))
        aresBase=static_cast<unsigned long>(reinterpret_cast<uintptr_t>(module));
    if(!hex::epsilon::stillUncloakClearsSource(true,returnAddress,aresBase)) return;
    if(dome) {
        m.ambush.reveal(u->Target?u->Target->UniqueID:0,true);
        m.cloak=false;
    }
    if(sourceActive) clearCardStillSource(u);
}
void onMindPaybackInput(void* unit,unsigned long key,void* warhead,void* attacker,void* sourceHouse,unsigned long callerReturn) {
    auto* sourceObj=static_cast<ObjectClass*>(attacker);
    auto* sourceUnit=sourceObj && (sourceObj->AbstractFlags&AbstractFlags::Techno)!=AbstractFlags::None ?
        static_cast<TechnoClass*>(sourceObj):nullptr;
    recordMindPaybackInput(static_cast<TechnoClass*>(unit),key,
        static_cast<WarheadTypeClass*>(warhead),sourceUnit,static_cast<HouseClass*>(sourceHouse),callerReturn);
}
void onMindPaybackResult(unsigned long key) {
    finishMindPaybackInput(key);
}
bool epsilonWarheadImmune(void* ptr,void* warhead,const int* amount) {
    if(gState!=State::Active || !ptr || !warhead) return false;
    if(mission) return amount && !*amount && mission->allies.freezeWarhead(
        static_cast<TechnoClass*>(ptr),static_cast<WarheadTypeClass*>(warhead));
    if(!epsilonWorld.active) return false;
    const std::string_view id=static_cast<WarheadTypeClass*>(warhead)->ID;
    if(id=="LibraLightWH") return epStormImmune(static_cast<TechnoClass*>(ptr));
    return hex::epsilon::isMagneticControlWarhead(id) &&
        alliedFor(static_cast<TechnoClass*>(ptr)->Owner).has("HX_EP_FIELD_01");
}
bool blockDominance(void* ptr) {
    if(gState!=State::Active || !ptr || !gDriver || !epsilonWorld.active) return false;
    auto* victim=static_cast<TechnoClass*>(ptr);
    for(const auto& cast:epsilonWorld.dominations)
        if(alliedSeats[cast.h].has("HX_E_MIND_11") && gDriver->current().frame()>=cast.start &&
           (cast.fired || gDriver->current().frame()>=cast.start+200) &&
           around(cast.cell,victim->GetMapCoords(),11)) return true;
    return false;
}
void epsilonHealing(void* target,void* warhead,int amount) {
    if(gState!=State::Active || !gDriver || !target || !warhead || amount<=0 ||
       std::string_view(static_cast<WarheadTypeClass*>(warhead)->ID)!="MantisLifeWH") return;
    auto* u=static_cast<TechnoClass*>(target);
    const int h=seatOf(u->Owner);
    if(h<0) return;
    auto& a=alliedSeats[h];
    if(a.has("HX_ES_TNK_02")) healBy(u,amount);
    if(a.has("HX_ES_TNK_03")) addStatus(u,h,"firepower",ep("HX_ES_TNK_03").v1,ep("HX_ES_TNK_03").v2);
}
// Ivan bombs retain their planting house even after the planter dies.
void ivanBombBlastBegin(void* ptr,const void* coords,void* warhead) {
    if(gState!=State::Active || !gDriver || !coords || !ptr || !warhead) return;
    auto* bomb=static_cast<BombClass*>(ptr);
    auto* wh=static_cast<WarheadTypeClass*>(warhead);
    const std::string_view wid=wh->ID;
    const bool ivanWarhead=wh==RulesClass::Instance->IvanWarhead || wid=="IvanWH" || wid=="IvanWHE";
    auto* house=bomb->OwnerHouse ? bomb->OwnerHouse : (bomb->Owner ? bomb->Owner->Owner : nullptr);
    if(!ivanWarhead || !house || !alliedFor(house).has("HX_S_INF_05")) return;
    auto* target=bomb->Target;
    if(!target || (target->AbstractFlags&AbstractFlags::Techno)==AbstractFlags::None) return;
    auto* tech=static_cast<TechnoClass*>(target);
    if(!tech->IsAlive || tech->Health<=0 || !tech->GetTechnoType()) return;
    auto* cell=MapClass::Instance.TryGetCellAt(*static_cast<const CoordStruct*>(coords));
    if(!cell) return;
    gIvanBlastChecks.push_back({bomb,house,tech->UniqueID,cell->MapCoords});
}
void ivanBombBlastEnd(void* ptr) {
    auto it=gIvanBlastChecks.end();
    for(auto i=gIvanBlastChecks.begin();i!=gIvanBlastChecks.end();++i) if(i->bomb==ptr) {it=i;break;}
    if(it==gIvanBlastChecks.end()) return;
    const auto check=*it;
    gIvanBlastChecks.erase(it);
    if(gState!=State::Active || !gDriver || (gOnline && !gSync.ready())) return;
    for(auto* t:TechnoClass::Array)
        if(t && t->UniqueID==check.targetId && t->IsAlive && t->Health>0) return;
    if(!check.house || !alliedFor(check.house).has("HX_S_INF_05")) return;
    const int seat=seatOf(check.house);
    if(seat>=0 && seat<int(gHouses.size()))
        gPendingIvanChains.push_back({seat,check.cell});
}
// Both suicide shots and FireDeathWeapon reach DamageArea. Scale only once.
int beginTruckBlast(unsigned frame,void* warhead,void* source,void* house,const void* point,int& damage,float baseSpread) {
    if(gState!=State::Active || !gDriver || !warhead || !point || damage<=0 || baseSpread<=0) return 100;
    auto* wh=static_cast<WarheadTypeClass*>(warhead);
    if(!demoWarhead(wh->ID)) return 100;
    auto* truck=static_cast<TechnoClass*>(source);
    if(truck && (!truck->GetTechnoType() || !demoTruck(truck->GetTechnoType()->ID))) return 100;
    auto* owner=truck && truck->Owner?truck->Owner:static_cast<HouseClass*>(house);
    const int h=seatOf(owner);
    if(h<0 || !alliedSeats[h].has("HX_S_BOMB_02")) return 100;
    damage=truckDamage(damage);
    const int extra=gCatalog->at("HX_S_BOMB_02").splashAdd;
    const int radius=int(baseSpread+0.5f)+extra;
    // The native offset table ends at ten cells. Filter out multi-cell targets
    // already struck by the engine before dispatching the outer ring.
    SecondaryBatch fringe{h,truck?hex::Key(truck->UniqueID):0u,wh->ID,{}};
    if(radius>10) {
        const auto center=CellClass::Coord2Cell(*static_cast<const CoordStruct*>(point));
        for(auto* t:TechnoClass::Array) {
            if(!usable(t) || t->IsInAir() || !opponents(owner,t->Owner)) continue;
            const auto c=t->GetMapCoords();
            const int dist=int(CellSpread::GetDistance(c.X-center.X,c.Y-center.Y));
            if(dist<=10 || dist>radius) continue;
            const int hit=int(damage*(1.0-(1.0-wh->PercentAtMax)*dist/radius)+0.5);
            if(hit>0) fringe.hits.push_back({hex::Key(t->UniqueID),hit,false,HitVisual::Truck});
        }
    }
    truckBlasts.push_back({frame,std::move(fringe)});
    return 100+int(100.0*extra/baseSpread+0.5);
}
void endTruckBlast(unsigned frame) {
    if(truckBlasts.empty() || truckBlasts.back().frame!=frame) return;
    auto& fringe=truckBlasts.back().fringe;
    if(!fringe.hits.empty()) secondaryHits.push_back(std::move(fringe));
    truckBlasts.pop_back();
}
int ivanDeathSpread(void* warhead,void* source,void* house) {
    if(gState!=State::Active || !gDriver || !warhead) return 100;
    auto* wh=static_cast<WarheadTypeClass*>(warhead);
    if(std::string_view(wh->ID)!="IvanDeathWH" || wh->CellSpread<=0) return 100;
    auto* src=static_cast<TechnoClass*>(source);
    auto* h=src && src->Owner ? src->Owner : static_cast<HouseClass*>(house);
    if(!h || !alliedFor(h).has("HX_S_INF_05")) return 100;
    return 100+int(100.0*2.0/double(wh->CellSpread)+0.5);
}
void onDirectBlast(void* firer,const void* coords,void* warhead) {
    if(gState==State::Active && gDriver && firer && coords && warhead &&
       (warhead==RulesClass::Instance->V3Warhead || warhead==RulesClass::Instance->V3EliteWarhead)) {
        auto* u=static_cast<TechnoClass*>(firer);
        auto* cell=MapClass::Instance.TryGetCellAt(*static_cast<const CoordStruct*>(coords));
        if(cell && u->GetTechnoType()) {
            const std::string_view id=u->GetTechnoType()->ID;
            if(id=="V3ROCKET" || id=="V3") scudImpact(u,cell->MapCoords,false,warhead==RulesClass::Instance->V3EliteWarhead);
        }
    }
    if(auto shot=cryoSource(firer)) addCryo(*shot,coords);
}
bool assaultTransport(void* ptr) {
    auto* u=static_cast<TechnoClass*>(ptr);
    return gState==State::Active && u && u->GetTechnoType() && hex::soviet::apc(u->GetTechnoType()->ID) &&
        alliedFor(u->Owner).has("HX_S_APC_03");
}
bool sovietPassengerTarget(void* ptr,void* target) {
    auto* u=static_cast<TechnoClass*>(ptr);
    if(!assaultTransport(u) || !target || u->Passengers.NumPassengers<=0) return false;
    // The card's own weapon is AA-only. Forward force-fire and attack targets
    // to the open-topped passengers so they can still shoot the clicked cell.
    u->SetTargetForPassengers(static_cast<AbstractClass*>(target));
    return true;
}
bool stopGravity(void* ptr,void* wh) {
    if(gState!=State::Active || !gDriver || !ptr || !wh ||
       std::string_view(static_cast<WarheadTypeClass*>(wh)->ID)!="AntiGravityWH") return false;
    auto* u=static_cast<TechnoClass*>(ptr);
    auto it=gUnitMods.find(u->UniqueID);
    return it!=gUnitMods.end() && it->second.soviet.gravityShield>gDriver->current().frame() && u->IsIronCurtained();
}
bool concreteTower(void* ptr) {
    if(gState!=State::Active || !ptr) return false;
    auto* obj=static_cast<ObjectClass*>(ptr);
    if(obj->WhatAmI()!=AbstractType::Building) return false;
    auto* b=static_cast<BuildingClass*>(obj);
    return b->Type && std::string_view(b->Type->ID)=="NADIST" && alliedFor(b->Owner).has("HX_USR_ANTI_01");
}
bool skipTowerDecay(void* ptr) {
    auto* anim=static_cast<AnimClass*>(ptr);
    if(gState!=State::Active || !anim || !anim->Type || std::string_view(anim->Type->ID)!="NADIST_B") return false;
    if(anim->OwnerObject) return concreteTower(anim->OwnerObject);
    auto* cell=MapClass::Instance.TryGetCellAt(anim->GetMapCoords());
    return cell && concreteTower(cell->GetBuilding());
}
void* siloAim(void* ptr) {
    auto* b=static_cast<BuildingClass*>(ptr);
    if(gState!=State::Active || !b || !b->Owner) return nullptr;
    auto it=gUnitMods.find(b->UniqueID);
    if(it==gUnitMods.end() || it->second.soviet.launchOwner<0 ||
       it->second.soviet.launchOwner!=seatOf(b->Owner)) return nullptr;
    return &it->second.soviet.nukeTarget;
}
int spyFormation(void* house,void* type,int count,void* aircraft) {
    auto* owner=static_cast<HouseClass*>(house);
    auto* model=static_cast<AircraftTypeClass*>(type);
    if(gState!=State::Active || !gDriver || !owner || !model) return count;
    if(std::string_view(model->ID)=="DBAT" && alliedFor(owner).has("HX_ES_ARSO_02")) {
        if(!aircraft) return count+gCatalog->at("HX_ES_ARSO_02").power.countAdd;
        gUnitMods[static_cast<AircraftClass*>(aircraft)->UniqueID].epsilon.raid=Unsorted::CurrentFrame;
        return count;
    }
    if(std::string_view(model->ID)!="WASTE") return count;
    const int h=seatOf(owner);
    if(h<0) return count;
    // SpyPlane creates the entire group synchronously. Resolve the power
    // once, before changing its original 2/4 aircraft count.
    auto& p=sovietHouses[h].raidPower;
    if(!aircraft) {
        p=gDriver->current().queryPower(hex::House(h),count==4?"PackAttackSpecial":"RadAttackSpecial");
        return hex::soviet::formation(count,p.formationFactor,p.countAdd);
    }
    auto& m=gUnitMods[static_cast<AircraftClass*>(aircraft)->UniqueID].soviet;
    m.raid=true;
    m.approach=p.approachSteps;
    m.exposure=p.exposureBP;
    return count;
}
bool ownFallout(void* ptr,const void* coords) {
    return gState==State::Active && !sovietRounds.empty() && ptr && coords &&
        createFallout(static_cast<BulletClass*>(ptr),*static_cast<const CoordStruct*>(coords));
}
bool forgetFallout(const void* site) {return !fallout.empty() && fallout.erase(static_cast<const RadSiteClass*>(site))!=0;}
void forgetProjectile(unsigned id) {
    if(mission) { mission->epsilon.forgetProjectile(id); return; }
    if(!mortarFlights.empty()) mortarFlights.erase(id);
    if(!smokeRockets.empty()) smokeRockets.erase(id);
    epsilonWorld.salvos.erase(id);epsilonWorld.charged.erase(id);
    if(!sovietRounds.empty()) sovietRounds.erase(id);
    if(!hammerFragments.empty()) hammerFragments.erase(id);
    if(!kingsShots.empty()) kingsShots.erase(id);
    if(!madShots.empty()) madShots.erase(id);
    if(!gCryoShots.empty()) gCryoShots.erase(id);
    infiltrationForgetProjectile(id);
}

void onCombat(void* victim,void* attacker) {
    if(mission) {
        mission->epsilon.hit(static_cast<TechnoClass*>(victim),static_cast<TechnoClass*>(attacker));
        mission->tactics.hit(static_cast<TechnoClass*>(victim),static_cast<TechnoClass*>(attacker));
        return;
    }
    if(gState!=State::Active || !gDriver) return;
    for(void* ptr:{victim,attacker}) {
        auto* unit=static_cast<TechnoClass*>(ptr);
        if(unit && unit->Owner && seatOf(unit->Owner)>=0 && unit->WhatAmI()==AbstractType::Infantry)
            gUnitMods[unit->UniqueID].recovery.hit(gDriver->current().frame());
    }
    auto* from=static_cast<TechnoClass*>(attacker);
    auto* to=static_cast<TechnoClass*>(victim);
    if(from && to && opponents(from->Owner,to->Owner) && from->GetTechnoType()) {
        onHitEffects(from,to);
        // Refresh only confirmed drone hits, never a cancelled shot.
        if(std::string_view(from->GetTechnoType()->ID)=="DRACOD" && alliedFor(from->Owner).has("HX_FC_V1R_01")) {
            const int h=seatOf(from->Owner);
            if(h>=0 && h<8) {
                auto& until=gUnitMods[to->UniqueID].foehn.marks[h];
                until=std::max(until,gDriver->current().frame()+120);
            }
        }
        const std::string_view id=from->GetTechnoType()->ID;
        const auto& a=alliedFor(from->Owner);
        if(a.has("HX_A_INF_10") && from->WhatAmI()==AbstractType::Infantry) {
            addStatus(to,seatOf(from->Owner),"slow",8000,45);
            addStatus(to,seatOf(from->Owner),"vulnerable",12500,45);
        }
        if(id=="WOLF" && a.has("HX_USR_HYD_02")) addStatus(to,seatOf(from->Owner),"slow",7500,45);
    if(id=="CHITZ" && (a.has("HX_USR_DOG_01") || a.has("HX_USR_DOG_02"))) sovietEMP(to,15);
    if(id=="YUNRU" && a.has("HX_CN_YUN_02") && to->IsUnderEMP())
        addStatus(to,seatOf(from->Owner),"vulnerable",11500,
            std::max(15,int(to->EMPLockRemaining)));
        if(id=="SNIPE" && a.has("HX_EU_INF_01")) gUnitMods[to->UniqueID].noHeal=gDriver->current().frame()+hex::runtime::sniperBlock;
        if(id=="ARMR" && a.has("HX_PA_INF_20") && !to->IsInAir()) addStatus(to,seatOf(from->Owner),"slow",4000,15);
        if(id=="KTNK" && a.has("HX_PA_ART_21")) addStatus(to,seatOf(from->Owner),"slow",7000,45);
    }
}

void onDestroyed(void* victimPtr,void* killerPtr) {
    if(gState!=State::Active || !gDriver || gLocal>=gHouses.size()) return;
    auto* v=static_cast<TechnoClass*>(victimPtr);
    auto* k=static_cast<TechnoClass*>(killerPtr);
    if(!v || !v->Owner || gDeaths.count(v->UniqueID)) return;
    if(mission) {
        gDeaths.insert(v->UniqueID);
        mission->allies.destroyed(v,k);
        mission->epsilon.destroyed(v,k);
        mission->forces.destroyed(v,k);
        if((alliedSeats[0].has("HX_A_IFV_01") || alliedSeats[0].has("HX_A_IFV_20")) &&
           !erasedUnits.count(v->UniqueID) && !v->TemporalTargetingMe && missionRescue(v)) {
            alliedLoss(v,0);
        }
        return;
    }
    if(!beaconDecay.empty()) beaconDecay.erase(v->UniqueID);
    const auto local=gHouses[gLocal];
    const auto victim=std::find(gHouses.begin(),gHouses.end(),v->Owner);
    if(victim==gHouses.end()) return;
    auto* type=v->GetTechnoType();
    if(!type) return;
    const auto kind=v->WhatAmI();
    const bool building=kind==AbstractType::Building;
    // Only victims already scheduled for native phase erasure carry the marker; native Temporal
    // handles their object teardown. Suppress project death-trigger cards (below) for them.
    const bool erased=erasedUnits.count(v->UniqueID)!=0;
    const bool combat=k && k!=v && k->Owner && k->Owner!=v->Owner &&
        std::find(gHouses.begin(),gHouses.end(),k->Owner)!=gHouses.end() &&
        !v->Owner->IsAlliedWith(k->Owner) && !k->Owner->IsAlliedWith(v->Owner);
    // A confirmed vehicle death can lack a credited killer. Never synthesize a kill.
    if(gOnline && !gSync.ready()) return;

    gDeaths.insert(v->UniqueID);
    infiltrationDeathChecks(v,k,combat,erased);
    std::erase_if(capturedBases,[&](const auto& base){return base.id==v->UniqueID;});
    if(!erased && epsilonWorld.active) epsilonDeath(v,combat?k:nullptr);
    if(combat) alliedKill(k,v);
    if(!erased && std::string_view(type->ID)=="EMPR" && alliedFor(v->Owner).has("HX_CN_NUWA_04"))
        pendingAllied.push_back({seatOf(v->Owner),v->GetMapCoords(),"DESOR",false,false,false});
    if(std::string_view(type->ID)=="GACRYO" && !erased) {
        const auto pos=v->GetCenterCoords();
        if(auto shot=cryoSource(v)) addCryo(*shot,&pos);
    }
    if(erased) log("phase erase removal observed id="+std::to_string(v->UniqueID));
    if(!erased && combat && v->Berzerk) foehnRelay(v);
    if(combat && (std::string_view(type->ID)=="BOID" || std::string_view(type->ID)=="FABOID")) {
        auto& state=foehnHouses[seatOf(v->Owner)];
        state.boid=0;state.deployed=false;
        for(auto& s:state.stock) s={};
    }
    if(!erased && combat) {sovietKill(k,v);foehnKill(k,v);}
    if(!erased && kind==AbstractType::Unit) {
        auto* victimFoot=static_cast<FootClass*>(v);
        auto* drone=victimFoot->ParasiteEatingMe;
        if(drone && drone!=k && drone->IsAlive && drone->GetTechnoType() &&
           std::string_view(drone->GetTechnoType()->ID)=="DRON" &&
           alliedFor(drone->Owner).has("HX_S_TER_04") && drone->ParasiteImUsing &&
           drone->ParasiteImUsing->Victim==victimFoot) drone->ParasiteImUsing->ExitUnit();
        TechnoClass* credit=nullptr;
        auto isDron=[](TechnoClass* u){return u && u->GetTechnoType() && std::string_view(u->GetTechnoType()->ID)=="DRON";};
        if(isDron(k) && k!=v) credit=k;
        else if((!k || k==v) && isDron(drone)) credit=drone;
        if(credit && credit->IsAlive && credit->Health>0 && credit->Owner && v->Owner &&
           opponents(credit->Owner,v->Owner) && alliedFor(credit->Owner).has("HX_S_TER_04") &&
           gUnitMods[credit->UniqueID].noHeal<=gDriver->current().frame()) {
            const auto hp=UnitHealth::read(credit);
            if(hp.current>0 && hp.current<hp.maximum) {
                UnitHealth::heal(credit,hp.current+std::min(hp.maximum/2,hp.maximum-hp.current));
                credit->MarkForRedraw();
            }
        }
    }
    if(!erased && combat && std::string_view(type->ID)=="V3ROCKET") {
        auto* launcher=hex::runtime::registeredPointer(TechnoClass::Array,v->SpawnOwner);
        scudImpact(v,v->GetMapCoords(),true,launcher && launcher->Veterancy.IsElite());
    }
    if(combat && std::string_view(type->ID)=="CMISL") {
        auto* launcher=hex::runtime::registeredPointer(TechnoClass::Array,v->SpawnOwner);
        if(usable(launcher) && alliedFor(launcher->Owner).has("HX_USR_AKU_01"))
            gUnitMods[launcher->UniqueID].soviet.cloakEnd=gDriver->current().frame()+75;
    }
    if(!erased) {
        const auto seat=int(victim-gHouses.begin());
        if(demoTruck(type->ID) && alliedSeats[seat].has("HX_S_BOMB_03") &&
           inBounds(v->GetMapCoords().X,v->GetMapCoords().Y))
            pendingAllied.push_back({seat,v->GetMapCoords(),"IVAN",false,false,false});
        sovietLoss(v,seat);
        alliedLoss(v,int(victim-gHouses.begin()));
    }
    if(!combat && (kind!=AbstractType::Unit || (!gOnline && v->Owner!=local))) return;
    const bool eligible=!building && type->TechLevel>=8 && type->TechLevel<=10 &&
        gameCards.models.count(type->ID) && !hex::runtime::hero(type->ID) &&
        (kind==AbstractType::Infantry || (kind==AbstractType::Unit && !type->Naval));
    if(gOnline && combat) {
        const auto killer=std::find(gHouses.begin(),gHouses.end(),k->Owner);
        gPeerKills[killer-gHouses.begin()].push_back({building,std::max(0,type->Cost),eligible,hex::runtime::epic(type->ID),type->ID,v->GetMapCoords().X,v->GetMapCoords().Y});
    } else if(!gOnline && combat && k->Owner==local) {
        gKills.push_back({building,std::max(0,type->Cost),eligible,hex::runtime::epic(type->ID),type->ID,v->GetMapCoords().X,v->GetMapCoords().Y});
    }
    if(erased) return;
    if(building || kind==AbstractType::Unit || kind==AbstractType::Aircraft || kind==AbstractType::Infantry) {
        const auto cell=v->GetMapCoords();
        if(cell.X<0 || cell.Y<0 || cell.X>511 || cell.Y>511) return;
        const auto it=gOrders.find(v->UniqueID);
        const int paid=it==gOrders.end()?0:it->second.refundBasis();
        gLosses[victim-gHouses.begin()].push_back({building,UnitHealth::snapshot(v).maximum,paid,cell.X,cell.Y,
            kind==AbstractType::Aircraft,kind==AbstractType::Aircraft &&
            static_cast<AircraftTypeClass*>(type)->Fighter && gameCards.models.count(type->ID),
            hex::runtime::epic(type->ID),type->TechLevel>=8,type->ID,!combat,kind==AbstractType::Infantry});
        if(v->Owner==local && kind==AbstractType::Unit && gameCards.marchLogs<60) {
            ++gameCards.marchLogs;
            log("vehicle loss type="+std::string(type->ID)+" frame="+std::to_string(gDriver->current().frame())+
                " combat="+std::to_string(combat)+" max="+std::to_string(UnitHealth::snapshot(v).maximum));
        }
    } else return;
    if(traceEnabled) log(std::string(combat && k->Owner==local?"kill ":"loss ")+"type="+type->ID+
        " id="+std::to_string(v->UniqueID)+" cost="+std::to_string(type->Cost));
}

// HX_LC_BURA_03 doubles the salvo. The engine Burst=8 is shared by the type,
// so mirror each committed rocket with the same weapon and payload. The
// launcher still spends its 8-ammo clip on the original rockets and enters
// reload after all 16 rockets (8 native + 8 mirrored) have left the tubes.
bool duplicateSalvo(void* ptr,void* bulletPtr) {
    if(gState!=State::Active || !gDriver || !ptr || !bulletPtr) return false;
    auto* u=static_cast<TechnoClass*>(ptr);
    auto* b=static_cast<BulletClass*>(bulletPtr);
    if(!u->Owner || !u->GetTechnoType() || !b->WeaponType) return false;
    const std::string_view id=u->GetTechnoType()->ID;
    if(id=="TRIKE2" && gUnitMods[u->UniqueID].epsilon.extra && u->CurrentBurstIndex<2) return true;
    if(id=="URAGAN" && alliedFor(u->Owner).has("HX_FL_V1R_09"))
        return u->CurrentBurstIndex==0 && std::string_view(b->WeaponType->ID)=="UraganPunches" && b->Health>0;
    if(id!="BURA" && id!="BURA2") return false;
    if(!alliedFor(u->Owner).has("HX_LC_BURA_03")) return false;
    const std::string_view weapon=b->WeaponType->ID;
    return weapon.starts_with("BuratinoStrike") && b->Health>0;
}
int adjustProductionPrice(int price, void* housePtr, void* typePtr) {
    if (price <= 0 || gState != State::Active || !gDriver || !housePtr || !typePtr) return price;
    auto* house = static_cast<HouseClass*>(housePtr);
    auto* type = static_cast<TechnoTypeClass*>(typePtr);
    int mapped = -1;
    for (size_t i = 0; i < gHouses.size(); ++i) {
        if (gHouses[i] == house) { mapped = int(i); break; }
    }
    if(mapped<0) return price;
    if(mission && (mission->suspended || house!=HouseClass::CurrentPlayer ||
                   !house->IsHumanPlayer || house->IsObserver())) {
        // A transfer cannot change the cancellation basis of the original
        // paid order. A later object (even of the same type) is a new quote.
        const int locked=mission->production.suspendedPrice(type);
        return locked>0?locked:price;
    }
    if(mission && !missionOrderAllowed(type)) return price;
    const auto seat=hex::House(mapped);
    // The next queued order can be priced before this frame's post-update
    // scan sees the preceding delivery. Preview it without mutating the run.
    if(mission) {
        const int locked=mission->production.lockedPrice(type);
        if(locked>0) return locked;
    }
    auto stats=mission?mission->production.preview(type):orderStats(mapped,type);
    const int line=lineOf(type);
    if(!mission && line>=0 && !gOrders.empty() && !gInFrame &&
       std::any_of(gDriver->current().view(seat).grants.begin(),gDriver->current().view(seat).grants.end(),
           [](const hex::Grant& g){return gCatalog->at(g.card).effect==hex::Effect::StreakCost;})) {
        auto preview=gRuns[mapped][line];
        for(auto* object:TechnoClass::Array) {
            if(!object || object->Owner!=house || !object->IsOnMap || object->InLimbo) continue;
            const auto it=gOrders.find(object->UniqueID);
            if(it==gOrders.end() || !it->second.queued || it->second.price<=0) continue;
            auto* prev=object->GetTechnoType();
            if(prev && lineOf(prev)==line) preview.finish(prev->ID,false);
        }
        if(preview.model!=gRuns[mapped][line].model || preview.completed!=gRuns[mapped][line].completed)
            stats=gDriver->current().query(seat,categoryOf(type),type->ID,&preview,productTags(mapped,type));
    }
    if(std::string_view(type->ID)=="DIVER" && alliedSeats[mapped].has("HX_FH_V1C_06")) {
        const auto& state=foehnHouses[mapped];
        bool due=state.diverDue && !state.diverReserved;
        // Price for the next queued unit may be requested during delivery.
        for(auto* t:UnitClass::Array) {
            if(!usable(t) || t->Owner!=house || t->Type!=type || !gOrders.count(t->UniqueID)) continue;
            const auto& order=gOrders.at(t->UniqueID);
            if(!order.delivered && order.queued && order.price>0) due=t->UniqueID!=state.diverReserved;
        }
        if(due) stats.priceBP=std::max(1,stats.priceBP/2);
    }
    if(std::string_view(type->ID)=="HEPH" && alliedSeats[mapped].has("HX_EH_HADES_01")) return ep("HX_EH_HADES_01").v4;
    if(std::string_view(type->ID)==kCloneShin && alliedSeats[mapped].has("HX_PA_ROB_22"))
        return unlockCardValue("HX_PA_ROB_22",1,3200);
    if(std::string_view(type->ID)==kCloneSThor && alliedSeats[mapped].has("HX_EU_ARM_24"))
        return unlockCardValue("HX_EU_ARM_24",1,3000);
    if (stats.priceBP == 10000) return price;
    const int adjusted = static_cast<int>(std::int64_t(price) * stats.priceBP / 10000);
    if(mapped==int(gLocal) && type->WhatAmI()==AbstractType::InfantryType &&
       gameCards.infantryQuotes.insert(std::string(type->ID)+":"+std::to_string(stats.priceBP)).second)
        log("infantry price type="+std::string(type->ID)+" base="+std::to_string(price)+
            " adjusted="+std::to_string(adjusted)+" bp="+std::to_string(stats.priceBP));
    if (gPriceLogCount < 12) {
        ++gPriceLogCount;
        log("price house=" + std::to_string(mapped) + " type=" + std::string(type->ID ? type->ID : "?") + " base=" + std::to_string(price) +
            " adjusted=" + std::to_string(adjusted) + " bp=" + std::to_string(stats.priceBP));
    }
    return adjusted;
}

#ifdef HEX_GAP_DIAG
bool allowParityProbe() { return !gOnline && gState==State::Active && gDriver; }
#endif
} // namespace HexRuntime

#ifdef HEX_TEST_INPUT
#include "hex/starfall/BenchDriver.inc"
// Per-frame diagnostics now use the separate HEX_GAP_DIAG build.
#ifndef HEX_NO_BENCH_HOOKS
#include "hex/starfall/BenchHooks.inc"
#endif
#endif



