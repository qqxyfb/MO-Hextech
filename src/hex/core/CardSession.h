#pragma once
#include "hex/catalog/Catalog.h"
#include "hex/catalog/EffectSpec.h"
#include <array>
#include <deque>
#include <map>
#include <memory>
#include <set>

namespace hex {
using Frame = std::int64_t;
using Key = std::uint32_t;
using House = std::uint32_t;
constexpr Frame TicksPerSecond = 15;
// 时间节拍：开局 + 8:00 / 14:00 / 20:00 / 25:00 / 30:00。
enum class Source { Initial, Time1, Time2, Time3, N1, N2, N3, Buy1, Buy2, Buy3, Relief, Supply, Test, Time4, Time5, ExtraTime, BuyRepeat, FateGift, Campaign };
inline constexpr Frame TimeBeatFrames[] = {0, 8 * 60 * TicksPerSecond, 14 * 60 * TicksPerSecond,
    20 * 60 * TicksPerSecond, 25 * 60 * TicksPerSecond, 30 * 60 * TicksPerSecond};
inline constexpr Source TimeBeatSources[] = {Source::Initial, Source::Time1, Source::Time2,
    Source::Time3, Source::Time4, Source::Time5};
inline constexpr unsigned TimeBeatCount = sizeof(TimeBeatFrames) / sizeof(TimeBeatFrames[0]);
inline constexpr Frame ExtraTimeIntervalFrames = 5 * 60 * TicksPerSecond;
inline constexpr Frame TechHoldFrames = 5 * 60 * TicksPerSecond;
inline constexpr int BuyPrices[]={7500,12500,20000};
inline int buyCost(unsigned tier,bool legacy=false) { static constexpr int oldPrices[]={5000,7500,10000}; return legacy?oldPrices[tier]:BuyPrices[tier]; }
inline int reconSeconds(int sector, Rarity tier) {
    static constexpr int durations[8][3] = {
        {35,70,120},{40,80,140},{45,90,150},{40,80,140},
        {35,75,130},{45,90,150},{40,80,140},{36,84,144}
    };
    return durations[sector][int(tier)];
}
// 通用卡的阵营限制：与单机/联机无关，统一在核心合法性判定中生效。
inline bool sideAllows(Effect e,int side) {
    if(side<0) return true;
    return !effectSpec(e).sideRestricted || side<3;
}
// 万象摹本可复制的效果：排除选牌/目标选择/依赖特殊状态或递归复制的卡。
inline bool copyableEffect(Effect e) { return effectSpec(e).copyable; }
enum class Operation { Open, Reroll, Pick, Buy, Gift, Return, Activate, Test, Lock, BenchGrant, Decline };
inline constexpr unsigned BasicUsedMask=(1u<<(unsigned(Source::Relief)+1))-1u;
inline constexpr unsigned TestUsed=1u<<unsigned(Source::Test);
inline constexpr unsigned TimeUsed=(1u<<unsigned(Source::Time4))|(1u<<unsigned(Source::Time5));
enum class Result { Ok, Duplicate, NotActive, Invalid, Stale, NoFunds, Cooldown, Used, MissingTech, Sequence };
enum class Category {
    Infantry, Vehicle, Other,
    Aircraft, Building, Defense, Production, Superweapon,
    Harvester, Amphibious, MCV, Epic, Hero
};

struct Token {
    Key id;
    Source source;
    Rarity rarity;
    House origin;
};
struct Grant {
    Key id;
    Id card;
    Frame start;
};
struct Offer {
    Key version = 0;
    std::vector<Id> choices;
    std::vector<Rarity> rarities; // 与 choices 平行：每格已掷出的品质，重抽与修补沿用
    std::vector<bool> locked;     // 与 choices 平行：锁定格在重抽时豁免，确认选卡后清空
};
inline Rarity tacticRarity(const Id& id) {
    if (id.size() >= 5 && id[3] == '-' && id[4] == 'R') return Rarity::Rare;
    if (id.size() >= 5 && id[3] == '-' && id[4] == 'P') return Rarity::Prismatic;
    return Rarity::Common;
}
inline int tacticValue(const Id& code,int tier) {
    if(code=="B01" || code=="B03") return 5*(tier+1);   // 5/10/15
    if(code=="B02") return 4*(tier+1);                  // 4/8/12
    if(code=="B04" || code=="B05") return 10*(tier+1);  // 10/20/30
    return 0;
}

inline Rarity campaignTier(unsigned round) {
    return round==3 || round==6 ? Rarity::Prismatic :
           round==2 || round==5 ? Rarity::Rare : Rarity::Common;
}
inline bool campaignReserve(const Id& id,unsigned round) {
    return id.size()==5 && id[0]=='B' && id[1]=='0' && id[2]>='1' && id[2]<='4' &&
           id[3]=='-' && round>=1 && round<=6 && id[4]=="CRP"[(round-1)%3];
}
struct PendingBlast {
    Frame due = 0;
    int x = 0, y = 0, radiusBP = 0, damage = 0;
};
struct HouseState {
    int side = -1;                    // 主阵营 0–3；-1 表示未指定（核心测试/旧调用不限制）
    Id faction, subfaction;           // Allied/Soviet/Epsilon/Foehn；USA/EU/Pacific/...
    Key lastSequence = 0;
    unsigned used = 0;
    Frame buyAfter = 0;
    unsigned extraTimeIssued = 0, buyCompletedRounds = 0, buyRoundProgress = 0, buyTotalIssued = 0;
    std::array<Frame,3> since{{-1,-1,-1}};
    bool sent = false, received = false;
    unsigned rerolls = 2;
    unsigned paidRerolls = 0;         // 本席位整局累计的已付费重抽次数（Pick 选卡不清零）
    std::deque<Token> queue;
    Offer offer;
    Key offerSerial = 0;              // 展示版本单调递增，避免旧页版本复用
    std::vector<Grant> grants;
    std::vector<Frame> debtExpiry;
    std::vector<Grant> campaignTactics; // round, full reserve ID, committed frame
    Id previousTactic;
    std::map<Id,int> tactics;          // 补位战术累计数值：B01~B05 -> X 总和
    // 通用卡架构扩展状态
    bool chosenUsed = false;          // 天选之子：每局一次
    bool cardCopyUsed = false;        // 万象摹本：每局一次，本卡不进入手牌
    std::map<Id, Frame> skillReady;   // 主动技能就绪帧（按卡 ID 排序保存）
    unsigned intuitionGranted = 0;    // 海克斯直觉已赠送的重抽次数
    Frame crateNext = -1;             // 空投补给箱下一次到期帧
    Frame supplyNext = -1;            // 前线补给下一次到期帧
    Frame airReady = 0;               // 制空霸权重生冷却
    std::map<Key,int> fullLoads;
    bool extensionBuilt=false;
    int miteDeliveries=0;
    bool miteGiftGranted=false;
    int veinCount = 0;                // 双倍矿脉满载卸载计数
    std::vector<PendingBlast> blasts; // 死亡行军延时自爆
    int streak = 0;                   // 当前订单的连续生产序号
    Id streakType;
    bool batchReady = false;          // 批次生产：下一辆同型号享受工时减免
    std::vector<Id> killedTypes;      // 逆向工程：已摧毁的敌方 T3+ 单位型号
    Offer savedOffer;                 // 天选之子：原页
    bool altActive = false;           // 天选之子：当前展示新页
};
struct Intent {
    House house;
    Key sequence;
    Operation op;
    Key token = 0, version = 0;
    unsigned argument = 0; // Buy 1..3, Pick zero-based index, Gift destination
    std::vector<Id> targets; // 命运重铸/精炼/升格/镜像/孤注一掷/跨玩家移卡的可选目标卡
    int targetX = -1, targetY = -1; // 侦察补位目标地格（-1 表示未指定；普通卡禁止携带）
    int targetHouse = -1;           // 跨玩家卡（卡牌剥离/构筑崩解/命运馈赠）的目标席位；-1 表示未指定
};
// 跨玩家目标候选：card 为空表示仅选目标玩家（命运馈赠），否则为指定玩家的目标卡。
struct CrossChoice { House house; Id card; };
// 跨玩家目标在面板选项列表中的复合键（避免不同玩家持有同 ID 卡时冲突）。
inline Id crossPlayerKey(House h) { return "#" + std::to_string(h); }
inline Id crossCardKey(House h, const Id& card) { return "#" + std::to_string(h) + ":" + card; }
inline bool parseCrossHouseDigits(const Id& s, House& out) {
    if (s.empty() || s.size() > 4 || s.find_first_not_of("0123456789") != std::string::npos) return false;
    unsigned long v = std::stoul(s);
    if (v >= 8) return false;
    out = static_cast<House>(v);
    return true;
}
inline bool parseCrossPlayerKey(const Id& key, House& house) {
    return key.size() >= 2 && key[0] == '#' && key.find(':') == std::string::npos &&
           parseCrossHouseDigits(key.substr(1), house);
}
inline bool parseCrossCardKey(const Id& key, House& house, Id& card) {
    const auto colon = key.find(':');
    if (key.size() < 4 || key[0] != '#' || colon == std::string::npos || colon + 1 >= key.size()) return false;
    if (!parseCrossHouseDigits(key.substr(1, colon - 1), house)) return false;
    card = key.substr(colon + 1);
    return true;
}
struct Loss {
    bool building = false;
    int maximumHealth = 0, paid = 0;
    int x = 0, y = 0;
    // 引擎补充字段（缺省不影响旧调用）
    bool aircraft = false, fighter = false, epic = false, t3 = false;
    Id type;
    bool marchOnly=false; // Neutral or environmental loss, no combat rewards.
    bool infantry=false;
};
struct Kill {
    bool building = false;
    int cost = 0;
    bool t3 = false, epic = false;
    Id type;
    int x=-1,y=-1;
};
struct Unload {
    int baseValue = 0;
    bool full = false;
    Key miner = 0;
    int loadValue = 0;
    bool mite=false;
};
struct Facts {
    bool active = true;
    int team = -1;
    std::int64_t balance = 0;
    std::array<bool,3> nodes{}; // validated instances after ownership and destruction
    bool initialBaseKilled = false;
    std::vector<Loss> losses; // eligible losses only, once per object
    // 通用卡所需事实
    std::vector<Kill> kills;       // 本帧己方摧毁的敌方对象
    std::int64_t income=0; // native credits received since the last commit
    std::vector<Unload> unloads;   // 本帧矿车卸载事件
    int streak = 0;                // 当前生产订单的连续同型号序号（>=1）
    Id streakType;
    bool batchReady = false;       // 批次生产已满足 3 辆条件，下一辆同型号享受减免
    std::vector<Id> mirrorable;    // 镜像协议可复制的对手卡
    std::vector<Id> copyable;      // 万象摹本：任意其他玩家已持有的卡（核心再排除已持有与不可复制）
    std::set<Id> fielded,buildable;
    std::vector<Id> t4Options;     // T4 试产可选型号
    // 战役节点按位锁存（R1=1、R2=2、R3=4）。资格只在当前帧有效，剧情事件不能充当生产许可。
    unsigned campaignReady = 0, campaignSkip = 0;
    bool campaignPlayable = false, campaignEnded = false;
    std::set<Id> campaignEligible;
};
struct Match {
    std::uint32_t seed = 1;
    unsigned houses = 1;
    bool noBases = false, infantryOnly = false;
    bool campaign = false, disabled = false;
    bool legacyPurchases = false; // Replay HXF1–6 only.
    unsigned aiMask = 0;
    std::vector<int> sides; // 可选：按席位的主阵营，用于单机/联机共用的阵营限定合法性
    std::vector<Id> factions;     // 可选：按席位的大阵营（Allied/Soviet/Epsilon/Foehn）
    std::vector<Id> subfactions;  // 可选：按席位的子阵营（USA/EU/Pacific/...）
    unsigned extraTimeCards = 0;    // 额外时间卡张数 0..9（0 = 原版不增发）
    unsigned buyRounds = 1;         // 购买卡轮次 0..4（默认 1；0 = 不可购买）
    unsigned initialRerolls = 2;    // 开局初始重抽次数 0..10（卡效果/测试赠送另叠加）
    bool testMode = false;          // 测试模式开关（默认关闭；开启后单机与联机一致开放）
    Id campaignId;                  // 运行时核验的任务、版本、难度、主控与策略标识
    std::vector<std::vector<Id>> campaignRounds; // 每轮独立的静态上限，顺序固定
    bool campaignFixed = false; // 按地图表进入的主线任务，A01 使用独立策略
    bool campaignSix() const { return campaign && campaignRounds.size()==6; }
    unsigned campaignRerolls(unsigned round) const {
        return !campaignFixed && (!campaignSix() || (round>=1 && round<=5 && (round&1u))) ? 1u : 0u;
    }
};
struct Repair { House house; int x, y, radius, amount; bool evolved=false; };
struct TriggerCue {
    House house;
    Effect effect;
    int x,y,value;
};
struct Recon { House house; int sector, radius, frames; int x = -1, y = -1; }; // sector=-1 表示出生点侦察；x,y 为目标地格
struct Event {
    House house = 0;
    Id kind;
    int x = 0, y = 0;
    int value = 0;     // 现金 / 伤害 / 倍率基点等
    int count = 0;     // 数量 / 档位
    int radius = 0;    // 半径基点（1000 = 1 格）
    Frame due = 0;
    Id subject;        // 单位型号等
};
struct Report {
    std::vector<std::pair<Intent,Result>> results;
    std::vector<std::int64_t> cashDelta;
    std::vector<Repair> repairs;
    std::vector<TriggerCue> cues; // Presentation only, after successful commit.
    std::vector<Recon> recon;
    std::vector<Event> events;
};
struct ProductionRun {
    Id model;
    int completed=0, batch=0;
    void finish(const Id& type,bool combat) {
        if(type!=model) {model=type; completed=batch=0;}
        if(completed<2) ++completed;
        batch=combat ? (batch+1)%4 : 0;
    }
};
// Tags augment the primary class without dropping vehicle or infantry modifiers.
struct ProductTags {
    bool ace=false, epic=false, flying=false, logistics=false, nonCombat=false;
    int factories=1, multipleBP=10000;
    std::vector<Id> traits; // 通用标签（infantry/vehicle/hero/ifv/...），由核心与运行时共同填充
    bool hasTrait(const Id& id) const {
        return std::find(traits.begin(),traits.end(),id)!=traits.end();
    }
};
inline const char* categoryTag(Category category) {
    switch(category) {
    case Category::Infantry: return "infantry";
    case Category::Vehicle: return "vehicle";
    case Category::Aircraft: return "aircraft";
    case Category::Building: return "building";
    case Category::Defense: return "defense";
    case Category::Production: return "production";
    case Category::Superweapon: return "superweapon";
    case Category::Harvester: return "harvester";
    case Category::Amphibious: return "amphibious";
    case Category::MCV: return "mcv";
    case Category::Epic: return "epic";
    case Category::Hero: return "hero";
    default: return "other";
    }
}
inline std::vector<Id> productTraits(Category category,const ProductTags& tags) {
    std::vector<Id> traits=tags.traits;
    traits.push_back(categoryTag(category));
    if(tags.ace) traits.push_back("hero");
    if(tags.epic) traits.push_back("epic");
    if(tags.flying) traits.push_back("flying");
    if(tags.logistics) traits.push_back("logistics");
    if(tags.nonCombat) traits.push_back("noncombat");
    return traits;
}
struct Stats {
    int priceBP = 10000, healthBP = 10000, speedBP = 10000, firepowerBP = 10000;
    int buildTimeBP = 10000, powerDrainBP = 10000, cooldownBP = 10000, superCooldownBP = 10000;
    int speedFlat = 0;
    int visionBonus = 0;
    int buildLimitBonus = 0;
    int orePriceBP = 10000;
    int genericOrePriceBP = 10000;
    int incomeBP = 10000;
    int antiInfantry = 0, antiArmor = 0; // 0 无 / 1 原版 / 2 升级
    bool radarFull = false, radarImmune = false;
    bool veteranInfantry = false, infantryRegen = false, vehicleNanoRepair = false;
    bool t2SupportSW = false, t2OffensiveSW = false;
    bool heroEpicMultiFactory = false;
    bool productionLimitOne = false;
    int rapidDeployBP = 0;        // 快速部署：出厂后移速加成（基点）
    Frame rapidDeployFrames = 0;  // 快速部署持续帧数
    std::int64_t price(int base) const { return std::int64_t(base) * priceBP / 10000; }
    // 反步兵弹 / 穿甲弹芯：按原修正比（基点）分档乘算
    Params infantryAmmo{},armorAmmo{};
    int ammoPercent(bool vsInfantry,int originalBP) const;
    int ammoBP(bool vsInfantry, int originalBP) const;
};

struct PowerStats {
    int formationFactor = 1, approachSteps = 1, exposureBP = 10000;
    int priceBP = 10000, cooldownBP = 10000, durationBP = 10000;
    int rangeAdd = 0, countAdd = 0, chargesAdd = 0;
};
struct CombatContext {
    Category attackerCategory = Category::Other, defenderCategory = Category::Other;
    Id attackerModel, defenderModel;
    ProductTags attackerTags, defenderTags;
};
struct CombatMods {
    int damageBP = 10000, damageTakenBP = 10000;
    int totalBP() const { return int(std::int64_t(damageBP) * damageTakenBP / 10000); }
};
struct DeathContext {
    Category victimCategory = Category::Other;
    Id victimModel;
    ProductTags victimTags;
    bool building = false, aircraft = false;
};
struct DeathMods {
    int refundBP = 0;
    bool suppressDeathEffects = false, noCorpse = false;
};
struct WeaponStats {
    int reloadBP = 10000;
    int rangeAdd = 0, splashAdd = 0, multiTargetAdd = 0;
    int passengerSlotsAdd = 0, passengerWeaponBP = 10000;
    bool moveFire = false, simultaneousFire = false;
};

class CardSession {
public:
    CardSession(Catalog rules, Match match);
    // One complete simulation frame per call. Caller owns native cash/units.
    Report step(const std::vector<Facts>& world, std::vector<Intent> commands = {});
    Frame frame() const { return frame_; }
    const HouseState& view(House h) const { return players_.at(h); }
    bool hasEffect(House h, Effect effect) const {
        return h < players_.size() && owns(players_[h], effect);
    }
    bool techEnabled() const { return !match_.noBases; }
    bool enabled() const { return !players_.empty(); }
    const Match& matchConfig() const { return match_; }
    bool testMode() const { return match_.testMode; }
    Result validateBuy(House h, unsigned argument, const Facts& facts, std::int64_t cash) const;
    void appendAiCommands(const std::vector<Facts>& world,std::vector<Intent>& commands) const;
    Stats query(House h, Category category,const Id& model={},const ProductionRun* run=nullptr, const ProductTags& tags={}) const;
    // A bit in grantMask authorizes that grant index for this exact paid model.
    Stats campaignQuote(Category,const Id&,const ProductionRun&,const ProductTags&,unsigned grantMask) const;
    PowerStats queryPower(House h, const Id& power) const;
    CombatMods combat(House attacker, House defender, const CombatContext& context) const;
    CombatMods combatTraits(House attacker, House defender, const Id& attackerModel, const Id& defenderModel,
                            const std::vector<Id>& attackerTraits, const std::vector<Id>& defenderTraits) const;
    DeathMods death(House killer, House victim, const DeathContext& context) const;
    bool unlocks(House h, const Id& model) const;
    int buildLimitBonus(House h, const Id& model, const std::vector<Id>& traits = {}) const;
    WeaponStats weapon(House h, const Id& model, const std::vector<Id>& traits = {}) const;
    std::vector<Id> infiltrationPreviews(House h, const Facts* facts) const;
    std::vector<Id> choicesFor(House h, const Id& card, const Facts* facts=nullptr) const;
    std::vector<CrossChoice> crossChoicesFor(House h, const Id& card, const std::vector<Facts>* world=nullptr) const;
    unsigned campaignRound() const; // 1-based; 0 after the last commitment
    unsigned campaignReadyMask() const {return campaign_.ready;}
    bool campaignCanReroll(const Facts&) const;
    std::string save() const;
    bool restore(const std::string& bytes);
private:
    std::shared_ptr<const Catalog> rules_;
    Match match_;
    std::vector<HouseState> players_;
    Frame frame_ = -1;
    Key nextToken_ = 1, nextGrant_ = 1, rng_;
    unsigned draw(unsigned bound);
    bool owns(const HouseState&, Effect) const;
    const Grant* grantOf(const HouseState&, Effect) const;
    const Params& paramsOf(const HouseState&, const Grant&) const;
    bool hasProductionAccess(const HouseState&, const Card&, const Facts*) const;
    bool legal(const HouseState&, const Card&, const Facts* = nullptr, const std::vector<Facts>* world = nullptr) const;
    void issue(House, Source);
    Rarity rollSlotRarity(HouseState&, Rarity tier, unsigned slot);
    void issueMultiRoundBuy(House, unsigned tier);
    void acquire(House, const Facts&);
    void fill(HouseState&, bool refresh, const Facts* = nullptr, const std::set<Id>& extraExcluded = {}, const std::vector<Facts>* world = nullptr);
    void repairHand(HouseState&, const Facts* = nullptr, const std::vector<Facts>* world = nullptr);
    Result execute(const Intent&, const std::vector<Facts>&, Report&);
    void grantCard(House, const Id&, const Intent&, const Facts&, Report&);
    void activateTactic(House, const Id&);
    bool validTargets(const HouseState&, const Card&, const Intent&, const Facts&, const std::vector<Facts>* world = nullptr) const;
    bool seatTargetActive(House seat, const std::vector<Facts>* world) const;
    std::vector<CrossChoice> crossTargets(House viewer, Effect effect, const std::vector<Facts>* world) const;
    bool canRemove(const HouseState&, const Grant&) const;
    bool revocable(Effect) const;
    bool superseded(const HouseState&, const Card&) const;
    using Exchanges = std::vector<std::vector<Id>>;
    Exchanges exchanges(const HouseState&, Effect, const Grant&, const Facts*) const;
    std::vector<Id> targetsFor(const HouseState&, Effect, const Facts*) const;
    bool modeAllowed(Effect e) const;
    bool poolAllows(const HouseState&, const Card&) const;
    bool poolGranted(const HouseState&, const Card&) const;
    bool freeChoiceAllowed(const HouseState&, const Card&, const Facts* = nullptr) const;
    std::vector<Id> commonGrantPool(const HouseState&, const Facts*, const Id& exclude = {}) const;
    void tick(House, const Facts&, Report&);
    bool validState() const;

    struct CampaignProgress {
        unsigned ready = 0, skip = 0; // 已观察节点、显式跳过或空池
        unsigned picked = 0, declined = 0, rerolled = 0;
    } campaign_;
    void advanceCampaign(const Facts&);
    void finishCampaign(unsigned& outcome);
    bool campaignCard(const HouseState&, unsigned round, const Id&, const Facts*) const;
    std::vector<Id> campaignAlternatives(const Facts&) const;
    void campaignDeal(const Facts&, bool reroll);
    void dealSix(const Facts&,bool reroll);
    Result executeCampaign(const Intent&, const Facts&, Report&);
    bool validCampaignState() const;

    // Read-only memoization of pure card queries. Grant lists are immutable per
    // grant id; any push/erase on players_[*].grants and restore bumps
    // grantsVersion_. Cached entries are compared against all inputs the query
    // function reads before being reused, so results stay bit-identical.
    struct WeaponMemo {
        Id model;
        std::vector<Id> traits;
        WeaponStats value;
    };
    struct LimitMemo {
        Id model;
        std::vector<Id> traits;
        int value;
    };
    struct QueryMemo {
        Category category = Category::Other;
        Id model;
        bool hasRun = false;
        Id runModel;
        int runCompleted = 0, runBatch = 0;
        Id streakType;
        int streak = 0;
        bool batchReady = false;
        size_t debtCount = 0;
        Frame frame = 0;
        ProductTags tags;
        Stats value;
    };
    struct GrantCache {
        uint64_t version = 0;
        std::vector<const Card*> cards;
        std::vector<uint8_t> superseded;
        std::array<int, static_cast<size_t>(Effect::Count)> effectFirst{};
        std::vector<WeaponMemo> weapons;
        std::vector<LimitMemo> limits;
        std::vector<QueryMemo> queries;
    };
    struct CombatMemo {
        House attacker = 0, defender = 0;
        Id attackerModel, defenderModel;
        std::vector<Id> attackerTraits, defenderTraits;
        CombatMods value;
    };
    mutable std::vector<GrantCache> grantCache_;
    uint64_t grantsVersion_ = 1;
    mutable std::vector<CombatMemo> combatMemo_;
    mutable uint64_t combatMemoVersion_ = 0;

    GrantCache& cacheFor(House h) const;
    const GrantCache* cachedForState(const HouseState& p) const;
    void resetCaches() const;
    Stats queryUncached(House, Category, const Id&, const ProductionRun*, const ProductTags&,
                        const std::vector<Id>& queryTraits, const GrantCache&, unsigned grantMask=~0u) const;
    WeaponStats weaponUncached(House, const Id&, const std::vector<Id>&, const GrantCache&) const;
    int buildLimitBonusUncached(House, const Id&, const std::vector<Id>&, const GrantCache&) const;
    CombatMods combatTraitsUncached(House, House, const Id&, const Id&,
                                    const std::vector<Id>&, const std::vector<Id>&) const;
};
} // namespace hex
