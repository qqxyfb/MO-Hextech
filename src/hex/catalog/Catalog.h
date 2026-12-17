#pragma once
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
    SuperweaponGrant, CyborgUnlock, CrushImmunity, CardCopy
};

// 通用数值参数：每个 Effect 的字段含义见 docs/11_通用卡片.md 与 Effects.cpp。
struct Params {
    int v1 = 0, v2 = 0, v3 = 0, v4 = 0;
};

struct Card {
    Id id;
    std::string name;
    Rarity rarity{};
    Effect effect{};
    std::string pool = "Universal";
    int weight = 100;
    bool early = false;
    int maxStack = 1;
    bool deferred = false;          // 暂不实现：排除发牌/复制/弃换/升格
    Id group, branch, evolves;      // ExcludeGroup 首项、推荐来源、被替换来源
    std::vector<Id> groups;         // ExcludeGroup（可多个）
    std::vector<Id> all, any, exclude;
    Params base;                    // 原效果参数
    Params up;                      // 升级后参数
    bool upgradable = false;        // 附录 A 有升级项
};

class Catalog {
public:
    static Catalog parse(std::istream& ini);
    const std::map<Id, Card>& all() const { return cards_; }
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
private:
    std::map<Id, Card> cards_;
    std::uint32_t fingerprint_ = 0;
};
} // namespace hex
