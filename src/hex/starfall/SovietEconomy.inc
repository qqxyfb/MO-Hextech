// HX_S_INF_03 leaves only conscripts trainable. The native tech tree still
// lists every infantry cameo (greyed out), so prune the local player's
// infantry tab down to the conscript entry. Queued orders keep their cameo
// until the active factory finishes it.
static void pruneFloodCameos() {
    auto* e2=InfantryTypeClass::Find("E2");
    if(!e2) return;
    const int e2Index=InfantryTypeClass::Array.FindItemIndex(e2);
    const int tabIndex=SidebarClass::GetObjectTabIdx(AbstractType::InfantryType,e2Index,0);
    if(tabIndex<0 || tabIndex>=4) return;
    auto& strip=SidebarClass::Instance.Tabs[tabIndex];
    int out=0;bool changed=false;
    for(int i=0;i<strip.CameoCount;++i) {
        const auto& cameo=strip.Cameos[i];
        if(cameo.ItemType==AbstractType::InfantryType && cameo.ItemIndex!=e2Index && !cameo.CurrentFactory) {
            changed=true;continue;
        }
        if(out!=i) strip.Cameos[out]=cameo;
        ++out;
    }
    if(!changed) return;
    for(int i=out;i<strip.CameoCount;++i) strip.Cameos[i]=BuildType{};
    strip.CameoCount=out;
    strip.NeedsRedraw=true;
    SidebarClass::Instance.SidebarNeedsRedraw=true;
    SidebarClass::Instance.RepaintSidebar(tabIndex);
}
// Production licenses are rechecked when a factory is lost, captured or rebuilt.
static void updateSovietHouses() {
    for(int h=0;h<int(gHouses.size());++h) {
        if(gDriver->current().view(hex::House(h)).faction!="Soviet") continue;
        auto* owner=gHouses[h];
        syncSilos(h);
        auto& state=sovietHouses[h];
        const auto& a=alliedSeats[h];
        const bool flood=a.has("HX_S_INF_03"), converter=a.has("HX_S_NUK_02"), guard=a.has("HX_S_DEF_02");
        // Do this before walking TechnoClass::Array. KickOutUnit can grow the array.
        if(flood && state.pendingConscripts && gDriver->current().frame()%10==0) {
            for(auto* b:owner->Buildings) {
                if(!operational(b) || b->Deactivated || b->Type->Factory!=AbstractType::InfantryType) continue;
                auto* type=InfantryTypeClass::Find("E2");
                auto* recruit=type?static_cast<TechnoClass*>(type->CreateObject(owner)):nullptr;
                if(!recruit) break;
                recruit->Veterancy.SetElite();
                if(b->KickOutUnit(recruit,CellStruct::Empty)==KickOutResult::Succeeded) {
                    recruit->Veterancy.SetElite();
                    gUnitMods[recruit->UniqueID].soviet.conscriptGift=true;
                    --state.pendingConscripts;
                } else recruit->UnInit();
                break;
            }
        }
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
        if(flood && owner->IsCurrentPlayer()) pruneFloodCameos();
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
