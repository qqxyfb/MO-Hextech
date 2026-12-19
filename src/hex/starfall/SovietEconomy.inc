// Production licenses are rechecked when a factory is lost, captured or rebuilt.
static void updateSovietHouses() {
    for(int h=0;h<int(gHouses.size());++h) {
        if(gDriver->current().view(hex::House(h)).faction!="Soviet") continue;
        auto* owner=gHouses[h];
        auto& state=sovietHouses[h];
        const auto& a=alliedSeats[h];
        const bool flood=a.has("HX_S_INF_03"), converter=a.has("HX_S_NUK_02"), guard=a.has("HX_S_DEF_02");
        int licenses=0,bit=1;
        for(const char* id:{"NANRCT","CYBO","REZNOV","KRUKOV","GOTTER"}) {
            const std::string_view model=id;
            const bool unlocked=a.has(model=="NANRCT"?"HX_S_NUK_01":model=="CYBO"?"HX_S_CYB_01":
                                      model=="GOTTER"?"HX_S_AIR_01":"HX_USR_HERO_01");
            auto* type=unlocked?TechnoTypeClass::Find(id):nullptr;
            if(type && cardLicense(h,type) && !(flood && type->WhatAmI()==AbstractType::InfantryType)) {
                licenses|=bit;
                if(!(state.licenses&bit)) {
                    const auto kind=type->WhatAmI();
                    const int index=kind==AbstractType::UnitType ? UnitTypeClass::Array.FindItemIndex(static_cast<UnitTypeClass*>(type)) :
                        kind==AbstractType::BuildingType ? BuildingTypeClass::Array.FindItemIndex(static_cast<BuildingTypeClass*>(type)) :
                        InfantryTypeClass::Array.FindItemIndex(static_cast<InfantryTypeClass*>(type));
                    // Mission infantry have no Owner in rulesmo. OwnerFlags is factory
                    // compatibility only. Admission still checks card and prerequisites per seat.
                    if(kind==AbstractType::InfantryType || kind==AbstractType::UnitType) {
                        if(auto* factory=BuildingTypeClass::Find(kind==AbstractType::UnitType?"NAWEAP":"NAHAND"))
                            type->OwnerFlags|=factory->OwnerFlags;
                    }
                    if(owner->IsCurrentPlayer() && index>=0 && SidebarClass::Instance.AddCameo(kind,index))
                        SidebarClass::Instance.RepaintSidebar(1);
                }
            }
            bit<<=1;
        }
        if(state.licenses!=licenses || state.flood!=flood || state.converter!=converter || state.guard!=guard) {
            state.licenses=licenses;state.flood=flood;state.converter=converter;state.guard=guard;
            owner->RecheckTechTree=owner->RecheckPower=true;
            Research::Detail::installBuildLimitChecks();
        }
        if(converter && owner->HasLowPower()) for(auto* sw:owner->Supers) {
            if(!sw || !sw->Type || !sw->IsPresent || !sw->IsSuspended) continue;
            const auto& ids=gCatalog->at("HX_S_NUK_02").powerIds;
            if(std::find(ids.begin(),ids.end(),sw->Type->ID)!=ids.end()) sw->SetOnHold(false);
        }
        if(!a.has("HX_S_ECO_01") || state.divided) continue;
        state.divided=true;
        long long total=0;
        int alive=0,ordinal=0;
        for(auto* p:gHouses) if(!p->Defeated) {total+=p->Available_Money();++alive;}
        for(auto* p:gHouses) if(!p->Defeated) {
            int delta=hex::soviet::sharedFunds(total,alive,ordinal++)-p->Available_Money();
            if(delta>0) p->GiveMoney(delta);
            if(delta<0) p->TakeMoney(-delta);
        }
    }
}
