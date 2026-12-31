// A01 uses GAREFN (DockUnload=yes, FreeUnit=CMIN). CMIN names CMON as its
// unloading class. Both use the same native store; never infer ore from a
// wallet change, a trigger payment or a factory refund.
struct MissionMining {
private:
    struct Cargo {
        DWORD dock = 0;
        int value = 0;
        bool cmon = false, unloading = false;
        std::array<float,4> bins{};
    };
    struct Sample {
        int owner = -1, harvested = 0;
        std::set<DWORD> docks;
        std::map<DWORD, Cargo> miners;
        bool working = false;

        // A canonical binary record of the already committed native inputs.
        // Do not trust saved pointers or use saved money to modify the world.
        std::string encode() const {
            if (owner < 0 || docks.size() > 4096 || miners.size() > 4096) return {};
            std::string data = "MOR\1";
            const auto word = [&](std::uint32_t n) {
                for (unsigned shift = 0; shift < 32; shift += 8)
                    data.push_back(static_cast<char>((n >> shift) & 0xff));
            };
            word(owner);
            word(harvested);
            word(static_cast<std::uint32_t>(docks.size()));
            for (auto id : docks) word(id);
            word(static_cast<std::uint32_t>(miners.size()));
            for (const auto& [id, cargo] : miners) {
                word(id);
                word(cargo.dock);
                word(cargo.value);
                word(unsigned(cargo.cmon) | unsigned(cargo.unloading) << 1);
                for (float amount : cargo.bins) {
                    std::uint32_t bits;
                    static_assert(sizeof(bits) == sizeof(amount));
                    std::memcpy(&bits, &amount, sizeof(bits));
                    word(bits);
                }
            }
            return data;
        }
    } previous;

    static bool enabled() {
        if (!gDriver || gHouses.size() != 1 || !gHouses[0]) return false;
        for (const auto& grant : gDriver->current().view(0).grants)
            if (grant.card == "HX_U_ECO_01" || grant.card == "HX_A_ECO_01") return true;
        return false;
    }

    static Sample sample() {
        Sample s;
        if (gHouses.size() != 1 || !gHouses[0]) return s;
        auto* owner = gHouses[0];
        s.owner = owner->ArrayIndex;
        s.harvested = owner->HarvestedCredits;
        std::vector<BuildingClass*> plants;
        for (auto* b : owner->Buildings) {
            if (!operational(b) || !missionControlled(b) || b->BeingWarpedOut || b->Deactivated ||
                b->IsUnderEMP() || !b->IsPowerOnline() || !b->Type->Refinery || !b->Type->DockUnload ||
                b->Type->NumberOfDocks < 1 || std::string_view(b->Type->ID) != "GAREFN") continue;
            plants.push_back(b);
            s.docks.insert(b->UniqueID);
        }
        if (plants.empty()) return s;
        for (auto* miner : UnitClass::Array) {
            if (!usable(miner) || miner->Owner != owner || !miner->Type || !miner->Type->Harvester ||
                !missionOwned(miner) || miner->Transporter || miner->Deactivated || miner->IsUnderEMP()) continue;
            const std::string_view model(miner->Type->ID);
            Cargo cargo;
            cargo.cmon = model == "CMON";
            if (!cargo.cmon && (model != "CMIN" || miner->Type->Storage <= 0)) continue;
            bool compatible = false;
            for (auto* b : plants) {
                if (miner->Type->Dock.FindItemIndex(b->Type) < 0) continue;
                compatible = true;
                if (b->ContainsLink(miner) || miner->ContainsLink(b)) {
                    cargo.dock = b->UniqueID;
                    break;
                }
            }
            if (!compatible) continue;
            const auto& bin = miner->Tiberium;
            cargo.bins = {bin.Tiberium1, bin.Tiberium2, bin.Tiberium3, bin.Tiberium4};
            if (std::any_of(cargo.bins.begin(), cargo.bins.end(),
                [](float n) { return !std::isfinite(n) || n < 0; })) continue;
            cargo.value = bin.GetTotalValue();
            if (cargo.value < 0) continue;
            cargo.unloading = cargo.cmon || miner->Unloading ||
                miner->CurrentMission == Mission::Unload || miner->CurrentMission == Mission::Enter;
            // An idle, empty truck and a building alone do not establish harvesting.
            s.working |= cargo.value > 0 || miner->IsHarvesting;
            s.miners.emplace(miner->UniqueID, cargo);
        }
        return s;
    }

    static int delivery(const Sample& before, const Sample& after, DWORD id, const Cargo& now) {
        const auto it = before.miners.find(id);
        if (it == before.miners.end()) return 0;
        const auto& old = it->second;
        // The last chunk can clear the radio link and switch back to CMIN.
        const DWORD dock = now.dock ? now.dock : old.dock;
        if (!dock || !before.docks.count(dock) || !after.docks.count(dock) ||
            (old.dock && old.dock != dock) || (!old.unloading && !now.unloading) ||
            now.value >= old.value || now.bins == old.bins) return 0;
        for (size_t i = 0; i < old.bins.size(); ++i)
            if (now.bins[i] > old.bins[i]) return 0;
        return old.value - now.value;
    }

public:
    // Called once before FrameDriver::advance. The core applies both mining
    // multipliers before rounding. Only EngineWorldPort commits the cash delta.
    bool tick(hex::Facts& facts) {
        auto next = sample();
        if (enabled() && previous.owner == next.owner) {
            const auto earned = std::int64_t(next.harvested) - previous.harvested;
            std::int64_t total = 0;
            std::vector<hex::Unload> drops;
            for (const auto& [id, cargo] : next.miners) {
                const int value = delivery(previous, next, id, cargo);
                if (!value) continue;
                drops.push_back({value, false, id});
                total += value;
            }
            // Require independent native credit evidence. A mismatch consumes
            // the observation without creating a debt for a later script grant.
            if (total && earned >= total)
                facts.unloads.insert(facts.unloads.end(), drops.begin(), drops.end());
            if (total && traceEnabled)
                log("campaign ore observed=" + std::to_string(total) +
                    " harvested=" + std::to_string(earned) + " accepted=" + std::to_string(earned >= total));
        }
        previous = std::move(next);
        return previous.working;
    }

    void revokeIfLost(TechnoClass* unit) {
        if (!unit || missionControlled(unit)) return;
        previous.miners.erase(unit->UniqueID);
        if (previous.docks.erase(unit->UniqueID))
            for (auto& [id, cargo] : previous.miners)
                if (cargo.dock == unit->UniqueID) cargo.dock = 0;
    }

    std::string save() const {
        if (!enabled()) return "MOR0";
        const auto data = previous.encode();
        return !data.empty() && data == sample().encode() ? data : std::string{};
    }
    bool load(const std::string& data) {
        if (!enabled()) {
            if (data != "MOR0") return false;
            previous = {};
            return true;
        }
        auto restored = sample();
        if (data.empty() || data != restored.encode()) return false;
        previous = std::move(restored);
        return true;
    }
};
