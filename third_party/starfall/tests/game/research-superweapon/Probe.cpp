#include "../../../src/Starfall.cpp"

namespace {
void check(bool ok,const char* message) {
    std::ofstream("super-reward.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<message<<'\n';
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
}
DEFINE_HOOK(0x55B4EB,SF_TestResearchSuper,5) {
    if(GetFileAttributesA("Starfall.test")==INVALID_FILE_ATTRIBUTES) return 0;
    const int frame=Unsorted::CurrentFrame;
    static bool missileSeen=false;
    if(frame>40 && !missileSeen) for(auto bullet:BulletClass::Array) {
        if(bullet->Type==RulesClass::Instance->NukeDown || bullet->Type==RulesClass::Instance->NukeProjectile ||
            (bullet->WH && bullet->WH==RulesClass::Instance->NukeWarhead) ||
            (bullet->WeaponType && !_stricmp(bullet->WeaponType->ID,"NukePayload"))) missileSeen=true;
    }
    if(frame!=20 && frame!=28 && frame!=40 && frame!=160) return 0;
    if(frame<=28 && GetFileAttributesA("reload.flag")!=INVALID_FILE_ATTRIBUTES) return 0;
    auto owner=HouseClass::CurrentPlayer;
    auto type=SuperWeaponTypeClass::Find("NukeSpecial");
    check(type && owner,"registered superweapon");
    auto sw=owner->Supers.GetItemOrDefault(type->ArrayIndex);
    auto foe=HouseClass::FindByPlayerAt(HouseClass::PlayerAtB);
    auto enemySW=foe->Supers.GetItemOrDefault(type->ArrayIndex);
    check(sw && enemySW && !enemySW->IsPresent,"owner isolation");
    const int house=owner->ArrayIndex;
    if(frame==20) {
        Research::ensureReady();
        check(!Research::available(2) && !sw->IsPresent,"invalid superweapon excluded");
        Research::points[house]=200;
        check(Research::purchase(house,0,owner->Type->ID) && sw->IsPresent && sw->IsOneTime && sw->IsReady && !sw->IsSuspended,"single-use ready");
        check(!Research::canApply(house,0) && !Research::purchase(house,0,owner->Type->ID) && Research::balance(house)==100,"duplicate costs no points");
        const int money=owner->Available_Money();
        check(Research::grantNamed(house,owner->Type->ID,"bundle")==1 && owner->Available_Money()==money+120 && sw->IsOneTime,"other bundle reward paid");
    } else if(frame==28) {
        const char* file=GetModuleHandleA("CnCNet-Spawner.dll")?"ResearchSuper.sav":"Saved Games\\ResearchSuper.sav";
        check(ScenarioClass::SaveGame(file,L"One-time superweapon"),"saved");
    } else if(frame==40) {
        check(sw->IsPresent && sw->IsOneTime && sw->IsReady && !sw->IsSuspended,"ready after load");
        check(EventClass::AddEvent(EventClass(house,EventType::SpecialPlace,type->ArrayIndex,{55,75})),"queued superweapon command");
    } else {
        check(!sw->IsPresent && Research::canApply(house,0),"single use consumed");
        check(missileSeen,"nuclear projectile launched");
        check(sw->Grant(false,false,false),"permanent superweapon granted");
        sw->Reset();
        const auto timer=sw->RechargeTimer;
        check(!Research::purchase(house,0,owner->Type->ID) && sw->IsPresent && !sw->IsOneTime && !sw->IsReady &&
            sw->RechargeTimer.GetTimeLeft()==timer.GetTimeLeft() && Research::balance(house)==100,"permanent charge preserved");
        TerminateProcess(GetCurrentProcess(),0);
    }
    return 0;
}
