void readPercentLimits();
struct PassiveGrant {
    vector<string> ids;
    int duration=-1;
    bool stackOnReapply=false;
};
struct WarheadGrantRule : PassiveGrant {
    vector<string> houses;
    vector<string> types{"*"};
};
struct WarheadHouses {bool owner,enemies,neutral;};
std::map<WarheadTypeClass*,WarheadHouses> warheadHouses;
bool warheadAllows(WarheadTypeClass* wh,HouseClass* source,HouseClass* target) {
    const auto& flags=warheadHouses.at(wh);
    if(!target || (target->IsNeutral() && !flags.neutral)) return false;
    if(!source) return true;
    if(source==target) return flags.owner;
    return source->IsAlliedWith(target)?wh->AffectsAllies:flags.enemies;
}
struct GrantPreset : PassiveGrant {
    vector<TechnoTypeClass*> targetTypes;
};
std::map<int,GrantPreset> grantPresets;
std::map<WarheadTypeClass*,WarheadGrantRule> grantRules;
bool readGrant(PassiveGrant& grant,const string& section,const char* listKey,const string& list,const char* durationKey) {
    if(!validatePassiveReferenceCase(section,listKey,list)) return false;
    grant.ids=split(list);
    if(grant.ids.empty() || std::any_of(grant.ids.begin(),grant.ids.end(),[](const string& id){return !skills.contains(id);}))
        return invalidField(section,string(listKey)+"="+list);
    auto duration=read(section,durationKey,"-1");
    if(duration!="-1" && (grant.duration=number(duration))<=0)
        return invalidField(section,string(durationKey)+"="+duration);
    return true;
}
void readGrantPresets() {
    const string section="Starfall.PassiveGrants";
    if(!validateRuleSectionCase(section,"registry",section)) return;
    for(const auto& key:sectionKeys(section)) {
        int index=number(key);
        if(index<0 || key!=std::to_string(index)) {invalidField(section,key);continue;}
        auto id=readRaw(section,key.c_str());
        if(id.empty()) {invalidField(section,key+" (missing preset)");continue;}
        if(!validateRuleSectionCase(section,key.c_str(),id) || !validateRuleKeyCase(id,"Passives") ||
           !validateRuleKeyCase(id,"Duration") || !validateRuleKeyCase(id,"TargetTypes")) continue;
        GrantPreset preset;
        if(!readGrant(preset,id,"Passives",readRaw(id,"Passives"),"Duration")) continue;
        auto types=split(read(id,"TargetTypes"));
        for(const auto& name:types) preset.targetTypes.push_back(TechnoTypeClass::Find(name.c_str()));
        if(std::find(preset.targetTypes.begin(),preset.targetTypes.end(),nullptr)!=preset.targetTypes.end()) {
            invalidField(id,"TargetTypes");continue;
        }
        grantPresets.emplace(index,std::move(preset));
    }
}
void readGrantRules() {
    for(auto wh:WarheadTypeClass::Array) {
        auto section=ActionSequence::mapFields.find(lower(wh->ID));
        auto flag=[&](const char* key,bool fallback) {
            if(section!=ActionSequence::mapFields.end()) {
                auto it=section->second.find(lower(key));
                if(it!=section->second.end()) {
                    auto value=lower(it->second);
                    if(includes({"yes","true","1"},value)) return true;
                    if(includes({"no","false","0"},value)) return false;
                }
            }
            auto ini=CCINIClass::INI_Rules;
            return ini?ini->ReadBool(wh->ID,key,fallback):fallback;
        };
        warheadHouses[wh]={flag("AffectsOwner",wh->AffectsAllies),flag("AffectsEnemies",true),flag("AffectsNeutral",true)};
        auto list=readRaw(wh->ID,"Starfall.GrantPassives");
        if(list.empty()) continue;
        if(!validateRuleSectionCase(wh->ID,"Starfall.GrantPassives",wh->ID) ||
           !validateRuleKeyCase(wh->ID,"Starfall.GrantPassives") ||
           !validateRuleKeyCase(wh->ID,"Starfall.GrantPassives.Duration") ||
           !validateRuleKeyCase(wh->ID,"Starfall.GrantPassives.StackOnReapply") ||
           !validateRuleKeyCase(wh->ID,"Starfall.GrantPassives.Houses") ||
           !validateRuleKeyCase(wh->ID,"Starfall.GrantPassives.TargetTypes")) continue;
        WarheadGrantRule rule;
        if(!readGrant(rule,wh->ID,"Starfall.GrantPassives",list,"Starfall.GrantPassives.Duration")) continue;
        auto reapply=read(wh->ID,"Starfall.GrantPassives.StackOnReapply","no");
        if(reapply!="yes" && reapply!="no") {invalidField(wh->ID,"Starfall.GrantPassives.StackOnReapply="+reapply);continue;}
        rule.stackOnReapply=reapply=="yes";
        rule.houses=split(read(wh->ID,"Starfall.GrantPassives.Houses","All"));
        if(rule.houses.empty() || std::any_of(rule.houses.begin(),rule.houses.end(),[](const string& h){
            return !includes({"all","self","allies","enemies","neutral"},h);
        })) {invalidField(wh->ID,"Starfall.GrantPassives.Houses");continue;}
        rule.types=split(read(wh->ID,"Starfall.GrantPassives.TargetTypes","*"));
        if(rule.types.empty() || std::any_of(rule.types.begin(),rule.types.end(),[](const string& type) {
            return type!="*" && !Research::isTargetCategory(type) && !TechnoTypeClass::Find(type.c_str());
        })) {invalidField(wh->ID,"Starfall.GrantPassives.TargetTypes");continue;}
        grantRules.emplace(wh,std::move(rule));
    }
}
bool readActive(const string& id,const std::set<string>& fields,ActiveSkills::Spec& spec) {
    using K=ActiveSkills::Kind;
    auto kind=read(id,"Active.Target","None"),mode=read(id,"Active.CastMode","Single");
    if(!includes({"none","unit","point","area","direction"},kind)) return invalidField(id,"Active.Target");
    if(!includes({"single","all"},mode)) return invalidField(id,"Active.CastMode");
    auto interrupt=read(id,"Active.InterruptOrders","yes");
    if(!includes({"yes","no"},interrupt)) return invalidField(id,"Active.InterruptOrders");
    auto deploy=read(id,"Active.UseDeploy","no");
    if(!includes({"yes","no"},deploy) || (deploy=="yes" && kind!="none"))
        return invalidField(id,"Active.UseDeploy requires a boolean and an untargeted skill");
    spec.useDeploy=deploy=="yes";
    spec.interruptOrders=interrupt=="yes";
    spec.id=lower(id);spec.all=mode=="all";
    spec.name=PassiveRules::readDisplayText(id,"Active.Name",id.c_str());
    spec.description=PassiveRules::readDisplayText(id,"Active.Description");
    spec.icon=readLiteral(id,"Active.Icon");
    spec.slot=number(read(id,"Active.Slot","0"));
    if(spec.slot<0 || spec.slot>6) return invalidField(id,"Active.Slot requires 0..6");
    if(fields.contains("active.infantrysequence")) {
        auto name=read(id,"Active.InfantrySequence");
        spec.infantrySequence=InfantryCastArt::parse(name);
        if(spec.infantrySequence==Sequence::Nothing && name!="none") return invalidField(id,"Active.InfantrySequence="+name);
    }
    if(fields.contains("active.vehicleanim")) {
        auto name=read(id,"Active.VehicleAnim");
        if(name!="fire" && name!="none") return invalidField(id,"Active.VehicleAnim="+name);
        spec.vehicleFire=name=="fire";
    }
    if(fields.contains("active.buildinganim")) {
        auto name=read(id,"Active.BuildingAnim");
        spec.buildingSlot=buildingAnimationSlot(name);
        if(spec.buildingSlot==BuildingAnimSlot::None) return invalidField(id,"Active.BuildingAnim="+name);
    }
    spec.indicatorTexture=readLiteral(id,"Active.Indicator.Texture");
    spec.arrowTexture=readLiteral(id,"Active.Indicator.Arrow.Texture");
    auto width=read(id,"Active.Indicator.Arrow.Width","0.75");
    auto parsedWidth=std::from_chars(width.data(),width.data()+width.size(),spec.arrowWidth);
    if(parsedWidth.ec!=std::errc{} || parsedWidth.ptr!=width.data()+width.size() ||
       !std::isfinite(spec.arrowWidth) || spec.arrowWidth<0.1 || spec.arrowWidth>8)
        return invalidField(id,"Active.Indicator.Arrow.Width");
    spec.arrowHead=number(read(id,"Active.Indicator.Arrow.Head","25"));
    spec.arrowTail=number(read(id,"Active.Indicator.Arrow.Tail","37"));
    spec.indicatorOpacity=number(read(id,"Active.Indicator.Opacity","90"));
    if(spec.arrowHead<1 || spec.arrowHead>98 || spec.arrowTail<1 || spec.arrowTail>98 || spec.arrowHead+spec.arrowTail>=100)
        return invalidField(id,"Active.Indicator.Arrow.Head/Tail");
    if(spec.indicatorOpacity<0 || spec.indicatorOpacity>100) return invalidField(id,"Active.Indicator.Opacity");
    spec.kind=kind=="unit"?K::Unit:kind=="area"?K::Area:kind=="direction"?K::Direction:kind=="point"?K::Point:K::None;
    spec.range=number(read(id,"Active.Range","0"));spec.radius=number(read(id,"Active.Radius","0"));
    spec.distance=number(read(id,"Active.Distance","0"));
    if(spec.range<0 || spec.range>128 || ((spec.kind==K::None || spec.kind==K::Direction) && spec.range)) return invalidField(id,"Active.Range");
    if(spec.radius<0 || spec.radius>128 || (spec.kind==K::Area)!=(spec.radius>0)) return invalidField(id,"Active.Radius");
    if(spec.distance<0 || spec.distance>128 || (spec.kind==K::Direction)!=(spec.distance>0)) return invalidField(id,"Active.Distance");
    auto shape=read(id,"Active.Shape");
    if(!shape.empty() && (spec.kind!=K::Area || shape!="circle")) return invalidField(id,"Active.Shape");
    spec.houses=split(read(id,"Active.Houses"));
    if((!spec.houses.empty() && spec.kind!=K::Unit) || std::any_of(spec.houses.begin(),spec.houses.end(),
        [](const auto& h){return !includes({"all","self","allies","enemies","neutral"},h);})) return invalidField(id,"Active.Houses");
    return true;
}
ScriptRuntime::Module* loadScript(const string& name,const std::filesystem::path* loose=nullptr) {
    auto key=lower(name);
    if(auto it=scriptModules.find(key);it!=scriptModules.end()) return &it->second;
    if(!key.ends_with(".lua") || key.size()>=MAX_PATH || key.find_first_of("/\\:")!=string::npos ||
       !attemptedScripts.insert(key).second) return nullptr;
    constexpr size_t limit=1024*1024;
    string source,error;
    if(loose) {
        std::ifstream stream(*loose,std::ios::binary|std::ios::ate);
        auto size=stream.tellg();
        if(size<0 || size>limit) {configLog("Lua: cannot read "+name+" (1 MiB limit)");return nullptr;}
        source.resize(static_cast<size_t>(size));stream.seekg(0);
        if(!stream.read(source.data(),size)) {configLog("Lua: read failed "+name);return nullptr;}
    } else {
        auto bytes=Resources::mountedBytes(name,limit);
        if(bytes.empty()) return nullptr;
        source.assign(bytes.begin(),bytes.end());
    }
    if(source.starts_with("\xEF\xBB\xBF")) source.erase(0,3);
    ScriptRuntime::Module m;m.file=name;
    ScriptRuntime::Call call{&m,&source,nullptr,nullptr,nullptr};
    if(!ScriptRuntime::run(call,error)) {configLog("Lua "+name+": "+error);return nullptr;}
    return &scriptModules.emplace(key,std::move(m)).first->second;
}

void discoverScripts(std::set<string>& ids) {
    ScriptRuntime::clearPool();
    namespace fs=std::filesystem;
    std::error_code ec;
    vector<fs::path> paths;
    for(fs::directory_iterator it(".",ec),end;!ec && it!=end;it.increment(ec)) {
        if(it->is_regular_file(ec) && !_wcsicmp(it->path().extension().c_str(),L".lua")) paths.push_back(it->path());
    }
    std::sort(paths.begin(),paths.end());
    const auto iniIds=ids;
    std::set<string> discovered;
    auto discover=[&](const string& name,const fs::path* path) {
        auto file=lower(name);
        if(!discovered.insert(file).second) return;
        auto module=loadScript(name,path);
        if(!module) {if(!path) configLog("[Starfall.LuaScripts] cannot load "+name);return;}
        auto& m=*module;
        auto id=lower(trim(m.id)),trigger=lower(m.trigger);
        // An explicitly registered INI definition takes precedence over legacy Lua metadata.
        if(!id.empty() && !iniIds.contains(id)) {
            if(ids.contains(id)) {configLog("Lua "+m.file+": duplicate skill ID: "+id);scriptModules.erase(file);return;}
            if(id.size()>127 || trigger.empty()) {configLog("Lua "+m.file+": invalid skill ID or missing trigger: "+id);scriptModules.erase(file);return;}
            bool active=trigger=="active";
            ids.insert(id);
            auto& f=scriptDefinitions[id];
            f={{"trigger",trigger},{"action","runscript"},{"action.script",file},
               {"action.function",lower(m.callback.empty()?(active?"onCast":m.trigger):m.callback)},{"cooldown",std::to_string(m.cooldown)}};
            if(active) {
                if(!m.name.empty()) f["active.name"]=m.name;
                f["active.icon"]=m.icon;
                if(!m.castMode.empty()) f["active.castmode"]=m.castMode;
                if(!m.targetKind.empty()) f["active.target"]=m.targetKind;
                f["active.shape"]=m.shape;f["active.houses"]=m.houses;
                f["active.range"]=std::to_string(m.castRange);f["active.radius"]=std::to_string(m.radius);
                f["active.distance"]=std::to_string(m.distance);
            }
            if(m.interval) f["interval"]=std::to_string(m.interval);
            if(!m.signal.empty()) f["signal"]=lower(m.signal);
            for(const auto& unit:split(m.units)) scriptBindings[unit].push_back(id);
        }
    };
    for(const auto& path:paths) {
        auto name=path.filename().u8string();
        discover(string(name.begin(),name.end()),&path);
    }
    for(const auto& entry:registryValues("Starfall.LuaScripts")) {
        auto name=lower(entry);
        if(!name.empty()) discover(name.ends_with(".lua")?name:name+".lua",nullptr);
    }
}
void rejectLinkedCycles() {
    vector<string> path;
    std::set<string> checked,invalid;
    std::map<string,size_t> visiting;
    std::function<void(const string&)> visit=[&](const string& id) {
        if(auto it=visiting.find(id);it!=visiting.end()) {
            string chain;
            for(size_t i=it->second;i<path.size();++i) {
                invalid.insert(path[i]);chain+=path[i]+" -> ";
            }
            invalidField(id,"Modifier.LinkedPassives cycle: "+chain+id);
            return;
        }
        if(!checked.insert(id).second) return;
        visiting.emplace(id,path.size());path.push_back(id);
        for(const auto& child:skills.at(id).linkedPassives) if(skills.contains(child)) visit(child);
        path.pop_back();visiting.erase(id);
    };
    for(const auto& [id,skill]:skills) if(!skill.linkedPassives.empty()) visit(id);
    for(const auto& id:invalid) skills.erase(id);
}
bool bindWeaponScript(WeaponTypeClass* weapon,const string& file,const string& function,const ScriptFields& params={}) {
    if(file.empty()) return true;
    if(weapon->Suicide || weapon->Spawner || weapon->LimboLaunch || weapon->DiskLaser)
        return invalidField(weapon->ID,"Starfall.FireScript requires a standard firing weapon");
    Skill script{};
    auto id="@weapon:"+lower(weapon->ID);
    script.id=id;script.trigger="onweaponfire";script.scriptParams=params;
    ScriptFields fields{{"action","runscript"},{"action.script",file},{"action.function",function}};
    if(!readAction(script,weapon->ID,&fields)) return false;
    weaponFireScripts[weapon]=&weaponScripts.insert_or_assign(id,std::move(script)).first->second;
    return true;
}
// GetFireError also accepts force-fire. Only dedicated support weapons should
// acquire friendly units automatically, even when ordinary splash can hurt allies.
namespace SplitFire {
enum Relation { Self=1, Ally=2, Enemy=4, Team=Self|Ally, All=Team|Enemy };
std::unordered_map<WeaponTypeClass*,unsigned> houses;
void bind(WeaponTypeClass* weapon,const string& value) {
    unsigned mask=0;
    for(const auto& token:split(value)) {
        if(token=="owner" || token=="self") mask|=Self;
        else if(token=="allies" || token=="ally") mask|=Ally;
        else if(token=="enemies" || token=="enemy") mask|=Enemy;
        else if(token=="team") mask|=Team;
        else if(token=="others") mask|=Ally|Enemy;
        else if(token=="all") mask|=All;
        else if(token!="none") return;
    }
    if(value.empty() || mask==All) houses.erase(weapon);
    else houses[weapon]=mask;
}
}
void readWeaponScripts() {
    for(auto weapon:WeaponTypeClass::Array) {
        const auto overlay=ActionSequence::mapFields.find(lower(weapon->ID));
        auto setting=[&](const char* key,const char* fallback="") {
            if(overlay!=ActionSequence::mapFields.end()) {
                auto it=overlay->second.find(lower(key));
                if(it!=overlay->second.end()) return it->second;
            }
            return readRaw(weapon->ID,key,fallback);
        };
        if(anyMultiShot) {
            auto it=overlay==ActionSequence::mapFields.end()?nullptr:&overlay->second;
            if(it && it->contains("cantargethouses")) SplitFire::bind(weapon,it->at("cantargethouses"));
            else if(auto ini=CCINIClass::INI_Rules) {
                char value[128]{};
                if(ini->ReadString(weapon->ID,"CanTargetHouses","",value,sizeof(value))) SplitFire::bind(weapon,value);
            }
        }
        auto file=setting("Starfall.FireScript");
        if(!file.empty()) bindWeaponScript(weapon,file,setting("Starfall.FireFunction","onFire"));
    }
}
template<class Registry>
void readVariableDeclarations(const string& variablesSection,Registry& current) {
    Registry variables;
    for(const auto& name:sectionKeys(variablesSection)) {
        auto raw=read(variablesSection,name.c_str());
        auto text=std::string_view(raw);
        if(text.starts_with('+')) text.remove_prefix(1);
        int value=0;
        auto parsed=std::from_chars(text.data(),text.data()+text.size(),value);
        if(!GlobalVariables::validName(name) || parsed.ec!=std::errc{} || parsed.ptr!=text.data()+text.size() || raw.starts_with("+-")) {
            invalidField(variablesSection,name+"="+raw+" (expected a variable name and signed integer)");
            continue;
        }
        auto saved=current.extract(name);
        if(saved.empty()) variables.try_emplace(name,value);
        else variables.insert(std::move(saved));
    }
    current.swap(variables);
}
bool validActionReferences(const Skill& s) {
    for(const auto& a:s.actions) {
        for(const auto& id:a.removePickupTypes)
            if(!pickupTypes.contains(id)) return invalidField(s.id,"Action.PickupTypes="+id);
        if(a.action=="spawnpickup" && !pickupTypes.contains(a.pickupType)) return invalidField(s.id,"Action.PickupType="+a.pickupType);
        if((a.action=="grantpassive" || a.action=="changepassivestack" || a.action=="resetstatetimer") && !skills.contains(a.passive))
            return invalidField(s.id,"Action.Passive="+a.passive);
        if(a.action=="stealpassive") for(const auto& id:a.passiveList)
            if(!skills.contains(id)) return invalidField(s.id,"Action.Passive="+id);
    }
    return true;
}
void loadPassiveDefinitions() {
    installRangeGetter<UnitClass>();installRangeGetter<InfantryClass>();
    ForceMove::installTargeting();
    installRangeGetter<AircraftClass>();installRangeGetter<BuildingClass>();
    indexRulesSections();
    Logistics::readItems();
    readVariableDeclarations("Starfall.GlobalVariables",GlobalVariables::values);
    readVariableDeclarations("Starfall.PlayerVariables",PlayerVariables::variables);
    readPercentLimits();
    std::set<string> ids;
    // Keep wire indices in their existing ID order. Only the HUD needs the
    // declaration order to break ties between explicitly requested slots.
    std::map<string,unsigned> registration;
    auto addPassive=[&](const string& id) {
        if(!id.empty() && id.size()<=127 && registerPassiveCase(id)) {
            auto [at,added]=ids.insert(lower(id));
            if(added) registration.emplace(*at,static_cast<unsigned>(registration.size()));
        }
    };
    if(validateRuleSectionCase(registry,"registry",registry)) {
        if (CCINIClass* ini = CCINIClass::INI_Rules) {
            const auto* nativeRegistry=rulesName(registry);
            const int count=ini->GetKeyCount(nativeRegistry);
            for (int i=0; i<count; ++i) {
                char id[128]{};
                ini->ReadString(nativeRegistry,ini->GetKeyName(nativeRegistry,i),"",id,sizeof(id));
                addPassive(trim(id));
            }
        }
        for(const auto& id:standalonePassiveIds(registry)) addPassive(id);
    }
    for(const auto& id:mapPassiveIds(registry)) addPassive(id);
    const string pickupRegistry="Starfall.PickupTypes";
    for(const auto& entry:registryValues(pickupRegistry)) {
        auto id=lower(entry);
        if(!id.empty()) pickupTypes.try_emplace(id);
    }
    UnitOrders::readDefinitions();
    discoverScripts(ids);
    StatusHUD::load();
    ActiveSkills::specs.clear();
    for (const auto& normalized : ids) {
        if (normalized.empty() || normalized.size()>127) continue;
        auto def=scriptDefinitions.find(normalized);
        parsingScript=def==scriptDefinitions.end()?nullptr:&*def;
        struct EndDefinition { ~EndDefinition(){parsingScript=nullptr;} } endDefinition;
        const auto& id=parsingScript?normalized:passiveSectionName(normalized);
        if(!validatePassiveRuleCase(id)) continue;
        Skill s{};
        auto saveSkill=[&] {
            s.id=normalized;
            s.trackTriggers=StatusHUD::track(s);
            anyPassiveVisuals|=bool(s.status);
            skills.emplace(normalized,s);
        };
        s.id=id; s.trigger=read(id,"Trigger");
        s.signal=read(id,"Signal");
        s.senderHouses=split(read(id,"Filter.SenderHouse","All"));
        s.senderKinds=split(read(id,"Filter.SenderKind","All"));
        s.houses=split(read(id,"Filter.TargetHouse","All"));
        s.kinds=split(read(id,"Filter.TargetKind","All"));
        for(const auto& value:s.houses) if(!includes({"all","self","allies","enemies","neutral","none"},value))
            configLog("["+id+"] Filter.TargetHouse="+value+" - 未知的所属方筛选值，不会匹配");
        for(const auto& value:s.kinds) if(!includes({"all","infantry","vehicle","aircraft","building","other","none"},value))
            configLog("["+id+"] Filter.TargetKind="+value+" - 未知的单位类别，不会匹配");
        const bool active=s.trigger=="active";
        s.count=number(read(id,"Condition.Count","1"));
        s.cooldown=number(read(id,"Cooldown",active && includes({"jumpto","ejectpassengers"},read(id,"Action"))?"120":"0"));
        s.chance=number(read(id,"Chance","100%"),true);
        s.maxTriggers=number(read(id,"MaxTriggers","0"));
        auto removeOnLimit=read(id,"RemoveOnMaxTriggers","no");
        if(removeOnLimit!="yes" && removeOnLimit!="no") {invalidField(id,"RemoveOnMaxTriggers="+removeOnLimit);continue;}
        s.removeOnMaxTriggers=removeOnLimit=="yes";
        auto interval=read(id,"Interval");
        if(s.trigger=="oninterval" || !interval.empty()) {
            s.interval=number(interval);
            if(s.trigger!="oninterval" || s.interval<=0) {invalidField(id,"Interval="+interval);continue;}
        }
        auto fields=sectionKeys(id);
        if(s.trigger=="oncast") {invalidField(id,"Trigger="+s.trigger+" (use Active)");continue;}
        if(active) s.trigger="oncast";
        for(const auto& key:fields) if(key.starts_with("script.param.") && key.size()>13)
            s.scriptParams.emplace(key.substr(13),readLiteral(id,key.c_str()));
        auto stackMax=read(id,"Stack.Max");
        if(!stackMax.empty() && (s.stackMax=number(stackMax))<=0) {invalidField(id,"Stack.Max="+stackMax);continue;}
        if(!readAnimations(s,fields) || !StatusHUD::parse(s,fields)) continue;
        if(s.trigger.empty() && (s.anim || s.tint || s.gainAnim || s.status) && std::all_of(fields.begin(),fields.end(),[](const string& key){return StatusHUD::isField(key) || key=="anim" || key=="anim.always" || key=="gainanim" || key=="tint.color" || key=="tint.strength" || key=="stack.max";})) {
            saveSkill(); anyPassiveVisuals=true; continue;
        }
        if(!parseState(s,fields)) continue;
        if(s.conditionFormula.expression.usesLiveState() && s.trigger!="whilestate" && !active) {invalidField(id,"Live state formula variables require WhileState or Active");continue;}
        if(s.conditionFormula.expression.usesSignal() && s.trigger!="onsignal") {invalidField(id,"Sender and Event.SignalValue require OnSignal");continue;}
        needMotion|=(s.requiredMask&16)!=0;
        needUnitPower|=(s.requiredMask&2)!=0;
        if(s.trigger=="whilestate") {
            saveSkill(); anyStateSkills=true;
            anyPassiveVisuals|=s.anim || s.tint.has_value();
            ProjectileShield::configured|=s.shield.radius>0;
            continue;
        }
        if(s.count<=0 || s.cooldown<0 || s.chance<0 || s.chance>100 || s.maxTriggers<0) {
            for(auto [key,invalid]:{std::pair{"Condition.Count",s.count<=0},{"Chance",s.chance<0 || s.chance>100},
                 {"Cooldown",s.cooldown<0},{"MaxTriggers",s.maxTriggers<0}})
                if(invalid) invalidField(id,string(key)+"="+read(id,key));
            continue;
        }
        if(!includes({"onkill","ondealdamage","ontakedamage","onbeforedealdamage","onbeforetakedamage","ondeath","onfire","onbeforefire","onmoveorder","onattackorder","ondeploy","onpromote","onpromoteveteran","onpromoteelite","oninterval","onpassivegained","onbuilt","onbuildingupgrade","onpassengerconsumed","onpassengerentered","onenter","onunitentered","onbuildingcaptured","onbuildinginfiltrated","onunitrecycled","onsignal","oncast"},s.trigger)) {
            invalidField(id,"Trigger="+s.trigger);continue;
        }
        if(s.trigger=="onsignal" && (s.signal.empty() || s.signal.size()>127)) {invalidField(id,"Signal");continue;}
        if(s.trigger!="onsignal" && !s.signal.empty()) {invalidField(id,"Signal requires OnSignal");continue;}
        if(s.trigger!="onsignal" && (fields.contains("filter.senderhouse") || fields.contains("filter.senderkind"))) {invalidField(id,"Filter.Sender* requires OnSignal");continue;}
        if(std::any_of(s.senderHouses.begin(),s.senderHouses.end(),[](const auto& x){return !includes({"all","self","allies","enemies","neutral","none"},x);}) ||
           std::any_of(s.senderKinds.begin(),s.senderKinds.end(),[](const auto& x){return !includes({"all","infantry","vehicle","aircraft","building","other","none"},x);})) {invalidField(id,"Filter.Sender*");continue;}
        bool hasAction=fields.contains("action") || fields.contains("actions") || fields.contains("randomactions") || fields.contains("randomactions.weights") || fields.contains("randomactions.count") ||
            std::any_of(fields.begin(),fields.end(),[](const string& key){return key.starts_with("action.");});
        if(s.trigger=="onbeforefire" && (fields.contains("actions") || s.count!=1 || s.chance!=100 || s.cooldown || s.maxTriggers || s.triggerAnim || s.hasTriggerAudio())) {
            invalidField(id,"OnBeforeFire allows one weapon choice and requires default trigger controls");continue;
        }
        ActiveSkills::Spec spec;
        if(active && !readActive(id,fields,spec)) continue;
        // Explicit caster-only art can define a skill for just one unit category.
        const bool explicitArt=fields.contains("active.infantrysequence") || fields.contains("active.vehicleanim") || fields.contains("active.buildinganim");
        if(active && (hasAction || s.triggerAnim || s.hasTriggerAudio() || !explicitArt)) {
            if(!fields.contains("active.infantrysequence")) spec.infantrySequence=Sequence::FireUp;
            if(!fields.contains("active.vehicleanim")) spec.vehicleFire=true;
        }
        spec.casterAnimationOnly=!hasAction && !s.triggerAnim && !s.hasTriggerAudio() &&
            spec.hasCasterAnimation();
        if(spec.casterAnimationOnly && spec.infantrySequence!=Sequence::Nothing && !fields.contains("active.interruptorders"))
            spec.interruptOrders=false;
        if((hasAction || (!s.triggerAnim && !s.hasTriggerAudio() && !spec.casterAnimationOnly)) && !readActions(s,fields)) continue;
        if(s.trigger=="onbeforefire" && (s.actions.empty() || std::any_of(s.actions.begin(),s.actions.end(),[](const auto& action){
            return action.action!="replaceweapon";
        }))) {
            invalidField(id,"OnBeforeFire requires ReplaceWeapon in every action");continue;
        }
        if(beforeHealthLoss(s.trigger) && (s.actions.empty() || std::any_of(s.actions.begin(),s.actions.end(),[](const auto& action) {
            return action.action!="setdamage" && action.action!="blockdamage" && action.action!="runscript";
        }))) {
            invalidField(id,s.trigger+" requires SetDamage, BlockDamage or RunScript");continue;
        }
        if(active) {
            auto unsupported=std::find_if(fields.begin(),fields.end(),[](const auto& k){
                return !activeField(k) && !actionField(k) && !k.starts_with("script.param.") &&
                    !k.starts_with("condition.nearby.") &&
                    !includes({"trigger","cooldown","actions","tint.color","tint.strength","gainanim","triggeranim","triggeranim.target","triggersound","triggersound.audience","triggereva","triggereva.audience",
                        "condition.formula","condition.ownerpower","condition.selfpowered","condition.selfmoving","condition.selfcloak",
                        "condition.selfdeployed","condition.statedurationseconds"},k);
            });
            if(unsupported!=fields.end()) {invalidField(id,*unsupported+" is unavailable for Trigger=Active");continue;}
            auto command=std::find_if(s.actions.begin(),s.actions.end(),[](const auto& a){
                return includes({"jumpto","ejectpassengers","startunitorder","cancelunitorder"},a.action);
            });
            if(command!=s.actions.end()) {
                if(fields.contains("actions")) {invalidField(id,command->action+" requires a direct Action for active targeting");continue;}
                auto ignored=std::find_if(fields.begin(),fields.end(),[](const auto& k){
                    return actionField(k) && !includes({"action","action.order","action.jump.height","action.jump.duration","action.jump.takeoffanim","action.jump.takeoffsound","action.jump.landanim","action.jump.landsound","action.jump.takeoffsound.audience","action.jump.landsound.audience","action.eject.openheight","action.eject.horizontalspeed","action.eject.interval"},k);
                });
                if(ignored!=fields.end()) {invalidField(id,*ignored+" is unavailable for this active command");continue;}
            }
            if(command!=s.actions.end() && !command->order.empty() && !UnitOrders::registered(command->order)) {invalidField(id,"unknown Action.Order="+command->order);continue;}
            if(command!=s.actions.end() && command->action=="startunitorder") {
                if(spec.kind!=ActiveSkills::Kind::Area) {invalidField(id,"StartUnitOrder requires Active.Target=Area");continue;}
                spec.orderCursor=UnitOrders::isAutoEnter(command->order)?MouseCursorType::Enter:MouseCursorType::Attack;
            }
            if(command!=s.actions.end() && command->action=="cancelunitorder" && spec.kind!=ActiveSkills::Kind::None) {invalidField(id,"CancelUnitOrder requires Active.Target=None");continue;}
            if(command!=s.actions.end() && command->action=="jumpto") {
                if(spec.kind!=ActiveSkills::Kind::Point) {invalidField(id,"JumpTo requires Active.Target=Point");continue;}
                if(read(id,"Active.Range").empty()) spec.range=6;
                if(spec.range<=0) {invalidField(id,"JumpTo requires Active.Range in 1..128");continue;}
                spec.jump=command->jump;spec.jump->range=spec.range;
            }
            if(command!=s.actions.end() && command->action=="ejectpassengers") {
                if(spec.kind!=ActiveSkills::Kind::Point) {invalidField(id,"EjectPassengers requires Active.Target=Point");continue;}
                if(read(id,"Active.Range").empty()) spec.range=8;
                if(spec.range<=0) {invalidField(id,"EjectPassengers requires Active.Range in 1..128");continue;}
                spec.eject=command->eject;spec.eject->range=spec.range;
            }
            if(ActiveSkills::specs.size()>=65536) {invalidField(id,"active skill limit reached");continue;}
            spec.hasConditions=s.requiredMask || s.deployPosture!=DeployPosture::None || !s.conditionFormula.expression.empty() || s.nearby.range || s.stateDelayFrames;
            anyStateSkills|=s.nearby.range!=0 || s.stateDelayFrames!=0;
            if(auto order=registration.find(normalized);order!=registration.end()) spec.registration=order->second;
            ActiveSkills::specs.push_back(std::move(spec));
        }
        saveSkill();
        anyPassiveVisuals|=s.anim || s.tint.has_value();
        anyIntervals|=s.trigger=="oninterval";
        anyBoardEvents|=s.trigger=="onpassengerentered";
        if(s.trigger=="onenter") interactionEvents.entrant|=s.entryKinds;
        if(s.trigger=="onunitentered") interactionEvents.host|=s.entryKinds;
        interactionEvents.capture|=s.trigger=="onbuildingcaptured";
        interactionEvents.infiltrate|=s.trigger=="onbuildinginfiltrated";
        interactionEvents.recycle|=s.trigger=="onunitrecycled";
        anyMoveOrders|=s.trigger=="onmoveorder";
        anyAttackOrders|=s.trigger=="onattackorder";
        observePromotions|=s.trigger=="onpromote" || s.trigger=="onpromoteveteran" || s.trigger=="onpromoteelite";
        observeDeployments|=s.trigger=="ondeploy";
    }
    // Resolve forward references after all skills are parsed, including dependencies of rejected grants.
    for(auto it=pickupTypes.begin();it!=pickupTypes.end();) {
        auto& type=it->second;
        const string& id=it->first;
        type.reward.id=id;type.reward.trigger="onpickup";
        auto keys=sectionKeys(id);
        auto life=read(id,"Lifetime","-1");
        auto end=life.data()+life.size();
        auto parsed=std::from_chars(life.data(),end,type.lifetime);
        bool valid=parsed.ec==std::errc{} && parsed.ptr==end && (type.lifetime==-1 || type.lifetime>0);
        if(!valid) invalidField(id,"Lifetime requires -1 or a positive frame count");
        type.image=read(id,"Image");
        auto anim=read(id,"PickupAnim");
        if(!anim.empty()) {
            type.pickupAnim=AnimTypeClass::Find(anim.c_str());
            if(!type.pickupAnim) valid=invalidField(id,"PickupAnim="+anim);
        }
        type.pickupSound=soundSpec(readLiteral(id,"PickupSound"));
        if(keys.contains("pickupsound.audience") && !readAudience(read(id,"PickupSound.Audience"),type.pickupAudience))
            valid=invalidField(id,"PickupSound.Audience requires Self, Allies or All");
        if(!_stricmp(type.pickupSound.c_str(),"wav:")) valid=invalidField(id,"PickupSound requires a WAV path after wav:");
        for(const auto& key:keys) {
            if(key.starts_with("script.param.")) type.reward.scriptParams[key.substr(13)]=readLiteral(id,key.c_str());
            else if(!actionField(key) && !includes({"image","lifetime","pickupanim","pickupsound","pickupsound.audience","actions","randomactions","randomactions.count","randomactions.weights"},key))
                valid=invalidField(id,key);
        }
        if(valid && readActions(type.reward,keys)) {
            type.reward.id="@pickup:"+id;
            for(auto& action:type.reward.actions) if(action.action=="runscript") action.skillId=type.reward.id;
            ++it;
        }
        else it=pickupTypes.erase(it);
    }
    rejectLinkedCycles();
    auto validOccupantGrant=[](const string& root) {
        vector<string> pending{root};
        std::set<string> seen;
        while(!pending.empty()) {
            auto id=std::move(pending.back());pending.pop_back();
            if(!seen.insert(id).second) continue;
            auto it=skills.find(id);
            if(it==skills.end()) return false;
            const auto& skill=it->second;
            // Interior grants must not feed back into another unit's grant source.
            if(!skill.occupantPassives.empty() || !skill.transportPassives.empty() ||
               !skill.spawnPassives.empty() || skill.aura.range) return false;
            pending.insert(pending.end(),skill.linkedPassives.begin(),skill.linkedPassives.end());
        }
        return true;
    };
    auto invalidSkill=[&](const auto& entry) {
        if(!validActionReferences(entry.second)) return true;
        for(const auto& id:entry.second.linkedPassives) if(!skills.contains(id)) {
            invalidField(entry.first,"Modifier.LinkedPassives="+id);return true;
        }
        for(const auto& id:entry.second.aura.passives) {
            auto child=skills.find(id);
            if(child==skills.end() || child->second.aura.range) {
                invalidField(entry.first,"Modifier.Aura.Passives="+id+" (requires a registered non-aura passive)");return true;
            }
        }
        for(const auto& id:entry.second.spawnPassives) if(!skills.contains(id)) {
            invalidField(entry.first,"Modifier.SpawnPassives="+id);return true;
        }
        for(const auto& id:entry.second.transportPassives) {
            auto child=skills.find(id);
            if(child==skills.end() || !child->second.transportPassives.empty()) {
                invalidField(entry.first,"Modifier.TransportPassives="+id+" (requires a registered non-transport-support passive)");return true;
            }
        }
        for(const auto& id:entry.second.occupantPassives) if(!validOccupantGrant(id)) {
            invalidField(entry.first,"Modifier.OccupantPassives="+id+" (requires registered passives without grants to other units)");return true;
        }
        return false;
    };
    size_t removed;
    do {
        removed=std::erase_if(skills,invalidSkill);
        removed+=std::erase_if(pickupTypes,[&](const auto& entry){return !validActionReferences(entry.second.reward);});
    } while(removed);
    std::erase_if(ActiveSkills::specs,[](const auto& spec){return !skills.contains(spec.id);});
    anyLinkedPassives=std::any_of(skills.begin(),skills.end(),[](const auto& entry){return !entry.second.linkedPassives.empty();});
    anyAuras=std::any_of(skills.begin(),skills.end(),[](const auto& entry){return entry.second.aura.range!=0;});
    anySpawnPassives=std::any_of(skills.begin(),skills.end(),[](const auto& entry){return !entry.second.spawnPassives.empty();});
    anyTransportPassives=std::any_of(skills.begin(),skills.end(),[](const auto& entry){return !entry.second.transportPassives.empty();});
    anyOccupantPassives=std::any_of(skills.begin(),skills.end(),[](const auto& entry){return !entry.second.occupantPassives.empty();});
    anyMultiShot=std::any_of(skills.begin(),skills.end(),[](const auto& entry){return entry.second.hasMultiShot();});
    anyGainSkills=std::any_of(skills.begin(),skills.end(),[](const auto& entry){return entry.second.trigger=="onpassivegained" || entry.second.gainAnim;});
    anyBeforeDealDamage=std::any_of(skills.begin(),skills.end(),[](const auto& entry){return entry.second.trigger=="onbeforedealdamage";});
    anyBeforeTakeDamage=std::any_of(skills.begin(),skills.end(),[](const auto& entry){return entry.second.trigger=="onbeforetakedamage";});
    readWeaponScripts();
    FireOrigin::readRules();
    ArtSp::Tracers::readRules();
    ArtSp::TipsLabel::readRules();Logistics::readRules();
    ArtSp::ContinuousBeam::readRules();
    ActSp::RockerPitch::readRules();
    readGrantRules();
    readGrantPresets();
}
void readSkills() {
    GetFullPathNameA("Starfall.ini",MAX_PATH,configPath,nullptr);
    Research::readConfiguration(configPath,loadPassiveDefinitions);
    ActionSequence::load();
    // HEXCore: keep upstream example rewards and the original research entry off.
    Research::enabled=false;
    Research::options.clear();
    grantPresets.clear();
    ActionSequence::mapScripts.clear();
    ResearchLab::setGlobalEnabled(false);
    configLog("loaded version=" STARFALL_VERSION " config=" + string(configPath) + " assets=HEXCore.mix");
    ActSp::Decoys::readRules();
    EquipmentRecipes::rebind();
    TypeRecipes::bindTurretTypes();
    TypeRecipes::bindGlobalRules();
    Training::read();
    ready=true;
}
