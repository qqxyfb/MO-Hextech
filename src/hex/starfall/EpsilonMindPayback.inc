// HX_E_MIND_12: share direct enemy damage across controlled nodes. Snapshots are
// taken before native damage; payment runs at the post-powers safe point.
static int mindShieldValue(TechnoClass* u) {
    if(!u) return 0;
    const auto it=gUnitMods.find(u->UniqueID);
    if(it==gUnitMods.end()) return 0;
    const auto& m=it->second;
    return std::max(0,m.shield)+m.foehn.shields.total()+m.epsilon.shields.total();
}
static int mindEffectivePoints(TechnoClass* u) {
    if(!u) return 0;
    return std::max(0,UnitHealth::current(u))+mindShieldValue(u);
}
static bool mindPeriodicCaller(unsigned long site) {
    switch(site) {
    case 0x4DA62F: // RadSite DoT
    case 0x44035E: // Building delayed/periodic timer
    case 0x471B0A: // Mind-control overload self damage
    case 0x62C309: // Gas particle tick
    case 0x62CE09: // Flame particle tick
    case 0x629D41: // Parasite tick 1
    case 0x62A24D: // Parasite tick 2
    case 0x48281D: // Building flame tick 1
    case 0x482C92: // Building flame tick 2
        return true;
    default: return false;
    }
}
static bool mindPaybackInputAllowed(TechnoClass* to,WarheadTypeClass* wh,TechnoClass* attacker,HouseClass* srcHouse,unsigned long caller) {
    if(gMindPaybackDepth>0 || gMindPeriodicDepth>0) return false;
    if(!usable(to) || !to->Owner || !to->CaptureManager || to->CaptureManager->NumControlNodes()<=0) return false;
    const int h=seatOf(to->Owner);
    if(h<0 || !alliedSeats[h].has("HX_E_MIND_12")) return false;
    auto* source=srcHouse?srcHouse:(attacker?attacker->Owner:nullptr);
    if(!source || source==to->Owner || seatOf(source)<0) return false;
    if(source->IsAlliedWith(to->Owner) || to->Owner->IsAlliedWith(source)) return false;
    if(mindPeriodicCaller(caller)) return false;
    if(wh) {
        if(wh->Radiation || wh->Poison || wh->Parasite || wh->Temporal || wh->MindControl) return false;
        const auto rules=RulesClass::Instance;
        if(rules && (wh==rules->RadSiteWarhead || wh==rules->FlameDamage || wh==rules->FlameDamage2)) return false;
        const std::string_view id=wh->ID;
        // Zero-damage AttachEffect emitter pulses are not direct damage.
        if(id=="StealthGeneratorWH" || id=="StealthHazequadWH") return false;
    }
    return true;
}
static void recordMindPaybackInput(TechnoClass* to,unsigned long key,WarheadTypeClass* wh,TechnoClass* attacker,HouseClass* srcHouse,unsigned long caller) {
    if(!key) return;
    mindSnapshots.erase(key);
    if(!mindPaybackInputAllowed(to,wh,attacker,srcHouse,caller)) return;
    auto* source=srcHouse?srcHouse:(attacker?attacker->Owner:nullptr);
    MindPaySnapshot snap;
    snap.victim=to;snap.controller=to->UniqueID;snap.source=attacker?attacker->UniqueID:0;
    snap.srcSeat=seatOf(source);snap.before=mindEffectivePoints(to);
    for(auto* node:to->CaptureManager->ControlNodes)
        if(node && node->Unit && usable(node->Unit)) snap.nodes.push_back(node->Unit->UniqueID);
    std::sort(snap.nodes.begin(),snap.nodes.end());
    snap.nodes.erase(std::unique(snap.nodes.begin(),snap.nodes.end()),snap.nodes.end());
    if(snap.nodes.empty()) return;
    mindSnapshots.emplace(key,std::move(snap));
}
static void finishMindPaybackInput(unsigned long key) {
    if(!key) return;
    auto it=mindSnapshots.find(key);
    if(it==mindSnapshots.end()) return;
    MindPaySnapshot snap=std::move(it->second);
    mindSnapshots.erase(it);
    if(!snap.victim) return;
    const int after=mindEffectivePoints(snap.victim);
    const int taken=std::max(0,snap.before-after);
    if(taken<=0) return;
    mindPayJobs.push_back({snap.controller,snap.source,snap.srcSeat,taken,std::move(snap.nodes)});
}
static void clearCardStillSource(TechnoClass* u) {
    if(!u) return;
    const auto it=gUnitMods.find(u->UniqueID);
    if(it!=gUnitMods.end()) {
        it->second.epsilon.stillCloak=false;it->second.epsilon.stillClock.reset();
        it->second.epsilon.stillPosValid=false;
    }
}
static void resolveMindPaybackJobs() {
    mindSnapshots.clear(); // ReceiveDamage is synchronous; none may span frames.
    if(mindPayJobs.empty()) return;
    auto jobs=std::move(mindPayJobs);
    mindPayJobs.clear();
    auto* wh=WarheadTypeClass::Find(kMindPaybackWH);
    if(!wh || !gDriver) return;
    MindPaybackScope depth;
    const int percent=std::clamp(ep("HX_E_MIND_12").v1,0,100);
    for(const auto& job:jobs) {
        int pool=int(std::int64_t(job.amount)*percent/100);
        if(pool<=0 || job.nodes.empty()) continue;
        auto* source=job.srcSeat>=0 && job.srcSeat<int(gHouses.size())?gHouses[job.srcSeat]:nullptr;
        auto* attacker=job.source?findLive(job.source):nullptr;
        if(attacker && attacker->Owner!=source) attacker=nullptr;
        std::vector<hex::Key> current=job.nodes; // Initial N includes nodes alive on hit.
        for(int wave=0;wave<=int(job.nodes.size()) && pool>0 && !current.empty();++wave) {
            const auto shares=hex::epsilon::mindShares(pool,current.size());
            std::vector<int> absorbed(current.size(),0);
            std::vector<bool> died(current.size(),false);
            std::vector<hex::Key> survivors;
            for(size_t i=0;i<current.size();++i) {
                auto* node=findLive(current[i]);
                if(!node) {died[i]=true;continue;}
                const int before=mindEffectivePoints(node);
                int amount=shares[i];
                const auto pos=node->GetCenterCoords();
                if(amount>0) node->ReceiveDamage(&amount,0,wh,attacker,false,false,source);
                auto* afterNode=findLive(current[i]);
                const int after=afterNode?mindEffectivePoints(afterNode):0;
                absorbed[i]=std::clamp(before-after,0,before);
                if(absorbed[i]>0) {
                    cardFlashAt(pos,"YURICNTL",30,current[i]);
                    if(afterNode) gUnitMods[current[i]].mindPayMarkUntil=gDriver->current().frame()+30;
                }
                died[i]=afterNode==nullptr;
                if(afterNode) survivors.push_back(current[i]);
            }
            const int nextPool=hex::epsilon::mindUnabsorbed(shares,absorbed,died);
            pool=nextPool;
            current=std::move(survivors);
        }
        if(pool>0) if(auto* controller=findLive(job.controller)) {
            int remaining=pool;
            const auto pos=controller->GetCenterCoords();
            const int before=mindEffectivePoints(controller);
            controller->ReceiveDamage(&remaining,0,wh,attacker,false,false,source);
            if(hex::runtime::sufferedLoss(before,mindEffectivePoints(findLive(job.controller))))
                cardFlashAt(pos,"YURICNTL",36,job.controller);
        }
    }
}
