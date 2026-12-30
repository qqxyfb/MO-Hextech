// Called from the local UI thread. Never sync a pool from a paint callback.
static int32_t __cdecl displayHealth(void* object,hxdisplay::Health* out) noexcept {
    if(!object || !out || gState!=State::Active || !gDriver) return 0;
    auto* unit=static_cast<TechnoClass*>(object);
    const auto* pool=UnitHealth::find(unit->UniqueID);
    if(!pool || unit->Health<=0 || hideHealth(unit)) return 0;
    *out={pool->current,pool->maximum,pool->base};
    if(traceEnabled && gDisplaySamples<12 &&
       (gLastDisplay.current!=out->current || gLastDisplay.maximum!=out->maximum)) {
        ++gDisplaySamples;
        gLastDisplay=*out;
        try {
            log("display health id="+std::to_string(unit->UniqueID)+" current="+std::to_string(out->current)+
                " max="+std::to_string(out->maximum)+" base="+std::to_string(out->base));
        } catch(...) {}
    }
    return 1;
}

static int32_t __cdecl displaySeconds(void* object,int32_t frames) noexcept {
    if(!object || frames<=0 || gState!=State::Active || !gDriver) return -1;
    try {
        const auto& session=gDriver->current();
        auto* type=static_cast<TechnoTypeClass*>(object);
        if(const int fixed=cardFixedFrames(int(gLocal),type);fixed>0) return fixed/hex::TicksPerSecond;
        if(std::string_view(type->ID)=="HEPH" && alliedSeats[gLocal].has("HX_EH_HADES_01"))
            return hex::runtime::scaledFixedBudget(ep("HX_EH_HADES_01").v2,aceMultiFactoryBP(int(gLocal),type))/hex::TicksPerSecond;
        const int bp=timeFactor(type,session.query(gLocal,hex::Category::Defense).buildTimeBP,
            session.query(gLocal,hex::Category::Production).buildTimeBP);
        if(const int base=heroBaseFrames(int(gLocal),type);base>0) frames=base;
        const int seconds=hxdisplay::estimate(frames,bp);
        if(type->WhatAmI()==AbstractType::InfantryType && bp!=10000 &&
           gameCards.infantryTimes.insert(std::string(type->ID)+":"+std::to_string(bp)).second)
            log("infantry display type="+std::string(type->ID)+" frames="+std::to_string(frames)+
                " bp="+std::to_string(bp)+" seconds="+std::to_string(seconds));
        gameCards.hoverType=type;
        gameCards.hoverFrames=frames;
        if((traceEnabled && bp!=10000 && gTimeSamples<12) ||
           (gameCards.batchActive && type->WhatAmI()==AbstractType::UnitType &&
            gameCards.displayLogs<60 && (bp!=gameCards.lastBP || gameCards.lastModel!=type->ID))) {
            gameCards.lastBP=bp;
            gameCards.lastModel=type->ID;
            ++gameCards.displayLogs;
            ++gTimeSamples;
            log("display time type="+std::string(type->ID)+" frames="+std::to_string(frames)+
                " bp="+std::to_string(bp)+" seconds="+std::to_string(seconds));
        }
        return seconds;
    } catch(...) { return -1; }
}

static int32_t __cdecl displayDrain(int32_t base) noexcept {
    return gState==State::Active && gDriver ? hex::runtime::powerDrain(base,gDrainBP[gLocal]) : base;
}

static int32_t __cdecl displayTypedDrain(void* ptr,int32_t base) noexcept {
    if(gState==State::Active && gDriver && ptr &&
       hex::runtime::superIndex(static_cast<TechnoTypeClass*>(ptr)->ID)>=0)
        return hex::runtime::powerDrain(base,gSuperDrain[gLocal]);
    return displayDrain(base);
}
// The preview reads raw type data, not the targeting getter. Resolve both
// circles independently of the current target, including the native AA bonus.
static void __cdecl displayRanges(void* ptr,int32_t* ground,int32_t* air) noexcept {
    if(!ptr || !ground || !air || gState!=State::Active || !gDriver) return;
    auto* u=static_cast<TechnoClass*>(ptr);
    auto* type=u->GetTechnoType();
    if(!type || !u->Owner) return;
    const std::string_view id=type->ID;
    const int seat=seatOf(u->Owner);
    const auto& cards=alliedFor(u->Owner);
    bool foehn=(id=="KNIGHT" && cards.has("HX_F_V1C_02")) ||
        ((id=="BANE" || id=="BANE_N") &&
         (cards.has("HX_FL_V1C_03") || cards.has("HX_FL_V1R_03") || cards.has("HX_F_V1C_15")));
    bool hades=id=="HEPH" && cards.has("HX_EH_HADES_01");
    const auto mit=gUnitMods.find(u->UniqueID);
    bool paladin=id=="PANTHER" && cards.has("HX_EU_INF_22") && mit!=gUnitMods.end() && mit->second.factoryBorn;
    if(id=="EUREKA" && cards.has("HX_FC_V1P_10")) {
        if(auto* gun=eurekaCannon())
            *ground=adjustWeaponRange(u,gun->Range,gun,0);
        return; // FTankCannon is ground-only.
    }
    const bool t4Range=(id=="QUICK" && cards.has("HX_A_T4_01")) || (id=="RAMW" && cards.has("HX_F_V1P_17"));
    int rangeAdd=0;
    if(seat>=0 && seat<int(gHouses.size()) && gHouses[seat]->Type && (t4Range || gHouses[seat]->Type->SideIndex==2))
        rangeAdd=gDriver->current().weapon(hex::House(seat),std::string(id),hex::productTraits(categoryOf(type),productTags(seat,type))).rangeAdd;
    rangeAdd+=drakuvPassengerRange(u);
    if(!foehn && !hades && !paladin && !t4Range && rangeAdd==0) return;
    if(hades) { *ground=*air=ep("HX_EH_HADES_01").v3*256; return; }
    auto read=[&](int slot,int targetAir,int32_t& result) {
        auto* gun=type->GetWeapon(slot,u->Veterancy.IsElite()).WeaponType;
        if(!gun || gun->Range<=0) return;
        const int baseRange=paladin?hex::runtime::paladinCampaignRange(gun->Range):gun->Range;
        const int base=rangeAdd==0?baseRange:
            int(std::clamp<std::int64_t>(std::int64_t(baseRange)+std::int64_t(rangeAdd)*256,1,INT_MAX/2));
        result=base+foehnRange(u,id,gun->Range,cards,gun,targetAir)+(targetAir?type->AirRangeBonus:0);
    };
    read(0,0,*ground);
    if(id=="RAMW") *air=0;
    else if(id!="BANE_N") read(id=="KNIGHT"?1:0,1,*air);
}
static void __cdecl displayRangeDetails(void* ptr,int32_t* minimum,int32_t* passengers) noexcept {
    auto* u=static_cast<TechnoClass*>(ptr);
    if(!minimum || !passengers || !usable(u) || gState!=State::Active || !gDriver) return;
    *minimum=minimumRange(u,*minimum);
    const bool quick=quickCarrier(u);
    if(!quick && !drakuvCarrierEligible(u)) return;
    int left=std::clamp(u->Passengers.NumPassengers,0,64);
    for(auto* foot=u->Passengers.FirstPassenger;foot && left-->0;foot=static_cast<FootClass*>(foot->NextObject)) {
        if(foot->Transporter!=u || !foot->GetTechnoType() || foot->Owner!=u->Owner ||
           !foot->IsAlive || foot->WhatAmI()!=AbstractType::Infantry) continue;
        for(int i=0;i<2;++i) if(auto* w=passengerGun(foot,i,quick)) {
            const int extra=quick || foot->InOpenToppedTransport?0:drakuvRangeParam()*256;
            *passengers=std::max(int(*passengers),adjustWeaponRange(foot,w->Range,w,0)+extra);
        }
    }
}
static int32_t __cdecl displayShield(void* object,int32_t* protection) noexcept {
    if(protection) *protection=0;
    if(!object || gState!=State::Active || !gDriver) return 0;
    auto* unit=static_cast<TechnoClass*>(object);
    if(!unit->IsAlive || unit->Health<=0) return 0;
    if(protection) *protection=std::max(0,unit->IronCurtainTimer.GetTimeLeft());
    auto it=gUnitMods.find(unit->UniqueID);
    if(it==gUnitMods.end()) return 0;
    const auto& m=it->second;
    return m.shield+m.foehn.shields.total()+m.epsilon.shields.total()+m.infil.capShield.total(gDriver->current().frame());
}
static int32_t __cdecl displayShieldBlocks(void* object) noexcept {
    if(!object || gState!=State::Active || !gDriver) return 0;
    auto* unit=static_cast<TechnoClass*>(object);
    if(!unit->IsAlive || unit->Health<=0) return 0;
    auto it=gUnitMods.find(unit->UniqueID);
    if(it==gUnitMods.end()) return 0;
    return it->second.infil.psiShield.layers(gDriver->current().frame());
}
static int32_t __cdecl displaySupport(void* ptr,int32_t amount,int32_t* left) noexcept {
    auto* type=static_cast<SuperWeaponTypeClass*>(ptr);
    if(!type || !gDriver || gState!=State::Active || gLocal>=gHouses.size()) return amount;
    if(left && std::string_view(type->ID)=="HXReverseSync" && alliedSeats[gLocal].has("HX_F_V1P_02")) {
        const auto& cd=gDriver->current().view(gLocal).skillReady;
        const auto it=cd.find("HX_F_V1P_02");
        *left=it==cd.end()?0:std::max(0,int(it->second-gDriver->current().frame()));
        return 0;
    }
    return supportAmount(type,HouseClass::CurrentPlayer,amount);
}
static int32_t __cdecl displayHealthVisible(void* object) noexcept {
    if(!object || gState!=State::Active || !gDriver) return 1;
    auto* unit=static_cast<TechnoClass*>(object);
    if(!unit || !unit->Owner || !unit->GetTechnoType() || unit->Health<=0) return 1;
    return hideHealth(unit)?0:1;
}
static int32_t __cdecl displayFieldRadius(void* object) noexcept {
    if(!object || gState!=State::Active || !gDriver) return 0;
    try {
        auto* u=static_cast<TechnoClass*>(object);
        if(!u->GetTechnoType()) return 0;
        const std::string_view id=u->GetTechnoType()->ID;
        const bool haze=id=="YAQUAD";
        if(id!="YARIFT" && !haze) return 0;
        auto* wh=WarheadTypeClass::Find(haze?"StealthHazequadWH":"StealthGeneratorWH");
        int base=wh?int(wh->CellSpread+0.5f):(haze?7:9);
        const int h=seatOf(u->Owner);
        if(h>=0 && alliedSeats[h].has("HX_E_STL_01")) base+=ep("HX_E_STL_01").v1;
        return base;
    } catch(...) { return 0; }
}
static int32_t __cdecl displayBuildLimit(void* house,void* type,int32_t native) noexcept {
    try { return HexRuntime::buildLimit(house,type,native); }
    catch(...) { return native; }
}
extern "C" __declspec(dllexport) const hxdisplay::Api* __cdecl HX_GetDisplayApiV1() noexcept {
    static constexpr hxdisplay::Api api{1,sizeof(hxdisplay::Api),displayHealth,displaySeconds,displayDrain,displayTypedDrain,displayRanges,displayShield,displaySupport,displayHealthVisible,displayFieldRadius,displayBuildLimit,displayShieldBlocks,displayRangeDetails};
    return &api;
}
