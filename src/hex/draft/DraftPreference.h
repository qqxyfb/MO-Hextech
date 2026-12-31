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

// Only the selected rarity and successor group participate. Removing an empty
// tier leaves the other weights unchanged, even if the missing tier was preferred.
constexpr std::array<unsigned,3> tierWeights(Source source, const std::array<bool,3>& available,
                                             unsigned preference) {
    auto weights = sourceWeights(source).tiers;
    for (unsigned i = 0; i < weights.size(); ++i) {
        if (!available[i]) weights[i] = 0;
        else if (preference >= 1 && preference <= 3) weights[i] = preference == i+1 ? 3u : 1u;
    }
    return weights;
}

// HXF20/HXF21 only. Preserve the original integer draw bound as well as the
// proportions, since reducing the weights further would change replay results.
constexpr std::array<unsigned,3> legacyTierWeights(Source source, const std::array<bool,3>& available,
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
