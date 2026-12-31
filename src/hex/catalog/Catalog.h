#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <istream>
#include <map>
#include <string>
#include <vector>

namespace hex {
using Id = std::string;
enum class Rarity { Common, Rare, Prismatic };
enum class Effect {
    // 普通 22 张
    OrePrice, Allowance, Loot, StreakTime, ProductionTime, AceProduction, StreakCost,
    InfantryDiscount, AntiInfantryAmmo, Discount, AntiArmorAmmo, InfantryHealth,
    VehicleHealth, AircraftHealth, StructureHealth, LogisticsEngine, DefenseTime,
    Fortify, PowerSaving, SuperweaponResearch, RadarNetwork, Intuition,
    // 稀有 19 张
    GlobalPrice, SupplyCrates, FrontlineSupply, EliteConscription, MedicalProtocol,
    NanoRepair, Blitz, Heavy, Mantis, AirSuperiority, CommandAccel, SuperweaponPrep,
    CaptureMCV, RapidDeploy, Debt, FateReforge, CardRefine, HexSupply, CaptureImmunity,
    // 炫彩 21 张
    Bonds, DoubleVein, TotalMobilization, SteelTorrent, DeathMarch, Immortal,
    AirSupremacy, BatchProduction, WarBehemoth, SuperweaponAccel, T4Trial,
    ReverseEngineering, Master, FateAscension, MirrorProtocol, AllIn, ChosenOne,
    SuperweaponGrant, CyborgUnlock, CrushImmunity, CardCopy,
    // 通用跨玩家选牌与馈赠
    CardStrip, CardStripRare, FateGift,
    Data,
    Count
};

// 通用数值参数：每个 Effect 的字段含义见 docs/11_通用卡片.md 与 Effects.cpp。
struct Params {
    int v1 = 0, v2 = 0, v3 = 0, v4 = 0, v5 = 0, v6 = 0;
};

// 通用目标选择器：按具体型号、类别/标签过滤；空选择器匹配全部。
struct Selector {
    std::vector<Id> models, excludeModels, tags, excludeTags;
    bool empty() const {
        return models.empty() && excludeModels.empty() && tags.empty() && excludeTags.empty();
    }
    bool matches(const Id& model, const std::vector<Id>& traits) const {
        if (!models.empty() &&
            (model.empty() || std::find(models.begin(), models.end(), model) == models.end()))
            return false;
        if (!excludeModels.empty() &&
            std::find(excludeModels.begin(), excludeModels.end(), model) != excludeModels.end())
            return false;
        for (const auto& tag : tags)
            if (std::find(traits.begin(), traits.end(), tag) == traits.end()) return false;
        for (const auto& tag : excludeTags)
            if (std::find(traits.begin(), traits.end(), tag) != traits.end()) return false;
        return true;
    }
};

// 支援技能/超武覆盖参数：乘算 BP 与加算值，默认不改变原值。
struct PowerMod {
    int priceBP = 10000;
    int cooldownBP = 10000;
    int durationBP = 10000;
    int rangeAdd = 0;
    int countAdd = 0;
    int chargesAdd = 0;
};

struct CryoCloud {
    int radius=0, duration=0, speedBP=10000, infantryTakenBP=10000;
    bool active() const { return duration>0; }
};

struct Card {
    Id id;
    std::string name;
    std::string summary;             // 可选卡面描述（Data 共享效果卡使用）
    Rarity rarity{};
    Effect effect{};
    std::string pool = "Universal";
    int weight = 100;
    bool early = false;
    int maxStack = 1;
    Id requiresBuildable;          // 本席位拥有该渗透型号的生产许可
    bool deferred = false;          // 暂不实现：排除发牌/复制/弃换/升格
    Id group, branch, evolves;      // ExcludeGroup 首项、推荐来源、被替换来源
    std::vector<Id> groups;         // ExcludeGroup（可多个）
    std::vector<Id> all, any, exclude;
    Params base;                    // 效果参数（不再有升级版）
    // P0 能力层通用字段
    Selector target, source;        // 目标/来源选择器（查询与战斗/死亡管线共用）
    std::vector<Id> powerIds;       // 支援技能/超武 ID；"*" 表示全部
    PowerMod power;                 // 支援技能/超武覆盖参数
    int damageDealtBP = 10000;      // 造成伤害倍率（基点）
    int damageTakenBP = 10000;      // 受到伤害倍率（基点）
    int deathRefundBP = 0;          // 被摧毁时返还实付造价的基点
    bool suppressDeathEffects = false; // 击杀时阻止目标死亡效果（相位抹除基础）
    bool noCorpse = false;             // 击杀后不留残骸
    // P1 能力层：显式替换 / 生产许可 / 建造上限 / 武器与载员
    std::vector<Id> replaces;       // 显式替换的卡 ID（默认沿用 EvolveFrom）
    std::vector<Id> unlockModels;   // 解锁生产权限的型号列表
    std::vector<Id> unlockCards;    // 持卡后可在普通抽牌中选择的跨阵营卡 ID
    int buildLimitAdd = 0;          // 指定型号建造上限增加
    int reloadBP = 10000;           // 装填时间倍率（基点，越小越快）
    int weaponRangeAdd = 0;         // 射程增加（格）
    int splashAdd = 0;              // 溅射范围增加（格）
    int multiTargetAdd = 0;         // 额外多目标锁定数
    int passengerSlotsAdd = 0;      // 载员槽增加
    int passengerWeaponBP = 10000;  // 载员武器效率倍率（基点）
    bool moveFire = false;          // 允许移动开火
    bool simultaneousFire = false;  // 多武器同时开火
    // P1 通用状态/区域场/光环
    CryoCloud cryo;
    Selector auraTarget, auraSource; // 光环受影响目标 / 光环来源单位
    int auraRadius = 0;              // 光环半径（格，0=无）
    int auraSpeedBP = 10000, auraFirepowerBP = 10000;
    int auraDamageTakenBP = 10000, auraDamageDealtBP = 10000;
    bool auraEnemy = false;          // 光环影响敌方（默认己方/盟友）
    Id onHitStatus;                  // 命中附加状态 kind（slow/firepower/vulnerable/damage/mark）
    int onHitStatusValueBP = 10000;  // 状态倍率（基点）
    int onHitStatusDuration = 0;     // 状态持续（帧）
    Id onHitFieldKind;               // 命中生成区域场 kind
    int onHitFieldRadius = 0;        // 区域场半径（格）
    int onHitFieldDuration = 0;      // 区域场持续（帧）
    int onHitFieldValueBP = 10000;   // 区域场倍率（基点）
    bool onHitFieldFriendly = false; // 区域场影响己方（默认敌方）
    // P1 完工事件
    bool completeVeteran = false;    // 生产完成时设为老兵
    Id completeFieldKind;            // 生产完成时生成区域场 kind
    int completeFieldRadius = 0;
    int completeFieldDuration = 0;
    int completeFieldValueBP = 10000;
    bool completeFieldFriendly = false;
    std::vector<Id> completePassengers; // 生产完成时预装载的步兵型号列表
    // P2 主动技能入口
    Id activeSkill;                  // 主动技能标识（空=无）
    int activeCooldown = 0;          // 冷却帧数
    Id completeUpgrade;              // 建筑完工时自动安装的升级建筑类型 ID
    // P1 通用数值修正（Effect=Data 可复用；按 target 选择器过滤）
    int priceBP = 10000, buildTimeBP = 10000, healthBP = 10000, firepowerBP = 10000;
    int speedBP = 10000, powerDrainBP = 10000, cooldownBP = 10000, superCooldownBP = 10000;
    int incomeBP = 10000, orePriceBP = 10000;
    int speedFlat = 0, visionBonus = 0;
    bool veteranUnits = false, radarFull = false, radarImmune = false;
};

class Catalog {
public:
    static Catalog parse(std::istream& ini);
    const std::map<Id, Card>& all() const { return cards_; }
    const std::vector<Id>& previews() const { return previews_; }
    // Apply after parsing so references stay intact. Bind the snapshot to this profile.
    template<class Predicate> void restrictTo(Predicate enabled) {
        for (auto& item : cards_) {
            auto& card = item.second;
            card.deferred = card.deferred || !enabled(card);
            fingerprint_ = (fingerprint_ ^ unsigned(card.deferred)) * 16777619u;
        }
    }
    const Card& at(const Id& id) const { return cards_.at(id); }
    std::uint32_t fingerprint() const { return fingerprint_; }
    // Per-slot rarity weights for a token's base tier; Rare/Prismatic slot 0 is fixed base tier.
    std::array<unsigned,3> slotRarityWeights(Rarity tier, unsigned slot) const {
        if (tier == Rarity::Rare && slot == 0) return {0u,100u,0u};
        if (tier == Rarity::Prismatic && slot == 0) return {0u,0u,100u};
        return tier == Rarity::Common ? rarityWeights_[0] : tier == Rarity::Rare ? rarityWeights_[1] : rarityWeights_[2];
    }
    // Only HXF20/HXF21 replays use the old catalog setting when drawing cards.
    unsigned legacyPreferencePercent() const { return legacyPreferencePercent_; }
    int paidRerollBase() const { return paidRerollBase_; }
    int paidRerollStep() const { return paidRerollStep_; }
    std::int64_t paidRerollCost(unsigned paidCount) const {
        return std::int64_t(paidRerollBase_) + std::int64_t(paidRerollStep_) * paidCount;
    }
private:
    std::map<Id, Card> cards_;
    std::vector<Id> previews_; // Explicit previews only, never capability failures.
    std::array<std::array<unsigned,3>,3> rarityWeights_{{{75,20,5},{20,70,10},{5,25,70}}};
    static constexpr unsigned DefaultLegacyPreferencePercent = 40;
    unsigned legacyPreferencePercent_ = DefaultLegacyPreferencePercent;
    int paidRerollBase_ = 3000, paidRerollStep_ = 1000;
    std::uint32_t fingerprint_ = 0;
};
} // namespace hex
