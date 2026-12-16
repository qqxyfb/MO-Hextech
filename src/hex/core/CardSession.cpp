#include "hex/core/CardSession.h"
#include <algorithm>
#include <stdexcept>
#include <tuple>

namespace hex {
CardSession::CardSession(Catalog rules, Match match)
    : rules_(std::make_shared<const Catalog>(std::move(rules))), match_(match), rng_(match.seed) {
    if (!rng_ || match.houses < 1 || match.houses > 8 || rules_->all().empty())
        throw std::invalid_argument("Invalid match or catalog");
    if (!match.campaign && !match.disabled) players_.resize(match.houses);
}

// xorshift32 over nonzero states. Rejection removes the modulo bias.
unsigned CardSession::draw(unsigned bound) {
    constexpr Key maximum = 0xffffffffu;
    do {
        rng_ ^= rng_ << 13;
        rng_ ^= rng_ >> 17;
        rng_ ^= rng_ << 5;
    } while (rng_ > maximum - maximum % bound);
    return (rng_ - 1) % bound;
}

Report CardSession::step(const std::vector<Facts>& world, std::vector<Intent> commands) {
    Report out;
    if (players_.empty()) return out;
    if (world.size() != players_.size()) throw std::invalid_argument("Missing house facts");
    out.cashDelta.resize(players_.size());
    ++frame_;
    for (House h = 0; h < players_.size(); ++h) {
        tick(h, world[h], out);
        if (!world[h].active) continue;
        acquire(h, world[h]);
    }
    std::stable_sort(commands.begin(), commands.end(), [](const Intent& a, const Intent& b) {
        return std::tie(a.house,a.sequence) < std::tie(b.house,b.sequence);
    });
    for (const auto& cmd : commands) out.results.emplace_back(cmd, execute(cmd,world,out));
    return out;
}

bool CardSession::owns(const HouseState& p, Effect effect) const {
    return grantOf(p, effect) != nullptr;
}

const Grant* CardSession::grantOf(const HouseState& p, Effect effect) const {
    for (const auto& g : p.grants)
        if (rules_->at(g.card).effect == effect) return &g;
    return nullptr;
}

const Params& CardSession::paramsOf(const HouseState& p, const Grant& g) const {
    const auto& c = rules_->at(g.card);
    return upgraded(p, g) ? c.up : c.base;
}

bool CardSession::upgraded(const HouseState& p, const Grant& g) const {
    const auto& c = rules_->at(g.card);
    return c.upgradable && (p.master || g.upgraded);
}

bool CardSession::revocable(Effect e) const {
    switch (e) {
    case Effect::Bonds: case Effect::CaptureMCV: case Effect::T4Trial:
    case Effect::ReverseEngineering: case Effect::FateReforge: case Effect::CardRefine:
    case Effect::HexSupply: case Effect::ChosenOne: case Effect::Master:
    case Effect::FateAscension: case Effect::MirrorProtocol: case Effect::AllIn:
        return false;
    default:
        return true;
    }
}

bool CardSession::canRemove(const HouseState& p, const Grant& g) const {
    for (const auto& o : p.grants) {
        if (&o == &g) continue;
        const auto& oc = rules_->at(o.card);
        if (oc.evolves == g.card) return false;
        if (std::find(oc.all.begin(), oc.all.end(), g.card) != oc.all.end()) return false;
        if (std::find(oc.any.begin(), oc.any.end(), g.card) != oc.any.end()) return false;
    }
    return true;
}

bool CardSession::hasFutureCommon(const HouseState& p) const {
    static constexpr Source slots[] = {Source::Initial, Source::Time1, Source::N1, Source::Buy1};
    for (auto s : slots)
        if (!(p.used & (1u << unsigned(s)))) return true;
    for (const auto& t : p.queue)
        if (t.rarity == Rarity::Common) return true;
    return false;
}

std::vector<Id> CardSession::upgradeTargets(const HouseState& p) const {
    std::vector<Id> ids;
    for (const auto& g : p.grants) {
        const auto& c = rules_->at(g.card);
        if (!c.upgradable || upgraded(p, g)) continue;
        bool evolved = false;
        for (const auto& o : p.grants)
            if (rules_->at(o.card).evolves == g.card) evolved = true;
        if (!evolved) ids.push_back(g.card);
    }
    return ids;
}

bool CardSession::validTargets(const HouseState& p, const Card& c, const Intent& cmd, const Facts& facts) const {
    switch (c.effect) {
    case Effect::FateReforge: {
        auto eligible = upgradeTargets(p);
        if (eligible.empty()) return false;
        if (cmd.targets.empty()) return true;
        if (cmd.targets.size() > size_t(std::max(1, c.base.v1))) return false;
        std::set<Id> seen;
        for (const auto& t : cmd.targets)
            if (!seen.insert(t).second || std::find(eligible.begin(), eligible.end(), t) == eligible.end())
                return false;
        return true;
    }
    case Effect::CardRefine: {
        auto eligible = upgradeTargets(p);
        if (!cmd.targets.empty()) {
            if (cmd.targets.size() > 1) return false;
            return std::find(eligible.begin(), eligible.end(), cmd.targets[0]) != eligible.end();
        }
        return !eligible.empty() || hasFutureCommon(p);
    }
    case Effect::FateAscension: {
        if (p.flexUsed) return false;
        auto ok = [&](const Grant& g) {
            const auto& gc = rules_->at(g.card);
            return gc.rarity == Rarity::Rare && revocable(gc.effect) && canRemove(p, g);
        };
        if (cmd.targets.empty()) {
            for (const auto& g : p.grants) if (ok(g)) return true;
            return false;
        }
        if (cmd.targets.size() != 1) return false;
        for (const auto& g : p.grants) if (g.card == cmd.targets[0] && ok(g)) return true;
        return false;
    }
    case Effect::MirrorProtocol: {
        if (facts.mirrorable.empty()) return false;
        if (cmd.targets.empty()) return true;
        if (cmd.targets.size() != 1) return false;
        return std::find(facts.mirrorable.begin(), facts.mirrorable.end(), cmd.targets[0]) != facts.mirrorable.end();
    }
    case Effect::AllIn: {
        auto ok = [&](const Grant& g) {
            const auto& gc = rules_->at(g.card);
            return (gc.rarity == Rarity::Common || gc.rarity == Rarity::Rare) &&
                   revocable(gc.effect) && canRemove(p, g);
        };
        if (cmd.targets.empty()) {
            for (const auto& g : p.grants) if (ok(g)) return true;
            return false;
        }
        if (cmd.targets.size() != 1) return false;
        for (const auto& g : p.grants) if (g.card == cmd.targets[0] && ok(g)) return true;
        return false;
    }
    case Effect::T4Trial: return !facts.t4Options.empty();
    case Effect::ReverseEngineering: return !p.killedTypes.empty();
    default: return true;
    }
}

Result CardSession::execute(const Intent& c, const std::vector<Facts>& world, Report& out) {
    if (c.house >= players_.size() || !world[c.house].active) return Result::NotActive;
    auto& p = players_[c.house];
    if (c.sequence <= p.lastSequence) return Result::Duplicate;
    p.lastSequence = c.sequence;
    const Facts& facts = world[c.house];
    if (c.op == Operation::Buy) {
        constexpr int prices[] = {5000,7500,10000};
        if (c.argument < 1 || c.argument > 3) return Result::Invalid;
        auto slot = static_cast<Source>(unsigned(Source::Buy1) + c.argument - 1);
        if (p.used & (1u << unsigned(slot))) return Result::Used;
        if (frame_ < p.buyAfter) return Result::Cooldown;
        int cost = prices[c.argument-1];
        if (world[c.house].balance < cost - out.cashDelta[c.house]) return Result::NoFunds;
        issue(c.house,slot);
        out.cashDelta[c.house] -= cost;
        p.buyAfter = frame_ + 900;
        return Result::Ok;
    }
    if (c.op == Operation::Gift) {
        auto dest = c.argument;
        if (dest >= players_.size() || dest == c.house || !world[dest].active ||
            world[dest].team < 0 || world[dest].team != world[c.house].team) return Result::Invalid;
        auto& receiver = players_[dest];
        if (p.sent || receiver.received) return Result::Used;
        auto it = std::find_if(p.queue.begin(),p.queue.end(),[&](const Token& t){return t.id == c.token;});
        if (it == p.queue.end() || it->origin != c.house || it->rarity == Rarity::Prismatic ||
            it->source == Source::Relief || it->source == Source::Supply ||
            (it == p.queue.begin() && p.offer.version)) return Result::Invalid;
        receiver.queue.push_back(*it);
        p.queue.erase(it);
        p.sent = receiver.received = true;
        repairHand(p, &facts);
        return Result::Ok;
    }
    if (c.op == Operation::Return) {
        if (!p.altActive || p.queue.empty() || c.token != p.queue.front().id || c.version != p.offer.version)
            return Result::Stale;
        p.offer = p.savedOffer;
        p.savedOffer = {};
        p.altActive = false;
        for (auto& id : p.offer.choices) if (id == "HX_U_STR_21") id.clear();
        repairHand(p, &facts);
        p.offer.version = ++p.offerSerial;
        return Result::Ok;
    }
    if (p.queue.empty() || c.token != p.queue.front().id || p.offer.version != c.version)
        return Result::Stale;
    if (c.op == Operation::Open && !p.offer.version) {
        fill(p,false,&facts);
        return Result::Ok;
    }
    if (!p.offer.version) return Result::Invalid;
    if (c.op == Operation::Reroll) {
        if (!p.rerolls) return Result::Used;
        fill(p,true,&facts);
        --p.rerolls;
        return Result::Ok;
    }
    if (c.op != Operation::Pick || c.argument >= p.offer.choices.size()) return Result::Invalid;
    const auto& id = p.offer.choices[c.argument];
    if (rules_->all().count(id)) {
        if (c.targetX != -1 || c.targetY != -1) return Result::Invalid; // 普通卡禁止携带目标地格
        const auto& card = rules_->at(id);
        if (!legal(p, card, &facts)) {
            repairHand(p, &facts);
            return Result::Stale;
        }
        if (card.effect == Effect::ChosenOne) {
            p.chosenUsed = true;
            p.savedOffer = p.offer;
            p.altActive = true;
            p.offer = Offer{};
            fill(p, false, &facts);
            return Result::Ok;
        }
        if (!validTargets(p, card, c, facts)) return Result::Invalid;
        const bool supply = p.offer.supply;
        grantCard(c.house, id, supply, c, facts, out);
    } else {
        if ((c.targetX == -1) != (c.targetY == -1)) return Result::Invalid;
        activateTactic(c.house, id, c.targetX, c.targetY, out);
    }
    p.queue.pop_front();
    p.offer = {};
    p.savedOffer = {};
    p.altActive = false;
    return Result::Ok;
}
} // namespace hex
