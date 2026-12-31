#pragma once
#include "hex/core/CardSession.h"
#include "hex/integration/CampaignRoster.h"

namespace hex::campaign {
// Only the following audited continuations can extend a map's named roots.
// Keep the target check of the original rule at admission AND application.
inline const char* lineage(std::string_view id) {
    if(contains("HX_US_ARM_10 HX_US_ARM_20 HX_US_ARM_21",id)) return "HX_US_ARM_01";
    if(contains("HX_US_ARM_11 HX_US_ARM_22",id)) return "HX_US_ARM_02";
    if(id=="HX_A_IFV_10") return "HX_A_IFV_01";
    if(id=="HX_A_IFV_11") return "HX_A_IFV_02";
    if(id=="HX_A_IFV_20") return "HX_A_IFV_01"; // also admits the gunner path
    return nullptr;
}
inline bool generalCombat(std::string_view id) {
    return contains("HX_U_UNI_01 HX_U_UNI_02 HX_U_UNI_05 HX_U_UNI_06 HX_U_UNI_07 HX_U_UNI_08 "
                    "HX_U_UNI_10 HX_U_UNI_12 HX_U_ARM_11",id);
}
inline bool generalOrder(std::string_view id) {
    return contains("HX_U_ECO_03 HX_U_ECO_04 HX_U_ECO_12 HX_U_PRO_01 HX_U_INF_10 "
                    "HX_U_STR_02 HX_U_STR_03 HX_U_STR_08",id);
}
inline bool sixSupported(std::string_view id) {
    return implemented(id) || lineage(id) || generalCombat(id) || generalOrder(id) ||
        contains("HX_U_PRO_03 HX_U_ECO_01 HX_U_UNI_09 HX_A_INF_03 HX_A_IFV_03 HX_A_BLD_01 HX_U_STR_24",id);
}
inline Rarity tierOf(std::string_view id) {
    if(contains("HX_E_STL_10 HX_USR_AKU_01 HX_F_V1R_15 HX_U_UNI_10 HX_U_UNI_12 HX_U_ARM_11 "
                "HX_U_INF_10 HX_A_IFV_10 HX_A_IFV_11 HX_US_ARM_10 HX_US_ARM_11",id)) return Rarity::Rare;
    if(contains("HX_U_STR_02 HX_U_STR_03 HX_U_STR_08 HX_U_STR_24 HX_A_IFV_20 "
                "HX_US_ARM_20 HX_US_ARM_21 HX_US_ARM_22",id)) return Rarity::Prismatic;
    return Rarity::Common;
}
// Six entitlements; the number of candidates in the pool is independent
// of the three slots visible on any one hand. Never mutate the source rows.
inline std::vector<std::vector<Id>> sixRounds(const Trial& trial,const Policy& policy) {
    std::vector<std::vector<Id>> rounds(6);
    const bool pilot=!trial.row;
    auto add=[&](const Id& id,unsigned first=1) {
        if(id=="HX_U_UNI_07" && trial.row && trial.row->side==3) return;
        for(unsigned round=first;round<=6;++round) {
            auto& pool=rounds[round-1];
            if(tierOf(id)==campaignTier(round) && std::find(pool.begin(),pool.end(),id)==pool.end())
                pool.push_back(id);
        }
    };
    for(const auto& rule:policy.cards) {
        // The second group starts after the original A01 rescue gate.
        // Pre-existing early units can be upgraded before or after handover.
        const unsigned first=pilot && rule.round>1 ? (rule.round==2?3u:4u) : 1u;
        add(rule.id,first);
        for(auto id:{"HX_A_IFV_10","HX_A_IFV_11","HX_A_IFV_20","HX_US_ARM_10","HX_US_ARM_11",
                     "HX_US_ARM_20","HX_US_ARM_21","HX_US_ARM_22"})
            if(rule.id==lineage(id) || (rule.id=="HX_A_IFV_02" && std::string_view(id)=="HX_A_IFV_20"))
                add(id,first);
    }
    for(auto id:{"HX_U_UNI_01","HX_U_UNI_02","HX_U_UNI_05","HX_U_UNI_06","HX_U_UNI_07","HX_U_UNI_08",
                 "HX_U_UNI_10","HX_U_UNI_12"}) add(id);
    if(pilot || !trial.production.empty() || !trial.combatOrders.empty()) {
        for(auto id:{"HX_U_ECO_03","HX_U_ECO_04","HX_U_ECO_12","HX_U_PRO_01","HX_U_INF_10",
                     "HX_U_ARM_11","HX_U_STR_02","HX_U_STR_03","HX_U_STR_08"})
            add(id,pilot && !contains("HX_U_ECO_03 HX_U_INF_10",id)?3:1);
    }
    if(trial.row && trial.focus.count("CMIN") && trial.focus.count("GAREFN")) add("HX_U_ECO_01");
    // Foehn has few paid lines. Its general prismatic applies only to
    // crushable, non-hero combatants. The A01 opt-in remains independent.
    if(trial.row && trial.row->side==3) add("HX_U_STR_24");
    return rounds;
}
} // namespace hex::campaign
