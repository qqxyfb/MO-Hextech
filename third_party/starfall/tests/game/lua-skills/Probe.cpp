#include "../../../src/Starfall.cpp"
#include <EventClass.h>
namespace {
DWORD orderTank=0,orderTarget=0;
int unitShots=0,groundShots=0;
void healOccupants(TechnoClass* holder) {
    grantToUnit(holder,PassiveGrant{{"healoccupants"},-1});
    tickGains();
    dispatch();
}
void check(bool ok,const char* name) {
    std::ofstream("lua-skills.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<name<<"\n";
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
template<class T> T* place(TechnoTypeClass* type,HouseClass* house,short x,short y) {
    if(!type) check(false,"fixture rules type exists");
    auto u=static_cast<T*>(type->CreateObject(house));
    auto cell=MapClass::Instance.TryGetCellAt(CellStruct{x,y});
    check(u && cell && u->Unlimbo(cell->GetCoordsWithBridge(),DirType::North),"place unit");
    if(u->WhatAmI()==AbstractType::Unit) u->IronCurtain(300,house,false);
    return u;
}
}
namespace {
void checkDamageLookup(TechnoClass* victim, TechnoClass* attacker, const string& callback, bool needsArea) {
    const auto& skill=skills.at("damagescript");
    auto& module=scriptModules.at(skill.actions.front().script);
    int damage=20;
    auto event=eventSnapshot("onbeforetakedamage",victim,attacker,attacker,victim,damage);
    ScriptActions::Frame frame{skill,event,nullptr,1,&damage};
    ScriptRuntime::Call call{&module,nullptr,&callback,ScriptActions::invoke,&frame};
    string error;
    check(ScriptRuntime::run(call,error) && frame.changed && damage==19,callback.c_str());
    check(frame.nearbySnapshot.has_value()==needsArea,"world snapshot only for area query");
}
}

DEFINE_HOOK(0x6FF66C,SF_TestLuaOrderShot,6) {
    auto firer=R->ESI<TechnoClass*>();
    if(orderTank && firer->UniqueID==orderTank && firer->Target) {
        if(firer->Target->UniqueID==orderTarget) ++unitShots;
        if(firer->Target==MapClass::Instance.GetCellAt(CellStruct{55,70})) ++groundShots;
    }
    return 0;
}
DEFINE_HOOK(0x55B4EB,SF_TestLuaSkills,5) {
    if(GetFileAttributesA("Starfall.test")==INVALID_FILE_ATTRIBUTES) return 0;
    const bool loading=GetFileAttributesA("reload.flag")!=INVALID_FILE_ATTRIBUTES;
    static InfantryClass* gi=nullptr;
    static UnitClass *nearTank=nullptr,*farTank=nullptr,*enemy=nullptr,*second=nullptr;
    static int start=0;
    auto frame=Unsorted::CurrentFrame;
    auto human=HouseClass::FindByPlayerAt(HouseClass::PlayerAtA);
    auto foe=HouseClass::FindByPlayerAt(HouseClass::PlayerAtB);
    if(!loading && frame==20) {
        auto infantry=InfantryTypeClass::Find("E1");auto tank=UnitTypeClass::Find("MTNK");
        gi=place<InfantryClass>(infantry,human,48,70);
        nearTank=place<UnitClass>(tank,human,49,70);second=place<UnitClass>(tank,human,48,72);
        farTank=place<UnitClass>(tank,human,60,75);enemy=place<UnitClass>(tank,foe,49,71);enemy->Deactivate();
        auto post=place<BuildingClass>(BuildingTypeClass::Find("NABNKR"),human,70,69);
        for(auto type:{"E1","E2"}) {
            auto soldier=place<InfantryClass>(InfantryTypeClass::Find(type),human,69,69);
            soldier->Health=20;
            using EnterGarrison=void (__thiscall*)(InfantryClass*,BuildingClass*);
            reinterpret_cast<EnterGarrison>(0x522910)(soldier,post);
        }
        post->Health=100;
        healOccupants(post);
        check(post->Occupants.Count==2 && post->Occupants[0]->Health==30 && post->Occupants[1]->Health==30 &&
              post->Health==100,"INI heals both direct garrison occupants exactly once");
        const CellStruct bunkerCell{72,75};
        check(BuildingSpawn::createAt(BuildingTypeClass::Find("NATBNK"),human,bunkerCell),"built tank bunker");
        auto bunker=MapClass::Instance.GetCellAt(bunkerCell)->GetBuilding();
        auto occupant=static_cast<UnitClass*>(tank->CreateObject(human));
        check(occupant && occupant->Unlimbo(MapClass::Instance.GetCellAt(CellStruct{71,76})->GetCoords(),DirType::North),"placed bunker tank");
        occupant->QueueMission(Mission::Enter,true);
        occupant->SetDestination(bunker,true);
        check(ownsPassive(gi,"sf_fieldcommander") && skills.contains("eatscript") &&
              !skills.contains("missingfunction"),"registration");
        grantToUnit(nearTank,PassiveGrant{{"promotionreward"},-1});
        start=Research::balance(human->ArrayIndex);
    }
    if(!loading && frame==24) {
        grantToUnit(gi,PassiveGrant{{"orderscript"},-1});tickGains();dispatch();
    }
    if(!loading && frame==80) {
        std::ofstream("lua-skills.log",std::ios::app)<<"deployed "<<gi->IsDeployed()<<" rank near/second/gi/far/enemy "
            <<nearTank->Veterancy.Veterancy<<" "<<second->Veterancy.Veterancy<<" "<<gi->Veterancy.Veterancy<<" "
            <<farTank->Veterancy.Veterancy<<" "<<enemy->Veterancy.Veterancy<<"\n";
        check(nearTank->Veterancy.IsVeteran() && second->Veterancy.IsVeteran() && gi->Veterancy.IsRookie() &&
              farTank->Veterancy.IsRookie() && enemy->Veterancy.IsRookie(),"deploy promotion and filters");
        check(Research::balance(human->ArrayIndex)==start+7,"promotion event");
        grantToUnit(nearTank,PassiveGrant{{"damagescript","brokenscript","eatscript","interceptedorder"},-1});
        auto& params=skills.at("damagescript").scriptParams;
        params["output"]=std::to_string(human->PowerOutput);
        params["drain"]=std::to_string(human->PowerDrain);
        params["credits"]=std::to_string(human->Available_Money());
        params["points"]=std::to_string(Research::balance(human->ArrayIndex));
        params["enemycredits"]=std::to_string(foe->Available_Money());
        params["enemypoints"]=std::to_string(Research::balance(foe->ArrayIndex));
        checkDamageLookup(nearTank,enemy,"damageOnly",false);
        checkDamageLookup(nearTank,enemy,"damageParticipants",false);
        checkDamageLookup(nearTank,nullptr,"damageParticipants",false);
        checkDamageLookup(nearTank,enemy,"damageArea",true);
        check(adjustPendingDamage("onbeforedealdamage",nearTank,enemy,nearTank,enemy,31)==15,"synchronous damage");
        capture("ontakedamage",nearTank,enemy,enemy,nearTank,1);dispatch();
        std::ifstream log("Starfall.log");string errors((std::istreambuf_iterator<char>(log)),{});
        check(errors.find("deliberate fixture error")!=string::npos && errors.find("Checks.lua:")!=string::npos,"error isolation");
        check(errors.find("unit orders unavailable during damage interception")!=string::npos,"damage interception rejects unit orders");
        auto cargo=static_cast<UnitClass*>(UnitTypeClass::Find("BFRT")->CreateObject(human));
        auto rider=static_cast<InfantryClass*>(InfantryTypeClass::Find("E1")->CreateObject(human));
        rider->Health=23;
        cargo->EnterAsPassenger(rider);rider->Transporter=cargo;
        nearTank->EnterAsPassenger(cargo);cargo->Transporter=nearTank;
        cargo->Health=40;
        healOccupants(nearTank);
        check(cargo->Health==50 && rider->Health==23,"INI heals direct vehicle cargo and skips nested rider");
        grantToUnit(cargo,PassiveGrant{{"cargobuff"},-1});changeStacks(cargo->UniqueID,"cargobuff",3,INT_MAX);
        capture("onfire",nearTank,enemy,nearTank,enemy,0);dispatch();
        check(nearTank->Passengers.NumPassengers==1 && !ownsPassive(nearTank,"cargobuff"),"INI count");
        auto scout=place<UnitClass>(UnitTypeClass::Find("MTNK"),human,59,69);
        auto dummy=place<UnitClass>(UnitTypeClass::Find("HTK"),foe,54,71);
        dummy->IronCurtainTimer.Stop();dummy->Health=10000;dummy->Deactivate();
        auto actor=place<InfantryClass>(InfantryTypeClass::Find("E1"),human,64,69);
        grantToUnit(scout,PassiveGrant{{"orderscript"},-1});tickGains();dispatch();
        check(scout->Destination==MapClass::Instance.GetCellAt(CellStruct{56,69}),"Lua movement destination accepted");
        check(farTank->PrimaryFacing.Current()==DirStruct(DirType::West),"Lua yaw points west");
        auto tilted=bodyPixels(farTank);
        auto tilt=ForceMove::scriptTilt(farTank->UniqueID);
        ForceMove::scriptTilts.erase(farTank->UniqueID);
        auto flat=bodyPixels(farTank);
        auto forward=farTank->AngleRotatedForwards,side=farTank->AngleRotatedSideways;
        farTank->AngleRotatedForwards-=static_cast<float>(25.5*Math::Pi/180);
        farTank->AngleRotatedSideways-=static_cast<float>(15*Math::Pi/180);
        auto expected=bodyPixels(farTank);
        farTank->AngleRotatedForwards=forward;farTank->AngleRotatedSideways=side;
        ForceMove::scriptTilts.emplace(farTank->UniqueID,tilt);
        check(tilted!=flat && tilted==expected && tilt.pitch==25.5 && tilt.roll==-15,"Lua pitch and roll match native voxel pixels");
        auto art=actor->Type->Sequence->GetSequence(Sequence::FireUp);
        int offset=reinterpret_cast<int(__thiscall*)(InfantryClass*)>(0x518D80)(actor)-art.StartFrame;
        check(Stun::remaining(actor)==20 && actor->SequenceAnim!=Sequence::FireUp &&
              InfantryCastArt::playing.contains(actor->UniqueID) && offset>=0 && offset<8*art.FacingMultiplier &&
              !(offset%art.FacingMultiplier),"Lua one-shot pose while stunned");
        capture("onfire",nearTank,enemy,nearTank,enemy,0);
        std::ofstream("lua-skills.id")<<nearTank->UniqueID<<" "<<Research::balance(human->ArrayIndex)<<" "<<scout->UniqueID<<" "<<dummy->UniqueID<<" "<<actor->UniqueID;
        check(ScenarioClass::SaveGame("Saved Games\\LuaSkills.sav",L"Lua Skills"),"saved");
        TerminateProcess(GetCurrentProcess(),0);
    }
    if(loading && frame==85) {
        DWORD id,idActor;int balance;std::ifstream("lua-skills.id")>>id>>balance>>orderTank>>orderTarget>>idActor;
        for(auto unit:InfantryClass::Array) if(unit->UniqueID==idActor) gi=unit;
        check(gi && Stun::remaining(gi)==15 && gi->CurrentMission==Mission::Sleep,"Lua stun restored");
        gi->ForceMission(Mission::Move);
        gi->SetDestination(MapClass::Instance.GetCellAt(CellStruct{65,69}),true);
        check(!gi->Destination && gi->CurrentMission==Mission::Sleep && !ActiveSkills::readyCaster(gi,human),
              "stun blocks native orders");
        for(auto unit:UnitClass::Array) if(unit->UniqueID==id) nearTank=unit;
        check(nearTank && nearTank->Passengers.NumPassengers==0 && stackCount(id,"cargobuff")==2 &&
              Research::balance(human->ArrayIndex)==balance+3,"loaded action chain");
        check(nearTank->IsIronCurtained() && nearTank->IronCurtainTimer.GetTimeLeft()>590,"Lua iron curtain");
        dispatch();check(Research::balance(human->ArrayIndex)==balance+3,"no duplicate callback");
    }
    if(loading && frame==100) {
        check(ForceMove::scriptTilts.empty() && scriptTimers.state.contains({orderTank,"orderscript","tiltReset"}),
              "Lua saved tilt reset independently of yaw");
        check(gi && !Stun::remaining(gi) && gi->CurrentMission!=Mission::Sleep &&
              ActiveSkills::readyCaster(gi,human),"stun expires on time");
        gi->ForceMission(Mission::Move);
        auto cell=MapClass::Instance.GetCellAt(CellStruct{65,69});
        gi->SetDestination(cell,true);
        check(gi->Destination==cell,"movement restored after stun");
    }
    if(loading && frame==330) {
        auto bunker=MapClass::Instance.GetCellAt(CellStruct{72,75})->GetBuilding();
        check(bunker && bunker->BunkerLinkedItem,"tank entered its bunker after loading");
        bunker->BunkerLinkedItem->Health=40;
        healOccupants(bunker);
        check(bunker->BunkerLinkedItem->Health==50,"INI heals the parked bunker tank after loading");
        const auto& state=scriptTimers.state;
        check(state.contains({orderTank,"orderscript","attackIssued"}) && unitShots>0,"Lua unit reached destination and fired at ordered unit after load");
        std::ofstream("lua-skills.log",std::ios::app)<<"ordered shots: unit="<<unitShots<<" ground="<<groundShots<<'\n';
        check(state.contains({orderTank,"orderscript","groundIssued"}) && groundShots>0,"Lua unit fired at ordered ground cell");
        TerminateProcess(GetCurrentProcess(),0);
    }
    return 0;
}
