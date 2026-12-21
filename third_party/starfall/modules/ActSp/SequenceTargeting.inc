// Ares-compatible target masks for Starfall's ActionSequence type.
namespace Targeting {
enum House { Owner=1, Allies=2, Enemies=4, AllHouses=Owner|Allies|Enemies };
enum Target { Land=1, Water=2, Empty=4, Infantry=8, Units=16, Buildings=32,
    Terrain=Land|Water, Contents=Empty|Infantry|Units|Buildings, AllTargets=Terrain|Contents };
struct Filter {
    int requiresHouse=0, requiresTarget=0;
    int affectsHouse=AllHouses, affectsTarget=AllTargets;
    bool valid=true;
};
std::map<string,Filter,std::less<>> byType;

bool field(const string& key) {
    return key=="sw.requireshouse" || key=="sw.requirestarget" ||
           key=="sw.affectshouse" || key=="sw.affectstarget";
}
using Names=std::map<string,int>;
const Names houses={{"none",0},{"owner",Owner},{"allies",Allies},{"team",Owner|Allies},
    {"enemies",Enemies},{"others",Allies|Enemies},{"all",AllHouses}};
const Names targets={{"none",0},{"land",Land},{"water",Water},{"empty",Empty},{"infantry",Infantry},
    {"units",Units},{"buildings",Buildings},{"all",AllTargets}};

bool readMask(const string& id,const ScriptFields& settings,const char* key,const Names& names,int& mask) {
    auto it=settings.find(lower(key));
    if(it==settings.end() || it->second.empty()) return true;
    auto value=lower(it->second);
    const char* delimiters=", \t";
    int parsed=0;
    for(auto start=value.find_first_not_of(delimiters);start!=string::npos;) {
        auto end=value.find_first_of(delimiters,start);
        auto token=value.substr(start,end-start);
        auto bit=names.find(token);
        if(bit==names.end()) {invalidField(id,string(key)+"="+token);return false;}
        parsed|=bit->second;
        start=value.find_first_not_of(delimiters,end);
    }
    mask=parsed;
    return true;
}
bool configure(const char* id,const ScriptFields& settings) {
    Filter f;
    f.valid=readMask(id,settings,"SW.RequiresHouse",houses,f.requiresHouse) &&
        readMask(id,settings,"SW.RequiresTarget",targets,f.requiresTarget) &&
        readMask(id,settings,"SW.AffectsHouse",houses,f.affectsHouse) &&
        readMask(id,settings,"SW.AffectsTarget",targets,f.affectsTarget);
    if(!f.valid || f.requiresHouse || f.requiresTarget || f.affectsHouse!=AllHouses || f.affectsTarget!=AllTargets)
        byType.emplace(id,f);
    return f.valid;
}
bool houseMatches(int mask,HouseClass* source,TechnoClass* target) {
    if(!source || !target->Owner) return false;
    int relation=source==target->Owner?Owner:source->IsAlliedWith(target->Owner)?Allies:Enemies;
    return (mask & relation)!=0;
}
bool targetMatches(int mask,CellClass* cell,TechnoClass* unit) {
    if((mask & Terrain) && (mask & Terrain)!=Terrain &&
       (!cell || !(mask & (cell->LandType==LandType::Water?Water:Land)))) return false;
    if(!(mask & Contents)) return true;
    if(!unit) return (mask & Empty)!=0;
    switch(unit->WhatAmI()) {
    case AbstractType::Infantry: return (mask & Infantry)!=0;
    case AbstractType::Aircraft:
    case AbstractType::Unit: return (mask & Units)!=0;
    case AbstractType::Building: return (mask & Buildings)!=0;
    default: return false;
    }
}
bool canAim(SuperWeaponTypeClass* type,HouseClass* owner,CellStruct point) {
    auto it=byType.find(type->ID);
    if(it==byType.end()) return true;
    const auto& f=it->second;
    if(!f.valid) return false;
    if(!f.requiresTarget && !f.requiresHouse) return true;
    auto cell=MapClass::Instance.TryGetCellAt(point);
    if(!cell || !owner) return false;
    auto unit=abstract_cast<TechnoClass*>(cell->GetContent());
    return targetMatches(f.requiresTarget,cell,unit) &&
        (!unit || !f.requiresHouse || houseMatches(f.requiresHouse,owner,unit));
}
}

bool allowsUnit(DWORD castId,TechnoClass* target) {
    if(Targeting::byType.empty()) return true;
    auto cast=casts.find(castId);
    if(cast==casts.end()) return false;
    auto it=Targeting::byType.find(cast->second.typeId);
    if(it==Targeting::byType.end()) return true;
    const auto& f=it->second;
    auto owner=HouseClass::Array.GetItemOrDefault(cast->second.owner);
    return f.valid && Targeting::houseMatches(f.affectsHouse,owner,target) &&
        Targeting::targetMatches(f.affectsTarget,target->GetCell(),target);
}
