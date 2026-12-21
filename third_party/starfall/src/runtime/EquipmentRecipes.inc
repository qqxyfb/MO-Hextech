namespace EquipmentRecipes {
using TypeRecipes::Fields;
struct Design {
    AbstractTypeClass* base;
    Fields overrides,effective;
};
// Iteration by native ID keeps the serialized registry independent of allocation addresses.
std::map<string,Design> designs;
std::map<string,string> byRecipe;

Fields effectiveFields(AbstractTypeClass* type) {
    if(auto found=designs.find(type->ID);found!=designs.end()) return found->second.effective;
    auto fields=TypeRecipes::sectionFields(CCINIClass::INI_Rules,type->ID);
    // The script loaders also accept Starfall.ini settings.
    auto extensions=ActionSequence::fields({},lower(type->ID));
    for(const auto& [key,value]:extensions)
        if(key=="rockerpitch" || key=="rockerpitch.turrettravel" || key.starts_with("script.param.") || key.starts_with("starfall.fire") || key.starts_with("starfall.detonate"))
            fields[key]=value;
    if(auto map=TypeRecipes::mapOverrides.find(lower(type->ID));map!=TypeRecipes::mapOverrides.end())
        for(const auto& [key,value]:map->second) fields[key]=value;
    return fields;
}

bool bindScript(AbstractTypeClass* type,const Fields& fields) {
    bool weapon=type->WhatAmI()==AbstractType::WeaponType;
    auto file=fields.find(weapon?"Starfall.FireScript":"Starfall.DetonateScript");
    if(file==fields.end() || file->second.empty()) return true;
    ScriptFields params;
    for(const auto& [name,value]:fields) {
        auto key=lower(name);
        if(key.starts_with("script.param.") && key.size()>13) params[weapon?key.substr(13):key]=value;
    }
    if(weapon) {
        auto fn=fields.find("Starfall.FireFunction");
        return bindWeaponScript(static_cast<WeaponTypeClass*>(type),file->second,fn==fields.end()?"onFire":fn->second,params);
    }
    params["starfall.detonatescript"]=file->second;
    if(auto fn=fields.find("Starfall.DetonateFunction");fn!=fields.end()) params["starfall.detonatefunction"]=fn->second;
    return ActionSequence::bindWarheadScript(static_cast<WarheadTypeClass*>(type),params);
}

CCINIClass* makeIni(const char* id,const Fields& fields) {
    auto ini=GameCreate<CCINIClass>();
    if(!ini) return nullptr;
    for(const auto& [key,value]:fields) if(!ini->WriteString(id,key.c_str(),value.c_str()) && !value.empty()) {
        CCINIClass::UnloadINIFile(ini);return nullptr;
    }
    return ini;
}
void bindDecoy(WeaponTypeClass* gun,const Fields& fields) {
    auto field=[&](const char* key)->std::optional<string> {
        auto entry=fields.find(key);
        return entry==fields.end()?std::nullopt:std::optional<string>(entry->second);
    };
    ActSp::Decoys::bind(gun,field("Decoy"),field("Decoy.Duration"),field("Decoy.Chance"),field("Decoy.Range"));
}
bool bind(AbstractTypeClass* type,const Fields& fields,CCINIClass* ini) {
    if(!bindScript(type,fields)) return false;
    if(type->WhatAmI()==AbstractType::WeaponType) {
        auto gun=static_cast<WeaponTypeClass*>(type);
        bindDecoy(gun,fields);
        if(auto it=fields.find("CanTargetHouses");it!=fields.end()) SplitFire::bind(gun,it->second);
        auto pitch=fields.find("RockerPitch"),travel=fields.find("RockerPitch.TurretTravel");
        if(pitch!=fields.end() || travel!=fields.end())
            ActSp::RockerPitch::bind(gun,pitch==fields.end()?"":pitch->second,travel==fields.end()?"":travel->second);
        ArtSp::Tracers::bindRules(gun,ini);
        ArtSp::ContinuousBeam::bindRules(gun,ini);
    } else if(type->WhatAmI()==AbstractType::WarheadType) {
        auto wh=static_cast<WarheadTypeClass*>(type);
        warheadHouses[wh]={ini->ReadBool(wh->ID,"AffectsOwner",wh->AffectsAllies),
            ini->ReadBool(wh->ID,"AffectsEnemies",true),ini->ReadBool(wh->ID,"AffectsNeutral",true)};
    }
    return true;
}
void rebind() {
    for(const auto& [id,design]:designs) {
        AbstractTypeClass* type=design.base->WhatAmI()==AbstractType::WeaponType?
            static_cast<AbstractTypeClass*>(WeaponTypeClass::Find(id.c_str())):WarheadTypeClass::Find(id.c_str());
        if(auto ini=makeIni(type->ID,design.effective)) {
            EquipmentRecipes::bind(type,design.effective,ini);
            CCINIClass::UnloadINIFile(ini);
        } else configLog("Equipment registration: cannot restore bindings for "+id);
    }
}
template<class T> bool reference(Fields& fields,const char* key) {
    auto it=fields.find(key);
    if(it==fields.end()) return true;
    if(auto value=T::Find(it->second.c_str())) {it->second=value->ID;return true;}
    configLog(string("Equipment registration: unknown ")+key+"="+it->second);
    return false;
}
template<class T> bool optionalReferences(const Fields& fields,const char* key) {
    auto it=fields.find(key);
    if(it==fields.end()) return true;
    for(const auto& id:split(it->second)) {
        if(id=="none" || id=="<none>" || T::Find(id.c_str())) continue;
        configLog(string("Equipment registration: unknown ")+key+"="+id);return false;
    }
    return true;
}
template<class T> T* derive(T* input,Fields overrides) {
    if(!input || overrides.empty() || !CCINIClass::INI_Rules) return nullptr;
    if constexpr(T::AbsID==AbstractType::WeaponType) {
        if(!reference<WarheadTypeClass>(overrides,"Warhead") || !reference<BulletTypeClass>(overrides,"Projectile") ||
           !optionalReferences<AnimTypeClass>(overrides,"Anim") || !optionalReferences<AnimTypeClass>(overrides,"OccupantAnim") ||
           !optionalReferences<AnimTypeClass>(overrides,"AssaultAnim") || !optionalReferences<AnimTypeClass>(overrides,"OpenToppedAnim") ||
           !optionalReferences<ParticleSystemTypeClass>(overrides,"AttachedParticleSystem") ||
           !optionalReferences<VocClass>(overrides,"Report") || !optionalReferences<VocClass>(overrides,"DownReport")) return nullptr;
    } else if(!optionalReferences<AnimTypeClass>(overrides,"AnimList") || !optionalReferences<ParticleTypeClass>(overrides,"Particle") ||
              !optionalReferences<VoxelAnimTypeClass>(overrides,"DebrisTypes")) return nullptr;
    T* base=input;
    if(auto existing=designs.find(input->ID);existing!=designs.end()) {
        base=static_cast<T*>(existing->second.base);
        for(const auto& [key,value]:existing->second.overrides) overrides.try_emplace(key,value);
    }
    auto identity=TypeRecipes::identity(base,overrides);
    if(auto existing=byRecipe.find(identity);existing!=byRecipe.end()) return T::Find(existing->second.c_str());
    if(designs.size()>=1024) {configLog("Equipment registration: scenario recipe limit reached");return nullptr;}
    auto fields=effectiveFields(input);
    if(fields.empty()) {configLog(string("Equipment registration: no base rules for ")+input->ID);return nullptr;}
    for(const auto& [key,value]:overrides) fields[key]=value;
    if constexpr(T::AbsID==AbstractType::WeaponType) {
        if(!fields.contains("Warhead") && input->Warhead) fields["Warhead"]=input->Warhead->ID;
        if(!fields.contains("Projectile") && input->Projectile) fields["Projectile"]=input->Projectile->ID;
        if(!fields.contains("Warhead") || !fields.contains("Projectile") ||
           !reference<WarheadTypeClass>(fields,"Warhead") || !reference<BulletTypeClass>(fields,"Projectile")) return nullptr;
    }
    uint64_t hash=14695981039346656037ull;
    for(unsigned char c:identity) hash=(hash^c)*1099511628211ull;
    char id[24]{};
    do {
        sprintf_s(id,"SFR%c%016llX",T::AbsID==AbstractType::WeaponType?'W':'H',static_cast<unsigned long long>(hash++));
    } while(T::Find(id) || CCINIClass::INI_Rules->GetSection(id) || TypeRecipes::mapOverrides.contains(lower(id)));
    auto ini=makeIni(id,fields);
    if(!ini) return nullptr;
    auto type=T::FindOrAllocate(id);
    if(!type || !type->LoadFromINI(ini) || !EquipmentRecipes::bind(type,fields,ini)) {
        CCINIClass::UnloadINIFile(ini);
        if(type) GameDelete(type);
        configLog(string("Equipment registration: native loader failed for ")+id);return nullptr;
    }
    CCINIClass::UnloadINIFile(ini);
    designs.emplace(id,Design{base,std::move(overrides),std::move(fields)});
    byRecipe.emplace(std::move(identity),id);
    return type;
}
}
