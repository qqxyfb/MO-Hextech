#include "../../../src/Starfall.cpp"

namespace {
DWORD outerId,innerId,soldierId,enemyId,directId;
int startFrame;
void issue(TechnoClass* source,Mission mission,AbstractClass* aim=nullptr) {
    auto target=mission==Mission::Attack?aim:nullptr;
    auto dst=mission==Mission::Move?aim:nullptr;
    EventClass command(source->Owner->ArrayIndex,TargetClass(source),mission,TargetClass(target),TargetClass(dst),TargetClass{});
    if(mission==Mission::Stop) {command.Type=EventType::Idle;command.Idle.Whom=TargetClass(source);}
    command.IsExecuted=false;
    reinterpret_cast<void(__thiscall*)(EventClass*)>(0x4C6CB0)(&command);
}
CellStruct origin{};
bool mountFired=false;
void check(bool ok,const char* label) {
    std::ofstream("nested-open-topped.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<label<<'\n';
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
TechnoClass* find(DWORD id) {
    for(auto u:TechnoClass::Array) if(u->UniqueID==id) return u;
    return nullptr;
}
TechnoClass* place(const char* id,HouseClass* house,int x,int y) {
    auto type=TechnoTypeClass::Find(id);
    auto unit=type?static_cast<TechnoClass*>(type->CreateObject(house)):nullptr;
    CellStruct pos{short(origin.X+x),short(origin.Y+y)};
    auto cell=MapClass::Instance.TryGetCellAt(pos);
    check(unit && cell && unit->Unlimbo(cell->GetCoordsWithBridge(),DirType::North),"placed fixture");
    unit->QueueMission(Mission::Sleep,false);
    return unit;
}
FootClass* addPassenger(UnitClass* carrier,const char* id) {
    auto p=static_cast<FootClass*>(TechnoTypeClass::Find(id)->CreateObject(carrier->Owner));
    check(p!=nullptr,"created passenger");
    carrier->EnterAsPassenger(p);p->Transporter=carrier;
    if(!p->InOpenToppedTransport) carrier->EnteredOpenTopped(p);
    p->SetLocation(carrier->GetCoords());
    return p;
}
}
DEFINE_HOOK(0x55B4EB,SF_TestNestedOpenTopped,5) {
    if(GetFileAttributesA("Starfall.test")==INVALID_FILE_ATTRIBUTES) return 0;
    const int frame=Unsorted::CurrentFrame;
    const bool loading=GetFileAttributesA("reload.flag")!=INVALID_FILE_ATTRIBUTES;
    auto owner=HouseClass::FindByPlayerAt(HouseClass::PlayerAtA);
    auto foe=HouseClass::FindByPlayerAt(HouseClass::PlayerAtB);
    if(loading && !startFrame) {
        std::ifstream("nested.ids")>>outerId>>innerId>>soldierId>>enemyId>>directId;
        startFrame=frame;
    }
    if(!loading && frame==30) {
        Research::ensureReady();
        bool clear=false;
        for(short y=35;!clear && y<85;++y) for(short x=30;!clear && x<85;++x) {
            bool empty=true;
            for(short dy=0;empty && dy<16;++dy) for(short dx=0;empty && dx<22;++dx) {
                CellStruct p{short(x+dx),short(y+dy)};auto cell=MapClass::Instance.TryGetCellAt(p);
                empty=cell && MapClass::Instance.IsWithinUsableArea(p,false) && !cell->FirstObject &&
                    !cell->SlopeIndex && cell->LandType!=LandType::Water;
            }
            if(empty) {origin={x,y};clear=true;}
        }
        check(clear,"clear fixture area");
        auto outer=static_cast<UnitClass*>(place("BFRT",owner,6,6));
        auto inner=static_cast<UnitClass*>(place("BFRT",owner,18,6));
        auto enemy=place("MTNK",foe,13,6);
        enemy->Health=10000;
        enemy->RearmTimer.Start(2000);
        auto gi=static_cast<FootClass*>(place("E1",owner,16,6));
        PassiveAction attachment{};
        attachment.mountSlot="mount";
        check(Mount::create(gi,attachment,nullptr,UnitTypeClass::Find("MTNK")),"create mount");
        attachment.mountSlot="silent";attachment.transportFire=false;
        check(Mount::create(gi,attachment,nullptr,UnitTypeClass::Find("MTNK")),"create disabled mount");
        gi->Limbo();inner->EnterAsPassenger(gi);gi->Transporter=inner;
        if(!gi->InOpenToppedTransport) inner->EnteredOpenTopped(gi);
        gi->SetLocation(inner->GetCoords());
        auto direct=addPassenger(outer,"E1");
        inner->Limbo();
        outer->EnterAsPassenger(inner);inner->Transporter=outer;
        if(!inner->InOpenToppedTransport) outer->EnteredOpenTopped(inner);
        auto dest=outer->GetMapCoords();dest.X+=4;
        outer->SetDestination(MapClass::Instance.GetCellAt(dest),true);
        outer->ForceMission(Mission::Move);
        outerId=outer->UniqueID;innerId=inner->UniqueID;soldierId=gi->UniqueID;
        enemyId=enemy->UniqueID;directId=direct->UniqueID;startFrame=frame;
        std::ofstream("nested.ids")<<outerId<<' '<<innerId<<' '<<soldierId<<' '<<enemyId<<' '<<directId;
    }
    if(!startFrame || frame<=startFrame+2) return 0;
    auto outer=find(outerId),inner=find(innerId),gi=find(soldierId),enemy=find(enemyId),direct=find(directId);
    if(frame==startFrame+3) {
        check(ActSp::NestedOpenTopped::enabled,"configuration");
        check(outer && inner && gi && enemy && direct && gi->Transporter==inner && inner->Transporter==outer,"chain");
    }
    Mount::bindLoaded();
    if(frame==startFrame+3) check(UnitMount::links.size()==2,"both mounts present");
    auto& link=UnitMount::links.begin()->second;
    auto child=link.child,silent=UnitMount::links.rbegin()->second.child;
    if(!mountFired && child->Target==enemy && child->RearmTimer.GetTimeLeft()>0) {
        check(link.carrierId==outerId && child->InLimbo && !child->Transporter &&
            std::abs(child->Location.X-outer->Location.X)<64 && inner->Passengers.NumPassengers==1 &&
            outer->Passengers.NumPassengers==2,"mount auto fire from outer carrier");
        mountFired=true;
    }
    if(mountFired && (loading || outer->GetMapCoords().X==origin.X+10) && gi->Target==enemy && gi->RearmTimer.GetTimeLeft()>0 && frame>startFrame+12) {
        check(true,loading?"loaded automatic fire":"nested automatic fire");
        gi->RearmTimer.Stop();
        check(std::abs(gi->Location.X-outer->Location.X)<64 && gi->Location.Y==outer->Location.Y,"outer origin");
        check(!silent->Target && silent->RearmTimer.GetTimeLeft()==0,"disabled mount holds fire");
        issue(outer,Mission::Stop);Mount::tick();
        check(!child->Target && !link.ordered,"outer stop");
        issue(outer,Mission::Attack,enemy);child->RearmTimer.Stop();Mount::tick();
        check(link.ordered==enemy && child->RearmTimer.GetTimeLeft()>0,"outer attack");
        auto pos=outer->GetMapCoords();pos.Y+=2;
        auto ground=MapClass::Instance.GetCellAt(pos);
        issue(outer,Mission::Attack,ground);child->RearmTimer.Stop();Mount::tick();
        check(link.groundOrder==pos && child->Target==ground && child->RearmTimer.GetTimeLeft()>0,"outer ground attack");
        issue(outer,Mission::Move,ground);Mount::tick();
        check(!child->Target && link.groundOrder.X<0,"outer move interrupts attack");
        issue(outer,Mission::Stop);Mount::tick();
        ActSp::NestedOpenTopped::enabled=false;
        child->RearmTimer.Stop();Mount::tick();
        check(!child->Target && !link.ordered && child->InLimbo && !child->RearmTimer.GetTimeLeft(),"nested mount blocked");
        check(gi->GetFireError(enemy,0,false)==FireError::ILLEGAL,"disabled");
        check(direct->GetFireError(enemy,0,false)!=FireError::ILLEGAL,"direct passenger unaffected");
        ActSp::NestedOpenTopped::enabled=true;
        inner->InOpenToppedTransport=false;
        check(gi->GetFireError(enemy,0,false)==FireError::ILLEGAL,"closed carrier");
        Mount::tick();
        check(!link.carrierId && child->InLimbo && !child->RearmTimer.GetTimeLeft(),"closed mount blocked");
        inner->InOpenToppedTransport=true;
        Mount::tick();
        if(!loading) {
            issue(outer,Mission::Stop);Mount::tick();child->RearmTimer.Stop();
            gi->RearmTimer.Stop();gi->SetTarget(nullptr);
            check(ScenarioClass::SaveGame("Saved Games\\NestedOpenTopped.sav",L"Nested OpenTopped"),"save");
        } else {
            auto p=static_cast<UnitClass*>(outer)->RemoveFirstPassenger();
            check(p==inner,"unload order");
            outer->ExitedOpenTopped(p);p->Transporter=nullptr;
            pos=outer->GetMapCoords();pos.Y+=2;
            check(p->Unlimbo(MapClass::Instance.GetCellAt(pos)->GetCoordsWithBridge(),DirType::North) &&
                gi->Transporter==p && gi->InOpenToppedTransport && !p->InOpenToppedTransport,"unload");
            Mount::tick();
            check(link.carrierId==innerId && !link.ordered,"inner control restored");
            issue(inner,Mission::Attack,enemy);child->RearmTimer.Stop();Mount::tick();
            check(link.ordered==enemy && child->RearmTimer.GetTimeLeft()>0,"inner attack");
        }
        TerminateProcess(GetCurrentProcess(),0);
    }
    if(frame>startFrame+250) {
        std::ofstream("nested-open-topped.log",std::ios::app)<<"mount fired="<<mountFired<<" gi target="<<(gi->Target==enemy)
            <<" carrier="<<link.carrierId<<" child target="<<(child->Target==enemy)<<" child rearm="<<child->RearmTimer.GetTimeLeft()<<'\n';
        check(false,"automatic fire timeout");
    }
    return 0;
}
