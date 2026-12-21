#include "../../../src/Starfall.cpp"
#include <TacticalClass.h>
#include <WWMouseClass.h>
#include <Drawing.h>
namespace {
void check(bool result,const char* msg) {
    std::ofstream("status.log",std::ios::app)<<(result?"PASS ":"FAIL ")<<msg<<std::endl;
    if(!result) TerminateProcess(GetCurrentProcess(),2);
}
void capture(TechnoClass* u,const char* name,int badge=-1) {
    auto t=TacticalClass::Instance;
    auto r=DSurface::ViewBounds;
    t->TacticalPos=t->CoordsToScreen(u->GetCoords())-Point2D{r.Width/2,r.Height/2};
    auto aim=WWMouseClass::Instance->XY1;
    bool hover=!strcmp(name,"hover.ppm");
    MapClass::Instance.MarkNeedsRedraw(2);
    GScreenClass::Instance.Render();
    auto p=t->CoordsToClient(u->GetCoords()).first;
    const bool building=u->WhatAmI()==AbstractType::Building;
    if(building) {
        check(ArtSp::TipsLabel::project(u,HouseClass::CurrentPlayer,p),"building anchor");
        p.Y+=54;
    }
    auto surface=DSurface::Composite;
    if(hover) {
        if(badge>=0) {
            Point2D roof{p.X,p.Y-54};
            aim=roof+Point2D{r.X-84+18*badge,r.Y+26-9*badge};
        }
        auto old=DSurface::Temp;
        DSurface::Temp=surface;
        pendingResearchUnits.insert(u->UniqueID);
        // The native mouse thread can update XY1 while the test is drawing.
        // Only evaluate frames that kept the requested cursor position.
        bool steady=false;
        for(int attempt=0;attempt<5 && !steady;++attempt) {
            WWMouseClass::Instance->XY1=aim;
            if(badge>=0 && !ArtSp::Status::overIcons({p.X,p.Y-54},StatusHUD::rows.at(u->UniqueID).iconArea,true)) {
                if(WWMouseClass::Instance->XY1!=aim) continue;
                check(false,"hover follows the diagonal");
            }
            StatusHUD::draw();
            steady=WWMouseClass::Instance->XY1==aim;
        }
        DSurface::Temp=old;
        check(steady,"stable hover position");
        check(pendingResearchUnits.erase(u->UniqueID)==1,"drawing never flushes research grants");
        WORD ink=0;
        auto buf=static_cast<WORD*>(surface->Lock(aim.X-r.X+14,aim.Y-r.Y-18));
        if(buf) {ink=*buf;surface->Unlock();}
        if(ink!=Drawing::RGB_To_Int(75,130,162))
            std::ofstream("status.log",std::ios::app)<<"hover "<<badge<<" at "<<aim.X<<","<<aim.Y<<" ink "<<ink<<std::endl;
        check(ink==Drawing::RGB_To_Int(75,130,162),"buff hover tooltip");
    }
    if(hover) return;
    const int width=building?280:180;
    auto base=static_cast<const BYTE*>(surface->Lock(r.X+p.X-width/2,r.Y+p.Y-86));check(base,"preview");
    std::ofstream out(name,std::ios::binary);out<<"P6\n"<<width<<" 136\n255\n";
    int pitch=surface->GetPitch();
    const int shifts[]={Drawing::RedShiftLeft,Drawing::GreenShiftLeft,Drawing::BlueShiftLeft};
    const int masks[]={255>>Drawing::RedShiftRight,255>>Drawing::GreenShiftRight,255>>Drawing::BlueShiftRight};
    for(int y=0;y<136;++y) for(int x=0;x<width;++x) {
        auto v=reinterpret_cast<const WORD*>(base+y*pitch)[x];
        for(int k=0;k<3;++k) out.put(static_cast<char>(((v>>shifts[k])&masks[k])*255/masks[k]));
    }
    // The middle icon uses the built-in question mark. An empty frame
    // alone must not satisfy the draw test.
    bool bright=false;
    if(!strcmp(name,"selected.ppm")) {
        for(int y=42;y<=50;++y) for(int x=93;x<103;++x) {
            auto pixel=reinterpret_cast<const WORD*>(base+y*pitch)[x];
            if(((pixel>>shifts[1])&masks[1])>masks[1]/2) bright=true;
        }
    }
    // The loose bar frame on load has a bright edge beyond the filled portion.
    auto pixel=[&](int x,int y){return reinterpret_cast<const WORD*>(base+y*pitch)[x];};
    const auto white=Drawing::RGB_To_Int(255,255,255);
    if(!strcmp(name,"selected.ppm") || !strcmp(name,"infantry.ppm")) {
        bool gi=!strcmp(name,"infantry.ppm");
        int left=gi?83:73,top=gi?59:58,width=gi?18:36;
        const auto& area=StatusHUD::rows.at(u->UniqueID).iconArea;
        check(area.Y+16==1 && 90+area.X>=(gi?82:72),
            gi?"infantry buffs clear HP and number":"vehicle buffs clear HP and number");
        bool aligned=true;
        for(int x=left;x<left+width;++x) {
            for(int y=0;y<4;++y) {
                auto hp=pixel(x,top+y),bar=pixel(x,top+5+y);
                bool border=y==0 || y==3 || x==left || x==left+width-1;
                aligned&=(hp==white)==border && (bar==white)==border;
            }
        }
        check(aligned,gi?"infantry bars 18x4":"vehicle bars 36x4");
        auto high=gi?Drawing::RGB_To_Int(40,207,255):Drawing::RGB_To_Int(255,180,50);
        int filled=gi?6:11;
        bool pips=true;
        for(int i=0;i<(width-2)/2;++i) {
            auto x=left+1+i*2;
            pips&=(pixel(x,top+6)==high)==(i<filled) && pixel(x+1,top+6)!=high;
        }
        check(pips,gi?"infantry 8 pips":"vehicle 17 pips");
    }
    if(building) {
        const int depth=static_cast<BuildingClass*>(u)->Type->GetFoundationHeight(false);
        const int pips=depth*15/2;
        const int numberCenter=width/2-4*pips-13,top=32+2*pips-4;
        const int gold=Drawing::RGB_To_Int(255,227,155);
        check((pixel(numberCenter,top)==gold && pixel(numberCenter-5,top)==gold)==u->IsSelected,
            "selected building number sits outside the lower-left HP endpoint");
        if(!strcmp(name,"factory.ppm")) {
            const auto ink=Drawing::RGB_To_Int(11,26,43);
            check(pixel(102,19)==ink && pixel(125,34)==ink,"overflow follows building HP slope");
        }
    }
    if(!strcmp(name,"plant-full.ppm") || !strcmp(name,"small.ppm") || !strcmp(name,"factory.ppm")) {
        // Compare the leading edge and center of every full pip on both strips.
        const int depth=static_cast<BuildingClass*>(u)->Type->GetFoundationHeight(false);
        bool aligned=true;
        for(int i=0;i<depth*15/2;++i) {
            const int x=width/2-1-4*i,y=33+2*i;
            aligned&=pixel(x,y)==Drawing::RGB_To_Int(0,140,0) &&
                pixel(x,y+1)==Drawing::RGB_To_Int(0,255,0) &&
                pixel(x+3,y+7)==Drawing::RGB_To_Int(176,216,248) &&
                pixel(x+3,y+8)==Drawing::RGB_To_Int(120,188,240);
        }
        check(aligned,"building bar pips offset down and right from native HP");
    }
    auto edge=pixel(100,65);
    auto levelEdge=reinterpret_cast<const WORD*>(base+53*pitch)[62];
    auto aboveIcon=pixel(98,37);
    surface->Unlock();
    if(!strcmp(name,"selected.ppm")) check(levelEdge==Drawing::RGB_To_Int(255,227,155) &&
        edge==Drawing::RGB_To_Int(8,20,32),"selected shows number and bar");
    if(!strcmp(name,"normal.ppm")) check(levelEdge!=Drawing::RGB_To_Int(255,227,155) &&
        edge!=Drawing::RGB_To_Int(8,20,32),"unselected hides number and bar");
    if(!strcmp(name,"expired.ppm")) check(edge==Drawing::RGB_To_Int(40,207,255),"loose frame replacement");
    if(!strcmp(name,"selected.ppm")) check(aboveIcon!=Drawing::RGB_To_Int(7,16,27),"unframed icon");
    if(!strcmp(name,"selected.ppm")) check(bright,"MIX icon content");
}
}
DEFINE_HOOK(0x55B4EB,SF_StatusTest,5) {
    int frame=Unsorted::CurrentFrame;
    bool load=GetFileAttributesA("reload.flag")!=INVALID_FILE_ATTRIBUTES;
    auto h=HouseClass::CurrentPlayer;
    static DWORD id=0;
    static FootClass* soldier=nullptr;
    static BuildingClass *plant=nullptr,*smallSite=nullptr,*factory=nullptr;
    if(frame==35 && !load) {
        MapClass::Instance.Reveal(h);
        check(skills.contains("growth") && skills.contains("charge") && skills.contains("temporary") &&
            skills.contains("locked") && skills.contains("other") && !skills.contains("invalid"),"parse and reject bad field");
        check(StatusHUD::defaults.maxCount==3 && StatusHUD::defaults.buffs.display==ArtSp::Status::Display::Always,"global options");
        auto u=spawnUnit(TechnoTypeClass::Find("MTNK"),h,MapClass::Instance.GetCellAt(CellStruct{55,62})->GetCoordsWithBridge());
        check(u && grantToUnit(u,PassiveGrant{{"growth","locked","charge","other"},-1}),"grant");
        id=u->UniqueID;std::ofstream("status.id")<<id;
        check(changeUnitStacks(u,"growth",6,20),"stack");
        counts[id]["charge"].count=2;
        recordTrigger(skills.at("charge"),id,u);
        soldier=spawnUnit(InfantryTypeClass::Find("E1"),h,MapClass::Instance.GetCellAt(CellStruct{50,62})->GetCoordsWithBridge());
        auto place=[&](const char* name,CellStruct cell) {
            auto type=BuildingTypeClass::Find(name);
            auto b=type?static_cast<BuildingClass*>(type->CreateObject(h)):nullptr;
            check(b && b->Unlimbo(MapClass::Instance.GetCellAt(cell)->GetCoordsWithBridge(),DirType::North),name);
            return b;
        };
        plant=place("GAPOWR",{44,62});
        smallSite=place("GAPILL",{51,71});
        factory=place("GAWEAP",{60,73});
        check(grantToUnit(smallSite,PassiveGrant{{"other","fullbar"},-1}),"number only");
        check(grantToUnit(factory,PassiveGrant{{"growth","locked","badgeonly","logoonly","fullbar"},-1}),"overflow row");
        for(auto target:std::array<TechnoClass*,2>{soldier,plant}) {
            check(target && grantToUnit(target,PassiveGrant{{"growth"},-1}),"grant status");
            check(changeUnitStacks(target,"growth",6,20),"charge status");
        }
        MapClass::UnselectAll();u->Select();
    }
    if(load && !id) std::ifstream("status.id")>>id;
    if(frame!=43 && frame!=55 && frame!=60 && frame!=68 && frame!=85) return 0;
    TechnoClass* u=nullptr;for(auto v:UnitClass::Array) if(v->UniqueID==id) u=v;
    check(u && StatusHUD::rows.contains(id),"present");
    auto eval=[&](const ConfigFormula& f,const string& key) {
        return stateFormulaValue(f,u,nullptr,UnitHealth::snapshot(u),key,true).value_or(-99);
    };
    if(frame==43 || frame==68) {
        auto& c=*skills.at("other").status;
        check(eval(c.value,"other")==7 && eval(c.digits,"other")==3 &&
            eval(skills.at("charge").status->digits,"charge")==1,"live stats");
    }
    if(frame==43) {
        MapClass::UnselectAll();soldier->Select();capture(soldier,"infantry.ppm");
        MapClass::UnselectAll();plant->Select();capture(plant,"plant.ppm");
        auto& icons=StatusHUD::rows.at(plant->UniqueID).iconArea;
        check(icons.X==-64 && icons.Width==16,"building icon starts one pip beyond lower-left HP end");
        check(grantToUnit(plant,PassiveGrant{{"fullbar"},-1}),"fill plant bar");
        MapClass::UnselectAll();capture(plant,"plant-unselected.ppm");
        check(icons.X==-64 && icons.Width==16,"building icon stays put after deselection");
        smallSite->Select();capture(smallSite,"small.ppm");
        check(StatusHUD::rows.at(smallSite->UniqueID).iconArea.Width==0,"number alone without icon gap");
        check(grantToUnit(smallSite,PassiveGrant{{"badgeonly","locked","logoonly"},-1}),"long row on short HP strip");
        MapClass::UnselectAll();factory->Select();capture(factory,"factory.ppm");
        const auto& group=StatusHUD::rows.at(factory->UniqueID).iconArea;
        check(group.X==-92 && group.Width==52,"diagonal group holds its left edge despite overflow marker");
        const auto savedMouse=WWMouseClass::Instance->XY1;
        for(int i=0;i<3;++i) capture(factory,"hover.ppm",i);
        WWMouseClass::Instance->XY1=savedMouse;
        MapClass::UnselectAll();u->Select();
        capture(u,"selected.ppm");
        check(StatusHUD::rows.at(id).lift>10,"draw badges");
        Point2D anchor{};
        check(ArtSp::TipsLabel::project(u,h,anchor),"anchor");
        auto oldMouse=WWMouseClass::Instance->XY1;
        WWMouseClass::Instance->XY1=anchor+Point2D{-10,DSurface::ViewBounds.Y-7};
        capture(u,"hover.ppm");
        WWMouseClass::Instance->XY1=oldMouse;
        MapClass::UnselectAll();
        check(!u->IsSelected,"deselected");
        capture(u,"normal.ppm");
        check(StatusHUD::rows.at(id).iconArea.Y==-15,"unselected buffs keep the same height");
        check(StatusHUD::rows.at(id).lift>10,"always visible buffs survive deselection");
        u->Select();
        check(grantToUnit(u,PassiveGrant{{"temporary"},30}),"temporary grant");
    }
    if(frame==55 && !load) {
        MapClass::UnselectAll();plant->Select();capture(plant,"plant-full.ppm");
        MapClass::UnselectAll();smallSite->Select();capture(smallSite,"small-buffs.ppm");
        check(StatusHUD::rows.at(smallSite->UniqueID).iconArea.X==-32,"long row clears lower-left number");
        MapClass::UnselectAll();
    }
    if(frame==55 || frame==68) {
        if(!u->IsSelected) u->Select();
        auto& c=*skills.at("temporary").status;
        check(eval(c.value,"temporary")==73-frame && eval(c.maximum,"temporary")==30,"temporary countdown");
        capture(u,load?"reload.ppm":"temporary.ppm");
        check(StatusHUD::rows.at(id).iconArea.Y+16<=-3,"wide buff row stays clear of the number");
    }
    if(!load && frame==60) {
        check(ScenarioClass::SaveGame("Saved Games\\Status.sav",L"Status"),"saved");
        TerminateProcess(GetCurrentProcess(),0);
    }
    if(frame==85) {
        check(!ownsPassive(u,"temporary") && StatusHUD::rows.at(id).sources.size()==4,"expired restores UI");
        capture(u,"expired.ppm");
        TerminateProcess(GetCurrentProcess(),0);
    }
    return 0;
}
