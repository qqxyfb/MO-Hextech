#include "../../../src/Starfall.cpp"

namespace {
void check(bool ok,const char* message) {
    std::ofstream("training.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<message<<'\n';
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
TechnoClass* place(const char* id,short x,short y) {
    auto type=TechnoTypeClass::Find(id);
    auto unit=type?static_cast<TechnoClass*>(type->CreateObject(HouseClass::CurrentPlayer)):nullptr;
    check(unit && unit->Unlimbo(MapClass::Instance.GetCellAt(CellStruct{x,y})->GetCoordsWithBridge(),DirType::North),id);
    unit->ForceMission(Mission::Guard);return unit;
}
void enter(FootClass* unit,BuildingClass* building) {
    TargetClass target(building);
    EventClass e(unit->Owner->ArrayIndex,TargetClass(unit),Mission::Enter,target,target,TargetClass{});
    e.IsExecuted=false;
    reinterpret_cast<void(__thiscall*)(EventClass*)>(0x4C6CB0)(&e);
}
}
DEFINE_HOOK(0x55B4EB,SF_TestTrainingQueue,5) {
    static bool saved=false,restored=false;
    const auto frame=Unsorted::CurrentFrame;
    const bool load=GetFileAttributesA("reload.flag")!=INVALID_FILE_ATTRIBUTES;
    static DWORD hostId=0,firstId=0,secondId=0;
    if(frame==30 && !load) {
        auto host=abstract_cast<BuildingClass*>(place("GAPOWR",63,73));
        auto first=abstract_cast<FootClass*>(place("E1",63,76));
        auto second=abstract_cast<FootClass*>(place("MTNK",65,77));
        auto denied=abstract_cast<FootClass*>(place("HTNK",69,79));
        auto plain=abstract_cast<BuildingClass*>(place("GAPILE",73,74));
        hostId=host->UniqueID;firstId=first->UniqueID;secondId=second->UniqueID;
        host->Ammo=8;
        check(TrainingOrders::allowed(first,host) && TrainingOrders::allowed(second,host) &&
            !TrainingOrders::allowed(denied,host) && !TrainingOrders::enabled(plain),"whitelist and per-building switch");
        check(first->MouseOverObject(host,true)==Action::Enter && second->MouseOverObject(host,true)==Action::Enter &&
              denied->MouseOverObject(host,true)==Action::NoEnter,"native entry cursors");
        auto workshop=abstract_cast<BuildingClass*>(place("GAPILL",76,73));
        auto recipe=Training::rules.find(workshop->Type);
        check(recipe!=Training::rules.end() && TrainingOrders::allowed(denied,workshop) &&
              TrainingOrders::allowed(second,workshop) && first->MouseOverObject(workshop,true)==Action::NoEnter,
              "vehicle category admits both tanks and rejects infantry");
        enter(first,workshop);
        check(!Training::queues.contains(workshop->UniqueID),"vehicle-only workshop rejects infantry entry order");
        check(grantToUnit(denied,PassiveGrant{{"traintoken"},-1}),"seed training token");
        check(!Training::run(recipe->second,denied,workshop,true) && ownsPassive(denied,"traintoken") &&
              !ownsPassive(denied,"traingraduate") && Logistics::cargoCount(workshop->UniqueID,"parts")==1,"no partial payment");
        check(Logistics::changeCargo(workshop,"parts",1) && Training::run(recipe->second,denied,workshop,true) &&
              !ownsPassive(denied,"traintoken") && ownsPassive(denied,"traingraduate") &&
              Logistics::cargoCount(workshop->UniqueID,"parts")==0,"layer and cargo exchanged for passive");
        check(!ownsPassive(workshop,"traingraduate"),"delayed building result pending");
        check(GuardPoints::set(host,{63,84}),"departure rally point");
        enter(first,host);enter(second,host);
        EventClass stop(second->Owner->ArrayIndex,EventType::Idle);
        stop.Idle.Whom=TargetClass(second);
        stop.IsExecuted=false;
        reinterpret_cast<void(__thiscall*)(EventClass*)>(0x4C6CB0)(&stop);
        check(Training::queues.at(hostId).size()==1,"stop cancels waiting trainee");
        enter(second,host);enter(first,host);enter(denied,host);
        auto& q=Training::queues.at(hostId);
        check(q.size()==2 && q.front().unit==firstId && q.back().unit==secondId,"ordered mixed queue");
    }
    if(load && !restored) {
        if(Training::queues.empty()) {if(frame>30) check(false,"queue restored");return 0;}
        const auto& [id,q]=*Training::queues.begin();
        check(q.size()==2 && q.front().phase==Training::Phase::Inside && q.back().phase==Training::Phase::Waiting,"queue restored");
        hostId=id;firstId=q.front().unit;secondId=q.back().unit;restored=true;
    }
    if(!hostId) return 0;
    auto host=Training::ref(hostId).As_Building();
    auto first=Training::ref(firstId).As_Foot(),second=Training::ref(secondId).As_Foot();
    if(!host || !first || !second) check(false,"live handles");
    host->ReloadTimer.Start(9000); // Keep native reloading out of the payment measurement.
    if(!saved && !load && first->InLimbo) {
        check(second->IsOnMap && !second->InLimbo && host->Ammo==8,"one berth with unpaid waiting unit");
        check(ScenarioClass::SaveGame("Saved Games\\TrainingQueue.sav",L"Training Queue"),"saved during training");
        saved=true;
    }
    if((load || saved) && Training::queues.empty()) {
        std::ofstream("training.log",std::ios::app)<<"frame "<<frame<<" ranks "<<first->Veterancy.Veterancy<<" "<<second->Veterancy.Veterancy<<" ammo "<<host->Ammo<<" limbo "<<first->InLimbo<<" "<<second->InLimbo<<'\n';
        check(!first->InLimbo && !second->InLimbo && first->Veterancy.IsVeteran() && second->Veterancy.IsVeteran() &&
              !first->Veterancy.IsElite() && !second->Veterancy.IsElite() && host->Ammo==4,"paid once per graduate");
        auto dest=abstract_cast<CellClass*>(second->Destination);
        check(GuardPoints::station(host,CellStruct::Empty)==CellStruct{63,84} &&
              ((dest && dest->MapCoords==CellStruct{63,84}) || second->GetMapCoords()==CellStruct{63,84}),"graduate follows rally point");
        auto workshop=MapClass::Instance.GetCellAt(CellStruct{76,73})->GetBuilding();
        check(workshop && ownsPassive(workshop,"traingraduate"),"delayed script affects training building");
        TerminateProcess(GetCurrentProcess(),0);
    }
    if(frame>550) check(false,"both trainees exit");
    return 0;
}
