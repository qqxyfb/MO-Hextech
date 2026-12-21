#include "../../../src/Starfall.cpp"

namespace {
void check(bool ok,const char* label) {
    std::ofstream("registry-append.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<label<<'\n';
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
}

DEFINE_HOOK(0x55B4EB,SF_TestRegistryAppend,5) {
    if(GetFileAttributesA("Starfall.test")==INVALID_FILE_ATTRIBUTES || Unsorted::CurrentFrame<20) return 0;
    Research::ensureReady();
    check(skills.contains("appenda") && skills.contains("appendb") && skills.contains("numbered"),"mixed passives");
    vector<string> projects;
    for(auto& option:Research::options)
        if(option.id.starts_with("project")) projects.push_back(option.id);
    check(projects==vector<string>{"projecta","projectb","projectc"},"research order and duplicates");
    check(Research::bonds.size()==2,"bonds");
    check(Logistics::knownItem("wood") && Logistics::knownItem("stone"),"cargo");
    check(pickupTypes.contains("pickupa") && pickupTypes.contains("pickupb"),"pickups");
    check(UnitOrders::definitions.contains("ordera") && UnitOrders::definitions.contains("orderb"),"orders");
    check(registryValues("Starfall.LuaScripts")==vector<string>{"LegacyA.lua","LegacyB.lua"},"scripts");
    std::ofstream("Strict.ini")<<"[Starfall]\nStrictCase=yes\n[Starfall.PassiveTypes]\n+=One\n+=Two\n"
        "[Starfall.LogisticsItems]\n0=Apple\n+=Pear\n+=Berry\n";
    GetFullPathNameA("Strict.ini",MAX_PATH,configPath,nullptr);
    indexRulesSections();
    check(standalonePassiveIds(registry)==vector<string>{"One","Two"} &&
        registryValues("Starfall.LogisticsItems")==vector<string>{"Apple","Pear","Berry"},"strict registries");
    TerminateProcess(GetCurrentProcess(),0);
    return 0;
}
