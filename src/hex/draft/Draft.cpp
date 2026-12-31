#include "hex/core/CardSession.h"
#include "hex/integration/CampaignSix.h"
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
int poolTier(const Card& c) {
    if (c.pool.rfind("SubFaction:", 0) == 0) return 3; // 专属阵营
    if (c.pool.rfind("Faction:", 0) == 0) return 2;    // 阵营通用
    return 1;                                           // 通用
}
struct DraftWeights {
    unsigned successor, nonSuccessor;
    unsigned universal, faction, subfaction;
};
// 按令牌来源选择分层权重；未列出的来源保持默认 后置3:非后置2、通用1:阵营2:专属3。
DraftWeights draftWeights(Source source) {
    switch(source) {
    case Source::Initial: return {3, 2, 1, 1, 1};
    case Source::Buy1: case Source::Buy2: case Source::Buy3: case Source::BuyRepeat:
        return {1, 1, 1, 1, 1};
    case Source::Relief: return {1, 2, 3, 2, 1};
    default: return {3, 2, 1, 2, 3};
    }
}
} // namespace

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
    std::array<std::vector<const Card*>,3> pools;
    for (const auto& entry : rules_->all()) {
        auto& c = entry.second;
        if (ai && !effectSpec(c.effect).ai) continue;
        if (!legal(p,c,facts,world)) continue;
        pools[unsigned(c.rarity)].push_back(&c);
    }
    const DraftWeights weights = draftWeights(token.source);
    auto tierWeightOf=[&](int tier) {
        return tier==1?weights.universal:tier==2?weights.faction:weights.subfaction;
    };
    for (unsigned slot = 0; slot < width; ++slot) {
        if (slot >= assigned) offer.rarities[slot] = rollSlotRarity(p,token.rarity,slot);
        auto& choice = offer.choices[slot];
        if (!choice.empty()) continue;
        const unsigned sr = unsigned(offer.rarities[slot]);
        std::vector<const Card*> cands;
        for (const Card* c : pools[sr]) if (!formalExcluded.count(c->id)) cands.push_back(c);
        const bool early = token.source == Source::Initial &&
            std::any_of(cands.begin(),cands.end(),[](auto c){return c->early;});
        // 分层抽签：先按来源权重选 后置卡/非后置卡，再按来源权重选 通用/阵营通用/专属，档位内均分。
        std::array<std::array<std::vector<const Card*>,4>,2> buckets{};
        for (const Card* c : cands) {
            if (early && !c->early && c->pool == "Universal") continue;
            buckets[successorOfHeld(*c,p) ? 1 : 0][poolTier(*c)].push_back(c);
        }
        auto nonEmpty=[&](int group) {
            return !buckets[group][1].empty() || !buckets[group][2].empty() || !buckets[group][3].empty();
        };
        if (nonEmpty(0) || nonEmpty(1)) {
            int group = 0;
            if (nonEmpty(0) && nonEmpty(1))
                group = draw(weights.successor + weights.nonSuccessor) < weights.successor ? 1 : 0;
            else group = nonEmpty(1) ? 1 : 0;
            unsigned tierWeight = 0;
            for (int tier = 1; tier <= 3; ++tier)
                if (!buckets[group][tier].empty()) tierWeight += tierWeightOf(tier);
            unsigned roll = draw(tierWeight);
            int tier = 1;
            unsigned cumulative = 0;
            for (int candidate = 3; candidate >= 1; --candidate) {
                if (buckets[group][candidate].empty()) continue;
                cumulative += tierWeightOf(candidate);
                if (roll < cumulative) { tier = candidate; break; }
            }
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

// The scenario adapter supplies current ownership and paid production facts.
// A snapshot rechecks the static rule chain only; the next playable frame
// repairs stale dynamic choices without rerolling a valid saved hand.
bool CardSession::campaignCard(const HouseState& p, unsigned round, const Id& id, const Facts* facts) const {
    if (!round || round > match_.campaignRounds.size() ||
        (facts && !facts->campaignEligible.count(id))) return false;
    const bool six=match_.campaignSix();
    if(six && campaignReserve(id,round)) return true;
    const auto& allowed = match_.campaignRounds[round - 1];
    if (std::find(allowed.begin(), allowed.end(), id) == allowed.end()) return false;
    const auto& c = rules_->at(id);
    const bool allowRare = match_.campaignFixed || round == 3;
    const bool pilot=!match_.campaignFixed && (six || match_.campaignRounds.size()==3) &&
                     match_.campaignId.rfind("AREDDAWN.MAP/",0)==0;
    const bool crush=((pilot && round==(six?6u:3u)) || (six && match_.campaignFixed && p.side==3)) &&
        id=="HX_U_STR_24" && c.effect==Effect::CrushImmunity;
    if(six) {
        if(!campaign::sixSupported(id) || c.rarity!=campaignTier(round)) return false;
    } else if (c.rarity != Rarity::Common && !(allowRare && c.rarity == Rarity::Rare) && !crush) return false;
    // Only passive effects with supported campaign state. An edited list
    // cannot opt back into a second award, unlocks, status effects or targeting.
    switch (c.effect) {
    case Effect::Data: case Effect::OrePrice: case Effect::StreakTime:
    case Effect::StreakCost: case Effect::InfantryDiscount: case Effect::Discount:
    case Effect::ProductionTime: case Effect::DefenseTime: case Effect::PowerSaving:
    case Effect::AntiInfantryAmmo: case Effect::AntiArmorAmmo:
    case Effect::InfantryHealth: case Effect::VehicleHealth:
        break;
    case Effect::MedicalProtocol: case Effect::NanoRepair: case Effect::Heavy:
    case Effect::AircraftHealth: case Effect::EliteConscription: case Effect::LogisticsEngine:
    case Effect::TotalMobilization: case Effect::SteelTorrent: case Effect::BatchProduction:
        if(!six) return false;
        break;
    case Effect::CrushImmunity:
        if (!crush) return false;
        break;
    default: return false;
    }
    if (!c.activeSkill.empty() || !c.unlockCards.empty() || !c.unlockModels.empty() ||
        !c.requiresBuildable.empty() || c.auraRadius || c.cryo.active() ||
        !c.onHitFieldKind.empty() || !c.onHitStatus.empty() || !c.completeFieldKind.empty() ||
        !c.completePassengers.empty() || c.completeVeteran ||
        (c.veteranUnits && !(pilot && round>=2 && id=="HX_A_INF_03")) ||
        (!c.completeUpgrade.empty() && !(pilot && round>=2 && id=="HX_A_BLD_01" &&
                                         c.completeUpgrade=="GAPOWRUP")) ||
        c.radarFull || c.radarImmune) return false;
    return poolAllows(p, c) && legal(p, c, facts);
}

std::vector<Id> CardSession::campaignAlternatives(const Facts& facts) const {
    std::vector<Id> result;
    const auto round = campaignRound();
    if (!round) return result;
    const auto& p = players_[0];
    const auto& hand = p.offer.choices;
    for (const auto& id : match_.campaignRounds[round - 1]) {
        if (std::find(hand.begin(), hand.end(), id) == hand.end() &&
            campaignCard(p, round, id, &facts)) result.push_back(id);
    }
    if(match_.campaignSix()) for(const auto& id:facts.campaignEligible) {
        if(campaignReserve(id,round) && std::find(hand.begin(),hand.end(),id)==hand.end())
            result.push_back(id);
    }
    return result;
}

bool CardSession::campaignCanReroll(const Facts& facts) const {
    if (match_.campaignFixed && !match_.campaignSix()) return false;
    const auto round = campaignRound();
    if (!round || !facts.active || !facts.campaignPlayable || facts.campaignEnded ||
        (facts.campaignSkip & (1u << (round - 1)))) return false;
    const auto& p = players_[0];
    if(match_.campaignSix() && p.offer.choices.size()==3 &&
       std::none_of(p.offer.choices.begin(),p.offer.choices.end(),[&](const Id& id){return campaignReserve(id,round);})) {
        const auto alternatives=campaignAlternatives(facts);
        if(std::none_of(alternatives.begin(),alternatives.end(),[&](const Id& id){return !campaignReserve(id,round);})) return false;
    }
    return !p.queue.empty() && p.rerolls &&
        std::all_of(p.offer.choices.begin(), p.offer.choices.end(),
            [&](const Id& id) { return campaignCard(p, round, id, &facts); }) &&
        !campaignAlternatives(facts).empty();
}

// Each entitlement is independent of offer width. Only a successful pick
// consumes it. Keep legal slots stable across frames and cold restores.
void CardSession::dealSix(const Facts& facts,bool reroll) {
    auto& p=players_[0];
    const auto round=campaignRound();
    const auto tier=campaignTier(round);
    auto& offer=p.offer;
    const auto& old=offer.choices;
    auto pool=campaignAlternatives(facts);
    std::vector<Id> keep;
    for(const auto& id:old) if(campaignCard(p,round,id,&facts)) keep.push_back(id);
    const bool first=p.queue.empty();
    auto reserve=[&](const Id& id){return campaignReserve(id,round);};
    if(!first && !reroll && keep.size()==old.size()) {
        // During the same hand, reinforcements may unlock a named card.
        // Fill a gap or replace a reserve, never reshuffle an intact hand.
        const bool upgrade=std::any_of(old.begin(),old.end(),reserve) &&
            std::any_of(pool.begin(),pool.end(),[&](const Id& id){return !reserve(id);});
        if(pool.empty()) return;
        if(old.size()==3 && !upgrade) {
            // A fresh legal successor can arrive after the hand was
            // displayed. Reserve one slot, but respect an explicit reroll.
            if(p.grants.empty() || (campaign_.rerolled & (1u<<(round-1)))) return;
            const auto& last=p.grants.back().card;
            const auto follows=[&](const Id& id) {
                if(reserve(id)) return false;
                const auto& c=rules_->at(id);
                return std::find(c.all.begin(),c.all.end(),last)!=c.all.end() ||
                       std::find(c.any.begin(),c.any.end(),last)!=c.any.end();
            };
            if(std::any_of(keep.begin(),keep.end(),follows) ||
               std::none_of(pool.begin(),pool.end(),follows)) return;
            keep.pop_back();
        }
    }
    if(pool.empty() && keep.empty()) {
        p.queue.clear(); offer={}; p.rerolls=0; nextToken_=round;
        return;
    }
    // Guarantee a successor of the most recently chosen root where legal.
    // Foehn favors general cards. Both priorities are subordinate to concrete
    // eligibility, prerequisites and exclusions, including on a reroll.
    const bool foehn=p.side==3;
    const auto rank=[&](const Id& id) {
        if(reserve(id)) return 100;
        const auto& c=rules_->at(id);
        int n=0;
        for(auto it=p.grants.rbegin();it!=p.grants.rend();++it,++n)
            if(std::find(c.all.begin(),c.all.end(),it->card)!=c.all.end() ||
               std::find(c.any.begin(),c.any.end(),it->card)!=c.any.end()) return n;
        if(campaign::lineage(id)) return 10;
        const bool general=id.rfind("HX_U_",0)==0;
        if(foehn) return general?20:30;
        if(id=="HX_US_ARM_01" || id=="HX_US_ARM_02" || id=="HX_A_IFV_01" || id=="HX_A_IFV_02") return 15;
        return 20;
    };
    if(first || reroll) {
        for(unsigned n=unsigned(pool.size());n>1;--n) std::swap(pool[n-1],pool[draw(n)]);
    }
    std::stable_sort(pool.begin(),pool.end(),[&](const Id& a,const Id& b){return rank(a)<rank(b);});
    if(foehn && pool.size()>3 && (first || reroll)) {
        auto named=[&](const Id& id){return !reserve(id) && id.rfind("HX_U_",0)!=0;};
        const auto it=std::find_if(pool.begin(),pool.end(),named);
        if(it!=pool.end() && it>pool.begin()+2) std::iter_swap(pool.begin()+2,it);
    }
    std::vector<Id> next;
    auto append=[&](const std::vector<Id>& ids,bool filler){
        for(const auto& id:ids) if(next.size()<3 && reserve(id)==filler) next.push_back(id);
    };
    if(!reroll) append(keep,false);
    append(pool,false);
    if(reroll) append(keep,false);
    if(!reroll) append(keep,true);
    append(pool,true);
    if(reroll) append(keep,true);
    if(next==old) return;
    if(first) {
        p.queue.push_back({round,Source::Campaign,tier,0});
        nextToken_=round+1;
        p.rerolls=(campaign_.rerolled & (1u<<(round-1))) ? 0u : match_.campaignRerolls(round);
    }
    offer.choices=std::move(next);
    offer.rarities.assign(offer.choices.size(),tier);
    offer.locked.assign(offer.choices.size(),false);
    offer.version=++p.offerSerial;
}

void CardSession::campaignDeal(const Facts& facts, bool reroll) {
    if(match_.campaignSix()) {dealSix(facts,reroll);return;}
    auto& p = players_[0];
    auto& hand = p.offer.choices;
    // A fixed hand is the ordered intersection of its one whitelist and
    // the live permissions. Rebuild once for removals and additions together
    // so a middle insertion invalidates old clicks without advancing RNG.
    if (match_.campaignFixed) hand.clear();
    auto pool = campaignAlternatives(facts);
    const auto round = campaignRound();
    const bool repair = !reroll && !hand.empty();
    if (reroll) {
        // Availability can grow after a one/two-card deal. Keep enough of the old
        // choices to reach the maximum legal width after the new draws.
        const size_t newCount = std::min<size_t>(3, pool.size());
        if (hand.size() < 3) hand.insert(hand.begin(), newCount, Id{});
    }
    if (!repair) hand.resize(3);
    for (auto& id : hand) {
        if (repair && campaignCard(p, round, id, &facts)) continue;
        if (pool.empty()) {
            if (!reroll) id.clear();
            continue;
        }
        // A repair is deterministic, even on a frame containing a stale click.
        const auto index = match_.campaignFixed || repair || pool.size() == 1 ? 0u : draw(unsigned(pool.size()));
        id = pool[index];
        pool.erase(pool.begin() + index);
    }
    hand.erase(std::remove(hand.begin(), hand.end(), Id{}), hand.end());
    if (hand.empty()) return;
    p.offer.rarities.clear();
    for (const auto& id : hand) p.offer.rarities.push_back(rules_->at(id).rarity);
    p.offer.locked.assign(hand.size(), false);
    p.offer.version = ++p.offerSerial;
}

Result CardSession::executeCampaign(const Intent& cmd, const Facts& facts, Report& out) {
    if (!facts.campaignPlayable || facts.campaignEnded) return Result::NotActive;
    if ((cmd.op != Operation::Pick && cmd.op != Operation::Reroll && cmd.op != Operation::Decline) ||
        !cmd.targets.empty() || cmd.targetX != -1 || cmd.targetY != -1 || cmd.targetHouse != -1 ||
        (cmd.op != Operation::Pick && cmd.argument)) return Result::Invalid;
    auto& p = players_[0];
    if (p.queue.empty() || p.queue.front().id != cmd.token || p.offer.version != cmd.version)
        return Result::Stale;
    if (cmd.op == Operation::Reroll) {
        if (!campaignCanReroll(facts)) return Result::Invalid;
        const auto before=p.offer.version;
        campaignDeal(facts, true);
        if(match_.campaignSix() && p.offer.version==before) return Result::Invalid;
        campaign_.rerolled |= 1u << (campaignRound() - 1);
        --p.rerolls;
    } else if (cmd.op == Operation::Decline) {
        if (match_.campaignSix() || p.offer.choices.size() != 1) return Result::Invalid;
        finishCampaign(campaign_.declined);
    } else {
        if (cmd.argument >= p.offer.choices.size()) return Result::Invalid;
        const auto& id = p.offer.choices[cmd.argument];
        if (!campaignCard(p, campaignRound(), id, &facts)) return Result::Stale;
        if(match_.campaignSix() && campaignReserve(id,campaignRound())) {
            p.campaignTactics.push_back({campaignRound(),id,frame_});
            activateTactic(0,id);
        } else grantCard(0, id, cmd, facts, out);
        finishCampaign(campaign_.picked);
    }
    return Result::Ok;
}
} // namespace hex
