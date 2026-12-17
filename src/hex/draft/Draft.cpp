#include "hex/core/CardSession.h"
#include <algorithm>
#include <stdexcept>

namespace hex {
bool CardSession::legal(const HouseState& p, const Card& c, const Facts* facts) const {
    if (c.deferred) return false;
    if (!sideAllows(c.effect, p.side)) return false;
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

// Only effects settled per house can be offered to the single-player AI.
// In particular no local-only world events or interactive target pickers.
static bool aiEffect(Effect e) {
    switch(e) {
    case Effect::InfantryHealth: case Effect::VehicleHealth: case Effect::AircraftHealth:
    case Effect::StructureHealth: case Effect::Fortify: case Effect::Allowance:
    case Effect::Blitz: case Effect::Heavy: case Effect::Master: case Effect::Intuition:
    case Effect::Mantis: case Effect::Debt: case Effect::Bonds:
    case Effect::HexSupply: case Effect::ProductionTime: case Effect::DefenseTime:
    case Effect::PowerSaving: case Effect::CommandAccel: case Effect::SuperweaponResearch:
    case Effect::SuperweaponPrep: case Effect::SuperweaponAccel: case Effect::AceProduction:
    case Effect::WarBehemoth: case Effect::AntiInfantryAmmo: case Effect::AntiArmorAmmo:
    case Effect::TotalMobilization: case Effect::SteelTorrent: case Effect::EliteConscription:
    case Effect::MedicalProtocol: case Effect::NanoRepair: case Effect::RapidDeploy:
    case Effect::RadarNetwork: case Effect::StreakTime: case Effect::StreakCost:
    case Effect::BatchProduction: case Effect::Immortal: case Effect::CaptureImmunity:
    case Effect::CyborgUnlock: case Effect::CrushImmunity:
        return true;
    default: return false;
    }
}

bool CardSession::modeAllowed(Effect e) const {
    if (match_.infantryOnly) {
        switch (e) {
        case Effect::AntiArmorAmmo: case Effect::VehicleHealth: case Effect::Discount: case Effect::Blitz: case Effect::Heavy:
        case Effect::Mantis: case Effect::Immortal: case Effect::AirSuperiority:
        case Effect::AirSupremacy: case Effect::SteelTorrent: case Effect::DeathMarch:
        case Effect::WarBehemoth: case Effect::TotalMobilization: case Effect::AircraftHealth:
        case Effect::LogisticsEngine: case Effect::BatchProduction: case Effect::NanoRepair:
            return false;
        default:
            break;
        }
    }
    if (match_.noBases) {
        switch (e) {
        case Effect::Debt: case Effect::Discount: case Effect::Bonds:
        case Effect::RapidDeploy: case Effect::StreakTime: case Effect::StreakCost: case Effect::BatchProduction:
        case Effect::StructureHealth: case Effect::ProductionTime: case Effect::DefenseTime:
        case Effect::Fortify: case Effect::PowerSaving: case Effect::SuperweaponResearch:
        case Effect::SuperweaponPrep: case Effect::SuperweaponAccel: case Effect::SupplyCrates:
        case Effect::FrontlineSupply: case Effect::CaptureMCV:
            return false;
        default:
            break;
        }
    }
    return true;
}

// 自由选择/复制：忽略前置、任选与进化来源，但保留互斥组、直接互斥、阵营与模式限制。
bool CardSession::freeChoiceAllowed(const HouseState& p,const Card& c,const Facts*) const {
    if (c.deferred || !sideAllows(c.effect,p.side) || !modeAllowed(c.effect)) return false;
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
        if (ai && !aiEffect(c.effect)) continue;
        if (c.rarity != token.rarity || excluded.count(c.id) || !legal(p,c,facts)) continue;
        pool.push_back(&c);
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
