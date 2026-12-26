static void epControl(TechnoClass* u,int h,std::string_view id,EpsilonUnit& m,hex::Frame now) {
    using namespace hex::epsilon;
    const auto& a=alliedSeats[h];
    if(u->CaptureManager && id=="YURIX" && a.has("HX_EP_YURI_01")) {
        u->CaptureManager->InfiniteMindControl=false;
        u->CaptureManager->MaxControlNodes=1;
        // Keep the native link visible for the full hold, even when deselected.
        for(auto* node:u->CaptureManager->ControlNodes)
            if(node && node->Unit && node->Unit->MindControlledBy==u && node->LinkDrawTimer.GetTimeLeft()<=1)
                node->LinkDrawTimer.Start(std::max(2,RulesClass::Instance->MindControlAttackLineFrames));
    } else if(u->CaptureManager && (controller(id) || adept(id))) {
        auto* mgr=u->CaptureManager;
        if(m.capacity<0) m.capacity=mgr->MaxControlNodes;
        int cap=m.capacity;
        if(adept(id) && a.has("HX_E_MIND_05")) cap+=gCatalog->at("HX_E_MIND_05").multiTargetAdd;
        if(controller(id) && a.has("HX_EP_CTRL_03")) cap+=gCatalog->at("HX_EP_CTRL_03").multiTargetAdd;
        mgr->MaxControlNodes=cap;
    }
    auto* master=u->MindControlledBy;
    const auto key=master?master->UniqueID:0;
    if(!master || key==m.master) {m.master=key;return;}
    m.master=key;
    const auto model=epModel(master);
    if(!controller(model) || master->Owner!=u->Owner) return;
    auto& source=gUnitMods[key].epsilon;
    if(model=="YAPSYT" && a.has("HX_EP_TOWER_01") && now>=source.ready) {
        epHeal(master,ep("HX_EP_TOWER_01").v1);source.ready=now+ep("HX_EP_TOWER_01").v2;
    }
    if(model!="YAPSYT" && a.has("HX_EP_CTRL_02") && now>=source.relay) {
        const auto& p=ep("HX_EP_CTRL_02");
        epShield(master,Control,p.v1,p.v2);source.relay=now+p.v3;
    }
    if(a.has("HX_EP_CTRL_05")) epRage(u,true);
}

static void epFortress(TechnoClass* u,EpsilonUnit& m,hex::Frame now) {
    const auto& p=ep("HX_EH_ILK_01");
    auto& slot=m.shields.slots[hex::epsilon::Fortress];
    if(!m.fortress || now-m.lastDamage>=p.v2) {m.fortress=true;slot.hp=p.v1;}
    if(m.shieldAnim && slot.hp>0 && now%15) return;
    if(m.shieldAnim) {
        for(auto* anim:AnimClass::Array) if(anim && anim->UniqueID==m.shieldAnim && anim->OwnerObject==u) {
            if(slot.hp>0) return;
            anim->TimeToDie=true;break;
        }
        m.shieldAnim=0;
    }
    if(slot.hp>0) if(auto* fx=AnimTypeClass::Find("IRKLSHLD")) {
        auto* anim=GameCreate<AnimClass>(fx,u->GetCenterCoords());
        anim->SetOwnerObject(u);m.shieldAnim=anim->UniqueID;
    }
}

static void epStillStealth(TechnoClass* u,int h,EpsilonUnit& m,hex::Frame) {
    const bool allowed=u && u->Owner && alliedSeats[h].has("HX_E_STL_11") && usable(u) &&
        (u->WhatAmI()==AbstractType::Infantry || u->WhatAmI()==AbstractType::Unit) &&
        !u->IsInAir() && u->GetTechnoType() && !u->GetTechnoType()->Naval && !u->Transporter;
    if(!allowed) {m.stillCloak=false;m.stillClock.reset();m.stillPosValid=false;return;}
    const auto pos=u->GetCoords();
    if(!m.stillPosValid) {m.stillPos=pos;m.stillPosValid=true;}
    else {
        // Actual XY displacement only: lingering Destination on blocked/mining/
        // repairing units must not count as movement. Short step/turn pauses are
        // tolerated inside StillClock via Value3 grace ticks.
        const bool xyMoved=pos.X!=m.stillPos.X || pos.Y!=m.stillPos.Y;
        m.stillPos=pos;
        const auto& p=ep("HX_E_STL_11");
        m.stillClock.step(xyMoved,p.v1,p.v2,std::max(0,p.v3));
    }
    m.stillCloak=m.stillClock.active;
}

static void epClearMagnetAnim(EpsilonUnit& m) {
    if(!m.magnetAnim) return;
    AnimClass* target=nullptr;
    for(auto* fx:AnimClass::Array) if(fx && fx->UniqueID==m.magnetAnim) {target=fx;break;}
    m.magnetAnim=0;
    if(target) target->UnInit();
}

static void epFields(TechnoClass* u,int h,std::string_view id,EpsilonUnit& m,hex::Stats& stats,hex::Frame now) {
    const auto& a=alliedSeats[h];
    const auto cell=u->GetMapCoords();
    const bool inf=u->WhatAmI()==AbstractType::Infantry,vehicle=u->WhatAmI()==AbstractType::Unit;
    const bool building=u->WhatAmI()==AbstractType::Building;
    const bool defense=building && static_cast<BuildingClass*>(u)->Type->IsBaseDefense;
    bool cloak=m.hide>now || m.stillCloak,night=false,vortex=false,magnetic=false;
    m.hidden=false;
    for(auto key:epsilonWorld.seats[h].emitters) {
        auto& emitter=gUnitMods[key].epsilon;
        if(emitter.radius<0) {
            if(inf && now%63<8 && around(cell,emitter.cell,-emitter.radius)) healBy(u,8);
            continue;
        }
        if(key==u->UniqueID || !around(cell,emitter.cell,emitter.radius)) continue;
        if(defense && a.has("HX_E_STL_03")) cloak=m.hidden=true;
        if(!building && !u->IsInAir()) {
            auto* wh=WarheadTypeClass::Find(emitter.haze?"StealthHazequadWH":"StealthGeneratorWH");
            if(wh && MapClass::GetTotalDamage(10000,wh,u->GetTechnoType()->Armor,0)!=0) cloak=m.hidden=true;
        }
    }
    for(const auto& q:epsilonWorld.quietEmitters) {
        if(!u->Owner || q.h<0 || q.h>=int(gHouses.size())) continue;
        auto* fieldOwner=gHouses[q.h];
        const bool friendly=u->Owner==fieldOwner ||
            (u->Owner->IsAlliedWith(fieldOwner) && fieldOwner->IsAlliedWith(u->Owner));
        if(!friendly || !around(cell,q.cell,q.radius)) continue;
        if(defense) continue; // Native stealth generators do not cloak buildings here.
        if(!building && !u->IsInAir()) {
            auto* wh=WarheadTypeClass::Find(q.haze?"StealthHazequadWH":"StealthGeneratorWH");
            if(wh && MapClass::GetTotalDamage(10000,wh,u->GetTechnoType()->Armor,0)!=0) cloak=true;
        }
    }
    for(const auto& z:epsilonWorld.zones) {
        if(z.end<=now) continue;
        const bool enemy=opponents(gHouses[z.h],u->Owner);
        switch(z.kind) {
        case EpsilonWorld::Magnetic:
            // The field spares allies. Enemy card holders also have personal immunity.
            if(!magnetic && enemy && (vehicle || inf) && !u->IsInAir() && around(cell,z.cell,4) && !a.has("HX_EP_FIELD_01"))
                if(auto* wh=WarheadTypeClass::Find("MagnetShiftWH"))
                    magnetic=MapClass::GetTotalDamage(10000,wh,u->GetTechnoType()->Armor,0)!=0;
            break;
        case EpsilonWorld::Vortex:
            if(enemy && vehicle && z.excluded!=u->UniqueID && epOrdinary(u) &&
               around(cell,z.cell,ep("HX_EP_MAG_03").v1)) vortex=true;
            break;
        case EpsilonWorld::Nightmare:
            if((enemy || h==z.h) && epOrdinary(u) && around(cell,z.cell,ep("HX_EH_NIGHT_03").v1)) {
                if(enemy) night=true;
                else if(inf && now>=m.nextPulse) {epHeal(u,ep("HX_EH_NIGHT_03").v3);m.nextPulse=now+15;}
            }
            break;
        case EpsilonWorld::Suppression:
            if(!building && h==z.h && around(cell,z.cell,12)) cloak=true;
            break;
        case EpsilonWorld::Storm: break;
        }
    }
    if(magnetic) stats.speedBP=hex::epsilon::scale(stats.speedBP,3000);
    // Native MagnetShiftWH AttachEffect.Animation=TELEMAG visual on affected units.
    // One tracked looping TELEMAG per unit while affected, UnInit on exit/leave.
    if(magnetic && !u->IsInAir()) {
        bool found=false;
        if(m.magnetAnim) for(auto* fx:AnimClass::Array) if(fx && fx->UniqueID==m.magnetAnim) {found=true;break;}
        if(!found) {
            m.magnetAnim=0;
            if(auto* fx=AnimTypeClass::Find("TELEMAG")) {
                auto* anim=GameCreate<AnimClass>(fx,u->GetCenterCoords(),0,255);
                if(anim) {anim->Owner=u->Owner;anim->SetOwnerObject(u);m.magnetAnim=anim->UniqueID;}
            }
        }
    } else epClearMagnetAnim(m);
    m.vortex=vortex;
    if(vortex) stats.speedBP=hex::epsilon::scale(stats.speedBP,ep("HX_EP_MAG_03").v2);
    if(night) stats.firepowerBP=hex::epsilon::scale(stats.firepowerBP,ep("HX_EH_NIGHT_03").v4);
    if((id=="YMIN" || id=="YMON") && a.has("HX_E_STL_04")) cloak=true;
    if(hex::epsilon::shadow(id) && a.has("HX_EH_MIRAGE_03")) {
        if(now<m.exposed) {cloak=false;u->CloakDelayTimer.Start(int(m.exposed-now));}
        else if(u->RearmTimer.GetTimeLeft()>0) cloak=true;
    }
    // Do not restart a field cloak between the engine's firing reveal and
    // the actual shot. Keep mitigation and cloak capability independent.
    const bool dome=a.has("HX_E_STL_03");
    if(!dome) m.ambush={};
    const bool firing=dome && m.ambush.firing(u->Target?u->Target->UniqueID:0,
        u->RearmTimer.GetTimeLeft()>0);
    if(firing && m.hidden && u->CloakDelayTimer.GetTimeLeft()<2)
        u->CloakDelayTimer.Start(2);
    // Register IsCloakable capability BEFORE calling ShouldNotBeCloaked(), because
    // native/Ares ShouldNotBeCloaked queries IsCloakable() -> cardCloakableIds.
    if(cloak) {
        m.cardCloakApplied=true;
        cardCloakableIds.insert(u->UniqueID);
        if(!u->IsUnderEMP() && !u->IsParalyzed() && u->CloakState==CloakState::Uncloaked &&
           !u->ShouldNotBeCloaked() && !(dome && (firing || u->CloakDelayTimer.GetTimeLeft()>0))) {
            if(!dome) u->CloakDelayTimer.Start(0);
            u->Cloak(false);
        }
    } else if(m.cardCloakApplied) {
        m.cardCloakApplied=false;
        cardCloakableIds.erase(u->UniqueID);
        // Never clear another card field, native cloak or Ares AttachEffect cloak.
        if(!u->IsCloakable() && (u->CloakState==CloakState::Cloaked || u->CloakState==CloakState::Cloaking))
            u->Uncloak(false);
    }
    m.cloak=epCloaked(u);
}

static void epsilonUnit(TechnoClass* u,int h,std::string_view id,hex::Stats& stats,UnitMods& mods,hex::Frame now) {
    using namespace hex::epsilon;
    auto& m=mods.epsilon;
    const auto& a=alliedSeats[h];
    auto* type=u->GetTechnoType();
    const int speedBefore=stats.speedBP,fireBefore=stats.firepowerBP;
    m.shields.expire(now);
    if(m.owner>=0 && m.owner!=h) {
        if(m.shieldAnim) for(auto* fx:AnimClass::Array) if(fx && fx->UniqueID==m.shieldAnim) {
            fx->TimeToDie=true;break;
        }
        m.shieldAnim=0;m.shields={};m.beast=m.fortress=false;m.master=0;m.hunt=m.hide=m.rage=0;
        // Keep cardCloakApplied for epFields to release cardCloakableIds cleanly below.
        m.stillCloak=false;m.stillClock.reset();m.stillPosValid=false;
        epClearMagnetAnim(m);
        m.volley=m.extra=m.boost=m.stolen=m.vortex=false;
        m.ambush={};m.cloak=false;m.guard=m.rocket=m.barrage=m.exposed=m.field=0;m.stormEnd=0;
    }
    m.owner=h;
    if(!usable(u)) {
        cardCloakableIds.erase(u->UniqueID);m.cardCloakApplied=false;
        m.ambush={};m.cloak=false;
        m.stillCloak=false;m.stillClock.reset();m.stillPosValid=false;
        epClearMagnetAnim(m);return;
    }
    if(m.landing && !u->HasParachute && !u->IsInAir() && id=="LIBRC" && a.has("HX_EP_LIBRA_02")) {
        epShield(u,Drop,ep("HX_EP_LIBRA_02").v1,ep("HX_EP_LIBRA_02").v2);m.landing=false;
    }
    if(m.rage>now && m.grounded<=now) stats.firepowerBP+=6000;
    if(m.hunt>now) stats.speedBP+=ep("HX_EH_LARIN_04").v1;
    if(epBeast(id) && !m.beast && a.has("HX_E_GENE_11")) {
        m.beast=true;epShield(u,Beast,ep("HX_E_GENE_11").v1);
    }
    if(id=="GOTTER" && a.has("HX_EH_ILK_01")) epFortress(u,m,now);
    if(id=="MARAW" && a.has("HX_EP_RAID_01")) stats.firepowerBP+=ep("HX_EP_RAID_01").v1;
    if(id=="DISK" && a.has("HX_E_STL_09")) {
        if(!u->DrainTarget || !opponents(u->Owner,u->DrainTarget->Owner)) m.repair=0;
        else if(++m.repair>=15) {epHeal(u,ep("HX_E_STL_09").v1);m.repair=0;}
    }
    if(shadow(id) && a.has("HX_EH_MIRAGE_01")) {
        const auto& p=ep("HX_EH_MIRAGE_01");
        if(id=="SHADOW" || m.lastDamage==now || !m.repair) m.repair=now+p.v1;
        if(id=="SHADOWF" && now>=m.repair && now-m.lastDamage>=p.v1) {epHeal(u,p.v3,p.v4);m.repair=now+p.v2;}
    }
    if((id=="YTNK" || id=="YAGGUN") && a.has("HX_E_DEF_01")) {
        if(m.charge<u->GattlingValue && u->Target && m.initialized) u->GattlingRateUp(u->GattlingValue-m.charge);
        m.charge=u->GattlingValue;
    }
    if(id=="TELE" && a.has("HX_EP_MAG_02") && u->Target && u->Target->WhatAmI()==AbstractType::Building) {
        auto* target=static_cast<BuildingClass*>(u->Target);
        if(opponents(u->Owner,target->Owner) && u->IsCloseEnough(target,1) && !u->Deactivated) {
            target->IsBeingRepaired=false;
            gUnitMods[target->UniqueID].foehn.blockRepair=now+2;
        }
    }
    if(id=="YAHCR" && u->SpawnManager && (m.platform || a.has("HX_EP_HELI_01") ||
       a.has("HX_EP_HELI_02") || a.has("HX_EP_HELI_03"))) {
        auto* mgr=u->SpawnManager;
        if(!m.platform) {
            m.platform=true;m.baseRegen=mgr->RegenRate;m.baseReload=mgr->ReloadRate;
        }
        mgr->RegenRate=a.has("HX_EP_HELI_01")?scale(m.baseRegen,ep("HX_EP_HELI_01").v2):m.baseRegen;
        mgr->ReloadRate=a.has("HX_EP_HELI_02")?scale(m.baseReload,ep("HX_EP_HELI_02").v2):m.baseReload;
        if(a.has("HX_EP_HELI_03")) for(auto* node:mgr->SpawnedNodes)
            if(node && node->Unit && node->Status==SpawnNodeStatus::Idle && epModel(node->Unit)=="YAPLN")
                node->Unit->Ammo=node->Unit->Type->Ammo*ep("HX_EP_HELI_03").v2;
    }

    if(id=="VIRUS" || id=="REPU" || id=="VENOM" || id=="BLIGHT") {
        int factor=10000;
        if(id=="VIRUS" && a.has("HX_E_TOX_02")) factor=ep("HX_E_TOX_02").v3;
        if(id=="REPU" && a.has("HX_EP_GRAV_02")) factor=ep("HX_EP_GRAV_02").v4;
        if(id=="VENOM" && a.has("HX_E_GENE_04")) factor=ep("HX_E_GENE_04").v1;
        if(id=="BLIGHT" && a.has("HX_E_STL_06")) factor=ep("HX_E_STL_06").v2;
        auto& timer=u->ReloadTimer;
        if(timer.GetTimeLeft()>m.reload && factor!=10000) timer.Start(std::max(1,scale(timer.GetTimeLeft(),factor)));
        m.reload=timer.GetTimeLeft();
        if((id=="VENOM" || id=="BLIGHT") && factor!=10000 && !m.wing) {
            // Some airport reloads are driven by the dock, not ReloadTimer.
            // Observe native increments so we never credit the same round twice.
            const int cap=id=="BLIGHT"?ep("HX_E_STL_06").v1:type->Ammo;
            const int period=scale(id=="BLIGHT"?90:int(RulesClass::Instance->ReloadRate*900+.5),factor);
            const bool docked=!u->IsInAir() && u->HasAnyLink();
            if(!docked || u->Ammo>=cap) m.airReload=0;
            else if(!m.airReload || u->Ammo>m.ammo) m.airReload=now+period;
            else if(now>=m.airReload && m.reload<=0) {
                ++u->Ammo;m.airReload=now+period;
                u->ReloadTimer.Start(period);m.reload=period;
            }
        }
        if(id=="BLIGHT" && !m.wing && !u->IsInAir() && u->Ammo>=(a.has("HX_E_STL_06")?ep("HX_E_STL_06").v1:type->Ammo)) m.full=true;
    }
    if(trike(id)) {
        const int form=id=="TRIKE"?1:2;
        if(m.form && m.form!=form) {
            if(a.has("HX_ES_TRIKE_01") && now>=m.swift) {
                m.rocket=now+ep("HX_ES_TRIKE_01").v2;m.swift=now+ep("HX_ES_TRIKE_01").v3;
            }
            if(a.has("HX_ES_TRIKE_03")) {
                const auto& p=ep("HX_ES_TRIKE_03");
                if(form==2 && now>=m.nextBurst) {m.barrage=1;m.nextBurst=now+p.v2;}
                if(form==1 && now>=m.nextGuard) {m.guard=now+p.v3;m.nextGuard=now+p.v2;}
            }
        }
        m.form=form;
    }
    if((id=="DRIL" && a.has("HX_E_STL_12")) || (id=="SCAV" && a.has("HX_ES_TYR_02"))) {
        const bool underground=u->InWhichLayer()==::Layer::Underground;
        if(underground && id=="SCAV") stats.speedBP+=ep("HX_ES_TYR_02").v3;
        if(m.submerged && !underground) {
            if(id=="SCAV") addStatus(u,h,"vulnerable",ep("HX_ES_TYR_02").v2,ep("HX_ES_TYR_02").v1);
            else if(now>=m.ready) {m.hide=now+ep("HX_E_STL_12").v1;m.ready=now+ep("HX_E_STL_12").v3;}
        }
        m.submerged=underground;
        if(id=="DRIL" && m.hide>now && u->CurrentMission==Mission::Unload)
            for(auto* rider=u->Passengers.FirstPassenger;rider;rider=static_cast<FootClass*>(rider->NextObject))
                gUnitMods[rider->UniqueID].epsilon.exit=now+2;
    }
    if(m.exit>=now && m.exit && !u->Transporter && a.has("HX_E_STL_12")) {m.hide=now+ep("HX_E_STL_12").v2;m.exit=0;}
    if(u->WhatAmI()==AbstractType::Unit && a.has("HX_ES_HIJACK_01") && !m.stolen &&
       u->HijackerInfantryType>=0 && epOrdinary(u)) {
        auto* thief=InfantryTypeClass::Array.GetItemOrDefault(u->HijackerInfantryType);
        if(thief && std::string_view(thief->ID)=="HIJACKER") {
            m.stolen=true;epHeal(u,ep("HX_ES_HIJACK_01").v1);epShield(u,Hijack,ep("HX_ES_HIJACK_01").v2);
        }
    }
    if(id=="KAOS" && !m.initialized && a.has("HX_ES_MINE_01"))
        for(auto* b:u->Owner->Buildings) if(usable(b) && (epModel(b)=="YATUNL" || epModel(b)=="YAKAOS") &&
            around(u->GetMapCoords(),b->GetMapCoords(),2)) {m.hide=now+ep("HX_ES_MINE_01").v1;break;}
    if(epBeast(id) && !m.initialized) epMutation(u,h,now);
    epControl(u,h,id,m,now);
    epStillStealth(u,h,m,now);
    epFields(u,h,id,m,stats,now);
    m.ammo=u->Ammo;m.initialized=true;
    if(stats.speedBP>speedBefore) stats.speedBP=std::min(std::max(speedBefore,16000),stats.speedBP);
    if(stats.firepowerBP>fireBefore) stats.firepowerBP=std::min(std::max(fireBefore,20000),stats.firepowerBP);
}
