// Only per-object contributions survive a save. Never modify shared weapon,
// unit or building types. The native engine still owns orders and projectiles.
struct MissionAllies {
private:
    using Key = hex::Key;
    using Frame = hex::Frame;
    enum Kind { RankFloor, SpeedFloor, Turbine, HeroPayment, Magazine, Trained };
    struct Record {
        Kind kind;
        std::string model;
        double value; // rank credit, displaced speed, receipt, or reload frames removed
    };
    // Trained heroes can retain their purchase receipt. Repaired tanks may
    // still be reloading. Do not let one per-object effect erase another.
    std::map<Key,Record> records, trained;
    std::set<Key> repaired;
    std::vector<hex::Loss> refunds;
    Frame mercuryUntil = 0, skyUntil = 0;
    // This is only the synchronous SF_MultiShotLaunch selection, never a
    // command or timer. The next launch replaces it before extraShots().
    Key aero = 0, aeroTarget = 0, twin = 0;
    int twinSlot = 0;
    // Success at SF_MultiShotLaunch precedes final ammo accounting. Do not
    // treat ABRM's NoAmmoWeapon=1 laser as a new magazine.
    std::set<Key> primaryShots;

    static bool held(const char* id) {
        if (!gDriver || gHouses.size()!=1 || !gHouses[0] || gHouses[0]!=HouseClass::CurrentPlayer ||
            !gHouses[0]->IsHumanPlayer || gHouses[0]->IsObserver() || !gDriver->current().enabled()) return false;
        const auto& grants=gDriver->current().view(0).grants;
        return std::any_of(grants.begin(),grants.end(),[&](const auto& g){return g.card==id;});
    }
    static bool applies(const char* id, TechnoClass* u) {
        return held(id) && missionCardApplies(id,u);
    }
    static bool aerialGun(TechnoClass* u) {
        if (!u || !u->GetTechnoType() || u->WhatAmI()!=AbstractType::Unit) return false;
        const std::string_view id=u->GetTechnoType()->ID;
        return id=="AERO" || id=="AERO2";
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
    static const char* magazineCard(std::string_view model) {
        return model=="ABRM" ? "HX_US_ARM_01" : model=="BASS" ? "HX_US_ARM_03" : nullptr;
    }
    // The weapon ROF is independent of this one-round ammunition timer.
    // Preserve the exact multiplier at launch. A new grant during the cycle
    // must neither restart that timer nor invalidate an older contribution.
    static int magazineReduction(TechnoClass* u, const char* card, int prior=0) {
        if (!card || !gCatalog || !u || u->WhatAmI()!=AbstractType::Unit ||
            !u->GetTechnoType() || u->GetTechnoType()->Ammo!=1) return 0;
        const int duration=u->GetTechnoType()->EmptyReload;
        if (duration<=1) return 0;
        int bp=gCatalog->at(card).reloadBP;
        if (bp<=0 || bp>=10000) return 0;
        if (std::string_view(card)=="HX_US_ARM_01") {
            for (auto upgrade:{"HX_US_ARM_10","HX_US_ARM_20"}) {
                if (prior && prior==duration-scale(duration,bp)) return prior;
                if (!applies(upgrade,u)) break;
                bp=int(std::int64_t(bp)*gCatalog->at(upgrade).reloadBP/10000);
            }
        }
        return duration-scale(duration,bp);
    }
    static bool activeMagazine(TechnoClass* u,const Record& item) {
        if (!UnitHealth::alive(u) || !u->GetTechnoType() || u->Ammo!=0 ||
            item.model!=u->GetTechnoType()->ID) return false;
        if (!std::isfinite(item.value) || item.value<=0 || item.value>INT_MAX) return false;
        const int removed=int(item.value);
        // TimeLeft is the original span, not the live countdown. If a script
        // installs a different timer, that timer owns the new duration.
        return removed>0 && item.value==removed && u->ReloadTimer.GetTimeLeft()>0 &&
            u->ReloadTimer.TimeLeft==u->GetTechnoType()->EmptyReload-removed;
    }
    // ReloadTimer gates ammunition independently of the weapon's RearmTimer.
    // Only trim the freshly started native one-round cycle. Never start a
    // timer, change ammo, or overwrite a script-adjusted reload.
    bool shortenMagazine(TechnoClass* u) {
        if (!usable(u) || u->Ammo!=0 || records.count(u->UniqueID)) return false;
        auto* type=u->GetTechnoType();
        const char* card=magazineCard(type->ID);
        if (!card || !held(card) || !missionCardApplies(card,u)) return false;
        auto& timer=u->ReloadTimer;
        const int removed=magazineReduction(u,card);
        if (!removed || !timer.IsTicking() || timer.TimeLeft!=type->EmptyReload ||
            timer.GetTimeLeft()<type->EmptyReload-1 || timer.GetTimeLeft()<=removed) return false;
        records.emplace(u->UniqueID,Record{Magazine,type->ID,double(removed)});
        timer.TimeLeft-=removed;
        return true;
    }
    static void revoke(TechnoClass* u, const Record& item) {
        if (!UnitHealth::alive(u)) return;
        if (item.kind==Magazine) {
            if (activeMagazine(u,item)) u->ReloadTimer.TimeLeft+=int(item.value);
        } else if (item.kind==RankFloor || item.kind==Trained) {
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
        case Magazine: {
            const char* card=magazineCard(x.model);
            return card && applies(card,u) && activeMagazine(u,x) &&
                magazineReduction(u,card,int(x.value))==x.value;
        }
        case Trained:
        case RankFloor:
            return (x.kind==Trained ? applies("HX_U_INF_10",u) :
                    recruit(x.model) && applies("HX_A_INF_03",u)) &&
                u->WhatAmI()==AbstractType::Infantry && u->GetTechnoType()->Trainable && x.value>0 && x.value<=1 &&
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

    static bool validSecondary(TechnoClass* u, BulletClass* b, int slot) {
        auto* target=b->Target;
        if (!target || !b->Type || b->WH->Temporal || b->WH->MindControl) return false;
        const auto kind=target->WhatAmI();
        if (kind!=AbstractType::Aircraft && kind!=AbstractType::Unit &&
            kind!=AbstractType::Infantry && kind!=AbstractType::Building) return false;
        auto* victim=static_cast<TechnoClass*>(target);
        if (!usable(victim) || missionExcluded(victim) || !hostile(u->Owner,victim->Owner) ||
            !victim->GetTechnoType()->LegalTarget) return false;
        auto* current=u->GetWeapon(slot);
        auto* other=u->GetWeapon(slot==0 ? 1 : 0);
        if (!current || !current->WeaponType || current->WeaponType!=b->WeaponType ||
            current->WeaponType->Warhead!=b->WH || current->WeaponType->Damage<=0 ||
            !other || !other->WeaponType || other->WeaponType->Damage<=0) return false;
        auto* projectile=other->WeaponType->Projectile;
        auto* wh=other->WeaponType->Warhead;
        return projectile && wh && !wh->MindControl && !wh->Temporal &&
            (victim->IsInAir()?projectile->AA:projectile->AG);
    }
    static bool gunner(TechnoClass* u,int slot) {
        auto* rider=u->Passengers.FirstPassenger;
        return slot>0 && u->CurrentWeaponNumber==slot && u->GetTechnoType()->Gunner &&
            u->Passengers.NumPassengers==1 && UnitHealth::alive(rider) &&
            rider->WhatAmI()==AbstractType::Infantry && rider->GetTechnoType() &&
            rider->GetTechnoType()->IFVMode==slot && missionCrew(u,rider);
    }
public:
    bool skyActive(TechnoClass* u) const {
        return skyUntil>0 && aerialGun(u) && applies("HX_US_ARM_11",u) &&
            gDriver->current().frame()<skyUntil;
    }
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
    bool freezeWarhead(TechnoClass* unit, const WarheadTypeClass* wh) const {
        if (!wh) return false;
        const std::string_view id=wh->ID;
        // Native Cryobeam6 and TimeFreeze are zero-damage freezes that
        // immobilize through EMP as well as a speed multiplier. Never clear a
        // pre-existing EMP, scripted temporal shield or friendly protection.
        return (id=="Cryobeam6WH" || id=="TimeFreezeWH") && iceImmune(unit);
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
        const std::string_view model=from->GetTechnoType()->ID, warhead=wh->ID;
        if (model=="ABRM" && !from->Transporter) {
            if (warhead=="AbramsCannonWH" && applies("HX_US_ARM_10",from)) {
                amount=scale(amount,gCatalog->at("HX_US_ARM_10").firepowerBP);
                if (applies("HX_US_ARM_21",from)) amount=scale(amount,12500);
            } else if (warhead=="AbramsLaserWH" && applies("HX_US_ARM_20",from)) {
                amount=hex::runtime::laserTargetDamage(scale(amount,12000),
                    to->WhatAmI()==AbstractType::Unit,gCatalog->at("HX_US_ARM_20").base.v1);
            }
            return amount;
        }
        if (aerialGun(from) && !from->Transporter && to->IsInAir() &&
            (warhead=="AeroblazeWH" || warhead=="AeroblazeSniperWH") && applies("HX_US_ARM_22",from))
            return scale(amount,13000);
        if (mercuryUntil>0 && held("HX_US_ARM_03") && gDriver->current().frame()<mercuryUntil &&
            missionCardApplies("HX_US_ARM_03",from) && std::string_view(from->GetTechnoType()->ID)=="BASS" &&
            std::string_view(wh->ID)=="AthenaStrikeWH") return scale(amount,11500);
        return amount;
    }

    void prepareShot(TechnoClass* u, BulletClass* b, int slot) {
        aero=aeroTarget=twin=0;
        if (!usable(u) || u->Transporter || !b || !b->WH || !b->WeaponType || b->Health<=0) return;
        const std::string_view source=u->GetTechnoType()->ID;
        if (source=="ABRM" && (slot==0 || slot==1) && applies("HX_US_ARM_20",u) &&
            std::string_view(b->WH->ID)==(slot==0?"AbramsCannonWH":"AbramsLaserWH") &&
            validSecondary(u,b,slot)) {
            twin=u->UniqueID;
            twinSlot=slot;
        } else if ((source=="FV" || source=="AMC") && applies("HX_A_IFV_20",u) &&
                   gunner(u,slot) && validSecondary(u,b,slot)) {
            twin=u->UniqueID;
            twinSlot=slot;
        }
        if (slot==0) {
            const std::string_view id=u->GetTechnoType()->ID;
            const char* card=magazineCard(id);
            if (card && held(card) && missionCardApplies(card,u) &&
                std::string_view(b->WH->ID)==(id=="ABRM"?"AbramsCannonWH":"AthenaStrikeWH"))
                primaryShots.insert(u->UniqueID);
        }
        // Both AERO forms use AeroblazeFake in slot 0. Only a real slot 1
        // missile may add a target. The existing native launch path keeps
        // its projectile, range, flight and half-damage semantics.
        if (slot!=1 || !held("HX_US_ARM_02") || !missionCardApplies("HX_US_ARM_02",u) ||
            !b->Target || !b->Type || !b->Type->AA) return;
        const std::string_view model=u->GetTechnoType()->ID;
        const std::string_view wh=b->WH->ID;
        if (!((model=="AERO" && wh=="AeroblazeWH") || (model=="AERO2" && wh=="AeroblazeSniperWH"))) return;
        const auto targetKind=b->Target->WhatAmI();
        if (targetKind!=AbstractType::Aircraft && targetKind!=AbstractType::Unit &&
            targetKind!=AbstractType::Infantry) return;
        auto* victim=static_cast<TechnoClass*>(b->Target);
        if (plane(victim) && hostile(u->Owner,victim->Owner)) {
            aero=u->UniqueID;
            aeroTarget=victim->UniqueID;
        }
    }
    void shotCommitted(TechnoClass* u) {
        if (u && primaryShots.count(u->UniqueID) && shortenMagazine(u))
            primaryShots.erase(u->UniqueID);
    }
    int extraShots(TechnoClass* u, int slot) const {
        if (!u) return 0;
        if (twin && u->UniqueID==twin && slot==twinSlot) {
            // Native SF_MultiShotLaunch checks range and fires the opposite
            // mount (-2 for slot 1, -3 for slot 0), without a second ammo debit.
            if (std::string_view(u->GetTechnoType()->ID)=="ABRM" && applies("HX_US_ARM_20",u))
                return slot==0 ? -2 : -3;
            if (applies("HX_A_IFV_20",u) && gunner(u,slot)) return -3;
            return 0;
        }
        if (slot!=1 || !aero || u->UniqueID!=aero || !applies("HX_US_ARM_02",u)) return 0;
        return applies("HX_US_ARM_22",u) ? 3 : applies("HX_US_ARM_11",u) ? 2 : 1;
    }
    bool extraTarget(TechnoClass* u, TechnoClass* target) const {
        return extraShots(u,1)>0 && plane(target) && target->UniqueID!=aeroTarget &&
            hostile(u->Owner,target->Owner) &&
            target->IsClearlyVisibleTo(u->Owner);
    }

    void beforeOrders(const MissionProduction& production) {
        // A template or free reinforcement has no receipt. Preserve the actual
        // cost of a completed order even when the player picks the card later.
        const bool receipts=inPool("HX_A_INF_11"), veterans=held("HX_U_INF_10");
        if (!receipts && !veterans) return;
        for (auto* unit:TechnoClass::Array) {
            if (!usable(unit) || unit->WhatAmI()!=AbstractType::Infantry) continue;
            if (veterans && unit->GetTechnoType()->Trainable && unit->Veterancy.IsRookie() &&
                missionCardApplies("HX_U_INF_10",unit) && production.veteranRecruit(unit) &&
                trained.try_emplace(unit->UniqueID,Record{Trained,unit->GetTechnoType()->ID,
                                                          1.0-unit->Veterancy.Veterancy}).second) {
                unit->Veterancy.SetVeteran();
                unit->MarkForRedraw();
            }
            if (!receipts || !hero(unit->GetTechnoType()->ID) ||
                !missionCardApplies("HX_A_INF_11",unit)) continue;
            if (const int paid=production.paidHero(unit);paid>0)
                records.try_emplace(unit->UniqueID,Record{HeroPayment,unit->GetTechnoType()->ID,double(paid)});
        }
    }
    void destroyed(TechnoClass* v, TechnoClass* killer) {
        if (!v) return;
        primaryShots.erase(v->UniqueID);
        trained.erase(v->UniqueID);
        repaired.erase(v->UniqueID);
        if (held("HX_US_ARM_11") && killer && usable(killer) && missionControlled(killer) &&
            !missionExcluded(killer) && !missionExcluded(v) && hostile(killer->Owner,v->Owner) &&
            v->IsInAir() && v->WhatAmI()!=AbstractType::Building) {
            skyUntil=gDriver->current().frame()+5*hex::TicksPerSecond;
            if (aerialGun(killer) && applies("HX_US_ARM_22",killer)) killer->RearmTimer.Start(0);
        }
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
        if (!u) return;
        if (!missionOwned(u)) {
            primaryShots.erase(u->UniqueID);
            if (auto entry=trained.extract(u->UniqueID)) revoke(u,entry.mapped());
        }
        if (records.empty()) return;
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
        aero=aeroTarget=twin=0;
        if (now>=mercuryUntil) mercuryUntil=0;
        if (now>=skyUntil) skyUntil=0;
        const bool promote=held("HX_A_INF_03"), protect=held("HX_PA_ART_02"), rescue=held("HX_US_ARM_21");
        if (!promote && !protect && !rescue && records.empty() && primaryShots.empty() &&
            trained.empty() && repaired.empty()) return;
        std::set<Key> seen, seenRanks, seenRepairs;
        for (auto* u:TechnoClass::Array) {
            if (!UnitHealth::alive(u) || !u->GetTechnoType()) continue;
            const Key key=u->UniqueID;
            if (auto rank=trained.find(key);rank!=trained.end()) {
                if (eligible(u,rank->second)) seenRanks.insert(key);
                else {revoke(u,rank->second);trained.erase(rank);}
            }
            if (u->WhatAmI()==AbstractType::Unit && std::string_view(u->GetTechnoType()->ID)=="ABRM") {
                // Keep the consumed bit through a temporary change of owner.
                // Evaluate even while the same tank has an active Magazine.
                if (repaired.count(key)) seenRepairs.insert(key);
                else if (rescue && usable(u) && !u->Transporter && missionCardApplies("HX_US_ARM_21",u)) {
                    const auto hp=UnitHealth::read(u);
                    if (hp.current>0 && std::int64_t(hp.current)*4<hp.maximum) {
                        healBy(u,std::max(1,hp.maximum/4));
                        if (UnitHealth::read(u).current>hp.current) {
                            repaired.insert(key);
                            seenRepairs.insert(key);
                        }
                    }
                }
            }
            // Some engine paths publish the reload after SF_ShotCommitted.
            if (primaryShots.count(key)) shortenMagazine(u);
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
        primaryShots.clear();
        std::erase_if(records,[&](const auto& pair){return !seen.count(pair.first);});
        std::erase_if(trained,[&](const auto& pair){return !seenRanks.count(pair.first);});
        repaired.swap(seenRepairs);
    }

    std::string save() const {
        if (!gDriver || !refunds.empty() || !primaryShots.empty() ||
            records.size()+trained.size()+repaired.size()>32768) return {};
        std::map<Key,TechnoClass*> objects;
        if (!records.empty() || !trained.empty() || !repaired.empty()) for (auto* u:TechnoClass::Array) {
            if (!u) continue;
            const auto key=u->UniqueID;
            if ((records.count(key) || trained.count(key) || repaired.count(key)) &&
                !objects.emplace(key,u).second) return {};
        }
        std::ostringstream out;
        out.imbue(std::locale::classic());
        const bool extended=held("HX_US_ARM_11") || held("HX_US_ARM_21") || held("HX_U_INF_10");
        if (!extended && (skyUntil || !trained.empty() || !repaired.empty())) return {};
        out << (extended ? "MAL2 " : "MAL1 ") << mercuryUntil << ' ' << records.size();
        if (extended) out << ' ' << skyUntil << ' ' << trained.size() << ' ' << repaired.size();
        out << '\n';
        for (const auto* group:{&records,&trained}) for (const auto& [key,item]:*group) {
            const auto found=objects.find(key);
            if (found==objects.end() || !eligible(found->second,item)) return {};
            auto* u=found->second;
            if (item.kind==Trained && records.count(key) && records.at(key).kind!=HeroPayment) return {};
            out << key << ' ' << int(item.kind) << ' ' << item.model << ' ' << u->Owner->ArrayIndex
                << ' ' << std::bit_cast<std::uint64_t>(item.value)
                << ' ' << (item.kind==RankFloor || item.kind==Trained ?
                           std::bit_cast<std::uint32_t>(u->Veterancy.Veterancy) :
                           item.kind==Magazine ? unsigned(u->ReloadTimer.GetTimeLeft()) : 0u) << '\n';
        }
        for (const auto key:repaired) {
            const auto found=objects.find(key);
            if (found==objects.end() || !held("HX_US_ARM_21")) return {};
            auto* u=found->second;
            if (!UnitHealth::alive(u) || !u->Owner || missionExcluded(u) ||
                u->WhatAmI()!=AbstractType::Unit || std::string_view(u->GetTechnoType()->ID)!="ABRM") return {};
            out << key << ' ' << u->Owner->ArrayIndex << '\n';
        }
        return out.str();
    }
    bool load(const std::string& data) {
        if (!gDriver || data.empty() || data.size()>2*1024*1024) return false;
        MissionAllies temp;
        std::istringstream in(data);
        in.imbue(std::locale::classic());
        std::string magic;
        unsigned count=0,ranks=0,used=0;
        if (!(in>>magic>>temp.mercuryUntil>>count) || (magic!="MAL1" && magic!="MAL2") ||
            count>32768 || temp.mercuryUntil<0) return false;
        const auto frame=gDriver->current().frame();
        if (temp.mercuryUntil && (!held("HX_US_ARM_03") || temp.mercuryUntil<=frame ||
            temp.mercuryUntil>frame+20*hex::TicksPerSecond)) return false;
        if (magic=="MAL2") {
            if (!(in>>temp.skyUntil>>ranks>>used) || ranks>32768-count || used>32768-count-ranks ||
                temp.skyUntil<0 || (temp.skyUntil && (!held("HX_US_ARM_11") ||
                temp.skyUntil<=frame || temp.skyUntil>frame+5*hex::TicksPerSecond))) return false;
        }
        for (unsigned i=0;i<count+ranks;++i) {
            Key key=0;
            int kind=0, owner=0;
            std::string model;
            std::uint64_t bits=0;
            std::uint32_t projection=0;
            auto& group=i<count ? temp.records : temp.trained;
            if (!(in>>key>>kind>>model>>owner>>bits>>projection) || !key || model.size()>31 ||
                (i<count ? kind<RankFloor || kind>Magazine : kind!=Trained) ||
                !group.emplace(key,Record{Kind(kind),model,std::bit_cast<double>(bits)}).second) return false;
        }
        for (unsigned i=0;i<used;++i) {
            Key key=0;
            int owner=0;
            if (!(in>>key>>owner) || !key || !temp.repaired.insert(key).second) return false;
        }
        // Re-encode from the restored native objects, never replay a reward.
        if (temp.save()!=data) return false;
        *this=std::move(temp);
        return true;
    }
};
