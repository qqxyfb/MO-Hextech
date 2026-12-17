#include "hex/world/FactsTracker.h"
#include <algorithm>
#include <set>

namespace hex {
namespace {
bool nodeMatches(const Id& want, const WorldObject& o) {
    return o.type == want || std::find(o.upgrades.begin(), o.upgrades.end(), want) != o.upgrades.end();
}
} // namespace

void FactsTracker::reset() {
    active_.clear();
    generations_.clear();
    initialBase_.clear();
    initialBaseAssigned_.clear();
    nodeState_.clear();
}

Key FactsTracker::generation(Key uniqueId) const {
    auto it = generations_.find(uniqueId);
    return it == generations_.end() ? 0 : it->second;
}

bool FactsTracker::tracked(Key uniqueId) const {
    return active_.count(uniqueId) != 0;
}

WorldResult FactsTracker::step(const WorldSnapshot& snap) {
    WorldResult out;
    const int houses = int(snap.houses.size());
    out.facts.resize(houses);
    for (int h = 0; h < houses; ++h) {
        out.facts[h].active = snap.houses[h].active;
        out.facts[h].team = snap.houses[h].team;
        out.facts[h].balance = snap.houses[h].balance;
    }
    if (snap.loadReset) {
        active_.clear();
        initialBase_.clear();
        initialBaseAssigned_.clear();
        nodeState_.assign(houses, {false, false, false});
    }
    if (int(nodeState_.size()) != houses) nodeState_.resize(houses, {false, false, false});

    std::map<Key, Tracked> next;
    std::set<int> newConstructionYards;
    for (const auto& o : snap.objects) {
        if (!o.uniqueId) continue;
        const auto old = active_.find(o.uniqueId);
        Key gen;
        if (old != active_.end()) {
            gen = old->second.generation;
            if (old->second.owner != o.owner) {
                out.notes.push_back({o.owner, "ownerChange " + o.type + " id=" + std::to_string(o.uniqueId) +
                    " from=" + std::to_string(old->second.owner) + " to=" + std::to_string(o.owner)});
                // 初始基地被占领：原归属不再保留初始基地身份，占领方也不视为初始基地
                auto base = initialBase_.find(old->second.owner);
                if (base != initialBase_.end() && base->second == o.uniqueId) initialBase_.erase(base);
            }
        } else {
            gen = ++generations_[o.uniqueId]; // 新对象或复用编号：代次递增
        }
        Tracked t;
        t.kind = o.kind;
        t.type = o.type;
        t.owner = o.owner;
        t.maxHealth = o.maxHealth;
        t.paid = o.paid;
        t.x = o.x;
        t.y = o.y;
        t.aircraft = o.aircraft;
        t.fighter = o.fighter;
        t.epic = o.epic;
        t.t3 = o.t3;
        t.generation = gen;
        t.deathConfirmed=snap.deaths.count(o.uniqueId) ||
            (old!=active_.end() && old->second.owner==o.owner && old->second.deathConfirmed);
        next[o.uniqueId] = t;
        // 初始基地：本局首次出现的建造场，且该席位尚未确定初始基地
        if (old == active_.end() && o.kind == ObjectKind::Building && o.constructionYard &&
            o.owner >= 0 && o.owner < houses) {
            newConstructionYards.insert(o.owner);
            if (!initialBaseAssigned_[o.owner]) {
                initialBase_[o.owner] = o.uniqueId;
                initialBaseAssigned_[o.owner] = true;
                out.notes.push_back({o.owner, "initialBase " + o.type + " id=" + std::to_string(o.uniqueId)});
            }
        }
    }

    // 消失对象：区分出售、损失与初始基地失守；每个对象只结算一次
    for (const auto& [id, tr] : active_) {
        if (next.count(id)) continue;
        const bool sold = std::find(snap.soldBuildings.begin(), snap.soldBuildings.end(), id) != snap.soldBuildings.end();
        if (tr.owner >= 0 && tr.owner < houses) {
            const bool mcv = tr.kind == ObjectKind::Vehicle &&
                (tr.type == "AMCV" || tr.type == "SMCV" || tr.type == "PCV" || tr.type == "FMCV");
            if (sold) {
                out.notes.push_back({tr.owner, "sold " + tr.type + " id=" + std::to_string(id)});
            } else if (mcv && newConstructionYards.count(tr.owner)) {
                // 基地车展开为建造场：属于形态转换，不计为载具损失
                out.notes.push_back({tr.owner, "deployed " + tr.type + " id=" + std::to_string(id)});
            } else {
                Loss loss;
                loss.building = tr.kind == ObjectKind::Building;
                loss.maximumHealth = tr.maxHealth;
                loss.paid = tr.paid;
                loss.x = tr.x;
                loss.y = tr.y;
                loss.aircraft = tr.aircraft;
                loss.fighter = tr.fighter;
                loss.epic = tr.epic;
                loss.t3 = tr.t3;
                loss.type = tr.type;
                out.facts[tr.owner].losses.push_back(loss);
                out.notes.push_back({tr.owner, std::string(loss.building ? "buildingLost " : "unitLost ") +
                    tr.type + " id=" + std::to_string(id)});
            }
        }
        for (auto it = initialBase_.begin(); it != initialBase_.end(); ) {
            if (it->second != id) {
                ++it;
                continue;
            }
            const int owner = it->first;
            if(!sold && snap.confirmDeaths && !tr.deathConfirmed && !snap.deaths.count(id)) {
                // Packing removes the yard without killing it. Follow the next deployment.
                initialBaseAssigned_[owner]=false;
                out.notes.push_back({owner,"initialBasePacked "+tr.type});
            } else if (!sold && owner >= 0 && owner < houses && tr.owner == owner) {
                if (snap.houses[owner].active) out.facts[owner].initialBaseKilled = true;
                out.notes.push_back({owner, "initialBaseLost " + tr.type + " id=" + std::to_string(id)});
            }
            it = initialBase_.erase(it);
        }
    }
    active_ = std::move(next);

    // 科技节点：去重后的有效实例；易主后按新归属重算
    for (int h = 0; h < houses; ++h) {
        for (int n = 0; n < 3; ++n) {
            bool present = false;
            const auto& want = snap.houses[h].nodeTypes[n];
            if (!want.empty()) {
                for (const auto& o : snap.objects) {
                    if (o.owner == h && o.kind == ObjectKind::Building && o.operational &&
                        nodeMatches(want, o)) {
                        present = true;
                        break;
                    }
                }
            }
            out.facts[h].nodes[n] = present;
            if (present != nodeState_[h][n]) {
                out.notes.push_back({h, std::string(present ? "nodeGained " : "nodeLost ") + std::to_string(n + 1)});
                nodeState_[h][n] = present;
            }
        }
    }
    return out;
}
} // namespace hex
