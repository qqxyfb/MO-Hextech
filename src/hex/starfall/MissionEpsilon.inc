// Mission-only equivalents of EpsilonUnits and EpsilonCombat. No shared type
// changes, AI seat, global effects or mutable pointers in a saved record.
struct MissionEpsilon {
private:
    using Frame = hex::Frame;
    enum Kind { None, Repair, Trike, Siege, Grenade, Clip, Gattling, Punch };
    static constexpr const char* cards[] = {"", "HX_EH_MIRAGE_01", "HX_ES_TRIKE_01",
        "HX_E_STL_10", "HX_E_TOX_07", "HX_EP_TNK_01", "HX_E_DEF_01", "HX_E_GENE_01"};
    struct State {
        std::string model;
        Frame lastDamage = -1, repair = 0;
        Frame rocket = 0, cooldown = 0, lastFire = -1;
        DWORD target = 0;
        bool burst = false, seen = false;
        int charge = 0, extra = 0, shortened = 0;
    };
    struct Shot {
        DWORD shooter = 0, target = 0;
        Kind kind = None;
        std::string weapon, warhead;
    };
    struct Impact {
        unsigned frame;
        Shot shot;
        DWORD punched = 0;
    };
    std::map<DWORD,State> units;
    std::map<DWORD,Shot> shots;
    std::vector<Impact> impacts;

    static Kind kind(std::string_view id) {
        if (id == "SHADOW" || id == "SHADOWF") return Repair;
        if (id == "TRIKE" || id == "TRIKE2") return Trike;
        if (id == "BASIL") return Siege;
        if (id == "DUNE") return Grenade;
        if (id == "LTNK") return Clip;
        if (id == "YAGGUN" || id == "YTNK") return Gattling;
        if (id == "BRUTE" || id == "SAVG") return Punch;
        return None;
    }
    static bool held(const char* card) {
        // The seat cache is not published yet while restoring a save.
        if (!gDriver || gHouses.size() != 1 || !gHouses[0]) return false;
        for (const auto& grant : gDriver->current().view(0).grants)
            if (grant.card == card) return true;
        return false;
    }
    static Kind eligible(TechnoClass* u) {
        if (!UnitHealth::alive(u) || !u->GetTechnoType() || !missionOwned(u)) return None;
        const auto k = kind(u->GetTechnoType()->ID);
        return k != None && held(cards[k]) && missionCardApplies(cards[k],u) ? k : None;
    }
    static const hex::Params& params(Kind k) { return gCatalog->at(cards[k]).base; }
    static Frame frame() { return gDriver->current().frame(); }
    static void heal(TechnoClass* u, int percent, int cap = 100) {
        if (!usable(u) || !missionOwned(u)) return;
        const auto hp = UnitHealth::read(u);
        const auto limit = std::int64_t(hp.maximum) * cap / 100;
        const auto next = std::min(limit, hp.current + std::int64_t(hp.maximum) * percent / 100);
        if (next <= hp.current || next > hp.maximum) return;
        UnitHealth::heal(u, int(next));
        u->MarkForRedraw();
    }
    static void withdraw(TechnoClass* u, const State& s) {
        if (!UnitHealth::alive(u) || !u->GetTechnoType()) return;
        const auto k = kind(u->GetTechnoType()->ID);
        if (k == Gattling && s.extra > 0 && u->GattlingValue > 0)
            u->GattlingRateDown(std::min(s.extra,u->GattlingValue));
        if (k == Clip && s.shortened > 0 && u->Ammo == 0) {
            int left = u->ReloadTimer.GetTimeLeft();
            if (left > 0 && left <= u->GetTechnoType()->EmptyReload - s.shortened)
                u->ReloadTimer.Start(left + s.shortened);
        }
    }
    void drop(DWORD id) {
        units.erase(id);
        std::erase_if(shots,[id](const auto& item) {
            return item.second.shooter == id || item.second.target == id;
        });
        for (auto& hit : impacts) if (hit.shot.shooter == id) hit.shot = {};
    }
    State& track(TechnoClass* u, Kind k, Frame now) {
        auto& s = units[u->UniqueID];
        auto* model = u->GetTechnoType()->ID;
        if (s.model != model) {
            if (kind(s.model) != k) {
                s = {};
                if (k == Gattling) s.charge = u->GattlingValue;
                if (k == Grenade) {
                    const auto age = std::int64_t(Unsorted::CurrentFrame) - u->LastFireBulletFrame;
                    s.lastFire = now - std::clamp<Frame>(age, 0, params(k).v2);
                }
            } else if (k == Trike) {
                s.burst = false;
                if (now >= s.cooldown) {
                    s.rocket = now + params(k).v2;
                    s.cooldown = now + params(k).v3;
                }
            }
            s.model = model;
            if (k == Repair) s.repair = now + params(k).v1;
        }
        return s;
    }
    static bool matches(const Shot& shot, BulletClass* b) {
        return b && b->Owner && b->Owner->UniqueID == shot.shooter &&
            b->WeaponType && b->WeaponType->ID == shot.weapon && b->WH &&
            b->WH->ID == shot.warhead && eligible(b->Owner) == shot.kind &&
            (!shot.target || (b->Target && b->Target->UniqueID == shot.target));
    }
    static bool hostile(TechnoClass* target) {
        if (!target || !target->Owner || target->Owner->IsNeutral() || missionExcluded(target)) return false;
        auto* owner = gHouses[0];
        return owner != target->Owner && !owner->IsAlliedWith(target->Owner) &&
            !target->Owner->IsAlliedWith(owner);
    }
public:
    void tick(Frame now) {
        bool active = false;
        for (Kind k : {Repair, Trike, Siege, Grenade, Clip, Gattling})
            if (held(cards[k])) { active = true; break; }
        if (!active && units.empty()) return;
        for (auto& [id,s] : units) s.seen = false;
        for (auto* u : TechnoClass::Array) {
            if (!u) continue;
            const auto k = eligible(u);
            if (k == None || k == Punch) {
                if (units.count(u->UniqueID)) revokeIfLost(u);
                continue;
            }
            // A factory preview/cancelled order has no active ability yet.
            if (!usable(u) && !units.count(u->UniqueID)) continue;
            auto& s = track(u,k,now);
            s.seen = true;
            if (k == Repair) {
                const auto& p = params(k);
                if (s.model != "SHADOWF" || !usable(u)) s.repair = now + p.v1;
                else if (now >= s.repair && now - s.lastDamage >= p.v1) {
                    heal(u,p.v3,p.v4);
                    s.repair = now + p.v2;
                }
            } else if (k == Gattling) {
                const int native = u->GattlingValue;
                if (u->Target && usable(u) && native > s.charge)
                    u->GattlingRateUp(native - s.charge);
                s.extra = std::clamp(s.extra + (u->GattlingValue - native),0,std::max(0,u->GattlingValue));
                s.charge = u->GattlingValue;
            } else if (k == Clip && (u->Ammo > 0 || u->ReloadTimer.GetTimeLeft() <= 0)) {
                s.shortened = 0;
            } else if (k == Siege && s.target && (!u->Target || u->Target->UniqueID != s.target ||
                       now - s.lastFire >= params(k).v2)) {
                s.target = 0;
                s.burst = false;
            }
        }
        // Native removal, selling and scripted replacement do not always run
        // the normal damage/death callback. Never retain the previous object.
        std::erase_if(units,[](const auto& entry) { return !entry.second.seen; });
        std::erase_if(shots,[&](const auto& entry) {
            const auto& shot = entry.second;
            return shot.kind != Punch && !units.count(shot.shooter);
        });
    }

    void hit(TechnoClass* victim, TechnoClass*) {
        if (eligible(victim) != Repair) return;
        auto& s = track(victim,Repair,frame());
        s.lastDamage = frame();
        s.repair = s.lastDamage + params(Repair).v1;
    }
    void revokeIfLost(TechnoClass* u) {
        if (!u || (units.empty() && shots.empty() && impacts.empty())) return;
        const auto it = units.find(u->UniqueID);
        if (it == units.end() && (shots.empty() && impacts.empty())) return;
        if (it == units.end() && (!u->GetTechnoType() || kind(u->GetTechnoType()->ID) != Punch)) return;
        if (eligible(u) != None) return;
        if (it != units.end()) withdraw(u,it->second);
        drop(u->UniqueID);
    }
    void prepareShot(TechnoClass* u, BulletClass* b, int) {
        if (!b || b->Owner != u || !b->WeaponType || !b->WH) return;
        const auto k = eligible(u);
        if (k != Trike && k != Siege && k != Grenade && k != Punch) return;
        const auto now = frame();
        const std::string_view weapon(b->WeaponType->ID);
        bool charged = false;
        DWORD target = 0;
        if (k == Punch) {
            charged = weapon == "Punch" && std::string_view(b->WH->ID) == "Battering";
        } else {
            auto& s = track(u,k,now);
            if (k == Grenade) {
                charged = (weapon == "HoverGrenade" || weapon == "HoverGrenadeE") &&
                    now - s.lastFire >= params(k).v2;
            } else if (k == Trike && weapon.starts_with("SpeederStrike")) {
                if (!u->CurrentBurstIndex) {
                    s.burst = s.rocket > now;
                    s.rocket = 0;
                }
                charged = s.burst;
            } else if (k == Siege && weapon.starts_with("BasiliskCannon")) {
                if (b->Target && b->Target->WhatAmI() == AbstractType::Building &&
                    hostile(static_cast<BuildingClass*>(b->Target))) target = b->Target->UniqueID;
                if (!u->CurrentBurstIndex) {
                    s.burst = target && target == s.target && now - s.lastFire < params(k).v2;
                    s.target = target;
                }
                charged = target && s.burst && target == s.target;
            }
            s.lastFire = now;
        }
        if (charged) shots[b->UniqueID] = {u->UniqueID,target,k,std::string(weapon),b->WH->ID};
    }
    void shotCommitted(TechnoClass* u) {
        if (eligible(u) != Clip || u->Ammo != 0) return;
        auto& s = track(u,Clip,frame());
        const int normal = u->GetTechnoType()->EmptyReload;
        if (normal <= 0 || s.shortened) return;
        const int reduced = std::max(1,hex::epsilon::scale(normal,params(Clip).v1));
        if (reduced >= normal) return;
        u->ReloadTimer.Start(reduced);
        s.shortened = normal - reduced;
    }
    void beginImpact(BulletClass* b, unsigned cookie) {
        if (shots.empty() && impacts.empty()) return;
        Impact hit{cookie,{}};
        if (b) {
            auto it = shots.find(b->UniqueID);
            if (it != shots.end()) {
                if (matches(it->second,b)) hit.shot = it->second;
                shots.erase(it);
            }
        }
        impacts.push_back(std::move(hit)); // an unmarked nested explosion masks its parent
    }
    void endImpact(unsigned cookie) {
        if (!impacts.empty() && impacts.back().frame == cookie) impacts.pop_back();
    }
    void forgetProjectile(unsigned id) { shots.erase(id); }

    // A self-owned viral cloud can outlive the shooter. An explicit native
    // damage owner is required when the original unit has disappeared.
    int cloud(int amount, TechnoClass* to, TechnoClass* from, WarheadTypeClass* wh, HouseClass* owner) const {
        if (std::string_view(wh->ID) != "VirusGas" || to->WhatAmI() != AbstractType::Infantry ||
            owner != gHouses[0] || !missionControlled(to) || missionExcluded(to) ||
            (from && !missionControlled(from)) || (to->Transporter && !missionControlled(to->Transporter)) ||
            !held("HX_E_TOX_01")) return amount;
        return hex::epsilon::scale(amount,gCatalog->at("HX_E_TOX_01").base.v1);
    }
    int bonus(TechnoClass* from, TechnoClass* to, WarheadTypeClass* wh) {
        const auto k = eligible(from);
        const std::string_view name(wh->ID);
        const bool building = to->WhatAmI() == AbstractType::Building;
        if (k == Gattling && to->IsInAir() && (name == "GattAAWH" || name == "GattAAWHE"))
            return 100 * params(k).v1;
        if (k == Grenade && building && name == "RazgarWH") return 100 * params(k).v1;
        if (impacts.empty()) return 0;
        auto& hit = impacts.back();
        if (!hit.shot.shooter || hit.shot.kind != k || hit.shot.shooter != from->UniqueID ||
            name != hit.shot.warhead) return 0;
        const bool infantry = to->WhatAmI() == AbstractType::Infantry;
        if (k == Punch && infantry) hit.punched = to->UniqueID;
        if (k == Grenade && infantry && name == "RazgarWH") return 100 * params(k).v3;
        if (k == Trike && name == "SpeederHE") return 100 * params(k).v1;
        if (k == Siege && building && hit.shot.target == to->UniqueID) return 100 * params(k).v1;
        return 0;
    }
    void destroyed(TechnoClass* victim, TechnoClass* killer) {
        if (!victim) return;
        if (!impacts.empty()) {
            auto& hit = impacts.back();
            if (hit.punched && hit.punched == victim->UniqueID && eligible(killer) == Punch &&
                hit.shot.shooter == killer->UniqueID && hostile(victim)) {
                hit.punched = 0;
                heal(killer,params(Punch).v1);
            }
        }
        drop(victim->UniqueID);
    }

    // Native health, ammo, reload timers, Gattling stages and projectile
    // objects are restored by the engine. Verify them, never replay changes.
    std::string save() const {
        if (!impacts.empty() || units.size() > 4096 || shots.size() > 8192) return {};
        std::ostringstream out;
        out.imbue(std::locale::classic());
        const auto now = frame();
        out << "MEP1 " << now << ' ' << units.size() << ' ' << shots.size() << '\n';
        if (units.empty() && shots.empty()) return out.str();
        std::map<DWORD,TechnoClass*> live;
        for (auto* u : TechnoClass::Array)
            if (u && units.count(u->UniqueID)) live.emplace(u->UniqueID,u);
        if (live.size() != units.size()) return {};
        for (const auto& [id,s] : units) {
            auto* u = live.at(id);
            const auto k = eligible(u);
            if (!id || k == None || k == Punch || s.model != u->GetTechnoType()->ID ||
                s.lastFire > now || s.lastDamage > now || s.lastDamage < -1 ||
                s.repair < 0 || s.rocket < 0 || s.cooldown < 0 || s.shortened < 0 ||
                s.charge < 0 || s.extra < 0 || s.extra > s.charge) return {};
            const auto& p = params(k);
            if (k == Repair) {
                if (s.repair > now + std::max(p.v1,p.v2)) return {};
            } else if (s.repair || s.lastDamage != -1) return {};
            if (k == Trike) {
                if (s.rocket > s.cooldown || s.rocket > now + p.v2 || s.cooldown > now + p.v3) return {};
            } else if (s.rocket || s.cooldown) return {};
            if (k != Siege && s.target) return {};
            if (k != Siege && k != Trike && s.burst) return {};
            if (s.lastFire < (k == Grenade ? -Frame(p.v2) : -1)) return {};
            if (k != Grenade && k != Trike && k != Siege && s.lastFire != -1) return {};
            if (k != Gattling && (s.charge || s.extra)) return {};
            if (s.shortened) {
                const int normal = u->GetTechnoType()->EmptyReload;
                if (k != Clip || u->Ammo || normal <= 0 ||
                    s.shortened != normal - std::max(1,hex::epsilon::scale(normal,p.v1))) return {};
            }
            out << id << ' ' << s.model << ' ' << s.lastDamage << ' ' << s.repair << ' '
                << s.rocket << ' ' << s.cooldown << ' ' << s.lastFire << ' ' << s.target << ' '
                << s.burst << ' ' << s.charge << ' ' << s.extra << ' ' << s.shortened << ' '
                << u->Owner->ArrayIndex << ' ' << (k == Clip ? u->Ammo : 0) << ' '
                << (k == Clip ? u->ReloadTimer.TimeLeft : 0) << ' '
                << (k == Gattling ? u->GattlingValue : 0) << ' '
                << (k == Gattling ? u->CurrentGattlingStage : 0) << ' '
                << (k == Siege || k == Trike ? u->CurrentBurstIndex : 0) << '\n';
        }
        std::map<DWORD,BulletClass*> bullets;
        if (!shots.empty()) for (auto* b : BulletClass::Array)
            if (b && shots.count(b->UniqueID)) bullets.emplace(b->UniqueID,b);
        if (bullets.size() != shots.size()) return {};
        for (const auto& [id,s] : shots) {
            if (!id || !s.shooter || !matches(s,bullets.at(id)) ||
                (s.kind != Punch && !units.count(s.shooter)) ||
                (s.kind == Siege) != (s.target != 0)) return {};
            out << id << ' ' << s.shooter << ' ' << s.target << ' ' << int(s.kind) << ' '
                << s.weapon << ' ' << s.warhead << '\n';
        }
        return out.str();
    }

    bool load(const std::string& data) {
        if (data.empty() || data.size() > 1024 * 1024 || !impacts.empty()) return false;
        std::istringstream in(data);
        in.imbue(std::locale::classic());
        std::string tag;
        Frame now;
        unsigned n,m;
        if (!(in >> tag >> now >> n >> m) || tag != "MEP1" || now != frame() ||
            n > 4096 || m > 8192) return false;
        MissionEpsilon restored;
        for (unsigned i=0; i<n; ++i) {
            DWORD id;
            State s;
            int owner, ammo, reload, charge, stage, burst;
            if (!(in >> id >> s.model >> s.lastDamage >> s.repair >> s.rocket >> s.cooldown
                     >> s.lastFire >> s.target >> s.burst >> s.charge >> s.extra >> s.shortened
                     >> owner >> ammo >> reload >> charge >> stage >> burst) ||
                !restored.units.emplace(id,s).second) return false;
        }
        for (unsigned i=0; i<m; ++i) {
            DWORD id;
            Shot s;
            int k;
            if (!(in >> id >> s.shooter >> s.target >> k >> s.weapon >> s.warhead) ||
                (k != Grenade && k != Punch && k != Siege && k != Trike)) return false;
            s.kind = static_cast<Kind>(k);
            if (!restored.shots.emplace(id,s).second) return false;
        }
        // Re-encode against the world, including the read-only native columns.
        if (restored.save() != data) return false;
        *this = std::move(restored);
        return true;
    }
};
