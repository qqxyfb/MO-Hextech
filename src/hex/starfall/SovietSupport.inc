// Only WASTE launched by SpyPlane and NAMISL's strategic rounds are eligible.
// Keep attribution past owner deletion, including NukeMaker's child projectile.
struct SovietRound {
    int seat=-1,steps=1,exposure=10000,duration=1,damage=10000;
    bool carrier=false;
};
static std::map<hex::Key,SovietRound> sovietRounds;
// Native RadSites all have UniqueID == -1. Only look up identity here,
// iterate the engine array for simulation order, erase before memory reuse.
static std::map<const RadSiteClass*,SovietRound> fallout;
static std::set<hex::Key> hammerFragments;
struct SovietDetonation {unsigned frame;SovietRound round;int sniper;bool hammer;};
static std::vector<SovietDetonation> sovietBursts;
static void sovietProjectile(BulletClass* b) {
    if(!b->Type || !b->WH) return;
    const std::string_view type=b->Type->ID;
    if(type!="GiantNukeUp" && type!="GiantNukeDown" && type!="WastelotP") return;
    SovietRound shot;
    if(type=="GiantNukeDown" && !sovietBursts.empty() && sovietBursts.back().round.carrier)
        shot=sovietBursts.back().round;
    else {
        auto* owner=b->Owner;
        if(!owner || !owner->GetTechnoType() || (shot.seat=seatOf(owner->Owner))<0) return;
        const auto& cards=alliedSeats[shot.seat];
        const std::string_view source=owner->GetTechnoType()->ID;
        if(type=="WastelotP") {
            if(source!="WASTE") return;
            const auto it=gUnitMods.find(owner->UniqueID);
            if(it==gUnitMods.end() || !it->second.soviet.raid) return;
            shot.exposure=it->second.soviet.exposure;
        } else {
            if(source!="NAMISL") return;
            if(cards.has("HX_S_NUK_07")) {
                const auto& p=gCatalog->at("HX_S_NUK_07").base;
                shot.steps=std::clamp(p.v1,1,4);
                shot.damage=std::clamp(p.v2,10000,20000);
            }
        }
        if(cards.has("HX_S_NUK_08")) shot.duration=std::clamp(gCatalog->at("HX_S_NUK_08").base.v1,1,4);
    }
    if(shot.seat<0) return;
    shot.carrier=type=="GiantNukeUp";
    sovietRounds[b->UniqueID]=shot;
}
static void sovietBegin(BulletClass* b,unsigned frame) {
    SovietRound shot;
    if(auto it=sovietRounds.find(b->UniqueID);it!=sovietRounds.end()) {
        shot=it->second;
        if(!shot.carrier && shot.damage!=10000 && b->WH && std::string_view(b->WH->ID)=="NUKE")
            b->Health=int(std::int64_t(b->Health)*shot.damage/10000);
    }
    int sniper=-1;
    if(b->WH && std::string_view(b->WH->ID)=="KillDriverFixWH") {
        if(b->Owner && b->Owner->GetTechnoType() && std::string_view(b->Owner->GetTechnoType()->ID)=="MORALES" &&
           alliedFor(b->Owner->Owner).has("HX_LC_MORA_02")) sniper=seatOf(b->Owner->Owner);
    }
    const bool hammer=!hammerFragments.empty() && hammerFragments.count(b->UniqueID);
    if(hammer || sniper>=0 || shot.seat>=0 || !sovietBursts.empty())
        sovietBursts.push_back({frame,shot,sniper,hammer});
}
static bool createFallout(BulletClass* b,const CoordStruct& point) {
    auto it=sovietRounds.find(b->UniqueID);
    if(it==sovietRounds.end() || !b->WeaponType || !b->WH) return false;
    const auto shot=it->second;
    if(shot.carrier || (shot.duration==1 && shot.exposure==10000)) return false;
    auto* ground=MapClass::Instance.TryGetCellAt(point);
    if(!ground || b->WH->CellSpread<1 || b->WeaponType->RadLevel<=0) return false;
    // A cell's single RadSite pointer merges unrelated sources. Keep card
    // sources in the native site array but out of that shared merge slot.
    auto* site=GameCreate<RadSiteClass>();
    if(!site) return false;
    auto pos=ground->MapCoords;
    site->SetBaseCell(&pos);
    site->SetSpread(int(b->WH->CellSpread));
    site->SetRadLevel(b->WeaponType->RadLevel);
    site->RadDuration*=shot.duration;
    site->RadTimeLeft=site->RadDuration;
    fallout.emplace(site,shot);
    site->Activate();
    return true;
}
static void advanceSovietRounds() {
    // Update can detonate the carrier, create a payload or remove a bullet.
    // Snapshot IDs, and never advance a newly created child in the same loop.
    std::vector<std::pair<hex::Key,int>> extra;
    for(const auto& [id,shot]:sovietRounds) if(shot.steps>1) extra.emplace_back(id,shot.steps);
    for(const auto& [id,steps]:extra) for(int i=1;i<steps && sovietRounds.count(id);++i)
        for(auto* b:BulletClass::Array) if(b && b->UniqueID==id) {
            // During NUKEBALL the missile waits for its own PreImpactAnim
            // to finish. Updating the projectile alone stalls at that stage.
            if(b->SpawnNextAnim && b->NextAnim) {
                b->NextAnim->Animation.Step=steps;
            } else if(b->IsAlive && !b->InLimbo) b->Update();
            break;
        }
}
static void falloutTick(hex::Frame now) {
    if(fallout.empty()) return;
    auto* wh=WarheadTypeClass::Find("HXRadBuilding");
    const auto rules=RulesClass::Instance;
    struct Hit {hex::Key id;int seat,amount;};
    std::vector<Hit> hits;
    std::map<std::pair<int,hex::Key>,int> exposed;
    for(auto* site:RadSiteClass::Array) {
        if(!site || site->RadTimeLeft<=0) continue;
        auto it=fallout.find(site);
        if(it==fallout.end()) continue;
        const auto& shot=it->second;
        const bool tick=wh && shot.duration>1 && now%std::max(1,rules->RadApplicationDelay)==0;
        if(!tick && shot.exposure<=10000) continue;
        auto* owner=gHouses[shot.seat];
        for(auto* u:TechnoClass::Array) {
            if(!usable(u) || u->IsInAir()) continue;
            const bool building=u->WhatAmI()==AbstractType::Building;
            if(building?!tick:(shot.exposure<=10000 || !opponents(owner,u->Owner))) continue;
            auto pos=u->GetMapCoords();
            if(!around(site->BaseCell,pos,site->Spread)) continue;
            // 1.001 returns a double in ST(0), despite the YRpp int declaration.
            using LevelAt=double(__thiscall*)(RadSiteClass*,CellStruct*);
            double level=reinterpret_cast<LevelAt>(0x65B8F0)(site,&pos)*site->GetEffectPercentage();
            if(level<1) continue;
            if(building) {
                // 核子冬天 originally killed buildings far faster than units.
                // Value2 is the building damage BP (2500 = one quarter).
                const int bp=std::clamp(gCatalog->at("HX_S_NUK_08").base.v2,1,10000);
                int damage=int(std::int64_t(int(level*rules->RadLevelFactor))*bp/10000);
                if(damage>0) hits.push_back({u->UniqueID,shot.seat,damage});
            } else exposed[{shot.seat,u->UniqueID}]=shot.exposure;
        }
    }
    for(const auto& [key,bp]:exposed) if(auto* u=findLive(key.second))
        addStatus(u,key.first,"vulnerable",bp,1);
    for(auto hit:hits) if(auto* b=findLive(hit.id)) {
        MindPeriodicScope scope;
        b->ReceiveDamage(&hit.amount,0,wh,nullptr,false,false,gHouses[hit.seat]);
    }
}
static void raidApproach(AircraftClass* plane,SovietUnit& state) {
    if(state.approach<=1 || !plane->Target || !plane->Locomotor || plane->Deactivated ||
       plane->IsUnderEMP() || plane->IsCrashing || plane->Ammo<=0) return;
    // SpyPlane has no deferment. Advance movement alone, never weapon AI,
    // so a nearby target cannot be skipped or bombed several times per tick.
    // The Attack order can take several frames to begin moving. Carry
    // those unused extra steps into takeoff, never past weapons range.
    const auto start=plane->GetCoords();
    int remaining=state.approach-1;
    while(remaining-- > 0) {
        if(!plane->Target || plane->IsCloseEnough(plane->Target,0)) {
            state.approach=1;
            break;
        }
        plane->Locomotor->Process();
        auto after=plane->GetCoords();
        // Wait for takeoff acceleration. Extra steps at zero speed would
        // consume the saved time without moving the plane toward the cell.
        const int dx=start.X-after.X,dy=start.Y-after.Y;
        if(state.approachPending && dx*dx+dy*dy>=256*256) {
            remaining+=state.approachPending;
            state.approachPending=0;
        }
    }
    auto end=plane->GetCoords();
    if(start.X==end.X && start.Y==end.Y)
        state.approachPending=std::min(state.approachPending+state.approach-1,4*(state.approach-1));
}
