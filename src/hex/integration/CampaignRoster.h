#pragma once
#include "hex/integration/CampaignRules.h"

namespace hex::campaign {
// Generated rows contain evidence, never a blanket enable bit. A candidate can
// be inactive on one difficulty, or on every difficulty, without losing its ID.
struct CampaignChoice {
    const char *id, *kind, *models, *partners;
    unsigned difficultyMask;
};
struct CampaignProfile {
    const char* map;
    int bytes;
    unsigned crc;
    const char* house;
    int houseIndex;
    const char* country;
    int side;
    const char *focus, *excluded, *orders, *signals;
    unsigned difficultyMask;
    const char* entryGroups;
    unsigned lockMask;
    std::vector<CampaignChoice> cards;
    // Combat eligibility is separate from paid-card and story order gates.
    const char* combatOrders="";
};
inline const auto& profiles() {
    static const CampaignProfile table[] = {
#include "CampaignProfiles.inc"
    };
    static_assert(sizeof(table)/sizeof(table[0])==77, "main campaign roster is incomplete");
    return table;
}

inline std::string normalized(std::string value) {
    for(char& c:value) if(c>='a' && c<='z') c=char(c-'a'+'A');
    return value;
}
inline bool contains(std::string_view words, std::string_view word) {
    if(word.empty() || word.find(' ')!=word.npos) return false;
    while(!words.empty()) {
        auto pos=words.find(' ');
        if(words.substr(0,pos)==word) return true;
        if(pos==words.npos) break;
        words.remove_prefix(pos+1);
    }
    return false;
}
inline Models words(const char* input) {
    Models result;
    std::istringstream in(input);
    for(std::string token;in>>token;) result.insert(token);
    return result;
}
inline const CampaignProfile* lookup(std::string_view map) {
    for(const auto& row:profiles()) if(map==row.map) return &row;
    return nullptr;
}
// "All" selects the compiled table only. A01 is owned by its separate
// policy. Unknown names, wildcards, paths and malformed settings fail closed.
inline std::string trialMap(std::istream& in) {
    bool active=false, found=false;
    std::string value;
    for(std::string line;std::getline(in,line);) {
        line.resize(std::min(line.size(),line.find(';')));
        line.erase(0,line.find_first_not_of(" \t\r"));
        line.erase(line.find_last_not_of(" \t\r")+1);
        if(line.empty()) continue;
        if(line.front()=='[') {
            active=line=="[HX.Campaign]";
            if(active && found) return {};
            found|=active;
        } else if(active) {
            if(line.compare(0,9,"TrialMap=")!=0 || !value.empty()) return {};
            value=normalized(line.substr(9));
            if(value!="ALL" && !lookup(value)) return {};
        }
    }
    return in.bad()?std::string{}:value;
}
inline bool allowsMap(std::istream& in,std::string_view key) {
    if(!lookup(key)) return false;
    const auto selected=trialMap(in);
    return selected=="ALL" || selected==key;
}

// A mission may narrow the target list or difficulty mask, never reinterpret
// a paid order as an owned unit or replace a required partner with a generic.
inline std::string_view checkedKind(std::string_view id) {
    if(contains("HX_U_UNI_01 HX_U_UNI_02",id)) return "ammunition";
    if(contains("HX_A_IFV_02 HX_F_V1C_07",id)) return "crew";
    if(id=="HX_A_ECO_01") return "income";
    if(id=="HX_U_UNI_06") return "infantry";
    if(id=="HX_A_CHR_01") return "miner";
    if(contains("HX_U_ECO_03 HX_U_ECO_04 HX_U_PRO_02",id)) return "order";
    if(id=="HX_USR_VOLK_01") return "pair";
    if(contains(
        "HX_A_AIR_01 HX_A_CHR_02 HX_A_IFV_01 HX_A_INF_01 HX_A_INF_11 HX_EH_COLOSSUS_01 "
        "HX_EH_LARIN_01 HX_EH_MIRAGE_01 HX_EP_MAG_01 HX_EP_RAID_01 HX_EP_TNK_01 HX_ES_BURA_01 "
        "HX_ES_TRIKE_01 HX_ES_TYR_01 HX_EU_ARM_01 HX_E_DEF_01 HX_E_GENE_01 HX_E_INF_01 "
        "HX_E_MIND_01 HX_E_STL_10 HX_E_TOX_01 HX_E_TOX_07 HX_FL_V1C_05 HX_F_V1C_28 HX_F_V1R_15 "
        "HX_LC_CATA_01 HX_PA_ART_02 HX_S_APC_01 HX_S_INF_01 HX_S_KIR_01 HX_S_MAINT_01 "
        "HX_S_MINER_01 HX_USR_AKU_01 HX_USR_TNK_01 HX_US_ARM_01 HX_US_ARM_02 HX_US_ARM_03 "
        "HX_US_INF_01 HX_US_INF_10",id)) return "unit";
    if(id=="HX_U_UNI_08") return "vehicle";
    return {};
}
inline bool implemented(std::string_view id) { return !checkedKind(id).empty(); }
inline const char* subfaction(std::string_view country) {
    if(country=="UnitedStates") return "USA";
    if(country=="Europeans") return "EU";
    for(auto id:{"Pacific","USSR","Latin","Chinese","PsiCorps","ScorpionCell",
                 "Headquaters","Guild1","Guild2","Guild3"})
        if(country==id) return id;
    return ""; // Script-defined player countries never inherit a subfaction.
}
struct Trial {
    const CampaignProfile* row=nullptr;
    Models focus, excluded, production, combatOrders;
    std::vector<Models> groups;
    unsigned difficulty=0;

    bool admits(const CampaignChoice& item) const {
        if(!row || !(item.difficultyMask & difficulty)) return false;
        const std::string_view id=item.id, kind=item.kind;
        if(std::string_view(row->map)=="EREALITY.MAP")
            return (id=="HX_U_UNI_06" && kind=="anyInfantry") ||
                   (id=="HX_U_UNI_01" && kind=="anyShooter");
        return !kind.empty() && checkedKind(id)==kind;
    }
    bool object(const std::string& model) const {
        return !excluded.count(model) && (focus.count(model) || production.count(model));
    }
    bool affects(std::string_view card,std::string_view model) const {
        if(!row || contains(row->excluded,model)) return false;
        for(const auto& choice:row->cards) {
            // build() validated the kind of every active slot. Avoid scanning
            // the capability list on each per-object frame or damage hook.
            if(card!=choice.id || !(choice.difficultyMask & difficulty)) continue;
            if(contains(choice.models,model)) return true;
            if(card=="HX_F_V1C_07") return contains(choice.partners,model);
            // Transformed units may benefit only after the native adapter
            // verifies their origin. They cannot satisfy an entry requirement.
            if(card=="HX_E_GENE_01" && model=="SAVG") return contains(choice.models,"BRUTE");
            if(card=="HX_F_V1R_15" && model=="DEVI") return contains(choice.models,"HUNTR");
            if(card=="HX_F_V1C_28")
                return (model=="KINGS" && contains(choice.models,"KNIGHT")) ||
                       (model=="RAIL" && contains(choice.models,"COVE"));
        }
        return false;
    }
    bool arrived(const World& world) const {
        if(groups.empty()) return false;
        for(const auto& group:groups) {
            bool seen=false;
            for(const auto& model:group) {
                if(model=="__ORDER__") {
                    for(const auto& order:production) if(world.orders.count(order)) seen=true;
                } else if(model=="__MINING__") seen|=world.mining;
                else if(model=="__REACTORS__") seen|=world.reactors;
                else if(model=="__SPIRE__") seen|=world.spire;
                else if(model=="__LOCAL_7__") seen|=world.recaptured;
                else if(model.rfind("__TRIGGER_",0)==0) seen|=world.triggered.count(model.substr(10))!=0;
                else seen|=world.deployed.count(model)!=0;
            }
            if(!seen) return false;
        }
        return true;
    }
    bool prepare(const CampaignProfile& profile, unsigned level, Policy& policy) {
        *this=Trial{};
        policy=Policy{};
        Trial pending;
        if(!pending.build(profile,level,policy)) return false;
        *this=std::move(pending);
        return true;
    }
private:
    bool build(const CampaignProfile& profile, unsigned level, Policy& policy) {
        if(level>2 || !(profile.difficultyMask&(1u<<level)) ||
           profile.side<0 || profile.side>3 || profile.houseIndex<0 || profile.bytes<1 ||
           profile.bytes>16*1024*1024 || profile.cards.empty() || profile.cards.size()>3 ||
           !profile.crc || (profile.lockMask|profile.difficultyMask)>7) return false;
        row=&profile;
        difficulty=1u<<level;
        focus=words(row->focus); excluded=words(row->excluded); production=words(row->orders);
        combatOrders=words(row->combatOrders);
        for(const auto& name:excluded)
            if(focus.count(name) || production.count(name) || combatOrders.count(name)) return false;
        std::istringstream gates(row->entryGroups);
        for(std::string group;std::getline(gates,group,'|');) {
            auto models=words(group.c_str());
            if(models.empty()) return false;
            for(const auto& model:models) {
                if(excluded.count(model)) return false;
                if(model.rfind("__TRIGGER_",0)==0) {
                    if(!contains(row->signals,model.substr(10))) return false;
                } else if(model=="__ORDER__") {
                    if(production.empty()) return false;
                } else if(model=="__LOCAL_7__") {
                    if(std::string_view(row->map)!="EBREED.MAP") return false;
                } else if(model=="__REACTORS__") {
                    if(std::string_view(row->map)!="EDILEMMA.MAP") return false;
                } else if(model=="__SPIRE__") {
                    if(std::string_view(row->map)!="AHYST.MAP") return false;
                } else if(model=="__MINING__") {
                    if(!focus.count("CMIN") || !focus.count("GAREFN")) return false;
                } else if(!focus.count(model)) return false;
                if(model.rfind("__",0)==0 && models.size()!=1) return false;
            }
            groups.push_back(std::move(models));
        }
        if(groups.empty()) return false;
        std::string text=std::string(row->map)+"|"+row->house+"|"+row->country+"|"+row->focus+
            "|"+row->excluded+"|"+row->orders+"|"+row->signals+"|"+row->entryGroups+
            "|"+std::to_string(row->lockMask)+"|"+std::to_string(row->side)+"|"+
            std::to_string(row->houseIndex)+"|"+std::to_string(row->crc)+"|"+
            std::to_string(row->bytes)+"|"+std::to_string(difficulty);
        Policy plan;
        plan.rounds.resize(1);
        Models ids;
        for(const auto& choice:row->cards) {
            if(!ids.insert(choice.id).second || (choice.difficultyMask & ~profile.difficultyMask)) return false;
            if(!(choice.difficultyMask & difficulty)) continue;
            if(!admits(choice)) return false;
            Rule rule;
            rule.id=choice.id;
            rule.round=1;
            std::string_view kind=choice.kind;
            if(kind=="order") rule.condition="Order";
            else if(kind=="income") rule.condition="Mining";
            else if(kind=="crew") rule.condition="Crew";
            else if(kind=="pair") rule.condition="Pair";
            else if(kind=="anyInfantry") rule.condition="AnyInfantry";
            else if(kind=="anyShooter") rule.condition="AnyShooter";
            else if(kind=="ammunition") rule.condition=rule.id=="HX_U_UNI_01"?"AmmoInfantry":"AmmoArmor";
            else if(kind=="unit" || kind=="infantry" || kind=="vehicle" || kind=="miner")
                rule.condition="Combat";
            else return false;
            for(const auto& model:words(choice.models)) {
                if(excluded.count(model) || (kind=="order" && !production.count(model))) return false;
                focus.insert(model);
                rule.models.push_back(model);
            }
            if(rule.models.empty() && kind!="anyInfantry" && kind!="anyShooter") return false;
            for(const auto& model:words(choice.partners)) {
                if(excluded.count(model)) return false;
                focus.insert(model);
                rule.partners.push_back(model);
            }
            if((kind=="crew" || kind=="pair" || kind=="income") && rule.partners.empty()) return false;
            if(rule.id=="HX_E_GENE_01" && contains(choice.models,"BRUTE")) focus.insert("SAVG");
            if(rule.id=="HX_F_V1R_15" && contains(choice.models,"HUNTR")) focus.insert("DEVI");
            if(rule.id=="HX_F_V1C_28") {
                if(contains(choice.models,"KNIGHT")) focus.insert("KINGS");
                if(contains(choice.models,"COVE")) focus.insert("RAIL");
            }
            text+="|"+rule.id+"|"+choice.kind+"|"+choice.models+"|"+choice.partners;
            plan.rounds.front().push_back(rule.id);
            plan.cards.push_back(std::move(rule));
        }
        if(plan.cards.empty()) return false;
        for(const auto& model:combatOrders) {
            if(!focus.count(model)) return false;
            const auto relevant=[&](const Rule& rule) {
                const auto listed=[&](const auto& ids){return std::find(ids.begin(),ids.end(),model)!=ids.end();};
                if(rule.condition=="Crew") return listed(rule.models) || listed(rule.partners);
                return (rule.condition=="Combat" || rule.condition=="AmmoArmor" ||
                        rule.condition=="AmmoInfantry") && listed(rule.models);
            };
            if(std::none_of(plan.cards.begin(),plan.cards.end(),relevant)) return false;
        }
        if(!combatOrders.empty()) text+="|combatOrders="+std::string(row->combatOrders);
        plan.fingerprint=crc32(text);
        policy=std::move(plan);
        return true;
    }
};
} // namespace hex::campaign
