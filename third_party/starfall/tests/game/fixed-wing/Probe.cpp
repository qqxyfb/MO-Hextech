#include "../../../src/Starfall.cpp"

DEFINE_HOOK(0x55B4EB,SF_FixedWingProbe,5) {
    if(GetFileAttributesA("Starfall.test")==INVALID_FILE_ATTRIBUTES || Unsorted::CurrentFrame<35) return 0;
    static const bool loaded=GetFileAttributesA("reload.flag")!=INVALID_FILE_ATTRIBUTES;
    auto check=[](bool pass,const char* msg) {
        std::ofstream("wing.log",std::ios::app)<<(pass?"PASS ":"FAIL ")<<msg<<std::endl;
        if(!pass) TerminateProcess(GetCurrentProcess(),2);
    };
    static int start=Unsorted::CurrentFrame;
    static int stage=0,changes=0,previous=-1,hp=0;
    static int hitLeg=-1;
    static int lastFacing=0,peakOrbitTurn=0,orbitSamples=0;
    static bool hitOnReturn=false;
    static CellStruct orbit{};
    const int f=Unsorted::CurrentFrame-start;
    UnitClass* u=nullptr;
    for(auto unit:UnitClass::Array) if(unit->Owner==HouseClass::CurrentPlayer && unit->Type==UnitTypeClass::Find("ZEP")) {u=unit;break;}
    if(f==0) check(u!=nullptr,"player Kirov present");
    if(!u) {check(false,"Kirov survives");return 0;}
    auto here=u->GetMapCoords();
    const CellStruct dest{60,65};
    auto goal=MapClass::Instance.GetCellAt(CellStruct{70,52})->GetBuilding();
    auto it=FixedWing::flights.find(u->UniqueID);
    if(f==0 && !loaded) {
        check(FixedWing::types.contains(u->Type),"flight enabled");
        u->SetDestination(MapClass::Instance.GetCellAt(dest),true);u->ForceMission(Mission::Move);
    }
    if(f==0 && loaded) {
        check(it!=FixedWing::flights.end() && it->second.center.DistanceFrom(dest)<=2,"resumed orbit");
        check(goal!=nullptr,"attack target present");
        hp=goal->Health;
        u->ObjectClickedAction(Action::Attack,goal,false);
    }
    if(it!=FixedWing::flights.end()) {
        int sector=int(it->second.leg);
        if(!it->second.target) {
            const auto center=CellClass::Cell2Coord(it->second.center),pos=u->GetCoords();
            const double dx=pos.X-center.X,dy=pos.Y-center.Y;
            sector=std::hypot(dx,dy)<128.?-1:(int(std::round(std::atan2(dy,dx)*8/Math::TwoPi))+8)%8;
        }
        if(sector!=-1 && sector!=previous) {
            if(previous!=-1) ++changes;
            previous=sector;
        }
    }
    if(!loaded && changes>=5 && it!=FixedWing::flights.end()) {
        check(orbitSamples>20 && peakOrbitTurn>0 && peakOrbitTurn<=2*locomotion_cast<JumpjetLocomotionClass*>(u->Locomotor)->LocomotionFacing.ROT.Raw,"steady orbit turns smoothly");
        check(u->GetHeight()>0 && it->second.center.DistanceFrom(dest)<=2 && here!=dest,"move and orbit");
        check(ScenarioClass::SaveGame(GetModuleHandleA("CnCNet-Spawner.dll")?"Wing.sav":"Saved Games\\Wing.sav",L"Fixed-wing orbit"),"saved");
        TerminateProcess(GetCurrentProcess(),0);
    }
    const auto facing=u->PrimaryFacing.Current().Raw;
    if(!loaded && changes>=2 && it!=FixedWing::flights.end() && !it->second.target) {
        peakOrbitTurn=std::max(peakOrbitTurn,std::abs(static_cast<short>(facing-lastFacing)));
        ++orbitSamples;
    }
    lastFacing=facing;
    if(loaded && stage==0 && it!=FixedWing::flights.end() && goal && it->second.target==goal->UniqueID && goal->Health<hp) {
        if(hitLeg<0) hitLeg=previous;
        else if(previous!=hitLeg) hitOnReturn=true;
        hp=goal->Health;
    }
    if(loaded && stage==0 && changes>=3 && hitOnReturn) {
        check(true,"repeated attack passes");
        orbit=here;u->Guard();stage=1;changes=0;previous=-1;
    }
    if(loaded && stage==1 && changes>=4 && it!=FixedWing::flights.end() && !it->second.target) {
        check(!u->Target && it->second.center.DistanceFrom(orbit)<=2 && u->GetHeight()>0,"stop and orbit");
        TerminateProcess(GetCurrentProcess(),0);
    }
    if(f%100==0) std::ofstream("wing.log",std::ios::app)<<f<<" at "<<here.X<<","<<here.Y<<" height "<<u->GetHeight()
        <<" mission "<<int(u->CurrentMission)<<" queue "<<int(u->QueuedMission)<<" changes "<<changes<<" leg "<<previous<<" hp "<<(goal?goal->Health:0)<<std::endl;
    if(f>2200) check(false,"flight timeout");
    return 0;
}
