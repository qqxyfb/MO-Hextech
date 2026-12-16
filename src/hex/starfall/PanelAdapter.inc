// Native surface/input boundary. Layout and command selection live in ui/CardPanel.h.
static hex::ui::Layout panelLayout() {
    const auto& r=DSurface::ViewBounds;
    return hex::ui::layout({r.X,r.Y,r.Width,r.Height},gPanel.collection.visible?3:int(gView.cards.size()));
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
    auto button=[&](const hex::ui::Rect& r,const std::string& label,bool enabled=true,int accent=0){
        const bool hover=enabled && r.contains(pointer.X,pointer.Y);
        const int edge=!enabled?color(45,62,75):hover?ink:accent?accent:color(66,115,145);
        box(r,hover?color(34,85,105):enabled?color(18,41,60):color(14,26,38),edge);
        if(enabled && accent) bar(r.x+2,r.y+3,3,r.h-6,accent);
        if(hover) bar(r.x+5,r.y+r.h-3,r.w-10,2,cyan);
        center(r,label,14,!enabled?muted:accent&&!hover?accent:ink);
    };
    if(!gPanel.visible) {
        button(l.tab,"海克斯   × "+std::to_string(gView.queued),true,gView.queued?gold:cyan);
        return;
    }
    const auto& p=l.panel;
    const auto& book=gPanel.collection;
    const auto& mine=gPicked[gLocal];
    const bool compact=p.w<575;
    const int phase=int((GetTickCount64()/16)%180);
    box(p,color(6,15,26),color(58,114,148));
    for(int row=0;row<8;++row) bar(p.x+1,p.y+1+row*5,p.w-2,5,color(13-row,36-row*2,53-row*3));
    bar(p.x+2,p.y+1,p.w-4,2,color(37,96,127));
    bar(p.x+3+(p.w-68)*phase/180,p.y+1,62,2,cyan);
    for(int dx:{0,p.w-34}) {
        bar(p.x+dx,p.y,34,3,gold);
        bar(p.x+dx,p.y+p.h-3,34,3,gold);
    }
    bar(p.x+16,p.y+43,p.w-32,1,color(44,76,98));
    button(l.close,"×");
    button(l.collection,book.visible?"返回选卡":"已选卡 "+std::to_string(mine.size()),true,cyan);
    if(book.visible) {
        const auto& items=gPicked[book.seat];
        const size_t pages=std::max<size_t>(1,(items.size()+2)/3);
        const size_t page=std::min<size_t>(book.page,pages-1);
        const auto label=std::wstring(gHouses[book.seat]->UIName,wcsnlen_s(gHouses[book.seat]->UIName,20));
        text(p.x+16,p.y+13,122,17,gold,"P"+std::to_string(book.seat+1)+(book.seat==gLocal?"  我方":"  玩家"));
        ResearchText::draw(label.c_str(),p.x+125,p.y+14,ink,16,p.w-284,surface);
        for(size_t j=0;j<3 && 3*page+j<items.size();++j) {
            const auto& choice=items[3*page+j];
            const auto& c=choice.face;
            const auto& r=l.cards[j];
            paintFace(r.x,r.y,r.w,r.h,c.icon.c_str(),c.title.c_str(),c.summary.c_str(),
                int(c.rarity),false,r.contains(pointer.X,pointer.Y));
            const auto seconds=choice.when/hex::TicksPerSecond;
            center({r.x,r.y+6,r.w,20},std::to_string(seconds/60)+":"+
                (seconds%60<10?"0":"")+std::to_string(seconds%60),12,muted);
        }
        if(items.empty()) center({p.x,p.y+60,p.w,p.h-180},"该玩家尚未选择卡片",18,muted);
        button(l.prevSeat,"上位玩家",gHouses.size()>1);
        button(l.nextSeat,"下位玩家",gHouses.size()>1);
        button(l.prevPage,"上一页",page>0);
        button(l.nextPage,"下一页",page+1<pages);
        center({p.x,p.y+p.h-53,p.w,32},"已选 "+std::to_string(items.size())+" 张     "+
            std::to_string(page+1)+" / "+std::to_string(pages)+" 页     按选择时间倒序",14,muted);
        return;
    }
    text(p.x+16,p.y+12,132,compact?16:19,gold,"海克斯  × "+std::to_string(gView.queued));
    text(p.x+140,p.y+15,p.w-292,14,ink,"$"+std::to_string(gView.balance)+"   重抽 "+std::to_string(gView.rerolls));
    if(gView.cards.empty()) {
        center({p.x+12,p.y+52,p.w-24,38},gView.queued?"选择一项战场强化":"等待下一次强化",20,ink);
        center({p.x+12,p.y+90,p.w-24,30},mine.empty()?"获得卡片后可在右上角查看":("最近选择   "+mine.front().face.title),14,cyan);
    }
    for(int i=0;i<int(gView.cards.size());++i) {
        const auto& r=l.cards[i];
        const auto& c=gView.cards[i];
        paintFace(r.x,r.y,r.w,r.h,c.icon.c_str(),c.title.c_str(),c.summary.c_str(),
                  int(c.rarity),i==gPanel.selected,r.contains(pointer.X,pointer.Y));
    }
    button(l.action,gView.version?"重抽候选":"打开卡片",gView.version?gView.rerolls>0:gView.queued>0,cyan);
    if(gPanel.selected>=0 || gView.alt) button(l.back,gPanel.selected>=0?"取消选择":"返回原页");
    if(gView.version) button(l.confirm,"确认选择",gPanel.selected>=0,gold);
    for(int i=0;i<3;++i) {
        const auto& why=gView.disabled[i];
        button(l.buy[i],std::string(i==0?"普通":i==1?"稀有":"炫彩")+"   "+
            (why.empty()?"$"+std::to_string(hex::BuyPrices[i]):why),why.empty(),i==2?gold:i==1?cyan:ink);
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
        else if(!gPaused) gPanel.click(gView,l,p.X,p.Y,unsigned(gHouses.size()),gPicked[gPanel.collection.seat].size());
        tracePanel("click");
    }
    if(msg==WM_MOUSEWHEEL) {
        if(gPanel.collection.visible) {
            const auto& target=GET_WHEEL_DELTA_WPARAM(key)>0?l.prevPage:l.nextPage;
            gPanel.click(gView,l,target.x,target.y,unsigned(gHouses.size()),gPicked[gPanel.collection.seat].size());
        }
        tracePanel("wheel");
    }
    return msg!=WM_MOUSEMOVE;
}
