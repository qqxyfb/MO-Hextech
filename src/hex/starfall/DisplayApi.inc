// Called from the local UI thread. Never sync a pool from a paint callback.
static int32_t __cdecl displayHealth(void* object,hxdisplay::Health* out) noexcept {
    if(!object || !out || gState!=State::Active || !gDriver) return 0;
    auto* unit=static_cast<TechnoClass*>(object);
    const auto* pool=UnitHealth::find(unit->UniqueID);
    if(!pool || unit->Health<=0) return 0;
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
        const int bp=timeFactor(type,session.query(gLocal,hex::Category::Defense).buildTimeBP,
            session.query(gLocal,hex::Category::Production).buildTimeBP);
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
extern "C" __declspec(dllexport) const hxdisplay::Api* __cdecl HX_GetDisplayApiV1() noexcept {
    static constexpr hxdisplay::Api api{1,sizeof(hxdisplay::Api),displayHealth,displaySeconds,displayDrain,displayTypedDrain};
    return &api;
}
