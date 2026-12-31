#pragma once
#include <algorithm>
#include <cstdint>
#include <istream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace hex::campaign {
using Models = std::set<std::string>;
inline std::uint32_t crc32(const std::string& data) {
    std::uint32_t crc = ~0u;
    for (unsigned char b : data) {
        crc ^= b;
        for (int i=0; i<8; ++i) crc=(crc>>1)^((crc&1) ? 0xEDB88320u : 0u);
    }
    return ~crc;
}

struct World {
    Models owned, deployed, orders, vsInfantry, vsArmor, triggered;
    bool mining = false;
    bool has(const std::string& id) const { return owned.count(id) || orders.count(id); }
};
struct Rule {
    std::string id, condition;
    unsigned round = 0;
    std::vector<std::string> models, partners;
    bool applies(const World& w) const {
        if (condition=="Mining") return w.mining;
        if (condition=="Crew") {
            if(partners.empty()) return w.has("FV") && (w.has("E1") || w.has("GGI"));
            const auto live=[&](const auto& id){return w.has(id);};
            return std::any_of(models.begin(),models.end(),live) &&
                   std::any_of(partners.begin(),partners.end(),live);
        }
        for (const auto& model : models) {
            if (condition=="Order" && w.orders.count(model)) return true;
            if (condition=="Owned" && w.owned.count(model)) return true;
            if (!w.has(model)) continue;
            if (condition=="Combat" || (condition=="AmmoInfantry" && w.vsInfantry.count(model)) ||
                (condition=="AmmoArmor" && w.vsArmor.count(model))) return true;
        }
        return false;
    }
};
struct Policy {
    std::vector<Rule> cards;
    std::vector<std::vector<std::string>> rounds{3};
    std::uint32_t fingerprint = 0;
    static constexpr const char* map = "AREDDAWN.MAP";
    static constexpr const char* house = "UnitedStates House";
    static constexpr int bytes = 427052;
    static constexpr std::uint32_t checksum = 0x71EC8835u;
    static bool unit(std::string_view id) {
        for (auto model : {"E1","GGI","ADOG","ENGINEER","AMEDIC","ETNK","ETNK2","FV",
                           "AHMV","ABRM","AERO","AERO2","CMIN","CMON"})
            if (model==id) return true;
        return false;
    }
    // These bindings are the audited engine capabilities, not an INI switch that
    // can authorize arbitrary effects or turn an owned unit into a paid order.
    static bool parse(std::istream& in, Policy& result) {
        static const std::map<std::string,std::string> required{
            {"Map",map},{"MapVersion","427052,71EC8835"},{"Controller",house},
            {"Difficulty","0,1,2"},{"Excluded","CAWA2A,CAWA2B,CAWA2C,CAWA2D"},
            {"R1","InputUnlocked,Common,1"},{"R2","BaseAndFactory,Common,1"},
            {"R3","RescueOrCounterattack,Common+Rare,1"}};
        static const std::map<std::string,std::string> supported{
            {"HX_A_INF_01","1,Combat,E1,GGI"},
            {"HX_U_UNI_06","1,Combat,E1,GGI,ADOG,ENGINEER,AMEDIC"},
            {"HX_U_UNI_08","1,Combat,ETNK,ETNK2,FV,AHMV,ABRM,AERO,AERO2,CMIN,CMON"},
            {"HX_U_UNI_01","1,AmmoInfantry,E1,GGI,ETNK,ETNK2,FV,AHMV,ABRM,AERO"},
            {"HX_U_UNI_02","1,AmmoArmor,E1,GGI,ETNK,ETNK2,FV,AHMV,ABRM,AERO"},
            {"HX_A_IFV_01","1,Combat,FV"},{"HX_A_IFV_02","1,Crew,FV,E1,GGI"},
            {"HX_U_ECO_03","2,Order,E1,GGI,ADOG,ENGINEER,AMEDIC"},
            {"HX_U_ECO_04","2,Order,AHMV,ETNK,FV,CMIN"},{"HX_A_IFV_03","2,Order,FV"},
            {"HX_U_PRO_03","2,Order,GAPILE,GAWEAP"},{"HX_U_PRO_02","2,Order,GAPILL,NASAM,GAWALL,GAGUN,GAGATE_C,GAGATE_D"},
            {"HX_U_PRO_01","2,Order,E1,GGI,ADOG,ENGINEER,AMEDIC,AHMV,ETNK,FV,CMIN"},
            {"HX_U_ECO_01","2,Mining,CMIN,CMON,GAREFN"},{"HX_A_ECO_01","2,Mining,CMIN,CMON,GAREFN"},
            {"HX_US_ARM_01","3,Owned,ABRM"}};
        Policy tmp;
        bool active=false, found=false;
        Models seen;
        std::string text;
        for (std::string line; std::getline(in,line); ) {
            line.resize(std::min(line.size(),line.find(';')));
            line.erase(0,line.find_first_not_of(" \t\r"));
            line.erase(line.find_last_not_of(" \t\r")+1);
            if (line.empty()) continue;
            if (line.front()=='[') {
                active=line=="[HX.Campaign.A01]";
                if (active && found) return false;
                found |= active;
                continue;
            }
            if (!active) continue;
            const auto eq=line.find('=');
            if (eq==line.npos) return false;
            const auto key=line.substr(0,eq), value=line.substr(eq+1);
            if (!seen.insert(key).second) return false;
            text+=line+'\n';
            if (auto field=required.find(key);field!=required.end()) {
                if (field->second!=value) return false;
                continue;
            }
            const auto binding=supported.find(key);
            if (binding==supported.end() || binding->second!=value) return false;
            Rule rule;
            rule.id=key; rule.round=unsigned(value[0]-'0');
            std::istringstream parts(value.substr(2));
            std::getline(parts,rule.condition,',');
            for (std::string id;std::getline(parts,id,',');) rule.models.push_back(id);
            for (unsigned i=rule.round-1;i<tmp.rounds.size();++i) tmp.rounds[i].push_back(key);
            tmp.cards.push_back(std::move(rule));
        }
        if (!found || tmp.cards.empty() || in.bad()) return false;
        for (const auto& field:required) if (!seen.count(field.first)) return false;
        tmp.fingerprint=crc32(text);
        result=std::move(tmp);
        return true;
    }
};

// Values outside the native object graph. No game pointers, wall clocks or UI input.
struct Snapshot {
    int engineFrame = 0;
    bool sawLock = false;
    std::string core, health, mining, production;
    std::string encode() const {
        return "HXM2 "+std::to_string(engineFrame)+" "+std::to_string(sawLock)+" "+
            std::to_string(core.size())+" "+std::to_string(health.size())+" "+
            std::to_string(mining.size())+" "+std::to_string(production.size())+"\n"+
            core+health+mining+production;
    }
    bool decode(const std::string& data) {
        // The native stream limit includes all sections and the header. Check
        // sizes before slicing, and publish no section after a failed read.
        if (data.size()>4u*1024*1024) return false;
        const auto end=data.find('\n');
        if (end==data.npos || end>96) return false;
        std::istringstream in(data.substr(0,end));
        Snapshot tmp;
        std::string magic;
        unsigned a=0,b=0,c=0,d=0;
        if (!(in>>magic>>tmp.engineFrame>>tmp.sawLock>>a>>b>>c>>d) || magic!="HXM2" || tmp.engineFrame<0 ||
            !a || a>65536 || !b || !c || !d || std::uint64_t(end)+1+a+b+c+d!=data.size()) return false;
        tmp.core=data.substr(end+1,a);
        tmp.health=data.substr(end+1+a,b);
        tmp.mining=data.substr(end+1+a+b,c);
        tmp.production=data.substr(end+1+a+b+c,d);
        if (tmp.encode()!=data) return false;
        *this=std::move(tmp);
        return true;
    }
};
} // namespace hex::campaign
