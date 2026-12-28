// Carry the per-vehicle counters through SWPR <-> FASWPR. Existing forms
// are matched first. Replacement requires the same house and footprint.
static void sweepers(int h,FoehnHouse& st,const AlliedSeat& a,hex::Frame now) {
    const bool drops=a.has("HX_FL_V1R_06");
    if(!drops && !a.has("HX_F_V1C_18") && !a.has("HX_FL_V1C_06")) return;
    auto* owner=gHouses[h];
    if(drops && now<=st.sweepUntil && st.sweepUntil) for(auto* plane:AircraftClass::Array) {
        if(!plane || plane->Owner!=owner || !plane->IsAlive || plane->Passengers.NumPassengers!=2 ||
           st.planes.count(plane->UniqueID)) continue;
        auto* first=plane->Passengers.FirstPassenger;
        auto* next=first?static_cast<FootClass*>(first->NextObject):nullptr;
        if(!first || !next || !first->GetTechnoType() || !next->GetTechnoType() ||
           std::string_view(first->GetTechnoType()->ID)!="SWPR" || first->GetTechnoType()!=next->GetTechnoType()) continue;
        for(int n=0;n<2;++n) {
            auto* rider=static_cast<FootClass*>(first->GetTechnoType()->CreateObject(owner));
            if(!rider) break;
            rider->SetLocation(plane->GetCenterCoords());
            if(first->Transporter==plane) rider->Transporter=plane;
            plane->Passengers.AddPassenger(rider);
        }
        int left=plane->Passengers.NumPassengers;
        if(plane->NumParadropsLeft==2) plane->NumParadropsLeft=char(left);
        for(auto* p=plane->Passengers.FirstPassenger;p && left-->0;p=static_cast<FootClass*>(p->NextObject))
            st.airdrop.insert(p->UniqueID);
        st.sweepUntil=0;
        break;
    }
    std::map<hex::Key,TechnoClass*> live;
    for(auto* u:TechnoClass::Array) if(usable(u) && u->Owner==owner) {
        std::string_view id=u->GetTechnoType()->ID;
        if(id=="SWPR" || id=="FASWPR") live.emplace(u->UniqueID,u);
    }
    std::vector<hex::Key> deploy;
    for(auto [key,u]:live) {
        bool building=u->WhatAmI()==AbstractType::Building;
        auto cell=u->GetMapCoords();
        if(!st.sweep.count(key)) {
            FoehnHouse::Sweeper data{};
            for(auto it=st.sweep.begin();it!=st.sweep.end();++it) {
                auto& old=it->second;
                if(old.building==building || live.count(it->first) || now-old.last>10 ||
                   !around(old.cell,cell,1)) continue;
                data=old;st.sweep.erase(it);
                if(!building) {data.boost=now+150;data.range=true;}
                break;
            }
            if(st.airdrop.erase(key)) {data.landing=true;data.attacks=2;}
            data.first=building;
            data.volley=false;
            st.sweep.emplace(key,data);
        }
        auto& m=st.sweep[key];
        m.cell=cell;m.last=now;m.building=building;
        if(!m.landing || !drops || u->HasParachute || u->IsInAir()) continue;
        if(!building && now%15==0 && !static_cast<UnitClass*>(u)->Deploying) deploy.push_back(key);
        if(building && operational(static_cast<BuildingClass*>(u))) {
            m.landing=false;
            u->Cloakable=true;u->CloakDelayTimer.Start(0);u->Cloak(false);
        }
    }
    std::erase_if(st.sweep,[&](const auto& e){return now-e.second.last>10;});
    for(auto key:deploy) if(auto* t=findLive(key)) static_cast<UnitClass*>(t)->TryToDeploy();
}
static void foehnSweepShot(TechnoClass* u,BulletClass* b,const AlliedSeat& a) {
    auto h=seatOf(u->Owner);
    if(h<0) return;
    auto& m=foehnHouses[h].sweep[u->UniqueID];
    const auto now=gDriver->current().frame();
    if(u->CurrentBurstIndex==0 || now-m.shot>45 || !m.shot) {
        m.volley=m.first && now>=m.ready && a.has("HX_F_V1C_18");
        if(m.volley) m.ready=now+225;
        m.first=false;m.range=false;
        m.bonus=m.attacks>0 && a.has("HX_FL_V1R_06");
        if(m.bonus) --m.attacks;
    }
    m.shot=now;
    b->Health=b->Health*(100+75*int(m.volley)+50*int(m.bonus))/100;
}
static void foehnProjection(int h,FoehnHouse& st,hex::Frame now) {
    auto* owner=gHouses[h];
    if(st.decoyAt && now>=st.decoyAt) {
        st.decoyAt=0;
        for(auto id:{"D_KNIGHT","D_COVE"}) for(int i=0;i<15;++i)
            st.gifts.push_back({st.decoy,now+150,id});
        for(auto id:{"KNIGHT","COVE"}) for(int i=0;i<2;++i) {
            auto* type=InfantryTypeClass::Find(id);
            if(!type) continue;
            nearby(st.decoy,8,[&](CellStruct cell) {
                if(!freeCell(cell,type->SpeedType,type->MovementZone)) return false;
                auto* t=type->CreateObject(owner);
                if(!t) return false;
                auto where=MapClass::Instance.TryGetCellAt(cell)->GetCoordsWithBridge();
                where.Z+=768;
                if(t->SpawnParachuted(where)) return true;
                t->UnInit();return false;
            });
        }
    }
    if(now%15==0) {
        auto reveal=[&](CoordStruct p){MapClass::Instance.RevealArea2(&p,7,owner,0,0,0,0,1);};
        for(auto* u:InfantryClass::Array) if(usable(u) && u->Owner==owner) {
            const std::string_view id=u->Type->ID;
            if(id=="D_KNIGHT" || id=="D_COVE") reveal(u->GetCenterCoords());
        }
        std::erase_if(st.reveal,[&](const auto& item){
            if(now>=item.second) return true;
            reveal(item.first);return false;
        });
    }
}
static void trackZephyrDelivery(int h,FoehnHouse& st,hex::Frame now) {
    if(st.beaconUntil && now<=st.beaconUntil) {
        BuildingClass* best=nullptr;
        int nearest=10;
        for(auto* b:BuildingClass::Array) {
            if(!usable(b) || std::string_view(b->Type->ID)!="ZTARGET" || st.oldBeacons.count(b->UniqueID)) continue;
            auto pos=b->GetMapCoords();
            int dx=pos.X-st.beaconCell.X,dy=pos.Y-st.beaconCell.Y;
            const int distance=dx*dx+dy*dy;
            if(distance>=nearest) continue;
            // A blocked drop may be displaced. Prefer the closest issuer
            // when two neutral deliveries appear in the same simulation tick.
            bool claimed=false;
            for(int j=0;j<int(gHouses.size());++j) {
                const auto& other=foehnHouses[j];
                if(other.beacons.count(b->UniqueID)) {claimed=true;break;}
                if(j==h || !other.beaconUntil || other.beaconUntil<now || other.oldBeacons.count(b->UniqueID)) continue;
                int x=pos.X-other.beaconCell.X,y=pos.Y-other.beaconCell.Y;
                if(x*x+y*y<distance) {claimed=true;break;}
            }
            if(!claimed) {best=b;nearest=distance;}
        }
        if(best) {
            st.beacons.insert(best->UniqueID);
            if(st.beaconDurationBP>10000) {
                beaconDecay.emplace(best->UniqueID,hex::runtime::ZephyrDecay{st.beaconDurationBP});
                beacons.push_back({hex::Key(best->UniqueID),now+150,st.beaconDurationBP});
            }
            st.beaconUntil=0;
            log("Zephyr seat="+std::to_string(h)+" robot="+std::to_string(best->UniqueID));
        }
    }
}
static void foehnTracker(int h,FoehnHouse& st,const AlliedSeat& a,hex::Frame now) {
    sweepers(h,st,a,now);
    if(a.has("HX_F_V1C_19")) foehnProjection(h,st,now);
    if(st.detonations.empty()) return;
    auto blasts=std::move(st.detonations);st.detonations.clear();
    auto* weapon=WeaponTypeClass::Find("MadBlastStart");
    if(!weapon || !weapon->Projectile || !weapon->Warhead) return;
    for(auto pos:blasts) {
        auto* cell=MapClass::Instance.TryGetCellAt(pos);
        if(!cell) continue;
        auto* bullet=weapon->Projectile->CreateBullet(cell,nullptr,weapon->Damage,weapon->Warhead,weapon->Speed,weapon->Bright);
        if(!bullet) continue;
        madShots[bullet->UniqueID]=h;
        bullet->SetWeaponType(weapon);
        if(!bullet->MoveTo(pos,BulletVelocity{})) bullet->UnInit();
    }
}
