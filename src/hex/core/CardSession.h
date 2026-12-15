#pragma once
#include "hex/catalog/Catalog.h"
#include <array>
#include <deque>
#include <memory>
#include <set>

namespace hex {
using Frame = std::int64_t;
using Key = std::uint32_t;
using House = std::uint32_t;
constexpr Frame TicksPerSecond = 15;
enum class Source { Initial, Time1, Time2, Time3, N1, N2, N3, Buy1, Buy2, Buy3, Relief };
enum class Operation { Open, Reroll, Pick, Buy, Gift };
enum class Result { Ok, Duplicate, NotActive, Invalid, Stale, NoFunds, Cooldown, Used };
enum class Category { Infantry, Vehicle, Other };

struct Token {
    Key id;
    Source source;
    Rarity rarity;
    House origin;
};
struct Grant {
    Key id;
    Id card;
    Frame start;
};
struct Offer {
    Key version = 0;
    std::vector<Id> choices;
};
struct HouseState {
    Key lastSequence = 0;
    unsigned used = 0;
    Frame buyAfter = 0;
    std::array<Frame,3> since{{-1,-1,-1}};
    bool flexUsed = false, sent = false, received = false;
    unsigned rerolls = 2;
    std::deque<Token> queue;
    Offer offer;
    std::vector<Grant> grants;
    std::vector<Frame> debtExpiry;
    Id previousTactic;
};
struct Intent {
    House house;
    Key sequence;
    Operation op;
    Key token = 0, version = 0;
    unsigned argument = 0; // Buy 1..3, Pick zero-based index, Gift destination
};
struct Loss {
    bool building = false;
    int maximumHealth = 0, paid = 0;
    int x = 0, y = 0;
};
struct Facts {
    bool active = true;
    int team = -1;
    std::int64_t balance = 0;
    std::array<bool,3> nodes{}; // validated instances after ownership and destruction
    bool initialBaseKilled = false;
    std::vector<Loss> losses; // eligible losses only, once per object
};
struct Match {
    std::uint32_t seed = 1;
    unsigned houses = 1;
    bool noBases = false, infantryOnly = false;
    bool campaign = false, disabled = false;
};
struct Repair { House house; int x, y, radius, amount; };
struct Recon { House house; int sector, radius, frames; }; // -1 = start cell
struct Report {
    std::vector<std::pair<Intent,Result>> results;
    std::vector<std::int64_t> cashDelta;
    std::vector<Repair> repairs;
    std::vector<Recon> recon;
};
struct Stats {
    int priceBP = 10000, healthBP = 10000, speedBP = 10000, firepowerBP = 10000;
    std::int64_t price(int base) const { return std::int64_t(base) * priceBP / 10000; }
};

class CardSession {
public:
    CardSession(Catalog rules, Match match);
    // One complete simulation frame per call. Caller owns native cash/units.
    Report step(const std::vector<Facts>& world, std::vector<Intent> commands = {});
    Frame frame() const { return frame_; }
    const HouseState& view(House h) const { return players_.at(h); }
    bool enabled() const { return !players_.empty(); }
    Stats query(House h, Category category) const;
    std::string save() const;
    bool restore(const std::string& bytes);
private:
    std::shared_ptr<const Catalog> rules_;
    Match match_;
    std::vector<HouseState> players_;
    Frame frame_ = -1;
    Key nextToken_ = 1, nextGrant_ = 1, rng_;
    unsigned draw(unsigned bound);
    bool owns(const HouseState&, Effect) const;
    bool legal(const HouseState&, const Card&) const;
    void issue(House, Source);
    void acquire(House, const Facts&);
    void fill(HouseState&, bool refresh);
    void repairHand(HouseState&);
    Result execute(const Intent&, const std::vector<Facts>&, Report&);
    void activate(House, const Id&, Report&);
    void tick(House, const Facts&, Report&);
    bool validState() const;
};
} // namespace hex
