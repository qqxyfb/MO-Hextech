// Process field events only after FrameDriver commits. Native placement can
// fail transiently. Retain the exact unresolved request, never replay cash.
static void pulse(CellStruct cell,hex::Effect effect,hex::Frame now,int duration=35) {
    auto& list=gameCards.pulses;
    std::erase_if(list,[now](const Pulse& p){return p.end<=now;});
    if(list.size()>=128) list.erase(list.begin());
    list.push_back({cell,now,now+std::max(1,duration),effect});
}
static void showTrigger(const hex::TriggerCue& cue,hex::Frame frame) {
    if(cue.house!=gLocal) return;
    const CellStruct cell{short(cue.x),short(cue.y)};
    switch(cue.effect) {
    case hex::Effect::Debt:
        pulse(cell,cue.effect,frame); break;
    case hex::Effect::Loot:
    case hex::Effect::Immortal:
        if(cue.value>0) {
            for(auto& fx:gameCards.pulses) if(fx.amount && fx.cell==cell && fx.start==frame) {
                fx.amount+=cue.value;
                return;
            }
            pulse(cell,cue.effect,frame,32);
            gameCards.pulses.back().amount=cue.value;
        }
        break;
    case hex::Effect::DeathMarch:
        pulse(cell,cue.effect,frame,cue.value); break;
    default: return;
    }
}
static bool freeCell(CellStruct xy,SpeedType speed,MovementZone zone) {
    auto& map=MapClass::Instance;
    if(!map.IsWithinUsableArea(xy,false)) return false;
    auto* cell=map.TryGetCellAt(xy);
    return cell && !cell->GetContent() && !cell->GetBuilding() && !cell->ContainsBridge() &&
        cell->IsClearToMove(speed,false,false,-1,zone,-1,false);
}
template<class Accept> static bool nearby(CellStruct around,int range,Accept accept) {
    for(int r=1;r<=range;++r) for(int dy=-r;dy<=r;++dy) for(int dx=-r;dx<=r;++dx) {
        if(std::max(std::abs(dx),std::abs(dy))!=r) continue;
        CellStruct xy{short(around.X+dx),short(around.Y+dy)};
        if(inBounds(xy.X,xy.Y) && accept(xy)) return true;
    }
    return false;
}
using PlaceNativeCrateFn=bool(__fastcall*)(const CellStruct*);
using RemoveNativeCrateFn=bool(__fastcall*)(const CellStruct*);
static bool placeNativeCrateOn(const CellStruct& pos) {
    return reinterpret_cast<PlaceNativeCrateFn>(0x4A18F0)(&pos);
}
static bool removeNativeCrateOn(const CellStruct& pos) {
    return reinterpret_cast<RemoveNativeCrateFn>(0x4A1AA0)(&pos);
}
static bool giftUnit(HouseClass* owner,TechnoTypeClass* t,CellStruct nearCell,CellStruct* placed,Mission mission) {
    if(!t || !owner) return false;
    const bool aircraft=t->WhatAmI()==AbstractType::AircraftType;
    return nearby(nearCell,t->Naval?48:12,[&](CellStruct pos) {
        if(!freeCell(pos,aircraft?SpeedType::Wheel:t->SpeedType,aircraft?MovementZone::Normal:t->MovementZone)) return false;
        auto* unit=static_cast<FootClass*>(t->CreateObject(owner));
        if(!unit) return false;
        auto where=MapClass::Instance.TryGetCellAt(pos)->GetCoordsWithBridge();
        if(!unit->Unlimbo(where,DirType::North)) {
            unit->UnInit();return false;
        }
        if(placed) *placed=pos;
        unit->QueueMission(aircraft?Mission::Enter:mission,false);
        owner->RecheckTechTree=true;
        log("gift type="+std::string(t->ID)+" house="+std::to_string(owner->ArrayIndex));
        return true;
    });
}
static bool placeBox(hex::Event& e) {
    auto* owner=gHouses[e.house];
    CellStruct center=ownerStartCell(owner);
    for(auto* b:owner->Buildings) if(operational(b) && isConstructionYard(b->Type->ID)) {
        center=CellClass::Coord2Cell(b->GetCenterCoords());break;
    }
    auto& st=gameCards;
    if(e.kind=="UnitCrate" && e.subject.empty()) {
        if(st.supply.empty()) return false;
        st.random=st.random*1664525u+1013904223u;
        // Do not promise a ship on maps with no nearby water.
        for(size_t i=0;i<st.supply.size();++i) {
            auto* type=st.supply[(st.random%st.supply.size()+i)%st.supply.size()];
            if(type->Naval && !nearby(center,40,[&](CellStruct xy) {
                return freeCell(xy,type->SpeedType,type->MovementZone);
            })) continue;
            e.subject=type->ID;break;
        }
        if(e.subject.empty()) return false;
    }
    for(const auto& [dx,dy]:hex::runtime::crateBelowOffsets(18)) {
        CellStruct pos{short(center.X+dx),short(center.Y+dy)};
        if(!inBounds(pos.X,pos.Y)) continue;
        if(!freeCell(pos,SpeedType::Wheel,MovementZone::Normal)) continue;
        auto* cell=MapClass::Instance.TryGetCellAt(pos);
        if(!cell || cell->OverlayTypeIndex>=0) continue;
        bool dup=false;
        for(const auto& box:st.boxes) if(box.cell.X==pos.X && box.cell.Y==pos.Y) {dup=true;break;}
        if(dup) continue;
        if(!placeNativeCrateOn(pos)) continue;
        st.boxes.push_back({pos,e.value,e.subject});
        log("crate placed x="+std::to_string(pos.X)+" y="+std::to_string(pos.Y)+" value="+std::to_string(e.value)+" type="+e.subject);
        return true;
    }
    return false;
}
static bool awardTrackedBox(const Box& box,HouseClass* claimant) {
    if(!claimant || !gDriver) return false;
    if(box.cash) {
        const int seat=seatOf(claimant);
        const auto bonus=seat>=0?gDriver->current().query(hex::House(seat),hex::Category::Other).incomeBP:10000;
        claimant->GiveMoney(int(std::int64_t(box.cash)*bonus/10000));
    } else if(!giftUnit(claimant,TechnoTypeClass::Find(box.model.c_str()),box.cell,nullptr)) return false;
    // Remove the native crate overlay first so native CollectCrate never pays a random reward too.
    removeNativeCrateOn(box.cell);
    const int anim=Powerups::Anims[int(box.cash?Powerup::Money:Powerup::Unit)];
    auto* cell=MapClass::Instance.TryGetCellAt(box.cell);
    if(cell && anim>=0 && anim<AnimTypeClass::Array.Count && AnimTypeClass::Array.Items[anim])
        GameCreate<AnimClass>(AnimTypeClass::Array.Items[anim],cell->GetCoordsWithBridge());
    const int sound=box.cash?RulesClass::Instance->CrateMoneySound:RulesClass::Instance->CrateUnitSound;
    if(claimant==gHouses[gLocal] && sound>=0 && sound<VocClass::Array.Count)
        VocClass::PlayGlobal(sound,0x2000,1.0f);
    log("crate collected house="+std::to_string(claimant->ArrayIndex)+" value="+std::to_string(box.cash)+" type="+box.model);
    return true;
}
static void pickups() {
    auto& boxes=gameCards.boxes;
    if(boxes.empty()) return;
    // Fallback for teleports or units placed directly onto the box without native CollectCrate.
    for(auto it=boxes.begin();it!=boxes.end();) {
        HouseClass* claimant=nullptr;
        hex::Key claimantId=0;
        for(auto* u:TechnoClass::Array) {
            if(!UnitHealth::alive(u) || !u->Owner || u->InLimbo || !u->IsOnMap || u->IsInAir() ||
               (u->WhatAmI()!=AbstractType::Infantry && u->WhatAmI()!=AbstractType::Unit)) continue;
            const auto xy=u->GetMapCoords();
            if(xy.X!=it->cell.X || xy.Y!=it->cell.Y ||
               std::find(gHouses.begin(),gHouses.end(),u->Owner)==gHouses.end()) continue;
            if(!claimant || u->UniqueID<claimantId) {claimant=u->Owner;claimantId=u->UniqueID;}
        }
        if(!claimant) {++it;continue;}
        const Box snapshot=*it;
        if(awardTrackedBox(snapshot,claimant)) it=boxes.erase(it);
        else ++it;
    }
}
static void blast(const hex::Event& e) {
    auto* owner=gHouses[e.house];
    // Play a visual even when every target has moved away during the delay.
    auto* cell=MapClass::Instance.TryGetCellAt(CellStruct{short(e.x),short(e.y)});
    auto* flash=AnimTypeClass::Find("TWLT070");
    if(cell && flash) GameCreate<AnimClass>(flash,cell->GetCoordsWithBridge());
    auto eligible=[&](TechnoClass* u) {
        if(!UnitHealth::alive(u) || !u->Owner || !u->Owner->Type || u->InLimbo || !u->IsOnMap ||
           u->Owner->IsObserver()) return false;
        auto* house=u->Owner;
        if(!hex::runtime::marchTarget(house==owner,owner->IsAlliedWith(house) || house->IsAlliedWith(owner),
            house->IsNeutral(),std::find(gHouses.begin(),gHouses.end(),house)!=gHouses.end(),
            u->IsIronCurtained() || u->BeingWarpedOut)) return false;
        const auto pos=u->GetMapCoords();
        return hex::runtime::marchRange(e,pos.X,pos.Y);
    };
    std::vector<hex::Key> targets;
    for(auto* unit:TechnoClass::Array) if(eligible(unit)) targets.push_back(unit->UniqueID);
    int hits=0,neutral=0;
    for(auto key:targets) {
        TechnoClass* victim=nullptr;
        for(auto* u:TechnoClass::Array) if(u && u->UniqueID==key) {victim=u;break;}
        if(!eligible(victim)) continue;
        const int before=UnitHealth::current(victim);
        const bool civilian=victim->Owner->IsNeutral();
        int damage=e.value;
        victim->ReceiveDamage(&damage,0,RulesClass::Instance->C4Warhead,nullptr,true,false,owner);
        // Damage may have deleted the object or triggered a chain reaction.
        int after=0;
        for(auto* u:TechnoClass::Array) if(u && u->UniqueID==key) {
            if(UnitHealth::alive(u)) after=UnitHealth::current(u);
            break;
        }
        if(after<before) {++hits; if(civilian) ++neutral;}
    }
    log("blast frame="+std::to_string(e.due)+" damage="+std::to_string(e.value)+
        " targets="+std::to_string(targets.size())+" damaged="+std::to_string(hits)+
        " neutralDamaged="+std::to_string(neutral)+" animation="+std::to_string(cell && flash));
}
static constexpr const char* kSupportSuperweapons[4] = {
    "ChronoSphereSpecial", "IronCurtainSpecial", "RageInductorSpecial", "BlasticadeSpecial"
};
static constexpr const char* kOffenseSuperweapons[4] = {
    "LightningStormSpecial", "NukeSpecial", "PsychicDominatorSpecial", "GreatTempestSpecial"
};
static const char* grantOneTimeSuperweapon(HouseClass* owner,const char* const* pool,int index) {
    if(!owner || index<0 || index>3) return nullptr;
    const char* id=pool[index];
    auto* type=SuperWeaponTypeClass::Find(id);
    if(!type) return nullptr;
    auto* power=owner->Supers.GetItemOrDefault(type->ArrayIndex);
    if(!power || !power->Grant(true,false,false)) return nullptr;
    power->SetCharge(100);
    return id;
}
static void dispatchEvents(hex::Frame now) {
    auto& state=gameCards;
    state.combat.prune(now);
    auto& active=state.pulses;
    active.erase(std::remove_if(active.begin(),active.end(),[now](const Pulse& p){return p.end<=now;}),active.end());
    for(auto it=state.pending.begin();it!=state.pending.end();) {
        auto& e=*it;
        if(e.due>now) {++it;continue;}
        HouseClass* owner=(e.house<gHouses.size())?gHouses[e.house]:nullptr;
        if(!owner) {it=state.pending.erase(it);continue;}
        bool done=true;
        if(e.kind=="Explode") blast(e);
        else if(e.kind=="MiteDelivery") {
            auto* mite=UnitTypeClass::Find("NMIN");
            auto deliver=[&](CellStruct cell) {
                while(e.count>0 && giftUnit(owner,mite,cell,nullptr,Mission::Harvest)) --e.count;
            };
            for(auto* b:owner->Buildings) {
                if(!e.count) break;
                if(operational(b) && std::string_view(b->Type->ID)=="FAREFN") deliver(b->GetMapCoords());
            }
            if(e.count) deliver(ownerStartCell(owner));
            done=e.count==0;
        } else if(e.kind=="Crate" || e.kind=="UnitCrate") {
            while(e.count>0 && placeBox(e)) --e.count;
            done=e.count==0;
        } else if(e.kind=="RespawnFighter") {
            auto* t=AircraftTypeClass::Find(e.subject.c_str());
            bool airport=false;
            done=false;
            if(t) for(auto* b:owner->Buildings) {
                if(!operational(b) || !b->Type->Helipad || t->Dock.FindItemIndex(b->Type)<0) continue;
                airport=true;
                CellStruct placed{};
                if(giftUnit(owner,t,b->GetMapCoords(),&placed)) {
                    if(e.house==gLocal) pulse(placed,hex::Effect::AirSupremacy,now,45);
                    done=true;break;
                }
            }
            if(!airport) {log("respawn skipped no airport "+e.subject);done=true;}
        } else if(e.kind=="GrantT4" || e.kind=="ReverseEngineer") {
            if(e.house<8) {
                if(e.kind=="GrantT4") state.trialId[e.house]=e.subject;
                else {
                    if(state.reverseId[e.house]!=e.subject && state.reverseId2[e.house]!=e.subject) {
                        if(state.reverseId[e.house].empty()) {
                            state.reverseId[e.house]=e.subject;
                            state.reverseReady[e.house]=false;
                        } else {
                            state.reverseId2[e.house]=e.subject;
                            state.reverseReady2[e.house]=false;
                        }
                    }
                    state.quota[e.house]=-1;
                }
                state.needOptions[e.house]=true;
            }
            Research::Detail::installBuildLimitChecks();
            owner->RecheckTechTree=true;
            log("license "+e.kind+" house="+std::to_string(e.house)+" type="+e.subject+" count="+std::to_string(e.count));
            const auto* name=state.models.at(e.subject)->name;
            if(e.house==gLocal)
                gPanelStatus="已解锁 "+std::string(name)+(e.kind=="GrantT4"?"":"（无限生产）");
        } else if(e.kind=="ActiveSkill") {
            if(e.subject=="TimeFreeze") startFreeze(gHouses[e.house],now);
            if(e.subject=="ReverseSync") reverseSquad(e.house,e.x,e.y);
            log("active skill house="+std::to_string(e.house)+" skill="+e.subject);
            if(e.house==gLocal) gPanelStatus="主动技能已发动  "+e.subject;
        } else if(e.kind=="GrantSuperweapon") {
            auto* target=gHouses[e.house];
            const char* support=grantOneTimeSuperweapon(target,kSupportSuperweapons,e.value);
            const char* offense=grantOneTimeSuperweapon(target,kOffenseSuperweapons,e.count);
            if(target) {
                target->RecheckTechTree=true;
                if(target==HouseClass::CurrentPlayer) {
                    SidebarClass::Instance.SidebarNeedsRedraw=true;
                    SidebarClass::Instance.SidebarBackgroundNeedsRedraw=true;
                }
            }
            log("grant superweapon house="+std::to_string(e.house)+" support="+(support?support:"-")+
                " offense="+(offense?offense:"-"));
            if(e.house==gLocal)
                gPanelStatus=std::string("已获得一次性超武")+(support?"  支援":"")+(offense?"  攻击":"");
        }
        // CooldownScale is applied by syncResearch from the committed grant.
        if(done) it=state.pending.erase(it);
        else {e.due=now+hex::TicksPerSecond;++it;}
    }
    pickups();
}
