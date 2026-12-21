#include "../../../src/Starfall.cpp"
#include <TacticalClass.h>
#include <Drawing.h>

namespace {
void check(bool ok,const char* label) {
    std::ofstream("buff-icons.log",std::ios::app)<<(ok?"PASS ":"FAIL ")<<label<<std::endl;
    if(!ok) TerminateProcess(GetCurrentProcess(),2);
}

void capture(TechnoClass* unit,const char* file,const char* label) {
    check(unit,"map unit transferred to player one");
    MapClass::UnselectAll();
    unit->Select();
    auto t=TacticalClass::Instance;
    auto view=DSurface::ViewBounds;
    t->TacticalPos=t->CoordsToScreen(unit->GetCoords())-Point2D{view.Width/2,view.Height/2};
    MapClass::Instance.MarkNeedsRedraw(2);
    GScreenClass::Instance.Render();
    Point2D p{};
    check(ArtSp::TipsLabel::project(unit,HouseClass::CurrentPlayer,p),"visible");
    const bool building=unit->WhatAmI()==AbstractType::Building;
    check(StatusHUD::rows.contains(unit->UniqueID),"status row present");
    const auto area=StatusHUD::rows.at(unit->UniqueID).iconArea;
    check(area.Width==(building?52:70),"visible icon count");
    auto surface=DSurface::Composite;
    const int width=190,height=142;
    auto bytes=static_cast<const BYTE*>(surface->Lock(view.X+p.X-95,view.Y+p.Y-50));
    check(bytes,"capture");
    std::ofstream out(file,std::ios::binary);
    out<<"P6\n"<<width<<" "<<height<<"\n255\n";
    auto pixel=[&](int x,int y){return reinterpret_cast<const WORD*>(bytes+y*surface->GetPitch())[x];};
    const int shifts[]={Drawing::RedShiftLeft,Drawing::GreenShiftLeft,Drawing::BlueShiftLeft};
    const int masks[]={255>>Drawing::RedShiftRight,255>>Drawing::GreenShiftRight,255>>Drawing::BlueShiftRight};
    for(int y=0;y<height;++y) for(int x=0;x<width;++x)
        for(int k=0;k<3;++k) out.put(static_cast<char>(((pixel(x,y)>>shifts[k])&masks[k])*255/masks[k]));
    out.close();
    const bool infantry=unit->WhatAmI()==AbstractType::Infantry;
    const int slots=building?7:(infantry?8:17);
    const int filled=building?6:(infantry?4:12);
    const int blue=building?Drawing::RGB_To_Int(176,216,248):Drawing::RGB_To_Int(40,207,255);
    for(int i=0;i<slots;++i) {
        const int x=building?97-4*i:(infantry?89:79)+2*i;
        const int y=building?58+2*i:60;
        check((pixel(x,y)==blue)==(i<filled),"preview progress pip");
    }
    const int cx=building?54:(infantry?77:67),top=building?60:49;
    check(pixel(cx,top)==Drawing::RGB_To_Int(255,227,155),"number frame");
    int bright=0;
    for(int y=top+2;y<top+14;++y) for(int x=cx-7;x<cx+7;++x)
        bright+=((pixel(x,y)>>shifts[1])&masks[1])>masks[1]*3/4;
    check(bright>=4,"number visible inside frame");
    const int shades[]={Drawing::RGB_To_Int(255,73,38),Drawing::RGB_To_Int(34,231,132),
        Drawing::RGB_To_Int(255,215,46),Drawing::RGB_To_Int(54,173,244)};
    for(int i=0;i<(building?3:4);++i) {
        const int left=95+area.X+18*i,top=50+(building?-12-9*i:area.Y);
        const int expected=shades[i+(building && i>0)];
        int matches=0;
        for(int y=top;y<top+16;++y) for(int x=left;x<left+16;++x) matches+=pixel(x,y)==expected;
        check(matches>=4,"icon palette and order");
    }
    surface->Unlock();
    check(true,label);
}
}

DEFINE_HOOK(0x55B4EB,SF_BuffIconsTest,5) {
    if(Unsorted::CurrentFrame!=45 || GetFileAttributesA("Starfall.test")==INVALID_FILE_ATTRIBUTES) return 0;
    auto owner=HouseClass::CurrentPlayer;
    MapClass::Instance.Reveal(owner);
    UnitClass* tank=nullptr;
    InfantryClass* soldier=nullptr;
    BuildingClass* pillbox=nullptr;
    for(auto u:UnitClass::Array) if(u->Owner==owner && u->GetMapCoords()==CellStruct{54,70}) tank=u;
    for(auto u:InfantryClass::Array) if(u->Owner==owner && u->GetMapCoords()==CellStruct{51,72}) soldier=u;
    for(auto b:BuildingClass::Array) if(b->Owner==owner && b->Type==BuildingTypeClass::Find("GAPILL")) pillbox=b;
    capture(tank,"tank.ppm","tank icons");
    capture(soldier,"soldier.ppm","infantry icons");
    capture(pillbox,"pillbox.ppm","building icons");
    TerminateProcess(GetCurrentProcess(),0);
    return 0;
}
