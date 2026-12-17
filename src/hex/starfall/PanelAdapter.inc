// Native surface/input boundary. Layout and command selection live in ui/CardPanel.h.
static hex::ui::Layout panelLayout() {
    const auto& r=DSurface::ViewBounds;
    const hex::ui::Rect viewport{r.X,r.Y,r.Width,r.Height};
    if(gPanel.collection.visible) return hex::ui::scoreboard(viewport,int(gHouses.size()));
    return hex::ui::layout(viewport,int(gView.cards.size()));
}
static size_t longestRow() {
    size_t longest=0;
    for(const auto& row:gPicked) longest=std::max(longest,row.size());
    return longest;
}
static bool panelReady() {
    return gState==State::Active && gDriver && gView.sequence && DSurface::Composite &&
        DSurface::ViewBounds.Width>=480 && DSurface::ViewBounds.Height>=400 &&
        Unsorted::TacticalActive && Unsorted::ScenarioStarted && Game::IsActive;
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
    // Cell anchors survive object deletion. Keep notification drawing local and bounded.
    if(TacticalClass::Instance && !gPanel.visible && !gameCards.pulses.empty()) {
        const auto now=gDriver->current().frame();
        const int width=DSurface::ViewBounds.Width,height=DSurface::ViewBounds.Height;
        std::vector<hex::ui::Rect> labels;
        int remote=0;
        for(auto it=gameCards.pulses.rbegin();it!=gameCards.pulses.rend();++it) {
            const auto& fx=*it;
            if(now<fx.start || now>=fx.end) continue;
            auto* cell=MapClass::Instance.TryGetCellAt(fx.cell);
            if(!cell) continue;
            auto where=cell->GetCoordsWithBridge();
            Point2D pt{};
            const bool visible=TacticalClass::Instance->CoordsToClient(&where,&pt) &&
                pt.X>42 && pt.Y>35 && pt.X<width-42 && pt.Y<height-28;
            const int age=int(now-fx.start),left=int(fx.end-now);
            const bool march=fx.effect==hex::Effect::DeathMarch;
            const bool heal=fx.effect==hex::Effect::Mantis;
            const int tint=heal?color(86,255,168):march?color(255,147,65):
                fx.effect==hex::Effect::Debt?color(255,91,112):fx.effect==hex::Effect::Immortal?gold:cyan;
            if(visible) {
                const int radius=march?12+left*26/int(fx.end-fx.start):8+(age%15)*2;
                for(int i=-4;i<=4;++i) {
                    const int x=pt.X+i*radius/4;
                    const int dy=(4-std::abs(i))*radius/8;
                    bar(x-1,pt.Y-dy,3,2,tint);
                    bar(x-1,pt.Y+dy,3,2,tint);
                }
                if(heal) {
                    bar(pt.X-6,pt.Y-2-age/3,13,4,tint);
                    bar(pt.X-2,pt.Y-6-age/3,4,13,tint);
                }
            } else if(remote>=2) continue;
            if(labels.size()>=8) continue;
            std::string caption=fx.label;
            if(march && fx.end-fx.start>15) caption+="  "+std::to_string((left+14)/15);
            const int w=std::clamp(ResearchText::maskFor(ConfigText::displayText(caption).c_str(),14).w+20,70,200);
            hex::ui::Rect r{visible?std::clamp(int(pt.X)-w/2,2,width-w-2):12,
                visible?int(pt.Y)-30-std::min(20,age/2):height-58-24*remote++,w,21};
            for(const auto& prev:labels)
                if(r.x<prev.x+prev.w && r.x+r.w>prev.x && std::abs(r.y-prev.y)<22) r.y=prev.y-23;
            if(r.y<3) continue;
            labels.push_back(r);
            box(r,color(8,18,26),color(43,63,74));
            center(r,caption,14,tint);
            bar(r.x,r.y+r.h-2,std::max(1,r.w*left/int(fx.end-fx.start)),2,tint);
        }
    }
    const int phase=int((GetTickCount64()/16)%180);
    const int pulse=std::abs(90-phase);
    if(TacticalClass::Instance) for(const auto& item:gameCards.boxes) {
        auto* cell=MapClass::Instance.TryGetCellAt(item.cell);
        if(!cell || cell->IsShrouded() || cell->IsFogged()) continue;
        auto pos=cell->GetCoordsWithBridge();
        Point2D xy{};
        if(!TacticalClass::Instance->CoordsToClient(&pos,&xy) || xy.X<18 || xy.Y<35 ||
           xy.X>DSurface::ViewBounds.Width-18 || xy.Y>DSurface::ViewBounds.Height-6) continue;
        auto* overlay=RulesClass::Instance->WoodCrateImg;
        if(!overlay || !overlay->GetImage()) overlay=OverlayTypeClass::Find("WCRATE");
        auto* shp=overlay?overlay->GetImage():nullptr;
        auto* image=shp?shp->GetData():nullptr;
        if(!image || image->Frames<=0) {
            paintIcon(xy.X-15,xy.Y-27,30,item.cash?"箱":"降",item.cash?gold:cyan);
            continue;
        }
        auto bounds=surface->GetRect();
        TacticalClass::Instance->RegisterDirtyArea({xy.X-image->Width/2,xy.Y-image->Height/2,image->Width,image->Height},false);
        surface->DrawSHP(FileSystem::UNITx_PAL,image,(Unsorted::CurrentFrame/4)%image->Frames,&xy,&bounds,
            BlitterFlags::Centered,0,0,ZGradient::Ground,1000,0,nullptr,0,0,0);
    }
    const bool arrival=gNotice.bright(GetTickCount64());
    const auto tierColor=[&](int tier){return tier==2?gold:tier==1?cyan:color(197,213,232);};
    const auto tierName=[](int tier){return tier==2?"炫彩":tier==1?"稀有":"普通";};
    const auto summary=[](const hex::ui::Face& c) {
        return gDefenseTest && c.id=="HX_U_PRO_02"?std::string("测试 · 防御工时 −90%，最低 1 帧。"):c.summary;
    };
    if(!gPanel.visible) {
        if(gDriver && gameCards.noteUntil>gDriver->current().frame())
            text(std::max(0,l.tab.x+l.tab.w-330),l.tab.y+l.tab.h+6,330,15,gold,gameCards.batchNote);
        if(gView.queued) {
            const int glow=color(165+pulse,115+pulse,35+pulse);
            box({l.tab.x-3,l.tab.y-3,l.tab.w+6,l.tab.h+6},color(32,34,39),glow);
            bar(l.tab.x+(l.tab.w-32)*phase/180,l.tab.y-3,32,3,ink);
            if(arrival) {
                const hex::ui::Rect toast{l.tab.x-147,l.tab.y,139,l.tab.h};
                box(toast,color(56,39,19),glow);
                center(toast,"新强化已就绪  ›",16,gold);
            }
        }
        button(l.tab,"海克斯   × "+std::to_string(gView.queued),true,gView.queued?gold:cyan);
        return;
    }
    const auto& p=l.panel;
    const auto& book=gPanel.collection;
    const auto& mine=gPicked[gLocal];
    const bool compact=p.w<575;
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
        const size_t columns=l.columns, pages=std::max<size_t>(1,(longestRow()+columns-1)/columns);
        const size_t page=std::min<size_t>(book.page,pages-1);
        text(p.x+16,p.y+12,p.w-295,17,gold,compact?"已选强化":"已选强化     /     按住 ~ 键速览");
        button(l.prevPage,"‹",page>0);
        button(l.nextPage,"›",page+1<pages);
        center({p.x+p.w-233,p.y+9,36,26},std::to_string(page+1)+"/"+std::to_string(pages),12,ink);
        const hex::ui::Picked* focus=nullptr;
        unsigned focused=0;
        for(unsigned i=0;i<gHouses.size();++i) {
            const auto* house=gHouses[i];
            const auto& items=gPicked[i];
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
            if(items.empty()) text(p.x+l.labelWidth+6,mid,160,13,muted,"尚未选择");
            for(size_t j=0;j<columns && page*columns+j<items.size();++j) {
                const auto& item=items[page*columns+j];
                const auto& card=item.face;
                const auto r=l.slot(i,int(j));
                const auto accent=tierColor(int(card.rarity));
                const bool hover=r.contains(pointer.X,pointer.Y);
                if(hover) {focus=&item;focused=i;}
                box(r,hover?color(46,80,99):color(18,37,52),hover?ink:color(49,72,88));
                bar(r.x+2,r.y+r.h-3,r.w-4,2,accent);
                const int side=std::min(r.w-4,h-5);
                paintIcon(r.x+(r.w-side)/2,r.y+(h-side)/2-1,side,card.icon.c_str(),hover?ink:accent);
            }
        }
        const auto& d=l.detail;
        box(d,color(11,26,39),color(42,81,103));
        if(focus) {
            const auto& c=focus->face;
            const auto sec=focus->when/hex::TicksPerSecond;
            text(d.x+12,d.y+9,d.w-24,16,tierColor(int(c.rarity)),
                "P"+std::to_string(focused+1)+"   "+tierName(int(c.rarity))+"   "+c.title+"     "+
                std::to_string(sec/60)+":"+(sec%60<10?"0":"")+std::to_string(sec%60));
            auto desc=ConfigText::displayText(summary(c));
            const auto chars=size_t((d.w-26)/15);
            for(int line=0;line<2 && !desc.empty();++line) {
                ResearchText::draw(desc.substr(0,chars).c_str(),d.x+12,d.y+32+17*line,ink,14,d.w-24,surface);
                desc.erase(0,chars);
            }
        } else center(d,"悬停查看强化详情     ·     左侧为最近选择     ·     滚轮翻页",14,muted);
        return;
    }
    if(gPanel.targeting && gPanel.selected>=0) {
        const auto& list=gView.targets[gPanel.selected];
        const auto page=gPanel.page;
        const auto pages=(list.options.size()+3)/4;
        text(p.x+16,p.y+12,p.w-170,16,gold,gView.cards[gPanel.selected].title+
             (list.trial?"   选择型号":list.mirror?"   选择复制目标":list.copy?"   选择摹本目标":list.reforge?"   选择重铸目标":list.tutor?"   选择精炼目标":list.exchange?"   选择弃牌":"   选择目标")+"   "+std::to_string(gPanel.choices.size())+"/"+std::to_string(list.limit));
        for(int i=0;i<4 && page*4+i<list.options.size();++i) {
            const auto r=l.option(i);
            const auto& f=list.options[page*4+i];
            const bool picked=std::find(gPanel.choices.begin(),gPanel.choices.end(),f.id)!=gPanel.choices.end();
            const bool hover=r.contains(pointer.X,pointer.Y);
            box(r,picked?color(14,65,71):hover?color(34,64,82):color(15,35,52),picked?gold:hover?cyan:muted);
            const auto side=std::min(r.h-6,38);
            paintIcon(r.x+6,r.y+(r.h-side)/2,side,f.icon.c_str(),picked?gold:cyan);
            text(r.x+52,r.y+4,r.w-62,14,picked?gold:ink,(picked?"◆  ":"◇  ")+f.title);
            text(r.x+52,r.y+22,r.w-60,12,muted,f.summary);
        }
        button(l.action,"返回候选");
        button(l.confirm,list.trial?"确认试产":list.mirror?"确认复制":list.copy?"确认摹制":list.reforge?"确认重铸":list.tutor?"确认精炼":list.exchange?"确认置换":"确认",!gPanel.choices.empty(),gold);
        if(pages>1) {
            button(l.buy[0],"上一页",page>0);
            center(l.buy[1],std::to_string(page+1)+" / "+std::to_string(pages),14,ink);
            button(l.buy[2],"下一页",page+1<pages);
        }
        text(p.x+16,p.y+p.h-27,p.w-32,13,muted,list.trial?"本局可持续生产所选型号，仍受限造约束。":list.mirror?"复制一张符合条件的敌方持续卡。":list.copy?
            "复制任意玩家一张你未持有的卡（忽略前置，保留互斥与阵营），本卡不计入手牌。":list.reforge?
            "选一张已有普通卡，随机替换为另一张未持有的普通卡。":list.tutor?
            "选一张未持有的普通卡，直接加入手牌（忽略前置，保留互斥与阵营）。":list.exchange?
            "确认后失去所选卡牌，随机获得符合条件的新卡。":"再次点击可取消勾选。");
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
        paintFace(r.x,r.y,r.w,r.h,c.icon.c_str(),c.title.c_str(),summary(c).c_str(),
                  int(c.rarity),i==gPanel.selected,r.contains(pointer.X,pointer.Y));
    }
    button(l.action,gView.version?"重抽候选":gView.queued?"发牌中":"暂无待选",gView.version && gView.rerolls>0,cyan);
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
        // A stack of one, two or three miniature cards marks the purchase tier.
        const int cw=r.h>36?19:12, ch=cw*4/3, cy=r.y+(r.h-ch)/2;
        for(int k=i;k>=0;--k) {
            const int cx=r.x+9+4*k;
            box({cx,cy-2*k,cw,ch},fill,tone);
            if(k==0) for(int t=-3;t<=3;++t)
                bar(cx+cw/2-3+std::abs(t),cy+ch/2+t,7-2*std::abs(t),1,tone);
        }
        const int offset=r.h>36?39:31;
        const auto cost="$"+std::to_string(hex::BuyPrices[i]);
        if(r.h>36) {
            center({r.x+offset,r.y+r.h/2-21,r.w-offset,20},std::string(tierName(i))+"  "+cost,14,tone);
            center({r.x+offset,r.y+r.h/2,r.w-offset,20},live?"购买一次":why,13,live?ink:muted);
        } else center({r.x+offset,r.y,r.w-offset,r.h},std::string(tierName(i))+" "+(live?cost:why),12,tone);
    }
    if(arrival && gView.queued)
        bar(l.action.x+2,l.action.y+l.action.h-3,l.action.w-4,2,color(165+pulse,124+pulse,60));
    text(p.x+16,p.y+p.h-27,p.w-32,13,muted,gPanel.pending?"等待结算":
        gPanel.selected>=0?"已预选  "+gView.cards[gPanel.selected].title+"    确认后生效":
        gPanelStatus.empty()?"Ctrl + Alt + H  切换面板    按住 ~ 速览":gPanelStatus);
}

bool panelMouse(void* window,unsigned msg,unsigned key,long coordinates) {
    if(!window || window!=Game::hWnd) return false;
    if(msg==WM_KILLFOCUS || msg==WM_CANCELMODE || msg==WM_CAPTURECHANGED) {
        gCaptured=false; gPanel.peek(false); gPanel.clear(); return false;
    }
    if(!panelReady() || !WWMouseClass::Instance || Unsorted::UserInputLocked ||
       !ScenarioClass::Instance || ScenarioClass::Instance->UserInputLocked) return false;
    if((msg==WM_KEYDOWN || msg==WM_SYSKEYDOWN) && key=='T' &&
       (GetKeyState(VK_CONTROL)&0x8000) && (GetKeyState(VK_MENU)&0x8000) &&
       gLocal<gHouses.size() && alliedSeats[gLocal].has("HX_A_CHR_23")) {
        if(!gPaused && !gPanel.pending && !(coordinates & (1L<<30)))
            gPanel.pending=hex::Intent{gLocal,gView.sequence,hex::Operation::Activate,0,0,1};
        return true;
    }
    if((msg==WM_KEYDOWN || msg==WM_SYSKEYDOWN) && key=='H' &&
       (GetKeyState(VK_CONTROL)&0x8000) && (GetKeyState(VK_MENU)&0x8000)) {
        if(!(coordinates & (1L<<30))) {
            if(gPanel.visible) gPanel.close(); else gPanel.show(gView);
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
        if(!gPanel.visible) gPanel.show(gView);
        else if(!gPaused) gPanel.click(gView,l,p.X,p.Y,longestRow());
        tracePanel("click");
    }
    if(msg==WM_MOUSEWHEEL) {
        if(gPanel.collection.visible) {
            const auto& target=GET_WHEEL_DELTA_WPARAM(key)>0?l.prevPage:l.nextPage;
            gPanel.collection.click(l,target.x,target.y,longestRow());
        }
        else if(gPanel.targeting && gPanel.selected>=0) {
            const auto count=gView.targets[gPanel.selected].options.size();
            if(GET_WHEEL_DELTA_WPARAM(key)>0) {
                if(gPanel.page) --gPanel.page;
            } else if((gPanel.page+1)*4<count) ++gPanel.page;
        }
        tracePanel("wheel");
    }
    return msg!=WM_MOUSEMOVE;
}
