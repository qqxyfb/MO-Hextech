#include "../../../src/Starfall.cpp"

namespace {
void check(bool ok,const char* message) {
    std::ofstream("elite-training.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<message<<'\n';
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
void enter(FootClass* u,BuildingClass* b) {
    TargetClass target(b);
    EventClass e(u->Owner->ArrayIndex,TargetClass(u),Mission::Enter,target,target,TargetClass{});
    e.IsExecuted=false;
    reinterpret_cast<void(__thiscall*)(EventClass*)>(0x4C6CB0)(&e);
}
int weaponDelay(UnitClass* u) {
    auto random=ScenarioClass::Instance->Random;
    auto burst=u->CurrentBurstIndex;
    u->CurrentBurstIndex=u->GetWeapon(0)->WeaponType->Burst;
    const auto frames=u->GetROF(0);
    u->CurrentBurstIndex=burst;
    ScenarioClass::Instance->Random=random;
    return frames;
}
}

DEFINE_HOOK(0x55B4EB,SF_TestEliteTraining,5) {
    if(GetFileAttributesA("Starfall.test")==INVALID_FILE_ATTRIBUTES) return 0;
    const int frame=Unsorted::CurrentFrame;
    static UnitClass *tank=nullptr,*control=nullptr;
    static InfantryClass* soldier=nullptr;
    static BuildingClass* building=nullptr;
    static DWORD tankId=0,soldierId=0,controlId=0;
    const bool load=GetFileAttributesA("reload.flag")!=INVALID_FILE_ATTRIBUTES;
    static bool saved=false;
    if((frame==40 && !load) || (load && !tankId && !Training::queues.empty())) {
        auto owner=HouseClass::FindByPlayerAt(HouseClass::PlayerAtA);
        for(auto u:UnitClass::Array) if(u->Owner==owner && u->Type==UnitTypeClass::Find("MTNK")) {
            if(u->GetMapCoords()==CellStruct{60,71}) control=u;
            if(load?u->UniqueID==Training::queues.begin()->second.front().unit:u->GetMapCoords()==CellStruct{56,70}) tank=u;
        }
        for(auto i:InfantryClass::Array) if(i->Owner==owner && i->GetMapCoords()==CellStruct{56,72} && i->Type==InfantryTypeClass::Find("E1")) soldier=i;
        for(auto b:BuildingClass::Array) if(b->Owner==owner && b->Type==BuildingTypeClass::Find("YAGRND")) building=b;
        check(tank && control && soldier && building && control->Veterancy.IsElite() && !tank->Veterancy.IsVeteran() && !building->Type->Grinding &&
            tank->MouseOverObject(building,true)==Action::Enter && soldier->MouseOverObject(building,true)==Action::Enter,"training map ready");
        tankId=tank->UniqueID;soldierId=soldier->UniqueID;controlId=control->UniqueID;
        if(load) check(Training::queues.at(building->UniqueID).front().phase==Training::Phase::Entering,"entry movement restored");
        else {enter(tank,building);enter(soldier,building);}
    }
    if(tankId && (!Training::ref(tankId).As_Unit() || !Training::ref(controlId).As_Unit() || !Training::ref(soldierId).As_Infantry())) {
        std::ofstream("elite-training.log",std::ios::app)<<"missing at "<<frame<<" trainee "<<bool(Training::ref(tankId).As_Unit())<<" peer "<<bool(Training::ref(controlId).As_Unit())<<" soldier "<<bool(Training::ref(soldierId).As_Infantry())<<'\n';
        check(false,"test units remain alive");
    }
    static std::set<DWORD> crossed,animated;
    if(building && !Training::queues.empty()) {
        auto& t=Training::queues.begin()->second.front();
        auto u=Training::ref(t.unit).As_Foot();
        if(!load && !saved && t.phase==Training::Phase::Entering && u->GetMapCoords()==t.door) {
            check(!Training::entryCell(control,MapClass::Instance.GetCellAt(t.last)),"foundation stays blocked for other units");
            check(ScenarioClass::SaveGame("Saved Games\\EliteTraining.sav",L"Training Entrance"),"saved before crossing the foundation");
            saved=true;
        }
        if(t.phase==Training::Phase::Entering && u->IsOnMap && u->GetMapCoords()==t.last) crossed.insert(t.unit);
        if(t.phase==Training::Phase::Inside && u->InLimbo && building->GetAnim(BuildingAnimSlot::Special)) animated.insert(t.unit);
    }
    if(frame>40 && Training::queues.empty() && soldier && VisualScale::percent(soldier->UniqueID)==150) {
        check(tank->IsOnMap && soldier->IsOnMap && tank->Veterancy.IsElite() && soldier->Veterancy.IsElite() &&
              VisualScale::percent(tank->UniqueID)==150 && VisualScale::percent(control->UniqueID)==100,"elite graduates");
        check(crossed.size()==2 && animated.size()==2,"both trainees visibly entered and activated the grinder");
        int fast=weaponDelay(tank),regular=weaponDelay(control);
        std::ofstream("elite-training.log",std::ios::app)<<"full rearm "<<fast<<" vs "<<regular<<" frames\n";
        check(tank->GetWeapon(0)->WeaponType==control->GetWeapon(0)->WeaponType && regular>3 &&
              fast==std::lround(regular/3.0),"same elite weapon at triple rate");
        check(!Training::run(Training::rules.at(building->Type),tank,building,false),"training cannot stack");
        TerminateProcess(GetCurrentProcess(),0);
    }
    if(frame>600) check(false,"graduates left the grinder");
    return 0;
}
