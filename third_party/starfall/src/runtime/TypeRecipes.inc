// Native types own resources allocated by their normal INI readers.
namespace TypeRecipes {
using RegisteredTypes::Fields;
std::map<string,Fields> mapOverrides;
std::map<string,TechnoTypeClass*> byRecipe;

Fields sectionFields(CCINIClass* ini,const char* name) {
    Fields result;
    if(auto sec=ini?ini->GetSection(name):nullptr)
        for(auto n=sec->Entries.GenericList::First();n && n->IsValid();n=n->Next()) {
            auto e=static_cast<INIClass::INIEntry*>(n);
            if(e->Key && e->Value) {
                string raw=e->Value;
                result[e->Key]=trim(raw.substr(0,raw.find(';')));
            }
        }
    return result;
}
void readMap(CCINIClass* ini) {
    mapOverrides.clear();
    auto collect=[&](const auto& types) {
        for(auto type:types) {
            auto fields=sectionFields(ini,type->ID);
            if(!fields.empty()) mapOverrides.emplace(lower(type->ID),std::move(fields));
        }
    };
    collect(TechnoTypeClass::Array);collect(WeaponTypeClass::Array);collect(WarheadTypeClass::Array);
    auto general=sectionFields(ini,"General");
    if(auto field=general.find("DirectControl.CameraFollow");field!=general.end())
        mapOverrides["general"].insert(*field);
    auto combat=sectionFields(ini,"CombatDamage");
    for(const char* key:{"OpenTopped.Nested","Shrapnel.TargetAir"})
        if(auto field=combat.find(key);field!=combat.end())
            mapOverrides["combatdamage"].insert(*field);
    auto visual=sectionFields(ini,"AudioVisual");
    for(const char* key:{"Cloak.Visible","Cloak.Opacity"}) {
        if(auto field=visual.find(key);field!=visual.end())
            mapOverrides["audiovisual"].insert(*field);
    }
    // A map can introduce its launcher via Secondary= before the native weapon
    // array contains that ID. Keep its extension fields until native loading ends.
    if(ini) for(auto section=ini->Sections.First();section && section->IsValid();section=section->Next()) {
        if(section->Name && !mapOverrides.contains(lower(section->Name)) &&
           (ini->ReadBool(section->Name,"Decoy",false) || ini->Exists(section->Name,"TechnoType.CountsAs") ||
            ini->Exists(section->Name,"RallyPoint.Range") || ini->Exists(section->Name,"Placement.ExclusionRange") || ini->Exists(section->Name,"Placement.Rotations") || ini->Exists(section->Name,"Placement.RotateTurret")))
            mapOverrides.emplace(lower(section->Name),sectionFields(ini,section->Name));
    }
}
Fields effectiveFields(TechnoTypeClass* type) {
    if(auto it=RegisteredTypes::types.find(type);it!=RegisteredTypes::types.end()) return it->second.effective;
    auto fields=sectionFields(CCINIClass::INI_Rules,type->ID);
    if(auto it=mapOverrides.find(lower(type->ID));it!=mapOverrides.end())
        for(const auto& [key,value]:it->second) fields[key]=value;
    return fields;
}

std::optional<string> configuredField(AbstractTypeClass* type,const char* key) {
    if(auto section=mapOverrides.find(lower(type->ID));section!=mapOverrides.end()) {
        auto entry=section->second.find(key);
        if(entry!=section->second.end()) return entry->second;
    }
    auto rules=CCINIClass::INI_Rules;
    if(auto section=rules?rules->GetSection(type->ID):nullptr)
        for(auto n=section->Entries.GenericList::Last();n && n->IsValid();n=n->Prev()) {
            auto entry=static_cast<INIClass::INIEntry*>(n);
            if(entry->Key && entry->Value && !_stricmp(entry->Key,key)) {
                string raw=entry->Value;
                return trim(raw.substr(0,raw.find(';')));
            }
        }
    return std::nullopt;
}

std::optional<string> iniField(TechnoTypeClass* type,const char* key) {
    if(auto design=RegisteredTypes::types.find(type);design!=RegisteredTypes::types.end()) {
        const auto& fields=design->second.effective;
        auto entry=fields.find(key);
        return entry!=fields.end()?std::optional<string>(entry->second):std::nullopt;
    }
    return configuredField(type,key);
}

void bindPlacementRules() {
    PlacementRotations::clear();
    PlacementExclusion::clear();
    for(auto type:BuildingTypeClass::Array) if(auto range=iniField(type,"Placement.ExclusionRange"))
        PlacementExclusion::configure(type,*range,iniField(type,"Placement.ExclusionTypes").value_or(""),
            iniField(type,"Placement.ExclusionHouses").value_or("All"),
            iniField(type,"Placement.ExclusionSHP").value_or(""));
    for(auto type:TechnoTypeClass::Array) {
        if(auto raw=iniField(type,"TechnoType.CountsAs")) {
            auto parent=TechnoTypeClass::Find(trim(*raw).c_str());
            if(parent && parent!=type && parent->WhatAmI()==type->WhatAmI()) PlacementRotations::addParent(type,parent);
            else configLog(string("[")+type->ID+"] invalid TechnoType.CountsAs="+*raw);
        }
    }
    for(auto type:BuildingTypeClass::Array) if(auto raw=iniField(type,"Placement.Rotations")) {
        vector<BuildingTypeClass*> variants;
        bool valid=BuildingSpawn::supported(type);
        for(const auto& id:split(*raw)) {
            auto other=BuildingTypeClass::Find(id.c_str());
            if(!other || other==type || other->BuildCat!=type->BuildCat || !BuildingSpawn::supported(other) ||
               std::find(variants.begin(),variants.end(),other)!=variants.end()) valid=false;
            variants.push_back(other);
        }
        if(valid && (variants.size()==1 || variants.size()==3)) PlacementRotations::addRotations(type,variants);
        else configLog(string("[")+type->ID+"] invalid Placement.Rotations="+*raw);
    }
    for(auto type:BuildingTypeClass::Array) if(auto raw=iniField(type,"Placement.RotateTurret")) {
        auto value=lower(trim(*raw));
        if(value=="no" || value=="false" || value=="0") continue;
        if((value=="yes" || value=="true" || value=="1") && type->Turret && BuildingSpawn::supported(type))
            PlacementRotations::enableTurretRotation(type);
        else configLog(string("[")+type->ID+"] invalid Placement.RotateTurret="+*raw+" (requires an ordinary turret building)");
    }
    PlacementRotations::finalize([](BuildingTypeClass* type){return iniField(type,"ROT").has_value();});
}
void bindTurretModel(UnitTypeClass* type) {
    ArtSp::TurretModels::configure(type,lower(iniField(type,"TurretModel").value_or("")),
        lower(iniField(type,"BarrelModel").value_or("")));
}
void bindFixedWing(UnitTypeClass* type) {
    if(auto raw=iniField(type,"Jumpjet.FixedWing")) {
        auto value=lower(trim(*raw));
        if(value=="no" || value=="false" || value=="0") return;
        if((value=="yes" || value=="true" || value=="1") && type->Locomotor==LocomotionClass::CLSIDs::Jumpjet)
            FixedWing::types.insert(type);
        else configLog(string("[")+type->ID+"] invalid Jumpjet.FixedWing (requires Jumpjet vehicle and yes/no)");
    }
}
bool controlFlag(const string& section,const char* key,const std::optional<string>& raw,bool fallback=false) {
    if(!raw) return fallback;
    auto value=lower(trim(*raw));
    if(value=="yes" || value=="true" || value=="1") return true;
    if(value=="no" || value=="false" || value=="0") return false;
    configLog("["+section+"] invalid "+key+" (requires yes/no)");
    return fallback;
}
void bindControl(TechnoTypeClass* type) {
    auto flag=[&](const char* key){return controlFlag(type->ID,key,iniField(type,key));};
    DirectControl::Options opt;
    opt.lock=flag("SelectionLock");
    opt.drive=flag("DirectControl");
    if(!opt.lock && !opt.drive) return;
    using Id=LocomotionClass::CLSIDs;
    if(type->Locomotor!=Id::Drive && type->Locomotor!=Id::Walk && type->Locomotor!=Id::Mech) {
        configLog(string("[")+type->ID+"] direct control requires Drive, Walk or Mech");return;
    }
    opt.camera=opt.lock && flag("SelectionLock.CameraFollow");
    opt.aim=opt.drive && flag("DirectControl.MouseAim");
    opt.automatic=opt.aim && flag("DirectControl.AutoFire");
    DirectControl::types[type]=opt;
    DirectControl::hasLocks|=opt.lock;
}
void bindGlobalRules() {
    auto general=[](const char* key,const char* fallback) {
        if(auto section=mapOverrides.find("general");section!=mapOverrides.end())
            if(auto it=section->second.find(key);it!=section->second.end()) return it->second;
        return PassiveRules::read("General",key,fallback);
    };
    DirectControl::types.clear();DirectControl::hasLocks=false;
    DirectControl::follow=controlFlag("General","DirectControl.CameraFollow",general("DirectControl.CameraFollow","yes"),true);
    for(auto type:UnitTypeClass::Array) bindControl(type);
    for(auto type:InfantryTypeClass::Array) bindControl(type);
    GuardPoints::clearRanges();
    for(auto type:BuildingTypeClass::Array) if(auto range=iniField(type,"RallyPoint.Range"))
        GuardPoints::configureRange(type,*range);
    auto combatFlag=[](const char* key) {
        auto value=PassiveRules::read("CombatDamage",key,"no");
        if(auto section=mapOverrides.find("combatdamage");section!=mapOverrides.end())
            if(auto it=section->second.find(key);it!=section->second.end()) value=lower(it->second);
        if(value=="yes" || value=="true" || value=="1") return true;
        if(value!="no" && value!="false" && value!="0") PassiveRules::invalidField("CombatDamage",key);
        return false;
    };
    ActSp::NestedOpenTopped::enabled=combatFlag("OpenTopped.Nested");
    ActSp::AirShrapnel::enabled=combatFlag("Shrapnel.TargetAir");
    auto field=[](const char* key) {
        if(auto section=mapOverrides.find("audiovisual");section!=mapOverrides.end())
            if(auto it=section->second.find(key);it!=section->second.end()) return it->second;
        return PassiveRules::readRaw("AudioVisual",key);
    };
    ArtSp::VisibleCloak::readGlobal(field("Cloak.Visible"),field("Cloak.Opacity"));
    for(auto type:InfantryTypeClass::Array) ArtSp::VisibleCloak::bind(type,iniField(type,"Cloak.Visible"));
    for(auto type:UnitTypeClass::Array) ArtSp::VisibleCloak::bind(type,iniField(type,"Cloak.Visible"));
}
void bindTurretArc(TechnoTypeClass* type) {
    if(type->Turret) ActSp::TurretArc::configure(type,iniField(type,"Turret.DefaultAngle"),
        iniField(type,"Turret.Angle"),iniField(type,"Turret.Action"));
}
void bindTurretTypes() {
    ActSp::TurretArc::reset();
    FixedWing::types.clear();
    for(auto type:UnitTypeClass::Array) { bindTurretModel(type); bindTurretArc(type); bindFixedWing(type); }
    for(auto type:BuildingTypeClass::Array) bindTurretArc(type);
}

std::optional<string> liveRule(TechnoTypeClass* type,const string& key) {
    if(key=="strength") return std::to_string(type->Strength);
    if(key=="cost") return std::to_string(type->Cost);
    // Native movement speed is stored in leptons, while rules use a 100-point scale.
    if(key=="speed") return std::to_string((static_cast<int64_t>(type->Speed)*100+128)/256);
    if(key=="sight") return std::to_string(type->Sight);
    if(key=="passengers") return std::to_string(type->Passengers);
    if(key=="techlevel") return std::to_string(type->TechLevel);
    if(key=="image") return type->ImageFile;
    if(key=="turretmodel" || key=="barrelmodel") {
        if(type->WhatAmI()!=AbstractType::UnitType) return std::nullopt;
        return ArtSp::TurretModels::modelName(static_cast<UnitTypeClass*>(type),key=="barrelmodel");
    }
    if(key=="uiname") return type->UINameLabel;
    if(key=="primary" || key=="eliteprimary" || key=="secondary" || key=="elitesecondary") {
        auto weapon=type->GetWeapon(key.ends_with("secondary")?1:0,key.starts_with("elite")).WeaponType;
        return weapon?string(weapon->ID):string("none");
    }
    return std::nullopt;
}

bool resolve(const PassiveAction& action,const Event& event,TechnoClass* holder,Fields& result) {
    std::map<TechnoTypeClass*,Fields> sources;
    for(const auto& [key,value]:action.typeOverrides) {
        auto expr=lower(value);
        const bool self=expr.starts_with("$self.ini.") || expr.starts_with("$self.rule.");
        TechnoTypeClass* source=nullptr;
        size_t dot;
        if(expr.starts_with("$production(")) {
            const auto end=expr.find(')');
            const auto ref=expr.substr(0,end==string::npos?end:end+1);
            if(!ProductionRef::current(ref) || (expr.compare(end+1,5,".ini.") && expr.compare(end+1,6,".rule."))) {
                configLog("Type registration: invalid production reference "+value);return false;
            }
            auto root=TechnoTypeClass::Find(ProductionRef::root(ref).c_str());
            source=Research::Detail::productionType(HouseClass::Array.GetItemOrDefault(event.owner),root);
            dot=expr.find('.',end+2);
        } else if(self || expr.starts_with("$target.ini.") || expr.starts_with("$target.rule.")) {
            source=resultUnitType({self?ActionTypeRef::Source::Self:ActionTypeRef::Source::Target},event,holder);
            dot=expr.find('.',expr.find('.')+1);
        } else {
            result[key]=value;continue;
        }
        if(!source) {configLog("Type registration: missing source for "+value);return false;}
        const auto field=expr.substr(dot+1);
        if(field.empty()) {configLog("Type registration: missing field in "+value);return false;}
        if(expr.substr(0,dot).ends_with(".ini")) {
            auto [it,fresh]=sources.try_emplace(source);
            if(fresh) it->second=effectiveFields(source);
            if(auto entry=it->second.find(field);entry!=it->second.end()) result[key]=entry->second;
        } else {
            auto actual=liveRule(source,field);
            if(!actual) {configLog("Type registration: unsupported actual rule "+value);return false;}
            result[key]=*actual;
        }
    }
    return true;
}

string identity(const AbstractTypeClass* base,const Fields& values) {
    string key=std::to_string(static_cast<unsigned>(base->WhatAmI()))+"/"+lower(base->ID);
    for(const auto& [field,value]:values) {
        key.push_back('\0');key+=lower(field);key.push_back('\0');key+=value;
    }
    return key;
}

void rebuildIndex() {
    byRecipe.clear();
    for(auto type:TechnoTypeClass::Array)
        if(auto it=RegisteredTypes::types.find(type);it!=RegisteredTypes::types.end())
            byRecipe.try_emplace(identity(it->second.base,it->second.overrides),type);
}

template<typename Type>
Type* derive(Type* base,Fields overrides) {
    constexpr char kind=Type::AbsID==AbstractType::UnitType?'V':Type::AbsID==AbstractType::BuildingType?'B':
        Type::AbsID==AbstractType::InfantryType?'I':'A';
    if(!base || !CCINIClass::INI_Rules) return nullptr;
    for(auto key:{"Primary","ElitePrimary","Secondary","EliteSecondary"}) {
        auto it=overrides.find(key);
        if(it==overrides.end() || it->second.empty() || !_stricmp(it->second.c_str(),"none")) continue;
        auto weapon=WeaponTypeClass::Find(it->second.c_str());
        if(!weapon) {configLog("Type registration: unknown weapon "+it->second);return nullptr;}
        it->second=weapon->ID;
    }
    if(auto it=overrides.find("Strength");it!=overrides.end()) {
        const auto& value=it->second;int strength{};
        auto n=std::from_chars(value.data(),value.data()+value.size(),strength);
        if(n.ec!=std::errc{} || n.ptr!=value.data()+value.size() || strength<1) {
            configLog("Type registration: invalid Strength="+value);return nullptr;
        }
    }
    if(auto it=overrides.find("Primary");it!=overrides.end()) overrides.try_emplace("ElitePrimary",it->second);
    TechnoTypeClass* input=base;
    if(auto it=RegisteredTypes::types.find(base);it!=RegisteredTypes::types.end()) {
        for(const auto& [key,value]:it->second.overrides) overrides.try_emplace(key,value);
        base=static_cast<Type*>(it->second.base);
    }
    auto key=identity(base,overrides);
    // Also finds migrated designs whose native IDs predate the recipe hash.
    if(auto found=byRecipe.find(key);found!=byRecipe.end()) return static_cast<Type*>(found->second);
    auto inherited=effectiveFields(input);
    if(Type::Array.Count>=512 || inherited.empty()) {configLog(string("Type registration: unavailable base or type limit: ")+base->ID);return nullptr;}
    uint64_t hash=14695981039346656037ull;
    for(unsigned char c:key) hash=(hash^c)*1099511628211ull;
    char id[24]{};
    for(;;++hash) {
        sprintf_s(id,"SFR%c%016llX",kind,static_cast<unsigned long long>(hash));
        if(!TechnoTypeClass::Find(id) && !CCINIClass::INI_Rules->GetSection(id) && !mapOverrides.contains(lower(id))) break;
    }
    inherited.try_emplace("Image",base->ImageFile[0]?base->ImageFile:base->ID);
    if constexpr(Type::AbsID==AbstractType::UnitType) inherited["CrateGoodie"]="no";
    for(const auto& [field,value]:overrides) inherited[field]=value;
    auto ini=GameCreate<CCINIClass>();
    if(!ini) return nullptr;
    bool wrote=true;
    for(const auto& [field,value]:inherited)
        if(!ini->WriteString(id,field.c_str(),value.c_str()) && !value.empty()) {wrote=false;break;}
    auto type=wrote?Type::FindOrAllocate(id):nullptr;
    bool ok=type && type->LoadFromINI(ini);
    CCINIClass::UnloadINIFile(ini);
    if(!ok) {
        if(type) GameDelete(type);
        configLog(string("Type registration: could not initialize ")+id);return nullptr;
    }
    if(!overrides.contains("UIName")) {
        strcpy_s(type->UINameLabel,base->UINameLabel);type->UIName=base->UIName;
    }
    RegisteredTypes::types.emplace(type,RegisteredTypes::Design{base,std::move(overrides),std::move(inherited)});
    if constexpr(Type::AbsID==AbstractType::UnitType || Type::AbsID==AbstractType::InfantryType)
        ArtSp::VisibleCloak::bind(type,iniField(type,"Cloak.Visible"));
    if constexpr(Type::AbsID==AbstractType::UnitType) {bindTurretModel(type);bindFixedWing(type);}
    if constexpr(Type::AbsID==AbstractType::BuildingType)
        if(auto range=iniField(type,"RallyPoint.Range")) GuardPoints::configureRange(type,*range);
    if constexpr(Type::AbsID==AbstractType::UnitType || Type::AbsID==AbstractType::InfantryType) bindControl(type);
    if constexpr(Type::AbsID==AbstractType::UnitType || Type::AbsID==AbstractType::BuildingType) bindTurretArc(type);
    byRecipe.emplace(std::move(key),type);
    bindings.erase(id);mountedBindings.erase(id);
    Research::Detail::installProductionCheck();
    return type;
}
TechnoTypeClass* registerType(AbstractType kind,TechnoTypeClass* base,const Fields& fields) {
    if(!base || base->WhatAmI()!=kind) return nullptr;
    switch(kind) {
        case AbstractType::UnitType: return derive(static_cast<UnitTypeClass*>(base),fields);
        case AbstractType::InfantryType: return derive(static_cast<InfantryTypeClass*>(base),fields);
        case AbstractType::AircraftType: return derive(static_cast<AircraftTypeClass*>(base),fields);
        case AbstractType::BuildingType: return derive(static_cast<BuildingTypeClass*>(base),fields);
        default: return nullptr;
    }
}
}
