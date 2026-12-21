namespace ActSp::NestedOpenTopped {
bool enabled=false;

// Only substitute the carrier for the native/Phobos eligibility check.
// Keep the actual passenger links intact for unloading, ownership and saves.
TechnoClass* outer(TechnoClass* carrier,bool forMount=false) {
    int remaining=TechnoClass::Array.Count;
    while(carrier && --remaining>=0) {
        if(!carrier->IsAlive || carrier->Health<=0 || !carrier->GetTechnoType()->OpenTopped ||
           carrier->IsSinking || carrier->IsCrashing || TimeStasis::frozen(carrier->UniqueID)) return nullptr;
        if(forMount && (carrier->CloakState!=CloakState::Uncloaked || carrier->Disguised)) return nullptr;
        if(!carrier->Transporter) return carrier->InLimbo || !carrier->IsOnMap ? nullptr : carrier;
        if(!carrier->InOpenToppedTransport || carrier->Deactivated) return nullptr;
        carrier=carrier->Transporter;
    }
    return nullptr;
}

// A limboed transport no longer moves its own passengers with it. Refresh
// their firing origin before their existing logic tick, regardless of tick order.
void sync(ObjectClass* obj) {
    if(!obj->InOpenToppedTransport || (obj->AbstractFlags & AbstractFlags::Techno)==AbstractFlags::None) return;
    auto passenger=static_cast<TechnoClass*>(obj);
    auto carrier=passenger->Transporter;
    if(!carrier || !carrier->Transporter) return;
    if(auto root=outer(carrier)) {
        for(auto unit=passenger;unit!=root;unit=unit->Transporter) {
            unit->Location=root->Location;
        }
    }
}
}

// B48 replaces the next check at 0x6FC5C7. Let it check the outer carrier.
DEFINE_HOOK(0x6FC5BD,ActSp_NestedOpenTopped_CanFire,6) {
    if(!ActSp::NestedOpenTopped::enabled) return 0;
    auto carrier=R->ESI<TechnoClass*>()->Transporter;
    if(!carrier || !carrier->Transporter) return 0;
    auto outer=ActSp::NestedOpenTopped::outer(carrier);
    if(!outer) return 0x6FC86A;
    R->EAX(outer);
    return 0x6FC5C3;
}
