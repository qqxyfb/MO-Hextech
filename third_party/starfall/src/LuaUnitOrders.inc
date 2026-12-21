// These calls run in the synchronized Lua simulation, once on every peer.
// Execute the native order locally, as the unit's house, without broadcasting another input event.
TechnoClass* orderSource(lua_State* L) {
    charge(L,1);
    if(frame(L).damage) luaL_error(L,"unit orders unavailable during damage interception");
    auto unit=live(L,handle(L,1));
    if(!unit || !unit->Owner || !ActiveSkills::readyCaster(unit,unit->Owner) || UnitMount::mounted(unit) ||
       unit->Absorbed || unit->IsImmobilized || unit->IsCrashing || unit->CurrentMission==Mission::Selling ||
       unit->CurrentMission==Mission::Construction) return nullptr;
    int house=unit->Owner->ArrayIndex;
    if(house<0 || house>=HouseClass::Array.Count || HouseClass::Array.Items[house]!=unit->Owner) return nullptr;
    return unit;
}
int submitOrder(lua_State* L,EventClass* order) {
    if(order) {
        order->IsExecuted=false;
        // EventClass::Execute (YR 1.001), shared by the game and extension order handlers.
        reinterpret_cast<void(__thiscall*)(EventClass*)>(0x4C6CB0)(order);
        frame(L).changed=true;
    }
    lua_pushboolean(L,order!=nullptr);
    return 1;
}
int startUnitOrder(lua_State* L) {
    auto unit=orderSource(L);
    auto id=lower(luaL_checkstring(L,2));
    luaL_checktype(L,3,LUA_TTABLE);
    lua_getfield(L,3,"center");auto center=pointAt(L,-1);lua_pop(L,1);
    lua_getfield(L,3,"radius");auto radius=luaL_checkinteger(L,-1);lua_pop(L,1);
    if(radius<1 || radius>128) return luaL_error(L,"order radius must be 1..128 cells");
    bool ok=UnitOrders::start(unit,id,center,static_cast<int>(radius));
    if(ok) frame(L).changed=true;
    lua_pushboolean(L,ok);return 1;
}
int cancelUnitOrder(lua_State* L) {
    auto unit=orderSource(L);
    bool ok=UnitOrders::cancel(unit,lower(luaL_optstring(L,2,"")));
    if(ok) frame(L).changed=true;
    lua_pushboolean(L,ok);return 1;
}
int currentUnitOrder(lua_State* L) {
    charge(L,1);
    auto unit=live(L,handle(L,1));
    if(UnitOrders::controlled(unit)) {
        const auto& id=UnitOrders::orders.at(unit->UniqueID).id;
        auto def=UnitOrders::definitions.find(id);
        if(def!=UnitOrders::definitions.end()) lua_pushstring(L,def->second.name.c_str());else lua_pushnil(L);
    } else lua_pushnil(L);
    return 1;
}
UnitClass* voxelVehicle(lua_State* L) {
    charge(L,1);
    auto unit=live(L,handle(L,1));
    auto vehicle=unit?abstract_cast<UnitClass*>(unit):nullptr;
    return vehicle && vehicle->Type->Voxel && Taunt::present(vehicle)?vehicle:nullptr;
}
int voxelRotation(lua_State* L) {
    auto vehicle=voxelVehicle(L);
    if(!vehicle) {lua_pushnil(L);return 1;}
    auto tilt=ForceMove::scriptTilt(vehicle->UniqueID);
    lua_pushnumber(L,vehicle->PrimaryFacing.Current().Raw*(360.0/65536));
    lua_pushnumber(L,tilt.pitch);
    lua_pushnumber(L,tilt.roll);
    return 3;
}
int setVoxelRotation(lua_State* L) {
    if(frame(L).damage) return luaL_error(L,"voxel rotation unavailable during damage interception");
    auto vehicle=voxelVehicle(L);
    // Validate every input before changing any axis.
    auto angle=[&](int index)->std::optional<double> {
        if(lua_isnoneornil(L,index)) return {};
        double value=luaL_checknumber(L,index);
        if(!std::isfinite(value)) luaL_argerror(L,index,"expected finite degrees");
        value=std::fmod(value,360.0);
        return value>180?value-360:value< -180?value+360:value;
    };
    auto yaw=angle(2),pitch=angle(3),roll=angle(4);
    if(!vehicle || (!yaw && !pitch && !roll)) {lua_pushboolean(L,false);return 1;}
    auto id=vehicle->UniqueID;
    if(yaw) {
        DirStruct heading(static_cast<int>(std::lround(*yaw*(65536.0/360))));
        auto face=[&](FacingClass& facing) {facing.SetDesired(heading);facing.SetCurrent(heading);};
        face(vehicle->PrimaryFacing);
        if(vehicle->Locomotor)
            if(auto jet=locomotion_cast<JumpjetLocomotionClass*>(vehicle->Locomotor)) face(jet->LocomotionFacing);
        auto& event=frame(L).event;
        if(event.holder==id) event.scriptedHeading=true;
    }
    if(pitch || roll) {
        auto tilt=ForceMove::scriptTilt(id);
        if(pitch) tilt.pitch=*pitch;
        if(roll) tilt.roll=*roll;
        if(tilt.pitch || tilt.roll) ForceMove::scriptTilts[id]=tilt;
        else ForceMove::scriptTilts.erase(id);
    }
    vehicle->MarkForRedraw();
    frame(L).changed=true;
    lua_pushboolean(L,true);return 1;
}
int playInfantrySequence(lua_State* L) {
    charge(L,1);
    if(frame(L).damage) return luaL_error(L,"unit animation unavailable during damage interception");
    auto unit=live(L,handle(L,1));
    auto sequence=InfantryCastArt::parse(lower(luaL_checkstring(L,2)));
    auto infantry=unit?abstract_cast<InfantryClass*>(unit):nullptr;
    bool ok=infantry && Taunt::present(infantry) && InfantryCastArt::play(infantry,sequence,true);
    if(ok) frame(L).changed=true;
    lua_pushboolean(L,ok);return 1;
}
int setStun(lua_State* L) {
    charge(L,1);
    if(frame(L).damage) return luaL_error(L,"stun unavailable during damage interception");
    auto unit=live(L,handle(L,1));
    auto frames=luaL_checkinteger(L,2);
    if(frames<0 || frames>INT_MAX) return luaL_error(L,"stun frames must be 0..2147483647");
    bool ok=false;
    if(unit && !frames) {
        ok=Stun::timers.erase(unit->UniqueID)!=0;
        if(ok) Stun::wake(unit);
    } else if(Taunt::present(unit) && !unit->Absorbed && !UnitMount::mounted(unit) &&
              unit->CurrentMission!=Mission::Selling && unit->CurrentMission!=Mission::Construction) {
        auto [it,first]=Stun::timers.insert_or_assign(unit->UniqueID,GrantTime{static_cast<unsigned>(Unsorted::CurrentFrame),static_cast<int>(frames)});
        if(first && !ForceMove::locked(unit)) {
            UnitOrders::cancel(unit);
            unit->QueuedMission=unit->SuspendedMission=Mission::None;
            if(auto foot=abstract_cast<FootClass*>(unit)) {
                // Keep the original locomotor in the air so hover height and flight state survive.
                if(!foot->Locomotor || foot->IsInAir() || foot->WhatAmI()==AbstractType::Aircraft ||
                   !ForceMove::interruptTravel(foot)) ForceMove::stopOrders(foot);
            } else {
                unit->SetTarget(nullptr);
                unit->ForceMission(Mission::Sleep);
            }
        }
        ok=true;
    }
    if(ok) frame(L).changed=true;
    lua_pushboolean(L,ok);return 1;
}
int moveOrder(lua_State* L) {
    auto unit=orderSource(L);
    auto cell=pointAt(L,2);
    if(!unit || !abstract_cast<FootClass*>(unit) || unit->GetTechnoType()->Speed<=0) return submitOrder(L,nullptr);
    EventClass order(unit->Owner->ArrayIndex,TargetClass(unit),Mission::Move,TargetClass{},TargetClass(cell),TargetClass{});
    return submitOrder(L,&order);
}
int setDroneGuardCell(lua_State* L) {
    auto unit=orderSource(L);
    auto point=pointAt(L,2);
    bool accepted=unit && GuardPoints::set(unit,point);
    if(accepted) frame(L).changed=true;
    lua_pushboolean(L,accepted);
    return 1;
}
int attackOrder(lua_State* L) {
    auto unit=orderSource(L);
    AbstractClass* target=nullptr;
    if(lua_istable(L,2)) target=MapClass::Instance.GetCellAt(pointAt(L,2));
    else {
        auto other=live(L,handle(L,2));
        if(other && other->IsOnMap && !other->InLimbo && !other->Transporter && other!=unit) target=other;
    }
    if(!unit || !target) return submitOrder(L,nullptr);
    int slot=unit->SelectWeapon(target);
    auto mount=slot>=0?unit->GetWeapon(slot):nullptr;
    if(!mount || !mount->WeaponType) return submitOrder(L,nullptr);
    auto error=unit->GetFireError(target,slot,true);
    if(error==FireError::ILLEGAL || error==FireError::CANT) return submitOrder(L,nullptr);
    EventClass order(unit->Owner->ArrayIndex,TargetClass(unit),Mission::Attack,TargetClass(target),TargetClass{},TargetClass{});
    return submitOrder(L,&order);
}
int deployOrder(lua_State* L) {
    auto unit=orderSource(L);
    if(!unit || unit->WhatAmI()==AbstractType::Aircraft || !unit->CanDeploySlashUnload()) return submitOrder(L,nullptr);
    EventClass order(unit->Owner->ArrayIndex,EventType::Deploy);
    order.Deploy.Whom=TargetClass(unit);
    return submitOrder(L,&order);
}
