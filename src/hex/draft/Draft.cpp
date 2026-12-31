#include "hex/draft/DraftPreference.h"
#include <algorithm>
#include "hex/integration/EpsilonRules.h"
#include <stdexcept>

namespace hex {
bool CardSession::hasProductionAccess(const HouseState& p, const Card& c, const Facts* facts) const {
    if (c.id=="HX_S_RAVA_01" && match_.infantryOnly) return false;
    return c.requiresBuildable.empty() ||
        (!match_.infantryOnly && facts && facts->buildable.count(c.requiresBuildable) && poolAllows(p,c));
}

// Never put a preview into Offer. This keeps every guaranteed slot playable
// and makes inspecting the designs independent of the simulation RNG.
std::vector<Id> CardSession::infiltrationPreviews(House h, const Facts* facts) const {
    const auto& p = players_.at(h);
    const auto& tiers = p.offer.rarities;
    std::vector<Id> ids;
    if (!facts || facts->buildable.empty() || !p.offer.version ||
        std::find(tiers.begin(),tiers.end(),Rarity::Prismatic)==tiers.end()) return ids;
    for (const auto& id : rules_->previews()) {
        const auto& card = rules_->at(id);
        if (hasProductionAccess(p,card,facts)) ids.push_back(id);
    }
    return ids;
}

bool CardSession::legal(const HouseState& p, const Card& c, const Facts* facts, const std::vector<Facts>* world) const {
    if (c.deferred || !hasProductionAccess(p,c,facts)) return false;
    if(c.id=="HX_F_V1C_25" && (p.extensionBuilt || p.miteDeliveries>=5)) return false;
    if (!sideAllows(c.effect, p.side)) return false;
    if (!poolAllows(p, c) && !poolGranted(p, c)) return false;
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
    case Effect::CardStrip: case Effect::CardStripRare: case Effect::FateGift: {
        for (House i = 0; i < players_.size(); ++i)
            if (&players_[i] == &p) return !crossTargets(i, c.effect, world).empty();
        return false;
    }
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
        if (c.pool=="Faction:Epsilon" && p.side>=0 && p.side!=2) return false;
        if (c.pool=="Faction:Foehn" && p.side>=0 && p.side!=3) return false;
        if (c.pool=="Faction:Soviet" && p.side>=0 && p.side!=1) return false;
        if (c.pool=="Faction:Allied" && p.side>=0 && p.side!=0) return false;
        return !p.faction.empty() && c.pool.substr(8)==p.faction;
    }
    if (c.pool.rfind("SubFaction:",0)==0) {
        if (p.subfaction.empty() || c.pool.substr(11)!=p.subfaction) return false;
        // Older recordings can omit the side, but contradictory seat data cannot unlock a pool.
        if(epsilon::country(p.subfaction)) return (p.side<0 || p.side==2) && p.faction=="Epsilon";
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

// 跨阵营选卡授权：只放宽普通抽牌的阵营池限制，前置与互斥仍由 legal() 判定；
// 自由选择会忽略前置，因此不走这里，避免绕过解锁卡的前置链。
bool CardSession::poolGranted(const HouseState& p,const Card& c) const {
    if(!rules_) return false;
    for(const auto& g:p.grants) {
        if(!rules_->all().count(g.card)) continue;
        const auto& o=rules_->at(g.card);
        if(std::find(o.unlockCards.begin(),o.unlockCards.end(),c.id)!=o.unlockCards.end()) return true;
    }
    return false;
}

bool CardSession::freeChoiceAllowed(const HouseState& p,const Card& c,const Facts* facts) const {
    if (c.deferred || !hasProductionAccess(p,c,facts) || !sideAllows(c.effect,p.side) || !modeAllowed(c.effect)) return false;
    if(c.id=="HX_F_V1C_25" && (p.extensionBuilt || p.miteDeliveries>=5)) return false;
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

namespace {
bool successorOfHeld(const Card& c, const HouseState& p) {
    if (c.all.empty() && c.any.empty() && c.branch.empty()) return false;
    for (const auto& g : p.grants) {
        if (c.branch == g.card) return true;
        if (std::find(c.all.begin(), c.all.end(), g.card) != c.all.end()) return true;
        if (std::find(c.any.begin(), c.any.end(), g.card) != c.any.end()) return true;
    }
    return false;
}
using CardPool = std::vector<const Card*>;
using Buckets = std::array<std::array<CardPool,3>,2>;

template<class Eligible>
std::array<CardPool,3> rarityPools(const Catalog& rules, Eligible eligible) {
    std::array<CardPool,3> pools;
    for (const auto& entry : rules.all()) {
        const Card& card = entry.second;
        if (eligible(card)) pools[unsigned(card.rarity)].push_back(&card);
    }
    return pools;
}

// Filter the slot before both the Early check and the two-stage lottery.
// First-slot odds and actual draws must see exactly the same groups.
Buckets slotBuckets(const HouseState& p, const CardPool& pool, const std::set<Id>& excluded) {
    const bool early = p.queue.front().source == Source::Initial &&
        std::any_of(pool.begin(),pool.end(),[&](const Card* c){return c->early && !excluded.count(c->id);});
    Buckets buckets;
    for (const Card* c : pool) {
        if (excluded.count(c->id) || (early && !c->early && c->pool == "Universal")) continue;
        const unsigned tier = c->pool.rfind("SubFaction:",0) == 0 ? 2u : c->pool.rfind("Faction:",0) == 0 ? 1u : 0u;
        buckets[successorOfHeld(*c,p)][tier].push_back(c);
    }
    return buckets;
}
std::array<unsigned,2> availableGroups(Source source, const Buckets& buckets) {
    auto weights = draft::groupWeights(source);
    for (unsigned i = 0; i < weights.size(); ++i) {
        const auto& b = buckets[i];
        if (b[0].empty() && b[1].empty() && b[2].empty()) weights[i] = 0;
    }
    return weights;
}
std::array<bool,3> availableTiers(const std::array<CardPool,3>& group) {
    return {!group[0].empty(), !group[1].empty(), !group[2].empty()};
}

// Accumulate exact shares across rarity and successor groups, then distribute
// leftover basis points by largest remainder. No extra draws or float rounding.
struct FirstSlotOdds {
    std::array<std::uint64_t,4> shares{};
    unsigned scale = 1;

    void add(unsigned tier, unsigned numerator, unsigned denominator = 1) {
        const unsigned common = std::lcm(scale, denominator);
        if (common != scale) {
            for (auto& share : shares) share *= common / scale;
            scale = common;
        }
        shares[tier] += std::uint64_t(numerator) * (scale / denominator);
    }
    std::array<unsigned,4> basisPoints() const {
        const auto total = std::accumulate(shares.begin(), shares.end(), std::uint64_t{});
        std::array<unsigned,4> result{};
        if (!total) return result;
        auto remainder = shares;
        unsigned left = 10000;
        for (unsigned i = 0; i < shares.size(); ++i) {
            result[i] = unsigned(shares[i] * 10000 / total);
            remainder[i] = shares[i] * 10000 % total;
            left -= result[i];
        }
        for (; left; --left) {
            auto best = std::max_element(remainder.begin(),remainder.end());
            ++result[best - remainder.begin()];
            *best = 0;
        }
        return result;
    }
};
} // namespace

std::array<std::array<unsigned,4>,4> CardSession::preferenceOdds(
    House h, const Facts* facts, const std::vector<Facts>* world) const {
    std::array<std::array<unsigned,4>,4> result{};
    if (!match_.draftPreferences || !seatTargetActive(h,world) || (facts && !facts->active) ||
        (match_.aiMask & (1u<<h))) return result;
    if (!facts && world) facts = &(*world)[h];
    const auto& p = players_[h];
    if (p.queue.empty() || p.offer.version) return result;
    const auto& token = p.queue.front();
    const auto rarities = rules_->slotRarityWeights(token.rarity, 0);
    const auto pools = rarityPools(*rules_,[&](const Card& c){ return legal(p,c,facts,world); });
    std::array<FirstSlotOdds,4> odds{};
    for (unsigned r = 0; r < rarities.size(); ++r) {
        if (!rarities[r]) continue;
        const auto buckets = slotBuckets(p,pools[r],{});
        const auto groups = availableGroups(token.source,buckets);
        const unsigned groupSum = groups[0] + groups[1];
        if (!groupSum) {
            for (auto& row : odds) row.add(3, rarities[r]); // Same-rarity reserve.
            continue;
        }
        for (unsigned g = 0; g < groups.size(); ++g) {
            if (!groups[g]) continue;
            const auto available = availableTiers(buckets[g]);
            for (unsigned pref = 0; pref < odds.size(); ++pref) {
                const auto tiers = draft::tierWeights(token.source,available,pref,rules_->preferencePercent());
                const unsigned tierSum = tiers[0] + tiers[1] + tiers[2];
                for (unsigned t = 0; t < tiers.size(); ++t)
                    odds[pref].add(t, rarities[r] * groups[g] * tiers[t], groupSum * tierSum);
            }
        }
    }
    for (unsigned i = 0; i < result.size(); ++i) result[i] = odds[i].basisPoints();
    return result;
}

Rarity CardSession::rollSlotRarity(HouseState&, Rarity tier, unsigned slot) {
    const auto w = rules_->slotRarityWeights(tier, slot);
    const unsigned total = w[0] + w[1] + w[2];
    unsigned roll = draw(total);
    if (roll < w[0]) return Rarity::Common;
    roll -= w[0];
    if (roll < w[1]) return Rarity::Rare;
    return Rarity::Prismatic;
}

void CardSession::fill(HouseState& p, bool refresh, const Facts* facts, const std::set<Id>& extraExcluded, const std::vector<Facts>* world) {
    auto& offer = p.offer;
    const auto& token = p.queue.front();
    const auto seat=std::find_if(players_.begin(),players_.end(),[&](const HouseState& s){return &s==&p;});
    const bool ai=seat!=players_.end() && (match_.aiMask & (1u<<unsigned(seat-players_.begin())));
    const unsigned width = owns(p,Effect::Intuition) ? 4 : 3;
    std::set<Id> formalExcluded(extraExcluded.begin(),extraExcluded.end());
    std::set<Id> keepIds;
    if (refresh) { offer.choices.clear(); offer.rarities.clear(); offer.locked.clear(); }
    for (const auto& id : offer.choices)
        if (!id.empty()) { keepIds.insert(id); formalExcluded.insert(id); }
    if (p.altActive)
        for (const auto& id : p.savedOffer.choices)
            if (rules_->all().count(id)) formalExcluded.insert(id); // 只排除原页正式卡
    offer.choices.resize(width);
    offer.locked.resize(width,false);
    const unsigned assigned = std::min<unsigned>(unsigned(offer.rarities.size()),width);
    offer.rarities.resize(width);
    // Per-tier formal pools; each slot draws only from its own rolled rarity pool.
    const auto pools = rarityPools(*rules_,[&](const Card& c) {
        return (!ai || effectSpec(c.effect).ai) && legal(p,c,facts,world);
    });
    const unsigned preference = match_.draftPreferences && !ai ? p.preference : 0;
    for (unsigned slot = 0; slot < width; ++slot) {
        if (slot >= assigned) offer.rarities[slot] = rollSlotRarity(p,token.rarity,slot);
        auto& choice = offer.choices[slot];
        if (!choice.empty()) continue;
        const unsigned sr = unsigned(offer.rarities[slot]);
        const auto buckets = slotBuckets(p,pools[sr],formalExcluded);
        const auto groups = availableGroups(token.source,buckets);
        if (groups[0] || groups[1]) {
            // Retain the original RNG call order, including descending tier order.
            const unsigned group = groups[0] && groups[1]
                ? draw(groups[0] + groups[1]) < groups[1] : groups[1] != 0;
            const auto tiers = draft::tierWeights(token.source,availableTiers(buckets[group]),
                                                  preference,rules_->preferencePercent());
            const unsigned roll = draw(tiers[0] + tiers[1] + tiers[2]);
            const unsigned tier = roll < tiers[2] ? 2u : roll < tiers[2] + tiers[1] ? 1u : 0u;
            const auto& bucket = buckets[group][tier];
            choice = bucket[draw(unsigned(bucket.size()))]->id;
        } else {
            // 补位战术按本格品质生成尾字母（C/R/P），同手保持不重复，跨手与跨格品质独立。
            std::vector<Id> choices;
            for (int i = 1; i <= 5; ++i) {
                Id id = "B0" + std::to_string(i) + "-" + "CRP"[sr];
                if (!keepIds.count(id)) choices.push_back(id);
            }
            if (choices.empty()) throw std::logic_error("Reserve invariant broken");
            choice = choices[draw(unsigned(choices.size()))];
        }
        formalExcluded.insert(choice); keepIds.insert(choice);
    }
    offer.version = ++p.offerSerial;
}

void CardSession::repairHand(HouseState& p, const Facts* facts, const std::vector<Facts>* world) {
    bool changed = false;
    for (auto& id : p.offer.choices) {
        if (id.empty() || (rules_->all().count(id) && !legal(p,rules_->at(id),facts,world))) {
            id.clear();
            changed = true;
        }
    }
    if (changed) fill(p,false,facts,{},world);
}
} // namespace hex
