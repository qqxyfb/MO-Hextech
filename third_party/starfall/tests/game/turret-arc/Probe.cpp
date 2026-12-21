#include "../../../src/Starfall.cpp"

namespace {
UnitClass* side;
UnitClass* wide;
BuildingClass* tower;
CellClass* sideGoal;
bool fired, towerFired;
TechnoClass* towerGoal;
CellClass* blockedGoal;

void check(bool pass, const char* label) {
    std::ofstream("turret-arc.log",std::ios::app) << (pass ? "PASS " : "FAIL ") << label << '\n';
    if(!pass) TerminateProcess(GetCurrentProcess(),2);
}
template<class T> auto place(const char* id, CellStruct cell) {
    auto object = T::Find(id)->CreateObject(HouseClass::CurrentPlayer);
    check(object && object->Unlimbo(MapClass::Instance.GetCellAt(cell)->GetCoords(),DirType::North),id);
    return object;
}
CellClass* bearing(TechnoClass* unit, int raw) {
    auto origin = unit->GetMapCoords();
    CellClass* best = nullptr;
    int distance = INT_MAX;
    for(int y=-3;y<=3;++y) for(int x=-3;x<=3;++x) {
        if(std::max(std::abs(x),std::abs(y)) != 3) continue;
        auto cell = MapClass::Instance.GetCellAt(CellStruct{short(origin.X+x),short(origin.Y+y)});
        int d = std::abs(static_cast<short>(unit->GetTargetDirection(cell).Raw-raw));
        if(d<distance) {distance=d;best=cell;}
    }
    return best;
}
}
DEFINE_HOOK(0x6FF672, SF_ArcTestShot, 10) {
    if(side && R->ESI<TechnoClass*>()==side && side->Target==sideGoal) fired=true;
    if(towerGoal && R->ESI<TechnoClass*>()==tower && tower->Target==towerGoal) towerFired=true;
    return 0;
}
DEFINE_HOOK(0x55B4EB, SF_ArcTestFrame, 5) {
    if(GetFileAttributesA("Starfall.test")==INVALID_FILE_ATTRIBUTES) return 0;
    const int frame=Unsorted::CurrentFrame;
    if(frame==20) {
        side=static_cast<UnitClass*>(place<UnitTypeClass>("MTNK",{80,71}));
        wide=static_cast<UnitClass*>(place<UnitTypeClass>("HTNK",{80,78}));
        tower=static_cast<BuildingClass*>(place<BuildingTypeClass>("NALASR",{57,88}));
        tower->BeginMode(BStateType::Idle);
        tower->Place(false);
        sideGoal=bearing(side,0);
    }
    if(frame==60) {
        check(side->SecondaryFacing.Current().Raw==static_cast<WORD>(side->PrimaryFacing.Current().Raw+16384),"idle side turret");
        check(ActSp::TurretArc::outside(side,sideGoal) && !side->Fire(sideGoal,0),"locked side gun rejects front ground shot");
        side->SetTarget(sideGoal);
        side->QueueMission(Mission::Attack,true);
        wide->SetTarget(bearing(wide,24576));
        wide->SecondaryFacing.SetCurrent(DirStruct(-24576));
        auto inside=bearing(tower,16384);
        auto outside=bearing(tower,-16384);
        check(!ActSp::TurretArc::outside(tower,inside) && ActSp::TurretArc::outside(tower,outside),"building half arc");
        tower->SetTarget(outside);
        check(!tower->Fire(outside,0),"building rejects dead zone shot");
    }
    if(frame>60 && frame<95 &&
       std::abs(static_cast<short>(wide->SecondaryFacing.Current().Raw-wide->PrimaryFacing.Current().Raw))>24576)
        check(false,"wide turret stays inside arc");
    if(frame==110) {
        check(tower->Target!=bearing(tower,-16384),"building clears dead zone target");
        check(static_cast<short>(wide->SecondaryFacing.Current().Raw)>16000,"wide turret reached other side");
        blockedGoal=bearing(wide,32768);
        wide->SetTarget(blockedGoal);
        wide->QueueMission(Mission::Attack,true);
        HouseClass* enemy=nullptr;
        for(auto house:HouseClass::Array)
            if(house && !house->IsNeutral() && !house->Defeated && !tower->Owner->IsAlliedWith(house)) {enemy=house;break;}
        check(enemy!=nullptr,"enemy for building test");
        towerGoal=static_cast<TechnoClass*>(UnitTypeClass::Find("TRUCKA")->CreateObject(enemy));
        check(towerGoal && towerGoal->Unlimbo(bearing(tower,16384)->GetCoords(),DirType::North),"building target placed");
        tower->SetTarget(towerGoal);
        tower->QueueMission(Mission::Attack,true);
    }
    if(frame==210) {
        check(fired,"side turret turns hull and fires");
        check(wide->Target==blockedGoal && ActSp::TurretArc::outside(wide,blockedGoal),"BLOCK retains dead zone target");
        check(towerFired,"building fires inside arc");
        TerminateProcess(GetCurrentProcess(),0);
    }
    return 0;
}
