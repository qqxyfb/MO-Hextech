#include "hex/core/CardSession.h"
#include <algorithm>
#include <stdexcept>

namespace hex {
// 0 unavailable, 1 needs production, 2 usable immediately.
static int readiness(const Card& c,const Facts* f) {
    if(c.foehnNeeds.empty()) return 2;
    if(!f) return 0;
    int score=2;
    for(const auto& options:c.foehnNeeds) {
        int best=0;
        for(const auto& id:options) {
            if(f->fielded.count(id)) {best=2; break;}
            if(f->buildable.count(id)) best=1;
        }
        score=std::min(score,best);
    }
    return score;
}
bool CardSession::legal(const HouseState& p, const Card& c, const Facts* facts) const {
    if (c.deferred || !readiness(c,facts)) return false;
    if(c.id=="HX_F_V1C_25" && (p.extensionBuilt || p.miteDeliveries>=5 || readiness(c,facts)!=2)) return false;
    if (!sideAllows(c.effect, p.side)) return false;
    if (!poolAllows(p, c)) return false;
    auto has = [&](const Id& id) {
        return std::any_of(p.grants.begin(),p.grants.end(),[&](const Grant& g){return g.card == id;});
    };
    if (has(c.id) || !std::all_of(c.all.begin(), c.all.end(), has) ||
        (!c.any.empty() && !std::any_of(c.any.begin(), c.any.end(), has))) return false;
    for (const auto& g : p.grants) {
        const auto& o = rules_->at(g.card);
        for (const auto& grp : c.groups)
            if (std::find(o.groups.begin(), o.groups.end(), grp) != o.groups.end()) return false;
        if (std::find(c.exclude.begin(), c.exclude.end(), g.card) != c.exclude.end()) return false;
        if (std::find(o.exclude.begin(), o.exclude.end(), c.id) != o.exclude.end()) return false;
    }
    if (!modeAllowed(c.effect)) return false;
    switch (c.effect) {
    case Effect::Intuition: {
        unsigned allowed = match_.noBases ? 0x38fu : 0x3ffu;
        return p.queue.size() > 1 || (p.used & allowed) != allowed;
    }
    case Effect::FateReforge:
        return !targetsFor(p,Effect::FateReforge,facts).empty();
    case Effect::CardRefine:
        return !targetsFor(p,Effect::CardRefine,facts).empty();
    case Effect::HexSupply:
        return true;
    case Effect::Master:
        return !commonGrantPool(p,facts).empty();
    case Effect::FateAscension: case Effect::AllIn:
        return !targetsFor(p,c.effect,facts).empty();
    case Effect::MirrorProtocol:
        return facts && !targetsFor(p,c.effect,facts).empty();
    case Effect::CardCopy:
        return !p.cardCopyUsed && facts && !targetsFor(p,c.effect,facts).empty();
    case Effect::T4Trial:
        return facts && !facts->t4Options.empty();
    case Effect::ReverseEngineering:
        return !p.killedTypes.empty();
    case Effect::ChosenOne:
        return !p.chosenUsed;
    default:
        break;
    }
    return true;
}

bool CardSession::modeAllowed(Effect e) const {
    const auto& spec = effectSpec(e);
    if (match_.infantryOnly && spec.infantryOnlyBanned) return false;
    if (match_.noBases && spec.noBasesBanned) return false;
    return true;
}

// 自由选择/复制：忽略前置、任选与进化来源，但保留互斥组、直接互斥、阵营与模式限制。
bool CardSession::poolAllows(const HouseState& p,const Card& c) const {
    if (c.pool=="Universal") return true;
    if (c.pool.rfind("Faction:",0)==0) {
        if (c.pool=="Faction:Foehn" && p.side>=0 && p.side!=3) return false;
        if (c.pool=="Faction:Soviet" && p.side>=0 && p.side!=1) return false;
        if (c.pool=="Faction:Allied" && p.side>=0 && p.side!=0) return false;
        return !p.faction.empty() && c.pool.substr(8)==p.faction;
    }
    if (c.pool.rfind("SubFaction:",0)==0) {
        if (p.subfaction.empty() || c.pool.substr(11)!=p.subfaction) return false;
        // Older recordings can omit the side, but contradictory seat data cannot unlock a pool.
        if(p.subfaction=="Guild1" || p.subfaction=="Guild2" || p.subfaction=="Guild3")
            return (p.side<0 || p.side==3) && p.faction=="Foehn";
        if (p.subfaction=="USSR" || p.subfaction=="Chinese" || p.subfaction=="Latin")
            return (p.side<0 || p.side==1) && (p.faction.empty() || p.faction=="Soviet");
        if (p.subfaction=="USA" || p.subfaction=="EU" || p.subfaction=="Pacific")
            return (p.side<0 || p.side==0) && (p.faction.empty() || p.faction=="Allied");
        return true;
    }
    return false;
}

bool CardSession::freeChoiceAllowed(const HouseState& p,const Card& c,const Facts* facts) const {
    if(!readiness(c,facts)) return false;
    if(c.id=="HX_F_V1C_25" && (p.extensionBuilt || p.miteDeliveries>=5 || readiness(c,facts)!=2)) return false;
    if (c.deferred || !sideAllows(c.effect,p.side) || !modeAllowed(c.effect)) return false;
    if (!poolAllows(p,c)) return false;
    for (const auto& g : p.grants) {
        if (g.card == c.id) return false;
        const auto& o = rules_->at(g.card);
        for (const auto& grp : c.groups)
            if (std::find(o.groups.begin(),o.groups.end(),grp)!=o.groups.end()) return false;
        if (std::find(c.exclude.begin(),c.exclude.end(),g.card)!=c.exclude.end()) return false;
        if (std::find(o.exclude.begin(),o.exclude.end(),c.id)!=o.exclude.end()) return false;
    }
    return true;
}

std::vector<Id> CardSession::commonGrantPool(const HouseState& p,const Facts* facts,const Id& exclude) const {
    std::vector<Id> ids;
    for (const auto& entry:rules_->all()) {
        const auto& c=entry.second;
        if (c.rarity!=Rarity::Common || c.id==exclude || !copyableEffect(c.effect)) continue;
        if (!freeChoiceAllowed(p,c,facts)) continue;
        ids.push_back(c.id);
    }
    return ids;
}

void CardSession::appendAiCommands(const std::vector<Facts>& world,std::vector<Intent>& commands) const {
    for(House h=0;h<players_.size();++h) {
        const auto& p=players_[h];
        if(!(match_.aiMask & (1u<<h)) || !world.at(h).active || p.queue.empty() ||
           std::any_of(commands.begin(),commands.end(),[h](const Intent& c){return c.house==h;})) continue;
        Intent next{h,p.lastSequence+1,Operation::Open,p.queue.front().id,p.offer.version};
        if(p.offer.version) {
            next.op=Operation::Pick;
            // Real cards precede reserve tactics. Exhausted pools still resolve.
            for(unsigned i=0;i<p.offer.choices.size();++i)
                if(rules_->all().count(p.offer.choices[i])) { next.argument=i; break; }
        }
        commands.push_back(next);
    }
}

void CardSession::fill(HouseState& p, bool refresh, const Facts* facts) {
    auto& offer = p.offer;
    const auto& token = p.queue.front();
    const auto seat=std::find_if(players_.begin(),players_.end(),[&](const HouseState& s){return &s==&p;});
    const bool ai=seat!=players_.end() && (match_.aiMask & (1u<<unsigned(seat-players_.begin())));
    const unsigned width = owns(p,Effect::Intuition) ? 4 : 3;
    std::set<Id> excluded(offer.choices.begin(),offer.choices.end());
    if (p.altActive) excluded.insert(p.savedOffer.choices.begin(),p.savedOffer.choices.end());
    if (refresh) offer.choices.clear();
    offer.choices.resize(width);
    std::vector<const Card*> pool;
    for (const auto& entry : rules_->all()) {
        auto& c = entry.second;
        if (ai && !effectSpec(c.effect).ai) continue;
        if (c.rarity != token.rarity || excluded.count(c.id) || !legal(p,c,facts)) continue;
        pool.push_back(&c);
    }
    bool reserved = false;
    for (auto& choice : offer.choices) {
        if (!choice.empty()) continue;
        const bool early = token.source == Source::Initial &&
            std::any_of(pool.begin(),pool.end(),[](auto c){return c->early;});
        auto eligible = [&](const Card* c){return !early || c->early || c->pool!="Universal";};
        auto linked = [](const Card& c, const Id& id) {
            return (c.foehnNeeds.empty() && c.branch == id) || std::find(c.all.begin(),c.all.end(),id) != c.all.end() ||
                std::find(c.any.begin(),c.any.end(),id) != c.any.end();
        };
        Id route;
        if (!reserved) {
            for (auto it = p.grants.rbegin(); it != p.grants.rend(); ++it) {
                if (std::any_of(pool.begin(),pool.end(),[&](auto c){
                    return eligible(c) && linked(*c,it->card);
                })) {
                    route = it->card;
                    reserved = true;
                    break;
                }
            }
        }
        std::vector<std::pair<Id,unsigned>> weights;
        unsigned total = 0;
        for (auto c : pool) {
            if (!eligible(c) || (!route.empty() && !linked(*c,route))) continue;
            unsigned weight=unsigned(c->weight);
            if(!c->foehnNeeds.empty()) {
                bool repeat=false,newBuild=false;
                for(const auto& id:offer.choices) if(rules_->all().count(id)) {
                    const auto& other=rules_->at(id);
                    if(other.foehnNeeds.empty()) continue;
                    newBuild|=readiness(other,facts)==1;
                    for(const auto& model:c->foehnNeeds.front())
                        repeat|=std::find(other.foehnNeeds.front().begin(),other.foehnNeeds.front().end(),model)!=other.foehnNeeds.front().end();
                }
                if(repeat || (newBuild && readiness(*c,facts)==1)) {
                    bool alternative=std::any_of(pool.begin(),pool.end(),[&](auto x){
                        if(!eligible(x) || (!route.empty() && !linked(*x,route))) return false;
                        if(x->foehnNeeds.empty()) return true;
                        if(newBuild && readiness(*x,facts)==1) return false;
                        for(const auto& id:offer.choices) if(rules_->all().count(id)) {
                            const auto& other=rules_->at(id);
                            if(other.foehnNeeds.empty()) continue;
                            for(const auto& model:x->foehnNeeds.front())
                                if(std::find(other.foehnNeeds.front().begin(),other.foehnNeeds.front().end(),model)!=other.foehnNeeds.front().end()) return false;
                        }
                        return true;
                    });
                    if(alternative) continue;
                }
                if(readiness(*c,facts)==2) weight*=2;
                for(const auto& g:p.grants) if(g.card==c->branch) {weight*=2;break;}
            }
            total += weight;
            weights.emplace_back(c->id,total);
        }
        if (!total) {
            for (int i = 1; i <= 8; ++i) {
                Id id = "B0" + std::to_string(i) + "-" + "CRP"[unsigned(token.rarity)];
                if (excluded.count(id)) continue;
                total += id.substr(0,3) == p.previousTactic ? 1u : 2u;
                weights.emplace_back(id,total);
            }
        }
        // On a four-slot alternate reroll all eight tactics may be blocked.
        // Reuse saved-page tactics only after exhausting fresh ones.
        if (!total && p.altActive) {
            for (const auto& id:p.savedOffer.choices) {
                if (id.size()!=5 || id[0]!='B' ||
                    std::find(offer.choices.begin(),offer.choices.end(),id)!=offer.choices.end()) continue;
                weights.emplace_back(id,++total);
            }
        }
        if (!total) throw std::logic_error("Reserve invariant broken");
        unsigned roll = draw(total);
        choice = std::find_if(weights.begin(),weights.end(),[&](const auto& w){return roll < w.second;})->first;
        excluded.insert(choice);
        pool.erase(std::remove_if(pool.begin(),pool.end(),[&](auto c){return c->id == choice;}),pool.end());
    }
    offer.version = ++p.offerSerial;
}

void CardSession::repairHand(HouseState& p, const Facts* facts) {
    bool changed = false;
    for (auto& id : p.offer.choices) {
        if (id.empty() || (rules_->all().count(id) && !legal(p,rules_->at(id),facts))) {
            id.clear();
            changed = true;
        }
    }
    if (changed) fill(p,false,facts);
}
} // namespace hex
