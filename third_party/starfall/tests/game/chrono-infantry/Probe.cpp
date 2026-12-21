#include "../../../src/Starfall.cpp"
namespace {
void verify(bool ok,const char* label) {
    std::ofstream("chrono-infantry.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<label<<'\n';
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
}
DEFINE_HOOK(0x55B4EB,SF_TestChronoInfantry,5) {
    if(GetFileAttributesA("Starfall.test")==INVALID_FILE_ATTRIBUTES || Unsorted::CurrentFrame<30) return 0;
    static DWORD id=0,victimID=0,startSpots=0;
    static int stage=0;
    auto house=HouseClass::CurrentPlayer;
    auto walk=InfantryTypeClass::Find("E1"),chrono=InfantryTypeClass::Find("CLEG");
    const CellStruct start{56,80},end{67,80};
    auto& map=MapClass::Instance;
    if(!id && GetFileAttributesA("reload.flag")!=INVALID_FILE_ATTRIBUTES) {
        std::ifstream("chrono-infantry.id")>>id>>startSpots;
        stage=1;
    }
    if(!id) {
        verify(walk && chrono && Research::Detail::Runtime::conversionSupportsTypes(walk,chrono),"registered conversion pair");
        auto soldier=static_cast<InfantryClass*>(walk->CreateObject(house));
        startSpots=map.GetCellAt(start)->OccupationFlags&0x1f;
        verify(soldier && soldier->Unlimbo(map.GetCellAt(start)->GetCoords(),DirType::North),"placed infantry");
        id=soldier->UniqueID;
        soldier->Veterancy.SetVeteran();
        soldier->Health=soldier->EstimatedHealth=walk->Strength/2;
        grantToUnit(soldier,PassiveGrant{{"becomelegionnaire","resumewalking"},-1});
        verify(ActiveSkills::execute(house->ArrayIndex,0,id,0,start) && soldier->Type==chrono &&
            locomotion_cast<TeleportLocomotionClass*>(soldier->Locomotor) && soldier->TemporalImUsing &&
            soldier->TemporalImUsing->Owner==soldier && std::abs(soldier->Health-chrono->Strength/2)<=1,
            "active conversion to chrono legionnaire");
        soldier->SetDestination(map.GetCellAt(end),true);soldier->ForceMission(Mission::Move);
    }
    InfantryClass* unit=nullptr;
    for(auto u:InfantryClass::Array) if(u->UniqueID==id) unit=u;
    if(!unit || unit->Owner!=house || !unit->Veterancy.IsVeteran()) verify(false,"retained identity");
    if(stage==0 && unit->GetMapCoords()==end && unit->WarpingOut) {
        verify(!transformUnit(unit,walk),"phase-in rejects conversion");
        std::ofstream("chrono-infantry.id")<<id<<' '<<startSpots;
        verify(ScenarioClass::SaveGame("Saved Games\\ChronoInfantry.sav",L"Chrono infantry"),"saved during phase-in");
        stage=1;
    } else if(stage==1 && unit->GetMapCoords()==end && canTransformUnit(unit,walk)) {
        verify(unit->Type==chrono && unit->TemporalImUsing && unit->TemporalImUsing->Owner==unit &&
            (map.GetCellAt(start)->OccupationFlags&0x1f)==startSpots,"finished teleport and released origin");
        auto victim=static_cast<UnitClass*>(UnitTypeClass::Find("MTNK")->CreateObject(HouseClass::FindNeutral()));
        verify(victim && victim->Unlimbo(map.GetCellAt(CellStruct{69,80})->GetCoords(),DirType::North),"placed target");
        victimID=victim->UniqueID;
        unit->SetTarget(victim);unit->ForceMission(Mission::Attack);stage=2;
    } else if(stage==2 && unit->TemporalImUsing && unit->TemporalImUsing->Target) {
        auto victim=unit->TemporalImUsing->Target;
        verify(victim->UniqueID==victimID && victim->TemporalTargetingMe==unit->TemporalImUsing,"native eraser fired");
        capture("onpromote",unit,nullptr,unit,unit,0);dispatch();
        verify(unit->Type==walk && !unit->TemporalImUsing && !victim->TemporalTargetingMe &&
            locomotion_cast<WalkLocomotionClass*>(unit->Locomotor),"reverse conversion freed target");
        unit->SetTarget(nullptr);unit->SetDestination(map.GetCellAt(start),true);unit->ForceMission(Mission::Move);
        stage=3;
    } else if(stage==3 && unit->GetMapCoords()==start) {
        verify(!(map.GetCellAt(end)->OccupationFlags&0x1f),"walked and released teleport destination");
        TerminateProcess(GetCurrentProcess(),0);
    }
    if(Unsorted::CurrentFrame>800) {
        auto loco=locomotion_cast<TeleportLocomotionClass*>(unit->Locomotor);
        std::ofstream("chrono-infantry.log",std::ios::app)<<"stage "<<stage<<" locomotor state "<<(loco?loco->State:-1)
            <<" moving "<<(loco && loco->Moving)<<" warp "<<unit->WarpingOut<<" at "<<unit->GetMapCoords().X<<','<<unit->GetMapCoords().Y<<'\n';
        verify(false,"timed out");
    }
    return 0;
}
