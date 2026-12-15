#include "hex/core/CardSession.h"
#include <algorithm>
#include <stdexcept>

namespace hex {
bool CardSession::legal(const HouseState& p, const Card& c) const {
    auto has = [&](const Id& id) {
        return std::any_of(p.grants.begin(),p.grants.end(),[&](const Grant& g){return g.card == id;});
    };
    if (has(c.id) || !std::all_of(c.all.begin(), c.all.end(), has) ||
        (!c.any.empty() && !std::any_of(c.any.begin(), c.any.end(), has))) return false;
    if (!c.group.empty())
        for (const auto& g : p.grants)
            if (rules_->at(g.card).group == c.group) return false;
    if (match_.infantryOnly && (c.effect == Effect::VehicleHealth || c.effect == Effect::Discount ||
        c.effect == Effect::Blitz || c.effect == Effect::Heavy || c.effect == Effect::Mantis ||
        c.effect == Effect::Immortal)) return false;
    if (match_.noBases && (c.effect == Effect::Debt || c.effect == Effect::Discount ||
        c.effect == Effect::Bonds)) return false;
    if (c.effect == Effect::Intuition) {
        unsigned allowed = match_.noBases ? 0x38fu : 0x3ffu;
        return p.queue.size() > 1 || (p.used & allowed) != allowed;
    }
    return true;
}

void CardSession::fill(HouseState& p, bool refresh) {
    auto& offer = p.offer;
    const auto& token = p.queue.front();
    const unsigned width = owns(p,Effect::Intuition) ? 4 : 3;
    std::set<Id> excluded(offer.choices.begin(),offer.choices.end());
    if (refresh) offer.choices.clear();
    offer.choices.resize(width);
    std::vector<const Card*> pool;
    for (const auto& entry : rules_->all()) {
        auto& c = entry.second;
        if (c.rarity == token.rarity && !excluded.count(c.id) && legal(p,c)) pool.push_back(&c);
    }
    bool reserved = false;
    for (auto& choice : offer.choices) {
        if (!choice.empty()) continue;
        const bool early = token.source == Source::Initial &&
            std::any_of(pool.begin(),pool.end(),[](auto c){return c->early;});
        auto eligible = [&](const Card* c){return !early || c->early;};
        auto linked = [](const Card& c, const Id& id) {
            return c.branch == id || std::find(c.all.begin(),c.all.end(),id) != c.all.end() ||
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
            total += unsigned(c->weight);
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
        if (!total) throw std::logic_error("Reserve invariant broken");
        unsigned roll = draw(total);
        choice = std::find_if(weights.begin(),weights.end(),[&](const auto& w){return roll < w.second;})->first;
        excluded.insert(choice);
        pool.erase(std::remove_if(pool.begin(),pool.end(),[&](auto c){return c->id == choice;}),pool.end());
    }
    ++offer.version;
}

void CardSession::repairHand(HouseState& p) {
    bool changed = false;
    for (auto& id : p.offer.choices) {
        if (rules_->all().count(id) && !legal(p,rules_->at(id))) {
            id.clear();
            changed = true;
        }
    }
    if (changed) fill(p,false);
}
} // namespace hex
