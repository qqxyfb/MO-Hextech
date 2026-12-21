#include "../../../src/Starfall.cpp"

namespace {
void check(bool ok,const char* label) {
    std::ofstream("infantry-flight.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<label<<'\n';
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
}
DEFINE_HOOK(0x55B4EB,SF_TestInfantryFlight,5) {
    if(GetFileAttributesA("Starfall.test")==INVALID_FILE_ATTRIBUTES || Unsorted::CurrentFrame<30) return 0;
    auto house=HouseClass::CurrentPlayer;
    auto walk=InfantryTypeClass::Find("E1"),fly=InfantryTypeClass::Find("JUMPJET");
    auto& map=MapClass::Instance;
    static DWORD id=0,targetID=0;
    static int balance=0,phase=0;
    static DWORD startSpots=0;
    static CellStruct landing{};
    const CellStruct start{56,80},end{62,80};
    if(!id && GetFileAttributesA("reload.flag")!=INVALID_FILE_ATTRIBUTES) {
        std::ifstream("infantry-flight.id")>>id>>balance>>landing.X>>landing.Y;
        check(id && landingSites.contains(id),"restored pending landing");phase=2;
    }
    if(!id) {
        check(walk && fly && groundFlightPair(walk,fly),"walk and jumpjet infantry pair");
        startSpots=map.GetCellAt(start)->OccupationFlags&0x1f;
        auto soldier=static_cast<InfantryClass*>(walk->CreateObject(house));
        check(soldier && soldier->Unlimbo(map.GetCellAt(start)->GetCoords(),DirType::North),"placed infantry");
        id=soldier->UniqueID;
        soldier->Health=soldier->EstimatedHealth=walk->Strength/2;
        soldier->Veterancy.SetVeteran();
        grantToUnit(soldier,PassiveGrant{{"takeflight","returnonfoot"},-1});
        capture("onpromote",soldier,nullptr,soldier,soldier,0);dispatch();
        check(soldier->Type==fly && locomotion_cast<JumpjetLocomotionClass*>(soldier->Locomotor) &&
            std::abs(soldier->Health-fly->Strength/2)<=1 && soldier->Veterancy.IsVeteran(),"converted with health and rank");
        phase=-1;
    }
    InfantryClass* soldier=nullptr;
    for(auto unit:InfantryClass::Array) if(unit->UniqueID==id) soldier=unit;
    if(!soldier || soldier->Owner!=house) check(false,"same infantry identity");
    if(phase==-1 && soldier->GetHeight()>100) {
        check(true,"balloon infantry took off without a move order");
        soldier->SetDestination(map.GetCellAt(end),true);soldier->ForceMission(Mission::Move);phase=0;
    } else if(phase==0 && soldier->GetHeight()>100 && soldier->GetMapCoords()!=start) {
        check((map.GetCellAt(start)->OccupationFlags&0x1f)==startSpots,"released ground spot after takeoff");
        check(!transformUnit(soldier,walk),"airborne instant transform rejected");
        balance=house->Available_Money();
        check(ActiveSkills::execute(house->ArrayIndex,0,id,0,soldier->GetMapCoords()) &&
            landingSites.contains(id) && soldier->Type==fly && house->Available_Money()==balance,"active landing queued");
        landing=landingSites.at(id);phase=1;
    } else if(phase==1) {
        auto loco=locomotion_cast<JumpjetLocomotionClass*>(soldier->Locomotor);
        if(loco && loco->State==JumpjetLocomotionClass::Descending && soldier->GetHeight()>0) {
            std::ofstream("infantry-flight.id")<<id<<' '<<balance<<' '<<landing.X<<' '<<landing.Y;
            check(ScenarioClass::SaveGame("Saved Games\\InfantryFlight.sav",L"Infantry flight"),"saved during descent");
            phase=2;
        }
    } else if(phase==2 && soldier->Type==walk) {
        check(soldier->GetHeight()==0 && soldier->GetMapCoords()==landing &&
            map.GetCellAt(landing)->Jumpjet!=soldier && locomotion_cast<WalkLocomotionClass*>(soldier->Locomotor) &&
            house->Available_Money()==balance+37,"landed and continued once");
        soldier->SetDestination(map.GetCellAt(end),true);soldier->ForceMission(Mission::Move);phase=3;
    } else if(phase==3 && soldier->GetMapCoords()==end) {
        check(soldier->Veterancy.IsVeteran() && soldier->GetHeight()==0 && soldier->GetWeapon(0)->WeaponType,"walked after landing");
        check(!(map.GetCellAt(landing)->OccupationFlags&0x1f),"released landing spot after walking");
        auto neutral=HouseClass::FindNeutral();
        auto victim=static_cast<InfantryClass*>(InfantryTypeClass::Find("ENGINEER")->CreateObject(neutral));
        check(victim && victim->Unlimbo(map.GetCellAt(CellStruct{64,80})->GetCoords(),DirType::North),"placed attack target");
        targetID=victim->UniqueID;
        soldier->SetDestination(nullptr,true);soldier->SetTarget(victim);soldier->ForceMission(Mission::Attack);
        phase=4;
    } else if(phase==4) {
        InfantryClass* victim=nullptr;
        for(auto unit:InfantryClass::Array) if(unit->UniqueID==targetID) victim=unit;
        if(!victim || victim->Health<victim->Type->Strength) {
            check(true,"ground infantry dealt damage");TerminateProcess(GetCurrentProcess(),0);
        }
    }
    if(Unsorted::CurrentFrame>=750) check(false,"timed out");
    return 0;
}
