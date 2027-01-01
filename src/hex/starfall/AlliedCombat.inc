// Runtime effects are looked up per owner. Never store engine pointers across frames.
struct StoredPowerDef {const char* card;const char* power;const char* label;};
static constexpr StoredPowerDef storedPowers[]={
    {"HX_US_SAT_20","MercurySpecial","墨丘利"},
    {"HX_US_ABN_03","AmericanParaDropSpecial","空降部队"},
    {"HX_US_ABN_03","BloodhoundsSpecial","空降猎犬"},
    {"HX_CN_BUNK_02","WallbusterSpecial","壁垒杀手"},
    {"HX_FC_V1P_08","HarbingerSpecial","先锋炮艇"}
};
struct PowerBank {
    hex::runtime::SpareCharge reserve;
    int period=0,capacity=0;
    bool ready=false;
};
struct AlliedSeat {
    std::set<std::string,std::less<>> cards;
    bool hasMountRules=true;
    int docksAdded=0;
    bool paladinReady=false,futureReady=false;
    bool freezeCameo=false;
    std::array<PowerBank,std::size(storedPowers)> banks{};
    CellStruct source{};
    int warpKind=0;
    std::map<hex::Key,CellStruct> warpTargets;
    int oreFraction=0;
    hex::Frame skyUntil=0, airUntil=0, mercuryUntil=0, painterUntil=0;
    bool has(std::string_view id) const;
    bool has(const char* s) const { return has(std::string_view(s)); }
    template<size_t N> bool has(const char (&lit)[N]) const;
};

// Keep in sync with alliedMount, sovietMount and foehnMount.
// Only skip the card layer. Starfall still resolves its own weapon overrides.
static bool hasMountRules(const std::set<std::string,std::less<>>& active) {
    static constexpr const char* keys[]={
        "HX_A_AIR_01","HX_A_INF_01","HX_CN_CENT_03","HX_CN_QILIN_02",
        "HX_EH_COLOSSUS_04","HX_EH_HADES_01","HX_EH_LARIN_03","HX_EP_YURI_01",
        "HX_EU_ARM_21","HX_FC_V1P_10","HX_FC_V1P_11","HX_FC_V1R_06",
        "HX_FH_V1P_06","HX_F_V1P_09","HX_F_V1R_03","HX_S_APC_03",
        "HX_USR_HERO_02","HX_USR_HERO_03","HX_USR_RHINO_01","HX_USR_VOLK_03"
    };
    for(auto key:keys) if(active.contains(key)) return true;
    return false;
}

constexpr uint32_t cardFnv32(const char* s, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; ++i) { h ^= static_cast<unsigned char>(s[i]); h *= 16777619u; }
    return h ? h : 1;
}
std::array<AlliedSeat,8> alliedSeats;

// Sidecar hash index for AlliedSeat::has; keys stored inline and verified by string compare.
// Falls back to cards.find whenever the index has not been rebuilt for current cards.
struct AlliedCardHashIdx {
    static constexpr unsigned Cap=512, KeyCap=40;
    uint32_t h[Cap]{};
    uint16_t len[Cap]{};
    unsigned count=0;
    bool ready=false;
    char key[Cap][KeyCap]{};
};
static AlliedCardHashIdx gAlliedCardHash[8];
static void rebuildAlliedCardHash(size_t seat, const std::set<std::string,std::less<>>& cards) {
    auto& tab=gAlliedCardHash[seat];
    tab.ready=false;
    tab.count=0;
    if(cards.empty() || cards.size()>AlliedCardHashIdx::Cap/2) return;
    for(const auto& s:cards) if(s.size()>=AlliedCardHashIdx::KeyCap) return;
    for(auto& x:tab.h) x=0;
    for(const auto& s:cards) {
        const uint32_t h=cardFnv32(s.data(),s.size());
        unsigned i=h&(AlliedCardHashIdx::Cap-1);
        while(tab.h[i]!=0) i=(i+1)&(AlliedCardHashIdx::Cap-1);
        tab.h[i]=h; tab.len[i]=static_cast<uint16_t>(s.size());
        std::memcpy(tab.key[i],s.data(),s.size());
        tab.key[i][s.size()]='\0';
        ++tab.count;
    }
    tab.ready=true;
}
static bool alliedCardHasHash(const AlliedSeat* self, const char* data, size_t len, uint32_t h) {
    // alliedFor may return a standalone empty seat. Never subtract
    // pointers belonging to unrelated objects.
    const auto offset=reinterpret_cast<uintptr_t>(self)-reinterpret_cast<uintptr_t>(alliedSeats.data());
    const auto s=offset/sizeof(AlliedSeat);
    if(s>=alliedSeats.size() || &alliedSeats[s]!=self) return self->cards.find(std::string_view(data,len))!=self->cards.end();
    const auto& tab=gAlliedCardHash[s];
    if(!tab.ready || tab.count!=self->cards.size() || len>=AlliedCardHashIdx::KeyCap)
        return self->cards.find(std::string_view(data,len))!=self->cards.end();
    unsigned i=h&(AlliedCardHashIdx::Cap-1);
    while(tab.h[i]!=0) {
        if(tab.h[i]==h && tab.len[i]==len && std::string_view(tab.key[i],tab.len[i])==std::string_view(data,len)) return true;
        i=(i+1)&(AlliedCardHashIdx::Cap-1);
    }
    return false;
}
inline bool AlliedSeat::has(std::string_view id) const {
    if(cards.empty()) return false;
    return alliedCardHasHash(this,id.data(),id.size(),cardFnv32(id.data(),id.size()));
}
template<size_t N> inline bool AlliedSeat::has(const char (&lit)[N]) const {
    if(cards.empty()) return false;
    return alliedCardHasHash(this,lit,N-1,cardFnv32(lit,N-1));
}
static std::set<hex::Key> erasedUnits;
// Manual explosion hiding removed: native Temporal::Update handles erasure visuals natively.
static const AlliedSeat& alliedFor(const HouseClass* owner) {
    static const AlliedSeat empty;
    int seat=seatOf(owner);
    return seat<0 || seat>=8 ? empty : alliedSeats[seat];
}
static bool opponents(HouseClass* a,HouseClass* b) {
    if(gDriver && gDriver->current().matchConfig().campaign)
        return (seatOf(a)>=0 && campaignEnemy(b)) || (seatOf(b)>=0 && campaignEnemy(a));
    return a && b && a!=b && !a->IsAlliedWith(b) && !b->IsAlliedWith(a) && seatOf(b)>=0;
}
static bool usable(TechnoClass* u) {
    return u && u->IsAlive && u->Owner && u->Health>0 && !u->InLimbo && u->IsOnMap &&
        !u->BeingWarpedOut && u->GetTechnoType();
}
static bool isIFV(std::string_view model) { return model=="FV" || model=="AMC" || model=="TENGU"; }
static bool isTower(std::string_view model) {
    return model=="GAPILL" || model=="GAGUN" || model=="NASAM" || model=="ATESLA";
}
static void healBy(TechnoClass* u,int points) {
    if(!usable(u) || points<=0 || gUnitMods[u->UniqueID].noHeal>gDriver->current().frame()) return;
    const auto hp=UnitHealth::read(u);
    if(hp.current>0 && hp.current<hp.maximum) {
        UnitHealth::heal(u,hp.current+std::min(points,hp.maximum-hp.current));
        u->MarkForRedraw();
    }
}
static bool around(CellStruct here,CellStruct there,int cells) {
    int x=here.X-there.X,y=here.Y-there.Y;
    return hex::runtime::inDisk(x,y,cells);
}
static int domeTier(const AlliedSeat& a) {
    return a.has("HX_EU_DEF_01") ? 1+int(a.has("HX_EU_DEF_10"))+int(a.has("HX_EU_DEF_20")) : 0;
}
static bool closeTo(TechnoClass* u,const char* id,int radius) {
    for(auto* b:u->Owner->Buildings)
        if(operational(b) && !b->Deactivated && std::string_view(b->Type->ID)==id &&
           around(u->GetMapCoords(),b->GetMapCoords(),radius)) return true;
    return false;
}
enum class HitVisual { None,Thor,Alize,Truck };
struct AlliedHit {
    hex::Key id;
    int amount;
    bool purge;
    HitVisual visual=HitVisual::None;
};
static bool mortarTarget(TechnoClass* t) {
    if(!usable(t)) return false;
    auto* type=t->GetTechnoType();
    const auto kind=t->WhatAmI();
    return type->LegalTarget && hex::soviet::mortarGround(kind==AbstractType::Infantry,
        kind==AbstractType::Unit,t->IsInAir(),type->Naval,
        type->ConsideredAircraft || type->BalloonHover || type->JumpJet,t->Transporter!=nullptr);
}
struct SecondaryBatch {
    int seat;
    hex::Key source;
    hex::Id warhead;
    std::vector<AlliedHit> hits;
    bool dot=false;
    CoordStruct arcFrom{};
};
static std::vector<SecondaryBatch> secondaryHits;
static TechnoClass* findLiveLinear(hex::Key id) {
    for(auto* t:TechnoClass::Array) if(t && t->UniqueID==id && usable(t)) return t;
    return nullptr;
}
// Flat per-frame UniqueID cache; only dereferences pointers read from the live array and falls back to a linear scan.
static TechnoClass* findLive(hex::Key id) {
    constexpr int Cap=4096;
    static int sIdx[Cap];
    static unsigned builtFrame=~0u;
    const unsigned nowFrame=static_cast<unsigned>(Unsorted::CurrentFrame);
    auto& arr=TechnoClass::Array;
    if(nowFrame!=builtFrame) {
        builtFrame=nowFrame;
        if(arr.Count>0 && arr.Count<=Cap/2 && arr.Items) {
            for(int i=0;i<Cap;++i) sIdx[i]=-1;
            for(int i=0;i<arr.Count;++i) {
                auto* t=arr.Items[i];
                if(!t) continue;
                unsigned h=(static_cast<unsigned>(t->UniqueID)*2654435761u)&(Cap-1);
                while(sIdx[h]!=-1) h=(h+1)&(Cap-1);
                sIdx[h]=i;
            }
        } else {
            builtFrame=~0u; // too large for table: always linear this frame
        }
    }
    if(builtFrame==nowFrame && arr.Items) {
        unsigned h=(static_cast<unsigned>(id)*2654435761u)&(Cap-1);
        while(sIdx[h]!=-1) {
            const int ai=sIdx[h];
            if(ai>=0 && ai<arr.Count) {
                auto* live=arr.Items[ai];
                if(live && live->UniqueID==id && usable(live)) return live;
            }
            h=(h+1)&(Cap-1);
        }
    }
    return findLiveLinear(id);
}
// Use the weather art without joining LightningStorm's global owner and cloud lists.
static AnimTypeClass* norioBolt(unsigned variant) {
    const char* const bolts[]={"WCLBOLT1","WCLBOLT2","WCLBOLT3"};
    return AnimTypeClass::Find(bolts[variant]);
}
static void norioAnim(AnimTypeClass* type,CoordStruct point,HouseClass* owner) {
    if(type) if(auto* anim=GameCreate<AnimClass>(type,point)) anim->Owner=owner;
}
static void norioShot(TechnoClass* u,BulletClass* bullet,std::string_view weapon) {
    const auto& p=gCatalog->at("HX_PA_INF_20").base;
    const auto now=gDriver->current().frame();
    const int seat=seatOf(u->Owner);
    if(!gUnitMods[u->UniqueID].norioCharge.fire(seat,weapon,now,p)) return;
    const auto point=bullet->Target?bullet->Target->GetCenterCoords():bullet->TargetCoords;
    const unsigned variant=unsigned(bullet->UniqueID)%3;
    const char* const clouds[]={"WCCLOUD1","WCCLOUD2","WCCLOUD3"};
    int lift=0;
    // Native Strike places the cloud half a bolt image above the impact.
    if(auto* bolt=norioBolt(variant)) if(auto* image=bolt->GetImage()) {
        using HeightFromPixels=int(__fastcall*)(int);
        lift=reinterpret_cast<HeightFromPixels>(0x6D2120)(image->Height/2);
    }
    const auto sky=hex::runtime::cloudOrigin(point,lift);
    gameCards.norioClouds.push_back({now+std::max(1,p.v5),point,sky,seat,variant});
    norioAnim(AnimTypeClass::Find(clouds[variant]),sky,u->Owner);
}
static void resolveNorioClouds(hex::Frame now) {
    auto& pending=gameCards.norioClouds;
    if(pending.empty() || pending.front().due>now) return;
    const auto& p=gCatalog->at("HX_PA_INF_20").base;
    auto* wh=WarheadTypeClass::Find("IonWH");
    while(!pending.empty() && pending.front().due<=now) {
        auto cloud=pending.front();
        pending.erase(pending.begin());
        if(cloud.seat<0 || cloud.seat>=int(gHouses.size())) continue;
        auto* owner=gHouses[cloud.seat];
        norioAnim(norioBolt(cloud.variant),cloud.point,owner);
        norioAnim(AnimTypeClass::Find("EXPLOLB"),cloud.point,owner);
        const int sound=VocClass::FindIndex("WeatherStrike");
        if(sound>=0 && sound<VocClass::Array.Count) VocClass::PlayAt(sound,cloud.point);
        if(!wh) continue;
        // Snapshot in synchronized order before damage changes the native array.
        std::vector<std::pair<hex::Key,int>> hits;
        for(auto* t:TechnoClass::Array) {
            if(!usable(t) || !opponents(owner,t->Owner) || !t->GetTechnoType()->LegalTarget) continue;
            const auto at=t->GetCenterCoords();
            const int x=at.X-cloud.point.X,y=at.Y-cloud.point.Y;
            if(hex::runtime::norioInRange(x,y,p.v6)) hits.emplace_back(t->UniqueID,int(std::sqrt(double(x*x+y*y))));
        }
        for(auto [key,distance]:hits) if(auto* t=findLive(key)) {
            if(!opponents(owner,t->Owner)) continue;
            int damage=hex::runtime::norioDamage(p,t->WhatAmI()==AbstractType::Building);
            // Strike each hit target with a native lightning arc from the cloud so
            // edge targets inside the 2.6-cell circle do not lose HP invisibly.
            if(damage>0) {
                const auto point=t->GetCenterCoords();
                const int before=mindEffectivePoints(t);
                t->ReceiveDamage(&damage,distance,wh,nullptr,false,false,owner);
                if(hex::runtime::sufferedLoss(before,mindEffectivePoints(findLive(key))) && point!=cloud.sky)
                    if(auto* bolt=GameCreate<EBolt>()) bolt->Fire(cloud.sky,point,0);
            }
        }
    }
}
// One pass per original impact. Apply secondary damage directly, never launch a recursive volley.
static void alliedImpact(BulletClass* b,const CoordStruct& pos) {
    auto* u=b->Owner;
    if(!u || !u->Owner || !u->GetTechnoType() || !b->Type || !b->WH || erasedSource(u)) return;
    const auto& a=alliedFor(u->Owner);
    if(a.cards.empty()) return;
    const std::string_view id=u->GetTechnoType()->ID;
    const std::string_view weapon=b->WeaponType ? b->WeaponType->ID : "";
    int radius=0,percent=50,chain=0,chainPercent=50;
    if(id=="SUPR" && std::string_view(b->WH->ID)=="SuppressorPartWH" &&
       (a.has("HX_PA_INF_01") || a.has("HX_PA_INF_10"))) {
        const auto frame=gDriver->current().frame();
        for(auto* t:TechnoClass::Array) {
            if(!usable(t) || !opponents(u->Owner,t->Owner) || t->WhatAmI()==AbstractType::Building ||
               MapClass::GetTotalDamage(10000,b->WH,t->GetTechnoType()->Armor,0)<=0) continue;
            auto p=t->GetCenterCoords();
            int dx=p.X-pos.X,dy=p.Y-pos.Y;
            if(std::abs(dx)>230 || std::abs(dy)>230 || dx*dx+dy*dy>230*230) continue;
            auto& m=gUnitMods[t->UniqueID];
            m.invertedUntil=frame+(a.has("HX_PA_INF_01")?150:120);
            m.invertPercent=a.has("HX_PA_INF_10")?75:50;
            if(m.invertPercent==75) m.weakenedUntil=frame+45;
        }
    }
    const bool support=b->Health<0 && ((id=="AMEDIC" && a.has("HX_A_INF_02")) ||
        (isIFV(id) && a.has("HX_A_IFV_12")));
    if(support) radius=512;
    // TanyaC4WH plants an Ivan bomb. Only its eventual explosion deals splash.
    if(id=="BASS" && a.has("HX_US_ARM_23")) radius=512;
    if(id=="SUNB" && weapon=="SunburstBomb") {
        if(a.has("HX_PA_ROB_20")) {radius=512;percent=50;}
        else if(a.has("HX_PA_ROB_10")) radius=256;
    }
    if(id=="THOR") {
        if(a.has("HX_EU_ARM_03")) radius=256;
        const auto links=hex::runtime::thorChain(a.has("HX_EU_ARM_12"),a.has("HX_EU_ARM_23"));
        chain=links.targets;chainPercent=links.percent;
    }
    if(id=="ENFO" || (id=="ATESLA" && weapon.find("Support")==weapon.npos)) {
        if(a.has("HX_A_DEF_20")) {chain=3;chainPercent=80;}
        else if(a.has("HX_A_DEF_10")) {chain=2;chainPercent=70;}
        else if(a.has("HX_A_DEF_01")) chain=1;
    }
    if(id=="AHVYBOT" && a.has("HX_PA_ROB_21")) radius=256;
    if(id=="KTNK" && a.has("HX_PA_ART_21")) radius=384;
    if(u->Transporter && u->Transporter->GetTechnoType() &&
       std::string_view(u->Transporter->GetTechnoType()->ID)=="BFRT" &&
       alliedFor(u->Transporter->Owner).has("HX_PA_ARM_21")) radius=256;
    if(!radius && !chain) return;
    std::vector<AlliedHit> hits;
    std::vector<std::pair<int,hex::Key>> candidates;
    for(auto* t:TechnoClass::Array) {
        if(!usable(t) || t==u || t==b->Target) continue;
        const auto point=t->GetCenterCoords();
        int x=point.X-pos.X,y=point.Y-pos.Y;
        int limit=chain?1280:radius;
        if(std::abs(x)>limit || std::abs(y)>limit) continue;
        int d=x*x+y*y;
        if(d>limit*limit) continue;
        if(support) {
            if(t->Owner!=u->Owner && !u->Owner->IsAlliedWith(t->Owner)) continue;
            if(t->WhatAmI()==AbstractType::Infantry || (id!="AMEDIC" && t->WhatAmI()==AbstractType::Unit))
                hits.push_back({t->UniqueID,b->Health/2,false});
            continue;
        }
        if(b->Health<=0 || !opponents(u->Owner,t->Owner) || !t->GetTechnoType()->LegalTarget ||
           (t->IsInAir() ? !b->Type->AA : !b->Type->AG) ||
           MapClass::GetTotalDamage(10000,b->WH,t->GetTechnoType()->Armor,0)<=0) continue;
        if(radius && d<=radius*radius) hits.push_back({t->UniqueID,std::max(1,b->Health*percent/100),false});
        if(chain) candidates.emplace_back(d,t->UniqueID);
    }
    std::sort(candidates.begin(),candidates.end());
    for(auto [dist,key]:candidates) {
        if(!chain--) break;
        if(id=="ENFO" || id=="ATESLA") if(auto* victim=findLive(key))
        {
            auto* w=b->WeaponType;
            if(w && w->IsLaser)
                GameCreate<LaserDrawClass>(pos,victim->GetCenterCoords(),w->LaserInnerColor,
                    w->LaserOuterColor,w->LaserOuterSpread,std::max(1,int(w->LaserDuration)));
            else GameCreate<LaserDrawClass>(pos,victim->GetCenterCoords(),ColorStruct{123,123,163},
                ColorStruct{155,255,255},ColorStruct{155,255,255},25);
        }
        hits.push_back({key,std::max(1,b->Health*chainPercent/100),false,id=="THOR"?HitVisual::Thor:HitVisual::None});
    }
    if(!hits.empty()) secondaryHits.push_back({seatOf(u->Owner),u->UniqueID,b->WH->ID,std::move(hits),false,pos});
}
static void resolveSecondaryHits() {
    auto queued=std::move(secondaryHits);
    secondaryHits.clear();
    for(auto& batch:queued) {
        auto* wh=WarheadTypeClass::Find(batch.warhead.c_str());
        if(!wh || batch.seat<0 || batch.seat>=int(gHouses.size())) continue;
        auto* owner=gHouses[batch.seat];
        for(auto hit:batch.hits) if(auto* t=findLive(hit.id)) {
            auto* attacker=findLive(batch.source);
            if(attacker && attacker->Owner!=owner) attacker=nullptr;
            if(hit.purge) {
                if(attacker && t->WhatAmI()==AbstractType::Building)
                    static_cast<BuildingClass*>(t)->KillOccupants(attacker);
            } else if(hit.amount<0) {
                if(t->Owner==owner || owner->IsAlliedWith(t->Owner)) healBy(t,-hit.amount);
            } else if(hit.amount>0 && opponents(owner,t->Owner)) {
                if(hit.visual==HitVisual::Thor) {
                    const auto point=t->GetCenterCoords();
                    if(auto* bolt=GameCreate<EBolt>()) bolt->Fire(batch.arcFrom,point,0);
                    batch.arcFrom=point;
                }
                if(hit.visual==HitVisual::Alize || hit.visual==HitVisual::Truck) {
                    const auto pos=t->GetCenterCoords();
                    const int before=mindEffectivePoints(t);
                    t->ReceiveDamage(&hit.amount,0,wh,attacker,false,false,owner);
                    if(hex::runtime::sufferedLoss(before,mindEffectivePoints(findLive(hit.id))))
                        cardFlashAt(pos,hit.visual==HitVisual::Truck?"BLIMPEXP":"FINPIFF",20,hit.id);
                } else if(batch.dot) {MindPeriodicScope scope;t->ReceiveDamage(&hit.amount,0,wh,attacker,false,false,owner);}
                else t->ReceiveDamage(&hit.amount,0,wh,attacker,false,false,owner);
            }
        }
    }
}
static int charonInterval(TechnoClass* u) {
    auto* type=u->GetTechnoType();
    auto* gun=type->GetWeapon(size_t(0),u->Veterancy.IsElite()).WeaponType;
    return adjustWeaponReload(u,std::max(1,gun?gun->ROF:type->EmptyReload));
}
static void alliedUnit(TechnoClass* u,TechnoTypeClass* type,hex::Stats& stats,UnitMods& state,hex::Frame now) {
    if(!usable(u)) return;
    const auto& a=alliedFor(u->Owner);
    const std::string_view id=type->ID;
    if((id=="SIEG" && a.has("HX_EU_INF_20")) || (id=="CHRTNK" && a.has("HX_EU_ARM_11") && !a.has("HX_EU_ARM_22"))) {
        auto& reload=u->ReloadTimer;
        int left=reload.GetTimeLeft();
        if(left>state.reloadLeft && u->Ammo==0) {
            if(id=="SIEG") reload.TimeLeft-=left*30/100;
            else {
                const int elapsed=std::max(0,reload.TimeLeft-left);
                reload.Start(std::max(0,charonInterval(u)-elapsed));
            }
        }
        state.reloadLeft=reload.GetTimeLeft();
    }
    if(u->WhatAmI()==AbstractType::Infantry && a.has("HX_A_INF_20")) {
        if(u->BerzerkDurationLeft>state.berserkLeft)
            u->BerzerkDurationLeft=(u->BerzerkDurationLeft+1)/2;
        state.berserkLeft=std::max(0,u->BerzerkDurationLeft);
    }
    if(u->IsInAir() || state.inRadar) {
        bool covered=false;
        if(u->IsInAir()) for(size_t h=0;h<gHouses.size() && !covered;++h) {
            auto* owner=gHouses[h];
            if(!alliedSeats[h].has("HX_A_AIR_10") || !opponents(owner,u->Owner)) continue;
            for(auto* b:owner->Buildings) if(operational(b) && !b->Deactivated &&
               (std::string_view(b->Type->ID)=="GAAIRC" || std::string_view(b->Type->ID)=="GAHPAD") &&
               around(b->GetMapCoords(),u->GetMapCoords(),12)) {covered=true;break;}
        }
        if(covered && !state.inRadar) state.markedUntil=now+75;
        state.inRadar=covered;
    }
    if(state.markedUntil>now) u->Uncloak(false);
    if(now%15==0 && a.has("HX_A_AIR_12") && u->WhatAmI()==AbstractType::Aircraft &&
       hex::runtime::alliedFlier(id) && !u->IsInAir()) {
        for(auto* b:u->Owner->Buildings) if(operational(b) && b->ContainsLink(u) &&
            (std::string_view(b->Type->ID)=="GAAIRC" || std::string_view(b->Type->ID)=="GAHPAD")) {
            healBy(u,std::max(1,UnitHealth::read(u).maximum/100));break;
        }
    }
    if(state.weakenedUntil>now) stats.firepowerBP=stats.firepowerBP*8/10;
    if(state.reinforcement==1 && !u->HasParachute) {
        state.reinforcement=2;
        bool vehicle=u->WhatAmI()==AbstractType::Unit;
        if(a.has(vehicle?"HX_US_ABN_11":"HX_US_ABN_10"))
            addStatus(u,seatOf(u->Owner),"vulnerable",vehicle?8000:8500,120);
        if(!vehicle && a.has("HX_US_ABN_20")) {state.shield=state.shieldMax=100;state.immune=now+120;}
    }
    if(state.immune>now) stats.speedBP=std::max(10000,stats.speedBP);
    if(state.paintEnd>now) {
        if(state.painted && now-state.paintStart<150 && u->CloakState==CloakState::Cloaked) u->Uncloak(false);
        if(state.weakened) stats.firepowerBP=stats.firepowerBP*8/10;
    }
    if(id=="PANTHER" && a.has("HX_EU_INF_21") && (!state.shieldInitialized || now>=state.regen)) {
        state.shield=state.shieldMax=150;state.shieldInitialized=true;
    }
    if(id=="PANTHER" && state.factoryBorn && a.has("HX_EU_INF_22")) {
        u->PrimaryFacing.SetROT(6);
        state.campaign=true;
        stats.speedFlat+=2;
        stats.visionBonus+=2;
        if(now%std::max(1,RulesClass::Instance->SelfHealUnitFrames)==0) healBy(u,1);
    } else if(state.campaign) {u->PrimaryFacing.SetROT(4);state.campaign=false;}
    if(id=="SNIPE" && a.has("HX_EU_INF_10")) {
        const int delay=state.sniperMag.tick(now);
        if(delay>=0) u->RearmTimer.Start(std::max(1,delay));
    } else if(state.sniperMag.rounds!=hex::runtime::SniperMagazine::capacity || state.sniperMag.refillAt!=0 || state.sniperMag.emptyPhase) {
        state.sniperMag.reset();
    }
    if(id=="CHRTNK" && a.has("HX_EU_ARM_02") && (now+u->UniqueID)%10==0 &&
       hex::runtime::mingweiAutoAcquireMission(int(u->CurrentMission)) &&
       !u->TemporalImUsing && !u->IsUnderEMP()) {
        TechnoClass* best=nullptr;
        for(auto* t:TechnoClass::Array) {
            if(!usable(t) || !opponents(u->Owner,t->Owner) || !t->GetTechnoType()->LegalTarget ||
               !u->IsCloseEnough(t,0) || !t->IsClearlyVisibleTo(u->Owner)) continue;
            auto error=u->GetFireError(t,0,false);
            if(error!=FireError::OK && error!=FireError::FACING && error!=FireError::ROTATING && error!=FireError::REARM) continue;
            auto rank=[u](auto* target){return std::tuple{-target->GetTechnoType()->Cost,u->DistanceFrom(target),target->UniqueID};};
            if(!best || rank(t)<rank(best)) best=t;
        }
        if(best && best!=u->Target) u->SetTarget(best);
    }
    if(state.boostEnd>now) {
        stats.speedBP=std::max(10000,stats.speedBP);
        if(now>=state.boostNativeEnd) stats.speedBP=stats.speedBP*3/2;
    }
    if(state.glacialEnd>now) {
        if(state.glacialTier==3) stats.firepowerBP+=2500;
    } else if(state.glacialEnd) {
        state.glacialEnd=0;
        state.immune=now+75;
    }
    auto* primaryBeam=id=="CLEG" ? hex::runtime::findBeamByPointer(TemporalClass::Array,u->TemporalImUsing) : nullptr;
    if(auto* locked=primaryBeam ? hex::runtime::registeredPointer(TechnoClass::Array,primaryBeam->Target) : nullptr) {
        auto* beam=primaryBeam;
        const auto target=locked->UniqueID;
        if(state.secondaryTarget==target && a.has("HX_A_CHR_22") && beam->WarpRemaining>0) {
            beam->WarpRemaining=std::max(1,beam->WarpRemaining-state.secondaryProgress/2);
            state.secondaryProgress=0;state.secondaryTarget=0;
        }
        if(state.erasing!=target || state.warp<beam->WarpRemaining) {
            state.erasing=target;
            state.warp=beam->WarpRemaining;
            state.fraction=0;
        }
        const int boost=hex::runtime::eraseBoost(a.has("HX_A_CHR_11"),a.has("HX_A_CHR_22"));
        if(beam->WarpRemaining>0 && boost) {
            state.fraction+=(state.warp-beam->WarpRemaining)*boost;
            beam->WarpRemaining=std::max(1,beam->WarpRemaining-state.fraction/100);
            state.fraction%=100;
        }
        state.warp=beam->WarpRemaining;
    } else state.erasing=0;
    if((id=="ABRM" && a.has("HX_US_ARM_21")) || (id=="ARMR" && a.has("HX_PA_INF_20"))) {
        auto hp=UnitHealth::read(u);
        if(!state.rescued && hp.current>0 && hp.current*4<hp.maximum) {
            state.rescued=true;
            healBy(u,std::max(1,hp.maximum/4));
        }
    }
    if(id=="BFRT" && a.has("HX_PA_ARM_20")) {
        const auto& regen=gCatalog->at("HX_PA_ARM_20").base;
        if(regen.v2>0 && now%regen.v2==0 && regen.v1>0)
            healBy(u,std::max(1,int(1LL*UnitHealth::read(u).maximum*regen.v1/10000)));
    }
    if(id=="BASS") {
        if(now<a.mercuryUntil && a.has("HX_US_ARM_23")) stats.firepowerBP+=4000;
        else if((now<a.painterUntil || now+150<a.mercuryUntil) && a.has("HX_US_ARM_12")) stats.firepowerBP+=2500;
        else if(now+150<a.mercuryUntil && a.has("HX_US_ARM_03")) stats.firepowerBP+=1500;
    }
    if(id=="THOR" && closeTo(u,"GAROD",10)) {
        if(a.has("HX_EU_ARM_03")) stats.firepowerBP=stats.firepowerBP*135/125;
        if(a.has("HX_EU_ARM_23")) stats.firepowerBP+=2500;
    }
    if(a.has("HX_EU_DEF_01") && type->WhatAmI()==AbstractType::BuildingType &&
       (categoryOf(type)==hex::Category::Defense || isTower(id) || id=="ATESLA" || id=="NASAM") && id!="GASTAS") {
        const int tier=domeTier(a);
        const auto pos=CellClass::Coord2Cell(u->GetCenterCoords());
        bool covered=false,inner=false;
        for(auto* b:u->Owner->Buildings) {
            if(!operational(b) || b->Deactivated || std::string_view(b->Type->ID)!="GASTAS") continue;
            const auto p=CellClass::Coord2Cell(b->GetCenterCoords());
            covered|=hex::runtime::domeRange(pos.X-p.X,pos.Y-p.Y,tier);
            inner|=hex::runtime::domeRange(pos.X-p.X,pos.Y-p.Y,0);
        }
        if(covered) stats.firepowerBP=stats.firepowerBP*(150+20*tier)/(inner?150:100);
    }
    if(id=="KTNK" && a.has("HX_PA_ART_02")) stats.speedBP=std::max(10000,stats.speedBP);
    if(id=="JUMPJET" && now<a.airUntil) stats.firepowerBP+=2000;
    if(u->WhatAmI()==AbstractType::Aircraft && now<a.airUntil) stats.firepowerBP+=2000;
    if(isTower(id) && a.has("HX_EU_DEF_21")) {
        // Allow native target acquisition and decloak before the first shot.
        if(hex::runtime::holdTowerVisible(u->Target!=nullptr,state.revealUntil,now)) {
            if(state.cloakGranted) {u->Cloakable=false;state.cloakGranted=false;}
            if(u->CloakState==CloakState::Cloaked || u->CloakState==CloakState::Cloaking) u->Uncloak(false);
            u->CloakDelayTimer.Start(std::max(2,int(state.revealUntil-now)));
        } else if(!u->IsUnderEMP() && !u->Cloakable) {
            u->Cloakable=true; state.cloakGranted=true;
        }
    } else if(state.cloakGranted) {
        u->Cloakable=false; state.cloakGranted=false; u->Uncloak(false);
    }

}
static int alliedDamage(TechnoClass* from,TechnoClass* to,int damage,WarheadTypeClass* wh) {
    const auto& d=alliedFor(to->Owner);
    const std::string_view victim=to->GetTechnoType()->ID;
    if(victim=="CLEG" && d.has("HX_A_CHR_02") && to->TemporalImUsing && to->TemporalImUsing->Target)
        damage=damage*80/100;
    if(victim=="THOR" && d.has("HX_EU_ARM_12") && closeTo(to,"GAROD",10)) damage=damage*90/100;
    if(from && from->Owner && from->GetTechnoType() && opponents(from->Owner,to->Owner)) {
        const std::string_view id=from->GetTechnoType()->ID;
        const auto& a=alliedFor(from->Owner);
        int bonus=0;
        if(id=="GAMERC" && wh && std::string_view(wh->ID)=="MercuryStrikeWH" && a.has("HX_US_SAT_10")) bonus+=25;
        if(hex::runtime::airTrainingFlier(id) && to->IsInAir() && a.has("HX_A_AIR_01")) bonus+=15;
        const auto mit=gUnitMods.find(from->UniqueID);
        const bool factoryPaladin=mit!=gUnitMods.end() && mit->second.factoryBorn;
        if(factoryPaladin && id=="PANTHER" && a.has("HX_EU_INF_22") && wh && std::string_view(wh->ID).find("JAGDWH")==0)
            damage=damage*300/180;
        if(gDriver && isIFV(id) && wh) {
            const auto pit=passengerShotUntil.find({from->UniqueID,wh});
            if(pit!=passengerShotUntil.end() && pit->second>=gDriver->current().frame())
                bonus+=hex::runtime::ifvPassengerDamageBonus(a.has("HX_A_IFV_02"),a.has("HX_A_IFV_11"),a.has("HX_A_IFV_20"));
        }
        if(d.has("HX_A_AIR_20") && to->IsInAir() && gCatalog->at("HX_A_AIR_20").target.matches(std::string(victim),{})) {
            for(int i=0;i<2;++i) {
                auto* mount=from->GetWeapon(i);
                if(mount && mount->WeaponType && mount->WeaponType->Projectile && mount->WeaponType->Projectile->AA) {
                    damage=damage*75/100;break;
                }
            }
        }
        if(id=="KTNK" && a.has("HX_PA_ART_11") && effectModsFor(to->UniqueID).speedBP<10000) bonus+=25;
        if(id=="ABRM" && a.has("HX_US_ARM_21") && wh && std::string_view(wh->ID).find("AbramsCannon")==0) bonus+=25;
        const bool twinLaser=id=="ABRM" && a.has("HX_US_ARM_20") && wh && std::string_view(wh->ID)=="AbramsLaserWH";
        if(twinLaser) bonus+=20;
        if(to->IsInAir()) {
            if(id=="JUMPJET") bonus+=(a.has("HX_A_AIR_03")?15:0)+(a.has("HX_A_AIR_11")?20:0);
            if(id=="ARMR" && a.has("HX_PA_INF_20")) bonus+=25;
            if(isIFV(id) && a.has("HX_A_IFV_11")) bonus+=20;
            if((id=="AERO" || id=="AERO2") && a.has("HX_US_ARM_22")) bonus+=30;
            if(id=="AERO2" && a.has("HX_US_ARM_24")) damage=int(std::int64_t(damage)*60*135/(70*100));
        }
        if(bonus) damage=int(std::int64_t(damage)*(100+bonus)/100);
        if(twinLaser && to->WhatAmI()==AbstractType::Unit) {
            const int bp=gCatalog->at("HX_US_ARM_20").base.v1;
            damage=hex::runtime::laserTargetDamage(damage,true,bp>0?bp:2500);
        }
    }
    return std::max(1,damage);
}
// Defer until after the aircraft has spent the shot. Multiple kills from one
// missile cannot overfill the single-ammo magazine.
static std::set<hex::Key> eagleReloads;
static void queueEagleReload(void* killer,void* victim) {
    auto* k=static_cast<TechnoClass*>(killer);
    auto* v=static_cast<TechnoClass*>(victim);
    if(gState!=State::Active || !gDriver || (gOnline && !gSync.ready()) ||
       !k || !v || !k->Owner || !v->Owner || k->WhatAmI()!=AbstractType::Aircraft ||
       !k->GetTechnoType() || std::string_view(k->GetTechnoType()->ID)!="BEAG" ||
       !opponents(k->Owner,v->Owner) || !alliedFor(k->Owner).has("HX_PA_CRYO_12")) return;
    eagleReloads.insert(k->UniqueID);
}
static void reloadEagles() {
    for(auto key:eagleReloads) if(auto* u=findLive(key)) {
        auto* type=u->GetTechnoType();
        if(std::string_view(type->ID)!="BEAG" || !alliedFor(u->Owner).has("HX_PA_CRYO_12")) continue;
        if(u->WhatAmI()!=AbstractType::Aircraft) continue;
        static_cast<AircraftClass*>(u)->ShouldLoseAmmo=false;
        u->Ammo=std::max(u->Ammo,type->Ammo);
        u->RearmTimer.Start(0);
        u->ReloadTimer.Start(0);
        cardFlash(u->GetMapCoords(),"CRYOD2");
        log("eagle reload id="+std::to_string(key)+" ammo="+std::to_string(u->Ammo));
    }
    eagleReloads.clear();
}
static void alliedKill(TechnoClass* k,TechnoClass* v) {
    if(!k || !k->GetTechnoType() || !opponents(k->Owner,v->Owner)) return;
    auto& a=alliedSeats[seatOf(k->Owner)];
    const auto now=gDriver->current().frame();
    const std::string_view id=k->GetTechnoType()->ID;
    if(v->IsInAir() || v->WhatAmI()==AbstractType::Aircraft) {
        if(a.has("HX_US_ARM_11")) a.skyUntil=now+75;
        if(a.has("HX_A_AIR_20")) a.airUntil=now+75;
        if((id=="AERO" || id=="AERO2") && a.has("HX_US_ARM_22")) k->RearmTimer.Start(0);
    }
    if(id=="BEAG") queueEagleReload(k,v);
    if(id=="SNIPE" && a.has("HX_EU_INF_10")) {
        auto& mag=gUnitMods[k->UniqueID].sniperMag;
        if(mag.onKill(now) && k->RearmTimer.GetTimeLeft()>hex::runtime::SniperMagazine::burstFrames)
            k->RearmTimer.Start(hex::runtime::SniperMagazine::burstFrames);
    }
}
