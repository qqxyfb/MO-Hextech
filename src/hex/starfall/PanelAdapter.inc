// Native surface/input boundary. Layout and command selection live in ui/CardPanel.h.
static hex::ui::Layout panelLayout() {
    const auto& r=DSurface::ViewBounds;
    return hex::ui::layout({r.X,r.Y,r.Width,r.Height},int(gView.cards.size()));
}
static bool panelReady() {
    return gState==State::Active && gDriver && gView.sequence && DSurface::Composite &&
        DSurface::ViewBounds.Width>=480 && DSurface::ViewBounds.Height>=400 &&
        Unsorted::TacticalActive && Unsorted::ScenarioStarted && Game::IsActive;
}

void drawPanel() {
    if(!panelReady() || !WWMouseClass::Instance) return;
    const auto l=panelLayout();
    auto* surface=DSurface::Composite;
    const auto color=[](int r,int g,int b){return Drawing::RGB_To_Int(r,g,b);};
    const auto ink=color(234,242,248), muted=color(149,168,183), gold=color(255,206,121);
    auto text=[&](int x,int y,int width,int size,int tint,const std::string& str){
        ResearchText::draw(ConfigText::displayText(str).c_str(),x,y,tint,size,width,surface);
    };
    auto box=[&](const hex::ui::Rect& r,int fill,int edge){
        RectangleStruct native{r.x,r.y,r.w,r.h};
        surface->FillRect(&native,fill);
        surface->DrawRect(&native,edge);
    };
    const auto pointer=WWMouseClass::Instance->XY1;
    auto button=[&](const hex::ui::Rect& r,const std::string& label,bool enabled=true){
        const bool hover=enabled && r.contains(pointer.X,pointer.Y);
        box(r,hover?color(43,85,107):color(23,42,57),hover?gold:enabled?color(95,155,185):color(54,67,80));
        text(r.x+9,r.y+6,r.w-14,14,enabled?ink:muted,label);
    };
    if(!gPanel.visible) {
        button(l.tab,"海克斯   × "+std::to_string(gView.queued));
        return;
    }
    const auto& p=l.panel;
    box(p,color(10,19,30),color(94,136,158));
    text(p.x+16,p.y+13,168,19,gold,"海克斯  × "+std::to_string(gView.queued));
    text(p.x+185,p.y+16,p.w-236,14,ink,"资金  $"+std::to_string(gView.balance)+"    重抽  "+std::to_string(gView.rerolls));
    button(l.close,"×");
    for(int i=0;i<int(gView.cards.size());++i) {
        const auto& r=l.cards[i];
        const auto& c=gView.cards[i];
        paintFace(r.x,r.y,r.w,r.h,c.icon.c_str(),c.title.c_str(),c.summary.c_str(),
                  int(c.rarity),i==gPanel.selected,r.contains(pointer.X,pointer.Y));
    }
    button(l.action,gView.version?"重抽候选":"打开卡片",gView.version?gView.rerolls>0:gView.queued>0);
    if(gPanel.selected>=0 || gView.alt) button(l.back,gPanel.selected>=0?"取消选择":"返回原页");
    if(gView.version) button(l.confirm,"确认选择",gPanel.selected>=0);
    for(int i=0;i<3;++i) {
        const auto& why=gView.disabled[i];
        button(l.buy[i],std::string(i==0?"普通":i==1?"稀有":"炫彩")+"   "+
            (why.empty()?"$"+std::to_string(hex::BuyPrices[i]):why),why.empty());
    }
    text(p.x+16,p.y+p.h-27,p.w-32,13,muted,gPanel.pending?"等待结算":
        gPanel.selected>=0?"已预选  "+gView.cards[gPanel.selected].title+"    确认后生效":
        gPanelStatus.empty()?"Ctrl + Alt + H    收起或打开面板":gPanelStatus);
}

bool panelMouse(void* window,unsigned msg,unsigned key,long coordinates) {
    if(!window || window!=Game::hWnd) return false;
    if(msg==WM_KILLFOCUS || msg==WM_CANCELMODE || msg==WM_CAPTURECHANGED) {
        gCaptured=false; gPanel.clear(); return false;
    }
    if(!panelReady() || !WWMouseClass::Instance || Unsorted::UserInputLocked ||
       !ScenarioClass::Instance || ScenarioClass::Instance->UserInputLocked) return false;
    if((msg==WM_KEYDOWN || msg==WM_SYSKEYDOWN) && key=='H' &&
       (GetKeyState(VK_CONTROL)&0x8000) && (GetKeyState(VK_MENU)&0x8000)) {
        if(!(coordinates & (1L<<30))) {
            if(gPanel.visible) gPanel.close(); else gPanel.visible=true;
            tracePanel("shortcut");
        }
        return true;
    }
    if(msg==WM_LBUTTONUP && gCaptured) {gCaptured=false;return true;}
    if(msg<WM_MOUSEFIRST || msg>WM_MOUSELAST) return false;
    const auto l=panelLayout();
    const auto p=WWMouseClass::Instance->XY1;
    const auto& hit=gPanel.visible?l.panel:l.tab;
    if(!hit.contains(p.X,p.Y)) return false;
    if(msg==WM_LBUTTONDOWN) {
        gCaptured=true;
        if(!gPanel.visible) gPanel.visible=true;
        else if(!gPaused) gPanel.click(gView,l,p.X,p.Y);
        tracePanel("click");
    }
    if(msg==WM_MOUSEWHEEL) tracePanel("wheel");
    return msg!=WM_MOUSEMOVE;
}
