#include "../../../src/Starfall.cpp"
namespace {
void check(bool ok,const char* label) {
    std::ofstream("transform-animation.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<label<<std::endl;
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
}
DEFINE_HOOK(0x55B4EB,SF_TestAnimatedTransform,5) {
    if(GetFileAttributesA("Starfall.test")==INVALID_FILE_ATTRIBUTES) return 0;
    const bool load=GetFileAttributesA("reload.flag")!=INVALID_FILE_ATTRIBUTES;
    static DWORD id=0,animId=0;
    static bool issued=false,saved=false;
    static int balance=0;
    auto house=HouseClass::CurrentPlayer;
    const int frame=Unsorted::CurrentFrame;
    if(!house || frame<30) return 0;
    if(load && !id) {
        std::ifstream("transform-animation.id")>>id>>animId>>balance;
        check(id && animId && transformingBodies.contains(id) && std::any_of(pending.begin(),pending.end(),
            [&](const Event& e){return e.landing && e.landing->animationId==animId;}),"restored same animation");
        issued=saved=true;
    }
    if(!id) {
        auto tank=static_cast<UnitClass*>(UnitTypeClass::Find("MTNK")->CreateObject(house));
        check(tank && tank->Unlimbo(MapClass::Instance.GetCellAt(CellStruct{52,80})->GetCoords(),DirType::North),"placed");
        tank->SetDestination(MapClass::Instance.GetCellAt(CellStruct{58,80}),true);tank->ForceMission(Mission::Move);
        id=tank->UniqueID;
    }
    UnitClass* tank=nullptr;
    for(auto unit:UnitClass::Array) if(unit->UniqueID==id) tank=unit;
    if(!tank) check(false,"unit lost");
    if(!issued && tank->Locomotor->Is_Moving_Now()) {
        balance=house->Available_Money();
        grantToUnit(tank,PassiveGrant{{"testanimated"},-1});
        check(ActiveSkills::execute(house->ArrayIndex,0,id,0,tank->GetMapCoords()),"issued active transform");
        issued=true;
        check(tank->Type==UnitTypeClass::Find("MTNK") && !pending.empty(),"moving order accepted");
    }
    if(!saved && transformingBodies.contains(id)) {
        check(!tank->Locomotor->Is_Moving_Now() && tank->Type==UnitTypeClass::Find("MTNK") &&
            house->Available_Money()==balance,"stopped before animation");
        for(const auto& e:pending) if(e.landing && e.landing->unit==id) animId=e.landing->animationId;
        std::ofstream("transform-animation.id")<<id<<" "<<animId<<" "<<balance;
        check(animId && ScenarioClass::SaveGame("Saved Games\\TransformAnimation.sav",L"Transform animation"),"saved during animation");
        saved=true;
    }
    if(tank->Type==UnitTypeClass::Find("LCRF")) {
        check(saved && !transformingBodies.contains(id) && house->Available_Money()==balance+77,"converted after animation");
        TerminateProcess(GetCurrentProcess(),0);
    }
    if(frame>500) check(false,"timed out");
    return 0;
}
