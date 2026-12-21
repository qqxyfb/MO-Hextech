namespace GuardLifecycleCheck {
constexpr CellStruct sites[]={{73,76},{61,74},{61,78},{61,82}};
DWORD ids[4]={};
FootClass* guard(BuildingClass* post) {
    if(post->SpawnManager) return post->SpawnManager->SpawnedNodes[0]->Unit;
    auto it=GroundGuards::slots.find(post->UniqueID);
    if(it==GroundGuards::slots.end() || !it->second.child) return nullptr;
    TargetClass ref;
    ref.m_ID=it->second.child;
    ref.m_RTTI=static_cast<unsigned char>(AbstractType::Abstract);
    return ref.As_Foot();
}
bool tick(int frame,HouseClass* house) {
    if(frame==1) {
        placeBuilding("GAPILL",sites[1],house);
        check(GuardPoints::set(placeBuilding("ASGNDPOST",sites[2],house),{58,78}),"vehicle station");
        check(GuardPoints::set(placeBuilding("ASINFPOST",sites[3],house),{61,85}),"infantry station");
    }
    if(frame==64) for(int pass=0;pass<2;++pass) {
        auto next=pass==0?HouseClass::FindNeutral():house;
        for(int i=0;i<4;++i) {
            auto post=outpost(sites[i]);
            auto unit=post?guard(post):nullptr;
            check(unit && UnitHealth::alive(unit),"live guard before capture");
            if(pass==0) {
                ids[i]=unit->UniqueID;
                if(i<2) check(unit->InLimbo==(i==1),"expected flight state");
            }
            check(post->SetOwningHouse(next,false) && guard(post)==unit && unit->UniqueID==ids[i] &&
                  unit->Owner==next && (i>=2 || unit->SpawnOwner==post),"capture retains guard identity");
        }
        if(pass==1) check(true,"guard capture round trip");
    }
    if(frame==66) for(int i=0;i<4;++i) {
        auto post=outpost(sites[i]);
        auto unit=post?guard(post):nullptr;
        check(unit && unit->UniqueID==ids[i] && UnitHealth::alive(unit),"original guard alive at sale");
        post->Sell(-1);
    }
    if(frame<220) return false;
    for(int i=0;i<4;++i) {
        check(!outpost(sites[i]),"building sold");
        for(auto unit:TechnoClass::Array)
            if(unit && unit->UniqueID==ids[i]) check(!UnitHealth::alive(unit) || unit->IsCrashing,"guard destroyed");
    }
    check(true,"sale clears flying parked vehicle and infantry guards");
    return true;
}
}
