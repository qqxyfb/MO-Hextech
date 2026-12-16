// Included by ResearchUI.cpp so that card skins and text use the same assets
// and metrics as the stock research overlay, without touching research state.
void HexRuntime::paintFace(int x,int y,int w,int h,const char* icon,const char* title,
                           const char* text,int tier,bool selected,bool hover) {
    auto* surface=DSurface::Composite;
    RectangleStruct rect{x,y,w,h};
    drawCardSkin(rect,surface);
    const int accent=tier==2?color(251,198,106):tier==1?color(91,209,255):color(220,231,239);
    const int edge=selected?color(88,254,191):hover?color(252,250,220):accent;
    surface->DrawRect(&rect,edge);
    if(selected || hover) {
        RectangleStruct inset{x+3,y+3,w-6,h-6};
        surface->DrawRect(&inset,edge);
    }
    const auto rarity=tier==2?Research::Rarity::Epic:tier==1?Research::Rarity::Rare:Research::Rarity::Common;
    const int size=std::min(88,h/4);
    RectangleStruct badge{x+(w-size)/2,y+h/4-size/2,size,size};
    drawSkin(Slot::ResearchIcon,badge,0,rarity);
    const int glyphSize=std::clamp(size/3,13,28);
    centered(ConfigText::displayText(icon),badge,badge.Y+(size-glyphSize)/2-2,accent,glyphSize,surface);
    const int titleY=y+h*43/100;
    centered(ConfigText::displayText(title),rect,titleY,color(252,251,241),w<162?16:20,surface);
    centered(tier==2?L"★  炫彩":tier==1?L"◆  稀有":L"●  普通",
             rect,y+h*43/100+26,accent,14,surface);
    const int bodySize=w<162?13:15;
    const int bodyY=titleY+49;
    const int lines=std::clamp((y+h-9-bodyY)/(bodySize+4),1,4);
    cardLines(ConfigText::displayText(text),rect,bodyY,bodySize,color(205,224,233),lines,surface);
    if(selected && bodyY+lines*(bodySize+4)<=y+h-35) centered(L"已选中",rect,y+h-35,edge,14,surface);
}
