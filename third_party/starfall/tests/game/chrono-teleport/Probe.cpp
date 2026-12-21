#include "../../../src/Starfall.cpp"
#include <DisplayClass.h>
#include <WWKeyboardClass.h>

namespace {
void check(bool success,const char* label) {
    std::ofstream("teleport.log",std::ios::app)<<(success?"PASS ":"FAIL ")<<label<<"\n";
    if(!success) TerminateProcess(GetCurrentProcess(),2);
}
TechnoClass* place(TechnoTypeClass* type,HouseClass* owner,CellStruct p) {
    auto u=static_cast<TechnoClass*>(type->CreateObject(owner));
    auto cell=MapClass::Instance.TryGetCellAt(p);
    check(u && cell && u->Unlimbo(cell->GetCoordsWithBridge(),DirType::North),"place fixture");
    return u;
}
void checkMoveDestination(HouseClass* owner) {
    auto tank=UnitTypeClass::Find("MTNK");
    auto mover=static_cast<UnitClass*>(place(tank,owner,{70,82}));
    auto aim=place(tank,owner,{72,82});
    auto& map=MapClass::Instance;
    auto order=[&](CellStruct cell) {
        mover->SetDestination(map.GetCellAt(cell),true);
        mover->ForceMission(Mission::Move);
    };
    auto fireInterval=[&]() {capture("oninterval",mover,aim,mover,aim,0);};
    check(skills.contains("warptomovegoal"),"movement destination rule parsed");
    grantToUnit(mover,PassiveGrant{{"warptomovegoal"},-1});
    const auto& skill=skills.at("warptomovegoal");
    auto origin=mover->GetMapCoords();
    order({73,86});
    auto distance=moveDistance(skill.conditionFormula,mover);
    check(distance && std::abs(*distance-5.0)<0.01,"horizontal distance to movement destination");
    fireInterval();dispatch();
    check(mover->GetMapCoords()==origin,"short move skips teleport");
    order({87,82});
    fireInterval();
    mover->ForceMission(Mission::Guard);
    dispatch();
    auto e=eventSnapshot("oninterval",mover,aim,mover,aim,0);
    Objects objects{{mover->UniqueID,mover},{aim->UniqueID,aim}};
    check(!moveDistance(skill.conditionFormula,mover) && mover->GetMapCoords()==origin &&
        !apply(skill.actions.front(),e,mover,objects,1),"canceled move ignores stale destination and aim");
    order({87,82});
    fireInterval();
    const CellStruct revised{90,80};
    order(revised);
    dispatch();
    check(mover->GetMapCoords()==revised,"teleport follows revised move order");
}
void checkObjectDestinations(HouseClass* owner) {
    const CellStruct center{70,74};
    auto tank=UnitTypeClass::Find("MTNK");
    auto reference=place(tank,owner,center);
    auto warper=place(tank,owner,{65,74});
    auto jumper=place(tank,owner,{65,75});
    auto ejectee=place(tank,owner,{65,76});
    auto carrier=static_cast<UnitClass*>(place(UnitTypeClass::Find("BFRT"),owner,{65,77}));
    auto passenger=static_cast<FootClass*>(InfantryTypeClass::Find("E1")->CreateObject(owner));
    carrier->EnterAsPassenger(passenger);passenger->Transporter=carrier;
    Objects live;
    for(auto unit:TechnoClass::Array) if(alive(unit)) live.emplace(unit->UniqueID,unit);
    auto run=[&](const char* id,TechnoClass* mover,bool incoming=false){
        auto e=eventSnapshot(incoming?"ontakedamage":"onfire",mover,reference,incoming?reference:mover,incoming?mover:reference,1);
        e.impact=mover->Location; // The event position differs from the live destination.
        return apply(skills.at(id).actions.front(),e,mover,live,1);
    };
    auto nearReference=[&](CellStruct p){int dx=p.X-center.X,dy=p.Y-center.Y;return dx*dx+dy*dy<=9;};
    auto flightNear=[&](TechnoClass* unit){
        auto it=ForceMove::motions.find(unit->UniqueID);
        if(it==ForceMove::motions.end()) return false;
        const auto& m=it->second;
        return nearReference(CellClass::Coord2Cell({m.x+m.dx,m.y+m.dy,0}));
    };
    for(auto id:{"warptounit","jumptounit","ejecttounit","passengerstounit"}) {
        check(skills.contains(id),"object destination rule parsed");
        auto absent=eventSnapshot("onfire",warper,nullptr,warper,nullptr,0);
        absent.hasImpact=true;absent.impact=reference->Location;
        check(!apply(skills.at(id).actions.front(),absent,warper,live,1),"missing target skips action despite impact");
    }
    check(run("warptounit",warper,true) && nearReference(warper->GetMapCoords()) && warper->GetMapCoords()!=center,"teleport near incoming attacker");
    check(run("jumptounit",jumper) && flightNear(jumper),"vehicle jumps toward event target");
    check(run("ejecttounit",ejectee) && flightNear(ejectee),"unit ejects toward event target");
    check(run("passengerstounit",carrier) && flightNear(passenger),"passengers eject toward event target");
}
const CellStruct island{84,90};
UnitClass* orderTester=nullptr;
bool forceFireHeld=false;
void startOrderTest(HouseClass* house) {
    check(skills.contains("orderwarp") && skills.contains("attackmark"),"parsed order triggers");
    orderTester=static_cast<UnitClass*>(place(UnitTypeClass::Find("MTNK"),house,{66,90}));
    orderTester->Health=orderTester->EstimatedHealth=20000;
    auto enemy=place(UnitTypeClass::Find("HTNK"),HouseClass::FindByPlayerAt(HouseClass::PlayerAtB),{64,90});
    grantToUnit(orderTester,PassiveGrant{{"orderwarp","attackmark"},-1});
    auto attack=[&](TargetClass target) {
        EventClass command(house->ArrayIndex,TargetClass(orderTester),Mission::Attack,target,TargetClass{},TargetClass{});
        command.IsExecuted=false;
        reinterpret_cast<void(__thiscall*)(EventClass*)>(0x4C6CB0)(&command);
    };
    auto count=[&]() {return std::count_if(pending.begin(),pending.end(),[](const Event& e){return e.trigger=="onattackorder";});};
    auto before=count();
    attack(TargetClass(enemy));
    check(count()==before+1 && pending.back().victim==enemy->UniqueID && pending.back().hasImpact,"attack order captures unit once");
    CellStruct ground{60,90};
    attack(TargetClass(ground));
    check(count()==before+2 && !pending.back().victim && CellClass::Coord2Cell(pending.back().impact)==ground,"force attack captures ground once");
    dispatch();
    for(short dy=-1;dy<=1;++dy) for(short dx=-1;dx<=1;++dx) if(dx || dy)
        place(BuildingTypeClass::Find("GAPILL"),house,{short(island.X+dx),short(island.Y+dy)});
    MapClass::Instance.Update_Pathfinding_1();
    ObjectClass::CurrentObjects.Clear();orderTester->Select();
    auto cell=MapClass::Instance.GetCellAt(island);
    DisplayClass::Instance.LeftMouseButtonUp(cell->GetCoordsWithBridge(),island,nullptr,Action::Move,0);
}
}
DEFINE_HOOK(0x53EC90,SF_TestOrderForceFireKey,5) {
    if(!forceFireHeld || R->ECX<int>()!=(GameOptionsClass::Instance.KeyForceFire1&0xff)) return 0;
    R->EAX(0x8000);
    return 0x53ECA0;
}
DEFINE_HOOK(0x55B4EB,SF_TestChronoTeleport,5) {
    if(GetFileAttributesA("Starfall.test")==INVALID_FILE_ATTRIBUTES) return 0;
    int f=Unsorted::CurrentFrame;
    auto house=HouseClass::CurrentPlayer;
    bool loading=GetFileAttributesA("reload.flag")!=INVALID_FILE_ATTRIBUTES;
    if(!loading && f==35) startOrderTest(house);
    if(!loading && f==65) check(orderTester && orderTester->GetMapCoords()==island,"map click teleports into enclosed unreachable cell");
    if(!loading && f==66) {
        CellStruct clicked{62,89},nearby{83,92};
        check(orderTester->CellClickedAction(Action::Move,&clicked,&nearby,false),"native order accepts different cell arguments");
    }
    if(!loading && f==95) check(orderTester->GetMapCoords()==CellStruct{62,89},"split cell order retains clicked cell");
    if(!loading && f==96) {
        auto opponent=HouseClass::FindByPlayerAt(HouseClass::PlayerAtB);
        auto enemy=place(UnitTypeClass::Find("HTNK"),opponent,{64,86});
        enemy->Health=enemy->EstimatedHealth=10000;
        check(orderTester->ObjectClickedAction(Action::Attack,enemy,false),"native click attacks unit");
    }
    if(!loading && f==130) {
        check(triggerTotals[orderTester->UniqueID]["attackmark"]==3,"one attack event despite native firing");
        CellStruct ground{61,86};
        forceFireHeld=true;
        auto action=orderTester->MouseOverCell(&ground);
        check(action==Action::Attack,"native force-fire cursor");
        DisplayClass::Instance.LeftMouseButtonUp(MapClass::Instance.GetCellAt(ground)->GetCoords(),ground,nullptr,action,0);
        forceFireHeld=false;
    }
    if(!loading && f==170) {
        check(triggerTotals[orderTester->UniqueID]["attackmark"]==4,"one attack event for native ground click");
    }
    if(f==20 && !loading) {
        Research::ensureReady();
        check(skills.contains("fixedwarp") && skills.contains("scriptwarp") &&
              !skills.contains("badcoordinates") && !skills.contains("badradius"),"config validation");
        checkObjectDestinations(house);
        checkMoveDestination(house);
        auto carrier=static_cast<UnitClass*>(place(UnitTypeClass::Find("BFRT"),house,{46,72}));
        auto peer=place(UnitTypeClass::Find("MTNK"),house,{49,74});
        auto passenger=static_cast<FootClass*>(InfantryTypeClass::Find("E1")->CreateObject(house));
        carrier->EnterAsPassenger(passenger);passenger->Transporter=carrier;
        auto gi=place(InfantryTypeClass::Find("E1"),house,{48,70});
        auto blocker=place(BuildingTypeClass::Find("GAPOWR"),house,{50,65});
        grantToUnit(carrier,PassiveGrant{{"fixedwarp"},-1});
        grantToUnit(gi,PassiveGrant{{"scriptwarp"},-1});
        capture("ondeploy",carrier,nullptr,carrier,carrier,0);dispatch();
        auto a=CellClass::Coord2Cell(carrier->ChronoDestCoords);
        check(carrier->IsImmobilized && a==CellStruct{50,70},"exact destination");
        capture("onfire",gi,peer,gi,peer,0);dispatch();
        auto b=CellClass::Coord2Cell(peer->ChronoDestCoords);
        int dx=b.X-a.X,dy=b.Y-a.Y;
        check(peer->IsImmobilized && dx*dx+dy*dy==1,"distinct fallback");
        auto g=CellClass::Coord2Cell(gi->ChronoDestCoords);
        int gx=g.X-50,gy=g.Y-65;
        check(gi->IsImmobilized && gx*gx+gy*gy>0 && gx*gx+gy*gy<=9 &&
              !MapClass::Instance.GetCellAt(g)->GetBuilding(),"Lua moves target");
        std::ofstream("teleport.ids")<<carrier->UniqueID<<" "<<peer->UniqueID<<" "<<gi->UniqueID<<" "<<passenger->UniqueID<<" "<<blocker->UniqueID<<" "<<b.X<<" "<<b.Y<<" "<<g.X<<" "<<g.Y;
        check(ScenarioClass::SaveGame("Saved Games\\Teleport.sav",L"ChronoTeleport"),"saved in transit");
    }
    if(f==240) {
        DWORD a,b,c,p,d; CellStruct peerCell{},giCell{};
        std::ifstream("teleport.ids")>>a>>b>>c>>p>>d>>peerCell.X>>peerCell.Y>>giCell.X>>giCell.Y;
        Objects live;for(auto u:TechnoClass::Array) if(alive(u)) live.emplace(u->UniqueID,u);
        auto at=[&](DWORD id,CellStruct pos) {
            auto u=findLive(live,id);
            return u && u->Owner==house && u->IsOnMap && !u->IsImmobilized && u->GetMapCoords()==pos;
        };
        check(at(a,{50,70}) && at(b,peerCell) && at(c,giCell),"all arrive with original identity");
        auto passenger=findLive(live,p);
        check(MapClass::Instance.GetCellAt(CellStruct{50,65})->GetBuilding()==findLive(live,d) && passenger && passenger->Transporter==live.at(a) &&
              live.at(a)->Passengers.NumPassengers==1,"blocker and passengers intact");
        TerminateProcess(GetCurrentProcess(),0);
    }
    return 0;
}
