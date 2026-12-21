#include "PassiveRules.h"
#include "ProductionRef.h"
#include "RegisteredTypes.h"
#include "BuildingSpawn.h"
#include "GlobalVariables.h"
#include "PlayerVariables.h"
#include "ConfigText.h"
#include <AnimTypeClass.h>
#include <BuildingTypeClass.h>
#include <TerrainTypeClass.h>
#include <CCINIClass.h>
#include <ParticleSystemTypeClass.h>
#include <Powerups.h>
#include <SuperWeaponTypeClass.h>
#include <WarheadTypeClass.h>
#include <WeaponTypeClass.h>
#include <UnitTypeClass.h>
#include <charconv>
#include <cmath>
#include <fstream>
#include <sstream>

namespace PassiveRules {
using ConfigText::configLog;
using ConfigText::includes;
using ConfigText::lower;
using ConfigText::number;
using ConfigText::split;
using ConfigText::trim;

char configPath[MAX_PATH]{};
const std::pair<const string,ScriptFields>* parsingScript=nullptr;
MapRules mapRules;
namespace {
std::map<string,string> rulesSectionNames;
using RuleEntries=vector<std::pair<string,string>>;
std::map<string,RuleEntries> standaloneRules;
std::map<string,string> passiveSpellings;
bool strictCase=false;

void readStandaloneRules() {
    std::ifstream file(configPath,std::ios::binary);
    if(!file) return;
    string contents{std::istreambuf_iterator<char>(file),{}};
    const bool littleEndian=contents.starts_with("\xFF\xFE");
    if(littleEndian || contents.starts_with("\xFE\xFF")) {
        std::wstring wide;
        for(size_t i=2;i+1<contents.size();i+=2) {
            const auto low=static_cast<unsigned char>(contents[i+(littleEndian?0:1)]);
            const auto high=static_cast<unsigned char>(contents[i+(littleEndian?1:0)]);
            wide.push_back(static_cast<wchar_t>(low|(high<<8)));
        }
        const auto size=WideCharToMultiByte(CP_UTF8,0,wide.data(),static_cast<int>(wide.size()),nullptr,0,nullptr,nullptr);
        contents.resize(size);
        if(size) WideCharToMultiByte(CP_UTF8,0,wide.data(),static_cast<int>(wide.size()),contents.data(),size,nullptr,nullptr);
    } else if(contents.starts_with("\xEF\xBB\xBF")) contents.erase(0,3);
    std::istringstream lines(std::move(contents));
    RuleEntries* section=nullptr;
    for(string line;std::getline(lines,line);) {
        line=trim(line.substr(0,line.find(';')));
        if(line.empty() || line.front()=='#' || line.starts_with("//")) continue;
        if(line.front()=='[') {
            section=line.back()==']'?&standaloneRules[trim(line.substr(1,line.size()-2))]:nullptr;
            continue;
        }
        const auto equals=line.find('=');
        if(section && equals!=string::npos) {
            auto key=trim(line.substr(0,equals));
            if(key.empty()) continue;
            auto value=trim(line.substr(equals+1));
            if(value.size()>1 && value.front()==value.back() && (value.front()=='"' || value.front()=='\''))
                value=trim(value.substr(1,value.size()-2));
            section->emplace_back(std::move(key),std::move(value));
        }
    }
}
}

MapRules collectMapRules(CCINIClass* ini,const char* registry) {
    MapRules rules;
    if(!ini) return rules;
    if(ini->ReadBool("Starfall.TestLab","Enabled",false))
        rules.emplace("starfall.testlab",MapRuleSection{"Starfall.TestLab",{{"Enabled","yes"}}});
    constexpr char teams[]="TeamTypes";
    const auto teamCount=ini->GetKeyCount(teams);
    for(int index=0;index<teamCount;++index) {
        const auto key=ini->GetKeyName(teams,index);
        if(!key) continue;
        char id[32]{};
        ini->ReadString(teams,key,"",id,sizeof(id));
        if(!id[0] || !ini->ReadBool(id,"Starfall.DropPod",false)) continue;
        auto& pods=rules["starfall.droppodteams"];
        pods.name="Starfall.DropPodTeams";
        pods.entries.emplace_back(id,"yes");
    }
    const auto registryId=lower(registry);
    std::set<string> registered;
    for(auto section=ini->Sections.First();section && section->IsValid();section=section->Next()) {
        if(!section->Name) continue;
        auto sectionId=lower(section->Name);
        const bool variables=sectionId=="starfall.globalvariables" || sectionId=="starfall.playervariables";
        const bool moduleList=sectionId=="starfall.luascripts" || sectionId=="starfall.logisticsitems";
        const bool typeList=sectionId==registryId || sectionId=="starfall.pickuptypes";
        if(!variables && !moduleList && !typeList) continue;
        auto& list=rules[sectionId];
        list.name=section->Name;
        for(auto node=section->Entries.GenericList::First();node && node->IsValid();node=node->Next()) {
            auto entry=static_cast<INIClass::INIEntry*>(node);
            if(!entry->Key || !*entry->Key || strlen(entry->Key)>2047 || !entry->Value) continue;
            string value=entry->Value;
            value=trim(value.substr(0,value.find(';')));
            if(variables ? value.size()>32767 : (value.empty() || value.size()>127)) continue;
            if(typeList) registered.insert(lower(value));
            list.entries.emplace_back(entry->Key,std::move(value));
        }
        if(list.entries.empty()) rules.erase(sectionId);
    }
    for(auto section=ini->Sections.First();section && section->IsValid();section=section->Next()) {
        if(!section->Name || !*section->Name || strlen(section->Name)>127) continue;
        auto id=lower(section->Name);
        if(id==registryId || rules.contains(id)) continue;
        MapRuleSection copy{section->Name,{}};
        const bool concrete=registered.contains(id);
        for(auto node=section->Entries.GenericList::First();node && node->IsValid();node=node->Next()) {
            auto entry=static_cast<INIClass::INIEntry*>(node);
            if(!entry->Key || !entry->Value) continue;
            const bool status=id=="audiovisual" && (!_strnicmp(entry->Key,"StatusBar.",10) ||
                !_strnicmp(entry->Key,"StatusNumber.",13) || !_strnicmp(entry->Key,"BuffIcons.",10));
            if(concrete || status || !_strnicmp(entry->Key,"Training.",9) || !_stricmp(entry->Key,"RockerPitch") || !_strnicmp(entry->Key,"Logistics.",10) || !_stricmp(entry->Key,"PipScale") ||
               (!_stricmp(entry->Key,"Action") || !_strnicmp(entry->Key,"Action.",7))) {
                if(!*entry->Key || strlen(entry->Key)>2047 || strlen(entry->Value)>32767) continue;
                string value=entry->Value;
                copy.entries.emplace_back(entry->Key,trim(value.substr(0,value.find(';'))));
            }
        }
        if(!copy.entries.empty()) rules.try_emplace(std::move(id),std::move(copy));
    }
    return rules;
}

static const MapRuleSection* mapSection(const string& section) {
    if(mapRules.empty()) return nullptr;
    auto it=mapRules.find(lower(section));
    return it==mapRules.end()?nullptr:&it->second;
}

vector<string> mapPassiveIds(const string& registry) {
    vector<string> ids;
    if(auto section=mapSection(registry)) {
        if(strictCase && section->name!=registry) {
            configLog("["+section->name+"] StrictCase: registry must be written as ["+registry+"]");
            return ids;
        }
        for(const auto& [key,value]:section->entries) ids.push_back(value);
    }
    return ids;
}

void clearRulesSections() {
    rulesSectionNames.clear();
    standaloneRules.clear();
    passiveSpellings.clear();
    strictCase=false;
}

void indexRulesSections() {
    clearRulesSections();
    if(auto ini=CCINIClass::INI_Rules) {
        for(auto node=ini->Sections.First();node && node->IsValid();node=node->Next()) {
            if(!node->Name || !*node->Name) continue;
            auto [entry,inserted]=rulesSectionNames.try_emplace(lower(node->Name),node->Name);
            // Names such as the VIRUS unit and Virus warhead are distinct in the native INI.
            if(!inserted && entry->second!=node->Name) entry->second.clear();
        }
    }
    readStandaloneRules();
    auto mode=read("Starfall","StrictCase","no");
    if(auto section=standaloneRules.find("Starfall");section!=standaloneRules.end()) {
        for(const auto& [key,value]:section->second) if(key=="StrictCase" && !value.empty()) {
            mode=lower(value);
            break;
        }
    }
    strictCase=mode=="yes";
    if(strictCase && (!validateRuleSectionCase("Starfall","StrictCase","Starfall") ||
                      !validateRuleKeyCase("Starfall","StrictCase"))) strictCase=false;
    if(!strictCase) {
        for(auto& [name,entries]:standaloneRules)
            if(_stricmp(name.c_str(),"Starfall.PassiveTypes"))
                std::erase_if(entries,[](const auto& e){return e.first!="+" && _strnicmp(e.first.c_str(),"Action.Set.",11)!=0;});
        std::erase_if(standaloneRules,[](const auto& e){return e.second.empty();});
        if(mode!="no" && mode!="yes") invalidField("Starfall","StrictCase="+mode+" (expected yes or no)");
    }
}

const char* rulesName(const string& section) {
    if(strictCase && standaloneRules.contains(section)) return section.c_str();
    auto it=rulesSectionNames.find(lower(section));
    return it==rulesSectionNames.end() || it->second.empty()?section.c_str():it->second.c_str();
}

static const RuleEntries* standaloneRuleEntries(const string& section) {
    if(!strictCase) return nullptr;
    if(auto exact=standaloneRules.find(section);exact!=standaloneRules.end()) return &exact->second;
    auto ini=CCINIClass::INI_Rules;
    if(auto exact=ini?ini->GetSection(section.c_str()):nullptr;exact && exact->Name && section==exact->Name) return nullptr;
    const RuleEntries* match=nullptr;
    for(const auto& [name,entries]:standaloneRules) if(!_stricmp(name.c_str(),section.c_str())) {
        if(match) return nullptr;
        match=&entries;
    }
    return match;
}

vector<string> standalonePassiveIds(const string& registry) {
    vector<string> ids;
    if(strictCase) {
        if(auto exact=standaloneRules.find(registry);exact!=standaloneRules.end()) {
            for(const auto& [key,value]:exact->second) ids.push_back(value);
        } else {
            for(const auto& [section,entries]:standaloneRules) if(!_stricmp(section.c_str(),registry.c_str())) {
                configLog("["+section+"] StrictCase: registry must be written as ["+registry+"]");
                break;
            }
        }
    } else {
        // Profile APIs look up duplicate keys by name and return the first value.
        std::set<string> seen;
        for(const auto& [name,entries]:standaloneRules) if(!_stricmp(name.c_str(),registry.c_str()))
            for(const auto& [key,value]:entries)
                if(key=="+" || seen.insert(lower(key)).second) ids.push_back(value);
    }
    return ids;
}

// Preserve normal map / local / rules precedence for named entries. Appended
// values have no lookup key and must come directly from the original lines.
vector<string> registryValues(const string& section) {
    vector<string> values;
    auto keys=sectionKeys(section);
    vector<string> appended;
    for(const auto& [name,entries]:standaloneRules) {
        if(strictCase ? name!=section : _stricmp(name.c_str(),section.c_str())!=0) continue;
        for(const auto& [key,value]:entries) if(key=="+") {
            keys.erase("+");
            if(!value.empty()) appended.push_back(value);
        }
    }
    for(const auto& key:keys) values.push_back(readLiteral(section,key.c_str()));
    values.insert(values.end(),appended.begin(),appended.end());
    return values;
}

static string readValue(const string& section,const char* key,const char* fallback,bool literalText) {
    if(!RegisteredTypes::types.empty() && !_strnicmp(section.c_str(),"SFR",3)) {
        auto design=RegisteredTypes::types.find(TechnoTypeClass::Find(section.c_str()));
        if(design!=RegisteredTypes::types.end()) {
            auto it=design->second.effective.find(key);
            if(it!=design->second.effective.end()) return it->second;
            return readValue(design->second.base->ID,key,fallback,literalText);
        }
    }
    if(parsingScript && parsingScript->first==section) {
        auto it=parsingScript->second.find(lower(key));
        return it==parsingScript->second.end()?lower(fallback):it->second;
    }
    if(auto map=mapSection(section);map && (!strictCase || map->name==section)) {
        auto entry=std::find_if(map->entries.begin(),map->entries.end(),[&](const auto& field){
            return !_stricmp(field.first.c_str(),key);
        });
        if(entry!=map->entries.end()) return entry->second;
    }
    char buf[2048]{};
    if(strictCase) {
        if(auto entries=standaloneRuleEntries(section)) {
            auto match=std::find_if(entries->begin(),entries->end(),[&](const auto& entry){return entry.first==key;});
            if(match==entries->end()) match=std::find_if(entries->begin(),entries->end(),[&](const auto& entry){
                return !_stricmp(entry.first.c_str(),key);
            });
            if(match!=entries->end() && !match->second.empty()) return match->second;
        }
    } else GetPrivateProfileStringA(section.c_str(), key, "", buf, sizeof(buf), configPath);
    if (!buf[0] && !CCINIClass::INI_Rules) return fallback;
    if (!buf[0]) {
        auto ini=CCINIClass::INI_Rules;
        const char* name=rulesName(section);
        if(literalText) if(auto value=ConfigText::readIniLiteral(*ini,name,key)) return *value;
        if(!ini->ReadString(name,key,"",buf,sizeof(buf))) {
            // Validation uses normalized keys, but the game's INI can index their original spelling.
            const int count=ini->GetKeyCount(name);
            for(int i=0;i<count;++i) {
                auto original=ini->GetKeyName(name,i);
                if(original && !_stricmp(original,key)) {key=original;break;}
            }
            ini->ReadString(name,key,fallback,buf,sizeof(buf));
        }
    }
    return trim(string(buf).substr(0,string(buf).find(';')));
}
string readRaw(const string& section,const char* key,const char* fallback) {
    return readValue(section,key,fallback,false);
}
string readLiteral(const string& section,const char* key,const char* fallback) {
    return readValue(section,key,fallback,true);
}
std::wstring readDisplayText(const string& section,const char* key,const char* fallback) {
    return ConfigText::displayText(readLiteral(section,key,fallback));
}
string read(const string& section,const char* key,const char* fallback) {
    return lower(readRaw(section,key,fallback));
}

namespace {
using ForceMove::Spec;
using ForceMove::Easing;
using ForceMove::Mode;
bool leptons(const string& text,int& result,bool signedValue=false) {
    double value=0;
    auto [end,error]=std::from_chars(text.data(),text.data()+text.size(),value);
    if(error!=std::errc{} || end!=text.data()+text.size() || !std::isfinite(value) ||
       value<(signedValue?-512:0) || value>512) return false;
    result=static_cast<int>(std::lround(value*256));
    return true;
}
template<class Field>
bool parseForceMove(Spec& spec,Field field) {
    auto mode=field("Action.ForceMove.Mode"),center=field("Action.ForceMove.Center");
    auto offset=field("Action.ForceMove.Offset"),distance=field("Action.ForceMove.Distance");
    auto height=field("Action.ForceMove.Height");
    if(!leptons(field("Action.ForceMove.AirborneHeight","1"),spec.airborneHeight)) return false;
    auto tilt=field("Action.ForceMove.Tilt","yes");
    if(tilt!="yes" && tilt!="no") return false;
    spec.tilt=tilt=="yes";
    auto ignore=field("Action.ForceMove.IgnoreCollision","yes");
    if(ignore!="yes" && ignore!="no") return false;
    spec.ignoreCollision=ignore=="yes";
    auto weight=field("Action.ForceMove.BlowWeight");
    if(!weight.empty()) {
        double limit;
        auto [end,error]=std::from_chars(weight.data(),weight.data()+weight.size(),limit);
        if(error!=std::errc{} || end!=weight.data()+weight.size() || !std::isfinite(limit)) return false;
        spec.blowWeight=limit;
    }
    auto iron=field("Action.ForceMove.AffectsIronCurtain","no");
    if(iron!="yes" && iron!="no") return false;
    spec.affectsIronCurtain=iron=="yes";
    auto easing=field("Action.ForceMove.Easing","linear");
    if(easing=="easeout") spec.easing=Easing::EaseOut;
    else if(easing=="easein") spec.easing=Easing::EaseIn;
    else if(easing=="easeinout") spec.easing=Easing::EaseInOut;
    else if(easing!="linear") return false;
    spec.duration=number(field("Action.ForceMove.Duration"));
    if(spec.duration<1) return false;
    if(!offset.empty()) {
        auto comma=offset.find(',');
        if(!mode.empty() || !center.empty() || !distance.empty() || comma==string::npos ||
           !leptons(trim(offset.substr(0,comma)),spec.dx,true) || !leptons(trim(offset.substr(comma+1)),spec.dy,true)) return false;
    } else {
        if(mode=="push") spec.mode=Mode::Push;
        else if(mode=="pull") spec.mode=Mode::Pull;
        else if(mode=="launch") spec.mode=Mode::Launch;
        else return false;
        if(!center.empty() && center!="self" && center!="impact") return false;
        spec.impact=center=="impact";
        if(!distance.empty() && !leptons(distance,spec.distance)) return false;
        if(spec.mode!=Mode::Launch && !spec.distance) return false;
    }
    if(!leptons(height.empty()?(spec.mode==Mode::Launch?"1":"0"):height,spec.height)) return false;
    return spec.dx || spec.dy || spec.distance || spec.height;
}
} // namespace

bool passengerCombatMultiplier(size_t index) {
    return index==1 || index==3 || index==4 || index==experienceMultiplierIndex;
}
bool validStateMultiplier(size_t index,double value) {
    if(index==visualScaleMultiplierIndex) return value>=0.01 && value<=2.0;
    if(index==projectileScaleMultiplierIndex) return value>=0.5 && value<=2.0;
    return value<=100 && (value>0 || ((index==powerMultiplierIndex || index==experienceMultiplierIndex) && value==0));
}
bool beforeHealthLoss(const string& trigger) {
    return trigger=="onbeforedealdamage" || trigger=="onbeforetakedamage";
}
bool damageEvent(const string& trigger) {
    return beforeHealthLoss(trigger) || trigger=="ondealdamage" || trigger=="ontakedamage";
}
bool invalidField(const string& id,const string& field) {
    auto detail=field;
    if(!field.empty() && field.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.")==string::npos)
        detail+="="+read(id,field.c_str());
    configLog("disabled ["+id+"] - invalid field or combination: "+detail);
    return false;
}
// Parse decimal seconds as an integer ratio. The engine changes the floating-point
// control word, so floating-point rounding near a frame boundary is unsuitable.
bool parseStateDelay(const string& value,unsigned& frames) {
    const auto dot=value.find('.');
    auto whole=value.substr(0,dot);
    auto fraction=dot==string::npos ? string{} : value.substr(dot+1);
    if((whole.empty() && fraction.empty()) || fraction.size()>3 ||
       (dot!=string::npos && fraction.empty())) return false;
    auto seconds=whole.empty()?0:number(whole);
    int millis=fraction.empty()?0:number(fraction);
    if(seconds<0 || millis<0) return false;
    for(size_t n=fraction.size();n<3;++n) millis*=10;
    auto total=15LL*seconds+(15*millis+999)/1000;
    if(total>INT_MAX) return false;
    frames=static_cast<unsigned>(total);
    return true;
}
std::set<string> sectionKeys(const string& section) {
    std::set<string> keys;
    if(parsingScript && parsingScript->first==section) {
        for(const auto& [key,value]:parsingScript->second) keys.insert(key);
        return keys;
    }
    if(auto map=mapSection(section);map && (!strictCase || map->name==section))
        for(const auto& [key,value]:map->entries) keys.insert(lower(key));
    if(CCINIClass* ini=CCINIClass::INI_Rules) {
        const auto* name=rulesName(section);
        const int count=ini->GetKeyCount(name);
        for(int i=0;i<count;++i) keys.insert(lower(ini->GetKeyName(name,i)));
    }
    if(strictCase) {
        if(auto entries=standaloneRuleEntries(section))
            for(const auto& [key,value]:*entries) keys.insert(lower(key));
    } else {
        char names[32768]{};
        GetPrivateProfileStringA(section.c_str(),nullptr,"",names,sizeof(names),configPath);
        for(auto key=names;*key;key+=strlen(key)+1) keys.insert(lower(key));
    }
    return keys;
}

namespace {
template<class Validate>
bool validateAuthoredKeys(const string& section,Validate validate) {
    if(!strictCase || parsingScript) return true;
    bool valid=true;
    auto check=[&](const string& key) {
        auto expected=validate(key);
        if(!expected.empty() && key!=expected) {
            configLog("["+section+"] StrictCase: field '"+key+"' must be written as '"+expected+"'");
            valid=false;
        }
    };
    if(auto local=standaloneRuleEntries(section))
        for(const auto& [key,value]:*local) check(key);
    if(auto map=mapSection(section);map && map->name==section)
        for(const auto& [key,value]:map->entries) check(key);
    if(auto ini=CCINIClass::INI_Rules) {
        const auto* name=rulesName(section);
        const int count=ini->GetKeyCount(name);
        for(int i=0;i<count;++i) if(auto key=ini->GetKeyName(name,i)) check(key);
    }
    return valid;
}
}

bool validateRuleSectionCase(const string& owner,const char* field,const string& section) {
    if(!strictCase || parsingScript) return true;
    auto ini=CCINIClass::INI_Rules;
    auto map=mapSection(section);
    if(map && map->name==section) return true;
    if(standaloneRules.contains(section)) return true;
    if(auto exact=ini?ini->GetSection(section.c_str()):nullptr;exact && exact->Name && section==exact->Name) return true;
    const auto normalized=lower(section);
    string expected=rulesName(section);
    if(expected==section && map) expected=map->name;
    if(expected==section) {
        auto local=std::find_if(standaloneRules.begin(),standaloneRules.end(),[&](const auto& entry){
            return lower(entry.first)==normalized;
        });
        if(local!=standaloneRules.end()) expected=local->first;
    }
    if(expected==section && ini) {
        auto match=rulesSectionNames.find(normalized);
        if(match!=rulesSectionNames.end() && match->second.empty()) {
            for(auto node=ini->Sections.First();node && node->IsValid();node=node->Next()) {
                if(!node->Name || lower(node->Name)!=normalized) continue;
                if(expected==section) expected=node->Name;
                else expected+="] or ["+string(node->Name);
            }
        }
    }
    if(expected==section) return true;
    configLog("["+owner+"] StrictCase: "+field+" references ["+section+"], expected ["+expected+"]");
    return false;
}

bool validateRuleKeyCase(const string& section,const char* key) {
    return validateAuthoredKeys(section,[&](const string& candidate){
        return _stricmp(candidate.c_str(),key)?string{}:string(key);
    });
}

bool validatePassiveRuleCase(const string& section) {
    if(!strictCase || parsingScript) return true;
    // Runtime parsers use normalized keys. Keep the documented spelling here for author diagnostics.
    static const auto names=[] {
        const char* fields[]={
            "Trigger","Action","Actions","RandomActions","RandomActions.Count","RandomActions.Weights","Interval","Chance","Cooldown","MaxTriggers","RemoveOnMaxTriggers","Signal",
            "StatusBar.Value","StatusBar.Max","StatusBar.Frame","StatusBar.Texture","StatusBar.Color","StatusBar.Offset","StatusBar.Priority","StatusBar.Display","StatusBar.Audience",
            "StatusNumber.Value","StatusNumber.Frame","StatusNumber.Color","StatusNumber.FontSize","StatusNumber.Offset","StatusNumber.TextOffset","StatusNumber.Priority","StatusNumber.Display","StatusNumber.Audience",
            "Buff.Icon","Buff.Name","Buff.Description","Buff.ShowStacks","Buff.ShowDuration","Buff.Priority","Buff.Display","Buff.Audience",
            "Anim","Anim.Always","Anim.WhileReady","GainAnim","TriggerAnim","TriggerAnim.Target","TriggerSound","TriggerSound.Audience","TriggerEVA","TriggerEVA.Audience","Tint.Color","Tint.Strength","Stack.Max","Image","Lifetime","PickupAnim","PickupSound","PickupSound.Audience",
            "Filter.TargetHouse","Filter.TargetKind","Filter.TargetTypes","Filter.EntryKind","Filter.SenderHouse","Filter.SenderKind",
            "Condition.Count","Condition.Formula","Condition.OwnerPower","Condition.SelfPowered","Condition.SelfMoving","Condition.SelfCloak",
            "Condition.SelfDeployed","Condition.StateDurationSeconds","Condition.Nearby.Range","Condition.Nearby.Houses","Condition.Nearby.Kinds","Condition.Nearby.Types",
            "Condition.Nearby.CountAtLeast","Condition.Nearby.CountAtMost","Condition.Nearby.ScanInterval",
            "Modifier.SpeedMultiplier","Modifier.FirepowerMultiplier","Modifier.ArmorMultiplier","Modifier.WeaponRangeMultiplier","Modifier.FireRateMultiplier",
            "Modifier.ExperienceMultiplier","Modifier.PowerMultiplier","Modifier.VisualScale","Modifier.ProjectileScale","Modifier.TooltipText","Modifier.TooltipDecimals",
            "Modifier.TimeStasis","Modifier.TimeStasis.Immune","Modifier.EMP","Modifier.Berserk","Modifier.Mirage","Modifier.Immune","Modifier.ImmuneToMindControl","Modifier.Cloakable","Modifier.DisablePrimary","Modifier.DisableSecondary",
            "Modifier.PrimaryWeapon","Modifier.SecondaryWeapon","Modifier.LinkedPassives","Modifier.SpawnPassives","Modifier.TransportPassives","Modifier.TransportPassives.Stack","Modifier.OccupantPassives",
            "Modifier.Aura.Range","Modifier.Aura.Houses","Modifier.Aura.TargetTypes","Modifier.Aura.Passives","Modifier.Aura.IncludeSelf","Modifier.Aura.Stack","Modifier.Aura.TargetResearch","Modifier.Taunt.Target","Modifier.Taunt.Priority",
            "Modifier.ProjectileShield.Radius","Modifier.ProjectileShield.HeightOffset","Modifier.ProjectileShield.DamageMultiplier","Modifier.ProjectileShield.BlockInviso",
            "MultiShot","MultiShot.PreferSameLayer","Modifier.MultiShot","Modifier.MultiShot.PreferSameLayer",
            "Modifier.RandomShot.Damage","Modifier.RandomShot.ProjectileScale","Modifier.RandomShot.Rearm",
            "Active.Name","Active.Description","Active.Icon","Active.Slot","Active.CastMode","Active.InterruptOrders","Active.UseDeploy","Active.Target","Active.Range","Active.Radius","Active.Distance","Active.Shape","Active.Houses",
            "Active.InfantrySequence","Active.VehicleAnim","Active.BuildingAnim","Action.Frames",
            "Active.Indicator.Texture","Active.Indicator.Opacity","Active.Indicator.Arrow.Texture","Active.Indicator.Arrow.Width","Active.Indicator.Arrow.Head","Active.Indicator.Arrow.Tail",
            "Action.Order","Action.Item","Action.Counter","Action.Variable","Action.Amount","Action.MaxHealthPercent","Action.Target","Action.Weapon","Action.SuperWeapon","Action.Anim","Action.Sound","Action.Sound.Audience","Action.EVA","Action.EVA.Audience","Action.Text","Action.Text.Allies","Action.Text.Enemies","Action.ShakeX","Action.ShakeY","Action.ShakeLocal",
            "Action.ShowText","Action.TransformAnim","Action.LandFirst","Action.ParticleSystem","Action.Rarity","Action.ResearchOptions","Action.Research","Action.Warhead","Action.Passive","Action.Duration","Action.StackOnReapply",
            "Action.CrateType","Action.AllowAllies","Action.PickupType","Action.PickupTypes","Action.Range","Action.Owner","Action.UnitType","Action.UnitTypes","Action.Weights","Action.RandomCount","Action.BuildingType","Action.TerrainType","Action.Percent",
            "Action.FireWeapon.TriggerDamagePassives","Action.Eject.Range","Action.Eject.OpenHeight","Action.Eject.HorizontalSpeed","Action.Eject.Interval",
            "Action.Jump.Height","Action.Jump.Duration","Action.Jump.Range","Action.Jump.TakeoffAnim","Action.Jump.TakeoffSound","Action.Jump.LandAnim","Action.Jump.LandSound","Action.Jump.TakeoffSound.Audience","Action.Jump.LandSound.Audience",
            "Action.ForceMove.Mode","Action.ForceMove.Center","Action.ForceMove.Offset","Action.ForceMove.Distance","Action.ForceMove.Height","Action.ForceMove.AirborneHeight","Action.ForceMove.Duration",
            "Action.ForceMove.Tilt","Action.ForceMove.Easing","Action.ForceMove.IgnoreCollision","Action.ForceMove.BlowWeight","Action.ForceMove.AffectsIronCurtain",
            "Action.Node","Action.Slot","Action.Child","Action.Count","Action.JoinDeathTeam","Action.Inside","Action.Anchor","Action.FLH","Action.TransportFire","Action.ShareExperience","Action.FollowMouseAim","Action.ExcludeParentPassives","Action.Destination","Action.SearchRadius","Action.Instant",
            "Action.Script","Action.Function","Action.Levels","Action.Signal","Action.Signal.Target","Action.Signal.Range","Action.Signal.Houses","Action.Signal.IncludeSelf","Action.Signal.Value"
        };
        std::map<string,const char*> index;
        for(auto key:fields) index.emplace(lower(key),key);
        return index;
    }();
    return validateAuthoredKeys(section,[&](const string& key){
        auto normalized=lower(key);
        if(normalized.starts_with("script.param.")) return string("Script.Param.")+key.substr(13);
        auto found=names.find(normalized);
        return found==names.end()?string{}:string(found->second);
    });
}

bool registerPassiveCase(const string& spelling) {
    if(!strictCase) return true;
    if(!validateRuleSectionCase("Starfall.PassiveTypes","registration",spelling)) return false;
    auto [entry,added]=passiveSpellings.try_emplace(lower(spelling),spelling);
    if(added || entry->second==spelling) return true;
    configLog("[Starfall.PassiveTypes] StrictCase: IDs '"+spelling+"' and '"+entry->second+"' conflict");
    return false;
}

const string& passiveSectionName(const string& normalizedId) {
    const auto entry=passiveSpellings.find(normalizedId);
    return entry==passiveSpellings.end()?normalizedId:entry->second;
}

bool validatePassiveReferenceCase(const string& section,const char* key,const string& list) {
    if(!strictCase || parsingScript) return true;
    size_t start=0;
    while(start<list.size()) {
        const auto end=list.find(',',start);
        const auto id=trim(list.substr(start,end-start));
        auto expected=passiveSpellings.find(lower(id));
        if(expected!=passiveSpellings.end() && id!=expected->second) {
            configLog("["+section+"] StrictCase: "+key+" references '"+id+"', expected '"+expected->second+"'");
            return false;
        }
        if(end==string::npos) break;
        start=end+1;
    }
    return true;
}

vector<string> readBoundPassiveIds(const string& section) {
    constexpr const char* key="Starfall.Passives";
    const auto list=readRaw(section,key);
    if(list.empty() || !validateRuleSectionCase(section,key,section) || !validateRuleKeyCase(section,key)) return {};
    return validatePassiveReferenceCase(section,key,list)?split(list):vector<string>{};
}

bool mountOffset(const string& text,CoordStruct& result) {
    int* axes[]={&result.X,&result.Y,&result.Z};
    size_t start=0;
    for(int i=0;i<3;++i) {
        auto comma=text.find(',',start);
        if((i<2)!=(comma!=string::npos)) return false;
        auto component=trim(text.substr(start,comma-start));
        auto parsed=std::from_chars(component.data(),component.data()+component.size(),*axes[i]);
        if(parsed.ec!=std::errc{} || parsed.ptr!=component.data()+component.size() || *axes[i]<-8192 || *axes[i]>8192) return false;
        start=comma+1;
    }
    return true;
}
bool actionField(const string& key) {
    if(key.starts_with("action.set.") && key.size()>11) return true;
    if(key=="action.frames") return true;
    static const std::set<string> fields={"action","action.order","action.item","action.counter","action.variable","action.amount","action.maxhealthpercent","action.target","action.weapon","action.superweapon",
        "action.anim","action.sound","action.sound.audience","action.eva","action.eva.audience","action.text","action.text.allies","action.text.enemies","action.shakex","action.shakey","action.shakelocal","action.showtext","action.transformanim","action.landfirst","action.particlesystem","action.rarity","action.researchoptions","action.research",
        "action.basetype","action.warhead","action.passive","action.duration","action.stackonreapply","action.cratetype","action.allowallies","action.pickuptype","action.pickuptypes","action.range","action.owner","action.unittype","action.unittypes","action.weights","action.randomcount","action.buildingtype","action.terraintype","action.percent",
        "action.fireweapon.triggerdamagepassives","action.eject.range","action.eject.openheight","action.eject.horizontalspeed","action.eject.interval",
        "action.jump.height","action.jump.duration","action.jump.range","action.jump.takeoffanim","action.jump.takeoffsound","action.jump.landanim","action.jump.landsound","action.jump.takeoffsound.audience","action.jump.landsound.audience",
        "action.forcemove.mode","action.forcemove.center","action.forcemove.offset","action.forcemove.distance","action.forcemove.height","action.forcemove.airborneheight","action.forcemove.duration","action.forcemove.tilt","action.forcemove.easing","action.forcemove.ignorecollision","action.forcemove.blowweight","action.forcemove.affectsironcurtain",
        "action.node","action.slot","action.child","action.count","action.joindeathteam","action.inside","action.anchor","action.flh","action.transportfire","action.shareexperience","action.followmouseaim","action.excludeparentpassives","action.destination","action.searchradius","action.instant","action.script","action.function","action.levels","action.signal","action.signal.target","action.signal.range","action.signal.houses","action.signal.includeself","action.signal.value"};
    return fields.contains(key);
}
bool activeField(const string& key) {
    static const std::set<string> keys={"active.name","active.description","active.icon","active.slot","active.castmode","active.interruptorders","active.usedeploy","active.target",
        "active.range","active.radius","active.distance","active.shape","active.houses","active.infantrysequence","active.vehicleanim","active.buildinganim",
        "active.indicator.texture","active.indicator.opacity","active.indicator.arrow.texture",
        "active.indicator.arrow.width","active.indicator.arrow.head","active.indicator.arrow.tail"};
    return keys.contains(key);
}
static bool readTooltipText(Skill& skill) {
    const auto text=readLiteral(skill.id,"Modifier.TooltipText");
    if(text.empty()) return false;
    for(size_t pos=0;pos<text.size();) {
        const auto start=text.find("$(",pos);
        auto& part=skill.tooltipText.emplace_back();
        part.literal=ConfigText::displayText(text.substr(pos,start-pos));
        if(start==string::npos) break;
        const auto end=ConfigText::formulaEnd(text,start);
        if(end==string::npos || !part.number.compile(skill.id,"Modifier.TooltipText",lower(text.substr(start,end-start))) ||
           part.number.expression.usesDamage() || part.number.expression.usesSignal()) return false;
        pos=end;
    }
    return true;
}
bool parseState(Skill& s,const std::set<string>& keys) {
    const bool continuous=s.trigger=="whilestate";
    const bool stateConditions=continuous || s.trigger=="oncast";
    auto condition=[&](const char* key,int mask,int shift,const vector<string>& values) {
        auto value=read(s.id,key);
        if(value.empty()) return true;
        auto it=std::find(values.begin(),values.end(),value);
        if(it==values.end()) return invalidField(s.id,string(key)+"="+value);
        s.requiredMask|=mask;
        s.requiredBits|=static_cast<int>(it-values.begin())<<shift;
        return true;
    };
    if(!condition("Condition.OwnerPower",1,0,{"low","sufficient"}) ||
       !condition("Condition.SelfPowered",2,1,{"no","yes"}) ||
       !condition("Condition.SelfMoving",16,4,{"no","yes"}) ||
       !condition("Condition.SelfCloak",12,2,{"uncloaked","cloaking","cloaked","uncloaking"})) return false;
    bool modifier=false;
    for(const auto& key:keys) {
        if(s.status && (key.starts_with("statusbar.") || key.starts_with("statusnumber.") || key.starts_with("buff."))) continue;
        if(key=="tint.color" || key=="tint.strength" || key=="anim" || key=="anim.always" || key=="anim.whileready" || key=="gainanim" || key=="triggeranim" || key=="triggeranim.target" || key=="triggersound" || key=="triggersound.audience" || key=="triggereva" || key=="triggereva.audience" || key=="stack.max") continue;
        if(key.starts_with("script.param.") && key.size()>13 && !continuous) continue;
        if(s.trigger=="oncast" && activeField(key)) continue;
        if(key=="condition.formula") {
            auto value=read(s.id,key.c_str());
            if(!s.conditionFormula.compile(s.id,key,value)) return invalidField(s.id,key+"="+value);
            if(s.conditionFormula.expression.usesDamage() &&
               !damageEvent(s.trigger)) return invalidField(s.id,key+" uses Event.Damage");
        } else if(key=="condition.mindamage") {
            return invalidField(s.id,"Condition.MinDamage removed; use Condition.Formula=$(Event.Damage >= N) on damage triggers");
        } else if(includes({"condition.selfhealthatleast","condition.selfhealthatmost","condition.selfhealthbelow",
                            "condition.ammoatleast","condition.ammoatmost","condition.passengersatleast","condition.passengersatmost"},key)) {
            return invalidField(s.id,key+" removed; use Condition.Formula");
        } else if(key.starts_with("condition.nearby.")) {
            if(!stateConditions || !includes({"condition.nearby.range","condition.nearby.houses","condition.nearby.kinds","condition.nearby.types","condition.nearby.countatleast","condition.nearby.countatmost","condition.nearby.scaninterval"},key))
                return invalidField(s.id,key);
            s.nearby.range=-1;
        } else if(key=="condition.selfdeployed") {
            const auto value=read(s.id,key.c_str());
            if(!stateConditions || (value!="yes" && value!="no")) return invalidField(s.id,key);
            s.deployPosture=value=="yes"?DeployPosture::Deployed:DeployPosture::Undeployed;
        } else if(key=="condition.statedurationseconds") {
            if(!stateConditions || !parseStateDelay(read(s.id,key.c_str()),s.stateDelayFrames)) return invalidField(s.id,key);
        } else if(key=="modifier.tooltiptext") {
            if(!continuous || !readTooltipText(s)) return invalidField(s.id,"Modifier.TooltipText");
            modifier=true;
        } else if(key=="modifier.tooltipdecimals") {
            s.tooltipDecimals=number(read(s.id,"Modifier.TooltipDecimals"));
            if(!continuous || !keys.contains("modifier.tooltiptext") || s.tooltipDecimals<0 || s.tooltipDecimals>6)
                return invalidField(s.id,"Modifier.TooltipDecimals requires Modifier.TooltipText and 0..6");
        } else if(key.starts_with("modifier.projectileshield.")) {
            // sectionKeys normalizes names for validation. YR's rules lookup needs their INI spelling.
            static constexpr std::array fields={"Modifier.ProjectileShield.Radius","Modifier.ProjectileShield.HeightOffset",
                "Modifier.ProjectileShield.DamageMultiplier","Modifier.ProjectileShield.BlockInviso"};
            auto field=std::find_if(fields.begin(),fields.end(),[&](const char* name){return !_stricmp(name,key.c_str());});
            if(field==fields.end()) return invalidField(s.id,key);
            const string name=*field;
            if(!continuous || !keys.contains("modifier.projectileshield.radius"))
                return invalidField(s.id,name+" requires WhileState and Modifier.ProjectileShield.Radius");
            const auto raw=read(s.id,name.c_str());
            if(key=="modifier.projectileshield.blockinviso") {
                if(raw!="yes" && raw!="no") return invalidField(s.id,name+"="+raw);
                s.shield.blockInviso=raw=="yes";
            } else {
                double value{};
                const auto result=std::from_chars(raw.data(),raw.data()+raw.size(),value);
                if(result.ec!=std::errc{} || result.ptr!=raw.data()+raw.size() || !std::isfinite(value))
                    return invalidField(s.id,name+"="+raw);
                if(key=="modifier.projectileshield.radius") {
                    if(value<=0 || value>ProjectileShield::maxRadiusCells) return invalidField(s.id,name+"="+raw+" (expected 0 < radius <= "+std::to_string(ProjectileShield::maxRadiusCells)+" cells)");
                    s.shield.radius=value;
                } else if(key=="modifier.projectileshield.heightoffset") {
                    if(std::abs(value)>ProjectileShield::maxHeightOffsetCells) {
                        const auto limit=std::to_string(ProjectileShield::maxHeightOffsetCells);
                        return invalidField(s.id,name+"="+raw+" (expected -"+limit+" to "+limit+" cells)");
                    }
                    s.shield.heightOffset=value;
                }
                else if(key=="modifier.projectileshield.damagemultiplier" && value>=0) s.shield.damageMultiplier=value;
                else return invalidField(s.id,name+"="+raw);
            }
            modifier=true;
        } else if(key.starts_with("modifier.aura.")) {
            if(!continuous || !includes({"modifier.aura.range","modifier.aura.houses","modifier.aura.targettypes",
                "modifier.aura.passives","modifier.aura.includeself","modifier.aura.stack","modifier.aura.targetresearch"},key)) return invalidField(s.id,key);
            modifier=true;
            s.aura.range=1; // Read the grouped fields together after checking their names.
        } else if(key=="modifier.linkedpassives") {
            auto list=readRaw(s.id,"Modifier.LinkedPassives");
            if(!validatePassiveReferenceCase(s.id,"Modifier.LinkedPassives",list)) return false;
            s.linkedPassives=split(list);
            if(!continuous || s.linkedPassives.empty()) return invalidField(s.id,key);
            modifier=true;
        } else if(key=="modifier.spawnpassives") {
            auto list=readRaw(s.id,"Modifier.SpawnPassives");
            if(!validatePassiveReferenceCase(s.id,"Modifier.SpawnPassives",list)) return false;
            s.spawnPassives=split(list);
            if(!continuous || s.spawnPassives.empty()) return invalidField(s.id,key);
            modifier=true;
        } else if(key=="modifier.transportpassives") {
            auto list=readRaw(s.id,"Modifier.TransportPassives");
            if(!validatePassiveReferenceCase(s.id,"Modifier.TransportPassives",list)) return false;
            s.transportPassives=split(list);
            if(!continuous || s.transportPassives.empty()) return invalidField(s.id,key);
            modifier=true;
        } else if(key=="modifier.occupantpassives") {
            auto list=readRaw(s.id,"Modifier.OccupantPassives");
            if(!validatePassiveReferenceCase(s.id,"Modifier.OccupantPassives",list)) return false;
            s.occupantPassives=split(list);
            if(!continuous || s.occupantPassives.empty()) return invalidField(s.id,key);
            modifier=true;
        } else if(key=="modifier.transportpassives.stack") {
            auto value=read(s.id,key.c_str());
            if(!continuous || (value!="yes" && value!="no")) return invalidField(s.id,key);
            s.transportStack=value=="yes";
        } else if(auto shot=std::find(shotBonusKeys.begin(),shotBonusKeys.end(),key);shot!=shotBonusKeys.end()) {
            auto value=read(s.id,key.c_str());
            if(!value.empty() && value.back()=='%') value.pop_back();
            int percent=0;
            auto result=std::from_chars(value.data(),value.data()+value.size(),percent);
            if(!continuous || result.ec!=std::errc{} || result.ptr!=value.data()+value.size() || percent<0 || percent>1000)
                return invalidField(s.id,key+" requires WhileState and a percentage between 0 and 1000");
            auto& bonus=s.randomShot;
            int* fields[]={&bonus.damage,&bonus.projectileScale,&bonus.rearm};
            *fields[shot-shotBonusKeys.begin()]=percent;
            modifier=true;
        } else if(key=="modifier.multishot" || key=="multishot") {
            auto value=read(s.id,key.c_str());
            if(!continuous) return invalidField(s.id,key);
            if(keys.contains("modifier.multishot") && keys.contains("multishot"))
                return invalidField(s.id,"specify only one of MultiShot and Modifier.MultiShot");
            if(value=="yes") value="$(this.stack)";
            if(value.starts_with("$(")) {
                auto& formula=s.multiShotFormula;
                if(!formula.compile(s.id,key,value) || formula.expression.usesDamage() || formula.expression.usesSignal())
                    return invalidField(s.id,key+"="+value);
            } else {
                s.extraShotCount=value=="no"?0:number(value);
                if(s.extraShotCount<0) return invalidField(s.id,key+"="+value);
            }
            s.passengerCombat|=s.hasMultiShot();
            modifier=true;
        } else if(key=="multishot.prefersamelayer" || key=="modifier.multishot.prefersamelayer") {
            if(!continuous || (!keys.contains("multishot") && !keys.contains("modifier.multishot")))
                return invalidField(s.id,"MultiShot.PreferSameLayer requires WhileState and MultiShot");
            if(keys.contains("multishot.prefersamelayer") && keys.contains("modifier.multishot.prefersamelayer"))
                return invalidField(s.id,"specify only one MultiShot.PreferSameLayer alias");
            const auto value=read(s.id,key.c_str());
            if(value!="yes" && value!="no") return invalidField(s.id,key+"="+value);
            s.multiShotPreferSameLayer=value=="yes";
        } else if(key=="modifier.taunt.target") {
            if(!continuous || read(s.id,key.c_str())!="source") return invalidField(s.id,key+" requires WhileState and Source");
            s.taunt=true;
            modifier=true;
        } else if(key=="modifier.taunt.priority") {
            s.tauntPriority=number(read(s.id,key.c_str()));
            if(!continuous || !keys.contains("modifier.taunt.target") || s.tauntPriority<0)
                return invalidField(s.id,key+" requires Modifier.Taunt.Target and a nonnegative integer");
        } else if(key=="modifier.timestasis" || key=="modifier.timestasis.immune") {
            auto value=read(s.id,key.c_str());
            if(!continuous || (value!="yes" && value!="no")) return invalidField(s.id,key);
            if(key=="modifier.timestasis") {s.timeStasis=value=="yes";modifier|=s.timeStasis;}
            else s.stasisImmune=value=="yes";
        } else if(key=="modifier.emp") {
            auto value=read(s.id,key.c_str());
            if(!continuous || (value!="yes" && value!="no")) return invalidField(s.id,key);
            s.emp=value=="yes";
            modifier|=s.emp;
        } else if(key=="modifier.berserk") {
            auto value=read(s.id,key.c_str());
            if(!continuous || (value!="yes" && value!="no")) return invalidField(s.id,key);
            s.berserk=value=="yes";
            modifier|=s.berserk;
        } else if(key=="modifier.mirage" || key=="modifier.immune" || key=="modifier.immunetomindcontrol" || key=="modifier.cloakable") {
            auto value=read(s.id,key.c_str());
            if(!continuous || (value!="yes" && value!="no")) return invalidField(s.id,key);
            auto& enabled=key=="modifier.immune"?s.immune:key=="modifier.immunetomindcontrol"?s.mindImmune:key=="modifier.cloakable"?s.cloakable:s.mirage;
            enabled=value=="yes";
            modifier|=enabled;
        } else if(key=="modifier.disableprimary" || key=="modifier.disablesecondary" ||
                  key=="modifier.primaryweapon" || key=="modifier.secondaryweapon") {
            if(!continuous) return invalidField(s.id,key);
            int slot=key.find("primary")!=string::npos?0:1;
            auto value=read(s.id,key.c_str());
            if(key.starts_with("modifier.disable")) {
                if(value!="yes" && value!="no") return invalidField(s.id,key);
                s.slots[slot].disabled=value=="yes";
                modifier|=s.slots[slot].disabled;
            } else {
                s.slots[slot].replacement=WeaponTypeClass::Find(value.c_str());
                if(!s.slots[slot].replacement) return invalidField(s.id,key+"="+value);
                modifier=true;
            }
        } else if(key.starts_with("modifier.")) {
            if(key=="modifier.poweroutputmultiplier" || key=="modifier.powerdrainmultiplier")
                return invalidField(s.id,key+" removed; use Modifier.PowerMultiplier");
            auto it=std::find(stateMultiplierKeys.begin(),stateMultiplierKeys.end(),key);
            if(!continuous || it==stateMultiplierKeys.end()) return invalidField(s.id,key);
            const size_t index=it-stateMultiplierKeys.begin();
            s.passengerCombat|=passengerCombatMultiplier(index);
            const bool scale=index==visualScaleMultiplierIndex || index==projectileScaleMultiplierIndex;
            const auto str=read(s.id,index==visualScaleMultiplierIndex?"Modifier.VisualScale":index==projectileScaleMultiplierIndex?"Modifier.ProjectileScale":key.c_str());
            if(str.starts_with("$(")) {
                auto& field=s.stateFormulas.emplace_back(index,ConfigFormula{}).second;
                if(!field.compile(s.id,key,str,true) || field.expression.usesDamage() || (scale && field.expression.usesSignal())) return invalidField(s.id,key+"="+str);
                s.nearby.readCount|=field.expression.usesNearbyCount();
                modifier=true;
                continue;
            }
            double value=1.0;
            auto parsed=std::from_chars(str.data(),str.data()+str.size(),value);
            if(parsed.ec!=std::errc{} || parsed.ptr!=str.data()+str.size() ||
               !validStateMultiplier(index,value)) return invalidField(s.id,key);
            s.multipliers[index]=scale?std::lround(value*100.0)/100.0:value;
            modifier=true;
        } else if(key=="filter.entrykind") {
            if(s.trigger!="onenter" && s.trigger!="onunitentered")
                return invalidField(s.id,"Filter.EntryKind requires OnEnter or OnUnitEntered");
            const auto value=read(s.id,"Filter.EntryKind");
            s.entryKinds=CommandBarOrders::parseEntryKinds(split(value));
            if(!s.entryKinds) return invalidField(s.id,"Filter.EntryKind="+value);
        } else if(!continuous && key=="filter.targettypes") {
            for(const auto& id:split(read(s.id,"Filter.TargetTypes"))) {
                auto type=TechnoTypeClass::Find(id.c_str());
                if(!type) return invalidField(s.id,"Filter.TargetTypes="+id+" (unknown unit type)");
                s.targetTypes.push_back(type);
            }
            if(s.targetTypes.empty()) return invalidField(s.id,"Filter.TargetTypes requires at least one unit type ID");
        } else if(continuous && key!="trigger" && key!="condition.ownerpower" &&
                  key!="condition.selfmoving" && key!="condition.selfpowered" && key!="condition.selfcloak")
            return invalidField(s.id,key);
        else if(!continuous) {
            static const std::set<string> eventKeys={"trigger","actions","randomactions","randomactions.weights","randomactions.count","interval","maxtriggers","removeonmaxtriggers","chance","cooldown",
                "signal","filter.senderhouse","filter.senderkind","filter.targethouse","filter.targetkind","condition.count","condition.ownerpower",
                "condition.selfmoving","condition.selfpowered","condition.selfcloak"};
            if(!eventKeys.contains(key) && !actionField(key))
                configLog("["+s.id+"] "+key+"="+read(s.id,key.c_str())+" - 事件被动不读取此字段，请核对拼写");
        }
    }
    if(s.aura.range) {
        auto& aura=s.aura;
        auto range=read(s.id,"Modifier.Aura.Range");
        if(range=="-1") aura.range=-1;
        else if((aura.range=number(range))<1 || aura.range>32) return invalidField(s.id,"Modifier.Aura.Range="+range+" (1..32 or -1)");
        auto list=[&](const char* key,const char* fallback,vector<string>& out) {
            auto raw=readRaw(s.id,key,fallback);
            if(std::string_view(key)=="Modifier.Aura.Passives" && !validatePassiveReferenceCase(s.id,key,raw)) return false;
            size_t start=0;
            for(;;) {
                auto end=raw.find(',',start);
                if(trim(raw.substr(start,end-start)).empty()) return invalidField(s.id,string(key)+" (empty list item)");
                if(end==string::npos) break;
                start=end+1;
            }
            out=split(raw);return true;
        };
        if(!list("Modifier.Aura.Passives","",aura.passives) || !list("Modifier.Aura.TargetTypes","*",aura.types) ||
           !list("Modifier.Aura.Houses","Self",aura.houses)) return false;
        for(const auto& h:aura.houses) if(!includes({"all","self","allies","enemies","neutral"},h))
            return invalidField(s.id,"Modifier.Aura.Houses="+h);
        for(const auto& type:aura.types) if(type!="*" && !Research::isTargetCategory(type) && !TechnoTypeClass::Find(type.c_str()))
            return invalidField(s.id,"Modifier.Aura.TargetTypes="+type);
        auto self=read(s.id,"Modifier.Aura.IncludeSelf","no");
        if(self!="yes" && self!="no") return invalidField(s.id,"Modifier.Aura.IncludeSelf="+self);
        aura.includeSelf=self=="yes";
        auto stack=read(s.id,"Modifier.Aura.Stack","no");
        if(stack!="yes" && stack!="no") return invalidField(s.id,"Modifier.Aura.Stack="+stack);
        aura.stack=stack=="yes";
        aura.targetResearch=read(s.id,"Modifier.Aura.TargetResearch");
        if(keys.contains("modifier.aura.targetresearch") &&
           (aura.targetResearch.empty() || aura.targetResearch.size()>127 || aura.targetResearch.find(',')!=string::npos))
            return invalidField(s.id,"Modifier.Aura.TargetResearch requires one research ID");
    }
    auto& query=s.nearby;
    if(query.readCount && !query.range) return invalidField(s.id,"Nearby.Count requires Condition.Nearby.Range");
    if(query.range) {
        query.range=number(read(s.id,"Condition.Nearby.Range"));
        query.interval=number(read(s.id,"Condition.Nearby.ScanInterval","10"));
        auto min=read(s.id,"Condition.Nearby.CountAtLeast"),max=read(s.id,"Condition.Nearby.CountAtMost");
        query.least=min.empty()?(max.empty()?1:0):number(min);
        query.most=max.empty()?INT_MAX:number(max);
        query.houses=split(read(s.id,"Condition.Nearby.Houses","All"));
        query.kinds=split(read(s.id,"Condition.Nearby.Kinds","All"));
        query.types=split(read(s.id,"Condition.Nearby.Types","*"));
        if(query.range<1 || query.range>32 || query.interval<1 || query.least<0 || query.most<query.least)
            return invalidField(s.id,"Condition.Nearby range/count/interval");
        for(auto& h:query.houses) if(!includes({"all","self","allies","enemies","neutral"},h)) return invalidField(s.id,"Condition.Nearby.Houses");
        for(auto& k:query.kinds) if(!includes({"all","infantry","vehicle","aircraft","building"},k)) return invalidField(s.id,"Condition.Nearby.Kinds");
        for(const auto& type:query.types) if(type!="*" && !Research::isTargetCategory(type) && !TechnoTypeClass::Find(type.c_str())) return invalidField(s.id,"Condition.Nearby.Types="+type);
    }
    if(continuous && !modifier && !s.status && !s.triggerAnim && !s.hasTriggerAudio() && !s.anim && !s.tint) return invalidField(s.id,"Modifier.*, Anim, Tint.Color, TriggerAnim or TriggerSound required");
    if(keys.contains("modifier.timestasis.immune") && !s.timeStasis)
        return invalidField(s.id,"Modifier.TimeStasis.Immune requires Modifier.TimeStasis=yes");
    if(keys.contains("modifier.transportpassives.stack") && s.transportPassives.empty()) return invalidField(s.id,"Modifier.TransportPassives.Stack requires Modifier.TransportPassives");
    if(!s.transportPassives.empty() && (query.range || s.conditionFormula.expression.usesDistance() || s.conditionFormula.expression.usesTargetValues()))
        return invalidField(s.id,"transport support cannot use spatial or target conditions");
    return true;
}
bool positionalAction(std::string_view name) {
    return name=="spawnunit" || name=="spawnbuilding" || name=="spawnterrain" || name=="spawncrate" || name=="spawnpickup" || name=="removepickup" || name=="fireweapon" || name=="detonatewarhead" ||
           name=="playanim" || name=="playsound" || name=="playeva" || name=="shakescreen" || name=="spawnparticlesystem" || name=="revealarea" || name=="launchsuperweapon";
}
bool readAudience(const string& value,AudioAudience& audience) {
    if(value=="all") audience=AudioAudience::All;
    else if(value=="self") audience=AudioAudience::Self;
    else if(value=="allies") audience=AudioAudience::Allies;
    else return false;
    return true;
}
string soundSpec(string value) {
    if(!_strnicmp(value.c_str(),"wav:",4)) return value;
    return lower(std::move(value));
}
static ActionTypeRef parseActionType(const string& id) {
    using Source=ActionTypeRef::Source;
    if(id=="self" || id=="$self.typeid") return {Source::Self};
    if(id=="target" || id=="$target.typeid") return {Source::Target};
    if(id=="$registered.typeid") return {Source::Registered};
    return {Source::Fixed,id.empty()?nullptr:TechnoTypeClass::Find(id.c_str())};
}
static bool mountType(const ActionTypeRef& type) {
    return type.dynamic() || (type.fixed && (type.fixed->WhatAmI()==AbstractType::UnitType ||
        type.fixed->WhatAmI()==AbstractType::InfantryType));
}
// Keep authored key spelling and explicit empty values, including in map overrides.
static RegisteredTypes::Fields recipeFields(const string& section,const ScriptFields* fields) {
    RegisteredTypes::Fields values;
    auto add=[&](const string& key,const string& value) {
        if(key.size()>11 && !_strnicmp(key.c_str(),"Action.Set.",11))
            values[key.substr(11)]=trim(value.substr(0,value.find(';')));
    };
    if(fields || (parsingScript && parsingScript->first==section)) {
        for(const auto& [key,value]:fields?*fields:parsingScript->second) add(key,value);
        return values;
    }
    if(auto ini=CCINIClass::INI_Rules) if(auto sec=ini->GetSection(rulesName(section)))
        for(auto n=sec->Entries.GenericList::First();n && n->IsValid();n=n->Next()) {
            auto entry=static_cast<INIClass::INIEntry*>(n);
            if(entry->Key && entry->Value) add(entry->Key,entry->Value);
        }
    for(const auto& [name,entries]:standaloneRules) if(!_stricmp(section.c_str(),name.c_str()))
        for(const auto& [key,value]:entries) add(key,value);
    if(auto map=mapSection(section)) for(const auto& [key,value]:map->entries) add(key,value);
    return values;
}

void copyRecipeFields(const string& section,ScriptFields& fields) {
    for(const auto& [key,value]:recipeFields(section,nullptr)) fields["action.set."+key]=value;
}

bool readAction(Skill& skill,const string& section,const ScriptFields* fields) {
    auto field=[&](const char* key,const char* fallback="") {
        if(!fields) return read(section,key,fallback);
        auto it=fields->find(lower(key));
        return it==fields->end()?lower(fallback):lower(trim(it->second));
    };
    auto soundField=[&](const char* key) {
        if(!fields) return soundSpec(readLiteral(section,key));
        auto it=fields->find(lower(key));
        return it==fields->end()?string{}:soundSpec(trim(it->second));
    };
    PassiveAction a;
    auto invalid=[&](const string& field) {
        return invalidField(skill.id,section==skill.id ? field : "Actions -> ["+section+"] "+field);
    };
    a.action=field("Action");
    const bool legacyLicense=a.action=="grantrecycledunitlicense";
    if(legacyLicense) a.action="grantproductionlicense";
    if(strictCase && !fields && !parsingScript &&
       !validatePassiveReferenceCase(section,"Action.Passive",readRaw(section,"Action.Passive"))) return false;
    a.order=field("Action.Order");
    if(!a.order.empty() && a.action!="startunitorder" && a.action!="cancelunitorder") return invalid("Action.Order requires StartUnitOrder or CancelUnitOrder");
    const bool ejection=a.action=="ejectpassengers" || a.action=="ejectunit";
    if(auto value=field("Action.LandFirst");!value.empty()) {
        if(a.action!="transform" || (value!="yes" && value!="no")) return invalid("Action.LandFirst requires Transform and yes/no");
        a.landFirst=value=="yes";
    }
    if(auto id=field("Action.TransformAnim");!id.empty()) {
        if(skill.trigger=="onsuperweapon") return invalid("Action.TransformAnim requires a queued unit event");
        if(a.action!="transform" || !(a.transformAnim=AnimTypeClass::Find(id.c_str()))) return invalid("Action.TransformAnim="+id);
    }
    const bool onFireWeapon=a.action=="fireweapon" && skill.trigger=="onfire";
    a.triggerDamagePassives=onFireWeapon;
    if(auto value=field("Action.FireWeapon.TriggerDamagePassives");!value.empty()) {
        if(!onFireWeapon || (value!="yes" && value!="no"))
            return invalid("Action.FireWeapon.TriggerDamagePassives requires FireWeapon, OnFire, and yes/no");
        a.triggerDamagePassives=value=="yes";
    }
    if(a.action!="chronoteleport" && a.action!="jumpto" && !ejection && !field("Action.Destination").empty())
        return invalid("Action.Destination requires ChronoTeleport, JumpTo, EjectPassengers or EjectUnit");
    if(auto instant=field("Action.Instant");!instant.empty()) {
        if(a.action!="chronoteleport" || (instant!="yes" && instant!="no")) return invalid("Action.Instant requires ChronoTeleport and yes/no");
        a.teleportInstant=instant=="yes";
    }
    if(a.action=="chronoteleport" || a.action=="spawnbuilding" || a.action=="spawnterrain") {
        a.searchRadius=number(field("Action.SearchRadius",a.action=="spawnterrain"?"0":"3"));
        if(a.searchRadius<0 || a.searchRadius>32) return invalid("Action.SearchRadius (0..32)");
    } else if(!field("Action.SearchRadius").empty()) return invalid("Action.SearchRadius requires ChronoTeleport, SpawnBuilding or SpawnTerrain");
    if(a.action!="promote" && !field("Action.Levels").empty()) return invalid("Action.Levels requires Promote");
    if(a.action!="runscript" && (!field("Action.Script").empty() || !field("Action.Function").empty()))
        return invalid("Action.Script and Action.Function require RunScript");
    bool hasPickupTypes=false,hasPickupRange=false;
    auto registering=registrationKind(a.action);
    auto validKey=[&](const string& key) {
        if((key=="action.basetype" || key.starts_with("action.set.")) && registering==AbstractType::None)
            return invalid(key+" requires a type registration action");
        if(registering!=AbstractType::None && key.starts_with("action.") &&
           key!="action.basetype" && !(key.starts_with("action.set.") && key.size()>11)) return invalid("unsupported "+a.action+" field "+key);
        if(key=="action.frames") return invalid("Action.Frames requires Delay in ordered Actions");
        if(key=="action.showtext") {
            auto value=field("Action.ShowText");
            if((a.action!="givecredits" && a.action!="giveresearchpoints") || (value!="yes" && value!="no"))
                return invalid("Action.ShowText requires GiveCredits or GiveResearchPoints and yes/no");
            a.showText=value=="yes";
        }
        if((a.action=="removeattachedunit" || a.action=="detachunit") && key.starts_with("action.") &&
           !includes({"action.target","action.slot","action.unittype","action.count"},key)) return invalid("unsupported "+a.action+" field "+key);
        if(key=="action.count" && !includes({"spawnunit","removeattachedunit","detachunit"},a.action))
            return invalid("Action.Count requires SpawnUnit, RemoveAttachedUnit or DetachUnit");
        if(key=="action.inside" && a.action!="spawnunit") return invalid("Action.Inside requires SpawnUnit");
        if(key=="action.joindeathteam" && (a.action!="spawnunit" || skill.trigger!="ondeath"))
            return invalid("Action.JoinDeathTeam requires SpawnUnit and OnDeath");
        if(key=="action.slot" && a.action!="attachunit" && a.action!="removeattachedunit" && a.action!="detachunit") return invalid("Action.Slot requires AttachUnit, RemoveAttachedUnit or DetachUnit");
        if(includes({"action.child","action.node","action.anchor","action.flh","action.transportfire","action.shareexperience","action.followmouseaim","action.excludeparentpassives"},key) && a.action!="attachunit") return invalid(key+" requires AttachUnit");
        if(key=="action.pickuptypes") hasPickupTypes=true;
        if(key=="action.range") hasPickupRange=true;
        if(key.starts_with("action.") && !actionField(key)) return invalid("unknown field "+key);
        if(a.action=="grantproductionlicense" && key.starts_with("action.") &&
           !includes({"action.target","action.owner","action.unittype"},key))
            return invalid("unsupported GrantProductionLicense field "+key);
        if(key=="action.superweapon" && a.action!="launchsuperweapon") return invalid("Action.SuperWeapon requires LaunchSuperWeapon");
        if(a.action=="launchsuperweapon" && key.starts_with("action.") && !includes({"action.target","action.owner","action.superweapon"},key))
            return invalid("unsupported LaunchSuperWeapon field "+key);
        if(key=="action.allowallies") {
            auto value=field("Action.AllowAllies");
            if(a.action!="spawnpickup" || (value!="yes" && value!="no"))
                return invalid("Action.AllowAllies requires SpawnPickup and yes/no");
            a.pickupAllowAllies=value=="yes";
        }
        if(key=="action.pickuptype" && a.action!="spawnpickup") return invalid(key+" requires SpawnPickup");
        if(key=="action.pickuptypes" && a.action!="removepickup") return invalid(key+" requires RemovePickup");
        if(key=="action.range" && a.action!="removepickup" && a.action!="revealarea") return invalid(key+" requires RemovePickup or RevealArea");
        if(a.action=="revealarea" && key.starts_with("action.") && key!="action.range" && key!="action.target")
            return invalid("unsupported RevealArea field "+key);
        if(key=="action.rarity" && a.action!="grantrandomresearch" && a.action!="grantfreeresearch") return invalid(key+" requires a research reward");
        if(key=="action.research" && a.action!="grantresearch") return invalid(key+" requires GrantResearch");
        if(key=="action.researchoptions" && a.action!="grantfreeresearch") return invalid(key+" requires GrantFreeResearch");
        if(key=="action.terraintype" && a.action!="spawnterrain") return invalid(key+" requires SpawnTerrain");
        if(a.action=="spawnterrain" && key.starts_with("action.") &&
           !includes({"action.target","action.terraintype","action.searchradius"},key)) return invalid("unsupported SpawnTerrain field "+key);
        if(key=="action.buildingtype" && a.action!="spawnbuilding") return invalid(key+" requires SpawnBuilding");
        if(key=="action.unittype" && a.action=="spawnbuilding") return invalid("SpawnBuilding requires Action.BuildingType");
        if((key=="action.unittypes" || key=="action.weights" || key=="action.randomcount") && a.action!="spawnunit") return invalid(key+" requires SpawnUnit");
        static const std::map<string,string> presentationFields={
            {"action.anim","playanim"},{"action.sound","playsound"},{"action.sound.audience","playsound"},
            {"action.text","showmessage"},{"action.text.allies","showmessage"},{"action.text.enemies","showmessage"},
            {"action.eva","playeva"},{"action.eva.audience","playeva"},{"action.particlesystem","spawnparticlesystem"},
            {"action.shakex","shakescreen"},{"action.shakey","shakescreen"},{"action.shakelocal","shakescreen"}};
        if(auto it=presentationFields.find(key);it!=presentationFields.end() && a.action!=it->second)
            return invalid(key+" requires "+it->second);
        if(key=="action.eject.interval") return a.action=="ejectpassengers" || invalid(key+" requires EjectPassengers");
        if(key.starts_with("action.eject.")) return ejection || invalid(key+" requires EjectPassengers or EjectUnit");
        if(key.starts_with("action.jump.")) return a.action=="jumpto" || invalid(key+" requires JumpTo");
        if(key.starts_with("action.forcemove."))
            return (a.action=="forcemove" && actionField(key)) || invalid(key+" requires a valid ForceMove field");
        if(a.action!="sendsignal" && (key=="action.signal" || key.starts_with("action.signal.")))
            return invalid(key+" requires SendSignal");
        return true;
    };
    if(fields) {
        for(const auto& entry:*fields) if(!validKey(entry.first)) return false;
    } else for(const auto& key:sectionKeys(section)) if(!validKey(key)) return false;
    if(a.action=="grantpassive") {
        auto duration=field("Action.Duration","-1");
        if(duration!="-1" && (a.duration=number(duration))<=0) return invalid("Action.Duration="+duration);
    } else if(a.action=="applyironcurtain") {
        a.duration=number(field("Action.Duration"));
        if(a.duration<=0) return invalid("Action.Duration must be a positive frame count");
    } else if(!field("Action.Duration").empty()) return invalid("Action.Duration");
    auto reapply=field("Action.StackOnReapply");
    if(!reapply.empty()) {
        if(a.action!="grantpassive" || (reapply!="yes" && reapply!="no")) return invalid("Action.StackOnReapply="+reapply);
        a.stackOnReapply=reapply=="yes";
    }
    const bool outgoing=skill.trigger=="onbeforedealdamage";
    a.target=field("Action.Target",outgoing || a.action=="stealpassive" || a.action=="consumetarget"?"Target":"Self");
    a.targetIsEventTarget=a.target=="target";
    if(a.target=="target") {
        if(skill.trigger=="ontakedamage" || skill.trigger=="onbeforetakedamage" || skill.trigger=="ondeath") a.target="attacker";
        else if(skill.trigger=="ondeploy" || skill.trigger=="onpromote" || skill.trigger=="onpromoteveteran" || skill.trigger=="onpromoteelite" || skill.trigger=="onpassivegained" || skill.trigger=="onbuildingupgrade") a.target="self";
        else a.target="victim";
    }
    bool positional=positionalAction(a.action);
    if(a.target!="self" && a.target!="occupants" && a.target!="spawned" && a.target!="attacker" && a.target!="victim" && !(a.target=="sender" && skill.trigger=="onsignal") && !(positional && a.target=="victimlocation"))
        return invalid("Action.Target="+a.target);
    if(includes({"spawnunit","spawnbuilding","spawnpickup","changeowner","grantproductionlicense","launchsuperweapon"},a.action)) {
        const bool pickup=a.action=="spawnpickup";
        a.owner=field("Action.Owner",pickup?"None":"Self");
        bool playerSlot=a.owner.size()==7 && a.owner.starts_with("player") && a.owner[6]>='1' && a.owner[6]<='8';
        if(!playerSlot && !(pickup && a.owner=="none") && !includes({"self","attacker","victim","neutral"},a.owner))
            return invalid("Action.Owner="+a.owner);
    }
    if((a.target=="occupants" || a.target=="spawned") && (a.landFirst || a.transformAnim || a.action=="runscript"))
        return invalid(a.target+" requires a result applied to individual units");
    if(a.action=="setdamage" || a.action=="blockdamage") {
        if(!beforeHealthLoss(skill.trigger)) return invalid(a.action+" requires OnBeforeDealDamage or OnBeforeTakeDamage");
        if(a.target!=(outgoing?"victim":"self")) return invalid(a.action+" requires "+(outgoing?"Target or Victim":"Self"));
    }
    if(a.action=="damage" || a.action=="detonatewarhead") {
        auto id=field("Action.Warhead");
        if(id.empty() && a.action=="damage") id="Super";
        if(!id.empty()) a.warhead=WarheadTypeClass::Find(id.c_str());
        if(!a.warhead) return invalid("Action.Warhead="+id);
    }
    bool changeCounter=a.action=="changeresearchcounter";
    const bool globalWrite=a.action=="changeglobalvariable" || a.action=="setglobalvariable";
    const bool playerWrite=a.action=="changeplayervariable" || a.action=="setplayervariable";
    const bool variableWrite=globalWrite || playerWrite;
    a.overrideWeaponDamage=a.action=="fireweapon" && !field("Action.Amount").empty();
    const bool signedFormulaAmount=a.overrideWeaponDamage || variableWrite || changeCounter || a.action=="changeexperience";
    if(variableWrite) {
        a.variable=field("Action.Variable");
        if(!(playerWrite?PlayerVariables::variables.contains(a.variable):GlobalVariables::values.contains(a.variable))) return invalid("Action.Variable="+a.variable);
        if(!field("Action.Target").empty() && field("Action.Target")!="self") return invalid("omit Action.Target when writing a variable");
        if(field("Action.Amount").empty()) return invalid("Action.Amount required");
    } else if(!field("Action.Variable").empty()) return invalid("Action.Variable requires a global or player variable action");
    if(changeCounter) {
        a.counter=field("Action.Counter");
        if(!Research::counterProjects.contains(a.counter)) return invalid("Action.Counter="+a.counter);
        if(a.target!="self") return invalid("ChangeResearchCounter requires Action.Target=Self");
    } else if(!field("Action.Counter").empty()) return invalid("Action.Counter requires ChangeResearchCounter");
    bool cargoAction=a.action=="generatecargo" || a.action=="consumecargo";
    if(cargoAction) {
        a.cargoItem=field("Action.Item");
        if(!Logistics::knownItem(a.cargoItem)) return invalid("Action.Item="+a.cargoItem+" (unregistered cargo)");
    } else if(!field("Action.Item").empty()) return invalid("Action.Item requires GenerateCargo or ConsumeCargo");
    bool setDamage=a.action=="setdamage";
    bool numeric=a.action=="heal" || a.action=="damage" || a.action=="givecredits" || a.action=="giveresearchpoints" || setDamage || cargoAction;
    auto amount=field("Action.Amount",(cargoAction || a.action=="stealpassive")?"1":"0");
    bool formulaAmount=amount.starts_with("$(");
    if(formulaAmount && ((!numeric && !signedFormulaAmount) || !a.amountFormula.compile(section,"Action.Amount",amount)))
        return invalid("Action.Amount="+amount);
    if(formulaAmount) amount="0";
    auto healthPercent=field("Action.MaxHealthPercent");
    if(!healthPercent.empty()) {
        const bool decrease=healthPercent.front()=='-';
        const int percent=number(decrease?healthPercent.substr(1):healthPercent,true);
        if(a.action!="changemaxhealth" || percent<=0 || percent>(decrease?100:10000) || amount!="0")
            return invalid("Action.MaxHealthPercent="+healthPercent);
        a.maxHealthPercent=decrease?-percent:percent;
    }
    if((signedFormulaAmount && !formulaAmount) || a.action=="changeammo" || a.action=="changemaxhealth" || a.action=="changepassivestack") {
        if(a.maxHealthPercent) amount="1"; // Reuse fixed-amount validation; percent takes precedence when applied.
        auto first=amount.data(),last=first+amount.size();
        if(first!=last && *first=='+') {
            ++first;
            if(first!=last && *first=='-') return invalid("Action.Amount="+amount);
        }
        auto r=std::from_chars(first,last,a.amount);
        if(r.ec!=std::errc{} || r.ptr!=last || (!variableWrite && !a.overrideWeaponDamage && a.amount==0) || (amount.front()=='+' && a.amount<0))
            return invalid("Action.Amount="+amount);
    } else {
        a.amount=number(amount);
        if(a.amount<0) return invalid("Action.Amount="+amount);
    }
    if(numeric) {
        if(setDamage) {
            auto raw=field("Action.Amount");
            if(raw.empty())
                return invalid("SetDamage requires Action.Amount");
            if(!formulaAmount) {
                auto first=raw.data(),last=first+raw.size();
                if(first!=last && *first=='+') ++first;
                int value=0;auto parsed=std::from_chars(first,last,value);
                if(first==last || parsed.ec!=std::errc{} || parsed.ptr!=last || value<0) return invalid("Action.Amount="+raw);
                a.amount=value;
            }
        } else if(!formulaAmount && a.amount<=0)
            return invalid("Action.Amount requires a positive integer or formula");
    } else if(a.action=="spawnterrain") {
        auto id=field("Action.TerrainType");
        a.terrainType=id.empty()?nullptr:TerrainTypeClass::Find(id.c_str());
        if(!a.terrainType) return invalid("Action.TerrainType="+id);
    } else if(a.action=="spawnunit" || a.action=="spawnbuilding" || a.action=="changeowner" || a.action=="transform") {
        if(a.action=="spawnunit") {
            auto inside=field("Action.Inside","no");
            if(inside!="yes" && inside!="no") return invalid("Action.Inside requires yes/no");
            a.spawnInside=inside=="yes";
            if(a.spawnInside && a.target=="victimlocation") return invalid("Action.Inside requires a unit target");
            if(auto join=field("Action.JoinDeathTeam");!join.empty()) {
                if(join!="yes" && join!="no") return invalid("Action.JoinDeathTeam requires yes/no");
                a.joinDeathTeam=join=="yes";
            }
            if(auto count=field("Action.Count");!count.empty()) {
                if(!field("Action.UnitTypes").empty()) return invalid("Action.Count applies to one Action.UnitType");
                a.spawnCount=number(count);
                if(a.spawnCount<1 || a.spawnCount>256) return invalid("Action.Count (1..256)");
            }
        }
        if(a.action=="spawnbuilding") {
            auto id=field("Action.BuildingType");
            a.unitType=parseActionType(id);
            if(!a.unitType.dynamic() &&
                (!a.unitType.fixed || a.unitType.fixed->WhatAmI()!=AbstractType::BuildingType ||
                !BuildingSpawn::supported(static_cast<BuildingTypeClass*>(a.unitType.fixed)))) return invalid("Action.BuildingType="+id+" (requires a standalone building, not an upgrade, wall or pavement)");
        } else if(a.action=="spawnunit" && !field("Action.UnitTypes").empty()) {
            if(!field("Action.UnitType").empty()) return invalid("Action.UnitType and Action.UnitTypes are mutually exclusive");
            auto names=split(field("Action.UnitTypes"));
            if(names.empty()) return invalid("Action.UnitTypes");
            for(const auto& name:names) {
                auto type=parseActionType(name);
                if(!type.dynamic() && (!type.fixed || type.fixed->WhatAmI()==AbstractType::BuildingType)) return invalid("Action.UnitTypes="+name);
                a.randomUnitTypes.push_back(type);
            }
            auto weights=field("Action.Weights");
            auto values=weights.empty()?vector<string>(names.size(),"1"):split(weights);
            if(values.size()!=names.size() || (!weights.empty() && std::count(weights.begin(),weights.end(),',')+1!=values.size())) return invalid("Action.Weights count");
            for(const auto& value:values) {
                int weight=0;auto parsed=std::from_chars(value.data(),value.data()+value.size(),weight);
                if(parsed.ec!=std::errc{} || parsed.ptr!=value.data()+value.size() || weight<0 || weight>INT_MAX-a.randomWeightTotal) return invalid("Action.Weights="+weights);
                a.randomWeightTotal+=weight;a.randomWeights.push_back(weight);
            }
            if(!a.randomWeightTotal) return invalid("Action.Weights all zero");
            auto count=field("Action.RandomCount","1");auto parsed=std::from_chars(count.data(),count.data()+count.size(),a.randomCount);
            if(parsed.ec!=std::errc{} || parsed.ptr!=count.data()+count.size() || a.randomCount<1 || a.randomCount>256) return invalid("Action.RandomCount (1..256)");
        } else if(a.action!="changeowner") {
            if(!field("Action.Weights").empty() || !field("Action.RandomCount").empty()) return invalid("Action.Weights and Action.RandomCount require Action.UnitTypes");
            auto id=field("Action.UnitType");
            a.unitType=parseActionType(id);
            auto type=a.unitType.fixed;
            if(!a.unitType.dynamic() && (!type || (type->WhatAmI()==AbstractType::BuildingType &&
                (a.action!="transform" || !BuildingSpawn::supported(static_cast<BuildingTypeClass*>(type)))))) return invalid("Action.UnitType="+id);
        }
    } else if(auto stat=std::find(percentActions.begin(),percentActions.end(),a.action);stat!=percentActions.end()) {
        a.percentIndex=static_cast<size_t>(stat-percentActions.begin());
        auto text=field("Action.Percent");
        if(text.starts_with("$(")) {
            if(!a.formula.compile(section,"Action.Percent",text)) return invalid("Action.Percent="+text);
        } else {
            if(!text.empty() && text.back()=='%') text.pop_back();
            auto first=text.data(),last=first+text.size();
            bool plus=first!=last && *first=='+';
            if(plus) ++first;
            auto parsed=std::from_chars(first,last,a.percentDelta);
            if(parsed.ec!=std::errc{} || parsed.ptr!=last || a.percentDelta==0 || (plus && a.percentDelta<0))
                return invalid("Action.Percent");
        }
    } else if(a.action=="forcemove") {
        if(!parseForceMove(a.forceMove,field)) return invalid("Action.ForceMove mode/offset, center, distance, height, AirborneHeight (0..512 cells), duration, BlowWeight (finite number), Tilt/IgnoreCollision/AffectsIronCurtain (yes/no) or Easing (Linear/EaseIn/EaseOut/EaseInOut)");
    } else if(a.action=="jumpto" || ejection || a.action=="chronoteleport") {
        if(ejection) {
            a.eject.range=number(field("Action.Eject.Range","8"));
            a.eject.openHeight=number(field("Action.Eject.OpenHeight","3"));
            auto speed=field("Action.Eject.HorizontalSpeed");
            if(!speed.empty()) {
                const auto end=speed.data()+speed.size();
                auto parsed=std::from_chars(speed.data(),end,a.eject.horizontalSpeed);
                if(parsed.ec!=std::errc{} || parsed.ptr!=end || !ForceMove::EjectSpec::validSpeed(a.eject.horizontalSpeed))
                    return invalid("Action.Eject.HorizontalSpeed (at least 1/256 cell per game second)");
            }
            a.eject.interval=number(field("Action.Eject.Interval","9"));
            if(!a.eject.valid()) return invalid("Action.Eject.Range/OpenHeight (1..128 cells) or Interval (1..3600 frames)");
        }
        if(a.action=="jumpto") {
            auto readEffect=[&](ForceMove::JumpEffect& effect,const char* animKey,const char* soundKey) {
                effect.anim=field(animKey);
                effect.sound=soundField(soundKey);
                auto audienceKey=string(soundKey)+".Audience";
                auto value=field(audienceKey.c_str());
                if(!value.empty() && (!readAudience(value,effect.audience) || effect.sound.empty()))
                    return invalid(audienceKey);
                if(!effect.anim.empty() && !AnimTypeClass::Find(effect.anim.c_str())) return invalid(string(animKey)+"="+effect.anim);
                return effect.sound.size()<=2047 || invalid(soundKey);
            };
            if(!readEffect(a.jump.takeoff,"Action.Jump.TakeoffAnim","Action.Jump.TakeoffSound") ||
               !readEffect(a.jump.land,"Action.Jump.LandAnim","Action.Jump.LandSound")) return false;
            a.jump.range=number(field("Action.Jump.Range","6"));
            a.jump.height=number(field("Action.Jump.Height","3"));
            a.jump.duration=number(field("Action.Jump.Duration","15"));
            if(a.jump.range<1 || a.jump.range>128 || a.jump.height<1 || a.jump.height>128 ||
               a.jump.duration<1 || a.jump.duration>3600) return invalid("Action.Jump.Range/Height (1..128 cells) or Duration (1..3600 frames)");
        }
        auto dest=field("Action.Destination");
        if(dest=="target") a.destination=PassiveAction::Destination::EventTarget;
        else if(dest=="movedestination") a.destination=PassiveAction::Destination::MoveDestination;
        else if(a.action=="chronoteleport" || !dest.empty()) {
            auto comma=dest.find(',');
            if(comma==string::npos) return invalid("Action.Destination="+dest+" (expected X,Y, Target or MoveDestination)");
            int x=number(trim(dest.substr(0,comma))),y=number(trim(dest.substr(comma+1)));
            if(x<0 || x>=512 || y<0 || y>=512) return invalid("Action.Destination="+dest+" (expected X,Y in 0..511)");
            a.teleportCell={static_cast<short>(x),static_cast<short>(y)};
        }
    } else if(a.action=="launchsuperweapon") {
        auto id=field("Action.SuperWeapon");
        a.superWeapon=id.empty()?nullptr:SuperWeaponTypeClass::Find(id.c_str());
        if(!a.superWeapon) return invalid("Action.SuperWeapon="+id);
    } else if(a.action=="revealarea") {
        a.revealRange=number(field("Action.Range","3"));
        if(a.revealRange<1 || a.revealRange>10) return invalid("Action.Range (RevealArea expects 1..10 cells)");
    } else if(a.action=="removepickup") {
        auto range=hasPickupRange?field("Action.Range"):"0";
        a.pickupRange=number(range);
        if(a.pickupRange==-1 && (a.target=="occupants" || a.target=="spawned")) return invalid("Global RemovePickup has no unit group target");
        if(a.pickupRange<0 && range!="-1") return invalid("Action.Range="+range+" (expected -1 or a nonnegative integer)");
        auto types=hasPickupTypes?field("Action.PickupTypes"):"*";
        if(types!="*") {
            a.removePickupTypes=split(types);
            if(a.removePickupTypes.empty() || types.size()>=2047) return invalid("Action.PickupTypes="+types);
            for(const auto& id:a.removePickupTypes)
                if(id=="*" || !hasPickupType(id)) return invalid("Action.PickupTypes="+id);
        }
    } else if(a.action=="spawnpickup") {
        a.pickupType=field("Action.PickupType");
        if(!hasPickupType(a.pickupType)) return invalid("Action.PickupType="+a.pickupType);
    } else if(a.action=="spawncrate") {
        auto name=field("Action.CrateType","Random");
        if(name!="random") {
            const auto& names=Powerups::Effects;
            auto found=std::find_if(std::begin(names),std::end(names),[&](const char* type){return !_stricmp(type,name.c_str());});
            if(found==std::end(names)) return invalid("Action.CrateType="+name);
            a.crateType=static_cast<Powerup>(found-std::begin(names));
        }
    } else if(a.action=="sendsignal") {
        a.signal=field("Action.Signal");
        a.signalTarget=field("Action.Signal.Target");
        a.signalHouses=split(field("Action.Signal.Houses","Self"));
        auto range=field("Action.Signal.Range","0");
        auto parsed=std::from_chars(range.data(),range.data()+range.size(),a.signalRange);
        auto include=field("Action.Signal.IncludeSelf","no");
        auto value=field("Action.Signal.Value","0");
        if(a.signal.empty() || a.signal.size()>127 || parsed.ec!=std::errc{} || parsed.ptr!=range.data()+range.size() || a.signalRange< -1 || a.signalRange>128 ||
           (include!="yes" && include!="no") || a.signalHouses.empty() ||
           (!a.signalTarget.empty() && !includes({"self","target","attacker","victim","sender"},a.signalTarget)) ||
           (a.signalTarget=="sender" && skill.trigger!="onsignal")) return invalid("Action.Signal configuration");
        for(const auto& house:a.signalHouses) if(!includes({"self","allies","enemies","neutral","all"},house)) return invalid("Action.Signal.Houses");
        a.signalIncludeSelf=include=="yes";
        if(value.starts_with("$(")) {
            if(!a.signalFormula.compile(section,"Action.Signal.Value",value)) return invalid("Action.Signal.Value="+value);
        } else {
            auto parsedValue=std::from_chars(value.data(),value.data()+value.size(),a.signalValue);
            if(parsedValue.ec!=std::errc{} || parsedValue.ptr!=value.data()+value.size() || !std::isfinite(a.signalValue)) return invalid("Action.Signal.Value="+value);
        }
        if(a.signalFormula.expression.usesDamage() && !damageEvent(skill.trigger)) return invalid("Event.Damage requires a damage trigger");
    } else if(a.action=="startunitorder" || a.action=="cancelunitorder") {
        if(a.action=="startunitorder" && (a.order.empty() || skill.trigger!="oncast"))
            return invalid("StartUnitOrder requires Trigger=Active and Action.Order");
    } else if(a.action=="runscript") {
        a.script=field("Action.Script");
        if(!a.script.ends_with(".lua")) a.script+=".lua";
        const auto* functions=scriptFunctions(a.script);
        if(!functions) return invalid("Action.Script="+a.script);
        auto name=field("Action.Function");
        for(const auto& fn:*functions) if(lower(fn)==name) {
            if(!a.function.empty()) return invalid("ambiguous Action.Function="+name);
            a.function=fn;
        }
        if(a.function.empty()) return invalid("Action.Function="+name);
        a.skillId=lower(skill.id);
    } else if(registering!=AbstractType::None) {
        auto base=field("Action.BaseType");
        a.unitType=parseActionType(base);
        if(ProductionRef::current(base)) {
            auto root=TechnoTypeClass::Find(ProductionRef::root(base).c_str());
            if(!root || root->WhatAmI()!=registering) return invalid("Action.BaseType="+base);
            a.unitType={ActionTypeRef::Source::Production,root};
        }
        if(!a.unitType.dynamic() && (!a.unitType.fixed || a.unitType.fixed->WhatAmI()!=registering)) return invalid("Action.BaseType="+base);
        auto values=recipeFields(section,fields);
        if(values.empty()) return invalid(a.action+" requires Action.Set.<key>");
        for(const auto& entry:values) a.typeOverrides.push_back(entry);
    } else if(a.action=="grantproductionlicense") {
        auto id=field("Action.UnitType");
        if(legacyLicense) {
            if(skill.trigger!="onunitrecycled" || a.target!="self" || !id.empty() || a.owner!="self")
                return invalid("GrantRecycledUnitLicense requires OnUnitRecycled and Self");
            id="target";
        }
        if(a.target!="self" && !a.targetIsEventTarget)
            return invalid("GrantProductionLicense accepts Self or Target");
        if(a.owner=="neutral") return invalid("GrantProductionLicense requires a player owner");
        a.unitType=parseActionType(id);
        if(!a.unitType.dynamic() && !a.unitType.fixed)
            return invalid("GrantProductionLicense requires a type ID, Self, Target or $Registered.TypeID");
    } else if(a.action=="grantresearch") {
        if(!field("Action.Amount").empty()) return invalid("GrantResearch takes no amount");
        a.researchOptions=split(field("Action.Research"));
        if(a.researchOptions.size()!=1) return invalid("GrantResearch requires a single Action.Research ID");
    } else if(a.action=="grantrandomresearch" || a.action=="grantfreeresearch") {
        if(!field("Action.Amount").empty())
            return invalid(a.action+" grants one reward and does not use an amount");
        if(a.action=="grantfreeresearch") {
            const auto raw=field("Action.ResearchOptions");
            a.researchOptions=split(raw);
            if(!raw.empty() && a.researchOptions.empty()) return invalid("Action.ResearchOptions requires project IDs");
        }
        const auto rarity=field("Action.Rarity","All");
        if(rarity!="all") {
            const vector<string> names={"common","rare","epic","insane"};
            const auto found=std::find(names.begin(),names.end(),rarity);
            if(found==names.end()) return invalid("Action.Rarity="+rarity+" (All, Common, Rare, Epic, Insane)");
            a.researchRarity=static_cast<Research::Rarity>(found-names.begin());
        }
    } else if(a.action=="promote") {
        a.amount=number(field("Action.Levels","1"));
        if(a.amount<1 || a.amount>2) return invalid("Action.Levels (1 or 2)");
    } else if(a.action=="selfdestruct") {
        if(a.target!="self") return invalid("Action.Target="+a.target);
    } else if(a.action=="attachunit") {
        auto type=field("Action.UnitType");
        a.mountChild=field("Action.Child");
        if(!a.mountChild.empty()) {
            if(!type.empty() || !includes({"self","target","attacker","victim","sender"},a.mountChild) ||
               (a.mountChild=="sender" && skill.trigger!="onsignal")) return invalid("Action.Child requires one unit reference and excludes Action.UnitType");
        } else {
            a.unitType=parseActionType(type);
            if(!mountType(a.unitType))
                return invalid("AttachUnit requires an infantry/vehicle type ID, Self, Target or $Registered.TypeID");
        }
        a.mountNode=field("Action.Node");a.mountSlot=field("Action.Slot");a.mountAnchor=field("Action.Anchor");
        if((!a.mountNode.empty() && !a.mountSlot.empty()) ||
           (!a.mountAnchor.empty() && ((!a.mountNode.empty() || a.mountSlot=="auto") || !includes({"body","turret"},a.mountAnchor))))
            return invalid("conflicting AttachUnit placement fields");
        if(!mountOffset(field("Action.FLH","0,0,0"),a.mountOffset)) return invalid("Action.FLH");
        auto fire=field("Action.TransportFire","followtransport");
        if(fire!="followtransport" && fire!="disabled") return invalid("Action.TransportFire");
        a.transportFire=fire=="followtransport";
        const auto share=field("Action.ShareExperience","no");
        if(share!="yes" && share!="no") return invalid("Action.ShareExperience requires yes/no");
        a.shareExperience=share=="yes";
        const auto follow=field("Action.FollowMouseAim","no");
        if(follow!="yes" && follow!="no") return invalid("Action.FollowMouseAim requires yes/no");
        a.followMouseAim=follow=="yes";
        a.excludeParentPassives=split(field("Action.ExcludeParentPassives"));
    } else if(a.action=="removeattachedunit" || a.action=="detachunit") {
        a.mountSlot=field("Action.Slot");
        if(a.mountSlot=="auto") return invalid("Action.Slot requires an installed slot name");
        auto type=field("Action.UnitType");
        if(!type.empty()) {
            a.unitType=parseActionType(type);
            if(!mountType(a.unitType))
                return invalid(a.action+" requires an infantry or vehicle Action.UnitType");
        }
        auto count=field("Action.Count","1");
        if(count=="all") a.removeMountCount=INT_MAX;
        else {
            auto end=count.data()+count.size();
            auto parsed=std::from_chars(count.data(),end,a.removeMountCount);
            if(parsed.ec!=std::errc{} || parsed.ptr!=end || a.removeMountCount<1)
                return invalid("Action.Count requires a positive integer or All");
        }
    } else if(a.action=="consumetarget") {
        if(!field("Action.Amount").empty()) return invalid("ConsumeTarget takes one live target and no Action.Amount");
    } else if(a.action=="consumepassenger") {
        if(!field("Action.Amount").empty()) return invalid("ConsumePassenger removes one passenger and does not use Action.Amount");
    } else if(a.action=="blockdamage") {
        if(!field("Action.Amount").empty())
            return invalid("BlockDamage does not use Action.Amount");
    } else if(a.action=="removepassive" || a.action=="stealpassive") {
        auto list=field("Action.Passive");
        a.passiveList=split(list);
        if(a.passiveList.empty() || list.size()>=2047) return invalid("Action.Passive="+list);
        if(a.action=="stealpassive" && a.amount<=0) return invalid("Action.Amount must be a positive stack count");
    } else if(a.action=="grantpassive" || a.action=="changepassivestack" || a.action=="resetstatetimer") {
        a.passive=field("Action.Passive");
        if(a.passive.empty()) return invalid("Action.Passive");
    } else if(a.action=="playanim") {
        auto id=field("Action.Anim");
        if(id.empty() || !(a.playAnim=AnimTypeClass::Find(id.c_str()))) return invalid("Action.Anim="+id);
    } else if(a.action=="playsound") {
        a.sound=soundField("Action.Sound");
        if(a.sound.empty() || !_stricmp(a.sound.c_str(),"wav:")) return invalid("Action.Sound");
        if(auto value=field("Action.Sound.Audience");!value.empty() && !readAudience(value,a.audience)) return invalid("Action.Sound.Audience");
    } else if(a.action=="showmessage") {
        if(a.target!="self") return invalid("ShowMessage requires Self");
        auto lines=std::make_shared<PlayerMessage>();
        bool authored=false;
        auto line=[&](const char* key,std::wstring& dest) {
            string raw;
            if(!fields) raw=readLiteral(section,key);
            else if(auto it=fields->find(lower(key));it!=fields->end()) raw=trim(it->second);
            if(raw.empty()) return true;
            authored=true;
            return PlayerMessage::decode(raw,dest) || invalid(key);
        };
        if(!line("Action.Text",lines->self) || !line("Action.Text.Allies",lines->allies) ||
           !line("Action.Text.Enemies",lines->enemies)) return false;
        if(!authored) return invalid("ShowMessage requires text");
        a.message=std::move(lines);
    } else if(a.action=="playeva") {
        a.eva=field("Action.EVA");
        if(a.eva.empty()) return invalid("Action.EVA");
        if(auto value=field("Action.EVA.Audience");!value.empty() && !readAudience(value,a.audience)) return invalid("Action.EVA.Audience");
    } else if(a.action=="spawnparticlesystem") {
        auto id=field("Action.ParticleSystem");
        if(id.empty() || !(a.particleSystem=ParticleSystemTypeClass::Find(id.c_str()))) return invalid("Action.ParticleSystem="+id);
    } else if(a.action=="shakescreen") {
        a.shakeX=number(field("Action.ShakeX","0"));a.shakeY=number(field("Action.ShakeY","4"));
        if(a.shakeX<0 || a.shakeX>32 || a.shakeY<0 || a.shakeY>32 || (!a.shakeX && !a.shakeY))
            return invalid("Action.ShakeX / Action.ShakeY require 0..32 with a nonzero axis");
        auto local=field("Action.ShakeLocal","yes");
        if(local!="yes" && local!="no") return invalid("Action.ShakeLocal="+local);
        a.shakeLocal=local=="yes";
    } else if(a.action=="fireweapon" || a.action=="replaceweapon") {
        a.weapon=field("Action.Weapon");
        if(a.weapon.empty() || !WeaponTypeClass::Find(a.weapon.c_str())) return invalid("Action.Weapon="+a.weapon);
        if(a.action=="replaceweapon" && (skill.trigger!="onbeforefire" || a.target!="self")) return invalid("ReplaceWeapon requires OnBeforeFire and Self");
    } else if(!signedFormulaAmount && a.action!="detonatewarhead" && a.action!="changeammo" && a.action!="changemaxhealth" && a.action!="applyironcurtain") return invalid("Action="+a.action);
    if(a.formula.expression.usesLiveState() || a.amountFormula.expression.usesLiveState() || a.signalFormula.expression.usesLiveState())
        return invalid("Live state formula variables require WhileState");
    if((a.formula.expression.usesDamage() || a.amountFormula.expression.usesDamage()) &&
       !damageEvent(skill.trigger)) return invalid("Event.Damage requires a damage trigger");
    if((a.formula.expression.usesSignal() || a.amountFormula.expression.usesSignal() || a.signalFormula.expression.usesSignal()) &&
       skill.trigger!="onsignal") return invalid("Sender and Event.SignalValue require OnSignal");
    skill.actions.push_back(std::move(a));
    return true;
}
bool readActionList(Skill& skill,const string& list,const char* key,bool random) {
    if(list.size()>=2047) return invalidField(skill.id,"Actions (list too long)");
    size_t start=0;
    for(;;) {
        auto end=list.find(',',start);
        auto section=trim(list.substr(start,end-start));
        if(section.empty()) return invalidField(skill.id,"Actions (empty section name)");
        if(!validateRuleSectionCase(skill.id,key,section) || !validatePassiveRuleCase(section)) return false;
        auto fields=sectionKeys(section);
        if(!fields.contains("action")) return invalidField(skill.id,"Actions -> ["+section+"] missing Action");
        for(const auto& field:fields) {
            if(!actionField(field))
                return invalidField(skill.id,"Actions -> ["+section+"] "+field);
        }
        if(read(section,"Action")=="delay") {
            if(random || end==string::npos || beforeHealthLoss(skill.trigger) || skill.trigger=="onbeforefire")
                return invalidField(skill.id,"Delay requires ordered Actions with a following result and an asynchronous trigger");
            PassiveAction pause;
            pause.action="delay";
            auto frames=read(section,"Action.Frames");
            auto parsed=std::from_chars(frames.data(),frames.data()+frames.size(),pause.duration);
            if(fields.size()!=2 || !fields.contains("action.frames") || parsed.ec!=std::errc{} ||
               parsed.ptr!=frames.data()+frames.size() || pause.duration<1)
                return invalidField(skill.id,"Actions -> ["+section+"] Delay requires only Action.Frames (positive integer)");
            skill.actions.push_back(std::move(pause));
        } else if(!readAction(skill,section)) return false;
        if(end==string::npos) break;
        start=end+1;
    }
    return true;
}
bool readActions(Skill& skill,const std::set<string>& keys) {
    bool random=keys.contains("randomactions");
    if(!random && (keys.contains("randomactions.weights") || keys.contains("randomactions.count"))) return invalidField(skill.id,"RandomActions parameters require RandomActions");
    if(random && (keys.contains("actions") || beforeHealthLoss(skill.trigger) || skill.trigger=="oncast")) return invalidField(skill.id,"RandomActions incompatible with this action or trigger");
    if(!random && !keys.contains("actions")) return readAction(skill,skill.id);
    for(const auto& key:keys)
        if(key=="action" || key.starts_with("action.")) return invalidField(skill.id,"Actions + "+key);
    const auto key=random?"RandomActions":"Actions";
    const string list=strictCase?readRaw(skill.id,key):read(skill.id,key);
    if(!readActionList(skill,list,key,random)) return false;
    if(random) {
        auto raw=read(skill.id,"RandomActions.Weights");
        auto weights=raw.empty()?vector<string>(skill.actions.size(),"1"):split(raw);
        if(weights.size()!=skill.actions.size() || (!raw.empty() && std::count(raw.begin(),raw.end(),',')+1!=weights.size())) return invalidField(skill.id,"RandomActions.Weights count");
        for(const auto& text:weights) {
            int weight=0;auto result=std::from_chars(text.data(),text.data()+text.size(),weight);
            if(result.ec!=std::errc{} || result.ptr!=text.data()+text.size() || weight<0 || weight>INT_MAX-skill.randomActionTotal) return invalidField(skill.id,"RandomActions.Weights="+raw);
            skill.randomActionTotal+=weight;skill.randomActionWeights.push_back(weight);
        }
        if(!skill.randomActionTotal) return invalidField(skill.id,"RandomActions.Weights all zero");
        auto count=read(skill.id,"RandomActions.Count","1");auto result=std::from_chars(count.data(),count.data()+count.size(),skill.randomActionCount);
        if(result.ec!=std::errc{} || result.ptr!=count.data()+count.size() || skill.randomActionCount<1 || skill.randomActionCount>256) return invalidField(skill.id,"RandomActions.Count (1..256)");
        if(skill.trigger=="onbeforefire" && skill.randomActionCount!=1) return invalidField(skill.id,"OnBeforeFire requires RandomActions.Count=1");
    }
    return true;
}
bool readAnimations(Skill& s,const std::set<string>& keys) {
    if(keys.contains("triggersound")) {
        s.triggerSound=soundSpec(readLiteral(s.id,"TriggerSound"));
        if(s.triggerSound.empty() || !_stricmp(s.triggerSound.c_str(),"wav:")) return invalidField(s.id,"TriggerSound requires a sound ID or wav:path");
    }
    if(keys.contains("triggereva")) {
        s.triggerEVA=read(s.id,"TriggerEVA");
        if(s.triggerEVA.empty()) return invalidField(s.id,"TriggerEVA requires an EVA ID");
    }
    if(keys.contains("triggersound.audience") && (s.triggerSound.empty() ||
        !readAudience(read(s.id,"TriggerSound.Audience"),s.triggerSoundAudience)))
        return invalidField(s.id,"TriggerSound.Audience requires TriggerSound and Self, Allies or All");
    if(keys.contains("triggereva.audience") && (s.triggerEVA.empty() ||
        !readAudience(read(s.id,"TriggerEVA.Audience"),s.triggerEVAAudience)))
        return invalidField(s.id,"TriggerEVA.Audience requires TriggerEVA and Self, Allies or All");
    if(keys.contains("tint.strength") && !keys.contains("tint.color"))
        return invalidField(s.id,"Tint.Strength requires Tint.Color");
    if(keys.contains("tint.color")) {
        const auto strengthText=keys.contains("tint.strength")?read(s.id,"Tint.Strength"):"50";
        const int strength=number(strengthText,true);
        if(strength<0 || strength>100) return invalidField(s.id,"Tint.Strength="+strengthText+" (expected 0..100%)");
        auto value=read(s.id,"Tint.Color");
        const auto rgb=ConfigText::rgb(value);
        if(!rgb) return invalidField(s.id,"Tint.Color="+value+" (expected R,G,B; each 0..255)");
        s.tintStrength=strength;
        s.tint=ColorStruct{static_cast<BYTE>((*rgb)[0]),static_cast<BYTE>((*rgb)[1]),static_cast<BYTE>((*rgb)[2])};
    }
    for(auto key:{"Anim","TriggerAnim","GainAnim"}) {
        if(!keys.contains(lower(key))) continue;
        auto id=read(s.id,key);
        auto type=id.empty()?nullptr:AnimTypeClass::Find(id.c_str());
        if(!type) return invalidField(s.id,string(key)+"="+id);
        if(key==std::string_view("Anim")) s.anim=type;
        else if(key==std::string_view("GainAnim")) s.gainAnim=type;
        else s.triggerAnim=type;
    }
    if(keys.contains("anim.always")) {
        auto value=read(s.id,"Anim.Always");
        if(!s.anim || (value!="yes" && value!="no")) return invalidField(s.id,"Anim.Always");
        s.animAlways=value=="yes";
    }
    if(keys.contains("anim.whileready")) {
        auto value=read(s.id,"Anim.WhileReady");
        if(!s.anim || s.cooldown<=0 || s.trigger.empty() || s.trigger=="whilestate" || s.trigger=="oncast" ||
           (value!="yes" && value!="no")) return invalidField(s.id,"Anim.WhileReady requires Anim and a passive event with a cooldown");
        s.animWhileReady=value=="yes";
    }
    s.animTarget=read(s.id,"TriggerAnim.Target","Self");
    if((keys.contains("triggeranim.target") && !s.triggerAnim) ||
       (s.animTarget!="self" && s.animTarget!="target")) return invalidField(s.id,"TriggerAnim.Target");
    return true;
}
} // namespace PassiveRules
