// All references to game objects expire at scenario teardown. Stable IDs
// identify cargo and licenses across production, capture and destruction.
using hex::runtime::Model;
constexpr Model roster[]={
#include "UnitRoster.inc"
};
struct Box { CellStruct cell; int cash; std::string model; };
struct Pulse {
    CellStruct cell;
    hex::Frame start,end;
    hex::Effect effect;
    int amount=0;
};
struct Campaign {
    struct NorioCloud { hex::Frame due; CoordStruct point,sky; int seat; unsigned variant; };
    std::vector<NorioCloud> norioClouds;
    // The model registry lives for the match, as do supply and trialSides.
    // Keep misses retryable for types supplied by late clone initialization.
    std::map<std::string,TechnoTypeClass*,std::less<>> licenseModels;
    TechnoTypeClass* licenseModel(const char* id) {
        if(auto it=licenseModels.find(id);it!=licenseModels.end()) return it->second;
        auto* type=TechnoTypeClass::Find(id);
        if(type) licenseModels.emplace(id,type);
        return type;
    }
    std::vector<Pulse> pulses;
    hex::runtime::CombatFeedback combat;
    hex::runtime::ImpactSounds iceSounds,laserSounds;
    std::array<std::map<hex::Key,hex::runtime::Cargo>,8> cargo;
    std::map<hex::Key,hex::runtime::ExtraCargo> holds;
    std::array<int,8> minerBonus{};
    std::map<std::uint64_t,hex::runtime::Cycle> cycles;
    std::map<std::string,const Model*> models;
    std::vector<TechnoTypeClass*> supply;
    std::array<std::vector<TechnoTypeClass*>,4> trialSides;
    std::vector<hex::Event> pending;
    std::vector<Box> boxes;
    std::array<std::vector<std::string>,8> available;
    std::array<std::set<hex::Id>,8> licensed;
    std::array<std::string,8> trialId,reverseId,reverseId2;
    std::array<int,8> quota{};
    std::array<bool,8> reverseReady{},reverseReady2{};
    std::array<int,8> spent{}, cash{};
    std::array<bool,8> sampled{}, needOptions{};
    bool batchActive=false;
    int batchLogs=0, displayLogs=0;
    int lastBP=-1, noteLine=-1;
    std::set<std::string> minerSamples, infantryQuotes, infantryTimes;
    int infantryOrders=0, marchLogs=0;
    TechnoTypeClass* hoverType=nullptr;
    int hoverFrames=0;
    std::string batchNote,lastModel;
    hex::Frame noteUntil=0;
    unsigned random=1;
} gameCards;
static bool operational(BuildingClass* b) {
    return b && b->Type && b->IsAlive && b->Health>0 && b->IsOnMap && !b->InLimbo &&
        b->CurrentMission!=Mission::Construction && b->CurrentMission!=Mission::Selling;
}
static bool reverseFactory(HouseClass* owner,TechnoTypeClass* t) {
    const auto kind=t->WhatAmI();
    if(t->Naval || (kind!=AbstractType::InfantryType && kind!=AbstractType::UnitType)) return false;
    for(auto* b:owner->Buildings)
        if(operational(b) && b->Owner==owner && !b->Type->Naval && b->Type->Factory==kind) return true;
    return false;
}
static void refreshReverse(int seat) {
    auto& st=gameCards;
    auto* owner=gHouses[seat];
    const std::array<std::pair<std::string*,bool*>,2> slots{{
        {&st.reverseId[seat],&st.reverseReady[seat]},
        {&st.reverseId2[seat],&st.reverseReady2[seat]}
    }};
    for(const auto& entry:slots) {
        if(st.quota[seat]==0 && !*entry.second) continue;
        auto* t=entry.first->empty()?nullptr:TechnoTypeClass::Find(entry.first->c_str());
        const bool ready=st.quota[seat]!=0 && t && reverseFactory(owner,t);
        if(*entry.second==ready) continue;
        *entry.second=ready;
        owner->RecheckTechTree=true;
        if(ready) {
            const auto kind=t->WhatAmI();
            const int slot=kind==AbstractType::InfantryType ?
                InfantryTypeClass::Array.FindItemIndex(static_cast<InfantryTypeClass*>(t)) :
                UnitTypeClass::Array.FindItemIndex(static_cast<UnitTypeClass*>(t));
            if(owner->IsCurrentPlayer() && slot>=0 && SidebarClass::Instance.AddCameo(kind,slot))
                SidebarClass::Instance.RepaintSidebar(1);
            log("reverse ready house="+std::to_string(seat)+" type="+t->ID+" slot="+std::to_string(slot)+
                " factory="+std::to_string(t->FindFactory(true,false,false,owner)!=nullptr));
        }
    }
}
static void initModels(HouseClass* house,unsigned seed,bool infantry) {
    gameCards.random=seed;
    for(const auto& item:roster) {
        auto* t=TechnoTypeClass::Find(item.id);
        if(!t || t->TechLevel<1 || t->TechLevel>10 || t->Cost<=0 ||
           (infantry && t->WhatAmI()!=AbstractType::InfantryType)) continue;
        gameCards.models.emplace(item.id,&item);
        if(item.side<0 && t->TechLevel<10) gameCards.supply.push_back(t);
    }
    if(infantry) return;
    for(const auto& item:hex::runtime::infiltration) {
        auto* t=TechnoTypeClass::Find(item.id);
        if(!t || t->TechLevel<0 || t->Cost<=0) continue;
        gameCards.models.emplace(item.id,&item);
        if(item.side>=0 && item.side<4) gameCards.trialSides[item.side].push_back(t);
    }
}
static void syncResearch() {
    auto& state=gameCards;
    bool limitsChanged=false;
    for(size_t h=0;h<gHouses.size() && h<8;++h) {
        const auto seat=hex::House(h);
        auto* owner=gHouses[h];
        refreshReverse(int(h));
        const auto sw=gDriver->current().query(seat,hex::Category::Superweapon);
        const bool online=gFrameFacts[h].nodes[0] || gFrameFacts[h].nodes[1];
        if(gT2[h]!=online || gSupportSW[h]!=sw.t2SupportSW || gOffenseSW[h]!=sw.t2OffensiveSW) {
            gT2[h]=online;gSupportSW[h]=sw.t2SupportSW;gOffenseSW[h]=sw.t2OffensiveSW;
            if(sw.t2SupportSW || sw.t2OffensiveSW) limitsChanged=true;
            owner->RecheckTechTree=true;
            log("research house="+std::to_string(h)+" t2="+std::to_string(online)+
                " support="+std::to_string(sw.t2SupportSW)+" offense="+std::to_string(sw.t2OffensiveSW));
        }
        bool cyborg=false;
        for(const auto& g:gDriver->current().view(seat).grants)
            if(gCatalog && gCatalog->all().count(g.card) && gCatalog->at(g.card).effect==hex::Effect::CyborgUnlock) {cyborg=true;break;}
        if(gCyborg[h]!=cyborg) {
            gCyborg[h]=cyborg;
            if(cyborg) {
                Research::Detail::installBuildLimitChecks();
                owner->RecheckTechTree=true;
                log("license CyborgUnlock house="+std::to_string(h));
                if(h==size_t(gLocal)) gPanelStatus="已解锁 半机械特种兵";
            }
        }
        for(auto* power:owner->Supers) {
            if(!power || !power->Type) continue;
            const auto idx=power->Type->ArrayIndex;
            const bool second=std::string_view(power->Type->ID)=="HXSecondNuke";
            if(!power->IsPresent || (power->IsOneTime && !second) || power->Type->ManualControl || power->Type->RechargeTime<=0) {
                state.cycles.erase((std::uint64_t(h)<<32)|unsigned(idx)); continue;
            }
            // The one-use spin is a separate ready charge. Preserve the
            // original cycle's factor so restoration cannot scale it twice.
            if(foehnHouses[h].freeSpin && std::string_view(power->Type->ID)=="SpinbladeSpecial") continue;
            if(std::string_view(power->Type->ID)=="HXReverseSync") continue;
            auto& timer=power->RechargeTimer;
            const int left=timer.GetTimeLeft();
            auto& cycle=state.cycles[(std::uint64_t(h)<<32)|unsigned(idx)];
            const char* skill=second?"NukeSpecial":power->Type->ID;
            const int baseBP=hex::runtime::majorPower(skill)?sw.superCooldownBP:sw.cooldownBP;
            const auto pw=gDriver->current().queryPower(seat,skill);
            const int bp=std::max(3500,int(std::int64_t(baseBP)*pw.cooldownBP/10000));
            const int scaled=cycle.observe(left,bp,power->IsReady);
            if(left!=scaled) {
                // Only change remaining ticks. Preserve suspended/low-power state.
                timer.TimeLeft+=scaled-left;
                log("cooldown house="+std::to_string(h)+" type="+std::string(power->Type->ID)+" left="+std::to_string(left)+"->"+std::to_string(scaled));
            }
        }
    }
    if(limitsChanged) Research::Detail::installBuildLimitChecks();
}
static bool foehnExtensionAvailable(HouseClass* owner) {
    if(!owner) return false;
    for(auto* b:owner->Buildings) if(operational(b)) {
        if(b->Type && hex::runtime::isFoehnExtensionModule(b->Type->ID)) return true;
        for(auto* up:b->Upgrades) if(up && hex::runtime::isFoehnExtensionModule(up->ID)) return true;
    }
    return false;
}
static bool cardLicense(int seat,TechnoTypeClass* t) {
    const auto& state=gameCards;
    const auto id=std::string_view(t->ID);
    if(isUnlockCloneModel(id)) return unlockCloneLicense(seat,t);
    if(isTechBuildingUnlockModel(id)) return techBuildingUnlockLicense(seat,t);
    if(t->TechLevel<0) return false;
    if(seat>=0 && seat<int(gHouses.size()) && gDriver && t->WhatAmI()==AbstractType::AircraftType) {
        const auto& player=gDriver->current().view(hex::House(seat));
        bool t3=false,lab=false;
        for(auto* b:gHouses[seat]->Buildings) if(operational(b)) {
            t3|=std::string_view(b->Type->ID)=="GATECH";
            lab|=std::string_view(b->Type->ID)=="GACLAB";
        }
        if(hex::runtime::runwayLicense(id,player.subfaction,t3,lab) && std::any_of(player.grants.begin(),player.grants.end(),[](const auto& g){return g.card=="HX_A_AIR_02";})) {
            bool runway=false;
            for(auto* b:gHouses[seat]->Buildings) if(operational(b)) {
                if(std::string_view(b->Type->ID)=="GAAIRC") return false;
                if(std::string_view(b->Type->ID)=="GAHPAD") runway=true;
            }
            if(runway) return true;
        }
    }
    if(seat>=0 && seat<int(gHouses.size()) && gDriver && gDriver->current().unlocks(hex::House(seat), t->ID)) {
        // RHAD also has an Epsilon license. Route by the granting seat first.
        if(hex::foehn::foundersHero(id) && gDriver->current().view(hex::House(seat)).side==3) {
            auto* owner=gHouses[seat];
            for(auto* b:owner->Buildings)
                if(operational(b) && std::string_view(b->Type->ID)=="FABARR") return foehnExtensionAvailable(owner);
            return false;
        }
        if(hex::epsilon::license(id)) {
            bool factory=false,tech=false;
            const std::string_view wantPlug=hex::epsilon::licenseTechPlug(id);
            for(auto* b:gHouses[seat]->Buildings) if(operational(b)) {
                factory|=std::string_view(b->Type->ID)==(id=="HEPH"?"YAWEAP":"YABRCK");
                if(!wantPlug.empty() && std::string_view(b->Type->ID)=="YATECH")
                    for(auto* upgrade:b->Upgrades) if(upgrade)
                        tech|=std::string_view(upgrade->ID)==wantPlug;
            }
            return factory && tech;
        }
        if(id=="CYBO" || id=="REZNOV" || id=="KRUKOV" || id=="NANRCT" || id=="GOTTER") {
            bool factory=false,tech=false;
            for(auto* b:gHouses[seat]->Buildings) if(operational(b)) {
                const std::string_view model=b->Type->ID;
                factory|=model==(id=="NANRCT"?"NACNST":id=="GOTTER"?"NAWEAP":"NAHAND");
                tech|=model==(id=="CYBO"?"NAINDP":"NATECHR") ||
                    (id=="GOTTER" && (model=="NATEK" || model=="NATECHC"));
            }
            return factory && (id=="NANRCT" || tech);
        }
        if(id=="ADOG" || id=="DOG") {
            for(auto* b:gHouses[seat]->Buildings) if(operational(b) && std::string_view(b->Type->ID)=="FABARR") return true;
            return false;
        }
        // The license bypasses native prerequisites. Still require the actual Allied factory.
        if(hex::runtime::alliedLicenseTank(id)) {
            for(auto* b:gHouses[seat]->Buildings)
                if(b && b->Type && hex::runtime::alliedFactoryLicense(id,b->Type->ID,operational(b))) return true;
            return false;
        }
        if(id=="CMIN" || id=="UMIN" || id=="SNIPE") {
            if(id=="SNIPE" && !gT2[seat]) return false;
            for(auto* b:gHouses[seat]->Buildings)
                if(operational(b) && std::string_view(b->Type->ID)==(id=="SNIPE"?"GAPILE":"GAWEAP")) return true;
            return false;
        }
        if(hex::runtime::isFoehnUnlockCrossModel(id)) {
            const char* cardId=hex::runtime::crossFactionUnlockCard(id);
            if(!cardId) return false;
            const auto& grants=gDriver->current().view(hex::House(seat)).grants;
            if(!std::any_of(grants.begin(),grants.end(),[&](const auto& g){return g.card==cardId;})) return false;
            if((id=="DESOR" || id=="EMPR") && !foehnExtensionAvailable(gHouses[seat])) return false;
            for(auto* b:gHouses[seat]->Buildings)
                if(operational(b) && b->Type && hex::runtime::crossFactionFactoryBuilding(id,b->Type->ID)) return true;
            return false;
        }
        return true;
    }
    if(seat>=0 && seat<int(gHouses.size()) && seat<8) {
        if(std::string_view(state.trialId[seat])==id) return true;
    }
    if(id=="CYCOM" && seat>=0 && seat<int(gHouses.size())) {
        const auto& grants=gDriver->current().view(hex::House(seat)).grants;
        for(const auto& g:grants)
            if(gCatalog && gCatalog->all().count(g.card) && gCatalog->at(g.card).effect==hex::Effect::CyborgUnlock) return true;
    }
    const int sw=hex::runtime::superIndex(id);
    if(sw<0 || seat<0 || seat>=int(gHouses.size()) || !gT2[seat] || !SessionClass::Instance.Config.SWAllowed ||
       !(sw%2?gOffenseSW[seat]:gSupportSW[seat]) || sw/2!=gHouses[seat]->Type->SideIndex) return false;
    for(auto* b:gHouses[seat]->Buildings)
        if(operational(b) && isConstructionYard(b->Type->ID)) return true;
    return false;
}
static void syncCrossFactionUnlockCameos() {
    if(!gDriver || !gCatalog) return;
    static constexpr const char* models[]={"KTNK","HOWI","HTK","ARMA","DESOR","EMPR"};
    for(size_t h=0;h<gHouses.size() && h<8;++h) {
        auto* owner=gHouses[h];
        if(!owner) continue;
        unsigned mask=0,bit=1;
        for(const char* id:models) {
            auto* t=gameCards.licenseModel(id);
            if(t && cardLicense(int(h),t)) mask|=bit;
            bit<<=1;
        }
        if(mask==crossLicenseCameoMask[h]) continue;
        const unsigned added=mask & ~crossLicenseCameoMask[h];
        crossLicenseCameoMask[h]=mask;
        bool repaint=false;
        bit=1;
        for(const char* id:models) {
            auto* t=gameCards.licenseModel(id);
            if(t && (added&bit)) {
                if(auto* factory=BuildingTypeClass::Find(hex::runtime::crossFactionPrimaryFactory(id)))
                    t->OwnerFlags|=factory->OwnerFlags;
                if(owner->IsCurrentPlayer()) {
                    const auto kind=t->WhatAmI();
                    const int index=kind==AbstractType::UnitType?UnitTypeClass::Array.FindItemIndex(static_cast<UnitTypeClass*>(t)):
                        InfantryTypeClass::Array.FindItemIndex(static_cast<InfantryTypeClass*>(t));
                    if(index>=0 && SidebarClass::Instance.AddCameo(kind,index)) repaint=true;
                }
            }
            bit<<=1;
        }
        owner->RecheckTechTree=true;
        if(repaint) SidebarClass::Instance.RepaintSidebar(1);
    }
}
static void syncTechBuildingUnlockCameos() {
    if(!gDriver || !gCatalog) return;
    bool limitsChanged=false;
    for(size_t h=0;h<gHouses.size() && h<8;++h) {
        auto* owner=gHouses[h];
        if(!owner) continue;
        std::uint64_t mask=0;
        for(size_t i=0;i<(sizeof(kTechBuildingClones)/sizeof(kTechBuildingClones[0]));++i) {
            auto* t=gameCards.licenseModel(kTechBuildingClones[i].id);
            if(t && cardLicense(int(h),t)) mask|=(std::uint64_t(1)<<i);
        }
        if(mask==techBuildingCameoMask[h]) continue;
        const std::uint64_t added=mask & ~techBuildingCameoMask[h];
        techBuildingCameoMask[h]=mask;
        owner->RecheckTechTree=true;owner->RecheckPower=true;limitsChanged=true;
        if(owner->IsCurrentPlayer() && added) {
            bool addedCameo=false;
            for(size_t i=0;i<(sizeof(kTechBuildingClones)/sizeof(kTechBuildingClones[0]));++i) if(added & (std::uint64_t(1)<<i)) {
                auto* t=gameCards.licenseModel(kTechBuildingClones[i].id);
                if(!t) continue;
                const int index=BuildingTypeClass::Array.FindItemIndex(static_cast<BuildingTypeClass*>(t));
                if(index>=0) addedCameo|=SidebarClass::Instance.AddCameo(AbstractType::BuildingType,index);
            }
            if(addedCameo) SidebarClass::Instance.RepaintSidebar(1);
        }
    }
    if(limitsChanged) Research::Detail::installBuildLimitChecks();
}
static void syncUnlockCameos() {
    if(!gDriver || !gCatalog) return;
    const auto types=unlockCloneTypes([](const char* id){return gameCards.licenseModel(id);});
    bool limitsChanged=false;
    for(size_t h=0;h<gHouses.size() && h<8;++h) {
        auto* owner=gHouses[h];
        int mask=0;
        for(size_t i=0;i<types.size();++i) {
            auto* t=types[i];
            if(t && cardLicense(int(h),t) && t->FindFactory(true,false,false,owner)) mask|=1<<i;
        }
        if(mask==unlockCameoMask[h]) continue;
        const int added=mask & ~unlockCameoMask[h];
        unlockCameoMask[h]=mask;
        owner->RecheckTechTree=true;owner->RecheckPower=true;limitsChanged=true;
        if(owner->IsCurrentPlayer()) {
            bool addedCameo=false;
            for(size_t i=0;i<types.size();++i) if(added & (1<<i)) {
                auto* t=types[i];
                const auto kind=t->WhatAmI();
                int index=-1;
                if(kind==AbstractType::BuildingType) index=BuildingTypeClass::Array.FindItemIndex(static_cast<BuildingTypeClass*>(t));
                else if(kind==AbstractType::InfantryType) index=InfantryTypeClass::Array.FindItemIndex(static_cast<InfantryTypeClass*>(t));
                else if(kind==AbstractType::UnitType) index=UnitTypeClass::Array.FindItemIndex(static_cast<UnitTypeClass*>(t));
                if(index>=0) addedCameo|=SidebarClass::Instance.AddCameo(kind,index);
            }
            if(addedCameo) SidebarClass::Instance.RepaintSidebar(1);
        }
    }
    if(limitsChanged) Research::Detail::installBuildLimitChecks();
    syncCrossFactionUnlockCameos();
    syncTechBuildingUnlockCameos();
}
static void collectExtra(int seat,hex::Frame frame,hex::Facts& f,const std::vector<UnitClass*>& miners) {
    if(seat<0 || seat>=int(gHouses.size()) || seat>=8) return;
    auto* owner=gHouses[seat];
    auto& st=gameCards;
    if(st.sampled[seat]) f.income=std::clamp<std::int64_t>(f.balance-st.cash[seat]+
        std::int64_t(owner->CreditsSpent)-st.spent[seat],0,INT_MAX);
    auto& cargo=st.cargo[seat];
    const auto& grants=gDriver->current().view(hex::House(seat)).grants;
    auto has=[&](const char* id){return std::any_of(grants.begin(),grants.end(),[&](const auto& g){return g.card==id;});};
    int stages=hex::runtime::cargoStages(has("HX_A_CHR_01"),has("HX_A_CHR_10"),has("HX_A_CHR_21"),has("HX_A_ECO_21"));
    std::set<hex::Key> seen;
    for(auto* u:miners) {
        seen.insert(u->UniqueID);
        const bool miner=hex::runtime::alliedMiner(u->Type->ID);
        int value=u->Tiberium.GetTotalValue();
        if(miner && (stages || st.holds.count(u->UniqueID))) {
            auto& hold=st.holds[u->UniqueID];
            bool unloading=u->CurrentMission==Mission::Unload || u->CurrentMission==Mission::Enter ||
                cargo[u->UniqueID].value>value+StorageClass{hold.held[0],hold.held[1],hold.held[2],hold.held[3]}.GetTotalValue();
            hold.balance(u->Tiberium,u->Type->Storage,stages,unloading);
            StorageClass stored{hold.held[0],hold.held[1],hold.held[2],hold.held[3]};
            value=u->Tiberium.GetTotalValue()+stored.GetTotalValue();
        }
        auto drop=cargo[u->UniqueID].observe(u->UniqueID,
            std::max(0,value),u->Tiberium.GetTotalAmount()+0.001f>=u->Type->Storage);
        if(drop.baseValue>0) {
            drop.mite=std::string_view(u->Type->ID)=="NMIN" && drop.full && f.income>0;
            f.unloads.push_back(drop);
            if(miner && (has("HX_A_CHR_10") || has("HX_A_ECO_21"))) {
                int bonus=drop.baseValue*(int(has("HX_A_CHR_10"))+int(has("HX_A_ECO_21")))/10;
                st.minerBonus[seat]+=bonus;
            }
            if(traceEnabled) log("unload house="+std::to_string(seat)+" miner="+std::to_string(drop.miner)+" base="+std::to_string(drop.baseValue)+
                " full="+std::to_string(drop.full)+" load="+std::to_string(drop.loadValue));
        }
    }
    for(auto it=cargo.begin();it!=cargo.end();)
        if(!seen.count(it->first)) {st.holds.erase(it->first);it=cargo.erase(it);} else ++it;
    // Mixed-rarity hands can offer trial/mirror/copy at any token tier; keep queue non-empty gate.
    const auto& p=gDriver->current().view(hex::House(seat));
    if(p.queue.empty()) {
        st.needOptions[seat]=true;
        return;
    }
    // Both peers must refresh from the same simulation inputs.
    if(st.needOptions[seat] || frame%15==0 || (!gOnline && seat==int(gLocal) && gPanel.pending)) {
        st.available[seat].clear();
        const int side=owner->Type?owner->Type->SideIndex:-1;
        st.licensed[seat].clear();
        if(side>=0 && side<4) for(auto* t:st.trialSides[side]) {
            if(t->TechLevel<0) continue;
            // A temporarily grey cameo still carries the license. Disabled
            // types belong to neither list, even when a unit is on the map.
            const bool licensed=st.trialId[seat]==t->ID ||
                (st.quota[seat]!=0 && (st.reverseId[seat]==t->ID || st.reverseId2[seat]==t->ID)) ||
                owner->CanBuild(t,false,false)!=CanBuildResult::Unbuildable;
            if(licensed) st.licensed[seat].emplace(t->ID);
            else st.available[seat].emplace_back(t->ID);
        }
        st.needOptions[seat]=false;
    }
    f.t4Options=st.available[seat];
    f.buildable=st.licensed[seat];
    for(unsigned other=0;other<gHouses.size();++other) {
        if(other==unsigned(seat) || !gFrameFacts[other].active) continue;
        for(const auto& grant:gDriver->current().view(other).grants) f.copyable.push_back(grant.card);
    }
    for(unsigned other=0;other<gHouses.size();++other) {
        if(other==unsigned(seat) || !gFrameFacts[other].active || owner->IsAlliedWith(gHouses[other])) continue;
        for(const auto& grant:gDriver->current().view(other).grants) f.mirrorable.push_back(grant.card);
    }
}
