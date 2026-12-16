#pragma once
#include "hex/core/CardSession.h"
#include <algorithm>

namespace hex::runtime {
// SpySatActive belongs to the engine. An unpowered or absent satellite must
// never cause repeated satellite acquisition and loss notifications.
struct RadarWatch {
    Frame first=-1,next=0;
    bool firstReveal(Frame now) {
        if(first>=0) return false;
        first=now; next=now+1; return true;
    }
    bool probeDue(Frame now) {
        if(first<0 || now<next) return false;
        next=now+TicksPerSecond;
        return true;
    }
};
// Round cumulative time instead of truncating the discount on every step.
// The engine still handles spending, suspension, low power and completion.
inline int stageDuration(int rate,int stage,int bp) {
    if(rate<=1 || stage<0 || stage>=54 || bp<=0 || bp>=10000) return rate;
    auto elapsed=[&](int steps){return (std::int64_t(rate)*steps*bp+5000)/10000;};
    return std::max(1,int(elapsed(stage+1)-elapsed(stage)));
}
// At the end-of-frame callback the first tick has already elapsed.
// A one-tick step must be allowed to finish on the next engine update.
inline bool freshStage(int rate,int stored,int left,int duration) {
    return rate>1 && stored==rate && left>=rate-1 && left<=rate && duration>0 && duration<rate;
}
// A missing binding is a closed gate. Card text and illustration metadata
// belong to the presenter; the renderer never dispatches an effect.
struct Binding {
    Effect effect;
    const char* icon;
    const char* description;
};
inline constexpr Binding bindings[] = {
    {Effect::Allowance,"资","每 10 秒获得 $%1。"},
    {Effect::Discount,"产","载具造价降低 %1%。生产时间不变。"},
    {Effect::InfantryDiscount,"训","步兵造价降低 %1%。训练时间不变。"},
    {Effect::InfantryHealth,"兵","步兵最大生命增加 %1%。"},
    {Effect::VehicleHealth,"甲","载具最大生命增加 %1%。"},
    {Effect::AircraftHealth,"翼","战机最大生命增加 %1%。"},
    {Effect::ProductionTime,"建","兵营、战争工厂、机场与船坞建造时间缩短 %1%。"},
    {Effect::EliteConscription,"锐","步兵训练时间缩短 %1%，可晋升步兵出厂至少为老兵。"},
    {Effect::DefenseTime,"速","防御建筑、围墙和闸门建造时间缩短 %1%。"},
    {Effect::Fortify,"防","防御建筑火力增加 %1%，生命增加 %2%。"},
    {Effect::StructureHealth,"固","建筑最大生命增加 %1%。"},
    {Effect::RadarNetwork,"图","揭示全图，免疫雷达干扰和黑雾箱。"},
    {Effect::Intuition,"抽","获得 %1 次重抽。此后每手多一个选择。"},
    {Effect::Blitz,"闪","载具速度 +%1%，火力 +%2%，生命 %3%。"},
    {Effect::Heavy,"重","载具生命 +%1%，速度 %2%。"},
    {Effect::CaptureMCV,"援","在己方基地附近获得一辆其他阵营的基地车。"},
    {Effect::Bonds,"债","立即获得 $%1。%2 分钟后生产和建造价格翻倍。"},
    {Effect::ChosenOne,"选","另看一手炫彩。可返回原页，最终只选一张。"}
};
inline const Binding* binding(Effect effect) {
    for (const auto& b : bindings) if (b.effect == effect) return &b;
    return nullptr;
}

// HXF2 recordings were made before these factory and aircraft bindings.
inline bool available(Effect e,bool mcv,int side,bool legacy=false) {
    if(!binding(e)) return false;
    switch(e) {
    case Effect::CaptureMCV: return mcv;
    case Effect::AircraftHealth: return !legacy && side>=0 && side<3;
    case Effect::ProductionTime: case Effect::EliteConscription: return !legacy;
    default: return true;
    }
}
inline bool fortification(bool baseDefense,bool wall,bool gate) {
    return baseDefense || wall || gate;
}
inline int orderBP(int bp,bool defense,bool stress) {
    return stress && defense && bp<10000 ? 1000 : bp;
}
inline bool trainVeteran(bool enabled,bool trainable,bool rookie,int progress) {
    return enabled && trainable && rookie && progress>=0 && progress<54;
}
inline std::string describe(const Binding& b, const Params& p) {
    std::string result = b.description;
    int values[] = {p.v1, p.v2, p.v3};
    for (int i=0; i<3; ++i) {
        auto token = "%" + std::to_string(i+1);
        const auto at = result.find(token);
        if (at == std::string::npos) continue;
        const int divisor = b.effect == Effect::Bonds ? (i == 1 ? 900 : 1) :
            (b.effect == Effect::Allowance || b.effect == Effect::Intuition ? 1 : 100);
        result.replace(at, token.size(), std::to_string(values[i]/divisor));
    }
    return result;
}

inline constexpr const char* baseVehicles[]{"AMCV","SMCV","PCV","FMCV"};
inline const char* foreignVehicle(int side, int roll) {
    if (side<0 || side>=4 || roll<0 || roll>=3) return nullptr;
    return baseVehicles[roll >= side ? roll+1 : roll];
}

// The single-player adapter admits at most one fallible spawn per frame.
// Refuse unbound operations before touching a wallet or an engine object.
inline bool supportedBatch(const Report& report, size_t seats) {
    if (report.cashDelta.size()!=seats || report.events.size()>1 || !report.repairs.empty()) return false;
    for (const auto& r:report.recon)
        if (r.house>=seats || r.sector < -1 || r.sector>7 || r.frames<=0) return false;
    for (const auto& e:report.events)
        if (e.kind!="MCV" || e.house>=seats || e.count!=1 || e.value<0 || e.value>2) return false;
    return true;
}
} // namespace hex::runtime
