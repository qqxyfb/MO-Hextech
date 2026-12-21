#include "../../../src/Starfall.cpp"
#include "../../../modules/ActSp/PiercingTargets.h"
#include <fstream>

namespace PiercingTest {
void check(bool ok,const char* text) {
    std::ofstream("piercing.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<text<<"\n";
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
CellClass* cell(int x,int y=68) {return MapClass::Instance.GetCellAt(CellStruct{short(x),short(y)});}
BuildingClass* post(int x) {return cell(x)->GetBuilding();}
UnitClass* unit(const char* id,HouseClass* house,int x,int y) {
    auto u=static_cast<UnitClass*>(UnitTypeClass::Find(id)->CreateObject(house));
    check(u && u->Unlimbo(cell(x,y)->GetCoords(),DirType::North),id);
    u->ForceMission(Mission::Sleep);
    return u;
}
BulletClass* liveRound(DWORD id) {
    for(auto b:BulletClass::Array) if(b->UniqueID==id) return b;
    return nullptr;
}
void checkLocalCandidates(HouseClass* enemy) {
    // Ground objects away from the shot make the local and all-object paths distinguishable.
    std::vector<UnitClass*> distant;
    for(int y=69;y<73;++y) for(int x=53;x<61;++x) distant.push_back(unit("MTNK",enemy,x,y));
    const auto center=cell(76,74)->GetCoords();
    auto query=[&](CoordStruct p,double radius,int dx=0) {
        std::vector<DWORD> ids;
        Piercing::Targets::visitTargets({double(p.X),double(p.Y),double(p.Z)},{double(dx),0,0},1,radius,
            [&](TechnoClass* u){ids.push_back(u->UniqueID);});
        return ids;
    };
    auto nearby=query(cell(67)->GetCoords(),32,256);
    const auto count=TechnoClass::Array.Count;
    std::ofstream("piercing.log",std::ios::app)<<"local candidates "<<nearby.size()<<" of "<<count<<" objects\n";
    check(std::count(nearby.begin(),nearby.end(),post(68)->UniqueID)==1 && nearby.size()<size_t(count/2),"short sweep excludes distant ground objects");
    auto edge=post(68)->GetMapCoords();
    auto tangent=query({(edge.X+1)*256,(edge.Y+1)*256,0},0);
    check(std::count(tangent.begin(),tangent.end(),post(68)->UniqueID)==1,"closed foundation corner included exactly once");
    auto entrant=unit("MTNK",enemy,76,74);
    nearby=query(center,32);
    check(std::count(nearby.begin(),nearby.end(),entrant->UniqueID)==1,"new target visible in same frame");
    auto moved=distant.back();
    auto source=moved->GetCell();
    const auto original=moved->Location;
    source->RemoveContent(moved,false);
    moved->SetLocation(center);
    nearby=query(moved->GetCoords(),32);
    check(std::count(nearby.begin(),nearby.end(),moved->UniqueID)==1,"target removed from ground grid remains visible");
    moved->SetLocation(original);
    source->AddContent(moved,false);
    auto plane=static_cast<AircraftClass*>(AircraftTypeClass::Find("ORCA")->CreateObject(enemy));
    auto sky=cell(78,74)->GetCoords();
    sky.Z+=512;
    check(plane && plane->Unlimbo(sky,DirType::North),"placed airborne target");
    nearby=query(plane->GetCoords(),32);
    check(std::count(nearby.begin(),nearby.end(),plane->UniqueID)==1,"aircraft included once in local sweep");
    check(query(center,512*256).size()==size_t(TechnoClass::Array.Count),"large sweep uses full candidate set");
    plane->UnInit();
    entrant->UnInit();
    for(auto u:distant) u->UnInit();
}
void checkAirShrapnel(TechnoClass* gun,HouseClass* enemy) {
    auto plane=[&](int x,HouseClass* house,int y=74) {
        auto p=static_cast<AircraftClass*>(AircraftTypeClass::Find("ORCA")->CreateObject(house));
        auto pos=cell(x,y)->GetCoords();
        pos.Z+=512;
        check(p && p->Unlimbo(pos,DirType::North),"placed shrapnel aircraft");
        p->SetHeight(512);
        auto& tracker=AircraftTrackerClass::Instance;
        int bucket=tracker.GetVectorIndex(p->GetMapCoords());
        tracker.TrackerVectors[bucket/20][bucket%20].AddUnique(p);
        return p;
    };
    auto removePlane=[](AircraftClass* p) {
        auto& tracker=AircraftTrackerClass::Instance;
        int bucket=tracker.GetVectorIndex(p->GetMapCoords());
        tracker.TrackerVectors[bucket/20][bucket%20].Remove(p);
        p->UnInit();
    };
    auto primary=plane(66,enemy);
    auto friendly=plane(67,gun->Owner);
    auto first=plane(68,enemy);
    auto second=plane(66,enemy,77);
    auto third=plane(70,enemy);
    auto distant=plane(74,enemy);
    auto ground=unit("HTNK",enemy,67,74);
    auto weapon=WeaponTypeClass::Find("PWFragGun");
    auto fragment=WeaponTypeClass::Find("PWFragment");
    check(weapon && fragment && weapon->Projectile->ShrapnelWeapon==fragment && fragment->Projectile->AA,"loaded AA shrapnel weapons");
    auto detonate=[&](TechnoClass* target) {
        std::set<DWORD> existing;
        for(auto old:BulletClass::Array) existing.insert(old->UniqueID);
        auto at=target->GetCoords();
        auto b=weapon->Projectile->CreateBullet(target,gun,1,weapon->Warhead,weapon->Speed,false);
        b->SetWeaponType(weapon);
        check(b->MoveTo(at,{0,0,0}),"positioned shrapnel impact");
        b->Explode(true);
        b->UnInit();
        std::vector<AbstractClass*> targets;
        for(int i=BulletClass::Array.Count-1;i>=0;--i) {
            auto child=BulletClass::Array[i];
            if(child->Type!=fragment->Projectile || existing.contains(child->UniqueID)) continue;
            targets.push_back(child->Target);
            child->UnInit();
        }
        return targets;
    };
    check(!ActSp::AirShrapnel::enabled,"air shrapnel defaults off");
    auto nativeTargets=detonate(primary);
    check(std::find(nativeTargets.begin(),nativeTargets.end(),second)==nativeTargets.end(),"default air impact uses native targeting");
    CCINIClass::INI_Rules->WriteString("CombatDamage","Shrapnel.TargetAir","yes");
    TypeRecipes::bindGlobalRules();
    check(ActSp::AirShrapnel::enabled,"merged CombatDamage enables air shrapnel");
    CCINIClass overrides;
    overrides.WriteString("CombatDamage","Shrapnel.TargetAir","no");
    TypeRecipes::readMap(&overrides);
    TypeRecipes::bindGlobalRules();
    check(!ActSp::AirShrapnel::enabled,"map can disable rules setting");
    overrides.WriteString("CombatDamage","Shrapnel.TargetAir","yes");
    TypeRecipes::readMap(&overrides);
    TypeRecipes::bindGlobalRules();
    ArtSp::Tracers::clearTrails();
    auto targets=detonate(primary);
    check(targets.size()==2 && std::count(targets.begin(),targets.end(),first)==1 &&
        std::count(targets.begin(),targets.end(),second)==1,"air shrapnel selects two distinct nearby enemies over allies and ground");
    MapClass::Instance.Reveal(gun->Owner);
    auto verifyTrails=[&](CoordStruct origin,const std::vector<AbstractClass*>& aims) {
        auto tactical=TacticalClass::Instance;
        auto previous=tactical->TacticalPos;
        tactical->TacticalPos=TacticalClass::CoordsToScreen(origin)-Point2D{200,150};
        auto surface=GameCreate<BSurface>(400,300);
        for(auto aim:aims) {
            auto obj=abstract_cast<ObjectClass*>(aim);
            auto end=obj?obj->GetTargetCoords():aim->GetCenterCoords();
            auto delta=end-origin;
            double distance=delta.Magnitude();
            check(distance>0,"fragment has a distinct endpoint");
            unsigned last=static_cast<unsigned>(std::ceil(distance/192.0))-1;
            for(auto age:{0u,last}) {
                surface->Fill(0);
                ArtSp::Tracers::draw(surface,{0,0,400,300},Unsorted::CurrentFrame+age);
                auto at=tactical->CoordsToClient(age?end:origin+delta*(std::min(distance,192.0)/distance)).first;
                check(surface->GetPixel(&at)==Drawing::RGB_To_Int(255,205,96),"child tracer pixels follow its branch from impact to target");
            }
        }
        GameDelete(surface);
        tactical->TacticalPos=previous;
    };
    verifyTrails(primary->GetCoords(),targets);
    first->SetHeight(0);second->SetHeight(0);third->SetHeight(0);
    check(detonate(primary).empty(),"air shrapnel ignores distant aircraft and the primary target");
    auto groundNeighbor=unit("HTNK",enemy,67,75);
    ActSp::AirShrapnel::enabled=false;
    ArtSp::Tracers::clearTrails();
    targets=detonate(ground);
    check(std::find(targets.begin(),targets.end(),groundNeighbor)!=targets.end(),"ground shrapnel retains native targeting");
    verifyTrails(ground->GetCoords(),{groundNeighbor});
    TypeRecipes::bindGlobalRules();
    removePlane(primary);removePlane(friendly);removePlane(first);removePlane(second);removePlane(third);removePlane(distant);
    groundNeighbor->UnInit();ground->UnInit();
}
void shoot(TechnoClass* gun,const char* weapon="PWGun",int aimX=68) {
    auto w=WeaponTypeClass::Find(weapon);
    auto b=w->Projectile->CreateBullet(post(aimX),gun,100,w->Warhead,w->Speed,false);
    b->SetWeaponType(w);
    auto from=cell(65)->GetCoords();
    from.Z+=32;
    check(b->MoveTo(from,{64,0,0}),"launched");
}
}
namespace PiercingTest {
int blasts=0,lastDamage=0;
CoordStruct lastPoint{};
}
DEFINE_HOOK(0x4690B0,PWTestEndBlast,6) {
    using namespace PiercingTest;
    auto b=R->ECX<BulletClass*>();
    if(b->Type==BulletTypeClass::Find("PWEndRound") && b->WH==WarheadTypeClass::Find("PWBurstWH")) {
        ++blasts;lastDamage=b->Health;lastPoint=*R->Stack<CoordStruct*>(4);
    }
    return 0;
}
DEFINE_HOOK(0x55B4EB,PWTestFrame,5) {
    using namespace PiercingTest;
    static int stage=0,start=0;
    static UnitClass* gun=nullptr;
    static CoordStruct nativeOrigin{};
    static DWORD nativeShot=0;
    static int witnessHP=0;
    static bool sawAbsorption=false;
    static UnitClass* guard=nullptr;
    const auto f=Unsorted::CurrentFrame;
    auto player=HouseClass::CurrentPlayer;
    auto enemy=HouseClass::FindByPlayerAt(HouseClass::PlayerAtB);
    if(f<28) return 0;
    if(stage==0 && GetFileAttributesA("reload.flag")!=INVALID_FILE_ATTRIBUTES) {
        check(ActSp::AirShrapnel::enabled,"saved scenario keeps its air shrapnel override");
        stage=3;start=f;
    }
    if(stage==0) {
        for(int i=UnitClass::Array.Count-1;i>=0;--i) if(UnitClass::Array[i]->Type==UnitTypeClass::Find("MTNK")) UnitClass::Array[i]->UnInit();
        for(int x:{68,70,72,74,79}) check(BuildingSpawn::createAt(BuildingTypeClass::Find("PWPOST"),enemy,{short(x),68}),"placed target");
        for(int x:{69,76}) check(BuildingSpawn::createAt(BuildingTypeClass::Find("PWBYSTANDER"),enemy,{short(x),70}),"placed blast witness");
        gun=unit("MTNK",player,64,67);
        checkLocalCandidates(enemy);
        checkAirShrapnel(gun,enemy);
        auto sideTarget=unit("HTNK",enemy,72,78);
        auto checkRadius=[&](int percent,int offset,bool expectHit) {
            auto w=WeaponTypeClass::Find("PWGun");
            projectileBase[gun->UniqueID]=percent;
            auto b=w->Projectile->CreateBullet(sideTarget,gun,100,w->Warhead,w->Speed,false);
            b->SetWeaponType(w);
            auto from=sideTarget->GetCoords();
            from.X-=256;from.Y+=offset;
            check(b->MoveTo(from,{64,0,0}),"positioned scaled piercing shot");
            projectileBase.erase(gun->UniqueID);
            // MoveTo may raise a newly placed round above ground. Exercise exact 3D offsets.
            b->SetLocation(from);
            auto end=from;end.X+=512;
            int before=sideTarget->Health;
            Piercing::sweep(b,end,1,nullptr);
            if((sideTarget->Health<before)!=expectHit)
                std::ofstream("piercing.log",std::ios::app)<<"scale "<<percent<<" offset "<<offset<<" hp "<<before<<" -> "<<sideTarget->Health
                    <<" distance "<<(b->Location-sideTarget->GetCoords()).Y<<","<<(b->Location-sideTarget->GetCoords()).Z<<"\n";
            check((sideTarget->Health<before)==expectHit,"piercing contact follows launch scale");
            b->UnInit();
        };
        checkRadius(100,240,false);
        checkRadius(200,240,true);
        checkRadius(50,96,false);
        checkRadius(50,64,true);
        sideTarget->UnInit();
        shoot(gun);start=f;stage=1;
    } else if(stage==1 && f-start==50) {
        std::ofstream("piercing.log",std::ios::app)<<"health "<<post(68)->Health<<" "<<post(70)->Health<<" "<<post(72)->Health<<" "<<post(74)->Health<<" "<<post(79)->Health<<"\n";
        check(post(68)->Health==4900 && post(70)->Health==4950 && post(72)->Health==4970 && post(74)->Health==4970,"one hit each and falloff floor beyond aim");
        check(post(79)->Health==5000,"out of lifetime range");
        shoot(gun,"PWEndGun");stage=2;
    } else if(stage==2 && post(68)->Health==4800) {
        check(ScenarioClass::SaveGame("Saved Games\\Piercing.sav",L"Piercing round"),"saved overlapping first target");
        TerminateProcess(GetCurrentProcess(),0);
    } else if(stage==3 && f-start==55) {
        check(post(68)->Health==4800 && post(70)->Health==4900 && post(72)->Health==4940 && post(74)->Health==4940 && post(79)->Health==5000,"restored direction lifetime hit history and falloff");
        auto expiryWitness=cell(76,70)->GetBuilding();
        std::ofstream("piercing.log",std::ios::app)<<"expiry count "<<blasts<<" damage "<<lastDamage<<" point "<<lastPoint.X<<","<<lastPoint.Y<<","<<lastPoint.Z<<" witness hp "<<expiryWitness->Health<<"\n";
        check(blasts==1 && lastDamage==30 && CellClass::Coord2Cell(lastPoint)==CellStruct{76,68} &&
              expiryWitness->Health<5000,"restored expiry detonates end warhead once at last step");
        guard=unit("HTNK",enemy,70,69);
        gun=unit("MTNK",player,64,69);stage=4;start=f;
    } else if(stage==4 && f-start==3) {
        shoot(gun,"PWEndGun");stage=5;
    } else if(stage==5 && f-start==60) {
        check(guard->Health==985 && post(68)->Health==4700 && post(72)->Health==4940,"shield takes attenuated hit and protects rear");
        std::ofstream("piercing.log",std::ios::app)<<"shield count "<<blasts<<" damage "<<lastDamage<<" point "<<lastPoint.X<<","<<lastPoint.Y<<","<<lastPoint.Z<<" witness hp "<<cell(69,70)->GetBuilding()->Health<<"\n";
        check(blasts==2 && lastDamage==15 && CellClass::Coord2Cell(lastPoint).X==69 &&
              cell(69,70)->GetBuilding()->Health<5000,"shield detonates end warhead once at contact");
        auto aim=post(68);
        auto facing=gun->GetTargetDirection(aim);
        gun->SetTarget(aim);
        gun->PrimaryFacing.SetCurrent(facing);
        gun->SecondaryFacing.SetCurrent(facing);
        gun->RearmTimer.Stop();
        auto round=gun->Fire(aim,0);
        check(round && round->Type==BulletTypeClass::Find("PWRound"),"native weapon launches piercing projectile");
        nativeShot=round->UniqueID;
        nativeOrigin=round->Location;
        guard->UnInit();
        aim->UnInit();
        start=f;stage=6;
    } else if(stage==6 && f-start==18) {
        auto round=liveRound(nativeShot);
        check(round && round->Location.DistanceFrom(nativeOrigin)>1500,"continues past destroyed aim");
    } else if(stage==6 && f-start==20) {
        check(!liveRound(nativeShot),"expires at configured lifetime");
        check(BuildingSpawn::createAt(BuildingTypeClass::Find("PWPOST"),enemy,{68,68}),"replaced aim");
        check(BuildingSpawn::createAt(BuildingTypeClass::Find("PWENDWALL"),enemy,{71,68}),"placed intercepting wall");
        witnessHP=cell(69,70)->GetBuilding()->Health;
        shoot(gun,"PWEndGun",74);stage=7;start=f;
    } else if(stage==7 && f-start==23) {
        std::ofstream("piercing.log",std::ios::app)<<"wall count "<<blasts<<" damage "<<lastDamage<<" point "<<lastPoint.X<<","<<lastPoint.Y<<","<<lastPoint.Z<<" hp "<<post(71)->Health<<" witness "<<cell(69,70)->GetBuilding()->Health<<"/"<<witnessHP<<"\n";
        check(blasts==3 && lastDamage==30 && lastPoint.X==71*256 && post(71)->Health==4970 &&
              cell(69,70)->GetBuilding()->Health<witnessHP,"wall detonates at its face without duplicate damage");
        guard=unit("HTNK",enemy,70,69);
        guard->Health=guard->EstimatedHealth=400;
        witnessHP=cell(69,70)->GetBuilding()->Health;
        stage=8;start=f;
    } else if(stage==8 && f-start==3) {
        shoot(gun,"PWEndGun");stage=9;
    } else if(stage==9) {
        for(auto anim:AnimClass::Array) {
            if(anim->IsInert && anim->Owner==player && !_stricmp(anim->Type->ID,"PIFFPIFF") &&
               CellClass::Coord2Cell(anim->Location)==CellStruct{69,68}) sawAbsorption=true;
        }
        if(f-start==25) {
            check(sawAbsorption && blasts==3 && guard->Health==400 && cell(69,70)->GetBuilding()->Health==witnessHP,
                  "full shield plays end animation without damage");
            TerminateProcess(GetCurrentProcess(),0);
        }
    }
    if(f-start>150) check(false,"stage timeout");
    return 0;
}
