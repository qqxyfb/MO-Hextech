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

Rarity CardSession::drawRarity(HouseState& p, Source slot) {
    auto rarity = baseRarity(slot);
    if (slot == Source::Time3 && draw(100) < 10) {
        rarity = Rarity::Rare;
    } else if ((slot == Source::Time4 || slot == Source::Buy2) && !p.flexUsed && draw(100) < 10) {
        rarity = Rarity::Prismatic;
        p.flexUsed = true;
    }
    return rarity;
}

void CardSession::issue(House h, Source slot) {
    auto& p = players_[h];
    if (slot == Source::Supply) {
        // 海克斯补给：不占基础槽，不升档
        p.queue.push_back({nextToken_++, slot, Rarity::Common, h});
        return;
    }
    unsigned bit = 1u << unsigned(slot);
    if (p.used & bit) return;
    auto rarity = drawRarity(p, slot);
    p.queue.push_back({nextToken_++,slot,rarity,h});
    p.used |= bit;
}

void CardSession::issueMultiRoundBuy(House h, unsigned tier) {
    auto& p = players_[h];
    const Source slot = static_cast<Source>(unsigned(Source::Buy1) + tier);
    const Rarity rarity = drawRarity(p, slot);
    p.queue.push_back({nextToken_++, Source::BuyRepeat, rarity, h});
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
} // namespace hex
