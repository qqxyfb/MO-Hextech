// Single-player scenarios share CardSession and the panel, never the regular
// world bootstrap (clones, shared type mutations, AI, income and global powers).
using MissionPolicy = hex::campaign::Policy;
static bool missionControlled(TechnoClass*);
static bool missionTacticalTarget(TechnoClass*);
static bool missionCrew(TechnoClass*,TechnoClass*);
static bool missionOwned(TechnoClass*);
static bool missionCardApplies(const std::string&,TechnoClass*);
static bool missionOrderAllowed(TechnoTypeClass*);
static bool missionOrderApplies(const std::string&,TechnoTypeClass*);
static bool missionExcluded(TechnoClass*);
static bool missionPaidBuilding(BuildingClass*);
#include "MissionHealth.inc"
#include "MissionTactics.inc"
#include "MissionUniversal.inc"
#include "MissionProduction.inc"
#include "MissionMining.inc"
#include "MissionAllies.inc"
#include "MissionEpsilon.inc"
#include "MissionForces.inc"

struct MissionState {
    MissionPolicy policy;
    hex::campaign::Trial trial;
    MissionHealth health;
    MissionUniversal universal;
    MissionTactics tactics;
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
    if(!mission->suspended) amount=mission->forces.powerAmount(type,owner,amount);
    return true;
}
static bool missionPaidBuilding(BuildingClass* b) {
    return mission && mission->production.paidBuilding(b);
}
#include "MissionAccess.inc"
#include "MissionEntry.inc"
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
// Describe conditional benefits on both the current hand and the collection.
// A combat or health grant never issues a factory order or unlocks a power.
static void missionDescribe(hex::ui::Face& face) {
    const auto& id=face.id;
    if(!gCatalog->all().count(id)) return; // B01-C ... B04-P use the built-in tactic faces.
    if(mission->trial.row && id=="HX_U_STR_24")
        face.summary="本关己方可被碾压的常规作战步兵与载具免疫碾压，英雄、后勤和剧情目标除外。";
    else if(!mission->trial.row && id=="HX_A_BLD_01")
        face.summary="盟军发电厂、兵营、战车工厂、空指部价格 −10%、工时 −22%。新建发电厂获得等效涡轮供电，不占升级位，已有升级不叠加。";
    else if(!mission->trial.row && id=="HX_US_ARM_01")
        face.summary="艾布拉姆斯主炮装填时间 −10%。本关仅有增援，价格与工时优惠暂不生效。";
    else if(id=="HX_A_INF_11")
        face.summary="获准的盟军英雄血量 +20%、受伤 −10%。付费新训时价格与工时 −25%，阵亡返还实付价的 50%。剧情赠送不退款。";
    else if(id=="HX_S_MAINT_01")
        face.summary="维修无人机血量 +25%。取得维修无人机或双子维修机支援后，支援价格 −20%、冷却 −15%。";
    else if(id=="HX_F_V1R_15")
        face.summary="女猎手击杀敌方作战单位获得最大血量 50% 的护盾，上限 100%。同步后仍生效。已获得的吞并支援免费。";
    else if(id=="HX_F_V1C_28")
        face.summary="铁骑兵和长枪战士血量 +10%，新购价格 −20%。成功同步为皇家骑兵或轨道炮战士后伤害 +5%。";
    else if(id=="HX_US_ARM_03")
        face.summary="雅典娜炮攻击间隔 −50%。若已获得墨丘利激光打击，施放后 20 秒内雅典娜炮伤害 +15%。";
    else if(mission->trial.row) {
        const auto& card=gCatalog->at(id);
        if(card.priceBP!=10000 || card.buildTimeBP!=10000)
            face.summary+=" 生产优惠仅适用于本关允许的新订单。";
    }
}
static void missionGrants() {
    const auto& session=gDriver->current();
    const auto& grants=session.view(0).grants;
    auto& seat=alliedSeats[0];
    seat.cards.clear();
    for(const auto& grant:grants) seat.cards.insert(grant.card);
    gameCards.batchActive=seat.has("HX_U_STR_08");
    seat.hasMountRules=hasMountRules(seat.cards);
    rebuildAlliedCardHash(0,seat.cards);
    gAmmo[0]=session.query(0,hex::Category::Other);
    const auto& reserves=session.view(0).campaignTactics;
    gCombatMods=!grants.empty() || !reserves.empty();
    gTactics[0].clear();
    for(const auto& pick:reserves)
        gTactics[0].push_back({hex::ui::tacticFace(pick.card,hex::tacticRarity(pick.card)),pick.start});
    gPicked[0]=hex::ui::picked(session.view(0),*gCatalog,gTactics[0]);
    for(auto& item:gPicked[0]) missionDescribe(item.face);
    mission->production.refreshPower();
    mission->universal.refresh();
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
    std::ifstream settings("HEXCore.ini",std::ios::binary);
    auto state=std::make_unique<MissionState>();
    hex::Match match;
    if(!missionPlan(scenario,player,load,missionRequest,settings,unsigned(Game::Seed),
                    missionFileMatches,*state,match)) return false;
    const auto side=match.sides.front();
    auto config=loadConfig();
    if(!config.ok || !config.enabled) return false;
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
    match.campaignRounds=hex::campaign::sixRounds(state->trial,state->policy);
    for(const auto& round:match.campaignRounds) for(const auto& id:round) {
        if(!config.catalog->all().count(id) || !hex::runtime::available(config.catalog->at(id).effect,false,side) ||
           config.catalog->at(id).rarity!=hex::campaign::tierOf(id)) return false;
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
        if(!missionHistory(mission->trial,saved,gDriver->current())) return false;
        mission->observations=saved.observations;
        if(!CampaignStorage::alignFrame(current,saved.engineFrame,frame,gFrames.zero) ||
           !mission->health.load(saved.health) ||
           !mission->mining.load(saved.mining) || !mission->production.load(saved.production) ||
           !mission->allies.load(saved.allies) || !mission->epsilon.load(saved.epsilon) ||
           !mission->forces.load(saved.forces) || !mission->tactics.load(saved.tactics) ||
           !mission->universal.load(saved.universal)) return false;
        gFrames.started=true;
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
    log("campaign active id="+match.campaignId+" seats=1 ai=0 rounds="+
        std::to_string(match.campaignRounds.size())+" roots="+std::to_string(mission->policy.cards.size()));
    return true;
}

#include "MissionWorld.inc"

static void missionTick(hex::Frame frame) {
    const bool controlled=missionController(gHouses[0]);
    if(!controlled && !mission->suspended) {
        // Some mission actions change the controller without changing the
        // Owner of every unit. Object-gain callbacks alone cannot catch that.
        mission->suspended=true;
        for(auto* unit:TechnoClass::Array) if(unit) revokeMissionHealth(unit);
        mission->universal.suspend();
        mission->forces.suspend();
        mission->production.suspend();
        gHouses[0]->RecheckPower=true;
        gDrainBP[0]=gSuperDrain[0]=10000;
        alliedSeats[0]={}; gAlliedCardHash[0].ready=false;
        gAmmo[0]={}; gCombatMods=false; gameCards.batchActive=false;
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
    const auto reserves=before.campaignTactics.size();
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
    if(player.grants.size()!=grants || player.campaignTactics.size()!=reserves) {
        missionGrants();
        const auto& pick=player.grants.size()!=grants ? player.grants.back() : player.campaignTactics.back();
        log("campaign picked "+pick.card+" round="+std::to_string(round));
    }
    if(!player.grants.empty()) {
        mission->health.apply();
        if(!facts.campaignEnded) applyBuildTime();
    }
    mission->universal.tick(frame);
    mission->tactics.tick(frame);
    mission->allies.tick(frame);
    mission->epsilon.tick(frame);
    mission->forces.tick(frame);
    if(!facts.campaignPlayable) {
        gPanel.close();
        gView={}; // A pending save restored during input lock opens on the first playable frame.
        return;
    }
    gView=hex::ui::present(session,*gCatalog,0,facts.balance,&facts,&gFrameFacts);
    for(auto& face:gView.cards) missionDescribe(face);
    gPanel.refresh(gView);
    if(!gView.version && token) gPanel.close();
    if(facts.campaignPlayable && gView.version && token!=gView.token) {
        gPanel.show(gView);
        playArrival(!grants && !reserves);
    }
    if(gLogEnabled && (round!=gView.round || previous!=gView.version || token!=gView.token)) {
        std::string msg="campaign round="+std::to_string(round)+" next="+std::to_string(gView.round)+
            " offer="+std::to_string(gView.version)+" free="+std::to_string(gView.rerolls);
        for(const auto& face:gView.cards) msg+=" "+face.id;
        if(!previous && !gView.version && round!=gView.round) msg+=" ended";
        log(msg);
    }
}
