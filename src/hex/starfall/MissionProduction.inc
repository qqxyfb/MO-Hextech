// Included after missionControlled and the per-map missionOrderAllowed gate.
// Debits, cancellations, refunds and queue advancement remain native. gRuns
// is only a projection for the existing mobile-unit order queries.
struct MissionProduction {
private:
    using Ledger = hex::campaign::ProductionLedger;
    using Order = hex::campaign::ProductionOrder;
    Ledger ledger;

    static bool ready() {
        return gDriver && gLocal == 0 && gHouses.size() == 1 && gHouses.front() &&
               gHouses.front() == HouseClass::CurrentPlayer && gHouses.front()->IsHumanPlayer;
    }
    static int nativeLane(TechnoTypeClass* type) {
        if (!type) return -1;
        const int line = lineOf(type);
        if (line >= 0 && line < Ledger::mobile) return line;
        const auto category = categoryOf(type);
        if (category == hex::Category::Defense) return Ledger::defenses;
        if (category == hex::Category::Production) return Ledger::facilities;
        return -1;
    }
    static int lane(TechnoTypeClass* type) {
        return type && type->Cost > 0 && missionOrderAllowed(type) ? nativeLane(type) : -1;
    }
    static int savedLane(const hex::Id& id) {
        auto* type = TechnoTypeClass::Find(id.c_str());
        return type && id == type->ID ? lane(type) : -1;
    }
    struct Factories {
        Ledger::Orders orders;
        std::array<TechnoTypeClass*,Ledger::count> types{};
        std::array<bool,Ledger::count> blocked{};
    };
    static Factories sample() {
        Factories out;
        for (auto* factory : FactoryClass::Array) {
            if (!factory || factory->Owner != gHouses.front()) continue;
            auto* u = factory->Object;
            if (!u || (u->IsOnMap && !u->InLimbo)) continue;
            auto* type = u->GetTechnoType();
            if (!type) continue;
            const int i = nativeLane(type);
            if (i < 0) continue;
            auto& order = out.orders[i];
            // DemandProduction sets both TechnoClass::Value and the outstanding
            // Balance from the actual price. Balance alone is never a paid total.
            if (order.object || !missionControlled(u) || lane(type) != i ||
                u->Value <= 0 || factory->QueuedObjects.Count < 0 ||
                factory->QueuedObjects.Count > 4096) {
                out.blocked[i] = true;
                continue;
            }
            order.factory = factory->UniqueID;
            order.object = u->UniqueID;
            order.model = type->ID;
            order.total = u->Value;
            order.remaining = factory->Balance;
            order.stage = factory->Production.Value;
            order.suspended = factory->IsSuspended;
            order.onHold = factory->OnHold;
            // Queue order is verified on load, never used to award a streak.
            order.queue = 2166136261u;
            for (auto* queued : factory->QueuedObjects) {
                if (!queued) { out.blocked[i] = true; break; }
                for (unsigned char c : std::string_view(queued->ID))
                    order.queue = (order.queue ^ c) * 16777619u;
                order.queue *= 16777619u;
            }
            if (!order.valid()) out.blocked[i] = true;
            out.types[i] = type;
        }
        for (int i = 0; i < Ledger::count; ++i) if (out.blocked[i]) out.orders[i] = {};
        return out;
    }
    static bool placed(const Order& order) {
        if (!order.object || !order.nearCompletion()) return false;
        for (auto* u : TechnoClass::Array) {
            if (!u || u->UniqueID != order.object) continue;
            auto* type = u->GetTechnoType();
            return u->IsOnMap && !u->InLimbo && u->IsAlive && u->Health > 0 &&
                   missionControlled(u) && u->Value == order.total &&
                   lane(type) >= 0 && order.model == type->ID;
        }
        return false;
    }
    static bool inProduction(TechnoTypeClass* type, const Order& order) {
        if (!order.object || order.model != type->ID) return false;
        for (auto* factory : FactoryClass::Array) {
            if (!factory || factory->Owner != gHouses.front() || factory->UniqueID != order.factory) continue;
            auto* u = factory->Object;
            return u && u->UniqueID == order.object && u->GetTechnoType() == type &&
                   (!u->IsOnMap || u->InLimbo) && missionControlled(u) && u->Value == order.total &&
                   factory->Balance >= 0 && factory->Balance <= order.total;
        }
        return false;
    }
    static hex::Stats stats(TechnoTypeClass* type, const hex::ProductionRun& run) {
        const auto& session = gDriver->current();
        if (session.matchConfig().campaignFixed) {
            // A briefing or arrival witness can be outside the current card's
            // paid model list (e.g. SMCV in SHBD). Never price it by category.
            const auto& grants = session.view(0).grants;
            if (grants.size() != 1 || !missionOrderApplies(grants.front().card,type)) return {};
        }
        return session.query(0, categoryOf(type), type->ID, &run, productTags(0,type));
    }

public:
    // Observe before processing picks. A card acquired mid-order affects the
    // next order only, even if the current object is suspended or out of funds.
    void observe() {
        if (!ready()) return;
        const auto f = sample();
        for (int i = 0; i < Ledger::count; ++i) {
            auto& line = ledger.lines[i];
            const auto& now = f.orders[i];
            if (f.blocked[i]) line = {};
            else {
                const bool delivered = i < Ledger::mobile && !now.same(line.order) && placed(line.order);
                line.observe(now, delivered, [&](const hex::ProductionRun& run) {
                    return stats(f.types[i],run).buildTimeBP;
                });
            }
            if (i < Ledger::mobile) gRuns[0][i] = line.run;
        }
    }

    int buildBP(FactoryClass* f, int normal) const {
        if (!ready() || !f || f->Owner != gHouses.front() || !f->Object) return normal;
        auto* type = f->Object->GetTechnoType();
        const int i = lane(type);
        if (i < 0 || !missionControlled(f->Object)) return 10000;
        const auto& line = ledger.lines[i];
        return line.order.object == f->Object->UniqueID && line.order.factory == f->UniqueID &&
               line.order.model == type->ID ? line.timeBP : 10000;
    }

    // AbandonProduction re-queries the type's price before subtracting Balance.
    // Only pin the exact live order. DemandProduction installs the next object
    // before querying its price, so the new unit can use the new card set.
    int lockedPrice(TechnoTypeClass* type) const {
        const int i = lane(type);
        if (i < 0 || !ready()) return 0;
        const auto& line = ledger.lines[i];
        return inProduction(type,line.order) && stats(type,line.run).priceBP != 10000 ?
               line.order.total : 0;
    }

    hex::Stats preview(TechnoTypeClass* type) const {
        const int i = lane(type);
        if (i < 0 || !ready()) return {};
        const auto& line = ledger.lines[i];
        const bool same = inProduction(type,line.order);
        return stats(type,line.preview(!same && placed(line.order),same));
    }

    std::string save() const {
        if (!ready()) return {};
        return ledger.save(sample().orders);
    }

    bool load(const std::string& bytes) {
        if (!ready()) return false;
        const auto f = sample();
        Ledger temp;
        if (!temp.load(bytes,f.orders,savedLane)) return false;
        for (int i = 0; i < Ledger::count; ++i) {
            const auto& line = temp.lines[i];
            if (f.blocked[i] && line.run.completed) return false;
            // Supported build-time modifiers are reductions. New grants may have
            // reduced today's quote, never the locked budget from an older order.
            if (line.order.object) {
                const auto current = stats(f.types[i],line.run).buildTimeBP;
                if (line.timeBP < current) return false;
                // A fixed mission has at most one pick. The only earlier
                // budget possible before that pick was the native one.
                if (gDriver->current().matchConfig().campaignFixed &&
                    line.timeBP != current && line.timeBP != 10000) return false;
            }
        }
        ledger = std::move(temp);
        for (int i = 0; i < Ledger::mobile; ++i) gRuns[0][i] = ledger.lines[i].run;
        return true;
    }
};
