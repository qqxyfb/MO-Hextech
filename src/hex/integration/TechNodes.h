#pragma once
#include <array>
#include <map>
#include <string>

namespace hex::runtime {
// 卡片解锁与购买共用的科技节点（N1=T2 / N2=T3 / N3=T3.5）。
// T2 按主阵营统一：盟军任意 T2 科技建筑、苏军雷达、厄普西隆雷达旋塔、焚风穿云尖塔。
// ALLT2 由 FactsTracker 展开为 GAMERC / GASCEA / GASCPF 任一有效实例。
inline std::array<std::string, 3> nodeTypesFor(const char* countryId) {
    static const std::map<std::string, std::array<std::string, 3>> table = {
        {"UnitedStates", {"ALLT2", "GATECH", "GAOREP"}},
        {"Europeans", {"ALLT2", "GATECH", "GAOREP"}},
        {"Pacific", {"ALLT2", "GATECH", "GAOREP"}},
        {"USSR", {"NARADR", "NATECHR", "NAINDP"}},
        {"Latin", {"NARADR", "NATECHC", "NAINDP"}},
        {"Chinese", {"NARADR", "NATEK", "NAINDP"}},
        {"PsiCorps", {"YAPSIS", "YAPVLT", "NACLON"}},
        {"ScorpionCell", {"YAPSIS", "YACVLT", "NACLON"}},
        {"Headquaters", {"YAPSIS", "YAGVLT", "NACLON"}},
        {"Guild1", {"FACLDP", "FACYBR_B", "FAREPR"}},
        {"Guild2", {"FACLDP", "FACLDP_B", "FAREPR"}},
        {"Guild3", {"FACLDP", "FANANO_B", "FAREPR"}},
    };
    if (!countryId) return {};
    const auto it = table.find(countryId);
    return it == table.end() ? std::array<std::string, 3>{} : it->second;
}
} // namespace hex::runtime
