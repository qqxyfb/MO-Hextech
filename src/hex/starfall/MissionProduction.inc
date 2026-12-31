// Included after missionControlled and the per-map missionOrderAllowed gate.
// Debits, cancellations, refunds and queue advancement remain native. gRuns
// is only a projection for the existing mobile-unit order queries.
struct MissionProduction {
private:
    using Ledger = hex::campaign::ProductionLedger;
    using Order = hex::campaign::ProductionOrder;
    Ledger ledger;
    // Interrupted orders cannot advance a streak. Inherited objects also
    // lack proof of a player purchase (controller handoff or native SetObject).
    unsigned interrupted = 0, inherited = 0;
    bool paused = false;

    static bool ready() {
        return gDriver && gLocal == 0 && gHouses.size() == 1 && gHouses.front() &&
               gHouses.front() == HouseClass::CurrentPlayer && gHouses.front()->IsHumanPlayer &&
               !gHouses.front()->IsObserver();
    }
    static int nativeLane(TechnoTypeClass* type) {
        if (!type) return -1;
        const int line = lineOf(type);
        if (line >= 0 && line < Ledger::mobile) return line;
        const auto category = categoryOf(type);
        if (category == hex::Category::Defense) return Ledger::defenses;
        if (category == hex::Category::Production || category == hex::Category::Building) return Ledger::facilities;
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
    static bool placed(const hex::campaign::ProductionLine& line) {
        const auto& order=line.order;
        if (!order.object || !order.nearCompletion(line.timeBP)) return false;
        for (auto* u : TechnoClass::Array) {
            if (!u || u->UniqueID != order.object) continue;
            auto* type = u->GetTechnoType();
            return u->IsOnMap && !u->InLimbo && u->IsAlive && u->Health > 0 &&
                   missionControlled(u) && u->Value == order.total &&
                   lane(type) >= 0 && order.model == type->ID;
        }
        return false;
    }
    static bool inProduction(TechnoTypeClass* type, const Order& order, bool checkControl = true) {
        if (!type || !order.object || order.model != type->ID || gHouses.size() != 1 || !gHouses[0]) return false;
        for (auto* factory : FactoryClass::Array) {
            if (!factory || factory->Owner != gHouses.front() || factory->UniqueID != order.factory) continue;
            auto* u = factory->Object;
            return u && u->Owner == gHouses[0] && u->UniqueID == order.object && u->GetTechnoType() == type &&
                   (!u->IsOnMap || u->InLimbo) && (!checkControl || missionControlled(u)) &&
                   u->Value == order.total && factory->Balance >= 0 && factory->Balance <= order.remaining &&
                   factory->Production.Value >= order.stage && factory->Production.Value <= 54;
        }
        return false;
    }
    static unsigned formalGrants() {
        const auto& session = gDriver->current();
        return session.matchConfig().campaignSix() ? unsigned(session.view(0).grants.size()) : 0;
    }
    static bool atStart(const char* id, TechnoTypeClass* type, unsigned opened) {
        if (!opened || !type) return false;
        const auto& grants = gDriver->current().view(0).grants;
        if (opened > grants.size()) return false;
        for (unsigned i=0;i<opened;++i)
            if (grants[i].card == id) return missionOrderApplies(id,type);
        return false;
    }
    static bool batchEligible(const hex::Id& model, unsigned opened) {
        if (!opened || model.empty()) return false;
        auto* type = TechnoTypeClass::Find(model.c_str());
        return type && model==type->ID && categoryOf(type)==hex::Category::Vehicle &&
               !productTags(0,type).logistics && atStart("HX_U_STR_08",type,opened);
    }
    static hex::Stats stats(TechnoTypeClass* type, const hex::ProductionRun& run,
                            unsigned limit=~0u) {
        // Apply only the grants authorized for this exact product. A story
        // witness (e.g. SMCV in SHBD) must not inherit another card's discount.
        const auto& session = gDriver->current();
        const auto& grants = session.view(0).grants;
        unsigned mask=0;
        for (unsigned i=0; i<grants.size() && i<limit && i<32; ++i)
            if (missionOrderApplies(grants[i].card,type)) mask|=1u<<i;
        if (!mask) return {};
        return session.campaignQuote(categoryOf(type),type->ID,run,productTags(0,type),mask);
    }

    static bool protectedBuilding(BuildingClass* b) {
        if (!b || !b->Type) return true;
        const std::string_view id = b->Type->ID;
        return id=="CAWA2A" || id=="CAWA2B" || id=="CAWA2C" || id=="CAWA2D";
    }
public:
    // A01 01000229 (MindControlBase, action 123) changes the owner, then
    // records BOTH the original European house and the American controller.
    // It is the scripted handover, not permission to use an allied factory.
    static bool plant(BuildingClass* b) {
        if (!ready() || !b || b->Owner != gHouses[0] || protectedBuilding(b) ||
            b->MindControlledBy || b->MindControlledByAUnit) return false;
        if (!b->MindControlledByHouse) return missionControlled(b);
        const auto& m = gDriver->current().matchConfig();
        auto* from = b->OriginallyOwnedByHouse;
        if (!m.campaign || m.campaignFixed || m.campaignId.rfind("AREDDAWN.MAP/",0) != 0 ||
            b->MindControlledByHouse != gHouses[0] || gHouses[0]->ArrayIndex != 0 ||
            !from || HouseClass::Array.Count < 2 || HouseClass::Array.GetItem(1) != from ||
            !from->Type || std::string_view(from->Type->ID) != "Europeans") return false;
        const std::string_view id = b->Type->ID;
        return id == "GACNST" || id == "GAPILE" || id == "GAWEAP" || id == "GAREFN" ||
               id == "GAAIRC" || id == "GADEPO" || id == "GAPOWR" || id == "GAGUN" ||
               id == "GASNPR" || id == "GAPILL" || id == "NASAM" ||
               id == "GAGATE_C" || id == "GAGATE_D";
    }
    bool hasConsumers() const {
        if (!ready()) return false;
        for (auto* b : gHouses[0]->Buildings)
            if (operational(b) && plant(b) && !b->BeingWarpedOut && !b->Deactivated &&
                !b->IsUnderEMP() && b->Type->PowerDrain > 0) return true;
        return false;
    }
    void refreshPower() const {
        if (!ready()) return;
        // Recompute from the native contribution. Do not multiply a saved
        // drain again, force an outage to end or write a shared building type.
        const auto& session = gDriver->current();
        const int bp = session.query(0,hex::Category::Building).powerDrainBP;
        const int superBP = session.query(0,hex::Category::Superweapon).powerDrainBP;
        if (bp != gDrainBP[0] || superBP != gSuperDrain[0]) {
            gDrainBP[0] = bp;
            gSuperDrain[0] = superBP;
            gHouses[0]->RecheckPower = true;
        }
    }
    int drain(int native, BuildingClass* b) const {
        if (native <= 0 || !plant(b) || !gDriver->current().hasEffect(0,hex::Effect::PowerSaving))
            return native;
        return hex::runtime::powerDrain(native,gDrainBP[0]);
    }
    void suspend() {
        if (paused) return;
        paused = true;
        // Undo only a matching, still-running step written by applyBuildTime.
        // Its elapsed ticks, paid stages and native suspension remain intact.
        for (auto* factory : FactoryClass::Array) {
            if (!factory || !factory->Object || gHouses.size() != 1 ||
                factory->Owner != gHouses[0] || factory->IsSuspended || factory->OnHold) continue;
            auto* type = factory->Object->GetTechnoType();
            const int i = nativeLane(type);
            if (i < 0) continue;
            auto& stage = factory->Production;
            const auto& line = ledger.lines[i];
            if (line.timeBP >= 10000 || stage.Rate <= 1 || stage.Value != line.order.stage ||
                factory->UniqueID != line.order.factory || !inProduction(type,line.order,false) ||
                !stage.Timer.IsTicking() || stage.Timer.GetTimeLeft() <= 0) continue;
            const int duration = hex::runtime::stageDuration(stage.Rate,stage.Value,line.timeBP);
            if (duration < stage.Rate && stage.Timer.TimeLeft == duration)
                stage.Timer.TimeLeft = stage.Rate;
        }
        for (auto& line : ledger.lines) {
            line.run = {};
            line.opened = 0;
            line.timeBP = 10000;
        }
        gRuns[0] = {};
    }

    // The price hook can precede the first frame that observes the loss of
    // control. The caller already identified the originating House instance.
    // No card query, model-wide discount or new AI quote is allowed here.
    int suspendedPrice(TechnoTypeClass* type) const {
        if (!paused && ready()) return 0;
        const int i = nativeLane(type);
        if (i < 0 || (inherited & (1u << i))) return 0;
        const auto& order = ledger.lines[i].order;
        return inProduction(type,order,false) ? order.total : 0;
    }

    void resume() {
        if (!paused || !ready()) return;
        const auto f = sample();
        const unsigned oldInherited = inherited;
        inherited = interrupted = 0;
        for (int i=0; i<Ledger::count; ++i) {
            const auto& current = f.orders[i];
            auto& line = ledger.lines[i];
            const auto bit = 1u << i;
            if (current.object) {
                interrupted |= bit;
                if ((oldInherited & bit) || !current.follows(line.order)) inherited |= bit;
            }
            line = {};
            line.order = current;
        }
        paused = false;
    }

    // Inspect before observe() consumes the placement. The caller owns the
    // separate construction-complete event and any one-shot upgrade state.
    int paidInfantry(TechnoClass* unit) const {
        if (paused || (inherited & 1u) || !ready() || !unit || !missionControlled(unit) || !unit->IsOnMap ||
            unit->InLimbo || !unit->IsAlive || unit->Health <= 0) return 0;
        auto* type = unit->GetTechnoType();
        if (lane(type) != 0) return 0;
        const auto& line = ledger.lines[0];
        const auto& order = line.order;
        return order.object == unit->UniqueID && order.model == type->ID &&
               order.nearCompletion(line.timeBP) && unit->Value == order.total ? order.total : 0;
    }
    int paidHero(TechnoClass* unit) const {
        const int paid=paidInfantry(unit);
        return paid && hex::runtime::hero(unit->GetTechnoType()->ID) ? paid : 0;
    }
    bool veteranRecruit(TechnoClass* unit) const {
        return !(interrupted & 1u) && paidInfantry(unit)>0 &&
               atStart("HX_U_INF_10",unit->GetTechnoType(),ledger.lines[0].opened);
    }
    bool paidBuilding(BuildingClass* b) const {
        if (!ready() || !b || !b->Type || !b->IsOnMap || b->InLimbo ||
            !b->IsAlive || b->Health <= 0 || !missionControlled(b)) return false;
        const int i = lane(b->Type);
        if (paused || i < Ledger::mobile || (inherited & (1u << i))) return false;
        const auto& order = ledger.lines[i].order;
        return order.object == b->UniqueID && order.model == b->Type->ID &&
               b->Value == order.total && order.nearCompletion(ledger.lines[i].timeBP);
    }

    // Observe before processing picks. A card acquired mid-order affects the
    // next order only, even if the current object is suspended or out of funds.
    void observe() {
        if (paused || !ready()) return;
        const auto f = sample();
        for (int i = 0; i < Ledger::count; ++i) {
            auto& line = ledger.lines[i];
            const auto& now = f.orders[i];
            const auto bit = 1u << i;
            const bool spanning = (interrupted & bit) != 0;
            if (spanning && !now.follows(line.order)) {
                interrupted &= ~bit;
                inherited &= ~bit;
            }
            if (f.blocked[i]) line = {};
            else if (now.object && now.stage == 54 && !now.follows(line.order)) {
                // FactoryClass::SetObject (0x4C9E10) directly installs a
                // completed object with no debt or observed payment. A valid
                // Value field alone cannot authorize an upgrade or refund.
                line = {};
                line.order = now;
                interrupted |= bit;
                inherited |= bit;
            } else {
                const bool delivered = !spanning && i < Ledger::mobile && !now.same(line.order) && placed(line);
                const bool batch = delivered && batchEligible(line.order.model,line.opened);
                line.observe(now, delivered, batch, formalGrants(), [&](const hex::ProductionRun& run) {
                    return stats(f.types[i],run).buildTimeBP;
                });
            }
            if (i < Ledger::mobile) gRuns[0][i] = line.run;
        }
    }

    int buildBP(FactoryClass* f, int normal) const {
        if (paused || !ready()) return 10000;
        if (!f || f->Owner != gHouses.front() || !f->Object) return normal;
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
        if (paused || i < 0 || !ready()) return 0;
        const auto& line = ledger.lines[i];
        return inProduction(type,line.order) &&
               ((interrupted & (1u << i)) || stats(type,line.run).priceBP != 10000) ?
               line.order.total : 0;
    }

    hex::Stats preview(TechnoTypeClass* type) const {
        const int i = lane(type);
        if (paused || i < 0 || !ready()) return {};
        const auto& line = ledger.lines[i];
        if (interrupted & (1u << i)) return stats(type,{});
        const bool same = inProduction(type,line.order);
        const bool delivered = !same && placed(line);
        const bool batch = delivered && batchEligible(line.order.model,line.opened);
        return stats(type,line.preview(delivered,same,batch));
    }

    std::string save() const {
        if (paused || !ready()) return {};
        auto data = ledger.save(sample().orders);
        if (interrupted && !data.empty())
            data = "MPS1 " + std::to_string(interrupted) + " " + std::to_string(inherited) + "\n" + data;
        return data.size() <= Ledger::maxBytes ? data : std::string{};
    }

    bool load(const std::string& bytes) {
        if (paused || !ready() || bytes.size() > Ledger::maxBytes) return false;
        unsigned held = 0, foreign = 0;
        size_t offset = 0;
        if (bytes.compare(0,5,"MPS1 ") == 0) {
            const auto end = bytes.find('\n');
            if (end == bytes.npos || end > 31) return false;
            std::istringstream prefix(bytes.substr(5,end-5));
            prefix.imbue(std::locale::classic());
            if (!(prefix >> held >> foreign) || !held || held >= (1u << Ledger::count) ||
                (foreign & ~held) || bytes.substr(0,end) !=
                    "MPS1 " + std::to_string(held) + " " + std::to_string(foreign)) return false;
            offset = end+1;
        }
        const auto f = sample();
        Ledger temp;
        if (!temp.load(bytes.substr(offset),f.orders,savedLane)) return false;
        for (int i = 0; i < Ledger::count; ++i) {
            const auto& line = temp.lines[i];
            if (f.blocked[i] && line.run.completed) return false;
            if ((held & (1u << i)) && (!line.order.object || line.run.completed || line.opened ||
                                      line.timeBP != 10000)) return false;
            if (line.opened > formalGrants()) return false;
            if (line.run.batch && !batchEligible(line.run.model,
                    line.order.object ? line.opened : formalGrants())) return false;
            if (line.order.object && gDriver->current().matchConfig().campaignSix()) {
                // Back-to-back grants can change the quote repeatedly while a
                // paused order is still locked at an intermediate budget.
                if (line.timeBP != stats(f.types[i],line.run,line.opened).buildTimeBP) return false;
            } else if (line.order.object) {
                // Earlier formats did not record a grant prefix.
                const auto current = stats(f.types[i],line.run).buildTimeBP;
                if (line.timeBP < current) return false;
                // A fixed mission has at most one pick. The only earlier
                // budget possible before that pick was the native one.
                if (gDriver->current().matchConfig().campaignFixed &&
                    line.timeBP != current && line.timeBP != 10000) return false;
            }
        }
        interrupted = held;
        inherited = foreign;
        ledger = std::move(temp);
        for (int i = 0; i < Ledger::mobile; ++i) gRuns[0][i] = ledger.lines[i].run;
        return true;
    }
};
