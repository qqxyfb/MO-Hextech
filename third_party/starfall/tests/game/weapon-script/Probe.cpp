#include "../../../src/Starfall.cpp"

namespace {
DWORD shooterId=0;
int nativeShots=0;
LaserDrawClass* lastLaser=nullptr;
CoordStruct sourceAt(CellStruct cell,int dx,int dy,int height) {
    auto& map=MapClass::Instance;
    auto p=map.GetCellAt(cell)->GetCoords();
    p.X+=dx;p.Y+=dy;
    p.Z=map.GetCellFloorHeight(p);
    p=map.GetCellAt(p)->FixHeight(p);
    p.Z+=height;
    return p;
}
void checkVolley(bool ok,const char* label) {
    std::ofstream("weapon-script.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<label<<"\n";
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
void testSpawnInside(HouseClass* house) {
    Skill rules{};rules.trigger="onfire";
    ScriptFields fields{{"action","spawnunit"},{"action.inside","yes"},{"action.unittype","E1"},{"action.count","32"}};
    checkVolley(readAction(rules,"inside-test",&fields),"parse inside spawn");
    std::ofstream snapshot("inside-seats.txt");
    for(const char* id:{"FV","NABNKR","YAPOWR"}) {
        auto type=TechnoTypeClass::Find(id);
        auto host=type?static_cast<TechnoClass*>(type->CreateObject(house)):nullptr;
        CellStruct at{short(id[0]=='F'?55:id[0]=='N'?60:67),73};
        checkVolley(host && host->Unlimbo(MapClass::Instance.GetCellAt(at)->GetCoords(),DirType::North),"interior host placed");
        host->ForceMission(Mission::Guard);
        Event event{};event.holder=host->UniqueID;event.owner=house->ArrayIndex;
        Objects live{{host->UniqueID,host}};
        checkVolley(apply(rules.actions.front(),event,host,live,0) && !event.spawned.empty(),id);
        size_t count=0;
        visitDirectOccupants(host,[&](TechnoClass* child){
            checkVolley(child->InLimbo && live.contains(child->UniqueID),"spawned occupant is inside");
            ++count;
        });
        for(auto child:event.spawned) snapshot<<host->UniqueID<<" "<<child<<"\n";
        checkVolley(count==event.spawned.size(),"only successful entries recorded");
        checkVolley(!apply(rules.actions.front(),event,host,live,0) && event.spawned.empty(),"full host rejects extra spawn");
    }
}
int state(DWORD id,const char* key) {
    auto it=scriptTimers.state.find({id,"@weapon:105mm",key});
    return it==scriptTimers.state.end()?-1:static_cast<int>(it->second.integer);
}
}
DEFINE_HOOK(0x54FE60,SF_TestLuaOriginLaser,6) {
    lastLaser=R->ECX<LaserDrawClass*>();
    return 0;
}
DEFINE_HOOK(0x6FF66C,SF_TestNativeVolley,6) {
    if(shooterId==R->ESI<TechnoClass*>()->UniqueID) ++nativeShots;
    return 0;
}
DEFINE_HOOK(0x55B4EB,SF_TestWeaponScriptFrame,5) {
    const int f=Unsorted::CurrentFrame;
    if(f!=22 && f!=32 && f!=37 && f!=210) return 0;
    bool loading=GetFileAttributesA("reload.flag")!=INVALID_FILE_ATTRIBUTES;
    auto player=HouseClass::FindByPlayerAt(HouseClass::PlayerAtA);
    UnitClass* tank=nullptr;
    for(auto unit:UnitClass::Array) if(unit->Owner==player && !_stricmp(unit->Type->ID,"MTNK") &&
        (f==22 || state(unit->UniqueID,"count")>0)) {tank=unit;break;}
    checkVolley(tank!=nullptr,"shooter");
    shooterId=tank->UniqueID;
    auto weapon=tank->GetWeapon(0)->WeaponType;
    checkVolley(weaponFireScripts.contains(weapon) && weapon->Burst==3,"map weapon callback registered");
    auto cell=tank->GetMapCoords();cell.Y+=3;cell.X+=1;
    auto ground=MapClass::Instance.GetCellAt(cell);
    auto spawnTarget=[&]() {
        auto dummy=static_cast<UnitClass*>(tank->Type->CreateObject(HouseClass::FindByPlayerAt(HouseClass::PlayerAtB)));
        checkVolley(dummy && dummy->Unlimbo(ground->GetCoordsWithBridge(),DirType::North),"placed target");
        dummy->Health=30000;dummy->Deactivate();dummy->DiscoveredBy(player);
        return dummy;
    };
    if(f==22 && !loading) {
        // Exercise precedence against a real weapon setting as well as the unmodified Lua call.
        auto ini=CCINIClass::INI_Rules;
        ini->WriteString(weapon->ID,"FireOrigin","Target");
        ini->WriteString(weapon->ID,"FireOrigin.Offset","0,0,512");
        FireOrigin::readRules();
        auto dummy=spawnTarget();
        auto point=dummy->GetMapCoords();
        grantToUnit(tank,PassiveGrant{{"shotcounter"},-1});
        const auto direction=tank->GetTargetDirection(dummy);
        tank->PrimaryFacing.SetCurrent(direction);
        tank->SecondaryFacing.SetCurrent(direction);
        tank->Ammo=10;
        tank->RearmTimer.Stop();
        checkVolley(tank->GetFireError(dummy,0,false)==FireError::OK,"ready and facing target");
        tank->Fire(dummy,0);
        int fullDelay=tank->RearmTimer.GetTimeLeft();
        tank->Fire(dummy,0);
        dispatch();
        checkVolley(state(shooterId,"target")==static_cast<int>(dummy->UniqueID) &&
            state(shooterId,"x")==point.X && state(shooterId,"y")==point.Y,"live target and snapshot");
        checkVolley(state(shooterId,"count")==1 && tank->Ammo==9 && fullDelay>=20 && tank->CurrentBurstIndex==0 &&
            Research::balance(player->ArrayIndex)==1 && nativeShots==0 && dummy->Health==30000,"one volley and full rearm");

        bool direct=false,preset=false,self=false;
        for(auto shot:BulletClass::Array) if(shot->Owner==tank && shot->WeaponType==weapon) {
            if(shot->Target==dummy && shot->SourceCoords==sourceAt(point,64,-64,1152)) direct=shot->Health==0;
            if(shot->Target==dummy && shot->SourceCoords==tank->GetCoords()) preset=shot->Health==37;
            if(shot->Target==tank && shot->SourceCoords==sourceAt(point,0,0,512)) self=shot->Health==weapon->Damage;
        }
        checkVolley(direct && preset && self,"per-shot origins and damage: explicit zero, INI formula and weapon default");
        tank->RearmTimer.Stop();tank->Ammo=0;
        tank->Fire(dummy,0);dispatch();
        checkVolley(state(shooterId,"count")==1 && !tank->RearmTimer.GetTimeLeft(),"empty ammo skips volley");
        tank->Ammo=9;tank->Fire(dummy,0);
        dummy->UnInit();dispatch();
        checkVolley(state(shooterId,"count")==2 && state(shooterId,"target")==0 &&
            state(shooterId,"x")==point.X && state(shooterId,"y")==point.Y,"lost target keeps snapshot");
        tank->RearmTimer.Stop();tank->Fire(ground,0);dispatch();
        checkVolley(state(shooterId,"count")==3 && state(shooterId,"target")==0 &&
            state(shooterId,"x")==cell.X && state(shooterId,"y")==cell.Y,"ground and lost targets");
        tank->RearmTimer.Stop();tank->Fire(ground,0);
        testSpawnInside(player);
        checkVolley(state(shooterId,"count")==3 && ScenarioClass::SaveGame("Saved Games\\WeaponScript.sav",L"WeaponScript"),
            "saved pending volley");
    }
    if(f==32) {
        std::ifstream seats("inside-seats.txt");DWORD container=0,passenger=0;int verified=0;
        while(seats>>container>>passenger) {
            bool inside=false;
            for(auto host:TechnoClass::Array) if(host->UniqueID==container)
                visitDirectOccupants(host,[&](TechnoClass* child){if(child->UniqueID==passenger && child->InLimbo) inside=true;});
            checkVolley(inside,"interior spawn retained");++verified;
        }
        checkVolley(verified>=3,"all interior hosts verified");
        checkVolley(state(shooterId,"count")==4 && state(shooterId,"finished")==4 &&
            state(shooterId,"followUp")==1 && state(shooterId,"lastX")==cell.X && state(shooterId,"lastY")==cell.Y,"restored callbacks and positions");
    }
    if(f==37) {
        auto dummy=spawnTarget();
        tank->SetTarget(dummy);tank->QueueMission(Mission::Attack,true);
    }
    if(f==210) {
        checkVolley(state(shooterId,"count")>=6 && state(shooterId,"count")<=11 && nativeShots==0,"repeated attack orders");
        auto wh=WarheadTypeClass::Find("SA");
        checkVolley(wh && wh->CellSpread==0 && ActionSequence::warheadScripts.contains(wh),"map binds default detonation function");
        auto at=tank->GetCoords();
        auto balance=Research::balance(player->ArrayIndex);
        auto last=ActionSequence::lastCast;
        PassiveAction hit{};hit.action="detonatewarhead";hit.warhead=wh;hit.amount=17;
        lastLaser=nullptr;
        checkVolley(weaponEffect(hit,tank,tank,at,at,player),"direct scripted warhead fired");
        checkVolley(ActionSequence::lastCast==last+1 && Research::balance(player->ArrayIndex)==balance+7,
                    "direct-only warhead uses map parameters and suppresses synchronous self-recursion");
        checkVolley(lastLaser && lastLaser->Source==sourceAt(tank->GetMapCoords(),64,0,768),
                    "casterless Lua laser renders at its explicit origin");

        auto target=tank->Target;
        checkVolley(target!=nullptr,"passive visual target");
        const auto muzzle=tank->GetFLH(0,CoordStruct::Empty);
        const auto aim=target->GetCenterCoords();
        PassiveAction shot{};
        shot.action="fireweapon";
        shot.weapon="PrismShot";
        lastLaser=nullptr;
        checkVolley(weaponEffect(shot,tank,target,aim,at,player) && lastLaser && lastLaser->Source==muzzle,
                    "passive laser renders at the default muzzle");

        shot.weapon="CoilBolt";
        const int bolts=EBolt::Array.Count;
        checkVolley(weaponEffect(shot,tank,target,aim,at,player) && EBolt::Array.Count==bolts+1 &&
                    EBolt::Array.Items[bolts]->Point1==muzzle,"passive electric bolt renders at the default muzzle");

        shot.weapon="CRM60";
        const int animations=AnimClass::Array.Count;
        checkVolley(weaponEffect(shot,tank,target,aim,at,player) && AnimClass::Array.Count==animations+1 &&
                    AnimClass::Array.Items[animations]->Location==muzzle,"passive machine gun draws its muzzle flash");
        TerminateProcess(GetCurrentProcess(),0);
    }
    return 0;
}
