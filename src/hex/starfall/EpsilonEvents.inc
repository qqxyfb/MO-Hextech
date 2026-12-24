// Changes that can grow or shrink the engine arrays are processed before
// applyStatsToEngine walks them. Work created during a death stays queued.
static void epMutation(TechnoClass* u,int h,hex::Frame now) {
    auto& pending=epsilonWorld.mutations;
    const auto it=std::find_if(pending.begin(),pending.end(),[&](auto& x){
        return x.h==h && x.end>=now && around(x.cell,u->GetMapCoords(),1);
    });
    if(it==pending.end()) return;
    const auto& a=alliedSeats[h];
    if(it->mine) {
        if(a.has("HX_EH_GENE_01")) epShield(u,hex::epsilon::Mine,ep("HX_EH_GENE_01").v1,ep("HX_EH_GENE_01").v2);
    } else {
        if(a.has("HX_EH_LARIN_02")) {
            const auto& p=ep("HX_EH_LARIN_02");
            addStatus(u,h,"firepower",p.v1,p.v3);addStatus(u,h,"vulnerable",p.v2,p.v3);
        }
        if(a.has("HX_EH_LARIN_04")) if(auto* hero=findLive(it->shooter);hero && hero->Owner==u->Owner) {
            const auto& p=ep("HX_EH_LARIN_04");
            gUnitMods[hero->UniqueID].epsilon.hunt=now+p.v2;
            epShield(hero,hex::epsilon::Hunt,p.v3,0,p.v4);
        }
    }
    pending.erase(it);
}
static void epLicenses(int h) {
    const auto& a=alliedSeats[h];
    auto& seat=epsilonWorld.seats[h];
    auto* owner=gHouses[h];
    const int limits=int(a.has("HX_E_BLD_03"))+2*a.has("HX_E_GENE_09")+4*a.has("HX_EH_ILK_03")+
        8*a.has("HX_E_MIND_02");
    if(limits!=seat.limits) {
        seat.limits=limits;owner->RecheckPower=true;owner->RecheckTechTree=true;
    }
    int licenses=0,bit=1;
    for(auto* id:{"YURIX","RHAD","HEPH"}) {
        auto* type=TechnoTypeClass::Find(id);
        if(type && cardLicense(h,type)) {
            licenses|=bit;
            // As for the Soviet mission models, the factory mask only routes
            // the item. The CanBuild override checks the license for each seat.
            if(!(seat.licenses&bit))
                if(auto* factory=BuildingTypeClass::Find(type->WhatAmI()==AbstractType::UnitType?"YAWEAP":"YABRCK"))
                    type->OwnerFlags|=factory->OwnerFlags;
            if(!(seat.licenses&bit) && owner->IsCurrentPlayer()) {
                const auto kind=type->WhatAmI();
                const int index=kind==AbstractType::UnitType?UnitTypeClass::Array.FindItemIndex(static_cast<UnitTypeClass*>(type)):
                    InfantryTypeClass::Array.FindItemIndex(static_cast<InfantryTypeClass*>(type));
                if(index>=0 && SidebarClass::Instance.AddCameo(kind,index)) SidebarClass::Instance.RepaintSidebar(1);
            }
        }
        bit<<=1;
    }
    if(licenses!=seat.licenses) {seat.licenses=licenses;owner->RecheckTechTree=true;}
}
static void epDelayed(hex::Frame now) {
    auto& w=epsilonWorld;
    auto waves=std::move(w.blasts);w.blasts.clear();
    for(auto& x:waves) {
        auto* wh=WarheadTypeClass::Find(x.wh);
        auto* ground=MapClass::Instance.TryGetCellAt(x.cell);
        if(!wh || !ground) continue;
        const auto point=ground->GetCoordsWithBridge();
        auto* source=findLive(x.source);
        if(source && source->Owner!=gHouses[x.h]) source=nullptr;
        MapClass::DamageArea(point,x.damage,source,wh,false,gHouses[x.h]);
        if(auto* anim=MapClass::SelectDamageAnimation(x.damage,wh,ground->LandType,point))
            GameCreate<AnimClass>(anim,point);
    }
    auto bugs=std::move(w.spawns);w.spawns.clear();
    for(auto& x:bugs) if(auto* type=InfantryTypeClass::Find("KAOS")) {
        nearby(x.cell,6,[&](CellStruct xy){
            if(!freeCell(xy,type->SpeedType,type->MovementZone)) return false;
            auto* bug=static_cast<InfantryClass*>(type->CreateObject(gHouses[x.h]));
            if(!bug) return false;
            if(!bug->Unlimbo(MapClass::Instance.TryGetCellAt(xy)->GetCoordsWithBridge(),DirType::North)) {
                bug->UnInit();return false;
            }
            auto& m=gUnitMods[bug->UniqueID].epsilon;
            m.larva=x.larva;m.expire=x.life?now+x.life:0;m.detonate=x.explode;
            if(x.larva) bug->Health=bug->EstimatedHealth=std::max(1,bug->Health/2);
            bug->QueueMission(Mission::Guard,false);return true;
        });
    }
    auto copies=std::move(w.copies);w.copies.clear();
    for(auto [door,original]:copies) {
        auto* vat=static_cast<BuildingClass*>(findLive(door));
        auto* unit=findLive(original);
        if(!vat || !unit || unit->Owner!=vat->Owner || !operational(vat) || !vat->IsPowerOnline()) continue;
        auto* clone=static_cast<InfantryClass*>(unit->GetTechnoType()->CreateObject(vat->Owner));
        if(!clone) continue;
        gUnitMods[clone->UniqueID].epsilon.copy=true;
        if(vat->KickOutUnit(clone,CellStruct::Empty)==KickOutResult::Succeeded) epsilonCloneExit(vat,clone);
        else clone->UnInit();
    }
    auto flights=std::move(w.flights);w.flights.clear();
    for(auto [h,key]:flights) epWing(h,key);
}
static void epZones(hex::Frame now) {
    auto& w=epsilonWorld;
    auto stormZoneActive=[&](const EpsilonWorld::Zone& z) {
        auto* caster=findLive(z.excluded);
        const auto it=gUnitMods.find(z.excluded);
        return now<z.end && caster && caster->Owner==gHouses[z.h] && it!=gUnitMods.end() &&
            hex::epsilon::omegaStormHolding(it->second.epsilon.clone,usable(caster),now,it->second.epsilon.stormEnd);
    };
    // Per-cast trailer lifecycle: claim newly seen LIBRALIGHTX2 trailers once into a
    // storm zone's own ID list. Nearest anchor wins, ties by fixed zone order, so
    // close storms never steal or delete each other's trailers.
    std::vector<int> stormIdx;
    std::vector<CoordStruct> stormAnchor;
    for(int i=0;i<int(w.zones.size());++i) {
        const auto& z=w.zones[i];
        if(z.kind!=EpsilonWorld::Storm) continue;
        stormIdx.push_back(i);
        CoordStruct anchor{};
        bool haveMain=false;
        for(auto* fx:AnimClass::Array) if(fx && fx->UniqueID==z.animation) {
            anchor=fx->GetCoords();haveMain=true;break;
        }
        if(!haveMain) {
            if(auto* caster=findLive(z.excluded)) anchor=caster->GetCenterCoords();
            else if(auto* ground=MapClass::Instance.TryGetCellAt(z.cell)) anchor=ground->GetCoordsWithBridge();
        }
        stormAnchor.push_back(anchor);
    }
    std::set<hex::Key> claimedTrailers;
    for(const auto& z:w.zones) for(auto key:z.extraAnims) claimedTrailers.insert(key);
    auto* stormTrail=AnimTypeClass::Find("LIBRALIGHTX2");
    if(stormTrail && !stormIdx.empty()) {
        for(auto* fx:AnimClass::Array) {
            if(!fx || fx->Type!=stormTrail || claimedTrailers.count(fx->UniqueID)) continue;
            const auto p=fx->GetCoords();
            std::vector<int> dist2(stormIdx.size(),-1);
            for(std::size_t k=0;k<stormIdx.size();++k) {
                const int dx=p.X-stormAnchor[k].X,dy=p.Y-stormAnchor[k].Y;
                if(std::abs(dx)<=1024 && std::abs(dy)<=1024) dist2[k]=dx*dx+dy*dy;
            }
            const int best=hex::epsilon::stormTrailerZone(dist2,1024*1024);
            if(best>=0) {
                w.zones[stormIdx[best]].extraAnims.push_back(fx->UniqueID);
                claimedTrailers.insert(fx->UniqueID);
            }
        }
    }
    // Unified expiry cleanup strictly by recorded UniqueID. Does not require caster
    // or Owner to still exist; also clears stormEnd so lock/DR release same frame.
    std::set<hex::Key> animsToKill;
    for(const auto& z:w.zones) {
        const bool ended=z.kind==EpsilonWorld::Storm ? !stormZoneActive(z) : now>=z.end;
        if(!ended) continue;
        if(z.kind==EpsilonWorld::Storm) {
            const auto it=gUnitMods.find(z.excluded);
            if(it!=gUnitMods.end()) it->second.epsilon.stormEnd=0;
        }
        if(z.animation) animsToKill.insert(z.animation);
        for(auto key:z.extraAnims) animsToKill.insert(key);
    }
    for(auto key:animsToKill)
        for(auto* fx:AnimClass::Array) if(fx && fx->UniqueID==key) {fx->UnInit();break;}
    std::erase_if(w.zones,[&](const auto& z){
        return z.kind==EpsilonWorld::Storm ? !stormZoneActive(z) : now>=z.end;
    });
    std::erase_if(w.mutations,[&](auto& x){return now>x.end;});
    std::erase_if(w.hits,[&](auto& x){return now-x.first.second>450;});
    // Ares may assign permanent control after DamageArea, bypassing the
    // native target filter. Undo only a fresh takeover by this specific cast.
    for(auto& cast:w.dominations) if(cast.fired && !cast.controlled.empty()) {
        for(const auto& [key,index]:cast.controlled) if(auto* t=findLive(key)) {
            if(t->Owner!=gHouses[cast.h] || t->MindControlledBy || !t->MindControlledByAUnit) continue;
            auto* original=HouseClass::Array.GetItemOrDefault(index);
            if(!original || !t->SetOwningHouse(original)) continue;
            t->MindControlledByAUnit=false;
            if(auto* ring=t->MindControlRingAnim) {ring->TimeToDie=true;t->MindControlRingAnim=nullptr;}
        }
        cast.controlled.clear();
    }
    std::erase_if(w.dominations,[&](auto& x){return now-x.start>(x.fired?5:600);});
    for(auto& z:w.zones) {
        if(z.kind!=EpsilonWorld::Storm) continue;
        auto* caster=findLive(z.excluded);
        if(!caster || !usable(caster)) continue;
        const auto pos=caster->GetCenterCoords();
        bool found=false;
        for(auto* fx:AnimClass::Array) if(fx && fx->UniqueID==z.animation) {
            found=true;fx->SetLocation(pos);break;
        }
        if(!found) if(auto* fx=AnimTypeClass::Find("LIBRALIGHT2")) {
            auto* anim=GameCreate<AnimClass>(fx,pos,0,255);
            if(anim) {
                anim->Owner=gHouses[z.h];anim->SetOwnerObject(caster);
                z.animation=anim->UniqueID;
            }
        }
    }
    for(auto& z:w.zones) {
        if(z.kind!=EpsilonWorld::Magnetic || now<z.nextVisual) continue;
        auto* ground=MapClass::Instance.TryGetCellAt(z.cell);
        if(!ground) continue;
        // Native MagnetShift (MagnetShiftSpecial's MAGNET_1 weapon) has ROF=30,
        // Anim=MSHIFT and Warhead=MagnetShiftWH. Spawn MSHIFT on its 30-frame cadence
        // at ground position; IDs are tracked for expiry UnInit. MSHIFT carries
        // native Report=MagnetShiftAttack and no Damage/Warhead of its own.
        const int interval=std::max(1,ep("HX_EP_FIELD_01").v2>0?ep("HX_EP_FIELD_01").v2:30);
        z.nextVisual=now+interval;
        if(auto* fx=AnimTypeClass::Find("MSHIFT")) {
            auto* anim=GameCreate<AnimClass>(fx,ground->GetCoordsWithBridge());
            if(anim) {
                anim->Owner=gHouses[z.h];
                z.extraAnims.push_back(anim->UniqueID);
            }
        }
    }
}
static void epsilonTick(hex::Frame now) {
    auto& w=epsilonWorld;
    w.active=false;
    for(int h=0;h<int(gHouses.size());++h) {
        if(gDriver->current().view(h).side!=2) continue;
        w.active=true;
        auto& seat=w.seats[h];seat.emitters.clear();seat.fleet.clear();seat.libras.clear();
        epLicenses(h);
    }
    // Independent emitters for HX_E_STL_01. Rebuilt for every seat before any
    // early return so the +2 radius applies to both stealth and friendly reduction.
    w.quietEmitters.clear();
    for(auto* u:TechnoClass::Array) {
        if(!u || u->WhatAmI()!=AbstractType::Building || !usable(u) || u->Deactivated || !u->Owner) continue;
        const int h=seatOf(u->Owner);
        if(h<0 || !alliedSeats[h].has("HX_E_STL_01")) continue;
        auto* b=static_cast<BuildingClass*>(u);
        if(!operational(b) || !u->IsPowerOnline()) continue;
        const bool haze=epModel(u)=="YAQUAD";
        if(epModel(u)!="YARIFT" && !haze) continue;
        auto* wh=WarheadTypeClass::Find(haze?"StealthHazequadWH":"StealthGeneratorWH");
        const int base=wh?int(wh->CellSpread+0.5f):(haze?7:9);
        w.quietEmitters.push_back({u->UniqueID,h,u->GetMapCoords(),base+ep("HX_E_STL_01").v1,haze});
    }
    if(!w.active) return;
    epDelayed(now);epZones(now);
    std::vector<hex::Key> expired,released,convert,transports;
    for(auto* u:TechnoClass::Array) {
        if(!u || !u->IsAlive || !u->Owner || !u->GetTechnoType()) continue;
        const auto id=epModel(u);
        if((u->AbstractFlags&AbstractFlags::Foot)!=AbstractFlags::None && usable(u)) {
            auto* foot=static_cast<FootClass*>(u);
            if(epsilonGrindBlocked(u,foot->Destination && foot->Destination->WhatAmI()==AbstractType::Building?
               static_cast<BuildingClass*>(foot->Destination):nullptr)) {
                foot->StopMoving();foot->SetDestination(nullptr,false);foot->SetTarget(nullptr);
                foot->SetArchiveTarget(nullptr);foot->QueueUpToEnter=nullptr;foot->QueueMission(Mission::Guard,true);
            }
        }
        auto& m=gUnitMods[u->UniqueID].epsilon;
        if(m.expire && now>=m.expire) {expired.push_back(u->UniqueID);continue;}
        if(m.returnAt && now>=m.returnAt) released.push_back(u->UniqueID);
        if(auto* bomb=u->AttachedBomb; bomb && bomb->Owner && bomb->OwnerHouse) {
            const auto& cards=alliedFor(bomb->OwnerHouse);
            const auto planter=epModel(bomb->Owner);
            if(planter=="VIRUS" && cards.has("HX_E_TOX_02"))
                bomb->DetonationFrame=bomb->PlantingFrame+ep("HX_E_TOX_02").v1;
            if(planter=="REPU" && cards.has("HX_EP_GRAV_01"))
                bomb->DetonationFrame=bomb->PlantingFrame+ep("HX_EP_GRAV_01").v1;
        }
        int h=seatOf(u->Owner);
        if(h<0 || gDriver->current().view(h).side!=2 || !usable(u)) continue;
        auto& seat=w.seats[h];
        const auto& a=alliedSeats[h];
        m.cell=u->GetMapCoords();
        if(id=="LIBRA" && !m.clone) seat.libras.push_back(u->UniqueID);
        if(id=="GOTTER") seat.fleet.push_back(u->UniqueID);
        if((id=="YARIFT" || id=="YAQUAD") && a.has("HX_E_STL_03") &&
           !u->Deactivated && operational(static_cast<BuildingClass*>(u)) && u->IsPowerOnline()) {
            m.haze=id=="YAQUAD";
            m.radius=m.haze?7:9;
            seat.emitters.push_back(u->UniqueID);
        }
        if(id=="YAMREF" && a.has("HX_E_BLD_03") && operational(static_cast<BuildingClass*>(u))) {
            m.radius=-4;seat.emitters.push_back(u->UniqueID);
        }
        if((id=="DEVO" && a.has("HX_EH_COLOSSUS_03")) || (id=="DEVOD" && a.has("HX_EH_COLOSSUS_04")))
            convert.push_back(u->UniqueID);
        if(u->WhatAmI()==AbstractType::Aircraft && u->Passengers.NumPassengers && !m.manifest) transports.push_back(u->UniqueID);
    }
    for(auto key:transports) if(auto* u=findLive(key)) epManifest(static_cast<AircraftClass*>(u),seatOf(u->Owner),gUnitMods[key].epsilon);
    for(auto key:convert) if(auto* t=findLive(key)) {
        if(auto* type=UnitTypeClass::Find(epModel(t)=="DEVO"?"DEVOD":"DEVO"))
            Research::Detail::Runtime::transformUnit(t,type);
    }
    for(auto key:released) if(auto* t=findLive(key)) {
        auto& m=gUnitMods[key].epsilon;
        auto* owner=HouseClass::Array.GetItemOrDefault(m.release);
        m.release=-1;m.returnAt=0;
        if(owner && !t->MindControlledBy && seatOf(t->Owner)==m.recipient) t->SetOwningHouse(owner);
    }
    for(auto key:expired) if(auto* t=findLive(key)) {
        auto& m=gUnitMods[key].epsilon;
        if(m.detonate && seatOf(t->Owner)>=0) {
            m.blast=true;epBlast(seatOf(t->Owner),t->GetMapCoords(),0,"SpiderBombWH",150);
            epsilonDeath(t,nullptr);
        }
        t->UnInit();
    }
    for(int h=0;h<int(gHouses.size());++h) epPowers(h,now);
}
