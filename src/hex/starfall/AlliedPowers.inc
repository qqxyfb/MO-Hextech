// A launch notification alone is insufficient. Require a spent, previously ready charge.
struct PendingPower {int seat,index; CellStruct cell,source{}; int warpKind=0; std::set<hex::Key> existing{};};
struct WarpArrival {CellStruct target; hex::Frame deadline;};
static std::map<hex::Key,WarpArrival> arrivals;
static void protectArrivals(hex::Frame now) {
    if(arrivals.empty()) return;
    std::erase_if(arrivals,[&](const auto& p){return now>=p.second.deadline;});
    for(auto* t:UnitClass::Array) {
        if(!usable(t) || t->IsImmobilized || t->WarpingOut) continue;
        auto it=arrivals.find(t->UniqueID);
        if(it==arrivals.end() || !around(it->second.target,t->GetMapCoords(),1)) continue;
        gUnitMods[t->UniqueID].immune=now+75;
        arrivals.erase(it);
    }
}
struct Burn {int seat; CellStruct center; hex::Frame start;};
static std::vector<Burn> burns;
struct Beacon {CellStruct center; hex::Frame until; int durationBP; hex::Key building=0;};
static std::vector<Beacon> beacons;
static int mercuryPeriod(SuperClass* sw,int seat) {
    auto bp=gDriver->current().query(hex::House(seat),hex::Category::Superweapon).cooldownBP;
    auto factor=gDriver->current().queryPower(hex::House(seat),sw->Type->ID).cooldownBP;
    return std::max(1,int(std::int64_t(sw->Type->RechargeTime)*std::max(3500,bp*factor/10000)/10000));
}
// Use the existing foundation validator and keep the original object, orders
// and health. Place() would repeat construction gifts, so never call it here.
static void expandLift(const PendingPower& cast) {
    auto* owner=gHouses[cast.seat];
    if(!alliedSeats[cast.seat].has("HX_A_CHR_20")) return;
    std::vector<hex::Key> outer;
    for(auto* b:owner->Buildings) {
        if(!operational(b) || b->WarpingOut || b->IsImmobilized || b->BeingWarpedOut ||
           b->IsBeingManipulated || b->Factory || b->HasAnyLink() || b->BunkerLinkedItem ||
           b->Passengers.NumPassengers || b->Occupants.Count || b->SpawnManager || b->SlaveManager ||
           b->CaptureManager || b->TemporalTargetingMe || b->IsMindControlled() ||
           b->Type->ConstructionYard || !BuildingSpawn::supported(b->Type)) continue;
        bool upgraded=false;
        for(auto* upgrade:b->Upgrades) if(upgrade) upgraded=true;
        if(upgraded) continue;
        const auto pos=b->GetMapCoords();
        const int x=pos.X-cast.source.X,y=pos.Y-cast.source.Y;
        if(hex::runtime::chronoFootprint(x,y,5) && !hex::runtime::chronoFootprint(x,y,3))
            outer.push_back(b->UniqueID);
    }
    for(auto key:outer) if(auto* t=findLive(key)) {
        if(t->Owner!=owner || t->WhatAmI()!=AbstractType::Building) continue;
        auto* b=static_cast<BuildingClass*>(t);
        const auto pos=b->GetMapCoords();
        CellStruct dest{short(cast.cell.X+pos.X-cast.source.X),short(cast.cell.Y+pos.Y-cast.source.Y)};
        if(!BuildingSpawn::available(b->Type,owner,dest)) continue;
        const auto origin=b->Location,point=MapClass::Instance.GetCellAt(dest)->GetCoords();
        const auto mission=b->CurrentMission,suspended=b->SuspendedMission,queued=b->QueuedMission;
        const int status=b->MissionStatus,elapsed=b->MissionAccumulateTime,start=b->CurrentMissionStartTime;
        const auto update=b->UpdateTimer;
        const int mode=b->BState,next=b->QueueBState;
        const bool ready=b->IsReadyToCommence;
        if(!b->Limbo()) continue;
        if(!b->Unlimbo(point,DirType::North) && !b->Unlimbo(origin,DirType::North)) {
            log("chrono lift rollback failed id="+std::to_string(key));continue;
        }
        b->BeginMode(static_cast<BStateType>(mode));
        b->CurrentMission=mission;b->SuspendedMission=suspended;b->QueuedMission=queued;
        b->MissionStatus=status;b->CurrentMissionStartTime=start;b->MissionAccumulateTime=elapsed;
        b->UpdateTimer=update;b->QueueBState=next;b->IsReadyToCommence=ready;
        owner->RecheckTechTree=true;owner->RecheckPower=true;
    }
}
static void expandWarp(const PendingPower& cast,hex::Frame now) {
    auto* house=gHouses[cast.seat];
    const auto& a=alliedSeats[cast.seat];
    if(cast.warpKind==2) {expandLift(cast);return;}
    if(cast.warpKind!=1 || (!a.has("HX_A_CHR_12") && !a.has("HX_A_CHR_20"))) return;
    if(a.has("HX_A_CHR_20")) for(auto* sw:house->Supers)
        if(sw && sw->Type && sw->IsPresent && !sw->IsReady && std::string_view(sw->Type->ID)=="ChronoboostSpecial")
            sw->RechargeTimer.TimeLeft-=std::max(0,sw->RechargeTimer.GetTimeLeft()/2);
    for(auto [key,dest]:a.warpTargets) arrivals[key]={dest,now+450};
    std::vector<hex::Key> outer;
    int count=0;
    for(auto* t:UnitClass::Array) {
        if(!t || !t->Owner || (t->Owner!=house && !house->IsAlliedWith(t->Owner))) continue;
        auto cell=t->GetMapCoords();
        if(t->ChronoWarpedByHouse==house && (t->IsImmobilized || t->WarpingOut || t->BeingWarpedOut)) {
            auto dest=CellClass::Coord2Cell(t->ChronoDestCoords);
            if(around(cast.cell,dest,3)) {
                arrivals[t->UniqueID]={dest,now+450};
                ++count;
            }
            continue;
        }
        if(!usable(t) || t->IsInAir() || t->IsImmobilized || t->Type->Naval || t->Type->HunterSeeker) continue;
        int x=cell.X-cast.source.X,y=cell.Y-cast.source.Y;
        if(hex::runtime::chronoFootprint(x,y,4) && !hex::runtime::chronoFootprint(x,y,3))
            outer.push_back(t->UniqueID);
    }
    for(auto key:outer) if(auto* t=findLive(key)) {
        if(count>=16) break;
        auto from=t->GetMapCoords();
        if(warpNearby(t,short(cast.cell.X+from.X-cast.source.X),short(cast.cell.Y+from.Y-cast.source.Y),1)) {
            arrivals[key]={{short(cast.cell.X+from.X-cast.source.X),short(cast.cell.Y+from.Y-cast.source.Y)},now+450};
            ++count;
        }
    }
}
static void launchSeekers(int seat,int count,CellStruct target) {
    auto* type=UnitTypeClass::Find("SUNB");
    auto* owner=gHouses[seat];
    if(!type || !type->HunterSeeker || count<=0) return;
    std::vector<CellStruct> starts;
    for(auto* b:owner->Buildings) if(operational(b) && !b->Deactivated &&
        (std::string_view(b->Type->ID)=="GAWEAP" || std::string_view(b->Type->ID)=="GAWEAPB"))
        starts.push_back(b->GetMapCoords());
    int launched=0;
    for(auto origin:starts) for(int i=0;i<count;++i) {
        TechnoClass* best=nullptr;
        int distance=INT_MAX;
        for(auto* t:TechnoClass::Array) {
            if(!usable(t) || !opponents(owner,t->Owner) || !t->GetTechnoType()->LegalTarget ||
                t->IsInAir() || t->GetTechnoType()->Insignificant) continue;
            const auto p=t->GetMapCoords();
            int dx=p.X-target.X,dy=p.Y-target.Y,d=dx*dx+dy*dy;
            if(d<distance || (d==distance && best && t->UniqueID<best->UniqueID)) {best=t;distance=d;}
        }
        if(!best) continue;
        // The native special launches from a factory, whose center cell is occupied.
        // Start each additional seeker at the nearest clear cell around that factory.
        CellClass* start=nullptr;
        for(int r=1;r<=4 && !start;++r)
            for(int y=-r;y<=r && !start;++y) for(int x=-r;x<=r && !start;++x) {
                if(std::max(std::abs(x),std::abs(y))!=r) continue;
                CellStruct xy{short(origin.X+x),short(origin.Y+y)};
                if(!MapClass::Instance.IsWithinUsableArea(xy,false)) continue;
                auto* candidate=MapClass::Instance.TryGetCellAt(xy);
                if(candidate && !candidate->GetContent() && !candidate->GetBuilding() &&
                   candidate->IsClearToMove(type->SpeedType,false,false,-1,type->MovementZone,-1,false))
                    start=candidate;
            }
        if(!start) continue;
        auto* u=static_cast<UnitClass*>(type->CreateObject(owner));
        if(!u) continue;
        auto point=start->GetCoordsWithBridge();point.Z+=400;
        if(!u->Unlimbo(point,DirType::North)) {u->UnInit();continue;}
        u->SetTarget(best);
        u->SetDestination(best,true);
        u->QueueMission(Mission::Attack,false);
        ++launched;
    }
    log("hunter seeker bonus seat="+std::to_string(seat)+" requested="+
        std::to_string(count*int(starts.size()))+" launched="+std::to_string(launched));
}
static void tickZones(hex::Frame now) {
    for(const auto& field:gCryoFields) if(field.damageDue(now)) {
        const int seat=field.shot.seat;
        SecondaryBatch batch{seat,0,"CryomineBombWH",{},true};
        for(auto* t:TechnoClass::Array) {
            if(!usable(t) || t->IsInAir() || t->WhatAmI()==AbstractType::Building) continue;
            auto p=t->GetMapCoords();
            if(field.contains(now,p.X,p.Y,opponents(gHouses[seat],t->Owner),true))
                batch.hits.push_back({t->UniqueID,6,false});
        }
        if(!batch.hits.empty()) secondaryHits.push_back(std::move(batch));
    }
    for(auto it=burns.begin();it!=burns.end();) {
        if(now>it->start && (now-it->start)%15==0) {
            SecondaryBatch batch{it->seat,0,"MercuryStrikeWH",{},true};
            for(auto* t:TechnoClass::Array) if(usable(t) && opponents(gHouses[it->seat],t->Owner) &&
                !t->IsInAir() && around(it->center,t->GetMapCoords(),4))
                batch.hits.push_back({t->UniqueID,15,false});
            if(!batch.hits.empty()) secondaryHits.push_back(std::move(batch));
        }
        if(now>=it->start+150) it=burns.erase(it);else ++it;
    }
    for(auto it=beacons.begin();it!=beacons.end();) {
        if(!it->building) for(auto* b:BuildingClass::Array) if(b && b->Type && b->IsAlive &&
           std::string_view(b->Type->ID)=="ZTARGET" && b->GetMapCoords()==it->center) {
            it->building=b->UniqueID;break;
        }
        bool done=now>=it->until;
        if(it->building) for(auto* anim:AnimClass::Array)
            if(anim && anim->Type && anim->OwnerObject && anim->OwnerObject->UniqueID==it->building &&
               std::string_view(anim->Type->ID)=="HOURGLSS" && anim->Animation.Rate>0) {
                auto& stage=anim->Animation;
                stage.Rate=std::max(1,(stage.Rate*it->durationBP+5000)/10000);
                done=true;break;
            }
        if(done) it=beacons.erase(it);else ++it;
    }
}
static std::vector<PendingPower> alliedPowers;
struct DropZone {
    int seat;
    CellStruct center;
    hex::Frame end;
    int pairs=0;
    bool vehicles=false,cavalry=false;
    std::map<hex::Id,int> left;
    std::set<hex::Key> existing;
};
static std::vector<DropZone> drops;
struct ShieldZone {int seat; CellStruct center; hex::Frame end; int tier;};
static std::vector<ShieldZone> shieldZones;
// Use the native paradrop cargo list. The plane controls the release point,
// stagger, parachutes and loss of undelivered cargo if it gets shot down.
static bool boardAirborne(const DropZone& zone) {
    auto* owner=gHouses[zone.seat];
    const int base=zone.vehicles?5:10;
    for(auto* plane:AircraftClass::Array) {
        if(!plane || plane->Owner!=owner || !plane->IsAlive || !plane->Type ||
           zone.existing.count(plane->UniqueID) || plane->Passengers.NumPassengers!=base ||
           !std::string_view(plane->Type->ID).starts_with("PDPLANE")) continue;
        int gi=0,guardian=0;
        auto* first=plane->Passengers.FirstPassenger;
        int left=plane->Passengers.NumPassengers;
        for(auto* p=first;p && left-->0;p=static_cast<FootClass*>(p->NextObject)) {
            const std::string_view model=p->GetTechnoType()->ID;
            gi+=model==(zone.vehicles?"FV":"E1"); guardian+=model==(zone.vehicles?"AHMV":"GGI");
        }
        if(zone.vehicles ? !hex::runtime::houndManifest(base,gi,guardian) :
                           !hex::runtime::americanManifest(base,gi,guardian)) continue;
        const bool linked=first && first->Transporter==plane;
        auto board=[&](TechnoTypeClass* type) {
            if(!type) return;
            auto* passenger=static_cast<FootClass*>(type->CreateObject(owner));
            if(!passenger) return;
            passenger->SetLocation(plane->GetCenterCoords());
            if(linked) passenger->Transporter=plane;
            plane->Passengers.AddPassenger(passenger);
        };
        if(zone.vehicles) {
            for(int n=0;n<2;++n) board(UnitTypeClass::Find("ETNK"));
            if(zone.cavalry) {board(UnitTypeClass::Find("ABRM"));board(UnitTypeClass::Find("AERO"));}
        } else for(int i=0;i<zone.pairs;++i)
            for(int n=0;n<2;++n) board(InfantryTypeClass::Find(hex::runtime::airbornePairs[i]));
        if(plane->NumParadropsLeft==base) plane->NumParadropsLeft=char(plane->Passengers.NumPassengers);
        left=plane->Passengers.NumPassengers;
        for(auto* p=plane->Passengers.FirstPassenger;p && left-->0;p=static_cast<FootClass*>(p->NextObject)) {
            p->Veterancy.SetElite();
            gUnitMods[p->UniqueID].reinforcement=1;
        }
        log("airborne seat="+std::to_string(zone.seat)+" plane="+std::to_string(plane->UniqueID)+
            " aboard="+std::to_string(plane->Passengers.NumPassengers));
        return true;
    }
    return false;
}
static void spendMercury(SuperClass* sw,AlliedSeat& a,int seat) {
    const int period=mercuryPeriod(sw,seat);
    const int left=a.reserve.spend(period);
    if(!left) {
        sw->RechargeTimer.Start(0);
        sw->SetCharge(100);
        sw->SetReadiness(true);
        if(sw->Owner->IsCurrentPlayer()) SidebarClass::Instance.RepaintSidebar(1);
    } else if(left<period) {
        const int native=std::max(1,int(std::int64_t(left)*sw->Type->RechargeTime/period));
        sw->RechargeTimer.TimeLeft+=native-sw->RechargeTimer.GetTimeLeft();
    }
    a.mercuryReady=sw->IsReady;
    log(std::string(sw->Type->ID)+" seat="+std::to_string(seat)+" remaining="+std::to_string(left));
}
static void applyAlliedPower(const PendingPower& cast,SuperClass* sw,hex::Frame now) {
    auto* owner=gHouses[cast.seat];
    const std::string_view id=sw->Type->ID;
    auto& a=alliedSeats[cast.seat];
    const auto p=gDriver->current().queryPower(hex::House(cast.seat),sw->Type->ID);
    epsilonPower(cast.seat,id,cast.cell,now);
    sovietPower(cast.seat,id,cast.cell,cast.existing,now,p.priceBP);
    const int full=id=="KnightfallSpecial"?4000:id=="AmericanParaDropSpecial"?1000:id=="BloodhoundsSpecial"?1500:
        id=="PaladinAidSpecial"?2600:id=="ZephyrBeaconSpecial"?500:
        id=="MercurySpecial" || id=="HunterSeekerSpecial" || id=="GlacialScreenSpecial" || id=="ChronoboostSpecial"?800:0;
    if(full && p.priceBP<10000) owner->GiveMoney(full*(10000-p.priceBP)/10000);
    auto& state=foehnHouses[cast.seat];
    if(id=="SpinbladeSpecial") {
        state.spinCast=state.freeSpin?-1:now;
    }
    if(id=="SweeperDropSpecial" && a.has("HX_FL_V1R_06")) {
        state.sweepUntil=now+600;state.planes=cast.existing;
    }
    if(id=="DecoyTeamSpecial" && a.has("HX_F_V1C_19")) {
        owner->GiveMoney(600);
        state.decoyAt=now+20;state.decoy=cast.cell;
    }
    if(id=="ReconSortieSpecial" && a.has("HX_F_V1C_26")) {
        for(auto* t:BuildingClass::Array) if(usable(t) && opponents(owner,t->Owner) &&
            around(t->GetMapCoords(),cast.cell,8) && t->IsClearlyVisibleTo(owner))
            gUnitMods[t->UniqueID].foehn.recon[cast.seat]=now+375;
    }
    if(cast.warpKind) expandWarp(cast,now);
    if(id=="HunterSeekerSpecial") launchSeekers(cast.seat,p.countAdd,cast.cell);
    if(id=="ZephyrBeaconSpecial" && p.durationBP>10000) beacons.push_back({cast.cell,now+150,p.durationBP});
    if(id=="ChronoboostSpecial" && (a.has("HX_A_CHR_03") || a.has("HX_A_CHR_20"))) {
        for(auto* t:TechnoClass::Array) if(usable(t) && (t->Owner==owner || owner->IsAlliedWith(t->Owner)) &&
            t->WhatAmI()!=AbstractType::Building && around(cast.cell,t->GetMapCoords(),4)) {
            auto& m=gUnitMods[t->UniqueID];
            m.boostNativeEnd=now+450;
            m.boostEnd=now+450*p.durationBP/10000;
        }
    }
    if(id=="GlacialScreenSpecial") {
        int tier=a.has("HX_PA_CRYO_21")?3:a.has("HX_PA_CRYO_11")?2:a.has("HX_PA_CRYO_02")?1:0;
        if(tier) {
            const int duration=420*p.durationBP/10000;
            if(tier==3) shieldZones.push_back({cast.seat,cast.cell,now+duration,4});
            for(auto* t:UnitClass::Array) if(usable(t) && (t->Owner==owner || owner->IsAlliedWith(t->Owner)) &&
                around(cast.cell,t->GetMapCoords(),3) && !t->IsInAir()) {
                auto& m=gUnitMods[t->UniqueID];
                m.glacialEnd=now+duration;
                m.glacialNativeEnd=now+420;
                m.glacialTier=tier;
            }
        }
    }
    if((id=="WallbusterSpecial" || id=="HarbingerSpecial") && p.chargesAdd) spendMercury(sw,a,cast.seat);
    if(id=="MercurySpecial") {
        a.mercuryUntil=now+450;
        if(p.chargesAdd) {
            burns.push_back({cast.seat,cast.cell,now});
            spendMercury(sw,a,cast.seat);
        }
        if(a.has("HX_US_SAT_10")) addField(cast.seat,"slow",cast.cell,4,8000,75,false);
    }
    if(id=="TargetPainterSpecial") {
        a.painterUntil=now+300;
        const auto spec=hex::runtime::painterSpec(a.has("HX_US_SAT_02"),a.has("HX_US_SAT_11"),a.has("HX_US_SAT_21"));
        for(auto* u:TechnoClass::Array) {
            if(!usable(u) || !opponents(owner,u->Owner) || !around(cast.cell,u->GetMapCoords(),spec.radius)) continue;
            auto& state=gUnitMods[u->UniqueID];
            state.paintStart=now;
            state.paintEnd=now+spec.durationFrames;
            state.painted=spec.decloakFrames>0;
            state.weakened=spec.weakenAttack;
            if(spec.decloakFrames>0 && u->CloakState==CloakState::Cloaked) u->Uncloak(false);
        }
    }
    if(id=="ForceShieldSpecial") {
        int tier=a.has("HX_EU_DEF_22")?3:a.has("HX_EU_DEF_12")?2:a.has("HX_EU_DEF_03")?1:0;
        if(tier) {
            const int duration=450*p.durationBP/10000;
            shieldZones.push_back({cast.seat,cast.cell,now+duration,tier});
            for(auto* b:BuildingClass::Array)
                if(operational(b) && b->ForceShielded && (owner==b->Owner || owner->IsAlliedWith(b->Owner)) &&
                   around(cast.cell,b->GetMapCoords(),4) && b->IronCurtainTimer.GetTimeLeft()<duration)
                    b->IronCurtainTimer.Start(duration);
        }
    }
    if(id=="AmericanParaDropSpecial" || id=="BloodhoundsSpecial") {
        const bool vehicles=id=="BloodhoundsSpecial";
        bool second=a.has(vehicles?"HX_US_ABN_11":"HX_US_ABN_10");
        bool last=a.has(vehicles?"HX_US_ABN_21":"HX_US_ABN_20");
        bool first=a.has(vehicles?"HX_US_ABN_02":"HX_US_ABN_01");
        if(first || second || last) {
            DropZone zone{cast.seat,cast.cell,now+900};
            if(vehicles) {
                zone.left={{"FV",2},{"AHMV",3}};
                zone.vehicles=true;
                zone.cavalry=last;
                zone.pairs=(second || last)?1:0;
                zone.existing=cast.existing;
            } else {
                zone.left={{"E1",6},{"GGI",4}};
                zone.pairs=hex::runtime::airbornePairsFor(second,last);
                zone.existing=cast.existing;
            }
            drops.push_back(std::move(zone));
        }
    }
    if(id=="PaladinAidSpecial" && (a.has("HX_EU_INF_02") || a.has("HX_EU_INF_21"))) {
        int n=2;
        for(auto* t:TechnoClass::Array) if(usable(t) && t->Owner==owner &&
            std::string_view(t->GetTechnoType()->ID)=="PANTHER" && !gOrders.count(t->UniqueID) &&
            !gUnitMods.count(t->UniqueID) && n>0) {
            if(t->Veterancy.IsRookie()) t->Veterancy.SetVeteran();
            --n;
        }
        if(a.has("HX_EU_INF_21")) {
            // UnitDelivery targets self. Place the bonus pair at the actual delivery,
            // not a parachute at the event's often empty target coordinates.
            auto center=ownerStartCell(owner);
            for(auto* b:owner->Buildings) if(operational(b) &&
               hex::runtime::alliedFactoryLicense("PANTHER",b->Type->ID,true)) {center=b->GetMapCoords();break;}
            for(auto* t:UnitClass::Array) if(usable(t) && t->Owner==owner &&
               std::string_view(t->Type->ID)=="PANTHER" && !gOrders.count(t->UniqueID) &&
               !gUnitMods.count(t->UniqueID)) {center=t->GetMapCoords();break;}
            auto* type=UnitTypeClass::Find("PANTHER");
            int added=0;
            for(int r=1;type && r<=16 && added<2;++r)
                for(int y=-r;y<=r && added<2;++y) for(int x=-r;x<=r && added<2;++x) {
                    if(std::max(std::abs(x),std::abs(y))!=r) continue;
                    CellStruct xy{short(center.X+x),short(center.Y+y)};
                    auto& map=MapClass::Instance;
                    if(!map.IsWithinUsableArea(xy,false)) continue;
                    auto* cell=map.TryGetCellAt(xy);
                    if(!cell || cell->GetContent() || cell->GetBuilding() ||
                       !cell->IsClearToMove(type->SpeedType,false,false,-1,MovementZone::Normal,-1,false)) continue;
                    auto* t=static_cast<UnitClass*>(type->CreateObject(owner));
                    if(!t) continue;
                    if(!t->Unlimbo(cell->GetCoordsWithBridge(),DirType::North)) {t->UnInit();continue;}
                    t->Veterancy.SetVeteran();
                    t->QueueMission(Mission::Guard,false);
                    cardFlash(xy,"CHRONOTGB");
                    ++added;
                }
            log("PaladinAid extra="+std::to_string(added));
        }
    }
}
struct Reflection {hex::Key source,target;int damage;};
static std::vector<Reflection> reflected;
// Only the coordinate table is shared. Never change NumberOfDocks on the
// building type: other players and new buildings must keep four links.
static int updateRunway(BuildingClass* b,bool granted) {
    auto* type=b->Type;
    auto& links=b->RadioLinks;
    auto& offsets=type->DockingOffsets;
    const int old=links.Capacity;
    if(type->NumberOfDocks!=4 || (old!=4 && old!=8) || !links.Items) return 0;
    bool busy=false;
    for(int i=4;i<old;++i) busy|=links.Items[i]!=nullptr;
    const int target=hex::runtime::runwayCapacity(type->NumberOfDocks,old,granted,busy);
    if(target!=old) {
        if(target==8) {
            if(offsets.Capacity<4 || !offsets.Items) return 0;
            if(offsets.Capacity<8) {
                if(!offsets.SetCapacity(8,nullptr)) return 0;
                for(int i=0;i<4;++i) {
                    offsets.Items[4+i]=offsets.Items[i];
                    offsets.Items[4+i].X+=128;
                    offsets.Items[4+i].Y-=128;
                }
            }
        }
        // Preserve docked aircraft and radio reservations during expansion.
        if(!links.SetCapacity(target,nullptr)) return 0;
        for(int i=old;i<target;++i) links.Items[i]=nullptr;
        log("runway id="+std::to_string(b->UniqueID)+" links="+std::to_string(links.Capacity));
    }
    return granted && links.Capacity==8 ? 4 : 0;
}
// AINSOMNIA.MAP 01TIME05 (142/143/144), 01TIME09..27 (73).
// Restore the running map's values instead of copying 01TIME07's map defaults.
struct FreezeLighting {
    bool active=false;
    TintStruct tint{};
    int original=0,target=0,applied=0;
    hex::Frame start=0,end=0;
};
static FreezeLighting freezeLight;
static void freezeSound(const char* id) {
    const int sound=VocClass::FindIndex(id);
    if(sound>=0 && sound<VocClass::Array.Count) VocClass::PlayGlobal(sound,0x2000,1.0f);
}
static void setAmbient(int value) {
    // TAction 73 also handles an active lightning storm. Its sole input is
    // the action parameter at +0x90.
    struct { unsigned char padding[0x90]; int parameter; } action{{},value};
    using Invoke=bool(__thiscall*)(void*,HouseClass*,ObjectClass*,TriggerClass*,CellStruct const&);
    CellStruct here{};
    reinterpret_cast<Invoke>(0x6E2F50)(&action,nullptr,nullptr,nullptr,here);
}
// AINSOMNIA overrides TemporalShieldWH to attach SPHERE for 60 ticks per
// pulse. The multiplayer warheads last 615/7200 ticks and also apply EMP.
// ChronoFreezeWH uses the same SPHERE with EMP and DisableWeapons.
// Share only its animation. The dome and time stop keep independent timers.
static std::map<hex::Key,hex::Key> freezeSpheres;
static std::set<hex::Key> attachedSpheres() {
    std::set<hex::Key> attached;
    for(auto* anim:AnimClass::Array)
        if(anim && anim->OwnerObject && freezeSpheres.count(anim->UniqueID))
            attached.insert(anim->OwnerObject->UniqueID);
    return attached;
}
static void attachSphere(AnimTypeClass* sphere,TechnoClass* t,const std::set<hex::Key>& attached) {
    if(!sphere || attached.count(t->UniqueID)) return;
    auto* anim=GameCreate<AnimClass>(sphere,t->GetCenterCoords(),0,255);
    anim->SetOwnerObject(t);
    freezeSpheres.emplace(anim->UniqueID,t->UniqueID);
}
static void syncSpheres(hex::Frame now) {
    if(freezeSpheres.empty()) return;
    std::vector<AnimClass*> expired;
    std::map<hex::Key,hex::Key> live;
    for(auto* anim:AnimClass::Array) {
        if(!anim) continue;
        auto it=freezeSpheres.find(anim->UniqueID);
        if(it==freezeSpheres.end()) continue;
        auto* unit=anim->OwnerObject;
        auto mods=gUnitMods.find(it->second);
        if(unit && unit->UniqueID==it->second && unit->IsAlive && !unit->InLimbo &&
           mods!=gUnitMods.end() && hex::runtime::sphereActive(now,mods->second.domeUntil,freezeLight.end,frozen(unit)))
            live.insert(*it);
        else expired.push_back(anim);
    }
    freezeSpheres.swap(live);
    for(auto* anim:expired) anim->UnInit();
}
static void updateFreeze(hex::Frame now) {
    syncSpheres(now);
    auto& f=freezeLight;
    if(!f.active) return;
    auto* sc=ScenarioClass::Instance;
    if(!sc) return;
    if(now>=f.end) {
        if(sc->NormalLighting.Tint==TintStruct(50,50,50)) {
            sc->NormalLighting.Tint=f.tint;
            ScenarioClass::RecalcLighting(f.tint.Red*10,f.tint.Green*10,f.tint.Blue*10,false);
        }
        if(sc->AmbientOriginal==f.applied) sc->AmbientOriginal=f.original;
        if(sc->AmbientTarget==f.applied) sc->AmbientTarget=f.target;
        freezeSound("HarmonizerPowerDown");
        f={};
        return;
    }
    const int level=hex::runtime::freezeAmbient(int(now-f.start));
    if(level!=f.applied) {
        setAmbient(level);
        f.applied=level;
    }
}
static void startFreeze(HouseClass* owner,hex::Frame now) {
    auto* sc=ScenarioClass::Instance;
    if(!sc) return;
    auto& f=freezeLight;
    if(!f.active) {
        f={true,sc->NormalLighting.Tint,sc->AmbientOriginal,sc->AmbientTarget,0,now,0};
        sc->NormalLighting.Tint=TintStruct(50,50,50);
        ScenarioClass::RecalcLighting(500,500,500,false);
        freezeSound("HarmonizerPowerUpSingle");
    }
    f.end=now+75;
    auto* sphere=AnimTypeClass::Find("SPHERE");
    const auto attached=attachedSpheres();
    for(auto* t:TechnoClass::Array) {
        if(!usable(t) || t->WhatAmI()==AbstractType::Building || !opponents(owner,t->Owner)) continue;
        auto& mods=gUnitMods[t->UniqueID];
        mods.frozenUntil=std::max(mods.frozenUntil,f.end);
        if(frozen(t)) attachSphere(sphere,t,attached);
    }
    updateFreeze(now);
}
static hex::Frame freezeRemaining(hex::House seat) {
    const auto& session=gDriver->current();
    const auto& ready=session.view(seat).skillReady;
    auto it=ready.find("HX_A_CHR_23");
    return it==ready.end()?0:std::max<hex::Frame>(0,it->second-session.frame());
}
// Use the mission cameo only as an input device. Never launch the EMPulse
// payload or adjust the shared mission superweapon type.
static void syncFreeze(hex::House seat,AlliedSeat& a) {
    if(!a.freezeCameo && !a.has("HX_A_CHR_23")) return;
    auto* owner=gHouses[seat];
    auto* type=SuperWeaponTypeClass::Find("TimeFreezeSpecial");
    if(!type) return;
    auto* sw=owner->Supers.GetItemOrDefault(type->ArrayIndex);
    if(!sw) return;
    if(!a.has("HX_A_CHR_23")) {
        if(a.freezeCameo && sw->IsPresent) {SuperClass::ShowTimers.Remove(sw);sw->ResetRechargeTime();sw->Lose();}
        a.freezeCameo=false;
        return;
    }
    const int left=int(freezeRemaining(seat));
    const int period=gCatalog->at("HX_A_CHR_23").activeCooldown;
    bool redraw=false;
    if(!sw->IsPresent) {
        if(!sw->Grant(true,false,false)) return;
        a.freezeCameo=true;
        sw->SetRechargeTime(period);
        if(owner->IsCurrentPlayer()) SidebarClass::Instance.AddCameo(AbstractType::Special,type->ArrayIndex);
        redraw=true;
    }
    if(!a.freezeCameo) return;
    // The campaign type has ShowTimer=no. Register this instance only.
    SuperClass::ShowTimers.AddUnique(sw);
    if(sw->IsReady!=(left==0) || redraw) {
        sw->SetCharge(left?0:100);
        sw->SetReadiness(!left);
        redraw=true;
    }
    if(left && sw->RechargeTimer.GetTimeLeft()!=left) sw->RechargeTimer.Start(left);
    if(redraw && owner->IsCurrentPlayer()) SidebarClass::Instance.RepaintSidebar(1);
}
static void processPowers(hex::Frame now) {
    protectArrivals(now);
    tickZones(now);
    resolveSecondaryHits();
    auto hits=std::move(reflected);reflected.clear();
    for(auto hit:hits) if(auto* t=findLive(hit.target)) {
        auto* u=findLive(hit.source);
        if(u) t->ReceiveDamage(&hit.damage,0,RulesClass::Instance->C4Warhead,u,true,false,u->Owner);
    }
    for(auto* t:TechnoClass::Array) if(usable(t) && t->MindControlledBy && t->MindControlledBy->CaptureManager) {
        auto* owner=t->OriginallyOwnedByHouse;
        if((t->WhatAmI()==AbstractType::Infantry && alliedFor(owner).has("HX_A_INF_10")) ||
           gUnitMods[t->UniqueID].immune>now) t->MindControlledBy->CaptureManager->FreeUnit(t);
    }
    for(size_t h=0;h<gHouses.size();++h) {
        auto* owner=gHouses[h];
        auto& a=alliedSeats[h];
        syncFreeze(hex::House(h),a);
        if(a.cards.empty() && !a.docksAdded && !a.paladinReady && !a.futureReady) {
            bool expanded=false;
            for(auto* b:owner->Buildings) if(operational(b) && b->RadioLinks.Capacity==8 &&
                hex::runtime::alliedAirfield(b->Type->ID)) {expanded=true;break;}
            if(!expanded) continue;
        }
        auto refreshTank=[&](const char* model,bool& available) {
            // Resolve the sidebar slot by the loaded model ID, including mission-only units.
            auto* tank=UnitTypeClass::Find(model);
            const bool ready=tank && std::string_view(tank->ID)==model && cardLicense(int(h),tank);
            if(ready==available) return;
            if(ready && hex::runtime::alliedLicenseTank(model)) {
                // Both X-0 and Paladin lack Owner in rulesmo. FindFactory
                // checks compatibility independently of the per-house license.
                // Leave TechLevel=11 and the native prerequisites intact.
                auto* factory=BuildingTypeClass::Find("GAWEAP");
                if(!factory) return;
                tank->OwnerFlags|=factory->OwnerFlags;
            }
            int slot=0;
            for(auto* candidate:UnitTypeClass::Array) {
                if(candidate==tank) break;
                ++slot;
            }
            if(ready && UnitTypeClass::Array.GetItemOrDefault(slot)!=tank) return;
            available=ready;
            Research::Detail::installBuildLimitChecks();
            owner->RecheckTechTree=true;
            if(ready && owner->IsCurrentPlayer() && SidebarClass::Instance.AddCameo(AbstractType::UnitType,slot))
                SidebarClass::Instance.RepaintSidebar(1);
            log("license "+std::string(model)+" house="+std::to_string(h)+" slot="+std::to_string(slot)+" ready="+std::to_string(ready)+
                " compatible="+std::to_string(ready && tank->FindFactory(true,false,false,owner)!=nullptr));
        };
        if(a.has("HX_EU_INF_11") || a.paladinReady) refreshTank("PANTHER",a.paladinReady);
        if(a.has("HX_PA_ROB_11") || a.futureReady) refreshTank("AHVYBOT",a.futureReady);
        // The two pools are mutually exclusive, including mirror and card copy.
        if(a.has("HX_US_SAT_20") || a.has("HX_CN_BUNK_02") || a.has("HX_FC_V1P_08")) for(auto* sw:owner->Supers) {
            if(!sw || !sw->Type || std::string_view(sw->Type->ID)!=(a.has("HX_FC_V1P_08")?"HarbingerSpecial":a.has("HX_CN_BUNK_02")?"WallbusterSpecial":"MercurySpecial")) continue;
            const int period=mercuryPeriod(sw,int(h));
            a.mercuryPeriodTicks=sw->IsPresent?period:0;
            // Ares may spend the charge without a Launch event. Look for a
            // full native recharge reset and merge it with any observed cast.
            if(a.mercuryReady && sw->IsPresent && !sw->IsReady && !sw->IsSuspended &&
               sw->RechargeTimer.GetTimeLeft()>=sw->Type->RechargeTime-3) {
                const auto queued=std::any_of(alliedPowers.begin(),alliedPowers.end(),[&](const auto& p){
                    return p.seat==int(h) && p.index==sw->Type->ArrayIndex;
                });
                if(!queued) spendMercury(sw,a,int(h));
            }
            a.mercuryReady=sw->IsPresent && sw->IsReady;
            a.reserve.advance(sw->IsPresent,a.mercuryReady && !sw->IsSuspended && !owner->HasLowPower(),period*(a.has("HX_FC_V1P_08")?2:1));
        }
        if(gameCards.minerBonus[h]) {owner->GiveMoney(gameCards.minerBonus[h]);gameCards.minerBonus[h]=0;}
        if(a.has("HX_A_CHR_04") && owner->HasLowPower()) {
            bool platform=false;
            for(auto* b:owner->Buildings) if(operational(b) && std::string_view(b->Type->ID)=="GACLAB") platform=true;
            if(platform) for(auto* sw:owner->Supers) {
                if(!sw || !sw->Type || !sw->IsPresent || !sw->IsReady || !sw->IsSuspended) continue;
                const std::string_view id=sw->Type->ID;
                if(id=="ChronoliftSpecial" || id=="WarpMinersSpecial" || id=="KingsnakesSpecial" || id=="PaladinAidSpecial")
                    sw->SetOnHold(false);
            }
        }
        int purifiers=0,extraDocks=0,baseDocks=0;
        bool station=false;
        for(auto* b:owner->Buildings) if(operational(b)) {
            if(std::string_view(b->Type->ID)=="GAOREP" && !b->Deactivated) ++purifiers;
            if(b->Type->Helipad) baseDocks+=b->Type->NumberOfDocks;
            if(hex::runtime::alliedAirfield(b->Type->ID))
                extraDocks+=updateRunway(b,a.has("HX_A_AIR_12"));
            if(std::string_view(b->Type->ID)=="GAAIRC")
                for(auto* upgrade:b->Upgrades) if(upgrade && std::string_view(upgrade->ID)=="GAAIRC_D") station=true;
        }
        if(a.has("HX_A_AIR_12") || a.docksAdded) {
            // The engine can rebuild the house total from the native building types.
            const int total=baseDocks+extraDocks;
            if(owner->AirportDocks!=total || a.docksAdded!=extraDocks) {
                owner->AirportDocks=total;
                a.docksAdded=extraDocks;
                owner->RecheckTechTree=true;
                log("runway house="+std::to_string(h)+" capacity="+std::to_string(total));
            }
        }
        if(a.has("HX_US_ABN_03")) {
            for(auto* sw:owner->Supers) {
                if(!sw || !sw->Type) continue;
                const std::string_view id=sw->Type->ID;
                if(id!="AmericanParaDropSpecial" && id!="BloodhoundsSpecial") continue;
                int slot=id=="AmericanParaDropSpecial"?0:1;
                int full=sw->Type->RechargeTime;
                if(a.station && !station) a.saved[slot]=a.progress[slot]/2;
                if(station && sw->IsPresent) {
                    if(a.saved[slot] && !sw->IsReady) {
                        sw->RechargeTimer.TimeLeft-=std::min(a.saved[slot],std::max(0,sw->RechargeTimer.GetTimeLeft()-1));
                        a.saved[slot]=0;
                    }
                    a.progress[slot]=sw->IsReady?full:std::clamp(full-sw->RechargeTimer.GetTimeLeft(),0,full);
                }
            }
            a.station=station;
        }
        int pct=purifiers*((a.has("HX_A_ECO_10")?15:0)+(a.has("HX_A_ECO_22")?5:0));
        if(a.has("HX_A_ECO_20")) {
            pct+=(100+25*purifiers+pct)/5;
            if(now%100==0 && purifiers) owner->GiveMoney(4*purifiers);
        }
        if(pct && h<gFrameFacts.size()) for(const auto& drop:gFrameFacts[h].unloads)
            if(drop.baseValue>0) {
                const auto credit=std::int64_t(drop.baseValue)*pct+a.oreFraction;
                a.oreFraction=int(credit%100);
                if(credit>=100) owner->GiveMoney(int(credit/100));
            }
    }
    auto casts=std::move(alliedPowers);
    alliedPowers.clear();
    for(const auto& cast:casts) {
        for(auto* sw:gHouses[cast.seat]->Supers)
            if(sw && sw->Type && sw->Type->ArrayIndex==cast.index &&
               (hex::epsilon::omegaSlot(sw->Type->ID)>=0 || (sw->IsPresent && !sw->IsReady))) {
                log("power committed "+std::string(sw->Type->ID)+" seat="+std::to_string(cast.seat));
                applyAlliedPower(cast,sw,now);break;
            }
    }
    protectArrivals(now);
    for(auto it=drops.begin();it!=drops.end();) {
        if(it->end<=now || it->left.empty()) {it=drops.erase(it);continue;}
        if(it->pairs) {
            if(boardAirborne(*it)) {it=drops.erase(it);continue;}
            if(now+810>=it->end) {
                log("airborne manifest missing seat="+std::to_string(it->seat));
                it->pairs=0;
            }
        }
        for(auto* t:TechnoClass::Array) {
            if(!usable(t) || t->Owner!=gHouses[it->seat] || !t->HasParachute ||
               !around(it->center,t->GetMapCoords(),12)) continue;
            auto found=it->left.find(t->GetTechnoType()->ID);
            if(found==it->left.end()) continue;
            auto& state=gUnitMods[t->UniqueID];
            if(state.reinforcement) continue;
            state.reinforcement=1;
            t->Veterancy.SetElite();
            if(!--found->second) it->left.erase(found);
        }
        ++it;
    }
    for(auto it=shieldZones.begin();it!=shieldZones.end();) {
        auto* owner=gHouses[it->seat];
        if(it->tier==4) {
            if(now<it->end) {++it;continue;}
            for(auto* u:TechnoClass::Array) if(usable(u) && opponents(owner,u->Owner) &&
                u->WhatAmI()!=AbstractType::Building && around(it->center,u->GetMapCoords(),3))
                gUnitMods[u->UniqueID].frozenUntil=now+30;
            it=shieldZones.erase(it);continue;
        }
        for(auto* u:TechnoClass::Array) {
            if(!usable(u) || !around(it->center,u->GetMapCoords(),4)) continue;
            if(opponents(owner,u->Owner)) {
                if(now>=it->end && it->tier>=2 && u->WhatAmI()!=AbstractType::Building)
                    gUnitMods[u->UniqueID].rootedUntil=now+30;
            } else if((owner==u->Owner || owner->IsAlliedWith(u->Owner)) &&
                      categoryOf(u->GetTechnoType())==hex::Category::Defense) {
                auto& state=gUnitMods[u->UniqueID];
                if(now<it->end) state.haste=std::max(state.haste,it->tier==3?40:it->tier==2?25:20);
                else if(it->tier==3) healBy(u,UnitHealth::read(u).maximum/4);
            }
        }
        if(now>=it->end) it=shieldZones.erase(it);else ++it;
    }
}
