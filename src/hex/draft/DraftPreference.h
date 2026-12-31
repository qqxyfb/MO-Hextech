#pragma once
#include "hex/core/CardSession.h"
#include <numeric>

namespace hex::draft {
struct SourceWeights {
    std::array<unsigned,2> groups; // Non-successor, successor of a held card.
    std::array<unsigned,3> tiers;  // Universal, faction, subfaction.
};

constexpr SourceWeights sourceWeights(Source source) {
    switch (source) {
    case Source::Initial: return {{2,3}, {1,1,1}};
    case Source::Buy1: case Source::Buy2: case Source::Buy3: case Source::BuyRepeat:
        return {{1,1}, {1,1,1}};
    case Source::Relief: return {{2,1}, {3,2,1}};
    default: return {{2,3}, {1,2,3}};
    }
}

constexpr std::array<unsigned,2> groupWeights(Source source) {
    return sourceWeights(source).groups;
}

// One integer draw from the nonempty tiers of a single rarity and group.
// At 40%, each base weight becomes 3*w and the preferred tier gains 2*sum.
constexpr std::array<unsigned,3> tierWeights(Source source, const std::array<bool,3>& available,
                                             unsigned preference, unsigned percent) {
    auto weights = sourceWeights(source).tiers;
    unsigned sum = 0;
    for (unsigned i = 0; i < weights.size(); ++i) {
        if (!available[i]) weights[i] = 0;
        sum += weights[i];
    }
    if (!preference || preference > weights.size() || !percent || percent > 100 ||
        !weights[preference-1] || weights[preference-1] == sum) return weights;
    const unsigned divisor = std::gcd(100u, percent);
    for (auto& weight : weights) weight *= (100-percent) / divisor;
    weights[preference-1] += sum * (percent / divisor);
    return weights;
}
} // namespace hex::draft
