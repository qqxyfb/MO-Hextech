// Included inside ScriptActions, alongside the action dispatcher.
TechnoTypeClass* luaUnitType(lua_State* L,int index) {
    if(lua_isnoneornil(L,index)) return nullptr;
    if(lua_type(L,index)==LUA_TSTRING) return TechnoTypeClass::Find(lua_tostring(L,index));
    auto unit=live(L,handle(L,index));
    return unit?unit->GetTechnoType():nullptr;
}

int productionType(lua_State* L) {
    charge(L,1);
    auto root=TechnoTypeClass::Find(luaL_checkstring(L,2));
    auto current=Research::Detail::productionType(HouseClass::Array.GetItemOrDefault(frame(L).event.owner),root);
    if(current) lua_pushstring(L,current->ID);else lua_pushnil(L);
    return 1;
}
int typeIni(lua_State* L) {
    charge(L,1);
    auto type=luaUnitType(L,2);
    const char* key=luaL_checkstring(L,3);
    auto value=type?TypeRecipes::iniField(type,key):std::nullopt;
    if(value) lua_pushlstring(L,value->data(),value->size());else lua_pushnil(L);
    return 1;
}

int typeRule(lua_State* L) {
    charge(L,1);
    auto type=luaUnitType(L,2);
    auto key=lower(luaL_checkstring(L,3));
    auto value=type?TypeRecipes::liveRule(type,key):std::nullopt;
    if(!value) lua_pushnil(L);
    else if(key=="strength" || key=="cost" || key=="speed" || key=="sight" || key=="passengers" || key=="techlevel")
        lua_stringtonumber(L,value->c_str());
    else lua_pushlstring(L,value->data(),value->size());
    return 1;
}

int registerType(lua_State* L) {
    auto& f=frame(L);
    f.event.registeredType.clear();
    auto base=luaUnitType(L,2);
    luaL_checktype(L,3,LUA_TTABLE);
    if(!base) {lua_pushnil(L);return 1;}
    const char* name=nullptr;
    switch(base->WhatAmI()) {
        case AbstractType::UnitType: name="registervehicle";break;
        case AbstractType::InfantryType: name="registerinfantry";break;
        case AbstractType::AircraftType: name="registeraircraft";break;
        case AbstractType::BuildingType: name="registerbuilding";break;
        default: lua_pushnil(L);return 1;
    }
    lua_newtable(L);
    const int args=lua_gettop(L);
    lua_pushnil(L);
    while(lua_next(L,3)) {
        if(lua_type(L,-2)!=LUA_TSTRING || !lua_rawlen(L,-2))
            return luaL_error(L,"expected a nonempty INI field name");
        lua_pushliteral(L,"Set.");lua_pushvalue(L,-3);lua_concat(L,2);
        lua_pushvalue(L,-2);lua_rawset(L,args);lua_pop(L,1);
    }
    ScriptFields fields{{"action",name},{"action.basetype",base->ID}};
    ActionPositions positions;
    arguments(L,args,fields,positions,false);
    if(action(L,fields,f.skill.id,positions)) lua_pushstring(L,f.event.registeredType.c_str());
    else lua_pushnil(L);
    return 1;
}

template<class T> int equipmentIni(lua_State* L) {
    charge(L,1);
    auto type=T::Find(luaL_checkstring(L,2));
    auto field=luaL_checkstring(L,3);
    if(type) {
        auto existing=EquipmentRecipes::designs.find(type->ID);
        if(existing!=EquipmentRecipes::designs.end()) {
            const auto& values=existing->second.effective;
            if(auto it=values.find(field);it!=values.end()) {lua_pushstring(L,it->second.c_str());return 1;}
        } else if(auto value=TypeRecipes::configuredField(type,field)) {lua_pushstring(L,value->c_str());return 1;}
    }
    lua_pushnil(L);return 1;
}
int weaponRule(lua_State* L) {
    charge(L,1);
    auto w=WeaponTypeClass::Find(luaL_checkstring(L,2));
    auto key=lower(luaL_checkstring(L,3));
    if(!w) lua_pushnil(L);
    else if(key=="warhead" && w->Warhead) lua_pushstring(L,w->Warhead->ID);
    else if(key=="projectile" && w->Projectile) lua_pushstring(L,w->Projectile->ID);
    else if(key=="damage") lua_pushinteger(L,w->Damage);
    else if(key=="rof") lua_pushinteger(L,w->ROF);
    else if(key=="burst") lua_pushinteger(L,w->Burst);
    else if(key=="speed") lua_pushinteger(L,w->Speed);
    else if(key=="range") lua_pushnumber(L,w->Range/256.0);
    else if(key=="minimumrange") lua_pushnumber(L,w->MinimumRange/256.0);
    else lua_pushnil(L);
    return 1;
}
int warheadRule(lua_State* L) {
    charge(L,1);
    auto wh=WarheadTypeClass::Find(luaL_checkstring(L,2));
    auto key=lower(luaL_checkstring(L,3));
    if(!wh) lua_pushnil(L);
    else if(key=="cellspread") lua_pushnumber(L,wh->CellSpread);
    else if(key=="percentatmax") lua_pushnumber(L,wh->PercentAtMax);
    else if(key=="infdeath") lua_pushinteger(L,static_cast<int>(wh->InfDeath));
    else if(key=="affectsallies") lua_pushboolean(L,wh->AffectsAllies);
    else if(key=="wall") lua_pushboolean(L,wh->Wall);
    else if(key=="wood") lua_pushboolean(L,wh->Wood);
    else if(key=="verses") {
        lua_createtable(L,11,0);
        for(int i=0;i<11;++i) {lua_pushnumber(L,wh->Verses[i]);lua_rawseti(L,-2,i+1);}
    } else lua_pushnil(L);
    return 1;
}
const char* equipmentFields(lua_State* L,EquipmentRecipes::Fields& fields) {
    lua_pushnil(L);
    while(lua_next(L,3)) {
        if(fields.size()>=4096-frame(L).operations) return "native action/query budget exceeded";
        if(lua_type(L,-2)!=LUA_TSTRING) return "expected an INI field name";
        size_t length{};
        auto raw=lua_tolstring(L,-2,&length);
        if(!length || length>65535 || length!=strlen(raw) || strpbrk(raw,"=\r\n")) return "invalid INI field name";
        string value;
        if(lua_isboolean(L,-1)) value=lua_toboolean(L,-1)?"yes":"no";
        else if(lua_isstring(L,-1)) {
            auto data=lua_tolstring(L,-1,&length);
            if(length!=strlen(data) || strpbrk(data,"\r\n")) return "invalid INI field value";
            value.assign(data,length);
        } else return "equipment field values must be strings, numbers or booleans";
        if(!fields.emplace(raw,std::move(value)).second) return "duplicate equipment field";
        lua_pop(L,1);
    }
    return fields.empty()?"expected at least one equipment field":nullptr;
}
template<class T> int registerEquipment(lua_State* L) {
    auto& f=frame(L);
    if(f.damage) return luaL_error(L,"equipment registration unavailable during damage interception");
    charge(L,1);
    auto base=T::Find(luaL_checkstring(L,2));
    luaL_checktype(L,3,LUA_TTABLE);
    if(!base) {configLog(string("Equipment registration: unknown base ")+lua_tostring(L,2));lua_pushnil(L);return 1;}
    const char* error;
    T* type=nullptr;
    {
        EquipmentRecipes::Fields fields;
        error=equipmentFields(L,fields);
        f.operations+=static_cast<unsigned>(fields.size());
        if(!error) type=EquipmentRecipes::derive(base,std::move(fields));
    }
    if(error) return luaL_error(L,"%s",error);
    if(type) {lua_pushstring(L,type->ID);f.changed=true;} else lua_pushnil(L);
    return 1;
}
static constexpr luaL_Reg typeMethods[]={
    {"productionType",productionType},
    {"typeIni",typeIni},{"typeRule",typeRule},{"registerType",registerType},
    {"weaponIni",equipmentIni<WeaponTypeClass>},{"warheadIni",equipmentIni<WarheadTypeClass>},
    {"weaponRule",weaponRule},{"warheadRule",warheadRule},
    {"registerWeapon",registerEquipment<WeaponTypeClass>},{"registerWarhead",registerEquipment<WarheadTypeClass>},{nullptr,nullptr}
};
