#include "../../../src/Starfall.cpp"
#include <FactoryClass.h>
#include <DisplayClass.h>
namespace {
bool horizontalOffered=false,verticalOffered=false;
int turretTest=0,clickedFrame=0;
int turnFrame=-1,turnStart=0,turnGoal=0;
bool intermediate=false;
constexpr CellStruct turretSites[]={{59,70},{60,66},{54,66},{50,65}};
constexpr int steps[]={2,3,0,1};
void check(bool ok,const char* message) {
    std::ofstream("gate-rotation.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<message<<'\n';
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
void checkSectorPreview(BuildingTypeClass* type,CellClass* cell,int step) {
    auto tactical=TacticalClass::Instance;
    auto camera=tactical->TacticalPos;
    auto origin=cell->GetCoords();
    origin.X+=(type->GetFoundationWidth()-1)*128;
    origin.Y+=(type->GetFoundationHeight(false)-1)*128;
    auto view=DSurface::ViewBounds;
    tactical->TacticalPos=TacticalClass::CoordsToScreen(origin)-Point2D{view.Width/2,view.Height/2};
    auto weapon=type->Weapon[0].WeaponType;
    auto range=weapon->Range;
    weapon->Range=1024;
    DSurface::Temp->Fill(0);
    PlacementRotations::drawTurretDirection();
    auto lit=[&](int angle,double radius) {
        auto pos=origin;
        double theta=(step*90+angle)*3.141592653589793/180.;
        pos.X+=int(std::lround(std::sin(theta)*radius));pos.Y-=int(std::lround(std::cos(theta)*radius));
        auto p=tactical->CoordsToClient(pos).first;
        for(int y=-2;y<=2;++y) for(int x=-2;x<=2;++x) {
            Point2D sample{p.X+x,p.Y+y};
            if(DSurface::Temp->GetPixel(&sample)==RGBClass(255,225,128).ToInt()) return true;
        }
        return false;
    };
    bool valid=lit(0,512) && lit(90,512) && lit(45,1024) && !lit(225,1024);
    weapon->Range=range;tactical->TacticalPos=camera;
    check(valid,"placement surface shows both sector edges and the front arc only");
}
void testTurretPlacement(int frame) {
    auto h=HouseClass::CurrentPlayer;
    auto& d=DisplayClass::Instance;
    auto base=BuildingTypeClass::Find(turretTest==1 || turretTest==2?"NASAM":"GTGCAN");
    const int step=steps[turretTest];
    auto selected=(base==BuildingTypeClass::Find("GTGCAN") && step%2)?BuildingTypeClass::Find("SFGCALT"):base;
    auto cell=MapClass::Instance.GetCellAt(turretSites[turretTest]);
    if(clickedFrame) {
        auto placed=cell->GetBuilding();
        if(!placed && frame-clickedFrame<60) return;
        if(placed && frame-clickedFrame<110) return;
        if(turnFrame<0) {
            check(placed && placed->CurrentMission!=Mission::Construction,"turret completed construction");
            check(placed && placed->Type==selected && placed->Owner==h,"native click placed selected turret type");
            bool cannon=base==BuildingTypeClass::Find("GTGCAN");
            int center=step*0x4000+(cannon?5461:0);
            check(placed->PrimaryFacing.Current().Raw==WORD(center),"placed turret has selected quarter turn");
            if(cannon) {
                auto midpoint=placed->GetTargetCoords();
                double angle=center*(6.283185307179586/65536.);
                CoordStruct ray{int(std::lround(2048*std::sin(angle))),-int(std::lround(2048*std::cos(angle))),0};
                check(!ActSp::TurretArc::outside(placed,MapClass::Instance.GetCellAt(midpoint+ray)) &&
                      ActSp::TurretArc::outside(placed,MapClass::Instance.GetCellAt(midpoint-ray)),"preview direction matches targeting on the map");
                int admitted=0,rejected=0;
                for(int y=-5;y<=5;++y) for(int x=-5;x<=5;++x) {
                    if(std::max(std::abs(x),std::abs(y))!=5) continue;
                    auto target=MapClass::Instance.GetCellAt(CellStruct{short(cell->MapCoords.X+x),short(cell->MapCoords.Y+y)});
                    int offset=short(placed->FireAngleTo(reinterpret_cast<ObjectClass*>(target)).Raw-center);
                    bool blocked=offset < -5462 || offset > 10924;
                    if(blocked!=ActSp::TurretArc::outside(placed,target)) check(false,"rotated asymmetric firing arc");
                    if(blocked) ++rejected; else ++admitted;
                }
                check(admitted && rejected,"rotated asymmetric firing arc");
                double targetAngle=angle+0.8;
                CoordStruct offset{int(2048*std::sin(targetAngle)),-int(2048*std::cos(targetAngle)),0};
                auto aim=MapClass::Instance.GetCellAt(midpoint+offset);
                turnStart=placed->PrimaryFacing.Current().Raw;
                turnGoal=placed->FireAngleTo(reinterpret_cast<ObjectClass*>(aim)).Raw;
                placed->SetTarget(aim);
                placed->QueueMission(Mission::Attack,true);
                turnFrame=frame;intermediate=false;
                return;
            }
        }
        if(turnFrame>=0) {
            const int now=placed->PrimaryFacing.Current().Raw;
            intermediate|=now!=turnStart && now!=turnGoal;
            if(now!=turnGoal && frame-turnFrame<100) return;
            check(placed->PrimaryFacing.ROT.Raw==base->ROT*256 && intermediate && now==turnGoal,
                  "cannon traverses intermediate facings at original ROT");
            placed->SetTarget(nullptr);
            turnFrame=-1;
        }
        if(++turretTest==4) {
            ILockBytes* bytes=nullptr;IStorage* storage=nullptr;
            check(SUCCEEDED(CreateILockBytesOnHGlobal(nullptr,TRUE,&bytes)) &&
                  SUCCEEDED(StgCreateDocfileOnILockBytes(bytes,STGM_CREATE|STGM_READWRITE|STGM_SHARE_EXCLUSIVE,0,&storage)) &&
                  ActSp::save(storage),"save individual turret directions");
            auto saved=ActSp::TurretArc::placementTurns;
            ActSp::TurretArc::placementTurns.clear();
            placed->PrimaryFacing.SetROT(0); // An older save can contain the variant's missing turn rate.
            check(saved.size()==4 && ActSp::load(storage) && ActSp::TurretArc::placementTurns==saved,"restore four individual turret directions");
            check(placed->PrimaryFacing.ROT.Raw==base->ROT*256,"repair missing turn rate on load");
            TypeRecipes::mapOverrides[lower(selected->ID)]["ROT"]="0";
            placed->PrimaryFacing.SetROT(0);
            TypeRecipes::bindPlacementRules();
            check(!placed->PrimaryFacing.ROT.Raw,"explicit zero ROT stays instant");
            storage->Release();bytes->Release();
            check(true,"four native turret facings");TerminateProcess(GetCurrentProcess(),0);return;
        }
        clickedFrame=0;
        return;
    }
    auto yard=MapClass::Instance.GetCellAt(CellStruct{54,70})->GetBuilding();
    auto storage=YRMemory::AllocateChecked(sizeof(FactoryClass));
    auto queue=reinterpret_cast<FactoryClass*(__thiscall*)(void*)>(0x4C98B0)(storage);
    queue->Owner=h;
    auto product=static_cast<BuildingClass*>(base->CreateObject(h));
    queue->SetObject(product);
    yard->Factory=queue;
    h->SetPrimaryFactory(queue,AbstractType::BuildingType,false,BuildCat::Combat);
    d.CurrentBuilding=product;d.CurrentBuildingType=base;d.CurrentBuildingOwnerArrayIndex=h->ArrayIndex;
    d.CurrentFoundation_CenterCell=cell->MapCoords;
    d.SetActiveFoundation(base->GetFoundationData(false));
    if(turretTest==2) {
        check(PlacementRotations::wheel(120),"turn before cancelling placement");
        d.SetActiveFoundation(nullptr);
        d.SetActiveFoundation(base->GetFoundationData(false));
    } else {
        const int delta=step==3?-120:step*120;
        check(PlacementRotations::wheel(delta/2) && PlacementRotations::wheel(delta/2),"wheel accepts high-resolution and reverse rotation");
    }
    check(d.CurrentBuildingType==selected && product->Type==base,"preview uses the expected building variant");
    auto cursor=cell->MapCoords-d.CurrentFoundation_TopLeftOffset;
    d.CurrentFoundation_CenterCell=cursor;d.unknown_1181=true;
    if(base==BuildingTypeClass::Find("GTGCAN")) checkSectorPreview(selected,cell,step);
    check(!EventClass::OutList.Count,"test starts with an empty outgoing queue");
    d.LeftMouseButtonUp(MapClass::Instance.GetCellAt(cursor)->GetCoords(),cursor,nullptr,Action::None,0);
    check(EventClass::OutList.Count==1,"native click queued exactly one placement");
    // The synthetic paid factory only lives for this frame. Execute the actual
    // queued click before its next AI update. Multiplayer uses normal production.
    EventClass event(EventClass::OutList.First());
    EventClass::OutList.Next();
    event.IsExecuted=false;
    reinterpret_cast<void(__thiscall*)(EventClass*)>(0x4C6CB0)(&event);
    clickedFrame=frame;
}
}
// Observe the engine offering a building to the construction sidebar.
DEFINE_HOOK(0x445761,SF_TestRotationCameoOffer,8) {
    auto type=BuildingTypeClass::Array.GetItemOrDefault(R->ESI<int>());
    if(type) {
        if(!_stricmp(type->ID,"GAGATE_A")) horizontalOffered=true;
        if(!_stricmp(type->ID,"GAGATE_B")) verticalOffered=true;
    }
    return 0;
}
DEFINE_HOOK(0x55B4EB,SF_TestGateRotation,5) {
    const int frame=Unsorted::CurrentFrame;
    static bool gateComplete=false;
    if(gateComplete) {testTurretPlacement(frame);return 0;}
    if(frame!=35 && frame!=145 && (frame<150 || frame%10)) return 0;
    auto h=HouseClass::CurrentPlayer;
    auto a=BuildingTypeClass::Find("GAGATE_A"),b=BuildingTypeClass::Find("GAGATE_B"),pill=BuildingTypeClass::Find("GAPILL");
    if(frame==145) {
        check(h->CanBuild(b,false,true)==CanBuildResult::Unbuildable && !verticalOffered,
              "full quota keeps hidden rotation out of sidebar");
        auto gate=MapClass::Instance.GetCellAt(CellStruct{59,70})->GetBuilding();
        check(gate && gate->Type==b,"gate survived construction");gate->Sell(-1);return 0;
    }
    if(frame>=150) {
        if(frame<550 && (h->CountOwnedNow(b) || MapClass::Instance.GetCellAt(CellStruct{59,70})->GetBuilding())) return 0;
        std::ofstream("gate-rotation.log",std::ios::app)<<"after sale: "<<h->CountOwnedNow(a)<<','<<h->CountOwnedNow(b)
            <<" present="<<h->CountOwnedAndPresent(a)<<','<<h->CountOwnedAndPresent(b)<<" build="<<int(h->CanBuild(a,false,false))
            <<" pill="<<int(h->CanBuild(pill,false,false))<<'\n';
        check(!MapClass::Instance.GetCellAt(CellStruct{59,70})->GetBuilding() && h->CanBuild(a,false,false)==CanBuildResult::Buildable &&
              h->CanBuild(pill,false,false)!=CanBuildResult::Buildable,"selling gate releases limit and prerequisite");
        check(horizontalOffered && !verticalOffered && h->CanBuild(b,false,true)==CanBuildResult::Unbuildable,
              "hidden rotation stays out of sidebar after sale");
        b->TechLevel=a->TechLevel;
        check(h->CanBuild(b,false,false)==CanBuildResult::Buildable,"purchasable variant returns after sale");
        gateComplete=true;return 0;
    }
    check(a && b && a->GetFoundationWidth()==3 && b->GetFoundationHeight(false)==3,"native gate foundations");
    auto yard=MapClass::Instance.GetCellAt(CellStruct{54,70})->GetBuilding();
    check(yard && yard->Owner==h,"player owns construction yard");
    check(Research::matchesTarget({"gagate_a"},"gagate_b","building") &&
          !Research::matchesTarget({"gagate_b"},"gagate_a","building"),"exact variant filtering");
    check(h->CanBuild(a,false,false)==CanBuildResult::Buildable && b->GetImage(),"purchasable gate and vertical artwork");
    check(h->CanBuild(pill,false,false)!=CanBuildResult::Buildable,"prerequisite absent");
    auto storage=YRMemory::AllocateChecked(sizeof(FactoryClass));
    auto queue=reinterpret_cast<FactoryClass*(__thiscall*)(void*)>(0x4C98B0)(storage);
    queue->Owner=h;
    auto product=static_cast<BuildingClass*>(a->CreateObject(h));
    queue->SetObject(product);
    h->SetPrimaryFactory(queue,AbstractType::BuildingType,false,BuildCat::Combat);
    yard->Factory=queue;
    check(queue->IsDone() && queue->Object==product,"factory holds paid original");
    auto& display=DisplayClass::Instance;
    display.CurrentBuilding=product;display.CurrentBuildingType=a;
    display.CurrentBuildingOwnerArrayIndex=h->ArrayIndex;
    display.CurrentFoundation_CenterCell={59,70};
    display.SetActiveFoundation(a->GetFoundationData(false));
    auto wheel=[&](int delta){
        auto rect=DSurface::ViewBounds;
        POINT p{rect.X+rect.Width/2,rect.Y+rect.Height/2};ClientToScreen(Game::hWnd,&p);
        reinterpret_cast<WNDPROC>(0x7775C0)(Game::hWnd,WM_MOUSEWHEEL,MAKEWPARAM(0,delta),MAKELPARAM(p.x,p.y));
    };
    wheel(120);
    std::ofstream("gate-rotation.log",std::ios::app)<<"preview="<<display.CurrentBuildingType->ID<<" bounds="
        <<display.FoundationBoundsSize(display.CurrentFoundation_Data).Y<<" active="<<Game::IsActive
        <<" tactical="<<Unsorted::TacticalActive<<" locked="<<Unsorted::UserInputLocked<<" image="<<(b->GetImage()!=nullptr)<<'\n';
    check(display.CurrentBuildingType==b && display.FoundationBoundsSize(display.CurrentFoundation_Data).Y==3 &&
        product->Type==a,"wheel changes native foundation");
    wheel(-120);check(display.CurrentBuildingType==a,"reverse wheel selects original");
    wheel(120);
    auto place=[&](CellStruct at) {
        EventClass event(h->ArrayIndex,EventType::Place,AbstractType::Building,static_cast<BuildingTypeClass*>(display.CurrentBuildingType)->ArrayIndex,false,at);
        event.IsExecuted=false;
        reinterpret_cast<void(__thiscall*)(EventClass*)>(0x4C6CB0)(&event);
    };
    // Production normally registers its completed product for the Q/W commands.
    reinterpret_cast<void(__thiscall*)(BuildingClass*)>(0x734250)(product);
    auto& sidebarProduct=*reinterpret_cast<BuildingClass**>(a->BuildCat==BuildCat::Combat?0xB0FE60u:0xB0FE5Cu);
    check(sidebarProduct==product,"completed gate available to sidebar hotkey");
    place({54,70});
    check(sidebarProduct==product,"blocked placement retains hotkey product");
    check(queue->Object==product && product->InLimbo && MapClass::Instance.GetCellAt(CellStruct{54,70})->GetBuilding()==yard,"blocked variant keeps paid gate");
    place({59,70});
    auto gate=MapClass::Instance.GetCellAt(CellStruct{59,71})->GetBuilding();
    check(gate && gate->Type==b && gate->Owner==h && !MapClass::Instance.GetCellAt(CellStruct{60,70})->GetBuilding(),"placed vertical gate from paid horizontal gate");
    check(!sidebarProduct && !display.CurrentBuilding && !display.CurrentBuildingType,
          "placed variant cleared from sidebar and preview");
    for(auto command:{0x535D90u,0x535E50u}) {
        reinterpret_cast<void(__stdcall*)(int)>(command)(0);
        check(!display.CurrentBuilding && !display.CurrentFoundation_Data,"Q and W leave no placement ghost");
    }
    check(h->CanBuild(a,true,false)!=CanBuildResult::Buildable,"combined build limit");
    check(h->CanBuild(pill,false,false)==CanBuildResult::Buildable,"parent prerequisite");
    Research::ensureReady();
    int project=-1;
    for(int i=0;i<int(Research::options.size());++i) if(Research::options[i].id=="gateworks") project=i;
    int oldA=a->GetActualCost(h),oldB=b->GetActualCost(h);
    Research::award(h->ArrayIndex,100);
    check(project>=0 && Research::purchase(h->ArrayIndex,project,h->Type->ID),"purchase parent gate research");
    vector<string> grants;researchSkills(gate,&grants);
    check(includes(grants,"gatemark") && a->GetActualCost(h)==oldA-10 && b->GetActualCost(h)==oldB-10,
        "parent research grants passive and discounts both orientations once");
    check(h->CanBuild(b,true,false)!=CanBuildResult::Buildable,"variant respects parent quota");
    int hidden=b->TechLevel;
    b->TechLevel=a->TechLevel;
    check(h->CanBuild(b,false,false)==CanBuildResult::TemporarilyUnbuildable,"purchasable variant greys at parent quota");
    b->TechLevel=hidden;
    display.SetActiveFoundation(nullptr);display.CurrentBuilding=nullptr;display.CurrentBuildingType=nullptr;
    return 0;
}
