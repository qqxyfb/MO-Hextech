#pragma once
#include <algorithm>
#include <array>
#include <locale>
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
    bool mining = false, consumers = false;
    bool reactors = false, spire = false, recaptured = false;
    bool safeInfantry = false, safeShooter = false;
    bool has(const std::string& id) const { return owned.count(id) || orders.count(id); }
};
struct Rule {
    std::string id, condition;
    unsigned round = 0;
    std::vector<std::string> models, partners;
    bool applies(const World& w) const {
        if (condition=="Mining") return w.mining;
        if (condition=="Power") return w.consumers;
        if (condition=="AnyInfantry") return w.safeInfantry;
        if (condition=="AnyShooter") return w.safeShooter;
        if (condition=="Pair") {
            const auto held=[&](const auto& id){return w.owned.count(id)!=0;};
            return std::any_of(models.begin(),models.end(),held) &&
                   std::any_of(partners.begin(),partners.end(),held);
        }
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
    bool prismatic = false;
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
            {"HX_U_ECO_12","2,Order,E1,GGI,ADOG,ENGINEER,AMEDIC,AHMV,ETNK,FV,CMIN"},
            {"HX_A_INF_03","2,Order,E1,GGI"},{"HX_A_CHR_01","2,Combat,CMIN,CMON"},
            {"HX_U_UNI_09","2,Power"},{"HX_A_BLD_01","2,Order,GAPOWR,GAPILE,GAWEAP,GAAIRC"},
            {"HX_US_ARM_01","3,Owned,ABRM"},{"HX_US_ARM_02","3,Owned,AERO,AERO2"},
            {"HX_U_STR_24","3,Owned,E1,GGI,ADOG,ENGINEER,AMEDIC,AHMV,ETNK,ETNK2,FV,CMIN,CMON,ABRM,AERO,AERO2"}};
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
            if (key=="AllowPrismatic") {
                if(value!="0" && value!="1") return false;
                tmp.prismatic=value=="1";
                continue;
            }
            const auto binding=supported.find(key);
            if (binding==supported.end() || binding->second!=value) return false;
            Rule rule;
            rule.id=key; rule.round=unsigned(value[0]-'0');
            std::istringstream parts(value.substr(2));
            std::getline(parts,rule.condition,',');
            for (std::string id;std::getline(parts,id,',');) rule.models.push_back(id);

            tmp.cards.push_back(std::move(rule));
        }
        if (!found || tmp.cards.empty() || in.bad()) return false;
        for (const auto& field:required) if (!seen.count(field.first)) return false;
        if(!tmp.prismatic) tmp.cards.erase(std::remove_if(tmp.cards.begin(),tmp.cards.end(),
            [](const Rule& rule){return rule.id=="HX_U_STR_24";}),tmp.cards.end());
        if(tmp.cards.empty()) return false;
        for(const auto& rule:tmp.cards) {
            for(unsigned i=rule.round-1;i<tmp.rounds.size();++i) tmp.rounds[i].push_back(rule.id);
        }
        tmp.fingerprint=crc32(text);
        result=std::move(tmp);
        return true;
    }
};

// Values outside the native object graph. No game pointers, wall clocks or UI input.
struct Snapshot {
    int engineFrame = 0;
    bool sawLock = false;
    std::string core, health, mining, production, allies, epsilon, forces;
    std::string tactics, universal;
    unsigned observations = 0; // Per-map story witnesses; interpreted only after matching the profile.
    static constexpr std::size_t limit = 4u * 1024 * 1024;
    static constexpr std::array<std::size_t,9> maxPart{{65536,limit,limit,1024,limit/2,limit/4,limit/4,limit/4,limit/4}};
    std::string encode() const {
        const std::array<const std::string*,9> parts{{&core,&health,&mining,&production,&allies,&epsilon,&forces,&tactics,&universal}};
        const bool six=!tactics.empty() || !universal.empty();
        const size_t count=six?9:7;
        if(engineFrame<0 || core.size()>65536) return {};
        std::string data=std::string(six?"HXM4 ":"HXM3 ")+std::to_string(engineFrame)+" "+std::to_string(sawLock)+" "+std::to_string(observations);
        std::size_t size=0;
        for(std::size_t i=0;i<count;++i) {
            const auto* part=parts[i];
            if(part->empty() || part->size()>maxPart[i] || part->size()>limit-size) return {};
            size+=part->size();
            data+=" "+std::to_string(part->size());
        }
        if(size>limit-data.size()-1) return {};
        data.reserve(size+data.size()+1);
        data+='\n';
        for(size_t i=0;i<count;++i) data+=*parts[i];
        return data;
    }
    bool decode(const std::string& data) {
        if(data.size()>limit) return false;
        const auto end=data.find('\n');
        if(end==data.npos || end>128) return false;
        std::istringstream in(data.substr(0,end));
        in.imbue(std::locale::classic());
        Snapshot tmp;
        std::string magic;
        if(!(in>>magic>>tmp.engineFrame>>tmp.sawLock>>tmp.observations) ||
            (magic!="HXM3" && magic!="HXM4") || tmp.engineFrame<0) return false;
        std::array<std::size_t,9> lengths{};
        const size_t count=magic=="HXM4"?9:7;
        std::size_t remaining=data.size()-end-1;
        for(std::size_t i=0;i<count;++i) {
            auto& n=lengths[i];
            if(!(in>>n) || !n || n>maxPart[i] || n>remaining) return false;
            remaining-=n;
        }
        if(remaining || lengths[0]>65536) return false;
        const std::array<std::string*,9> parts{{&tmp.core,&tmp.health,&tmp.mining,&tmp.production,
                                                &tmp.allies,&tmp.epsilon,&tmp.forces,&tmp.tactics,&tmp.universal}};
        auto pos=end+1;
        for(std::size_t i=0;i<count;++i) {
            parts[i]->assign(data,pos,lengths[i]);
            pos+=lengths[i];
        }
        if(tmp.encode()!=data) return false;
        *this=std::move(tmp);
        return true;
    }
};
} // namespace hex::campaign
