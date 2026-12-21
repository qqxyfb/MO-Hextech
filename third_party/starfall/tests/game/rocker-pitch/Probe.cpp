#include "../../../src/Starfall.cpp"

namespace {
void check(bool ok,const char* label) {
    std::ofstream("rocker-pitch.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<label<<"\n";
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
vector<WORD> bodyPixels(TechnoClass* u,WORD background=0x39E7,int anchorY=180) {
    auto surface=DSurface::Temp;
    Point2D pos{200,anchorY};RectangleStruct bounds=DSurface::ViewBounds,area{140,110,120,130};
    ZBuffer::Instance->FillRect(0xFFFF,area);
    ABuffer::Instance->FillRect(0x7F,area);
    surface->FillRect(&area,background);
    u->DrawIt(&pos,&bounds);
    auto pitch=surface->GetPitch();
    auto bytes=static_cast<const BYTE*>(surface->Lock(area.X,area.Y));
    check(bytes!=nullptr,"voxel surface");
    vector<WORD> result;
    for(int y=0;y<area.Height;++y) {
        auto row=reinterpret_cast<const WORD*>(bytes+y*pitch);
        result.insert(result.end(),row,row+area.Width);
    }
    surface->Unlock();
    return result;
}
}
DEFINE_HOOK(0x55B4EB,CheckRockerPitch,5) {
    namespace pitch=ActSp::RockerPitch;
    auto frame=Unsorted::CurrentFrame;
    static UnitClass* vehicle=nullptr;
    static int shot=0;
    static float previous=0;
    if(frame==25) {
        auto type=UnitTypeClass::Find("MTNK");
        vehicle=static_cast<UnitClass*>(type->CreateObject(HouseClass::CurrentPlayer));
        auto cell=MapClass::Instance.GetCellAt(CellStruct{80,71});
        check(vehicle && vehicle->Unlimbo(cell->GetCoords(),DirType::North),"placed voxel vehicle");
        check(!pitch::current(vehicle).angle,"no pitch at rest");
        auto target=MapClass::Instance.GetCellAt(CellStruct{83,71});
        vehicle->SetTarget(target);vehicle->QueueMission(Mission::Attack,true);
    }
    if(!vehicle) return 0;
    if(frame>250) check(false,"timed out waiting for a shot");
    auto kick=pitch::current(vehicle).angle;
    if(!shot && kick) {
        shot=frame;
        check(kick>0.029f && kick<=0.03142f,"ordinary shot uses the configured 0.02 pitch");
        auto north=MapClass::Instance.GetCellAt(CellStruct{80,68});
        auto sideKick=pitch::current(vehicle);
        check(sideKick.travel>3.39f && sideKick.travel<=3.5f,"native shot combines pitch and turret travel");
        check(sideKick.x>0.999 && std::abs(sideKick.y)<0.001,"native shot captures east direction");
        vehicle->PrimaryFacing.SetCurrent(DirStruct(DirType::North));
        auto subtle=bodyPixels(vehicle);
        auto weapon=vehicle->GetWeapon(0)->WeaponType;
        pitch::bind(weapon,"1");
        pitch::onShot(vehicle,weapon,north);pitch::onShot(vehicle,weapon,north);
        auto peak=pitch::current(vehicle).angle;
        check(std::abs(peak-Math::Pi/4)<0.0001,"rapid shots cap at 45 degrees");
        auto old=vehicle->AngleRotatedForwards;
        auto drawn=bodyPixels(vehicle);
        check(vehicle->AngleRotatedForwards==old,"draw restores native pitch");
        pitch::reset();
        auto flat=bodyPixels(vehicle);
        check(flat!=subtle,"recommended pitch visibly changes the model");
        auto front=[&]() {
            auto m=vehicle->Locomotor->Draw_Matrix(nullptr);
            m.Translate(128.f,0.f,0.f);return m.GetTranslation().Z;
        };
        auto z=front();vehicle->AngleRotatedForwards=old-peak;
        auto raised=bodyPixels(vehicle);
        check(front()>z && drawn==raised && flat!=drawn,"rendered hull nose lifts");
        vehicle->AngleRotatedForwards=old;
        auto directional=[&](CellStruct cell,float forward,float side,float x,float y,const char* label) {
            pitch::bind(weapon,"1");
            pitch::onShot(vehicle,weapon,MapClass::Instance.GetCellAt(cell));
            auto actual=bodyPixels(vehicle);
            pitch::reset();
            const float originalSide=vehicle->AngleRotatedSideways;
            auto height=[&]() {
                auto m=vehicle->Locomotor->Draw_Matrix(nullptr);
                m.Translate(x,y,0.f);return m.GetTranslation().Z;
            };
            auto base=height();
            vehicle->AngleRotatedForwards=old+forward;
            vehicle->AngleRotatedSideways=originalSide+side;
            auto expected=bodyPixels(vehicle);
            check(height()>base && actual==expected && actual!=flat,label);
            vehicle->AngleRotatedForwards=old;
            vehicle->AngleRotatedSideways=originalSide;
        };
        directional({83,71},0,-peak,0,-128,"right side lifts");
        directional({77,71},0,peak,0,128,"left side lifts");
        directional({80,74},peak,0,-128,0,"rear lifts");
        pitch::bind(weapon,"0","6");
        auto truck=static_cast<UnitClass*>(UnitTypeClass::Find("TRUCKA")->CreateObject(HouseClass::CurrentPlayer));
        check(truck && truck->Unlimbo(MapClass::Instance.GetCellAt(CellStruct{84,74})->GetCoords(),DirType::North) &&
              truck->Type->Voxel && !truck->HasTurret(),"placed turretless voxel");
        pitch::onShot(truck,weapon,north);
        check(!pitch::current(truck).travel,"turretless vehicle ignores travel");
        auto& recoil=vehicle->TurretRecoil;
        auto enabled=vehicle->Type->TurretRecoil;
        auto state=recoil.State;
        auto distance=recoil.TravelSoFar;
        vehicle->Type->TurretRecoil=false;
        auto still=bodyPixels(vehicle);
        pitch::onShot(vehicle,weapon,north);
        auto shifted=bodyPixels(vehicle);
        check(!pitch::current(vehicle).angle && pitch::current(vehicle).travel==6 && shifted!=still,
              "turret travel works without pitch");
        check(!vehicle->Type->TurretRecoil && recoil.State==state && recoil.TravelSoFar==distance,
              "drawing restores shared type and native state");
        vehicle->Type->TurretRecoil=true;
        recoil.State=RecoilData::RecoilState::Recovering;
        recoil.TravelSoFar=3;
        check(bodyPixels(vehicle)==shifted && recoil.TravelSoFar==3,"native travel does not stack");
        pitch::reset();
        recoil.TravelSoFar=6;
        check(bodyPixels(vehicle)==shifted,"matches native turret transform");
        recoil.TravelSoFar=distance;recoil.State=state;vehicle->Type->TurretRecoil=enabled;
        pitch::bind(weapon,"0");pitch::onShot(vehicle,weapon,north);
        check(!pitch::current(vehicle).angle,"zero is disabled");
        pitch::bind(weapon,"0.02","6");pitch::onShot(vehicle,weapon,north);
        previous=pitch::current(vehicle).angle;
    } else if(shot) {
        if(kick>previous) check(false,"pitch should decay");
        previous=kick;
        if(frame==shot+5) check(pitch::current(vehicle).travel==3,"turret returns halfway");
        if(frame==shot+10) {
            check(!pitch::current(vehicle).travel,"turret returns to rest");
            check(!kick,"smooth return to neutral");
            TerminateProcess(GetCurrentProcess(),0);
        }
    }
    return 0;
}
