// Included by ResearchUI.cpp so that card skins and text use the same assets
// and metrics as the stock research overlay, without touching research state.
void HexRuntime::paintIcon(int x,int y,int size,const char* key,int tint) {
    struct Icon {const char* key; const char* pixels;};
    static constexpr Icon atlas[]={
#include "hex/starfall/IconData.inc"
    };
    const char* pixels=atlas[std::size(atlas)-1].pixels;
    for(const auto& entry:atlas) if(!std::strcmp(key,entry.key)) {pixels=entry.pixels;break;}
    auto* surface=DSurface::Composite;
    if(!surface || size<=0 || x<0 || y<0 || x+size>surface->Width || y+size>surface->Height ||
       surface->GetBytesPerPixel()!=2) return;
    const int palette[]={0,color(17,43,65),color(49,97,122),tint,color(240,251,255),
                         color(255,200,104),color(240,113,66),color(97,236,175)};
    auto* data=static_cast<BYTE*>(surface->Lock(x,y));
    if(!data) return;
    const int pitch=surface->GetPitch();
    for(int row=0;row<size;++row) {
        auto* out=reinterpret_cast<WORD*>(data+row*pitch);
        for(int col=0;col<size;++col) {
            const int index=pixels[((row*32+16)/size)*32+(col*32+16)/size]-'0';
            if(index) out[col]=WORD(palette[index]);
        }
    }
    surface->Unlock();
}
// Use the supplied PCM voice cues through the normal mixer.
void HexRuntime::playPick(int tier) {
    static constexpr const char* cues[]={"select_common.wav","select_rare.wav","select_prismatic.wav"};
    if(tier<0 || tier>2) return;
    ResearchAudio::playPath(cues[tier]);
}
bool HexRuntime::playArrival(bool firstNotice) {
    ResearchAudio::pump();
    const auto count=ResearchAudio::voices().size();
    return ResearchAudio::playPath(firstNotice?"appear_all.wav":"appear_notify.wav") && ResearchAudio::voices().size()>count;
}
void HexRuntime::paintFace(int x,int y,int w,int h,const char* icon,const char* title,
                           const char* text,int tier,bool selected,bool hover) {
    auto* surface=DSurface::Composite;
    RectangleStruct rect{x,y,w,h};
    drawCardSkin(rect,surface);
    const int accent=tier==2?color(253,194,113):tier==1?color(91,209,255):color(200,219,238);
    auto strip=[&](int px,int py,int width,int height,int tint) {
        RectangleStruct line{px,py,width,height};surface->FillRect(&line,tint);
    };
    const int phase=int((GetTickCount64()/18+x)%144);
    const int pulse=std::abs(72-phase);
    const int light=selected?color(90,175+pulse,160+pulse):hover?color(176+pulse,192+pulse/2,240):accent;
    const int edge=selected?color(88,254,191):hover?color(252,250,220):accent;
    surface->DrawRect(&rect,edge);
    for(int side:{0,1}) {
        strip(x+(side?w-6:4),y+12,2,28,light);
        strip(x+(side?w-38:10),y+h-7,28,2,light);
    }
    if(selected || hover || tier==2)
        strip(x+10+(w-46)*phase/144,y+5,26,2,light);
    if(selected || hover) {
        RectangleStruct inset{x+3,y+3,w-6,h-6};
        surface->DrawRect(&inset,edge);
    }
    const auto rarity=tier==2?Research::Rarity::Epic:tier==1?Research::Rarity::Rare:Research::Rarity::Common;
    const int size=std::min(88,h/4);
    RectangleStruct badge{x+(w-size)/2,y+h/4-size/2,size,size};
    drawSkin(Slot::ResearchIcon,badge,0,rarity);
    const int emblem=size*4/5;
    paintIcon(badge.X+(size-emblem)/2,badge.Y+(size-emblem)/2,emblem,icon,
              tier==0?color(88,205,238):accent);
    const int titleY=y+h*43/100;
    const int wing=std::max(4,(w-104)/2);
    strip(x+14,titleY+33,wing,1,accent);
    strip(x+w-14-wing,titleY+33,wing,1,accent);
    centered(ConfigText::displayText(title),rect,titleY,color(252,251,241),w<162?16:20,surface);
    centered(tier==2?L"★  炫彩":tier==1?L"◆  稀有":L"●  普通",
             rect,y+h*43/100+26,accent,14,surface);
    const int bodySize=w<162?13:15;
    const int bodyY=titleY+49;
    const int lines=std::clamp((y+h-44-bodyY)/(bodySize+4),1,8);
    cardLines(ConfigText::displayText(text),rect,bodyY,bodySize,color(205,224,233),lines,surface);
    if(selected && bodyY+lines*(bodySize+4)<=y+h-35) centered(L"已选中",rect,y+h-35,edge,14,surface);
}





