#pragma once
#include "PassiveTypes.h"

class CCINIClass;

namespace PassiveRules {
extern char configPath[MAX_PATH];
extern const std::pair<const string,ScriptFields>* parsingScript;

struct MapRuleSection {
    string name;
    vector<std::pair<string,string>> entries;
};
using MapRules=std::map<string,MapRuleSection>;
extern MapRules mapRules;
MapRules collectMapRules(CCINIClass* ini,const char* registry);
vector<string> mapPassiveIds(const string& registry);

void indexRulesSections();
void clearRulesSections();
const char* rulesName(const string& section);
string readRaw(const string& section,const char* key,const char* fallback="");
string readLiteral(const string& section,const char* key,const char* fallback="");
std::wstring readDisplayText(const string& section,const char* key,const char* fallback="");
string read(const string& section,const char* key,const char* fallback="");
std::set<string> sectionKeys(const string& section);
vector<string> registryValues(const string& section);
vector<string> standalonePassiveIds(const string& registry);
bool validateRuleSectionCase(const string& owner,const char* field,const string& section);
bool validateRuleKeyCase(const string& section,const char* key);
bool validatePassiveRuleCase(const string& section);
bool registerPassiveCase(const string& spelling);
const string& passiveSectionName(const string& normalizedId);
bool validatePassiveReferenceCase(const string& section,const char* key,const string& list);
vector<string> readBoundPassiveIds(const string& section);
bool invalidField(const string& id,const string& field);
bool mountOffset(const string& text,CoordStruct& result);
bool actionField(const string& key);
void copyRecipeFields(const string& section,ScriptFields& fields);
bool activeField(const string& key);
bool positionalAction(std::string_view name);
string soundSpec(string value);
bool readAudience(const string& value,AudioAudience& audience);
inline AbstractType registrationKind(std::string_view name) {
    if(name=="registervehicle") return AbstractType::UnitType;
    if(name=="registerinfantry") return AbstractType::InfantryType;
    if(name=="registeraircraft") return AbstractType::AircraftType;
    if(name=="registerbuilding") return AbstractType::BuildingType;
    return AbstractType::None;
}
inline bool stopsSequenceOnFailure(std::string_view name) {
    return registrationKind(name)!=AbstractType::None || name=="consumecargo" || name=="generatecargo" || name=="consumepassenger" || name=="consumetarget" || name=="removeattachedunit" || name=="detachunit";
}
bool parseState(Skill& skill,const std::set<string>& keys);
bool readAction(Skill& skill,const string& section,const ScriptFields* fields=nullptr);
bool readActionList(Skill& skill,const string& list,const char* key,bool random=false);
bool readActions(Skill& skill,const std::set<string>& keys);
bool readAnimations(Skill& skill,const std::set<string>& keys);
bool beforeHealthLoss(const string& trigger);
bool damageEvent(const string& trigger);
bool validStateMultiplier(size_t index,double value);
bool passengerCombatMultiplier(size_t index);

// Read-only lookups into the scenario registry while validating action references.
bool hasPickupType(const string& id);
const vector<string>* scriptFunctions(const string& module);
}
