namespace Research::Detail::Runtime {
void clearResearchActions() {researchActionSteps.clear();}

bool compileResearchAction(const string& section) {
    const string key=lower(section);
    if(researchActionSteps.contains(key)) return true;
    Skill step{};
    step.id="@research:"+key;
    step.trigger="onresearch";
    if(step.id.size()>127 || !sectionKeys(section).contains("action")) return false;
    for(const auto& field:sectionKeys(section)) {
        if(field.starts_with("script.param.") && field.size()>13)
            step.scriptParams[field.substr(13)]=readLiteral(section,field.c_str());
        else if(!actionField(field)) return invalidField(section,field);
    }
    auto target=read(section,"Action.Target","Self");
    if(!includes({"self","target","occupants","spawned"},target) ||
       !readAction(step,section)) return false;
    const auto& action=step.actions.front();
    if(action.landFirst || action.transformAnim || includes({"delay","replaceweapon","setdamage","blockdamage"},action.action))
        return invalidField(section,"action requires a different event context");
    researchActionSteps.emplace(key,std::move(step));
    return true;
}
static bool matchingRecipient(TechnoClass* unit,HouseClass* house,const vector<string>& types) {
    return alive(unit) && unit->Owner==house && unit->IsOnMap && !unit->InLimbo &&
        matchesTarget(types,lower(unit->GetTechnoType()->ID),kind(unit),groundVehicle(unit));
}
bool hasActionTargets(HouseClass* house,const vector<string>& types) {
    for(auto unit:TechnoClass::Array) if(matchingRecipient(unit,house,types)) return true;
    return false;
}
bool executeResearchActions(int owner,const vector<string>& types,const vector<string>& actions,int maxTargets) {
    auto house=HouseClass::Array.GetItemOrDefault(owner);
    if(!house) return false;
    Objects local;
    Objects& live=activeObjects?*activeObjects:local;
    vector<DWORD> recipients;
    for(auto unit:TechnoClass::Array) if(alive(unit)) {
        live.insert_or_assign(unit->UniqueID,unit);
        if(matchingRecipient(unit,house,types)) recipients.push_back(unit->UniqueID);
    }
    std::sort(recipients.begin(),recipients.end());
    auto previous=activeObjects;
    activeObjects=&live;
    int executed=0;
    for(auto id:recipients) {
        if(maxTargets>0 && executed>=maxTargets) break;
        auto holder=findLive(live,id);
        if(!matchingRecipient(holder,house,types)) continue;
        ++executed;
        auto event=eventSnapshot("onresearch",holder,holder,nullptr,holder,0);
        for(const auto& key:actions) {
            const auto& action=researchActionSteps.at(key).actions.front();
            if(holder) event.origin=holder->GetCenterCoords();
            bool done=apply(action,event,holder,live,0);
            if(!done && stopsSequenceOnFailure(action.action)) break;
            holder=findLive(live,id);
        }
    }
    activeObjects=previous;
    return !recipients.empty();
}
}
