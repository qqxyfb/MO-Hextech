static TechnoClass* epOmegaCaster(int h,int slot,hex::Frame now) {
    if(!alliedSeats[h].has("HX_EP_LIBRA_05")) return nullptr;
    const auto key=epsilonWorld.seats[h].omega[slot].caster;
    const auto it=gUnitMods.find(key);
    if(!key || it==gUnitMods.end() || it->second.epsilon.omegaReady[slot]>now)
        return nullptr;
    auto* caster=findLive(key);
    return caster && caster->Owner==gHouses[h] && hex::epsilon::omegaCasterModel(epModel(caster))?caster:nullptr;
}
// Shared deterministic target selection used both by the pre-consumption
// SpecialPlace check and by actual epsilonPower delivery.
static std::vector<hex::Key> epOmegaBlastTargets(TechnoClass* caster,int h,WarheadTypeClass* wh) {
    if(!caster || !wh || h<0 || h>=int(gHouses.size()) || !gHouses[h]) return {};
    auto* owner=gHouses[h];
    const auto& p=ep("HX_EP_LIBRA_05");
    const int range=std::max(1,p.v5>0?p.v5:16);
    const int count=std::max(1,p.v6>0?p.v6:5);
    const auto cell=caster->GetMapCoords();
    std::vector<std::pair<int,hex::Key>> candidates;
    for(auto* t:TechnoClass::Array) {
        if(!usable(t) || !epGround(t) || !opponents(owner,t->Owner) ||
           !t->GetTechnoType()->LegalTarget || t->CloakState!=CloakState::Uncloaked) continue;
        const auto tcell=t->GetMapCoords();
        if(!around(cell,tcell,range) ||
           MapClass::GetTotalDamage(10000,wh,t->GetTechnoType()->Armor,0)<=0) continue;
        candidates.emplace_back(epDistance(cell,tcell),t->UniqueID);
    }
    return hex::epsilon::omegaTargets(std::move(candidates),count);
}
static void epsilonPower(int h,std::string_view id,CellStruct center,hex::Frame now) {
    const auto& a=alliedSeats[h];
    auto* owner=gHouses[h];
    if(!owner->Type || owner->Type->SideIndex!=2) return;
    if(id=="PsychicDominatorSpecial" && (a.has("HX_E_MIND_09") || a.has("HX_E_MIND_10") || a.has("HX_E_MIND_11"))) {
        epsilonWorld.dominations.push_back({h,center,now,0});
        return;
    }
    if(const int slot=hex::epsilon::omegaSlot(id);slot>=0) {
        auto* caster=epOmegaCaster(h,slot,now);
        if(!caster) return;
        const auto& p=ep("HX_EP_LIBRA_05");
        const bool storm=slot==1;
        auto& state=gUnitMods[caster->UniqueID].epsilon;
        state.omegaReady[slot]=now+std::max(1,storm?p.v2:p.v1);
        const auto cell=caster->GetMapCoords();
        if(storm) {
            const int dur=std::max(1,p.v3);
            state.stormEnd=now+dur;
            if(auto* fx=AnimTypeClass::Find("LIBRALIGHT2")) {
                auto* anim=GameCreate<AnimClass>(fx,caster->GetCenterCoords(),0,255);
                anim->Owner=owner;anim->SetOwnerObject(caster);
                epsilonWorld.zones.push_back({EpsilonWorld::Storm,h,cell,now+dur,caster->UniqueID,anim->UniqueID});
            }
        } else {
            auto* wh=WarheadTypeClass::Find("HXOmegaWH");
            const auto targets=epOmegaBlastTargets(caster,h,wh);
            if(targets.empty() || !wh) return;
            auto* ring=AnimTypeClass::Find("OMGARING2");
            using ApplyEmpFn=void(__stdcall*)(TechnoClass*,TechnoClass*,void*);
            static ApplyEmpFn applyEmp=nullptr;
            static bool empResolved=false;
            if(!empResolved) {
                empResolved=true;
                if(auto* module=GetModuleHandleW(L"Ares.dll"))
                    applyEmp=reinterpret_cast<ApplyEmpFn>(reinterpret_cast<BYTE*>(module)+0x62320);
            }
            void* whExt=*reinterpret_cast<void**>(reinterpret_cast<BYTE*>(wh)+0x1CC);
            int hits=0;
            for(auto key:targets) {
                auto* target=findLive(key);
                if(!usable(target) || !opponents(owner,target->Owner)) continue;
                auto* ground=MapClass::Instance.TryGetCellAt(target->GetMapCoords());
                const auto at=ground?ground->GetCoordsWithBridge():target->GetCenterCoords();
                if(ring) {
                    auto* anim=GameCreate<AnimClass>(ring,at);
                    if(anim) anim->Owner=owner;
                }
                int damage=100;
                target->ReceiveDamage(&damage,0,wh,caster,false,false,owner);
                ++hits;
                if(applyEmp && whExt && usable(target) && target->WhatAmI()==AbstractType::Unit)
                    applyEmp(target,caster,whExt);
            }
            const int sound=VocClass::FindIndex("YuriDeploy");
            if(sound>=0 && sound<VocClass::Array.Count) VocClass::PlayAt(sound,caster->GetCenterCoords());
            if(hits>0 && usable(caster)) {
                const int perHit=std::max(1,UnitHealth::read(caster).maximum/100);
                healBy(caster,perHit*hits);
            }
        }
        return;
    }
    if(id!="VisionSpecial" && id!="IllusionSpecial" && id!="RageInductorSpecial" &&
       id!="KineticBarrierSpecial" && id!="RegenDrugsSpecial" && id!="WonderDrugsSpecial") return;
    for(auto* t:TechnoClass::Array) {
        if(!usable(t) || t->Owner!=owner || !epGround(t)) continue;
        const auto cell=t->GetMapCoords();
        if(id=="VisionSpecial" && a.has("HX_E_MIND_04") && epCombat(t)) {
            const auto& p=ep("HX_E_MIND_04");
            if(around(center,cell,p.v1)) addStatus(t,h,"vulnerable",p.v2,p.v3);
        }
        auto affected=[&](const char* name) {
            auto* wh=WarheadTypeClass::Find(name);
            return wh && epDistance(center,cell)<=wh->CellSpread*wh->CellSpread &&
                MapClass::GetTotalDamage(10000,wh,t->GetTechnoType()->Armor,0)!=0;
        };
        if(id=="RageInductorSpecial" && a.has("HX_E_MIND_08") && affected("RageInductorWH")) epRage(t,false,true);
        if(t->WhatAmI()!=AbstractType::Infantry) continue;
        if(id=="KineticBarrierSpecial" && a.has("HX_EH_BARRIER_01") && affected("KineticBarrierWH"))
            epShield(t,hex::epsilon::Barrier,ep("HX_EH_BARRIER_01").v1,ep("HX_EH_BARRIER_01").v2);
        if((id=="RegenDrugsSpecial" || id=="WonderDrugsSpecial") && a.has("HX_E_BLD_02") &&
           affected(id=="RegenDrugsSpecial"?"RegenWH":"WonderWH")) epHeal(t,ep("HX_E_BLD_02").v1);
    }
}

// Bind control and occupation to the actual delayed warhead, never the cursor.
static int epDominate(CellStruct cell,HouseClass* owner,WarheadTypeClass* native,int damage) {
    const auto now=gDriver->current().frame();
    int best=-1,bestDist2=INT_MAX;
    for(size_t i=0;i<epsilonWorld.dominations.size();++i) {
        const auto& c=epsilonWorld.dominations[i];
        if(c.fired || (owner && (c.h<0 || c.h>=int(gHouses.size()) || gHouses[c.h]!=owner)) ||
           !around(c.cell,cell,1)) continue;
        const int dx=c.cell.X-cell.X,dy=c.cell.Y-cell.Y,d2=dx*dx+dy*dy;
        if(best<0 || d2<bestDist2) {best=int(i);bestDist2=d2;}
    }
    if(best<0) return -1;
    auto& cast=epsilonWorld.dominations[size_t(best)];
    cast.fired=true;cast.start=now;owner=gHouses[cast.h];
    const auto& a=alliedSeats[cast.h];
    if(a.has("HX_E_MIND_09")) {
        cast.building=0;
        const CellStruct cells[2]={cell,cast.cell};
        for(const auto& c:cells) {
            if(cast.building) break;
            auto* ground=MapClass::Instance.TryGetCellAt(c);
            if(!ground) continue;
            auto* b=ground->GetBuilding();
            if(usable(b) && b->Type->Capturable && !b->IsIronCurtained() &&
               b->Owner!=owner && !owner->IsAlliedWith(b->Owner) && !b->Owner->IsAlliedWith(owner))
                cast.building=b->UniqueID;
        }
    }
    const bool shock=a.has("HX_E_MIND_11");
    const bool rage=a.has("HX_E_MIND_10");
    if(shock || rage) {
        // The native offset table ends at 10. Queue direct hits for the
        // extended annulus, or the entire circle for the shock variant.
        const int base=int(native->CellSpread);
        const int radius=base+gCatalog->at(shock?"HX_E_MIND_11":"HX_E_MIND_10").power.rangeAdd;
        const int peak=shock?ep("HX_E_MIND_11").v1:damage;
        SecondaryBatch batch{cast.h,0,shock?"HXShockWH":"DominatorWH",{}};
        for(auto* t:TechnoClass::Array) {
            if(!usable(t) || !opponents(owner,t->Owner)) continue;
            const int d2=epDistance(cell,t->GetMapCoords());
            if(d2>radius*radius || (!shock && (d2<=base*base || t->WhatAmI()!=AbstractType::Building))) continue;
            if(shock && !t->IsMindControlled() && !t->MindControlledByAUnit)
                cast.controlled.emplace_back(t->UniqueID,t->Owner->ArrayIndex);
            int d=0;
            while((d+1)*(d+1)<=d2*10000) ++d;
            const int bp=10000-98*d/radius;
            batch.hits.push_back({t->UniqueID,hex::epsilon::scale(peak,bp),false});
        }
        if(!batch.hits.empty()) secondaryHits.push_back(std::move(batch));
    }
    if(rage) {
        const int radius=RulesClass::Instance->DominatorCaptureRange+gCatalog->at("HX_E_MIND_10").power.rangeAdd;
        std::vector<hex::Key> targets;
        for(auto* t:TechnoClass::Array) if(usable(t) && epGround(t) && opponents(owner,t->Owner) &&
           around(cast.cell,t->GetMapCoords(),radius) && !t->IsIronCurtained() && t->CanBePermaMindControlled())
            targets.push_back(t->UniqueID);
        for(auto key:targets) if(auto* t=findLive(key)) {
            if(!t->SetOwningHouse(owner)) continue;
            t->MindControlledByAUnit=true;
            if(auto* fx=AnimTypeClass::Find("MINDANIMR")) {
                auto* anim=GameCreate<AnimClass>(fx,t->GetCenterCoords());
                anim->SetOwnerObject(t);t->MindControlRingAnim=anim;
            }
            epRage(t,false);
        }
    }
    return cast.h;
}

static void epPowers(int h,hex::Frame now) {
    auto& seat=epsilonWorld.seats[h];
    auto* owner=gHouses[h];
    const bool unlocked=alliedSeats[h].has("HX_EP_LIBRA_05");
    if(!unlocked && !seat.omega[0].caster && !seat.omega[1].caster) return;
    for(int i=0;i<2;++i) {
        auto* type=SuperWeaponTypeClass::Find(i?"HXOmegaStorm":"HXOmegaBlast");
        if(!type) continue;
        auto* sw=owner->Supers.GetItemOrDefault(type->ArrayIndex);
        if(!sw || sw->Type!=type) continue;
        auto& previous=seat.omega[i];
        hex::epsilon::OmegaChoice choice;
        if(unlocked) for(auto* u:InfantryClass::Array) {
            if(!u || u->Owner!=owner || !usable(u) || !hex::epsilon::omegaCasterModel(epModel(u))) continue;
            const auto& m=gUnitMods[u->UniqueID].epsilon;
            choice.consider(u->UniqueID,m.omegaReady[i],now);
        }
        if(!choice.caster) {
            previous={};
            if(sw->IsPresent) {
                sw->Lose();
                if(owner->IsCurrentPlayer()) SidebarClass::Instance.RepaintSidebar(1);
            }
            continue;
        }
        // As for ZephyrBeaconSpecial, there is no granting building. A regular
        // grant is revoked on the next native house availability check.
        const bool grant=!sw->IsPresent;
        if(grant && !sw->Grant(true,false,false)) continue;
        const bool changed=choice.caster!=previous.caster || choice.due!=previous.due;
        previous=choice;
        if(!grant && !changed) continue;
        if(sw->IsSuspended) sw->SetOnHold(false);
        const bool ready=choice.due==0;
        // Let the native timer run between casts. Rebind only when a one-shot
        // is granted again, the selected caster changes or the charge matures.
        if(grant || sw->IsReady!=ready || !ready) {
            sw->SetCharge(ready?100:0);
            sw->SetReadiness(ready);
            if(!ready) sw->RechargeTimer.Start(int(choice.due-now));
        }
        if(owner->IsCurrentPlayer()) {
            if(grant) SidebarClass::Instance.AddCameo(AbstractType::Special,type->ArrayIndex);
            SidebarClass::Instance.RepaintSidebar(1);
        }
    }
}
static void epManifest(AircraftClass* plane,int h,EpsilonUnit& state) {
    if(state.manifest || plane->Passengers.NumPassengers!=3) return;
    auto* first=plane->Passengers.FirstPassenger;
    auto model=epModel(first);
    if(model!="HIJACKER" && model!="LIBRC") return;
    const bool libra=model=="LIBRC";
    auto* card=libra?"HX_EP_LIBRA_02":"HX_ES_HIJACK_01";
    if(!alliedSeats[h].has(card)) return;
    for(auto* p=first;p;p=static_cast<FootClass*>(p->NextObject)) if(epModel(p)!=model) return;
    state.manifest=true;
    const int extra=gCatalog->at(card).power.countAdd;
    for(int i=0;i<extra;++i) {
        auto* rider=static_cast<FootClass*>(first->GetTechnoType()->CreateObject(plane->Owner));
        if(!rider) break;
        rider->SetLocation(plane->GetCenterCoords());
        if(first->Transporter==plane) rider->Transporter=plane;
        plane->Passengers.AddPassenger(rider);
    }
    if(plane->NumParadropsLeft==3) plane->NumParadropsLeft=char(plane->Passengers.NumPassengers);
    if(libra) for(auto* p=plane->Passengers.FirstPassenger;p;p=static_cast<FootClass*>(p->NextObject))
        gUnitMods[p->UniqueID].epsilon.landing=true;
}
static void epWing(int h,hex::Key key) {
    auto* target=findLive(key);
    auto* type=AircraftTypeClass::Find("BLIGHT");
    if(!type || !target || !opponents(gHouses[h],target->Owner)) return;
    auto& map=MapClass::Instance;
    const auto dest=target->GetMapCoords();
    auto pos=map.PickCellOnEdge(Edge::North,dest,dest,SpeedType::Winged,false,MovementZone::Normal);
    auto* cell=map.TryGetCellAt(pos);
    if(!cell) return;
    auto* wing=static_cast<AircraftClass*>(type->CreateObject(gHouses[h]));
    if(!wing) return;
    auto point=cell->GetCoordsWithBridge();point.Z+=type->FlightLevel;
    if(!wing->Unlimbo(point,DirType::South)) {wing->UnInit();return;}
    auto& m=gUnitMods[wing->UniqueID].epsilon;
    m.wing=true;m.expire=gDriver->current().frame()+900;
    wing->Ammo=ep("HX_E_STL_08").v1;
    wing->SetTarget(target);wing->SetDestination(target,true);wing->QueueMission(Mission::Attack,false);
}
