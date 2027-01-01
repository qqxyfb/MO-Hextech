// Native surface/input boundary. Layout and command selection live in ui/CardPanel.h.
#include "PreferencePanel.inc"
static int detailPage=0;
static std::string detailTitle;
static hex::ui::Layout panelLayout() {
    const auto& r=DSurface::ViewBounds;
    const hex::ui::Rect viewport{r.X,r.Y,r.Width,r.Height};
    if(gPanel.choosingPreference) return hex::ui::preferenceLayout(viewport);
    if(gPanel.collection.visible) return hex::ui::scoreboard(viewport,int(gHouses.size()));
    return hex::ui::layout(viewport,int(gPanel.displayed(gView).size()));
}
static size_t longestRow() {
    size_t longest=0;
    for(const auto& row:gPicked) longest=std::max(longest,row.size());
    return longest;
}
static bool panelReady() {
    return gState==State::Active && gDriver && gView.sequence && DSurface::Composite &&
        DSurface::ViewBounds.Width>=480 && DSurface::ViewBounds.Height>=400 &&
        Unsorted::TacticalActive && Unsorted::ScenarioStarted && Game::IsActive &&
        (!SessionClass::IsCampaign() || (!Unsorted::UserInputLocked && ScenarioClass::Instance &&
            !ScenarioClass::Instance->UserInputLocked && HouseClass::CurrentPlayer &&
            !HouseClass::CurrentPlayer->Defeated));
}

extern "C" __declspec(dllexport) int __cdecl HX_DraftPauseV1(int permitStep) noexcept {
    if(gOnline) return hxpause::Online;
    if(!gPanel.visible || gPaused || (!SessionClass::IsSkirmish() && !SessionClass::IsCampaign()) || !panelReady() ||
       !WWMouseClass::Instance || !ScenarioClass::Instance || Unsorted::UserInputLocked ||
       ScenarioClass::Instance->UserInputLocked || !HouseClass::CurrentPlayer ||
       HouseClass::CurrentPlayer->Defeated || HouseClass::CurrentPlayer->IsObserver())
        return hxpause::Inactive;
    const bool pending = gPanel.pending.has_value();
    const auto state = gPanel.draftPause(gOnline, permitStep != 0);
    if(pending && !gPanel.pending) {
        try { gPanelStatus="结算超时，请重试或重新打开面板"; } catch(...) {}
    }
    return state;
}

static hex::ui::Rect testButton(const hex::ui::Layout& l) {
    return {(gView.draftPreferences?l.preferenceTab.x:l.tab.x)-112,l.tab.y,104,l.tab.h};
}
static hex::ui::Rect freezeButton(const hex::ui::Layout& l) {
    return {l.tab.x+l.tab.w-162,l.tab.y+l.tab.h+6,162,25};
}
static bool testAvailable() {
    return gDriver->current().testMode() && !gPanel.visible && !(gDriver->current().view(gLocal).used & hex::TestUsed) && !gNotice.bright(GetTickCount64());
}
// NADRON and CAEXPS share AlphaImage=REPRING. This is a single raw
// brightness mask (127 is neutral), not an animation using ANIM.PAL.
static void drawCraneRing(DSurface* surface,RectangleStruct bounds,Point2D at) {
    auto* crane=BuildingTypeClass::Find("NADRON");
    if(!crane || !crane->AlphaImage) crane=BuildingTypeClass::Find("CAEXPS");
    auto* image=crane && crane->AlphaImage?crane->AlphaImage->GetData():nullptr;
    if(!image || !image->Frames || surface->GetBytesPerPixel()!=2) return;
    const auto& frame=image->GetFrameHeader(0);
    if((frame.Flags&3)>1 || frame.Width<=0 || frame.Height<=0) return;
    auto* mask=image->GetPixels(0);
    if(!mask) return;
    const int ox=at.X-image->Width/2+frame.Left,oy=at.Y-image->Height/2+frame.Top;
    const int x0=std::max(ox,bounds.X),y0=std::max(oy,bounds.Y);
    const int x1=std::min(ox+frame.Width,bounds.X+bounds.Width);
    const int y1=std::min(oy+frame.Height,bounds.Y+bounds.Height);
    if(x0>=x1 || y0>=y1) return;
    TacticalClass::Instance->RegisterDirtyArea({x0,y0,x1-x0,y1-y0},false);
    auto* pixels=static_cast<BYTE*>(surface->Lock(0,0));
    if(!pixels) return;
    const auto pitch=surface->GetPitch();
    for(int y=y0;y<y1;++y) {
        auto* row=reinterpret_cast<WORD*>(pixels+y*pitch);
        for(int x=x0;x<x1;++x) {
            const int alpha=mask[(y-oy)*frame.Width+x-ox];
            if(alpha==127 || !alpha) continue;
            const auto rgb=Drawing::Int_To_RGB(row[x]);
            auto light=[alpha](int c){return std::min(255,c*alpha/127);};
            row[x]=WORD(Drawing::RGB_To_Int(light(rgb.R),light(rgb.G),light(rgb.B)));
        }
    }
    surface->Unlock();
}
// Same bracket projection and fog, cloak, disguise and transport tests as
// Starfall's native unit labels. Only local drawing, never attach a warhead.
static void drawUnitFeedback(hex::Frame now) {
    auto* viewer=HouseClass::CurrentPlayer;
    auto* surface=DSurface::Composite;
    auto bounds=DSurface::ViewBounds;
    if(!viewer || !surface || !TacticalClass::Instance) return;
    auto arrow=[&](const char* name,Point2D at,bool aboveBar=false) {
        auto* anim=AnimTypeClass::Find(name);
        auto* shp=anim?anim->GetImage():nullptr;
        if(!shp && anim) {
            static std::map<const AnimTypeClass*,SHPStruct*> lazy;
            auto it=lazy.find(anim);
            if(it==lazy.end()) it=lazy.emplace(anim,anim->LoadImage()).first;
            shp=it->second;
        }
        auto* image=shp?shp->GetData():nullptr;
        if(!image || !image->Frames || !FileSystem::ANIM_PAL) return;
        if(aboveBar) at.Y-=image->Height/2+2;
        TacticalClass::Instance->RegisterDirtyArea({at.X-image->Width/2,at.Y-image->Height/2,image->Width,image->Height},false);
        surface->DrawSHP(FileSystem::ANIM_PAL,image,int(now%image->Frames),&at,&bounds,
            BlitterFlags::Centered,0,0,ZGradient::Ground,1000,0,nullptr,0,0,0);
    };
    for(auto* u:TechnoClass::Array) {
        if(!u || !u->IsVisible || !u->IsOnMap || u->InLimbo || !u->Owner) continue;
        auto it=gUnitMods.find(u->UniqueID);
        if(it==gUnitMods.end()) continue;
        const auto& m=it->second;
        auto a=m.arrows;
        const bool tagged=gLocal<8 && m.foehn.marks[gLocal]>now;
        if(m.foehn.silenced>now) a.fireDown=true;
        a.armorUp|=m.immune>now || m.domeUntil>now || m.glacialEnd>now;
        a.speedUp|=m.boostEnd>now;
        a.fireUp|=m.haste>0;
        a.fireDown|=m.invertedUntil>now || m.weakenedUntil>now || (m.weakened && m.paintEnd>now);
        a.armorDown|=m.noHeal>now || m.markedUntil>now || (m.painted && m.paintEnd>now);
        a.speedDown|=m.rootedUntil>now || m.frozenUntil>now || m.glacialEnd>now || m.domeUntil>now;
        const std::string_view id=u->GetTechnoType()->ID;
        if((id=="AERO" || id=="AERO2") && alliedFor(u->Owner).skyUntil>now) a.fireUp=true;
        // Follow the native health bar. Status arrows remain independent.
        const bool showBars=u->IsSelected || u->IsMouseHovering;
        const int timed=showBars?u->IronCurtainTimer.GetTimeLeft():0;
        const int foehn=showBars?m.foehn.shields.total():0;
        const int epsilon=showBars?m.epsilon.shields.total():0;
        const int capShield=showBars?m.infil.capShield.total(now):0;
        const int psionic=showBars?m.infil.psiShield.layers(now):0;
        const int points=showBars?m.shield+foehn+epsilon+capShield:0;
        const bool nuclear=m.soviet.path && now>=m.soviet.pathEnd;
        if(nuclear) a.speedUp=a.fireUp=a.armorDown=false;
        const bool station=m.foehn.maintenance && !m.foehn.pack && !u->Deactivated && !u->IsUnderEMP();
        const bool repairing=m.foehn.craneGlow>now;
        if(!station && !repairing && !tagged && !nuclear && m.foehn.silenced<=now && m.mindPayMarkUntil<=now && !points && timed<=0 && psionic<=0 && !a.positive() && !a.negative()) continue;
        Point2D anchor{};
        if(!ArtSp::TipsLabel::project(u,viewer,anchor)) continue;
        const bool inf=u->WhatAmI()==AbstractType::Infantry;
        const int w=2*(inf?Unsorted::HealthBarSectionsInfantry:Unsorted::HealthBarSectionsOther);
        const int x=anchor.X-w/2;
        int y=anchor.Y-4;
        auto shield=[&](int value,int maximum,int tint) {
            const int pixels=hex::runtime::shieldWidth(value,maximum,w);
            if(!pixels || x-1<bounds.X || y-1<bounds.Y ||
               x+w+1>bounds.X+bounds.Width || y+4>bounds.Y+bounds.Height) return;
            RectangleStruct back{x-1,y-1,w+2,5},fill{x,y,pixels,3};
            surface->FillRect(&back,Drawing::RGB_To_Int(5,20,39));
            surface->FillRect(&fill,tint);
            TacticalClass::Instance->RegisterDirtyArea(back,false);
            y-=5;
        };
        if(points>0) shield(points,m.shieldMax+(foehn?UnitHealth::read(u).maximum:0)+
            (epsilon?UnitHealth::read(u).maximum:0)+(capShield?UnitHealth::read(u).maximum:0),Drawing::RGB_To_Int(38,228,255));
        if(psionic>0) shield(psionic,5,Drawing::RGB_To_Int(120,235,215));
        if(timed>0) shield(timed,u->IronCurtainTimer.TimeLeft,Drawing::RGB_To_Int(179,141,255));
        if(m.mindPayMarkUntil>now) arrow("YURICNTL",{anchor.X,y-(tagged?18:0)},true);
        auto [at,visible]=TacticalClass::Instance->CoordsToClient(u->GetCenterCoords());
        if(!visible) continue;
        if(tagged) {
            const int tint=Drawing::RGB_To_Int(255,94,45);
            RectangleStruct area{anchor.X-6,anchor.Y-20,13,11};
            if(area.X>=bounds.X && area.Y>=bounds.Y && area.X+13<=bounds.X+bounds.Width && area.Y+11<=bounds.Y+bounds.Height) {
                TacticalClass::Instance->RegisterDirtyArea(area,false);
                for(int i=0;i<5;++i) for(int side:{-1,1}) {
                    RectangleStruct tick{anchor.X+side*(5-i)-1,area.Y+i,3,2};
                    surface->FillRect(&tick,tint);
                }
            }
        }
        // Draw the frames only. Creating the native anim would run a second
        // healing warhead and bypass our four-target limit.
        if(station) drawCraneRing(surface,bounds,at);
        if(station || repairing) arrow("CMAINT",at);
        if(nuclear) arrow("NUKEPATH",at);
        if(m.foehn.silenced>now) arrow("NOWEAP",at);
        const auto up=a.positive(),down=a.negative();
        if(up) arrow(up,{at.X-(down?9:0),at.Y});
        if(down) arrow(down,{at.X+(up?9:0),at.Y});
    }
}
void drawPanel() {
    if(!panelReady() || !WWMouseClass::Instance) return;
    // Some game hotkeys bypass the window message handler. Sample only
    // the unassigned grave key while the tactical viewport owns input.
    const bool down=GetForegroundWindow()==Game::hWnd && !Unsorted::UserInputLocked &&
        ScenarioClass::Instance && !ScenarioClass::Instance->UserInputLocked &&
        (GetAsyncKeyState(VK_OEM_3)&0x8000)!=0;
    const bool held=gPanel.collection.held;
    gPanel.peek(down);
    if(held!=gPanel.collection.held) tracePanel(down?"board-down":"board-up");
    const auto l=panelLayout();
    auto* surface=DSurface::Composite;
    const auto color=[](int r,int g,int b){return Drawing::RGB_To_Int(r,g,b);};
    const auto ink=color(234,242,248), muted=color(149,168,183), gold=color(255,206,121);
    auto text=[&](int x,int y,int width,int size,int tint,const std::string& str){
        ResearchText::draw(ConfigText::displayText(str).c_str(),x,y,tint,size,width,surface);
    };
    const auto fitWide=[](const std::wstring& s,int size,int maxW) {
        if(ResearchText::maskFor(s.c_str(),size).w<=maxW) return s;
        std::wstring t=s;
        while(!t.empty() && ResearchText::maskFor((t+L"…").c_str(),size).w>maxW) t.pop_back();
        return t+L"…";
    };
    auto textFit=[&](int x,int y,int width,int size,int tint,const std::string& str) {
        const auto w=fitWide(ConfigText::displayText(str),size,width);
        ResearchText::draw(w.c_str(),x,y,tint,size,width,surface);
    };
    const auto thousands=[](long long v) {
        const bool neg=v<0; unsigned long long u=neg?-static_cast<unsigned long long>(v):static_cast<unsigned long long>(v);
        std::string s=std::to_string(u);
        for(int i=int(s.size())-3;i>0;i-=3) s.insert(size_t(i),",");
        return (neg?"-":"")+s;
    };
    auto box=[&](const hex::ui::Rect& r,int fill,int edge){
        RectangleStruct native{r.x,r.y,r.w,r.h};
        surface->FillRect(&native,fill);
        surface->DrawRect(&native,edge);
    };
    if(gMatchPause.paused) {
        const auto& v=DSurface::ViewBounds;
        const int x=v.X+(v.Width-300)/2, y=v.Y+44;
        box({x,y,300,52},color(12,29,43),gold);
        const auto* name=gHouses[gMatchPause.actor]->UIName;
        const auto title=fitWide(std::wstring(name,wcsnlen_s(name,20))+L" 暂停了游戏",16,276);
        ResearchText::draw(title.c_str(),x+12,y+6,gold,16,276,surface);
        textFit(x+12,y+29,276,13,ink,"F5  继续游戏     暂停期间可以聊天");
        return;
    }
    auto bar=[&](int x,int y,int w,int h,int rgb) {
        RectangleStruct r{x,y,w,h};surface->FillRect(&r,rgb);
    };
    auto center=[&](const hex::ui::Rect& r,const std::string& label,int size,int tint) {
        const auto wide=ConfigText::displayText(label);
        const int width=std::min(r.w-10,ResearchText::maskFor(wide.c_str(),size).w);
        ResearchText::draw(wide.c_str(),r.x+(r.w-width)/2,r.y+(r.h-size)/2-1,tint,size,r.w-8,surface);
    };
    const int cyan=color(98,225,243);
    const auto pointer=WWMouseClass::Instance->XY1;
    const preference_ui::PanelArt panelArt{surface,pointer};
    auto button=[&](const hex::ui::Rect& r,const std::string& label,bool enabled=true,int accent=0){
        panelArt.button(r,ConfigText::displayText(label),enabled,accent);
    };
    // Render native sprites locally. Never spawn simulation objects for a local cue.
    const auto& session=gDriver->current();
    const auto now=session.frame();
    auto sprite=[&](CellStruct at,SHPStruct* image,ConvertClass* palette,int frame,const CoordStruct* hit=nullptr) {
        if(!image || image->Frames<=0 || !palette) return;
        auto* cell=MapClass::Instance.TryGetCellAt(at);
        if(!cell || cell->IsShrouded() || cell->IsFogged()) return;
        auto pos=hit?*hit:cell->GetCoordsWithBridge();
        Point2D xy{};
        if(!TacticalClass::Instance->CoordsToClient(&pos,&xy)) return;
        auto bounds=DSurface::ViewBounds;
        TacticalClass::Instance->RegisterDirtyArea({xy.X-image->Width/2,xy.Y-image->Height/2,image->Width,image->Height},false);
        surface->DrawSHP(palette,image,frame%image->Frames,&xy,&bounds,
            BlitterFlags::Centered,0,0,ZGradient::Ground,1000,0,nullptr,0,0,0);
    };
    // Battlefield cues (unit feedback, cryo/burn fields, cardFlash explosions) must
    // stay visible while the draft panel is open; only collapsed HUD widgets below
    // are gated by !gPanel.visible.
    if(TacticalClass::Instance) {
        drawUnitFeedback(now);
        const int tier=domeTier(alliedSeats[gLocal]);
        if(tier) for(auto* b:gHouses[gLocal]->Buildings) {
            if(!operational(b) || !b->IsSelected || b->Deactivated || std::string_view(b->Type->ID)!="GASTAS") continue;
            auto p=CellClass::Coord2Cell(b->GetCenterCoords());
            const int r=9+2*tier;
            for(int y=-r;y<=r;++y) for(int x=-r;x<=r;++x) {
                if(!hex::runtime::domeRange(x,y,tier) ||
                   (hex::runtime::domeRange(std::abs(x)+1,y,tier) && hex::runtime::domeRange(x,std::abs(y)+1,tier))) continue;
                auto* cell=MapClass::Instance.TryGetCellAt(CellStruct{short(p.X+x),short(p.Y+y)});
                if(!cell || cell->IsShrouded()) continue;
                auto pos=cell->GetCoordsWithBridge();
                Point2D xy{};
                if(!TacticalClass::Instance->CoordsToClient(&pos,&xy)) continue;
                TacticalClass::Instance->RegisterDirtyArea({xy.X-3,xy.Y-2,7,5},false);
                bar(xy.X-3,xy.Y-1,7,3,cyan);
            }
        }
        // 要塞化 widens Iron Guard from 5 to 7 cells. Ares draws the native
        // iron-curtain particle ring from the type's unmodified weapon range,
        // so suppress that ring locally and redraw it at the real card range.
        auto* guardType=BuildingTypeClass::Find("NAIRDM");
        const bool fortress=alliedSeats[gLocal].has("HX_S_DEF_02");
        if(guardType) guardType->HasRadialIndicator=!fortress;
        if(fortress && guardType) for(auto* b:gHouses[gLocal]->Buildings) {
            if(!operational(b) || !b->IsSelected || b->Deactivated || !b->Type ||
               std::string_view(b->Type->ID)!="NAIRDM") continue;
            auto* wh=WarheadTypeClass::Find("IronGuardWH");
            if(!wh || wh->CellSpread<=0) continue;
            // Match the scaled CellSpread used by alliedSpread (+2 cells).
            const int pct=100+int(100.0*2/wh->CellSpread+0.5);
            const float radius=float(double(wh->CellSpread)*pct/100.0);
            const auto pos=b->GetCenterCoords();
            Point2D xy{};
            if(!TacticalClass::Instance->CoordsToClient(&pos,&xy)) continue;
            const int pad=int(radius)*24+40;
            TacticalClass::Instance->RegisterDirtyArea({xy.X-pad,xy.Y-pad,2*pad,2*pad},false);
            auto* previous=DSurface::Temp;
            DSurface::Temp=DSurface::Composite;
            Game::DrawRadialIndicator(false,true,pos,b->Owner->Color,radius,false,true);
            DSurface::Temp=previous;
        }
        // HX_E_STL_01 widens native stealth emitters by +2. Suppress the native
        // weapon-range ring locally and draw the exact field radius for selections.
        const bool quietRings=gState==State::Active && gLocal<gHouses.size() && alliedSeats[gLocal].has("HX_E_STL_01");
        auto* riftType=BuildingTypeClass::Find("YARIFT");
        auto* quadType=BuildingTypeClass::Find("YAQUAD");
        if(riftType) riftType->HasRadialIndicator=!quietRings;
        if(quadType) quadType->HasRadialIndicator=!quietRings;
        if(quietRings) for(auto* b:gHouses[gLocal]->Buildings) {
            if(!operational(b) || !b->IsSelected || b->Deactivated || !b->Type) continue;
            const std::string_view id=b->Type->ID;
            const bool haze=id=="YAQUAD";
            if(id!="YARIFT" && !haze) continue;
            auto* wh=WarheadTypeClass::Find(haze?"StealthHazequadWH":"StealthGeneratorWH");
            if(!wh || wh->CellSpread<=0) continue;
            const float radius=wh->CellSpread+float(ep("HX_E_STL_01").v1);
            const auto pos=b->GetCenterCoords();
            Point2D xy{};
            if(!TacticalClass::Instance->CoordsToClient(&pos,&xy)) continue;
            const int pad=int(radius)*24+40;
            TacticalClass::Instance->RegisterDirtyArea({xy.X-pad,xy.Y-pad,2*pad,2*pad},false);
            auto* previous=DSurface::Temp;
            DSurface::Temp=DSurface::Composite;
            Game::DrawRadialIndicator(false,true,pos,b->Owner->Color,radius,false,true);
            DSurface::Temp=previous;
        }
        // Resolve each native image at most once per draw, never keep it across scenarios.
        std::map<std::string_view,SHPStruct*> sprites;
        auto imageFor=[&](const char* name) -> SHPStruct* {
            auto [it,added]=sprites.try_emplace(name,nullptr);
            if(!added) return it->second;
            auto* anim=AnimTypeClass::Find(name);
            auto* shp=anim?anim->GetImage():nullptr;
            if(!shp && anim) shp=anim->LoadImage();
            return it->second=shp?shp->GetData():nullptr;
        };
        auto animate=[&](CellStruct pos,const char* name,int tick) {
            sprite(pos,imageFor(name),FileSystem::ANIM_PAL,tick);
        };
        // Maverick2 -> BEAGAP -> CRYEXPB -> IceCloud1 -> IceCloudD1.
        // Read the original FCLOUD1 / FCLOUD1D images and timing, without
        // spawning a second damaging IceCloudWH on top of the card effects.
        if(!gCryoFields.empty()) {
            auto* blast=AnimTypeClass::Find("CRYEXPB");
            auto* gas=blast?ParticleTypeClass::Array.GetItemOrDefault(blast->SpawnsParticle):nullptr;
            auto* fade=gas?ParticleTypeClass::Array.GetItemOrDefault(gas->NextParticle):nullptr;
            if(gas && fade) for(const auto& field:gCryoFields) {
                int tick=field.visualTick(now,gas->MaxEC,fade->MaxEC);
                if(tick<0) continue;
                auto* stage=gas;
                if(tick>=gas->MaxEC) {tick-=gas->MaxEC;stage=fade;}
                const int frame=stage->StartFrame+tick/std::max(1,int(stage->StateAIAdvance));
                animate({short(field.x),short(field.y)},stage->ImageFile,frame);
            }
        }
        // The screen X projection is independent of terrain elevation. Leave ample
        // vertical padding for slopes and bridges. Never coalesce damage zones.
        static std::map<int,std::vector<std::pair<int,int>>> disks;
        std::set<std::tuple<short,short,std::string_view>> painted;
        auto fireDisk=[&](CellStruct center,int r,const char* name,int age) {
            auto* cell=MapClass::Instance.TryGetCellAt(center);
            if(!cell) return;
            const auto xy=TacticalClass::Instance->CoordsToClient(cell->GetCoordsWithBridge()).first;
            const auto& view=DSurface::ViewBounds;
            const int pad=60*r+180;
            if(xy.X < -pad || xy.X>view.Width+pad || xy.Y < -pad-512 || xy.Y>view.Height+pad+512) return;
            auto* image=imageFor(name);
            if(!image) return;
            auto [it,added]=disks.try_emplace(r);
            if(added) it->second=hex::runtime::diskOffsets(r);
            for(const auto [dx,dy]:it->second) {
                const CellStruct at{short(center.X+dx),short(center.Y+dy)};
                if(painted.emplace(at.X,at.Y,name).second)
                    sprite(at,image,FileSystem::ANIM_PAL,age+(dx+r)*3+(dy+r)*5);
            }
        };
        for(const auto& burn:burns) if(hex::runtime::fireVisible(now,burn.start,burn.start+150))
            fireDisk(burn.center,4,"MERCCHAR",int(now-burn.start));
        for(const auto& z:sovietZones) {
            if(z.kind!=SovietZone::Fire || !hex::runtime::fireVisible(now,z.start,z.end)) continue;
            const int r=std::max(1,z.radius);
            const bool phos=alliedSeats[z.seat].has("HX_LC_PHOS_01");
            const char* flame=phos?(((int(now)/15)&1)?"BURNEXPW2":"BURNEXPW"):"NAPALMF";
            fireDisk(z.cell,r,flame,int(now-z.start));
        }
        for(const auto& fx:gameCards.combat.flashes) {
            if(now<fx.start || now>=fx.end) continue;
            const CoordStruct pos{fx.x,fx.y,fx.z};
            if(auto* image=imageFor(fx.animation)) sprite(CellClass::Coord2Cell(pos),image,FileSystem::ANIM_PAL,
                int((now-fx.start)*image->Frames/(fx.end-fx.start)),&pos);
        }
        for(const auto& fx:gameCards.pulses) {
            if(now<fx.start || now>=fx.end) continue;
            const char* name=nullptr;
            switch(fx.effect) {
            case hex::Effect::Loot:
            case hex::Effect::Immortal: name="MONEY"; break;
            case hex::Effect::Debt: name="FIREPOWR"; break;
            case hex::Effect::Mantis: name="HEALALL"; break;
            case hex::Effect::DeathMarch: name="ORANGESMOKE"; break;
            case hex::Effect::AirSupremacy: name="VETERAN"; break;
            default: continue;
            }
            if(fx.amount>0) {
                auto* cell=MapClass::Instance.TryGetCellAt(fx.cell);
                if(!cell || cell->IsShrouded() || cell->IsFogged()) continue;
                auto pos=cell->GetCoordsWithBridge();
                Point2D xy{};
                if(!TacticalClass::Instance->CoordsToClient(&pos,&xy)) continue;
                const int x=xy.X-23, y=xy.Y-30-int(now-fx.start);
                TacticalClass::Instance->RegisterDirtyArea({x,y,108,23},false);
                const auto label="+$"+std::to_string(fx.amount);
                text(x+1,y+1,104,17,color(5,32,12),label);
                text(x,y,104,17,color(132,255,142),label);
            }
            auto* image=imageFor(name);
            if(image) sprite(fx.cell,image,FileSystem::ANIM_PAL,int((now-fx.start)*image->Frames/(fx.end-fx.start)));
        }
    }
    const int phase=int((GetTickCount64()/16)%180);
    const int pulse=std::abs(90-phase);
    const bool arrival=gNotice.bright(GetTickCount64());
    const auto tierColor=[&](int tier){return tier==2?gold:tier==1?cyan:color(197,213,232);};
    const auto tierName=[](int tier){return tier==2?"炫彩":tier==1?"稀有":"普通";};
    const auto summary=[](const hex::ui::Face& c) {
        return gDefenseTest && c.id=="HX_U_PRO_02"?std::string("测试 · 防御工时 −90%，最低 1 帧。"):c.summary;
    };
    if(gPanel.visible && gPanel.choosingPreference) {
        const int side=session.view(gLocal).side;
        preference_ui::paint(surface,l,gPanel,gView,pointer,side>=0 && side<=3 ? side+1 : 0);
        return;
    }
    auto preferenceButton=[&](const hex::ui::Rect& r) {
        const unsigned active=std::min(gView.preference,3u);
        const bool enabled=!gPaused && !gPanel.pending && Unsorted::CurrentSWType<0;
        const auto label=active?"倾向 · "+gView.preferenceLabels[active-1]:"选择倾向";
        const auto wide=ConfigText::displayText(label);
        if(active && ResearchText::maskFor(wide.c_str(),14).w>r.w-16) {
            const char* brief[]={"","倾向 · 通用","倾向 · 阵营通用","倾向 · 专属"};
            button(r,brief[active],enabled,cyan);
        } else panelArt.button(r,wide,enabled,active?cyan:gold);
    };
    if(!gPanel.visible) {
        int y=l.tab.y+l.tab.h+6;
        const int right=l.tab.x+l.tab.w;
        if(alliedSeats[gLocal].has("HX_A_CHR_23")) {
            const auto left=freezeRemaining(gLocal);
            button(freezeButton(l),"时空冻结  "+(left?hex::ui::countdown(left):std::string("就绪")),
                !left && !gPanel.pending,cyan);
            y+=27;
        }
        const auto beat=hex::ui::nextBeat(now,session.matchConfig().campaign);
        if(!beat.empty()) {
            hex::ui::Rect timer{l.tab.x,y,l.tab.w,23};
            box(timer,color(10,26,39),color(48,91,113));
            center(timer,"定时  "+beat,14,cyan);
            y+=25;
        }
        const auto& state=session.view(gLocal);
        const int node=hex::ui::nextTech(state);
        if(session.techEnabled() && node>=0) {
            auto* country=gHouses[gLocal]->Type;
            const auto id=hex::runtime::nodeTypesFor(country?country->ID:nullptr)[node];
            auto* type=id.empty()?nullptr:BuildingTypeClass::Find(id.c_str());
            if(type && type->UIName) {
                const auto start=state.since[node];
                const auto time=hex::ui::countdown(hex::TechHoldFrames-(start<0?0:now-start));
                const auto label=std::wstring(start<0?L"需 ":L"科技 ")+type->UIName+L"  "+std::wstring(time.begin(),time.end());
                const int w=std::clamp(int(ResearchText::maskFor(label.c_str(),14).w)+16,l.tab.w,300);
                box({right-w,y,w,23},color(10,26,39),color(48,91,113));
                ResearchText::draw(label.c_str(),right-w+8,y+3,start<0?ink:gold,14,w-12,surface);
                y+=25;
            }
        }
        if(gameCards.quota[gLocal]!=0) {
            const std::array<std::pair<std::string,bool>,2> unlocked{{
                {gameCards.reverseId[gLocal],gameCards.reverseReady[gLocal]},
                {gameCards.reverseId2[gLocal],gameCards.reverseReady2[gLocal]}
            }};
            for(const auto& item:unlocked) {
                if(item.first.empty()) continue;
                auto model=gameCards.models.find(item.first);
                if(model==gameCards.models.end()) continue;
                const std::string hint=item.second?
                    (gameCards.quota[gLocal]<0?"无限生产":"剩余 "+std::to_string(gameCards.quota[gLocal])):"等待生产设施";
                const auto label=std::string("逆向工程  ")+model->second->name+"  "+hint;
                const int w=std::min(360,int(ResearchText::maskFor(ConfigText::displayText(label).c_str(),14).w)+18);
                box({right-w,y,w,23},color(10,26,39),color(48,91,113));
                text(right-w+8,y+3,w-12,14,cyan,label);
                y+=25;
            }
        }
        if(gameCards.noteUntil>now)
            text(std::max(0,right-330),y+25,330,15,gold,gameCards.batchNote);
        if(gView.queued) {
            const int glow=color(165+pulse,115+pulse,35+pulse);
            box({l.tab.x-3,l.tab.y-3,l.tab.w+6,l.tab.h+6},color(32,34,39),glow);
            bar(l.tab.x+(l.tab.w-32)*phase/180,l.tab.y-3,32,3,ink);
            if(arrival) {
                const int edge=gView.draftPreferences?l.preferenceTab.x:l.tab.x;
                const hex::ui::Rect toast{edge-147,l.tab.y,139,l.tab.h};
                box(toast,color(56,39,19),glow);
                center(toast,"新强化已就绪  ›",16,gold);
            }
        }
        if(testAvailable()) button(testButton(l),"测试 +30",!gPanel.pending,gold);
        const auto& seat=alliedSeats[gLocal];
        for(size_t i=0;i<seat.banks.size();++i) {
            const auto& bank=seat.banks[i];
            if(bank.period<=0) continue;
            const int n=bank.ready?std::min(bank.capacity,1+bank.reserve.ticks/bank.period):0;
            const int pct=n==bank.capacity?100:int(100LL*(bank.reserve.ticks%bank.period)/bank.period);
            box({right-172,y,172,25},color(10,26,39),color(48,91,113));
            text(right-165,y+2,164,14,n==bank.capacity?gold:cyan,std::string(storedPowers[i].label)+" "+
                std::to_string(n)+"/"+std::to_string(bank.capacity)+
                (n>0 && n<bank.capacity?"   储备 "+std::to_string(pct)+"%":""));
            if(pct) bar(right-170,y+21,168*pct/100,2,gold);
            y+=27;
        }
        const int facility=session.query(gLocal,hex::Category::Production).buildTimeBP;
        if(facility<10000) {
            box({right-156,y,156,23},color(10,26,39),color(48,91,113));
            text(right-150,y+3,150,14,cyan,"生产设施工时 −"+std::to_string((10000-facility)/100)+"%");
        }
        button(l.tab,"海克斯   × "+std::to_string(gView.queued),true,gView.queued?gold:cyan);
        if(gView.draftPreferences) preferenceButton(l.preferenceTab);
        return;
    }
    const auto& p=l.panel;
    const auto& book=gPanel.collection;
    const auto& mine=gPicked[gLocal];
    const bool compact=p.w<575;
    panelArt.frame(p,phase);
    button(l.close,"×");
    button(l.collection,book.visible?"返回选卡":"已选卡 "+std::to_string(mine.size()),true,cyan);
    if(book.visible) {
        const size_t columns=l.columns, pages=std::max<size_t>(1,(longestRow()+columns-1)/columns);
        const size_t page=std::min<size_t>(book.page,pages-1);
        const int titleW=std::max(40,l.sortToggle.x-(p.x+16)-8);
        textFit(p.x+16,p.y+12,titleW,17,gold,compact?"已选强化":"已选强化     /     按住 ~ 键速览");
        button(l.sortToggle,book.sortByRarity?"品质优先":"最近优先",true,book.sortByRarity?gold:cyan);
        button(l.prevPage,"‹",page>0);
        button(l.nextPage,"›",page+1<pages);
        center({p.x+p.w-233,p.y+9,36,26},std::to_string(page+1)+"/"+std::to_string(pages),12,ink);
        const int themeInk[5]={color(255,210,118),color(126,210,255),color(255,130,96),color(228,140,255),color(128,248,210)};
        std::vector<std::vector<hex::ui::Picked>> orderedRows;
        orderedRows.reserve(gHouses.size());
        const hex::ui::Picked* focus=nullptr;
        unsigned focused=0;
        for(unsigned i=0;i<gHouses.size();++i) {
            const auto* house=gHouses[i];
            const auto& items=gPicked[i];
            orderedRows.push_back(hex::ui::orderedPicked(items,book.sortByRarity));
            const auto& rowItems=orderedRows.back();
            const auto swatch=house->Color;
            const int stripe=color(swatch.R,swatch.G,swatch.B);
            const int y=l.slot(i,0).y, h=l.rowHeight-4;
            bar(p.x+12,y,p.w-24,h,i==gLocal?color(22,57,75):color(12,29,43));
            bar(p.x+12,y,5,h,stripe);
            const int mid=y+(h-14)/2-1;
            text(p.x+22,mid,42,14,i==gLocal?cyan:ink,"P"+std::to_string(i+1));
            const auto label=std::wstring(house->UIName,wcsnlen_s(house->UIName,20));
            ResearchText::draw(label.c_str(),p.x+46,mid,ink,14,l.labelWidth-84,surface);
            text(p.x+l.labelWidth-36,mid,34,13,muted,i==gLocal?"自己":house->IsHumanPlayer?"玩家":"AI");
            if(gHiddenPicks[i]) {
                text(p.x+l.labelWidth+6,mid,160,13,muted,"已隐藏");
                continue;
            }
            if(rowItems.empty()) text(p.x+l.labelWidth+6,mid,160,13,muted,"尚未选择");
            for(size_t j=0;j<columns && page*columns+j<rowItems.size();++j) {
                const auto& item=rowItems[page*columns+j];
                const auto& card=item.face;
                const auto r=l.slot(i,int(j));
                const auto accent=tierColor(int(card.rarity));
                const int tCol=themeInk[std::clamp(int(card.theme),0,4)];
                const bool hover=r.contains(pointer.X,pointer.Y);
                if(hover) {focus=&rowItems[page*columns+j];focused=i;}
                box(r,hover?color(46,80,99):color(18,37,52),hover?ink:color(49,72,88));
                bar(r.x+1,r.y+1,4,r.h-2,tCol);
                bar(r.x+2,r.y+r.h-4,r.w-4,3,accent);
                // Top-left rarity mark: square / diamond / cross-star.
                const int gx=r.x+11,gy=r.y+8,gr=tierColor(int(card.rarity));
                if(int(card.rarity)==0) bar(gx-3,gy-3,6,6,gr);
                else {
                    Point2D p0{gx,gy-4},p1{gx+4,gy},p2{gx,gy+4},p3{gx-4,gy};
                    surface->DrawLine(&p0,&p1,gr);surface->DrawLine(&p1,&p2,gr);surface->DrawLine(&p2,&p3,gr);surface->DrawLine(&p3,&p0,gr);
                    if(int(card.rarity)==2){Point2D u{gx,gy-6},d{gx,gy+6},lft{gx-6,gy},rt{gx+6,gy};surface->DrawLine(&u,&d,gr);surface->DrawLine(&lft,&rt,gr);}
                }
                const int side=std::min(r.w-10,h-9);
                paintIcon(r.x+(r.w-side)/2+2,r.y+(h-side)/2,side,card.icon.c_str(),hover?ink:accent);
            }
        }
        const auto& d=l.detail;
        box(d,color(13,20,30),color(42,66,88));
        bar(d.x+12,d.y+1,d.w-24,2,color(58,98,128));
        if(focus) {
            const auto& c=focus->face;
            const auto sec=focus->when/hex::TicksPerSecond;
            textFit(d.x+12,d.y+8,d.w-24,16,tierColor(int(c.rarity)),
                "P"+std::to_string(focused+1)+"   "+tierName(int(c.rarity))+"   "+c.title+"     "+
                std::to_string(sec/60)+":"+(sec%60<10?"0":"")+std::to_string(sec%60));
            const auto desc=ConfigText::displayText(summary(c));
            std::vector<std::wstring> dl;
            std::wstring cur;
            for(size_t ci=0;ci<desc.size();++ci) {
                if(!cur.empty() && ResearchText::maskFor((cur+desc[ci]).c_str(),14).w>d.w-26) {dl.push_back(cur);cur.clear();}
                cur.push_back(desc[ci]);
            }
            if(!cur.empty() || dl.empty()) dl.push_back(cur);
            for(int line=0;line<2 && line<int(dl.size());++line) {
                auto txt=fitWide(dl[line],14,d.w-24);
                ResearchText::draw(txt.c_str(),d.x+12,d.y+33+17*line,ink,14,d.w-24,surface);
            }
        } else center(d,"悬停查看强化详情     ·     左侧为最近选择     ·     滚轮翻页",14,muted);
        return;
    }
    if(gPanel.targeting && gPanel.selected>=0) {
        const auto& list=gView.targets[gPanel.selected];
        const auto page=gPanel.page;
        const auto& rows=gPanel.options(list);
        const auto pages=(rows.size()+3)/4;
        const bool pickingPlayer=list.strip() && !gPanel.stripHouse;
        const std::string stripTitle=pickingPlayer?"   选择玩家":
            gPanel.stripHouse?"   选择 P"+std::to_string(*gPanel.stripHouse+1)+" 的卡片":"";
        text(p.x+16,p.y+12,p.w-170,16,gold,gView.cards[gPanel.selected].title+
             (list.trial?"   选择型号":list.mirror?"   选择复制目标":list.copy?"   选择摹本目标":list.reforge?"   选择重铸目标":list.tutor?"   选择精炼目标":list.exchange?"   选择弃牌":list.mode==hex::TargetMode::PlayerGift?"   选择玩家":list.strip()?stripTitle:"   选择目标")+"   "+std::to_string(gPanel.choices.size())+"/"+std::to_string(list.limit));
        for(int i=0;i<4 && page*4+i<rows.size();++i) {
            const auto r=l.option(i);
            const auto& f=rows[page*4+i];
            const bool picked=std::find(gPanel.choices.begin(),gPanel.choices.end(),f.id)!=gPanel.choices.end();
            const bool hover=r.contains(pointer.X,pointer.Y);
            box(r,picked?color(14,65,71):hover?color(34,64,82):color(15,35,52),picked?gold:hover?cyan:muted);
            const auto side=std::min(r.h-6,38);
            paintIcon(r.x+6,r.y+(r.h-side)/2,side,f.icon.c_str(),picked?gold:cyan);
            text(r.x+52,r.y+4,r.w-62,14,picked?gold:ink,(picked?"◆  ":"◇  ")+f.title);
            hex::House seat=0;
            if((pickingPlayer || list.mode==hex::TargetMode::PlayerGift) &&
               hex::parseCrossPlayerKey(f.id,seat) && seat<gHouses.size() && gHouses[seat]) {
                const auto* name=gHouses[seat]->UIName;
                const std::wstring label(name,wcsnlen_s(name,20));
                ResearchText::draw(label.c_str(),r.x+118,r.y+4,picked?gold:ink,14,r.w-130,surface);
            }
            text(r.x+52,r.y+22,r.w-60,12,muted,f.summary);
        }
        button(l.action,gPanel.stripHouse?"返回玩家":"返回候选");
        button(l.confirm,list.trial?"确认试产":list.mirror?"确认复制":list.copy?"确认摹制":list.reforge?"确认重铸":list.tutor?"确认精炼":list.exchange?"确认置换":list.mode==hex::TargetMode::PlayerGift?"确认给予":pickingPlayer?"下一步":list.strip()?"确认移除":"确认",!gPanel.choices.empty(),gold);
        if(pages>1) {
            button(l.buy[0],"上一页",page>0);
            center(l.buy[1],std::to_string(page+1)+" / "+std::to_string(pages),14,ink);
            button(l.buy[2],"下一页",page+1<pages);
        }
        text(p.x+16,p.y+p.h-27,p.w-32,13,muted,list.trial?"本局可持续生产所选型号，仍受限造约束。":list.mirror?"复制一张符合条件的敌方持续卡。":list.copy?
            "复制任意玩家一张你未持有的卡（忽略前置，保留互斥与阵营），本卡不入手。":list.mode==hex::TargetMode::PlayerGift?
            "给予一名其他玩家一次抽卡机会：首格固定稀有，其余格普通 20%、稀有 70%、炫彩 10%。":pickingPlayer?
            "选择一名玩家，点击下一步查看可移除的卡片。":list.mode==hex::TargetMode::StripCommon?
            "移除该玩家的一张普通卡（仅移出当前持有），本卡置入己方持卡。":list.mode==hex::TargetMode::StripRare?
            "移除该玩家的一张普通或稀有卡（仅移出当前持有），本卡置入己方持卡。":list.reforge?
            "选一张已有普通卡，随机替换为另一张未持有的普通卡。":list.tutor?
            "选一张未持有的普通卡，直接加入手牌（忽略前置，保留互斥与阵营）。":list.exchange?
            "确认后失去所选卡牌，随机获得符合条件的新卡。":"再次点击可取消勾选。");
        return;
    }
    if(gPanel.previewing) {
        textFit(p.x+16,p.y+12,p.w-175,16,gold,"渗透炫彩   待实现 · 不可选");
        button(l.action,"返回候选",true,cyan);
        textFit(p.x+16,l.buy[0].y,p.w-32,14,muted,"仅展示已获建造权限的型号。悬停查看完整效果，不占选卡名额。");
    } else {
        if(!gView.previews.empty()) button(l.preview,"渗透预览 "+std::to_string(gView.previews.size()),true,gold);
        // Three compact info capsules (queue / money / rerolls) instead of one crowded line.
        const std::string capTexts[3]={"海克斯 ×"+std::to_string(gView.queued),"$"+thousands(gView.balance),"重抽 "+std::to_string(gView.rerolls)};
        int capW[3];
        int total=0;
        for(int i=0;i<3;++i){capW[i]=ResearchText::maskFor(ConfigText::displayText(capTexts[i]).c_str(),14).w+20;total+=capW[i];}
        total+=12;
        const int avail=(gView.previews.empty()?l.collection.x:l.preview.x)-(p.x+14)-12;
        if(avail>=240 && total<=avail) {
            int cx=p.x+14;
            const int fills[3]={color(20,36,50),color(13,25,38),color(13,25,38)};
            const int edges[3]={color(96,152,192),color(58,114,148),color(58,114,148)};
            const int inks[3]={gold,ink,cyan};
            for(int i=0;i<3;++i) {
                box({cx,p.y+10,capW[i],26},fills[i],edges[i]);
                bar(cx+2,p.y+14,3,18,i==0?gold:cyan);
                center({cx,p.y+10,capW[i],26},capTexts[i],14,inks[i]);
                cx+=capW[i]+6;
            }
        } else textFit(p.x+14,p.y+13,std::max(60,avail),compact?13:15,ink,"海克斯 ×"+std::to_string(gView.queued)+"   $"+thousands(gView.balance)+"   重抽 "+std::to_string(gView.rerolls));
    }
    if(gView.cards.empty()) {
        center({p.x+12,p.y+52,p.w-24,38},gView.queued?"选择一项战场强化":"等待下一次强化",20,ink);
        center({p.x+12,p.y+90,p.w-24,30},mine.empty()?"获得卡片后可在右上角查看":("最近选择   "+mine.front().face.title),14,cyan);
    }
    const auto& displayed=gPanel.displayed(gView);
    int hoverCard=-1;
    for(int i=0;i<int(displayed.size());++i) {
        const auto& r=l.cards[i];
        const auto& c=displayed[i];
        const bool hover=r.contains(pointer.X,pointer.Y);
        if(hover) hoverCard=i;
        paintFace(r.x,r.y,r.w,r.h,c.icon.c_str(),c.title.c_str(),summary(c).c_str(),
                  int(c.rarity),int(c.theme),!gPanel.previewing && i==gPanel.selected,hover);
    }
    if(!gPanel.previewing) {
        for(int i=0;i<int(gView.cards.size()) && i<4;++i) {
            const bool isLocked=i<int(gView.locked.size()) && gView.locked[i];
            const auto& lr=l.locks[i];
            const bool lhov=lr.contains(pointer.X,pointer.Y);
            box(lr,isLocked?color(82,60,18):(lhov?color(32,64,86):color(16,30,44)),
                isLocked?gold:(lhov?cyan:color(98,138,166)));
            center(lr,isLocked?"已锁":"锁定",11,isLocked?gold:(lhov?ink:color(176,200,216)));
        }
        bool allCardsLocked=!gView.cards.empty();
        for(size_t i=0;i<gView.cards.size();++i) if(i>=gView.locked.size() || !gView.locked[i]) allCardsLocked=false;
        std::string rerollLabel=gView.version?"重抽候选":gView.queued?"发牌中":"暂无待选";
        bool canReroll=gView.version && gView.rerolls>0 && !allCardsLocked;
        if(gView.version && !gView.rerolls) {
            rerollLabel="重抽 $"+thousands(gView.rerollCost);
            canReroll=!allCardsLocked && gView.balance>=gView.rerollCost;
        }
        button(l.action,rerollLabel,canReroll,cyan);
        if(gPanel.selected>=0 || gView.alt) button(l.back,gPanel.selected>=0?"取消选择":"返回原页");
        if(gView.version) button(l.confirm,gPanel.selected>=0 && gView.targets[gPanel.selected].limit?
            "选择目标":"确认选择",gPanel.selected>=0,gold);
        for(int i=0;i<3;++i) {
            const auto& why=gView.disabled[i];
            const auto r=l.buy[i];
            const bool live=why.empty(),hover=live && r.contains(pointer.X,pointer.Y);
            const int accent=tierColor(i), tone=live?accent:muted;
            const int fill=hover?color(34,71,91):!live?color(17,27,37):
                i==2?color(57,39,23):i==1?color(12,46,62):color(25,37,51);
            box(r,fill,hover?ink:live?accent:color(44,63,78));
            bar(r.x+3,r.y+2,r.w-6,2,live?accent:color(44,63,78));
            // Miniature new-style card frames (universal frame at each purchase tier) with tier stack backing.
            const int ch=std::max(20,std::min(r.h-8,38)), cw=std::max(14,ch*2/3), cy=r.y+(r.h-ch)/2, cx0=r.x+9;
            for(int k=i;k>=1;--k) box({cx0+3*k,cy-2*k,cw,ch},fill,tone);
            paintMiniFrame(cx0,cy,cw,ch,0,i);
            const int offset=9+cw+std::max(0,i)*3+8;
            const auto cost="$"+std::to_string(hex::BuyPrices[i]);
            if(r.h>36) {
                center({r.x+offset,r.y+r.h/2-21,r.w-offset,20},std::string(tierName(i))+"  "+cost,14,tone);
                center({r.x+offset,r.y+r.h/2,r.w-offset,20},live?(gView.buyReadyHint.empty()?"购买一次":gView.buyReadyHint):why,13,live?ink:muted);
            } else center({r.x+offset,r.y,r.w-offset,r.h},std::string(tierName(i))+" "+(live?cost:why),12,tone);
        }
        if(arrival && gView.queued)
            bar(l.action.x+2,l.action.y+l.action.h-3,l.action.w-4,2,color(165+pulse,124+pulse,60));
        const int hintW=gView.draftPreferences?l.preference.x-p.x-26:p.w-32;
        textFit(p.x+16,p.y+p.h-24,hintW,13,muted,gPanel.pending?"等待结算":
            gPanel.selected>=0?"已选中  "+gView.cards[gPanel.selected].title+"    确认选择或重抽未锁卡":
            !gPanelStatus.empty()?gPanelStatus:gView.draftPreferences?
                "切换倾向不刷新手牌":
                "Ctrl + Alt + H  切换面板    点卡片右上角锁定后重抽只刷未锁卡    按住 ~ 速览");
        if(gView.draftPreferences) preferenceButton(l.preference);
    }
    if(hoverCard>=0) {
        const auto& r=l.cards[hoverCard];
        const auto& c=displayed[hoverCard];
        if(detailTitle!=c.title) {detailTitle=c.title;detailPage=0;}
        paintCardDetail(r.x,r.y,r.w,r.h,c.title.c_str(),summary(c).c_str(),int(c.rarity),int(c.theme),detailPage);
    } else {detailTitle.clear();detailPage=0;}
}

bool panelMouse(void* window,unsigned msg,unsigned key,long coordinates) {
    if(!window || window!=Game::hWnd) return false;
    auto& guard=preference_ui::guard;
    if(msg==WM_LBUTTONUP && gCaptured) {gCaptured=false;return true;}
    if(msg==WM_KEYUP && key==VK_ESCAPE && guard.escape) {guard.escape=false;return true;}
    if(msg==WM_KEYUP && key==VK_F5) gF5Down=false;
    if(msg==WM_KEYDOWN && key==VK_F5 && ownsPauseKey() &&
       !(GetKeyState(VK_CONTROL)&0x8000) && !(GetKeyState(VK_SHIFT)&0x8000)) {
        if(!(coordinates&(1L<<30))) requestPause();
        return true;
    }
    if(msg==WM_KILLFOCUS || msg==WM_CANCELMODE || msg==WM_CAPTURECHANGED) {
        gCaptured=false; guard.escape=false; gPanel.peek(false);
        if(!gPanel.choosingPreference) gPanel.clear();
        return false;
    }
    if(!panelReady() || !WWMouseClass::Instance || Unsorted::UserInputLocked ||
       !ScenarioClass::Instance || ScenarioClass::Instance->UserInputLocked) return false;
    if(gMatchPause.paused) {
        // Do not accumulate map/sidebar clicks for the first live tick.
        return !Unsorted::SpecialDialog && msg>=WM_LBUTTONDOWN && msg<=WM_MBUTTONDBLCLK;
    }
    if((msg==WM_KEYDOWN || msg==WM_SYSKEYDOWN) && key=='R' && !gPaused && !gPanel.visible &&
       (GetKeyState(VK_CONTROL)&0x8000) && (GetKeyState(VK_MENU)&0x8000) &&
       !MessageListClass::Instance.IsEdit && alliedSeats[gLocal].has("HX_F_V1P_04")) {
        if(!(coordinates&(1L<<30))) for(auto* b:HouseClass::CurrentPlayer->Buildings)
            if(operational(b) && b->IsSelected && std::string_view(b->Type->ID)=="FASPIN") {
                EventClass order(b->Owner->ArrayIndex,EventType::Deploy);
                order.Deploy.Whom=TargetClass(b);
                EventClass::OutList.Add(order);
            }
        return true;
    }
    // Non-deployable infantry may never reach the engine's deploy hook.
    // Keep native handling for mixed selections. Only enqueue synchronized orders.
    if(msg==WM_KEYDOWN && !gPaused && !gPanel.visible && !MessageListClass::Instance.IsEdit &&
       !(GetKeyState(VK_CONTROL)&0x8000) && !(GetKeyState(VK_SHIFT)&0x8000) &&
       (key=='D' || CommandClass::Hotkeys.IsPresent((unsigned short)key))) {
        auto* cmd=CommandClass::Hotkeys.IsPresent((unsigned short)key)?CommandClass::Hotkeys.FetchIndex((unsigned short)key):nullptr;
        if((cmd && std::string_view(cmd->GetName())=="DeployObject") ||
           (key=='D' && alliedSeats[gLocal].has("HX_F_V1R_16"))) {
            std::vector<TechnoClass*> selected;
            for(auto* t:TechnoClass::Array) if(t && t->IsSelected && t->Owner==HouseClass::CurrentPlayer) {
                if(t->WhatAmI()==AbstractType::Building &&
                   (!t->GetTechnoType() || std::string_view(t->GetTechnoType()->ID)!="FASPIN")) return false;
                if(!sovietDeploy(t,false)) return false;
                selected.push_back(t);
            }
            if(!(coordinates&(1L<<30))) for(auto* t:selected) {
                EventClass order(t->Owner->ArrayIndex,EventType::Deploy);
                order.Deploy.Whom=TargetClass(t);
                EventClass::OutList.Add(order);
            }
            if(!selected.empty()) return true;
        }
    }
    if(msg==WM_KEYDOWN && key==VK_ESCAPE && (guard.escape || gPanel.choosingPreference) &&
       !MessageListClass::Instance.IsEdit) {
        guard.escape=true;
        if(!(coordinates&(1L<<30))) gPanel.cancelPreference();
        return true;
    }
    if((msg==WM_KEYDOWN || msg==WM_SYSKEYDOWN) && key=='H' &&
       (GetKeyState(VK_CONTROL)&0x8000) && (GetKeyState(VK_MENU)&0x8000)) {
        if(gPanel.choosingPreference && (gPanel.pending || gPanel.preferenceSequence)) return true;
        if(!gPanel.visible && gView.draftPreferences && !gView.preference && Unsorted::CurrentSWType>=0)
            return true;
        if(!(coordinates & (1L<<30))) {
            guard.submitted=false;
            if(gPanel.visible) gPanel.close(); else gPanel.show(gView);
            tracePanel("shortcut");
        }
        return true;
    }
    if(msg<WM_MOUSEFIRST || msg>WM_MOUSELAST) return false;
    const auto l=panelLayout();
    const auto p=WWMouseClass::Instance->XY1;
    const bool press=msg==WM_LBUTTONDOWN || msg==WM_LBUTTONDBLCLK;
    if(press && guard.repeated(p)) {gCaptured=true;return true;}
    if(gPanel.choosingPreference) {
        // Modal even over the cut corners and outside the chooser. In
        // particular a wheel event must never move the card below it.
        if(msg==WM_LBUTTONDOWN) {
            gCaptured=true;
            if(!gPaused && l.panel.contains(p.X,p.Y)) {
                guard.arm(p);
                gPanel.click(gView,l,p.X,p.Y);
                guard.submitted=gPanel.preferenceSequence!=0;
                tracePanel("preference");
            }
        }
        return msg!=WM_MOUSEMOVE;
    }
    if(!gPanel.visible && gView.draftPreferences && l.preferenceTab.contains(p.X,p.Y)) {
        if(msg==WM_LBUTTONDOWN) {
            gCaptured=true;
            if(!gPaused && Unsorted::CurrentSWType<0 && gPanel.showPreference(gView)) {
                guard.submitted=false;
                guard.arm(p);
                tracePanel("preference-hud");
            }
        }
        return msg!=WM_MOUSEMOVE;
    }
    if(!gPanel.visible && Unsorted::CurrentSWType>=0 && (msg==WM_LBUTTONDOWN || msg==WM_RBUTTONDOWN)) {
        auto* type=SuperWeaponTypeClass::Find("HXReverseSync");
        if(type && type->ArrayIndex==Unsorted::CurrentSWType) {
            if(msg==WM_RBUTTONDOWN) {Unsorted::CurrentSWType=-1;return true;}
            const auto& view=DSurface::ViewBounds;
            Point2D point{p.X-view.X,p.Y-view.Y};
            if(point.X<0 || point.Y<0 || point.X>=view.Width || point.Y>=view.Height) return false;
            if(gPaused || !TacticalClass::Instance || gPanel.pending) return true;
            // Same final hit test as the engine. ClientToCoords alone misses
            // elevated tiles, bridges and the cell under an infantry sprite.
            auto pos=TacticalClass::Instance->ClientToCoords(p);
            CellStruct cell{-1,-1};
            ObjectClass* object=nullptr;
            BYTE a=0,b=0;
            DisplayClass::Instance.ProcessClickCoords(&point,&cell,&pos,&object,&a,&b);
            if(object && object->WhatAmI()==AbstractType::Infantry) {
                auto* unit=static_cast<InfantryClass*>(object);
                if(reverseInfantry(unit,gHouses[gLocal])) cell=CellClass::Coord2Cell(unit->GetCoords());
            }
            auto* ground=MapClass::Instance.TryGetCellAt(cell);
            if(ground && !ground->IsShrouded()) {
                requestReverse(cell);
                Unsorted::CurrentSWType=-1;
            }
            gCaptured=true;
            return true;
        }
    }
    if(!gPanel.visible && alliedSeats[gLocal].has("HX_A_CHR_23") && freezeButton(l).contains(p.X,p.Y)) {
        if(msg==WM_LBUTTONDOWN && !gPaused && !gPanel.pending && !freezeRemaining(gLocal)) {
            gCaptured=true;
            gPanel.pending=hex::Intent{gLocal,gView.sequence,hex::Operation::Activate,0,0,1};
        }
        return msg!=WM_MOUSEMOVE;
    }
    if(testAvailable() && testButton(l).contains(p.X,p.Y)) {
        if(msg==WM_LBUTTONDOWN && !gPaused && !gPanel.pending) {
            gCaptured=true;
            gPanel.pending=hex::Intent{gLocal,gView.sequence,hex::Operation::Test,0,0,0};
        }
        return msg!=WM_MOUSEMOVE;
    }
    const auto& hit=gPanel.visible?l.panel:l.tab;
    if(!hit.contains(p.X,p.Y)) return false;
    if(msg==WM_LBUTTONDOWN) {
        gCaptured=true;
        if(!gPanel.visible && gView.draftPreferences && !gView.preference && Unsorted::CurrentSWType>=0)
            return true;
        if(!gPanel.visible) gPanel.show(gView);
        else if(!gPaused && !(gView.draftPreferences && Unsorted::CurrentSWType>=0 &&
                              !gPanel.collection.visible && l.preference.contains(p.X,p.Y)))
            gPanel.click(gView,l,p.X,p.Y,longestRow());
        if(gPanel.choosingPreference) {guard.submitted=false;guard.arm(p);}
        tracePanel("click");
    }
    if(msg==WM_MOUSEWHEEL) {
        if(gPanel.collection.visible) {
            const auto& target=GET_WHEEL_DELTA_WPARAM(key)>0?l.prevPage:l.nextPage;
            gPanel.collection.click(l,target.x,target.y,longestRow());
        }
        else if(!gPanel.targeting && !detailTitle.empty()) {
            for(int i=0;i<int(gPanel.displayed(gView).size());++i) if(l.cards[i].contains(p.X,p.Y)) {
                detailPage=std::max(0,detailPage+(GET_WHEEL_DELTA_WPARAM(key)>0?-1:1));
                break;
            }
        }
        else if(gPanel.targeting && gPanel.selected>=0) {
            const auto count=gPanel.options(gView.targets[gPanel.selected]).size();
            if(GET_WHEEL_DELTA_WPARAM(key)>0) {
                if(gPanel.page) --gPanel.page;
            } else if((gPanel.page+1)*4<count) ++gPanel.page;
        }
        tracePanel("wheel");
    }
    return msg!=WM_MOUSEMOVE;
}
