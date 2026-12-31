#include "hex/core/CardSession.h"
#include "hex/integration/RuntimeRules.h"
#include <algorithm>
#include <stdexcept>

namespace hex {

namespace {
bool sameProductTags(const ProductTags& a, const ProductTags& b) {
    return a.ace == b.ace && a.epic == b.epic && a.flying == b.flying &&
           a.logistics == b.logistics && a.nonCombat == b.nonCombat &&
           a.factories == b.factories && a.multipleBP == b.multipleBP && a.traits == b.traits;
}

template <class Vec, class Pred, class Make>
const typename Vec::value_type& memoHit(Vec& v, size_t capacity, Pred match, Make make) {
    for (size_t i = 0; i < v.size(); ++i) {
        if (match(v[i])) {
            if (i != 0) std::swap(v[i], v[0]);
            return v[0];
        }
    }
    if (v.size() >= capacity) v.resize(capacity - 1);
    v.push_back(make());
    std::swap(v[0], v.back());
    return v[0];
}
} // namespace

// Preflight the entire exchange against the post-removal state. No RNG, cash
// or inventory changes unless a complete replacement can actually be granted.
CardSession::Exchanges CardSession::exchanges(const HouseState& p,Effect effect,const Grant& lost,const Facts* facts) const {
    const bool ascend=effect==Effect::FateAscension;
    const auto rarity=ascend?Rarity::Prismatic:rules_->at(lost.card).rarity;
    HouseState probe=p;
    probe.grants.erase(std::remove_if(probe.grants.begin(),probe.grants.end(),
        [&](const Grant& g){return g.id==lost.id;}),probe.grants.end());
    std::vector<Id> pool;
    for (const auto& entry:rules_->all()) {
        const auto& c=entry.second;
        if (c.deferred || c.rarity!=rarity || c.id==lost.card || effectSpec(c.effect).exchangeExcluded) continue;
        if (freeChoiceAllowed(probe,c,facts)) pool.push_back(c.id);
    }
    Exchanges result;
    for (size_t i=0;i<pool.size();++i) {
        if (ascend) {result.push_back({pool[i]});continue;}
        probe.grants.push_back({0,pool[i],frame_});
        for (size_t j=i+1;j<pool.size();++j)
            if (freeChoiceAllowed(probe,rules_->at(pool[j]),facts)) result.push_back({pool[i],pool[j]});
        probe.grants.pop_back();
    }
    return result;
}

int Stats::ammoPercent(bool vsInfantry,int originalBP) const {
    const auto& pr=vsInfantry?infantryAmmo:armorAmmo;
    if(originalBP<=0 || !(vsInfantry?antiInfantry:antiArmor)) return 100;
    return originalBP>5000 ? pr.v1 : originalBP>=2000 ? pr.v2 : pr.v3;
}
int Stats::ammoBP(bool vsInfantry,int originalBP) const {
    return int(std::int64_t(originalBP)*ammoPercent(vsInfantry,originalBP)/100);
}

Stats CardSession::query(House h, Category category,const Id& model,const ProductionRun* run,const ProductTags& tags) const {
    if (players_.empty() || (match_.campaign && h >= players_.size())) return Stats{};
    const auto& p = players_.at(h);
    auto& gc = cacheFor(h);
    const bool hasRun = run != nullptr;
    const bool checkFrame = gc.effectFirst[static_cast<size_t>(Effect::Bonds)] >= 0;
    const bool checkDebt = gc.effectFirst[static_cast<size_t>(Effect::Debt)] >= 0;
    const Stats value = memoHit(gc.queries, 64,
        [&](const QueryMemo& e) {
            if (e.category != category || e.model != model || e.hasRun != hasRun) return false;
            if (hasRun) {
                if (e.runModel != run->model || e.runCompleted != run->completed || e.runBatch != run->batch) return false;
            } else if (e.streak != p.streak || e.streakType != p.streakType || e.batchReady != p.batchReady) {
                return false;
            }
            if (checkFrame && e.frame != frame_) return false;
            if (checkDebt && e.debtCount != p.debtExpiry.size()) return false;
            return sameProductTags(e.tags, tags);
        },
        [&]() {
            QueryMemo m;
            m.category = category;
            m.model = model;
            m.hasRun = hasRun;
            if (hasRun) {
                m.runModel = run->model;
                m.runCompleted = run->completed;
                m.runBatch = run->batch;
            }
            m.streakType = p.streakType;
            m.streak = p.streak;
            m.batchReady = p.batchReady;
            m.debtCount = p.debtExpiry.size();
            m.frame = frame_;
            m.tags = tags;
            const auto queryTraits = productTraits(category, tags);
            m.value = queryUncached(h, category, model, run, tags, queryTraits, gc);
            return m;
        }).value;
    return value;
}

Stats CardSession::campaignQuote(Category category,const Id& model,const ProductionRun& run,
                                 const ProductTags& tags,unsigned grantMask) const {
    if (!match_.campaign || players_.size()!=1 || !grantMask || model.empty()) return {};
    const auto count=players_[0].grants.size();
    if (count>=32 || grantMask >> count) return {};
    if (grantMask==(1u<<count)-1) return query(0,category,model,&run,tags);
    // Per-card campaign permissions and the grant prefix at order start are
    // not part of the ordinary memo key. Never memoize a filtered projection.
    return queryUncached(0,category,model,&run,tags,productTraits(category,tags),cacheFor(0),grantMask);
}

Stats CardSession::queryUncached(House h, Category category,const Id& model,const ProductionRun* run,
                                 const ProductTags& tags,const std::vector<Id>& queryTraits,
                                 const GrantCache& gc,unsigned grantMask) const {
    Stats s;
    const auto& p = players_[h];
    int64_t priceBP = 10000, timeBP = 10000, powerBP = 10000, cdBP = 10000, superCdBP = 10000, incomeBP = 10000;
    int64_t genericOreBP = 10000;
    int healthAdd = 0, fireAdd = 0, speedAdd = 0, vision = 0;
    auto mul = [](int64_t& acc, int factorBP) { acc = acc * factorBP / 10000; };
    const bool product=category==Category::Vehicle || category==Category::Aircraft || category==Category::Infantry;
    const bool matches=product && !model.empty() && model==(run?run->model:p.streakType);
    const bool continuous=matches && (run ? run->completed>=2 : p.streak>=3);
    const bool batch=matches && (run ? run->batch==3 : p.batchReady);
    const auto& gs = p.grants;
    for (size_t i = 0; i < gs.size(); ++i) {
        if (grantMask!=~0u && !(grantMask & (1u<<i))) continue;
        if (gc.superseded[i]) continue;
        const auto& c = *gc.cards[i];
        if(model=="YAPLN" && c.id.rfind("HX_EP_HELI_",0)==0) {
            if(c.id=="HX_EP_HELI_02") fireAdd+=c.base.v1;
            else healthAdd+=c.base.v1;
            continue;
        }
        if (!c.target.matches(model, queryTraits)) continue;
        if(c.id=="HX_A_BLD_20") {
            if(model!="GACNST") healthAdd+=2500;
            if(category==Category::Defense) {mul(priceBP,8000);mul(timeBP,7500);}
        }
        const Params& pr = c.base;
        if(c.id=="HX_F_V1P_12" && model=="RHAD" && pr.v2>0) mul(priceBP,pr.v2);
        if(c.id=="HX_EP_LIBRA_01" && model=="LIBRA") mul(priceBP,pr.v1);
        if(c.id=="HX_EH_COLOSSUS_01" && model=="DEVOD") fireAdd+=pr.v1;
        mul(priceBP, c.priceBP); mul(timeBP, c.buildTimeBP); mul(powerBP, c.powerDrainBP);
        mul(cdBP, c.cooldownBP); mul(superCdBP, c.superCooldownBP); mul(incomeBP, c.incomeBP);
        healthAdd += c.healthBP - 10000;
        fireAdd += c.firepowerBP - 10000;
        speedAdd += c.speedBP - 10000;
        s.speedFlat += c.speedFlat;
        vision += c.visionBonus;
        if (c.veteranUnits) s.veteranInfantry = true;
        if (c.radarFull) s.radarFull = true;
        if (c.radarImmune) s.radarImmune = true;
        mul(genericOreBP, c.orePriceBP);
        switch (c.effect) {
        case Effect::OrePrice: s.orePriceBP = 10000 + pr.v1; break;
        case Effect::GlobalPrice: mul(incomeBP, 10000 + pr.v1); break;
        case Effect::Discount:
            if (category == Category::Vehicle) mul(priceBP, 10000 - pr.v1);
            break;
        case Effect::InfantryDiscount:
            if (category == Category::Infantry) mul(priceBP, 10000 - pr.v1);
            break;
        case Effect::InfantryHealth:
            if (category == Category::Infantry) healthAdd += pr.v1;
            break;
        case Effect::VehicleHealth:
            if (category == Category::Vehicle) healthAdd += pr.v1;
            break;
        case Effect::AircraftHealth:
            if (category == Category::Aircraft) healthAdd += pr.v1;
            break;
        case Effect::StructureHealth:
            if (category==Category::Building || category==Category::Production || category==Category::Superweapon) healthAdd += pr.v1;
            break;
        case Effect::LogisticsEngine:
            if (category == Category::Harvester) s.speedFlat += pr.v1;
            if (category == Category::Amphibious) speedAdd += pr.v2;
            break;
        case Effect::ProductionTime:
            if (category == Category::Production) mul(timeBP, 10000 - pr.v1);
            break;
        case Effect::DefenseTime:
            if (category == Category::Defense) mul(timeBP, 10000 - pr.v1);
            break;
        case Effect::Fortify:
            if (category == Category::Defense) {
                fireAdd += pr.v1;
                healthAdd += pr.v2;
            }
            break;
        case Effect::PowerSaving:
            if (category == Category::Building || category == Category::Defense ||
                category == Category::Production || category == Category::Superweapon ||
                category == Category::Other)
                mul(powerBP, 10000 - pr.v1);
            break;
        case Effect::SuperweaponResearch:
            if (category == Category::Superweapon) mul(timeBP, 10000 - pr.v1);
            s.t2SupportSW = true;
            break;
        case Effect::Blitz:
            if (category == Category::Vehicle) {
                speedAdd += pr.v1;
                fireAdd += pr.v2;
                healthAdd += pr.v3;
            }
            break;
        case Effect::Heavy:
            if (category == Category::Vehicle) {
                healthAdd += pr.v1;
                speedAdd += pr.v2;
            }
            break;
        case Effect::AirSuperiority:
            if (category == Category::Aircraft || tags.flying) {
                mul(priceBP, 10000 - pr.v1);
                mul(timeBP, 10000 - pr.v2);
                vision += pr.v3;
            }
            break;
        case Effect::CommandAccel:
            mul(cdBP, 10000 - pr.v1);
            break;
        case Effect::SuperweaponPrep:
            if (category == Category::Superweapon) mul(powerBP, 10000 - pr.v1);
            s.t2OffensiveSW = true;
            break;
        case Effect::EliteConscription:
            if (category == Category::Infantry) mul(timeBP, 10000 - pr.v1);
            s.veteranInfantry = true;
            break;
        case Effect::MedicalProtocol:
            if (category == Category::Infantry) s.infantryRegen = true;
            break;
        case Effect::NanoRepair:
            if (category == Category::Vehicle) s.vehicleNanoRepair = true;
            break;
        case Effect::RadarNetwork:
            s.radarFull = true;
            s.radarImmune = true;
            break;
        case Effect::Debt:
            fireAdd += int(p.debtExpiry.size()) * pr.v1;
            break;
        case Effect::AirSupremacy:
            if (category == Category::Aircraft || tags.flying) {
                mul(priceBP, 10000 - pr.v1);
                mul(timeBP, 10000 - pr.v1);
            }
            break;
        case Effect::BatchProduction:
            if (category == Category::Vehicle && batch) mul(timeBP, 10000 - pr.v1);
            break;
        case Effect::WarBehemoth:
            if (category == Category::Epic || tags.epic) mul(priceBP, 10000 - pr.v1);
            if (category == Category::Epic || tags.epic || category == Category::Hero || tags.ace)
                s.buildLimitBonus += pr.v2;
            break;
        case Effect::SuperweaponAccel:
            if (category == Category::Superweapon) healthAdd += pr.v2;
            mul(superCdBP, 10000 - pr.v1);
            break;
        case Effect::StreakTime:
            if (continuous) mul(timeBP, 10000 - pr.v1);
            break;
        case Effect::StreakCost:
            if (continuous) mul(priceBP, 10000 - pr.v1);
            break;
        case Effect::AceProduction:
            s.heroEpicMultiFactory = true;
            mul(timeBP, runtime::multiFactorySpeedBP(tags.factories, tags.multipleBP,
                tags.ace || tags.epic || category == Category::Hero || category == Category::Epic));
            break;
        case Effect::TotalMobilization:
            if (category == Category::Infantry && !tags.ace && !tags.nonCombat) {
                mul(priceBP, 10000 - pr.v1);
                mul(timeBP, 10000 - pr.v1);
            } else if (category == Category::Vehicle && !tags.logistics) {
                mul(priceBP, 10000 + pr.v2);
            }
            break;
        case Effect::SteelTorrent:
            if (category == Category::Vehicle) {
                mul(priceBP, 10000 - pr.v1);
                mul(timeBP, 10000 - pr.v1);
            }
            s.productionLimitOne = true;
            break;
        case Effect::DeathMarch:
            if (category == Category::Vehicle) healthAdd += pr.v4;
            break;
        case Effect::AntiInfantryAmmo: s.infantryAmmo=pr; s.antiInfantry = 1; break;
        case Effect::AntiArmorAmmo: s.armorAmmo=pr; s.antiArmor = 1; break;
        case Effect::RapidDeploy:
            if (category == Category::Infantry || category == Category::Vehicle) {
                s.rapidDeployBP = pr.v1;
                s.rapidDeployFrames = pr.v2;
            }
            break;
        default: break;
        }
    }
    // 10 §14 封顶：造价 −60%、工时至少一帧、冷却 −65%、伤害/生命 +100%、移速 +60%
    priceBP = std::max<int64_t>(priceBP, 4000);
    if (model=="E2" && std::any_of(p.grants.begin(),p.grants.end(),[](const auto& grant){
        return grant.card=="HX_S_INF_03";
    })) {
        priceBP /= 10; // §13 独立于常规价格下限
        timeBP /= 10;
    }
    timeBP = std::max<int64_t>(timeBP, 1);
    cdBP = std::max<int64_t>(cdBP, 3500);
    superCdBP = std::max<int64_t>(superCdBP, 3500);
    healthAdd = std::min(healthAdd, 10000);
    fireAdd = std::min(fireAdd, 10000);
    speedAdd = std::min(speedAdd, 6000);
    // 战争债券：取卡满 10 分钟后建筑与单位价格翻倍（购牌费不变）
    if (const Grant* b = grantOf(p, Effect::Bonds)) {
        const Params& pr = paramsOf(p, *b);
        if (frame_ - b->start >= pr.v2) priceBP = priceBP * (10000 + pr.v3) / 10000;
    }
    s.priceBP = int(priceBP);
    s.buildTimeBP = int(timeBP);
    s.powerDrainBP = int(std::max<int64_t>(powerBP, 0));
    s.cooldownBP = int(cdBP);
    s.superCooldownBP = int(superCdBP);
    s.healthBP = int(std::max<int64_t>(1000, 10000 + healthAdd));
    s.firepowerBP = int(std::max<int64_t>(1000, 10000 + fireAdd));
    s.speedBP = int(std::max<int64_t>(1000, 10000 + speedAdd));
    s.incomeBP = int(incomeBP);
    s.genericOrePriceBP = int(genericOreBP);
    s.visionBonus = vision;
    return s;
}

PowerStats CardSession::queryPower(House h, const Id& power) const {
    PowerStats out;
    if (players_.empty() || h >= players_.size()) return out;
    for (const auto& g : players_[h].grants) {
        const auto& c = rules_->at(g.card);
        if(c.id=="HX_A_CHR_20") {
            if(power=="ChronoboostSpecial") out.durationBP=out.durationBP*13/10;
            if(power=="ChronoliftSpecial") {out.cooldownBP/=2;out.rangeAdd+=2;}
        }
        if (c.id=="HX_US_SAT_01" && power=="TargetPainterSpecial") out.cooldownBP=out.cooldownBP*8/10;
        if (c.powerIds.empty()) continue;
        if (std::find(c.powerIds.begin(), c.powerIds.end(), Id("*")) == c.powerIds.end() &&
            std::find(c.powerIds.begin(), c.powerIds.end(), power) == c.powerIds.end()) continue;
        out.priceBP = int(std::int64_t(out.priceBP) * c.power.priceBP / 10000);
        out.cooldownBP = int(std::int64_t(out.cooldownBP) * c.power.cooldownBP / 10000);
        out.durationBP = int(std::int64_t(out.durationBP) * c.power.durationBP / 10000);
        out.rangeAdd += c.power.rangeAdd;
        if (c.id=="HX_S_NUK_04") out.approachSteps=std::clamp(c.base.v1,1,8);
        if (c.id=="HX_S_NUK_05") out.formationFactor=std::clamp(c.base.v1,1,4);
        if (c.id=="HX_S_NUK_06") out.exposureBP=std::clamp(c.base.v1,10000,20000);
        out.countAdd += c.power.countAdd;
        out.chargesAdd += c.power.chargesAdd;
    }
    return out;
}

CombatMods CardSession::combat(House attacker, House defender, const CombatContext& context) const {
    if (players_.empty()) return CombatMods{};
    return combatTraits(attacker, defender, context.attackerModel, context.defenderModel,
                        productTraits(context.attackerCategory, context.attackerTags),
                        productTraits(context.defenderCategory, context.defenderTags));
}

CombatMods CardSession::combatTraits(House attacker, House defender, const Id& attackerModel,
                                     const Id& defenderModel, const std::vector<Id>& attackerTraits,
                                     const std::vector<Id>& defenderTraits) const {
    if (players_.empty()) return CombatMods{};
    if (combatMemoVersion_ != grantsVersion_) {
        combatMemo_.clear();
        combatMemoVersion_ = grantsVersion_;
    }
    const CombatMods value = memoHit(combatMemo_, 128,
        [&](const CombatMemo& e) {
            return e.attacker == attacker && e.defender == defender &&
                   e.attackerModel == attackerModel && e.defenderModel == defenderModel &&
                   e.attackerTraits == attackerTraits && e.defenderTraits == defenderTraits;
        },
        [&]() {
            CombatMemo m;
            m.attacker = attacker;
            m.defender = defender;
            m.attackerModel = attackerModel;
            m.defenderModel = defenderModel;
            m.attackerTraits = attackerTraits;
            m.defenderTraits = defenderTraits;
            m.value = combatTraitsUncached(attacker, defender, attackerModel, defenderModel, attackerTraits, defenderTraits);
            return m;
        }).value;
    return value;
}

CombatMods CardSession::combatTraitsUncached(House attacker, House defender, const Id& attackerModel,
                                             const Id& defenderModel, const std::vector<Id>& attackerTraits,
                                             const std::vector<Id>& defenderTraits) const {
    CombatMods out;
    if (attacker < players_.size()) {
        const auto& gc = cacheFor(attacker);
        const auto& gs = players_[attacker].grants;
        for (size_t i = 0; i < gs.size(); ++i) {
            const auto& c = *gc.cards[i];
            if (c.damageDealtBP == 10000) continue;
            if (!c.source.matches(attackerModel, attackerTraits)) continue;
            if (!c.target.matches(defenderModel, defenderTraits)) continue;
            out.damageBP = int(std::int64_t(out.damageBP) * c.damageDealtBP / 10000);
        }
    }
    if (defender < players_.size()) {
        const auto& gc = cacheFor(defender);
        const auto& gs = players_[defender].grants;
        for (size_t i = 0; i < gs.size(); ++i) {
            const auto& c = *gc.cards[i];
            if (c.damageTakenBP == 10000) continue;
            if (!c.source.matches(attackerModel, attackerTraits)) continue;
            if (!c.target.matches(defenderModel, defenderTraits)) continue;
            out.damageTakenBP = int(std::int64_t(out.damageTakenBP) * c.damageTakenBP / 10000);
        }
    }
    return out;
}

DeathMods CardSession::death(House killer, House victim, const DeathContext& context) const {
    DeathMods out;
    if (players_.empty()) return out;
    const auto victimTraits = productTraits(context.victimCategory, context.victimTags);
    if (killer < players_.size()) {
        for (const auto& g : players_[killer].grants) {
            const auto& c = rules_->at(g.card);
            if (!c.suppressDeathEffects && !c.noCorpse) continue;
            if (!c.target.matches(context.victimModel, victimTraits)) continue;
            out.suppressDeathEffects = out.suppressDeathEffects || c.suppressDeathEffects;
            out.noCorpse = out.noCorpse || c.noCorpse;
        }
    }
    if (victim < players_.size()) {
        for (const auto& g : players_[victim].grants) {
            const auto& c = rules_->at(g.card);
            if (c.deathRefundBP <= 0) continue;
            if (!c.target.matches(context.victimModel, victimTraits)) continue;
            out.refundBP = std::min(10000, out.refundBP + c.deathRefundBP);
        }
    }
    return out;
}

bool CardSession::superseded(const HouseState& p,const Card& c) const {
    if (const auto* gc = cachedForState(p)) {
        for (size_t i = 0; i < gc->cards.size(); ++i) {
            const auto& reps = gc->cards[i]->replaces;
            if (std::find(reps.begin(), reps.end(), c.id) != reps.end()) return true;
        }
        return false;
    }
    for (const auto& g : p.grants) {
        const auto& o = rules_->at(g.card);
        if (std::find(o.replaces.begin(), o.replaces.end(), c.id) != o.replaces.end()) return true;
    }
    return false;
}

bool CardSession::unlocks(House h,const Id& model) const {
    if (players_.empty() || h >= players_.size()) return false;
    for (const auto& g : players_[h].grants) {
        const auto& c = rules_->at(g.card);
        if (std::find(c.unlockModels.begin(), c.unlockModels.end(), model) != c.unlockModels.end()) return true;
    }
    return false;
}

int CardSession::buildLimitBonus(House h,const Id& model,const std::vector<Id>& traits) const {
    if (players_.empty() || h >= players_.size()) return 0;
    auto& gc = cacheFor(h);
    return memoHit(gc.limits, 64,
        [&](const LimitMemo& e) { return e.model == model && e.traits == traits; },
        [&]() {
            LimitMemo m;
            m.model = model;
            m.traits = traits;
            m.value = buildLimitBonusUncached(h, model, traits, gc);
            return m;
        }).value;
}

int CardSession::buildLimitBonusUncached(House h, const Id& model, const std::vector<Id>& traits,
                                         const GrantCache& gc) const {
    int bonus = 0;
    const auto& gs = players_[h].grants;
    for (size_t i = 0; i < gs.size(); ++i) {
        const auto& c = *gc.cards[i];
        if (!c.buildLimitAdd || !c.target.matches(model, traits)) continue;
        bonus += c.buildLimitAdd;
    }
    return bonus;
}

WeaponStats CardSession::weapon(House h,const Id& model,const std::vector<Id>& traits) const {
    if (players_.empty() || h >= players_.size()) return WeaponStats{};
    auto& gc = cacheFor(h);
    return memoHit(gc.weapons, 64,
        [&](const WeaponMemo& e) { return e.model == model && e.traits == traits; },
        [&]() {
            WeaponMemo m;
            m.model = model;
            m.traits = traits;
            m.value = weaponUncached(h, model, traits, gc);
            return m;
        }).value;
}

WeaponStats CardSession::weaponUncached(House h, const Id& model, const std::vector<Id>& traits,
                                        const GrantCache& gc) const {
    WeaponStats out;
    const auto& gs = players_[h].grants;
    for (size_t i = 0; i < gs.size(); ++i) {
        const auto& c = *gc.cards[i];
        if (!c.target.matches(model, traits)) continue;
        out.reloadBP = int(std::int64_t(out.reloadBP) * c.reloadBP / 10000);
        out.passengerWeaponBP = int(std::int64_t(out.passengerWeaponBP) * c.passengerWeaponBP / 10000);
        out.rangeAdd += c.weaponRangeAdd;
        out.splashAdd += c.splashAdd;
        out.multiTargetAdd += c.multiTargetAdd;
        out.passengerSlotsAdd += c.passengerSlotsAdd;
        out.moveFire = out.moveFire || c.moveFire;
        out.simultaneousFire = out.simultaneousFire || c.simultaneousFire;
    }
    return out;
}

void CardSession::activateTactic(House h, const Id& id) {
    auto& p = players_[h];
    p.previousTactic.clear();
    // 补位战术可重复获取：品质档位由战术 ID 尾字母（C/R/P）决定，与令牌基础品质无关。
    const Id code = id.substr(0,3);
    const int tier = int(tacticRarity(id));
    const int value = tacticValue(code,tier);
    if(value>0) p.tactics[code] += value;
}

void CardSession::grantCard(House h, const Id& id, const Intent& cmd, const Facts& facts, Report& out) {
    auto& p = players_[h];
    const auto& c = rules_->at(id);
    if (c.effect == Effect::CardCopy) {
        if (cmd.targets.size() != 1) throw std::logic_error("CardCopy target missing");
        p.cardCopyUsed = true;
        grantCard(h, cmd.targets[0], Intent{}, facts, out);
        return;
    }
    p.grants.push_back({nextGrant_++, id, frame_});
    ++grantsVersion_;
    if(id=="HX_F_V1C_25" && !p.miteGiftGranted) {
        p.miteGiftGranted=true;
        out.events.push_back({h,"MiteDelivery",0,0,0,3,0,frame_,"NMIN"});
    }
    const Params& pr = c.base;
    switch (c.effect) {
    case Effect::Bonds:
        out.cashDelta[h] += pr.v1;
        break;
    case Effect::Intuition: {
        const unsigned want = unsigned(std::max(0, pr.v1));
        if (want > p.intuitionGranted) {
            p.rerolls += want - p.intuitionGranted;
            p.intuitionGranted = want;
        }
        break;
    }
    case Effect::SupplyCrates:
        p.crateNext = frame_ + pr.v1;
        break;
    case Effect::FrontlineSupply:
        p.supplyNext = frame_ + pr.v1;
        break;
    case Effect::CaptureMCV:
        out.events.push_back({h, "MCV", 0, 0, int(draw(3)), 1, 0, frame_, {}});
        break;
    case Effect::SuperweaponAccel:
        out.events.push_back({h, "CooldownScale", 0, 0, 10000 - pr.v1, 0, 0, frame_, {}});
        break;
    case Effect::SuperweaponGrant: {
        const int support = int(draw(4));
        const int offense = int(draw(4));
        out.events.push_back({h, "GrantSuperweapon", 0, 0, support, offense, 0, frame_, {}});
        break;
    }
    case Effect::FateReforge: {
        if (cmd.targets.size() != 1) throw std::logic_error("FateReforge target missing");
        auto lost = std::find_if(p.grants.begin(), p.grants.end(), [&](const Grant& g){ return g.card == cmd.targets[0]; });
        if (lost == p.grants.end()) throw std::logic_error("FateReforge target lost");
        const Id removed = lost->card;
        p.grants.erase(lost);
        ++grantsVersion_;
        const auto pool = commonGrantPool(p, &facts, removed);
        if (pool.empty()) throw std::logic_error("FateReforge preflight mismatch");
        grantCard(h, pool[draw(unsigned(pool.size()))], Intent{}, facts, out);
        break;
    }
    case Effect::CardRefine: {
        if (cmd.targets.size() != 1) throw std::logic_error("CardRefine target missing");
        grantCard(h, cmd.targets[0], Intent{}, facts, out);
        break;
    }
    case Effect::HexSupply:
        p.queue.push_back({nextToken_++, Source::Supply, Rarity::Common, h});
        break;
    case Effect::Master: {
        for (int n = 0; n < 2; ++n) {
            const auto pool = commonGrantPool(p, &facts);
            if (pool.empty()) break;
            grantCard(h, pool[draw(unsigned(pool.size()))], Intent{}, facts, out);
        }
        break;
    }
    case Effect::T4Trial: {
        out.events.push_back({h, "GrantT4", 0, 0, 0, 1, 0, frame_, cmd.targets.at(0)});
        break;
    }
    case Effect::ReverseEngineering: {
        auto pool=p.killedTypes;
        const int count=std::min<int>(std::max(0,pr.v1),int(pool.size()));
        for(int i=0;i<count;++i) {
            const unsigned idx=draw(unsigned(pool.size()));
            out.events.push_back({h, "ReverseEngineer", 0, 0, 0, 1, 0, frame_, pool[idx]});
            pool.erase(pool.begin()+idx);
        }
        break;
    }
    case Effect::FateAscension: case Effect::AllIn: {
        auto lost=std::find_if(p.grants.begin(),p.grants.end(),[&](const Grant& g){return g.card==cmd.targets.at(0);});
        const auto options=exchanges(p,c.effect,*lost,&facts);
        if(options.empty()) throw std::logic_error("exchange preflight mismatch");
        const auto& selected=options[draw(unsigned(options.size()))];
        p.grants.erase(lost);
        ++grantsVersion_;
        for(const auto& replacement:selected) grantCard(h,replacement,Intent{},facts,out);
        break;
    }
    case Effect::MirrorProtocol: {
        grantCard(h,cmd.targets.at(0),Intent{},facts,out);
        break;
    }
    case Effect::CardStrip: case Effect::CardStripRare: {
        const House dest = static_cast<House>(cmd.targetHouse);
        auto& owner = players_.at(dest);
        const auto lost = std::find_if(owner.grants.begin(), owner.grants.end(),
            [&](const Grant& g){ return g.card == cmd.targets.at(0); });
        if (lost == owner.grants.end()) throw std::logic_error("Strip target missing");
        owner.grants.erase(lost);
        ++grantsVersion_;
        break;
    }
    case Effect::FateGift: {
        const House dest = static_cast<House>(cmd.targetHouse);
        players_.at(dest).queue.push_back({nextToken_++, Source::FateGift, Rarity::Rare, dest});
        break;
    }
    default:
        break;
    }
}

void CardSession::tick(House h, const Facts& facts, Report& out) {
    auto& p = players_[h];
    auto& timers = p.debtExpiry;
    timers.erase(timers.begin(),std::upper_bound(timers.begin(),timers.end(),frame_));
    // 死亡行军：延时自爆
    for (auto it = p.blasts.begin(); it != p.blasts.end();) {
        if (it->due <= frame_) {
            out.events.push_back({h, "Explode", it->x, it->y, it->damage, 0, it->radiusBP, it->due, {}});
            it = p.blasts.erase(it);
        } else {
            ++it;
        }
    }
    p.streak = facts.streak;
    p.streakType = facts.streakType;
    p.batchReady = facts.batchReady;
    if (!facts.active) return;
    for (const auto& g : p.grants) {
        const auto& c = rules_->at(g.card);
        const Params& pr = paramsOf(p, g);
        if(c.id=="HX_A_ECO_20" && frame_>g.start && (frame_-g.start)%(60*TicksPerSecond)==0)
            out.cashDelta[h]+=std::clamp<int64_t>(facts.balance/50,0,2000);
        if (c.effect == Effect::Allowance && (frame_ - g.start) % 150 == 0) {
            out.cashDelta[h] += pr.v1;
        } else if (c.effect == Effect::SupplyCrates) {
            if (p.crateNext >= 0 && frame_ >= p.crateNext) {
                out.events.push_back({h, "Crate", 0, 0, pr.v2, int(1 + draw(3)), 0, frame_, {}});
                p.crateNext += pr.v1;
            }
        } else if (c.effect == Effect::FrontlineSupply) {
            if (p.supplyNext >= 0 && frame_ >= p.supplyNext) {
                out.events.push_back({h, "UnitCrate", 0, 0, 0, 1, 0, frame_, {}});
                p.supplyNext += pr.v1;
            }
        }
    }
    const Grant* mantisGrant = grantOf(p, Effect::Mantis);
    if (mantisGrant && superseded(p, rules_->at(mantisGrant->card))) mantisGrant = nullptr;
    const Grant* immortalGrant = grantOf(p, Effect::Immortal);
    if (immortalGrant && superseded(p, rules_->at(immortalGrant->card))) immortalGrant = nullptr;
    for (const auto& loss : facts.losses) {
        int modelRefundBP=0;
        if (loss.paid > 0 && !loss.marchOnly) {
            DeathContext ctx;
            ctx.building = loss.building;
            ctx.aircraft = loss.aircraft;
            ctx.victimModel = loss.type;
            ctx.victimCategory = loss.building ? Category::Building :
                (loss.aircraft ? Category::Aircraft : loss.infantry ? Category::Infantry : Category::Vehicle);
            modelRefundBP=death(House(-1), h, ctx).refundBP;
            // The Mantis refund competes with Immortal on this same paid order.
            if (modelRefundBP>0 && !(immortalGrant && loss.type=="QTNK")) {
                const int refund=int(int64_t(loss.paid)*modelRefundBP/10000);
                out.cashDelta[h]+=refund;
                if(refund>0) out.cues.push_back({h,Effect::Loot,loss.x,loss.y,refund});
            }
        }
        if (loss.infantry) continue; // Vehicle death effects never apply to infantry.
        if (loss.building) {
            if (const Grant* d = grantOf(p, Effect::Debt)) {
                const Params& pr = paramsOf(p, *d);
                const int maxLayers = std::max(1, pr.v3);
                if (int(timers.size()) >= maxLayers) timers.erase(timers.begin());
                timers.push_back(frame_ + pr.v2);
                out.cues.push_back({h,Effect::Debt,loss.x,loss.y,int(timers.size())});
            }
            continue;
        }
        if ((immortalGrant || mantisGrant) && !loss.aircraft && !loss.marchOnly) {
            if (immortalGrant) {
                const Params& pr = paramsOf(p, *immortalGrant);
                const int bp=loss.type=="QTNK"?std::min(5000,std::max(pr.v1,modelRefundBP)):pr.v1;
                const int refund=int(int64_t(loss.paid)*bp/10000);
                out.cashDelta[h]+=refund;
                if(refund>0) out.cues.push_back({h,Effect::Immortal,loss.x,loss.y,refund});
                const int heal = int(int64_t(loss.maximumHealth) * pr.v2 / 10000);
                if (heal > 0) out.repairs.push_back({h, loss.x, loss.y, std::max(0, pr.v3), heal,true});
            } else {
                const Params& pr = paramsOf(p, *mantisGrant);
                const int heal = int(int64_t(loss.maximumHealth) * pr.v1 / 10000);
                if (heal > 0) out.repairs.push_back({h, loss.x, loss.y, std::max(0, pr.v2), heal});
            }
        }
        if (!loss.aircraft) {
            if (const Grant* dm = grantOf(p, Effect::DeathMarch)) {
                const Params& pr = paramsOf(p, *dm);
                const int delay=pr.v2==450 ? 45 : pr.v2;
                const int damage=int(int64_t(loss.maximumHealth) * pr.v1 / 10000);
                if (delay<=0) {
                    out.events.push_back({h,"Explode",loss.x,loss.y,damage,0,pr.v3,frame_,{}});
                    out.cues.push_back({h,Effect::DeathMarch,loss.x,loss.y,0});
                } else {
                    p.blasts.push_back({frame_ + delay, loss.x, loss.y, pr.v3, damage});
                    out.cues.push_back({h,Effect::DeathMarch,loss.x,loss.y,delay});
                }
            }
        }
        if (loss.aircraft && loss.fighter) {
            if (const Grant* as = grantOf(p, Effect::AirSupremacy)) {
                const Params& pr = paramsOf(p, *as);
                if (frame_ >= p.airReady && int(draw(10000)) < pr.v2) {
                    out.events.push_back({h, "RespawnFighter", loss.x, loss.y, 0, 1, 0, frame_, loss.type});
                    p.airReady = frame_ + pr.v3;
                }
            }
        }
    }
    for (const auto& k : facts.kills) {
        if (const Grant* lg = grantOf(p, Effect::Loot)) {
            const Params& pr = paramsOf(p, *lg);
            const int pct = k.building ? pr.v2 : pr.v1;
            const int reward=int(int64_t(k.cost)*pct/10000);
            out.cashDelta[h]+=reward;
            if(reward>0 && k.x>=0 && k.y>=0) out.cues.push_back({h,Effect::Loot,k.x,k.y,reward});
        }
        if (!match_.campaign && !k.building && k.t3 && !k.epic && !k.type.empty() &&
            std::find(p.killedTypes.begin(), p.killedTypes.end(), k.type) == p.killedTypes.end()) {
            p.killedTypes.push_back(k.type); // 逆向工程：本局敌方 T3+ 非史诗单位型号去重记录
        }
    }
    const auto* dv=grantOf(p,Effect::DoubleVein);
    const auto generic=query(h,Category::Other);
    for(const auto& u:facts.unloads) {
        if(u.baseValue<=0) continue;
        // Multiply independent mining bonuses before rounding the unloading payment.
        const auto oreBP=int64_t(generic.orePriceBP)*generic.genericOrePriceBP/10000;
        out.cashDelta[h]+=int64_t(u.baseValue)*(oreBP-10000)/10000;
        if(u.mite && u.full && p.miteDeliveries<5 &&
           std::any_of(p.grants.begin(),p.grants.end(),[](const Grant& g){return g.card=="HX_F_V1C_25";})) {
            ++p.miteDeliveries;
            out.cashDelta[h]+=200;
        }
        if(!dv || !u.full) continue;
        const auto& pr=paramsOf(p,*dv);
        auto& n=u.miner?p.fullLoads[u.miner]:p.veinCount;
        if(++n>=std::max(1,pr.v1)) {
            n=0;
            out.cashDelta[h]+=int64_t(u.loadValue>0?u.loadValue:u.baseValue)*pr.v2/10000;
            if(u.miner) p.fullLoads.erase(u.miner);
        }
    }
    // Card earnings are added before commands can subtract a purchase.
    if(const auto* global=grantOf(p,Effect::GlobalPrice)) {
        const auto credits=std::max<int64_t>(0,facts.income)+std::max<int64_t>(0,out.cashDelta[h]);
        out.cashDelta[h]+=credits*paramsOf(p,*global).v1/10000;
    }
}
} // namespace hex
