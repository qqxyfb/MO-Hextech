#include "hex/core/CardSession.h"
#include <algorithm>
#include <stdexcept>
#include <tuple>

namespace hex {
CardSession::CardSession(Catalog rules, Match match)
    : rules_(std::make_shared<const Catalog>(std::move(rules))), match_(match), rng_(match.seed) {
    if (!rng_ || match.houses < 1 || match.houses > 8 || rules_->all().empty())
        throw std::invalid_argument("Invalid match or catalog");
    match_.extraTimeCards = std::clamp(match_.extraTimeCards, 0u, 9u);
    match_.buyRounds = std::clamp(match_.buyRounds, 0u, 4u);
    match_.initialRerolls = std::clamp(match_.initialRerolls, 0u, 10u);
    if (match.campaignFixed && !match.campaignSix() && (!match.campaign || match.campaignRounds.size()!=1 ||
        match.campaignRounds.front().empty() || match.campaignRounds.front().size()>3)) return;
    if (match.campaign) {
        // An unrecognised scenario, an AI seat or an ambiguous controller must never
        // fall through to the normal draft (including its time/tech/test channels).
        if (match.houses != 1 || match.aiMask || match.campaignId.empty() ||
            match.campaignId.size() > 512 || match.campaignId.find_first_of(" #\t\r\n") != Id::npos ||
            match.campaignRounds.empty() || (match.campaignRounds.size() > 3 && !match.campaignSix()) ||
            match.sides.size() != 1 || match.sides[0] < 0 || match.sides[0] > 3 ||
            match.factions.size() != 1 || match.factions[0].empty() ||
            match.subfactions.size() > 1) return;
        for (const auto& round : match.campaignRounds) {
            std::set<Id> unique;
            for (const auto& id : round)
                if (!rules_->all().count(id) || !unique.insert(id).second) return;
        }
        match_.extraTimeCards = match_.buyRounds = match_.initialRerolls = 0;
        match_.testMode = match_.legacyPurchases = false;
    }
    if (!match.disabled) {
        players_.resize(match.houses);
        for (House h = 0; h < players_.size(); ++h) {
            players_[h].rerolls = match_.initialRerolls;
            if (h < match.sides.size()) players_[h].side = match.sides[h];
            if (h < match.factions.size()) players_[h].faction = match.factions[h];
            if (h < match.subfactions.size()) players_[h].subfaction = match.subfactions[h];
        }
    }
    grantCache_.resize(players_.size());
}

void CardSession::resetCaches() const {
    grantCache_.clear();
    grantCache_.resize(players_.size());
    combatMemo_.clear();
    combatMemoVersion_ = 0;
}

CardSession::GrantCache& CardSession::cacheFor(House h) const {
    if (grantCache_.size() != players_.size()) grantCache_.resize(players_.size());
    auto& gc = grantCache_[h];
    const auto& gs = players_[h].grants;
    if (gc.version == grantsVersion_ && gc.cards.size() == gs.size()) return gc;

    gc.cards.clear();
    gc.superseded.clear();
    gc.weapons.clear();
    gc.limits.clear();
    gc.queries.clear();
    gc.effectFirst.fill(-1);
    gc.cards.reserve(gs.size());
    gc.superseded.reserve(gs.size());
    for (size_t i = 0; i < gs.size(); ++i) {
        const Card* c = &rules_->at(gs[i].card);
        gc.cards.push_back(c);
        gc.superseded.push_back(uint8_t{0});
        const size_t e = static_cast<size_t>(c->effect);
        if (e < gc.effectFirst.size() && gc.effectFirst[e] < 0) gc.effectFirst[e] = static_cast<int>(i);
    }
    for (size_t i = 0; i < gs.size(); ++i) {
        for (size_t j = 0; j < gs.size(); ++j) {
            const auto& reps = gc.cards[j]->replaces;
            if (std::find(reps.begin(), reps.end(), gs[i].card) != reps.end()) {
                gc.superseded[i] = 1;
                break;
            }
        }
    }
    gc.version = grantsVersion_;
    return gc;
}

const CardSession::GrantCache* CardSession::cachedForState(const HouseState& p) const {
    if (players_.empty()) return nullptr;
    const uintptr_t addr = reinterpret_cast<uintptr_t>(&p);
    const uintptr_t base = reinterpret_cast<uintptr_t>(players_.data());
    if (addr < base) return nullptr;
    const size_t delta = static_cast<size_t>(addr - base);
    const size_t span = players_.size() * sizeof(HouseState);
    if (delta >= span || delta % sizeof(HouseState) != 0) return nullptr;
    return &cacheFor(static_cast<House>(delta / sizeof(HouseState)));
}

// xorshift32 over nonzero states. Rejection removes the modulo bias.
unsigned CardSession::draw(unsigned bound) {
    constexpr Key maximum = 0xffffffffu;
    do {
        rng_ ^= rng_ << 13;
        rng_ ^= rng_ >> 17;
        rng_ ^= rng_ << 5;
    } while (rng_ > maximum - maximum % bound);
    return (rng_ - 1) % bound;
}

Report CardSession::step(const std::vector<Facts>& world, std::vector<Intent> commands) {
    Report out;
    if (players_.empty()) return out;
    if (world.size() != players_.size()) throw std::invalid_argument("Missing house facts");
    out.cashDelta.resize(players_.size());
    ++frame_;
    for (House h = 0; h < players_.size(); ++h) {
        tick(h, world[h], out);
        if (match_.campaign) {
            advanceCampaign(world[h]);
            continue;
        }
        if (!world[h].active) continue;
        acquire(h, world[h]);
    }
    std::stable_sort(commands.begin(), commands.end(), [](const Intent& a, const Intent& b) {
        return std::tie(a.house,a.sequence) < std::tie(b.house,b.sequence);
    });
    for (const auto& cmd : commands) out.results.emplace_back(cmd, execute(cmd,world,out));
    return out;
}

bool CardSession::owns(const HouseState& p, Effect effect) const {
    return grantOf(p, effect) != nullptr;
}

const Grant* CardSession::grantOf(const HouseState& p, Effect effect) const {
    if (const auto* gc = cachedForState(p)) {
        const size_t e = static_cast<size_t>(effect);
        if (e < gc->effectFirst.size()) {
            const int idx = gc->effectFirst[e];
            if (idx < 0) return nullptr;
            return &p.grants[static_cast<size_t>(idx)];
        }
    }
    for (const auto& g : p.grants)
        if (rules_->at(g.card).effect == effect) return &g;
    return nullptr;
}

const Params& CardSession::paramsOf(const HouseState&, const Grant& g) const {
    return rules_->at(g.card).base;
}

bool CardSession::revocable(Effect e) const { return effectSpec(e).revocable; }

bool CardSession::canRemove(const HouseState& p, const Grant& g) const {
    for (const auto& o : p.grants) {
        if (&o == &g) continue;
        const auto& oc = rules_->at(o.card);
        if (std::find(oc.replaces.begin(), oc.replaces.end(), g.card) != oc.replaces.end()) return false;
        if (std::find(oc.all.begin(), oc.all.end(), g.card) != oc.all.end()) return false;
        if (std::find(oc.any.begin(), oc.any.end(), g.card) != oc.any.end()) return false;
    }
    return true;
}

std::vector<Id> CardSession::choicesFor(House h,const Id& id,const Facts* facts) const {
    return targetsFor(players_.at(h),rules_->at(id).effect,facts);
}

bool CardSession::seatTargetActive(House seat, const std::vector<Facts>* world) const {
    if (seat >= players_.size()) return false;
    if (world) return seat < world->size() && (*world)[seat].active;
    return true; // 未提供世界快照的旧式单席位查询按席位存在处理；核心 step/execute 与实战面板均传入 world
}

std::vector<CrossChoice> CardSession::crossTargets(House viewer, Effect effect, const std::vector<Facts>* world) const {
    std::vector<CrossChoice> out;
    if (viewer >= players_.size()) return out;
    if (effect == Effect::FateGift) {
        for (House t = 0; t < players_.size(); ++t)
            if (t != viewer && seatTargetActive(t, world)) out.push_back({t, Id{}});
        return out;
    }
    if (effect != Effect::CardStrip && effect != Effect::CardStripRare) return out;
    for (House other = 0; other < players_.size(); ++other) {
        if (other == viewer || !seatTargetActive(other, world)) continue;
        const auto& grants = players_[other].grants;
        const auto shield = std::find_if(grants.begin(), grants.end(),
            [](const Grant& g) { return g.card == "HX_U_INT_02"; });
        if (shield != grants.end()) {
            out.push_back({other, shield->card});
            continue;
        }
        for (const auto& g : grants) {
            const auto& c = rules_->at(g.card);
            if (!revocable(c.effect)) continue;
            if (effect == Effect::CardStrip && c.rarity != Rarity::Common) continue;
            if (effect == Effect::CardStripRare && c.rarity != Rarity::Common && c.rarity != Rarity::Rare) continue;
            out.push_back({other, g.card});
        }
    }
    return out;
}

std::vector<CrossChoice> CardSession::crossChoicesFor(House h, const Id& id, const std::vector<Facts>* world) const {
    if (!rules_->all().count(id)) return {};
    return crossTargets(h, rules_->at(id).effect, world);
}

std::vector<Id> CardSession::targetsFor(const HouseState& p,Effect effect,const Facts* facts) const {
    std::vector<Id> result;
    if(effect==Effect::T4Trial && facts) return facts->t4Options;
    if(effect==Effect::CardCopy && facts) {
        for(const auto& id:facts->copyable) {
            if(!rules_->all().count(id)) continue;
            const auto& c=rules_->at(id);
            if(!copyableEffect(c.effect) || !freeChoiceAllowed(p,c,facts)) continue;
            if(std::find(result.begin(),result.end(),id)!=result.end()) continue;
            result.push_back(id);
        }
        return result;
    }
    if(effect==Effect::MirrorProtocol && facts) {
        for(const auto& id:facts->mirrorable) {
            if(!rules_->all().count(id)) continue;
            const auto& c=rules_->at(id);
            if(c.rarity==Rarity::Prismatic || !revocable(c.effect) ||
               c.effect==Effect::SuperweaponPrep || c.effect==Effect::SuperweaponResearch ||
               !freeChoiceAllowed(p,c,facts) || std::find(result.begin(),result.end(),id)!=result.end()) continue;
            result.push_back(id);
        }
        return result;
    }
    if(effect==Effect::CardRefine) {
        for(const auto& entry:rules_->all()) {
            const auto& c=entry.second;
            if(c.rarity!=Rarity::Common || !copyableEffect(c.effect)) continue;
            if(!freeChoiceAllowed(p,c,facts)) continue;
            result.push_back(c.id);
        }
        return result;
    }
    if(effect==Effect::FateReforge) {
        for(const auto& g:p.grants) {
            const auto& c=rules_->at(g.card);
            if(c.rarity!=Rarity::Common || !canRemove(p,g)) continue;
            HouseState probe=p;
            probe.grants.erase(std::remove_if(probe.grants.begin(),probe.grants.end(),
                [&](const Grant& x){return x.id==g.id;}),probe.grants.end());
            if(!commonGrantPool(probe,facts,g.card).empty()) result.push_back(g.card);
        }
        return result;
    }
    if (effect!=Effect::FateAscension && effect!=Effect::AllIn) return result;
    for (const auto& g:p.grants) {
        const auto& c=rules_->at(g.card);
        if (c.rarity==Rarity::Prismatic || (effect==Effect::FateAscension && c.rarity!=Rarity::Rare)) continue;
        if (revocable(c.effect) && canRemove(p,g) && !exchanges(p,effect,g,facts).empty())
            result.push_back(g.card);
    }
    return result;
}

bool CardSession::validTargets(const HouseState& p, const Card& c, const Intent& cmd, const Facts& facts, const std::vector<Facts>* world) const {
    switch(c.effect) {
    case Effect::CardStrip: case Effect::CardStripRare: {
        if (cmd.targetHouse < 0 || cmd.targets.size() != 1) return false;
        const auto choices = crossTargets(cmd.house, c.effect, world);
        return std::any_of(choices.begin(), choices.end(), [&](const CrossChoice& choice) {
            return choice.house == unsigned(cmd.targetHouse) && choice.card == cmd.targets.front();
        });
    }
    case Effect::FateGift:
        return cmd.targets.empty() && cmd.targetHouse >= 0 &&
               unsigned(cmd.targetHouse) != cmd.house && unsigned(cmd.targetHouse) < players_.size() &&
               seatTargetActive(unsigned(cmd.targetHouse), world);
    case Effect::FateReforge: case Effect::CardRefine:
    case Effect::FateAscension: case Effect::AllIn:
    case Effect::MirrorProtocol: case Effect::CardCopy: {
        if (cmd.targetHouse >= 0) return false;
        const auto options=targetsFor(p,c.effect,&facts);
        return cmd.targets.size()==1 && std::find(options.begin(),options.end(),cmd.targets.front())!=options.end();
    }
    case Effect::T4Trial:
        return cmd.targetHouse < 0 && cmd.targets.size()==1 && std::find(facts.t4Options.begin(),facts.t4Options.end(),cmd.targets[0])!=facts.t4Options.end();
    case Effect::ReverseEngineering: return cmd.targetHouse < 0 && !p.killedTypes.empty();
    default: return cmd.targets.empty() && cmd.targetHouse < 0;
    }
}

Result CardSession::validateBuy(House h, unsigned argument, const Facts& facts, std::int64_t cash) const {
    if (h >= players_.size()) return Result::NotActive;
    if (argument < 1 || argument > 3 || match_.buyRounds == 0) return Result::Invalid;
    const auto& p = players_[h];
    const unsigned tier = argument - 1;
    if (match_.buyRounds == 1) {
        const auto slot = static_cast<Source>(unsigned(Source::Buy1) + tier);
        if (p.used & (1u << unsigned(slot))) return Result::Used;
        if (!match_.legacyPurchases && argument > 1 &&
            !(p.used & (1u << (unsigned(Source::Buy1) + argument - 2)))) return Result::Sequence;
        if (frame_ < p.buyAfter) return Result::Cooldown;
        if (!match_.legacyPurchases && !facts.nodes[tier]) return Result::MissingTech;
        if (cash < buyCost(tier, match_.legacyPurchases)) return Result::NoFunds;
        return Result::Ok;
    }
    if (p.buyCompletedRounds >= match_.buyRounds) return Result::Used;
    const unsigned expected = p.buyRoundProgress + 1;
    if (argument < expected) return Result::Used;
    if (argument > expected) return Result::Sequence;
    if (frame_ < p.buyAfter) return Result::Cooldown;
    if (!facts.nodes[tier]) return Result::MissingTech;
    if (cash < buyCost(tier, match_.legacyPurchases)) return Result::NoFunds;
    return Result::Ok;
}

Result CardSession::execute(const Intent& c, const std::vector<Facts>& world, Report& out) {
    if (c.house >= players_.size() || !world[c.house].active) return Result::NotActive;
    auto& p = players_[c.house];
    if (c.sequence <= p.lastSequence) return Result::Duplicate;
    if (match_.campaign) {
        if (c.sequence != p.lastSequence + 1) return Result::Sequence;
        const auto result = executeCampaign(c, world[c.house], out);
        if (result == Result::Ok) p.lastSequence = c.sequence;
        return result;
    }
    p.lastSequence = c.sequence;
    const Facts& facts = world[c.house];
    if (c.op != Operation::Pick && c.targetHouse != -1) return Result::Invalid;
#ifdef HEX_TEST_INPUT
    if (c.op == Operation::BenchGrant) {
        if (!match_.testMode || c.argument != 0 || c.targets.empty() ||
            c.targetX != -1 || c.targetY != -1) return Result::Invalid;
        const Intent emptyTarget{};
        for (const auto& id : c.targets) {
            if (!rules_->all().count(id)) continue;
            const auto& card = rules_->at(id);
            if (!validTargets(p, card, emptyTarget, facts)) continue;
            try { grantCard(c.house, id, emptyTarget, facts, out); } catch (...) {}
        }
        return Result::Ok;
    }
#endif
    if(c.op==Operation::Test) {
        if(!match_.testMode || c.argument || !c.targets.empty() || c.targetX!=-1 || c.targetY!=-1 || (match_.aiMask & (1u<<c.house))) return Result::Invalid;
        if(p.used & TestUsed) return Result::Used;
        p.used|=TestUsed;
        for(unsigned i=0;i<30;++i) p.queue.push_back({nextToken_++,Source::Test,Rarity(i%3),c.house});
        p.rerolls += 60; // 测试 +30 同时追加 60 次重选机会（与初始重选余额叠加）
        return Result::Ok;
    }
    if (c.op == Operation::Buy) {
        const Result check = validateBuy(c.house, c.argument, facts, world[c.house].balance + out.cashDelta[c.house]);
        if (check != Result::Ok) return check;
        const unsigned tier = c.argument - 1;
        const int cost = buyCost(tier, match_.legacyPurchases);
        if (match_.buyRounds == 1) issue(c.house, static_cast<Source>(unsigned(Source::Buy1) + tier));
        else issueMultiRoundBuy(c.house, tier);
        out.cashDelta[c.house] -= cost;
        p.buyAfter = frame_ + 900;
        return Result::Ok;
    }
    if (c.op == Operation::Gift) {
        auto dest = c.argument;
        if (dest >= players_.size() || dest == c.house || !world[dest].active ||
            world[dest].team < 0 || world[dest].team != world[c.house].team) return Result::Invalid;
        auto& receiver = players_[dest];
        if (p.sent || receiver.received) return Result::Used;
        auto it = std::find_if(p.queue.begin(),p.queue.end(),[&](const Token& t){return t.id == c.token;});
        if (it == p.queue.end() || it->origin != c.house || it->rarity == Rarity::Prismatic ||
            it->source == Source::Relief || it->source == Source::Supply || it->source == Source::Test ||
            it->source == Source::FateGift ||
            (it == p.queue.begin() && p.offer.version)) return Result::Invalid;
        receiver.queue.push_back(*it);
        p.queue.erase(it);
        p.sent = receiver.received = true;
        repairHand(p, &facts, &world);
        return Result::Ok;
    }
    if (c.op == Operation::Activate) {
        if (c.argument < 1 || c.argument > 3) return Result::Invalid;
        if ((c.targetX == -1) != (c.targetY == -1) ||
            c.targetX < -1 || c.targetX > 511 || c.targetY < -1 || c.targetY > 511) return Result::Invalid;
        std::vector<const Card*> active;
        for (const auto& g : p.grants) {
            const auto& card = rules_->at(g.card);
            if (!card.activeSkill.empty()) active.push_back(&card);
        }
        std::sort(active.begin(), active.end(), [](const Card* a, const Card* b){ return a->id < b->id; });
        if (c.argument > active.size()) return Result::Invalid;
        const auto& card = *active[c.argument - 1];
        if(card.activeSkill=="ReverseSync" && (c.targetX<0 || !facts.fielded.count(
            "!reverse."+std::to_string(c.targetX)+"."+std::to_string(c.targetY)))) return Result::Invalid;
        auto it = p.skillReady.find(card.id);
        if (it != p.skillReady.end() && frame_ < it->second) return Result::Cooldown;
        p.skillReady[card.id] = frame_ + card.activeCooldown;
        out.events.push_back({c.house, "ActiveSkill", c.targetX, c.targetY, 0, 1, 0, frame_, card.activeSkill});
        return Result::Ok;
    }
    if (c.op == Operation::Return) {
        if (!p.altActive || p.queue.empty() || c.token != p.queue.front().id || c.version != p.offer.version)
            return Result::Stale;
        p.offer = p.savedOffer;
        p.savedOffer = {};
        p.altActive = false;
        for (auto& id : p.offer.choices) if (id == "HX_U_STR_21") id.clear();
        repairHand(p, &facts, &world);
        p.offer.version = ++p.offerSerial;
        return Result::Ok;
    }
    if (p.queue.empty() || c.token != p.queue.front().id || p.offer.version != c.version)
        return Result::Stale;
    if (c.op == Operation::Open && !p.offer.version) {
        fill(p,false,&facts,{},&world);
        return Result::Ok;
    }
    if (!p.offer.version) return Result::Invalid;
    if (c.op == Operation::Lock) {
        if (c.argument >= p.offer.choices.size() || c.argument >= 4 ||
            p.offer.locked.size() != p.offer.choices.size() ||
            !c.targets.empty() || c.targetX != -1 || c.targetY != -1) return Result::Invalid;
        p.offer.locked[c.argument] = !p.offer.locked[c.argument];
        return Result::Ok;
    }
    if (c.op == Operation::Reroll) {
        if (c.argument != 0 || p.offer.locked.size() != p.offer.choices.size() ||
            p.offer.rarities.size() != p.offer.choices.size() ||
            !c.targets.empty() || c.targetX != -1 || c.targetY != -1) return Result::Invalid;
        bool anyUnlocked = false;
        for (bool l : p.offer.locked) if (!l) anyUnlocked = true;
        if (!anyUnlocked) return Result::Invalid; // 全部锁定时拒绝且不扣次数/金钱
        const bool paid = (p.rerolls == 0);
        std::int64_t cost = 0;
        if (paid) {
            cost = rules_->paidRerollCost(p.paidRerolls);
            if (facts.balance + out.cashDelta[c.house] < cost) return Result::NoFunds;
        }
        std::set<Id> extraExcluded;
        for (size_t i = 0; i < p.offer.choices.size(); ++i) {
            if (p.offer.locked[i]) continue;
            if (!p.offer.choices[i].empty()) extraExcluded.insert(p.offer.choices[i]);
            p.offer.choices[i].clear();
        }
        fill(p, false, &facts, extraExcluded, &world);
        if (paid) {
            out.cashDelta[c.house] -= cost;
            ++p.paidRerolls;
        } else {
            --p.rerolls;
        }
        return Result::Ok;
    }
    if (c.op != Operation::Pick || c.argument >= p.offer.choices.size()) return Result::Invalid;
    const auto& id = p.offer.choices[c.argument];
    if (rules_->all().count(id)) {
        if (c.targetX != -1 || c.targetY != -1) return Result::Invalid; // 普通卡禁止携带目标地格
        const auto& card = rules_->at(id);
        if (!legal(p, card, &facts, &world)) {
            repairHand(p, &facts, &world);
            return Result::Stale;
        }
        if (card.effect == Effect::ChosenOne) {
            if (!c.targets.empty() || c.targetHouse != -1) return Result::Invalid;
            p.chosenUsed = true;
            p.savedOffer = p.offer;
            p.altActive = true;
            p.offer = Offer{};
            fill(p, false, &facts, {}, &world);
            return Result::Ok;
        }
        if (!validTargets(p, card, c, facts, &world)) return Result::Invalid;
        grantCard(c.house, id, c, facts, out);
    } else {
        if (!c.targets.empty() || c.targetHouse != -1 || (c.targetX == -1) != (c.targetY == -1)) return Result::Invalid;
        activateTactic(c.house, id);
    }
    p.queue.pop_front();
    p.offer = {};
    p.savedOffer = {};
    p.altActive = false;
    return Result::Ok;
}
} // namespace hex
