#include "hex/core/CardSession.h"

namespace hex {
void CardSession::issue(House h, Source slot) {
    static constexpr Rarity tiers[] = {
        Rarity::Common, Rarity::Common, Rarity::Rare, Rarity::Prismatic,
        Rarity::Common, Rarity::Rare, Rarity::Prismatic,
        Rarity::Common, Rarity::Rare, Rarity::Prismatic, Rarity::Rare
    };
    auto& p = players_[h];
    if (slot == Source::Supply) {
        // 海克斯补给：不占基础槽，不升档
        p.queue.push_back({nextToken_++, slot, Rarity::Common, h});
        return;
    }
    unsigned bit = 1u << unsigned(slot);
    if (p.used & bit) return;
    auto rarity = tiers[unsigned(slot)];
    if (slot == Source::Buy2 && !p.flexUsed && draw(100) < 8) {
        rarity = Rarity::Prismatic;
        p.flexUsed = true;
    }
    p.queue.push_back({nextToken_++,slot,rarity,h});
    p.used |= bit;
}

void CardSession::acquire(House h, const Facts& facts) {
    auto& p = players_[h];
    for (unsigned i = 0; i < 4; ++i)
        if (frame_ == TimeBeatFrames[i]) issue(h,static_cast<Source>(i));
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
