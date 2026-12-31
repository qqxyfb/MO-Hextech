// Single-player scenarios share CardSession and the panel, never the regular
// world bootstrap (clones, shared type mutations, AI, income and global powers).
using MissionPolicy = hex::campaign::Policy;
static bool missionControlled(TechnoClass* unit) {
    return unit && unit->Owner && seatOf(unit->Owner)==0 &&
           unit->Owner==HouseClass::CurrentPlayer && unit->Owner->IsHumanPlayer && !unit->MindControlledBy &&
           !unit->MindControlledByAUnit && !unit->MindControlledByHouse;
}
static bool missionOwned(TechnoClass*);
static bool missionCardApplies(const std::string&,TechnoClass*);
static bool missionOrderAllowed(TechnoTypeClass*);
static bool missionOrderApplies(const std::string&,TechnoTypeClass*);
#include "MissionHealth.inc"
#include "MissionMining.inc"
#include "MissionProduction.inc"

struct MissionState {
    MissionPolicy policy;
    hex::campaign::Trial trial;
    MissionHealth health;
    MissionMining mining;
    MissionProduction production;
    bool sawLock=false;
    std::string lastSample;
};
static std::unique_ptr<MissionState> mission;
static bool missionExcluded(TechnoClass* unit) {
    if(!unit || !unit->GetTechnoType()) return true;
    const auto id=unit->GetTechnoType()->ID;
    if(mission && mission->trial.row) return mission->trial.excluded.count(id)!=0;
    return hex::campaign::contains("CAWA2A CAWA2B CAWA2C CAWA2D",id);
}
static bool missionModel(TechnoClass* object) {
    if(!missionControlled(object) || missionExcluded(object)) return false;
    const auto id=object->GetTechnoType()->ID;
    return mission && mission->trial.row ? mission->trial.object(id) : MissionPolicy::unit(id);
}
static bool missionOwned(TechnoClass* unit) {
    return missionModel(unit) && (!unit->Transporter || missionModel(unit->Transporter));
}
static bool missionCardApplies(const std::string& id,TechnoClass* unit) {
    if(!missionOwned(unit)) return false;
    const auto model=unit->GetTechnoType()->ID;
    if(mission && mission->trial.row) return mission->trial.affects(id,model);
    if(id=="HX_A_IFV_01" || id=="HX_A_IFV_02") return std::string_view(model)=="FV";
    return true;
}
static bool missionCrew(TechnoClass* vehicle,TechnoClass* rider) {
    if(!missionCardApplies("HX_A_IFV_02",vehicle) || !missionOwned(rider) || rider->Transporter!=vehicle)
        return false;
    const auto model=rider->GetTechnoType()->ID;
    if(!mission->trial.row) return hex::campaign::contains("E1 GGI",model);
    for(const auto& card:mission->trial.row->cards)
        if(std::string_view(card.id)=="HX_A_IFV_02") return hex::campaign::contains(card.partners,model);
    return false;
}
static bool missionOrderApplies(const std::string& id, TechnoTypeClass* type) {
    return mission && type && (!mission->trial.row || mission->trial.affects(id,type->ID));
}
static bool missionOrderAllowed(TechnoTypeClass* type) {
    if(!type || !mission || gHouses.empty() || gHouses.front()!=HouseClass::CurrentPlayer ||
       !gHouses.front()->IsHumanPlayer) return false;
    const auto id=type->ID;
    if(!mission->trial.row) return hex::campaign::productionLine(id)>=0 ||
        hex::campaign::contains("GAPILE GAWEAP GAPILL NASAM GAWALL GAGUN GAGATE_C GAGATE_D",id);
    return mission->trial.object(id);
}
#include "MissionCombat.inc"
static int missionQuoteBP(int seat,TechnoTypeClass* type) {
    if(!mission) return 0;
    return seat==0 && missionOrderAllowed(type) ? mission->production.preview(type).buildTimeBP : 10000;
}
static int missionBuildBP(FactoryClass* f,int bp) {
    if(!mission) return bp;
    if(!f || !f->Object || !missionOrderAllowed(f->Object->GetTechnoType())) return 10000;
    return mission->production.buildBP(f,bp);
}
static std::optional<hex::campaign::Snapshot> missionLoad;
static std::string missionRequest;
static void clearMission() {
    if (mission) {
        mission.reset();
        alliedSeats={};
        for(auto& entry:gAlliedCardHash) entry.ready=false;
        passengerShotUntil.clear();
    }
    missionLoad.reset();
    missionRequest.clear();
}
[[noreturn]] static void missionFailure(const std::string& reason) {
    logError("campaign rejected: "+reason);
    // At this point the native world may already contain enhanced health.
    // Follow SF_LoadStorage's failure path. Continuing without cards is unsafe.
    MessageBoxW(nullptr,L"战役强化数据与任务、卡池或原生对象不匹配，无法继续。请使用保存时的版本。详情见 HEXCore.log。",
                L"HEXCore 战役",MB_OK|MB_ICONERROR);
    ExitProcess(EXIT_FAILURE);
}
static bool missionFileMatches(const char* name,int length,unsigned checksum) {
    CCFileClass file(name);
    if(!file.Open(FileAccessMode::Read) || file.GetFileSize()!=length) return false;
    std::string map(length,'\0');
    return file.ReadBytes(map.data(),length)==length &&
        hex::campaign::crc32(map)==checksum;
}
static void missionGrants() {
    const auto& session=gDriver->current();
    const auto& grants=session.view(0).grants;
    auto& seat=alliedSeats[0];
    seat.cards.clear();
    for(const auto& grant:grants) seat.cards.insert(grant.card);
    seat.hasMountRules=hasMountRules(seat.cards);
    rebuildAlliedCardHash(0,seat.cards);
    gAmmo[0]=session.query(0,hex::Category::Other);
    gCombatMods=ammoActive() || seat.has("HX_A_IFV_02") || (mission->trial.row && !grants.empty());
    gPicked[0]=hex::ui::picked(session.view(0),*gCatalog,gTactics[0]);
}
static bool startMission(bool load) {
    auto* scenario=ScenarioClass::Instance;
    auto* player=HouseClass::CurrentPlayer;
    if(!scenario || !player || !player->Type) return false;
    char flag[2]{};
    gLogEnabled=GetEnvironmentVariableA("HEX_LOG",flag,sizeof(flag))==1 && flag[0]=='1';
    traceEnabled=GetEnvironmentVariableA("HEX_TRACE",flag,sizeof(flag))==1 && flag[0]=='1';
    const auto file=std::string(scenario->FileName,strnlen(scenario->FileName,sizeof(scenario->FileName)));
    const auto house=std::string(player->PlainName,strnlen(player->PlainName,sizeof(player->PlainName)));
    log("campaign request="+missionRequest+" scenario="+file+" diff="+std::to_string(scenario->Difficulty1)+
        " player="+house+" country="+player->Type->ID+" human="+std::to_string(player->IsHumanPlayer)+
        " index="+std::to_string(player->ArrayIndex)+" side="+std::to_string(player->Type->SideIndex));
    const auto key=hex::campaign::normalized(file);
    const auto* row=hex::campaign::lookup(key);
    if(!row && key!=MissionPolicy::map) return false;
    if(row) {
        std::ifstream settings("HEXCore.ini",std::ios::binary);
        if(hex::campaign::trialMap(settings)!=key) return false;
    }
    const auto index=row?row->houseIndex:0;
    const auto side=row?row->side:0;
    const auto country=row?row->country:"UnitedStates";
    const auto crc=row?row->crc:MissionPolicy::checksum;
    if(index<0 || player->ArrayIndex!=index || index>=HouseClass::Array.Count ||
       HouseClass::Array.GetItem(index)!=player ||
       (!load && hex::campaign::normalized(missionRequest)!=key) ||
       scenario->Difficulty1>2 || !player->IsHumanPlayer || player->IsObserver() ||
       side<0 || side>3 || player->Type->SideIndex!=side || std::string_view(player->Type->ID)!=country ||
       house!=(row?row->house:MissionPolicy::house) ||
       !missionFileMatches(key.c_str(),row?row->bytes:MissionPolicy::bytes,crc) ||
       !missionFileMatches("rulesmo.ini",2290353,0x70B6AECFu)) return false;
    for(auto* other:HouseClass::Array)
        if(other && other!=player && other->IsHumanPlayer) return false;
    auto config=loadConfig();
    if(!config.ok || !config.enabled) return false;
    auto state=std::make_unique<MissionState>();
    if(row) {
        if(!state->trial.prepare(*row,scenario->Difficulty1,state->policy)) return false;
    } else {
        std::ifstream in("HEXCore.ini",std::ios::binary);
        if(!MissionPolicy::parse(in,state->policy)) return false;
    }
    hex::Match match;
    match.campaign=true;
    match.campaignFixed=row!=nullptr;
    match.seed=Game::Seed ? unsigned(Game::Seed) : crc;
    constexpr const char* factions[]={"Allied","Soviet","Epsilon","Foehn"};
    match.sides={side}; match.factions={factions[side]};
    match.subfactions={hex::campaign::subfaction(country)};
    match.campaignId=key+"/"+std::to_string(crc)+"/70B6AECF/"+std::to_string(index)+
        "/"+std::to_string(scenario->Difficulty1)+"/"+std::to_string(state->policy.fingerprint);
    match.campaignRounds=state->policy.rounds;
    for(const auto& rule:state->policy.cards) {
        if(!config.catalog->all().count(rule.id) ||
           !hex::runtime::available(config.catalog->at(rule.id).effect,false,side)) return false;
    }
    hex::CardSession session(*config.catalog,match);
    if(!session.enabled() || (load && !session.restore(missionLoad->core))) return false;
    gCatalog=config.catalog;
    gHouses={player}; gLocal=0; gOnline=false;
    gDriver=std::make_unique<hex::FrameDriver>(std::move(session));
    gFrameFacts.resize(1);
    alliedSeats={};
    for(auto& entry:gAlliedCardHash) entry.ready=false;
    // The object validators must see the exact map authorization while the
    // gameplay hooks remain inactive until every section has been verified.
    mission=std::move(state);
    if(load) {
        const auto& saved=*missionLoad;
        const int current=Unsorted::CurrentFrame;
        auto frame=gDriver->current().frame();
        if(frame < -1 || frame>INT_MAX-1 || current<0 || !mission->health.load(saved.health) ||
           !mission->mining.load(saved.mining) || !mission->production.load(saved.production)) return false;
        gFrames.started=true;
        gFrames.zero=frame<0 ? current : current-int(frame)-(current==saved.engineFrame?0:1);
        gFrames.last=current;
        mission->sawLock=saved.sawLock;
        log("campaign restored engine="+std::to_string(current)+" saved="+std::to_string(saved.engineFrame)+
            " core="+std::to_string(frame));
        missionLoad.reset();
    }
    gDrainBP.fill(10000);
    gSuperDrain.fill(10000);
    gState=State::Active;
    missionGrants();
    const auto display=hxdisplay::displayModule();
    gMoee=display!=nullptr;
    gDisplayV1=display && GetProcAddress(display,"MOEE_HexDisplayV1");
    log("campaign active id="+match.campaignId+" seats=1 ai=0 cards="+std::to_string(mission->policy.cards.size()));
    return true;
}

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
    return operational(plant) && plant->Owner==player && !plant->BeingWarpedOut &&
        !plant->Deactivated && !plant->IsUnderEMP() &&
        !plant->MindControlledBy && !plant->MindControlledByAUnit;
}
static void missionWeapons(hex::campaign::World& world,TechnoTypeClass* type) {
    if(!type || !world.has(type->ID) || type->WhatAmI()==AbstractType::BuildingType) return;
    auto* inf=InfantryTypeClass::Find("E2");
    auto* armor=UnitTypeClass::Find("HTNK");
    for(int slot=0;slot<2;++slot) {
        auto* gun=type->GetWeapon(size_t(slot),false).WeaponType;
        if(!gun || gun->Damage<=0 || !gun->Warhead || !gun->Projectile || !gun->Projectile->AG) continue;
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
static hex::Facts missionFacts() {
    auto* player=gHouses.front();
    auto* scenario=ScenarioClass::Instance;
    hex::Facts facts;
    if(!scenario || player!=HouseClass::CurrentPlayer || !player->IsHumanPlayer ||
       player->IsWinner || player->IsLoser || player->Defeated ||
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
    if(!gDriver->current().campaignRound()) {
        if(alliedSeats[0].has("HX_U_ECO_01") || alliedSeats[0].has("HX_A_ECO_01"))
            mission->mining.tick(facts);
        return facts;
    }
    hex::campaign::World world;
    for(auto* unit:TechnoClass::Array) {
        if(!unit || unit->Owner!=player || !unit->IsAlive || unit->Health<=0 || !missionOwned(unit)) continue;
        if(trial.row && usable(unit) && !unit->Transporter &&
           (unit->WhatAmI()!=AbstractType::Building || operational(static_cast<BuildingClass*>(unit))))
            world.deployed.insert(unit->GetTechnoType()->ID);
        if(usable(unit) || (unit->Transporter && usable(unit->Transporter)))
            world.owned.insert(unit->GetTechnoType()->ID);
    }
    world.mining=mission->mining.tick(facts);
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
        for(const auto& group:trial.groups) for(const auto& gate:group)
            if(gate.rfind("__TRIGGER_",0)==0 && missionTrigger(gate.c_str()+10))
                world.triggered.insert(gate.substr(10));
        if(facts.campaignPlayable && trial.arrived(world)) facts.campaignReady=1;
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
    for(auto id:{"GAPILE","GAWEAP","GAPILL","NASAM","GAWALL","GAGUN","GAGATE_C","GAGATE_D",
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

static void missionTick(hex::Frame frame) {
    mission->production.observe();
    gFrameFacts[0]=missionFacts();
    const auto& facts=gFrameFacts[0];
    const auto& before=gDriver->current().view(0);
    const auto previous=before.offer.version;
    const auto grants=before.grants.size();
    const auto token=gView.token;
    const auto round=gDriver->current().campaignRound();
    std::vector<hex::Intent> input;
    if(gPanel.pending && facts.campaignPlayable) input.push_back(*gPanel.pending);
    gPanel.pending.reset();
    EngineWorldPort port;
    if(gDriver->advance(frame,port,std::move(input))!=hex::Advance::Applied)
        missionFailure("frame commit");
    gDeaths.clear();
    const auto& session=gDriver->current();
    const auto& player=session.view(0);
    if(player.grants.size()!=grants) {
        missionGrants();
        log("campaign picked "+player.grants.back().card+" round="+std::to_string(round));
    }
    if(!player.grants.empty()) {
        mission->health.apply();
        if(!facts.campaignEnded) applyBuildTime();
    }
    if(!facts.campaignPlayable) {
        gPanel.close();
        gView={}; // A pending save restored during input lock opens on the first playable frame.
        return;
    }
    gView=hex::ui::present(session,*gCatalog,0,facts.balance,&facts,&gFrameFacts);
    for(auto& face:gView.cards) if(!mission->trial.row && face.id=="HX_US_ARM_01")
        face.summary="艾布拉姆斯主炮装填时间 −10%。本关仅有增援，价格与工时优惠暂不生效。";
    gPanel.refresh(gView);
    if(!gView.version && token) gPanel.close();
    if(facts.campaignPlayable && gView.version && token!=gView.token) {
        gPanel.show(gView);
        playArrival(!grants);
    }
    if(gLogEnabled && (round!=gView.round || previous!=gView.version || token!=gView.token)) {
        std::string msg="campaign round="+std::to_string(round)+" next="+std::to_string(gView.round)+
            " offer="+std::to_string(gView.version)+" free="+std::to_string(gView.rerolls);
        for(const auto& face:gView.cards) msg+=" "+face.id;
        if(!previous && !gView.version && round!=gView.round) msg+=" skipped=empty-or-ended";
        log(msg);
    }
}
