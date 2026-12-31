// Observe the actual first animation so an aborted warning never creates hurricanes.
static void resolveTempest(int seat,FoehnHouse::Tempest& pending,hex::Frame now) {
    if(!pending.count) return;
    if(now>pending.expires) { pending={}; return; }
    auto* owner=gHouses[seat];
    auto* vortex=AnimTypeClass::Find("FVORTEX");
    if(!owner || !vortex || !ScenarioClass::Instance) return;
    bool formed=false;
    for(auto* anim:AnimClass::Array) {
        if(!anim || anim->Type!=vortex || (anim->Owner && anim->Owner!=owner)) continue;
        const auto cell=anim->GetMapCoords();
        if(cell.X==pending.center.X && cell.Y==pending.center.Y) { formed=true; break; }
    }
    if(!formed) return;
    const auto cast=pending;
    pending={};
    auto* wind=AnimTypeClass::Find("HURRANIM");
    if(!wind) return;
    const int radius=std::clamp(gCatalog->at("HX_F_V1R_22").base.v1,0,511);
    std::vector<CellStruct> cells;
    for(int y=-radius;y<=radius;++y) for(int x=-radius;x<=radius;++x) {
        if(x*x+y*y>radius*radius) continue;
        const int cx=cast.center.X+x,cy=cast.center.Y+y;
        if(inBounds(cx,cy)) cells.push_back({short(cx),short(cy)});
    }
    // Sample without replacement in scenario RNG order, outside the animation traversal.
    for(int i=0;i<cast.count && !cells.empty();++i) {
        const int index=ScenarioClass::Instance->Random.RandomRanged(0,int(cells.size())-1);
        const auto xy=cells[index];
        cells[index]=cells.back();
        cells.pop_back();
        auto* ground=MapClass::Instance.TryGetCellAt(xy);
        if(!ground) continue;
        // HURRANIM supplies the damage, warhead, loop count and rocker trailer.
        if(auto* fx=GameCreate<AnimClass>(wind,ground->GetCoordsWithBridge())) {
            fx->Owner=owner;
            fx->RemainingIterations=static_cast<byte>(wind->LoopCount);
        }
    }
}

// The effect of EMP and psychedelic warheads is applied after detonation.
// Confirm the native transition on a later tick before awarding a proc.
// Stun/Turmoil grid segments fire once at an intruder. Trigger from both the
// shot callback (the reliable building fire path) and the detonation warhead
// fallback, resolving the segment around the impact when the bullet owner is
// unavailable. Same-kind status merges by max, so both paths never stack.
static void foehnGridWarning(TechnoClass* source,const CoordStruct* at) {
    if(gState!=State::Active || !gDriver) return;
    BuildingClass* grid=nullptr;
    if(source && source->WhatAmI()==AbstractType::Building && source->GetTechnoType()) {
        const std::string_view id=source->GetTechnoType()->ID;
        if(id=="FAFILD" || id=="FACONF") grid=static_cast<BuildingClass*>(source);
    }
    if(!grid && at) {
        const auto cell=CellClass::Coord2Cell(*at);
        for(auto* b:BuildingClass::Array) {
            if(!usable(b) || !b->Type) continue;
            const std::string_view id=b->Type->ID;
            if((id=="FAFILD" || id=="FACONF") && around(b->GetMapCoords(),cell,2)) {grid=b;break;}
        }
    }
    if(!grid || !grid->Owner) return;
    const int h=seatOf(grid->Owner);
    if(h<0 || !alliedSeats[h].has("HX_F_V1C_23")) return;
    for(auto* t:TechnoClass::Array)
        if(usable(t) && t->Owner==grid->Owner && !t->IsInAir() && t->WhatAmI()!=AbstractType::Building &&
           around(t->GetMapCoords(),grid->GetMapCoords(),6)) addStatus(t,h,"firepower",12000,225);
}
// Start only on actual fire. Ground fire and incidental splash cannot start a lock.
static void recordCutterShot(TechnoClass* tower) {
    auto* aim=tower->Target;
    if(!aim || (aim->AbstractFlags&AbstractFlags::Techno)==AbstractFlags::None) return;
    auto* victim=static_cast<TechnoClass*>(aim);
    if(!usable(victim) || !opponents(tower->Owner,victim->Owner)) return;
    const int h=seatOf(tower->Owner);
    const auto& p=gCatalog->at("HX_F_V1R_21").base;
    if(h>=0 && p.v2>0)
        cutterLocks[tower->UniqueID].fire(h,victim->UniqueID,gDriver->current().frame(),p.v2);
}
static void resolveCutterLocks(hex::Frame now) {
    if(cutterLocks.empty()) return;
    const auto& p=gCatalog->at("HX_F_V1R_21").base;
    for(auto it=cutterLocks.begin();it!=cutterLocks.end();) {
        auto& lock=it->second;
        auto* tower=findLive(it->first);
        auto* victim=findLive(lock.target);
        if(!tower || tower->WhatAmI()!=AbstractType::Building || !operational(static_cast<BuildingClass*>(tower)) ||
           tower->Owner!=gHouses[lock.seat] || !alliedSeats[lock.seat].has("HX_F_V1R_21") ||
           !tower->IsPowerOnline() || tower->Deactivated || tower->IsUnderEMP() ||
           !victim || tower->Target!=victim || !opponents(tower->Owner,victim->Owner) ||
           !tower->IsCloseEnough(victim,0)) {
            it=cutterLocks.erase(it);
            continue;
        }
        ++it;
        if(!lock.due(now,p.v2) || victim->IsIronCurtained() || victim->TemporalTargetingMe) continue;
        int damage=hex::foehn::cutterDamage(UnitHealth::read(victim).maximum,p.v1);
        // The HP percentage is already the final amount. Retain native death and kill credit.
        if(damage>0) {
            const auto id=lock.target;
            const auto pos=victim->GetCenterCoords();
            const int before=mindEffectivePoints(victim);
            victim->ReceiveDamage(&damage,0,RulesClass::Instance->C4Warhead,tower,true,false,tower->Owner);
            if(hex::runtime::sufferedLoss(before,mindEffectivePoints(findLive(id)))) {
                cardFlashAt(pos,"XLASREXP2",20,id);
                impactSound(gameCards.laserSounds,id,pos,"AthenaBlast","Explosion13");
            }
        }
    }
}
static void foehnImpact(BulletClass* b,const CoordStruct& pos) {
    if(b && b->WH) {
        const std::string_view w=b->WH->ID;
        if(w=="StunGridWH" || w=="ConfusionWH") foehnGridWarning(b->Owner,&pos);
    }
    auto* u=b->Owner;
    if(!u || !u->Owner || !u->GetTechnoType() || !b->WH || erasedSource(u)) return;
    int h=seatOf(u->Owner);
    if(h<0 || !u->Owner->Type || u->Owner->Type->SideIndex!=3) return;
    const auto& a=alliedSeats[h];
    const std::string_view id=u->GetTechnoType()->ID,wh=b->WH->ID;
    auto now=gDriver->current().frame();
    auto center=CellClass::Coord2Cell(pos);
    if(a.has("HX_F_V1C_26") && (wh=="BondBreakerWH" || wh=="BondEruptionWH")) {
        for(auto* t:BuildingClass::Array) if(usable(t) && opponents(u->Owner,t->Owner) &&
           (b->Target==t || (wh=="BondEruptionWH" && around(center,t->GetMapCoords(),4))) &&
           MapClass::GetTotalDamage(10000,b->WH,t->Type->Armor,0)>0)
            gUnitMods[t->UniqueID].foehn.blockRepair=now+180;
    }
    if(id=="SICALI" && a.has("HX_FH_V1P_06") && b->WeaponType && std::string_view(b->WeaponType->ID)=="HXFAlize") {
        SecondaryBatch wave{h,u->UniqueID,b->WH->ID,{}};
        for(auto* t:InfantryClass::Array) if(usable(t) && t!=b->Target && opponents(u->Owner,t->Owner) &&
            around(t->GetMapCoords(),center,2)) wave.hits.push_back({t->UniqueID,b->Health,false,HitVisual::Alize});
        if(!wave.hits.empty()) {
            if(auto* expl=AnimTypeClass::Find("FSCOMBUST")) GameCreate<AnimClass>(expl,pos);
            secondaryHits.push_back(std::move(wave));
        }
    }
    if(wh=="SpinGeneratorWH" && a.has("HX_F_V1C_13") && id=="FASPIN") {
        for(auto* t:UnitClass::Array) if(usable(t) && t->Owner==u->Owner && !t->Transporter &&
           t->DistanceFrom(u)<=1152 && MapClass::GetTotalDamage(10000,b->WH,t->Type->Armor,0)>0)
            gUnitMods[t->UniqueID].foehn.spin=now+600;
    }
    const bool emp=wh=="BlackoutMissileWH" && a.has("HX_FH_V1P_07");
    const bool confuse=id=="CONF" && wh=="ConfuseWH" && a.has("HX_FH_V1R_10");
    const bool jam=(id=="RACC" || id=="COON") && (wh=="RaccoonWH" || wh=="RaccoonTankWH") && a.has("HX_F_V1R_08");
    if(!emp && !confuse && !jam) return;
    for(auto* t:TechnoClass::Array) {
        if(!usable(t) || !opponents(u->Owner,t->Owner) || !around(center,t->GetMapCoords(),emp?4:1) ||
           t->IsIronCurtained() || MapClass::GetTotalDamage(10000,b->WH,t->GetTechnoType()->Armor,0)<=0) continue;
        if(emp && (t->WhatAmI()!=AbstractType::Building || t->IsUnderEMP())) continue;
        if(confuse && (t->Berzerk || t->WhatAmI()==AbstractType::Building)) continue;
        if(jam && (t->IsUnderEMP() || t->FirepowerMultiplier==0)) continue;
        foehnHouses[h].checks.push_back({t->UniqueID,u->UniqueID,now+2,emp?1:confuse?2:3});
    }
}
static void foehnRelay(TechnoClass* v) {
    auto it=gUnitMods.find(v->UniqueID);
    if(it==gUnitMods.end()) return;
    int h=it->second.foehn.confusedBy;
    if(h<0 || !alliedSeats[h].has("HX_FH_V1R_10") || !opponents(gHouses[h],v->Owner)) return;
    auto* wh=WarheadTypeClass::Find("ConfuseWH");
    if(!wh) return;
    std::vector<TechnoClass*> valid;
    for(auto* t:TechnoClass::Array) {
        if(!usable(t) || t==v || t->Berzerk || t->WhatAmI()==AbstractType::Building ||
           !opponents(gHouses[h],t->Owner) || !around(v->GetMapCoords(),t->GetMapCoords(),5) ||
           t->IsIronCurtained() || t->GetTechnoType()->ImmuneToPsionics ||
           MapClass::GetTotalDamage(10000,wh,t->GetTechnoType()->Armor,0)<=0) continue;
        valid.push_back(t);
    }
    auto rank=[v](auto* t){return std::tuple{t->DistanceFrom(v),t->UniqueID};};
    std::sort(valid.begin(),valid.end(),[&](auto* x,auto* y){return rank(x)<rank(y);});
    for(size_t i=0;i<valid.size() && i<3;++i) {
        auto* t=static_cast<FootClass*>(valid[i]);
        gUnitMods[t->UniqueID].foehn.confusedBy=-1;
        t->GoBerzerk();
        t->BerzerkDurationLeft=180;
    }
}
static void foehnBoid(int h,FoehnHouse& st,const AlliedSeat& a,hex::Frame now) {
    auto* owner=gHouses[h];
    bool retain=a.has("HX_FL_V1C_08"),bank=a.has("HX_FL_V1P_06");
    if(!retain && !bank) {
        if(st.boid) {st.boid=0;st.deployed=false;for(auto& s:st.stock) s={};}
        return;
    }
    TechnoClass* form=nullptr;
    for(auto* u:TechnoClass::Array) if(usable(u) && u->Owner==owner) {
        const std::string_view id=u->GetTechnoType()->ID;
        if(id=="BOID" || id=="FABOID") {form=u;break;}
    }
    if(!form) {
        if(now-st.seen>10) {st.boid=0;st.deployed=false;for(auto& s:st.stock) s={};}
        return;
    }
    bool deployed=form->WhatAmI()==AbstractType::Building;
    if(st.boid!=form->UniqueID && (deployed==st.deployed || !around(st.boidCell,form->GetMapCoords(),2)))
        for(auto& s:st.stock) s={};
    st.boid=form->UniqueID;st.boidCell=form->GetMapCoords();st.seen=now;
    bool restore=!st.deployed && deployed;
    if(!deployed) {
        st.deployed=false;
        if(!retain) for(auto& s:st.stock) s.left=-1;
        return;
    }
    if(!operational(static_cast<BuildingClass*>(form))) return;
    for(auto* sw:owner->Supers) {
        if(!sw || !sw->Type || !sw->IsPresent) continue;
        std::string_view id=sw->Type->ID;
        if(id!="BoidBlitzSpecial" && id!="MADMineSpecial") continue;
        auto& s=st.stock[id=="MADMineSpecial"];
        int period=mercuryPeriod(sw,h);
        int full=std::max(1,sw->Type->RechargeTime);
        auto set=[&](int left) {
            sw->RechargeTimer.Start(left);
            if(!left) sw->SetCharge(100);
            sw->SetReadiness(left==0);
            if(owner->IsCurrentPlayer()) SidebarClass::Instance.RepaintSidebar(1);
        };
        if(restore && retain && s.left>=0) set(s.left);
        if(!restore && bank && s.ready && !sw->IsReady && !sw->IsSuspended &&
           sw->RechargeTimer.GetTimeLeft()>=full-3) {
            s.cooldown=now+150;
            if(s.extra>=period) {s.extra-=period;set(150);}
            else if(s.extra>0) {
                set(std::max(150,int(std::int64_t(full)*(period-s.extra)/period)));
                s.extra=0;
            }
        }
        if(bank && sw->IsReady && now<s.cooldown) set(int(s.cooldown-now));
        if(bank && sw->IsReady && !sw->IsSuspended && !owner->HasLowPower() && s.extra<period*2) ++s.extra;
        s.ready=sw->IsReady;
        s.left=sw->IsReady?0:std::max(0,sw->RechargeTimer.GetTimeLeft());
    }
    st.deployed=true;
}
static void foehnEvents(int h,FoehnHouse& st,const AlliedSeat& a,hex::Frame now) {
    foehnBoid(h,st,a,now);
    const bool gateActive=gHouses[h] && gHouses[h]->FirestormActive;
    if(gateActive && !st.gateWasActive) ++st.gateCast;
    st.gateWasActive=gateActive;
    std::erase_if(st.stasisZones,[&](const FoehnHouse::StasisZone& z) {return now>=z.end;});
    if(now%15==0) for(const auto& z:st.stasisZones) {
        auto* centerCell=MapClass::Instance.TryGetCellAt(z.center);
        if(!centerCell || !gHouses[h]) continue;
        const auto center=centerCell->GetCoordsWithBridge();
        for(auto* t:InfantryClass::Array) {
            if(!usable(t) || t->WhatAmI()!=AbstractType::Infantry || !opponents(gHouses[h],t->Owner)) continue;
            const auto p=t->GetCenterCoords();
            const std::int64_t dx=p.X-center.X,dy=p.Y-center.Y;
            if(dx*dx+dy*dy<=384LL*384) sovietEMP(t,20);
        }
    }
    std::erase_if(st.checks,[&](auto& c) {
        auto* target=findLive(c.target);
        if(!target || !opponents(gHouses[h],target->Owner)) return true;
        auto& victim=gUnitMods[c.target].foehn;
        if(c.kind==1 && target->WhatAmI()==AbstractType::Building && target->IsUnderEMP()) {
            victim.noRepair=true;
            static_cast<BuildingClass*>(target)->IsBeingRepaired=false;
            return true;
        }
        if(c.kind==2 && target->Berzerk) {victim.confusedBy=h;return true;}
        if(c.kind==3 && (target->IsUnderEMP() || target->FirepowerMultiplier==0)) {
            auto* emitter=findLive(c.source);
            if(!emitter || emitter->Owner!=gHouses[h]) return true;
            auto& m=gUnitMods[c.source].foehn;
            if(now>=m.retreat+90 || !m.retreat) m.retreat=now+90;
            if(m.pulse>now) return true;
            auto* wh=WarheadTypeClass::Find("RaccoonTankWH");
            if(!wh) return true;
            SecondaryBatch pulse{h,c.source,wh->ID,{},true};
            for(auto* t:UnitClass::Array) {
                if(!usable(t) || !opponents(gHouses[h],t->Owner) || t->IsInAir() ||
                   (std::string_view(t->Type->ID)=="PROME" && alliedFor(t->Owner).has("HX_FL_V1P_09")) ||
                   t->IsIronCurtained() || !around(target->GetMapCoords(),t->GetMapCoords(),3) ||
                   MapClass::GetTotalDamage(10000,wh,t->Type->Armor,0)<=0 ||
                   gUnitMods[t->UniqueID].foehn.pulseImmune>now) continue;
                m.pulse=now+150;
                auto& other=gUnitMods[t->UniqueID].foehn;
                other.silenced=now+45;other.pulseImmune=now+225;
                if(t!=target) pulse.hits.push_back({t->UniqueID,1,false});
            }
            if(!pulse.hits.empty()) secondaryHits.push_back(std::move(pulse));
            return true;
        }
        return now>=c.end;
    });
}
// Observe the actual gas damage cadence. Never synthesize a second particle
// emitter for synchronized infantry, or heal through a dead source.
static void repairCloud(HouseClass* owner,hex::Frame now) {
    for(auto* sys:ParticleSystemClass::Array) {
        if(!sys || !sys->Type || std::string_view(sys->Type->ID)!="FoehnRepairSys" ||
           !sys->Owner || sys->Owner->WhatAmI()!=AbstractType::Unit) continue;
        auto* source=static_cast<UnitClass*>(sys->Owner);
        if(!usable(source) || source->Owner!=owner) continue;
        const std::string_view model=source->Type->ID;
        if(model!="PROME" && model!="ROACH") continue;
        for(auto* part:sys->Particles) {
            if(!part || !part->Type || part->RemainingDC!=1 || std::string_view(part->Type->ID)!="FoehnRepairPart") continue;
            for(auto* t:InfantryClass::Array) {
                if(!usable(t) || t->Owner!=owner || t->Transporter || !around(part->GetMapCoords(),t->GetMapCoords(),2)) continue;
                const std::string_view id=t->Type->ID;
                if(id!="KINGS" && id!="RAIL" && id!="DEVI" && id!="SYNC_N" && id!="DUPL" &&
                   id!="ZORB_N" && id!="BANE_N") continue;
                auto& m=gUnitMods[t->UniqueID].foehn;
                if(m.repairStep==now) continue;
                m.repairStep=now;
                healBy(t,part->Type->Damage);
            }
        }
    }
}
static void foehnMaintenance(TechnoClass* u,FoehnUnit& m,hex::Frame now) {
    if(!m.maintenance) return;
    if((m.pack && now>=m.pack) || !alliedFor(u->Owner).has("HX_F_V1R_16")) {
        m.maintenance=false;m.pack=0;
        u->QueueMission(Mission::Harvest,false);
        return;
    }
    if(u->CurrentMission!=Mission::Sleep) {
        static_cast<FootClass*>(u)->StopMoving();
        u->SetTarget(nullptr);
        u->QueueMission(Mission::Sleep,false);
    }
    if(m.pack || m.repairStep>now || u->Deactivated || u->IsUnderEMP()) return;
    m.repairStep=now+15;
    std::vector<TechnoClass*> targets;
    for(auto* t:UnitClass::Array) if(usable(t) && t!=u && t->Owner==u->Owner &&
       !t->IsInAir() && !t->Type->Organic && !t->Type->Harvester && foehnCombat(t) &&
       around(u->GetMapCoords(),t->GetMapCoords(),6)) {
        auto hp=UnitHealth::read(t);
        if(hp.current<hp.maximum) targets.push_back(t);
    }
    std::sort(targets.begin(),targets.end(),[&](auto* x,auto* y) {
        auto left=UnitHealth::read(x),right=UnitHealth::read(y);
        const auto diff=std::int64_t(left.current)*right.maximum-std::int64_t(right.current)*left.maximum;
        if(diff) return diff<0;
        return std::tuple{x->DistanceFrom(u),x->UniqueID}<std::tuple{y->DistanceFrom(u),y->UniqueID};
    });
    for(size_t i=0;i<targets.size() && i<4;++i) {
        auto* t=targets[i];
        auto& state=gUnitMods[t->UniqueID].foehn;
        if(state.repairStep==now) continue;
        state.repairStep=now;
        state.craneGlow=now+15;
        healBy(t,std::max(1,UnitHealth::read(t).maximum/20));
    }
}
static void foehnFields(TechnoClass* u,int h,std::string_view id,FoehnUnit& m,hex::Stats& stats,hex::Frame now) {
    const auto& a=alliedSeats[h];
    if(id=="NMIN") foehnMaintenance(u,m,now);
    if(m.retreat>now && a.has("HX_F_V1R_08")) stats.speedBP+=4000;
    if(u->Transporter) m.spin=0;
    if(m.spin && m.spin<=now && now<m.spin+240 && a.has("HX_F_V1C_13")) stats.speedBP+=7500;
    if(u->WhatAmI()!=AbstractType::Building && a.has("HX_F_V1R_17")) {
        const auto& house=foehnHouses[h];
        const auto& gates=house.openGates;
        const bool inside=house.gateWasActive && std::find(gates.begin(),gates.end(),u->GetMapCoords())!=gates.end();
        if(inside && m.gateCastDone!=house.gateCast) {
            m.shields.grant(hex::foehn::Gate,UnitHealth::read(u).maximum,35,now+90*hex::TicksPerSecond);
            m.gateCastDone=house.gateCast;
        }
        m.wall=inside;
    }
    if(id=="MEGA" && a.has("HX_FH_V1P_01")) {
        bool covered=false;
        hex::Key entered=0;
        for(auto* b:u->Owner->Buildings) if(operational(b) && !b->Deactivated &&
           std::string_view(b->Type->ID)=="FAAREN" && around(b->GetMapCoords(),u->GetMapCoords(),18)) {
            const hex::Key key=b->UniqueID;
            if(m.arena==key) covered=true;
            if(m.arenas.insert(key).second && (!entered || key<entered)) entered=key;
        }
        // Remove only the departing tower's shield before granting a new one.
        // Walking out of an overlap is never a second first entry.
        if(!covered) {
            m.arena=entered;
            m.shields.layers[hex::foehn::Arena]={};
            if(entered) m.shields.grant(hex::foehn::Arena,UnitHealth::read(u).maximum,100);
        }
    }
}
