#include "../../../src/Starfall.cpp"
namespace {
std::vector<std::wstring> notices;
}
DEFINE_HOOK(0x5D3BA0,SF_TestSuperMessage,6) {
    auto line=R->Stack<const wchar_t*>(12);
    if(line && !wcsncmp(line,L"SFMessage",9)) notices.emplace_back(line);
    return 0;
}
namespace {
void check(bool ok,const char* label) {
    std::ofstream("super-messages.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<label<<"\n";
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
}
DEFINE_HOOK(0x55B4EB,SF_TestSuperMessages,5) {
    if(GetFileAttributesA("Starfall.test")==INVALID_FILE_ATTRIBUTES || Unsorted::CurrentFrame<35) return 0;
    const bool loading=GetFileAttributesA("reload.flag")!=INVALID_FILE_ATTRIBUTES;
    Research::ensureReady();
    HouseClass* h=HouseClass::CurrentPlayer;
    auto other=HouseClass::FindByPlayerAt(HouseClass::PlayerAtB);
    auto native=SuperWeaponTypeClass::Find("IronCurtainSpecial");
    auto custom=SuperWeaponTypeClass::Find("SF_MessageProbe");
    check(h && other && native && custom && notices.empty(),"no automatic replay");
    auto fire=[](auto owner,auto type) {return ActionSequence::launchBonus(owner,type,{65,75});};
    check(fire(h,native) && notices==vector<std::wstring>{L"SFMessage自用"},"self");
    check(fire(other,native) && notices.size()==2 && notices.back()==L"SFMessage敌方","enemy");
    auto saved=other->Allies;other->Allies.Add(h);
    check(fire(other,native) && notices.size()==3 && notices.back()==L"SFMessage盟友","other ally");
    check(fire(other,custom) && notices.size()==3,"omitted ally is silent");
    other->Allies=saved;
    check(fire(other,custom) && notices.size()==3,"omitted enemy is silent");
    check(fire(h,custom) && notices.size()==6 && notices[3]==L"SFMessageMap" &&
          notices[4]==L"SFMessageStep" && notices[5]==L"SFMessageLua","sequence message");
    check(skills.contains("sf_notice") && skills.contains("sf_noticecast") && !skills.contains("sf_noticeempty"),"message registration");
    Objects objects;
    auto notify=[&](HouseClass* owner,const char* id) {
        Event event{};event.owner=owner->ArrayIndex;
        return apply(skills.at(id).actions.front(),event,nullptr,objects,0);
    };
    notices.clear();
    check(notify(h,"sf_notice") && notify(other,"sf_notice") && notify(other,"sf_noticecast") &&
          notify(h,"sf_noticecast"),"silent message succeeds");
    other->Allies.Add(h);
    check(notify(other,"sf_notice") && notices==vector<std::wstring>{L"SFMessage后勤ABC",L"SFMessage敌人ABC",
          L"SFMessageActive",L"SFMessage友方ABC"},"message audience");
    other->Allies=saved;
    if(!loading) check(ScenarioClass::SaveGame("Saved Games\\SuperMessages.sav",L"SuperMessages"),"saved");
    TerminateProcess(GetCurrentProcess(),0);return 0;
}
