// All references to game objects expire at scenario teardown. Stable IDs
// identify cargo and licenses across production, capture and destruction.
struct Model { const char* id; const char* name; int side; const char* country; };
constexpr Model roster[]={
#include "UnitRoster.inc"
};
// The infiltration rewards are shared across the three countries of each side.
constexpr Model infiltration[]={
    {"QUICK","跃迁载具",0,""},{"LIONH","狮心王轰炸机",0,""},
    {"CHRP","超时空监狱",0,""},{"AHVYBOT2","未来坦克阿尔法",0,""},
    {"GRUMBLE","轰鸣防空导弹",1,""},{"MAMM","天启坦克",1,""},
    {"SYCKLE","镰刃摩托车",1,""},{"IDRAG","铁龙坦克",1,""},
    {"TRACTOR","清道夫坦克",2,""},{"WORMQ","虫群女王",2,""},
    {"SEIZER","恶灵摄魂师",2,""},{"SALA","火蜥蜴空中战舰",2,""},
    {"PHNT","幻光多管火箭炮",3,""},{"SEITAAD","塞泰龙弩炮",3,""},
    {"ARCH","恐龟突击炮",3,""},{"RAMW","公羊",3,""}
};
struct Box { CellStruct cell; int cash; std::string model; };
struct Pulse {
    CellStruct cell;
    hex::Frame start,end;
    hex::Effect effect;
    std::string label;
};
struct Campaign {
    std::vector<Pulse> pulses;
    std::array<std::map<hex::Key,hex::runtime::Cargo>,8> cargo;
    std::map<std::uint64_t,hex::runtime::Cycle> cycles;
    std::map<std::string,const Model*> models;
    std::vector<TechnoTypeClass*> supply;
    std::array<std::vector<TechnoTypeClass*>,4> trialSides;
    std::vector<hex::Event> pending;
    std::vector<Box> boxes;
    std::array<std::vector<std::string>,8> available;
    std::array<std::string,8> trialId,reverseId;
    std::array<int,8> quota{};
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
    for(const auto& item:infiltration) {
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
            if(!power->IsPresent || power->IsOneTime || power->Type->ManualControl || power->Type->RechargeTime<=0) {
                state.cycles.erase((std::uint64_t(h)<<32)|unsigned(idx)); continue;
            }
            auto& timer=power->RechargeTimer;
            const int left=timer.GetTimeLeft();
            auto& cycle=state.cycles[(std::uint64_t(h)<<32)|unsigned(idx)];
            const int baseBP=hex::runtime::majorPower(power->Type->ID)?sw.superCooldownBP:sw.cooldownBP;
            const auto pw=gDriver->current().queryPower(seat,power->Type->ID);
            const int bp=int(std::int64_t(baseBP)*pw.cooldownBP/10000);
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
static bool cardLicense(int seat,TechnoTypeClass* t) {
    const auto& state=gameCards;
    const auto id=std::string_view(t->ID);
    if(t->TechLevel<0) return false;
    if(seat>=0 && seat<int(gHouses.size()) && gDriver && gDriver->current().unlocks(hex::House(seat), t->ID)) return true;
    if(seat>=0 && seat<int(gHouses.size()) && seat<8) {
        if(std::string_view(state.trialId[seat])==id) return true;
        if(state.quota[seat]>0 && state.reverseId[seat]==id) {
            // Native prerequisites still apply to extra copies after the license runs out.
            int queued=0;
            for(auto* f:FactoryClass::Array)
                if(f && f->Owner==gHouses[seat]) queued+=f->CountTotal(t);
            return queued<state.quota[seat];
        }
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
static void collectExtra(int seat,hex::Frame frame,hex::Facts& f) {
    if(seat<0 || seat>=int(gHouses.size()) || seat>=8) return;
    auto* owner=gHouses[seat];
    auto& st=gameCards;
    if(st.sampled[seat]) f.income=std::clamp<std::int64_t>(f.balance-st.cash[seat]+
        std::int64_t(owner->CreditsSpent)-st.spent[seat],0,INT_MAX);
    auto& cargo=st.cargo[seat];
    std::set<hex::Key> seen;
    for(auto* u:UnitClass::Array) {
        if(!u || !u->Type || !u->IsAlive || u->Health<=0 || u->Owner!=owner ||
           !u->Type->Harvester || u->Type->Storage<=0) continue;
        seen.insert(u->UniqueID);
        const auto drop=cargo[u->UniqueID].observe(u->UniqueID,
            std::max(0,u->Tiberium.GetTotalValue()),u->Tiberium.GetTotalAmount()+0.001f>=u->Type->Storage);
        if(drop.baseValue>0) {
            f.unloads.push_back(drop);
            log("unload house="+std::to_string(seat)+" miner="+std::to_string(drop.miner)+" base="+std::to_string(drop.baseValue)+
                " full="+std::to_string(drop.full)+" load="+std::to_string(drop.loadValue));
        }
    }
    for(auto it=cargo.begin();it!=cargo.end();)
        if(!seen.count(it->first)) it=cargo.erase(it); else ++it;
    // Only a prismatic hand can use trial and mirror facts.
    const auto& p=gDriver->current().view(hex::House(seat));
    if(p.queue.empty() || p.queue.front().rarity!=hex::Rarity::Prismatic) {
        st.needOptions[seat]=true;
        return;
    }
    if(st.needOptions[seat] || frame%15==0 || (seat==int(gLocal) && gPanel.pending)) {
        st.available[seat].clear();
        const int side=owner->Type?owner->Type->SideIndex:-1;
        if(side>=0 && side<4) for(auto* t:st.trialSides[side])
            if(t->TechLevel>=0 && st.trialId[seat]!=t->ID && !(st.quota[seat]>0 && st.reverseId[seat]==t->ID) &&
               owner->CanBuild(t,false,false)==CanBuildResult::Unbuildable) st.available[seat].emplace_back(t->ID);
        st.needOptions[seat]=false;
    }
    f.t4Options=st.available[seat];
    for(unsigned other=0;other<gHouses.size();++other) {
        if(other==unsigned(seat) || !gFrameFacts[other].active) continue;
        for(const auto& grant:gDriver->current().view(other).grants) f.copyable.push_back(grant.card);
    }
    for(unsigned other=0;other<gHouses.size();++other) {
        if(other==unsigned(seat) || !gFrameFacts[other].active || owner->IsAlliedWith(gHouses[other])) continue;
        for(const auto& grant:gDriver->current().view(other).grants) f.mirrorable.push_back(grant.card);
    }
}
