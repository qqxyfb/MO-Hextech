#pragma once
#include "hex/core/CardSession.h"
#include <optional>
#include <string_view>

namespace hex::net {
// Only per-house effects without interactive targets or local world events.
inline bool enabled(Effect e) {
    switch(e) {
    // 首批 18 张：按席位结算的持续/经济/选牌卡。
    case Effect::InfantryHealth: case Effect::VehicleHealth:
    case Effect::StructureHealth: case Effect::Fortify:
    case Effect::Discount: case Effect::InfantryDiscount:
    case Effect::Allowance: case Effect::Bonds: case Effect::Loot:
    case Effect::Blitz: case Effect::Heavy: case Effect::LogisticsEngine:
    case Effect::Master: case Effect::Intuition: case Effect::HexSupply:
    case Effect::ChosenOne: case Effect::Debt: case Effect::Mantis:
    // 第二批 22 张：属性/生产/科技/资源按席位结算，所有客户端对全部席位执行同一规则。
    case Effect::ProductionTime: case Effect::DefenseTime: case Effect::PowerSaving:
    case Effect::CommandAccel: case Effect::SuperweaponResearch: case Effect::SuperweaponPrep:
    case Effect::SuperweaponAccel: case Effect::AceProduction: case Effect::WarBehemoth:
    case Effect::AntiInfantryAmmo: case Effect::AntiArmorAmmo: case Effect::TotalMobilization:
    case Effect::SteelTorrent: case Effect::EliteConscription: case Effect::MedicalProtocol:
    case Effect::NanoRepair: case Effect::RapidDeploy: case Effect::RadarNetwork:
    case Effect::StreakTime: case Effect::StreakCost: case Effect::BatchProduction:
    case Effect::Immortal:
        return true;
    default: return false;
    }
}

// Place has four 32-bit fields. House comes only from the engine envelope.
constexpr Key tag=0x48580000u;
constexpr Key hello=tag | 0x100u;
constexpr Key protocol=1;
struct Packet { Key code, sequence, token, version; };
inline bool owns(Key code) { return (code & 0xffff0000u)==tag; }
inline Key signature(const Match& m,Key catalog,std::string_view seats) {
    Key hash=2166136261u;
    for(Key v:{protocol,m.seed,m.houses,m.aiMask,Key(m.infantryOnly),catalog})
        hash=(hash^v)*16777619u;
    for(unsigned char c:seats) hash=(hash^c)*16777619u;
    return hash;
}
inline bool valid(Operation op,unsigned arg) {
    switch(op) {
    case Operation::Open: case Operation::Reroll: case Operation::Return: return arg==0;
    case Operation::Buy: return arg>=1 && arg<=3;
    case Operation::Pick: return arg<4;
    default: return false;
    }
}
inline std::optional<Packet> encode(const Intent& cmd) {
    if(!cmd.sequence || !valid(cmd.op,cmd.argument) || !cmd.targets.empty() ||
       cmd.targetX!=-1 || cmd.targetY!=-1) return {};
    return Packet{tag|(Key(cmd.op)<<4)|cmd.argument,cmd.sequence,cmd.token,cmd.version};
}
struct Sync {
    Key expected=0, humans=0, received=0;
    bool mismatch=false;
    std::vector<Intent> inbox;
    bool ready() const { return humans && !mismatch && received==humans; }
    Packet greeting() const { return {hello,protocol,expected,humans}; }
    bool accept(House seat,Packet p,const HouseState& state) {
        if(seat>=8 || !(humans&(1u<<seat)) || mismatch || !owns(p.code)) return false;
        if(p.code==hello) {
            if(ready()) return false;
            if(p.sequence!=protocol || p.token!=expected || p.version!=humans) {
                mismatch=true;
                return false;
            }
            received|=1u<<seat;
            return true;
        }
        if(!ready() || (p.code&0xff00u) || !p.sequence || p.sequence!=state.lastSequence+1) return false;
        const auto op=Operation((p.code>>4)&15);
        const unsigned arg=p.code&15;
        if(!valid(op,arg)) return false;
        for(const auto& c:inbox) if(c.house==seat) return false;
        // Preserve original offer identity. CardSession rejects stale selections
        // and validates current funds, tech and cooldown at execution time.
        inbox.push_back({seat,p.sequence,op,p.token,p.version,arg});
        return true;
    }
};
} // namespace hex::net
