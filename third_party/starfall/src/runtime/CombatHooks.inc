// Select the body's conversion table after the native or Phobos status tint.
DEFINE_HOOK(0x7063E4,SF_PassiveTintShape,7) {
    R->EBX(bodyPalette(R->ESI<TechnoClass*>(),R->EBX<ConvertClass*>(),R->Stack<int>(0x80)));
    return 0;
}
// Ground vehicles composite their indexed hull, turret and barrel before this draw.
DEFINE_HOOK(0x73B2C3,SF_PassiveTintGroundVoxel,6) {
    if(passiveTints.empty() || R->Stack<int>(0x6C)) return 0;
    auto unit=R->ESI<UnitClass*>();
    if(!visibleTint(unit)) return 0;
    auto source=unit->GetDrawer();
    auto palette=bodyPalette(unit,source,0);
    if(palette!=source) R->EAX(palette->SelectPlainBlitter(R->EDI<BlitterFlags>()));
    return 0;
}
// Aircraft and building voxels have separate fresh and cached blit paths.
DEFINE_HOOK(0x70719C,SF_PassiveTintFreshVoxel,5) {
    R->ESI(bodyPalette(R->EBP<TechnoClass*>(),R->ESI<ConvertClass*>(),R->Stack<int>(0x160)));
    return 0;
}
DEFINE_HOOK(0x70750B,SF_PassiveTintVoxel,8) {
    R->EAX(bodyPalette(R->EDI<TechnoClass*>(),R->EAX<ConvertClass*>(),R->Stack<int>(0x78)));
    return 0;
}
// Building art can put most of its visible pixels in an active animation.
DEFINE_HOOK(0x4235D3,SF_PassiveTintBuildingAnim,6) {
    if(passiveTints.empty()) return 0;
    auto anim=R->ESI<AnimClass*>();
    if(auto building=VisualScale::buildingAnimationOwner(anim)) {
        auto source=R->Stack<ConvertClass*>(0x30);
        R->Stack<ConvertClass*>(0x30,bodyPalette(building,source,R->EBP<int>()));
    }
    return 0;
}
#include "../OrdnanceHooks.inc"
DEFINE_HOOK(0x466507,SF_ProjectileLaunchScale,6) {
    auto bullet=R->ECX<BulletClass*>();
    HexRuntime::onLaunch(bullet->UniqueID,bullet->Owner,bullet);
    HexRuntime::foehnProjectile(bullet);
    if(auto owner=bullet->Owner) {
        if(owner->Owner && ((ActSp::Decoys::enabled() && bullet->IsHoming()) || ActionSequence::warheadScripts.contains(bullet->WH) || ProjectileShield::configured || Piercing::enabled(bullet->Type) ||
           (bullet->Type->Inviso?EntityWalls::hasInvisoBlockers():EntityWalls::hasProjectileBlockers())))
            passiveBulletOwners[bullet->UniqueID]=owner->Owner->ArrayIndex;
        auto fixed=projectileBase.find(owner->UniqueID);
        auto state=projectileState.find(owner->UniqueID);
        double value=(fixed==projectileBase.end()?100:fixed->second)*(state==projectileState.end()?1.0:state->second);
        int percent=static_cast<int>(std::lround(std::clamp(value,1.0,static_cast<double>(INT_MAX))));
        if(percent!=100) {VisualScale::projectiles[bullet->UniqueID]=percent;return 0;}
    }
    VisualScale::projectiles.erase(bullet->UniqueID);
    return 0;
}
bool Piercing::allowed(WarheadTypeClass* wh,HouseClass* house,TechnoClass* u) {
    if(!wh || u->IsIronCurtained() || u->GetTechnoType()->Immune || immuneUnits.contains(u->UniqueID)) return false;
    bool allowed=warheadHouses.contains(wh)?warheadAllows(wh,house,u->Owner):
        (!house || !house->IsAlliedWith(u->Owner) || wh->AffectsAllies);
    return allowed && MapClass::GetTotalDamage(10000,wh,u->GetTechnoType()->Armor,0)!=0;
}
HouseClass* EntityWalls::firingHouse(BulletClass* bullet) {
    auto it=passiveBulletOwners.find(bullet->UniqueID);
    if(it!=passiveBulletOwners.end()) return HouseClass::Array.GetItemOrDefault(it->second);
    return bullet->Owner?bullet->Owner->Owner:nullptr;
}
DEFINE_HOOK(0x469BD4,SF_ExplosionBegin,8) {
    auto bullet=R->ESI<BulletClass*>();
    auto found=VisualScale::projectiles.find(bullet->UniqueID);
    if(found!=VisualScale::projectiles.end())
        explosionBatches[R->EBP()]={AnimClass::Array.Count,found->second};
    return 0;
}
DEFINE_HOOK(0x469D06,SF_ExplosionEnd,6) {
    finishExplosions(R->EBP());
    return 0;
}
// Bullet impacts can happen several frames after FireWeapon returns. Guard both
// exits of BulletClass::Detonate and keep an enclosing passive impact suppressed.
DEFINE_HOOK(0x4690BC,SF_ImpactEnter,5) {
    auto bullet=R->ECX<BulletClass*>();
    int houseHex=HexRuntime::beginFoehnImpact(bullet,R->EBP());
    if(houseHex>=0) passiveBulletOwners[bullet->UniqueID]=houseHex;
    auto scale=VisualScale::projectiles.find(bullet->UniqueID);
    const int spreadHex=HexRuntime::alliedSpread(bullet,scale==VisualScale::projectiles.end()?100:scale->second);
    HexRuntime::alliedBlast(bullet,R->Base<CoordStruct*>(8));
    HexRuntime::onDetonation(bullet->UniqueID,R->Base<CoordStruct*>(8));
    impactCenters.emplace_back(R->EBP(),*R->Base<CoordStruct*>(8));
    beginReapplyImpact(R->EBP(),bullet->WH);
    enterSpread(R->EBP(),bullet->WH,spreadHex);
    if(passiveBullets.contains(bullet->UniqueID)) passiveDetonations.insert(R->EBP());
    return 0;
}
DEFINE_HOOK(0x469211,SF_BulletGrantPassives,6) {
    auto bullet=R->ESI<BulletClass*>();
    bool scripted=ActionSequence::warheadScripts.contains(bullet->WH);
    bool grants=grantRules.contains(bullet->WH);
    if(!scripted && !grants) return 0;
    auto at=R->Base<CoordStruct*>(8);
    auto house=bullet->Owner?bullet->Owner->Owner:nullptr;
    if(!house) if(auto owner=passiveBulletOwners.find(bullet->UniqueID);owner!=passiveBulletOwners.end()) {
        auto index=owner->second;
        if(index>=0 && index<HouseClass::Array.Count) house=HouseClass::Array.Items[index];
    }
    if(scripted) warheadScriptImpacts.emplace(R->EBP(),WarheadScriptImpact{bullet->WH,*at,house,bullet->Health});
    if(!grants) return 0;
    bulletGrantImpacts[R->EBP()]={bullet->WH,*at,house};
    deliverWarheadGrants(bullet->WH,*at,house,bullet->Target,bullet->Owner);
    return 0;
}
// Suspend the outer radius before Phobos and the native area logic inspect it.
DEFINE_HOOK(0x489280,SF_AreaSpreadEnter,6) {
    if(HexRuntime::erasedSource(R->Stack<TechnoClass*>(4))) {
        if(auto dummy=WarheadTypeClass::Find("DummyWH")) {
            R->EDX(0);
            R->Stack<WarheadTypeClass*>(8,dummy);
        }
    }
    // Scripted projectiles and casterless queued effects retain their firing house.
    // Forward it to native area damage as well as passive grants, so ally and
    // owner filtering still works after the original killer has been removed.
    if(R->Stack<DWORD>(0)==0x469A88 && !R->Stack<TechnoClass*>(4)) {
        if(auto bullet=R->ESI<BulletClass*>())
            if(auto owner=passiveBulletOwners.find(bullet->UniqueID);owner!=passiveBulletOwners.end() &&
               owner->second>=0 && owner->second<HouseClass::Array.Count)
                R->Stack<HouseClass*>(0x10,HouseClass::Array.Items[owner->second]);
    }
    const bool bombArea=!bombImpacts.empty() && !bombImpacts.back().areaFrame;
    int amount=R->EDX<int>();
    void* replacement=nullptr;
    const int epsilon=HexRuntime::epsilonArea(R->Stack<HouseClass*>(0x10),R->ECX<CoordStruct*>(),
        R->Stack<WarheadTypeClass*>(8),bombArea?bombImpacts.back().bomb:nullptr,amount,replacement);
    if(replacement) R->Stack<WarheadTypeClass*>(8,static_cast<WarheadTypeClass*>(replacement));
    R->EDX(amount);
    if(!bombArea && epsilon!=100) {
        enterSpread(R->ESP()-sizeof(DWORD),R->Stack<WarheadTypeClass*>(8),epsilon);
        return 0;
    }
    if(bombArea) {
        auto& impact=bombImpacts.back();impact.areaFrame=R->ESP()-sizeof(DWORD);
        R->EDX(ordnanceDamage(R->EDX<int>(),impact.snapshot.firepower));
        if(impact.bomb) HexRuntime::ivanSplash(impact.bomb,R->ECX<CoordStruct*>(),
            R->Stack<WarheadTypeClass*>(8),R->EDX<int>());
        enterSpread(impact.areaFrame,R->Stack<WarheadTypeClass*>(8),impact.snapshot.scale*epsilon/100);
        return 0;
    }
    if(R->Stack<DWORD>(0)==0x6632CC) {
        enterSpread(R->ESP()-sizeof(DWORD),R->Stack<WarheadTypeClass*>(8),ordnanceScale(R->Stack<TechnoClass*>(4)));
        return 0;
    }
    if(!spreadScopes.empty() && (R->Stack<DWORD>(0)!=0x469A88 || R->EBP()!=spreadScopes.back().frame))
        enterSpread(R->ESP()-sizeof(DWORD),nullptr,100);
    return 0;
}
DEFINE_HOOK(0x48928C,SF_AreaGrantPassives,5) {
    auto wh=R->Base<WarheadTypeClass*>(0xC);
    // The original bullet-to-area call is part of the same detonation. Other
    // area calls (including nested hits at identical coordinates) are separate.
    bool bulletArea=!reapplyImpacts.empty() && reapplyImpacts.back().wh==wh &&
        reapplyImpacts.back().frame==R->Base<DWORD>(0) && R->Base<DWORD>(4)==0x469A88;
    impactCenters.emplace_back(R->EBP(),*R->ECX<CoordStruct*>());
    if(R->Base<DWORD>(4)!=0x469A88) HexRuntime::onDirectBlast(R->Base<TechnoClass*>(8),R->ECX<CoordStruct*>(),wh);
    if(!bulletArea) beginReapplyImpact(R->EBP(),wh);
    bool scripted=ActionSequence::warheadScripts.contains(wh);
    bool grants=grantRules.contains(wh) && wh->CellSpread>0;
    if(!scripted && !grants) return 0;
    auto firer=R->Base<TechnoClass*>(8);
    auto house=firer?firer->Owner:R->Base<HouseClass*>(0x14);
    auto at=R->ECX<CoordStruct*>();
    if(scripted) {
        auto frame=R->EBP();
        if(!house && !bombImpacts.empty() && bombImpacts.back().areaFrame==frame) {
            const auto& bomb=bombImpacts.back();
            house=bomb.bomb->OwnerHouse;
            auto index=bomb.snapshot.owner;
            if(!house && index>=0 && index<HouseClass::Array.Count) house=HouseClass::Array.Items[index];
        }
        if(R->Base<DWORD>(4)==0x469A88) {
            auto outer=warheadScriptImpacts.find(R->Base<DWORD>(0));
            if(outer!=warheadScriptImpacts.end() && outer->second.wh==wh) {
                frame=outer->first;
                if(!house) house=outer->second.house;
            }
        }
        warheadScriptImpacts.insert_or_assign(frame,WarheadScriptImpact{wh,*at,house,R->EDX<int>()});
    }
    if(!grants) return 0;
    auto parent=bulletGrantImpacts.find(R->Base<DWORD>(0));
    if(!house && bulletArea && parent!=bulletGrantImpacts.end() && parent->second.wh==wh) house=parent->second.source;
    if((grantRules.at(wh).stackOnReapply && !bulletArea) || parent==bulletGrantImpacts.end() || parent->second.wh!=wh ||
       parent->second.at!=*at || parent->second.source!=house) deliverWarheadGrants(wh,*at,house,nullptr,firer);
    return 0;
}
DEFINE_HOOK_AGAIN(0x489B3B,SF_AreaSpreadLeave,5)
DEFINE_HOOK_AGAIN(0x48A4DA,SF_AreaSpreadLeave,5)
DEFINE_HOOK(0x48A4AE,SF_AreaSpreadLeave,5) {
    auto frame=R->EBP();
    leaveImpactCenter(frame);endReapplyImpact(frame);leaveSpread(frame);
    finishWarheadScript(frame);
    return 0;
}
DEFINE_HOOK_AGAIN(0x46A2FB,SF_ImpactLeave,5)
DEFINE_HOOK(0x46A290,SF_ImpactLeave,5) {
    auto frame=R->EBP();
    leaveImpactCenter(frame);endReapplyImpact(frame);finishExplosions(frame);leaveSpread(frame);
    HexRuntime::endFoehnImpact(frame);
    bulletGrantImpacts.erase(frame);passiveDetonations.erase(frame);
    finishWarheadScript(frame);
    return 0;
}
DEFINE_HOOK(0x4665E9,SF_BulletDestroyed,10) {auto id=R->ESI<BulletClass*>()->UniqueID;HexRuntime::forgetProjectile(id);ActSp::Decoys::forgetBullet(R->ESI<BulletClass*>());Piercing::forget(id);ProjectileScript::forget(id);VisualScale::projectiles.erase(id);passiveBullets.erase(id);passiveBulletOwners.erase(id);return 0;}
// WeaponType::DecloakToFire is distinct from RevealOnFire. Follow the
// engine's "no decloak" branch only for this owner's upgraded pillbox.
DEFINE_HOOK(0x6FCA26,HX_CamoFire,6) {
    return HexRuntime::concealedFire(R->ESI<TechnoClass*>()) ? 0x6FCA5E : 0;
}

// Legacy HX_PhaseUnit (0x737D57) and HX_PhaseBuilding (0x44242A) early UnInit hooks removed:
// calling UnInit inside ReceiveDamage left outer callers dereferencing removed objects.
// Phase erasure now intercepts lethal damage before subtraction and uses native TemporalClass.

// Target-side Temporal::Update. Skip whole steps, never fabricate damage.
// Verified against Syringe.exe trampoline bytes (pushad/pushfd -> popfd/popa restores entry ESP,
// non-zero EAX jumps straight to target without executing overwritten instructions). Since this
// hook sits at Temporal::Update entry (0x71A760), skipping the whole function targets bare ret at
// 0x71AB0F; jumping to 0x71AB08 here would double-pop unpushed registers and corrupt ESP.
DEFINE_HOOK(0x71A760,HX_AuxiliaryStep,5) {
    return HexRuntime::skipAuxiliaryStep(R->ECX<void*>()) ? 0x71AB0F : 0;
}
DEFINE_HOOK(0x71AAD5,HX_AuxiliaryDone,5) {
    return HexRuntime::finishAuxiliary(R->ESI<void*>()) ? 0x71AB08 : 0;
}
DEFINE_HOOK(0x707B29,HX_AuxiliaryExpired,6) {
    HexRuntime::expireAuxiliary(R->ESI<void*>(),R->EBP<void*>());
    return 0;
}
DEFINE_HOOK(0x6F458D,HX_AuxiliaryRelease,6) {
    HexRuntime::expireAuxiliary(R->ESI<void*>(),nullptr);
    return 0;
}

// FireDeathWeapon(this, additionalDamage). Skip only the erased instance.
DEFINE_HOOK(0x70D690,HX_ErasedDeathWeapon,5) {
    auto source=R->ECX<TechnoClass*>();
    return HexRuntime::erasedSource(source) || HexRuntime::suppressNuclearReactorDeath(source) ? 0x70D732 : 0;
}

void queueDeath(TechnoClass* victim,TechnoClass* killer) {
    HexRuntime::onDestroyed(victim,killer);
    vector<string> deathSkills;
    if(victim && !HexRuntime::phaseErase(victim,killer) && interested(victim,"ondeath",&deathSkills) && reportedDeaths.insert(victim->UniqueID).second) {
        auto e=eventSnapshot("ondeath",victim,killer,killer,victim,0);
        e.snapshot=std::move(deathSkills);pending.push_back(std::move(e));
    }
    if(victim) stopAuraSources(victim->UniqueID);
}
DEFINE_HOOK(0x702E4E, SF_Kill, 6) {
    auto killer=R->EDI<TechnoClass*>(), victim=R->ESI<TechnoClass*>();
    HexRuntime::eagleKill(killer,victim);
    if(victim && victim->Health<=0) queueDeath(victim,killer);
    if(victim) capture("onkill",killer,victim,killer,victim,0);
    return 0;
}
// The engine has ruled out allied kills. Supply the rank-adjusted victim value
// to the shared entry of vanilla and Ares experience distribution.
DEFINE_HOOK(0x702E79,SF_KillExperience,6) {
    if((experienceState.empty() && UnitMount::links.empty()) || R->EBP<int>()<=0) return 0;
    const auto killer=R->EDI<TechnoClass*>();
    const auto factor=experienceState.find(killer->UniqueID);
    const auto link=UnitMount::links.find(killer->UniqueID);
    const bool shared=link!=UnitMount::links.end() && link->second.shareExperience;
    if(!shared && factor==experienceState.end()) return 0;
    const auto& rank=R->ESI<TechnoClass*>()->Veterancy;
    const int weight=rank.IsElite()?3:(rank.IsVeteran()?2:1);
    const auto points=static_cast<long long>(R->EBP<int>())*weight;
    const double multiplier=factor==experienceState.end()?1.0:factor->second;
    const int award=static_cast<int>(std::lround(std::min(static_cast<double>(INT_MAX),points*multiplier)));
    if(shared) {
        // Award before the native child Trainable check. Skip distribution only,
        // keeping the original killer and unscaled value for the score path.
        const auto& mount=link->second;
        auto parent=mount.parent;
        if(award>0 && alive(parent) && parent->Owner && parent->Owner==killer->Owner &&
           parent->GetTechnoType()->Trainable && RulesClass::Instance->VeteranRatio>0) {
            const int cost=parent->GetTechnoType()->GetActualCost(parent->Owner);
            if(cost>0) {
                // Match the engine rounding at rank boundaries.
                reinterpret_cast<void(__thiscall*)(VeterancyStruct*,int,int)>(0x74FF50)(&parent->Veterancy,cost,award);
                parent->MarkForRedraw();
                Mount::syncExperience(mount);
            }
        }
        R->EBP(static_cast<int>(points));
        return 0x702FF5;
    }
    unscaledKillScores[R->ESP()]=static_cast<int>(points);
    R->EBP(award);
    return 0x702E9D;
}
DEFINE_HOOK(0x702FF5,SF_RestoreKillScore,7) {
    auto original=unscaledKillScores.find(R->ESP());
    if(original!=unscaledKillScores.end()) {
        R->EBP(original->second);
        unscaledKillScores.erase(original);
    }
    return 0;
}
// Only full rearm passes through these exits. Burst cadence is calculated
// separately. The normal path already includes house, veteran and bunker rules.
DEFINE_HOOK(0x6FD1F1,SF_FullRearmFireRate,5) {
    R->EBP(adjustedRearmDelay(R->ESI<TechnoClass*>(),R->EBP<int>()));
    return 0;
}
DEFINE_HOOK(0x6FD1FA,SF_FixedRearmFireRate,6) {
    R->EAX(adjustedRearmDelay(R->ESI<TechnoClass*>(),R->EDI<WeaponTypeClass*>()->ROF));
    return 0x6FD200;
}
// InRange performs a separate calculation. EDI now holds the maximum in
// leptons, including native bonuses. MinimumRange is checked independently.
DEFINE_HOOK(0x6F72E3,SF_WeaponRangeCheck,6) {
    // EDI already includes AirRangeBonus, height and transport modifiers.
    // Use the same target and weapon as the native InRange call.
    auto* target=R->Base<AbstractClass*>(0xC);
    R->EDI(adjustedWeaponRange(R->ESI<TechnoClass*>(),R->EDI<int>(),
        R->Base<WeaponTypeClass*>(0x10),target && target->IsInAir()?1:0));
    return 0;
}

// BuildingClass::KickOutUnit, after successful infantry Unlimbo and
// before native rally orders. ESI is the factory, EDI the delivered foot.
DEFINE_HOOK_AGAIN(0x44441A,HX_BarracksExit,6)
DEFINE_HOOK_AGAIN(0x44459A,HX_BarracksExit,5)
DEFINE_HOOK_AGAIN(0x4448CE,HX_BarracksExit,6)
DEFINE_HOOK(0x444CA3,HX_BarracksExit,6) {
    HexRuntime::barracksExit(R->ESI<BuildingClass*>(),R->EDI<TechnoClass*>());
    return 0;
}

// UnitClass mouse-over returns before the normal attack event is formed.
// Only change the action for a tracked robot. No simulation writes here.
DEFINE_HOOK(0x73FD67,HX_GuidedCursor,5) {
    if(!HexRuntime::guidedBeacon(R->ESI<UnitClass*>(),R->EDI<ObjectClass*>())) return 0;
    R->EAX(static_cast<unsigned>(Action::Attack));
    return 0x73FD72;
}

// Native range test saved the firing unit at ESP+0xC before computing distance.
DEFINE_HOOK(0x6F737F,SF_FoehnMinimumRange,6) {
    auto* gun=R->EDX<WeaponTypeClass*>();
    R->ECX(HexRuntime::minimumRange(R->Stack<TechnoClass*>(0xC),gun->MinimumRange));
    return 0x6F7385;
}
// Legacy garrisons fire using the building as the engine shooter. Apply the
// current occupant's passive firepower after the native occupy damage bonus.
DEFINE_HOOK(0x6FE40B,SF_NativeGarrisonFirepower,6) {
    if(const auto occupant=nativeSupportedGarrisonShooter(R->ESI<TechnoClass*>())) {
        const auto stat=applied.find(occupant->UniqueID);
        const int damage=R->Stack<int>(0x2C);
        if(stat!=applied.end() && stat->second.active[1] && damage>0) {
            const double factor=stat->second.state[1]*(stat->second.percent[1]/100.0);
            const int scaled=static_cast<int>(std::clamp(damage*factor,0.0,double(INT_MAX)));
            R->EDI(scaled);
            R->Stack(0x2C,scaled);
        }
    }
    return 0;
}
// Aircraft attack missions also compare distance directly. Use the range of
// the resolved mount (including alternate aircraft weapons selected by Phobos).
DEFINE_HOOK(0x4180FF,SF_AircraftAttackRange,6) {
    auto plane=R->ESI<AircraftClass*>();
    if(!rangeBase.contains(plane->UniqueID) && !rangeState.contains(plane->UniqueID) &&
       !HexRuntime::hasWeaponRangeModifier(plane)) return 0;
    auto mount=R->EAX<WeaponStruct*>();
    if(!mount || !mount->WeaponType || !plane->Target) return 0;
    int slot=R->EBX<int>();
    if(slot<0 || slot>=TechnoTypeClass::MaxWeapons || plane->GetWeapon(slot)!=mount) {
        slot=plane->SelectWeapon(plane->Target);
        if(slot<0 || slot>=TechnoTypeClass::MaxWeapons || plane->GetWeapon(slot)!=mount) return 0;
    }
    R->EDI(mount->WeaponType);
    return plane->DistanceFrom(plane->Target)<plane->GetWeaponRange(slot)?0x418117:0x418131;
}
DEFINE_HOOK(0x418BAE,SF_AircraftAttackDelayRange,5) {
    R->EAX(adjustedWeaponRange(R->ESI<AircraftClass*>(),R->EAX<int>()));
    return 0;
}
#ifdef HEX_TEST_INPUT
static void logDamageLookup(bool elite,bool ok) {
    if(auto* f=std::fopen("HEXCore.log","a")) {
        std::fprintf(f,"HEXCore: CombatDamage elite=%d %s\n",elite,ok?"PASS":"FAIL");
        std::fclose(f);
    }
}
#endif

// CombatDamage(-1), ordinary two-slot branch. Native reads the same
// mount up to three times per slot. Keep the original sum/divide tail,
// including its no-weapon path. Never retain a mount across slot lookups.
DEFINE_HOOK(0x6F39F4,HX_CombatDamageSlots,6) {
    auto* unit=R->ESI<TechnoClass*>();
    if(!weaponRules.empty() || !volleyWeapons.empty() || !unit ||
       (*reinterpret_cast<const uintptr_t* const*>(unit))[0x3F8/4]!=0x70E140u ||
       !HexRuntime::canReuseMount(unit)) return 0;
    static_assert(offsetof(WeaponTypeClass,AmbientDamage)==0x98);
    static_assert(offsetof(WeaponTypeClass,Damage)==0xA4);
    // Validate the type lookup against the live getter before bypassing
    // its hook. Elite and regular lookups must qualify independently.
    static unsigned remaining[2]={100000,100000};
    static bool mismatch=false;
    if(mismatch) return 0;
    auto* type=unit->GetTechnoType();
    if(!type) return 0;
    const bool elite=unit->Veterancy.IsElite();
    auto& checks=remaining[elite];
    unsigned sum=0, count=0;
    for(int slot=0;slot<2;++slot) {
        auto* mount=elite?type->GetEliteWeapon(slot):nullptr;
        if(!mount || !mount->WeaponType) mount=type->GetWeapon(slot);
        if(!mount || (checks && mount!=unit->GetWeapon(slot))) {
            mismatch=true;
#ifdef HEX_TEST_INPUT
            logDamageLookup(elite,false);
#endif
            return 0;
        }
        if(auto* gun=mount->WeaponType) {
            sum+=unsigned(gun->Damage)+unsigned(gun->AmbientDamage);
            ++count;
        }
    }
    if(checks) {
        --checks;
#ifdef HEX_TEST_INPUT
        if(!checks) logDamageLookup(elite,true);
#endif
        return 0;
    }
    R->EDI(sum);
    R->EBX(count);
    return 0x6F3A70;
}

// Standard units, infantry, aircraft, and the base path used by buildings.
// EAX already contains the mount chosen by the engine (including elite FLH).
DEFINE_HOOK(0x70E190,SF_WeaponMount,5) {
    if(auto alt=HexRuntime::alliedMount(R->ESI<TechnoClass*>(),R->EDI<int>())) R->EAX(alt);
    if(!weaponRules.empty() || !volleyWeapons.empty()) applyMount(R,R->ESI<TechnoClass*>()->UniqueID,R->EDI<int>());
    return 0;
}
// Occupied/upgraded buildings also have paths that bypass the base getter.
// Preserve the building identity: ESI may hold an occupant at the epilogue.
DEFINE_HOOK(0x4526F0,SF_BuildingMountStart,6) {
    if(!weaponRules.empty() || !volleyWeapons.empty()) {
        auto id=R->ECX<BuildingClass*>()->UniqueID;
        int slot=R->Stack<int>(4);
        auto volley=volleyWeapons.find(id);
        if((slotRule(id,slot) && slotRule(id,slot)->replacement) ||
           (volley!=volleyWeapons.end() && volley->second.slot==slot && volley->second.replacement))
            buildingLookups[R->ESP()]={id,slot};
    }
    return 0;
}
DEFINE_HOOK_AGAIN(0x45278B,SF_BuildingMountEnd,7)
DEFINE_HOOK_AGAIN(0x4527AD,SF_BuildingMountEnd,7)
DEFINE_HOOK(0x4527BC,SF_BuildingMountEnd,7) {
    if(!buildingLookups.empty()) {
        auto it=buildingLookups.find(R->ESP()+16);
        if(it!=buildingLookups.end()) {
            applyMount(R,it->second.id,it->second.slot);buildingLookups.erase(it);
        }
    }
    return 0;
}
#ifdef HEX_TEST_INPUT
// Only abbreviate the base getter. Never reuse a target, score or weapon
// pointer across calls. A changed engine or an alternate getter opts out.
static unsigned combatBytes(uintptr_t address,int size) {
    unsigned hash=2166136261u;
    auto bytes=reinterpret_cast<const unsigned char*>(address);
    for(int i=0;i<size;++i) hash=(hash^bytes[i])*16777619u;
    return hash;
}
static WeaponStruct* ordinaryMount(TechnoClass* unit,int slot,bool selecting) {
    if(!HexRuntime::experimentalThreat || unsigned(slot)>1 || !unit || !weaponRules.empty() || !volleyWeapons.empty() ||
       !HexRuntime::canReuseMount(unit) || unit->Transporter) return nullptr;
    const auto vt=*reinterpret_cast<const uintptr_t* const*>(unit);
    if(vt[0x3F8/4]!=0x70E140u) return nullptr;
    static const bool getter=combatBytes(0x70E140,80)==0xca5e70c5u &&
        combatBytes(0x750010,24)==0x55dc1300u;
    static const bool selector=combatBytes(0x6F3335,112)==0xb95125ffu &&
        !std::memcmp(reinterpret_cast<void*>(0x41BFB0),"\x32\xc0\xc3",3) &&
        !std::memcmp(reinterpret_cast<void*>(0x6F37AD),"\x33\xc0\x5f\x5e\x5d\x5b\x83\xc4\x08\xc2\x04\x00",12);
    static const bool threat=!std::memcmp(reinterpret_cast<void*>(0x6F7CC9),
        "\x8b\xcf\x89\x5c\x24\x18\xff\x90\xf8\x03\x00\x00",12);
    static bool reported=false;
    if(!reported) {
        reported=true;
        if(auto* f=std::fopen("HEXCore.log","a")) {
            std::fprintf(f,"HEXCore: Combat guards getter=%d selector=%d threat=%d\n",getter,selector,threat);
            std::fclose(f);
        }
    }
    if(!getter || (selecting ? (!selector || vt[0x400/4]!=0x41BFB0u) : !threat)) return nullptr;
    auto* type=unit->GetTechnoType();
    if(!type || type->Gunner || type->IsGattling || type->WeaponCount>2 ||
       type->HasMultipleTurrets()) return nullptr;
    const bool elite=unit->Veterancy.IsElite();
    // The type-level getters can be extended by Ares. Use the live functions.
    auto* mount=elite?type->GetEliteWeapon(slot):nullptr;
    if(!mount || !mount->WeaponType) mount=type->GetWeapon(slot);
    if(!mount || (selecting && mount->WeaponType)) return nullptr;
    static unsigned verified[2][2][2]{};
    static bool failed=false;
    if(failed) return nullptr;
    auto& count=verified[selecting][elite][slot];
    if(count<100000) {
        failed=mount!=unit->GetWeapon(slot);
        ++count;
        if(failed || count==100000) {
            if(auto* f=std::fopen("HEXCore.log","a")) {
                std::fprintf(f,"HEXCore: OrdinaryMount select=%d elite=%d slot=%d %s\n",
                    selecting,elite,slot,failed?"FAIL":"PASS");
                std::fclose(f);
            }
        }
        return nullptr;
    }
    return mount;
}

#endif
// For a conventional primary/secondary loadout, select the remaining weapon.
// Native fire checks still enforce range, ammunition and targeting restrictions.
DEFINE_HOOK(0x6F3330,SF_SelectEnabledSlot,5) {
    if(HexRuntime::airSlot(R->ECX<TechnoClass*>(),R->Stack<AbstractClass*>(4))) {
        R->EAX(1);return 0x6F3813;
    }
    if(weaponRules.empty() && !ActSp::Decoys::enabled()) return 0;
    auto unit=R->ECX<TechnoClass*>();
    if(ActSp::Decoys::enabled()) {
        auto type=unit->GetTechnoType();
        if(!type->Gunner && !type->IsGattling && type->WeaponCount<=2 && !type->HasMultipleTurrets()) {
            auto mount=unit->GetWeapon(1);
            if(mount && ActSp::Decoys::isLauncher(mount->WeaponType)) {R->EAX(0);return 0x6F3813;}
        }
    }
    auto it=weaponRules.find(unit->UniqueID);
    if(it==weaponRules.end() || it->second[0].disabled==it->second[1].disabled) return 0;
    auto type=unit->GetTechnoType();
    if(type->Gunner || type->IsGattling || type->WeaponCount>2 || type->HasMultipleTurrets()) return 0;
    int other=it->second[0].disabled?1:0;
    auto mount=unit->GetWeapon(other);
    if(!mount || !mount->WeaponType) return 0;
    R->EAX(other);return 0x6F3813;
}
// Mounts retain the damage and kill credit. Only the native choice of an
// attack target uses the exposed hull (or its open-topped carrier).
namespace { namespace Mount {
TechnoClass* attackTarget(TechnoClass* source,AbstractClass* candidate) {
    auto it=links.find(candidate->UniqueID);
    if(it==links.end()) return nullptr;
    auto hull=it->second.parent;
    if(!alive(hull)) return nullptr;
    if(hull->Transporter) {
        hull=transportFor(hull);
        if(!alive(hull) || !hull->GetTechnoType()->OpenTopped || !it->second.transportFire) return nullptr;
    }
    if(hull==source || hull->InLimbo || !hull->IsOnMap || !hull->Owner || !source->Owner ||
       source->Owner->IsAlliedWith(hull->Owner) || !hull->GetTechnoType()->LegalTarget ||
       hull->GetTechnoType()->Immune || immuneUnits.contains(hull->UniqueID) || Stasis::immune(hull) ||
       hull->CloakState!=CloakState::Uncloaked || (hull->Disguised && !hull->IsClearlyVisibleTo(source->Owner)))
        return nullptr;
    return hull;
}
}}
#ifdef HEX_TEST_INPUT
bool HX_GarrisonFiring();
// Observe the actual return at the next hook; never invoke SelectWeapon twice.
static unsigned observedSelections=0;
static bool selectionMismatch=false;
static TechnoClass* predictedUnit=nullptr;
static AbstractClass* predictedTarget=nullptr;
void HX_ObserveSelection(TechnoClass* unit,AbstractClass* target,int slot) {
    if(!predictedUnit) return;
    bool matches=predictedUnit==unit && predictedTarget==target;
    predictedUnit=nullptr;
    predictedTarget=nullptr;
    if(!matches) return;
    selectionMismatch=slot!=0;
    ++observedSelections;
    if(selectionMismatch || observedSelections==100000) {
        if(auto* f=std::fopen("HEXCore.log","a")) {
            std::fprintf(f,"HEXCore: ThreatSelect %s\n",selectionMismatch?"FAIL":"PASS");
            std::fclose(f);
        }
    }
}
#endif
// Skip attached objects before the native threat evaluator picks a weapon.
DEFINE_HOOK(0x6F7CB1,SF_MountThreatCandidate,6) {
#ifdef HEX_TEST_INPUT
    auto* target=R->Stack<AbstractClass*>(0x4C);
    if(UnitMount::mounted(target)) return 0x6F894F;
    auto* unit=R->EDI<TechnoClass*>();
    if(!HexRuntime::experimentalThreat || !target || !unit || HX_GarrisonFiring() || ActSp::Decoys::enabled()) return 0;
    // Only base SelectWeapon or the vehicle wrapper's exact tail call.
    // The wrapper has a different result for deployed units.
    static const bool common=combatBytes(0x6F7CB7,13)==0xbdfa8149u;
    static const bool vehicle=combatBytes(0x746CD0,48)==0xd7940c34u;
    const auto select=(*reinterpret_cast<const uintptr_t* const*>(unit))[0x2E4/4];
    if(!common || (select!=0x6F3330u && !(vehicle && select==0x746CD0u &&
       !reinterpret_cast<const unsigned char*>(unit)[0x6E0]))) return 0;
    if(selectionMismatch || !ordinaryMount(unit,1,true)) return 0;
    auto* primary=ordinaryMount(unit,0,false);
    if(!primary) return 0;
    if(observedSelections<100000) {
        predictedUnit=unit;
        predictedTarget=target;
        return 0;
    }
    // 6F7CB7 pushes the target before saving AL at ESP+17.
    R->Stack<unsigned char>(0x13,R->AL());
    R->ESI(target);
    R->EBX(0);
    R->Stack<int>(0x14,0);
    R->EAX(primary);
    return 0x6F7CD5;
#else
    return UnitMount::mounted(R->Stack<AbstractClass*>(0x4C))?0x6F894F:0;
#endif
}
// ReceiveDamage reloads the attacker twice. Keep its original stack slot
// intact for the rest of damage processing, including passive events.
DEFINE_HOOK(0x702A38,SF_MountRetaliationCheck,7) {
    auto attacker=R->Stack<AbstractClass*>(0xD4);
    if(!UnitMount::mounted(attacker)) return 0;
    auto target=Mount::attackTarget(R->ESI<TechnoClass*>(),attacker);
    if(!target) return 0x702BFE;
    R->EDI(target);
    return 0x702A3F;
}
DEFINE_HOOK(0x702B31,SF_MountRetaliationOrder,7) {
    auto attacker=R->Stack<AbstractClass*>(0xD4);
    if(!UnitMount::mounted(attacker)) return 0;
    auto target=Mount::attackTarget(R->ESI<TechnoClass*>(),attacker);
    if(!target) return 0x702B47;
    R->EAX(target);
    return 0x702B38;
}
// SetTarget is also used by scripted orders and allied distress calls.
DEFINE_HOOK(0x6FCDB8,SF_MountAssignTarget,6) {
    auto target=R->Stack<AbstractClass*>(0x1C);
    if(UnitMount::mounted(target))
        R->Stack<AbstractClass*>(0x1C,Mount::attackTarget(R->ESI<TechnoClass*>(),target));
    HexRuntime::sovietPassengerTarget(R->ESI<TechnoClass*>(),target);
    return 0;
}
// Per-instance Soviet rules. The native branches keep responsibility for
// admission, passenger logic registration, unloading and weapon selection.
DEFINE_HOOK(0x51A451,HX_InfantryBoard,6) {
    return HexRuntime::assaultTransport(R->EDI<TechnoClass*>())?0x51A45B:0;
}
DEFINE_HOOK(0x73A750,HX_UnitBoard,6) {
    return HexRuntime::assaultTransport(R->ESI<TechnoClass*>())?0x73A75A:0;
}
DEFINE_HOOK(0x73DB8B,HX_AssaultUnload,6) {
    return HexRuntime::assaultTransport(R->ESI<TechnoClass*>())?0x73DB95:0;
}
// Tide Gate: the card holder's ground units pass their own active blast wall.
// Ares replaces the original Firestorm.Wall flag checks at 0x73F7B0, 0x51BD4C,
// 0x51C4C8 and 0x483D94, so hook the native branches it returns to instead.
DEFINE_HOOK(0x73F7BA,HX_TideGateUnit,6) {
    auto* building=R->ESI<BuildingClass*>();
    auto* mover=R->EBX<TechnoClass*>();
    if(building && building->Type && !strcmp(building->Type->ID,"FABTRC") &&
       building->Owner && building->Owner->FirestormActive &&
       HexRuntime::tideGatePass(mover,building->Owner))
        return 0x73FA87;
    return 0;
}
DEFINE_HOOK(0x51BD56,HX_TideGateInfantry,6) {
    auto* building=R->EDI<BuildingClass*>();
    auto* mover=R->ESI<TechnoClass*>();
    if(building && building->Type && !strcmp(building->Type->ID,"FABTRC") &&
       building->Owner && building->Owner->FirestormActive &&
       HexRuntime::tideGatePass(mover,building->Owner))
        return 0x51BD7D;
    return 0;
}
DEFINE_HOOK(0x51C4D2,HX_TideGateInfantryCell,6) {
    auto* building=R->ESI<BuildingClass*>();
    auto* mover=R->EBP<TechnoClass*>();
    if(building && building->Type && !strcmp(building->Type->ID,"FABTRC") &&
       building->Owner && building->Owner->FirestormActive &&
       HexRuntime::tideGatePass(mover,building->Owner))
        return 0x51C70F;
    return 0;
}
DEFINE_HOOK(0x483D9E,HX_TideGatePassability,6) {
    auto* building=R->ESI<BuildingClass*>();
    if(building && building->Type && !strcmp(building->Type->ID,"FABTRC") &&
       building->Owner && building->Owner->FirestormActive &&
       HexRuntime::tideGateOpen(building->Owner))
        return 0x483DCD;
    return 0;
}
// Power-outage bypass: native HouseClass_UpdateSuperWeaponsOwned re-suspends
// powered superweapons every tick, so clear it at the actual CanFire query.
DEFINE_HOOK(0x6CC360,HX_PowerBypassCanFire,5) {
    auto* sw=R->ECX<SuperClass*>();
    if(sw && sw->IsSuspended && HexRuntime::powerBypass(sw)) {
        sw->SetOnHold(false);
        if(sw->IsSuspended) sw->IsSuspended=false;
    }
    return 0;
}
// AreaDamage's two Rocker paths converge at the next object.
DEFINE_HOOK(0x489C48,HX_IronRocker,9) {
    return HexRuntime::stopGravity(R->ESI<TechnoClass*>(),R->Base<WarheadTypeClass*>(0xC))?0x489E44:0;
}
DEFINE_HOOK(0x5F5402,HX_TowerArmor,6) {
    if(!HexRuntime::concreteTower(R->ESI<ObjectClass*>())) return 0;
    R->EAX(unsigned(Armor::Concrete));
    return 0x5F5408;
}
// The distance argument is already pushed. Substitute EDX for the native
// armor calculation only, then resume at push eax (armor).
DEFINE_HOOK(0x5F5408,HX_LegionVerses,6) {
    auto* wh=R->Stack<WarheadTypeClass*>(0x34);
    if(auto* alt=HexRuntime::legionArmorWarhead(R->Stack<ObjectClass*>(0x38),wh)) {
        R->EDX(alt);
        R->ECX(*R->EDI<int*>());
        return 0x5F540E;
    }
    return 0;
}
DEFINE_HOOK(0x42456F,HX_TowerDecay,6) {
    return HexRuntime::skipTowerDecay(R->ESI<AnimClass*>())?0x42465D:0;
}
// The warning animation and carrier read House::NukeTarget independently.
DEFINE_HOOK(0x44C9DC,HX_SiloWarning,6) {
    if(auto* target=HexRuntime::siloAim(R->ESI<BuildingClass*>())) {R->ECX(target);return 0x44C9E2;}
    return 0;
}
DEFINE_HOOK(0x44CAA9,HX_SiloDestination,6) {
    if(auto* target=HexRuntime::siloAim(R->ESI<BuildingClass*>())) {R->ECX(target);return 0x44CAAF;}
    return 0;
}
DEFINE_HOOK(0x65EABF,HX_SpyPlaneCount,5) {
    if(R->Stack<Mission>(0x28)==Mission::Attack)
        R->Stack<int>(0x24,HexRuntime::spyFormation(R->EBP<HouseClass*>(),R->ECX<AircraftTypeClass*>(),R->Stack<int>(0x24),nullptr));
    return 0;
}
DEFINE_HOOK(0x65EBE5,HX_SpyPlaneLaunch,10) {
    if(R->Stack<Mission>(0x30)==Mission::Attack)
        HexRuntime::spyFormation(R->EBP<HouseClass*>(),R->Stack<AircraftTypeClass*>(0x14),0,R->ESI<AircraftClass*>());
    return 0;
}
DEFINE_HOOK(0x469150,HX_FalloutSource,5) {
    return HexRuntime::ownFallout(R->ESI<BulletClass*>(),R->Base<CoordStruct*>(8))?0x46920B:0;
}
// Our additional sites never own Cell::RadSite. Their destructor must not
// clear the unmodified site's cell pointer.
DEFINE_HOOK(0x65B31D,HX_FalloutEnd,9) {
    return HexRuntime::forgetFallout(R->ESI<void*>())?0x65B326:0;
}
DEFINE_HOOK(0x6FC0B0,SF_DisabledSlotCheck,8) {
    if(HexRuntime::assaultTransport(R->ECX<TechnoClass*>())) {
        auto* target=R->Stack<AbstractClass*>(4);
        // Normal ground auto-targets stay illegal for the AA-only mount, but
        // force-fire (ignoreRange) and direct ground-cell clicks must reach the
        // open-topped passengers.
        const bool forced=target && (target->WhatAmI()==AbstractType::Cell || R->Stack<int>(0xC));
        if(target && !target->IsInAir() && !forced) {
            R->EAX(int(FireError::ILLEGAL));return 0x6FC876;
        }
    }
    if(HexRuntime::frozen(R->ECX<TechnoClass*>())) {R->EAX(int(FireError::BUSY));return 0x6FC876;}
    if(UnitMount::mounted(R->Stack<AbstractClass*>(4)) || Stasis::immune(R->Stack<AbstractClass*>(4))) {R->EAX(int(FireError::ILLEGAL));return 0x6FC876;}
    if(ActSp::Decoys::enabled() && R->Stack<int>(8)==1) {
        auto mount=R->ECX<TechnoClass*>()->GetWeapon(1);
        if(mount && ActSp::Decoys::isLauncher(mount->WeaponType)) {R->EAX(int(FireError::ILLEGAL));return 0x6FC876;}
    }
    if(ActSp::TurretArc::outside(R->ECX<TechnoClass*>(),R->Stack<AbstractClass*>(4))) {
        R->EAX(static_cast<int>(FireError::REARM));return 0x6FC876;
    }
    if((ForceMove::locked(R->ECX<TechnoClass*>()) || actionLocked(R->ECX<TechnoClass*>()))) {R->EAX(static_cast<int>(FireError::BUSY));return 0x6FC876;}
    if(!weaponRules.empty()) {
        auto rule=slotRule(R->ECX<TechnoClass*>()->UniqueID,R->Stack<int>(8));
        if(rule && rule->disabled) { R->EAX(5); return 0x6FC876; }
    }
    return 0;
}
std::optional<Event> firingEvent(TechnoClass* unit,AbstractClass* aim) {
    vector<string> ids;
    if(applyingDamage || !passiveDetonations.empty() || !alive(unit) || !interested(unit,"onfire",&ids)) return {};
    auto victim=aim && (aim->AbstractFlags & AbstractFlags::Techno)!=AbstractFlags::None?static_cast<TechnoClass*>(aim):nullptr;
    auto e=eventSnapshot("onfire",unit,victim,unit,victim,0);
    e.snapshot=std::move(ids);
    if(aim) {
        e.impact=aim->GetCoords();e.hasImpact=true;
        if(!victim) e.distance=distanceCells(e.origin,e.impact);
    }
    return e;
}
// Missile spawners assign the destination through SpawnManager, outside the
// ordinary projectile commit. This point is reached once per launched missile.
DEFINE_HOOK(0x6B75BC,SF_SpawnMissileFired,6) {
    auto manager=R->ESI<SpawnManagerClass*>();
    UnitOrders::shot(manager->Owner,manager->Target,true);
    if(auto e=firingEvent(manager->Owner,manager->Target)) pending.push_back(std::move(*e));
    return 0;
}
DEFINE_HOOK(0x6FDD7D,SF_StartFiring,5) {
    auto u=R->ESI<TechnoClass*>(); auto key=R->EBP();shots.erase(key);
    pendingShotRearm.erase(key);
    int slot=R->Base<int>(12);
    if(ActSp::Decoys::isLauncher(R->EBX<WeaponTypeClass*>())) return 0x6FDE03;
    if(UnitMount::mounted(R->Base<AbstractClass*>(8)) || Stasis::immune(R->Base<AbstractClass*>(8)) || ActSp::TurretArc::outside(u,R->Base<AbstractClass*>(8)) || ForceMove::locked(u) || actionLocked(u)) return 0x6FDE03;
    if(!UnitMount::links.empty()) {
        auto it=UnitMount::links.find(u->UniqueID);
        if(it!=UnitMount::links.end() && it->second.interruptedFrame==Unsorted::CurrentFrame)
            return 0x6FDE03;
    }
    if(auto it=UnitOrders::orders.find(u->UniqueID);it!=UnitOrders::orders.end() && !Taunt::targetOf(u) &&
       (!it->second.target || it->second.target!=R->Base<AbstractClass*>(8) || UnitOrders::isAutoEnter(it->second.id))) return 0x6FDE03;
    if(auto lock=Taunt::targetOf(u)) {
        auto aim=R->Base<AbstractClass*>(8);
        if(!aim || aim->UniqueID!=lock) return 0x6FDE03;
    }
    if(auto rule=slotRule(u->UniqueID,slot);rule && rule->disabled) return 0x6FDE03;
    if(slot>=0 && slot<2 && !applyingDamage && passiveDetonations.empty() && alive(u) &&
       (volleyWeapons.contains(u->UniqueID) || interested(u,"onbeforefire"))) {
        auto aim=R->Base<AbstractClass*>(8);
        if(u->CurrentBurstIndex==0) {
            volleyWeapons.erase(u->UniqueID);
            // Fire fetched the mount before this hook; discard any previous volley's
            // cached replacement before deciding whether this volley qualifies.
            auto native=u->GetWeapon(slot);
            if(!native || !native->WeaponType) return 0x6FDE03;
            R->EBX(native->WeaponType);R->Stack(0x40,native->WeaponType);
            vector<string> ids;
            if(aim && interested(u,"onbeforefire",&ids)) {
                auto other=(aim->AbstractFlags&AbstractFlags::Techno)!=AbstractFlags::None?static_cast<TechnoClass*>(aim):nullptr;
                auto event=eventSnapshot("onbeforefire",u,other,u,other,0);
                for(const auto& id:ids) {
                    const auto& s=skills.at(id);
                    if(!meetsState(s,event.state,event.hp,event.maxHp,event.ammo,event.passengers) || !meetsEventFormula(s,event,u) ||
                       !matchesEventTarget(s,event)) continue;
                    volleyWeapons[u->UniqueID]={slot,nullptr,static_cast<unsigned>(Unsorted::CurrentFrame)};
                    const size_t index=s.randomActionCount?drawRandomAction(s):0;
                    if(index>=s.actions.size()) break;
                    auto candidate=WeaponTypeClass::Find(s.actions[index].weapon.c_str());
                    if(!candidate || !candidate->Projectile || !candidate->Warhead || candidate->NeverUse) break;
                    volleyWeapons[u->UniqueID].replacement=candidate;
                    bool air=other && other->IsInAir();
                    if((air && !candidate->Projectile->AA) || (!air && !candidate->Projectile->AG) ||
                       u->GetFireError(aim,slot,false)!=FireError::OK || !u->IsCloseEnough(aim,slot))
                        volleyWeapons[u->UniqueID].replacement=nullptr;
                    break;
                }
            }
        }
        auto choice=volleyWeapons.find(u->UniqueID);
        if(choice!=volleyWeapons.end() && choice->second.slot==slot && choice->second.replacement) {
            auto weapon=choice->second.replacement;
            R->EBX(weapon);R->Stack(0x40,weapon);
        }
    }
    auto weapon=R->EBX<WeaponTypeClass*>();
    const bool missileOrder=weapon && weapon->Spawner && u->SpawnManager && u->SpawnManager->SpawnType && u->SpawnManager->SpawnType->MissileSpawn;
    if(!missileOrder) {
        if(auto e=firingEvent(u,R->Base<AbstractClass*>(8))) shots.emplace(key,std::move(*e));
    }
    return 0;
}
void commitFiringEvents(DWORD key,TechnoClass* unit) {
    if(auto it=shots.find(key);it!=shots.end()) {
        pending.push_back(std::move(it->second));
        shots.erase(it);
    }
    if(observeDeployments && alive(unit) && unit->WhatAmI()==AbstractType::Unit &&
        unit->CurrentMission==Mission::Unload && unit->GetTechnoType()->DeployFire &&
        !static_cast<UnitClass*>(unit)->Type->IsSimpleDeployer) capture("ondeploy",unit,nullptr,unit,unit,0);
}
// Delayed-fire checks and the native null/limbo guards have succeeded. Queue Lua
// outside the engine's firing stack, since the callback may remove either unit.
DEFINE_HOOK(0x6FDE0E,SF_ScriptedVolley,6) {
    if(weaponFireScripts.empty()) return 0;
    auto weapon=R->EBX<WeaponTypeClass*>();
    auto script=weaponFireScripts.find(weapon);
    if(script==weaponFireScripts.end()) return 0;
    auto unit=R->ESI<TechnoClass*>();
    auto aim=R->EDI<AbstractClass*>();
    int slot=R->Base<int>(12);
    if(!alive(unit) || unit->RearmTimer.GetTimeLeft()>0 ||
       unit->GetFireError(aim,slot,false)!=FireError::OK) return 0x6FDE03;
    auto victim=(aim->AbstractFlags&AbstractFlags::Techno)!=AbstractFlags::None?static_cast<TechnoClass*>(aim):nullptr;
    auto e=eventSnapshot("onweaponfire",unit,victim,unit,victim,0);
    e.impact=aim->GetCoords();e.hasImpact=true;
    e.snapshot.push_back(script->second->id);
    pending.push_back(std::move(e));
    // Query the full-volley ROF through the virtual getter, including modifiers.
    unit->CurrentBurstIndex=std::max(1,weapon->Burst);
    const int delay=std::max(1,unit->GetROF(slot));
    unit->CurrentBurstIndex=0;
    unit->ChargeTurretDelay=delay;
    unit->RearmTimer.Start(delay);
    unit->LastFireBulletFrame=Unsorted::CurrentFrame;
    unit->DecreaseAmmo();
    UnitOrders::shot(unit,aim);
    commitFiringEvents(R->EBP(),unit);
    if(weapon->DecloakToFire && unit->CloakState!=CloakState::Uncloaked) unit->Uncloak(false);
    if(weapon->FireOnce) unit->SetTarget(nullptr);
    return 0x6FDE03;
}
int adjustedShotValue(int base,int bonusPerMillion) {
    const double factor=1.0+bonusPerMillion/1000000.0;
    return static_cast<int>(std::lround(std::clamp(base*factor,double(INT_MIN),double(INT_MAX))));
}
void applyRandomShot(DWORD shot,TechnoClass* unit,BulletClass* bullet) {
    if(randomShotState.empty() || applyingDamage || !passiveDetonations.empty()) return;
    const auto it=randomShotState.find(unit->UniqueID);
    if(it==randomShotState.end() || !ScenarioClass::Instance) return;
    const auto& bonus=it->second;
    const int roll=ScenarioClass::Instance->Random.RandomRanged(0,10000);
    bullet->Health=adjustedShotValue(bullet->Health,bonus.damage*roll);
    auto size=VisualScale::projectiles.find(bullet->UniqueID);
    const int base=size==VisualScale::projectiles.end()?100:size->second;
    const int scale=adjustedShotValue(base,bonus.projectileScale*roll);
    if(scale!=base) VisualScale::projectiles[bullet->UniqueID]=scale;
    if(bonus.rearm && roll) pendingShotRearm[shot]=bonus.rearm*roll;
}

// TechnoClass::Fire reaches this branch only after the original bullet's MoveTo succeeds.
DEFINE_HOOK(0x6FF031,SF_MultiShotLaunch,10) {
    auto unit=R->ESI<TechnoClass*>();
    auto bullet=R->EBX<BulletClass*>();
    applyRandomShot(R->EBP(),unit,bullet);
    auto origin=R->Stack<CoordStruct>(0x44);
    const int slotHex=R->Base<int>(12);
    HexRuntime::prepareShot(unit,bullet,slotHex);
    const int shots=HexRuntime::extraShots(unit,slotHex);
    const int rider=HexRuntime::gunnerSlot(unit);
    const bool salvo=HexRuntime::duplicateSalvo(unit,bullet);
    auto* orb=static_cast<AbstractClass*>(HexRuntime::secondaryOrb(unit,bullet));
    if((shots || rider>=0 || salvo || orb) && bullet && bullet->Type && bullet->Target && bullet->WeaponType && unit->Owner) {
        auto launch=[&](AbstractClass* target,WeaponTypeClass* weapon,int damage,WarheadTypeClass* warhead=nullptr) {
            auto* wh=warhead?warhead:(weapon?weapon->Warhead:nullptr);
            if(!weapon || !weapon->Projectile || !wh) return;
            auto extra=weapon->Projectile->CreateBullet(target,unit,damage,wh,weapon->Speed,weapon->Bright);
            if(!extra) return;
            extra->SetWeaponType(weapon);
            extra->DamageMultiplier=bullet->DamageMultiplier;
            extra->Range=bullet->Range;
            extra->InheritedColor=bullet->InheritedColor;
            if(!extra->MoveTo(origin,launchVelocity(weapon,extra->Speed,origin,target,target->GetCenterCoords())))
                extra->UnInit();
        };
        if(rider>=0) {
            auto mount=unit->GetWeapon(rider);
            auto w=mount?mount->WeaponType:nullptr;
            if(w && w->Projectile && w->Warhead && w->Damage && !w->Warhead->Temporal &&
               (w->Damage>0)==(bullet->Health>0) && (bullet->Target->IsInAir()?w->Projectile->AA:w->Projectile->AG) &&
               unit->IsCloseEnough(bullet->Target,rider)) {
                if(rider>0 && w->Damage>0) HexRuntime::notePassengerShot(unit,w->Warhead);
                launch(bullet->Target,w,w->Damage*3/4);
            }
        }
        if(orb) launch(orb,bullet->WeaponType,HexRuntime::secondaryDamage(unit,bullet));
        if(salvo) launch(bullet->Target,bullet->WeaponType,bullet->Health);
        if(shots==-5) launch(bullet->Target,bullet->WeaponType,bullet->Health/2);
        else if(shots==-4) launch(bullet->Target,bullet->WeaponType,bullet->Health);
        else if(shots==-1) launch(bullet->Target,bullet->WeaponType,bullet->Health*3/4,bullet->WH);
        else if(shots<0) {
            auto mount=unit->GetWeapon(shots==-2?1:0);
            if(mount && mount->WeaponType && unit->IsCloseEnough(bullet->Target,shots==-2?1:0))
                launch(bullet->Target,mount->WeaponType,mount->WeaponType->Damage);
        } else if(bullet->Type->AA && bullet->Health>0) {
            vector<TechnoClass*> targets;
            for(auto other:TechnoClass::Array) {
                if(!alive(other) || !other->Owner || other->InLimbo || !other->IsOnMap ||
                   other==bullet->Target || !other->IsInAir() || unit->Owner==other->Owner ||
                   unit->Owner->IsAlliedWith(other->Owner) || other->Owner->IsAlliedWith(unit->Owner) ||
                   !other->GetTechnoType()->LegalTarget || !unit->IsCloseEnough(other,slotHex)) continue;
                auto error=unit->GetFireError(other,slotHex,false);
                if(error==FireError::OK || error==FireError::FACING || error==FireError::ROTATING || error==FireError::REARM)
                    targets.push_back(other);
            }
            std::sort(targets.begin(),targets.end(),[unit](auto a,auto b){
                int x=unit->DistanceFrom(a),y=unit->DistanceFrom(b);
                return x!=y?x<y:a->UniqueID<b->UniqueID;
            });
            for(int i=0;i<shots && i<int(targets.size());++i)
                launch(targets[i],bullet->WeaponType,!strcmp(unit->GetTechnoType()->ID,"SENT")?bullet->Health:bullet->Health/2);
        }
    }
    auto tracer=ArtSp::Tracers::onShot(unit->UniqueID,bullet?bullet->WeaponType:nullptr,bullet,origin,Unsorted::CurrentFrame);
    ArtSp::ContinuousBeam::takeExtras(R->EBP());
    if(anyMultiShot && !applyingDamage && passiveDetonations.empty()) {
        const int slot=R->Base<int>(12);
        const auto muzzle=FireOrigin::enabled(bullet->WeaponType)?unit->GetFLH(slot,CoordStruct::Empty):origin;
        multiShot(R->EBP(),unit,bullet,R->Base<AbstractClass*>(8),slot,muzzle,tracer);
    }
    return 0;
}
// Weapon visual dispatch, after the muzzle flash and before shot bookkeeping.
// EDI is the visual target (potentially replaced by a blocking cell).
DEFINE_HOOK(0x6FF4D2,SF_ContinuousBeam,8) {
    auto extras=ArtSp::ContinuousBeam::takeExtras(R->EBP());
    auto firer=R->ESI<TechnoClass*>();
    auto weapon=R->EBX<WeaponTypeClass*>();
    ActSp::RockerPitch::onShot(firer,weapon,R->EDI<AbstractClass*>());
    int slot=R->Base<int>(12);
    auto origin=R->Stack<CoordStruct>(0x44);
    const bool relative=FireOrigin::enabled(weapon);
    const auto muzzle=relative?firer->GetFLH(slot,CoordStruct::Empty):origin;
    if(ArtSp::ContinuousBeam::onShot(firer,R->EDI<AbstractClass*>(),weapon,slot,muzzle,extras)) return 0x6FF656;
    for(auto target:extras)
        drawExtraWeaponVisual(firer,target,slot,weapon,FireOrigin::resolve(weapon,target,muzzle));
    if(!R->AL() && weapon->IsElectricBolt && relative) {
        // A native attached bolt updates its muzzle from the firer on every draw.
        drawDetachedBolt(firer,R->EDI<AbstractClass*>(),weapon,origin);
        return 0x6FF656;
    }
    return R->AL()?0x6FF4DA:0x6FF57D;
}
DEFINE_HOOK(0x6FF660,SF_ShotCommitted,6) {
    auto firer=R->ESI<TechnoClass*>();
    HexRuntime::shotCommitted(firer);
    if(auto roll=pendingShotRearm.extract(R->EBP());!roll.empty()) {
        const int original=firer->RearmTimer.GetTimeLeft();
        if(original>0) {
            const int delay=adjustedShotValue(original,roll.mapped());
            if(firer->ChargeTurretDelay==original) firer->ChargeTurretDelay=delay;
            firer->RearmTimer.Start(delay);
        }
    }
    if(UnitOrders::controlled(firer)) {
        auto mount=firer->GetWeapon(R->Base<int>(12));
        if(mount && mount->WeaponType && !(mount->WeaponType->Spawner && firer->SpawnManager &&
           firer->SpawnManager->SpawnType && firer->SpawnManager->SpawnType->MissileSpawn))
            UnitOrders::shot(firer,R->Base<AbstractClass*>(8));
    }
    commitFiringEvents(R->EBP(),R->ESI<TechnoClass*>());
    return 0;
}
DEFINE_HOOK(0x739956,SF_DeployedInto,6) {
    auto old=R->EBP<UnitClass*>(); auto building=R->EBX<BuildingClass*>();
    vector<string> ids;
    if(old && building && interested(old,"ondeploy",&ids)) {
        auto e=eventSnapshot("ondeploy",old,nullptr,building,building,0);
        e.holder=building->UniqueID;e.snapshot=std::move(ids);pending.push_back(std::move(e));
    }return 0;
}
// Only successful factory placement emits OnBuilt. Generic Unlimbo/Place also
// run for preplaced, captured, transformed and spawned buildings, so never use
// those as construction notifications. Both points follow native/Phobos Unlimbo.
void buildingProduced(TechnoClass* unit) {
    if(alive(unit) && unit->IsOnMap && !unit->InLimbo && unit->WhatAmI()==AbstractType::Building &&
       BuildingSpawn::supported(static_cast<BuildingClass*>(unit)->Type)) {
        EntityWalls::built(static_cast<BuildingClass*>(unit));
        HexRuntime::onBuildingProduced(unit);
        capture("onbuilt",unit,nullptr,unit,unit,0);
    }
}
DEFINE_HOOK(0x4FB248,SF_BuildingProducedHuman,6) {
    buildingProduced(R->ESI<TechnoClass*>());return 0;
}
DEFINE_HOOK(0x4452F0,SF_BuildingProducedAI,6) {
    buildingProduced(R->EDI<TechnoClass*>());return 0;
}
// Unlimbo has accepted the upgrade and stored its type in the host's slot;
// the temporary upgrade object is still alive at this point.
DEFINE_HOOK(0x4409E9,SF_BuildingUpgradeInstalled,6) {
    auto upgrade=R->ESI<BuildingClass*>();
    auto host=R->EDI<BuildingClass*>();
    if(!upgrade || !upgrade->Type || !alive(host)) return 0;
    vector<string> ids;
    auto held=boundSkills(upgrade->Type->ID);
    refreshLinkedPassives(upgrade);
    if(auto links=linkedGrants.find(upgrade->UniqueID);links!=linkedGrants.end())
        for(const auto& id:links->second) if(!includes(held,id)) held.push_back(id);
    for(const auto& id:held) {
        auto it=skills.find(id);
        if(it!=skills.end() && it->second.trigger=="onbuildingupgrade") ids.push_back(id);
    }
    if(!ids.empty()) {
        auto e=eventSnapshot("onbuildingupgrade",host,host,host,host,0);
        e.snapshot=std::move(ids);
        for(const auto& id:e.snapshot) e.stackSnapshot[id]=1;
        pending.push_back(std::move(e));
    }
    return 0;
}
DEFINE_HOOK(0x701CC2,SF_DamageWarheadOwner,6) {
    return ownerDamageOverride==R->EBX<int*>()?0x701CD7:0;
}
// Preserve the original sign before Phobos and native damage adjustments.
// The entry stack address distinguishes nested damage calls.
DEFINE_HOOK(0x701900,SF_DamageInput,6) {
    if(HexRuntime::epsilonWarheadImmune(R->ECX<TechnoClass*>(),R->Stack<WarheadTypeClass*>(0xC)))
        if(auto* dummy=WarheadTypeClass::Find("DummyWH")) R->Stack<WarheadTypeClass*>(0xC,dummy);
    if(anyBeforeDealDamage || anyBeforeTakeDamage || HexRuntime::damagePipelineActive()) {
        auto amount=R->Stack<int*>(4);
        incomingDamage[R->ESP()]={R->ECX<TechnoClass*>(),amount,!amount || *amount<=0};
    }
    return 0;
}
// These two points straddle ObjectClass::ReceiveDamage. Armor and overkill
// are accounted for by measuring the actual reduction in hit points.
// ObjectClass::ReceiveDamage in gamemd 1.001. Its damage/armor math operates in
// real hit points. Publish the native-scale Health only at the two write sites.
DEFINE_HOOK(0x5F53E5,SF_DamageMaxHealth,6) {
    auto obj=R->ESI<ObjectClass*>();
    if(auto p=UnitHealth::find(obj->UniqueID)) {
        p->sync(static_cast<TechnoClass*>(obj),R->EAX<ObjectTypeClass*>()->Strength);
        R->Stack(0x14,p->current);
        if(R->EDI<int*>()==&obj->Health) {
            // Some forced kills pass &Health itself. Keep the damage operand separate.
            R->Stack(0x18,p->current);
            R->EDI(R->lea_Stack<int*>(0x18));
        }
        R->EBP(p->maximum);
        return 0x5F53EB;
    }
    return 0;
}
DEFINE_HOOK(0x5F546A,SF_NativeHealMaxHealth,5) {
    auto obj=R->ESI<ObjectClass*>();
    if(auto p=UnitHealth::find(obj->UniqueID)) {
        int old=p->current;
        int next=static_cast<int>(std::min<int64_t>(p->maximum,int64_t(old)-R->ECX<int>()));
        p->set(static_cast<TechnoClass*>(obj),next);
        return next!=old?0x5F5480:0x5F548C;
    }
    return 0;
}
// This positive-damage branch runs after native armor and immunity checks,
// but before the engine clamps damage to health or decides lethal state.
DEFINE_HOOK(0x5F5498,SF_BeforeTakeDamage,12) {
    auto object=R->ESI<ObjectClass*>();
    auto amount=R->EDI<int*>();
    const bool enabled=anyBeforeDealDamage || anyBeforeTakeDamage || HexRuntime::damagePipelineActive();
    bool nonpositiveInput=false;
    if(enabled && R->Stack<DWORD>(0x24)==0x701DFD) {
        auto found=incomingDamage.find(R->ESP()+0x108);
        if(found!=incomingDamage.end()) {
            nonpositiveInput=found->second.unit==object && found->second.amount==amount && found->second.nonpositive;
            incomingDamage.erase(found);
        }
    }
    // Ares FootClass_Update applies FirestormWH with IgnoreDefenses=true.
    // Only bypass that hit. Other forced kills must skip ordinary modifiers.
    if(enabled && (R->EBX<DWORD>()&0xff) && object && amount && *amount>0 &&
       (object->AbstractFlags&AbstractFlags::Techno)!=AbstractFlags::None &&
       HexRuntime::tideGateImmune(static_cast<TechnoClass*>(object),
           R->Stack<WarheadTypeClass*>(0x30),R->Stack<HouseClass*>(0x40))) {
        if(amount!=&object->Health) *amount=0;
        R->ECX(0);
        return 0x5F545C;
    }
    if(enabled && !nonpositiveInput && !(R->EBX<DWORD>()&0xff) && object && amount && *amount>0 &&
       (object->AbstractFlags&AbstractFlags::Techno)!=AbstractFlags::None) {
        auto source=R->Stack<ObjectClass*>(0x34);
        auto attacker=source && (source->AbstractFlags&AbstractFlags::Techno)!=AbstractFlags::None ?
            static_cast<TechnoClass*>(source) : nullptr;
        auto victim=static_cast<TechnoClass*>(object);
        if(alive(victim)) {
            int damage=HexRuntime::adjustDamage(*amount,attacker,victim,R->Stack<WarheadTypeClass*>(0x30),R->Stack<HouseClass*>(0x40));
            if(anyBeforeDealDamage && alive(attacker))
                damage=adjustPendingDamage("onbeforedealdamage",attacker,victim,attacker,victim,damage);
            if(anyBeforeTakeDamage && damage>0)
                damage=adjustPendingDamage("onbeforetakedamage",victim,attacker,attacker,victim,damage);
            const int health=R->Stack<int>(0x14);
            auto* wh=R->Stack<WarheadTypeClass*>(0x30);
            if(damage>0 && ((damage>=health && HexRuntime::occupyLethalBuilding(victim,wh,R->Stack<HouseClass*>(0x40),damage,health)) ||
                            HexRuntime::phaseEraseIntercept(victim,attacker,wh,damage,health))) {
                // Zero this lethal POST-MITIGATION hit (after onbeforetakedamage reductions) and
                // exit through native zero-damage epilogue so victim never enters NowDead here.
                *amount=0;
                R->ECX(0);
                return 0x5F545C;
            }
            *amount=damage;
            // The native lethal clamp compares ECX before subtracting the damage operand.
            R->ECX(damage);
        }
        if(!*amount) return 0x5F545C;
    }
    R->EDX(R->Stack<int>(0x14));
    R->Stack(0x10,1);
    return 0x5F54A4;
}
DEFINE_HOOK(0x5F5505,SF_NativeDamageMaxHealth,6) {
    auto obj=R->ESI<ObjectClass*>();
    if(auto p=UnitHealth::find(obj->UniqueID)) {
        int damage=*R->EDI<int*>();
        // Subsequent native notifications compare the old and new display-scale fields.
        R->Stack(0x14,p->native);
        p->set(static_cast<TechnoClass*>(obj),std::max(0,R->EDX<int>()-damage));
        R->EAX(p->native);
        R->EDX(damage);
        return 0x5F550B;
    }
    return 0;
}
namespace { std::map<DWORD,int> healthBefore; }
DEFINE_HOOK(0x701DCC, SF_BeforeDamage, 7) {
    healthBefore[R->ESP()]=UnitHealth::current(R->ESI<TechnoClass*>());
    HexRuntime::onMindPaybackInput(R->ESI<TechnoClass*>(),R->ESP(),R->Stack<WarheadTypeClass*>(0xD0),
        R->Stack<ObjectClass*>(0xD4),R->Stack<HouseClass*>(0xE0),R->Stack<DWORD>(0xC4));
    return 0;
}
DEFINE_HOOK(0x701DFF, SF_AfterDamage, 7) {
    auto i=healthBefore.find(R->ESP());
    if(i==healthBefore.end()) return 0;
    auto victim=R->ESI<TechnoClass*>(), attacker=R->Stack<TechnoClass*>(0xD4);
    int damage=i->second-std::max(UnitHealth::current(victim),0);
    healthBefore.erase(i);
    if(damage>0) HexRuntime::onCombat(victim,attacker);
    if(damage<0) {
        HexRuntime::onHealed(victim,-damage);
        HexRuntime::epsilonHealing(victim,R->Stack<WarheadTypeClass*>(0xD0),-damage);
    }
    // Some engine attacks deliver damage directly without detonating a bullet.
    if(damage!=0 && !grantRules.empty()) {
        auto wh=R->Stack<WarheadTypeClass*>(0xD0);
        if(auto found=grantRules.find(wh);found!=grantRules.end())
            tryGrantUnit(victim,wh,found->second,attacker?attacker->Owner:R->Stack<HouseClass*>(0xE0),attacker);
    }
    if(R->EDI<int>()==static_cast<int>(DamageState::NowDead)) queueDeath(victim,attacker);
    if(damage>0) {
        capture("ondealdamage",attacker,victim,attacker,victim,damage);
        capture("ontakedamage",victim,attacker,attacker,victim,damage);
    }
    HexRuntime::onMindPaybackResult(R->ESP());
    return 0;
}
// Each site reads ObjectTypeClass::Immune into CL. Leave the native type
// check intact for other objects; forced damage already bypasses this read.
DEFINE_HOOK_AGAIN(0x417F59,SF_ImmuneFlag,6) // aircraft attack cursor: target in EDI
DEFINE_HOOK_AGAIN(0x44751D,SF_ImmuneFlag,6) // building attack cursor: target in EBP
DEFINE_HOOK_AGAIN(0x51F16F,SF_ImmuneFlag,6) // infantry attack cursor: target in ESI
DEFINE_HOOK_AGAIN(0x740490,SF_ImmuneFlag,6) // vehicle attack cursor: target in EDI
DEFINE_HOOK_AGAIN(0x4423AD,SF_ImmuneFlag,6) // building-specific damage check: victim in ESI
DEFINE_HOOK(0x5F53CD,SF_ImmuneFlag,6) { // common damage check: victim in ESI
    if(immuneUnits.empty() && UnitMount::links.empty()) return 0;
    const auto site=R->Origin();
    ObjectClass* object=R->ESI<ObjectClass*>();
    if(site==0x417F59 || site==0x740490) object=R->EDI<ObjectClass*>();
    else if(site==0x44751D) object=R->EBP<ObjectClass*>();
    if(site!=0x4423AD && site!=0x5F53CD && UnitMount::mounted(object)) {R->CL(1);return site+6;}
    if(!immuneUnits.contains(object->UniqueID)) {
        auto it=UnitMount::links.find(object->UniqueID);
        if(it==UnitMount::links.end() || !alive(it->second.parent)) return 0;
        auto parent=it->second.parent;
        if(!immuneUnits.contains(parent->UniqueID) && !parent->IsIronCurtained() && !parent->GetTechnoType()->Immune) return 0;
    }
    R->CL(1);
    return site+6;
}
// Stop ordinary mind-control projectiles before Phobos replaces the capture operation.
DEFINE_HOOK(0x46921F,SF_MindImmuneBullet,6) {
    auto bullet=R->ESI<BulletClass*>();
    auto target=bullet?bullet->Target:nullptr;
    // Force-firing ground can leave a non-Techno or expired cell as the bullet
    // target. Native CaptureUnit must never receive that object.
    if(!target || (target->AbstractFlags&AbstractFlags::Techno)==AbstractFlags::None) return 0x469AA4;
    if(UnitMount::mounted(target) || mindImmuneUnits.contains(static_cast<TechnoClass*>(target)->UniqueID)) return 0x469AA4;
    return 0;
}
// Both __thiscall entries take one pointer argument. Their prologues have
// not run yet. Keep AL and return directly, without changing Syringe's ESP.
// The original ret at 0x471D39 is inside the live 0x471D35 jump.
static __declspec(naked) void captureEntryReturn() {
    __asm { ret 4 }
}
static DWORD captureDecision(REGISTERS* R,bool allow) {
    R->AL(allow?1:0);
    return reinterpret_cast<DWORD>(&captureEntryReturn);
}
static bool blockedCaptureTarget(TechnoClass* target) {
    return !target || (target->AbstractFlags&AbstractFlags::Techno)==AbstractFlags::None ||
        UnitMount::mounted(target) || mindImmuneUnits.contains(target->UniqueID);
}
DEFINE_HOOK(0x471C90,SF_MindImmuneCanCapture,6) {
    auto* target=R->Stack<TechnoClass*>(4);
    if(blockedCaptureTarget(target)) return captureDecision(R,false);
    const int decision=HexRuntime::mindControlCanCapture(R->ECX<CaptureManagerClass*>(),target,R->ESP());
    if(decision) return captureDecision(R,decision>0);
    return 0;
}
DEFINE_HOOK(0x471D40,SF_MindImmuneCapture,7) {
    if(blockedCaptureTarget(R->Stack<TechnoClass*>(4))) return captureDecision(R,false);
    return 0;
}
// Paired exits of CanCapture (both native and Ares only return here). Restore
// the temporary capacity boost made in SF_MindImmuneCanCapture. Each hook must
// cover the complete seven-byte epilogue, including pop ebx and ret $4.
// The entry trampoline saved EBX and ESI, so the original ESP is eight bytes up.
DEFINE_HOOK(0x471D2E, SF_MindControlRestoreCapAllow, 7) {
    HexRuntime::mindControlRestoreCapacity(R->ESP()+8);
    return 0;
}
DEFINE_HOOK(0x471D35, SF_MindControlRestoreCapDeny, 7) {
    HexRuntime::mindControlRestoreCapacity(R->ESP()+8);
    return 0;
}
// CaptureUnit releases all nodes natively only when MaxControlNodes==1. With a
// raised capacity (MultiTargetAdd), release only the oldest node on manual replacement.
DEFINE_HOOK(0x471D81, SF_EpsilonMindControlReplaceOldest, 6) {
    auto* mgr=R->EBX<CaptureManagerClass*>();
    auto* owner=mgr?mgr->Owner:nullptr;
    if(mgr && !mgr->InfiniteMindControl && mgr->MaxControlNodes>1 &&
       mgr->ControlNodes.Count>=mgr->MaxControlNodes && owner && owner->Owner &&
       owner->Owner->Type && owner->Owner->Type->SideIndex==2) {
        if(auto* node=mgr->ControlNodes.GetItemOrDefault(0); node && node->Unit)
            mgr->FreeUnit(node->Unit);
        return 0x471DA0;
    }
    return 0;
}
// DrawPipScalePips reads its loop total from [esp+0x14] (stored at 0x70A0AB);
// EBX is reused as the drawing x offset after 0x70A0B5. Update both slots.
DEFINE_HOOK(0x70A0B5, SF_EpsilonMindControlPips, 7) {
    auto* unit=R->EBP<TechnoClass*>();
    auto* type=R->EAX<TechnoTypeClass*>();
    if(type && static_cast<unsigned>(type->PipScale)==5 && unit && unit->CaptureManager) {
        auto& mgr=*unit->CaptureManager;
        if(unit->Owner && unit->Owner->Type && unit->Owner->Type->SideIndex==2 &&
           !mgr.InfiniteMindControl && mgr.MaxControlNodes>0) {
            R->EBX(mgr.MaxControlNodes);
            R->Stack<int>(0x14,mgr.MaxControlNodes);
        }
    }
    return 0;
}
// Native Psychic Dominator selection; its damage is handled independently.
DEFINE_HOOK(0x53B270,SF_MindImmuneDominator,6) {
    auto target=R->ESI<TechnoClass*>();
    return target && (HexRuntime::blockDominance(target) || UnitMount::mounted(target) || mindImmuneUnits.contains(target->UniqueID))?0x53B364:0;
}
// Extend the base capability query, including FootClass's qualified base call.
// The caller still applies CloakStop, detection, firing and native cloak timers.
// Never write the object's Cloakable flag: crates, type conversion and other
// extensions retain ownership of their own capability, including in saves.
DEFINE_HOOK(0x70C5A0, SF_CloakableFlag, 6) {
    auto unit=R->ECX<TechnoClass*>();
    if(unit && (cloakableUnits.contains(unit->UniqueID) || HexRuntime::cardCloakable(unit))) {R->AL(1);return 0x70C5AB;}
    return 0;
}
// Observer only: native Uncloak always executes with intact stack/prologue.
// Attack-driven call sites clear card still-stealth first; other reveals keep source.
DEFINE_HOOK(0x7036C0, SF_CardStillUncloak, 6) {
    HexRuntime::cardStillUncloak(R->ECX<TechnoClass*>(),R->Stack<DWORD>(0));
    return 0;
}
// Fire() entry covers weapons with DecloakToFire=no and direct script calls.
DEFINE_HOOK(0x6FDD50, SF_CardStillFire, 14) {
    HexRuntime::cardStillAttack(R->ECX<TechnoClass*>());
    return 0;
}
// Run the native mirage update for affected vehicles without changing their shared type.
DEFINE_HOOK(0x736486, SF_MirageUpdate, 6) {
    auto unit=R->ESI<UnitClass*>();
    FixedWing::update(unit);
    return unit && mirageUnits.contains(unit->UniqueID)?0x73649A:0;
}
// The native update still checks movement, nearby detectors, firing and its own timers.
DEFINE_HOOK(0x7468FB, SF_MirageWhenStill, 6) {
    auto unit=R->ESI<UnitClass*>();
    return unit && mirageUnits.contains(unit->UniqueID)?0x74690B:0;
}
void clearCompletedVolleys() {
    if(volleyWeapons.empty()) return;
    unsigned frame=static_cast<unsigned>(Unsorted::CurrentFrame);
    for(auto unit:TechnoClass::Array) if(unit) {
        auto it=volleyWeapons.find(unit->UniqueID);
        if(it!=volleyWeapons.end() && (!alive(unit) || (unit->CurrentBurstIndex==0 && it->second.frame!=frame))) volleyWeapons.erase(it);
    }
}
// 伪装大师：敌方视角隐藏持卡者单位/建筑的原生血条（函数入口 5 字节后直接 ret 0xc）。
DEFINE_HOOK(0x6F64A0,HX_HideHealthBar,5) {
    auto* unit=R->ECX<TechnoClass*>();
    if(unit && HexRuntime::hideHealth(unit)) return 0x70AD9B;
    return 0;
}

// After Ares KeepOnline selects the low-power threshold. Keep all other native checks.
DEFINE_HOOK(0x4555DA,HX_PlatformPower,6) {
    if(HexRuntime::platformOnline(R->ESI<void*>())) R->EDI(0);
    return 0;
}
// Temporary erasure beams resolve hits already delivered, including long-range shots.
DEFINE_HOOK(0x71A82C,HX_PhaseRange,6) {
    if(HexRuntime::phaseBeamActive(R->ESI<void*>())) R->EAX(0);
    return 0;
}

// Ares hits the concrete class virtual ReceiveDamage with both defense and
// passenger checks bypassed. Return before any class-specific death handling.
static DWORD tideGateDamage(REGISTERS* R) {
    if(!R->Stack<BYTE>(0x14) || !R->Stack<BYTE>(0x18) || R->Stack<void*>(0x10)) return 0;
    if(!HexRuntime::tideGateImmune(R->ECX<TechnoClass*>(),R->Stack<WarheadTypeClass*>(0xC),
                                   R->Stack<HouseClass*>(0x1C))) return 0;
    R->EAX(static_cast<int>(DamageState::Unaffected));
    return 0x5F5465; // bare ret 0x1c, before the respective function prologue
}
DEFINE_HOOK(0x517FA0,HX_GateInfantryDamage,6) { return tideGateDamage(R); }
DEFINE_HOOK(0x4165C0,HX_GateAircraftDamage,7) { return tideGateDamage(R); }
DEFINE_HOOK(0x737C90,HX_GateUnitDamage,5) { return tideGateDamage(R); }
