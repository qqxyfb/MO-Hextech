#include <Syringe.h>

// Super Thor (HX_EU_ARM_24) passenger boarding and Siegfried open-bay firing.
// All decisions use synchronized world state and per-seat card ownership only,
// so single-player and multiplayer resolve identically without touching shared
// SIEG or SiegfriedCannon definitions for non-holders.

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
    return hex::runtime::superThorCapacityAllows(superThorUsedSize(host),int(pType->Size),
        hType->Passengers,int(hType->SizeLimit));
}

using SuperThorReceiveFn=RadioCommand(__thiscall*)(UnitClass*,TechnoClass*,RadioCommand,AbstractClass*&);
static SuperThorReceiveFn nativeSuperThorReceive=nullptr;

static RadioCommand __fastcall receiveSuperThor(UnitClass* host,void*,TechnoClass* sender,
    RadioCommand cmd,AbstractClass*& data) {
    const RadioCommand result=nativeSuperThorReceive
        ?nativeSuperThorReceive(host,sender,cmd,data):RadioCommand::AnswerInvalid;
    if(result==RadioCommand::AnswerPositive) return result;
    if(cmd!=RadioCommand::QueryCanEnter && cmd!=RadioCommand::RequestLoading) return result;
    // Native hover-boarding cells can reject a JumpJet carrier over buildings or
    // unreachable ground even though the passenger itself is legal. Answer OK so
    // Mission::Enter proceeds; boarding below still requires capacity/proximity.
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
