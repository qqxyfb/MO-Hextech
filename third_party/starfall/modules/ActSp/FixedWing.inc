// Native Jumpjet owns altitude, occupation, acceleration and turn rate.
// Steer the locomotor directly so a flight waypoint never replaces the mission target.
namespace FixedWing {
std::set<UnitTypeClass*> types;
struct Flight {
    CellStruct center;
    unsigned leg;
    DWORD target;
};
std::map<DWORD,Flight> flights;
constexpr CellStruct ring[]={{4,0},{3,3},{0,4},{-3,3},{-4,0},{-3,-3},{0,-4},{3,-3}};

// Keep a virtual destination ahead of the aircraft so native Jumpjet steering
// follows the tangent instead of flying straight between eight corner cells.
bool steerOrbit(UnitClass* unit,JumpjetLocomotionClass* loco,CellStruct center) {
    auto& map=MapClass::Instance;
    const auto origin=CellClass::Cell2Coord(center);
    const auto pos=unit->GetCoords();
    const double dx=pos.X-origin.X,dy=pos.Y-origin.Y;
    const double radius=std::hypot(dx,dy);
    const double heading=loco->LocomotionFacing.Current().Raw*(Math::TwoPi/65536.);
    const double x=radius>0?dx/radius:std::sin(heading),y=radius>0?dy/radius:-std::cos(heading);
    const double turn=loco->LocomotionFacing.ROT.Raw*(Math::TwoPi/65536.);
    // Minimum sustained turn radius at the current speed (v = 2 R sin(w/2)).
    // Lead the tangent so the native facing controller keeps banking into the turn.
    const double turnRadius=std::max(1.,loco->CurrentSpeed)/(2*std::sin(std::max(turn,Math::TwoPi/65536.)/2));
    const double correction=2*(1-radius/turnRadius)-std::min(3*turn,0.75);
    const double length=std::hypot(1.,correction);
    const double vx=(x*correction-y)/length,vy=(y*correction+x)/length;
    // Shorten the lookahead near the playable edge before falling back to a safe waypoint.
    for(int lead=1024;lead>=256;lead/=2) {
        CoordStruct ahead{pos.X+int(std::round(vx*lead)),pos.Y+int(std::round(vy*lead)),0};
        if(!map.IsWithinUsableArea(CellClass::Coord2Cell(ahead),false)) continue;
        ahead.Z=map.GetCellFloorHeight(ahead);
        loco->Move_To(ahead);
        return true;
    }
    return false;
}

void update(UnitClass* u) {
    if(types.empty() || !u) return;
    const auto id=u->UniqueID;
    const bool scheduled=((Unsorted::CurrentFrame+id)&3)==0;
    if(!types.contains(u->Type)) {
        if(scheduled && !flights.empty()) flights.erase(id);
        return;
    }
    if(!scheduled && (u->Target || (u->CurrentMission!=Mission::Guard && u->CurrentMission!=Mission::Area_Guard))) return;
    if(!alive(u) || !u->Locomotor || u->InLimbo || !u->IsOnMap || u->Transporter ||
       u->IsCrashing || u->IsFallingDown || u->IsImmobilized || u->Deactivated || u->IsUnderEMP() ||
       actionLocked(u) || ForceMove::locked(u) || UnitMount::mounted(u) || Taunt::targetOf(u) ||
       UnitOrders::controlled(u) || u->Deploying || u->Deployed || u->Undeploying ||
       u->WarpingOut || u->IsBeingWarpedOut() || u->IsAttackedByLocomotor) {
        if(!flights.empty()) flights.erase(id);
        return;
    }
    auto mission=u->CurrentMission;
    if(mission==Mission::Move && u->QueuedMission==Mission::None && !u->NavQueue.Count &&
       u->MegaMission!=Mission::AttackMove && !u->Team &&
       ((!u->Destination && !u->Locomotor->Is_Moving()) ||
        (u->Destination && u->Destination->WhatAmI()==AbstractType::Cell &&
         static_cast<CellClass*>(u->Destination)->MapCoords==u->GetMapCoords()))) {
        u->Guard();
        mission=u->CurrentMission;
    }
    if((mission!=Mission::Guard && mission!=Mission::Area_Guard && mission!=Mission::Attack) ||
       u->QueuedMission!=Mission::None) {
        flights.erase(id);
        return;
    }
    auto loco=locomotion_cast<JumpjetLocomotionClass*>(u->Locomotor);
    if(!loco || loco->Is_Piggybacking() || loco->State==JumpjetLocomotionClass::Crashing) return;
    const auto here=u->GetMapCoords();
    auto aim=u->Target;
    const DWORD target=aim?aim->UniqueID:0;
    const auto center=aim?CellClass::Coord2Cell(aim->GetCoords()):here;
    auto [it,added]=flights.try_emplace(id,Flight{center,0,target});
    auto& route=it->second;
    if(added || route.target!=target) {
        route={center,0,target};
        if(aim) {
            // Choose the far side of the target for the first pass.
            int best=INT_MIN;
            for(unsigned i=0;i<8;++i) {
                int score=ring[i].X*(center.X-here.X)+ring[i].Y*(center.Y-here.Y);
                if(score>best) {best=score;route.leg=i;}
            }
        }
    }
    if(aim) route.center=center;
    else if(steerOrbit(u,loco,route.center)) return;
    auto& map=MapClass::Instance;
    for(unsigned i=0;i<8;++i) {
        const auto offset=ring[route.leg];
        CellStruct point{short(route.center.X+offset.X),short(route.center.Y+offset.Y)};
        const bool usable=map.IsWithinUsableArea(point,false);
        if(usable && (std::abs(point.X-here.X)>1 || std::abs(point.Y-here.Y)>1)) {
            auto cell=map.TryGetCellAt(point);
            if(cell && (!loco->IsMoving || CellClass::Coord2Cell(loco->DestinationCoords)!=point))
                loco->Move_To(cell->GetCoords());
            return;
        }
        route.leg=(route.leg+(aim && usable?4:1))%8;
    }
}
}
