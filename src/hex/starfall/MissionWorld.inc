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
static hex::Facts missionFacts() {
    auto* player=gHouses.front();
    auto* scenario=ScenarioClass::Instance;
    hex::Facts facts;
    if(!scenario || player!=HouseClass::CurrentPlayer || !player->IsHumanPlayer) {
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
    const std::string_view map=trial.row?trial.row->map:hex::campaign::Policy::map;
    bool inTowerArea=false;
    for(auto* unit:TechnoClass::Array) {
        if(!unit || unit->Owner!=player || !unit->IsAlive || unit->Health<=0 || !missionOwned(unit)) continue;
        if(trial.row && usable(unit) && !unit->Transporter &&
           (unit->WhatAmI()!=AbstractType::Building || operational(static_cast<BuildingClass*>(unit)))) {
            world.deployed.insert(unit->GetTechnoType()->ID);
            if(map=="AHYST.MAP") {
                const auto coords=unit->GetMapCoords();
                inTowerArea |= hex::campaign::Story::inTowerArea(coords.X,coords.Y);
            }
            if(map=="EREALITY.MAP") world.safeInfantry|=unit->WhatAmI()==AbstractType::Infantry;
        }
        if(usable(unit) || (unit->Transporter && usable(unit->Transporter)))
            world.owned.insert(unit->GetTechnoType()->ID);
    }
    world.mining=mission->mining.tick(facts);
    if(!trial.row) world.consumers=mission->production.hasConsumers();
    auto candidate=[&](TechnoTypeClass* type,bool producible=true) {
        if(!type) return;
        if(producible && missionOrder(type,player)) world.orders.insert(type->ID);
        missionWeapons(world,type);
    };
    if(trial.row) {
        // A list of team members is not authority to sell, produce or empower
        // them. Sample actual ownership separately from a legal native order.
        for(const auto& model:trial.focus) {
            if(trial.excluded.count(model)) continue;
            auto* type=TechnoTypeClass::Find(model.c_str());
            if(!type || model!=type->ID) continue;
            candidate(type,trial.production.count(model)!=0);
        }
        for(const auto& model:trial.production) {
            if(trial.focus.count(model) || trial.excluded.count(model)) continue;
            auto* type=TechnoTypeClass::Find(model.c_str());
            if(type && model==type->ID) candidate(type);
        }
        if(map=="EREALITY.MAP") {
            for(const auto& id:world.deployed) {
                missionWeapons(world,TechnoTypeClass::Find(id.c_str()));
                if(world.vsInfantry.count(id)) { world.safeShooter=true; break; }
            }
        }
        missionStory(world,scenario,inTowerArea);
        // In E23 the unlock also precedes player-controlled story stand-ins.
        // Do not consume the only round before a real tactical unit arrives.
        const bool ordinary=map!="EREALITY.MAP" || world.safeInfantry || world.safeShooter;
        if(facts.campaignPlayable && ordinary && trial.arrived(world)) facts.campaignReady=1;
        for(const auto& rule:mission->policy.cards)
            if(rule.applies(world)) facts.campaignEligible.insert(rule.id);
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
        if(rule.applies(world)) facts.campaignEligible.insert(rule.id);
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
