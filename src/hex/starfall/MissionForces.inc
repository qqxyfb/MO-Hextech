// Mission-only Soviet and Foehn passives. The driver owns the clock and
// grants. UnitHealth owns life totals. Never edit a shared unit or SW type.
struct MissionForces {
private:
    using Key = hex::Key;
    using Frame = hex::Frame;
    struct Unit {
        std::string model;
        Key car = 0;
        Frame exit = 0, repair = 0, cloak = 0, nativeDelay = 0;
        int pulses = 0, shield = 0;
        bool borrowed = false, forced = false, synced = false;
        double original = 0, projected = 0;
    };
    struct Sync {
        std::string form;
        int x, y, shield;
        Key high;
        Frame until;
        bool confirmed = false;
    };
    std::map<Key,Unit> units;
    std::map<Key,Sync> pending;
    std::map<std::string,hex::runtime::Cycle> cycles;

    static bool ready() {
        return gDriver && gCatalog && gHouses.size() == 1 && gHouses[0] &&
            gHouses[0] == HouseClass::CurrentPlayer && gHouses[0]->IsHumanPlayer &&
            !gHouses[0]->IsObserver();
    }
    // During a cold restore the session is present before the UI card cache.
    static bool held(const char* card) {
        if (!ready()) return false;
        const auto& grants = gDriver->current().view(0).grants;
        return std::any_of(grants.begin(), grants.end(), [card](const auto& g) { return g.card == card; });
    }
    static std::string_view model(TechnoClass* u) {
        return u && u->GetTechnoType() ? u->GetTechnoType()->ID : "";
    }
    static bool applies(const char* id, TechnoClass* u) {
        return held(id) && missionCardApplies(id, u);
    }
    static bool enemy(HouseClass* a, HouseClass* b) {
        return a && b && a != b && !a->IsNeutral() && !b->IsNeutral() &&
            !a->IsAlliedWith(b) && !b->IsAlliedWith(a);
    }
    static bool jackal(TechnoClass* u) {
        return usable(u) && model(u) == "JACKAL" && missionCardApplies("HX_F_V1C_07", u);
    }
    static bool passenger(TechnoClass* u) {
        return u && u->WhatAmI() == AbstractType::Infantry && u->Transporter &&
            jackal(u->Transporter) && u->Transporter->Passengers.NumPassengers == 1 &&
            u->Transporter->Passengers.FirstPassenger == u && missionCardApplies("HX_F_V1C_07", u);
    }
    static void project(Key id, int hp) {
        if (hp || gUnitMods.count(id)) gUnitMods[id].foehn.shields.layers[hex::foehn::Hunter] = {hp,0};
    }
    static void release(TechnoClass* u, Unit& state) {
        if (state.shield) project(u->UniqueID, 0);
        if (state.model == "PROME" && u->WhatAmI() == AbstractType::Unit) {
            auto* foot = static_cast<FootClass*>(u);
            if (foot->SpeedMultiplier == state.projected) foot->SpeedMultiplier = state.original;
        }
        if (state.cloak && model(u) == "AKULA") {
            if (state.borrowed) u->Cloakable = false;
            const Frame now = gDriver->current().frame();
            // AKULA is already Cloakable in rulesmo. Do not erase a cloak it
            // entered on its own, nor hand an accelerated cloak to another owner.
            if (state.borrowed || (state.forced && (!missionControlled(u) || state.nativeDelay > now))) {
                u->Uncloak(false);
                if (state.nativeDelay > now) u->CloakDelayTimer.Start(int(state.nativeDelay - now));
            }
        }
    }
    static int promeSpeed(TechnoClass* u) {
        // One projection per vehicle. Combine the native +1 speed and the
        // Heavy penalty before clamping, even after a cold restore.
        const int heavy = applies("HX_U_ARM_11",u) ? gCatalog->at("HX_U_ARM_11").base.v2 : 0;
        return hex::runtime::speedBP(10000 + heavy, gCatalog->at("HX_FL_V1C_05").speedFlat,
                                     0, u->GetTechnoType()->Speed);
    }
    static void speed(TechnoClass* u, Unit& state) {
        auto* foot = static_cast<FootClass*>(u);
        if (foot->SpeedMultiplier != state.projected) state.original = foot->SpeedMultiplier;
        const auto bp = promeSpeed(u);
        state.projected = state.original * (bp / 10000.0);
        foot->SpeedMultiplier = state.projected;
    }
    static void hide(TechnoClass* u, Unit& state) {
        if (u->IsUnderEMP()) return;
        if (!u->Cloakable) {
            u->Cloakable = true;
            state.borrowed = true;
        }
        if (u->CloakState == CloakState::Uncloaked) {
            const int delay = u->CloakDelayTimer.GetTimeLeft();
            if (delay > 0) state.nativeDelay = gDriver->current().frame() + delay;
            state.forced = true;
            u->CloakDelayTimer.Start(0);
            u->Cloak(false);
        }
    }
    static bool maintenance(std::string_view id) {
        return id == "RepairDroneSpecial" || id == "RepairDronesSpecial";
    }
    static bool powerPresent(SuperClass* sw) {
        return sw && sw->Type && sw->Owner == gHouses[0] && sw->IsPresent && !sw->IsOneTime;
    }
    void powers() {
        if (!held("HX_S_MAINT_01")) return;
        std::set<std::string> present;
        for (auto* sw : gHouses[0]->Supers) {
            if (!powerPresent(sw) || sw->Type->ManualControl || sw->Type->RechargeTime <= 0 ||
                !maintenance(sw->Type->ID) || !present.emplace(sw->Type->ID).second) continue;
            auto& timer = sw->RechargeTimer;
            const int left = timer.GetTimeLeft();
            const int bp = gDriver->current().queryPower(0,sw->Type->ID).cooldownBP;
            const int scaled = cycles[sw->Type->ID].observe(left,bp,sw->IsReady);
            if (scaled != left) timer.TimeLeft += scaled - left; // preserve paused/low-power timers
        }
        std::erase_if(cycles,[&](const auto& it) { return !present.count(it.first); });
    }
    // rulesmo.ini Nanofiber{1,5,6}WH -> artmo.ini NANODEATH{1,5,6}.
    // MakeInfantryOwner=victim creates a fresh ID. Only bind an unambiguous
    // same-cell replacement after the source actually died to the sync hit.
    void conversions(Frame now) {
        if (pending.empty()) return;
        // Infantry can share a cell. Check both directions before removing a
        // claim: two dying hunters cannot donate a shield to a single DEVI.
        using Slot = std::pair<std::string,std::pair<int,int>>;
        std::map<Slot,unsigned> claims;
        for (const auto& [id,s] : pending)
            if (s.confirmed && now <= s.until) ++claims[{s.form,{s.x,s.y}}];
        for (auto it = pending.begin(); it != pending.end();) {
            auto& s = it->second;
            if (!s.confirmed || now > s.until || claims.at({s.form,{s.x,s.y}}) != 1) {
                it = pending.erase(it);
                continue;
            }
            TechnoClass* found = nullptr;
            bool ambiguous = false;
            for (auto* u : TechnoClass::Array) {
                if (!usable(u) || u->UniqueID <= s.high || model(u) != s.form || units.count(u->UniqueID) ||
                    u->InitialOwner != gHouses[0] ||
                    !missionCardApplies(s.form == "DEVI" ? "HX_F_V1R_15" : "HX_F_V1C_28", u)) continue;
                const auto xy = u->GetMapCoords();
                if (xy.X != s.x || xy.Y != s.y) continue;
                if (found) { ambiguous = true; break; }
                found = u;
            }
            if (!found) { ++it; continue; }
            if (!ambiguous) {
                auto& state = units[found->UniqueID];
                state.model = s.form;
                state.synced = true;
                state.shield = std::min(s.shield, UnitHealth::snapshot(found).maximum);
                if (state.shield) project(found->UniqueID,state.shield);
            }
            it = pending.erase(it);
        }
    }
    static bool repairPartner() {
        for (auto* u : TechnoClass::Array)
            if (usable(u) && model(u) == "CHITZ" && missionOwned(u)) return true;
        return false;
    }
    static bool repair(TechnoClass* u, Unit& state, Frame now, bool partner) {
        const auto hp = UnitHealth::read(u);
        if (state.model.empty()) {
            if (!partner || std::int64_t(hp.current) * 4 >= hp.maximum) return false;
            state.pulses = 5;
            state.repair = now + 15;
        }
        if (state.pulses && now >= state.repair) {
            --state.pulses;
            state.repair = state.pulses ? state.repair + 15 : 0;
            if (partner) healBy(u,std::max(1,hp.maximum / 20));
        }
        // Retain the zero-pulse record. A second health dip cannot re-arm it.
        return true;
    }

public:
    int powerAmount(const SuperWeaponTypeClass* type, HouseClass* owner, int amount) const {
        if (!ready() || !type || owner != gHouses[0] || amount >= 0) return amount;
        for (auto* sw : owner->Supers) {
            if (!powerPresent(sw) || sw->Type != type) continue;
            if (maintenance(type->ID) && held("HX_S_MAINT_01"))
                return int(std::int64_t(amount) * gDriver->current().queryPower(0,type->ID).priceBP / 10000);
            if (std::string_view(type->ID) == "DevourerSpecial" && held("HX_F_V1R_15")) return 0;
        }
        return amount;
    }
    void revokeIfLost(TechnoClass* u) {
        if (!u || (pending.empty() && units.empty()) || missionOwned(u)) return;
        // A handoff between a lethal hit and its death notification invalidates
        // the claim. Do not cancel an already confirmed source as it is removed.
        auto claim = pending.find(u->UniqueID);
        if (claim != pending.end() && !claim->second.confirmed) pending.erase(claim);
        auto it = units.find(u->UniqueID);
        if (it == units.end()) return;
        release(u,it->second);
        if (it->second.model == "VOLKOV") {
            it->second.pulses = 0;
            it->second.repair = 0;
        } else if (it->second.synced) {
            // Provenance belongs to this instance. Bonuses and shields do
            // not follow it to a different owner. On return it can earn new
            // shields, but never restores the balance forfeited on transfer.
            it->second.shield = 0;
        } else units.erase(it);
    }
    void suspend() {
        pending.clear();
        // CurrentPlayer has already switched. Only undo the previously
        // tracked house's active cycles, without restarting native timers.
        if (!cycles.empty() && gHouses.size() == 1 && gHouses[0]) {
            for (auto* sw : gHouses[0]->Supers) {
                if (!powerPresent(sw) || !maintenance(sw->Type->ID)) continue;
                const auto it = cycles.find(sw->Type->ID);
                if (it == cycles.end()) continue;
                auto& timer = sw->RechargeTimer;
                const int left = timer.GetTimeLeft();
                const int restored = it->second.observe(left,10000,sw->IsReady);
                if (restored != left) timer.TimeLeft += restored - left;
                cycles.erase(it);
            }
        }
        cycles.clear();
    }
    void tick(Frame now) {
        if (!ready()) return;
        powers();
        const bool volk = held("HX_USR_VOLK_01");
        const bool prome = held("HX_FL_V1C_05");
        const bool crew = held("HX_F_V1C_07");
        if (!volk && !prome && !crew && pending.empty() && units.empty()) return;
        conversions(now);
        const bool partner = volk && repairPartner();
        std::set<Key> live;
        for (auto* u : TechnoClass::Array) {
            if (!UnitHealth::alive(u)) continue;
            const auto id = u->UniqueID;
            const auto name = model(u);
            auto it = units.find(id);
            if (it != units.end() && (it->second.model != name || !missionOwned(u))) {
                if ((name == "VOLKOV" || it->second.synced) && it->second.model == name) {
                    revokeIfLost(u);
                    live.insert(id);
                } else {
                    release(u,it->second);
                    units.erase(it);
                }
                continue;
            }
            if (u->Owner != gHouses[0]) continue;
            if (prome && name == "PROME" && u->WhatAmI() == AbstractType::Unit &&
                missionCardApplies("HX_FL_V1C_05",u)) {
                auto& s = units[id];
                s.model = name;
                speed(u,s);
            } else if (volk && name == "VOLKOV" && (usable(u) || it != units.end()) &&
                       missionCardApplies("HX_USR_VOLK_01",u)) {
                auto& s = units[id];
                if (!repair(u,s,now,partner && usable(u))) { units.erase(id); continue; }
                s.model = name;
            } else if (crew && passenger(u)) {
                auto& s = units[id];
                s.model = name;
                s.car = u->Transporter->UniqueID;
                s.exit = 0;
            } else if (it != units.end()) {
                auto& s = it->second;
                if (s.car) {
                    auto* host = findLive(s.car);
                    if (!u->Transporter && usable(u) && jackal(host) && host->Owner == u->Owner &&
                        missionCardApplies("HX_F_V1C_07",u) && around(u->GetMapCoords(),host->GetMapCoords(),3))
                        s.exit = now + 180;
                    s.car = 0;
                }
                if (s.exit && (now >= s.exit || u->Transporter)) s.exit = 0;
                if (s.cloak) {
                    if (s.cloak > now) hide(u,s);
                    else { release(u,s); units.erase(it); continue; }
                }
                if (!s.cloak && !s.exit && !s.synced && !s.shield && s.model != "VOLKOV") {
                    units.erase(it);
                    continue;
                }
            } else continue;
            live.insert(id);
        }
        std::erase_if(units,[&](const auto& entry) {
            if (live.count(entry.first)) return false;
            if (entry.second.shield) project(entry.first,0);
            return true;
        });
    }

    // Damage entry has already checked enemy ownership, neutral houses,
    // excluded targets and the native firer's house. Return additive BP.
    int bonus(TechnoClass* from, WarheadTypeClass* wh) const {
        if (!wh || !missionOwned(from)) return 0;
        const auto it = units.find(from->UniqueID);
        const auto weapon = std::string_view(wh->ID);
        int bp = 0;
        if (applies("HX_F_V1C_07",from) && (passenger(from) || (!from->Transporter &&
            it != units.end() && it->second.exit > gDriver->current().frame()))) bp += 2500;
        if (it != units.end() && it->second.synced && applies("HX_F_V1C_28",from) &&
            ((model(from) == "KINGS" && weapon == "KingsGunWH") ||
             (model(from) == "RAIL" && (weapon == "RailguneerWH" || weapon == "RailguneerOTWH"))))
            bp += 500;
        return bp;
    }
    int defend(int amount, TechnoClass* to) {
        if (amount <= 0 || !missionOwned(to)) return amount;
        const auto it = units.find(to->UniqueID);
        if (it == units.end()) return amount;
        auto& s = it->second;
        if (s.exit > gDriver->current().frame() && !to->Transporter && applies("HX_F_V1C_07",to))
            amount = std::max(1,int(std::int64_t(amount)*3/4));
        if (s.shield && applies("HX_F_V1R_15",to)) {
            const int used = std::min(s.shield,amount);
            s.shield -= used;
            project(to->UniqueID,s.shield);
            amount -= used;
        }
        return amount;
    }
    void observeSync(TechnoClass* u, TechnoClass* from, WarheadTypeClass* wh, HouseClass* owner, int amount) {
        if (!wh || !u || !ready() || !ScenarioClass::Instance || !usable(u) ||
            (owner ? owner : from ? from->Owner : nullptr) != gHouses[0] ||
            (from && (!missionControlled(from) || missionExcluded(from)))) return;
        const std::string_view hit(wh->ID);
        const auto name = model(u);
        if (!((name == "KNIGHT" && hit == "Nanofiber1WH") || (name == "COVE" && hit == "Nanofiber5WH") ||
              (name == "HUNTR" && hit == "Nanofiber6WH"))) return;
        if (!applies(name == "HUNTR" ? "HX_F_V1R_15" : "HX_F_V1C_28",u) ||
            amount < UnitHealth::snapshot(u).current) return;
        const auto pos = u->GetMapCoords();
        const auto it = units.find(u->UniqueID);
        pending[u->UniqueID] = {foehnForm(name,false),pos.X,pos.Y,it == units.end() ? 0 : it->second.shield,
            Key(ScenarioClass::Instance->UniqueID),gDriver->current().frame()+60};
    }
    void destroyed(TechnoClass* victim, TechnoClass* killer) {
        if (!victim || !ready()) return;
        if (auto it = pending.find(victim->UniqueID); it != pending.end()) {
            const char* form = foehnForm(model(victim),false);
            if (form && it->second.form == form && missionOwned(victim))
                it->second.confirmed = true;
            else pending.erase(it);
        }
        if (units.erase(victim->UniqueID)) project(victim->UniqueID,0);
        if (!killer || !enemy(victim->Owner,killer->Owner) || missionExcluded(victim) ||
            missionExcluded(killer) || !killer->GetTechnoType()) return;
        if (model(victim) == "CMISL" && missionControlled(victim) && held("HX_USR_AKU_01")) {
            auto* u = hex::runtime::registeredPointer(TechnoClass::Array,victim->SpawnOwner);
            if (usable(u) && model(u) == "AKULA" && missionCardApplies("HX_USR_AKU_01",u)) {
                auto& s = units[u->UniqueID];
                s.model = "AKULA";
                s.cloak = gDriver->current().frame()+75;
                hide(u,s);
            }
        }
        // IsArmed only proves a primary weapon exists. FKILL's engineers
        // carry DefuseKit and are explicitly noncombatants in rulesmo.ini.
        if (!UnitHealth::alive(killer) || !applies("HX_F_V1R_15",killer) ||
            !victim->GetTechnoType()->IsSelectableCombatant || !foehnCombat(victim)) return;
        const auto name = model(killer);
        if (name != "HUNTR" && name != "DEVI") return;
        if (name == "DEVI" && (!units.count(killer->UniqueID) || !units.at(killer->UniqueID).synced)) return;
        auto& s = units[killer->UniqueID];
        s.model = name;
        const auto maximum = UnitHealth::read(killer).maximum;
        s.shield = int(std::min<std::int64_t>(maximum,std::int64_t(s.shield)+maximum/2));
        project(killer->UniqueID,s.shield);
    }

private:
    static std::uint64_t bits(double value) {
        std::uint64_t n;
        static_assert(sizeof(n) == sizeof(value));
        std::memcpy(&n,&value,sizeof(n));
        return n;
    }
    static double real(std::uint64_t n) {
        double value;
        std::memcpy(&value,&n,sizeof(n));
        return value;
    }
    static bool valid(TechnoClass* u, const Unit& s, Frame now) {
        if (!UnitHealth::alive(u) || s.model != model(u) || s.shield < 0 ||
            s.shield > UnitHealth::snapshot(u).maximum) return false;
        const auto due = [now](Frame target, int limit) { return !target || (target>now && target<=now+limit); };
        if (!due(s.exit,180) || !due(s.cloak,75) || !due(s.repair,15) ||
            s.pulses < 0 || s.pulses > 5 || bool(s.pulses) != bool(s.repair)) return false;
        const auto& id = s.model;
        if (id == "VOLKOV") {
            // An expended repair remains expended across a change of owner.
            if (!held("HX_USR_VOLK_01") || (s.pulses && !missionCardApplies("HX_USR_VOLK_01",u))) return false;
        } else if ((!missionOwned(u) && !s.synced) || s.pulses) return false;
        if (id == "PROME") {
            if (!applies("HX_FL_V1C_05",u) || u->WhatAmI() != AbstractType::Unit ||
                !std::isfinite(s.original) || !std::isfinite(s.projected)) return false;
            const int bp = promeSpeed(u);
            if (s.projected != s.original*(bp/10000.0) ||
                static_cast<FootClass*>(u)->SpeedMultiplier != s.projected) return false;
        } else if (bits(s.original) || bits(s.projected)) return false;
        if (s.car || s.exit) {
            if (!applies("HX_F_V1C_07",u) || u->WhatAmI() != AbstractType::Infantry ||
                (s.car ? s.exit || !passenger(u) || u->Transporter->UniqueID != s.car : u->Transporter != nullptr))
                return false;
        }
        if (s.cloak || s.borrowed || s.forced || s.nativeDelay) {
            if (!s.cloak || id != "AKULA" || !applies("HX_USR_AKU_01",u) || (s.borrowed && !u->Cloakable) ||
                s.nativeDelay < 0 || s.nativeDelay > now + INT_MAX || (s.nativeDelay && !s.forced))
                return false;
        }
        if (s.synced) {
            if (u->InitialOwner != gHouses[0] || (id != "DEVI" && id != "KINGS" && id != "RAIL")) return false;
            const char* card = id == "DEVI" ? "HX_F_V1R_15" : "HX_F_V1C_28";
            if (!held(card) || (missionOwned(u) ? !missionCardApplies(card,u) : s.shield != 0)) return false;
        }
        if (s.shield && (!(id == "HUNTR" || (s.synced && id == "DEVI")) ||
            !applies("HX_F_V1R_15",u))) return false;
        return id == "VOLKOV" || id == "PROME" || (id == "HUNTR" && applies("HX_F_V1R_15",u)) ||
            s.car || s.exit || s.cloak || s.synced;
    }

public:
    // All clocks use CardSession::frame(), restored by the enclosing snapshot.
    // Serialize native object witnesses and plugin contributions, never pointers.
    std::string save() const {
        if (!ready() || units.size() > 4096 || pending.size() > 1024 || cycles.size() > 2) return {};
        const auto now = gDriver->current().frame();
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out << "MFS1 " << now << ' ' << units.size() << ' ' << pending.size() << ' ' << cycles.size() << '\n';
        std::map<Key,TechnoClass*> objects;
        if (!units.empty()) for (auto* u : TechnoClass::Array)
            if (u && units.count(u->UniqueID) && !objects.emplace(u->UniqueID,u).second) return {};
        for (const auto& [id,s] : units) {
            auto* u = objects[id];
            if (!id || !valid(u,s,now) || !u->Owner) return {};
            out << id << ' ' << s.model << ' ' << s.car << ' ' << s.exit << ' ' << s.repair << ' '
                << s.cloak << ' ' << s.pulses << ' ' << s.shield << ' ' << s.borrowed << ' ' << s.synced
                << ' ' << s.forced << ' ' << s.nativeDelay
                << ' ' << bits(s.original) << ' ' << bits(s.projected) << ' ' << u->Owner->ArrayIndex << '\n';
        }
        for (const auto& [id,s] : pending) {
            if (!s.confirmed || !id || s.high < id || s.x < 0 || s.x > 511 || s.y < 0 || s.y > 511 ||
                s.until < now || s.until > now+60 || s.shield < 0 || s.shield > 100000 ||
                (s.form == "DEVI" ? !held("HX_F_V1R_15") :
                    ((s.form != "KINGS" && s.form != "RAIL") || s.shield || !held("HX_F_V1C_28")))) return {};
            out << id << ' ' << s.form << ' ' << s.x << ' ' << s.y << ' ' << s.shield << ' '
                << s.high << ' ' << s.until << '\n';
        }
        for (const auto& [name,c] : cycles) {
            if (!held("HX_S_MAINT_01") || !maintenance(name)) return {};
            SuperClass* found = nullptr;
            for (auto* sw : gHouses[0]->Supers)
                if (powerPresent(sw) && name == sw->Type->ID) found = sw;
            const int bp = gDriver->current().queryPower(0,name).cooldownBP;
            if (!found || c.previous < 0 || (c.applied != 10000 && c.applied != bp) ||
                (c.previous == 0 ? c.applied != 10000 || c.reset : c.wasReady || c.applied != bp)) return {};
            const int left = found->RechargeTimer.GetTimeLeft();
            out << name << ' ' << c.previous << ' ' << c.applied << ' ' << c.reset << ' ' << c.wasReady
                << ' ' << left << ' ' << found->IsReady << '\n';
        }
        return out.str();
    }
    bool load(const std::string& data) {
        if (!ready() || data.empty() || data.size()>1024*1024) return false;
        MissionForces tmp;
        std::istringstream in(data);
        in.imbue(std::locale::classic());
        unsigned count, jobs, timers;
        Frame now;
        std::string tag;
        if (!(in>>tag>>now>>count>>jobs>>timers) || tag!="MFS1" || now!=gDriver->current().frame() ||
            count>4096 || jobs>1024 || timers>2) return false;
        for (unsigned i=0;i<count;++i) {
            Key id;
            int owner;
            Unit s;
            std::uint64_t a,b;
            if (!(in>>id>>s.model>>s.car>>s.exit>>s.repair>>s.cloak>>s.pulses>>s.shield>>
                s.borrowed>>s.synced>>s.forced>>s.nativeDelay>>a>>b>>owner) || s.model.size()>31) return false;
            s.original = real(a);
            s.projected = real(b);
            if (!tmp.units.emplace(id,s).second) return false;
        }
        for (unsigned i=0;i<jobs;++i) {
            Key id;
            Sync s{};
            if (!(in>>id>>s.form>>s.x>>s.y>>s.shield>>s.high>>s.until) || tmp.units.count(id)) return false;
            s.confirmed = true;
            if (!tmp.pending.emplace(id,s).second) return false;
        }
        for (unsigned i=0;i<timers;++i) {
            std::string name;
            hex::runtime::Cycle c;
            int left;
            bool charged;
            if (!(in>>name>>c.previous>>c.applied>>c.reset>>c.wasReady>>left>>charged) ||
                !tmp.cycles.emplace(name,c).second) return false;
        }
        if (tmp.save()!=data) return false;
        for (const auto& [id,s] : units) if (s.shield) project(id,0);
        *this = std::move(tmp);
        for (const auto& [id,s] : units) if (s.shield) project(id,s.shield);
        return true;
    }
};
