// Single-player scenarios share CardSession and the panel, never the regular
// world bootstrap (clones, shared type mutations, AI, income and global powers).
using MissionPolicy = hex::campaign::Policy;
static bool missionControlled(TechnoClass* unit) {
    return unit && unit->Owner && seatOf(unit->Owner)==0 &&
           unit->Owner==HouseClass::CurrentPlayer && unit->Owner->IsHumanPlayer && !unit->Owner->IsObserver() &&
           !unit->MindControlledBy &&
           !unit->MindControlledByAUnit && !unit->MindControlledByHouse;
}
static bool missionOwned(TechnoClass*);
static bool missionCardApplies(const std::string&,TechnoClass*);
static bool missionOrderAllowed(TechnoTypeClass*);
static bool missionOrderApplies(const std::string&,TechnoTypeClass*);
static bool missionExcluded(TechnoClass*);
static bool missionPaidBuilding(BuildingClass*);
#include "MissionHealth.inc"
#include "MissionProduction.inc"
#include "MissionMining.inc"
#include "MissionAllies.inc"
#include "MissionEpsilon.inc"
#include "MissionForces.inc"

struct MissionState {
    MissionPolicy policy;
    hex::campaign::Trial trial;
    MissionHealth health;
    MissionMining mining;
    MissionProduction production;
    MissionAllies allies;
    MissionEpsilon epsilon;
    MissionForces forces;
    unsigned observations=0;
    bool sawLock=false, suspended=false;
    std::string lastSample;
};
static std::unique_ptr<MissionState> mission;
static bool missionPowerAmount(const SuperWeaponTypeClass* type,HouseClass* owner,int& amount) {
    if(!mission) return false;
    amount=mission->forces.powerAmount(type,owner,amount);
    return true;
}
static bool missionPaidBuilding(BuildingClass* b) {
    return mission && mission->production.paidBuilding(b);
}
static bool missionExcluded(TechnoClass* unit) {
    if(!unit || !unit->GetTechnoType()) return true;
    const auto id=unit->GetTechnoType()->ID;
    if(mission && mission->trial.row) return mission->trial.excluded.count(id)!=0;
    return hex::campaign::contains("CAWA2A CAWA2B CAWA2C CAWA2D",id);
}
static bool missionModel(TechnoClass* object) {
    if(!missionControlled(object) || missionExcluded(object)) return false;
    const auto id=object->GetTechnoType()->ID;
    if(!mission || !mission->trial.row) return MissionPolicy::unit(id);
    if(std::string_view(mission->trial.row->map)=="EREALITY.MAP") {
        const auto kind=object->WhatAmI();
        auto* type=object->GetTechnoType();
        if(kind!=AbstractType::Infantry && kind!=AbstractType::Unit) return false;
        return hex::campaign::Story::ordinary(id,type->Selectable,type->IsSelectableCombatant,
            type->Insignificant,type->DeathWeapon ? type->DeathWeapon->ID : "");
    }
    return mission->trial.object(id);
}
static bool missionOwned(TechnoClass* unit) {
    return missionModel(unit) && (!unit->Transporter || missionModel(unit->Transporter));
}
static bool missionCardApplies(const std::string& id,TechnoClass* unit) {
    if(!missionOwned(unit)) return false;
    const auto model=unit->GetTechnoType()->ID;
    if(mission && mission->trial.row) {
        if(id=="HX_E_GENE_01" && std::string_view(model)=="SAVG" && unit->InitialOwner!=unit->Owner)
            return false;
        if(std::string_view(mission->trial.row->map)=="EREALITY.MAP")
            return id=="HX_U_UNI_01" || (id=="HX_U_UNI_06" && unit->WhatAmI()==AbstractType::Infantry);
        return mission->trial.affects(id,model);
    }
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
        hex::campaign::contains("GAPOWR GAAIRC GAPILE GAWEAP GAPILL NASAM GAWALL GAGUN GAGATE_C GAGATE_D",id);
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
    gCombatMods=!grants.empty();
    gPicked[0]=hex::ui::picked(session.view(0),*gCatalog,gTactics[0]);
    mission->production.refreshPower();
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
        if(!hex::campaign::allowsMap(settings,key)) return false;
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
    // Support prices are read by the existing Ares adapters, never written
    // to shared type data. Check this dependency only on affected missions.
    const auto power=[](const auto& rule){return rule.id=="HX_F_V1R_15" || rule.id=="HX_S_MAINT_01";};
    if(std::any_of(state->policy.cards.begin(),state->policy.cards.end(),power) &&
       (!prepareAres() || !installFoehnNative())) {
        // A save created without this optional component must be readable
        // under the same conditions. The C1 policy digest checks the filtered set.
        logError("campaign Ares support price interface unavailable");
        std::erase_if(state->policy.cards,power);
        for(auto& round:state->policy.rounds)
            std::erase_if(round,[](const auto& id){return id=="HX_F_V1R_15" || id=="HX_S_MAINT_01";});
    }
    if(state->policy.cards.empty()) return false;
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
        const bool hasTrigger=row && std::string_view(row->entryGroups).find("__TRIGGER_")!=std::string_view::npos;
        if(!hex::campaign::Story::valid(key,saved.observations,hasTrigger)) return false;
        mission->observations=saved.observations;
        if(frame < -1 || frame>INT_MAX-1 || current<0 || !mission->health.load(saved.health) ||
           !mission->mining.load(saved.mining) || !mission->production.load(saved.production) ||
           !mission->allies.load(saved.allies) || !mission->epsilon.load(saved.epsilon) ||
           !mission->forces.load(saved.forces)) return false;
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

#include "MissionWorld.inc"

static void missionTick(hex::Frame frame) {
    const bool controlled=HouseClass::CurrentPlayer==gHouses[0] && gHouses[0]->IsHumanPlayer &&
                          !gHouses[0]->IsObserver();
    if(!controlled && !mission->suspended) {
        // Some mission actions change the controller without changing the
        // Owner of every unit. Object-gain callbacks alone cannot catch that.
        mission->suspended=true;
        for(auto* unit:TechnoClass::Array) if(unit) revokeMissionHealth(unit);
        mission->forces.suspend();
        mission->production.suspend();
        gHouses[0]->RecheckPower=true;
        gDrainBP[0]=gSuperDrain[0]=10000;
        alliedSeats[0]={}; gAlliedCardHash[0].ready=false;
        gAmmo[0]={}; gCombatMods=false;
        log("campaign controller suspended");
    }
    if(controlled) {
        if(mission->suspended) {
            mission->suspended=false;
            mission->production.resume();
            missionGrants();
            log("campaign controller resumed");
        }
        mission->allies.beforeOrders(mission->production);
        mission->production.observe();
    }
    gFrameFacts[0]=controlled?missionFacts():hex::Facts{};
    if(!controlled) gFrameFacts[0].active=false;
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
    if(!controlled) {
        gView={}; gPanel.close();
        return;
    }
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
    mission->allies.tick(frame);
    mission->epsilon.tick(frame);
    mission->forces.tick(frame);
    if(!facts.campaignPlayable) {
        gPanel.close();
        gView={}; // A pending save restored during input lock opens on the first playable frame.
        return;
    }
    gView=hex::ui::present(session,*gCatalog,0,facts.balance,&facts,&gFrameFacts);
    for(auto& face:gView.cards) if(!mission->trial.row && face.id=="HX_A_BLD_01")
        face.summary="盟军发电厂、兵营、战车工厂、空指部价格 −10%、工时 −22%。新建发电厂获得等效涡轮供电，不占升级位，已有升级不叠加。";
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
