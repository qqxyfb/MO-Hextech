#include "hex/core/CardSession.h"
#include <algorithm>

namespace hex {
static Rarity baseRarity(Source slot) {
    switch (slot) {
    case Source::Initial: case Source::Time1: case Source::Time3:
    case Source::N1: case Source::Buy1: return Rarity::Common;
    case Source::Time2: case Source::Time4:
    case Source::N2: case Source::Buy2: case Source::Relief: return Rarity::Rare;
    case Source::Time5: case Source::N3: case Source::Buy3: return Rarity::Prismatic;
    default: return Rarity::Common;
    }
}

void CardSession::issue(House h, Source slot) {
    auto& p = players_[h];
    if (slot == Source::Supply) {
        // 海克斯补给：不置 p.used 基础渠道标记，令牌品质固定普通档
        p.queue.push_back({nextToken_++, slot, Rarity::Common, h});
        return;
    }
    unsigned bit = 1u << unsigned(slot);
    if (p.used & bit) return;
    p.queue.push_back({nextToken_++, slot, baseRarity(slot), h});
    p.used |= bit;
}

void CardSession::issueMultiRoundBuy(House h, unsigned tier) {
    auto& p = players_[h];
    const Source slot = static_cast<Source>(unsigned(Source::Buy1) + tier);
    p.queue.push_back({nextToken_++, Source::BuyRepeat, baseRarity(slot), h});
    ++p.buyTotalIssued;
    if (++p.buyRoundProgress >= 3) { p.buyRoundProgress = 0; ++p.buyCompletedRounds; }
}

void CardSession::acquire(House h, const Facts& facts) {
    auto& p = players_[h];
    for (unsigned i = 0; i < TimeBeatCount; ++i)
        if (frame_ == TimeBeatFrames[i]) issue(h,TimeBeatSources[i]);
    const unsigned extraQuota = std::clamp(match_.extraTimeCards, 0u, 9u);
    if (p.extraTimeIssued < extraQuota && frame_ > TimeBeatFrames[5] &&
        (frame_ - TimeBeatFrames[5]) % ExtraTimeIntervalFrames == 0) {
        const unsigned j1 = p.extraTimeIssued + 1u;
        const Rarity rarity = (j1 % 3u == 1u) ? Rarity::Common : (j1 % 3u == 2u) ? Rarity::Rare : Rarity::Prismatic;
        p.queue.push_back({nextToken_++, Source::ExtraTime, rarity, h});
        ++p.extraTimeIssued;
    }
    if(p.faction=="Foehn" && facts.nodes[1]) p.extensionBuilt=true;
    if (match_.noBases) return;
    for (unsigned n = 0; n < 3; ++n) {
        auto slot = static_cast<Source>(unsigned(Source::N1) + n);
        if (p.used & (1u << unsigned(slot))) continue;
        auto& start = p.since[n];
        if (!facts.nodes[n]) start = -1;
        else if (start < 0) start = frame_;
        else if (frame_ - start >= TechHoldFrames) issue(h,slot);
    }
    if (facts.initialBaseKilled) issue(h,Source::Relief);
}

// A token is tied to the narrative round, not the number of popups. In particular,
// skipping R2 cannot turn an old R2 click into a valid R3 command.
unsigned CardSession::campaignRound() const {
    if (!match_.campaign || players_.empty()) return 0;
    const unsigned done = campaign_.skip | campaign_.picked | campaign_.declined;
    for (unsigned i = 0; i < match_.campaignRounds.size(); ++i)
        if (!(done & (1u << i))) return i + 1;
    return 0;
}

void CardSession::finishCampaign(unsigned& outcome) {
    auto& p = players_[0];
    outcome |= 1u << (campaignRound() - 1);
    p.queue.clear();
    p.offer = {};
    p.rerolls = 0;
    const auto next = campaignRound();
    nextToken_ = next ? next : unsigned(match_.campaignRounds.size()) + 1;
}

void CardSession::advanceCampaign(const Facts& facts) {
    auto& p = players_[0];
    const unsigned mask = (1u << match_.campaignRounds.size()) - 1;
    campaign_.ready |= facts.campaignReady & mask;
    campaign_.skip |= (facts.campaignEnded ? mask : match_.campaignSix() ? 0u : facts.campaignSkip & mask)
                       & ~(campaign_.picked | campaign_.declined);
    const unsigned round = campaignRound();
    if (!p.queue.empty() && p.queue.front().id != round) {
        p.queue.clear();
        p.offer = {};
        p.rerolls = 0;
    }
    nextToken_ = !round ? unsigned(match_.campaignRounds.size()) + 1 :
                 round + unsigned(!p.queue.empty());
    if (!round || !facts.active || !facts.campaignPlayable ||
        !(campaign_.ready & (1u << (round - 1)))) return;
    if (match_.campaignSix()) {
        dealSix(facts,false);
        return;
    }
    if (p.queue.empty()) {
        p.queue.push_back({nextToken_++, Source::Campaign, Rarity::Common, 0});
        p.rerolls = match_.campaignFixed ? 0 : 1;
    } else if (std::all_of(p.offer.choices.begin(), p.offer.choices.end(),
        [&](const Id& id) { return campaignCard(p, round, id, &facts); }) &&
        (!match_.campaignFixed || campaignAlternatives(facts).empty())) {
        // A fixed mission displays every currently legal entry in document
        // order. A newly arrived unit can add a slot to this same open hand.
        // The pilot's sampled offers retain their existing free-reroll rules.
        return;
    }
    // Repair before input validation. Even a click on an unaffected slot must
    // name the revised hand. A lost target never spends a free reroll.
    campaignDeal(facts, false);
    if (p.offer.choices.empty()) finishCampaign(campaign_.skip);
}
} // namespace hex
