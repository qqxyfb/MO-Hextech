// Read the actual merged audio INIs, including MIX files and Ares includes.
DEFINE_HOOK(0x750440,SF_SoundAudience,6) {
    auto handle=R->ECX<VocClass**>();
    if(handle && *handle) AudioRules::load(AudioRules::sounds,handle,(*handle)->Name,R->Stack<CCINIClass*>(4));
    return 0;
}
DEFINE_HOOK(0x752DC0,SF_VoiceAudience,9) {
    auto voice=R->ECX<VoxClass*>();
    if(voice) AudioRules::load(AudioRules::voices,voice,voice->Name,R->EBP<CCINIClass*>());
    return 0;
}

// Only identified game callers have a reliable house. Leave other callers
// (including Starfall's already filtered calls) untouched. The early returns
// use the native fastcall epilogues before any callee-saved register is pushed.
DEFINE_HOOK(0x7509E5,SF_OwnedSoundAt,5) {
    if(AudioRules::sounds.empty()) return 0;
    HouseClass* owner=nullptr;
    switch(R->Stack<DWORD>(0)) {
        case 0x42211F: case 0x424D30: case 0x42561D: { // animation start / loop
            auto anim=R->ESI<AnimClass*>();
            if(auto unit=abstract_cast<TechnoClass*>(anim->OwnerObject)) owner=unit->Owner;
            if(!owner) owner=anim->Owner;
            if(!owner) return 0;
            break;
        }
        case 0x4DAAE7: case 0x4DABA5: case 0x4DAC2B: case 0x4DAC79:
        case 0x4DACBC: case 0x4DAD5E: case 0x4DADA7: // Foot movement
        case 0x6FA00A: case 0x6FA0C1: case 0x6FA12F: // Techno update
        case 0x702190: case 0x702200: case 0x70FC6D: case 0x70FD62:
        case 0x739CBE: case 0x739EB8: // deploy and undeploy
        case 0x6FF394: case 0x70270E: case 0x703819: // report, destruction, cloak
            owner=R->ESI<TechnoClass*>()->Owner;break;
        case 0x703766: // Uncloak advances ESI to ObjectClass::Location.
            owner=reinterpret_cast<TechnoClass*>(R->ESI()-0x9C)->Owner;break;
        case 0x739A59: case 0x73A038: owner=R->EBP<TechnoClass*>()->Owner;break;
        case 0x44A85B: case 0x44A89E: case 0x44B9A8: owner=R->EBP<BuildingClass*>()->Owner;break;
        case 0x6CD17B: owner=R->EBX<SuperClass*>()->Owner;break;
        case 0x6CBCD4: owner=R->ESI<SuperClass*>()->Owner;break;
        default:return 0;
    }
    if(AudioRules::allowed(AudioRules::sounds,R->ECX<int>(),owner)) return 0;
    R->EAX(0);return 0x7509EF;
}
DEFINE_HOOK(0x750920,SF_OwnedGlobalSound,6) {
    if(AudioRules::sounds.empty()) return 0;
    HouseClass* owner=nullptr;
    switch(R->Stack<DWORD>(0)) {
        case 0x6F9EF5:owner=R->ESI<TechnoClass*>()->Owner;break;
        case 0x6DE796:owner=R->Stack<HouseClass*>(0x260);break; // TAction::Execute
        case 0x6E1777:owner=R->Stack<HouseClass*>(0x10);break; // TAction::PlayAudio
        default:return 0;
    }
    if(AudioRules::allowed(AudioRules::sounds,R->ECX<int>(),owner)) return 0;
    R->EAX(0);return 0x750931;
}
DEFINE_HOOK(0x750E20,SF_OwnedSoundPosition,5) {
    if(AudioRules::sounds.empty()) return 0;
    HouseClass* owner=nullptr;
    switch(R->Stack<DWORD>(0)) {
        case 0x702765:case 0x7027AE:owner=R->ESI<TechnoClass*>()->Owner;break;
        case 0x6DE836:case 0x6DE8A8:owner=R->Stack<HouseClass*>(0x25C);break;
        case 0x6E1820:owner=R->Stack<HouseClass*>(0x1BC);break;
        case 0x6E1972:owner=R->Stack<HouseClass*>(0x30);break;
        default:return 0;
    }
    if(AudioRules::allowed(AudioRules::sounds,R->ECX<int>(),owner)) return 0;
    R->EAX(0);return 0x750E30;
}
DEFINE_HOOK(0x752485,SF_OwnedVoiceIndex,6) {
    if(AudioRules::voices.empty()) return 0;
    HouseClass* owner=nullptr;
    switch(R->Stack<DWORD>(0)) {
        case 0x44845E:owner=R->EBX<HouseClass*>();break;
        case 0x6DE916:owner=R->Stack<HouseClass*>(0x25C);break;
        case 0x6E1BC2:owner=R->Stack<HouseClass*>(0xC);break;
        default:return 0;
    }
    return AudioRules::allowed(AudioRules::voices,R->ECX<int>(),owner)?0:0x752581;
}
DEFINE_HOOK(0x752700,SF_OwnedVoiceName,6) {
    if(AudioRules::voices.empty() || !R->ECX()) return 0;
    HouseClass* owner=nullptr;
    switch(R->Stack<DWORD>(0)) {
        case 0x44842D:case 0x44848F:case 0x6FA0D0:case 0x6FA13E:
            owner=R->ESI<TechnoClass*>()->Owner;break;
        case 0x44B978:owner=R->EBP<BuildingClass*>()->Owner;break;
        case 0x6CBE68:owner=R->ESI<SuperClass*>()->Owner;break;
        default:return 0;
    }
    return AudioRules::allowed(AudioRules::voices,VoxClass::FindIndex(R->ECX<const char*>()),owner)?0:0x752748;
}
