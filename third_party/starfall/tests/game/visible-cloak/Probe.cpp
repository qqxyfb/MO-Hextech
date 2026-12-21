#include "../../../src/Starfall.cpp"

namespace {
TechnoClass* watching=nullptr;
bool worldSilhouette=false;
void check(bool ok,const char* msg) {
    std::ofstream("visible-cloak.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<msg<<'\n';
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}
int ink(FootClass* unit,std::vector<int>* footprint=nullptr) {
    auto view=DSurface::ViewBounds;
    auto surface=DSurface::Temp;
    auto tactical=TacticalClass::Instance;
    const auto camera=tactical->TacticalPos;
    tactical->TacticalPos=TacticalClass::CoordsToScreen(unit->GetRenderCoords())-Point2D{view.Width/2,view.Height/2};
    surface->FillRect(&view,0x79EF);
    ZBuffer::Instance->Fill(0xFFFF);ABuffer::Instance->Fill(0x7F);
    unit->DrawIfVisible(&view,true,0);
    const auto bits=static_cast<BYTE*>(surface->Lock(view.X,view.Y));
    int distance=0;
    for(int y=0;y<view.Height;++y) {
        auto pixels=reinterpret_cast<const WORD*>(bits+y*surface->GetPitch());
        for(int x=0;x<view.Width;++x) if(pixels[x]!=0x79EF) {
            if(footprint) footprint->push_back(y*view.Width+x);
            RGBClass a(pixels[x],true),b(0x79EF,true);
            distance+=abs(a.Red-b.Red)+abs(a.Green-b.Green)+abs(a.Blue-b.Blue);
        }
    }
    surface->Unlock(); tactical->TacticalPos=camera;
    return distance;
}
}
DEFINE_HOOK_AGAIN(0x705E27,SF_TestCloakWorldStyle,7)
DEFINE_HOOK(0x73CF3D,SF_TestCloakWorldStyle,9) {
    if(watching && R->ESI<TechnoClass*>()==watching && R->EAX<VisualType>()==VisualType::Shadowy)
        worldSilhouette=true;
    return 0;
}
DEFINE_HOOK(0x55B4EB,SF_TestVisibleCloak,5) {
    if(Unsorted::CurrentFrame!=35 || GetFileAttributesA("Starfall.test")==INVALID_FILE_ATTRIBUTES) return 0;
    Research::ensureReady();
    auto owner=HouseClass::FindByPlayerAt(HouseClass::PlayerAtB);
    for(const char* id:{"E1","MTNK"}) {
        auto type=TechnoTypeClass::Find(id);
        auto unit=static_cast<FootClass*>(type->CreateObject(owner));
        auto cell=MapClass::Instance.GetCellAt(CellStruct{56,72});
        check(unit->Unlimbo(cell->GetCoords(),DirType::North),"placed unit");
        cell->Unshroud();cell->CleanFog(); unit->CloakState=CloakState::Cloaked;
        check(unit->VisualCharacter(false,nullptr)==VisualType::Hidden,"native undetected");
        TypeRecipes::bindCloakRules();
        const bool selectable=unit->CanBeSelectedNow();
        const int configured=ink(unit);
        check(id[0]=='E'?configured>0:configured==0,"map global and type override");
        ArtSp::VisibleCloak::readGlobal("no","8%");
        ArtSp::VisibleCloak::bind(type,"yes");
        const auto selectables=TacticalClass::Instance->SelectableCount;
        const int faint=ink(unit);
        check(TacticalClass::Instance->SelectableCount==selectables,"silhouette excluded from native picking list");
        ArtSp::VisibleCloak::readGlobal("yes","100%"); ArtSp::VisibleCloak::bind(type,{});
        const int strong=ink(unit);
        if(id[0]=='E') {
            check(configured==strong,"AudioVisual opacity inherited from map");
            const bool shadows=Game::bDrawShadow;
            Game::bDrawShadow=false;
            auto infantry=static_cast<InfantryClass*>(unit);
            const int viewer=HouseClass::CurrentPlayer->ArrayIndex;
            for(auto sequence:{Sequence::Guard,Sequence::Deployed}) {
                infantry->PlayAnim(sequence,true);
                for(int direction=0;direction<8;++direction) {
                    infantry->PrimaryFacing.SetCurrent(DirStruct(static_cast<DirType>(direction*32)));
                    std::vector<int> silhouette,native;
                    ink(unit,&silhouette);
                    cell->Sensors_AddOfHouse(viewer);
                    ink(unit,&native);
                    cell->Sensors_RemOfHouse(viewer);
                    check(!native.empty() && native==silhouette,"GI silhouette covers native body pixels");
                }
            }
            Game::bDrawShadow=shadows;
        }
        unit->CloakState=CloakState::Uncloaked;
        check(ink(unit)>0,"native opaque reference");
        unit->CloakState=CloakState::Cloaked;
        std::ofstream("visible-cloak.log",std::ios::app)<<id<<" faint="<<faint<<" strong="<<strong<<'\n';
        check(faint>0 && strong>4*faint,"adjustable silhouette");
        check(unit->CanBeSelectedNow()==selectable && unit->VisualCharacter(false,nullptr)==VisualType::Hidden &&
            unit->CloakState==CloakState::Cloaked,"native selection and cloak unchanged");
        auto tactical=TacticalClass::Instance;
        auto location=unit->GetCoords();
        tactical->SetTacticalPosition(&location);
        MapClass::Instance.MarkNeedsRedraw(2);
        watching=unit;worldSilhouette=false;
        GScreenClass::Instance.Render();
        watching=nullptr;
        check(worldSilhouette,"normal tactical frame draws undetected silhouette");
        const auto* picks=&Unsorted::TacticalSelectables[0];
        check(std::none_of(picks,picks+tactical->SelectableCount,[&](const auto& p){return p.Object==unit;}),
            "hidden unit absent from world picking list");
        auto originalFlags=cell->AltFlags;
        cell->AltFlags=static_cast<AltCellFlags>(static_cast<unsigned>(originalFlags) & ~static_cast<unsigned>(AltCellFlags::Clear));
        check(cell->IsShrouded() && !ink(unit),"shroud conceals silhouette");
        cell->AltFlags=originalFlags;
        auto viewer=HouseClass::CurrentPlayer;
        cell->Sensors_AddOfHouse(viewer->ArrayIndex);
        int detected=ink(unit);
        ArtSp::VisibleCloak::reset();
        check(detected==ink(unit) && detected>0,"detected appearance unchanged");
        cell->Sensors_RemOfHouse(viewer->ArrayIndex);
        check(!ink(unit),"disabled hidden");
        unit->UnInit();
    }
    check(true,"native infantry and vehicle silhouettes");
    TerminateProcess(GetCurrentProcess(),0);return 0;
}
