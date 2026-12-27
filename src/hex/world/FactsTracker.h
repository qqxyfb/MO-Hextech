#pragma once
#include "hex/core/CardSession.h"
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace hex {

enum class ObjectKind { Building, Vehicle, Aircraft };

// 引擎无关的战局快照：适配层每帧采样后交给 FactsTracker 转换为 Facts。
struct WorldObject {
    Key uniqueId = 0;
    ObjectKind kind = ObjectKind::Vehicle;
    Id type;
    int owner = -1;              // 映射后的 House；-1 表示非参战席位
    int maxHealth = 0;
    int paid = 0;
    int x = 0, y = 0;
    bool aircraft = false, fighter = false, epic = false, t3 = false;
    bool constructionYard = false;
    bool operational = true;
    std::array<Id,3> upgrades{};
};
struct WorldHouse {
    bool active = true;
    int team = -1;
    std::int64_t balance = 0;
    std::array<Id, 3> nodeTypes;
};
struct WorldSnapshot {
    std::vector<WorldHouse> houses;
    std::vector<WorldObject> objects;
    std::vector<Key> soldBuildings; // 本帧出售/回收移除的建筑
    bool confirmDeaths=false;
    std::set<Key> deaths;
    bool loadReset = false;         // 读档后首帧：重建对象表且不产生损失
};
struct WorldNote {
    int house = -1;
    std::string text;
};
struct WorldResult {
    std::vector<Facts> facts;
    std::vector<WorldNote> notes;
};

// 对象生命周期跟踪与事实转换：唯一编号 + 代次、死亡去重、易主、初始基地、科技节点有效实例。
class FactsTracker {
public:
    WorldResult step(const WorldSnapshot& snapshot);
    void reset();
    Key generation(Key uniqueId) const;
    bool tracked(Key uniqueId) const;
private:
    struct Tracked {
        ObjectKind kind = ObjectKind::Vehicle;
        Id type;
        int owner = -1;
        int maxHealth = 0, paid = 0, x = 0, y = 0;
        bool aircraft = false, fighter = false, epic = false, t3 = false;
        bool deathConfirmed=false;
        Key generation = 0;
        // Keep the previous frame's ownership even if a snapshot repeats an ID.
        bool seen = false, existed = false, previousDeath = false;
        int previousOwner = -1;
    };
    std::map<Key, Tracked> active_;
    std::map<Key, Key> generations_;
    std::map<int, Key> initialBase_;
    std::map<int, bool> initialBaseAssigned_;
    std::vector<std::array<bool, 3>> nodeState_;
};
} // namespace hex
