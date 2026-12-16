// All references to game objects expire at scenario teardown. Stable IDs
// identify cargo and licenses across production, capture and destruction.
struct Model { const char* id; const char* name; int side; const char* country; };
constexpr Model roster[]={
#include "UnitRoster.inc"
};
struct Box { CellStruct cell; int cash; std::string model; };
struct Campaign {
    std::map<hex::Key,hex::runtime::Cargo> cargo;
    std::map<int,hex::runtime::Cycle> cycles;
    std::map<std::string,const Model*> models;
    std::vector<TechnoTypeClass*> supply,trial;
    std::vector<hex::Event> pending;
    std::vector<Box> boxes;
    std::vector<std::string> available;
    std::string trialId,reverseId;
    int quota=0, spent=0, cash=0;
    bool sampled=false, t2=false, support=false,offense=false;
    bool needOptions=true;
    unsigned random=1;
} gameCards;
int gSuperDrain=10000;
static bool operational(BuildingClass* b) {
    return b && b->Type && b->IsAlive && b->Health>0 && b->IsOnMap && !b->InLimbo &&
        b->CurrentMission!=Mission::Construction && b->CurrentMission!=Mission::Selling;
}
static void initModels(HouseClass* house,unsigned seed,bool infantry) {
    gameCards.random=seed;
    for(const auto& item:roster) {
        auto* t=TechnoTypeClass::Find(item.id);
        if(!t || t->TechLevel<1 || t->TechLevel>10 || t->Cost<=0 ||
           (infantry && t->WhatAmI()!=AbstractType::InfantryType)) continue;
        gameCards.models.emplace(item.id,&item);
        if(item.side<0 && t->TechLevel<10) gameCards.supply.push_back(t);
        if(item.side==house->Type->SideIndex && t->TechLevel==10 &&
           (!*item.country || std::string_view(house->Type->ID)==item.country)) gameCards.trial.push_back(t);
    }
}
static void syncResearch() {
    auto* owner=gHouses[gLocal];
    const auto sw=gDriver->current().query(gLocal,hex::Category::Superweapon);
    auto& state=gameCards;
    const bool online=gFrameFacts[gLocal].nodes[0] || gFrameFacts[gLocal].nodes[1];
    if(sw.powerDrainBP!=gSuperDrain) {
        gSuperDrain=sw.powerDrainBP;
        owner->RecheckPower=true;
        log("super drainBP="+std::to_string(gSuperDrain));
    }
    if(state.t2!=online || state.support!=sw.t2SupportSW || state.offense!=sw.t2OffensiveSW) {
        state.t2=online;state.support=sw.t2SupportSW;state.offense=sw.t2OffensiveSW;
        if(state.support || state.offense) Research::Detail::installBuildLimitChecks();
        owner->RecheckTechTree=true;
    }
    for(auto* power:owner->Supers) {
        if(!power || !power->Type) continue;
        const auto idx=power->Type->ArrayIndex;
        if(!power->IsPresent || power->IsOneTime || power->Type->ManualControl || power->Type->RechargeTime<=0) {
            state.cycles.erase(idx); continue;
        }
        auto& timer=power->RechargeTimer;
        const int left=timer.GetTimeLeft();
        auto& cycle=state.cycles[idx];
        const auto bp=hex::runtime::majorPower(power->Type->ID)?sw.superCooldownBP:sw.cooldownBP;
        const int scaled=cycle.observe(left,bp,power->IsReady);
        if(left!=scaled) {
            // Only change remaining ticks. Preserve suspended/low-power state.
            timer.TimeLeft+=scaled-left;
            log("cooldown type="+std::string(power->Type->ID)+" left="+std::to_string(left)+"->"+std::to_string(scaled));
        }
    }
}
static bool cardLicense(TechnoTypeClass* t) {
    const auto& state=gameCards;
    const auto id=std::string_view(t->ID);
    if(t->TechLevel<0) return false;
    if(state.trialId==id) return true;
    if(state.quota>0 && state.reverseId==id) {
        // Native prerequisites still apply to extra copies after the license runs out.
        int queued=0;
        for(auto* f:FactoryClass::Array)
            if(f && f->Owner==gHouses[gLocal]) queued+=f->CountTotal(t);
        return queued<state.quota;
    }
    const int sw=hex::runtime::superIndex(id);
    if(sw<0 || !state.t2 || !SessionClass::Instance.Config.SWAllowed ||
       !(sw%2?state.offense:state.support) || sw/2!=gHouses[gLocal]->Type->SideIndex) return false;
    for(auto* b:gHouses[gLocal]->Buildings)
        if(operational(b) && isConstructionYard(b->Type->ID)) return true;
    return false;
}
static void collectExtra(hex::Frame frame,hex::Facts& f) {
    auto* owner=gHouses[gLocal];
    auto& st=gameCards;
    if(st.sampled) f.income=std::clamp<std::int64_t>(f.balance-st.cash+
        std::int64_t(owner->CreditsSpent)-st.spent,0,INT_MAX);
    std::set<hex::Key> seen;
    for(auto* u:UnitClass::Array) {
        if(!u || !u->Type || !u->IsAlive || u->Health<=0 || u->Owner!=owner ||
           !u->Type->Harvester || u->Type->Storage<=0) continue;
        seen.insert(u->UniqueID);
        const auto drop=st.cargo[u->UniqueID].observe(u->UniqueID,
            std::max(0,u->Tiberium.GetTotalValue()),u->Tiberium.GetTotalAmount()+0.001f>=u->Type->Storage);
        if(drop.baseValue>0) {
            f.unloads.push_back(drop);
            log("unload miner="+std::to_string(drop.miner)+" base="+std::to_string(drop.baseValue)+
                " full="+std::to_string(drop.full)+" load="+std::to_string(drop.loadValue));
        }
    }
    for(auto it=st.cargo.begin();it!=st.cargo.end();)
        if(!seen.count(it->first)) it=st.cargo.erase(it); else ++it;
    // Only a prismatic hand can use trial and mirror facts.
    const auto& p=gDriver->current().view(gLocal);
    if(p.queue.empty() || p.queue.front().rarity!=hex::Rarity::Prismatic) {
        st.needOptions=true;
        return;
    }
    if(st.needOptions || frame%15==0 || gPanel.pending) {
        st.available.clear();
        for(auto* t:st.trial)
            if(t->TechLevel==10 && st.trialId!=t->ID && st.reverseId!=t->ID &&
               owner->CanBuild(t,false,false)==CanBuildResult::Unbuildable) st.available.emplace_back(t->ID);
        st.needOptions=false;
    }
    f.t4Options=st.available;
    for(unsigned h=0;h<gHouses.size();++h) {
        if(h==gLocal || !gFrameFacts[h].active || owner->IsAlliedWith(gHouses[h])) continue;
        for(const auto& grant:gDriver->current().view(h).grants) f.mirrorable.push_back(grant.card);
    }
}
static void openingPicks(std::vector<hex::Intent>& commands) {
    // The single-player AI uses only effects that the per-seat stat pass applies.
    for(unsigned h=0;h<gHouses.size();++h) {
        const auto& p=gDriver->current().view(h);
        if(h==gLocal || !gFrameFacts[h].active || p.queue.empty() ||
           p.queue.front().source!=hex::Source::Initial || !p.grants.empty()) continue;
        if(!p.offer.version) {
            commands.push_back({h,p.lastSequence+1,hex::Operation::Open,p.queue.front().id,0});
            continue;
        }
        for(unsigned i=0;i<p.offer.choices.size();++i) {
            const auto& id=p.offer.choices[i];
            if(!gCatalog->all().count(id)) continue;
            const auto e=gCatalog->at(id).effect;
            if(e==hex::Effect::InfantryHealth || e==hex::Effect::VehicleHealth ||
               e==hex::Effect::AircraftHealth || e==hex::Effect::StructureHealth || e==hex::Effect::Fortify ||
               e==hex::Effect::Allowance) {
                commands.push_back({h,p.lastSequence+1,hex::Operation::Pick,p.queue.front().id,p.offer.version,i});
                break;
            }
            if(i+1==p.offer.choices.size() && p.rerolls)
                commands.push_back({h,p.lastSequence+1,hex::Operation::Reroll,p.queue.front().id,p.offer.version});
        }
    }
}
