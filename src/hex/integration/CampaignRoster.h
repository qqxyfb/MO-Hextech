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
// A developer can test one verified map at a time. No wildcard, translated
// display name, difficulty override, or "all" switch is accepted.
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
            if(!lookup(value)) return {};
        }
    }
    return in.bad()?std::string{}:value;
}
inline bool implemented(std::string_view id) {
    for(auto key:{"HX_U_UNI_01","HX_U_UNI_02","HX_U_UNI_06","HX_U_UNI_08",
                  "HX_U_ECO_03","HX_U_ECO_04","HX_U_PRO_02","HX_A_ECO_01",
                  "HX_A_INF_01","HX_A_IFV_01","HX_A_IFV_02","HX_US_INF_01",
                  "HX_US_INF_10","HX_EH_LARIN_01","HX_EP_MAG_01","HX_E_MIND_01",
                  "HX_LC_CATA_01","HX_S_APC_01","HX_S_INF_01","HX_S_KIR_01",
                  "HX_USR_TNK_01","HX_EU_ARM_01","HX_US_ARM_01","HX_A_CHR_02",
                  "HX_EH_COLOSSUS_01","HX_E_INF_01","HX_EP_RAID_01","HX_ES_TYR_01",
                  "HX_ES_BURA_01","HX_S_MINER_01"})
        if(id==key) return true;
    return false;
}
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
    Models focus, excluded, production;
    std::vector<Models> groups;
    unsigned difficulty=0;

    bool admits(const CampaignChoice& item) const {
        return (item.difficultyMask & difficulty) && implemented(item.id);
    }
    bool object(const std::string& model) const {
        return !excluded.count(model) && (focus.count(model) || production.count(model));
    }
    bool affects(std::string_view card,std::string_view model) const {
        for(const auto& choice:row->cards)
            if(card==choice.id && admits(choice)) return contains(choice.models,model);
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
                else if(model.rfind("__TRIGGER_",0)==0) seen|=world.triggered.count(model.substr(10))!=0;
                else seen|=world.deployed.count(model)!=0;
            }
            if(!seen) return false;
        }
        return true;
    }
    bool prepare(const CampaignProfile& profile, unsigned level, Policy& policy) {
        *this=Trial{};
        if(level>2 || !(profile.difficultyMask&(1u<<level)) ||
           profile.side<0 || profile.side>3 || profile.houseIndex<0 || profile.bytes<1 ||
           profile.bytes>16*1024*1024 || profile.cards.size()>3) return false;
        row=&profile;
        difficulty=1u<<level;
        focus=words(row->focus); excluded=words(row->excluded); production=words(row->orders);
        std::istringstream gates(row->entryGroups);
        for(std::string group;std::getline(gates,group,'|');) {
            auto models=words(group.c_str());
            if(models.empty()) return false;
            for(const auto& model:models) {
                if(excluded.count(model)) return false;
                if(model.rfind("__TRIGGER_",0)==0) {
                    if(!contains(row->signals,model.substr(10))) return false;
                } else if(model!="__ORDER__" && model!="__MINING__") focus.insert(model);
            }
            groups.push_back(std::move(models));
        }
        if(groups.empty()) return false;
        std::string text=std::string(row->map)+"|"+row->house+"|"+row->country+"|"+row->focus+
            "|"+row->excluded+"|"+row->orders+"|"+row->signals+"|"+row->entryGroups+
            "|"+std::to_string(row->lockMask);
        Policy plan;
        plan.rounds.resize(1);
        for(const auto& choice:row->cards) {
            if(!admits(choice)) continue;
            Rule rule;
            rule.id=choice.id;
            rule.round=1;
            std::string_view kind=choice.kind;
            if(kind=="order") rule.condition="Order";
            else if(kind=="income") rule.condition="Mining";
            else if(kind=="crew") rule.condition="Crew";
            else if(kind=="ammunition") rule.condition=rule.id=="HX_U_UNI_01"?"AmmoInfantry":"AmmoArmor";
            else if(kind=="unit" || kind=="infantry" || kind=="vehicle") rule.condition="Combat";
            else continue;
            for(const auto& model:words(choice.models)) {
                if(excluded.count(model)) continue;
                focus.insert(model);
                rule.models.push_back(model);
            }
            if(rule.models.empty()) continue;
            for(const auto& model:words(choice.partners)) {
                if(excluded.count(model)) continue;
                focus.insert(model);
                rule.partners.push_back(model);
            }
            if(kind=="crew" && rule.partners.empty()) continue;
            if(kind=="income") focus.insert("CMON");
            text+="|"+rule.id+"|"+choice.kind+"|"+choice.models+"|"+choice.partners;
            plan.rounds.front().push_back(rule.id);
            plan.cards.push_back(std::move(rule));
        }
        if(plan.cards.empty()) return false;
        plan.fingerprint=crc32(text);
        policy=std::move(plan);
        return true;
    }
};
} // namespace hex::campaign
