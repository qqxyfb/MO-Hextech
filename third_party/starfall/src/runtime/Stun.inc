// Timed action locks are independent of EMP, team membership and forced movement.
namespace Stun {
std::map<DWORD,GrantTime> timers;
int remaining(const AbstractClass* unit) {
    if(!unit || timers.empty()) return 0;
    auto it=timers.find(unit->UniqueID);
    return it==timers.end()?0:it->second.remaining(Unsorted::CurrentFrame);
}
void wake(TechnoClass* unit) {
    if(alive(unit) && unit->IsOnMap && !unit->InLimbo && !unit->Transporter &&
       unit->CurrentMission==Mission::Sleep && !ForceMove::locked(unit) && !empLocked(unit))
        unit->ForceMission(Mission::Guard);
}
void tick() {
    for(auto it=timers.begin();it!=timers.end();) {
        if(it->second.remaining(Unsorted::CurrentFrame)) {++it;continue;}
        TargetClass ref;
        ref.m_RTTI=static_cast<unsigned char>(AbstractType::Abstract);
        ref.m_ID=it->first;
        it=timers.erase(it);
        wake(ref.As_Techno());
    }
}
}
bool actionLocked(const AbstractClass* unit) {
    return Stasis::frozen(unit) || empLocked(unit) || Stun::remaining(unit)>0;
}
