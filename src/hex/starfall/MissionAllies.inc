// Only per-object contributions survive a save. Never modify shared weapon,
// unit or building types. The native engine still owns orders and projectiles.
struct MissionAllies {
private:
    using Key = hex::Key;
    using Frame = hex::Frame;
    enum Kind { RankFloor, SpeedFloor, Turbine, HeroPayment };
    struct Record {
        Kind kind;
        std::string model;
        double value; // rank credit, displaced speed, or verified purchase price
    };
    // The four classes have disjoint model sets. IDs are native UniqueIDs.
    std::map<Key,Record> records;
    std::vector<hex::Loss> refunds;
    Frame mercuryUntil = 0;
    // This is only the synchronous SF_MultiShotLaunch selection, never a
    // command or timer. The next launch replaces it before extraShots().
    Key aero = 0;

    static bool held(const char* id) {
        if (!gDriver || gHouses.size()!=1 || !gHouses[0] || gHouses[0]!=HouseClass::CurrentPlayer ||
            !gHouses[0]->IsHumanPlayer || !gDriver->current().enabled()) return false;
        const auto& grants=gDriver->current().view(0).grants;
        return std::any_of(grants.begin(),grants.end(),[&](const auto& g){return g.card==id;});
    }
    static bool inPool(const char* id) {
        if (!gDriver) return false;
        for (const auto& round:gDriver->current().matchConfig().campaignRounds)
            if (std::find(round.begin(),round.end(),id)!=round.end()) return true;
        return false;
    }
    static bool hero(std::string_view id) { return id=="TANY" || id=="SIEG" || id=="ARMR"; }
    static bool recruit(std::string_view id) { return id=="E1" || id=="GGI" || id=="JUMPJET"; }
    static bool hostile(HouseClass* own, HouseClass* other) {
        return own && other && own!=other && !other->IsNeutral() &&
            !own->IsAlliedWith(other) && !other->IsAlliedWith(own);
    }
    static bool present(TechnoClass* u) {
        return u && u->GetTechnoType() && UnitHealth::alive(u) && (usable(u) ||
            (u->Transporter && usable(u->Transporter)));
    }
    static bool plane(TechnoClass* u) {
        return usable(u) && u->GetTechnoType()->LegalTarget && u->IsInAir() &&
            !missionExcluded(u) && !u->MindControlledBy && !u->MindControlledByAUnit &&
            !u->MindControlledByHouse;
    }
    static double& speed(TechnoClass* u) { return static_cast<FootClass*>(u)->SpeedMultiplier; }
    static bool canMove(TechnoClass* u) {
        return usable(u) && !u->Transporter && !u->Deactivated && !u->IsUnderEMP() &&
               u->CurrentMission!=Mission::Sleep;
    }
    static void revoke(TechnoClass* u, const Record& item) {
        if (!UnitHealth::alive(u)) return;
        if (item.kind==RankFloor) {
            auto& rank=u->Veterancy.Veterancy;
            // Retain combat experience since promotion. A script demotion is
            // authoritative and replaces our projection rather than stacking.
            if (rank>=1.0f) rank=float(std::max(0.0,double(rank)-item.value));
            u->MarkForRedraw();
        } else if (item.kind==SpeedFloor && u->WhatAmI()==AbstractType::Unit &&
                   speed(u)==1.0) {
            speed(u)=item.value;
        }
    }
    static int scale(int amount,int bp) {
        return int(std::clamp<std::int64_t>((std::int64_t(amount)*bp+5000)/10000,1,INT_MAX));
    }
    static bool eligible(TechnoClass* u, const Record& x) {
        if (!u || !u->GetTechnoType() || !UnitHealth::alive(u) || x.model!=u->GetTechnoType()->ID ||
            !std::isfinite(x.value) || !u->Owner) return false;
        switch (x.kind) {
        case RankFloor:
            return held("HX_A_INF_03") && recruit(x.model) && u->WhatAmI()==AbstractType::Infantry &&
                missionCardApplies("HX_A_INF_03",u) && x.value>0 && x.value<=1 &&
                u->Veterancy.Veterancy>=1 && std::isfinite(u->Veterancy.Veterancy);
        case SpeedFloor:
            return held("HX_PA_ART_02") && x.model=="KTNK" && u->WhatAmI()==AbstractType::Unit &&
                missionCardApplies("HX_PA_ART_02",u) && canMove(u) && x.value>=0 && x.value<1 && speed(u)==1.0;
        case Turbine:
            // Retained while captured. power() always rechecks the current owner.
            return held("HX_A_BLD_01") && x.model=="GAPOWR" && u->WhatAmI()==AbstractType::Building &&
                x.value==0 && !missionExcluded(u);
        case HeroPayment:
            // Retain the original receipt through a temporary capture. A loss
            // while it is in an AI house still fails the live owner check.
            return inPool("HX_A_INF_11") && hero(x.model) && !missionExcluded(u) &&
                x.value>0 && x.value<=INT_MAX && x.value==u->Value;
        }
        return false;
    }

public:
    bool aircraft(TechnoClass* u) const {
        return held("HX_A_AIR_01") && missionCardApplies("HX_A_AIR_01",u) &&
            hex::runtime::airTrainingFlier(u->GetTechnoType()->ID);
    }
    bool crush(const TechnoClass* victim) const {
        if (!victim || (victim->WhatAmI()!=AbstractType::Unit && victim->WhatAmI()!=AbstractType::Infantry))
            return false;
        return held("HX_U_STR_24") && missionCardApplies("HX_U_STR_24",const_cast<TechnoClass*>(victim));
    }
    bool iceImmune(TechnoClass* unit) const {
        return held("HX_PA_ART_02") && missionCardApplies("HX_PA_ART_02",unit) &&
            unit->WhatAmI()==AbstractType::Unit && std::string_view(unit->GetTechnoType()->ID)=="KTNK";
    }
    void powerCast(SuperClass* sw) {
        // SF_ActionSequenceLaunch forwards actual native Launch calls only.
        if (held("HX_US_ARM_03") && sw && sw->Owner==gHouses[0] && sw->Type &&
            std::string_view(sw->Type->ID)=="MercurySpecial" && sw->IsPresent &&
            sw->IsReady && !sw->IsSuspended)
            mercuryUntil=gDriver->current().frame()+20*hex::TicksPerSecond;
    }
    int damage(int amount, TechnoClass* from, TechnoClass* to, WarheadTypeClass* wh, HouseClass* owner) const {
        if (amount<=0 || !to || !to->Owner || !wh || missionExcluded(to) ||
            (from && owner && from->Owner!=owner)) return amount;
        auto* attacker=from?from->Owner:owner;
        if (held("HX_A_INF_11") && missionCardApplies("HX_A_INF_11",to) &&
            hero(to->GetTechnoType()->ID) && hostile(to->Owner,attacker))
            return scale(amount,gCatalog->at("HX_A_INF_11").damageTakenBP);
        if (!present(from) || !hostile(attacker,to->Owner)) return amount;
        if (aircraft(from) && to->IsInAir()) return scale(amount,11500);
        if (mercuryUntil>0 && held("HX_US_ARM_03") && gDriver->current().frame()<mercuryUntil &&
            missionCardApplies("HX_US_ARM_03",from) && std::string_view(from->GetTechnoType()->ID)=="BASS" &&
            std::string_view(wh->ID)=="AthenaStrikeWH") return scale(amount,11500);
        return amount;
    }

    void prepareShot(TechnoClass* u, BulletClass* b, int slot) {
        aero=0;
        // Both AERO forms use AeroblazeFake in slot 0. Only a real slot 1
        // missile may add a target. The existing native launch path keeps
        // its projectile, range, flight and half-damage semantics.
        if (slot!=1 || !held("HX_US_ARM_02") || !missionCardApplies("HX_US_ARM_02",u) ||
            !usable(u) || !b || !b->Target || !b->Type || !b->Type->AA || b->Health<=0 ||
            !b->WeaponType || !b->WH) return;
        const std::string_view model=u->GetTechnoType()->ID;
        const std::string_view wh=b->WH->ID;
        if (!((model=="AERO" && wh=="AeroblazeWH") || (model=="AERO2" && wh=="AeroblazeSniperWH"))) return;
        const auto targetKind=b->Target->WhatAmI();
        if (targetKind!=AbstractType::Aircraft && targetKind!=AbstractType::Unit &&
            targetKind!=AbstractType::Infantry) return;
        auto* victim=static_cast<TechnoClass*>(b->Target);
        if (plane(victim) && hostile(u->Owner,victim->Owner)) aero=u->UniqueID;
    }
    int extraShots(TechnoClass* u, int slot) const {
        return slot==1 && aero && u && u->UniqueID==aero && missionCardApplies("HX_US_ARM_02",u) ? 1 : 0;
    }
    bool extraTarget(TechnoClass* u, TechnoClass* target) const {
        return extraShots(u,1) && plane(target) && hostile(u->Owner,target->Owner) &&
            target->IsClearlyVisibleTo(u->Owner);
    }

    void beforeOrders(const MissionProduction& production) {
        // A template or free reinforcement has no receipt. Preserve the actual
        // cost of a completed order even when the player picks the card later.
        if (!inPool("HX_A_INF_11")) return;
        for (auto* unit:TechnoClass::Array) {
            if (!usable(unit) || !hero(unit->GetTechnoType()->ID) ||
                !missionCardApplies("HX_A_INF_11",unit)) continue;
            if (const int paid=production.paidHero(unit);paid>0)
                records.try_emplace(unit->UniqueID,Record{HeroPayment,unit->GetTechnoType()->ID,double(paid)});
        }
    }
    void destroyed(TechnoClass* v, TechnoClass* killer) {
        if (!v) return;
        auto item=records.extract(v->UniqueID);
        if (!item || item.mapped().kind!=HeroPayment || !held("HX_A_INF_11") ||
            !missionCardApplies("HX_A_INF_11",v) || !killer || !hostile(v->Owner,killer->Owner) ||
            item.mapped().model!=v->GetTechnoType()->ID || item.mapped().value!=v->Value) return;
        const auto cell=v->GetMapCoords();
        hex::Loss loss;
        loss.type=item.mapped().model;
        loss.infantry=true;
        loss.paid=int(item.mapped().value);
        loss.x=cell.X; loss.y=cell.Y;
        refunds.push_back(loss);
    }
    void collect(hex::Facts& facts) {
        facts.losses.insert(facts.losses.end(),refunds.begin(),refunds.end());
        refunds.clear();
    }

    void built(TechnoClass* unit) {
        if (!held("HX_A_BLD_01") || !missionControlled(unit) || missionExcluded(unit) ||
            unit->WhatAmI()!=AbstractType::Building || std::string_view(unit->GetTechnoType()->ID)!="GAPOWR" ||
            !missionPaidBuilding(static_cast<BuildingClass*>(unit))) return;
        if (records.try_emplace(unit->UniqueID,Record{Turbine,"GAPOWR",0}).second)
            unit->Owner->RecheckPower=true;
    }
    bool hasTurbines(const HouseClass* house) const {
        return !records.empty() && held("HX_A_BLD_01") && house==gHouses[0];
    }
    int power(BuildingClass* plant,int original) const {
        if (original<=0 || !plant || !hasTurbines(plant->Owner) || !operational(plant) ||
            !missionControlled(plant) || missionExcluded(plant) || std::string_view(plant->Type->ID)!="GAPOWR" ||
            plant->Type->PowerBonus<=0) return original;
        const auto it=records.find(plant->UniqueID);
        if (it==records.end() || it->second.kind!=Turbine) return original;
        for (auto* upgrade:plant->Upgrades) if (upgrade) return original;
        auto* upgrade=BuildingTypeClass::Find("GAPOWRUP");
        if (!upgrade || upgrade->PowerBonus<=0) return original;
        // Virtual turbine. The map continues to see the original type and
        // upgrade slots. Damage/scenario scaling of the native output remains.
        const auto extra=std::int64_t(original)*upgrade->PowerBonus/plant->Type->PowerBonus;
        return int(std::min<std::int64_t>(INT_MAX,original+extra));
    }
    void revokeIfLost(TechnoClass* u) {
        if (!u || records.empty()) return;
        auto it=records.find(u->UniqueID);
        if (it==records.end()) return;
        if (it->second.kind==Turbine) {
            if (!gHouses.empty() && gHouses[0]) gHouses[0]->RecheckPower=true;
            return;
        }
        if (it->second.kind==HeroPayment || (missionOwned(u) && it->second.model==u->GetTechnoType()->ID)) return;
        revoke(u,it->second);
        records.erase(it);
    }
    void tick(Frame now) {
        aero=0;
        if (now>=mercuryUntil) mercuryUntil=0;
        const bool promote=held("HX_A_INF_03"), protect=held("HX_PA_ART_02");
        if (!promote && !protect && records.empty()) return;
        std::set<Key> seen;
        for (auto* u:TechnoClass::Array) {
            if (!UnitHealth::alive(u) || !u->GetTechnoType()) continue;
            const Key key=u->UniqueID;
            auto it=records.find(key);
            if (it!=records.end()) {
                if (eligible(u,it->second)) { seen.insert(key); continue; }
                revoke(u,it->second);
                records.erase(it);
            }
            if (!present(u)) continue;
            const auto model=u->GetTechnoType()->ID;
            if (promote && recruit(model) && u->WhatAmI()==AbstractType::Infantry &&
                missionCardApplies("HX_A_INF_03",u) && u->GetTechnoType()->Trainable && u->Veterancy.IsRookie()) {
                records.emplace(key,Record{RankFloor,model,1.0-u->Veterancy.Veterancy});
                u->Veterancy.SetVeteran();
                u->MarkForRedraw();
                seen.insert(key);
            } else if (protect && iceImmune(u) && canMove(u) && speed(u)>=0 && speed(u)<1) {
                records.emplace(key,Record{SpeedFloor,model,speed(u)});
                speed(u)=1;
                seen.insert(key);
            }
        }
        std::erase_if(records,[&](const auto& pair){return !seen.count(pair.first);});
    }

    std::string save() const {
        if (!gDriver || !refunds.empty() || records.size()>32768) return {};
        std::map<Key,TechnoClass*> objects;
        if (!records.empty()) for (auto* u:TechnoClass::Array)
            if (u && records.count(u->UniqueID)) objects.emplace(u->UniqueID,u);
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out << "MAL1 " << mercuryUntil << ' ' << records.size() << '\n';
        for (const auto& [key,item]:records) {
            const auto found=objects.find(key);
            if (found==objects.end() || !eligible(found->second,item)) return {};
            auto* u=found->second;
            out << key << ' ' << int(item.kind) << ' ' << item.model << ' ' << u->Owner->ArrayIndex
                << ' ' << std::bit_cast<std::uint64_t>(item.value)
                << ' ' << (item.kind==RankFloor ? std::bit_cast<std::uint32_t>(u->Veterancy.Veterancy) : 0u) << '\n';
        }
        return out.str();
    }
    bool load(const std::string& data) {
        if (!gDriver || data.empty() || data.size()>2*1024*1024) return false;
        MissionAllies temp;
        std::istringstream in(data);
        in.imbue(std::locale::classic());
        std::string magic;
        unsigned count=0;
        if (!(in>>magic>>temp.mercuryUntil>>count) || magic!="MAL1" || count>32768 || temp.mercuryUntil<0) return false;
        const auto frame=gDriver->current().frame();
        if (temp.mercuryUntil && (!held("HX_US_ARM_03") || temp.mercuryUntil<=frame ||
            temp.mercuryUntil>frame+20*hex::TicksPerSecond)) return false;
        for (unsigned i=0;i<count;++i) {
            Key key=0;
            int kind=0, owner=0;
            std::string model;
            std::uint64_t bits=0;
            std::uint32_t rank=0;
            if (!(in>>key>>kind>>model>>owner>>bits>>rank) || !key || kind<RankFloor ||
                kind>HeroPayment || model.size()>31 ||
                !temp.records.emplace(key,Record{Kind(kind),model,std::bit_cast<double>(bits)}).second) return false;
        }
        // Re-encode from the restored native objects, never replay a reward.
        if (temp.save()!=data) return false;
        *this=std::move(temp);
        return true;
    }
};
