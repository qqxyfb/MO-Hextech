#include "../../../src/Starfall.cpp"

namespace {
void check(bool ok,const char* message) {
    std::ofstream("garrison-passives.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<message<<"\n";
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}

TechnoClass* place(const char* id,HouseClass* house,short x,short y) {
    auto type=TechnoTypeClass::Find(id);
    auto unit=type?static_cast<TechnoClass*>(type->CreateObject(house)):nullptr;
    check(unit && unit->Unlimbo(MapClass::Instance.GetCellAt(CellStruct{x,y})->GetCoordsWithBridge(),DirType::North),id);
    unit->ForceMission(Mission::Guard);
    return unit;
}

void checkNativeGarrison(BuildingClass* post,HouseClass* foe) {
    check(post->CanOccupyFire() && post->Occupants.Count>0,"native garrison fixture");
    auto target=place("HTNK",foe,66,73);
    const int occupantIndex=post->FiringOccupantIndex;
    auto weapon=post->GetWeapon(0)->WeaponType;
    auto projectile=std::exchange(weapon->Projectile,BulletTypeClass::Find("Cannon"));
    auto shotDamage=[&]() {
        post->RearmTimer.Stop();
        post->FiringOccupantIndex=occupantIndex;
        post->SetTarget(target);
        auto known=std::set<BulletClass*>{};
        for(auto bullet:BulletClass::Array) known.insert(bullet);
        auto bullet=post->Fire(target,0);
        post->FiringOccupantIndex=occupantIndex;
        if(!bullet) for(auto candidate:BulletClass::Array) {
            if(!known.contains(candidate) && candidate->Owner==post) {bullet=candidate;break;}
        }
        if(!bullet) std::ofstream("garrison-passives.log",std::ios::app)
            <<"shot "<<weapon->ID<<" error "<<int(post->GetFireError(target,0,true))<<" range "<<post->IsCloseEnough(target,0)<<"\n";
        check(bullet!=nullptr,"native garrison shot created");
        const int health=bullet->Health;
        bullet->UnInit();
        return health;
    };
    const auto baseDamage=shotDamage();
    const auto anchor=post->GetMapCoords();
    auto inRange=[&](int i) {
        const auto cell=MapClass::Instance.GetCellAt(CellStruct{static_cast<short>(anchor.X+i+1),anchor.Y});
        return post->IsCloseEnough(cell,0);
    };
    std::array<bool,16> nearBefore{};
    for(int i=0;i<static_cast<int>(nearBefore.size());++i) nearBefore[i]=inRange(i);
    grantToUnit(post,PassiveGrant{{"garrisoncombat"},-1});
    refreshOccupantGrants();tickStates();
    const auto occupant=post->Occupants.GetItemOrDefault(occupantIndex);
    check(occupant && occupant->FirepowerMultiplier==1.5 && post->FirepowerMultiplier==1.0 &&
        baseDamage>0 && shotDamage()==static_cast<int>(baseDamage*1.5),"native garrison shot uses occupant damage");
    bool extended=false;
    for(int i=0;i<static_cast<int>(nearBefore.size());++i) if(!nearBefore[i] && inRange(i)) extended=true;
    check(extended,"native garrison checks occupant range at the boundary");
    removeHeldPassive(post,"garrisoncombat");
    refreshOccupantGrants();tickStates();
    check(occupant->FirepowerMultiplier==1.0 && shotDamage()==baseDamage,"native garrison returns to base damage after withdrawal");
    weapon->Projectile=projectile;
    post->SetTarget(nullptr);
    target->UnInit();
}

}
DEFINE_HOOK(0x55B4EB,SF_TestGarrisonPassives,5) {
    if(GetFileAttributesA("Starfall.test")==INVALID_FILE_ATTRIBUTES || Unsorted::CurrentFrame!=30) return 0;
    auto owner=HouseClass::FindByPlayerAt(HouseClass::PlayerAtA);
    auto foe=HouseClass::FindByPlayerAt(HouseClass::PlayerAtB);
    auto post=static_cast<BuildingClass*>(place("NABNKR",owner,63,73));
    auto occupant=static_cast<InfantryClass*>(place("E1",owner,63,75));
    check(occupant->Limbo() && post->Occupants.AddItem(occupant),"occupied bunker");
    checkNativeGarrison(post,foe);
    TerminateProcess(GetCurrentProcess(),0);
    return 0;
}
