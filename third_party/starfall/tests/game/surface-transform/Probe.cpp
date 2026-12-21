#include "../../../src/Starfall.cpp"
#include <IsometricTileTypeClass.h>

namespace {
void check(bool ok,const char* msg) {
    std::ofstream("surface.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<msg<<std::endl;
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
void makeWater() {
    auto& map=MapClass::Instance;
    auto tile=map.GetCellAt(CellStruct{61,80});
    for(int i=0;i<IsometricTileTypeClass::Array.Count;++i) {
        tile->IsoTileTypeIndex=i;
        if(tile->Tile_Is_Water()) break;
    }
    for(short x=59;x<=70;++x) for(short y=77;y<=84;++y) {
        auto cell=map.GetCellAt(CellStruct{x,y});
        cell->IsoTileTypeIndex=tile->IsoTileTypeIndex;
        cell->RecalcAttributes(-1);
    }
    for(short x=59;x<=70;++x) for(short y=77;y<=84;++y) {
        map.ResetZones({x,y});map.RecalculateZones({x,y});map.RecalculateSubZones({x,y});
    }
}
struct Trial {
    UnitClass* unit=nullptr;
    CellStruct start,end;
    int stage=0;
};
}
DEFINE_HOOK(0x55B4EB,SF_TestSurfaceTransform,5) {
    if(GetFileAttributesA("Starfall.test")==INVALID_FILE_ATTRIBUTES) return 0;
    const int frame=Unsorted::CurrentFrame;
    if(frame<30) return 0;
    static Trial trials[]={{nullptr,{51,80},{55,80}},{nullptr,{61,80},{66,80}}};
    auto tank=UnitTypeClass::Find("MTNK"),hover=UnitTypeClass::Find("LCRF"),ship=UnitTypeClass::Find("DEST");
    auto& map=MapClass::Instance;
    if(frame==30) {
        makeWater();
        check(hover->Locomotor==LocomotionClass::CLSIDs::Hover && ship->Locomotor==LocomotionClass::CLSIDs::Ship,"surface locomotors");
        check(Research::Detail::Runtime::conversionSupportsTypes(tank,hover) && Research::Detail::Runtime::conversionSupportsTypes(hover,ship),"research accepts surface pairs");
    }
    for(auto& trial:trials) {
        const bool water=&trial==&trials[1];
        auto original=water?ship:tank;
        if(frame==30) {
            trial.unit=static_cast<UnitClass*>(original->CreateObject(HouseClass::CurrentPlayer));
            check(trial.unit && trial.unit->Unlimbo(map.GetCellAt(trial.start)->GetCoords(),DirType::North),"placed surface vehicle");
            grantToUnit(trial.unit,PassiveGrant{{"testhoverform"},-1});
            capture("onpromote",trial.unit,nullptr,trial.unit,trial.unit,0);dispatch();
            check(trial.unit->Type==hover && locomotion_cast<HoverLocomotionClass*>(trial.unit->Locomotor),"entered hover form");
            check(!transformUnit(trial.unit,water?tank:ship) && trial.unit->Type==hover,"incompatible terrain rejected");
            trial.unit->SetDestination(map.GetCellAt(trial.end),true);trial.unit->ForceMission(Mission::Move);
            check(!canTransformUnit(trial.unit,original),"active move rejected");
        } else if(!trial.stage && trial.unit->GetMapCoords()==trial.end && canTransformUnit(trial.unit,original)) {
            check(transformUnit(trial.unit,original) && trial.unit->GetHeight()==0,"restored surface form at ground level");
            trial.unit->SetDestination(map.GetCellAt(trial.start),true);trial.unit->ForceMission(Mission::Move);
            trial.stage=1;
        } else if(trial.stage==1 && trial.unit->GetMapCoords()==trial.start) {
            check(true,water?"water round trip":"land round trip");
            trial.stage=2;
        }
    }
    if(trials[0].stage==2 && trials[1].stage==2) TerminateProcess(GetCurrentProcess(),0);
    if(frame>=900) check(false,"movement timed out");
    return 0;
}
