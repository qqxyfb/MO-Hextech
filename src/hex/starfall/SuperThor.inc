#include <Syringe.h>

// Super Thor (HX_EU_ARM_24) passenger boarding and Siegfried open-bay firing.
// All decisions use synchronized world state and per-seat card ownership only,
// so single-player and multiplayer resolve identically without touching shared
// SIEG or SiegfriedCannon definitions for non-holders.

using ThorJet=JumpjetLocomotionClass;
static_assert(ThorJet::Grounded==0 && ThorJet::Hovering==2 && ThorJet::Cruising==3);
static_assert(offsetof(TechnoTypeClass,BalloonHover)==0xD6A);
static ThorJet* thorMotor(UnitClass* u) {
    return u->Locomotor?locomotion_cast<ThorJet*>(u->Locomotor):nullptr;
}
static bool thorGrounded(UnitClass* u) {
    auto* jet=thorMotor(u);
    return jet && jet->State==ThorJet::Grounded && !u->IsInAir();
}
static bool thorCanLand(FootClass* u) {
    auto* c=u->GetCell();
    if(!c || c->ContainsBridge() || c->GetBuilding() || c->GetTerrain(false) ||
       (c->Jumpjet && c->Jumpjet!=u)) return false;
    for(auto* other=c->GetContent();other;other=other->NextObject)
        if(other!=u && other->IsAlive && !other->InLimbo &&
           (other->AbstractFlags&AbstractFlags::Techno)!=AbstractFlags::None) return false;
    return c->IsClearToMove(SpeedType::Track,true,true,-1,MovementZone::Normal,-1,false);
}

// Querying a cursor/hotkey must never write simulation state. Only the engine's
// synchronized Deploy event or a synchronized Unload order commits the action.
static bool superThorDeploy(UnitClass* u,bool execute) {
    if(!execute) return true;
    auto* jet=thorMotor(u);
    if(!jet || frozen(u) || u->Deactivated || u->IsUnderEMP() || u->Transporter || jet->Is_Piggybacking()) return true;
    auto& until=gUnitMods[u->UniqueID].thorLandUntil;
    const auto now=gDriver->current().frame();
    const auto order=hex::runtime::thorDeploy(jet->State,u->IsInAir(),u->Passengers.NumPassengers,
        u->CurrentMission==Mission::Unload || u->QueuedMission==Mission::Unload ||
        (until>now && jet->State!=ThorJet::Grounded));
    if(order==hex::runtime::ThorDeploy::Unload) return false; // native transport, including exit search
    if(order!=hex::runtime::ThorDeploy::Land || !thorCanLand(u)) return true;
    auto* cell=u->GetCell();
    until=now+5*hex::TicksPerSecond;
    u->SetTarget(nullptr);
    u->SetDestination(nullptr,true);
    u->Locomotor->Stop_Moving();
    u->ForceMission(Mission::Guard);
    // Move_To wakes even a stationary JumpJet. Its normal arrival code owns
    // centering, the occupation bits, descent and subsequent takeoff.
    u->Locomotor->Move_To(cell->GetCoords());
    return true;
}

static bool thorAirborne(UnitClass* u) {
    return gState==State::Active && u && u->Type && std::string_view(u->Type->ID)==kCloneSThor &&
        !thorGrounded(u);
}
// The native D filter and self cursor reject an empty transport. Leave all
// other types and grounded naval/terrain checks on their original paths.
DEFINE_HOOK(0x700E67,HX_ThorAirDeploy,6) {
    return thorAirborne(R->ESI<UnitClass*>())?0x7010C1:0;
}
DEFINE_HOOK(0x740015,HX_ThorSelfDeploy,6) {
    return thorAirborne(R->ESI<UnitClass*>())?0x7400FA:0; // set Self_Deploy before native validation
}

// At both arrival paths ESI is the complete JumpJet and EAX is its type.
// Emulate BalloonHover only for this arrival, never mutate a shared type.
static bool thorHoldAltitude(ThorJet* jet,TechnoTypeClass* type) {
    if(gState!=State::Active || !gDriver || !type || std::string_view(type->ID)!=kCloneSThor) return false;
    auto* u=jet->LinkedTo;
    if(!u) return false;
    auto it=gUnitMods.find(u->UniqueID);
    return it==gUnitMods.end() || it->second.thorLandUntil<=gDriver->current().frame() || !thorCanLand(u);
}
DEFINE_HOOK(0x54BE6D,HX_ThorHoverArrival,6) {
    if(!thorHoldAltitude(R->ESI<ThorJet*>(),R->EAX<TechnoTypeClass*>())) return 0;
    R->ECX((R->ECX() & 0xFFFFFF00u) | 1u);
    return 0x54BE73;
}
DEFINE_HOOK(0x54C0EB,HX_ThorCruiseArrival,6) {
    if(!thorHoldAltitude(R->ESI<ThorJet*>(),R->EAX<TechnoTypeClass*>())) return 0;
    R->EAX((R->EAX() & 0xFFFFFF00u) | 1u);
    return 0x54C0F1;
}

static int superThorUsedSize(const TechnoClass* host) {
    int used=0,left=std::min(std::max(host->Passengers.NumPassengers,0),64);
    for(auto* p=host->Passengers.FirstPassenger;p && left-- > 0;p=static_cast<FootClass*>(p->NextObject)) {
        if(p->GetTechnoType()) used+=int(p->GetTechnoType()->Size);
    }
    return used;
}

static bool superThorSiegfriedPair(TechnoClass* host, TechnoClass* passenger) {
    if(!usable(host) || !usable(passenger)) return false;
    if(host->WhatAmI()!=AbstractType::Unit || passenger->WhatAmI()!=AbstractType::Infantry) return false;
    if(!host->Owner || passenger->Owner!=host->Owner || host->Transporter || passenger->Transporter) return false;
    const auto* hType=host->GetTechnoType();
    const auto* pType=passenger->GetTechnoType();
    if(!hType || !pType || std::string_view(hType->ID)!=kCloneSThor ||
       std::string_view(pType->ID)!=hex::runtime::kSiegfriedModel) return false;
    if(gState!=State::Active || !alliedFor(host->Owner).has("HX_EU_ARM_24")) return false;
    if(!thorGrounded(static_cast<UnitClass*>(host))) return false;
    return hex::runtime::superThorCapacityAllows(superThorUsedSize(host),int(pType->Size),
        hType->Passengers,int(hType->SizeLimit));
}

using SuperThorReceiveFn=RadioCommand(__thiscall*)(UnitClass*,TechnoClass*,RadioCommand,AbstractClass*&);
static SuperThorReceiveFn nativeSuperThorReceive=nullptr;

static RadioCommand __fastcall receiveSuperThor(UnitClass* host,void*,TechnoClass* sender,
    RadioCommand cmd,AbstractClass*& data) {
    if((cmd==RadioCommand::QueryCanEnter || cmd==RadioCommand::RequestLoading) && thorAirborne(host))
        return RadioCommand::AnswerNegative;
    const RadioCommand result=nativeSuperThorReceive
        ?nativeSuperThorReceive(host,sender,cmd,data):RadioCommand::AnswerInvalid;
    if(result==RadioCommand::AnswerPositive) return result;
    if(cmd!=RadioCommand::QueryCanEnter && cmd!=RadioCommand::RequestLoading) return result;
    // Only a grounded carrier may relax the native SIEG boarding check.
    return superThorSiegfriedPair(host,sender)?RadioCommand::AnswerPositive:result;
}

static void installSuperThorHooks() {
    if(nativeSuperThorReceive) return;
    auto* slot=reinterpret_cast<SuperThorReceiveFn*>(UnitClass::AbsVTable+101*4);
    DWORD protection;
    if(!VirtualProtect(slot,sizeof(*slot),PAGE_READWRITE,&protection)) {log("SuperThor ReceiveCommand hook unavailable");return;}
    nativeSuperThorReceive=*slot;
    *slot=reinterpret_cast<SuperThorReceiveFn>(&receiveSuperThor);
    VirtualProtect(slot,sizeof(*slot),protection,&protection);
}

static void processSuperThorBoarding() {
    if(gState!=State::Active || !gDriver || !gCatalog) return;
    // TechnoClass::Array index order is synchronized across multiplayer peers.
    for(auto* u:TechnoClass::Array) {
        if(!usable(u) || u->WhatAmI()!=AbstractType::Infantry || u->Transporter) continue;
        if(u->CurrentMission!=Mission::Enter) continue;
        auto* passenger=static_cast<FootClass*>(u);
        const auto* pType=u->GetTechnoType();
        if(std::string_view(pType->ID)!=hex::runtime::kSiegfriedModel) continue;
        if(!u->Owner || !alliedFor(u->Owner).has("HX_EU_ARM_24")) continue;
        AbstractClass* targetObj=passenger->Destination?passenger->Destination:u->Target;
        if(!targetObj || targetObj->WhatAmI()!=AbstractType::Unit) continue;
        auto* target=static_cast<TechnoClass*>(targetObj);
        if(!superThorSiegfriedPair(target,u)) continue;
        if(!around(u->GetMapCoords(),target->GetMapCoords(),2)) continue;
        auto* footHost=static_cast<FootClass*>(target);
        // Same sequence as native InfantryClass boarding (0x51A3FC..0x51A478),
        // which also runs FootClass::EnterAsPassenger via vtable +0x394.
        u->SetArchiveTarget(nullptr);
        u->SetCurrentWeaponStage(0);
        if(!u->Limbo()) continue;
        if(target->GetTechnoType()->OpenTopped) footHost->EnteredOpenTopped(u);
        u->Transporter=target;
        footHost->EnterAsPassenger(passenger);
        u->Undiscover();
        u->CurrentMission=Mission::Guard;
        if(traceEnabled) log("SuperThor boarded SIEG seat="+std::to_string(seatOf(u->Owner))+
            " uid="+std::to_string(u->UniqueID));
    }
}

// Native CanFire checks WeaponType::FireInTransport at 0x6FC587 only when the
// firing unit is InOpenToppedTransport (0x6FC57D). Single site for card-scoped
// FireInTransport=no exceptions: Siegfried on HXSTHOR, and abducted passengers
// with matching owner inside a card-holder's RAVA. Never stack a second hook here.
DEFINE_HOOK(0x6FC587,HX_SuperThorFireInTransport,6) {
    auto* weapon=R->EDI<WeaponTypeClass*>();
    auto* unit=R->ESI<TechnoClass*>();
    DWORD allow=(weapon && weapon->FireInTransport)?1u:0u;
    if(!allow && unit && unit->InOpenToppedTransport && unit->Transporter &&
       unit->Owner && unit->Transporter->Owner==unit->Owner &&
       unit->GetTechnoType() && unit->Transporter->GetTechnoType()) {
        const bool active=gState==State::Active;
        const bool holder=active && alliedFor(unit->Owner).has("HX_EU_ARM_24") &&
            alliedFor(unit->Transporter->Owner).has("HX_EU_ARM_24");
        if(hex::runtime::superThorSiegfriedOpenFire(active,holder,true,
            unit->GetTechnoType()->ID,unit->Transporter->GetTechnoType()->ID))
            allow=1u;
        if(!allow && drakuvPassengerOpenFire(unit)) allow=1u;
    }
    R->ECX((R->ECX() & 0xFFFFFF00u) | allow);
    return 0x6FC58D;
}
