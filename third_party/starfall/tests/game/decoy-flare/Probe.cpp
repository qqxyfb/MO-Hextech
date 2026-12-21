#include "../../../src/Starfall.cpp"

namespace DecoyTest {
namespace D=ActSp::Decoys;
int hits=0,liveHits=0;
void check(bool pass,const char* message) {
    std::ofstream("decoy.log",std::ios::app)<<(pass?"PASS ":"FAIL ")<<message<<'\n';
    if(!pass) TerminateProcess(GetCurrentProcess(),2);
}
BulletClass* shoot(TechnoClass* source,TechnoClass* aim,WeaponTypeClass* weapon,int offset) {
    auto b=weapon->Projectile->CreateBullet(aim,source,13,weapon->Warhead,20,false);
    b->SetWeaponType(weapon);
    auto pos=aim->GetCoords();pos.X-=offset;pos.Z+=32;
    check(b->MoveTo(pos,{20.,0.,0.}),"launch probe round");
    return b;
}
UnitClass* playerKirov(HouseClass* player) {
    for(auto unit:UnitClass::Array)
        if(unit->Owner==player && unit->Type==UnitTypeClass::Find("ZEP") &&
           locomotion_cast<JumpjetLocomotionClass*>(unit->Locomotor))
            return unit;
    return nullptr;
}
}
DEFINE_HOOK(0x4690B0,SF_DecoyImpactProbe,6) {
    using namespace DecoyTest;
    auto b=R->ECX<BulletClass*>();
    if(auto it=D::chases.find(b->UniqueID);it!=D::chases.end()) {
        auto pos=*R->Stack<CoordStruct*>(4);
        bool original=b->WeaponType==WeaponTypeClass::Find("RedEye2") && b->WH==b->WeaponType->Warhead && b->Health==13;
        if(!it->second.flare && pos==it->second.last && original) ++hits;
        if(auto flare=D::byId(it->second.flare);flare && pos==flare->Location && original) ++liveHits;
    }
    return 0;
}
DEFINE_HOOK(0x55B4EB,SF_DecoyTest,5) {
    using namespace DecoyTest;
    if(GetFileAttributesA("Starfall.test")==INVALID_FILE_ATTRIBUTES) return 0;
    const bool load=GetFileAttributesA("reload.flag")!=INVALID_FILE_ATTRIBUTES;
    static int start=-1;
    static CoordStruct first{};
    static DWORD firstShot=0,secondShot=0;
    static unsigned lastLaunch=0;
    static int initialAmmo=0;
    static bool flybyThreat=false;
    const int frame=Unsorted::CurrentFrame;
    if(frame<35) return 0;
    auto player=HouseClass::CurrentPlayer;
    AircraftClass* plane=nullptr;
    for(auto u:AircraftClass::Array) if(u->Owner==player && u->Type==AircraftTypeClass::Find("ORCA")) {plane=u;break;}
    UnitClass* enemy=nullptr;
    for(auto u:UnitClass::Array) if(!player->IsAlliedWith(u->Owner) && u->Type==UnitTypeClass::Find("FV")) {enemy=u;break;}
    auto missile=WeaponTypeClass::Find("RedEye2");
    if(start<0) {
        check(plane && enemy && missile && missile->Projectile->ROT>0,"map roster and homing weapon");
        if(auto m=plane->GetWeapon(1); !m || !D::isLauncher(m->WeaponType))
            std::ofstream("decoy.log",std::ios::app)<<"ready="<<ready<<" slot="<<(m && m->WeaponType?m->WeaponType->ID:"none")
                <<" rules="<<D::weapons.size()<<" map="<<TypeRecipes::mapOverrides.contains("sfdecoy")<<" native="
                <<(WeaponTypeClass::Find("SFDecoy")!=nullptr)<<" flag="<<TypeRecipes::configuredField(WeaponTypeClass::Find("SFDecoy"),"Decoy").value_or("-")<<" range="<<(m && m->WeaponType?m->WeaponType->Range:0)<<" proj="<<(m && m->WeaponType && m->WeaponType->Projectile)<<" wh="<<(m && m->WeaponType && m->WeaponType->Warhead)<<"\n";
        check(plane->GetWeapon(1) && D::isLauncher(plane->GetWeapon(1)->WeaponType),"map aircraft equips secondary");
        check(plane->SelectWeapon(enemy)==0,"ordinary attacks select primary");
        UnitClass* ally=nullptr;
        for(auto u:UnitClass::Array) if(u->Owner==player && u->Type==UnitTypeClass::Find("MTNK")) {ally=u;break;}
        check(ally!=nullptr,"escort present");
        if(load) {
            check(D::launchers.size()==1 && D::chases.size()==2 && D::launchers.at(plane->UniqueID).active.size()==2 && D::flares.size()==2,"restored launcher and two guided rounds");
            check(D::batches.size()==1 && D::batches.begin()->second.radius==4*256,"restored protection field");
            auto incoming=shoot(enemy,ally,missile,2400);
            check(D::chases.contains(incoming->UniqueID),"restored field protects ally on launch");
            incoming->UnInit();
        } else {
            auto friendly=shoot(plane,plane,missile,900);
            D::move(friendly);
            check(D::launchers.empty(),"friendly tracking ignored");
            friendly->UnInit();
            auto unguided=shoot(enemy,plane,WeaponTypeClass::Find("120mm"),900);
            D::move(unguided);
            check(D::launchers.empty(),"direct fire ignored");
            unguided->UnInit();
            const auto center=plane->GetCoords(),home=ally->Location;
            ally->SetLocation({center.X+256,center.Y,center.Z});
            auto airborne=shoot(enemy,ally,missile,2600);
            check(airborne->Target==ally && D::flares.empty(),"ally threat alone does not dispense");
            auto shot=shoot(enemy,plane,missile,1000);
            auto prior=plane->Target;
            auto mission=plane->CurrentMission;
            auto rearm=plane->RearmTimer.GetTimeLeft();
            int ammo=plane->Ammo;
            D::move(shot);
            check(D::flares.size()==2 && plane->Target==prior && plane->CurrentMission==mission &&
                plane->RearmTimer.GetTimeLeft()==rearm && plane->Ammo==ammo,"independent defensive launch");
            check(D::chases.contains(airborne->UniqueID),"release protects ally already under fire");
            airborne->UnInit();
            auto flare=D::byId(D::flares.begin()->first);
            check(flare && D::chases.contains(shot->UniqueID),"diverted round has live flare");
            const auto& launcher=D::launchers.at(plane->UniqueID);
            auto other=D::byId(*launcher.active.rbegin());
            const auto heading=plane->PrimaryFacing.Current().Raw*(Math::TwoPi/65536.);
            auto lateral=[&](BulletClass* b){return b->Velocity.X*std::cos(heading)+b->Velocity.Y*std::sin(heading);};
            check(other && other!=flare && lateral(flare)*lateral(other)<0 &&
                  launcher.ready==unsigned(frame+plane->GetWeapon(1)->WeaponType->ROF),"paired burst opposite sides and one cooldown");
            auto& batch=D::batches.begin()->second;
            check(batch.radius==4*256,"map protection radius");
            ally->SetLocation({center.X+batch.radius+128,center.Y,center.Z});
            auto outside=shoot(enemy,ally,missile,300);
            check(outside->Target==ally,"out of range on launch");
            ally->SetLocation({center.X+256,center.Y,center.Z});
            D::move(outside);
            check(outside->Target==ally,"entering existing field does not reroll old missile");
            outside->UnInit();
            batch.chance=0;
            auto missed=shoot(enemy,ally,missile,300);
            batch.chance=100;
            D::move(missed);
            check(missed->Target==ally && batch.tried.contains(missed->UniqueID),"failed diversion does not retry");
            missed->UnInit();
            auto fresh=shoot(enemy,ally,missile,2600);
            check(D::chases.contains(fresh->UniqueID),"new distant launch targeting protected ally diverts immediately");
            fresh->UnInit();
            ally->SetLocation(home);
            first=flare->Location;
            firstShot=shot->UniqueID;
            secondShot=shoot(enemy,plane,missile,1050)->UniqueID;
        }
        start=frame;
    }
    if(!load && frame-start==3) {
        check(D::flares.size()==2 && D::chases.size()==2,"pair diverted");
        auto flare=D::byId(D::flares.begin()->first);
        check(flare && flare->Location!=first && D::byId(firstShot)->Target==D::byId(D::chases.at(firstShot).flare) &&
            D::byId(secondShot)->Target==D::byId(D::chases.at(secondShot).flare),"incoming pair tracks live moving flares");
        check(ScenarioClass::SaveGame(GetModuleHandleA("CnCNet-Spawner.dll")?"Decoy.sav":"Saved Games\\Decoy.sav",L"Active flare"),"saved active diversion");
        TerminateProcess(GetCurrentProcess(),0);
    }
    if(load && frame-start==60) {
        auto kirov=playerKirov(player);
        check(kirov!=nullptr,"player controls Jumpjet Kirov");
        kirov->SetDestination(MapClass::Instance.GetCellAt(CellStruct{54,70}),true);
        kirov->ForceMission(Mission::Move);
    }
    if(load && frame-start==100) {
        if(hits!=2 || !D::flares.empty() || !D::chases.empty())
            std::ofstream("decoy.log",std::ios::app)<<"expired hits="<<hits<<" live="<<liveHits
                <<" flares="<<D::flares.size()<<" chases="<<D::chases.size()<<'\n';
        check(hits==2 && D::flares.empty() && D::chases.empty(),"expired flare point hit by original warheads");
        auto& launcher=D::launchers.at(plane->UniqueID);
        check(launcher.right,"saved ejection side");
        auto b=shoot(enemy,plane,missile,900);
        D::move(b);
        check(launcher.right && D::flares.size()==2,"subsequent launch alternates sides");
        auto kirov=playerKirov(player);
        check(kirov && kirov->GetHeight()>0,"Kirov is airborne");
        auto escortShot=shoot(enemy,kirov,missile,2400);
        check(D::chases.contains(escortShot->UniqueID) && !D::launchers.contains(kirov->UniqueID),
              "friendly flare field protects airborne Kirov before it dispenses");
        escortShot->UnInit();
        auto close=shoot(enemy,plane,missile,40);
        D::move(close);
        auto aim=D::byId(D::chases.at(close->UniqueID).flare)->Location;
        close->SetLocation({aim.X-24,aim.Y,aim.Z});
    }
    if(load && frame-start==105) {
        check(liveHits==1,"original warhead hits live flare");
        WeaponRules slots{};
        slots[1].replacement=plane->GetWeapon(1)->WeaponType;
        slots[1].disabled=true;updateSlots(enemy->UniqueID,slots);
        auto incoming=shoot(plane,enemy,missile,700);
        D::move(incoming);
        check(!D::launchers.contains(enemy->UniqueID),"disabled replacement cannot dispense");
        slots[1].disabled=false;updateSlots(enemy->UniqueID,slots);
        D::move(incoming);
        check(D::launchers.contains(enemy->UniqueID) && D::chases.contains(incoming->UniqueID),"replacement secondary dispenses");
        updateSlots(enemy->UniqueID,WeaponRules{});
    }
    if(load && frame-start==155) {
        auto goal=MapClass::Instance.GetCellAt(CellStruct{70,52})->GetBuilding();
        check(plane && goal && !player->IsAlliedWith(goal->Owner),"demo attack target available");
        lastLaunch=D::launchers.at(plane->UniqueID).ready;
        initialAmmo=plane->Ammo;
        check(plane->ObjectClickedAction(Action::Attack,goal,false),"issued normal aircraft attack");
    }
    // Give the flyby a guided threat even if the map's SAM selects the Kirov.
    if(load && frame-start>155 && !flybyThreat && plane && plane->GetHeight()>128 &&
       unsigned(frame)>=lastLaunch) {
        shoot(enemy,plane,missile,900);
        flybyThreat=true;
    }
    if(load && frame-start>155 && plane && D::launchers.contains(plane->UniqueID) &&
       D::launchers.at(plane->UniqueID).ready!=lastLaunch && plane->Ammo<initialAmmo) {
        check(true,"native flyby fires primary and releases flare");
        auto kirov=playerKirov(player);
        check(kirov && kirov->GetHeight()>0 && kirov->GetWeapon(1) && D::isLauncher(kirov->GetWeapon(1)->WeaponType),
              "airborne Kirov equips decoy secondary");
        auto shot=shoot(enemy,kirov,missile,900);
        D::move(shot);
        auto launcher=D::launchers.find(kirov->UniqueID);
        check(launcher!=D::launchers.end() && launcher->second.active.size()==2 &&
              D::chases.contains(shot->UniqueID) && launcher->second.active.contains(D::chases.at(shot->UniqueID).flare),
              "airborne Kirov diverts incoming missile with its own paired flares");
        // Reproduce a newly launched missile picking a flare on its final frame.
        auto lure=D::byId(D::chases.at(shot->UniqueID).flare);
        D::finish(lure->UniqueID,lure->Location);
        shot->Velocity={1.00002,0.,0.};
        D::move(shot);
        check(shot->Velocity.Magnitude()>1.00002,"expired flare missile accelerates from launch speed");
        for(int i=0;i<10;++i) D::move(shot);
        check(std::abs(shot->Velocity.Magnitude()-shot->Speed)<0.001,"expired flare missile reaches its speed cap");
        TerminateProcess(GetCurrentProcess(),0);
    }
    if(load && frame-start>650) {
        if(plane) std::ofstream("decoy.log",std::ios::app)<<"aircraft mission="<<int(plane->CurrentMission)<<" ammo="<<plane->Ammo
            <<" initial="<<initialAmmo<<" launch="<<D::launchers.at(plane->UniqueID).ready<<" former="<<lastLaunch<<"\n";
        check(false,"native flyby fires primary and releases flare");
    }
    return 0;
}
