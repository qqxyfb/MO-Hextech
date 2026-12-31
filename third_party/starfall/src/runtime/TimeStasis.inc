// Freeze the logic call only. The object stays registered for rendering,
// references, damage and normal cleanup. The passive's own expiry still runs.
bool TimeStasis::any() {return !Stasis::active.empty();}
bool TimeStasis::frozen(unsigned long id) {
    return !Stasis::active.empty() && Stasis::active.contains(id);
}
namespace { namespace Stasis {
void pause(CDTimerClass& timer) {
    if(timer.InProgress() && timer.StartTime<Unsorted::CurrentFrame) ++timer.StartTime;
}
// Recharge belongs to the house. Multiple providers share one clock.
void pauseRecharge() {
    for(auto sw:rechargeCandidates) {
        if(!sw->Owner || !sw->Type || sw->IsReady || sw->IsSuspended || !sw->RechargeTimer.InProgress()) continue;
        bool online=false;
        for(auto b:sw->Owner->Buildings) {
            if(!alive(b) || !b->IsOnMap || b->InLimbo || !b->HasSuperWeapon(sw->Type->ArrayIndex) ||
                frozen(b) || b->BeingWarpedOut || b->Deactivated || b->IsUnderEMP() ||
                b->CurrentMission==Mission::Selling || b->CurrentMission==Mission::Construction ||
                (sw->Type->IsPowered && !b->IsPowerOnline())) continue;
            online=true;
            break;
        }
        if(!online) pause(sw->RechargeTimer);
    }
    rechargeCandidates.clear();
}
void pauseTimers(TechnoClass* unit) {
    pause(unit->RearmTimer);
    pause(unit->ReloadTimer);
    pause(unit->UpdateTimer);
    pause(unit->TargetingTimer);
    pause(unit->IdleActionTimer);
    pause(unit->UnloadTimer.ActionTimer);
    pause(unit->PrimaryFacing.RotationTimer);
    pause(unit->SecondaryFacing.RotationTimer);
    pause(unit->BarrelFacing.RotationTimer);
    if(auto* foot=abstract_cast<FootClass*>(unit)) {
        pause(foot->PathDelayTimer);
        pause(foot->BlockagePathTimer);
        if(foot->Locomotor)
            if(auto* jet=locomotion_cast<JumpjetLocomotionClass*>(foot->Locomotor))
                pause(jet->LocomotionFacing.RotationTimer);
    }
}
}}
DEFINE_HOOK(0x55B60E,SF_StasisLogic,5) {
    auto obj=R->ECX<ObjectClass*>();
    // The card shares only the logic skip. It must never enter the passive's
    // power, invulnerability, factory or superweapon suspension lists.
    const bool card=HexRuntime::timeStopActive();
    if(card || !Stasis::active.empty()) {
        if((obj->AbstractFlags & AbstractFlags::Techno)!=AbstractFlags::None) {
            auto unit=static_cast<TechnoClass*>(obj);
            if((Stasis::frozen(unit) || HexRuntime::timeStopped(unit)) &&
               alive(unit) && !unit->IsSinking && !unit->IsCrashing && !unit->TemporalTargetingMe) {
                Stasis::pauseTimers(unit);
                return 0x55B613;
            }
        } else if(obj->WhatAmI()==AbstractType::Anim) {
            auto owner=VisualScale::buildingAnimationOwner(static_cast<AnimClass*>(obj));
            if((Stasis::frozen(owner) || HexRuntime::timeStopped(owner)) && alive(owner)) return 0x55B613;
        }
    }
    if(ActSp::NestedOpenTopped::enabled) ActSp::NestedOpenTopped::sync(obj);
    return 0;
}
// Factories run in a separate logic list.
DEFINE_HOOK(0x55B67E,SF_StasisFactory,5) {
    if(Stasis::factories.empty() || Stasis::active.empty()) return 0;
    auto factory=R->ECX<FactoryClass*>();
    if(!Stasis::factories.contains(factory->UniqueID)) return 0;
    Stasis::pause(factory->Production.Timer);
    return 0x55B683;
}
// Answer the four rendering queries only. Never set BeingWarpedOut or
// TemporalTargetingMe, which belong to a real temporal attack.
DEFINE_HOOK_AGAIN(0x705E5F,SF_StasisVisual,6)
DEFINE_HOOK_AGAIN(0x706694,SF_StasisVisual,6)
DEFINE_HOOK_AGAIN(0x707006,SF_StasisVisual,6)
DEFINE_HOOK(0x73B25D,SF_StasisVisual,6) {
    if(!Stasis::frozen(R->ECX<TechnoClass*>())) return 0;
    R->AL(1);
    return R->Origin()+6;
}
DEFINE_HOOK(0x6FC033,SF_StasisSelectable,6) {
    return Stasis::immune(R->ESI<TechnoClass*>())?0x6FC03D:0;
}
DEFINE_HOOK(0x6FBFA3,SF_StasisSelect,6) {
    return Stasis::immune(R->ESI<TechnoClass*>())?0x6FC029:0;
}
DEFINE_HOOK(0x700731,SF_StasisTarget,6) {
    auto unit=R->ECX<TechnoClass*>();
    return UnitMount::mounted(unit) || Stasis::immune(unit)?0x700C26:0;
}
