namespace ResearchLab {
namespace {
std::optional<Command> pending;
std::wstring message;
std::string baseline;
bool globallyEnabled=false;
bool baselineTried=false, baselineReady=false, restoring=false;

void execute(const Command& command) {
    auto owner=HouseClass::Array.GetItemOrDefault(command.house);
    if(!owner || owner->Defeated || owner->IsObserver() || !owner->Type) {
        message=L"玩家不可用。";
        return;
    }
    if(command.kind==Kind::Grant) {
        Research::ensureReady();
        const int option=Research::grantForTest(command.house,owner->Type->ID,command.id);
        message=option>=0?L"已授予："+Research::options[option].name:
            L"授予失败。科技可能已拥有、与现有科技互斥，或当前没有可用的效果目标。";
        return;
    }
    auto type=TechnoTypeClass::Find(command.id.c_str());
    auto& map=MapClass::Instance;
    if(!type || !map.IsWithinUsableArea(command.location,false)) {
        message=L"单位或地图位置不可用。";
        return;
    }
    const auto cell=map.TryGetCellAt(command.location);
    if(!cell) {message=L"地图位置不可用。";return;}
    const auto point=cell->GetCoordsWithBridge();
    int placed=0;
    for(int i=0;i<command.count;++i) {
        if(type->WhatAmI()==AbstractType::BuildingType) {
            if(BuildingSpawn::create(static_cast<BuildingTypeClass*>(type),owner,point,3)) ++placed;
        } else if(auto unit=spawnUnit(type,owner,point)) {
            if(command.elite && type->Trainable) unit->Veterancy.SetElite();
            ++placed;
        }
    }
    message=L"已摆放 "+std::to_wstring(placed)+L" / "+std::to_wstring(command.count)+L"。";
    if(placed<command.count) message+=L"可换一处更空旷或地形匹配的位置。";
}
}

void setGlobalEnabled(bool enabled) {globallyEnabled=enabled;}
bool enabled() {
    if((!globallyEnabled && !mapRules.contains("starfall.testlab")) || !SessionClass::IsSingleplayer() ||
       !Unsorted::TacticalActive || !Unsorted::ScenarioStarted || !ScenarioClass::Instance ||
       Unsorted::UserInputLocked || ScenarioClass::Instance->UserInputLocked) return false;
    const auto owner=HouseClass::CurrentPlayer;
    if(!owner || owner->IsObserver() || owner->Defeated) return false;
    Research::ensureReady();
    return globallyEnabled;
}
bool enqueue(Command command) {
    if(!enabled() || pending || restoring || !baselineTried) return false;
    command.count=std::clamp(command.count,1,20);
    pending=std::move(command);
    return true;
}
const std::wstring& status() {return message;}
bool hasBaseline() {return baselineReady;}
bool reloadBaseline() {
    if(!enabled() || !baselineReady || restoring) return false;
    pending.reset();
    restoring=true;
    const bool loaded=ScenarioClass::LoadGame(baseline.c_str());
    restoring=false;
    message=loaded?L"已重置到开局。":L"加载开局存档失败。";
    return loaded;
}
void newScenario() {
    pending.reset();
    if(restoring) return;
    baseline.clear();
    message.clear();
    baselineReady=baselineTried=false;
}
void tick() {
    if(!enabled() || restoring) return;
    if(!baselineTried) {
        baselineTried=true;
        CreateDirectoryA("Saved Games",nullptr);
        baseline="Saved Games\\Starfall-TestLab-"+std::to_string(GetCurrentProcessId())+
            "-"+std::to_string(GetTickCount64())+".sav";
        baselineReady=ScenarioClass::SaveGame(baseline.c_str(),L"海克斯试验场 · 开局");
        if(!baselineReady) message=L"开局存档创建失败。";
    }
    if(pending) {
        auto command=std::move(*pending);
        pending.reset();
        execute(command);
    }
}
}
