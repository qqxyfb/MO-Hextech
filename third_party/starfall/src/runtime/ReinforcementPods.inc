bool reinforcementPodTeam(const TeamTypeClass* team) {
    if(!team || team->Droppod) return false;
    const auto pods=mapRules.find("starfall.droppodteams");
    return pods!=mapRules.end() &&
        std::any_of(pods->second.entries.begin(),pods->second.entries.end(),
            [team](const auto& entry){
                return !_stricmp(entry.first.c_str(),team->ID);
            });
}

std::map<TechnoTypeClass*,string> reinforcementPodImages;
SHPStruct* reinforcementPodImage(TechnoTypeClass* type) {
    auto [entry,added]=reinforcementPodImages.try_emplace(type);
    if(added) {
        entry->second=lower(TypeRecipes::iniField(type,"DropPod.AirImage").value_or("pod.shp"));
        if(!entry->second.ends_with(".shp")) entry->second+=".shp";
    }
    auto image=pickupImage(entry->second);
    return image && image->Frames>0?image:pickupImage("pod.shp");
}

using PodProcess=bool(__stdcall*)(ILocomotion*);
PodProcess originalPodProcess=nullptr;

bool __stdcall processReinforcementPod(ILocomotion* locomotor) {
    auto unit=static_cast<DropPodLocomotionClass*>(locomotor)->LinkedTo;
    auto team=unit?unit->Team:nullptr;
    if(!team || unit->GetHeight()>0 || !reinforcementPodTeam(team->Type)) return originalPodProcess(locomotor);

    // Native touchdown briefly puts the member in limbo and unlinks its team.
    auto owner=unit->Owner;
    const auto result=originalPodProcess(locomotor);
    if(std::find(FootClass::Array.begin(),FootClass::Array.end(),unit)!=FootClass::Array.end() &&
       std::find(TeamClass::Array.begin(),TeamClass::Array.end(),team)!=TeamClass::Array.end() &&
       alive(unit) && unit->Owner==owner && unit->IsOnMap && !unit->InLimbo && !unit->Team)
        team->AddMember(unit,true);
    return result;
}

bool installReinforcementPodProcess() {
    if(originalPodProcess) return true;
    auto slot=reinterpret_cast<PodProcess*>(DropPodLocomotionClass::ILocoVTable+0x40);
    DWORD protection=0;
    if(!VirtualProtect(slot,sizeof(*slot),PAGE_READWRITE,&protection)) return false;
    originalPodProcess=*slot;
    *slot=processReinforcementPod;
    VirtualProtect(slot,sizeof(*slot),protection,&protection);
    return true;
}

bool launchReinforcementPod(FootClass* unit,CellStruct center) {
    if(!unit->Locomotor || !installReinforcementPodProcess()) return false;
    auto& map=MapClass::Instance;
    if(!map.IsWithinUsableArea(center,false)) return false;
    const auto type=unit->GetTechnoType();
    vector<CellStruct> reserved;
    for(auto other:FootClass::Array) {
        if(!other || !other->IsOnMap || other->InLimbo) continue;
        if(auto pod=locomotion_cast<DropPodLocomotionClass*>(other->Locomotor))
            reserved.push_back(CellClass::Coord2Cell(pod->DestinationCoords));
    }
    ILocomotionPtr pod;
    const ILocomotionPtr original=unit->Locomotor;
    for(int radius=0;radius<=4;++radius) for(int y=-radius;y<=radius;++y) for(int x=-radius;x<=radius;++x) {
        if(std::max(std::abs(x),std::abs(y))!=radius) continue;
        const CellStruct site{short(center.X+x),short(center.Y+y)};
        auto cell=map.TryGetCellAt(site);
        if(!cell || !map.IsWithinUsableArea(site,false) || cell->ContainsBridge() ||
           !cell->IsClearToMove(type->SpeedType,false,false,-1,type->MovementZone,-1,false) ||
           std::find(reserved.begin(),reserved.end(),site)!=reserved.end()) continue;
        if(!pod) {
            ILocomotion* created=nullptr;
            if(FAILED(LocomotionClass::CreateInstance(&created,&LocomotionClass::CLSIDs::Droppod,nullptr,CLSCTX_INPROC_SERVER)) || !created)
                return false;
            pod.Attach(created);
            if(FAILED(pod->Link_To_Object(unit))) return false;
            IPiggyback* borrowed=nullptr;
            if(FAILED(pod->QueryInterface(__uuidof(IPiggyback),reinterpret_cast<void**>(&borrowed)))) return false;
            const auto result=borrowed->Begin_Piggyback(original);
            borrowed->Release();
            if(FAILED(result)) return false;
            unit->Locomotor=pod;
        }
        pod->Move_To(cell->GetCoords());
        if(!unit->InLimbo) {
            // Aircraft placement can snap Z to the runway on entry.
            if(unit->WhatAmI()==AbstractType::Aircraft && unit->GetHeight()<=0)
                unit->SetHeight(RulesClass::Instance->DropPodHeight);
            return true;
        }
    }
    if(pod) unit->Locomotor=original;
    return false;
}
