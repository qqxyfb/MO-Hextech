// A01 uses GAREFN (DockUnload=yes, FreeUnit=CMIN). CMIN names CMON as its
// unloading class. Both use the same native store; never infer ore from a
// wallet change, a trigger payment or a factory refund.
struct MissionMining {
private:
    struct Cargo {
        DWORD dock = 0, receiver = 0;
        int value = 0;
        bool cmon = false, unloading = false, invalidReceiver = false;
        std::array<float,4> bins{};
    };
    struct Sample {
        int owner = -1, harvested = 0, points = 0;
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
            // Retain MOR1's original layout. The engine restores PointTotal
            // and MissionStatus. Re-sample those witnesses after cold load.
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

    using Holds = std::map<DWORD,hex::runtime::ExtraCargo>;
    Holds holds;

    static bool has(const char* card) {
        if (!gDriver || gHouses.size() != 1 || !gHouses[0]) return false;
        for (const auto& grant : gDriver->current().view(0).grants)
            if (grant.card == card) return true;
        return false;
    }
    static bool income() { return has("HX_U_ECO_01") || has("HX_A_ECO_01"); }
    static bool expanded() { return has("HX_A_CHR_01"); }
    static int capacity(UnitClass* unit) {
        if (!unit || !unit->Type || !unit->Type->Harvester) return 0;
        const std::string_view id = unit->Type->ID;
        if (id == "CMIN") return unit->Type->Storage;
        if (id != "CMON") return 0;
        // The unloading form omits Storage in MO 3.3.6. Never interpret
        // its zero as a full miner or erase the original CMIN capacity.
        auto* miner = UnitTypeClass::Find("CMIN");
        return miner ? miner->Storage : 0;
    }
    static bool unloading(UnitClass* miner) {
        return std::string_view(miner->Type->ID) == "CMON" || miner->Unloading ||
            miner->CurrentMission == Mission::Unload || miner->CurrentMission == Mission::Enter;
    }
    static BuildingClass* receivingPlant(UnitClass* miner) {
        // UnitClass::Mission_Unload, 0x73E0A2 -> 0x73E2BF: phase 3 looks
        // up the receiver at GetMapCoords()+AdjacentCell[6]. A radio link
        // can be released before the last handoff is observed.
        if (miner->CurrentMission != Mission::Unload || miner->MissionStatus != 3) return nullptr;
        auto pos = miner->GetMapCoords();
        const auto& offset = CellSpread::GetNeighbourOffset(6);
        pos.X += offset.X;
        pos.Y += offset.Y;
        auto* cell = MapClass::Instance.TryGetCellAt(pos);
        return cell ? cell->GetBuilding() : nullptr;
    }
    static bool allowed(UnitClass* miner) {
        return miner && miner->IsAlive && miner->Health > 0 && missionOwned(miner) &&
               missionCardApplies("HX_A_CHR_01",miner);
    }
    static bool sane(UnitClass* miner,int cap) {
        if (cap <= 0 || cap > 4096) return false;
        for (int i = 0; i < 4; ++i) {
            const float n = miner->Tiberium.GetAmount(i);
            if (!std::isfinite(n) || n < 0 || n > cap) return false;
        }
        return miner->Tiberium.GetTotalAmount() <= float(cap)+0.001f;
    }
    // On transfer, restore at most the original capacity from real mined
    // ore. Never grant the new owner a hold or money for excess cargo.
    static void release(UnitClass* miner,hex::runtime::ExtraCargo hold) {
        const int cap = capacity(miner);
        if (miner && miner->IsAlive && miner->Health > 0 && sane(miner,cap))
            hold.balance(miner->Tiberium,cap,0,true);
    }
    void rebalance() {
        Holds next;
        for (auto* miner : UnitClass::Array) {
            if (!miner) continue;
            const auto it = holds.find(miner->UniqueID);
            const bool carrying = it != holds.end();
            const int cap = capacity(miner);
            if (cap <= 0 || !allowed(miner)) {
                if (carrying) release(miner,it->second);
                continue;
            }
            auto hold = carrying ? it->second : hex::runtime::ExtraCargo{};
            const bool returning = unloading(miner);
            // Entering a refinery refills freed native slots. A disabled
            // miner retains its hold until it can operate again.
            if (usable(miner) && !miner->Deactivated && !miner->IsUnderEMP() &&
                !miner->Transporter && sane(miner,cap) &&
                (returning || miner->IsHarvesting || miner->CurrentMission == Mission::Harvest))
                hold.balance(miner->Tiberium,cap,hex::runtime::cargoStages(true,false,false,false),returning);
            if (hold.amount() > 0) next.emplace(miner->UniqueID,hold);
        }
        holds.swap(next);
    }

    static Sample sample(const Holds& cargoHolds) {
        Sample s;
        if (gHouses.size() != 1 || !gHouses[0]) return s;
        auto* owner = gHouses[0];
        s.owner = owner->ArrayIndex;
        s.harvested = owner->HarvestedCredits; // MOR1 compatibility only
        s.points = owner->PointTotal;
        std::vector<BuildingClass*> plants;
        for (auto* b : owner->Buildings) {
            if (!operational(b) || !MissionProduction::plant(b) || b->BeingWarpedOut || b->Deactivated ||
                b->IsUnderEMP() || !b->IsPowerOnline() || !b->Type->Refinery || !b->Type->DockUnload ||
                b->Type->NumberOfDocks < 1 || std::string_view(b->Type->ID) != "GAREFN") continue;
            plants.push_back(b);
            s.docks.insert(b->UniqueID);
        }
        size_t checked = 0;
        for (auto* miner : UnitClass::Array) {
            if (!miner || miner->Owner != owner || !missionOwned(miner)) continue;
            const int cap = capacity(miner);
            if (!sane(miner,cap)) continue;
            const auto it = cargoHolds.find(miner->UniqueID);
            auto bin = miner->Tiberium;
            if (it != cargoHolds.end()) {
                if (!allowed(miner) || it->second.amount() > cap/2.f) return {};
                ++checked;
                for (int i=0; i<4; ++i) bin.AddAmount(it->second.held[i],i);
            }
            Cargo cargo;
            cargo.cmon = std::string_view(miner->Type->ID) == "CMON";
            const bool running = usable(miner) && !miner->Transporter &&
                                 !miner->Deactivated && !miner->IsUnderEMP();
            bool compatible = false;
            auto* receiver = running ? receivingPlant(miner) : nullptr;
            if (running) for (auto* b : plants) {
                if (miner->Type->Dock.FindItemIndex(b->Type) < 0) continue;
                compatible = true;
                if (receiver == b) cargo.receiver = b->UniqueID;
                if (!cargo.dock && (b->ContainsLink(miner) || miner->ContainsLink(b)))
                    cargo.dock = b->UniqueID;
            }
            if (!compatible && it == cargoHolds.end()) continue;
            cargo.bins = {bin.Tiberium1, bin.Tiberium2, bin.Tiberium3, bin.Tiberium4};
            if (std::any_of(cargo.bins.begin(), cargo.bins.end(),
                [](float n) { return !std::isfinite(n) || n < 0; })) continue;
            cargo.value = bin.GetTotalValue();
            if (cargo.value < 0) continue;
            cargo.unloading = unloading(miner);
            // A stale link must never attribute another house's deposit to us.
            cargo.invalidReceiver = receiver && !cargo.receiver;
            // CMON's harvest flag can linger through the last empty frame.
            s.working |= compatible && (cargo.value > 0 || (!cargo.cmon && miner->IsHarvesting));
            if (!s.miners.emplace(miner->UniqueID, cargo).second) return {};
        }
        if (checked != cargoHolds.size()) return {};
        return s;
    }

    static int delivery(const Sample& before, const Sample& after, DWORD id, const Cargo& now) {
        const auto it = before.miners.find(id);
        if (it == before.miners.end()) return 0;
        const auto& old = it->second;
        // The last chunk can clear the radio link and switch back to CMIN.
        if (old.invalidReceiver || now.invalidReceiver ||
            (old.receiver && now.receiver && old.receiver != now.receiver)) return 0;
        const DWORD receiver = now.receiver ? now.receiver : old.receiver;
        const DWORD dock = receiver ? receiver : now.dock ? now.dock : old.dock;
        if (!dock || !before.docks.count(dock) || !after.docks.count(dock) ||
            (!receiver && old.dock && old.dock != dock) || (!old.unloading && !now.unloading) ||
            now.value >= old.value || now.bins == old.bins) return 0;
        for (size_t i = 0; i < old.bins.size(); ++i)
            if (now.bins[i] > old.bins[i]) return 0;
        // HouseClass::GiveTiberium (0x4F9610) updates Balance and PointTotal,
        // not HarvestedCredits. A link can disappear on the final transfer.
        // Points can include refinery bonuses and kills, so use only the sign
        // to corroborate a transition. Never price cargo by score or cash.
        if (!receiver && after.points <= before.points) return 0;
        return old.value - now.value;
    }

public:
    // Called once before FrameDriver::advance. The core applies both mining
    // multipliers before rounding. Only EngineWorldPort commits the cash delta.
    bool tick(hex::Facts& facts) {
        if (expanded()) rebalance();
        auto next = sample(holds);
        if (income() && previous.owner == next.owner) {
            for (const auto& [id, cargo] : next.miners) {
                const int value = delivery(previous, next, id, cargo);
                if (!value) continue;
                facts.unloads.push_back({value, false, id});
                if (traceEnabled)
                    log("campaign ore miner=" + std::to_string(id) + " base=" + std::to_string(value) +
                        " scoreDelta=" + std::to_string(std::int64_t(next.points) - previous.points));
            }
        }
        previous = std::move(next);
        return previous.working;
    }

    void revokeIfLost(TechnoClass* unit) {
        if (!unit || missionControlled(unit)) return;
        if (auto it = holds.find(unit->UniqueID); it != holds.end()) {
            for (auto* miner : UnitClass::Array)
                if (miner == unit) { release(miner,it->second); break; }
            holds.erase(it);
        }
        previous.miners.erase(unit->UniqueID);
        if (previous.docks.count(unit->UniqueID) && gHouses.size() == 1 && gHouses[0])
            for (auto* b : gHouses[0]->Buildings)
                if (b == unit && MissionProduction::plant(b)) return;
        if (previous.docks.erase(unit->UniqueID))
            for (auto& [id, cargo] : previous.miners)
                if (cargo.dock == unit->UniqueID) cargo.dock = 0;
    }

    std::string save() const {
        if (!income() && !expanded()) return "MOR0";
        const auto witness = previous.encode();
        if (witness.empty() || witness != sample(holds).encode()) return {};
        if (holds.empty()) return witness;
        if (!expanded() || holds.size() > 4096) return {};
        std::string bytes = "MCX1";
        auto word = [&](std::uint32_t value) {
            for (unsigned shift=0; shift<32; shift+=8)
                bytes.push_back(static_cast<char>((value >> shift) & 255));
        };
        word(std::uint32_t(holds.size()));
        for (const auto& [id, hold] : holds) {
            word(id);
            for (float value : hold.held) {
                std::uint32_t bits = 0;
                std::memcpy(&bits,&value,sizeof(bits));
                word(bits);
            }
        }
        return bytes + witness;
    }
    bool load(const std::string& data) {
        if (!income() && !expanded()) {
            if (data != "MOR0") return false;
            previous = {};
            holds.clear();
            return true;
        }
        MissionMining tmp;
        size_t offset = 0;
        if (data.compare(0,4,"MCX1") == 0) {
            if (!expanded() || data.size() < 8) return false;
            offset = 4;
            auto word = [&] {
                std::uint32_t value = 0;
                for (unsigned shift=0; shift<32; shift+=8)
                    value |= std::uint32_t(static_cast<unsigned char>(data[offset++])) << shift;
                return value;
            };
            const auto count = word();
            if (!count || count > 4096 || data.size() < offset + count*20u) return false;
            for (unsigned n=0; n<count; ++n) {
                const auto id = word();
                hex::runtime::ExtraCargo hold;
                for (auto& amount : hold.held) {
                    const auto bits = word();
                    std::memcpy(&amount,&bits,sizeof(bits));
                    if (!std::isfinite(amount) || amount < 0) return false;
                }
                if (!id || !(hold.amount() > 0) || !tmp.holds.emplace(id,hold).second) return false;
            }
        }
        // Native storage is already restored. Only validate a copy, never
        // redistribute ore or trigger an unload on the read path.
        tmp.previous = sample(tmp.holds);
        if (data.empty() || tmp.previous.encode() != data.substr(offset) || tmp.save() != data) return false;
        *this = std::move(tmp);
        return true;
    }
};
