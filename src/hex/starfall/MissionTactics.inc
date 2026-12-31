// The core owns repeated tactic values. These clocks belong to the current
// mission and use committed logic frames, never wall time or object addresses.
struct MissionTactics {
private:
    using Frame=hex::Frame;
    using Key=hex::Key;
    static constexpr Frame quiet=30*hex::TicksPerSecond;
    static constexpr Frame cooldown=120*hex::TicksPerSecond;
    struct Clock {
        Frame rest=0, aid=0;
        hex::runtime::Recovery recovery;
        bool seen=false;
        bool empty() const {
            return !rest && !aid && recovery.lastCombat<0 && recovery.next<0;
        }
    };
    std::map<Key,Clock> clocks;

    static bool ready() {
        return gDriver && gHouses.size()==1 && gHouses[0] &&
            gHouses[0]==HouseClass::CurrentPlayer && gHouses[0]->IsHumanPlayer &&
            !gHouses[0]->IsObserver();
    }
    static int bonus(const char* name) {
        const auto& values=gDriver->current().view(0).tactics;
        const auto it=values.find(name);
        return it!=values.end()?it->second:0;
    }
    static bool held(const char* name) {
        const auto& cards=gDriver->current().view(0).grants;
        return std::any_of(cards.begin(),cards.end(),[name](const auto& g){return g.card==name;});
    }
    static bool field(TechnoClass* u) {
        return usable(u) && !u->Transporter && !u->TemporalTargetingMe && !u->WarpingOut &&
               u->WhatAmI()!=AbstractType::Building && missionTacticalTarget(u);
    }
    static void heal(TechnoClass* u,int amount) {
        if(amount<=0) return;
        const auto hp=UnitHealth::read(u);
        if(hp.current<=0 || hp.current>=hp.maximum) return;
        UnitHealth::heal(u,hp.current+std::min(amount,hp.maximum-hp.current));
        u->MarkForRedraw();
    }
    static int percent(int maximum,int value) {
        if(maximum<=0) return 0;
        return int(std::clamp<std::int64_t>(std::int64_t(maximum)*value/100,1,maximum));
    }
    static bool regenerates(TechnoClass* u,bool medic,bool nano) {
        return (medic && u->WhatAmI()==AbstractType::Infantry && missionCardApplies("HX_U_UNI_10",u)) ||
               (nano && u->WhatAmI()==AbstractType::Unit && missionCardApplies("HX_U_UNI_12",u));
    }
    static void release(Clock& clock) {
        // No healing while foreign, transported or suspended. Keep the time
        // of an already spent B04 so a handoff cannot buy a second use.
        clock.rest=0;
        clock.recovery={};
    }

public:
    int damage(int amount,TechnoClass* from,TechnoClass* to,WarheadTypeClass* wh,HouseClass* sourceHouse) const {
        if(amount<=0 || !ready() || gDriver->current().view(0).tactics.empty() ||
           !wh || wh->Temporal || wh->MindControl ||
           !UnitHealth::alive(from) || !from->Owner || !from->GetTechnoType() ||
           (sourceHouse && sourceHouse!=from->Owner) ||
           !UnitHealth::alive(to) || !to->Owner || missionExcluded(to) ||
           from->Owner!=gHouses[0] || !missionTacticalTarget(from) ||
           from->Owner==to->Owner || to->Owner->IsNeutral() || from->Owner->IsNeutral() ||
           from->Owner->IsAlliedWith(to->Owner) || to->Owner->IsAlliedWith(from->Owner)) return amount;
        if(from->Transporter && (!usable(from->Transporter) || !missionTacticalTarget(from->Transporter) ||
           from->Transporter->Owner!=from->Owner || !from->Transporter->GetTechnoType() ||
           from->Transporter->GetTechnoType()->Gunner)) return amount;
        // A gunner vehicle cannot transfer the player's B01 to an AI rider.
        // The vehicle is the shooter. Its real passenger does not also need
        // an infantry grant in this scenario (e.g. A03, as for IFV rescue).
        if(from->GetTechnoType()->Gunner && from->Passengers.NumPassengers) {
            auto* p=from->Passengers.FirstPassenger;
            if(from->Passengers.NumPassengers!=1 || !UnitHealth::alive(p) ||
               p->Owner!=from->Owner || p->Transporter!=from || !missionControlled(p) ||
               missionExcluded(p) || p->WhatAmI()!=AbstractType::Infantry) return amount;
        }
        const auto kind=from->WhatAmI();
        if(kind!=to->WhatAmI()) return amount;
        const int add=kind==AbstractType::Unit?bonus("B01"):kind==AbstractType::Infantry?bonus("B03"):0;
        if(!add) return amount;
        return int(std::min<std::int64_t>(INT_MAX,std::int64_t(amount)*(100+std::min(add,100))/100));
    }
    // SF_AfterDamage calls this only on actual health loss. A blocked hit
    // must not reset the rest clock. Medical Protocol also tracks the shooter.
    void hit(TechnoClass* victim,TechnoClass* attacker) {
        if(!ready()) return;
        const auto now=gDriver->current().frame();
        if(now<0) return;
        if(bonus("B02") && field(victim)) clocks[victim->UniqueID].rest=now+quiet;
        if(!held("HX_U_UNI_10")) return;
        for(auto* u:{victim,attacker})
            if(field(u) && regenerates(u,true,false)) clocks[u->UniqueID].recovery.hit(now);
    }
    void revokeIfLost(TechnoClass* u) {
        if(!u) return;
        const auto it=clocks.find(u->UniqueID);
        if(it==clocks.end() || (ready() && field(u))) return;
        release(it->second);
        if(!UnitHealth::alive(u) || it->second.empty()) clocks.erase(it);
    }
    void tick(Frame now) {
        if(!ready() || now<0) return;
        const int rest=bonus("B02"),aid=bonus("B04");
        const bool medic=held("HX_U_UNI_10"),nano=held("HX_U_UNI_12");
        if(!rest && !aid && !medic && !nano && clocks.empty()) return;
        const auto* rules=RulesClass::Instance;
        for(auto& entry:clocks) entry.second.seen=false;
        for(auto* u:TechnoClass::Array) {
            if(!UnitHealth::alive(u) || !u->GetTechnoType()) continue;
            if(!field(u)) {
                // The native world can change control without an ownership hook.
                auto it=clocks.find(u->UniqueID);
                if(it!=clocks.end()) {
                    release(it->second);
                    it->second.seen=it->second.aid>now;
                }
                continue;
            }
            const bool infantry=u->WhatAmI()==AbstractType::Infantry;
            const bool regen=rules && regenerates(u,medic,nano);
            if(!rest && !regen && !(infantry && aid)) continue;
            // Avoid creating and discarding a tree entry every frame for
            // healthy units with only first aid or passive repair.
            if(!rest && !(infantry && regen) && !clocks.count(u->UniqueID)) {
                const auto hp=UnitHealth::read(u);
                if(hp.current>=hp.maximum || (!regen && std::int64_t(hp.current)*2>=hp.maximum)) continue;
            }
            auto& clock=clocks[u->UniqueID];
            clock.seen=true;
            if(clock.aid<=now) clock.aid=0;
            if(infantry && aid && !clock.aid) {
                const auto hp=UnitHealth::read(u);
                if(std::int64_t(hp.current)*2<hp.maximum) {
                    heal(u,percent(hp.maximum,aid));
                    clock.aid=now+cooldown;
                }
            }
            if(rest) {
                if(!clock.rest) clock.rest=now+quiet;
                if(clock.rest<=now) {
                    heal(u,percent(UnitHealth::read(u).maximum,rest));
                    clock.rest=now+quiet;
                }
            }
            if(regen) {
                // Reuse the skirmish recovery controller and MO's actual
                // SelfHeal* settings. Joining mid-fight earns no free pulse.
                auto& r=clock.recovery;
                if(infantry && r.lastCombat<0) r.hit(now);
                const auto hp=UnitHealth::read(u);
                heal(u,r.tick(now,infantry,
                    infantry?rules->SelfHealInfantryFrames:rules->SelfHealUnitFrames,
                    infantry?rules->SelfHealInfantryAmount:rules->SelfHealUnitAmount,
                    hp.current,hp.maximum));
            } else clock.recovery={};
        }
        std::erase_if(clocks,[](const auto& entry){return !entry.second.seen || entry.second.empty();});
    }

    std::string save() const {
        if(!ready() || clocks.size()>32768) return {};
        const Frame now=gDriver->current().frame();
        const auto* rules=RulesClass::Instance;
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out<<"MT1 "<<now<<' '<<clocks.size()<<'\n';
        if(clocks.empty() && !bonus("B02") && !held("HX_U_UNI_10")) return out.str();
        std::map<Key,TechnoClass*> objects;
        const bool medic=held("HX_U_UNI_10"),nano=held("HX_U_UNI_12");
        const bool rest=bonus("B02")>0;
        for(auto* u:TechnoClass::Array) if(UnitHealth::alive(u)) {
            // Every active rest or medical recipient has a clock even at
            // full health. A truncated but otherwise canonical table cannot
            // silently restart a recovery period on load.
            const auto it=clocks.find(u->UniqueID);
            if((rest || medic) && field(u) && (rest || regenerates(u,medic,false))) {
                if(it==clocks.end() || (rest && !it->second.rest) ||
                   (medic && regenerates(u,true,false) && it->second.recovery.lastCombat<0)) return {};
            }
            if(it!=clocks.end() && !objects.emplace(it->first,u).second) return {};
        }
        if(now<0 || objects.size()!=clocks.size()) return {};
        for(const auto& [id,c]:clocks) {
            auto* u=objects.at(id);
            if(!u->Owner || !u->GetTechnoType() || c.empty()) return {};
            const bool active=field(u);
            const bool infantry=u->WhatAmI()==AbstractType::Infantry;
            if(c.rest && (!active || !bonus("B02") || c.rest<=now || c.rest>now+quiet)) return {};
            if(c.aid && (!infantry || !bonus("B04") || c.aid<=now || c.aid>now+cooldown)) return {};
            const auto& r=c.recovery;
            if(r.lastCombat != -1 || r.next != -1) {
                if(!rules || !active || !regenerates(u,medic,nano)) return {};
                if(infantry ? (r.lastCombat<0 || r.lastCombat>now) : r.lastCombat!=-1) return {};
                const int interval=infantry?rules->SelfHealInfantryFrames:rules->SelfHealUnitFrames;
                if(r.next != -1 && (r.next<=now || r.next>now+interval ||
                   (infantry && now-r.lastCombat<quiet))) return {};
            }
            out<<id<<' '<<u->Owner->ArrayIndex<<' '<<u->GetTechnoType()->ID<<' '
               <<c.rest<<' '<<c.aid<<' '<<r.lastCombat<<' '<<r.next<<'\n';
        }
        return out.str();
    }

    bool load(const std::string& data) {
        if(!ready() || data.empty() || data.size()>1024*1024) return false;
        std::istringstream in(data);
        in.imbue(std::locale::classic());
        std::string tag,model;
        Frame frame;
        unsigned count;
        if(!(in>>tag>>frame>>count) || tag!="MT1" || frame!=gDriver->current().frame() || count>32768) return false;
        MissionTactics tmp;
        for(unsigned i=0;i<count;++i) {
            Key id;
            int owner;
            Clock c;
            if(!(in>>id>>owner>>model>>c.rest>>c.aid>>c.recovery.lastCombat>>c.recovery.next) ||
               !id || model.size()>31 || !tmp.clocks.emplace(id,c).second) return false;
        }
        // Bind the recorded identity, controller and card-specific clocks to
        // the already restored world. No heals are issued on the read path.
        if(tmp.save()!=data) return false;
        clocks.swap(tmp.clocks);
        return true;
    }
};
