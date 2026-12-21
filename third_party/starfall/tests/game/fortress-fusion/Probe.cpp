#include "../../../src/Starfall.cpp"

namespace {
void verify(bool ok, const char* label) {
    std::ofstream("fortress-fusion.log", std::ios::app) << (ok ? "PASS " : "FAIL ") << label << "\n";
    if(!ok) TerminateProcess(GetCurrentProcess(), 2);
}

UnitClass* material(const char* id, HouseClass* owner) {
    for(auto u : UnitClass::Array)
        if(u->Owner == owner && !u->InLimbo && !_stricmp(u->Type->ID, id)) return u;
    return nullptr;
}
}

DEFINE_HOOK(0x55B4EB, SF_TestFortressFusion, 5) {
    if(GetFileAttributesA("Starfall.test") == INVALID_FILE_ATTRIBUTES || Unsorted::CurrentFrame < 45) return 0;
    static int recipe = 0, stage = 0, issued = 0, skill = -1;
    static UnitClass* fort = nullptr;
    static UnitTypeClass *base = nullptr, *gun = nullptr;
    const char* inputs[][2] = {{"HTNK","TTNK"}, {"TTNK","MTNK"}, {"MTNK","HTNK"},
                               {"TELE","APOC"}, {"APOC","LTNK"}, {"LTNK","TELE"},
                               {"TRUCKA","MTNK"}, {"MTNK","TRUCKA"}, {"TRUCKA","TRUCKA"}};
    auto owner = HouseClass::CurrentPlayer;
    if(!fort) {
        fort = material("BFRT",owner);
        verify(fort && material("HTNK",owner) && material("MTNK",owner) && material("TTNK",owner), "map roster");
        auto truck = material("TRUCKA",owner);
        verify(truck && truck->Type->MainVoxel.VXL && TypeRecipes::liveRule(truck->Type,"turretmodel") == "none",
               "turretless material on map");
        for(auto id : {"APOC","LTNK","TELE"}) {
            auto unit = material(id,owner);
            verify(unit != nullptr, "additional tank on map");
        }
        for(auto id : {"FV","YTNK","SREF"}) {
            auto type = UnitTypeClass::Find(id);
            verify(type && !TypeRecipes::liveRule(type,"turretmodel"), "unsupported turret layout excluded");
        }
        readSkills();
        for(const auto& spec : ActiveSkills::specs)
            if(spec.id == "sf_fortressfusion") skill = static_cast<int>(&spec - ActiveSkills::specs.data());
        verify(skill >= 0, "map active skill");
    }
    auto cast = [&] { return ActiveSkills::execute(owner->ArrayIndex, skill, fort->UniqueID, 0, {}); };
    if(stage < 2) {
        if(fort->Passengers.NumPassengers == stage && !issued) {
            verify(!cast(), "incomplete pair cannot cast");
            auto unit = material(inputs[recipe][stage],owner);
            verify(unit && unit->MouseOverObject(fort,true) == Action::Enter, "native enter cursor");
            if(!stage) base = unit->Type; else gun = unit->Type;
            verify(unit->ObjectClickedAction(Action::Enter,fort,false), "issued native boarding order");
            issued = Unsorted::CurrentFrame;
        }
        if(fort->Passengers.NumPassengers == stage + 1) { ++stage; issued = 0; }
        else if(issued && Unsorted::CurrentFrame - issued > 250) {
            auto u = material(inputs[recipe][stage], owner);
            if(u) std::ofstream("fortress-fusion.log", std::ios::app) << u->Type->ID << " at " << u->GetMapCoords().X
                << "," << u->GetMapCoords().Y << " mission " << int(u->CurrentMission) << " fort " << fort->GetMapCoords().X
                << "," << fort->GetMapCoords().Y << " count " << fort->Passengers.NumPassengers << "\n";
            verify(false, "boarding completed");
        }
        return 0;
    }
    verify(cast() && !fort->Passengers.NumPassengers, "two tanks consumed by one cast");
    int found = 0;
    UnitClass* product = nullptr;
    for(auto u : UnitClass::Array) {
        auto t = u->Type;
        if(u->Owner != owner || u->InLimbo || !RegisteredTypes::contains(t) ||
           RegisteredTypes::types.at(t).base != base) continue;
        verify(!_stricmp(t->ImageFile,base->ImageFile) && t->Strength == base->Strength &&
               t->Speed == base->Speed && t->Armor == base->Armor && t->Cost == base->Cost, "chassis and attributes");
        for(int slot : {0,1}) for(bool elite : {false,true})
            verify(t->GetWeapon(slot,elite).WeaponType == gun->GetWeapon(slot,elite).WeaponType, "donor weapon slot");
        bool fallback = !_stricmp(base->ID,"TRUCKA") || !_stricmp(gun->ID,"TRUCKA");
        auto expectedArt = fallback ? base : gun;
        auto samePart = [](VoxelStruct a, VoxelStruct b) {
            return a.VXL && b.VXL ? a.VXL->TotalSize == b.VXL->TotalSize : a.VXL == b.VXL;
        };
        verify(samePart(t->MainVoxel,base->MainVoxel) && samePart(t->TurretVoxel,expectedArt->TurretVoxel) &&
               samePart(t->BarrelVoxel,expectedArt->BarrelVoxel), "expected body turret and barrel");
        for(auto field : {"turretmodel","barrelmodel"}) {
            auto fitted = TypeRecipes::liveRule(t,field), donor = TypeRecipes::liveRule(expectedArt,field);
            verify(fitted && donor && !_stricmp(fitted->c_str(),donor->c_str()), "fitted model can be used again");
        }
        if(fallback) {
            verify(!RegisteredTypes::types.at(t).overrides.contains("TurretModel") &&
                   !RegisteredTypes::types.at(t).overrides.contains("BarrelModel"), "native model inherited");
        }
        product = u;
        ++found;
    }
    verify(found == 1 && !cast(), "one output and no duplicate cast");
    // Keep the boarding lane free for the next independently verified recipe.
    product->RegisterDestruction(nullptr);
    product->UnInit();
    if(++recipe == std::size(inputs)) {
        verify(true, "all nine ordered recipes");
        TerminateProcess(GetCurrentProcess(), 0);
    }
    stage = 0;
    return 0;
}
