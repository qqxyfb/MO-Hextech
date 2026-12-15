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

Result CardSession::execute(const Intent& c, const std::vector<Facts>& world, Report& out) {
    if (c.house >= players_.size() || !world[c.house].active) return Result::NotActive;
    auto& p = players_[c.house];
    if (c.sequence <= p.lastSequence) return Result::Duplicate;
    p.lastSequence = c.sequence;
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
            it->source == Source::Relief || (it == p.queue.begin() && p.offer.version)) return Result::Invalid;
        receiver.queue.push_back(*it);
        p.queue.erase(it);
        p.sent = receiver.received = true;
        repairHand(p);
        return Result::Ok;
    }
    if (p.queue.empty() || c.token != p.queue.front().id || p.offer.version != c.version)
        return Result::Stale;
    if (c.op == Operation::Open && !p.offer.version) {
        fill(p,false);
        return Result::Ok;
    }
    if (!p.offer.version) return Result::Invalid;
    if (c.op == Operation::Reroll) {
        if (!p.rerolls) return Result::Used;
        fill(p,true);
        --p.rerolls;
        return Result::Ok;
    }
    if (c.op != Operation::Pick || c.argument >= p.offer.choices.size()) return Result::Invalid;
    const auto& id = p.offer.choices[c.argument];
    if (rules_->all().count(id) && !legal(p,rules_->at(id))) {
        repairHand(p);
        return Result::Stale;
    }
    activate(c.house,id,out);
    p.queue.pop_front();
    p.offer = {};
    return Result::Ok;
}
} // namespace hex
