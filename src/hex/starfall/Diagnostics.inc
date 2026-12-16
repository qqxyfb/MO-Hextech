// Optional, read-only game diagnostics. Keep native objects out of the log state.
struct ProductionSample {
    int first, progress, rate;
    std::string type;
};
static bool traceEnabled = false;
static int lastDrain=-1,lastPower=-1;
static std::map<int, ProductionSample> products;

static void tracePanel(const char* source) {
    if (!traceEnabled) return;
    std::ostringstream s;
    s << "panel frame=" << gFrames.last-gFrames.zero << " input=" << source
      << " visible=" << gPanel.visible << " selected=" << gPanel.selected
      << " pending=" << (gPanel.pending ? opName(gPanel.pending->op) : "-")
      << " targeting=" << gPanel.targeting << " checked=" << gPanel.choices.size()
      << " token=" << gView.token << " version=" << gView.version
      << " queue=" << gView.queued << " rerolls=" << gView.rerolls
      << " cooldown=" << gView.cooldown << " collection=" << gPanel.collection.visible
      << " seat=" << gLocal << " page=" << gPanel.collection.page
      << " picked=" << gPicked[gLocal].size() << " cards=";
    for (const auto& card : gView.cards) s << card.id << ',';
    log(s.str());
}

static void traceProduction(int frame) {
    if (!traceEnabled) return;
    const auto* local=gHouses[gLocal];
    const int low=local->HasLowPower();
    const bool powerChanged=lastPower!=low;
    if(powerChanged || local->PowerDrain!=lastDrain) {
        lastDrain=local->PowerDrain;
        lastPower=low;
        log("power frame="+std::to_string(frame)+" low="+std::to_string(low)+
            " output="+std::to_string(local->PowerOutput)+" drain="+std::to_string(local->PowerDrain));
    }
    std::set<int> active;
    for (auto* factory : FactoryClass::Array) {
        if (!factory || factory->Owner != gHouses[gLocal] || !factory->Object) continue;
        auto* object = factory->Object;
        const int id = object->UniqueID;
        active.insert(id);
        const int progress = factory->Production.Value, rate = factory->Production.Rate;
        auto it = products.find(id);
        if (it == products.end()) {
            auto* type = object->GetTechnoType();
            if (!type) continue;
            it = products.emplace(id, ProductionSample{frame,-1,-1,type->ID}).first;
        }
        auto& p = it->second;
        if (!powerChanged && p.rate == rate && p.progress/9 == progress/9 && p.progress >= 0) continue;
        p.progress = progress;
        p.rate = rate;
        std::ostringstream s;
        s << "production frame=" << frame << " type=" << p.type << " id=" << id
          << " stage=" << progress << " rate=" << rate << " elapsed=" << frame-p.first
          << " duration=" << factory->Production.Timer.TimeLeft << " remaining=" << factory->Balance
          << " suspended=" << factory->IsSuspended << " hold=" << factory->OnHold
          << " manual=" << factory->IsManual << " ticking=" << factory->Production.Timer.IsTicking()
          << " left=" << factory->Production.Timer.GetTimeLeft();
        if(progress==0) {
            auto* type=object->GetTechnoType();
            if(type && type->WhatAmI()==AbstractType::BuildingType) {
                auto* b=static_cast<BuildingTypeClass*>(type);
                s << " defense=" << hex::runtime::fortification(b->IsBaseDefense,b->Wall,b->Gate)
                  << " wall=" << b->Wall << " gate=" << b->Gate << " buildCat=" << int(b->BuildCat);
            }
        }
        s << " low=" << low << " wallet=" << factory->Owner->Available_Money();
        log(s.str());
    }
    for (auto it=products.begin(); it!=products.end();) {
        if (active.count(it->first)) { ++it; continue; }
        log("production-end frame="+std::to_string(frame)+" type="+it->second.type+
            " id="+std::to_string(it->first)+" lastStage="+std::to_string(it->second.progress));
        it=products.erase(it);
    }
}
