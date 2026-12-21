#include "../../../src/Starfall.cpp"
namespace {
int sound=-1,voice=-1,globals=0,spatial=0,speech=0,positions=0,world=0;
void check(bool ok,const char* label) {
    std::ofstream("audio-banks.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<label<<'\n';
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
}
// Edit only the isolated game's merged INIs before their native loading loops.
DEFINE_HOOK(0x7512AA,SF_TestSoundIni,5) {
    R->EDI<CCINIClass*>()->WriteString("HornetTakeoff","Audience","Allies");return 0;
}
DEFINE_HOOK(0x752DB0,SF_TestVoiceIni,6) {
    auto voiceEntry=R->ECX<VoxClass*>();
    if(voiceEntry && !_stricmp(voiceEntry->Name,"EVA_InsufficientFunds"))
        R->Stack<CCINIClass*>(4)->WriteString(voiceEntry->Name,"Audience","Self");
    return 0;
}
DEFINE_HOOK(0x750926,SF_TestSoundGlobalGate,6) {
    if(sound>=0 && R->ECX<int>()==sound) ++globals;
    return 0;
}
DEFINE_HOOK(0x7509E0,SF_TestSoundAtGate,5) {
    if(sound>=0 && R->ECX<int>()==sound) ++spatial;
    return 0;
}
DEFINE_HOOK(0x750E33,SF_TestWaypointGate,6) {
    if(sound>=0 && R->EBP<int>()==sound) ++positions;
    return 0;
}
DEFINE_HOOK(0x7509F2,SF_TestSpatialGate,5) {
    if(sound>=0 && R->ECX<int>()==sound) ++world;
    return 0;
}
DEFINE_HOOK(0x75248B,SF_TestVoiceGate,6) {
    if(voice>=0 && R->ECX<int>()==voice) ++speech;
    return R->EAX()?0x752491:0x75257F;
}
DEFINE_HOOK(0x55B4EB,SF_TestAudioBanks,5) {
    if(GetFileAttributesA("Starfall.test")==INVALID_FILE_ATTRIBUTES || Unsorted::CurrentFrame!=30) return 0;
    Research::ensureReady();
    HouseClass* local=HouseClass::CurrentPlayer;
    auto other=HouseClass::FindByPlayerAt(HouseClass::PlayerAtB);
    sound=VocClass::FindIndex("HornetTakeoff");voice=VoxClass::FindIndex("EVA_InsufficientFunds");
    check(local && other && sound>=0 && voice>=0,"fixture");
    check(AudioRules::lookup(AudioRules::sounds,sound)==AudioAudience::Allies,"soundmd audience");
    check(AudioRules::lookup(AudioRules::voices,voice)==AudioAudience::Self,"evamd audience");
    auto& skill=skills.at("audiodefaults");
    const auto location=MapClass::Instance.GetCellAt(CellStruct{65,75})->GetCoords();
    check(skill.actions.front().audience==AudioAudience::Inherit,"default inherits");
    playTriggerAudio(skill,other,location);
    check(!spatial && !speech,"enemy filtered");
    auto saved=other->Allies;other->Allies.Add(local);
    playTriggerAudio(skill,other,location);
    check(spatial==1 && !speech,"allied sound only");
    other->Allies=saved;
    playTriggerAudio(skill,local,location);
    check(spatial==2 && speech==1,"owner hears both");
    playEVA("EVA_InsufficientFunds",other,AudioAudience::All);
    playActionSound("HornetTakeoff",location,other,AudioAudience::All);
    check(spatial==3 && speech==2,"explicit all overrides");
    TActionClass a;
    CellStruct cell{65,75};
    auto exercise=[&](HouseClass* house) {
        a.Value=sound;a.ActionKind=TriggerAction::PlaySoundEffect;
        a.PlayAudio(house,nullptr,nullptr,cell);a.Execute(house,nullptr,nullptr,cell);
        a.Waypoint=0;a.ActionKind=TriggerAction::PlaySoundEffectAtWaypoint;
        a.PlayAudioAtSpecificWP(house,nullptr,nullptr,cell);a.Execute(house,nullptr,nullptr,cell);
        a.Value=voice;a.ActionKind=TriggerAction::PlaySpeech;
        a.PlayEVA(house,nullptr,nullptr,cell);a.Execute(house,nullptr,nullptr,cell);
    };
    globals=speech=positions=0;
    exercise(other);
    check(!globals && !speech && !positions,"native enemy filtered");
    exercise(local);
    std::ofstream("audio-banks.log",std::ios::app)<<"global "<<globals<<" voice "<<speech<<" waypoint "<<positions<<'\n';
    check(globals==2 && speech==2,"native owner hears both");
    check(positions==2,"native waypoint");
    const auto old=RulesClass::Instance->CloakSound;
    const bool enabled=VocClass::VoicesEnabled;
    VocClass::VoicesEnabled=true;RulesClass::Instance->CloakSound=sound;
    auto cloak=[&](HouseClass* house,short x) {
        auto unit=static_cast<UnitClass*>(UnitTypeClass::Find("MTNK")->CreateObject(house));
        check(unit && unit->Unlimbo(MapClass::Instance.GetCellAt(CellStruct{x,75})->GetCoords(),DirType::North),"unit");
        unit->Cloak(false);
    };
    world=0;cloak(other,65);
    check(!world,"enemy positional sound filtered");
    cloak(local,68);
    check(world==1,"owner positional sound");
    RulesClass::Instance->CloakSound=old;VocClass::VoicesEnabled=enabled;
    VocClass::PlayGlobal(sound,0x2000,1.0f);VoxClass::PlayIndex(voice);
    check(globals==3 && speech==3,"unknown caller unchanged");
    TerminateProcess(GetCurrentProcess(),0);return 0;
}
