#pragma once
#include "hex/catalog/Catalog.h"
#include <array>
#include <set>

namespace hex {
enum class TargetMode { None, Exchange, Trial, Mirror, Copy, Reforge, Tutor, StripCommon, StripRare, PlayerGift };
// 单一效果元数据表：集中维护 ai / 可复制 / 可撤销 / 阵营与模式限制 / 目标选择模式。
// 新增卡牌只需在 EffectSpec 中登记一次，避免同时改 Draft/Effects/UI 多处清单。
struct EffectSpec {
    bool defined = false;
    bool ai = false;
    bool copyable = true;
    bool revocable = true;
    bool sideRestricted = false;     // 焚风（side>=3）排除
    bool infantryOnlyBanned = false;
    bool noBasesBanned = false;
    bool exchangeExcluded = false;   // 升格/弃换随机池排除
    bool multiCard = false;          // 允许同 handler 绑定多张卡（数据驱动）
    TargetMode target = TargetMode::None;
};

inline bool hasEffect(const std::set<Effect>& set, Effect e) { return set.count(e) != 0; }

inline EffectSpec makeEffectSpec(Effect e) {
    static const std::set<Effect> aiSet = {
        Effect::InfantryHealth, Effect::VehicleHealth, Effect::AircraftHealth, Effect::StructureHealth,
        Effect::Fortify, Effect::Allowance, Effect::Blitz, Effect::Heavy, Effect::Master,
        Effect::Intuition, Effect::Mantis, Effect::Debt, Effect::Bonds, Effect::HexSupply,
        Effect::ProductionTime, Effect::DefenseTime, Effect::PowerSaving, Effect::CommandAccel,
        Effect::SuperweaponResearch, Effect::SuperweaponPrep, Effect::SuperweaponAccel,
        Effect::AceProduction, Effect::WarBehemoth, Effect::AntiInfantryAmmo, Effect::AntiArmorAmmo,
        Effect::TotalMobilization, Effect::SteelTorrent, Effect::EliteConscription,
        Effect::MedicalProtocol, Effect::NanoRepair, Effect::RapidDeploy, Effect::RadarNetwork,
        Effect::StreakTime, Effect::StreakCost, Effect::BatchProduction, Effect::Immortal,
        Effect::CaptureImmunity, Effect::CyborgUnlock, Effect::CrushImmunity
    };
    static const std::set<Effect> notCopyable = {
        Effect::FateReforge, Effect::CardRefine, Effect::HexSupply, Effect::Master,
        Effect::FateAscension, Effect::MirrorProtocol, Effect::AllIn, Effect::ChosenOne,
        Effect::Intuition, Effect::T4Trial, Effect::ReverseEngineering, Effect::CardCopy,
        Effect::CardStrip, Effect::CardStripRare, Effect::FateGift
    };
    static const std::set<Effect> nonRevocable = {
        Effect::Intuition, Effect::RadarNetwork, Effect::Debt, Effect::Bonds, Effect::CaptureMCV,
        Effect::T4Trial, Effect::ReverseEngineering, Effect::FateReforge, Effect::CardRefine,
        Effect::HexSupply, Effect::ChosenOne, Effect::Master, Effect::FateAscension,
        Effect::MirrorProtocol, Effect::AllIn,
        Effect::CardStrip, Effect::CardStripRare, Effect::FateGift
    };
    static const std::set<Effect> sideRestricted = {
        Effect::AircraftHealth, Effect::AirSuperiority, Effect::AirSupremacy
    };
    static const std::set<Effect> infantryBanned = {
        Effect::AntiArmorAmmo, Effect::VehicleHealth, Effect::Discount, Effect::Blitz, Effect::Heavy,
        Effect::Mantis, Effect::Immortal, Effect::AirSuperiority, Effect::AirSupremacy,
        Effect::SteelTorrent, Effect::DeathMarch, Effect::WarBehemoth, Effect::TotalMobilization,
        Effect::AircraftHealth, Effect::LogisticsEngine, Effect::BatchProduction, Effect::NanoRepair
    };
    static const std::set<Effect> noBasesBanned = {
        Effect::Debt, Effect::Discount, Effect::Bonds, Effect::RapidDeploy, Effect::StreakTime,
        Effect::StreakCost, Effect::BatchProduction, Effect::StructureHealth, Effect::ProductionTime,
        Effect::DefenseTime, Effect::Fortify, Effect::PowerSaving, Effect::SuperweaponResearch,
        Effect::SuperweaponPrep, Effect::SuperweaponAccel, Effect::SupplyCrates,
        Effect::FrontlineSupply, Effect::CaptureMCV
    };
    static const std::set<Effect> exchangeExcluded = {
        Effect::FateReforge, Effect::CardRefine, Effect::HexSupply, Effect::Master,
        Effect::FateAscension, Effect::MirrorProtocol, Effect::AllIn, Effect::ChosenOne,
        Effect::Intuition, Effect::CaptureMCV, Effect::T4Trial, Effect::ReverseEngineering,
        Effect::CardCopy,
        Effect::CardStrip, Effect::CardStripRare, Effect::FateGift
    };
    EffectSpec s;
    s.defined = true;
    s.ai = hasEffect(aiSet, e);
    s.copyable = !hasEffect(notCopyable, e);
    s.revocable = !hasEffect(nonRevocable, e);
    s.sideRestricted = hasEffect(sideRestricted, e);
    s.infantryOnlyBanned = hasEffect(infantryBanned, e);
    s.noBasesBanned = hasEffect(noBasesBanned, e);
    s.exchangeExcluded = hasEffect(exchangeExcluded, e);
    s.multiCard = e == Effect::Data;
    if (e == Effect::Data) s.ai = true;
    switch (e) {
    case Effect::AllIn: case Effect::FateAscension: s.target = TargetMode::Exchange; break;
    case Effect::T4Trial: s.target = TargetMode::Trial; break;
    case Effect::MirrorProtocol: s.target = TargetMode::Mirror; break;
    case Effect::CardCopy: s.target = TargetMode::Copy; break;
    case Effect::FateReforge: s.target = TargetMode::Reforge; break;
    case Effect::CardRefine: s.target = TargetMode::Tutor; break;
    case Effect::CardStrip: s.target = TargetMode::StripCommon; break;
    case Effect::CardStripRare: s.target = TargetMode::StripRare; break;
    case Effect::FateGift: s.target = TargetMode::PlayerGift; break;
    default: break;
    }
    return s;
}

inline const EffectSpec& effectSpec(Effect e) {
    static const auto table = [] {
        std::array<EffectSpec, static_cast<size_t>(Effect::Count)> t{};
        for (size_t i = 0; i < t.size(); ++i) t[i] = makeEffectSpec(static_cast<Effect>(i));
        return t;
    }();
    static const EffectSpec unknown{};
    const auto idx = static_cast<size_t>(e);
    return idx < table.size() ? table[idx] : unknown;
}
} // namespace hex
