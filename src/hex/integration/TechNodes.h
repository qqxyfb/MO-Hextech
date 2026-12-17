#pragma once
#include <array>
#include <map>
#include <string>

namespace hex::runtime {
// 卡片解锁与购买共用的科技节点（N1=T2 / N2=T3 / N3=T3.5）。
// T2 按主阵营统一：盟军空军指挥部、苏军雷达、厄普西隆雷达旋塔、焚风穿云尖塔。
inline std::array<std::string, 3> nodeTypesFor(const char* countryId) {
    static const std::map<std::string, std::array<std::string, 3>> table = {
        {"UnitedStates", {"GAAIRC", "GATECH", "GAOREP"}},
        {"Europeans", {"GAAIRC", "GATECH", "GAOREP"}},
        {"Pacific", {"GAAIRC", "GATECH", "GAOREP"}},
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
