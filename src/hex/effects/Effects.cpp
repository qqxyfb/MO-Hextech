#include "hex/core/CardSession.h"
#include <algorithm>

namespace hex {
bool CardSession::owns(const HouseState& p, Effect effect) const {
    return std::any_of(p.grants.begin(),p.grants.end(),[&](const Grant& g){
        return rules_->at(g.card).effect == effect;
    });
}

void CardSession::activate(House h, const Id& id, Report& out) {
    auto& p = players_[h];
    p.previousTactic.clear();
    if (id.front() == 'B') {
        // Until primary tactics have native handlers, use the sector recon fallback (11 §6.2).
        static constexpr int durations[8][3] = {
            {35,70,120},{40,80,140},{45,90,150},{40,80,140},
            {35,75,130},{45,90,150},{40,80,140},{36,84,144}
        };
        int sector = id[2] - '1';
        int tier = int(p.queue.front().rarity);
        out.recon.push_back({h,-1,6,(tier+1)*5*15});
        out.recon.push_back({h,sector,7,durations[sector][tier]*15});
        p.previousTactic = id.substr(0,3);
        return;
    }
    const auto effect = rules_->at(id).effect;
    p.grants.push_back({nextGrant_++,id,frame_});
    if (effect == Effect::Bonds) out.cashDelta[h] += 45000;
    if (effect == Effect::Intuition) p.rerolls += 2;
    if (effect == Effect::Master && owns(p,Effect::Intuition)) ++p.rerolls;
}

void CardSession::tick(House h, const Facts& facts, Report& out) {
    auto& p = players_[h];
    auto& timers = p.debtExpiry;
    timers.erase(timers.begin(),std::upper_bound(timers.begin(),timers.end(),frame_));
    if (!facts.active) return;
    for (const auto& g : p.grants)
        if (rules_->at(g.card).effect == Effect::Allowance && (frame_ - g.start) % 150 == 0)
            out.cashDelta[h] += owns(p,Effect::Master) ? 150 : 100;

    for (const auto& loss : facts.losses) {
        if (loss.building) {
            if (owns(p,Effect::Debt)) {
                if (timers.size() == 5) timers.erase(timers.begin());
                timers.push_back(frame_ + 900);
            }
        } else if (owns(p,Effect::Mantis)) {
            const bool evolved = owns(p,Effect::Immortal);
            if (evolved) out.cashDelta[h] += loss.paid / 2;
            out.repairs.push_back({h,loss.x,loss.y,3,loss.maximumHealth / (evolved ? 4 : 5)});
        }
    }
}

Stats CardSession::query(House h, Category category) const {
    Stats stats;
    if (players_.empty()) return stats;
    const auto& p = players_.at(h);
    bool master = owns(p,Effect::Master);
    int body = master ? 3000 : 1000;
    stats.firepowerBP += int(p.debtExpiry.size()) * 500;
    if (category == Category::Infantry && owns(p,Effect::InfantryHealth)) stats.healthBP += body;
    if (category == Category::Vehicle) {
        if (owns(p,Effect::Discount)) stats.priceBP -= master ? 3000 : 1500;
        if (owns(p,Effect::VehicleHealth)) stats.healthBP += body;
        if (owns(p,Effect::Blitz)) {
            stats.speedBP += 2500;
            stats.firepowerBP += 1000;
            stats.healthBP -= 1000;
        }
        if (owns(p,Effect::Heavy)) {
            stats.speedBP -= 1000;
            stats.healthBP += 3000;
        }
    }
    for (const auto& g : p.grants)
        if (rules_->at(g.card).effect == Effect::Bonds && frame_ - g.start >= 9000)
            stats.priceBP *= 2;
    return stats;
}
} // namespace hex
