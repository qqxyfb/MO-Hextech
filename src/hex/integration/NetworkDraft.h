#pragma once
#include "hex/core/CardSession.h"
#include "hex/integration/TrialModels.h"
#include <optional>
#include <string_view>

namespace hex::net {
// 单机与联机共用完整通用池；阵营限制由核心 sideAllows 按席位判定。
inline bool enabled(Effect) { return true; }

// Place has four 32-bit fields. House comes only from the engine envelope.
constexpr Key tag=0x48580000u;
constexpr Key hello=tag | 0x100u;
// Keep the four Place words and the Pick target bits. Op 9 is test-only.
constexpr Key protocol=11;
constexpr Key simulationRevision=12; // Includes fixed preference weights, paid rerolls, and pause/time-stasis fixes.
static_assert(unsigned(Operation::SetPreference)==10, "wire op for a seat preference");
constexpr int helloIntervalFrames=15; // Retransmit greeting until ready; Sync::accept is idempotent for duplicates.
constexpr int handshakeTimeoutFrames=1800; // Counted on synchronized engine frames, same on every peer.
struct Packet { Key code, sequence, token, version; };
inline bool owns(Key code) { return (code & 0xffff0000u)==tag; }
// The same sequence can be reused locally after an unconfirmed send times
// out. Never acknowledge a different selection on the strength of its ID.
inline bool sameIntent(const Intent& a,const Intent& b) {
    return a.house==b.house && a.sequence==b.sequence && a.op==b.op &&
        a.token==b.token && a.version==b.version && a.argument==b.argument &&
        a.targetX==b.targetX && a.targetY==b.targetY && a.targetHouse==b.targetHouse &&
        a.targets==b.targets;
}
inline Key signature(const Match& m,Key catalog,std::string_view seats,bool allowPause=false,Key revision=simulationRevision) {
    Key hash=2166136261u;
    // Only shared rules participate. Each human chooses independently after greeting.
    for(Key v:{protocol,revision,m.seed,m.houses,m.aiMask,Key(m.infantryOnly),catalog,
               m.extraTimeCards,m.buyRounds,m.initialRerolls,Key(m.testMode),
               Key(m.draftPreferences),Key(m.legacyPreferenceWeights)})
        hash=(hash^v)*16777619u;
    for(unsigned char c:seats) hash=(hash^c)*16777619u;
    // Keep disabled rooms wire-compatible. Only pause-capable peers can agree on this revision.
    if(allowPause) hash=(hash^0x48585001u)*16777619u;
    return hash;
}
inline bool valid(Operation op,unsigned arg) {
    switch(op) {
    case Operation::Test: case Operation::Open: case Operation::Reroll: case Operation::Return: return arg==0;
    case Operation::Lock: return arg<4;
    case Operation::Buy: return arg>=1 && arg<=3;
    case Operation::Pick: return arg<4;
    case Operation::Activate: case Operation::SetPreference: return arg>=1 && arg<=3;
    default: return false;
    }
}
inline std::vector<Id> orderedTargets(const Catalog& catalog) {
    std::vector<Id> ids;
    ids.reserve(catalog.all().size());
    // Keep indices stable across profiles but reserve no usable target for deferred cards.
    for(const auto& entry:catalog.all()) ids.push_back(entry.second.deferred ? Id{} : entry.first);
    // T4 picks carry a unit model. Availability is checked against live Facts at execution.
    for(const auto& model:runtime::infiltration) ids.emplace_back(model.id);
    return ids;
}
inline std::optional<Packet> encode(const Intent& cmd,const Catalog* catalog=nullptr) {
    if(cmd.house>=8 || !cmd.sequence || !valid(cmd.op,cmd.argument)) return {};
    if(cmd.op==Operation::SetPreference && (cmd.token || cmd.version)) return {};
    if(cmd.op==Operation::Activate) {
        if(cmd.targetHouse!=-1 || !cmd.targets.empty() || (cmd.targetX==-1)!=(cmd.targetY==-1) ||
           cmd.targetX < -1 || cmd.targetX > 511 || cmd.targetY < -1 || cmd.targetY > 511) return {};
        const Key token=cmd.targetX<0?0:Key(cmd.targetX+1);
        const Key version=cmd.targetX<0?0:Key(cmd.targetY+1);
        return Packet{tag|(Key(cmd.op)<<4)|cmd.argument,cmd.sequence,token,version};
    }
    if(cmd.targetX!=-1 || cmd.targetY!=-1) return {};
    if(cmd.targets.size()>2 || (!cmd.targets.empty() && cmd.op!=Operation::Pick)) return {};
    Key targetBits=0;
    if(cmd.targetHouse!=-1) {
        if(cmd.op!=Operation::Pick || cmd.targetHouse<0 || cmd.targetHouse>=8) return {};
        targetBits=0x2000u|(Key(cmd.targetHouse)<<10);
    }
    Key token=cmd.token, version=cmd.version;
    if(!cmd.targets.empty()) {
        if(!catalog || cmd.token>0xffffu || cmd.version>0xffffu) return {};
        const auto ids=orderedTargets(*catalog);
        const auto index=[&](const Id& id)->unsigned {
            if(id.empty()) return 0;
            for(size_t i=0;i<ids.size();++i) if(ids[i]==id) return unsigned(i)+1;
            return 0;
        };
        const unsigned first=index(cmd.targets[0]);
        if(!first || first>0xffff) return {};
        token|=Key(first)<<16;
        if(cmd.targets.size()==2) {
            const unsigned second=index(cmd.targets[1]);
            if(!second || second>0xffff) return {};
            version|=Key(second)<<16;
        }
    }
    return Packet{tag|(Key(cmd.op)<<4)|cmd.argument|(Key(cmd.targets.size())<<8)|targetBits,
                  cmd.sequence,token,version};
}
// Local delivery only. A full native event queue must not leave the panel
// disabled forever. Retry until queued, then wait for the synchronized echo.
struct Delivery {
    int since=-1;
    bool sent=false;
    template<class Send> bool update(int frame,const Intent& request,const Catalog* catalog,Send send) {
        if(since<0) since=frame;
        if(std::int64_t(frame)-since>=450) return false;
        if(sent) return true;
        const auto packet=encode(request,catalog);
        if(!packet) return false;
        if(send(*packet)) { sent=true; since=frame; }
        return true;
    }
};

struct Sync {
    Key expected=0, humans=0, received=0;
    bool mismatch=false;
    std::vector<Intent> inbox;
    bool draftPreferences=false;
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
        if(!ready() || (p.code&0xc000u) || !p.sequence || p.sequence!=state.lastSequence+1) return false;
        const unsigned targetFlag=p.code&0x2000u;
        if((p.code&0x1c00u) && !targetFlag) return false;
        const int targetHouse=targetFlag ? int((p.code>>10)&7u) : -1;
        const auto op=Operation((p.code>>4)&15);
        const unsigned arg=p.code&15;
        if(!valid(op,arg) || (targetFlag && op!=Operation::Pick)) return false;
        if(op==Operation::SetPreference && (!draftPreferences || p.token || p.version)) return false;
        if(op==Operation::Open && draftPreferences && !state.preference) return false;
        const unsigned count=(p.code>>8)&3;
        if(count>2 || (count && (!catalog || op!=Operation::Pick))) return false;
        if(op==Operation::Activate) {
            if(count || (p.token==0)!=(p.version==0) || p.token>512 || p.version>512) return false;
            for(const auto& c:inbox) if(c.house==seat) return false;
            inbox.push_back({seat,p.sequence,op,0,0,arg,{},
                             p.token?int(p.token)-1:-1,p.token?int(p.version)-1:-1});
            return true;
        }
        if(count==1 && (p.version>>16)) return false;
        std::vector<Id> targets;
        Key originalToken=p.token, originalVersion=p.version;
        if(count) {
            const auto ids=orderedTargets(*catalog);
            const unsigned first=p.token>>16;
            if(!first || first>ids.size() || ids[first-1].empty()) return false;
            targets.push_back(ids[first-1]);
            originalToken=p.token&0xffffu;
            originalVersion=p.version&0xffffu;
            if(count==2) {
                const unsigned second=p.version>>16;
                if(!second || second>ids.size() || ids[second-1].empty()) return false;
                targets.push_back(ids[second-1]);
            }
        }
        for(const auto& c:inbox) if(c.house==seat) return false;
        // Preserve original offer identity. CardSession rejects stale selections
        // and validates current funds, tech and cooldown at execution time.
        Intent decoded{seat,p.sequence,op,originalToken,originalVersion,arg,targets};
        decoded.targetHouse=targetHouse;
        inbox.push_back(std::move(decoded));
        return true;
    }
};
} // namespace hex::net
