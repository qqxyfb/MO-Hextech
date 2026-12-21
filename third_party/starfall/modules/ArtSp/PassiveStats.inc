namespace StatusHUD {
GrantTime timer(DWORD uid,const string& id) {
    auto u=warheadGrants.find(uid);
    if(u!=warheadGrants.end()) {
        auto it=u->second.skills.find(id);
        if(it!=u->second.skills.end()) return it->second;
    }
    return {0,-1};
}
std::optional<int> readStat(int uid,void* raw,const string& id,HealthFormula::Stat stat,bool other) {
    using Stat=HealthFormula::Stat;
    auto unit=static_cast<TechnoClass*>(raw);
    if(other && (!unit || !ownsPassive(unit,id,GrantRead::Snapshot))) return 0;
    switch(stat) {
    case Stat::Stacks: return heldUnitStacks(unit,id,GrantRead::Snapshot);
    case Stat::Duration: return timer(uid,id).duration;
    case Stat::RemainingDuration: return timer(uid,id).remaining(Unsorted::CurrentFrame);
    case Stat::Cooldown:
        if(auto it=skills.find(id);it!=skills.end()) return it->second.cooldown;
        return {};
    case Stat::Triggers:
        if(auto it=triggerTotals.find(uid);it!=triggerTotals.end())
            if(auto p=it->second.find(id);p!=it->second.end()) return int(p->second);
        return 0;
    default:
        if(auto it=counts.find(uid);it!=counts.end()) {
            if(auto p=it->second.find(id);p!=it->second.end()) {
                if(stat==Stat::Count) return p->second.count;
                const unsigned now=Unsorted::CurrentFrame;
                return p->second.next>now?int(p->second.next-now):0;
            }
        }
        return 0;
    }
}
HealthFormula::PassiveContext context(TechnoClass* unit,const string& id) {
    return {&id,unit,readStat};
}
}
