// A unit keeps the actual remaining grants from each source. The issued count
// lets a later acquisition add just its new layer after the old ones were spent.
struct ResearchGrant {
    int issued=0,held=0;
};
using ResearchSource=std::pair<string,string>; // granting project/effect, passive
using ResearchOffer=std::map<ResearchSource,int>;
struct UnitResearchPassives {
    int house=-1;
    string type;
    std::map<ResearchSource,ResearchGrant> sources;
    std::map<string,int> layers;

    void rebuild() {
        layers.clear();
        for(const auto& [key,grant]:sources) if(grant.held) {
            auto& total=layers[key.second];
            if(key.first.front()=='r') total+=std::min(grant.held,INT_MAX-total);
        }
    }
};
std::map<DWORD,UnitResearchPassives> unitResearchPassives;
std::set<int> researchGrantHouses;
std::set<DWORD> pendingResearchUnits;
bool migrateResearchGrants=false;

ResearchOffer researchOffer(TechnoClass* unit) {
    ResearchOffer result;
    const auto* technoType=unit->GetTechnoType();
    const auto type=lower(technoType->ID);
    const int house=unit->Owner->ArrayIndex;
    auto add=[&](const string& source,const auto& effect,int count) {
        if(effect.effect!=Research::Effect::Passive || (effect.excludeSpawned && technoType->Spawned)) return;
        if(Research::matchesTarget(effect.types,type,kind(unit),groundVehicle(unit)))
            for(const auto& id:effect.passives) result[{source,id}]=count;
    };
    for(const auto& project:Research::options) {
        int count=Research::acquisitionCount(house,project.id);
        if(!count) continue;
        auto source=(project.repeatable?"r":"p")+project.id;
        Research::forBaseEffects(project,[&](const auto& effect){add(source,effect,count);});
        Research::forStageEffectSources(house,project,[&](const auto& stage,const auto& effect){
            add("s"+project.id+"\t"+stage.id+"\t"+effect.id,effect,1);
        });
    }
    Research::forBondEffectSources(house,[&](const auto& bond,const auto& tier,const auto& effect){
        add("b"+bond.id+"\t"+tier.id+"\t"+effect.id,effect,1);
    });
    return result;
}
void updateResearchGrants(TechnoClass* unit,const ResearchOffer& offer,bool legacy) {
    const auto uid=unit->UniqueID;
    auto& state=unitResearchPassives[uid];
    const int house=unit->Owner->ArrayIndex;
    if(state.house!=house) state.sources.clear();
    state.house=house;
    state.type=unit->GetTechnoType()->ID;
    std::erase_if(state.sources,[&](const auto& item){return !offer.contains(item.first);});
    for(const auto& [key,count]:offer) {
        auto& grant=state.sources[key];
        if(count>grant.issued) grant.held+=count-grant.issued;
        grant.held=std::min(grant.held,count);
        if(legacy && removedPassives.contains(uid) && removedPassives.at(uid).contains(key.second)) grant.held=0;
        grant.issued=count;
    }
    state.rebuild();
    pendingResearchUnits.erase(uid);
    queueGainCheck(uid);
}
void flushResearchGrants() {
    auto& houses=Research::Detail::changedPassiveHouses;
    if(houses.empty() && !migrateResearchGrants) return;
    if(!ready) readSkills();
    researchGrantHouses.insert(houses.begin(),houses.end());
    if(migrateResearchGrants) for(const auto& [house,projects]:Research::unlocked) researchGrantHouses.insert(house);
    std::map<std::pair<int,TechnoTypeClass*>,ResearchOffer> offers;
    for(auto unit:TechnoClass::Array) {
        if(!unit || !unit->Owner || !unit->GetTechnoType()) continue;
        const auto house=unit->Owner->ArrayIndex;
        if(!houses.contains(house) && !(migrateResearchGrants && Research::unlocked.contains(house))) continue;
        auto [it,fresh]=offers.try_emplace({house,unit->GetTechnoType()});
        if(fresh) it->second=researchOffer(unit);
        updateResearchGrants(unit,it->second,migrateResearchGrants);
    }
    houses.clear();
    migrateResearchGrants=false;
}
void syncResearchUnit(TechnoClass* unit) {
    if(!unit || !unit->Owner) return;
    const auto uid=unit->UniqueID;
    auto it=unitResearchPassives.find(uid);
    const auto house=unit->Owner->ArrayIndex;
    if(!researchGrantHouses.contains(house)) {
        if(it!=unitResearchPassives.end()) unitResearchPassives.erase(it);
        pendingResearchUnits.erase(uid);
        return;
    }
    if(it==unitResearchPassives.end() || it->second.house!=house || it->second.type!=unit->GetTechnoType()->ID) {
        if(!ready) readSkills();
        updateResearchGrants(unit,researchOffer(unit),false);
    }
    pendingResearchUnits.erase(uid);
}
void flushResearchUnits() {
    flushResearchGrants();
    if(pendingResearchUnits.empty()) return;
    std::set<DWORD> changed;
    changed.swap(pendingResearchUnits);
    for(auto id:changed) {
        TargetClass ref;
        ref.m_ID=id;ref.m_RTTI=static_cast<unsigned char>(AbstractType::Abstract);
        syncResearchUnit(ref.As_Techno());
    }
}
// Presentation may read the last synchronized layers, never flush grants from a local draw.
enum class GrantRead { Sync, Snapshot };
const std::map<string,int>& researchLayers(TechnoClass* unit,GrantRead mode=GrantRead::Sync) {
    static const std::map<string,int> empty;
    if(!unit || !unit->Owner || UnitMount::mounted(unit)) return empty;
    if(mode==GrantRead::Sync) flushResearchGrants();
    auto it=unitResearchPassives.find(unit->UniqueID);
    if(mode==GrantRead::Snapshot) return it==unitResearchPassives.end()?empty:it->second.layers;
    // Native CreateObject can expose an off-map unit before placement/registration.
    if((it==unitResearchPassives.end() && researchGrantHouses.contains(unit->Owner->ArrayIndex)) ||
        pendingResearchUnits.contains(unit->UniqueID) || (it!=unitResearchPassives.end() &&
        (it->second.house!=unit->Owner->ArrayIndex || it->second.type!=unit->GetTechnoType()->ID))) {
        syncResearchUnit(unit);
        it=unitResearchPassives.find(unit->UniqueID);
    }
    return it==unitResearchPassives.end()?empty:it->second.layers;
}
bool holdsResearchGrant(DWORD uid,const string& id) {
    auto it=unitResearchPassives.find(uid);
    return it!=unitResearchPassives.end() && it->second.layers.contains(id) && !UnitMount::links.contains(uid);
}
void consumeResearchGrants(DWORD uid,const string& id) {
    auto it=unitResearchPassives.find(uid);
    if(it==unitResearchPassives.end() || !it->second.layers.erase(id)) return;
    for(auto& [key,grant]:it->second.sources) if(key.second==id) grant.held=0;
}
