// A launch notification alone is insufficient. Require a spent, previously ready charge.
struct PendingPower {int seat,index; CellStruct cell;};
static std::vector<PendingPower> alliedPowers;
struct DropZone {
    int seat;
    CellStruct center;
    hex::Frame end;
    bool vehicles;
    std::map<hex::Id,int> left;
};
static std::vector<DropZone> drops;
struct ShieldZone {int seat; CellStruct center; hex::Frame end; int tier;};
static std::vector<ShieldZone> shieldZones;
static void launchDrop(int seat,const char* id,CellStruct center,int count,bool elite) {
    auto* type=TechnoTypeClass::Find(id);
    if(!type || type->WhatAmI()==AbstractType::BuildingType) return;
    auto* cell=MapClass::Instance.TryGetCellAt(center);
    if(!cell) return;
    for(int i=0;i<count;++i) {
        auto* t=static_cast<TechnoClass*>(type->CreateObject(gHouses[seat]));
        if(!t) continue;
        auto point=cell->GetCoordsWithBridge();
        point.Z+=768;
        if(!t->SpawnParachuted(point)) {t->UnInit();continue;}
        if(elite) t->Veterancy.SetElite();
        else t->Veterancy.SetVeteran();
        gUnitMods[t->UniqueID].reinforcement=elite?1:2;
    }
}
static void applyAlliedPower(const PendingPower& cast,SuperClass* sw,hex::Frame now) {
    auto* owner=gHouses[cast.seat];
    const std::string_view id=sw->Type->ID;
    auto& a=alliedSeats[cast.seat];
    const auto p=gDriver->current().queryPower(hex::House(cast.seat),sw->Type->ID);
    const int full=id=="AmericanParaDropSpecial"?1000:id=="BloodhoundsSpecial"?1500:
        id=="PaladinAidSpecial"?2600:id=="ZephyrBeaconSpecial"?500:
        id=="MercurySpecial" || id=="HunterSeekerSpecial" || id=="GlacialScreenSpecial" || id=="ChronoboostSpecial"?800:0;
    if(full && p.priceBP<10000) owner->GiveMoney(full*(10000-p.priceBP)/10000);
    if(id=="ChronoboostSpecial" && (a.has("HX_A_CHR_03") || a.has("HX_A_CHR_20"))) {
        for(auto* t:TechnoClass::Array) if(usable(t) && (t->Owner==owner || owner->IsAlliedWith(t->Owner)) &&
            t->WhatAmI()!=AbstractType::Building && around(cast.cell,t->GetMapCoords(),4)) {
            auto& m=gUnitMods[t->UniqueID];
            m.boostNativeEnd=now+450;
            m.boostEnd=now+450*p.durationBP/10000;
        }
    }
    if(id=="GlacialScreenSpecial") {
        int tier=a.has("HX_PA_CRYO_21")?3:a.has("HX_PA_CRYO_11")?2:a.has("HX_PA_CRYO_02")?1:0;
        if(tier) {
            const int duration=420*p.durationBP/10000;
            if(tier==3) shieldZones.push_back({cast.seat,cast.cell,now+duration,4});
            for(auto* t:UnitClass::Array) if(usable(t) && (t->Owner==owner || owner->IsAlliedWith(t->Owner)) &&
                around(cast.cell,t->GetMapCoords(),3) && !t->IsInAir()) {
                auto& m=gUnitMods[t->UniqueID];
                m.glacialEnd=now+duration;
                m.glacialNativeEnd=now+420;
                m.glacialTier=tier;
            }
        }
    }
    if(id=="MercurySpecial") {
        a.mercuryUntil=now+450;
        if(a.has("HX_US_SAT_10")) addField(cast.seat,"slow",cast.cell,4,8000,75,false);
    }
    if(id=="TargetPainterSpecial") {
        a.painterUntil=now+300;
        const bool area=a.has("HX_US_SAT_11") || a.has("HX_US_SAT_21");
        const bool stronger=a.has("HX_US_SAT_02") || a.has("HX_US_SAT_21");
        if(area || stronger) for(auto* u:TechnoClass::Array) {
            if(!usable(u) || !opponents(owner,u->Owner) || !around(cast.cell,u->GetMapCoords(),area?3:4)) continue;
            auto& state=gUnitMods[u->UniqueID];
            state.paintStart=now;
            state.paintEnd=now+(a.has("HX_US_SAT_02")?750:600);
            state.painted=stronger;
            state.weakened=area;
        }
    }
    if(id=="ForceShieldSpecial") {
        int tier=a.has("HX_EU_DEF_22")?3:a.has("HX_EU_DEF_12")?2:a.has("HX_EU_DEF_03")?1:0;
        if(tier) {
            const int duration=450*p.durationBP/10000;
            shieldZones.push_back({cast.seat,cast.cell,now+duration,tier});
            for(auto* b:BuildingClass::Array)
                if(operational(b) && b->ForceShielded && (owner==b->Owner || owner->IsAlliedWith(b->Owner)) &&
                   around(cast.cell,b->GetMapCoords(),4) && b->IronCurtainTimer.GetTimeLeft()<duration)
                    b->IronCurtainTimer.Start(duration);
        }
    }
    if(id=="AmericanParaDropSpecial" || id=="BloodhoundsSpecial") {
        const bool vehicles=id=="BloodhoundsSpecial";
        bool second=a.has(vehicles?"HX_US_ABN_11":"HX_US_ABN_10");
        bool last=a.has(vehicles?"HX_US_ABN_21":"HX_US_ABN_20");
        bool first=a.has(vehicles?"HX_US_ABN_02":"HX_US_ABN_01");
        if(first || second || last) {
            DropZone zone{cast.seat,cast.cell,now+900,vehicles,{}};
            if(vehicles) zone.left={{"FV",2},{"AHMV",3}};
            else zone.left={{"E1",6},{"GGI",4}};
            drops.push_back(zone);
            if(second && vehicles) launchDrop(cast.seat,"ETNK",cast.cell,2,true);
            if(second && !vehicles) {
                launchDrop(cast.seat,"GHOST",cast.cell,2,true);
                launchDrop(cast.seat,"ENFO",cast.cell,2,true);
            }
            if(last) {
                launchDrop(cast.seat,vehicles?"ABRM":"RIOT",cast.cell,vehicles?1:2,true);
                launchDrop(cast.seat,vehicles?"AERO":"AMEDIC",cast.cell,vehicles?1:2,true);
            }
        }
    }
    if(id=="PaladinAidSpecial" && (a.has("HX_EU_INF_02") || a.has("HX_EU_INF_21"))) {
        int n=2;
        for(auto* t:TechnoClass::Array) if(usable(t) && t->Owner==owner &&
            std::string_view(t->GetTechnoType()->ID)=="PANTHER" && !gOrders.count(t->UniqueID) &&
            !gUnitMods.count(t->UniqueID) && n>0) {
            if(t->Veterancy.IsRookie()) t->Veterancy.SetVeteran();
            --n;
        }
        if(a.has("HX_EU_INF_21")) launchDrop(cast.seat,"PANTHER",cast.cell,2,false);
    }
}
struct Reflection {hex::Key source,target;int damage;};
static std::vector<Reflection> reflected;
static void processPowers(hex::Frame now) {
    auto hits=std::move(reflected);reflected.clear();
    for(auto hit:hits) if(auto* t=findLive(hit.target)) {
        auto* u=findLive(hit.source);
        if(u) t->ReceiveDamage(&hit.damage,0,RulesClass::Instance->C4Warhead,u,true,false,u->Owner);
    }
    for(auto* t:TechnoClass::Array) if(usable(t) && t->MindControlledBy && t->MindControlledBy->CaptureManager) {
        auto* owner=t->OriginallyOwnedByHouse;
        if((t->WhatAmI()==AbstractType::Infantry && alliedFor(owner).has("HX_A_INF_10")) ||
           gUnitMods[t->UniqueID].immune>now) t->MindControlledBy->CaptureManager->FreeUnit(t);
    }
    for(size_t h=0;h<gHouses.size();++h) {
        auto* owner=gHouses[h];
        auto& a=alliedSeats[h];
        if(a.cards.empty()) continue;
        if(gameCards.minerBonus[h]) {owner->GiveMoney(gameCards.minerBonus[h]);gameCards.minerBonus[h]=0;}
        if(a.has("HX_A_CHR_04") && owner->HasLowPower()) {
            bool platform=false;
            for(auto* b:owner->Buildings) if(operational(b) && std::string_view(b->Type->ID)=="GACLAB") platform=true;
            if(platform) for(auto* sw:owner->Supers) {
                if(!sw || !sw->Type || !sw->IsPresent || !sw->IsReady || !sw->IsSuspended) continue;
                const std::string_view id=sw->Type->ID;
                if(id=="ChronoliftSpecial" || id=="WarpMinersSpecial" || id=="KingsnakesSpecial" || id=="PaladinAidSpecial")
                    sw->SetOnHold(false);
            }
        }
        int purifiers=0;
        bool station=false;
        for(auto* b:owner->Buildings) if(operational(b)) {
            if(std::string_view(b->Type->ID)=="GAOREP" && !b->Deactivated) ++purifiers;
            if(std::string_view(b->Type->ID)=="GAAIRC")
                for(auto* upgrade:b->Upgrades) if(upgrade && std::string_view(upgrade->ID)=="GAAIRC_D") station=true;
        }
        if(a.has("HX_US_ABN_03")) {
            for(auto* sw:owner->Supers) {
                if(!sw || !sw->Type) continue;
                const std::string_view id=sw->Type->ID;
                if(id!="AmericanParaDropSpecial" && id!="BloodhoundsSpecial") continue;
                int slot=id=="AmericanParaDropSpecial"?0:1;
                int full=sw->Type->RechargeTime;
                if(a.station && !station) a.saved[slot]=a.progress[slot]/2;
                if(station && sw->IsPresent) {
                    if(a.saved[slot] && !sw->IsReady) {
                        sw->RechargeTimer.TimeLeft-=std::min(a.saved[slot],std::max(0,sw->RechargeTimer.GetTimeLeft()-1));
                        a.saved[slot]=0;
                    }
                    a.progress[slot]=sw->IsReady?full:std::clamp(full-sw->RechargeTimer.GetTimeLeft(),0,full);
                }
            }
            a.station=station;
        }
        int pct=purifiers*((a.has("HX_A_ECO_10")?15:0)+(a.has("HX_A_ECO_22")?5:0));
        if(a.has("HX_A_ECO_20")) {
            pct+=(100+25*purifiers+pct)/5;
            if(now%100==0 && purifiers) owner->GiveMoney(4*purifiers);
        }
        if(pct && h<gFrameFacts.size()) for(const auto& drop:gFrameFacts[h].unloads)
            if(drop.baseValue>0) {
                const auto credit=std::int64_t(drop.baseValue)*pct+a.oreFraction;
                a.oreFraction=int(credit%100);
                if(credit>=100) owner->GiveMoney(int(credit/100));
            }
    }
    auto casts=std::move(alliedPowers);
    alliedPowers.clear();
    for(const auto& cast:casts) {
        for(auto* sw:gHouses[cast.seat]->Supers)
            if(sw && sw->Type && sw->Type->ArrayIndex==cast.index && sw->IsPresent && !sw->IsReady &&
               sw->RechargeTimer.GetTimeLeft()>0) {applyAlliedPower(cast,sw,now);break;}
    }
    for(auto it=drops.begin();it!=drops.end();) {
        if(it->end<=now || it->left.empty()) {it=drops.erase(it);continue;}
        for(auto* t:TechnoClass::Array) {
            if(!usable(t) || t->Owner!=gHouses[it->seat] || !t->HasParachute ||
               !around(it->center,t->GetMapCoords(),12)) continue;
            auto found=it->left.find(t->GetTechnoType()->ID);
            if(found==it->left.end()) continue;
            auto& state=gUnitMods[t->UniqueID];
            if(state.reinforcement) continue;
            state.reinforcement=1;
            t->Veterancy.SetElite();
            if(!--found->second) it->left.erase(found);
        }
        ++it;
    }
    for(auto it=shieldZones.begin();it!=shieldZones.end();) {
        auto* owner=gHouses[it->seat];
        if(it->tier==4) {
            if(now<it->end) {++it;continue;}
            for(auto* u:TechnoClass::Array) if(usable(u) && opponents(owner,u->Owner) &&
                u->WhatAmI()!=AbstractType::Building && around(it->center,u->GetMapCoords(),3))
                gUnitMods[u->UniqueID].frozenUntil=now+30;
            it=shieldZones.erase(it);continue;
        }
        for(auto* u:TechnoClass::Array) {
            if(!usable(u) || !around(it->center,u->GetMapCoords(),4)) continue;
            if(opponents(owner,u->Owner)) {
                if(now>=it->end && it->tier>=2 && u->WhatAmI()!=AbstractType::Building)
                    gUnitMods[u->UniqueID].rootedUntil=now+30;
            } else if((owner==u->Owner || owner->IsAlliedWith(u->Owner)) &&
                      categoryOf(u->GetTechnoType())==hex::Category::Defense) {
                auto& state=gUnitMods[u->UniqueID];
                if(now<it->end) state.haste=std::max(state.haste,it->tier==3?40:it->tier==2?25:20);
                else if(it->tier==3) healBy(u,UnitHealth::read(u).maximum/4);
            }
        }
        if(now>=it->end) it=shieldZones.erase(it);else ++it;
    }
}
