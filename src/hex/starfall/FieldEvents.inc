// Process field events only after FrameDriver commits. Native placement can
// fail transiently. Retain the exact unresolved request, never replay cash.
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
static bool giftUnit(HouseClass* owner,TechnoTypeClass* t,CellStruct nearCell) {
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
        unit->QueueMission(aircraft?Mission::Enter:Mission::Guard,false);
        owner->RecheckTechTree=true;
        log("gift type="+std::string(t->ID)+" house="+std::to_string(owner->ArrayIndex));
        return true;
    });
}
static bool placeBox(hex::Event& e) {
    auto* owner=gHouses[e.house];
    auto center=ownerStartCell(owner);
    for(auto* b:owner->Buildings) if(operational(b) && isConstructionYard(b->Type->ID)) {
        center=b->GetMapCoords();break;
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
    return nearby(center,18,[&](CellStruct pos) {
        if(!freeCell(pos,SpeedType::Wheel,MovementZone::Normal)) return false;
        auto* cell=MapClass::Instance.TryGetCellAt(pos);
        if(!cell || cell->OverlayTypeIndex>=0) return false;
        for(const auto& box:st.boxes) if(box.cell.X==pos.X && box.cell.Y==pos.Y) return false;
        st.boxes.push_back({pos,e.value,e.subject});
        log("crate placed x="+std::to_string(pos.X)+" y="+std::to_string(pos.Y)+" value="+std::to_string(e.value)+" type="+e.subject);
        return true;
    });
}
static void pickups() {
    auto& boxes=gameCards.boxes;
    if(boxes.empty()) return;
    // Spawning an award mutates TechnoClass::Array. Finish scanning first.
    for(auto it=boxes.begin();it!=boxes.end();) {
        HouseClass* claimant=nullptr;
        for(auto* u:TechnoClass::Array) {
            if(!UnitHealth::alive(u) || !u->Owner || u->InLimbo || !u->IsOnMap || u->IsInAir() ||
               (u->WhatAmI()!=AbstractType::Infantry && u->WhatAmI()!=AbstractType::Unit)) continue;
            const auto xy=u->GetMapCoords();
            if(xy.X!=it->cell.X || xy.Y!=it->cell.Y ||
               std::find(gHouses.begin(),gHouses.end(),u->Owner)==gHouses.end()) continue;
            claimant=u->Owner;break;
        }
        if(!claimant) {++it;continue;}
        if(it->cash) {
            const auto bonus=claimant==gHouses[gLocal]?gDriver->current().query(gLocal,hex::Category::Other).incomeBP:10000;
            claimant->GiveMoney(int(std::int64_t(it->cash)*bonus/10000));
        } else if(!giftUnit(claimant,TechnoTypeClass::Find(it->model.c_str()),it->cell)) {++it;continue;}
        // Keep the fixed reward. The native random crate path would pay a second time.
        const int anim=Powerups::Anims[int(it->cash?Powerup::Money:Powerup::Unit)];
        auto* cell=MapClass::Instance.TryGetCellAt(it->cell);
        if(cell && anim>=0 && anim<AnimTypeClass::Array.Count && AnimTypeClass::Array.Items[anim])
            GameCreate<AnimClass>(AnimTypeClass::Array.Items[anim],cell->GetCoordsWithBridge());
        const int sound=it->cash?RulesClass::Instance->CrateMoneySound:RulesClass::Instance->CrateUnitSound;
        if(claimant==gHouses[gLocal] && sound>=0 && sound<VocClass::Array.Count)
            VocClass::PlayGlobal(sound,0x2000,1.0f);
        log("crate collected house="+std::to_string(claimant->ArrayIndex)+" value="+std::to_string(it->cash)+" type="+it->model);
        it=boxes.erase(it);
    }
}
static void blast(const hex::Event& e) {
    auto* owner=gHouses[e.house];
    std::vector<hex::Key> targets;
    for(auto* unit:TechnoClass::Array) {
        if(!UnitHealth::alive(unit) || unit->InLimbo || !unit->IsOnMap || !unit->Owner ||
           unit->Owner==owner || owner->IsAlliedWith(unit->Owner) || unit->IsIronCurtained() ||
           unit->BeingWarpedOut || std::find(gHouses.begin(),gHouses.end(),unit->Owner)==gHouses.end()) continue;
        auto pos=unit->GetMapCoords();
        const std::int64_t x=pos.X-e.x,y=pos.Y-e.y;
        if((x*x+y*y)*1000000<=std::int64_t(e.radius)*e.radius) targets.push_back(unit->UniqueID);
    }
    for(auto key:targets) {
        TechnoClass* victim=nullptr;
        for(auto* u:TechnoClass::Array) if(u && u->UniqueID==key) {victim=u;break;}
        if(!UnitHealth::alive(victim) || !victim->Owner || victim->Owner==owner ||
           owner->IsAlliedWith(victim->Owner) || victim->IsIronCurtained()) continue;
        int damage=e.value;
        victim->ReceiveDamage(&damage,0,RulesClass::Instance->C4Warhead,nullptr,true,false,owner);
    }
    log("blast damage="+std::to_string(e.value)+" targets="+std::to_string(targets.size()));
}
static void dispatchEvents(hex::Frame now) {
    auto& state=gameCards;
    auto* owner=gHouses[gLocal];
    for(auto it=state.pending.begin();it!=state.pending.end();) {
        auto& e=*it;
        if(e.due>now) {++it;continue;}
        bool done=true;
        if(e.kind=="Explode") blast(e);
        else if(e.kind=="Crate" || e.kind=="UnitCrate") {
            while(e.count>0 && placeBox(e)) --e.count;
            done=e.count==0;
        } else if(e.kind=="RespawnFighter") {
            auto* t=AircraftTypeClass::Find(e.subject.c_str());
            bool airport=false;
            done=false;
            if(t) for(auto* b:owner->Buildings) {
                if(!operational(b) || !b->Type->Helipad || t->Dock.FindItemIndex(b->Type)<0) continue;
                airport=true;
                if(giftUnit(owner,t,b->GetMapCoords())) {done=true;break;}
            }
            if(!airport) {log("respawn skipped no airport "+e.subject);done=true;}
        } else if(e.kind=="GrantT4" || e.kind=="ReverseEngineer") {
            if(e.kind=="GrantT4") state.trialId=e.subject;
            else {state.reverseId=e.subject;state.quota=e.count;}
            Research::Detail::installBuildLimitChecks();
            owner->RecheckTechTree=true;
            state.needOptions=true;
            log("license "+e.kind+" type="+e.subject+" count="+std::to_string(e.count));
            const auto* name=state.models.at(e.subject)->name;
            gPanelStatus="已解锁 "+std::string(name)+(e.kind=="GrantT4"?"":" ×"+std::to_string(e.count));
        }
        // CooldownScale is applied by syncResearch from the committed grant.
        if(done) it=state.pending.erase(it);
        else {e.due=now+hex::TicksPerSecond;++it;}
    }
    pickups();
}
