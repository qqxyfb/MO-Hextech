#pragma once
#include <cstdint>
#include <istream>
#include <map>
#include <string>
#include <vector>

namespace hex {
using Id = std::string;
enum class Rarity { Common, Rare, Prismatic };
enum class Effect {
    Allowance, Discount, InfantryHealth, VehicleHealth, Intuition,
    Blitz, Heavy, Mantis, Debt, Bonds, Immortal, Master
};

struct Card {
    Id id;
    std::string name;
    Rarity rarity{};
    Effect effect{};
    int weight = 100;
    bool early = false;
    Id group, branch, evolves;
    std::vector<Id> all, any;
};

class Catalog {
public:
    // The first slice accepts only the Universal pool and registered handlers.
    static Catalog parse(std::istream& ini);
    const std::map<Id, Card>& all() const { return cards_; }
    const Card& at(const Id& id) const { return cards_.at(id); }
    std::uint32_t fingerprint() const { return fingerprint_; }
private:
    std::map<Id, Card> cards_;
    std::uint32_t fingerprint_ = 0;
};
} // namespace hex
