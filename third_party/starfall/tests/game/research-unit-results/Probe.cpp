#include "../../../src/Starfall.cpp"

namespace {
void check(bool ok,const char* message) {
    std::ofstream("unit-results.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<message<<"\n";
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
void barracks(HouseClass* house,short x) {
    auto building=static_cast<BuildingClass*>(BuildingTypeClass::Find("GAPILE")->CreateObject(house));
    check(building && building->Unlimbo(MapClass::Instance.GetCellAt(CellStruct{x,71})->GetCoords(),DirType::North),"placed barracks");
    building->BeginMode(BStateType::Idle);building->QueueMission(Mission::Guard,false);
}
int veterans(HouseClass* house) {
    int count=0;
    for(auto unit:UnitClass::Array) if(unit->Owner==house && unit->Type==UnitTypeClass::Find("MTNK") && unit->Veterancy.IsVeteran()) ++count;
    return count;
}
}
DEFINE_HOOK(0x55B4EB,SF_TestResearchUnitResults,5) {
    if(GetFileAttributesA("Starfall.test")==INVALID_FILE_ATTRIBUTES) return 0;
    const int frame=Unsorted::CurrentFrame;
    if(frame!=25 && frame!=38 && frame!=65) return 0;
    Research::ensureReady();
    auto house=HouseClass::CurrentPlayer,other=HouseClass::FindByPlayerAt(HouseClass::PlayerAtB);
    auto infantry=InfantryTypeClass::Find("E1");
    const int player=house->ArrayIndex;
    if(frame==25) {
        barracks(house,59);barracks(house,71);barracks(house,65);barracks(other,79);
        check(!Research::available(2) && !Research::available(3),"invalid definitions excluded");
        check(!Research::canApply(player,1),"empty recipient set rejected");
        int before=veterans(house),enemy=veterans(other),cash=house->Available_Money();
        std::ofstream("unit-baseline.txt")<<before<<" "<<enemy;
        infantry->BuildLimit=house->CountOwnedNow(infantry);
        check(house->CanBuild(infantry,true,false)!=CanBuildResult::Buildable,"native limit reached");
        Research::points[player]=200;
        check(Research::purchase(player,0,house->Type->ID),"purchased project");
        check(house->CanBuild(infantry,true,false)==CanBuildResult::Buildable &&
            infantry->BuildLimit==house->CountOwnedNow(infantry),"raised native limit for purchaser");
        check(veterans(house)==before+2 && veterans(other)==enemy && house->Available_Money()==cash+58,"two friendly barracks each ran ordered actions and Lua once");
    }
    if(frame==38) {
        const char* path=GetModuleHandleA("CnCNet-Spawner.dll")?"UnitResults.sav":"Saved Games\\UnitResults.sav";
        check(ScenarioClass::SaveGame(path,L"Research unit results"),"saved");
    }
    if(frame==65) {
        int before,enemy;std::ifstream("unit-baseline.txt")>>before>>enemy;
        int stock=house->CountOwnedNow(infantry);
        infantry->BuildLimit=stock;
        check(veterans(house)==before+2 && veterans(other)==enemy && Research::balance(player)==100,"one-shot awards not replayed");
        check(house->CanBuild(infantry,true,false)==CanBuildResult::Buildable,"persistent build limit");
        infantry->BuildLimit=other->CountOwnedNow(infantry);
        check(other->CanBuild(infantry,true,false)!=CanBuildResult::Buildable,"other house still limited");
        check(Research::purchase(player,0,house->Type->ID) && veterans(house)==before+4 && Research::balance(player)==0,"repeat purchase");

        // Native negative limits use lifetime production counts. Supply exactly
        // the exhausted lifetime count and query each player's full checker.
        const int oldCount=house->FactoryProducedInfantryTypes.GetItemCount(infantry->ArrayIndex);
        for(int i=0;i<3;++i) house->FactoryProducedInfantryTypes.Increment(infantry->ArrayIndex);
        infantry->BuildLimit=-(oldCount+2);
        check(house->CanBuild(infantry,true,false)==CanBuildResult::Buildable,"raised lifetime production quota");
        house->FactoryProducedInfantryTypes.Increment(infantry->ArrayIndex);
        check(house->CanBuild(infantry,true,false)!=CanBuildResult::Buildable,"lifetime quota remains finite");
        TerminateProcess(GetCurrentProcess(),0);
    }
    return 0;
}
