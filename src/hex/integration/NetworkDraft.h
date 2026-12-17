#pragma once
#include "hex/core/CardSession.h"
#include <optional>
#include <string_view>

namespace hex::net {
// 单机与联机共用完整通用池；阵营限制由核心 sideAllows 按席位判定。
inline bool enabled(Effect) { return true; }

// Place has four 32-bit fields. House comes only from the engine envelope.
constexpr Key tag=0x48580000u;
constexpr Key hello=tag | 0x100u;
constexpr Key protocol=2;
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
    case Operation::Activate: return arg>=1 && arg<=3;
    default: return false;
    }
}
inline std::vector<Id> orderedCards(const Catalog& catalog) {
    std::vector<Id> ids;
    ids.reserve(catalog.all().size());
    for(const auto& entry:catalog.all()) ids.push_back(entry.first);
    return ids;
}
inline std::optional<Packet> encode(const Intent& cmd,const Catalog* catalog=nullptr) {
    if(!cmd.sequence || !valid(cmd.op,cmd.argument)) return {};
    if(cmd.op==Operation::Activate) {
        if(!cmd.targets.empty() || (cmd.targetX==-1)!=(cmd.targetY==-1) ||
           cmd.targetX < -1 || cmd.targetX > 511 || cmd.targetY < -1 || cmd.targetY > 511) return {};
        const Key token=cmd.targetX<0?0:Key(cmd.targetX+1);
        const Key version=cmd.targetX<0?0:Key(cmd.targetY+1);
        return Packet{tag|(Key(cmd.op)<<4)|cmd.argument,cmd.sequence,token,version};
    }
    if(cmd.targetX!=-1 || cmd.targetY!=-1) return {};
    if(cmd.targets.size()>2 || (!cmd.targets.empty() && cmd.op!=Operation::Pick)) return {};
    Key token=cmd.token, version=cmd.version;
    if(!cmd.targets.empty()) {
        if(!catalog || cmd.token>0xffffu || cmd.version>0xffffffu) return {};
        const auto ids=orderedCards(*catalog);
        const auto index=[&](const Id& id)->unsigned {
            for(size_t i=0;i<ids.size();++i) if(ids[i]==id) return unsigned(i)+1;
            return 0;
        };
        const unsigned first=index(cmd.targets[0]);
        if(!first || first>63) return {};
        token|=Key(first)<<16;
        if(cmd.targets.size()==2) {
            const unsigned second=index(cmd.targets[1]);
            if(!second || second>63) return {};
            version|=Key(second)<<24;
        }
    }
    return Packet{tag|(Key(cmd.op)<<4)|cmd.argument|(Key(cmd.targets.size())<<8),
                  cmd.sequence,token,version};
}
struct Sync {
    Key expected=0, humans=0, received=0;
    bool mismatch=false;
    std::vector<Intent> inbox;
    bool ready() const { return humans && !mismatch && received==humans; }
    Packet greeting() const { return {hello,protocol,expected,humans}; }
    bool accept(House seat,Packet p,const HouseState& state,const Catalog* catalog=nullptr) {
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
        if(!ready() || (p.code&0xfc00u) || !p.sequence || p.sequence!=state.lastSequence+1) return false;
        const auto op=Operation((p.code>>4)&15);
        const unsigned arg=p.code&15;
        if(!valid(op,arg)) return false;
        const unsigned count=(p.code>>8)&3;
        if(count>2 || (count && (!catalog || op!=Operation::Pick))) return false;
        if(op==Operation::Activate) {
            if(count || (p.token==0)!=(p.version==0) || p.token>512 || p.version>512) return false;
            for(const auto& c:inbox) if(c.house==seat) return false;
            inbox.push_back({seat,p.sequence,op,0,0,arg,{},
                             p.token?int(p.token)-1:-1,p.token?int(p.version)-1:-1});
            return true;
        }
        if(count==1 && ((p.token>>22) || (p.version>>24))) return false;
        if(count==2 && ((p.token>>22) || (p.version>>30))) return false;
        std::vector<Id> targets;
        if(count) {
            const auto ids=orderedCards(*catalog);
            const unsigned first=(p.token>>16)&0x3f;
            if(!first || first>ids.size()) return false;
            targets.push_back(ids[first-1]);
            if(count==2) {
                const unsigned second=(p.version>>24)&0x3f;
                if(!second || second>ids.size()) return false;
                targets.push_back(ids[second-1]);
            }
        }
        for(const auto& c:inbox) if(c.house==seat) return false;
        // Preserve original offer identity. CardSession rejects stale selections
        // and validates current funds, tech and cooldown at execution time.
        inbox.push_back({seat,p.sequence,op,count?p.token&0xffffu:p.token,
                         count?p.version&0xffffffu:p.version,arg,targets});
        return true;
    }
};
} // namespace hex::net
