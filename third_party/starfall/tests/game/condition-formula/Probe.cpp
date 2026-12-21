#include "../../../src/Starfall.cpp"
namespace {
void check(bool ok,const char* name) {
    std::ofstream("condition-formula.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<name<<"\n";
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
}
DEFINE_HOOK(0x55B4EB,SF_TestConditionFormula,5) {
    if(GetFileAttributesA("Starfall.test")==INVALID_FILE_ATTRIBUTES) return 0;
    int frame=Unsorted::CurrentFrame;
    bool loading=GetFileAttributesA("reload.flag")!=INVALID_FILE_ATTRIBUTES;
    if(!loading && frame>=25) {TerminateProcess(GetCurrentProcess(),0);return 0;}
    if((!loading && frame!=20) || (loading && frame!=30)) return 0;
    auto house=HouseClass::FindByPlayerAt(HouseClass::PlayerAtA);
    auto foe=HouseClass::FindByPlayerAt(HouseClass::PlayerAtB);
    DWORD id=0,recruitId=0;
    int savedBalance=0;
    if(loading) std::ifstream("condition-formula.id")>>id>>savedBalance>>recruitId;
    UnitClass *u=nullptr,*enemy=nullptr,*savedRecruit=nullptr;
    for(auto unit:UnitClass::Array) {
        if(!u && unit->Owner==house && !_stricmp(unit->Type->ID,"MTNK") && (!id || id==unit->UniqueID)) u=unit;
        if(!enemy && unit->Owner==foe) enemy=unit;
        if(loading && unit->UniqueID==recruitId) savedRecruit=unit;
    }
    check(u && enemy,"units");
    if(!loading) {
        check(skills.contains("stackgate") && skills.contains("valuesgate") && skills.contains("snapshotgate") &&
              !skills.contains("badsyntax") && !skills.contains("oldhealth") && !skills.contains("baddamagestate"),"configuration");
        check(!skills.contains("removeddamagegate"),"removed damage key disables passive");
        grantToUnit(u,PassiveGrant{{"stackgate","valuesgate","snapshotgate","eventdamagegate","targetgate","pendingdamagegate"},-1});
        for(int damage : {9,10,11}) {
            check(adjustPendingDamage("onbeforetakedamage",u,enemy,enemy,u,damage)==(damage<10?damage:0),"pending loss threshold");
        }
        changeStacks(u->UniqueID,"stackgate",3,5);tickStates();
        check(u->FirepowerMultiplier==1.0,"below stack threshold");
        changeStacks(u->UniqueID,"stackgate",1,5);tickStates();
        check(u->FirepowerMultiplier==2.0,"inclusive stack threshold");
        changeStacks(u->UniqueID,"stackgate",-1,5);tickStates();
        check(u->FirepowerMultiplier==1.0,"stack withdrawal");
        auto oldAmmoType=u->Type->Ammo, oldAmmo=u->Ammo, oldPassengers=u->Passengers.NumPassengers;
        int max=UnitHealth::read(u).maximum;
        u->Type->Ammo=5;u->Ammo=2;u->Passengers.NumPassengers=1;UnitHealth::heal(u,max/2);
        tickStates();check(u->ArmorMultiplier==2.0,"ammo passengers health true");
        u->Ammo=1;tickStates();check(u->ArmorMultiplier==1.0,"ammo below threshold");
        u->Ammo=2;u->Passengers.NumPassengers=0;tickStates();check(u->ArmorMultiplier==1.0,"empty passenger false");
        u->Passengers.NumPassengers=1;UnitHealth::heal(u,max);tickStates();check(u->ArmorMultiplier==1.0,"health above threshold");
        u->Type->Ammo=-1;u->Ammo=-1;UnitHealth::heal(u,max/2);tickStates();check(u->ArmorMultiplier==1.0,"unlimited ammo minus one");
        check(u->SpeedMultiplier==1.0,"missing target false");
        u->SetTarget(enemy);tickStates();check(u->SpeedMultiplier==1.5,"live target condition");
        u->SetTarget(nullptr);tickStates();check(u->SpeedMultiplier==1.0,"lost target false");
        u->Type->Ammo=5;u->Ammo=3;u->Passengers.NumPassengers=1;UnitHealth::heal(u,max/2);
        int points=Research::balance(house->ArrayIndex);
        capture("onkill",u,enemy,u,enemy,0);
        u->Ammo=0;u->Passengers.NumPassengers=0;UnitHealth::heal(u,max);dispatch();
        check(Research::balance(house->ArrayIndex)==points+3,"event condition snapshot");
        u->Ammo=3;u->Passengers.NumPassengers=1;
        points=Research::balance(house->ArrayIndex);
        capture("ontakedamage",u,enemy,enemy,u,9);dispatch();
        check(Research::balance(house->ArrayIndex)==points,"below actual loss threshold");
        capture("ontakedamage",u,enemy,enemy,u,10);
        u->Ammo=0;u->Passengers.NumPassengers=0;dispatch();
        check(Research::balance(house->ArrayIndex)==points+4,"event numeric formula snapshot");
        u->Type->Ammo=oldAmmoType;u->Ammo=oldAmmo;u->Passengers.NumPassengers=oldPassengers;
        changeStacks(u->UniqueID,"stackgate",1,5);tickStates();
        check(skills.contains("resetclock") && skills.contains("resetonkill"),"reset configuration");
        grantToUnit(u,PassiveGrant{{"resetclock","resetonkill"},-1});
        auto hp=UnitHealth::read(u);auto bits=stateOf(u);unsigned t=static_cast<unsigned>(Unsorted::CurrentFrame);
        auto& clock=skills.at("resetclock");
        check(!stateActive(u,clock,bits,hp,t-15) && stateActive(u,clock,bits,hp,t),"timer charged");
        capture("onkill",u,enemy,u,enemy,0);dispatch();
        check(!stateActive(u,clock,bits,hp,t),"event reset timer");
        check(stateActive(u,clock,bits,hp,t+15),"timer charges after reset");
        check(skills.contains("killtypes") && skills.contains("incomingtype") && !skills.contains("unknowntype"),"target type registration");
        auto recruit=spawnUnit(UnitTypeClass::Find("MTNK"),house,u->Location);
        auto grizzly=spawnUnit(UnitTypeClass::Find("MTNK"),foe,enemy->Location);
        auto rhino=spawnUnit(UnitTypeClass::Find("HTNK"),foe,enemy->Location);
        auto flak=spawnUnit(UnitTypeClass::Find("HTK"),foe,enemy->Location);
        auto soldier=spawnUnit(InfantryTypeClass::Find("E1"),foe,enemy->Location);
        check(recruit && grizzly && rhino && flak && soldier,"target type fixtures");
        grantToUnit(recruit,PassiveGrant{{"killtypes","incomingtype"},-1});
        check(adjustPendingDamage("onbeforetakedamage",recruit,rhino,rhino,recruit,10)==0 &&
              adjustPendingDamage("onbeforetakedamage",recruit,flak,flak,recruit,10)==10,"incoming type checks attacker");
        for(auto other:std::array<TechnoClass*,4>{u,flak,soldier,nullptr})
            capture("onkill",recruit,other,recruit,other,0);
        dispatch();
        check(!counts[recruit->UniqueID].contains("killtypes"),"type kind house and absent target filtered before count");
        capture("onkill",recruit,grizzly,recruit,grizzly,0);dispatch();
        check(counts[recruit->UniqueID]["killtypes"].count==1,"first listed type counted");
        int before=Research::balance(house->ArrayIndex);
        capture("onkill",recruit,rhino,recruit,rhino,0);
        rhino->UnInit();
        for(auto owner:{house,house,foe}) {
            auto conscript=spawnUnit(InfantryTypeClass::Find("E2"),owner,recruit->Location);
            check(conscript!=nullptr,"spawned nearby infantry");
            conscript->QueueMission(Mission::Sleep,false);
        }
        grantToUnit(recruit,PassiveGrant{{"nearbyformula"},-1});
        tickStates();
        auto& nearby=nearbySamples.at({recruit->UniqueID,"nearbyformula"});
        nearby.next=t;
        tickStates();
        check(nearby.count==2 && std::abs(recruit->FirepowerMultiplier-1.10)<0.0001 &&
              std::abs(recruit->ArmorMultiplier-1.10)<0.0001,"nearby formulas share the filtered count");
        std::ofstream("condition-formula.id")<<u->UniqueID<<" "<<before<<" "<<recruit->UniqueID;
        check(ScenarioClass::SaveGame("Saved Games\\ConditionFormula.sav",L"Condition Formula"),"saved");
    } else {
        dispatch();
        check(Research::balance(house->ArrayIndex)==savedBalance+17,"removed target type preserved across save");
        tickStates();
        auto nearby=nearbySamples.find({recruitId,"nearbyformula"});
        check(savedRecruit && nearby!=nearbySamples.end() && nearby->second.count==2 && nearby->second.next==80 &&
              std::abs(savedRecruit->FirepowerMultiplier-1.10)<0.0001,"nearby count and scan timing survive save");
        check(stateTimers.contains({id,"resetclock"}),"reset timer survives save");
        check(stackCount(id,"stackgate")==5 && u->FirepowerMultiplier==2.0,"stack and condition loaded");
        TerminateProcess(GetCurrentProcess(),0);
    }
    return 0;
}
