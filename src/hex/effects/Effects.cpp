#include "hex/core/CardSession.h"
#include <algorithm>
#include <stdexcept>

namespace hex {
namespace {
bool draftLike(Effect e) {
    switch (e) {
    case Effect::FateReforge: case Effect::CardRefine: case Effect::HexSupply:
    case Effect::Master: case Effect::FateAscension: case Effect::MirrorProtocol:
    case Effect::AllIn: case Effect::ChosenOne:
        return true;
    default:
        return false;
    }
}
} // namespace

int Stats::ammoBP(bool vsInfantry, int originalBP) const {
    const int level = vsInfantry ? antiInfantry : antiArmor;
    if (!level || originalBP <= 0) return originalBP;
    int mul;
    if (level == 2) mul = originalBP > 5000 ? 110 : (originalBP >= 2000 ? 130 : 160);
    else mul = originalBP > 5000 ? 105 : (originalBP >= 2000 ? 120 : 150);
    return originalBP * mul / 100;
}

Stats CardSession::query(House h, Category category) const {
    Stats s;
    if (players_.empty()) return s;
    const auto& p = players_.at(h);
    int64_t priceBP = 10000, timeBP = 10000, powerBP = 10000, cdBP = 10000, superCdBP = 10000, incomeBP = 10000;
    int healthAdd = 0, fireAdd = 0, speedAdd = 0, vision = 0;
    auto mul = [](int64_t& acc, int factorBP) { acc = acc * factorBP / 10000; };
    const bool evolvedMantis = owns(p, Effect::Immortal);
    for (const auto& g : p.grants) {
        const auto& c = rules_->at(g.card);
        if (c.effect == Effect::Mantis && evolvedMantis) continue; // 被不朽军团替换
        const bool up = upgraded(p, g);
        const Params& pr = up ? c.up : c.base;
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
            if (category == Category::Building) healthAdd += pr.v1;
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
            if (category == Category::Aircraft) {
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
            if (up && (category == Category::Infantry || category == Category::Vehicle ||
                       category == Category::Aircraft))
                vision += pr.v1;
            break;
        case Effect::Debt:
            fireAdd += int(p.debtExpiry.size()) * pr.v1;
            break;
        case Effect::AirSupremacy:
            if (category == Category::Aircraft) {
                mul(priceBP, 10000 - pr.v1);
                mul(timeBP, 10000 - pr.v1);
            }
            break;
        case Effect::BatchProduction:
            if (category == Category::Vehicle && p.batchReady) mul(timeBP, 10000 - pr.v1);
            break;
        case Effect::WarBehemoth:
            if (category == Category::Epic) {
                mul(priceBP, 10000 - pr.v1);
                s.buildLimitBonus += pr.v2;
            }
            break;
        case Effect::SuperweaponAccel:
            if (category == Category::Superweapon) healthAdd += pr.v2;
            mul(superCdBP, 10000 - pr.v1);
            break;
        case Effect::StreakTime:
            if (p.streak >= 3) mul(timeBP, 10000 - pr.v1);
            break;
        case Effect::StreakCost:
            if (p.streak >= 3) mul(priceBP, 10000 - pr.v1);
            break;
        case Effect::AceProduction:
            s.heroEpicMultiFactory = true;
            if (up && (category == Category::Hero || category == Category::Epic))
                mul(timeBP, 10000 - pr.v1);
            break;
        case Effect::TotalMobilization:
            if (category == Category::Infantry) {
                mul(priceBP, 10000 - pr.v1);
                mul(timeBP, 10000 - pr.v1);
            } else if (category == Category::Vehicle) {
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
        case Effect::AntiInfantryAmmo: s.antiInfantry = up ? 2 : 1; break;
        case Effect::AntiArmorAmmo: s.antiArmor = up ? 2 : 1; break;
        case Effect::RapidDeploy:
            if (category == Category::Infantry || category == Category::Vehicle) {
                s.rapidDeployBP = pr.v1;
                s.rapidDeployFrames = pr.v2;
            }
            break;
        default: break;
        }
    }
    // 10 §14 封顶：造价 −60%、工时 −70%、冷却 −65%、伤害/生命 +100%、移速 +60%
    priceBP = std::max<int64_t>(priceBP, 4000);
    timeBP = std::max<int64_t>(timeBP, 3000);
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
    s.visionBonus = vision;
    return s;
}

void CardSession::activateTactic(House h, const Id& id, int targetX, int targetY, Report& out) {
    auto& p = players_[h];
    p.previousTactic.clear();
    // 11 §6.2：八种内置战术三档时长（游戏秒）
    static constexpr int durations[8][3] = {
        {35,70,120},{40,80,140},{45,90,150},{40,80,140},
        {35,75,130},{45,90,150},{40,80,140},{36,84,144}
    };
    const int sector = id[2] - '1';
    const int tier = int(p.queue.front().rarity);
    const int extra = p.offer.supply ? 15 * 15 : 0; // 海克斯补给：补位战术延长 15 秒
    out.recon.push_back({h,-1,6,(tier+1)*5*15 + extra,-1,-1});
    out.recon.push_back({h,sector,7,durations[sector][tier]*15 + extra,targetX,targetY});
    p.previousTactic = id.substr(0,3);
}

void CardSession::grantCard(House h, const Id& id, bool forceUpgraded, const Intent& cmd, const Facts& facts, Report& out) {
    auto& p = players_[h];
    const auto& c = rules_->at(id);
    bool up = c.upgradable && (p.master || forceUpgraded);
    if (c.upgradable && p.refineReserve && !p.master && !forceUpgraded) {
        up = true;
        p.refineReserve = false;
    }
    if (p.master) p.refineReserve = false;
    p.grants.push_back({nextGrant_++, id, frame_, up});
    const Params& pr = up ? c.up : c.base;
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
    case Effect::Master: {
        p.master = true;
        for (auto& g : p.grants)
            if (rules_->at(g.card).upgradable) g.upgraded = true;
        if (const Grant* ig = grantOf(p, Effect::Intuition)) {
            const unsigned want = unsigned(std::max(0, rules_->at(ig->card).up.v1));
            if (want > p.intuitionGranted) {
                p.rerolls += want - p.intuitionGranted;
                p.intuitionGranted = want;
            }
        }
        p.refineReserve = false;
        break;
    }
    case Effect::SupplyCrates:
        p.crateNext = frame_ + pr.v1;
        break;
    case Effect::FrontlineSupply:
        p.supplyNext = frame_ + pr.v1;
        break;
    case Effect::CaptureMCV:
        out.events.push_back({h, "MCV", 0, 0, 0, int(1 + draw(3)), 0, frame_, {}});
        break;
    case Effect::SuperweaponAccel:
        out.events.push_back({h, "CooldownScale", 0, 0, 10000 - pr.v1, 0, 0, frame_, {}});
        break;
    case Effect::FateReforge: {
        auto eligible = upgradeTargets(p);
        // 当前激活的卡本身为稀有，不进入普通卡升级目标
        const size_t limit = size_t(std::max(1, pr.v1));
        std::vector<Id> picks;
        if (!cmd.targets.empty()) picks = cmd.targets;
        else picks.assign(eligible.begin(), eligible.begin() + std::min(eligible.size(), limit));
        for (auto& g : p.grants)
            if (rules_->at(g.card).upgradable &&
                std::find(picks.begin(), picks.end(), g.card) != picks.end())
                g.upgraded = true;
        break;
    }
    case Effect::CardRefine: {
        auto eligible = upgradeTargets(p);
        Id pick;
        if (!cmd.targets.empty()) pick = cmd.targets[0];
        else if (!eligible.empty()) pick = eligible[0];
        if (!pick.empty()) {
            for (auto& g : p.grants)
                if (g.card == pick && rules_->at(g.card).upgradable) g.upgraded = true;
        }
        if (hasFutureCommon(p)) p.refineReserve = true;
        break;
    }
    case Effect::HexSupply:
        p.queue.push_back({nextToken_++, Source::Supply, Rarity::Common, h});
        break;
    case Effect::T4Trial: {
        const unsigned idx = draw(unsigned(facts.t4Options.size()));
        out.events.push_back({h, "GrantT4", 0, 0, 0, 1, 0, frame_, facts.t4Options[idx]});
        break;
    }
    case Effect::ReverseEngineering: {
        const unsigned idx = draw(unsigned(p.killedTypes.size()));
        out.events.push_back({h, "ReverseEngineer", 0, 0, 0, pr.v1, 0, frame_, p.killedTypes[idx]});
        break;
    }
    case Effect::FateAscension: {
        p.flexUsed = true; // 消耗机动炫彩名额
        Id target = cmd.targets.empty() ? Id{} : cmd.targets[0];
        if (target.empty()) {
            for (const auto& g : p.grants) {
                const auto& gc = rules_->at(g.card);
                if (gc.rarity == Rarity::Rare && revocable(gc.effect) && canRemove(p, g)) {
                    target = g.card;
                    break;
                }
            }
        }
        for (auto it = p.grants.begin(); it != p.grants.end(); ++it)
            if (it->card == target) { p.grants.erase(it); break; }
        std::vector<Id> candidates;
        for (const auto& entry : rules_->all()) {
            const auto& pc = entry.second;
            if (pc.rarity != Rarity::Prismatic) continue;
            if (draftLike(pc.effect) || pc.effect == Effect::T4Trial ||
                pc.effect == Effect::ReverseEngineering || pc.effect == Effect::CaptureMCV) continue;
            if (legal(p, pc, &facts)) candidates.push_back(pc.id);
        }
        if (!candidates.empty())
            grantCard(h, candidates[draw(unsigned(candidates.size()))], false, Intent{}, facts, out);
        break;
    }
    case Effect::MirrorProtocol: {
        Id target = cmd.targets.empty() ? (facts.mirrorable.empty() ? Id{} : facts.mirrorable[0]) : cmd.targets[0];
        if (!target.empty() && rules_->all().count(target)) grantCard(h, target, false, Intent{}, facts, out);
        break;
    }
    case Effect::AllIn: {
        Id target = cmd.targets.empty() ? Id{} : cmd.targets[0];
        if (target.empty()) {
            for (const auto& g : p.grants) {
                const auto& gc = rules_->at(g.card);
                if ((gc.rarity == Rarity::Common || gc.rarity == Rarity::Rare) &&
                    revocable(gc.effect) && canRemove(p, g)) { target = g.card; break; }
            }
        }
        if (target.empty()) break;
        const Rarity rarity = rules_->at(target).rarity;
        for (auto it = p.grants.begin(); it != p.grants.end(); ++it)
            if (it->card == target) { p.grants.erase(it); break; }
        std::vector<const Card*> pool;
        for (const auto& entry : rules_->all()) {
            const auto& pc = entry.second;
            if (pc.rarity != rarity || pc.id == target || draftLike(pc.effect)) continue;
            if (legal(p, pc, &facts)) pool.push_back(&pc);
        }
        const int want = std::max(1, pr.v1);
        for (int k = 0; k < want && !pool.empty(); ++k) {
            const Card* chosen = pool[draw(unsigned(pool.size()))];
            // 预先校验组合：临时挂上已选卡，过滤不再合法的候选
            p.grants.push_back({0, chosen->id, frame_, false});
            pool.erase(std::remove_if(pool.begin(), pool.end(), [&](const Card* c) {
                if (c->id == chosen->id) return true;
                if (!std::all_of(c->all.begin(), c->all.end(), [&](const Id& ref) {
                        for (const auto& g2 : p.grants) if (g2.card == ref) return true;
                        return false;
                    })) return true;
                for (const auto& g2 : p.grants) {
                    const auto& oc = rules_->at(g2.card);
                    for (const auto& grp : c->groups)
                        if (std::find(oc.groups.begin(), oc.groups.end(), grp) != oc.groups.end()) return true;
                    if (std::find(c->exclude.begin(), c->exclude.end(), g2.card) != c->exclude.end()) return true;
                    if (std::find(oc.exclude.begin(), oc.exclude.end(), c->id) != oc.exclude.end()) return true;
                }
                return false;
            }), pool.end());
            p.grants.pop_back();
            grantCard(h, chosen->id, false, Intent{}, facts, out);
        }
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
    const bool immortal = owns(p, Effect::Immortal);
    const bool mantis = owns(p, Effect::Mantis) || immortal;
    for (const auto& loss : facts.losses) {
        if (loss.building) {
            if (const Grant* d = grantOf(p, Effect::Debt)) {
                const Params& pr = paramsOf(p, *d);
                const int maxLayers = std::max(1, pr.v3);
                if (int(timers.size()) >= maxLayers) timers.erase(timers.begin());
                timers.push_back(frame_ + pr.v2);
            }
            continue;
        }
        if (mantis && !loss.aircraft) {
            if (immortal) {
                const Params& pr = paramsOf(p, *grantOf(p, Effect::Immortal));
                out.cashDelta[h] += int64_t(loss.paid) * pr.v1 / 10000;
                const int heal = loss.maximumHealth * pr.v2 / 10000;
                if (heal > 0) out.repairs.push_back({h, loss.x, loss.y, std::max(0, pr.v3), heal});
            } else {
                const Params& pr = paramsOf(p, *grantOf(p, Effect::Mantis));
                const int heal = loss.maximumHealth * pr.v1 / 10000;
                if (heal > 0) out.repairs.push_back({h, loss.x, loss.y, std::max(0, pr.v2), heal});
            }
        }
        if (!loss.aircraft) {
            if (const Grant* dm = grantOf(p, Effect::DeathMarch)) {
                const Params& pr = paramsOf(p, *dm);
                p.blasts.push_back({frame_ + pr.v2, loss.x, loss.y, pr.v3, loss.maximumHealth * pr.v1 / 10000});
            }
        }
        if (loss.aircraft && loss.fighter) {
            if (const Grant* as = grantOf(p, Effect::AirSupremacy)) {
                const Params& pr = paramsOf(p, *as);
                if (frame_ >= p.airReady && int(draw(100)) < pr.v2) {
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
            out.cashDelta[h] += int64_t(k.cost) * pct / 10000;
        }
        if (!k.building && k.t3 && !k.epic && !k.type.empty() &&
            std::find(p.killedTypes.begin(), p.killedTypes.end(), k.type) == p.killedTypes.end()) {
            p.killedTypes.push_back(k.type); // 逆向工程：本局敌方 T3+ 非史诗单位型号去重记录
        }
    }
    if (const Grant* dv = grantOf(p, Effect::DoubleVein)) {
        const Params& pr = paramsOf(p, *dv);
        for (const auto& u : facts.unloads) {
            if (!u.full) continue;
            ++p.veinCount;
            if (p.veinCount % std::max(1, pr.v1) == 0)
                out.cashDelta[h] += int64_t(u.baseValue) * pr.v2 / 10000;
        }
    }
}
} // namespace hex
