// Visibility is local to the current player. Sample actual terrain, not
// the presence of a card or a spy satellite owned by the engine.
struct Visibility {
    int cells=0,hidden=0,fog=0;
    void sample(CellClass* c) {
        ++cells;
        hidden+=c->IsShrouded();
        fog+=c->IsFogged();
    }
};

static Visibility terrain(int stride,bool uncover) {
    Visibility v;
    auto& map=MapClass::Instance;
    for(int y=0;y<512;y+=stride) for(int x=0;x<512;x+=stride) {
        CellStruct xy{short(x),short(y)};
        auto* cell=map.TryGetCellAt(xy);
        if(!cell || !map.IsWithinUsableArea(xy,false) || cell->GapsCoveringThisCell) continue;
        if(uncover && cell->IsShrouded()) cell->Unshroud();
        v.sample(cell);
    }
    return v;
}

static void traceVisibility(const char* kind,hex::Frame frame,const Visibility& v) {
    if(!traceEnabled) return;
    log("visibility "+std::string(kind)+" frame="+std::to_string(frame)+
        " sampled="+std::to_string(v.cells)+" shrouded="+std::to_string(v.hidden)+
        " fogged="+std::to_string(v.fog));
}

static void applyRadar(hex::Frame frame) {
    auto* house=gHouses[gLocal];
    if(house!=HouseClass::CurrentPlayer) return;
    const auto status=gDriver->current().query(gLocal,hex::Category::Other);
    if(gOnline) {
        for(hex::House h=0;h<gHouses.size();++h) if(gHouses[h]->RadarBlackoutTimer.InProgress() &&
            gDriver->current().query(h,hex::Category::Other).radarImmune) {
            gHouses[h]->RadarBlackoutTimer.Stop();
            gHouses[h]->RecheckRadar=true;
        }
    }
    if(!status.radarFull) return;
    if(gRadar.firstReveal(frame)) {
        if(traceEnabled) traceVisibility("before",frame,terrain(8,false));
        if(!gOnline) MapClass::Instance.Reveal(house);
        const auto v=terrain(1,true);
        MapClass::Instance.MarkNeedsRedraw(2);
        traceVisibility("after",frame,v);
    } else if(gRadar.probeDue(frame)) {
        const auto v=terrain(8,false);
        if(frame-gRadar.first<=32 || (frame-gRadar.first)%450==1) traceVisibility("probe",frame,v);
        // Repair widespread reshrouding, without toggling satellite power.
        if(v.cells && v.hidden*2>v.cells) {
            const auto repaired=terrain(1,true);
            MapClass::Instance.MarkNeedsRedraw(2);
            traceVisibility("repair",frame,repaired);
            if(repaired.hidden*2>repaired.cells) gRadar.next=frame+150;
        }
    }
    if(!gOnline && status.radarImmune && house->RadarBlackoutTimer.InProgress()) {
        house->RadarBlackoutTimer.Stop();
        house->RecheckRadar=true;
        if(traceEnabled) log("radar blackout stopped frame="+std::to_string(frame));
    }
}

static void refreshRecon(const ActiveRecon& spot,hex::Frame frame,bool initial) {
    if(spot.house!=int(gLocal) || gHouses[gLocal]!=HouseClass::CurrentPlayer) return;
    const CellStruct xy{short(spot.x),short(spot.y)};
    auto& map=MapClass::Instance;
    auto* cell=map.TryGetCellAt(xy);
    if(!cell) return;
    auto center=cell->GetCoordsWithBridge();
    auto region=[&](bool uncover) {
        Visibility v;
        const int r=spot.radius;
        for(int y=-r;y<=r;++y) for(int x=-r;x<=r;++x) {
            if(x*x+y*y>r*r || !inBounds(spot.x+x,spot.y+y)) continue;
            auto* c=map.TryGetCellAt(CellStruct{short(spot.x+x),short(spot.y+y)});
            if(!c || c->GapsCoveringThisCell) continue;
            if(uncover && c->IsShrouded()) c->Unshroud();
            v.sample(c);
        }
        return v;
    };
    const auto before=region(false);
    if(initial) traceVisibility("recon-before",frame,before);
    if(before.hidden || before.fog) {
        for(BYTE pass:{0,1}) map.RevealArea2(&center,spot.radius,gHouses[gLocal],0,0,0,1,pass);
        const auto after=region(true);
        if(initial) traceVisibility("recon-after",frame,after);
        if(initial || before.hidden!=after.hidden) map.MarkNeedsRedraw(2);
    } else if(initial) traceVisibility("recon-already-visible",frame,before);
}
