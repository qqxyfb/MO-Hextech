#include "../../../src/Starfall.cpp"

namespace {
void verify(bool ok,const char* label) {
    std::ofstream("registered-types.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<label<<"\n";
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}

std::vector<WORD> renderTank(UnitClass* unit) {
    Point2D point{200,180};
    RectangleStruct bounds=DSurface::ViewBounds,area{140,120,120,120};
    ZBuffer::Instance->Fill(0xFFFF);
    ABuffer::Instance->Fill(127);
    auto surface=DSurface::Temp;
    surface->FillRect(&area,0x39E7);
    unit->DrawIt(&point,&bounds);
    std::vector<WORD> pixels;
    for(int y=area.Y;y<area.Y+area.Height;++y) for(int x=area.X;x<area.X+area.Width;++x) {
        Point2D p{x,y};pixels.push_back(static_cast<WORD>(surface->GetPixel(&p)));
    }
    return pixels;
}
std::vector<char> artBytes(const char* name) {
    CCFileClass file(name);
    verify(file.Open(FileAccessMode::Read),"open stock model resource");
    int size=file.GetFileSize();
    std::vector<char> bytes(size);
    verify(file.ReadBytes(bytes.data(),size)==size,"read stock model resource");
    return bytes;
}
void checkAnimatedModel(UnitTypeClass* type) {
    auto mesh=artBytes("gtnktur.vxl"),hva=artBytes("gtnktur.hva");
    std::ofstream("sfanimated.vxl",std::ios::binary).write(mesh.data(),mesh.size());
    uint32_t layers{},frames=2;
    memcpy(&layers,hva.data()+20,4);
    size_t start=24+16*layers,stride=48*layers;
    verify(layers && start+stride<=hva.size(),"HVA has at least one frame");
    hva.resize(start+2*stride);
    memcpy(hva.data()+16,&frames,4);
    memcpy(hva.data()+start+stride,hva.data()+start,stride);
    float offset=12.0f;
    memcpy(hva.data()+start+stride+12,&offset,4);
    std::ofstream("sfanimated.hva",std::ios::binary).write(hva.data(),hva.size());
    ArtSp::TurretModels::configure(type,"sfanimated","none");
    auto motion=type->TurretVoxel.HVA;
    verify(motion && motion->FrameCount==2 &&
        memcmp(&motion->GetLayerMatrix(0,0),&motion->GetLayerMatrix(0,1),48)!=0 &&
        &motion->GetLayerMatrix(0,2)==&motion->GetLayerMatrix(0,0),"replacement retains HVA frames and wraps on its own frame count");
    ArtSp::TurretModels::configure(type,"","");
    auto native=type->TurretVoxel;
    ++layers;memcpy(hva.data()+20,&layers,4);
    std::ofstream("sfanimated.hva",std::ios::binary).write(hva.data(),hva.size());
    ArtSp::TurretModels::configure(type,"sfanimated","none");
    verify(type->TurretVoxel.VXL==native.VXL && type->TurretVoxel.HVA==native.HVA,"mismatched HVA keeps native art");
}
void verifyTurrets(UnitClass* unit) {
    auto type=unit->Type;
    auto donor=UnitTypeClass::Find("MTNK")->TurretVoxel;
    auto matchesDonor=[&](VoxelStruct pair) {
        return pair.VXL && donor.VXL && pair.HVA && donor.HVA &&
            pair.VXL->TotalSize==donor.VXL->TotalSize && pair.HVA->LayerCount==donor.HVA->LayerCount &&
            !memcmp(pair.HVA->Matrixes,donor.HVA->Matrixes,sizeof(Matrix3D)*donor.HVA->LayerCount);
    };
    verify(matchesDonor(type->TurretVoxel) && !type->BarrelVoxel.VXL && !type->BarrelVoxel.HVA,"Lua model and paired HVA, hidden barrel");
    verify(matchesDonor(UnitTypeClass::Find("APOC")->TurretVoxel),"map model override");
    auto first=renderTank(unit);
    auto facing=unit->SecondaryFacing.Current();
    unit->SecondaryFacing.SetCurrent(DirStruct(facing.Raw+0x4000));
    verify(first!=renderTank(unit),"replacement turret turns in native draw");
    unit->SecondaryFacing.SetCurrent(facing);
    ArtSp::TurretModels::configure(type,"","");
    auto nativeTurret=type->TurretVoxel;
    auto nativeBarrel=type->BarrelVoxel;
    auto stock=renderTank(unit);
    verify(first!=stock,"replacement changes visible vehicle pixels");
    std::ofstream sample("turret-models.ppm",std::ios::binary);
    sample<<"P6\n240 120\n255\n";
    for(int y=0;y<120;++y) for(auto pixels:{&stock,&first}) for(int x=0;x<120;++x) {
        auto color=(*pixels)[y*120+x];
        const char rgb[]={static_cast<char>(((color>>11)&31)*255/31),
            static_cast<char>(((color>>5)&63)*255/63),static_cast<char>((color&31)*255/31)};
        sample.write(rgb,sizeof(rgb));
    }
    ArtSp::TurretModels::configure(type,"gtnktur","htnktur");
    verify(type->BarrelVoxel.VXL && type->BarrelVoxel.HVA && type->BarrelVoxel.VXL!=nativeBarrel.VXL,"separate model in barrel slot");
    std::ofstream("sfmissinghva.vxl",std::ios::binary).put('x');
    ArtSp::TurretModels::configure(type,"gtnktur","sfmissinghva");
    verify(type->TurretVoxel.VXL==nativeTurret.VXL && type->TurretVoxel.HVA==nativeTurret.HVA &&
        type->BarrelVoxel.VXL==nativeBarrel.VXL && type->BarrelVoxel.HVA==nativeBarrel.HVA,"missing HVA restores both original components");
    checkAnimatedModel(type);
    TypeRecipes::bindTurretModel(type);
}
void verifyVisualBindings(TechnoClass* firer,TechnoClass* aim,WeaponTypeClass* gun) {
    verifyTurrets(static_cast<UnitClass*>(firer));
    verify(ArtSp::Tracers::select(firer->UniqueID,gun)!=nullptr,"registered tracer style");
    auto previous=firer->Target;
    firer->SetTarget(aim);
    verify(ArtSp::ContinuousBeam::onShot(firer,aim,gun,0,firer->GetCoords(),{}),"registered continuous beam style");
    ArtSp::ContinuousBeam::stop(firer);
    firer->SetTarget(previous);
}

void verifyBatch(HouseClass* owner) {
    for(auto id:{"E1","ORCA","GAPOWR"}) {
        auto base=TechnoTypeClass::Find(id);
        TechnoTypeClass* copy=nullptr;
        for(auto unit:TechnoClass::Array) {
            auto type=unit->GetTechnoType();
            auto design=RegisteredTypes::types.find(type);
            if(design==RegisteredTypes::types.end() || design->second.base!=base || unit->Owner!=owner) continue;
            verify(type->WhatAmI()==base->WhatAmI() && unit->Health==73 && type->Strength==73 &&
                type->Weapon[0].WeaponType==WeaponTypeClass::Find("120mm"),id);
            copy=type;
        }
        verify(copy && copy!=base && copy->GetCameo() && base->Strength!=73,"independent native type");
        verify(Research::Detail::hasProductionLicense(owner,copy),"owner has production license");
        auto other=HouseClass::FindByPlayerAt(HouseClass::PlayerAtB);
        verify(other && !Research::Detail::hasProductionLicense(other,copy) &&
            other->CanBuild(copy,false,false)!=CanBuildResult::Buildable,"other player has no license");
        verify(owner->CanBuild(copy,false,false)==CanBuildResult::Buildable,"licensed type accepted by factory");
        if(base->WhatAmI()==AbstractType::InfantryType) {
            auto donor=UnitTypeClass::Find("HTNK");
            auto fields=TypeRecipes::effectiveFields(copy);
            verify(fields["Test.Case"]=="MixedCaseMark" && fields.contains("Empty") && fields["Empty"].empty() &&
                !fields.contains("Missing"),"raw copy preserves case, missing and empty");
            verify(copy->Cost==donor->Cost && copy->Speed==donor->Speed && copy->Sight==12 && copy->TechLevel==1 &&
                copy->EliteWeapon[0].WeaponType==WeaponTypeClass::Find("105mm"),"native and copied fields");
            verify(includes(boundSkills(copy->ID),"mutaterhino"),"derived passive binding");
            auto nested=TypeRecipes::registerType(copy->WhatAmI(),copy,{{"Sight","13"}});
            verify(nested && nested!=copy && nested->Sight==13 && nested->Cost==copy->Cost &&
                TypeRecipes::effectiveFields(nested)["Test.Case"]=="MixedCaseMark","second generation");
            verify(TypeRecipes::registerType(copy->WhatAmI(),nested,{{"sIGHT","12"}})==copy,"normalized recipe reused");
            auto conscript=InfantryTypeClass::Find("E2");
            auto reskin=TypeRecipes::registerType(copy->WhatAmI(),nested,{{"Image",conscript->ImageFile},{"UIName",conscript->UINameLabel}});
            verify(reskin && !_stricmp(reskin->ImageFile,conscript->ImageFile) && reskin->UIName==conscript->UIName &&
                reskin->Sight==13 && base->UIName!=reskin->UIName,"image and localized name replaced");
            verify(owner->CanBuild(reskin,false,false)!=CanBuildResult::Buildable,"positive TechLevel gated with own factory");
            Event source{};source.targetType=reskin;
            PassiveAction recipe;recipe.typeOverrides={{"Part","$Target.INI.Test.Case"},{"Elite","$Target.Rule.ElitePrimary"}};
            RegisteredTypes::Fields values;
            verify(TypeRecipes::resolve(recipe,source,nullptr,values) && values["Part"]=="MixedCaseMark" &&
                values["Elite"]=="105mm","copy from derived type snapshot");
        } else {
            verify(TypeRecipes::registerType(base->WhatAmI(),base,{{"Strength","73"},{"Primary","120mm"}})==copy,"recipe reused");
        }
    }
}
}

DEFINE_HOOK(0x55B4EB,SF_TestRegisteredTypes,5) {
    if(GetFileAttributesA("Starfall.test")==INVALID_FILE_ATTRIBUTES) return 0;
    const bool loading=GetFileAttributesA("reload.flag")!=INVALID_FILE_ATTRIBUTES;
    if(loading) {
        WeaponTypeClass* gun=nullptr;
        for(auto u:UnitClass::Array) if(u && u->Type->Strength==99 && RegisteredTypes::contains(u->Type)) gun=u->GetWeapon(0)->WeaponType;
        verify(gun && EquipmentRecipes::designs.size()==2 && EquipmentRecipes::designs.contains(gun->ID) &&
            EquipmentRecipes::designs.contains(gun->Warhead->ID) && gun->Damage==80 && gun->Warhead->CellSpread==1.5f,
            "restored equipment chain");
        verify(weaponFireScripts.contains(gun) && ActionSequence::warheadScripts.contains(gun->Warhead),"restored script bindings");
        auto old=EquipmentRecipes::designs.at(gun->ID);
        verify(EquipmentRecipes::derive(static_cast<WeaponTypeClass*>(old.base),old.overrides)==gun,"restored weapon reused");
        BulletClass* flying=nullptr;
        for(auto b:BulletClass::Array) if(b && b->WeaponType==gun && b->WH==gun->Warhead) flying=b;
        verify(flying && flying->Target && flying->Health==80,"in-flight prototype shell restored");
        auto victim=abstract_cast<UnitClass*>(flying->Target);
        verify(victim!=nullptr,"restored shell target");
        verifyVisualBindings(flying->Owner,victim,gun);
        auto before=victim->Health;
        auto house=HouseClass::CurrentPlayer;
        int money=house->Available_Money();
        flying->Detonate(victim->GetCoords());
        verify(victim->Health<before,"restored shell inflicted damage");
        verify(house->Available_Money()==money+7,"restored detonation callback ran once");
        verifyBatch(HouseClass::CurrentPlayer);
        auto root=InfantryTypeClass::Find("E1");
        verify(Research::Detail::productionType(house,root)==InfantryTypeClass::Find("FLAKT") &&
            house->CanBuild(InfantryTypeClass::Find("SHK"),false,false)==CanBuildResult::Unbuildable,"current model restored in acquisition order");
        verify(Research::grantNamed(house->ArrayIndex,house->Type->ID,"retirethird")>=0 &&
            Research::Detail::productionType(house,root)==InfantryTypeClass::Find("SHK") &&
            house->CanBuild(InfantryTypeClass::Find("SHK"),false,false)==CanBuildResult::Buildable,"retiring upgrade restores preceding model");
        verify(true,"registered types restored");
        TerminateProcess(GetCurrentProcess(),0);
        return 0;
    }
    if(Unsorted::CurrentFrame==31) {
        bool flying=false;
        for(auto b:BulletClass::Array) if(b && b->WeaponType && EquipmentRecipes::designs.contains(b->WeaponType->ID))
            flying=b->Location!=b->SourceCoords;
        verify(flying,"prototype shell advanced before save");
        verify(ScenarioClass::SaveGame("Saved Games\\RegisteredTypes.sav",L"Registered types"),"save design batch");
        TerminateProcess(GetCurrentProcess(),0);
    }
    if(Unsorted::CurrentFrame!=30) return 0;
    readSkills();
    HouseClass* owner=HouseClass::CurrentPlayer;
    auto original=UnitTypeClass::Find("HTNK");
    auto& specs=ActiveSkills::specs;
    auto skill=std::find_if(specs.begin(),specs.end(),[](const auto& s){return s.id=="mutaterhino";});
    verify(skill!=specs.end() && skill->all,"multi-cast skill loaded");
    TechnoTypeClass* design=nullptr;
    for(short x:{short(56),short(66)}) {
        auto tank=spawnUnit(original,owner,MapClass::Instance.GetCellAt(CellStruct{x,82})->GetCoordsWithBridge());
        verify(tank!=nullptr,"placed original");
        verify(ActiveSkills::execute(owner->ArrayIndex,static_cast<int>(skill-specs.begin()),tank->UniqueID,0,{}),"cast mutation");
        auto type=tank->GetTechnoType();
        verify(type!=original && (!design || type==design) && type->Strength==50 && tank->Health==50 &&
            type->Weapon[0].WeaponType==WeaponTypeClass::Find("120mm"),"caster transformed");
        design=type;
    }
    int count=0;
    for(auto unit:UnitClass::Array) if(unit->Type==design && unit->IsAlive) ++count;
    verify(count==4 && UnitMount::links.empty(),"registered weighted spawn and mount removal");
    short x=56;
    for(auto id:{"GACNST","GAPILE","GAAIRC","GAPOWR"}) {
        auto at=MapClass::Instance.GetCellAt(CellStruct{x,76})->GetCoordsWithBridge();
        verify(BuildingSpawn::create(BuildingTypeClass::Find(id),owner,at,5),"placed production fixture");
        x+=6;
    }
    auto batch=std::find_if(specs.begin(),specs.end(),[](const auto& s){return s.id=="prototypebatch";});
    auto caster=spawnUnit(original,owner,MapClass::Instance.GetCellAt(CellStruct{73,85})->GetCoordsWithBridge());
    auto root=InfantryTypeClass::Find("E1"),second=InfantryTypeClass::Find("SHK");
    auto other=HouseClass::FindByPlayerAt(HouseClass::PlayerAtB);
    auto grant=[&](const char* id){return Research::grantNamed(owner->ArrayIndex,owner->Type->ID,id)>=0;};
    verify(Research::Detail::productionType(owner,root)==root && grant("modelfirst") &&
        Research::Detail::productionType(owner,root)==InfantryTypeClass::Find("E2") && grant("modelsecond") &&
        Research::Detail::productionType(owner,root)==second && Research::Detail::productionType(other,root)==root,
        "production query follows only the acting house");
    verify(owner->CanBuild(root,false,false)==CanBuildResult::Unbuildable &&
        owner->CanBuild(InfantryTypeClass::Find("E2"),false,false)==CanBuildResult::Unbuildable &&
        owner->CanBuild(second,false,false)==CanBuildResult::Buildable,"only latest model passes native production check");
    Skill copy;copy.id="copycurrent";copy.trigger="onfire";
    auto event=eventSnapshot("onfire",caster,caster,caster,caster,0);
    Objects live;
    verify(readAction(copy,copy.id) && apply(copy.actions.front(),event,caster,live,1),"INI registers from current model");
    auto derived=InfantryTypeClass::Find(event.registeredType.c_str());
    verify(derived && RegisteredTypes::types.at(derived).base==second && derived->Cost==second->Strength &&
        TypeRecipes::iniField(derived,"CopyPart")=="CurrentModelPart","recipe uses current model rules and map INI");
    verify(batch!=specs.end() && caster && ActiveSkills::execute(owner->ArrayIndex,static_cast<int>(batch-specs.begin()),caster->UniqueID,caster->UniqueID,caster->GetMapCoords()),"register all categories");
    verifyBatch(owner);
    verify(grant("modelthird") && Research::Detail::productionType(owner,root)==InfantryTypeClass::Find("FLAKT"),
        "third upgrade wins despite earlier registration");
    UnitClass* equipped=nullptr;
    for(auto u:UnitClass::Array) if(u && u->Type->Strength==99 && RegisteredTypes::contains(u->Type)) equipped=u;
    verify(equipped && EquipmentRecipes::designs.size()==2,"Lua assembled armed vehicle");
    auto weapon=equipped->GetWeapon(0)->WeaponType;
    verify(weaponFireScripts.contains(weapon) && ActionSequence::warheadScripts.contains(weapon->Warhead),"new script bindings");
    auto targetCell=equipped->GetMapCoords();targetCell.Y+=4;
    auto foe=HouseClass::FindByPlayerAt(HouseClass::PlayerAtB);
    auto dummy=spawnUnit(original,foe,MapClass::Instance.GetCellAt(targetCell)->GetCoordsWithBridge());
    verify(dummy!=nullptr,"prototype target placed");
    verifyVisualBindings(equipped,dummy,weapon);
    dummy->Deactivate();dummy->DiscoveredBy(owner);
    auto direction=equipped->GetTargetDirection(dummy);
    equipped->PrimaryFacing.SetCurrent(direction);equipped->SecondaryFacing.SetCurrent(direction);
    equipped->RearmTimer.Stop();equipped->Fire(dummy,0);dispatch();
    return 0;
}
