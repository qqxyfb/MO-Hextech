// Only laden vehicles waiting for a delivery berth enter this set.
std::set<int> dockWaiters;

bool occupiedBerth(BuildingClass* post,FootClass* carrier) {
    for(int i=0;i<GroundDocks::berthCount(post);++i) {
        auto pad=GroundDocks::berthCell(post,i);
        if(!pad) continue;
        if(auto other=post->GetNthLink(i);other && other!=carrier) return true;
        for(auto o=pad->GetContent();o;o=o->NextObject)
            if(o!=carrier && (o->AbstractFlags&AbstractFlags::Foot)!=AbstractFlags::None && o->IsAlive && !o->InLimbo) return true;
    }
    return false;
}
CellClass* stagingCell(FootClass* truck,BuildingClass* post,int previous,const std::map<int,int>& claimed) {
    auto& map=MapClass::Instance;
    auto type=truck->GetTechnoType();
    auto from=truck->GetMapCoords();
    auto zones=movementZones(truck);
    std::vector<CellStruct> pads;
    for(int i=0;i<GroundDocks::berthCount(post);++i)
        if(auto pad=GroundDocks::berthCell(post,i)) pads.push_back(pad->MapCoords);
    auto candidate=[&](CellStruct at)->CellClass* {
        if(!map.IsWithinUsableArea(at,false)) return nullptr;
        auto reserved=claimed.find(at.Y*512+at.X);
        if(reserved!=claimed.end() && reserved->second!=int(truck->UniqueID)) return nullptr;
        for(auto pad:pads) if(std::max(abs(pad.X-at.X),abs(pad.Y-at.Y))<=1) return nullptr;
        auto cell=map.TryGetCellAt(at);
        if(!cell || cell->GetBuilding() || cell->GetTerrain(false)) return nullptr;
        if(Flight::usesJumpjet(type)) return Flight::canStop(cell,type,truck)?cell:nullptr;
        if(at==from) return cell;
        if(cell->GetContent() || !zones.contains(map.GetMovementZoneType(at,type->MovementZone,cell->ContainsBridge()))) return nullptr;
        return cell->IsClearToMove(type->SpeedType,false,false,-1,type->MovementZone,-1,cell->ContainsBridge())?cell:nullptr;
    };
    if(previous>=0) if(auto cell=candidate({short(previous%512),short(previous/512)})) return cell;
    for(int radius=2;radius<=6;++radius) {
        CellClass* best=nullptr;int nearest=INT_MAX;
        for(auto pad:pads) for(int y=-radius;y<=radius;++y) for(int x=-radius;x<=radius;++x) {
            if(std::max(abs(x),abs(y))!=radius) continue;
            CellStruct at{short(pad.X+x),short(pad.Y+y)};
            int d=distance(from,at);
            if(d<nearest) if(auto cell=candidate(at)) {nearest=d;best=cell;}
        }
        if(best) return best;
    }
    return nullptr;
}
void retryDockWaiters() {
    for(auto it=dockWaiters.begin();it!=dockWaiters.end();) {
        auto current=it++;
        auto found=trips.find(*current);
        if(found==trips.end()) {dockWaiters.erase(current);continue;}
        auto& t=found->second;
        if(TimeStasis::frozen(*current) || TimeStasis::frozen(t.home)) continue;
        TargetClass target;target.m_RTTI=static_cast<unsigned char>(AbstractType::Abstract);
        target.m_ID=*current;auto truck=target.As_Unit();
        target.m_ID=t.home;auto home=t.home?target.As_Building():nullptr;
        if(t.waitCell>=0 && t.loaded && available(truck) && available(home) && compatible(truck,home) &&
            depots.contains(home->Type) && stations.contains(t.home) && requests(home,t)) {
            auto pad=deliveryCell(home,truck,{});
            if(!pad) continue;
            t.berth=t.home;t.bestDistance=INT_MAX;t.blocked=0;
            move(truck,pad);
        }
        t.waitCell=-1;dockWaiters.erase(current);
    }
}
