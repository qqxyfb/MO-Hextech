// Body mounts belong between the hull and the native turret. Keep this
// draw-only index local to one tactical layer and use IDs across callbacks.
static std::multimap<DWORD,DWORD> bodyMounts;
static std::unordered_set<DWORD> composited;
bool takeComposited(const ObjectClass* child) {
    return !composited.empty() && composited.erase(child->UniqueID)!=0;
}

static bool drawBodyMount(UnitClass* parent,const Link& link,const Matrix3D& hull,
    Point2D center,RectangleStruct bounds,int brightness,VoxelIndexKey key) {
    auto unit=static_cast<UnitClass*>(link.child);
    auto type=unit->Type;
    if(!type->Voxel || !type->MainVoxel.VXL || !type->MainVoxel.HVA ||
       type->TurretCount>0 || type->MainVoxel.HVA->FrameCount!=1 ||
       (type->BarrelVoxel.VXL && (!type->TurretVoxel.VXL || !type->BarrelVoxel.HVA || type->BarrelVoxel.HVA->FrameCount!=1)) ||
       (type->TurretVoxel.HVA && type->TurretVoxel.HVA->FrameCount!=1) ||
       unit->CloakState!=CloakState::Uncloaked || unit->InLimbo || !unit->IsOnMap || unit->Disguised ||
       VisualScale::percent(unit->UniqueID)!=100 || visibleTint(unit)) return false;
    auto v=hull.RotateVector({float(link.offset.X),float(link.offset.Y),float(link.offset.Z)});
    center+=TacticalClass::CoordsToScreen({int(std::lround(v.X)),-int(std::lround(v.Y)),int(std::lround(v.Z))});
    if(center.X<32 || center.Y<32 || center.X>=bounds.Width-32 || center.Y>=bounds.Height-32) return false;
    auto matrix=Matrix3D::VoxelDefaultMatrix*hull;
    constexpr auto blit=BlitterFlags::Alpha|BlitterFlags::Flat;
    // Only the parent is in the engine's indexed voxel composition mode.
    // Reuse the child's own cache for standard facings and ramps only.
    // Animated, tilted and alternate-body keys cannot be shared.
    if(type->DisableVoxelCache || unsigned(key.Value)>=0x10000) key.Invalidate();
    if(key.Is_Valid_Key()) key.MainVoxel.FrameIndex=0;
    parent->Draw_A_VXL(&type->MainVoxel,0,key,key.Is_Valid_Key()?&type->VoxelMainCache:nullptr,
        &bounds,&center,&matrix,brightness,blit,0);
    if(type->Turret && type->TurretVoxel.VXL && type->TurretVoxel.HVA) {
        matrix.TranslateX(float(type->TurretOffset * *reinterpret_cast<const double*>(0xB1D008)));
        // The native idle turret follows one simulation step behind the hull.
        // Lock the idle drawing only, leaving aiming and gameplay untouched.
        const auto facing=parent->PrimaryFacing.Current();
        const auto turret=unit->Target || DirectControl::facing.contains(unit->UniqueID) || type->TurretSpins || ActSp::TurretArc::configured(type)
            ?unit->SecondaryFacing.Current():facing;
        matrix.RotateZ(float(turret.GetRadian<32>()-facing.GetRadian<32>()));
        if(unit->TurretRecoil.State!=RecoilData::RecoilState::Inactive) {
            matrix.TranslateX(-unit->TurretRecoil.TravelSoFar);
            key.Invalidate();
        }
        if(key.Is_Valid_Key()) {
            key.MinorVoxel.TurretFacing=turret.GetFacing<32>();
            if(!type->TurretOffset) key.MinorVoxel.BodyFacing=0;
        }
        auto drawBarrel=[&] {
            auto barrel=matrix;
            barrel.RotateY(float(-unit->BarrelFacing.Current().GetRadian<32>()));
            if(unit->BarrelRecoil.State!=RecoilData::RecoilState::Inactive)
                barrel.TranslateX(-unit->BarrelRecoil.TravelSoFar);
            // Elevation and recoil are not part of the turret's cache key.
            parent->Draw_A_VXL(&type->BarrelVoxel,0,-1,nullptr,&bounds,&center,&barrel,brightness,blit,0);
        };
        const auto quadrant=turret.GetFacing<4>();
        const bool behind=quadrant==0 || quadrant==3;
        if(type->BarrelVoxel.VXL && behind) drawBarrel();
        parent->Draw_A_VXL(&type->TurretVoxel,0,key,key.Is_Valid_Key()?&type->VoxelTurretWeaponCache:nullptr,
            &bounds,&center,&matrix,brightness,blit,0);
        if(type->BarrelVoxel.VXL && !behind) drawBarrel();
    }
    return true;
}

// DrawAsVXL has finished the hull but has not entered either the vanilla
// or the Phobos turret path yet. Use the same frame's matrix and scratch origin.
DEFINE_HOOK(0x73B7A3,SF_MountHullVoxels,6) {
    if(bodyMounts.empty()) return 0;
    auto parent=R->EBP<UnitClass*>();
    auto [first,last]=bodyMounts.equal_range(parent->UniqueID);
    if(first==last || !parent->Type->Turret || parent->CloakState!=CloakState::Uncloaked ||
       VisualScale::percent(parent->UniqueID)!=100) return 0;
    for(;first!=last;++first) {
        auto it=links.find(first->second);
        if(it==links.end() || it->second.parent!=parent || !it->second.child) continue;
        if(drawBodyMount(parent,it->second,*reinterpret_cast<Matrix3D*>(R->ESP()+0x94),
            R->Stack<Point2D>(0x30),R->Stack<RectangleStruct>(0x60),R->Stack<int>(0x1E0),R->Stack<int>(0x14)))
            composited.insert(first->second);
    }
    return 0;
}
