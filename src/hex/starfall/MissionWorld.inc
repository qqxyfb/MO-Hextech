static bool missionTrigger(const char* key) {
    for(auto* trigger:TriggerClass::Array)
        if(trigger && trigger->Enabled && !trigger->Destroyed && trigger->Type &&
           !strcmp(trigger->Type->ID,key)) return true;
    return false;
}
static bool missionOrder(TechnoTypeClass* type,HouseClass* player) {
    if(!type || type->Cost<=0 ||
       player->CanBuild(type,false,false)==CanBuildResult::Unbuildable) return false;
    // Check the real producer, including a busy one, independently of cash or queue.
    auto* plant=type->FindFactory(true,true,false,player);
    return operational(plant) && MissionProduction::plant(plant) && !plant->BeingWarpedOut &&
        !plant->Deactivated && !plant->IsUnderEMP() &&
        !plant->MindControlledBy && !plant->MindControlledByAUnit;
}
static void missionWeapons(hex::campaign::World& world,TechnoTypeClass* type) {
    if(!type || !world.has(type->ID) || type->WhatAmI()==AbstractType::BuildingType) return;
    auto* inf=InfantryTypeClass::Find("E2");
    auto* armor=UnitTypeClass::Find("HTNK");
    for(int slot=0;slot<2;++slot) {
        auto* gun=type->GetWeapon(size_t(slot),false).WeaponType;
        if(!gun || gun->Damage<=1 || !gun->Warhead || !gun->Projectile || !gun->Projectile->AG ||
           gun->Warhead->MindControl || gun->Warhead->Temporal) continue;
        auto effective=[&](TechnoTypeClass* target,bool infantry) {
            if(!target || !gCatalog->all().count(infantry?"HX_U_UNI_01":"HX_U_UNI_02")) return false;
            const auto damage=MapClass::GetTotalDamage(gun->Damage,gun->Warhead,target->Armor,0);
            if(damage<=0) return false;
            const auto ratio=MapClass::GetTotalDamage(10000,gun->Warhead,target->Armor,0);
            hex::Stats stats;
            if(infantry) { stats.antiInfantry=1; stats.infantryAmmo=gCatalog->at("HX_U_UNI_01").base; }
            else { stats.antiArmor=1; stats.armorAmmo=gCatalog->at("HX_U_UNI_02").base; }
            return (std::int64_t(damage)*stats.ammoPercent(infantry,ratio)+50)/100>damage;
        };
        if(effective(inf,true)) world.vsInfantry.insert(type->ID);
        if(effective(armor,false)) world.vsArmor.insert(type->ID);
    }
}
// Crew cards require a usable combination, not just two names in the map.
// FV and AMC replace the vehicle mount. JACKAL fires the passenger's weapon.
static bool missionCrewReady(const hex::campaign::Rule& rule,const hex::campaign::World& world,
                             const hex::campaign::Models& active) {
    auto ready=[&](const std::string& id){return active.count(id) || world.orders.count(id);};
    const bool ifv=rule.id=="HX_A_IFV_02";
    if(rule.models.empty()) return false;
    const auto& host=rule.models.front();
    auto* vehicle=UnitTypeClass::Find(host.c_str());
    if(!ready(host) || !vehicle || vehicle->Passengers!=1 || vehicle->SizeLimit<=0 ||
       (ifv ? !vehicle->Gunner : !vehicle->OpenTopped)) return false;
    const auto compatible=[&](const std::string& id) {
        if(!ready(id)) return false;
        // InfantryTypeClass::Size() is the object size. The INI passenger
        // size is the TechnoTypeClass field hidden by that method.
        TechnoTypeClass* rider=InfantryTypeClass::Find(id.c_str());
        if(!rider || rider->Size>vehicle->SizeLimit || rider->Size>vehicle->Passengers) return false;
        const int slot=ifv?rider->IFVMode:0;
        if(ifv && (slot<=0 || slot>=vehicle->WeaponCount || slot>=TechnoTypeClass::MaxWeapons)) return false;
        auto* gun=ifv ? vehicle->GetWeapon(size_t(slot),false).WeaponType
                      : rider->GetWeapon(size_t(0),false).WeaponType;
        if(!gun || gun->Damage<=0 || !gun->Projectile || !gun->Warhead ||
           gun->Warhead->MindControl || gun->Warhead->Temporal) return false;
        if(!ifv) return true;
        auto* base=vehicle->GetWeapon(size_t(0),false).WeaponType;
        return base && base->Warhead && base->Warhead!=gun->Warhead;
    };
    if(!mission->trial.row) return compatible("E1") || compatible("GGI");
    return std::any_of(rule.partners.begin(),rule.partners.end(),compatible);
}
static BuildingClass* missionBuildingAt(int x,int y,const char* model) {
    auto* cell=MapClass::Instance.TryGetCellAt(CellStruct{short(x),short(y)});
    auto* b=cell?cell->GetBuilding():nullptr;
    return usable(b) && b->Type && !strcmp(b->Type->ID,model)?b:nullptr;
}
// Camera sequences can briefly enable a trigger before a team finishes
// unloading. Persist only the historical signal. The momentary objects and
// permissions must still pass Trial::arrived and Rule::applies on this frame.
static void missionStory(hex::campaign::World& world,ScenarioClass* scenario,bool inTowerArea) {
    using Story=hex::campaign::Story;
    auto& seen=mission->observations;
    const auto& trial=mission->trial;
    const std::string_view map=trial.row->map;
    if(map=="EDILEMMA.MAP") {
        unsigned living=0;
        for(const auto& cell:Story::reactors) {
            auto* b=missionBuildingAt(cell.x,cell.y,"NANRCT");
            if(b && b->Owner && b->Owner->Type && !strcmp(b->Owner->Type->ID,"USSR") &&
               b->AttachedTag && b->AttachedTag->Type &&
               !strcmp(b->AttachedTag->Type->ID,"01000088")) ++living;
        }
        world.reactors=Story::observeReactors(seen,living,missionTrigger("01000158"));
    } else if(map=="AHYST.MAP") {
        if(inTowerArea && missionBuildingAt(142,97,"CARADI")) seen|=Story::spireVisited;
        world.spire=(seen&Story::spireVisited)!=0;
    } else if(map=="EBREED.MAP") {
        auto* yard=missionBuildingAt(65,66,"YACNST");
        if(scenario->LocalVariables[7].Value && operational(yard) && missionControlled(yard))
            seen|=Story::yardRecaptured;
        world.recaptured=(seen&Story::yardRecaptured)!=0;
    }
    for(const auto& group:trial.groups) for(const auto& gate:group) {
        if(gate.rfind("__TRIGGER_",0)!=0) continue;
        if(missionTrigger(gate.c_str()+10)) seen|=Story::stagedTrigger;
        if(seen&Story::stagedTrigger) world.triggered.insert(gate.substr(10));
    }
}
// Recheck actual units and legal mobile orders each frame. An operational
// barracks can qualify its paid infantry, never a free scripted reinforcement.
static void missionSixFacts(hex::Facts& facts,const hex::campaign::World& world,
                            const hex::campaign::Models& tactical) {
    using namespace hex::campaign;
    auto& eligible=facts.campaignEligible;
    auto addReserve=[&](const char* code) {
        for(const char tier:std::string_view("CRP")) eligible.insert(std::string(code)+"-"+tier);
    };
    if(!tactical.empty()) addReserve("B02");
    for(const auto& name:tactical) {
        auto* type=TechnoTypeClass::Find(name.c_str());
        if(!type) continue;
        const auto cat=categoryOf(type);
        if(cat==hex::Category::Infantry) {
            addReserve("B04");
            if(world.vsInfantry.count(name)) addReserve("B03");
        }
        if(cat==hex::Category::Vehicle && world.vsArmor.count(name)) addReserve("B01");
    }
    // No arbitrary unit from the global catalogue is queried. The native
    // order probe already required a live, powered same-controller producer.
    auto combat=[&](const std::string& name) {
        auto* t=TechnoTypeClass::Find(name.c_str());
        if(!t) return;
        const auto cat=categoryOf(t);
        if(mission->trial.row && mission->trial.row->side==3 && missionCrushable(t))
            eligible.insert("HX_U_STR_24");
        if(cat==hex::Category::Infantry) {
            eligible.insert("HX_U_UNI_06"); eligible.insert("HX_U_UNI_10");
        } else if(cat==hex::Category::Vehicle) {
            eligible.insert("HX_U_UNI_08"); eligible.insert("HX_U_UNI_12"); eligible.insert("HX_U_ARM_11");
            if(missionLogistics(t)) eligible.insert("HX_U_UNI_05");
        } else if(cat==hex::Category::Aircraft) eligible.insert("HX_U_UNI_07");
        else return;
        if(world.vsInfantry.count(name)) eligible.insert("HX_U_UNI_01");
        if(world.vsArmor.count(name)) eligible.insert("HX_U_UNI_02");
    };
    for(const auto& name:world.owned) combat(name);
    for(const auto& name:world.orders) {
        combat(name);
        auto* t=TechnoTypeClass::Find(name.c_str());
        if(!t) continue;
        if(lineOf(t)>=0) addReserve("B02");
        if(categoryOf(t)==hex::Category::Infantry) addReserve("B04");
        for(const auto* id:{"HX_U_ECO_03","HX_U_ECO_04","HX_U_ECO_12","HX_U_PRO_01",
                            "HX_U_INF_10","HX_U_STR_02","HX_U_STR_03","HX_U_STR_08"}) {
            if(std::string_view(id)=="HX_U_STR_02" && categoryOf(t)!=hex::Category::Infantry) continue;
            if(missionOrderApplies(id,t)) eligible.insert(id);
        }
    }
    if(world.mining) eligible.insert("HX_U_ECO_01");
    for(const auto& round:gDriver->current().matchConfig().campaignRounds)
        for(const auto& id:round) if(auto* root=lineage(id)) {
            if(eligible.count(root) || (id=="HX_A_IFV_20" && eligible.count("HX_A_IFV_02")))
                eligible.insert(id);
        }
    // In the pilot, preserve all three story gates. Other maps bank the six
    // choices at their audited entry, even when this is the only safe window.
    auto stage=facts.campaignReady;
    if(mission->trial.row) facts.campaignReady=stage ? 63u : 0u;
    else facts.campaignReady=(stage&1u?3u:0u)|(stage&2u?4u:0u)|(stage&4u?56u:0u);
}
static hex::Facts missionFacts() {
    auto* player=gHouses.front();
    auto* scenario=ScenarioClass::Instance;
    hex::Facts facts;
    if(!scenario || !missionController(player)) {
        facts.active=false;
        return facts;
    }
    if(player->IsWinner || player->IsLoser || player->Defeated ||
       (!mission->trial.row && (missionTrigger("01000179") || missionTrigger("01000242") ||
                                missionTrigger("01000467")))) {
        if(mission->lastSample!="ended") {
            log("campaign ended winner="+std::to_string(player->IsWinner)+" loser="+
                std::to_string(player->IsLoser)+" defeated="+std::to_string(player->Defeated));
            mission->lastSample="ended";
        }
        facts.campaignEnded=true;
        return facts;
    }
    const bool locked=Unsorted::UserInputLocked || scenario->UserInputLocked;
    mission->sawLock |= locked;
    const auto& trial=mission->trial;
    const bool requireLock=!trial.row || (trial.row->lockMask&trial.difficulty);
    facts.campaignPlayable=(!requireLock || mission->sawLock) && !locked && Unsorted::TacticalActive;
    facts.balance=player->Available_Money();
    mission->allies.collect(facts);
    if(!gDriver->current().campaignRound()) {
        if(alliedSeats[0].has("HX_U_ECO_01") || alliedSeats[0].has("HX_A_ECO_01") || alliedSeats[0].has("HX_A_CHR_01"))
            mission->mining.tick(facts);
        return facts;
    }
    hex::campaign::World world;
    hex::campaign::Models activeCrew,tactical;
    const bool six=missionSix();
    const bool checkCrew=std::any_of(mission->policy.cards.begin(),mission->policy.cards.end(),
        [](const auto& rule){return rule.condition=="Crew";});
    const std::string_view map=trial.row?trial.row->map:hex::campaign::Policy::map;
    bool inTowerArea=false;
    for(auto* unit:TechnoClass::Array) {
        if(!unit || unit->Owner!=player || !unit->IsAlive || unit->Health<=0) continue;
        if(six && usable(unit) && !unit->Transporter && !unit->Deactivated && !unit->IsUnderEMP() &&
           missionTacticalTarget(unit)) tactical.insert(unit->GetTechnoType()->ID);
        if(!missionOwned(unit)) continue;
        if(six && (unit->Deactivated || unit->IsUnderEMP() ||
           (unit->Transporter && (unit->Transporter->Deactivated || unit->Transporter->IsUnderEMP())))) continue;
        if(trial.row && usable(unit) && !unit->Transporter &&
           (unit->WhatAmI()!=AbstractType::Building || operational(static_cast<BuildingClass*>(unit)))) {
            world.deployed.insert(unit->GetTechnoType()->ID);
            if(map=="AHYST.MAP") {
                const auto coords=unit->GetMapCoords();
                inTowerArea |= hex::campaign::Story::inTowerArea(coords.X,coords.Y);
            }
            if(map=="EREALITY.MAP") world.safeInfantry|=unit->WhatAmI()==AbstractType::Infantry;
        }
        if(usable(unit) || (unit->Transporter && usable(unit->Transporter))) {
            const auto* id=unit->GetTechnoType()->ID;
            world.owned.insert(id);
            if(checkCrew && !unit->Deactivated && !unit->IsUnderEMP() &&
               (!unit->Transporter || (!unit->Transporter->Deactivated && !unit->Transporter->IsUnderEMP())))
                activeCrew.insert(id);
        }
    }
    world.mining=mission->mining.tick(facts);
    if(!trial.row) world.consumers=mission->production.hasConsumers();
    auto candidate=[&](TechnoTypeClass* type,bool producible=true) {
        if(!type) return;
        if(producible && missionOrder(type,player)) world.orders.insert(type->ID);
        missionWeapons(world,type);
    };
    auto eligible=[&](const auto& rule) {
        return rule.applies(world) && (rule.condition!="Crew" || missionCrewReady(rule,world,activeCrew));
    };
    if(trial.row) {
        // A list of team members is not authority to sell, produce or empower
        // them. Sample actual ownership separately from a legal native order.
        for(const auto& model:trial.focus) {
            if(trial.excluded.count(model)) continue;
            auto* type=TechnoTypeClass::Find(model.c_str());
            if(!type || model!=type->ID) continue;
            candidate(type,trial.production.count(model)!=0 || trial.combatOrders.count(model)!=0);
        }
        for(const auto& model:trial.production) {
            if(trial.focus.count(model) || trial.excluded.count(model)) continue;
            auto* type=TechnoTypeClass::Find(model.c_str());
            if(type && model==type->ID) candidate(type);
        }
        if(six) {
            for(const auto& id:world.owned) if(!trial.focus.count(id) && !trial.production.count(id))
                missionWeapons(world,TechnoTypeClass::Find(id.c_str()));
        }
        if(map=="EREALITY.MAP") {
            for(const auto& id:world.deployed) {
                if(!six) missionWeapons(world,TechnoTypeClass::Find(id.c_str()));
                if(world.vsInfantry.count(id)) world.safeShooter=true;
            }
        }
        missionStory(world,scenario,inTowerArea);
        // E23 can start on its playable protagonist alone. Keep the ordinary
        // card pool separate from the personal reserve recipient list.
        const bool ordinary=map!="EREALITY.MAP" || world.safeInfantry || world.safeShooter ||
            (six && !tactical.empty());
        if(facts.campaignPlayable && ordinary && trial.arrived(world)) facts.campaignReady=1;
        for(const auto& rule:mission->policy.cards)
            if(eligible(rule)) facts.campaignEligible.insert(rule.id);
        if(six) missionSixFacts(facts,world,tactical);
        if(gLogEnabled) {
            std::string line=std::string(trial.row->map)+" ready="+std::to_string(facts.campaignReady);
            for(const auto& rule:mission->policy.cards)
                line+=" "+rule.id+"="+(facts.campaignEligible.count(rule.id)?"available":rule.condition);
            if(line!=mission->lastSample) {
                mission->lastSample=line;
                log("campaign trial frame="+std::to_string(Unsorted::CurrentFrame)+" "+line);
            }
        }
        return facts;
    }
    for(auto id:{"E1","GGI","ADOG","ENGINEER","AMEDIC"}) candidate(InfantryTypeClass::Find(id));
    for(auto id:{"AHMV","ETNK","FV","CMIN"}) candidate(UnitTypeClass::Find(id));
    for(auto id:{"ETNK2","ABRM","AERO","AERO2"}) candidate(UnitTypeClass::Find(id),false);
    for(auto id:{"GAPILE","GAWEAP","GAAIRC","GAPILL","NASAM","GAWALL","GAGUN","GAGATE_C","GAGATE_D",
                 "GAPOWR","GAREFN","GADEPO"})
        candidate(BuildingTypeClass::Find(id));
    const auto level=[](const char* id,int n) {
        auto* b=BuildingTypeClass::Find(id);
        return b && b->TechLevel==n;
    };
    // A01 actions 01000138 (47), 01000229 (106 x4), 01000236 (53).
    if(facts.campaignPlayable) facts.campaignReady|=1;
    if(level("GADEPO",3) && level("GAREFN",2) && level("GAPILE",1) && level("GAPOWR",1)
       && !world.orders.empty()) facts.campaignReady|=2;
    const bool rescued=world.owned.count("ABRM") || world.owned.count("AERO") || world.owned.count("AERO2");
    const bool counter=missionTrigger("01000243") || missionTrigger("01000644");
    if(rescued || counter) facts.campaignReady|=4;
    for(const auto& rule:mission->policy.cards)
        if(eligible(rule)) facts.campaignEligible.insert(rule.id);
    if(six) missionSixFacts(facts,world,tactical);
    if(gLogEnabled) {
        std::string line="locked="+std::to_string(locked)+" ready="+std::to_string(facts.campaignReady)+
            " mining="+std::to_string(world.mining)+" rescue="+std::to_string(rescued)+" counter="+std::to_string(counter)+" levels=";
        for(auto id:{"GAPOWR","GAPILE","GAREFN","GADEPO"}) {
            auto* type=BuildingTypeClass::Find(id);
            line+=std::to_string(type?type->TechLevel:-1)+",";
        }
        line+=" owned=";
        for(const auto& id:world.owned) line+=id+",";
        line+=" orders=";
        for(const auto& id:world.orders) line+=id+",";
        if(line!=mission->lastSample) {
            mission->lastSample=line;
            log("campaign frame="+std::to_string(Unsorted::CurrentFrame)+" "+line);
            for(const auto& rule:mission->policy.cards)
                if(!facts.campaignEligible.count(rule.id)) log("campaign filtered "+rule.id+" missing="+rule.condition);
        }
    }
    return facts;
}
